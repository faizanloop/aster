/* SPDX-License-Identifier: GPL-2.0-only */
#pragma once
/* Use distinct names for musl helpers that would otherwise collide
 * with glibc declarations in the cross-build host's math headers. */
#include <math.h>
#define __sin aster_musl_sin
#define __cos aster_musl_cos
#define __tan aster_musl_tan
