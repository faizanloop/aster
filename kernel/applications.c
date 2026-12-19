/* SPDX-License-Identifier: GPL-2.0-only */
#include "kernel.h"
#include "monocypher-ed25519.h"

/* An application disk can be replaced without linking a new kernel.
   Trust comes from a public key in the boot pack, never from that disk. */
typedef struct {
    uint8_t magic[8];
    uint32_t version, count;
    uint64_t length;
    uint8_t key[32],digest[32],signature[64],padding[360];
} Envelope;
typedef struct {
    ProgramInfo program;
    uint32_t reserved;
    uint64_t offset,length;
    uint8_t sha[32];
} Entry;
_Static_assert(sizeof(Envelope)==512 && offsetof(Envelope,signature)==88,"signed header");
_Static_assert(sizeof(Entry)==192 && sizeof(ProgramInfo)==140,"signed index");
#define APP_REGION (800UL*1024*1024)
#define LARGEST_APP (8UL*1024*1024)
static Entry table[PROGRAM_LIMIT];
static size_t resident;

static int trusted(const uint8_t *public_key){
    const char *keys[]={"/trust/apps.ed25519","/trust/owner.ed25519"};
    for(unsigned i=0;i<sizeof keys/sizeof *keys;i++){
        int id=pack_find(keys[i]);size_t length;
        const uint8_t *p=id>=0?pack_get(id,&length):NULL;
        if(p && length==32 && !memcmp(p,public_key,32))return 1;
    }
    return 0;
}
static int string_field(const char *s,size_t n,int id){
    if(!*s || s[n-1] || (id && *s=='.'))return 0;
    int end=0;
    for(size_t i=0;i<n;i++){
        char c=s[i];
        if(!c){end=1;continue;}
        if(end || c<32 || c>126)return 0;
        if(id && !(c>='a' && c<='z') && !(c>='A' && c<='Z') && !(c>='0' && c<='9') &&
           c!='.' && c!='-' && c!='_')return 0;
    }
    return 1;
}
static int valid(const ProgramInfo *p){
    char path[40];
    if(!string_field(p->name,sizeof p->name,1) || !string_field(p->title,sizeof p->title,0) ||
       !string_field(p->version,sizeof p->version,0) || !string_field(p->summary,sizeof p->summary,0))
        return 0;
    fmt(path,sizeof path,"/apps/%s",p->name);
    if(pack_find(path)>=0 || p->abi<1 || p->abi>3)return 0;
    return p->capabilities==0 || (p->capabilities==1 && p->abi==2);
}
void applications_init(void){
    uint64_t size=application_bytes();
    if(!size)return;
    Envelope h;
    if(size>128UL*1024*1024 || !application_read(0,&h,sizeof h) ||
       memcmp(h.magic,"ASTAPP01",8) || h.version!=1 || h.count>PROGRAM_LIMIT || h.length!=size)
        goto invalid;
    for(size_t i=0;i<sizeof h.padding;i++)if(h.padding[i])goto invalid;
    if(!trusted(h.key) || crypto_ed25519_check(h.signature,h.key,(const uint8_t*)&h,88)){
        logline("apps: untrusted signer or invalid Ed25519 signature");
        return;
    }
    size_t len=h.count*sizeof(Entry);
    if(!application_read(512,table,len) || !digest_ok(table,len,h.digest))goto invalid;
    uint64_t last=512+len;
    for(unsigned i=0;i<h.count;i++){
        Entry *e=table+i;
        if(!valid(&e->program) || e->reserved || e->offset%PAGE || e->offset<last ||
           e->length<64 || e->length>LARGEST_APP || e->offset>size ||
           e->length>size-e->offset ||
           (i && strcmp(e[-1].program.name,e->program.name)>=0))goto invalid;
        last=e->offset+e->length;
    }
    sys.program_count=h.count;
    lognum("apps: verified Ed25519 catalog, entries ",h.count);
    return;
invalid:
    logline("apps: malformed or damaged application catalog");
}
const ProgramInfo *application_info(unsigned id){
    return id<sys.program_count?&table[id].program:NULL;
}
void application_close(void){
    if(resident)cache_release(APP_REGION,resident);
    resident=0;
}
int application_open(const char *name,Image *file,ProgramInfo *info){
    for(unsigned i=0;i<sys.program_count;i++){
        const Entry *e=table+i;
        if(strcmp(name,e->program.name))continue;
        uint8_t *data=cache_map(APP_REGION,e->length);
        if(!data)return -12;
        resident=e->length;
        if(!application_read(e->offset,data,resident) || !digest_ok(data,resident,e->sha)){
            application_close();
            logline("apps: refused executable with invalid SHA-256");
            return -5;
        }
        *file=(Image){data,resident,NULL};
        *info=e->program;
        return 1;
    }
    return 0;
}
