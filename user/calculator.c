/* SPDX-License-Identifier: GPL-2.0-only */
#include "api.h"

/* The desktop owns the window. Arithmetic, state and display formatting
 * live in a separate unprivileged process. */
static uint8_t too_long;
static char number[24] = "0", pending_op;
static long accumulator;
static int replace = 1, error;
static long read_number(void) {
    int neg = number[0] == '-';
    long v = 0, scale = 1000;
    for (int i = neg; number[i]; i++) {
        if (number[i] == '.') {
            for (i++; number[i]; i++) {
                scale /= 10;
                v += (number[i] - '0') * scale;
            }
            break;
        }
        v = v * 10 + (number[i] - '0') * 1000;
    }
    return neg ? -v : v;
}
static void show_number(long v) {
    if (v > 999999999 || v < -999999999) {
        error = 1;
        copy(number, "Limit", 24);
        return;
    }
    long n = v < 0 ? -v : v;
    fmt(number, 24, "%s%d.%03d", v < 0 ? "-" : "", (int)(n / 1000), (int)(n % 1000));
    int i = strlen(number);
    while (i > 0 && number[i - 1] == '0')
        number[--i] = 0;
    if (i && number[i - 1] == '.')
        number[--i] = 0;
}
static void calc_key(int k) {
    if (k == 'c' || k == 'C' || k == 27) {
        pending_op = error = 0;
        replace = 1;
        accumulator = 0;
        copy(number, "0", 24);
        return;
    }
    if (error)
        calc_key('c');
    int n = strlen(number);
    if (k == 8) {
        if (replace)
            return;
        if (n <= 1 || (n == 2 && number[0] == '-'))
            copy(number, "0", 24);
        else
            number[n - 1] = 0;
        return;
    }
    if (k == '~') {
        show_number(-read_number());
        return;
    }
    if ((k >= '0' && k <= '9') || k == '.') {
        if (replace) {
            replace = 0;
            copy(number, "0", 24);
            n = 1;
        }
        int sep = -1;
        for (int i = 0; i < n; i++)
            if (number[i] == '.')
                sep = i;
        if (k == '.' && sep >= 0)
            return;
        if (sep >= 0 && n - sep > 3)
            return;
        if (k != '.' && !strcmp(number, "0"))
            n = 0;
        if (k != '.' && sep < 0 && n - (number[0] == '-') >= 6) {
            too_long = 1;
            return;
        }
        number[n] = k;
        number[n + 1] = 0;
        return;
    }
    if (k == 10)
        k = '=';
    if (k != '+' && k != '-' && k != '*' && k != '/' && k != '=')
        return;
    long v = read_number();
    if (pending_op && !replace) {
        if (pending_op == '+')
            v = accumulator + v;
        else if (pending_op == '-')
            v = accumulator - v;
        else if (pending_op == '*')
            v = accumulator * v / 1000;
        else if (!v) {
            copy(number, "Undefined", 24);
            error = 1;
            pending_op = 0;
            return;
        } else
            v = accumulator * 1000 / v;
    }
    show_number(v);
    accumulator = v;
    pending_op = k == '=' ? 0 : k;
    replace = 1;
}

void _start(void) {
    /* Before accepting input, check that unrelated interfaces are denied.
     * If a permission regresses, the normal arithmetic test must fail. */
    const int forbidden[] = {SYS_LIST,    SYS_READ,       SYS_WRITE,   SYS_UNLINK, SYS_MESSAGE,
                             SYS_RECEIVE, SYS_POLL,       SYS_BLIT,    SYS_INFO,   SYS_EXEC,
                             SYS_RENAME,  SYS_CALC_STATE, SYS_CALC_KEY};
    for (size_t i = 0; i < sizeof forbidden / sizeof *forbidden; i++) {
        if (os(forbidden[i], 0, 0) != ERR_ACCESS) {
            const CalcView stopped = {.display = "Blocked"};
            os(SYS_CALC_RENDER, &stopped, 0);
            for (;;)
                wait_ticks(HZ);
        }
    }
    for (;;) {
        int key = os(SYS_CALC_READ, 0, 0);
        if (key <= 0) {
            wait_ticks(HZ);
            continue;
        }
        too_long = 0;
        calc_key(key);
        CalcView v = {.op = pending_op, .too_long = too_long};
        copy(v.display, number, sizeof v.display);
        os(SYS_CALC_RENDER, &v, 0);
    }
}
