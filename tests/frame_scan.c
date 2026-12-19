/* SPDX-License-Identifier: GPL-2.0-only */
#define _POSIX_C_SOURCE 200809L
#include "../kernel/frame_scan.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

enum { BITS=786432, WORDS=BITS/64, TRIALS=10000 };
static uint64_t bitmap[WORDS];
static unsigned long long elapsed_ns(struct timespec a,struct timespec b){
    return (b.tv_sec-a.tv_sec)*1000000000LL+b.tv_nsec-a.tv_nsec;
}
static size_t slow_next(const uint64_t *set,size_t first,size_t end,size_t cursor){
    if(first>=end)return end;
    if(cursor<first || cursor>=end)cursor=first;
    size_t p=cursor;
    do {
        if(set[p/64]&(UINT64_C(1)<<(p%64)))return p;
        if(++p==end)p=first;
    }while(p!=cursor);
    return end;
}
static void mark(size_t index){
    bitmap[index/64]|=UINT64_C(1)<<(index%64);
}
static uint32_t pseudo(uint32_t *state){
    *state=(*state*UINT32_C(1664525))+UINT32_C(1013904223);
    return *state>>8;
}
static void check_scan(void){
    memset(bitmap,0,sizeof bitmap);
    mark(0);mark(7);mark(64);mark(122);mark(150);
    assert(frame_next(NULL,64,64,0)==64);
    assert(frame_next(bitmap,8,150,69)==122);
    assert(frame_next(bitmap,8,150,123)==64);
    assert(frame_next(bitmap,8,64,12)==64);
    assert(frame_next(bitmap,8,65,64)==64);
    assert(frame_next(bitmap,0,8,1)==7);
    assert(frame_next(bitmap,0,7,3)==0);
    assert(frame_next(bitmap,64,151,BITS)==64);
    assert(frame_next(bitmap,64,151,63)==64);
    for(size_t i=0;i<2*64;i++)for(size_t j=i;j<3*64;j++)
        for(size_t k=i;k<=j;k++)
            assert(frame_next(bitmap,i,j,k)==slow_next(bitmap,i,j,k));
    uint32_t state=72;
    for(int i=0;i<10000;i++){
        size_t lower=pseudo(&state)%120,n=pseudo(&state)%800;
        size_t end=lower+n,cursor=pseudo(&state)%1000;
        memset(bitmap,0,sizeof(bitmap[0])*16);
        unsigned set_count=pseudo(&state)%65;
        for(unsigned j=0;j<set_count;j++)mark(pseudo(&state)%1024);
        assert(frame_next(bitmap,lower,end,cursor)==slow_next(bitmap,lower,end,cursor));
    }
    puts("PASS: frame order, wrap-around, clipped ranges, empty ranges, sparse/dense and randomized bitmaps.");
}

/* Model the old x86-64 one-byte scan, picking the same next frame. The
   benchmark intentionally times only bitmap search, not page zeroing,
   mapping, firmware boot or application runtime. */
__attribute__((noinline))
static size_t byte_scan(const uint64_t *words,size_t cursor,size_t end) {
    const unsigned char *bytes=(const unsigned char *)words;
    while(cursor<end){
        unsigned byte=bytes[cursor/8];
        if(!byte){cursor=(cursor|7)+1;continue;}
        if(byte&(1U<<(cursor%8)))return cursor;
        cursor++;
    }
    return end;
}
__attribute__((noinline))
static size_t word_scan(const uint64_t *words,size_t cursor,size_t end) {
    return frame_scan(words,cursor,end);
}
static unsigned long long measure(size_t (*find)(const uint64_t*,size_t,size_t),size_t *sum){
    struct timespec a,b;
    assert(clock_gettime(CLOCK_MONOTONIC,&a)==0);
    size_t result=0;
    for(size_t i=0;i<TRIALS;i++)result+=find(bitmap,i%1793,BITS);
    assert(clock_gettime(CLOCK_MONOTONIC,&b)==0);
    *sum=result;
    return elapsed_ns(a,b);
}
static void benchmark(void){
    memset(bitmap,0,sizeof bitmap);
    mark(BITS-1);
    printf("Near-full bitmap: %d searches, one free frame near the end. Microbenchmark only.\n",TRIALS);
    for(unsigned i=0;i<3;i++){
        unsigned long long a,b;
        size_t old,now;
        if(i%2){b=measure(word_scan,&now);a=measure(byte_scan,&old);}
        else{a=measure(byte_scan,&old);b=measure(word_scan,&now);}
        assert(old==now && old==(size_t)TRIALS*(BITS-1));
        printf("Trial %u: byte %.3f ms, word %.3f ms\n",i+1,a/1000000.0,b/1000000.0);
    }
}
int main(int argc,char **argv){
    check_scan();
    if(argc==2 && !strcmp(argv[1],"--bench"))benchmark();
    return 0;
}
