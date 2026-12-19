/* SPDX-License-Identifier: GPL-2.0-only */
#include "aster.h"
#include <stdbool.h>

static bool command(const char **in, const char *verb) {
    const char *p = *in;
    while (*verb && *verb == *p) { ++verb; ++p; }
    if (*verb || (*p && *p != ' ')) return false;
    while (*p == ' ') ++p;
    *in = p;
    return true;
}

static bool number(const char **in, uint64_t *out) {
    const char *p = *in;
    uint64_t n = 0;
    if (*p < '0' || *p > '9') return false;
    do {
        unsigned digit = (unsigned)(*p - '0');
        if (n > (UINT64_MAX - digit) / 10) return false;
        n = n * 10 + digit;
        ++p;
    } while (*p >= '0' && *p <= '9');
    if (*p && *p != ' ') return false;
    while (*p == ' ') ++p;
    *in = p;
    *out = n;
    return true;
}

static int usage(const char *text) { aster_text(text); return 2; }

int app_main(void) {
    const char *in = aster_args();
    while (*in == ' ') ++in;
    if (!*in || (command(&in, "help") && !*in)) {
        aster_text("Workshop | app kit stats 24 12 36 | base 255 | words hello world | gcd 84 30");
        return 0;
    }
    if (command(&in, "stats")) {
        uint64_t n, sum = 0, low = UINT64_MAX, high = 0, count = 0;
        while (*in) {
            if (!number(&in, &n) || count == 128 || sum > UINT64_MAX - n)
                return usage("stats needs up to 128 nonnegative integers with a representable sum");
            ++count;
            sum += n;
            if (n < low) low = n;
            if (n > high) high = n;
        }
        if (!count) return usage("Try: app kit stats 24 12 36");
        aster_text("count "); aster_uint(count);
        aster_text("  min "); aster_uint(low);
        aster_text("  max "); aster_uint(high);
        aster_text("  total "); aster_uint(sum);
        aster_text("  mean "); aster_uint(sum / count);
        if (sum % count) { aster_text(" + "); aster_uint(sum % count); aster_text("/"); aster_uint(count); }
        return 0;
    }
    if (command(&in, "base")) {
        uint64_t n;
        if (!number(&in, &n) || *in) return usage("base needs one nonnegative 64-bit integer");
        static const char digits[] = "0123456789ABCDEF";
        char hex[17], bin[65];
        unsigned h = 16, b = 64;
        hex[h] = bin[b] = 0;
        uint64_t x = n;
        do { hex[--h] = digits[x & 15]; x >>= 4; } while (x);
        do { bin[--b] = digits[n & 1]; n >>= 1; } while (n);
        aster_text("hex "); aster_text(hex + h);
        aster_text("  binary "); aster_text(bin + b);
        return 0;
    }
    if (command(&in, "words")) {
        uint64_t words = 0, chars = 0;
        bool was_space = true;
        for (; *in; ++in) {
            bool space = *in == ' ' || *in == '\n' || *in == '\t';
            if (!space && was_space) ++words;
            was_space = space;
            ++chars;
        }
        aster_text("words "); aster_uint(words);
        aster_text("  characters "); aster_uint(chars);
        return 0;
    }
    if (command(&in, "gcd")) {
        uint64_t a, b;
        if (!number(&in, &a) || !number(&in, &b) || *in || (!a && !b))
            return usage("gcd needs two nonnegative integers, not both zero");
        while (b) { uint64_t r = a % b; a = b; b = r; }
        aster_text("gcd "); aster_uint(a);
        return 0;
    }
    return usage("Unknown utility. Try: app kit help");
}
