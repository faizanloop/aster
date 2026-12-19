/* SPDX-License-Identifier: GPL-2.0-only */
#include "kernel.h"

typedef struct {
    char magic[8];
    uint32_t abi, header_size, count, entry_size;
    uint64_t total;
    uint8_t digest[32];
} Header;
typedef struct {
    char name[144];
    uint64_t offset, size;
    uint8_t digest[32];
} Entry;
_Static_assert(sizeof(Header) == 64 && sizeof(Entry) == 192, "pack ABI");
#define PACK_FILES 16384
typedef struct {
    const uint8_t *base;
    const Entry *index;
    unsigned count;
    uint8_t checked[PACK_FILES];
} Catalog;
static Catalog built,extra;
static uint32_t cache_offsets[PACK_FILES];
static const uint8_t *cached[PACK_FILES];

static int valid_path(const char *s) {
    if (*s != '/')
        return 0;
    for (int i = 1; i < 144; i++) {
        if (s[i - 1] == '/' &&
            (!s[i] || s[i] == '/' ||
             (s[i] == '.' && (i == 143 || !s[i + 1] || s[i + 1] == '/' ||
                              (s[i + 1] == '.' && (i >= 142 || !s[i + 2] || s[i + 2] == '/'))))))
            return 0;
        if (!s[i])
            return 1;
        if (s[i] < 32 || s[i] > 126)
            return 0;
    }
    return 0;
}
static int mount(Catalog *cat,const uint8_t *data, size_t len) {
    const Header *h = (const Header *)data;
    if (len < sizeof *h || memcmp(h->magic, "ASTERPK1", 8) || h->abi != 1 ||
        h->header_size != sizeof(Header) || h->entry_size != sizeof(Entry) || !h->count ||
        h->count > PACK_FILES || h->total > len || len - h->total >= 32768)
        return 0;
    size_t table_size = h->count * sizeof(Entry);
    uint64_t last = sizeof(Header) + table_size;
    const Entry *files = (const Entry *)(h + 1);
    if (last > h->total || !digest_ok(files, table_size, h->digest))
        return 0;
    for (unsigned i = 0; i < h->count; i++) {
        const Entry *e = files + i;
        if (!valid_path(e->name) || (i && strcmp(e[-1].name, e->name) >= 0) || e->offset < last ||
            e->offset > h->total || e->size > h->total - e->offset)
            return 0;
        last = e->offset + e->size;
    }
    cat->index = files;
    cat->base = data;
    cat->count = h->count;
    return 1;
}
void pack_init(const uint8_t *data, size_t len) {
    if (!mount(&built,data, len))
        logline("pack: invalid catalog, extended tools disabled");
    else
        lognum("pack: checked application catalog, entries ", built.count);
}
void pack_extra(void){
    size_t len=volume_bytes();
    if(!len)return;
    Header h;
    if(!volume_read(0,&h,sizeof h) || memcmp(h.magic,"ASTERPK1",8) ||
       h.count>PACK_FILES || !h.count || h.total!=len)return;
    size_t size=sizeof h+h.count*sizeof(Entry);
    if(size>len)return;
    uint8_t *dir=cache_map(0,size);
    if(!dir)return;
    if(!volume_read(0,dir,size) || memcmp(dir,&h,sizeof h) || !mount(&extra,dir,len)){
        cache_release(0,size);
        logline("virtio: rejected application catalog");
        return;
    }
    /* The external tool drive may never supply a trust root or install
       applications by masquerading as the firmware's built-in pack. */
    for(unsigned i=0;i<extra.count;i++){
        const char *name=extra.index[i].name;
        if(!starts(name,"/bin/") && !starts(name,"/cxx/") && !starts(name,"/gcc/") &&
           !starts(name,"/usr/lib/") && !starts(name,"/rust/")){
            extra.count=0;cache_release(0,size);
            logline("virtio: invalid tool namespace");return;
        }
    }
    const uint8_t *anchor=NULL;
    size_t n=0;
    int id=pack_find("/trust/tools.sha256");
    if(id>=0 && (unsigned)id<built.count)anchor=pack_get(id,&n);
    if(!anchor || n!=32 || memcmp(anchor,h.digest,32)){
        cache_release(0,size);
        extra.count=0;
        logline("virtio: untrusted tools catalog, refusing volume");
        return;
    }
    size_t pos=UP(size);
    for(unsigned i=0;i<extra.count;i++) {
        cache_offsets[i]=pos;
        pos+=UP(extra.index[i].size);
        if(pos>768UL*1024*1024){
            extra.count=0;cache_release(0,size);return;
        }
    }
    lognum("virtio: checked read-only tools, entries ",extra.count);
}
const char *pack_name(unsigned i) {
    if(i<built.count)return built.index[i].name;
    i-=built.count;
    return i<extra.count?extra.index[i].name:NULL;
}
static int find(Catalog *cat,const char *name) {
    int lo=0,hi=cat->count;
    while(lo<hi) {
        int mid=(lo+hi)/2;
        int r=strcmp(name,cat->index[mid].name);
        if(!r)return mid;
        if(r<0)hi=mid;else lo=mid+1;
    }
    return -1;
}
int pack_find(const char *name){
    int i=find(&built,name);
    if(i>=0)return i;
    i=find(&extra,name);
    return i>=0 ? (int)built.count+i:-1;
}
int pack_dir(const char *name) {
    size_t n=strlen(name);
    if(n==1 && *name=='/')return 1;
    if(n>=143)return 0;
    char prefix[145];
    memcpy(prefix,name,n);
    prefix[n++]='/';prefix[n]=0;
    const Catalog *cats[]={&built,&extra};
    for(int i=0;i<2;i++){
        const Catalog *cat=cats[i];
        unsigned lo=0,hi=cat->count;
        while(lo<hi){
            unsigned mid=(lo+hi)/2;
            if(strcmp(cat->index[mid].name,prefix)<0)lo=mid+1;
            else hi=mid;
        }
        if(lo<cat->count && starts(cat->index[lo].name,prefix))return 1;
    }
    return 0;
}
int pack_first_directory(unsigned index,size_t length){
    const char *path=pack_name(index);
    if(!path || !length || length>=144)return 0;
    char prefix[144];
    memcpy(prefix,path,length);
    prefix[length]=0;
    if(index && starts(pack_name(index-1),prefix))return 0;
    if(index<built.count)return 1;
    /* The external volume may share the first component of a path
       with a directory already listed from the boot catalog. */
    unsigned lo=0,hi=built.count;
    while(lo<hi){
        unsigned mid=(lo+hi)/2;
        if(strcmp(built.index[mid].name,prefix)<0)lo=mid+1;
        else hi=mid;
    }
    return lo==built.count || !starts(built.index[lo].name,prefix);
}
const uint8_t *pack_get(unsigned i,size_t *size) {
    Catalog *cat=&built;
    if(i>=built.count){cat=&extra;i-=built.count;}
    if(i>=cat->count || cat->checked[i]==2)return NULL;
    const Entry *e=cat->index+i;
    const uint8_t *data;
    if(cat==&extra){
        if(!cached[i]){
            /* Large compiler components must come through pack_prepare.
               An ordinary stat or open must never pin the CPU for the
               duration of a multi-hundred-megabyte volume read. */
            if(e->size>1024*1024)return NULL;
            void *dest=cache_map(cache_offsets[i],e->size);
            if(!dest)return NULL;
            if(!volume_read(e->offset,dest,e->size)){
                cache_release(cache_offsets[i],e->size);return NULL;
            }
            cached[i]=dest;
        }
        data=cached[i];
    }else data=cat->base+e->offset;
    if(!cat->checked[i]){
        cat->checked[i]=digest_ok(data,e->size,e->digest)?1:2;
        if(cat->checked[i]!=1)logline("pack: file failed SHA-256 verification");
    }
    if(cat->checked[i]!=1)return NULL;
    *size=e->size;
    return data;
}
/* Yield between bounded transfers. The requesting shell or desktop calls us
   again on its next service pass, so Esc and other programs remain responsive
   during the first cold load of an out-of-line compiler. No partial buffer is
   ever published as a checked file. */
static struct {
    unsigned id,started;
    size_t done,total,pos;
    uint8_t *data;
    Digest hash;
} prep;
static int wanted(unsigned i,unsigned kind){
    const Entry *e=extra.index+i;
    if(e->size<128*1024 || extra.checked[i]==1)return 0;
    const char *name=e->name;
    if(!strcmp(name,"/bin/ld") || starts(name,"/usr/lib/libgcc"))return 1;
    if(kind==APP_RS)return starts(name,"/rust/") || !strcmp(name,"/usr/lib/libstdlib.a") || !strcmp(name,"/bin/musl");
    if(kind==APP_GCC)return !strcmp(name,"/bin/cc1") || !strcmp(name,"/bin/as");
    return !strcmp(name,"/bin/cxx") || !strcmp(name,"/bin/as") || !strcmp(name,"/usr/lib/libstdc++.a");
}
unsigned pack_progress(void){
    return prep.total?(unsigned)(100*prep.done/prep.total):100;
}
static void drop_cached(unsigned i){
    if(!cached[i])return;
    cache_release(cache_offsets[i],extra.index[i].size);
    cached[i]=NULL;
    if(extra.checked[i]==1)extra.checked[i]=0;
}
int pack_prepare(unsigned kind){
    if(kind!=APP_RS && kind!=APP_CXX && kind!=APP_GCC)return 1;
    if(!prep.started){
        prep.started=1;
        for(unsigned i=0;i<extra.count;i++)
            if(wanted(i,kind))prep.total+=extra.index[i].size;
        /* A completed job cannot retain handles or memory mappings into
           the next job. Evict cold files before refusing a low-RAM start. */
        if(prep.total/PAGE+16384>sys.free_pages){
            for(unsigned i=0;i<extra.count;i++)if(cached[i]){
                uint8_t saved=extra.checked[i];
                extra.checked[i]=0;
                int keep=wanted(i,kind);
                extra.checked[i]=saved;
                if(!keep)drop_cached(i);
            }
        }
        if(prep.total/PAGE+2048>sys.free_pages)return -12;
    }
    while(prep.id<extra.count && !wanted(prep.id,kind))prep.id++;
    if(prep.id>=extra.count)return 1;
    unsigned i=prep.id;
    const Entry *e=extra.index+i;
    if(extra.checked[i]==2)return -5;
    if(!prep.pos)digest_begin(&prep.hash);
    size_t n=e->size-prep.pos;
    if(n>256*1024)n=256*1024;
    uint8_t *part=cache_map(cache_offsets[i]+prep.pos,n);
    if(!part)return -12;
    if(!prep.pos)prep.data=part;
    if(!volume_read(e->offset+prep.pos,part,n)){
        cache_release(cache_offsets[i]+prep.pos,n);
        return -5;
    }
    digest_append(&prep.hash,part,n);
    prep.pos+=n;prep.done+=n;
    if(prep.pos==e->size){
        uint8_t hash[32];
        digest_end(&prep.hash,hash);
        if(memcmp(e->digest,hash,32)){
            logline("pack: file failed SHA-256 verification");
            extra.checked[i]=2;return -5;
        }
        extra.checked[i]=1;
        cached[i]=prep.data;
        prep.id++;prep.pos=0;
    }
    return 0;
}
void trim_cache(void){
    if(prep.pos)cache_release(cache_offsets[prep.id],prep.pos);
    memset(&prep,0,sizeof prep);
    /* No active handle may outlive its invocation. Under pressure release
       the optional disk cache when returning to the desktop. */
    if(sys.free_pages>sys.usable_pages/3)return;
    for(unsigned i=0;i<extra.count;i++)drop_cached(i);
}
