/* SPDX-License-Identifier: GPL-2.0-only */
#include "ui.h"

/* Three matte palettes. A single fill when a palette changes, no timers. */
void landscape(int theme) {
    static const Color surfaces[] = {0x233735,0x292d35,0x403932};
    Color *p=wall;
    int n=W*H;
    Color c=surfaces[clamp(theme,0,2)];
    __asm__ volatile("rep stosl" : "+D"(p), "+c"(n) : "a"(c) : "memory");
}
