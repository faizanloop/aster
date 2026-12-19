/* SPDX-License-Identifier: GPL-2.0-only */
#include "api.h"
#include "../sdk/aster.h"
static char args[FILE_LEN], reply[REPLY_LEN];
static int used;

const char *aster_args(void) {
    return args;
}
int aster_integer(int fallback) {
    if (!args[0])
        return fallback;
    int n = 0;
    for (const char *p = args; *p; p++) {
        if (*p < '0' || *p > '9' || n > 99999999)
            return -1;
        n = 10 * n + (*p - '0');
    }
    return n;
}
void aster_text(const char *s) {
    while (*s && used < REPLY_LEN - 1)
        reply[used++] = *s++;
}
void aster_uint(uint64_t value) {
    char s[32];
    fmt(s, sizeof s, "%l", value);
    aster_text(s);
}
int aster_present(const AsterFrame pixels){return os(SYS_APP_PAINT,pixels,0);}
int aster_event(AsterEvent *event){return os(SYS_APP_EVENT,event,0);}
int aster_wait(unsigned ticks){return os(SYS_WAIT,ticks,0);}
void _start(void) {
    if (os(SYS_LIST, 0, 0) != ERR_ACCESS || os(SYS_SCRIPT_RUN, 0, 0) != ERR_ACCESS ||
        os(SYS_WRITE, 0, 0) != ERR_ACCESS || os(SYS_READ, 0, 0) != ERR_ACCESS ||
        os(SYS_POLL, 0, 0) != ERR_ACCESS || os(SYS_SCRIPT_IN, args, 0) < 0)
        os(SYS_EXIT, 0, 1);
    int status = app_main();
    os(SYS_EXIT, reply, status);
    for (;;) {
    }
}
