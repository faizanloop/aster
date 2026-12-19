/* SPDX-License-Identifier: GPL-2.0-only */
#include "sandbox.h"
#define NODES 128
static Node scratch[NODES];
static Handle descriptions[FDS];
static Handle *descriptors[FDS];
static uint8_t close_exec[FDS];
char workdir[PATH_LEN];
static unsigned allocated,next_ino,creation_mask;

static void dispose(Node *f) {
    for(unsigned i=0;i<sizeof f->blocks/sizeof f->blocks[0];i++){
        if(!f->blocks[i])continue;
        uint64_t *tab=physical(f->blocks[i]);
        for(int j=0;j<512;j++)if(tab[j]){page_release(tab[j]);allocated--;}
        page_release(f->blocks[i]);
    }
    memset(f,0,sizeof *f);
}
int fs_valid(int fd){return fd>=0 && fd<FDS && descriptors[fd];}
Handle *fs_handle(int fd){return fs_valid(fd)?descriptors[fd]:NULL;}
static int unused_fd(int first){
    if(first<0 || first>=FDS)return -22;
    while(first<FDS && descriptors[first])first++;
    return first==FDS?-24:first;
}
static int install(int fd,const Handle *h,int cloexec){
    for(int i=0;i<FDS;i++)if(!descriptions[i].refs){
        descriptors[fd]=descriptions+i;
        descriptions[i]=*h;
        descriptions[i].refs=1;
        close_exec[fd]=!!cloexec;
        return fd;
    }
    return -24;
}
int fs_attach(const Handle *h,int cloexec){
    int fd=unused_fd(0);
    return fd<0?fd:install(fd,h,cloexec);
}
static void reap(Node *node){
    if(!node || *node->path)return;
    for(int i=0;i<FDS;i++)
        if(descriptions[i].refs && descriptions[i].node==node)return;
    dispose(node);
}
int fs_close(int fd){
    Handle *h=fs_handle(fd);
    if(!h)return -9;
    descriptors[fd]=NULL;
    close_exec[fd]=0;
    if(!--h->refs){
        channel_close(h);
        reap(h->node);
        memset(h,0,sizeof *h);
    }
    return 0;
}
int fs_dup(int src,int dest,int exact,int cloexec){
    Handle *h=fs_handle(src);
    if(!h)return -9;
    if(exact){
        if(dest<0 || dest>=FDS)return -9;
        if(src==dest)return dest;
        if(fs_valid(dest))fs_close(dest);
    }else{
        dest=unused_fd(dest);
        if(dest<0)return dest;
    }
    descriptors[dest]=h;
    h->refs++;
    close_exec[dest]=!!cloexec;
    return dest;
}
int fs_fcntl(int fd,int op,uint64_t arg){
    Handle *h=fs_handle(fd);
    if(!h)return -9;
    switch(op){
    case 0:case 1030:return fs_dup(fd,(int)arg,0,op==1030);
    case 1:return close_exec[fd];
    case 2:close_exec[fd]=arg&1;return 0;
    case 3:return h->flags;
    case 4:{
        unsigned change=O_APPEND|O_NONBLOCK;
        h->flags=(h->flags&~change)|(arg&change);
        return 0;
    }
    case 5:case 6:case 7:{
        /* POSIX record locks have a process owner. No second process can
           access this scratch filesystem. Threads of one owner cannot
           conflict with themselves and GETLK ignores the caller's locks. */
        struct Lock {short type,whence; int pad; long start,len; int pid,pad2;} record,*lock=&record;
        if(!copy_from_user(lock,arg,sizeof record))return -14;
        if(lock->whence<0 || lock->whence>2 || lock->type<0 || lock->type>2)return -22;
        if(op==5){lock->type=2;return copy_to_user(arg,lock,sizeof record)?0:-14;}
        if((!lock->type && (h->flags&3)==1) || (lock->type==1 && !(h->flags&3)))return -9;
        return 0;
    }
    default:return -22;
    }
}
void fs_close_all(void){
    for(int fd=0;fd<FDS;fd++)if(fs_valid(fd))fs_close(fd);
    for(int i=0;i<3;i++){
        Handle h={.mode=FT_CHR|0600,.flags=!!i};
        copy(h.path,i==2?"/dev/stderr":i?"/dev/stdout":"/dev/stdin",PATH_LEN);
        install(i,&h,0);
    }
    copy(workdir,"/work",PATH_LEN);
    creation_mask=077;
}
void fs_reset(void){
    fs_close_all();
    for(unsigned i=0;i<NODES;i++)if(scratch[i].mode)dispose(scratch+i);
    next_ino=1;
}
int fs_umask(int mode){
    int prev=creation_mask;
    creation_mask=mode&0777;
    return prev;
}
int fs_chmod(Handle *h,unsigned mode){
    if(!h->node)return -30;
    h->node->mode=(h->node->mode&~0777U)|(mode&0777U);
    h->node->ctime=runtime_now();
    for(int i=0;i<FDS;i++)if(descriptions[i].refs && descriptions[i].node==h->node)
        descriptions[i].mode=h->node->mode;
    return 0;
}
uint64_t fs_id(const char *path){
    uint64_t result=31;
    while(*path)result=result*131+(uint8_t)*path++;
    return (1ULL<<62)|(result>>2);
}
int fs_path(char *out,int dir,const char *in){
    if(!*in)return -2;
    if(*in=='/')copy(out,"/",PATH_LEN);
    else if(dir==AT_CWD)copy(out,workdir,PATH_LEN);
    else{
        Handle *h=fs_handle(dir);
        if(!h)return -9;
        if((h->mode&FT_MASK)!=FT_DIR)return -20;
        if(h->node && !h->node->path[0])return -2;
        copy(out,h->path,PATH_LEN);
    }
    size_t len=strlen(out);
    while(*in){
        while(*in=='/')in++;
        const char *s=in;
        while(*in && *in!='/')in++;
        size_t n=in-s;
        if(n==0 || (n==1 && *s=='.'))continue;
        if(n==2 && s[0]=='.' && s[1]=='.'){
            while(len>1 && out[len-1]!='/')len--;
            if(len>1)len--;
        }else{
            if(len>1)out[len++]='/';
            if(len+n>=PATH_LEN)return -36;
            memcpy(out+len,s,n);len+=n;
        }
        out[len]=0;
        if(*in && (starts(out,"/work/") || starts(out,"/tmp/"))){
            Handle h;
            int r=fs_lookup(out,&h);
            if(r<0)return r;
            if((h.mode&FT_MASK)!=FT_DIR)return -20;
            if(!(h.mode&0100))return -13;
        }
    }
    return 0;
}
static uint8_t *block(Node *f,uint64_t pos,int write) {
    if(pos>=FILE_QUOTA)return NULL;
    uint64_t *slot=&f->blocks[pos/(512*PAGE)];
    if(!*slot && write && sys.free_pages>1026)*slot=page_alloc();
    if(!*slot)return NULL;
    uint64_t *leaf=(uint64_t*)physical(*slot)+((pos/PAGE)%512);
    if(!*leaf && write && sys.free_pages>1025 && allocated < FILE_QUOTA/PAGE){
        *leaf=page_alloc();allocated++;
    }
    return *leaf?physical(*leaf+pos%PAGE):NULL;
}
static int read_node(const Image *img,size_t off,void *dst,size_t n) {
    Node *f=(Node*)img->bytes;
    while(n){
        size_t count=PAGE-off%PAGE;
        if(count>n)count=n;
        void *src=block(f,off,0);
        if(src)memcpy(dst,src,count);else memset(dst,0,count);
        n-=count;off+=count;dst=(uint8_t*)dst+count;
    }
    return 1;
}
Image fs_image(Handle *h){
    if(h->node)return (Image){h->node,h->node->size,read_node};
    return h->image;
}
static int writable(const char *path) {
    return starts(path,"/tmp/")||starts(path,"/work/");
}
static int under(const char *path,const char *dir){
    return starts(path,dir) && path[strlen(dir)]=='/';
}
static const char *const special[]={
    "/work","/tmp","/dev","/dev/null","/dev/zero","/dev/urandom",
    "/dev/stdin","/dev/stdout","/dev/stderr","/dev/aster"
};
#define SPECIAL (sizeof special/sizeof special[0])
int fs_lookup(const char *path,Handle *h) {
    memset(h,0,sizeof *h);
    if(!*path || strlen(path)>=PATH_LEN)return -36;
    copy(h->path,path,sizeof h->path);
    if(writable(path)){
        for(int i=0;i<NODES;i++)
            if(scratch[i].path[0] && !strcmp(path,scratch[i].path)){
                h->node=scratch+i;h->mode=h->node->mode;return 0;
            }
        return -2;
    }
    for(unsigned i=0;i<SPECIAL;i++)if(!strcmp(path,special[i])){
        if(!strcmp(path,"/dev/aster") && !window_device())return -2;
        h->mode=i<2?(FT_DIR|0700):i==2?(FT_DIR|0555):(FT_CHR|0600);
        return 0;
    }
    int i=pack_find(path);
    if(i>=0){
        h->image.bytes=pack_get(i,&h->image.size);
        if(!h->image.bytes)return -5;
        h->mode=FT_REG|0555;return 0;
    }
    if(pack_dir(path)){
        h->mode=FT_DIR|0555;return 0;
    }
    return -2;
}
static int writable_parent(const char *path){
    if(!writable(path))return -30;
    char parent[PATH_LEN];
    copy(parent,path,sizeof parent);
    int i=strlen(parent)-1;
    while(i>0 && parent[i]!='/')i--;
    parent[i]=0;
    Handle dir;
    int rc=fs_lookup(parent,&dir);
    if(rc<0)return rc;
    if((dir.mode&FT_MASK)!=FT_DIR)return -20;
    if((dir.mode&0300)!=0300)return -13;
    return 0;
}
static int create_node(const char *path,unsigned mode,Handle *h){
    int rc=writable_parent(path);
    if(rc<0)return rc;
    for(int j=0;j<NODES;j++)if(!scratch[j].mode){
        Node *f=scratch+j;
        copy(f->path,path,PATH_LEN);
        f->mode=mode&~creation_mask;
        f->ino=next_ino++;
        f->atime=f->mtime=f->ctime=runtime_now();
        return fs_lookup(path,h);
    }
    return -28;
}
int fs_mkdir(const char *path,unsigned mode){
    Handle h;
    int rc=fs_lookup(path,&h);
    if(rc!=-2)return rc?rc:-17;
    return create_node(path,FT_DIR|(mode&0777),&h);
}
long fs_truncate(Handle *h,size_t size){
    if(!h->node || !(h->mode&FT_REG))return -30;
    if(size>FILE_QUOTA)return -27;
    Node *f=h->node;
    if(size<f->size){
        for(size_t i=UP(size);i<f->size;i+=PAGE){
            uint64_t slot=f->blocks[i/(512*PAGE)];
            if(slot){
                uint64_t *leaf=(uint64_t*)physical(slot)+((i/PAGE)%512);
                if(*leaf){page_release(*leaf);*leaf=0;allocated--;}
            }
        }
        uint8_t *p=block(f,size,0);
        if(p && size%PAGE)memset(p,0,PAGE-size%PAGE);
    }
    f->mtime=f->ctime=runtime_now();
    f->size=size;
    return 0;
}
int fs_open(const char *path,int flags,unsigned mode){
    int fd=unused_fd(0);
    if(fd<0)return fd;
    if((flags&3)==3)return -22;
    if(flags&0x400000)return -95; /* O_TMPFILE */
    if((flags&O_CREATE) && (flags&O_DIRECTORY))return -22;
    Handle h;
    int rc=fs_lookup(path,&h);
    int created=rc==-2 && (flags&O_CREATE);
    if(created)rc=create_node(path,FT_REG|(mode&0777),&h);
    else if(rc==0 && (flags&O_CREATE) && (flags&O_EXCL))return -17;
    if(rc<0)return rc;
    int directory=(h.mode&FT_MASK)==FT_DIR;
    if((flags&O_DIRECTORY) && !directory)return -20;
    if(directory && (flags&3))return -21;
    if(!created){
        if((flags&3) && !(h.mode&0200))return h.node?-13:-30;
        if((flags&3)!=1 && !(h.mode&0400))return -13;
    }
    if((flags&3) && h.node && (flags&O_TRUNC)){
        rc=fs_truncate(&h,0);
        if(rc<0)return rc;
    }
    h.flags=flags&~(O_CREATE|O_EXCL|O_TRUNC|O_CLOEXEC);
    return install(fd,&h,flags&O_CLOEXEC);
}
int fs_remove(const char *path,int directory){
    int rc=writable_parent(path);
    if(rc<0)return rc;
    Handle h;
    rc=fs_lookup(path,&h);
    if(rc<0)return rc;
    if(!h.node)return -30;
    if((h.mode&FT_MASK)==FT_DIR){
        if(!directory)return -21;
        if(!strcmp(workdir,path))return -16;
        for(int i=0;i<NODES;i++)if(under(scratch[i].path,path))return -39;
    }else if(directory)return -20;
    h.node->path[0]=0;
    h.node->ctime=runtime_now();
    reap(h.node);
    return 0;
}
static void change_prefix(char *p,size_t prefix,const char *name){
    size_t len=strlen(name);
    memmove(p+len,p+prefix,strlen(p+prefix)+1);
    memcpy(p,name,len);
}
int fs_rename(const char *old,const char *name,int exclusive){
    Handle from,to;
    int rc=fs_lookup(old,&from);
    if(rc<0)return rc;
    if(!from.node)return -30;
    if((rc=writable_parent(old))<0 || (rc=writable_parent(name))<0)return rc;
    if(!strcmp(old,name))return exclusive?-17:0;
    int dir=(from.mode&FT_MASK)==FT_DIR;
    if(dir && under(name,old))return -22;
    size_t prefix=strlen(old),dest=strlen(name);
    /* Validate the whole move before removing a possible destination. */
    for(int i=0;i<NODES;i++)if(under(scratch[i].path,old) &&
        strlen(scratch[i].path)-prefix+dest>=PATH_LEN)return -36;
    rc=fs_lookup(name,&to);
    if(!rc){
        if(exclusive)return -17;
        if(dir!=((to.mode&FT_MASK)==FT_DIR))return dir?-20:-21;
        if((rc=fs_remove(name,dir))<0)return rc;
    }else if(rc!=-2)return rc;
    if(!strcmp(workdir,old)||under(workdir,old))change_prefix(workdir,prefix,name);
    for(int i=0;i<NODES;i++)if(scratch+i==from.node || under(scratch[i].path,old))
        change_prefix(scratch[i].path,prefix,name);
    from.node->ctime=runtime_now();
    for(int i=0;i<FDS;i++){
        Handle *h=descriptions+i;
        if(h->refs && h->node && *h->node->path)copy(h->path,h->node->path,PATH_LEN);
    }
    return 0;
}
long fs_write(int fd,const void *src,size_t len) {
    if(!fs_valid(fd))return -9;
    Handle *h=fs_handle(fd);
    if(!(h->flags&3))return -9;
    if(h->channel)return channel_data(h,(void*)src,len,1,0);
    if(h->selector)return -22;
    if((h->mode&0170000)==FT_CHR){
        if(!strcmp(h->path,"/dev/aster"))return window_write(src,len,h->flags&O_NONBLOCK);
        if(!strcmp(h->path,"/dev/stdout")||!strcmp(h->path,"/dev/stderr"))script_output(src,len);
        return len;
    }
    if(!h->node || !(h->mode&FT_REG))return -30;
    Node *f=h->node;
    f->mtime=f->ctime=runtime_now();
    if(h->flags&O_APPEND)h->pos=f->size;
    if(h->pos>FILE_QUOTA || len>FILE_QUOTA-h->pos)return -27;
    size_t done=0;
    while(done<len){
        void *q=block(f,h->pos,1);
        if(!q)return done?(long)done:-28;
        size_t n=PAGE-(h->pos%PAGE);
        if(n>len-done)n=len-done;
        memcpy(q,(const uint8_t*)src+done,n);
        h->pos+=n;
        if(f->size<h->pos)f->size=h->pos;
        done+=n;
    }
    return done;
}
int fs_create(const char *path,const void *src,size_t len){
    int fd=fs_open(path,O_CREATE|O_TRUNC|1,0600);
    if(fd<0)return fd;
    long n=fs_write(fd,src,len);
    fs_close(fd);
    return n==(long)len?0:-28;
}
long fs_read(int fd,void *dst,size_t len){
    if(!fs_valid(fd))return -9;
    Handle *h=fs_handle(fd);
    if((h->flags&3)==1)return -9;
    if(h->channel)return channel_data(h,dst,len,0,0);
    if(h->selector)return -22;
    if((h->mode&FT_MASK)==FT_DIR)return -21;
    if((h->mode&0170000)==FT_CHR){
        if(!strcmp(h->path,"/dev/aster"))return window_read(dst,len,h->flags&O_NONBLOCK);
        if(!strcmp(h->path,"/dev/stdin")){
            if((h->flags&O_NONBLOCK) && !tool_buffered())return -11;
            return tool_read(dst,len);
        }
        if(!strcmp(h->path,"/dev/zero")){memset(dst,0,len);return len;}
        if(!strcmp(h->path,"/dev/urandom"))return random_bytes(dst,len)?(long)len:-5;
        return 0;
    }
    Image img=fs_image(h);
    if(h->pos>=img.size)return 0;
    if(len>img.size-h->pos)len=img.size-h->pos;
    if(!image_read(&img,h->pos,dst,len))return -5;
    if(h->node)h->node->atime=runtime_now();
    h->pos+=len;return len;
}
long fs_seek(int fd,long off,int whence){
    if(!fs_valid(fd))return -9;
    Handle *h=fs_handle(fd);
    if(h->channel || h->selector || (h->mode&FT_MASK)==FT_CHR)return -29;
    if(whence<0 || whence>2)return -22;
    long base=whence==2?fs_image(h).size:whence==1?h->pos:0;
    long pos;
    if(__builtin_add_overflow(base,off,&pos) || pos<0 || pos>(1L<<32))return -22;
    return h->pos=pos;
}
typedef struct PACKED { uint64_t ino,off; uint16_t len; uint8_t type; char name[]; } Dirent;
long fs_list(int fd,void *dst,size_t size){
    Handle *h=fs_handle(fd);
    if(!h)return -9;
    if((h->mode&FT_MASK)!=FT_DIR)return -20;
    if(h->node && !*h->node->path)return -2;
    size_t n=strlen(h->path),written=0;
    size_t base=2+SPECIAL+NODES;
    for(;h->pos<base+32768;h->pos++){
        size_t i=h->pos;
        const char *name;
        uint64_t ino=0;
        int type=4;
        size_t len;
        if(i<2){
            name=i?"..":".";
            len=i+1;
            ino=h->node?h->node->ino:fs_id(h->path);
        }else{
            if(i<2+SPECIAL){
                name=special[i-2];
                if(!strcmp(name,"/dev/aster") && !window_device())continue;
                type=i>=5?2:4;
            }else if(i<base){
                Node *child=scratch+(i-2-SPECIAL);
                name=child->path;
                type=(child->mode&FT_MASK)==FT_DIR?4:8;
                ino=child->ino;
            }else{
                name=pack_name(i-base);
                if(!name)break;
                type=8;
            }
            if(!starts(name,h->path) || (n>1 && name[n]!='/'))continue;
            const char *path=name;
            name+=n+(n>1);
            if(!*name)continue;
            len=0;
            while(name[len] && name[len]!='/')len++;
            if(name[len]){
                /* Scratch and special directories have explicit entries.
                   Pack directories are implicit and may span two catalogs. */
                if(i<base || !pack_first_directory(i-base,(name-path)+len+1))continue;
                char prefix[PATH_LEN];
                memcpy(prefix,path,(name-path)+len);
                prefix[(name-path)+len]=0;
                ino=fs_id(prefix);
                type=4;
            }else if(!ino)ino=fs_id(path);
        }
        size_t bytes=(sizeof(Dirent)+len+1+7)&~7UL;
        if(bytes>size-written)return written?(long)written:-22;
        Dirent *de=(void*)((uint8_t*)dst+written);
        memset(de,0,bytes);
        de->ino=ino;de->off=i+1;de->len=bytes;de->type=type;
        memcpy(de->name,name,len);written+=bytes;
    }
    return written;
}
long fs_space(Handle *h,uint64_t addr){
    struct Space {
        uint64_t type,unit,blocks,free,available,files,unused,id,limit,fragment,flags,reserved[4];
    } s={.type=0x41535452,.unit=PAGE,.fragment=PAGE,.limit=PATH_LEN-1,.id=1};
    if(h->node || !strcmp(h->path,"/work") || !strcmp(h->path,"/tmp")){
        s.blocks=FILE_QUOTA/PAGE;
        s.free=s.blocks-allocated;
        unsigned left=sys.free_pages>1042?sys.free_pages-1042:0;
        s.available=s.free<left?s.free:left;
        s.files=NODES;
        for(unsigned i=0;i<NODES;i++)s.unused+=!scratch[i].mode;
    }else s.flags=1;
    return copy_to_user(addr,&s,sizeof s)?0:-14;
}
long fs_reserve(int fd,unsigned mode,size_t off,size_t len){
    Handle *h=fs_handle(fd);
    if(!h || !(h->flags&3))return -9;
    if(!h->node || (h->mode&FT_MASK)!=FT_REG)return -19;
    if(mode)return -95;
    if(!len || off>FILE_QUOTA || len>FILE_QUOTA-off)return -22;
    Node *file=h->node;
    unsigned need=0;
    for(size_t p=DOWN(off);p<off+len;p+=PAGE)if(!block(file,p,0))need++;
    if(need+allocated>FILE_QUOTA/PAGE || need+1042>=sys.free_pages)return -28;
    for(size_t p=DOWN(off);p<off+len;p+=PAGE)if(!block(file,p,1))return -28;
    if(file->size<off+len)file->size=off+len;
    file->mtime=file->ctime=runtime_now();
    return 0;
}
long fs_copy(int src,uint64_t read_at,int dest,uint64_t write_at,size_t count,int send){
    Handle *in=fs_handle(src),*out=fs_handle(dest);
    if(!in || !out || (in->flags&3)==1 || !(out->flags&3))return -9;
    if((in->mode&FT_MASK)!=FT_REG || (out->flags&O_APPEND))return -22;
    if((out->mode&FT_MASK)!=FT_REG && (!send || (out->mode&FT_MASK)!=FT_CHR))return -22;
    uint64_t pos=in->pos,to=out->pos;
    if(read_at && (!access_ok(read_at,8,1) || !copy_from_user(&pos,read_at,8)))return -14;
    if(write_at && (!access_ok(write_at,8,1) || !copy_from_user(&to,write_at,8)))return -14;
    if((int64_t)pos<0 || (int64_t)to<0)return -22;
    Image file=fs_image(in);
    if(pos>=file.size)return 0;
    if(count>file.size-pos)count=file.size-pos;
    if(in->node && in->node==out->node && (pos<to?to-pos:pos-to)<count)return -22;
    if(count>256*1024)count=256*1024;
    size_t saved=out->pos;
    out->pos=to;
    size_t total=0;
    long rc=0;
    uint8_t data[PAGE];
    while(total<count){
        size_t n=count-total;
        if(n>PAGE)n=PAGE;
        if(!image_read(&file,pos+total,data,n)){rc=-5;break;}
        rc=fs_write(dest,data,n);
        if(rc<=0)break;
        total+=rc;
        if((size_t)rc<n)break;
    }
    if(write_at){
        to+=total;
        copy_to_user(write_at,&to,8);
        out->pos=saved;
    }
    pos+=total;
    if(read_at)copy_to_user(read_at,&pos,8);
    else in->pos=pos;
    if(total && in->node)in->node->atime=runtime_now();
    return total?(long)total:rc;
}
