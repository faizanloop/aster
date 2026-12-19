/* SPDX-License-Identifier: GPL-2.0-only */
#include "kernel.h"

/* Local, untrusted executable storage. A build is never treated as a
   signed application and has no special privileges. Keep one of fifteen
   slots vacant for copy-on-write rebuilding, even on a full volume. */
#define SLOTS (BUILD_LIMIT+1)
#define BINARY_LIMIT (4UL*1024*1024)
#define BINARY_WINDOW (832UL*1024*1024)
#define BASE_LBA(i) (((i)+1)*(BINARY_LIMIT/512))
#define INDEX_LBA(bank) (8+8*(bank))
typedef struct {
    BuildInfo info;
    uint8_t sha[32],reserved[40];
} Item;
typedef struct {
    Item item[SLOTS+1];
} Directory;
typedef struct {
    uint8_t magic[8];
    uint64_t generation;
    uint32_t slots,stride;
    uint8_t padding[456],digest[32];
} Header;
_Static_assert(sizeof(Directory)==2048 && sizeof(Item)==128 && sizeof(Header)==512,"Build disk ABI");
_Static_assert(BASE_LBA(SLOTS)<=131072,"Build disk size");
static int active;
static Directory installed,update;
static size_t resident;
static int compiler(unsigned kind){
    return kind==APP_CXX || kind==APP_RS || kind==APP_CC || kind==APP_GCC;
}
static int validate_directory(const Directory *dir){
    unsigned found=0;
    for(int i=0;i<=SLOTS;i++){
        const Item *it=dir->item+i;
        const BuildInfo *info=&it->info;
        if(!info->name[0]){
            if(memcmp(it,&(Item){0},sizeof *it))return -1;
            continue;
        }
        if(i==SLOTS || ++found>BUILD_LIMIT || !store_name(info->name) || !store_name(info->source)
           || !compiler(info->kind) || info->size<64 || info->size>BINARY_LIMIT ||
           memcmp(it->reserved,(uint8_t[40]){0},40))return -1;
        for(int j=0;j<i;j++)if(!strcmp(info->name,dir->item[j].info.name))return -1;
    }
    return found;
}
static void digest(const Header *h,const Directory *dir,uint8_t out[32]){
    Digest d;
    digest_begin(&d);
    digest_append(&d,h,offsetof(Header,digest));
    digest_append(&d,dir,sizeof *dir);
    digest_end(&d,out);
}
static int mount(int bank) {
    Header h;
    int base=INDEX_LBA(bank);
    if(!build_transfer(base,&h,1,0))return -1;
    if(!memcmp(&h,&(Header){0},sizeof h))return 0;
    if(memcmp(h.magic,"ASTIDX01",8) || !h.generation || h.slots!=SLOTS || h.stride!=sizeof(Item) ||
       !build_transfer(base+1,&update,sizeof update/512,0))return -1;
    uint8_t expected[32];
    digest(&h,&update,expected);
    if(memcmp(expected,h.digest,32))return -1;
    int n=validate_directory(&update);
    if(n<0)return -1;
    if(h.generation>sys.build_version){
        sys.build_version=h.generation;
        sys.build_count=n;
        installed=update;active=bank;
    }
    return 1;
}
void builds_init(void){
    if(!build_attached())return;
    int a=mount(0),b=mount(1);
    if((a<0 || b<0) && !sys.build_version){
        sys.build_state=READ_FAIL;
        logline("builds: damaged catalog, volume disabled");
        return;
    }
    sys.build_state=STORED;
    if(a<0 || b<0)logline("builds: rolled back a damaged catalog");
    lognum("builds: mounted generation ",sys.build_version);
}
static int commit(void){
    if(sys.build_state!=STORED || sys.build_version==UINT64_MAX)return ERR_DISK;
    int n=validate_directory(&update);
    if(n<0)return ERR_SIZE;
    Header h={.magic="ASTIDX01",.generation=sys.build_version+1,.slots=SLOTS,.stride=sizeof(Item)};
    digest(&h,&update,h.digest);
    int base=INDEX_LBA(active^1);
    if(!build_transfer(base+1,&update,sizeof update/512,1) || !build_transfer(base,&h,1,1)){
        sys.build_state=READ_FAIL;return ERR_DISK;
    }
    installed=update;active^=1;
    sys.build_version=h.generation;sys.build_count=n;
    lognum("builds: committed generation ",sys.build_version);
    return OK;
}
static int slot(const char *name){
    for(int i=0;i<SLOTS;i++)if(!strcmp(name,installed.item[i].info.name))return i;
    return -1;
}
int builds_check(const char *name,int replace){
    if(sys.build_state!=STORED)return ERR_DISK;
    if(!store_name(name))return ERR_NAME;
    int old=slot(name);
    if(replace)return old>=0?OK:ERR_MISSING;
    if(old>=0)return ERR_EXISTS;
    return sys.build_count<BUILD_LIMIT?OK:ERR_FULL;
}
int builds_publish(const char *name,const char *source,unsigned kind,const Image *file,int replace){
    int rc=builds_check(name,replace);
    if(rc<0)return rc;
    if(!store_name(source) || !compiler(kind) || file->size<64 || file->size>BINARY_LIMIT)return ERR_SIZE;
    int next=slot("");
    if(next<0)return ERR_FULL;
    /* Neither the old catalog nor the executable it references is touched
       before the replacement image and index reach stable storage. */
    update=installed;
    if(replace)memset(&update.item[slot(name)],0,sizeof(Item));
    Item *it=update.item+next;
    copy(it->info.name,name,MAX_NAME);copy(it->info.source,source,MAX_NAME);
    it->info.kind=kind;it->info.size=file->size;
    uint8_t *p=cache_map(BINARY_WINDOW,file->size);
    if(!p)return ERR_FULL;
    int ok=image_read(file,0,p,file->size);
    if(ok){
        Digest d;
        digest_begin(&d);digest_append(&d,p,file->size);digest_end(&d,it->sha);
        ok=build_transfer(BASE_LBA(next),p,(file->size+511)/512,1);
    }
    cache_release(BINARY_WINDOW,file->size);
    if(!ok){sys.build_state=READ_FAIL;return ERR_DISK;}
    return commit();
}
void builds_close(void){
    if(resident)cache_release(BINARY_WINDOW,resident);
    resident=0;
}
int builds_open(const char *name,Image *image){
    if(!store_name(name))return ERR_NAME;
    int i=slot(name);
    if(i<0)return ERR_MISSING;
    const Item *it=installed.item+i;
    uint8_t *data=cache_map(BINARY_WINDOW,it->info.size);
    if(!data)return ERR_FULL;
    resident=it->info.size;
    if(!build_transfer(BASE_LBA(i),data,(resident+511)/512,0) ||
       !digest_ok(data,resident,it->sha)){
        logline("builds: rejected damaged local executable");
        builds_close();return ERR_DISK;
    }
    *image=(Image){data,resident,NULL};
    return 0;
}
long builds_call(unsigned op,uint64_t ptr){
    if(op==SYS_BUILD_LIST){
        if(!access_ok(ptr,sizeof(BuildInfo)*BUILD_LIMIT,1))return ERR_POINTER;
        BuildInfo dest[BUILD_LIMIT];
        int n=0;
        for(int i=0;i<SLOTS;i++)if(installed.item[i].info.name[0])
            dest[n++]=installed.item[i].info;
        copy_to_user(ptr,dest,n*sizeof(BuildInfo));
        return n;
    }
    if(op!=SYS_BUILD_DELETE || current!=SHELL)return ERR_ACCESS;
    char name[MAX_NAME];
    if(!copy_from_user(name,ptr,sizeof name))return ERR_POINTER;
    if(!store_name(name))return ERR_NAME;
    int i=slot(name);
    if(i<0)return ERR_MISSING;
    update=installed;
    memset(&update.item[i],0,sizeof(Item));
    return commit();
}
