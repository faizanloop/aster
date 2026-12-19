/* SPDX-License-Identifier: GPL-2.0-only */
#pragma once
#include "api.h"
typedef uint32_t Color;
enum { SMALL, BODY, BOLD, LABEL, HEADING, TITLE, MONO, CODE };
enum { WELCOME, FILES, NOTES, TERM, CALC, MONITOR, SETTINGS, READER, APPS };
extern Color pixels[MAX_W * MAX_H], wall[MAX_W * MAX_H];
extern int W, H;
extern Info system_info;
extern Rect clip;
void landscape(int theme);
static inline int inside(Rect b, int x, int y) {
    return x >= b.x && x < b.x + b.w && y >= b.y && y < b.y + b.h;
}
static inline Rect box(int x, int y, int w, int h) {
    return (Rect){x, y, w, h};
}
static inline Color mix(Color a, Color b, unsigned t) {
    if (t >= 255)
        return b;
    unsigned u = 256 - t;
    return (((a & 0xff00ff) * u + (b & 0xff00ff) * t) & 0xff00ff00) >> 8 |
           (((a & 0xff00) * u + (b & 0xff00) * t) & 0xff0000) >> 8;
}
static inline void dot(int x, int y, Color c, int alpha) {
    if (!inside(clip, x, y))
        return;
    Color *p = pixels + y * W + x;
    *p = mix(*p, c, alpha);
}
void fill(Rect, Color);
void roundbox(Rect, int, Color, int);
void gradient(Rect, int, Color, Color);
void shadow(Rect, int, int);
void disk(int, int, int, Color);
void line(int, int, int, int, int, Color);
void symbol(int, int, int, Color);
void icon(int, int, int, int);
void text(int, int, int, Color, const char *);
int width(int, const char *);
int advance(int, char);
void centered(int, int, int, Color, const char *);
void right(int, int, int, Color, const char *);
void cursor(int, int);
void update(Rect);
