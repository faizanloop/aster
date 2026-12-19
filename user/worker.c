/* SPDX-License-Identifier: GPL-2.0-only */
#include "api.h"
/* A separate CPU-bound program. No yields, so the scheduler must preempt it. */
void _start(void) {
    int count = 1;
    for (int n = 3; n < 1000000; n += 2) {
        int i = 3;
        for (; i * i <= n; i += 2)
            if (n % i == 0)
                break;
        if (i * i > n)
            count++;
    }
    os(SYS_EXIT, count, 0);
    for (;;) {
    }
}
