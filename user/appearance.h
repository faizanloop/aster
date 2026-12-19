/* SPDX-License-Identifier: GPL-2.0-only */
#pragma once
#include "apps.h"

static const Theme appearance_colors[2][2] = {
    {
        {0xf1f3ef, 0xfafbf8, 0x1a2828, 0x4e605b, 0xcdd6ce, 0xe2ebe4, 0x17594c, 0xd9ebe1},
        {0x141f23, 0x1b282c, 0xebf1ed, 0xa7b8b3, 0x36494a, 0x25393a, 0x9ed3bd, 0x263e39},
    },
    {
        {0xffffff, 0xf8fbf9, 0x0c1713, 0x35423d, 0x63766b, 0xdbe4df, 0x096040, 0xe0efe7},
        {0x101512, 0x141e1a, 0xf4fff8, 0xcadccf, 0x83998c, 0x293a31, 0xa8f0c8, 0x243b2f},
    },
};

typedef struct {
    int action, arg;
} AppearanceCommand;

static inline AppearanceCommand appearance_shortcut(int key, int mods, int background, int high) {
    if (!(mods & (CONTROL | ALT))) {
        switch (key) {
        case K_LEFT:
            return (AppearanceCommand){PALETTE, (background + 2) % 3};
        case K_RIGHT:
            return (AppearanceCommand){PALETTE, (background + 1) % 3};
        case '1':
        case '2':
        case '3':
            return (AppearanceCommand){PALETTE, key - '1'};
        case '0':
            return (AppearanceCommand){PALETTE, -1};
        case 'l':
        case 'L':
            return (AppearanceCommand){LIGHTDARK, 0};
        case 'd':
        case 'D':
            return (AppearanceCommand){LIGHTDARK, 1};
        case 'c':
        case 'C':
            return (AppearanceCommand){CONTRAST, !high};
        case 'j':
        case 'J':
            return (AppearanceCommand){JOURNAL_TOGGLE, 0};
        }
    }
    return (AppearanceCommand){NONE, 0};
}
