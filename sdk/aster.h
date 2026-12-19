/* SPDX-License-Identifier: GPL-2.0-only */
#pragma once
#include <stdint.h>
#include "surface.h"
#ifdef __cplusplus
extern "C" {
#endif
/* Aster's first native console interface. Input is one ASCII argument string.
 * The runner returns a bounded buffer when app_main returns. */
int app_main(void);
const char *aster_args(void);
int aster_integer(int fallback);
void aster_text(const char *s);
void aster_uint(uint64_t value);
/* For a window-v2 program. A frame is an opaque 0x00RRGGBB pixel array.
 * The OS controls the title, borders, focus and delivery of input. */
int aster_present(const AsterFrame pixels);
int aster_event(AsterEvent *event);
int aster_wait(unsigned ticks);
#ifdef __cplusplus
}
#endif
