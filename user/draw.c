/* SPDX-License-Identifier: GPL-2.0-only */
#include "ui.h"
Color pixels[MAX_W * MAX_H], wall[MAX_W * MAX_H];
int W, H;
Rect clip;
extern const unsigned char font_atlas[];
typedef struct {
    uint32_t offset;
    int8_t x, y, w, h;
} Glyph;
static const Glyph *glyph(int f, unsigned char c) {
    if (c < 32 || c > 126)
        c = '?';
    return (const Glyph *)font_atlas + f * 95 + c - 32;
}
int advance(int f, char c) {
    return font_atlas[glyph(f, c)->offset];
}
int width(int f, const char *s) {
    int n = 0;
    while (*s)
        n += advance(f, *s++);
    return n;
}
void text(int x, int y, int f, Color color, const char *s) {
    while (*s && x < clip.x + clip.w) {
        const Glyph *g = glyph(f, *s++);
        const uint8_t *data = font_atlas + g->offset;
        int ix = 0;
        for (int j = 0; j < g->h; j++)
            for (int i = 0; i < g->w; i++, ix++) {
                uint8_t alpha = data[1 + ix / 2];
                int v = (ix & 1) ? alpha & 15 : alpha >> 4;
                if (v)
                    dot(x + i + g->x, y + j + g->y, color, v * 17);
            }
        x += data[0];
    }
}
void centered(int x, int y, int f, Color col, const char *s) {
    text(x - width(f, s) / 2, y, f, col, s);
}
void right(int x, int y, int f, Color col, const char *s) {
    text(x - width(f, s), y, f, col, s);
}
void fill(Rect b, Color c) {
    int x0 = max(clip.x, b.x), x1 = min(clip.x + clip.w, b.x + b.w);
    if (x0 >= x1)
        return;
    for (int y = max(b.y, clip.y); y < min(b.y + b.h, clip.y + clip.h); y++) {
        Color *p = pixels + y * W + x0;
        int count = x1 - x0;
        __asm__ volatile("rep stosl" : "+D"(p), "+c"(count) : "a"(c) : "memory");
    }
}
static int sq(int n) {
    return n * n;
}
static void panel(Rect b, int r, Color c, Color end, int alpha) {
    if (b.w < 1 || b.h < 1)
        return;
    r = min(r, min(b.w, b.h) / 2);
    int x0 = max(b.x, clip.x), x1 = min(b.x + b.w, clip.x + clip.w);
    if (x0 >= x1)
        return;
    int y0 = max(clip.y, b.y), y1 = min(clip.y + clip.h, b.y + b.h);
    for (int y = y0; y < y1; y++) {
        int edge = min(y - b.y, b.y + b.h - 1 - y);
        Color row = c == end ? c : mix(c, end, (y - b.y) * 255 / max(1, b.h - 1));
        int l = edge < r ? r : 0;
        int a = max(x0, b.x + l), z = min(x1, b.x + b.w - l);
        if (z > a) {
            Color *p = pixels + y * W + a;
            int n = z - a;
            if (alpha == 255)
                __asm__ volatile("rep stosl" : "+D"(p), "+c"(n) : "a"(row) : "memory");
            else
                for (int i = 0; i < n; i++)
                    p[i] = mix(p[i], row, alpha);
        }
        if (l) {
            for (int i = 0; i < r; i++) {
                int d = sq(2 * r - 2 * edge - 1) + sq(2 * r - 2 * i - 1);
                int aa = clamp(128 + (4 * r * r - d) * 32 / r, 0, 255);
                if (aa) {
                    dot(b.x + i, y, row, aa * alpha / 255);
                    dot(b.x + b.w - 1 - i, y, row, aa * alpha / 255);
                }
            }
        }
    }
}
void roundbox(Rect b, int r, Color c, int a) {
    panel(b, r, c, c, a);
}
void gradient(Rect b, int r, Color c, Color e) {
    panel(b, r, c, e, 255);
}
void shadow(Rect b, int r, int amount) {
    /* Paint only the exposed shadow; window interiors are opaque. */
    roundbox(box(b.x - 3, b.y + 3, 9, b.h + 4), 3, 0x0b1416, amount);
    roundbox(box(b.x + b.w - 6, b.y + 3, 9, b.h + 4), 3, 0x0b1416, amount);
    roundbox(box(b.x + 4, b.y + b.h - 3, b.w - 8, 11), min(r, 5), 0x0b1416, amount);
}
void disk(int x, int y, int r, Color c) {
    roundbox(box(x - r, y - r, 2 * r, 2 * r), r, c, 255);
}
void line(int x1, int y1, int x2, int y2, int weight, Color c) {
    int dx = x2 - x1, dy = y2 - y1;
    int len = dx * dx + dy * dy;
    int radius = (weight + 2) / 2;
    for (int y = min(y1, y2) - radius; y <= max(y1, y2) + radius; y++)
        for (int x = min(x1, x2) - radius; x <= max(x1, x2) + radius; x++) {
            int d = (x - x1) * dx + (y - y1) * dy;
            int k = len ? clamp((int)((int64_t)d * 256 / len), 0, 256) : 0;
            int px = (x - x1) * 16 - dx * k / 16, py = (y - y1) * 16 - dy * k / 16;
            int diff = sq(weight * 8) - px * px - py * py;
            int a = clamp(128 + diff / max(weight, 1), 0, 255);
            if (a)
                dot(x, y, c, a);
        }
}
void symbol(int x, int y, int radius, Color c) {
    static const int u[8] = {0, 71, 100, 71, 0, -71, -100, -71},
                     v[8] = {-100, -71, 0, 71, 100, 71, 0, -71};
    int pen = max(2, radius * 27 / 100);
    for (int i = 0; i < 8; i++)
        line(x + u[i] * radius / 310, y + v[i] * radius / 310, x + u[i] * radius / 112,
             y + v[i] * radius / 112, pen, c);
}
void icon(int app, int x, int y, int s) {
    int cx = x + s / 2, cy = y + s / 2, r = s / 4;
    int p = max(2, s / 14);
    Color white = 0xffffff;
    switch (app) {
    case WELCOME:
        gradient(box(x, y, s, s), r, 0x6c9889, 0x2d5e55);
        symbol(cx, cy, s * 36 / 100, white);
        break;
    case FILES:
        gradient(box(x + 1, y + s / 8, s / 2, s / 2), s / 10, 0xdfc28c, 0x9f7950);
        roundbox(box(x, y + s / 5, s, s * 66 / 100), s / 9, 0xa38358, 255);
        roundbox(box(x + p, y + s / 4, s - p * 2, s / 2), s / 12, 0xf9e9c9, 255);
        gradient(box(x, y + s / 3, s, s * 57 / 100), s / 9, 0xd7ba83, 0xac8958);
        break;
    case NOTES:
        gradient(box(x, y, s, s), r, 0x7b9f92, 0x3c6257);
        roundbox(box(x + s / 5, y + s / 6, s * 3 / 5, s * 2 / 3), s / 9, white, 250);
        for (int i = 0; i < 3; i++)
            fill(box(x + s * 3 / 10, y + s / 3 + i * s / 8, i == 2 ? s / 4 : s * 2 / 5,
                     max(1, s / 22)),
                 0x3d685c);
        break;
    case TERM:
        gradient(box(x, y, s, s), r, 0x667879, 0x38494d);
        gradient(box(x + 1, y + 1, s - 2, s - 2), r - 1, 0x314145, 0x182629);
        line(x + s / 4, y + s / 3, x + s * 4 / 10, cy, p, 0xebf4ff);
        line(x + s * 4 / 10, cy, x + s / 4, y + s * 2 / 3, p, 0xebf4ff);
        line(cx, y + s * 2 / 3, x + s * 7 / 10, y + s * 2 / 3, p, 0xb4decc);
        break;
    case CALC:
        gradient(box(x, y, s, s), r, 0xbb8e82, 0x82544e);
        roundbox(box(x + s / 5, y + s / 6, s * 3 / 5, s / 5), s / 12, white, 245);
        for (int i = 0; i < 3; i++)
            for (int j = 0; j < 2; j++)
                disk(x + s * (3 + i * 2) / 10, y + s * (11 + 4 * j) / 20, max(1, s / 15), white);
        break;
    case MONITOR:
        gradient(box(x, y, s, s), r, 0x8a9aaf, 0x4a5a76);
        line(x + s / 7, cy, x + s / 3, cy, p, white);
        line(x + s / 3, cy, x + s * 42 / 100, y + s / 4, p, white);
        line(x + s * 42 / 100, y + s / 4, x + s * 57 / 100, y + s * 3 / 4, p, white);
        line(x + s * 57 / 100, y + s * 3 / 4, x + s * 2 / 3, cy, p, white);
        line(x + s * 2 / 3, cy, x + s * 86 / 100, cy, p, white);
        break;
    case READER:
        roundbox(box(x,y,s,s),r,0x405c52,255);
        roundbox(box(x+s/5,y+s/6,s*3/5,s*2/3),max(1,s/12),0xd6ebdf,255);
        for(int j=0;j<3;j++)
            fill(box(x+s*3/10,y+s*(7+j*3)/24,j==2?s/4:s*2/5,max(1,s/24)),0x405c52);
        break;
    case SETTINGS:
        gradient(box(x, y, s, s), r, 0xcfdbd2, 0x82998d);
        symbol(cx, cy, s * 38 / 100, 0x3f584e);
        disk(cx, cy, s * 28 / 100, 0x3f584e);
        disk(cx, cy, s * 17 / 100, 0xf3f7ff);
        disk(cx, cy, s / 10, 0x445e53);
        break;
    }
}
void cursor(int x, int y) {
    /* Pointer raster is independent of wallpaper resolution. */
    static const char *rows[] = {"X",
                                 "XX",
                                 "X.X",
                                 "X..X",
                                 "X...X",
                                 "X....X",
                                 "X.....X",
                                 "X......X",
                                 "X.......X",
                                 "X........X",
                                 "X.........X",
                                 "X..........X",
                                 "X...........X",
                                 "X.......XXXXXX",
                                 "X....X..X",
                                 "X...XX...X",
                                 "X..X  X..X",
                                 "X.X   X...X",
                                 "XX     X..X",
                                 "X      X...X",
                                 "        X.XX",
                                 "        XX",
                                 0};
    for (int j = 0; rows[j]; j++)
        for (int i = 0; rows[j][i]; i++)
            if (rows[j][i] != ' ')
                dot(x + i + 1, y + j + 1, 0, 85);
    for (int j = 0; rows[j]; j++)
        for (int i = 0; rows[j][i]; i++)
            if (rows[j][i] != ' ')
                dot(x + i, y + j, rows[j][i] == 'X' ? 0x101827 : 0xffffff, 255);
}
void update(Rect r) {
    os(SYS_BLIT, pixels, &r);
}
