/* SPDX-License-Identifier: GPL-2.0-only */
#include "kernel.h"
/* The first sector is an immutable opt-in label. V1 remains byte compatible
   with the original Aster Home image. V2 alternates both the filesystem
   index and the individual files. A changed file is flushed before its
   index, and the new generation header is committed last. */
enum { OLD_FILES=16, OLD_LEN=4096, V1_SECTORS=2048, V2_SECTORS=16384 };
typedef struct {
    FileInfo meta;
    uint32_t reserved;
    char data[OLD_LEN];
} OldFile;
typedef struct {
    OldFile f[OLD_FILES];
    uint8_t scene,dark,padding[510];
} OldData;
typedef struct {
    uint64_t magic,serial;
    uint32_t hash,size;
    uint8_t pad[488];
} OldHeader;
typedef struct {
    FileInfo meta;
    uint32_t slot;
    uint8_t sha[32];
} Record;
typedef struct {
    Record f[MAX_FILES];
} Index;
typedef struct {
    uint64_t magic,serial;
    uint32_t size,records;
    uint8_t scene,dark,reserved[454],sha[32];
} Header;
#define OLD_BANK(n) (1+(n)*160)
#define OLD_TAG 0x3153465245545341ULL
#define BANK(n) (8+(n)*16)
#define TAG 0x3253465245545341ULL
#define FILE_SECTORS (FILE_LEN/512)
#define LOCATION(i,s) (64+(2*(i)+(s))*FILE_SECTORS)
#define CONTENT_REGION (896UL*1024*1024)
_Static_assert(sizeof(OldHeader)==512 && sizeof(OldData)==66560, "v1 bank size");
_Static_assert(sizeof(Header)==512 && sizeof(Index)==4096 && sizeof(Record)==64, "v2 disk ABI");
_Static_assert(LOCATION(MAX_FILES,0)<=V2_SECTORS,"disk size");
static OldData legacy;
static Index files,next;
static char (*text)[FILE_LEN];
static char staging[FILE_LEN];
static int bank,virtio,sectors;
static uint64_t generation;
static const uint8_t key[32] = {'A',  'S',  'T',  'E',  'R',  '1',  '2',  '-',  'S',  'T',  'O',
                                'R',  'E',  '-',  'V',  '1',  0x1a, 0x9c, 0x83, 0xd5, 0x34, 0x42,
                                0x19, 0xf2, 0xb9, 0x4d, 0x67, 0x15, 0x3b, 0xcf, 0x5a, 0xd9};
/* The final cache flush can take longer than a tight CPU polling loop,
   especially when the host is capturing frames. Bound slow requests in PIT
   ticks and let input and timer interrupts run during the wait. Interrupts
   entered from kernel mode do not run the scheduler. */
static int wait_ata(int drq) {
    uint64_t started = sys.ticks;
    uint8_t s = 0;
    for (;;) {
        for (int i = 0; i < 8192; i++) {
            s = in8(0x1f7);
            if (!s || s == 255)
                return 0;
            if (s & 128)
                continue;
            if (s & 0x21) {
                lognum("store: device error, status ", s);
                return 0;
            }
            if (!!(s & 8) == drq)
                return 1;
        }
        if (sys.ticks - started >= 3 * HZ) {
            lognum("store: timeout, status ", s);
            return 0;
        }
        __asm__ volatile("sti; hlt; cli" ::: "memory");
    }
}
static void delay(void) {
    for (int i = 0; i < 5; i++)
        (void)in8(0x3f6);
}
static int match_drive(void) {
    out8(0x1f6, 0xa0);
    delay();
    for (int i = 2; i <= 5; i++)
        out8(0x1f0 + i, 0);
    out8(0x1f7, 0xec);
    delay();
    if (!wait_ata(1))
        return 0;
    uint16_t words[256];
    for (int i = 0; i < 256; i++)
        words[i] = in16(0x1f0);
    sectors=words[60];
    if((sectors!=V1_SECTORS && sectors!=V2_SECTORS) || words[61] || !(words[49]&0x200))return 0;
    if((words[83]&0x400) && (words[100]!=sectors || words[101] || words[102] || words[103]))return 0;
    return 1;
}
static int transfer(int lba, void *buffer, int count, int write) {
    int limit=sectors==V1_SECTORS?321:sectors;
    if(lba<0 || count>159 || count<1 || lba>limit-count ||
       (write && (!lba || sys.store!=STORED)))return 0;
    if(write)sys.written_sectors+=count;
    if(virtio)return home_transfer(lba,buffer,count,write);
    if(sys.uefi)return 0;
    out8(0x1f6, 0xe0);
    delay();
    if (!wait_ata(0))
        return 0;
    out8(0x1f2, count);
    out8(0x1f3, lba);
    out8(0x1f4, lba >> 8);
    out8(0x1f5, 0);
    out8(0x1f7, write ? 0x30 : 0x20);
    uint16_t *p = buffer;
    for (int s = 0; s < count; s++) {
        delay();
        if (!wait_ata(1))
            return 0;
        if (write) {
            for (int i = 0; i < 256; i++)
                out16(0x1f0, *p++);
        } else {
            for (int i = 0; i < 256; i++)
                *p++ = in16(0x1f0);
        }
    }
    delay();
    if (!wait_ata(0))
        return 0;
    if (write) {
        out8(0x1f7, 0xe7);
        delay();
        return wait_ata(0);
    }
    return 1;
}
int journal_transfer(int lba,void *buffer,int count,int write){
    if(lba<8448 || sys.home_version!=2 || sys.store!=STORED)return 0;
    return transfer(lba,buffer,count,write);
}
static uint32_t hash(OldData *d, uint64_t gen) {
    uint32_t v = 2166136261U;
    for (int i = 0; i < 8; i++)
        v = (v ^ ((gen >> (8 * i)) & 255)) * 16777619;
    for (size_t i = 0; i < sizeof(OldData); i++)
        v = (v ^ ((uint8_t *)d)[i]) * 16777619;
    return v;
}
int store_name(const char *s) {
    if (!*s || *s == '.')
        return 0;
    for (int i = 0; i < MAX_NAME; i++) {
        char c = s[i];
        if (!c)
            return 1;
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
              c == '-' || c == '_' || c == '.'))
            return 0;
    }
    return 0;
}
static int valid_text(const char *data,unsigned n){
    for(unsigned i=0;i<n;i++)
        if((data[i]<32 || data[i]>126) && data[i]!='\n')return 0;
    return 1;
}
static void sum_index(const Header *h,const Index *dir,uint8_t out[32]){
    Digest ctx;
    digest_begin(&ctx);
    digest_append(&ctx,h,offsetof(Header,sha));
    digest_append(&ctx,dir,sizeof *dir);
    digest_end(&ctx,out);
}
static int unique(const FileInfo *f,int i){
    if(!store_name(f->name) || f->length>=sys.text_limit)return 0;
    for(int j=0;j<i;j++)if(!strcmp(next.f[j].meta.name,f->name))return 0;
    return 1;
}
static int load_old(int n,uint64_t *serial,uint8_t *scene,uint8_t *dark){
    OldHeader h;
    int start=OLD_BANK(n);
    if(!transfer(start,&h,1,0))return -1;
    if(!h.magic && !h.serial && !h.hash && !h.size)return 0;
    if(h.magic!=OLD_TAG || !h.serial || h.size!=sizeof legacy ||
       !transfer(start+1,&legacy,sizeof legacy/512,0) ||
       h.hash!=hash(&legacy,h.serial) || legacy.scene>2 || legacy.dark>1)return -1;
    memset(&next,0,sizeof next);
    for(int i=0;i<OLD_FILES;i++){
        OldFile *f=&legacy.f[i];
        if(!f->meta.name[0])continue;
        if(!unique(&f->meta,i) || f->data[f->meta.length] ||
           !valid_text(f->data,f->meta.length))return -1;
        next.f[i].meta=f->meta;
    }
    if(h.serial>generation){
        for(int i=0;i<OLD_FILES;i++)
            memcpy(text[i],legacy.f[i].data,next.f[i].meta.length+1);
    }
    *serial=h.serial;*scene=legacy.scene;*dark=legacy.dark;
    return 1;
}
static int read_index(int n,Header *h,Index *index){
    if(!transfer(BANK(n),h,1,0))return -1;
    if(!h->magic && !h->serial && !h->size && !h->records)return 0;
    if(h->magic!=TAG || !h->serial || h->size!=sizeof *index || h->records!=MAX_FILES ||
       h->scene>2 || h->dark>1 || !transfer(BANK(n)+1,index,sizeof *index/512,0))return -1;
    uint8_t actual[32];
    sum_index(h,index,actual);
    return !memcmp(actual,h->sha,32)?1:-1;
}
static int load_files(void){
    for(int i=0;i<MAX_FILES;i++){
        Record *r=&next.f[i];
        if(!r->meta.name[0]){
            if(r->meta.length || r->slot)return 0;
            continue;
        }
        if(!unique(&r->meta,i) || r->slot>1)return 0;
        size_t len=r->meta.length;
        if(len && !transfer(LOCATION(i,r->slot),text[i],(len+511)/512,0))return 0;
        text[i][len]=0;
        if(!digest_ok(text[i],len,r->sha) || !valid_text(text[i],len))return 0;
    }
    return 1;
}
static int mount(int v2){
    int broken=0;
    if(!v2){
        for(int i=0;i<2;i++){
            uint64_t serial;
            uint8_t scene,dark;
            int rc=load_old(i,&serial,&scene,&dark);
            if(rc<0)broken++;
            if(rc==1 && serial>generation){
                files=next;generation=serial;bank=i;
                sys.scene=scene;sys.dark=dark;
            }
        }
    }else{
        Header h[2];
        Index indexes[2];
        int ok[2]={read_index(0,h,indexes),read_index(1,h+1,indexes+1)};
        broken=(ok[0]<0)+(ok[1]<0);
        int newest=ok[1]==1 && (ok[0]!=1 || h[1].serial>h[0].serial);
        for(int j=0;j<2;j++){
            int i=newest^j;
            if(ok[i]!=1)continue;
            next=indexes[i];
            if(!load_files()){broken++;continue;}
            files=next;generation=h[i].serial;bank=i;
            sys.scene=h[i].scene;sys.dark=h[i].dark;
            break;
        }
    }
    if(broken && !generation)return 0;
    if(broken)logline("store: recovered valid snapshot");
    sys.store_generation=generation;
    return 1;
}
static int flush_old(int changed,unsigned scene,unsigned dark){
    memset(&legacy,0,sizeof legacy);
    legacy.scene=scene;legacy.dark=dark;
    for(int i=0;i<OLD_FILES;i++){
        legacy.f[i].meta=next.f[i].meta;
        if(next.f[i].meta.name[0])
            memcpy(legacy.f[i].data,i==changed?staging:text[i],next.f[i].meta.length+1);
    }
    OldHeader h={OLD_TAG,generation+1,hash(&legacy,generation+1),sizeof legacy,{0}};
    int start=OLD_BANK(bank^1);
    return transfer(start+1,&legacy,sizeof legacy/512,1) && transfer(start,&h,1,1);
}
static int flush_new(int changed,unsigned scene,unsigned dark){
    for(int i=0;i<MAX_FILES;i++){
        Record *r=&next.f[i];
        if(!r->meta.name[0] || (generation && i!=changed))continue;
        unsigned n=r->meta.length;
        char *bytes=i==changed?staging:text[i];
        r->slot=files.f[i].slot^1;
        Digest ctx;
        digest_begin(&ctx);
        digest_append(&ctx,bytes,n);
        digest_end(&ctx,r->sha);
        if(n && !transfer(LOCATION(i,r->slot),bytes,(n+511)/512,1))return 0;
    }
    Header h={.magic=TAG,.serial=generation+1,.size=sizeof next,.records=MAX_FILES,
              .scene=scene,.dark=dark};
    sum_index(&h,&next,h.sha);
    int start=BANK(bank^1);
    return transfer(start+1,&next,sizeof next/512,1) && transfer(start,&h,1,1);
}
static int commit(int changed,unsigned scene,unsigned dark){
    if(sys.store==READ_FAIL)return ERR_DISK;
    if(sys.store==STORED){
        if(generation==UINT64_MAX || !(sys.home_version==2?
                flush_new(changed,scene,dark):flush_old(changed,scene,dark))){
            sys.store=READ_FAIL;
            logline("store: I/O error, writes disabled");
            return ERR_DISK;
        }
        bank^=1;generation++;
        sys.store_generation=generation;
        lognum("store: committed generation ",generation);
    }
    files=next;
    if(changed>=0)memcpy(text[changed],staging,FILE_LEN);
    sys.scene=scene;sys.dark=dark;
    return 0;
}
static void seed(int id,const char *name,const char *contents){
    FileInfo *meta=&files.f[id].meta;
    copy(meta->name,name,MAX_NAME);
    copy(text[id],contents,FILE_LEN);
    meta->length=strlen(contents);
}
static void defaults(void){
    memset(&files,0,sizeof files);
    memset(text,0,2*FILE_LEN);
    seed(0, "Welcome.txt",
         "Welcome to Aster 12\n\nThis desktop runs on a small x86-64 kernel.\nOpen Files to create "
         "a document, or try help in Terminal.\n\nF1 opens the app menu. F2 opens Files.\nF3 opens "
         "Notes. F4 opens Terminal.\n\nKeep a copy of your virtual disk before experimenting.");
    seed(1, "Shortcuts.txt",
         "Keyboard shortcuts\n\nCtrl+Shift+N   Python example\nCtrl+Enter     Run Notes as "
         "Python\nCtrl+Tab       Switch note tabs\nF1   Search apps and files\nF2   Files\nF3   "
         "Notes\nF4   "
         "Terminal\nF5   "
         "Calculator\nF6   Monitor\nF7   Settings (arrows for wallpaper, D for dark mode)\nF8   "
         "Welcome\nF9   Show desktop or restore windows\nF10  Maximize or restore\nF11  System "
         "status\n\nCtrl+N   New note\nCtrl+S   Save note\nCtrl+Z / Y   Undo or redo\nCtrl+Shift+S "
         " Save a copy\nCtrl+R   Rename a file in Files\nCtrl+Z   Undo last delete in "
         "Files\nAlt+Left / Right   Split "
         "windows\nAlt+Down  Restore size\nAlt+Tab  Switch window\nAlt+F4   Close "
         "window\nEsc      Dismiss menu or dialog\nF12      Power menu (R to restart or S to shut "
         "down)");
}
void store_init(void){
    text=cache_map(CONTENT_REGION,MAX_FILES*FILE_LEN);
    if(!text)panic("Insufficient document memory");
    sys.file_limit=MAX_FILES;sys.text_limit=FILE_LEN;
    defaults();
    sectors=home_sectors();
    virtio=sectors!=0;
    if(sys.uefi && !virtio){
        logline("store: UEFI live session, physical disk access disabled");
        return;
    }
    uint8_t label[512],expected[32];
    if((!virtio && !match_drive()) || !transfer(0,label,1,0)){
        logline("store: RAM session");
        return;
    }
    int v2=sectors==V2_SECTORS;
    memcpy(expected,key,32);
    if(v2)expected[15]='2';
    if(memcmp(label,expected,32)){
        logline("store: RAM session");
        return;
    }
    sys.home_version=v2?2:1;
    if(!v2){sys.file_limit=OLD_FILES;sys.text_limit=OLD_LEN;}
    if(!mount(v2)){
        defaults();
        sys.store=READ_FAIL;
        logline("store: damaged, read-only");
        return;
    }
    sys.store=STORED;
    lognum("store: mounted generation ",generation);
    journal_mount();
}
int preferences(int scene,int dark){
    if((unsigned)scene>2 || (unsigned)dark>1)return ERR_SIZE;
    if(scene==sys.scene && dark==sys.dark)return 0;
    next=files;
    return commit(-1,scene,dark);
}
static int replace_file(int found,const char *name,const char *buffer) {
    if (found < 0 || found>=(int)sys.file_limit)
        return ERR_FULL;
    next=files;
    Record *f = next.f + found;
    memset(staging,0,sizeof staging);
    memset(f, 0, sizeof *f);
    if (buffer) {
        int len = 0;
        while (len < FILE_LEN && buffer[len]) {
            if ((buffer[len] < 32 || buffer[len] > 126) && buffer[len] != '\n')
                return ERR_SIZE;
            len++;
        }
        if (len >= (int)sys.text_limit)
            return ERR_SIZE;
        copy(f->meta.name, name, MAX_NAME);
        f->meta.length = len;
        memcpy(staging,buffer,len+1);
    }
    return commit(found,sys.scene,sys.dark);
}

const char *store_snapshot(const char *name) {
    if (!store_name(name))return NULL;
    for (unsigned i=0;i<sys.file_limit;i++)
        if (!strcmp(name,files.f[i].meta.name))return text[i];
    return NULL;
}

/* Only the trusted job owner can collect one explicitly named return value.
   Existing documents are protected even if created while the job ran. */
int store_export(const char *name,const char *buffer) {
    if(!store_name(name))return ERR_NAME;
    if(store_snapshot(name))return ERR_EXISTS;
    for(unsigned i=0;i<sys.file_limit;i++)
        if(!files.f[i].meta.name[0])return replace_file(i,name,buffer);
    return ERR_FULL;
}

/* Only used synchronously with interrupts disabled. No user pointer
   survives validation, storage I/O, another thread or a context switch. */
static SaveRequest staged;
int fileop(int op,uint64_t name_ptr,uint64_t body_ptr) {
    char name[MAX_NAME];
    if (op == SYS_LIST) {
        if (!access_ok(name_ptr, sizeof(FileInfo) * MAX_FILES, true))
            return ERR_POINTER;
        int n = 0;
        for (int i = 0; i < MAX_FILES; i++)
            if (files.f[i].meta.name[0])
                copy_to_user(name_ptr+n++*sizeof(FileInfo),&files.f[i].meta,sizeof(FileInfo));
        return n;
    }
    if (!copy_from_user(name,name_ptr,MAX_NAME))
        return ERR_POINTER;
    if (!store_name(name))
        return ERR_NAME;
    int found = -1, empty = -1;
    for (int i = 0; i < MAX_FILES; i++) {
        Record *f = files.f + i;
        if (!strcmp(name, f->meta.name))
            found = i;
        if (!f->meta.name[0] && empty < 0)
            empty = i;
    }
    if (op != SYS_WRITE && found < 0)
        return ERR_MISSING;
    if (op == SYS_RENAME) {
        char buffer[MAX_NAME];
        if (!copy_from_user(buffer,body_ptr,MAX_NAME))
            return ERR_POINTER;
        if (!store_name(buffer))
            return ERR_NAME;
        if (!strcmp(name, buffer))
            return OK;
        for (int i = 0; i < MAX_FILES; i++)
            if (!strcmp(buffer, files.f[i].meta.name))
                return ERR_EXISTS;
        next=files;
        memset(next.f[found].meta.name, 0, MAX_NAME);
        copy(next.f[found].meta.name, buffer, MAX_NAME);
        return commit(-1,sys.scene,sys.dark);
    }
    if (op != SYS_UNLINK && !access_ok(body_ptr, FILE_LEN, op == SYS_READ))
        return ERR_POINTER;
    if (op == SYS_READ) {
        Record *f = files.f + found;
        copy_to_user(body_ptr,text[found],f->meta.length+1);
        return f->meta.length;
    }
    if(op==SYS_WRITE && !copy_from_user(staged.after,body_ptr,FILE_LEN))return ERR_POINTER;
    int rc=replace_file(found<0?empty:found,name,op==SYS_WRITE?staged.after:NULL);
    memset(staged.after,0,sizeof staged.after);
    return rc;
}

/* Save against the exact previous text, or create a name only if it is free.
 * The check and commit execute in one non-preempted kernel operation. */
static int save_checked(const char *name,const SaveRequest *request){
    if (!store_name(name))
        return ERR_NAME;
    Record *old = NULL;
    for (int i = 0; i < MAX_FILES; i++)
        if (!strcmp(files.f[i].meta.name, name))
            old = files.f + i;
    if (request->create) {
        if (old)
            return ERR_EXISTS;
    } else if (!old || memcmp(request->before,text[old-files.f],old->meta.length+1)) {
        logline("store: stale note save refused");
        return ERR_CONFLICT;
    }
    int slot=old?(int)(old-files.f):-1;
    if(!old)for(unsigned i=0;i<sys.file_limit;i++)
        if(!files.f[i].meta.name[0]){slot=i;break;}
    return replace_file(slot,name,request->after);
}
int safe_save(uint64_t name_ptr,uint64_t request_ptr){
    char name[MAX_NAME];
    if(!copy_from_user(name,name_ptr,sizeof name) ||
       !copy_from_user(&staged,request_ptr,sizeof staged))return ERR_POINTER;
    int rc=save_checked(name,&staged);
    memset(&staged,0,sizeof staged);
    return rc;
}
