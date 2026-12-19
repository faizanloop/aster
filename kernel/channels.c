/* SPDX-License-Identifier: GPL-2.0-only */
#include "sandbox.h"

/* Anonymous pipes and local stream socket pairs are private to one job.
   No socket can name a path, contact another job or access a network.
   A queue owns a single zeroed page. Closures are per open description,
   so a dup keeps the peer alive until the last descriptor is closed. */
#define PAIRS (FDS/2)
#define SETS 8
enum { IN=1, PRI=2, OUT=4, ERR=8, HUP=16, INVALID=32, RDHUP=8192, ONESHOT=1<<30 };
typedef struct Endpoint {
    struct Endpoint *peer;
    uint64_t page;
    unsigned start,count;
    int readable,writable,open;
} Endpoint;
static Endpoint pairs[PAIRS][2];
typedef struct PACKED { uint32_t events; uint64_t data; } Notification;
typedef struct { Handle *file; int fd; Notification config; int disabled; } Watch;
typedef struct Selector { int used; unsigned next; Watch watch[FDS]; } Selector;
static Selector sets[SETS];

void channel_changed(void){
    /* Only one process can see the descriptors. Waking its I/O waiters
       causes revalidation on syscall restart, with no retained user pointers. */
    for(int i=RUNNER;i<MAX_TASKS;i++)
        if(runner_id(i) && tasks[i].alive && tasks[i].io_deadline)tasks[i].wake=0;
}
long channel_wait(uint64_t duration){
    Task *t=tasks+current;
    if(!duration || (t->io_deadline && sys.ticks>=t->io_deadline))return 0;
    if(!t->io_deadline)t->io_deadline=duration==~0ULL?duration:sys.ticks+duration;
    return WAIT_IO;
}
static int duration_arg(uint64_t addr,uint64_t *ticks,int micros){
    if(!addr){*ticks=~0ULL;return 0;}
    uint64_t ts[2];
    if(!copy_from_user(ts,addr,16))return -14;
    unsigned unit=micros?1000000:1000000000;
    if(ts[0]>1ULL<<40 || ts[1]>=unit)return -22;
    *ticks=ts[0]*HZ+(ts[1]+unit/HZ-1)/(unit/HZ);
    return 0;
}
static uint64_t milliseconds(int n){
    return n<0?~0ULL:((uint64_t)n*HZ+999)/1000;
}
static unsigned ready(Handle *h,int *input){
    if(!h)return INVALID;
    if(h->channel){
        Endpoint *p=h->channel,*peer=p->peer;
        unsigned mask=0;
        if(p->readable && (p->count || !peer->writable))mask|=IN;
        if(p->writable && peer->readable && peer->count<PAGE)mask|=OUT;
        if(p->writable && !peer->readable)mask|=ERR;
        if(p->readable && !peer->writable)mask|=RDHUP;
        if(!peer->open || (!peer->writable && !p->writable))mask|=HUP;
        return mask;
    }
    if(h->selector)return 0;
    if((h->mode&FT_MASK)==FT_CHR && !strcmp(h->path,"/dev/aster")){
        unsigned mask=0;
        if((h->flags&3)!=1 && window_readable())mask|=IN;
        if((h->flags&3) && window_writable())mask|=OUT;
        return mask;
    }
    if((h->mode&FT_MASK)==FT_CHR && !strcmp(h->path,"/dev/stdin")){
        if(tool_buffered())return IN;
        *input=1;
        return 0;
    }
    return IN|OUT;
}
static long idle(uint64_t ticks,int input){
    if(input && ticks==~0ULL && !tool_reader())return NEED_INPUT;
    return channel_wait(ticks);
}
void channel_close(Handle *h){
    if(h->selector)memset(h->selector,0,sizeof(Selector));
    for(int i=0;i<SETS;i++)if(sets[i].used)
        for(int j=0;j<FDS;j++)if(sets[i].watch[j].file==h)
            memset(&sets[i].watch[j],0,sizeof(Watch));
    Endpoint *p=h->channel;
    if(!p)return;
    if(p->page)page_release(p->page);
    p->page=0;p->count=0;p->readable=p->writable=p->open=0;
    channel_changed();
}
static long make_pair(uintptr_t result,unsigned flags,int socket){
    if(flags&~(O_CLOEXEC|O_NONBLOCK))return -22;
    if(!access_ok(result,8,1))return -14;
    int i=0;
    while(i<PAIRS && (pairs[i][0].open || pairs[i][1].open))i++;
    if(i==PAIRS || sys.free_pages<1028)return -24;
    Endpoint *ports=pairs[i];
    memset(ports,0,sizeof pairs[i]);
    int fd[2];
    for(int j=0;j<2;j++){
        Handle h={.mode=(socket?FT_SOCK:FT_FIFO)|0600,
                  .flags=(socket?2:j)|(flags&O_NONBLOCK),.channel=ports+j};
        fmt(h.path,sizeof h.path,socket?"socket:[%d]":"pipe:[%d]",i);
        fd[j]=fs_attach(&h,flags&O_CLOEXEC);
        if(fd[j]<0){
            if(j)fs_close(fd[0]);
            return fd[j];
        }
        ports[j]=(Endpoint){.peer=ports+(1-j),.readable=socket||!j,.writable=socket||j,
                            .open=1,.page=(socket||!j)?page_alloc():0};
    }
    copy_to_user(result,fd,sizeof fd);
    return 0;
}
long channel_data(Handle *h,void *buf,size_t len,int write,unsigned flags){
    if(!len)return 0;
    int nonblock=(flags&64) || (h->flags&O_NONBLOCK);
    if(flags&~(2U|64U|16384U))return -95;
    Endpoint *p=h->channel,*q=write?p->peer:p;
    if(write){
        if(!p->writable || !q->readable)return -32;
        size_t room=PAGE-q->count;
        if(!room || (len<=PAGE && len>room && (h->mode&FT_MASK)==FT_FIFO))
            return nonblock?-11:channel_wait(~0ULL);
        if(len>room)len=room;
    }else{
        if(!p->readable)return 0;
        if(!p->count){
            if(!p->peer->writable)return 0;
            return nonblock?-11:channel_wait(~0ULL);
        }
        if(len>p->count)len=p->count;
    }
    size_t pos=(q->start+(write?q->count:0))%PAGE;
    size_t n=PAGE-pos;
    if(n>len)n=len;
    uint8_t *ring=physical(q->page),*bytes=buf;
    if(write){
        memcpy(ring+pos,bytes,n);
        if(n<len)memcpy(ring,bytes+n,len-n);
        q->count+=len;
    }else{
        memcpy(bytes,ring+pos,n);
        if(n<len)memcpy(bytes+n,ring,len-n);
        if(flags&2)return len; /* MSG_PEEK */
        q->start=(pos+len)%PAGE;
        q->count-=len;
    }
    channel_changed();
    return len;
}

static long poll_many(uintptr_t addr,size_t count,uint64_t timeout){
    struct Poll {int fd;uint16_t events,ready;} p[FDS];
    if(count>FDS)return -22;
    if(count && (!access_ok(addr,count*sizeof *p,1) || !copy_from_user(p,addr,count*sizeof *p)))return -14;
    int result=0,input=0;
    for(size_t i=0;i<count;i++){
        int ignore=0;
        unsigned mask=p[i].events;
        p[i].ready=p[i].fd<0?0:ready(fs_handle(p[i].fd),mask&IN?&input:&ignore)&(mask|ERR|HUP|INVALID);
        if(p[i].ready)result++;
    }
    if(!result){
        long rc=idle(timeout,input);
        if(rc)return rc;
    }
    copy_to_user(addr,p,count*sizeof *p);
    return result;
}
static long select_many(int count,uintptr_t rd,uintptr_t wr,uintptr_t ex,uint64_t timeout){
    if(count<0 || count>FDS)return -22;
    uintptr_t positions[]={rd,wr,ex};
    uint64_t bits[3][(FDS+63)/64]={{0}};
    size_t bytes=((count+63)/64)*8;
    uint64_t wanted[3][(FDS+63)/64]={{0}};
    for(unsigned i=0;i<3;i++)if(positions[i] &&
        (!access_ok(positions[i],bytes,1) || !copy_from_user(wanted[i],positions[i],bytes)))return -14;
    int result=0,input=0;
    for(int i=0;i<count;i++){
        uint64_t bit=1ULL<<(i%64);
        unsigned interest[]={IN|ERR|HUP,OUT|ERR,PRI};
        for(int j=0;j<3;j++)if(positions[j] && (wanted[j][i/64]&bit)){
            if(!fs_valid(i))return -9;
            int ignore=0;
            if(ready(fs_handle(i),j==0?&input:&ignore)&interest[j]){
                bits[j][i/64]|=bit;result++;
            }
        }
    }
    if(!result){
        long rc=idle(timeout,input);
        if(rc)return rc;
    }
    for(int i=0;i<3;i++)if(positions[i])copy_to_user(positions[i],bits[i],bytes);
    return result;
}
static long new_selector(unsigned flags){
    if(flags&~O_CLOEXEC)return -22;
    for(int i=0;i<SETS;i++)if(!sets[i].used){
        Handle h={.selector=sets+i,.flags=2,.mode=0600};
        fmt(h.path,sizeof h.path,"epoll:[%d]",i);
        int fd=fs_attach(&h,flags&O_CLOEXEC);
        if(fd>=0)sets[i].used=1;
        return fd;
    }
    return -24;
}
static long control(int ep,int op,int fd,uintptr_t arg){
    Handle *h=fs_handle(ep),*target=fs_handle(fd);
    if(!h || !target)return -9;
    if(!h->selector || h==target)return -22;
    if(!target->channel && strcmp(target->path,"/dev/stdin"))return -1;
    Selector *set=h->selector;
    Watch *found=NULL,*free=NULL;
    for(int i=0;i<FDS;i++){
        Watch *w=set->watch+i;
        if(w->file==target && w->fd==fd)found=w;
        else if(!w->file && !free)free=w;
    }
    if(op==1 && found)return -17;
    if(op!=1 && !found)return -2;
    if(op==2){
        memset(found,0,sizeof *found);
        channel_changed();
        return 0;
    }
    if(op!=1 && op!=3)return -22;
    Notification config;
    if(!copy_from_user(&config,arg,sizeof config))return -14;
    if(config.events&~(unsigned)(IN|OUT|PRI|HUP|ERR|RDHUP|ONESHOT))return -95;
    if(!found)found=free;
    if(!found)return -28;
    *found=(Watch){target,fd,config,0};
    channel_changed();
    return 0;
}
static long events(int ep,uintptr_t output,int max,uint64_t timeout){
    Handle *h=fs_handle(ep);
    if(!h)return -9;
    Selector *set=h->selector;
    if(!set || max<=0)return -22;
    if(max>FDS)max=FDS;
    Notification out[FDS];
    if(!access_ok(output,max*sizeof *out,1))return -14;
    int input=0,total=0;
    unsigned base=set->next;
    for(int i=0;i<FDS && total<max;i++){
        int j=(base+i)%FDS;
        Watch *w=set->watch+j;
        if(!w->file || w->disabled)continue;
        int ignore=0;
        unsigned mask=ready(w->file,w->config.events&IN?&input:&ignore)&(w->config.events|ERR|HUP);
        if(!mask)continue;
        out[total++]=(Notification){mask,w->config.data};
        if(w->config.events&ONESHOT)w->disabled=1;
        set->next=(j+1)%FDS;
    }
    if(!total)return idle(timeout,input);
    copy_to_user(output,out,total*sizeof(Notification));
    return total;
}
static long socket_info(uintptr_t buffer,uintptr_t size,const void *data,unsigned len){
    if(!access_ok(size,4,1))return -14;
    unsigned n;
    if(!copy_from_user(&n,size,sizeof n))return -14;
    unsigned take=n<len?n:len;
    if(!copy_to_user(buffer,data,take))return -14;
    copy_to_user(size,&len,sizeof len);
    return 0;
}
long channel_call(Frame *r){
    uint64_t a=r->rdi,b=r->rsi,c=r->rdx,d=r->r10,e=r->r8,f=r->r9;
    uint64_t delay;
    int rc;
    Handle *h=fs_handle(a);
    switch(r->rax){
    case 7:return poll_many(a,b,milliseconds((int)c));
    case 16:
        if(!h)return -9;
        if(b==0x5421){
            int set;
            if(!copy_from_user(&set,c,4))return -14;
            h->flags=set?h->flags|O_NONBLOCK:h->flags&~O_NONBLOCK;
            return 0;
        }
        if(b==0x541b && h->channel){
            if(!copy_to_user(c,&h->channel->count,4))return -14;
            return 0;
        }
        return -25;
    case 22:case 293:return make_pair(a,r->rax==22?0:b,0);
    case 23:case 270:
        rc=duration_arg(e,&delay,r->rax==23);
        return rc<0?rc:select_many(a,b,c,d,delay);
    case 41:return -97; /* No addressable sockets. */
    case 44:case 45:case 48:case 51:case 52:case 55:
        if(!h)return -9;
        if((h->mode&FT_MASK)!=FT_SOCK || !h->channel)return -88;
        if(r->rax==51 || r->rax==52){
            uint16_t family=1; /* unnamed AF_UNIX */
            return socket_info(b,c,&family,sizeof family);
        }
        if(r->rax==55){
            if(b!=1)return -92;
            int value;
            if(c==3 || c==39)value=1;
            else if(c==4 || c==38)value=0;
            else if(c==7 || c==8)value=PAGE;
            else return -92;
            return socket_info(d,e,&value,sizeof value);
        }
        if(r->rax==48){
            if(b>2)return -22;
            if(b!=1)h->channel->readable=0;
            if(b!=0)h->channel->writable=0;
            channel_changed();
            return 0;
        }
        if(c>PAGE)c=PAGE;
        if(c && !access_ok(b,c,r->rax==45))return -14;
        if(r->rax==44 && e)return -106;
        if(r->rax==45 && e){
            uint16_t family=1;
            if((rc=socket_info(e,f,&family,sizeof family))<0)return rc;
        }
        uint8_t data[PAGE];
        if(r->rax==44 && !copy_from_user(data,b,c))return -14;
        long n=channel_data(h,data,c,r->rax==44,d);
        if(n>0 && r->rax==45)copy_to_user(b,data,n);
        return n;
    case 53:
        if(a!=1 || (b&15)!=1 || c)return -97;
        return make_pair(d,b&~15ULL,1);
    case 213:return (int)a>0?new_selector(0):-22;
    case 232:case 281:return events(a,b,c,milliseconds((int)d));
    case 233:return control(a,b,c,d);
    case 271:
        rc=duration_arg(c,&delay,0);
        return rc<0?rc:poll_many(a,b,delay);
    case 291:return new_selector(a);
    case 441:
        rc=duration_arg(d,&delay,0);
        return rc<0?rc:events(a,b,c,delay);
    default:return -38;
    }
}
