/* SPDX-License-Identifier: GPL-2.0-only */
#include "sandbox.h"
/* A single capability for the current runner. The app cannot address the
   desktop framebuffer or receive events directed at other windows. */
#define FRAME_REGION (820UL*1024*1024)
enum { QUEUE=32 };
static struct {
    AsterFrame *rgb;
    char title[48];
    AsterEvent events[QUEUE];
    unsigned head,count,dirty,kind;
    size_t written,consumed;
    AsterEvent active;
} channel;

int window_ready(void){return channel.rgb!=NULL;}
int window_pending(int id){
    return (id==RUNNER && channel.count) || (id==DESKTOP && channel.dirty);
}
int window_open(const ProgramInfo *info){
    if(!info->capabilities)return 1;
    if(info->abi!=2 || info->capabilities!=1 || channel.rgb)return 0;
    channel.rgb=cache_map(FRAME_REGION,sizeof(AsterFrame));
    if(!channel.rgb)return 0;
    channel.kind=FRAME_SIGNED;
    copy(channel.title,info->title,sizeof channel.title);
    return 1;
}
/*
 * Hosted applications get a private, byte-oriented character device only on
 * an explicit preview launch. The entire channel belongs to the job, including
 * partial records across writev/readv. It never aliases the real framebuffer.
 * A producer must wait for desktop acknowledgement of every complete frame.
 */
int window_preview(const char *name,int local){
    if(channel.rgb)return 0;
    channel.rgb=cache_map(FRAME_REGION,sizeof(AsterFrame));
    if(!channel.rgb)return 0;
    channel.kind=local?FRAME_LOCAL:FRAME_PREVIEW;
    copy(channel.title,name,sizeof channel.title);
    return 1;
}
int window_device(void){return channel.kind==FRAME_PREVIEW || channel.kind==FRAME_LOCAL;}
int window_readable(void){return channel.count || channel.consumed;}
int window_writable(void){return channel.rgb && !channel.dirty;}
long window_write(const void *data,size_t len,int nonblock){
    if(!window_device())return -9;
    if(!len)return 0;
    if(channel.dirty)return nonblock?-11:channel_wait(~0ULL);
    size_t room=sizeof(AsterFrame)-channel.written;
    if(len>room)len=room;
    memcpy((uint8_t*)channel.rgb+channel.written,data,len);
    channel.written+=len;
    if(channel.written==sizeof(AsterFrame)){
        channel.written=0;
        channel.dirty=1;
        tasks[DESKTOP].wake=0;
    }
    return len;
}
long window_read(void *data,size_t len,int nonblock){
    if(!window_device())return -9;
    if(!len)return 0;
    if(!channel.consumed){
        if(channel.count){
            channel.active=channel.events[channel.head];
            channel.head=(channel.head+1)%QUEUE;
            channel.count--;
        }else{
            if(nonblock)return -11;
            /* A zero event every 40 ms lets single-threaded event loops
               service timers without spinning. poll reports real events. */
            long rc=channel_wait(4);
            if(rc)return rc;
            channel.active=(AsterEvent){0};
        }
    }
    size_t remain=sizeof(AsterEvent)-channel.consumed;
    if(len>remain)len=remain;
    memcpy(data,(uint8_t*)&channel.active+channel.consumed,len);
    channel.consumed+=len;
    if(channel.consumed==sizeof(AsterEvent))channel.consumed=0;
    return len;
}
void window_close(void){
    if(channel.rgb)cache_release(FRAME_REGION,sizeof(AsterFrame));
    memset(&channel,0,sizeof channel);
}
long window_call(unsigned op,uint64_t a,uint64_t b){
    if(!channel.rgb)return current==DESKTOP?ERR_CLOSED:ERR_ACCESS;
    switch(op){
    case SYS_APP_PAINT:
        if(channel.dirty)return ERR_BUSY;
        if(!access_ok(a,sizeof(AsterFrame),0))return ERR_POINTER;
        copy_from_user(channel.rgb,a,sizeof(AsterFrame));
        channel.dirty=1;tasks[DESKTOP].wake=0;
        return 0;
    case SYS_APP_EVENT:
        if(!channel.count)return 0;
        if(!access_ok(a,sizeof(AsterEvent),1))return ERR_POINTER;
        copy_to_user(a,channel.events+channel.head,sizeof(AsterEvent));
        channel.head=(channel.head+1)%QUEUE;
        channel.count--;
        return 1;
    case SYS_WINDOW_FETCH:
        if(!channel.dirty)return 0;
        if(!access_ok(a,sizeof(AsterFrame),1) || !access_ok(b,sizeof channel.title,1))return ERR_POINTER;
        copy_to_user(a,channel.rgb,sizeof(AsterFrame));
        copy_to_user(b,channel.title,sizeof channel.title);
        channel.dirty=0;
        if(window_device())channel_changed();
        return channel.kind;
    case SYS_WINDOW_FORWARD:{
        if(channel.count==QUEUE)return ERR_BUSY;
        AsterEvent event;
        if(!copy_from_user(&event,a,sizeof event))return ERR_POINTER;
        if(event.type==ASTER_KEY){
            if(event.key<0 || event.key>255)return ERR_SIZE;
            event.x=event.y=0;
        }else if(event.type!=ASTER_CLICK || (unsigned)event.x>=ASTER_WIDTH ||
                 (unsigned)event.y>=ASTER_HEIGHT)return ERR_SIZE;
        channel.events[(channel.head+channel.count)%QUEUE]=event;
        channel.count++;
        if(window_device())channel_changed();
        else tasks[RUNNER].wake=0;
        return 0;
    }
    default:return ERR_ACCESS;
    }
}
