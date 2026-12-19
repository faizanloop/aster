/* SPDX-License-Identifier: GPL-2.0-only */
#include "kernel.h"

/* Optional recovery on explicitly labelled v2 disks. Two matching control
   sectors are required. An interruption while enabling or disabling the
   journal leaves it disabled. Recovery does not modify the Home index. */
enum { POLICY=8448, FIRST_COPY=8464, BODY=FILE_LEN/512, STRIDE=BODY+1 };
_Static_assert(FIRST_COPY+JOURNAL_SLOTS*2*STRIDE<=16384,"Recovery must fit v2");
typedef struct {
    char magic[8];
    uint64_t version;
    uint32_t slot,length,pos;
    int32_t mode;
    char name[MAX_NAME];
    uint8_t reserved[424],digest[32];
} DraftHeader;
_Static_assert(sizeof(DraftHeader)==512,"Draft header ABI");
static Draft buffer;
static uint64_t versions[JOURNAL_SLOTS];
static int sides[JOURNAL_SLOTS];

static int location(unsigned slot,int side) {
    return FIRST_COPY+(2*slot+side)*STRIDE;
}
static int valid_draft(const Draft *doc) {
    int k=doc->mode;
    if(k!=-1 && k!=APP_PY && (k<APP_JS || k>=APP_COUNT || k==APP_ELF || k==APP_LOCAL))return 0;
    if(*doc->name && !store_name(doc->name))return 0;
    if(doc->length>=FILE_LEN || doc->pos>doc->length || doc->text[doc->length])return 0;
    for(unsigned i=0;i<doc->length;i++){
        char c=doc->text[i];
        if(c!='\n' && (c<32 || c>126))return 0;
    }
    return 1;
}
static void checksum(const DraftHeader *header,uint8_t out[32]){
    Digest d;
    digest_begin(&d);
    digest_append(&d,header,offsetof(DraftHeader,digest));
    digest_append(&d,buffer.text,header->length);
    digest_end(&d,out);
}
static int read_copy(unsigned slot,int side,uint64_t *version){
    DraftHeader h;
    int base=location(slot,side);
    if(!journal_transfer(base,&h,1,0))return -1;
    if(!h.version && !memcmp(&h,&(DraftHeader){0},512))return 0;
    if(memcmp(h.magic,"ASTDRF02",8) || !h.version || h.slot!=slot || h.length>=FILE_LEN)return -1;
    if(h.length && !journal_transfer(base+1,buffer.text,(h.length+511)/512,0))return -1;
    uint8_t actual[32];
    checksum(&h,actual);
    if(memcmp(actual,h.digest,32))return -1;
    buffer.text[h.length]=0;
    buffer.pos=h.pos;buffer.length=h.length;buffer.mode=h.mode;
    memcpy(buffer.name,h.name,MAX_NAME);
    if(!valid_draft(&buffer))return -1;
    *version=h.version;
    return 1;
}
static int wipe(int lba,int count){
    static uint8_t zero[16384];
    while(count>0){
        int n=min(count,(int)sizeof zero/512);
        if(!journal_transfer(lba,zero,n,1))return 0;
        count-=n;lba+=n;
    }
    return 1;
}
static void policy_record(uint8_t out[512]){
    memset(out,0,512);
    memcpy(out,"ASTREC02",8);
    Digest d;
    digest_begin(&d);digest_append(&d,out,480);digest_end(&d,out+480);
}
void journal_mount(void){
    uint8_t raw[1024],expected[512];
    if(sys.home_version!=2 || sys.store!=STORED)return;
    if(!journal_transfer(POLICY,raw,2,0))return;
    policy_record(expected);
    if(memcmp(raw,expected,512) || memcmp(raw+512,expected,512)){
        if(memcmp(raw,(uint8_t[1024]){0},1024))logline("recovery: invalid policy, disabled");
        return;
    }
    sys.journal_enabled=1;
    for(unsigned i=0;i<JOURNAL_SLOTS;i++){
        for(int s=0;s<2;s++){
            uint64_t ver;
            int rc=read_copy(i,s,&ver);
            if(rc<0)sys.journal_degraded=1;
            if(rc>0 && ver>versions[i]){
                versions[i]=ver;sides[i]=s;sys.draft_mask|=1U<<i;
            }
        }
    }
    memset(&buffer,0,sizeof buffer);
    lognum("recovery: available slot mask ",sys.draft_mask);
    if(sys.journal_degraded)logline("recovery: damaged copy ignored");
}
static int failed(void) {
    sys.journal_degraded=1;
    logline("recovery: disk operation failed");
    memset(&buffer,0,sizeof buffer);
    return ERR_DISK;
}
static int toggle(int enabled) {
    if(sys.journal_enabled==enabled)return OK;
    /* Clearing the first sector revokes the grant before any erasure.
       A partially erased old session cannot authorize future writes. */
    if(!wipe(POLICY,2))return failed();
    sys.journal_enabled=sys.draft_mask=0;
    memset(versions,0,sizeof versions);
    memset(sides,0,sizeof sides);
    if(!wipe(FIRST_COPY,2*STRIDE*JOURNAL_SLOTS))return failed();
    if(enabled){
        uint8_t record[512];
        policy_record(record);
        if(!journal_transfer(POLICY,record,1,1) || !journal_transfer(POLICY+1,record,1,1))return failed();
    }
    sys.journal_enabled=enabled;
    sys.journal_degraded=0;
    logline(enabled?"recovery: enabled":"recovery: disabled");
    return OK;
}
long journal_call(uint64_t operation,uint64_t data) {
    if(sys.home_version!=2 || sys.store!=STORED)return ERR_DISK;
    if(operation==DRAFT_ON || operation==DRAFT_OFF)return toggle(operation==DRAFT_ON);
    if(!sys.journal_enabled || operation>=JOURNAL_SLOTS*256)return ERR_ACCESS;
    unsigned slot=operation>>8,action=operation&255;
    int bit=1U<<slot;
    if(action==DRAFT_ERASE){
        if(!wipe(location(slot,0),STRIDE*2))return failed();
        versions[slot]=0;sides[slot]=0;sys.draft_mask&=~bit;
        lognum("recovery: erased slot ",slot);
        return OK;
    }
    if(action==DRAFT_GET){
        if(!(sys.draft_mask&bit))return ERR_MISSING;
        if(!access_ok(data,sizeof buffer,1))return ERR_POINTER;
        uint64_t ver;
        if(read_copy(slot,sides[slot],&ver)!=1 || ver!=versions[slot])return failed();
        copy_to_user(data,&buffer,offsetof(Draft,text)+buffer.length+1);
        memset(&buffer,0,sizeof buffer);
        return OK;
    }
    if(action!=DRAFT_PUT)return ERR_ACCESS;
    if(!copy_from_user(&buffer,data,sizeof buffer))return ERR_POINTER;
    Draft *src=&buffer;
    if(!valid_draft(src)){memset(&buffer,0,sizeof buffer);return ERR_SIZE;}
    if(versions[slot]==UINT64_MAX)return failed();
    memset(buffer.text+src->length,0,sizeof buffer.text-src->length);
    DraftHeader h={.magic="ASTDRF02",.version=versions[slot]+1,.slot=slot,
                   .length=src->length,.pos=src->pos,.mode=src->mode};
    copy(h.name,src->name,MAX_NAME);
    checksum(&h,h.digest);
    int side=sides[slot]^1,base=location(slot,side);
    if(h.length && !journal_transfer(base+1,buffer.text,(h.length+511)/512,1))return failed();
    if(!journal_transfer(base,&h,1,1))return failed();
    memset(&buffer,0,sizeof buffer);
    versions[slot]=h.version;sides[slot]=side;sys.draft_mask|=bit;
    lognum("recovery: committed slot ",slot);
    return OK;
}
