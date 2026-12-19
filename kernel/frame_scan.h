/* SPDX-License-Identifier: GPL-2.0-only */
#pragma once
#include <stddef.h>
#include <stdint.h>

/* Return the first set bit in [first,end), or end. No bitmap reads when
   empty, and a set bit beyond a partial final word is never returned. */
static inline size_t frame_scan(const uint64_t *words,size_t first,size_t end){
    if(first>=end)return end;
    size_t word=first/64,last=(end-1)/64;
    uint64_t bits=words[word]&(~(uint64_t)0<<(first%64));
    while(!bits && word<last)bits=words[++word];
    if(!bits)return end;
    size_t found=word*64+(unsigned)__builtin_ctzll(bits);
    return found<end?found:end;
}

/* Preserve next-fit allocation: search forward from the cursor, then
   wrap once into the prefix. Caller owns bounds and the bitmap. */
static inline size_t frame_next(const uint64_t *words,size_t first,size_t end,size_t cursor){
    if(cursor<first || cursor>=end)cursor=first;
    size_t found=frame_scan(words,cursor,end);
    if(found==end) {
        found=frame_scan(words,first,cursor);
        if(found==cursor)return end;
    }
    return found;
}
