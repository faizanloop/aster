/* SPDX-License-Identifier: GPL-2.0-only */
#pragma once
/* Hosted C and C++ applications. Include <aster.h> and launch with preview,
   or start --window after compiling to a local Build. The separate native
   SDK in sdk/aster.h uses an explicit signed window-v2 capability. */
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <surface.h>

enum { ASTER_IDLE = 0, ASTER_SHIFT = 1, ASTER_CONTROL = 2, ASTER_ALT = 4 };
enum {
    ASTER_SMALL,
    ASTER_BODY,
    ASTER_BOLD,
    ASTER_LABEL,
    ASTER_HEADING,
    ASTER_TITLE,
    ASTER_MONO,
    ASTER_CODE
};

typedef struct AsterCanvas {
    AsterFrame pixels;
    int fd;
    uint8_t *fonts;
    size_t font_bytes;
} AsterCanvas;

static inline void aster_close(AsterCanvas *c) {
    if (!c)
        return;
    close(c->fd);
    free(c->fonts);
    free(c);
}

static inline AsterCanvas *aster_open(void) {
    int fd = open("/dev/aster", O_RDWR | O_CLOEXEC);
    if (fd < 0)
        return NULL;
    AsterCanvas *c = (AsterCanvas *)calloc(1, sizeof(AsterCanvas));
    if (!c) {
        close(fd);
        return NULL;
    }
    c->fd = fd;
    return c;
}

static inline int aster_present(const AsterCanvas *c) {
    size_t done = 0;
    while (done < sizeof(AsterFrame)) {
        ssize_t n = write(c->fd, (const char *)c->pixels + done, sizeof(AsterFrame) - done);
        if (n <= 0)
            return -1;
        done += (size_t)n;
    }
    return 0;
}

static inline int aster_next(AsterCanvas *c, AsterEvent *event) {
    size_t done = 0;
    while (done < sizeof(*event)) {
        ssize_t n = read(c->fd, (char *)event + done, sizeof(*event) - done);
        if (n <= 0)
            return -1;
        done += (size_t)n;
    }
    return event->type;
}

static inline void aster_rect(AsterCanvas *c, int x, int y, int w, int h, uint32_t rgb) {
    if (w <= 0 || h <= 0)
        return;
    int64_t right = (int64_t)x + w, bottom = (int64_t)y + h;
    if (right > ASTER_WIDTH)
        right = ASTER_WIDTH;
    if (bottom > ASTER_HEIGHT)
        bottom = ASTER_HEIGHT;
    if (x < 0)
        x = 0;
    for (int j = y < 0 ? 0 : y; j < bottom; j++)
        for (int i = x; i < right; i++)
            c->pixels[j][i] = rgb & 0xffffff;
}

static inline void aster_clear(AsterCanvas *c, uint32_t rgb) {
    aster_rect(c, 0, 0, ASTER_WIDTH, ASTER_HEIGHT, rgb);
}

static inline void aster_circle(AsterCanvas *c, int x, int y, int radius, uint32_t rgb) {
    if (radius <= 0)
        return;
    uint64_t r2 = (uint64_t)radius * radius;
    for (int j = 0; j < ASTER_HEIGHT; j++) {
        int64_t dy = (int64_t)j - y;
        uint64_t d2 = (uint64_t)(dy * dy);
        if (d2 > r2)
            continue;
        for (int i = 0; i < ASTER_WIDTH; i++) {
            int64_t dx = (int64_t)i - x;
            if ((uint64_t)(dx * dx) <= r2 - d2)
                c->pixels[j][i] = rgb & 0xffffff;
        }
    }
}

static inline int aster_load_font(AsterCanvas *c) {
    if (c->fonts)
        return 0;
    int fd = open("/lib/aster-fonts.bin", O_RDONLY | O_CLOEXEC);
    if (fd < 0)
        return -1;
    off_t len = lseek(fd, 0, SEEK_END);
    if (len < 8 * 95 * 8 || len > 1048576 || lseek(fd, 0, SEEK_SET) < 0) {
        close(fd);
        return -1;
    }
    uint8_t *data = (uint8_t *)malloc((size_t)len);
    if (!data) {
        close(fd);
        return -1;
    }
    size_t done = 0;
    while (done < (size_t)len) {
        ssize_t n = read(fd, data + done, (size_t)len - done);
        if (n <= 0) {
            free(data);
            close(fd);
            return -1;
        }
        done += (size_t)n;
    }
    close(fd);
    c->fonts = data;
    c->font_bytes = done;
    return 0;
}

static inline int aster_text(AsterCanvas *c, int x, int y, const char *text, uint32_t rgb,
                             int font) {
    if (aster_load_font(c) < 0)
        return -1;
    int64_t pen = x;
    for (; *text && pen < ASTER_WIDTH; ++text) {
        int ch = *text < 32 || *text > 126 ? '?' : *text;
        const uint8_t *g = c->fonts + ((font & 7) * 95 + ch - 32) * 8;
        uint32_t offset;
        memcpy(&offset, g, sizeof offset);
        int w = g[6], h = g[7];
        if ((size_t)offset + (w * h + 1) / 2 >= c->font_bytes)
            return -1;
        const uint8_t *data = c->fonts + offset;
        int64_t left = pen + (int8_t)g[4], top = (int64_t)y + (int8_t)g[5];
        for (int j = 0; j < h; j++) {
            if ((uint64_t)(top + j) >= ASTER_HEIGHT)
                continue;
            for (int i = 0; i < w; i++) {
                if ((uint64_t)(left + i) >= ASTER_WIDTH)
                    continue;
                int bit = j * w + i, pair = data[1 + bit / 2];
                unsigned a = (bit & 1 ? pair & 15 : pair >> 4) * 17, u = 256 - a;
                uint32_t *p = &c->pixels[top + j][left + i];
                if (a == 255)
                    *p = rgb & 0xffffff;
                else if (a)
                    *p = (((*p & 0xff00ff) * u + (rgb & 0xff00ff) * a) & 0xff00ff00) >> 8 |
                         (((*p & 0xff00) * u + (rgb & 0xff00) * a) & 0xff0000) >> 8;
            }
        }
        pen += *data;
    }
    return (int)pen;
}
