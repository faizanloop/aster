/* SPDX-License-Identifier: GPL-2.0-only */
#pragma once
#include <stdint.h>

/* The two firmware paths agree on physical memory range semantics. */
typedef struct __attribute__((packed)) {
    uint64_t base, len;
    uint32_t kind, attrs;
} Map;
typedef struct {
    uint64_t tag, framebuffer, frame_bytes;
    uint32_t width, height, stride, rgb, count, verified;
    uint64_t volume, volume_size;
    Map ranges[256];
} BootInfo;
#define ASTER_BOOT_TAG 0x4153544552554546ULL
