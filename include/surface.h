/* SPDX-License-Identifier: GPL-2.0-only */
#pragma once
#include <stdint.h>
#define ASTER_SDK_VERSION 2
#define ASTER_WIDTH 480
#define ASTER_HEIGHT 272
enum { ASTER_KEY=1, ASTER_CLICK=2 };
enum { ASTER_LEFT=128, ASTER_RIGHT, ASTER_UP, ASTER_DOWN };
typedef struct { int type,key,modifiers,x,y; } AsterEvent;
typedef uint32_t AsterFrame[ASTER_HEIGHT][ASTER_WIDTH];
