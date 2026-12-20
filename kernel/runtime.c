/* SPDX-License-Identifier: GPL-2.0-only */
#include "sandbox.h"
/* Aster's small AMD64 C library interface. The ordinary Aster int 0x80 ABI
   is unavailable to these processes. No user pointers survive a call. */
static int path_arg(char *out,int dir,uintptr_t ptr) {
    char path[PATH_LEN];
    int rc=user_string(path,ptr,sizeof path);
    return rc<0?rc:fs_path(out,dir,path);
}
static int write_arg(uint64_t ptr,const void *p,size_t n){
    return copy_to_user(ptr,p,n)?0:-14;
}
/* The scratch buffer lives only in supervisor space. No user address is
   passed down into a file, device or pipe implementation. Limit the work of
   one nonpreemptible syscall, including vectored requests. */
enum { TRANSFER_LIMIT=1024*1024 };
static uint8_t bounce[16384];
static int captured_output(const Handle *h) {
    return (h->flags&3) && !h->channel && !h->selector && (h->mode&FT_MASK)==FT_CHR
        && (!strcmp(h->path,"/dev/stdout") || !strcmp(h->path,"/dev/stderr"));
}
static long io(int write,int fd,uintptr_t p,size_t n) {
    if(!fs_valid(fd))return -9;
    if(!n)return 0;
    if(n>TRANSFER_LIMIT)n=TRANSFER_LIMIT;
    if(!access_ok(p,n,!write))return -14;
    int console=write && captured_output(fs_handle(fd));
    size_t total=0;
    while(total<n){
        /* Both streams share a bounded capture buffer. Once saturated,
           the rest of this *already validated* write is consumed without
           copying discarded bytes into the supervisor bounce buffer. */
        if(console && script_output_full())return n;
        size_t chunk=n-total;
        if(chunk>sizeof bounce)chunk=sizeof bounce;
        if(write && !copy_from_user(bounce,p+total,chunk))return -14;
        long rc=write?fs_write(fd,bounce,chunk):fs_read(fd,bounce,chunk);
        if(rc<=0)return total?(long)total:rc;
        if((size_t)rc>chunk)return -5;
        if(!write && !copy_to_user(p+total,bounce,rc))return -14;
        total+=rc;
        if((size_t)rc<chunk)break;
    }
    return total;
}
static long vio(int write,int fd,uintptr_t addr,size_t count){
    struct Vec{uintptr_t p;size_t n;} pair;
    if(count>1024)return -22;
    if(count && !access_ok(addr,count*sizeof pair,0))return -14;
    long sum=0;
    for(size_t i=0;i<count && sum<TRANSFER_LIMIT;i++){
        if(!copy_from_user(&pair,addr+i*sizeof pair,sizeof pair))return -14;
        if(pair.n>(size_t)(TRANSFER_LIMIT-sum))pair.n=TRANSFER_LIMIT-sum;
        long n=io(write,fd,pair.p,pair.n);
        if(n<0)return sum?sum:n;
        sum+=n;
        if((size_t)n<pair.n)break;
    }
    return sum;
}
static int stat_data(Handle *h,uintptr_t addr){
    struct Stat {
        uint64_t dev,ino,nlink;
        uint32_t mode,uid,gid,pad;
        uint64_t rdev,size,blksize,blocks,times[6],unused[3];
    };
    size_t n=fs_image(h).size;
    struct Stat st={.dev=1,.ino=h->node?h->node->ino:fs_id(h->path),
        .nlink=h->node?!!*h->node->path:1,.mode=h->mode,.uid=1000,.gid=1000,
        .size=n,.blksize=4096,.blocks=(n+511)/512};
    if(h->node){
        uint64_t stamps[]={h->node->atime,h->node->mtime,h->node->ctime};
        for(int i=0;i<3;i++){
            st.times[i*2]=stamps[i]/1000000000;
            st.times[i*2+1]=stamps[i]%1000000000;
        }
    }
    return write_arg(addr,&st,sizeof st);
}
static uint64_t perms(unsigned prot){
    return (prot?OWNER:0)|(prot&2?WRITE:0)|(prot&4?0:NX);
}
static long do_mmap(Task *t,uint64_t addr,size_t len,unsigned prot,unsigned flags,int fd,size_t off){
    if(!len || len>MAP_LIMIT || off%PAGE || (prot&~7U) || !(flags&3))return -22;
    if((prot&4) && ((prot&2) || (flags&32)))return -13;
    size_t n=UP(len);
    Image src={0};size_t bytes=0;
    if(!(flags&32)){
        Handle *file=fs_handle(fd);
        if(!file)return -9;
        if((file->mode&FT_MASK)!=FT_REG)return -19;
        if((file->flags&3)==1)return -13;
        if((flags&1)&&(prot&2))return -13;
        src=fs_image(file);
        if(off<src.size)bytes=src.size-off>len?len:src.size-off;
        /* Only the optional musl loader needs executable file mappings.
           It loads Rust components from the pinned, read-only Tools pack.
           Check before MAP_FIXED has a chance to replace existing pages. */
        if((prot&4) && (!bytes || file->node || strcmp(tool_path(),"/bin/musl") ||
                         !starts(file->path,"/rust/")))return -13;
    }
    if((flags&16) || (flags&0x100000)){
        if(addr%PAGE || addr<USER_LO || addr>=t->guard_va || n>t->guard_va-addr)return -22;
        if(flags&0x100000){if(mapped(t,addr,n))return -17;}
        else if(!unmap_user(t,addr,n))return -22;
    }else{
        addr=map_gap(t,n);
        if(!addr)return -12;
    }
    uint64_t attributes=perms(prot)|((flags&32)?ANON:0);
    if(!map_user(t,addr,n,attributes,&src,off,bytes))return -12;
    if(!(flags&(16|0x100000)))t->next_map=addr+n;
    return addr;
}
static long do_brk(Task *t,uint64_t p){
    uint64_t end=UP(t->brk_end);
    if(p<t->brk_start || p>t->brk_start+256UL*1024*1024 || p>t->guard_va)return t->brk_end;
    if(UP(p)>end && !map_user(t,end,UP(p)-end,OWNER|WRITE|NX,NULL,0,0))return t->brk_end;
    if(UP(p)<end)unmap_user(t,UP(p),end-UP(p));
    return t->brk_end=p;
}
static uint64_t epoch(void) {
    Date d=sys.date;
    int y=d.year-(d.month<=2),m=d.month+(d.month>2?-3:9);
    long days=365L*y+y/4-y/100+y/400+(153*m+2)/5+d.day-719469;
    return ((days*24+d.hour)*60+d.minute)*60+d.second;
}
uint64_t runtime_now(void){
    return epoch()*1000000000ULL+(sys.ticks%HZ)*(1000000000/HZ);
}
static long clock_read(int id,uintptr_t addr,int us) {
    uint64_t ns;
    switch(id){
    case 0:case 5: ns=runtime_now();break;
    case 1:case 4:case 6:case 7: ns=sys.ticks*(1000000000/HZ);break;
    case 2: ns=job_ticks()*(1000000000/HZ);break;
    case 3: ns=tasks[current].ticks*(1000000000/HZ);break;
    default:return -22;
    }
    uint64_t tv[2]={ns/1000000000,ns%1000000000/(us?1000:1)};
    return write_arg(addr,tv,sizeof tv);
}
static long resources(int who,uintptr_t dst){
    if(who < -1 || who>1)return -22;
    /* Time spent in user mode is accounted by the PIT across all threads.
       Kernel-mode CPU time is not separately metered by this scheduler. */
    uint64_t usage[18]={0};
    if(who!=-1){
        uint64_t ticks=who==1?tasks[current].ticks:job_ticks();
        usage[0]=ticks/HZ;
        usage[1]=(ticks%HZ)*(1000000/HZ);
        usage[4]=tasks[RUNNER].peak*(PAGE/1024);
    }
    return write_arg(dst,usage,sizeof usage);
}
static long memory_info(uintptr_t dst){
    struct System {
        uint64_t uptime,loads[3],total,free,shared,buffers,swap,swapfree;
        uint16_t tasks,pad;
        uint32_t align;
        uint64_t high,highfree;
        uint32_t unit,tail;
    } info={.uptime=sys.ticks/HZ,.total=sys.usable_pages,.free=sys.free_pages,.unit=PAGE};
    for(int i=0;i<MAX_TASKS;i++)if(tasks[i].alive)info.tasks++;
    return write_arg(dst,&info,sizeof info);
}
static long limits(int resource,uintptr_t dst){
    uint64_t n=resource==3?2*1024*1024:resource==7?FDS:resource==4?0:~0UL;
    return dst?write_arg(dst,(uint64_t[2]){n,n},16):0;
}
static long set_signal(unsigned sig,uintptr_t new,uintptr_t old) {
    /* There are no asynchronous user handlers. SIGPIPE/SIGINT probes may
       install dispositions but the VM never delivers a Unix signal. */
    if(sig==0||sig>=65)return -22;
    if(new && !access_ok(new,32,0))return -14;
    return old?write_arg(old,(uint64_t[4]){0},32):0;
}
long runtime_call(Frame *r){
    Task *t=tasks+current;
    uint64_t a=r->rdi,b=r->rsi,c=r->rdx,d=r->r10,e=r->r8,f=r->r9;
    char path[PATH_LEN],other[PATH_LEN];
    Handle h;
    int rc,fd=(int)a;
#ifdef ASTER_CALLS
    char trace[128];
    fmt(trace,sizeof trace,"sys %l %x %x %x %x %x %x",r->rax,a,b,c,d,e,f);
    logline(trace);
#endif
    switch (r->rax){
    case 0: case 1:return io(r->rax,fd,b,c);
    case 2:case 257:{
        int at=r->rax==257;
        rc=path_arg(path,at?fd:AT_CWD,at?b:a);
        if(rc<0)return rc;
#ifdef ASTER_TRACE
        if(!starts(path,"/lib/java/"))logline(path);
#endif
        return fs_open(path,at?c:b,at?d:c);
    }
    case 3:return fs_close(fd);
    case 4:case 6:case 262:{
        int at=r->rax==262;
        char first;
        if(at && d&0x1000 && copy_from_user(&first,b,1) && !first)
            return fs_valid(fd)?stat_data(fs_handle(fd),c):-9;
        rc=path_arg(path,at?fd:AT_CWD,at?b:a);
        if(rc<0)return rc;
        rc=fs_lookup(path,&h);
        return rc<0?rc:stat_data(&h,at?c:b);
    }
    case 5:return fs_valid(fd)?stat_data(fs_handle(fd),b):-9;
    case 7:case 16:case 22:case 23:case 41:case 44:case 45:case 48:case 51:case 52:case 53:case 55:
    case 213:case 232:case 233:case 270:case 271:case 281:case 291:case 293:case 441:
        return channel_call(r);
    case 8:return fs_seek(fd,b,c);
    case 9:return do_mmap(tasks+RUNNER,a,b,c,d,e,f);
    case 10:
        if((c&6)==6)return -13;
        if((c&~7UL)||b>512UL*1024*1024)return -22;
        return protect_user(tasks+RUNNER,a,b,perms(c));
    case 11:if(!b||b>512UL*1024*1024)return -22;return unmap_user(tasks+RUNNER,a,b)?0:-22;
    case 12:return do_brk(tasks+RUNNER,a);
    case 13:return set_signal(a,b,c);
    case 14:return c?write_arg(c,(uint64_t[1]){0},8):0;
    case 17:case 18:{
        if(!fs_valid(fd))return -9;
        size_t saved=fs_handle(fd)->pos;
        if(fs_seek(fd,d,0)<0)return -22;
        long n=io(r->rax==18,fd,b,c);
        fs_handle(fd)->pos=saved;return n;
    }
    case 19:case 20:return vio(r->rax==20,fd,b,c);
    case 21:case 269:case 439:{
        int at=r->rax!=21;
        rc=path_arg(path,at?fd:AT_CWD,at?b:a);
        if(rc<0)return rc;
        rc=fs_lookup(path,&h);
        if(rc<0)return rc;
        unsigned access=at?c:b;
        if(access>7)return -22;
        return ((h.mode>>6)&access)==access?0:-13;
    }
    case 25:return remap_user(tasks+RUNNER,a,b,c,d);
    case 28:return advise_user(tasks+RUNNER,a,b,c);
    case 32:return fs_dup(fd,0,0,0);
    case 33:return fs_dup(fd,(int)b,1,0);
    case 292:
        if(fd==(int)b || (c&~(uint64_t)O_CLOEXEC))return -22;
        return fs_dup(fd,(int)b,1,c&O_CLOEXEC);
    case 39:return 42;
    case 40:return fs_copy(b,c,a,0,d,1);
    case 326:return f?-22:fs_copy(a,b,c,d,e,0);
    case 285:return fs_reserve(fd,b,c,d);
    case 221:return fs_valid(fd)?(d<=5?0:-22):-9;
    case 137:
        rc=path_arg(path,AT_CWD,a);
        if(rc<0)return rc;
        if((rc=fs_lookup(path,&h))<0)return rc;
        return fs_space(&h,b);
    case 138:return fs_valid(fd)?fs_space(fs_handle(fd),b):-9;
    case 24:case 35:case 56:case 60:case 186:case 202:case 218:case 230:case 231:
    return thread_call(r);
    case 62:case 200:case 234:return -1;
    case 63:{
        char uts[6][65]={"Aster","aster","0.3.1","Aster 12","x86_64","local"};
        return write_arg(a,uts,sizeof uts);
    }
    case 72:return fs_fcntl(fd,b,c);
    case 74:case 75:
        if(!fs_valid(fd))return -9;
        return (fs_handle(fd)->mode&FT_MASK)==FT_CHR?-22:0;
    case 76:
        rc=path_arg(path,AT_CWD,a);
        if(rc<0)return rc;
        if((rc=fs_lookup(path,&h))<0)return rc;
        if(!(h.mode&0200))return -13;
        return fs_truncate(&h,b);
    case 77:
        if(!fs_valid(fd))return -9;
        if(!(fs_handle(fd)->flags&3))return -22;
        return fs_truncate(fs_handle(fd),b);
    case 79:if(strlen(workdir)+1>b)return -34;return write_arg(a,workdir,strlen(workdir)+1)<0?-14:(long)strlen(workdir)+1;
    case 80:case 81:
        if(r->rax==80){
            rc=path_arg(path,AT_CWD,a);
            if(rc<0)return rc;
            if((rc=fs_lookup(path,&h))<0)return rc;
        }else{
            if(!fs_valid(fd))return -9;
            h=*fs_handle(fd);
            if(h.node && !*h.node->path)return -2;
        }
        if((h.mode&FT_MASK)!=FT_DIR)return -20;
        if(!(h.mode&0100))return -13;
        copy(workdir,h.path,PATH_LEN);return 0;
    case 82:case 264:case 316:
        rc=path_arg(path,r->rax==82?AT_CWD:fd,r->rax==82?a:b);
        if(rc<0)return rc;
        rc=path_arg(other,r->rax==82?AT_CWD:(int)c,r->rax==82?b:d);
        if(r->rax==316 && e>1)return -22;
        return rc<0?rc:fs_rename(path,other,r->rax==316 && e==1);
    case 83:case 84:case 87:case 258:case 263:
        rc=path_arg(path,r->rax<100?AT_CWD:fd,r->rax<100?a:b);
        if(rc<0)return rc;
        if(r->rax==263 && (c&~512ULL))return -22;
        if(r->rax==83||r->rax==258)return fs_mkdir(path,r->rax==83?b:c);
        return fs_remove(path,r->rax==84 || (r->rax==263 && (c&512)));
    case 89:case 267:{
        int at=r->rax==267;
        rc=path_arg(path,at?fd:AT_CWD,at?b:a);
        if(rc<0)return rc;
        if(strcmp(path,"/proc/self/exe"))return -22;
        size_t n=strlen(tool_path());
        if((at?d:c)<n)n=at?d:c;
        return write_arg(at?c:b,tool_path(),n)<0?-14:(long)n;
    }
    case 90:case 91:case 268:{
        uint64_t mode=b;
        if(r->rax==91){
            if(!fs_valid(fd))return -9;
            h=*fs_handle(fd);
        }else{
            int at=r->rax==268;
            if(at)mode=c;
            rc=path_arg(path,at?fd:AT_CWD,at?b:a);
            if(rc<0)return rc;
            rc=fs_lookup(path,&h);
            if(rc<0)return rc;
        }
        return fs_chmod(&h,mode);
    }
    case 95:return fs_umask(a);
    case 96:return a?clock_read(0,a,1):0;
    case 97:return limits(a,b);
    case 98:return resources((int)a,b);
    case 99:return memory_info(a);
    case 100:
        if(a && write_arg(a,(uint64_t[4]){job_ticks(),0,0,0},32)<0)return -14;
        return sys.ticks;
    case 102:case 104:case 107:case 108:return 1000;
    case 110:return 1;
    case 131:return b?write_arg(b,(uint64_t[3]){0,2,0},24):0;
    case 157:
        if(a==16)return write_arg(b,t->task_name,sizeof t->task_name);
        if(a==15){
            char name[16]={0};
            for(unsigned i=0;i<15;i++){
                if(!copy_from_user(name+i,b+i,1))return -14;
                if(!name[i])break;
            }
            memcpy(t->task_name,name,sizeof name);
            return 0;
        }
        return -22;
    case 158:
        if(a==0x1002 && b<USER_HI){t->tls=b;set_tls(b);return 0;}
        if(a==0x1003)return write_arg(b,&t->tls,8);
        return -22;
    case 201:{uint64_t now=epoch();if(a&&write_arg(a,&now,8))return -14;return now;}
    case 204:
        if(b<8 || b%8)return -22;
        return copy_to_user(c,&(uint64_t){1},8)?8:-14;
    case 217:{
        if(c>sizeof bounce)c=sizeof bounce;
        if(!access_ok(b,c,1))return -14;
        long n=fs_list(fd,bounce,c);
        if(n>0)copy_to_user(b,bounce,n);
        return n;
    }
    case 228:return clock_read(a,b,0);
    case 229:return b?write_arg(b,(uint64_t[2]){0,1000000000/HZ},16):0;
    case 302:return c?-1:limits(b,d);
    case 318:
        if(c&~7ULL)return -22;
        if(!b)return 0;
        if(b>sizeof bounce)b=sizeof bounce;
        if(!access_ok(a,b,1))return -14;
        if(!random_bytes(bounce,b))return -38;
        copy_to_user(a,bounce,b);
        memset(bounce,0,b);
        return b;
    default:
#ifdef ASTER_TRACE
        lognum("unsupported system call ",r->rax);
#endif
        return -38;
    }
}
