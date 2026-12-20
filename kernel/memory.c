/* SPDX-License-Identifier: GPL-2.0-only */
#include "kernel.h"
#include "frame_scan.h"
#define FRAMES (3UL * 1024 * 1024 * 1024 / PAGE)
#define FIRST (USER_LO / PAGE)
#define HUGE (2UL * 1024 * 1024)
#define RESERVE 1024U
#define CACHE_BASE (DIRECT+0x100000000UL)
#define BORROWED 0x200UL /* Read-only pack frame. Its owner is the volume cache. */
#define CODE 0x800UL /* Software bit. Retain executable provenance across PROT_NONE. */
_Static_assert(FRAMES%64==0,"frame bitmap size");
static uint64_t freebits[FRAMES/64];
static uint64_t frame_bit(uint64_t frame){return UINT64_C(1)<<(frame%64);}
static int frame_free(uint64_t frame){return !!(freebits[frame/64]&frame_bit(frame));}
static uint64_t cursor = FIRST, ceiling = FIRST, volume_start, volume_end;
static uint16_t cache_used[512];
/* Compilers cannot consume the pages needed to open the editor, calculator
   or other trusted system programs while the CPU job is still running. */
static unsigned reserve(Task *task) { return task==tasks+RUNNER?RESERVE:64; }
/* Two supervisor-only 4K page tables cover the fixed low kernel. Every
   process has a private low user map. Physical frames are accessed only
   through a separate top-half direct map, never via user virtual addresses. */
static uint64_t first[1024] ALIGNED(PAGE), video[512] ALIGNED(PAGE);
static uint64_t bootl4[512] ALIGNED(PAGE), bootl3[512] ALIGNED(PAGE), bootl2[512] ALIGNED(PAGE);
static uint64_t high[512] ALIGNED(PAGE), frames[1536] ALIGNED(PAGE),cache[512] ALIGNED(PAGE);
uint32_t *fb;
int stride, rgb;
extern char __ro_start[], __data_start[];

void memory_init(const BootInfo *boot) {
    sys.uefi = boot != 0;
    if (boot && (boot->tag != ASTER_BOOT_TAG || boot->count > 256))
        panic("Bad firmware handoff");
    sys.verified = boot && boot->verified == 1;
    if (sys.uefi)
        logline(sys.verified ? "UEFI reports Secure Boot active" : "UEFI Secure Boot unverified");
    volume_start=boot ? boot->volume : USER_LO;
    size_t length=boot?boot->volume_size:*(uint32_t*)0x4fe8;
    if(volume_start<USER_LO || volume_start>=FRAMES*PAGE || length>FRAMES*PAGE-volume_start)
        panic("Bad application volume handoff");
    volume_end=UP(volume_start+length);
    const Map *map = boot ? boot->ranges : (const Map *)0x5000;
    int count = boot ? (int)boot->count : *(uint16_t *)0x4ff0;
    for (int i = 0; i < count; i++) {
        if (map[i].kind != 1 || !(map[i].attrs & 1) || map[i].base >= FRAMES * PAGE)
            continue;
        uint64_t a = UP(map[i].base) / PAGE, z;
        if(map[i].len>FRAMES*PAGE-map[i].base)z=FRAMES;
        else z=(map[i].base+map[i].len)/PAGE;
        if(z>ceiling)ceiling=z;
        if (a < FIRST)
            a = FIRST;
        for (; a < z; a++)
            if(a*PAGE < DOWN(volume_start) || a*PAGE>=volume_end)
                freebits[a/64]|=frame_bit(a);
    }
    for (unsigned i = FIRST; i < ceiling; i++)
        if (frame_free(i))
            sys.free_pages++;
    sys.usable_pages = sys.free_pages;
    if (sys.free_pages < 6144)
        panic("Provide at least 64 MiB to the VM");
    for (int i = 1; i < 1024; i++) {
        uint64_t p = i * PAGE;
        if (p >= 0x100000 && p < (uintptr_t)__ro_start)
            first[i] = p | PRESENT;
        else if (p >= (uintptr_t)__ro_start && p < (uintptr_t)__data_start)
            first[i] = p | PRESENT | NX;
        else
            first[i] = p | PRESENT | WRITE | NX;
    }
    for (int i = 0; i < MAX_TASKS; i++)
        first[(uintptr_t)tasks[i].guard / PAGE] = 0;
    sys.w = boot ? boot->width : *(uint16_t *)0x6012;
    sys.h = boot ? boot->height : *(uint16_t *)0x6014;
    stride = boot ? boot->stride : *(uint16_t *)0x6010 / 4;
    uint64_t phys = boot ? boot->framebuffer : *(uint32_t *)0x6028;
    rgb = boot && boot->rgb;
    if (!phys || stride < sys.w || stride > 8192 || sys.w > MAX_W || sys.h > MAX_H || sys.w < 800 ||
        sys.h < 600)
        panic("Unsupported display geometry");
    uint64_t bytes = 4ULL * ((sys.h - 1) * stride + sys.w);
    if (boot && bytes > boot->frame_bytes)
        panic("GOP buffer too small");
    uint64_t pages = (bytes + (phys & (HUGE - 1)) + HUGE - 1) / HUGE;
    for (uint64_t i = 0; i < pages; i++)
        video[i] = ((phys & ~(HUGE - 1)) + i * HUGE) | 0x9b | NX;
    fb = (uint32_t *)(VIDEO + (phys & (HUGE - 1)));
    for(int i=2;i<1536;i++){
        uint64_t p=i*HUGE;
        frames[i]=p|NX|0x83;
        if(p>=volume_start && p+HUGE<=volume_end) frames[i]&=~(uint64_t)WRITE;
    }
    bootl4[0]=(uintptr_t)bootl3|3;
    bootl3[0]=(uintptr_t)bootl2|3;
    bootl2[0]=(uintptr_t)first|3;
    bootl2[1]=(uintptr_t)(first+512)|3;
    bootl4[256]=(uintptr_t)high|3|NX;
    high[0]=(uintptr_t)frames|3|NX;
    high[1]=(uintptr_t)(frames+512)|3|NX;
    high[2]=(uintptr_t)(frames+1024)|3|NX;
    high[4]=(uintptr_t)cache|3|NX;
    high[3]=(uintptr_t)video|3|NX;
    cr3((uintptr_t)bootl4);
    char b[126];
    fmt(b, sizeof b, "memory pool %u pages, %s %dx%d, pitch %d", sys.free_pages,
        sys.uefi ? "UEFI GOP" : "VBE", sys.w, sys.h, stride * 4);
    logline(b);
    pack_init(physical(volume_start),length);
}

/* Leave frames for desktop, shell and editor even if a compiler runs out. */
uint64_t page_alloc(void) {
    if(!sys.free_pages)return 0;
    uint64_t i=frame_next(freebits,FIRST,ceiling,cursor);
    if(i==ceiling)panic("Frame bitmap/accounting mismatch");
    cursor=i+1;
    freebits[i/64]&=~frame_bit(i);
    sys.free_pages--;
    memset(physical(i*PAGE),0,PAGE);
    return i*PAGE;
}
void page_release(uint64_t addr) {
    uint64_t i = (addr & MASK) / PAGE;
    if (i < FIRST || i >= FRAMES || frame_free(i) ||
        (i*PAGE>=DOWN(volume_start) && i*PAGE<volume_end)) panic("Invalid frame release");
    freebits[i/64]|=frame_bit(i);
    sys.free_pages++;
}
static uint64_t *table(uint64_t page) { return physical(page & MASK); }
static uint64_t *leaf(uint64_t root, uint64_t va, int create) {
    uint64_t *t = table(root);
    for (int shift = 39; shift >= 21; shift -= 9) {
        uint64_t *e = &t[(va >> shift) & 511];
        if (!*e && create && sys.free_pages>(runner_id(current)?RESERVE:64))
            *e = page_alloc() | 7;
        if ((*e & 7) != 7) return NULL;
        t = table(*e);
    }
    return &t[(va >> 12) & 511];
}
static int range(uint64_t a,size_t n){return a>=USER_LO && a<USER_HI && n<=USER_HI-a;}
int access_ok(uint64_t addr, size_t size, bool write) {
    if (!range(addr,size)) return 0;
    unsigned mask = write ? 7 : 5;
    for (uint64_t p = DOWN(addr); p < addr + size; p += PAGE) {
        uint64_t *e = leaf(tasks[current].root, p, 0);
        if (!e || (*e & mask) != mask) return 0;
    }
    return 1;
}
int mapped(Task *t,uint64_t va,size_t size){
    if(!range(va,size))return 1;
    for(uint64_t p=DOWN(va);p<va+size;p+=PAGE){
        uint64_t *e=leaf(t->root,p,0);
        if(e && *e)return 1;
    }
    return 0;
}
int unmap_user(Task *t,uint64_t va,size_t size){
    if(!range(va,size) || va%PAGE)return 0;
    for(uint64_t p=va;p<va+size;p+=PAGE){
        uint64_t *e=leaf(t->root,p,0);
        if(e && *e) {
            if(!(*e&BORROWED))page_release(*e);
            *e=0;flush_page(p);
            if(t->resident)t->resident--;
        }
    }
    if(t->map_base && va>=t->map_base && va+UP(size)==t->next_map)t->next_map=va;
    return 1;
}
int protect_user(Task *t,uint64_t va,size_t size,uint64_t flags){
    if(!range(va,size)||va%PAGE || (flags&~(OWNER|WRITE|NX)))return -22;
    if((flags&WRITE)&&!(flags&NX))return -13;
    /* Check every page before modifying any. A permission downgrade must
       never turn code into writable memory, or allow data to become code. */
    size_t need=0;
    for(uint64_t p=va;p<va+size;p+=PAGE){
        uint64_t *e=leaf(t->root,p,0);
        if(!e||!*e)return -12;
        if((*e&CODE) ? (flags&WRITE) : !(flags&NX))return -13;
        if((flags&WRITE) && (*e&BORROWED))need++;
    }
    if(need && need+RESERVE>=sys.free_pages)return -12;
    for(uint64_t p=va;p<va+size;p+=PAGE){
        uint64_t *e=leaf(t->root,p,0);
        /* MAP_PRIVATE: no writable alias may point back into a pack. */
        if((flags&WRITE) && (*e&BORROWED)){
            uint64_t private=page_alloc();
            memcpy(physical(private),physical(*e&MASK),PAGE);
            *e=private;
        }
        *e=(*e&(MASK|BORROWED|ANON|CODE))|flags|PRESENT;
        flush_page(p);
    }
    return 0;
}
int image_read(const Image *img,size_t off,void *dst,size_t len){
    if(off>img->size || len>img->size-off)return 0;
    if(img->read)return img->read(img,off,dst,len);
    memcpy(dst,(const uint8_t *)img->bytes+off,len);
    return 1;
}
/* Only full pages completely inside an immutable file may be shared.
   Neither a prefix nor the last partial page may expose adjacent bytes. */
static uint64_t file_page(const Image *src,size_t off){
    if(!src || src->read || off>src->size || src->size-off<PAGE)return 0;
    uint64_t address=(uint64_t)src->bytes+off;
    if(address%PAGE)return 0;
    if(address>=DIRECT+volume_start && address<DIRECT+volume_end)return address-DIRECT;
    uint64_t p=address-CACHE_BASE;
    if(p>=1UL<<30 || !cache[p/HUGE])return 0;
    return table(cache[p/HUGE])[(p/PAGE)%512]&MASK;
}
int map_user(Task *t,uint64_t va,size_t size,uint64_t flags,const Image *src,size_t offset,size_t length) {
    if (!size || !range(va,size) || length>size || (flags&~(OWNER|WRITE|NX|ANON)) ||
        (va<=t->guard_va && va+size>t->guard_va))return 0;
    if(!(flags&NX)){
        if((flags&(WRITE|ANON)) || !src || !length)return 0;
        flags|=CODE;
    }
    uint64_t end=va+size,start=DOWN(va),p=start;
    size_t pages=(UP(end)-start)/PAGE;
    if(src && src->bytes && !(flags&WRITE) && !src->read)pages-=length/PAGE;
    if(pages+reserve(t)>=sys.free_pages)return 0;
    for(;p<end;p+=PAGE){
        uint64_t *e=leaf(t->root,p,1);
        if(!e || *e || sys.free_pages<=reserve(t))break;
        if(!(flags&WRITE) && p>=va && p+PAGE<=va+length){
            uint64_t shared=file_page(src,offset+(p-va));
            if(shared){
                *e=shared|flags|PRESENT|BORROWED;
                t->resident++;
                continue;
            }
        }
        uint64_t page=page_alloc();
        *e=page|flags|PRESENT;
        if(p<va+length && src) {
            uint64_t pos=p<va?va:p;
            size_t n=va+length-pos;
            if(n>p+PAGE-pos)n=p+PAGE-pos;
            if(!image_read(src,offset+(pos-va),physical(page+(pos-p)),n)){
                page_release(page);*e=0;break;
            }
        }
        t->resident++;
    }
    if(t->peak<t->resident)t->peak=t->resident;
    if(p>=end)return 1;
    unmap_user(t,start,p-start);
    return 0;
}
/* Only anonymous mappings are resizable. A file map can borrow pages of
   the trusted pack, and its bounds cannot be extended without the file.
   Move frame ownership between PTEs without temporarily doubling RSS. */
uint64_t map_gap(Task *t,size_t len){
    uint64_t low=t->next_map;
    if(low<t->map_base || low>=t->guard_va)low=t->map_base;
    for(int pass=0;pass<2;pass++){
        for(uint64_t p=low;p<t->guard_va;p+=PAGE){
            if(len>t->guard_va-low)break;
            uint64_t *slot=leaf(t->root,p,0);
            if(slot && *slot)low=p+PAGE;
            else if(p+PAGE-low>=len)return low;
        }
        if(t->next_map==t->map_base)break;
        low=t->map_base;
    }
    return 0;
}
long remap_user(Task *t,uint64_t addr,size_t old,size_t size,uint64_t options){
    if(!old || !size || addr%PAGE || options>1 || old>MAP_LIMIT || size>MAP_LIMIT)
        return -22;
    old=UP(old);size=UP(size);
    if(!range(addr,old) || addr>=t->guard_va || old>t->guard_va-addr)return -14;
    uint64_t flags=0;
    for(uint64_t p=addr;p<addr+old;p+=PAGE){
        uint64_t *e=leaf(t->root,p,0);
        if(!e || !(*e&ANON) || (*e&BORROWED))return -14;
        uint64_t attrs=*e&(OWNER|WRITE|NX|ANON);
        if(p!=addr && attrs!=flags)return -14;
        flags=attrs;
    }
    if(size<=old){
        if(size!=old)unmap_user(t,addr+size,old-size);
        return addr;
    }
    if(size<=t->guard_va-addr && !mapped(t,addr+old,size-old)){
        if(!map_user(t,addr+old,size-old,flags,NULL,0,0))return -12;
        if(t->next_map==addr+old)t->next_map=addr+size;
        return addr;
    }
    if(!(options&1))return -12;
    uint64_t dest=map_gap(t,size);
    if(!dest)return -12;
    /* Reserve all destination page tables before touching the old PTEs.
       If a subsequent allocation fails, the caller still owns its map. */
    for(size_t n=0;n<old;n+=PAGE){
        if(sys.free_pages<=RESERVE+2 || !leaf(t->root,dest+n,1))return -12;
    }
    if(!map_user(t,dest+old,size-old,flags,NULL,0,0))return -12;
    for(size_t n=0;n<old;n+=PAGE){
        uint64_t *a=leaf(t->root,addr+n,0),*b=leaf(t->root,dest+n,0);
        *b=*a;
        *a=0;
        flush_page(addr+n);flush_page(dest+n);
    }
    t->next_map=dest+size;
    return dest;
}
long advise_user(Task *t,uint64_t addr,size_t len,int advice){
    if(addr%PAGE || len>MAP_LIMIT || !range(addr,len))return -22;
    switch(advice){
    case 0:case 1:case 2:case 3:case 8:case 14:case 15:case 16:case 17:
        /* Hints only. Aster has no swap, huge user pages or core dumps. */
        return 0;
    case 4:
        for(uint64_t p=addr;p<addr+len;p+=PAGE){
            uint64_t *e=leaf(t->root,p,0);
            if(!e || !*e)return -12;
            if(!(*e&ANON) || (*e&BORROWED))return -22;
        }
        for(uint64_t p=addr;p<addr+len;p+=PAGE){
            uint64_t *e=leaf(t->root,p,0);
            memset(physical(*e&MASK),0,PAGE);
        }
        return 0;
    default:return -22;
    }
}
int write_user(Task *t,uint64_t dest,const void *src,size_t n){
    if(!range(dest,n))return 0;
    while(n){
        uint64_t *e=leaf(t->root,dest,0);
        if(!e || (*e&7)!=7)return 0;
        size_t k=PAGE-dest%PAGE;
        if(k>n)k=n;
        memcpy(physical((*e&MASK)+dest%PAGE),src,k);
        dest+=k;src=(const char*)src+k;n-=k;
    }
    return 1;
}
static void free_tables(uint64_t addr,int level){
    uint64_t *p=table(addr);
    for(int i=0;i<512;i++){
        if(!p[i])continue;
        if(level==1){if(!(p[i]&BORROWED))page_release(p[i]);}
        else if(p[i]&OWNER)free_tables(p[i],level-1);
    }
    page_release(addr);
}
void unload(Task *t) {
    if(t->root)free_tables(t->root,4);
    t->root=0; t->alive=0; t->hosted=0; t->tls=0;
}
typedef struct PACKED {
    uint8_t ident[16];
    uint16_t type, machine;
    uint32_t version;
    uint64_t entry, phoff, shoff;
    uint32_t flags;
    uint16_t headsize, phsize, count, shsize, shcount, shstr;
} Elf;
typedef struct PACKED {
    uint32_t type, flags;
    uint64_t offset, va, pa, filesz, memsz, align;
} Segment;
enum { MAX_SEGMENTS=64, PT_LOAD=1, PT_INTERP=3, PT_GNU_STACK=0x6474e551, PF_X=1, PF_W=2 };

/* Snapshot and check the whole program table before allocating the first
   page. Aster grants permissions per page, so two load segments cannot
   share even part of a page. Check the unbiased ranges first. */
static int inspect_elf(const Image *src, int hosted, Elf *elf, Segment *segments,
                       uint64_t *alignment, uint64_t *low, uint64_t *high){
    if(!image_read(src,0,elf,sizeof *elf) ||
       memcmp(elf->ident,"\177ELF\2\1\1",7) || elf->machine!=62 || elf->version!=1 ||
       (elf->type!=2 && (!hosted || elf->type!=3)) || elf->headsize!=sizeof *elf ||
       elf->phsize!=sizeof(Segment) || !elf->count || elf->count>MAX_SEGMENTS ||
       elf->phoff<sizeof *elf || !image_read(src,elf->phoff,segments,elf->count*sizeof(Segment)))
        return 0;
    *alignment=PAGE;
    *low=USER_HI;
    *high=0;
    int valid_entry=0;
    for(unsigned i=0;i<elf->count;i++){
        const Segment *s=segments+i;
        if(s->type==PT_INTERP || (s->type==PT_GNU_STACK && (s->flags&PF_X)))return 0;
        if(s->type!=PT_LOAD)continue;
        if(s->filesz>s->memsz)return 0;
        if(!s->memsz)continue;
        if(s->offset>src->size || s->filesz>src->size-s->offset ||
           (s->align>1 && ((s->align&(s->align-1)) || s->offset%s->align!=s->va%s->align)) ||
           (s->flags&PF_X && ((s->flags&PF_W) || !s->filesz)) ||
           s->va>=USER_HI || s->memsz>USER_HI-s->va || s->offset%PAGE!=s->va%PAGE)
            return 0;
        uint64_t end=UP(s->va+s->memsz);
        for(unsigned j=0;j<i;j++){
            const Segment *prev=segments+j;
            if(prev->type==PT_LOAD && prev->memsz && prev->va<end &&
               s->va<UP(prev->va+prev->memsz))return 0;
        }
        if(s->va<*low)*low=s->va;
        if(end>*high)*high=end;
        if(s->align>*alignment)*alignment=s->align;
        if((s->flags&PF_X) && elf->entry>=s->va && elf->entry-s->va<s->filesz)
            valid_entry=1;
    }
    return valid_entry;
}

static int initial_stack(Task *t,const char *const *argv, uint64_t entry,
                         uint64_t phdr,unsigned count,uint64_t top) {
    /* The default qemu64 CPU lacks RDRAND. Supply CPython a variable hash
       seed for dictionary hashing only. Keep getrandom unavailable when we
       lack real entropy: never return clock samples as cryptographic bytes. */
    uint64_t noise[2];
    int strong=stack_seed(noise);
    char seed[40];
    fmt(seed,sizeof seed,"PYTHONHASHSEED=%u",(unsigned)(noise[0]%4294967294UL)+1);
    const char *const env[]={"PATH=/bin:/usr/bin","HOME=/work","TMPDIR=/tmp",
        "LANG=C.UTF-8","PYTHONHOME=/usr","PYTHONDONTWRITEBYTECODE=1","PYTHONUNBUFFERED=1",
        "PYTHONNOUSERSITE=1","TZ=UTC","TERM=dumb",strong?NULL:seed,NULL};
    uint64_t words[160]={0};
    int n=1;
    for(int j=0;j<2;j++){
        const char *const *a=j?env:argv;
        for(;*a;a++){
            if(n>122)return 0;
            size_t len=strlen(*a)+1;
            top-=len;
            if(!write_user(t,top,*a,len))return 0;
            words[n++]=top;
        }
        if(!j)words[0]=n-1;
        n++;
    }
    top-=sizeof noise;
    if(!write_user(t,top,noise,sizeof noise))return 0;
    const uint64_t aux[]={3,phdr,4,sizeof(Segment),5,count,6,PAGE,7,0,9,entry,
        11,1000,12,1000,13,1000,14,1000,17,HZ,23,0,25,top,31,words[1],0,0};
    memcpy(words+n,aux,sizeof aux);
    size_t bytes=n*8+sizeof aux;
    top=(top-bytes)&~15UL;
    if(!write_user(t,top,words,bytes))return 0;
    t->regs->rsp=top;
    return 1;
}
int load_image(Task *t,const Image *src,const char *const *argv) {
    Elf elf;
    Segment segments[MAX_SEGMENTS];
    uint64_t align,low,brk;
    if(t->root || sys.free_pages<reserve(t)+8 ||
       !inspect_elf(src,!!argv,&elf,segments,&align,&low,&brk))return 0;
    /* Diversify each address space independently of the bytes placed in
       AT_RANDOM. Without an entropy source this is only a timing salt.
       Fixed-address ELF images retain their link addresses. Align every
       dynamic image's bias to the largest requested PT_LOAD alignment. */
    uint64_t layout[2],bias=0;
    stack_seed(layout);
    if(elf.type==3){
        if(align>0x100000000UL)return 0;
        bias=(0x100000000UL+(layout[0]&0x3fffff)*PAGE)&~(align-1);
    }
    uint64_t top=argv?USER_HI-0x100000-((layout[0]>>26)&0x3fffff)*PAGE:
                      LIMIT-((layout[0]>>26)&0x7ff)*PAGE;
    uint64_t stack=argv?2UL*1024*1024:32*PAGE;
    brk+=bias;
    if(low+bias<USER_LO || brk>top-stack-PAGE)return 0;
    t->guard_va=top-stack-PAGE;
    t->hosted=!!argv;
    t->resident=t->peak=0;
    t->root=page_alloc();
    uint64_t l3=page_alloc(),l2=page_alloc();
    table(t->root)[0]=l3|7;
    table(t->root)[256]=bootl4[256];
    table(l3)[0]=l2|7;
    table(l2)[0]=bootl2[0];
    table(l2)[1]=bootl2[1];
    uint64_t phdr=0;
    for(unsigned i=0;i<elf.count;i++) {
        Segment s=segments[i];
        if(s.type!=PT_LOAD || !s.memsz)continue;
        uint64_t perm=OWNER|(s.flags&PF_W?WRITE:0)|(s.flags&PF_X?0:NX);
        if(!map_user(t,s.va+bias,s.memsz,perm,src,s.offset,s.filesz))goto fail;
        if(elf.phoff>=s.offset && elf.phoff+elf.count*sizeof s<=s.offset+s.filesz)
            phdr=s.va+bias+(elf.phoff-s.offset);
    }
    if(!map_user(t,top-stack,stack,OWNER|WRITE|NX,NULL,0,0))goto fail;
    Frame *r=(Frame*)(t->stack+KSTACK)-1;
    memset(r,0,sizeof *r);
    r->rip=elf.entry+bias;r->rsp=top-8;r->cs=35;r->ss=27;r->flags=0x202;
    t->regs=r;
    if(argv && !initial_stack(t,argv,r->rip,phdr,phdr?elf.count:0,top))goto fail;
    uint64_t heap_gap=((layout[1]>>28)&0x3fff)*PAGE;
    if(argv && brk+heap_gap+0x10000000UL<t->guard_va)brk+=heap_gap;
    t->brk_start=t->brk_end=brk;
    uint64_t mappings=brk+0x11000000UL,offset=(layout[1]&0x7fffff)*PAGE;
    if(mappings<0x100000000UL)mappings=0x100000000UL;
    if(argv && mappings+offset+MAP_LIMIT<t->guard_va)mappings+=offset;
    t->map_base=t->next_map=mappings;
    t->alive=1;t->wake=t->ticks=t->tls=0;
    t->tid=42;t->clear_tid=t->futex=t->io_deadline=0;t->yield=0;
    memset(t->fx,0,sizeof t->fx);
    *(uint16_t*)t->fx=0x37f;
    *(uint32_t*)(t->fx+24)=0x1f80;
    return 1;
fail:
    unload(t);return 0;
}
void load_elf(Task *t,const uint8_t *src,size_t len){
    Image file={src,len,NULL};
    if(!load_image(t,&file,NULL))panic("Embedded ELF rejected");
}
static int audit_tree(uint64_t page,int level,int *code){
    uint64_t *a=table(page);
    for(int i=0;i<512;i++)if(a[i] && (a[i]&OWNER)){
        if(level==1 && (a[i]&(CODE|BORROWED)) && (a[i]&WRITE))return 0;
        if(level>1) { if(!audit_tree(a[i],level-1,code))return 0; }
        else if(!(a[i]&NX)){
            if(!(a[i]&CODE) || (a[i]&(WRITE|ANON)))return 0;
            (*code)++;
        }
    }
    return 1;
}
int audit_memory(int id) {
    uint64_t cr0,efer_low,efer_high;
    __asm__ volatile("mov %%cr0,%0":"=r"(cr0));
    __asm__ volatile("rdmsr":"=a"(efer_low),"=d"(efer_high):"c"(0xc0000080u));
    if(!(cr0&0x10000)||!(efer_low&0x800)||first[0])return 0;
    for(int j=0;j<MAX_TASKS;j++) if(first[(uintptr_t)tasks[j].guard/PAGE])return 0;
    for(int i=1;i<1024;i++){
        uint64_t p=i*PAGE, flags=first[i]&(NX|7);
        if(p>=0x100000 && p<(uintptr_t)__ro_start){if(flags!=1)return 0;}
        else if(p>=(uintptr_t)__ro_start && p<(uintptr_t)__data_start){if(flags!=(NX|1))return 0;}
        else if(flags && flags!=(NX|3))return 0;
    }
    uint64_t root=tasks[id].root;
    uint64_t *l4=table(root),*l3=table(l4[0]),*l2=table(l3[0]);
    if((l4[256]&OWNER)||(l2[0]&OWNER)||(l2[1]&OWNER))return 0;
    int code=0;
    uint64_t *gap=leaf(root,tasks[id].guard_va,0);
    return audit_tree(root,4,&code) && code && (!gap || !*gap);
}

/* A paged window over the optional tool drive. Only the kernel can address
   these pages. Allocation failure leaves the existing cache intact. */
void cache_release(size_t off,size_t len){
    for(size_t p=off;p<off+len;p+=PAGE){
        uint64_t dir=cache[p/HUGE];
        if(!dir)continue;
        uint64_t *leaf=table(dir)+(p/PAGE)%512;
        if(*leaf){
            page_release(*leaf);*leaf=0;
            if(--cache_used[p/HUGE]==0){
                cache[p/HUGE]=0;
                page_release(dir);
            }
            flush_page(CACHE_BASE+p);
        }
    }
}
void *cache_map(size_t off,size_t len){
    if(off%PAGE || off>=1UL<<30 || len>(1UL<<30)-off || UP(len)/PAGE+RESERVE+512>=sys.free_pages)return NULL;
    for(size_t p=off;p<off+len;p+=PAGE){
        uint64_t *dir=cache+p/HUGE;
        if(!*dir)*dir=page_alloc()|3|NX;
        uint64_t *leaf=table(*dir)+(p/PAGE)%512;
        if(*leaf){cache_release(off,p-off);return NULL;}
        *leaf=page_alloc()|3|NX;
        cache_used[p/HUGE]++;
        flush_page(CACHE_BASE+p);
    }
    return (void*)(CACHE_BASE+off);
}
