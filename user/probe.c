/* SPDX-License-Identifier: GPL-2.0-only */
#include "api.h"
/* Regression test for two kernel boundaries. It must fault on the final read. */
void _start(void) {
    if (os(SYS_INFO, 0x100000, 0) != ERR_POINTER || os(SYS_UNLINK, 0, 0) != ERR_ACCESS)
        os(SYS_EXIT, 1, 0);
    if (os(SYS_LIST, 0, 0) != ERR_ACCESS || os(SYS_READY, 0, 0) != ERR_ACCESS ||
        os(SYS_MESSAGE, 0, 0) != ERR_ACCESS || os(SYS_EXEC, WORKER, 0) != ERR_ACCESS ||
        os(SYS_CALC_KEY, 0, 0) != ERR_ACCESS || os(SYS_CALC_READ, 0, 0) != ERR_ACCESS ||
        os(SYS_CALC_RENDER, 0, 0) != ERR_ACCESS || os(SYS_CALC_STATE, 0, 0) != ERR_ACCESS ||
        os(SYS_NOTE_REPLY, 0, 0) != ERR_ACCESS || os(SYS_NOTE_START, 0, 0) != ERR_ACCESS ||
        os(SYS_SCRIPT_RUN, 0, 0) != ERR_ACCESS || os(SYS_SAFE_SAVE, 0, 0) != ERR_ACCESS ||
        os(SYS_COUNT, 0, 0) != ERR_ACCESS)
        os(SYS_EXIT, 2, 0);
    volatile uint8_t x = *(volatile uint8_t *)0x100000;
    os(SYS_EXIT, x, 0);
    for (;;) {
    }
}
