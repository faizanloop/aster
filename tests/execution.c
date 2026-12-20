/* SPDX-License-Identifier: GPL-2.0-only */
/* Exercise the real loader and page-table operations without privileged
   instructions. Back physical frames with host memory, never execute them. */
#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include "../kernel/kernel.h"

enum { POOL_PAGES=2048 };
static uint8_t ram[POOL_PAGES*PAGE] ALIGNED(PAGE);
static void *host_frame(uint64_t addr){
    assert(addr>=USER_LO && addr<USER_LO+sizeof ram);
    return ram+(addr-USER_LO);
}
#define physical(addr) host_frame(addr)
#define flush_page(addr) ((void)(addr))
#include "../kernel/memory.c"
#include "../kernel/runtime.c"
#include "../kernel/services.c"

Task tasks[MAX_TASKS];
Info sys;
int current=RUNNER;
_Noreturn void panic(const char *why){(void)why;abort();}
int stack_seed(uint64_t out[2]){out[0]=out[1]=0;return 1;}
static Handle file;
static const char *program="/local/sample";
const char *tool_path(void){return program;}
Handle *fs_handle(int fd){return fd==3?&file:NULL;}
Image fs_image(Handle *h){return h->image;}
void tool_end(void){}
int tool_export(const char *name,char *data){(void)name;(void)data;abort();}
void logline(const char *s){(void)s;}

typedef struct {
    Elf elf;
    Segment segments[3];
    uint8_t code[PAGE] ALIGNED(PAGE),data[PAGE];
} Sample;
static Sample sample;
static Image image={&sample,sizeof sample,NULL};
static Task *const task=tasks+RUNNER;

static void fixture(void){
    sample=(Sample){
        .elf={.ident="\177ELF\2\1\1",.type=2,.machine=62,.version=1,
              .entry=BASE,.headsize=sizeof(Elf),.phoff=offsetof(Sample,segments),
              .phsize=sizeof(Segment),.count=3},
        .segments={
            {.type=PT_LOAD,.flags=5,.offset=offsetof(Sample,code),.va=BASE,
             .filesz=8,.memsz=PAGE,.align=PAGE},
            {.type=PT_LOAD,.flags=6,.offset=offsetof(Sample,data),.va=BASE+PAGE,
             .filesz=1,.memsz=PAGE,.align=PAGE},
            {.type=PT_GNU_STACK,.flags=6}
        },.code="fixture",.data="x"
    };
}

static void rejected(void){
    uint64_t before=cursor;
    assert(!load_image(task,&image,NULL));
    assert(!task->alive && !task->root && sys.free_pages==POOL_PAGES && cursor==before);
    fixture();
}

static int fail_data(const Image *src,size_t off,void *dst,size_t len){
    if(off>=offsetof(Sample,data))return 0;
    memcpy(dst,(const uint8_t*)src->bytes+off,len);
    return 1;
}

static void check_loader(void){
    fixture();
    sample.elf.entry+=8; rejected(); /* Entry in zero-fill, outside file data. */
    sample.elf.phoff=UINT64_MAX; rejected();
    sample.elf.count=MAX_SEGMENTS+1; rejected();
    sample.segments[2].type=PT_INTERP; rejected();
    sample.segments[2].flags|=PF_X; rejected();
    sample.segments[0].flags|=PF_W; rejected();
    sample.segments[1].memsz=0; rejected();
    sample.segments[1].memsz=UINT64_MAX; rejected();
    sample.segments[1].va=LIMIT; rejected();
    sample.segments[1].offset=sizeof sample; rejected();
    sample.segments[0].memsz=PAGE+1; rejected(); /* Sharing one page is enough. */

    Image broken={&sample,sizeof sample,fail_data};
    assert(!load_image(task,&broken,NULL)); /* Unwind after allocation. */
    assert(!task->alive && !task->root && sys.free_pages==POOL_PAGES);

    sample.elf.type=3;
    sample.elf.entry=sample.segments[0].va=0;
    sample.segments[1].va=PAGE;
    const char *args[]={"sample",NULL};
    assert(load_image(task,&image,args));
    assert(task->regs->rip==0x100000000UL && !(task->regs->rsp%16));
    assert(!access_ok(task->guard_va,1,0));
    unload(task);
    assert(sys.free_pages==POOL_PAGES);
}

static void check_permissions(void){
    fixture();
    const char *args[]={"sample",NULL};
    assert(load_image(task,&image,args));
    int code=0;
    assert(audit_tree(task->root,4,&code) && code==1);
    assert(access_ok(BASE,PAGE,0) && !access_ok(BASE,1,1));
    assert(access_ok(BASE+PAGE,PAGE,1));
    assert(!protect_user(task,BASE,PAGE,perms(0)));
    assert(protect_user(task,BASE,PAGE,perms(3))==-13);
    assert(protect_user(task,BASE,PAGE*2,perms(5))==-13);
    assert(!access_ok(BASE,1,0)); /* Failed range left first page unchanged. */
    assert(!protect_user(task,BASE,PAGE,perms(5)));
    assert(!protect_user(task,BASE+PAGE,PAGE,perms(1)));
    assert(protect_user(task,BASE+PAGE,PAGE,perms(5))==-13);
    assert(!protect_user(task,BASE+PAGE,PAGE,perms(3)));

    /* A refused fixed mapping must not discard the previous mapping. */
    assert(do_mmap(task,BASE,PAGE,5,2|16|32,-1,0)==-13);
    assert(access_ok(BASE,1,0));
    file=(Handle){.mode=FT_REG|0555,.image=image,.path="/rust/bin/rustc"};
    assert(do_mmap(task,0,PAGE,5,2,3,PAGE)==-13);
    program="/bin/musl";
    Node scratch={0};
    file.node=&scratch;
    assert(do_mmap(task,0,PAGE,5,2,3,PAGE)==-13);
    file.node=NULL;
    long mapped_code=do_mmap(task,0,PAGE,5,2,3,PAGE);
    assert(mapped_code>0 && protect_user(task,mapped_code,PAGE,perms(3))==-13);
    unload(task);
    assert(sys.free_pages==POOL_PAGES);
}

static void check_diagnostics(void){
    char text[REPLY_LEN];
    memset(text,'x',sizeof text);
    script_output(text,sizeof text);
    assert(script_output_full());
    service_fault(RUNNER,"invalid instruction");
    assert(script.status==3 && script.ready && strlen(script.out)<sizeof script.out);
    assert(strstr(script.out,"[output truncated]\nProgram stopped (invalid instruction)."));
}

int main(void){
    ceiling=FIRST+POOL_PAGES;
    for(unsigned i=FIRST;i<ceiling;i++)freebits[i/64]|=frame_bit(i);
    sys.free_pages=POOL_PAGES;
    check_loader();
    check_permissions();
    check_diagnostics();
    return 0;
}
