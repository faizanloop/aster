/* SPDX-License-Identifier: GPL-2.0-only */
#include "aster.h"
int app_main(void) {
    const char *name = aster_args();
    aster_text("Hello, ");
    aster_text(*name ? name : "Aster");
    aster_text("! From C.");
    return 0;
}
