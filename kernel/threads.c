/* SPDX-License-Identifier: GPL-2.0-only */
#include "kernel.h"
/* A thread has a private kernel stack, user register file, TLS and FPU state.
   Only the leader owns the user page tables and the sandbox. All changes
   to the queue are serialized with interrupts off on this single CPU. */
void stop_threads(void){
    tasks[RUNNER].alive=0;
    for(int i=NTASK;i<MAX_TASKS;i++){
        tasks[i].alive=0;
        tasks[i].root=0;
    }
}
static long start_thread(Frame *r){
    static int next_tid=43;
    uint64_t flags=r->rdi,stack=r->rsi,parent=r->rdx,child=r->r10,tls=r->r8;
    /* CLONE_VM, FS, FILES, SIGHAND, THREAD, SYSVSEM, SETTLS. */
    if((flags&0xd0f00)!=0xd0f00 || flags&~0x17d0f00UL)return -22;
    if(!access_ok(stack,8,1)||tls>=USER_HI ||
       ((flags&0x100000) && !access_ok(parent,4,1)) ||
       ((flags&0x1200000) && !access_ok(child,4,1)))return -14;
    int id=NTASK;
    while(id<MAX_TASKS && tasks[id].alive)id++;
    if(id==MAX_TASKS)return -11;
    Task *t=tasks+id;
    memset(t,0,offsetof(Task,guard));
    t->regs=(Frame*)(t->stack+KSTACK)-1;
    *t->regs=*r;t->regs->rsp=stack;t->regs->rax=0;
    t->root=tasks[RUNNER].root;
    t->tls=tls;t->alive=t->hosted=1;
    t->tid=next_tid++;
    if(next_tid>1000000000)next_tid=43;
    t->clear_tid=flags&0x200000?child:0;
    if(flags&0x100000)copy_to_user(parent,&t->tid,4);
    if(flags&0x1000000)copy_to_user(child,&t->tid,4);
    __asm__ volatile("fxsave64 (%0)"::"r"(t->fx):"memory");
    names[id]="Runtime thread";
#ifdef ASTER_TRACE
    lognum("thread created ",t->tid);
#endif
    return t->tid;
}
static int wake_all(uint64_t addr,unsigned limit,uint32_t mask){
    int n=0;
    for(int i=RUNNER;i<MAX_TASKS && (unsigned)n<limit;i++){
        Task *t=tasks+i;
        if(!runner_id(i) || !t->alive || t->futex!=addr || !(t->futex_mask&mask))continue;
        t->futex=t->wake=t->regs->rax=0;n++;
    }
    return n;
}
void wake_due(Task *t){
    if(t->futex && t->wake<=sys.ticks){
        t->regs->rax=-110;t->futex=0;
    }
}
static long wait_for(uint64_t ts,int absolute){
    uint64_t args[2];
    if(!copy_from_user(args,ts,sizeof args))return -14;
    if(args[1]>=1000000000 || args[0]>(1UL<<36))return -22;
    uint64_t ticks=args[0]*HZ+(args[1]+1000000000/HZ-1)/(1000000000/HZ);
    Task *t=tasks+current;
    t->wake=absolute?ticks:sys.ticks+ticks;
    t->yield=1;return 0;
}
static long futex(Frame *r){
    uint64_t addr=r->rdi,op=r->rsi&127,val=r->rdx;
    if((addr&3) || !access_ok(addr,4,0))return -14;
    if(op==1 || op==10)return wake_all(addr,val,op==1?~0U:(uint32_t)r->r9);
    if(op!=0 && op!=9)return -38;
    unsigned actual;
    if(!copy_from_user(&actual,addr,sizeof actual))return -14;
    if(actual!=(unsigned)val)return -11;
    Task *t=tasks+current;
    if(r->r10){
        long rc=wait_for(r->r10,op==9);
        if(rc)return rc;
    }else t->wake=~0UL;
    t->futex=addr;t->futex_mask=op==0?~0U:r->r9;
    t->yield=1;return 0;
}
long thread_call(Frame *r){
    Task *t=tasks+current;
    switch(r->rax){
    case 24:t->yield=1;return 0;
    case 35:return wait_for(r->rdi,0);
    case 56:return start_thread(r);
    case 60:
        if(current==RUNNER){tool_exit(r->rdi&255);return 0;}
        if(t->clear_tid && access_ok(t->clear_tid,4,1)){
            copy_to_user(t->clear_tid,&(uint32_t){0},4);
            wake_all(t->clear_tid,1,~0U);
        }
        t->alive=0;
        return 0;
    case 186:return t->tid;
    case 202:return futex(r);
    case 218:t->clear_tid=r->rdi;return t->tid;
    case 230:return wait_for(r->rdx,r->rsi&1);
    case 231:tool_exit(r->rdi&255);return 0;
    default:return -38;
    }
}
