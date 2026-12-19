/* SPDX-License-Identifier: GPL-2.0-only */
#include "kernel.h"

/* The only path for the kernel to dereference a user virtual address.
   The calling thread cannot be preempted while in the kernel on this
   single CPU. Check the entire span before allowing the first store.
   STAC/CLAC bracket exactly one bounded copy on CPUs with SMAP. */
unsigned char smap_active;
static void transfer(void *dst,const void *src,size_t n){
    if(smap_active){
        __asm__ volatile("stac; rep movsb; clac"
                         :"+D"(dst),"+S"(src),"+c"(n)::"memory","cc");
    }else memcpy(dst,src,n);
}
int copy_from_user(void *dst,uint64_t addr,size_t n){
    if(!n)return 1;
    if(!access_ok(addr,n,false))return 0;
    transfer(dst,(const void*)addr,n);
    return 1;
}
int copy_to_user(uint64_t addr,const void *src,size_t n){
    if(!n)return 1;
    if(!access_ok(addr,n,true))return 0;
    transfer((void*)addr,src,n);
    return 1;
}
/* Copy through the first NUL, including when the next page is unmapped.
   Return the byte count excluding NUL, or a negative errno. */
int user_string(char *buf,uint64_t addr,size_t capacity){
    for(size_t off=0;off<capacity;){
        size_t n=PAGE-(addr+off)%PAGE;
        if(n>capacity-off)n=capacity-off;
        if(!copy_from_user(buf+off,addr+off,n))return -14;
        for(size_t k=0;k<n;k++)if(!buf[off+k])return off+k;
        off+=n;
    }
    return -36;
}
