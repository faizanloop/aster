/* SPDX-License-Identifier: GPL-2.0-only */
#include "abi.h"
#include <stdarg.h>

void *memset(void *d, int v, size_t n) {
    void *start = d;
    if(n>=16){
        uint64_t all=(uint64_t)(uint8_t)v * 0x0101010101010101UL;
        size_t words=n>>3;
        __asm__ volatile("rep stosq" : "+D"(d), "+c"(words) : "a"(all) : "memory");
        n&=7;
    }
    __asm__ volatile("rep stosb" : "+D"(d), "+c"(n) : "a"(v) : "memory");
    return start;
}
void *memcpy(void *d, const void *s, size_t n) {
    void *start = d;
    if(n>=16){
        size_t words=n>>3;
        __asm__ volatile("rep movsq" : "+D"(d), "+S"(s), "+c"(words)::"memory");
        n&=7;
    }
    __asm__ volatile("rep movsb" : "+D"(d), "+S"(s), "+c"(n)::"memory");
    return start;
}
void *memmove(void *d, const void *s, size_t n) {
    char *dd = d;
    const char *ss = s;
    if ((uintptr_t)d <= (uintptr_t)s)
        return memcpy(d, s, n);
    while (n) {
        n--;
        dd[n] = ss[n];
    }
    return d;
}
int memcmp(const void *a, const void *b, size_t n) {
    const unsigned char *s = a, *t = b;
    for (size_t i = 0; i < n; i++)
        if (s[i] != t[i])
            return s[i] - t[i];
    return 0;
}
size_t strlen(const char *s) {
    size_t i = 0;
    while (s[i])
        i++;
    return i;
}
int strcmp(const char *s, const char *t) {
    while (*s && *s == *t) {
        s++;
        t++;
    }
    return (unsigned char)*s - (unsigned char)*t;
}
int starts(const char *s, const char *t) {
    while (*t)
        if (*s++ != *t++)
            return 0;
    return 1;
}
void copy(char *d, const char *s, int cap) {
    if (cap <= 0)
        return;
    while (--cap > 0 && *s)
        *d++ = *s++;
    *d = 0;
}
int min(int a, int b) {
    return a < b ? a : b;
}
int max(int a, int b) {
    return a > b ? a : b;
}
int clamp(int a, int lo, int hi) {
    return min(max(a, lo), hi);
}

/* All numeric conversions use int/unsigned except %l and %x (uint64_t). */
void fmt(char *d, int cap, const char *f, ...) {
    if (cap < 1)
        return;
    va_list ap;
    va_start(ap, f);
    int n = 0;
    while (*f && n < cap - 1) {
        if (*f != '%') {
            d[n++] = *f++;
            continue;
        }
        f++;
        int width = 0;
        while (*f >= '0' && *f <= '9')
            width = 10 * width + *f++ - '0';
        if (!*f)
            break;
        char c = *f++;
        if (c == 's') {
            const char *s = va_arg(ap, const char *);
            while (*s && n < cap - 1)
                d[n++] = *s++;
        } else if (c == 'c')
            d[n++] = (char)va_arg(ap, int);
        else if (c == '%')
            d[n++] = '%';
        else {
            uint64_t v;
            if (c == 'x' || c == 'l')
                v = va_arg(ap, uint64_t);
            else if (c == 'u')
                v = va_arg(ap, unsigned);
            else {
                int64_t z = va_arg(ap, int);
                if (z < 0) {
                    d[n++] = '-';
                    z = -z;
                }
                v = z;
            }
            int radix = c == 'x' ? 16 : 10;
            char b[32];
            int i = 0;
            do {
                b[i++] = "0123456789abcdef"[v % radix];
                v /= radix;
            } while (v);
            while (i < width && i < 31)
                b[i++] = '0';
            while (i && n < cap - 1)
                d[n++] = b[--i];
        }
    }
    va_end(ap);
    d[n] = 0;
}
