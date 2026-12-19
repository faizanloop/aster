/* SPDX-License-Identifier: GPL-2.0-only */
#include "ui.h"

/* A cached landscape in three colourways. Height coordinates are in
 * 1/1024 of the display. Smoothstep joins the silhouettes without floats. */
typedef struct { Color sky, glow, sun, far, mid, front, shade; } Palette;
static const Palette palettes[] = {
    {0x233735,0x82c9b0,0xffefd0,0x4a9186,0x216761,0x114444,0x081f25},
    {0x292d35,0xaab8db,0xf2f6ff,0x6577a3,0x434d77,0x283154,0x10182c},
    {0x403932,0xffbc86,0xffebbe,0xc17a54,0x904d39,0x603432,0x261e28}
};

void landscape(int theme) {
    static const int ridge[3][9] = {
        {365,405,533,498,450,485,536,421,305},
        {466,523,588,635,591,535,560,522,458},
        {585,620,702,740,715,650,630,682,655}
    };
    const Palette *p = &palettes[clamp(theme,0,2)];
    if (W <= 0 || H <= 0 || W > MAX_W || H > MAX_H)
        return;
    int radius = H / 11;
    for (int x = 0; x < W; ++x) {
        int u = x * 2048 / W, i = u >> 8, t = u & 255;
        int s = t * t * (768 - 2 * t) >> 16;
        int edge[3];
        for (int k = 0; k < 3; ++k)
            edge[k] = (ridge[k][i] * (256 - s) + ridge[k][i+1] * s) * H >> 16;
        int dx = x - W * 3 / 4;
        for (int y = 0; y < H; ++y) {
            int v = y * 1024 / H, dy = y - H * 33 / 100;
            Color c;
            if (4*y >= edge[2])
                c = mix(p->front, p->shade, clamp((v-580)*3/5,0,255));
            else if (4*y >= edge[1])
                c = mix(p->mid, p->front, (4*y-edge[1])*200/H);
            else if (4*y >= edge[0])
                c = mix(p->far, p->mid, (4*y-edge[0])*180/H);
            else {
                int d = dx*dx + dy*dy;
                c = mix(p->sky, p->glow, clamp((v-128)*3/4,0,255));
                if (radius && d < 9*radius*radius) {
                    int halo = 55 - d*55/(9*radius*radius);
                    c = mix(c, p->sun, halo);
                    c = mix(c, p->sun, clamp(128+(radius*radius-d)*128/radius,0,255));
                }
            }
            wall[y*W+x] = c;
        }
    }
}
