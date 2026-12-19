/* SPDX-License-Identifier: GPL-2.0-only */
#include "kernel.h"

typedef struct PACKED {
    uint16_t size;
    uint64_t address;
} Desc;
typedef struct PACKED {
    uint16_t a, cs;
    uint8_t ist, flags;
    uint16_t b;
    uint32_t c, zero;
} Gate;
typedef struct PACKED {
    uint32_t reserved;
    uint64_t stack[3], zero, ist[7], zero2;
    uint16_t pad, io;
} Tss;
static Tss tss;
static Gate idt[256];
static uint64_t gdt[7] = {0, 0x00af9a000000ffff, 0x00cf92000000ffff, 0x00cff2000000ffff,
                          0x00affa000000ffff};
static uint8_t emergency[8192] ALIGNED(16);
extern uint64_t vectors[];
extern void tables(Desc *, Desc *);

extern void c_library_call(void);
uint64_t syscall_kernel_stack;
static void msr(uint32_t index,uint64_t value){
    __asm__ volatile("wrmsr" :: "c"(index), "a"((uint32_t)value), "d"((uint32_t)(value>>32)) : "memory");
}
void set_tls(uint64_t value){ msr(0xc0000100,value); }
void set_stack(uint64_t sp) {
    syscall_kernel_stack=sp;
    tss.stack[0] = sp;
}
void arch_init(void) {
    uint64_t ptr = (uintptr_t)&tss;
    tss.io = sizeof tss;
    tss.ist[0] = (uintptr_t)(emergency + sizeof emergency);
    gdt[5] =
        (sizeof(tss) - 1) | ((ptr & 0xffffff) << 16) | (0x89ULL << 40) | ((ptr & 0xff000000) << 32);
    gdt[6] = ptr >> 32;
    for (int i = 0; i < 256; i++) {
        uint64_t v = vectors[i];
        idt[i] = (Gate){v, 8, i == 8 ? 1 : 0, i == 128 ? 0xee : 0x8e, v >> 16, v >> 32, 0};
    }
    Desc g = {sizeof gdt - 1, (uintptr_t)gdt}, d = {sizeof idt - 1, (uintptr_t)idt};
    tables(&g, &d);
    /* Intel advertises SYSCALL only after entering long mode. Checking
       this bit in the 16-bit BIOS loader would reject valid older CPUs. */
    uint32_t lo,hi,unused_b,unused_c;
    __asm__ volatile("cpuid":"=a"(lo),"=b"(unused_b),"=c"(unused_c),"=d"(hi):
                     "a"(0x80000001U),"c"(0));
    if(!(hi&(1U<<11)))panic("Processor lacks SYSCALL in long mode");
    __asm__ volatile("rdmsr":"=a"(lo),"=d"(hi):"c"(0xc0000080U));
    msr(0xc0000081, (uint64_t)8<<32);
    msr(0xc0000082,(uintptr_t)c_library_call);
    msr(0xc0000084,0x47700);
    msr(0xc0000080, ((uint64_t)hi<<32)|lo|1);
    /* Rebase the two 8259s, keeping IRQ0, IRQ1, cascade and IRQ12. */
    out8(0x20, 0x11);
    out8(0xa0, 0x11);
    out8(0x21, 32);
    out8(0xa1, 40);
    out8(0x21, 4);
    out8(0xa1, 2);
    out8(0x21, 1);
    out8(0xa1, 1);
    out8(0x21, 0xf8);
    out8(0xa1, 0xef);
    uint16_t divisor = 1193182 / HZ;
    out8(0x43, 0x36);
    out8(0x40, divisor);
    out8(0x40, divisor >> 8);
    __asm__ volatile("fninit");
}

/* Use the hardware RNG when present. On emulators without it the timer mix
 * is only per-process variation and is not a cryptographic entropy source. */
/* getrandom and /dev/urandom always fail closed without a device or RDRAND.
 * No timing-based entropy is ever passed to those interfaces. */
int random_bytes(void *dst, size_t n) {
    uint32_t a,b,c,d;
    __asm__ volatile("cpuid":"=a"(a),"=b"(b),"=c"(c),"=d"(d):"a"(1),"c"(0));
    if(!(c&(1U<<30)))return virtio_random(dst,n);
    while(n) {
        uint64_t word=0;
        unsigned char ok=0;
        for(int i=0;i<10 && !ok;i++)
            __asm__ volatile("rdrand %0; setc %1":"=r"(word),"=qm"(ok)::"cc");
        if(!ok)return virtio_random(dst,n);
        size_t take=n<8?n:8;
        memcpy(dst,&word,take);
        dst=(uint8_t*)dst+take;n-=take;
    }
    return 1;
}
int stack_seed(uint64_t words[2]){
    if(random_bytes(words,16))return 1;
    /* Old computers may only have a timestamp counter. This is a weak
       per-run salt for stack guards and dictionary hashes. */
    static uint64_t state;
    for(int i=0;i<2;i++){
        uint32_t a,d;
        __asm__ volatile("rdtsc":"=a"(a),"=d"(d));
        state+=(((uint64_t)d<<32)|a)+0x9e3779b97f4a7c15ULL;
        uint64_t v=state;
        v=(v^(v>>30))*0xbf58476d1ce4e5b9ULL;
        v=(v^(v>>27))*0x94d049bb133111ebULL;
        words[i]=v^(v>>31);
    }
    return 0;
}

/* Set a per-boot GCC stack canary after the PCI entropy driver comes up.
   Only functions without stack protection may span this operation. */
uintptr_t __stack_chk_guard;
__attribute__((no_stack_protector,noreturn)) void __stack_chk_fail(void) {
    panic("Kernel stack integrity violation");
}

__attribute__((no_stack_protector)) void harden(void) {
    uint64_t entropy[2];
    sys.entropy = stack_seed(entropy);
    __stack_chk_guard = (entropy[0] ^ entropy[1]) & ~255UL;
    __asm__ volatile("movq $0, %0; movq $0, %1" : "=m"(entropy[0]), "=m"(entropy[1]) :: "memory");
    logline(sys.entropy ? "security: entropy source available" :
            "security: no entropy device, secure random requests unavailable");
    logline(sys.entropy?"security: user stacks, heap, mappings and PIE randomized":
            "security: weak placement salt only, no strong ASLR");
    uint32_t a,b,c,d;
    uint64_t cr4;
    __asm__ volatile("mov %%cr4,%0":"=r"(cr4));
    cr4 &= ~(1UL<<16); /* FS base changes go through the checked TLS call. */
    __asm__ volatile("cpuid":"=a"(a),"=b"(b),"=c"(c),"=d"(d):"a"(0),"c"(0));
    if(a>=7){
        __asm__ volatile("cpuid":"=a"(a),"=b"(b),"=c"(c),"=d"(d):"a"(7),"c"(0));
        if(b&(1U<<7)){cr4|=1UL<<20;sys.smep=1;logline("security: SMEP enabled");}
        if(b&(1U<<20)){
            cr4|=1UL<<21;
            smap_active=sys.smap=1;
            __asm__ volatile("clac":::"cc","memory");
            logline("security: SMAP enabled");
        }
        if(c&(1U<<2)){cr4|=1UL<<11;sys.umip=1;logline("security: UMIP enabled");}
    }
    __asm__ volatile("mov %0,%%cr4"::"r"(cr4):"memory");
}
