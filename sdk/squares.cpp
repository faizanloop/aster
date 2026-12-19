/* SPDX-License-Identifier: GPL-2.0-only */
#include "aster.h"
template <class T> static T square(T n) {
    return n * n;
}
int app_main() {
    int n = aster_integer(5);
    if (n < 1 || n > 10000) {
        aster_text("Use app cpp with a number from 1 to 10000");
        return 1;
    }
    uint64_t total = 0;
    for (int i = 1; i <= n; i++)
        total += square<uint64_t>(i);
    aster_text("C++ sum of squares = ");
    aster_uint(total);
    return 0;
}
