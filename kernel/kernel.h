/* SPDX-License-Identifier: GPL-2.0-only */
#pragma once
#include "abi.h"
#include "boot.h"
#define PAGE 4096UL
#define BASE 0x40000000UL
#define LIMIT 0x42000000UL
#define DIRECT 0xffff800000000000UL
#define VIDEO (DIRECT+0xc0000000UL)
#define USER_LO 0x400000UL
#define USER_HI 0x8000000000UL
#define DOWN(x) ((x) & ~(PAGE-1))
#define UP(x) DOWN((x)+PAGE-1)
static inline void *physical(uint64_t addr) { return (void *)(DIRECT+addr); }
#define OWNER 0x4
#define WRITE 0x2
#define PRESENT 0x1
#define ANON 0x400UL
#define MAP_LIMIT (512UL*1024*1024)
#define NX (1ULL << 63)
#define MASK 0x000ffffffffff000ULL
#define KSTACK 32768
#define MAX_TASKS (NTASK+16)
static inline int runner_id(int id){return id==RUNNER || (id>=NTASK && id<MAX_TASKS);}
#define PACKED __attribute__((packed))
#define ALIGNED(n) __attribute__((aligned(n)))

static inline void out8(uint16_t port, uint8_t v) {
    __asm__ volatile("outb %0,%1" ::"a"(v), "Nd"(port));
}
static inline uint8_t in8(uint16_t port) {
    uint8_t v;
    __asm__ volatile("inb %1,%0" : "=a"(v) : "Nd"(port));
    return v;
}
static inline void out16(uint16_t port, uint16_t v) {
    __asm__ volatile("outw %0,%1" ::"a"(v), "Nd"(port));
}
static inline uint16_t in16(uint16_t port) {
    uint16_t v;
    __asm__ volatile("inw %1,%0" : "=a"(v) : "Nd"(port));
    return v;
}
static inline void cr3(uint64_t root) {
    __asm__ volatile("mov %0,%%cr3" ::"r"(root) : "memory");
}
static inline void flush_page(uint64_t va) {
    __asm__ volatile("invlpg (%0)" ::"r"(va) : "memory");
}

typedef struct {
    uint64_t r15, r14, r13, r12, r11, r10, r9, r8, rdi, rsi, rbp, rdx, rcx, rbx, rax;
    uint64_t vec, err, rip, cs, flags, rsp, ss;
} Frame;
typedef struct {
    Frame *regs;
    uint64_t root;
    uint64_t wake, ticks;
    uint64_t tls, brk_start, brk_end, map_base, next_map, guard_va;
    int hosted;
    unsigned resident,peak;
    char task_name[16];
    uint64_t clear_tid,futex,io_deadline;
    uint32_t futex_mask;
    int tid,yield;
    int alive;
    uint8_t fx[512] ALIGNED(16);
    uint8_t guard[PAGE] ALIGNED(PAGE);
    uint8_t stack[KSTACK] ALIGNED(PAGE);
} Task;
extern Info sys;
extern Task tasks[MAX_TASKS];
extern int current;
extern const char *names[MAX_TASKS];
extern uint32_t *fb;
extern int stride;
void logline(const char *);
void lognum(const char *, uint64_t);
_Noreturn void panic(const char *);
void arch_init(void);
void harden(void);
void set_stack(uint64_t);
_Noreturn void enter(Frame *);
void io_init(void);
void input_irq(void);
int poll(Event *);
void input_clear(void);
int session_locked(void);
int64_t session_call(uint64_t,uint64_t);
int service_running(void);
Date realtime(void);
void memory_init(const BootInfo *);
int audit_memory(int id);
extern int rgb;
void load_elf(Task *, const uint8_t *, size_t);
void unload(Task *);
int access_ok(uint64_t, size_t, bool);
void store_init(void);
int journal_transfer(int,void *,int,int);
void journal_mount(void);
long journal_call(uint64_t,uint64_t);
void spawn(int);
int64_t service_call(unsigned, uint64_t, uint64_t);
int service_pending(int);
void script_finish(uint64_t, int);
void service_fault(int, const char *);
int safe_save(uint64_t,uint64_t);
int fileop(int,uint64_t,uint64_t);
int preferences(int, int);

typedef struct {
    uint32_t state[8];
    uint64_t len;
    uint8_t pending[64];
} Digest;
void digest_begin(Digest *);
void digest_append(Digest *,const void *,size_t);
void digest_end(Digest *,uint8_t [32]);
int digest_ok(const void *,size_t,const uint8_t *);
int pack_prepare(unsigned);
unsigned pack_progress(void);
void pack_init(const uint8_t *,size_t);
const char *pack_name(unsigned);
int pack_find(const char *);
int pack_dir(const char *);
int pack_first_directory(unsigned,size_t);
const uint8_t *pack_get(unsigned,size_t *);

typedef struct Image Image;
struct Image {
    const void *bytes;
    size_t size;
    int (*read)(const Image *, size_t, void *, size_t);
};
int image_read(const Image *, size_t, void *, size_t);
int load_image(Task *,const Image *,const char *const *);
uint64_t page_alloc(void);
void page_release(uint64_t);
int map_user(Task *,uint64_t,size_t,uint64_t, const Image *,size_t,size_t);
int unmap_user(Task *,uint64_t,size_t);
int protect_user(Task *,uint64_t,size_t,uint64_t);
int write_user(Task *,uint64_t,const void *,size_t);
extern unsigned char smap_active;
int copy_from_user(void *,uint64_t,size_t);
int copy_to_user(uint64_t,const void *,size_t);
int user_string(char *,uint64_t,size_t);
int mapped(Task *,uint64_t,size_t);
uint64_t map_gap(Task *,size_t);
long remap_user(Task *,uint64_t,size_t,size_t,uint64_t);
long advise_user(Task *,uint64_t,size_t,int);
int virtio_random(void *,size_t);
int random_bytes(void *,size_t);
int stack_seed(uint64_t [2]);

void set_tls(uint64_t);
long runtime_call(Frame *);
int tool_begin(unsigned,const char *,const RunRequest *);
int store_name(const char *);
const char *store_snapshot(const char *);
int store_export(const char *,const char *);
int tool_export(const char *,char *);
const char *tool_path(void);
void tool_status(RunStatus *);
#define NEED_INPUT (-512)
#define WAIT_IO (-513)
long tool_read(void *,size_t);
void tool_wait(void);
long tool_input(const char *,int);
void tool_end(void);
int tool_advance(void);
void tool_exit(int);
unsigned script_budget(void);
void script_output(const char *,size_t);
int script_output_full(void);
void script_result(int);
void block_init(void);
long library_call(uint64_t,uint64_t);
void lab_init(void);
int lab_call(uint64_t action,uint64_t buffer);
unsigned home_sectors(void);
int home_transfer(unsigned,void *,unsigned,int);
uint64_t volume_bytes(void);
int volume_read(size_t,void *,size_t);
void pack_extra(void);
uint64_t application_bytes(void);
int application_read(size_t,void *,size_t);
void applications_init(void);
const ProgramInfo *application_info(unsigned);
int application_open(const char *,Image *,ProgramInfo *);
void application_close(void);
void builds_init(void);
void builds_close(void);
int builds_check(const char *,int);
int builds_publish(const char *,const char *,unsigned,const Image *,int);
int builds_open(const char *,Image *);
long builds_call(unsigned,uint64_t);
int build_transfer(unsigned,void *,unsigned,int);
int build_attached(void);
int tool_local(const char *,const char *,int);
int tool_exec(const char *,const char *);
int window_ready(void);
int window_preview(const char *,int);
int window_pending(int);
int window_open(const ProgramInfo *);
void window_close(void);
long window_call(unsigned,uint64_t,uint64_t);
void *cache_map(size_t,size_t);
void cache_release(size_t,size_t);
void trim_cache(void);
void stop_threads(void);
long thread_call(Frame *);
void wake_due(Task *);
int tool_expired(void);
int tool_cpu_tick(void);
