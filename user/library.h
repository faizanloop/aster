/* SPDX-License-Identifier: GPL-2.0-only */
#pragma once
#include "apps.h"

enum { LIBRARY_FIRST = 100 };
void library_open(void);
void library_view(Rect);
void library_action(int);
void library_key(int);
int library_tick(void);
