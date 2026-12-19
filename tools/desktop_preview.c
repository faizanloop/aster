/* SPDX-License-Identifier: GPL-2.0-only */
/* Host-only visual fixture. No event loop, guest calls or disk access. */
#define _start aster_guest_start
#include "../user/desktop.c"
#undef _start
extern long write(int, const void *, unsigned long);

int main(int argc, char **argv) {
    if (argc != 2 || argv[1][0] < '0' || argv[1][0] > '3' || argv[1][1])
        return 2;
    W = 1280;
    H = 720;
    clip = box(0,0,W,H);
    int show_launcher = argv[1][0] == '3';
    scene = show_launcher ? 1 : argv[1][0] - '0';
    dark = scene == 1;
    select_theme();
    system_info.store = STORED;
    system_info.date = (Date){.month=12,.day=19,.hour=9,.minute=41};
    win[WELCOME].bounds = box(W*9/100, (H-358)/2-33, 428, 358);
    win[WELCOME].opened = 1;
    order[0] = WELCOME;
    visible = 1;
    landscape(scene);
    memcpy(pixels,wall,W*H*4);
    window(WELCOME);
    topbar();
    dock();
    if (show_launcher) {
        menu = 1;
        scope = SEARCH_APPS;
        selected = 2;
        launcher();
    }
    for (int y=0; y<H; ++y)
        if (write(1, pixels+y*W, W*4) != W*4)
            return 1;
    return 0;
}
