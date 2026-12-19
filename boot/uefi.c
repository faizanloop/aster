/* SPDX-License-Identifier: GPL-2.0-only */
/* x86-64 UEFI application. The kernel and its user programs are embedded in
 * the executable. The firmware reads the removable medium. This loader has
 * no file-writing, disk-writing or firmware variable operations. */
#include "boot.h"
#include <stddef.h>

#define EFI __attribute__((ms_abi))
typedef uint64_t Word;
typedef Word(EFI *Fn)(void);
typedef struct {
    uint32_t a;
    uint16_t b, c;
    uint8_t d[8];
} Guid;
typedef struct {
    uint32_t version, w, h, format;
    uint32_t red, green, blue, pad, stride;
} Geometry;
typedef struct {
    uint32_t modes, current;
    Geometry *geometry;
    Word length, fb, size;
} Mode;
typedef struct Gop {
    Word(EFI *query)(struct Gop *, uint32_t, Word *, Geometry **);
    Word(EFI *set)(struct Gop *, uint32_t);
    Fn blit;
    Mode *mode;
} Gop;
typedef struct {
    uint32_t type, pad;
    Word start, virt, pages, attr;
} Descriptor;
typedef struct {
    Word hdr[3];
    Fn raise, restore;
    Word(EFI *alloc)(int, int, Word, Word *);
    Fn free_pages;
    Word(EFI *map)(Word *, void *, Word *, Word *, uint32_t *);
    Fn alloc_pool;
    Word(EFI *free_pool)(void *);
    Fn events[19];
    Word(EFI *exit_boot)(void *, Word);
    Fn rest[10];
    Word(EFI *locate)(Guid *, void *, void **);
} BootServices;
_Static_assert(offsetof(BootServices, exit_boot) == 232, "ExitBootServices offset");
_Static_assert(offsetof(BootServices, locate) == 320, "LocateProtocol offset");
typedef struct Console {
    Fn reset;
    Word(EFI *puts)(struct Console *, const uint16_t *);
} Console;
typedef struct {
    Word hdr[3], vendor, revision, stdin_handle, stdin, stdout_handle;
    Console *out;
    Word err_handle, err, runtime;
    BootServices *bs;
} SystemTable;
_Static_assert(offsetof(SystemTable, bs) == 96, "BootServices offset");

typedef struct {
    Word header[3];
    Fn time[6];
    Word(EFI *get_variable)(const uint16_t *, Guid *, uint32_t *, Word *, void *);
} RuntimeServices;
_Static_assert(offsetof(RuntimeServices, get_variable) == 72, "GetVariable offset");
static int secure_mode(SystemTable *s) {
    RuntimeServices *rt = (RuntimeServices *)s->runtime;
    if (!rt || !rt->get_variable)
        return 0;
    Guid global = {0x8be4df61, 0x93ca, 0x11d2, {0xaa, 0x0d, 0x00, 0xe0, 0x98, 0x03, 0x2b, 0x8c}};
    uint8_t active = 0, setup = 1;
    Word n = 1;
    if (rt->get_variable((const uint16_t *)L"SecureBoot", &global, 0, &n, &active) || n != 1)
        return 0;
    n = 1;
    if (rt->get_variable((const uint16_t *)L"SetupMode", &global, 0, &n, &setup) || n != 1)
        return 0;
    return active == 1 && setup == 0;
}
static BootInfo info;
static uint8_t memory_map[131072] __attribute__((aligned(16)));
static Guid graphics = {
    0x9042a9de, 0x23dc, 0x4a38, {0x96, 0xfb, 0x7a, 0xde, 0xd0, 0x80, 0x51, 0x6a}};
extern const uint8_t payload[], payload_end[], volume[], volume_end[];

static int cpu_ok(void) {
    uint32_t a, b, c, d;
    __asm__ volatile("cpuid" : "=a"(a), "=b"(b), "=c"(c), "=d"(d) : "a"(0x80000000u), "c"(0));
    if (a < 0x80000001u)
        return 0;
    __asm__ volatile("cpuid" : "=a"(a), "=b"(b), "=c"(c), "=d"(d) : "a"(0x80000001u), "c"(0));
    return (d >> 20) & 1;
}
static int valid(Geometry *v) {
    return v && v->format <= 1 && v->w >= 800 && v->h >= 600 && v->w <= v->stride &&
           v->stride <= 8192 && v->h <= 4320;
}
static int graphics_start(BootServices *bs) {
    Gop *g = NULL;
    if (bs->locate(&graphics, 0, (void **)&g) || !g || !g->mode)
        return 0;
    uint32_t best = 0;
    int score = 0;
    for (uint32_t i = 0; i < g->mode->modes; i++) {
        Word size = 0;
        Geometry *v = 0;
        if (g->query(g, i, &size, &v))
            continue;
        if (size >= sizeof *v && valid(v)) {
            int n = v->w == 1280 && v->h == 720   ? 100
                    : v->w == 1024 && v->h == 768 ? 90
                    : v->w >= 1280 && v->h >= 720 ? 80
                    : v->w == 800 && v->h == 600  ? 70
                                                  : 50;
            if (n > score) {
                score = n;
                best = i;
            }
        }
        if (v)
            bs->free_pool(v);
    }
    if (!score || g->set(g, best) || !valid(g->mode->geometry))
        return 0;
    Geometry *v = g->mode->geometry;
    /* A larger native-only GOP screen gets a centered canvas. */
    uint32_t w = v->w >= 1280 && v->h >= 720 ? 1280 : v->w >= 1024 && v->h >= 768 ? 1024 : 800;
    uint32_t h = w == 1280 ? 720 : w == 1024 ? 768 : 600;
    Word offset = 4ULL * ((v->h - h) / 2 * v->stride + (v->w - w) / 2);
    if (!g->mode->fb || offset + 4ULL * ((h - 1) * v->stride + w) > g->mode->size)
        return 0;
    info.framebuffer = g->mode->fb + offset;
    info.frame_bytes = g->mode->size - offset;
    info.width = w;
    info.height = h;
    info.stride = v->stride;
    info.rgb = v->format == 0;
    return 1;
}
static Word fail(SystemTable *s, const uint16_t *message) {
    if (s->out)
        s->out->puts(s->out, message);
    return (1ULL << 63) | 3;
}
Word EFI efi_main(void *image, SystemTable *s) {
    BootServices *bs = s->bs;
    if (!cpu_ok())
        return fail(s, (const uint16_t *)L"Aster requires x86-64 with NX.\r\n");
    Word base = 0x100000;
    Word length = (Word)payload_end - (Word)payload;
    if (!length || length > 512 * 1024 || bs->alloc(2, 1, 768, &base))
        return fail(s, (const uint16_t *)L"Aster needs the region from 1 to 4 MiB.\r\n");
    if (!graphics_start(bs))
        return fail(s, (const uint16_t *)L"Aster needs a 32-bit GOP display.\r\n");
    uint8_t *dest = (uint8_t *)base;
    for (Word i = 0; i < length; i++)
        dest[i] = payload[i];
    /* Keep the image pages, including the signed application's resource
       section. Copy only when firmware placed it above the physical window. */
    info.volume = (Word)volume;
    info.volume_size = (Word)volume_end - (Word)volume;
    if (!info.volume_size || info.volume_size > 512UL * 1024 * 1024)
        return fail(s, (const uint16_t *)L"Unsupported Aster volume size.\r\n");
    if ((Word)volume_end > 0x40000000UL) {
        Word addr = 0x3fffffff;
        if (bs->alloc(1, 1, (info.volume_size + 4095) / 4096, &addr))
            return fail(s, (const uint16_t *)L"Insufficient low RAM for Aster tools.\r\n");
        for (Word i = 0; i < info.volume_size; i++)
            ((uint8_t *)addr)[i] = volume[i];
        info.volume = addr;
    }
    info.tag = ASTER_BOOT_TAG;
    info.verified = secure_mode(s);
    for (int retry = 0; retry < 4; retry++) {
        Word size = sizeof memory_map, key = 0, step = 0;
        uint32_t version = 0;
        Word rc = bs->map(&size, memory_map, &key, &step, &version);
        if (rc || step < sizeof(Descriptor) || size > sizeof memory_map)
            return rc ? rc : ((1ULL << 63) | 3);
        info.count = 0;
        for (Word off = 0; off + step <= size && info.count < 256; off += step) {
            Descriptor *d = (Descriptor *)(memory_map + off);
            if (d->type == 7 && d->start < 0x40000000ULL && d->pages && d->pages <= 0x100000000ULL)
                info.ranges[info.count++] = (Map){d->start, d->pages * 4096, 1, 1};
        }
        rc = bs->exit_boot(image, key);
        if (!rc) {
            __asm__ volatile("cli; cld" ::: "memory");
            ((void (*)(BootInfo *))base)(&info);
            __builtin_unreachable();
        }
        if (rc != ((1ULL << 63) | 2))
            return rc;
    }
    return (1ULL << 63) | 2;
}
