/* SPDX-License-Identifier: GPL-2.0-only */
/* Reader's optional read-only image and silent video library. The guest
   consumes fixed-size RGB565 frames, never a codec or a host file path. */
#include "library.h"

enum { MAX_ITEMS = 32, MAX_WIDTH = 640, MAX_HEIGHT = 360, MAX_FRAMES = 7200 };
enum { LIST = LIBRARY_FIRST, TOGGLE, REWIND, FORWARD, ITEM };
typedef struct {
    char name[40];
    uint32_t w, h, frames, fps, offset, length;
} Item;
typedef struct {
    char magic[8];
    uint32_t count;
    uint8_t reserved[500];
    Item items[MAX_ITEMS];
} Index;
_Static_assert(sizeof(Item) == 64 && sizeof(Index) == 2560, "ASTMED01 disk layout");

static Index catalog;
static uint16_t frame[MAX_WIDTH * MAX_HEIGHT];
static int selected, first, opened, playing, position;
static uint64_t started;
static int initial;
static const char *error;

static int valid_index(const Index *index, uint64_t bytes) {
    if (memcmp(index->magic, "ASTMED01", 8) || !index->count || index->count > MAX_ITEMS ||
        bytes < sizeof(Index) || bytes > (1UL << 30) || bytes % 512)
        return 0;
    uint64_t end = sizeof(Index);
    for (unsigned i = 0; i < index->count; ++i) {
        const Item *p = &index->items[i];
        if (!p->name[0] || p->name[39] || !strcmp(p->name, ".") || !strcmp(p->name, ".."))
            return 0;
        int nul = 0;
        for (unsigned k = 0; k < sizeof p->name; ++k) {
            unsigned char c = p->name[k];
            if (!c) nul = 1;
            else if (nul || c < 32 || c > 126 || c == '/' || c == '\\') return 0;
        }
        for (unsigned j = 0; j < i; ++j)
            if (!strcmp(p->name, index->items[j].name)) return 0;
        if (!p->w || p->w > MAX_WIDTH || !p->h || p->h > MAX_HEIGHT ||
            !p->frames || p->frames > MAX_FRAMES || p->fps > 24 ||
            (p->frames == 1) != (p->fps == 0) || p->offset != end ||
            p->length != 2UL * p->w * p->h * p->frames)
            return 0;
        end += p->length;
        if (end > bytes) return 0;
    }
    return bytes - end < 512;
}

static int read_span(unsigned offset, void *dst, unsigned length) {
    uint8_t *out = dst;
    while (length) {
        unsigned n = length < LIBRARY_CHUNK ? length : LIBRARY_CHUNK;
        LibraryRead request = {offset, n};
        if (os(SYS_LIBRARY, &request, out) != n) return 0;
        offset += n;
        out += n;
        length -= n;
    }
    return 1;
}

void library_open(void) {
    selected = first = opened = playing = 0;
    error = NULL;
    long size = os(SYS_LIBRARY, 0, 0);
    if (size <= 0) error = "No library attached";
    else if (!read_span(0, &catalog, sizeof catalog) || !valid_index(&catalog, size))
        error = "Unable to read this library";
}

static int show_frame(int at) {
    const Item *p = catalog.items + selected;
    unsigned stride = 2 * p->w * p->h;
    position = clamp(at, 0, (int)p->frames - 1);
    if (!read_span(p->offset + stride * position, frame, stride)) {
        playing = opened = 0;
        error = "Unable to read this frame";
        return 0;
    }
    return 1;
}

static void start(void) {
    started = system_info.ticks;
    initial = position;
    playing = 1;
}

void library_action(int action) {
    if (error) return;
    if (action >= ITEM && action < ITEM + (int)catalog.count) {
        selected = action - ITEM;
        playing = 0;
        opened = show_frame(0);
        if (opened && catalog.items[selected].fps) start();
    } else if (action == LIST) {
        playing = opened = 0;
    } else if (action == TOGGLE) library_key(' ');
    else if (action == REWIND) library_key(K_LEFT);
    else if (action == FORWARD) library_key(K_RIGHT);
}

void library_key(int key) {
    if (key == 27 && !opened) { reader_action(0); return; }
    if (error) return;
    if (!opened) {
        int n = (int)catalog.count;
        if (key == 10 || key == 13) library_action(ITEM + selected);
        else if (key == K_HOME) selected = 0;
        else if (key == K_END) selected = n - 1;
        else if (key == K_DOWN || key == K_PGDN) selected = min(n - 1, selected + (key == K_DOWN ? 1 : 6));
        else if (key == K_UP || key == K_PGUP) selected = max(0, selected - (key == K_UP ? 1 : 6));
        return;
    }
    if (key == 27) { library_action(LIST); return; }
    const Item *p = catalog.items + selected;
    if (!p->fps) return;
    int last = (int)p->frames - 1;
    if (key == ' ' || key == 10 || key == 13) {
        if (playing) playing = 0;
        else if (position != last || show_frame(0)) start();
    } else if (key == K_LEFT || key == K_RIGHT || key == K_HOME || key == K_END) {
        int step = (int)p->fps;
        int at = key == K_HOME ? 0 : key == K_END ? last : position + (key == K_LEFT ? -step : step);
        if (show_frame(at) && playing) {
            if (position == last) playing = 0;
            else start();
        }
    }
}

int library_tick(void) {
    if (!playing) return 0;
    if (!win[READER].shown) { playing = 0; return 0; }
    const Item *p = catalog.items + selected;
    /* Skip late frames on slower emulators. Never queue a backlog of reads. */
    uint64_t next = initial + (system_info.ticks - started) * p->fps / HZ;
    if (next >= p->frames) {
        playing = 0;
        if (position != (int)p->frames - 1) show_frame(p->frames - 1);
    } else if (next != (unsigned)position) show_frame((int)next);
    else return 0;
    return 1;
}

static void draw_frame(Rect r, const Item *p) {
    fill(r, 0x101819);
    if (r.w < 1 || r.h < 1) return;
    int w = max(1, min(r.w, r.h * p->w / p->h));
    int h = max(1, min(r.h, r.w * p->h / p->w));
    int x = r.x + (r.w - w) / 2, y = r.y + (r.h - h) / 2;
    for (int j = 0; j < h; ++j) {
        const uint16_t *row = frame + (j * p->h / h) * p->w;
        for (int i = 0; i < w; ++i) {
            unsigned c = row[i * p->w / w];
            unsigned r8 = (c >> 11) * 255 / 31, g8 = ((c >> 5) & 63) * 255 / 63, b8 = (c & 31) * 255 / 31;
            dot(x + i, y + j, r8 << 16 | g8 << 8 | b8, 255);
        }
    }
}

static void name_label(int x, int y, int space, const char *name) {
    char label[44];
    copy(label, name, sizeof label);
    if (width(BOLD, label) > space) {
        int n = strlen(label);
        while (n && width(BOLD, label) + width(BOLD, "...") > space) label[--n] = 0;
        copy(label + n, "...", 4);
    }
    text(x, y, BOLD, ui.ink, label);
}

void library_view(Rect r) {
    int x = r.x, y = r.y, w = r.w, bottom = r.y + r.h;
    if (error) {
        text(x, y + 12, HEADING, ui.ink, error);
        text(x, y + 57, BODY, ui.ink, "Import pictures and clips on the host.");
        text(x, y + 88, MONO, ui.muted, "tools/media.py create Library.disk ...");
        text(x, y + 116, MONO, ui.muted, "tools/run.py --library Library.disk");
        return;
    }
    char label[70];
    if (!opened) {
        text(x, y + 5, BOLD, ui.ink, "Media library");
        fmt(label, sizeof label, "%u %s  /  Read only", catalog.count, catalog.count == 1 ? "item" : "items");
        right(x + w, y + 6, SMALL, ui.muted, label);
        int rows = max(1, (r.h - 62) / 36);
        first = clamp(first, 0, max(0, (int)catalog.count - rows));
        first = clamp(first, max(0, selected - rows + 1), selected);
        for (int j = first; j < (int)catalog.count && j < first + rows; ++j) {
            const Item *p = catalog.items + j;
            Rect row = box(x, y + 33 + (j - first) * 36, w, 34);
            int hot = hit(row, READER_PAGE, ITEM + j);
            fill(row, j == selected ? ui.gentle : hot ? ui.hover : ui.card);
            if (j == selected) fill(box(x, row.y, 3, row.h), ui.accent);
            if (p->fps) fmt(label, sizeof label, "Video  %u:%02u", p->frames/p->fps/60, p->frames/p->fps%60);
            else fmt(label, sizeof label, "Image  %u x %u", p->w, p->h);
            name_label(x + 12, row.y + 9, w - width(SMALL, label) - 36, p->name);
            right(x + w - 12, row.y + 10, SMALL, ui.muted, label);
        }
        text(x, bottom - 18, SMALL, ui.muted, "Up / Down select    Enter open    Esc return");
        return;
    }

    const Item *p = catalog.items + selected;
    button(box(x, y, 74, 28), "Library", READER_PAGE, LIST, 0);
    fmt(label, sizeof label, "%u x %u", p->w, p->h);
    name_label(x + 86, y + 7, w - width(SMALL, label) - 100, p->name);
    right(x + w, y + 8, SMALL, ui.muted, label);
    draw_frame(box(x, y + 36, w, r.h - (p->fps ? 110 : 40)), p);
    if (!p->fps) return;
    int bar = bottom - 66;
    fill(box(x, bar, w, 4), ui.border);
    fill(box(x, bar, w * (position + 1) / p->frames, 4), ui.accent);
    button(box(x, bar + 10, 72, 28), playing ? "Pause" : "Play", READER_PAGE, TOGGLE, 1);
    button(box(x + 80, bar + 10, 50, 28), "-1 s", READER_PAGE, REWIND, 0);
    button(box(x + 138, bar + 10, 50, 28), "+1 s", READER_PAGE, FORWARD, 0);
    fmt(label, sizeof label, "%d / %u frames", position + 1, p->frames);
    right(x + w, bar + 17, SMALL, ui.ink, label);
    text(x, bottom - 18, SMALL, ui.muted, "Space play / pause    Arrows seek    Esc library    Silent video");
}
