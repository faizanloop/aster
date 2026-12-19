/* SPDX-License-Identifier: GPL-2.0-only */
#pragma once
#include "abi.h"

static inline long syscall2(long op, long a, long b) {
    long result;
    __asm__ volatile("int $0x80" : "=a"(result) : "a"(op), "D"(a), "S"(b) : "memory", "cc");
    return result;
}
#define os(n, a, b) syscall2((n), (long)(a), (long)(b))
static inline void wait_ticks(int n) {
    os(SYS_WAIT, n, 0);
}
static inline void info(Info *i) {
    os(SYS_INFO, i, 0);
}
static inline int list(FileInfo *f) {
    return os(SYS_LIST, f, 0);
}
static inline int readfile(const char *n, char *d) {
    return os(SYS_READ, n, d);
}
static inline int savefile(const char *n, const char *d) {
    return os(SYS_WRITE, n, d);
}
static inline int unlink_file(const char *n) {
    return os(SYS_UNLINK, n, 0);
}
static inline const char *describe(int err) {
    switch (err) {
    case ERR_NAME:
        return "Use 1-23 letters, numbers, dots, _ or -";
    case ERR_CONFLICT:
        return "File changed. Use Ctrl+Shift+S to save a copy.";
    case ERR_EXISTS:
        return "That name is already in use";
    case ERR_FULL:
        return "No free file slots";
    case ERR_DISK:
        return "Disk error. Changes were not saved.";
    case ERR_MISSING:
        return "File not found";
    case ERR_SIZE:
        return "Text limit reached";
    default:
        return "Operation failed";
    }
}
