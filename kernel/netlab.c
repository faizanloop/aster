/* SPDX-License-Identifier: GPL-2.0-only */
/* Opt-in transitional virtio-net PCI for an isolated QEMU fixture. Ethernet
 * only in the kernel. No interrupts, offloads, I/O passthrough or user DMA. */
#include "kernel.h"

enum { SLOT=4, DESC_MAX=1024, HDR=10, DMA_BYTES=HDR+LAB_FRAME };
typedef struct PACKED {
    uint64_t address;
    uint32_t length;
    uint16_t flags,next;
} Desc;
typedef struct { uint32_t id,length; } Used;
typedef struct {
    uint16_t n, seen, posted;
    uint8_t area[8*PAGE] ALIGNED(PAGE);
    uint8_t data[SLOT][DMA_BYTES] ALIGNED(16);
} Queue;
static Queue rx,tx;
static uint16_t base;
static int busy;
static LabFrame frame;
static const uint8_t mac[6]={0x52,0x54,0,0x41,0x53,0x54};
static const uint8_t local[4]={10,0,2,15}, peer[4]={10,0,2,100};

static void wr32(uint16_t p,uint32_t v){__asm__ volatile("outl %0,%1"::"a"(v),"Nd"(p));}
static uint32_t rd32(uint16_t p){uint32_t v;__asm__ volatile("inl %1,%0":"=a"(v):"Nd"(p));return v;}
static uint32_t pci(unsigned fn,unsigned reg){
    wr32(0xcf8,0x80000000U|(fn<<8)|reg);
    return rd32(0xcfc);
}
static void barrier(void){__asm__ volatile("mfence":::"memory");}
static volatile uint16_t *avail(Queue *q){return (volatile uint16_t *)(q->area+q->n*sizeof(Desc));}
static volatile uint16_t *used(Queue *q){return (volatile uint16_t *)(q->area+PAGE*(((q->n*18U+6U)+PAGE-1)/PAGE));}
static void post(Queue *q,unsigned id,unsigned bytes,unsigned flags){
    Desc *d=(Desc *)q->area;
    d[id*2]=(Desc){(uintptr_t)q->data[id],HDR,flags|1,id*2+1};
    d[id*2+1]=(Desc){(uintptr_t)(q->data[id]+HDR),bytes-HDR,flags,0};
    volatile uint16_t *a=avail(q);
    a[0]=1; /* polled queues */
    a[2+q->posted%q->n]=id*2;
    barrier();
    a[1]=++q->posted;
    barrier();
}
static int take(Queue *q,Used *out){
    volatile uint16_t *u=used(q);
    if(u[1]==q->seen)return 0;
    if((uint16_t)(u[1]-q->seen)>SLOT){out8(base+18,0);base=0;return -1;}
    barrier();
    volatile Used *v=(volatile Used *)(u+2);
    unsigned i=q->seen++%q->n;
    out->id=v[i].id;out->length=v[i].length;
    (void)in8(base+19);
    return 1;
}
static int attach_queue(uint16_t p,unsigned index,Queue *q){
    out16(p+14,index);
    unsigned n=in16(p+12);
    if(n<SLOT*2 || n>DESC_MAX || (n&(n-1)) || rd32(p+8))return 0;
    q->n=n;
    wr32(p+8,(uintptr_t)q->area/PAGE);
    return 1;
}
void lab_init(void){
    for(unsigned fn=0;fn<256;fn++){
        if(pci(fn,0)!=0x10001af4)continue;
        unsigned bar=pci(fn,0x10);
        if(!(bar&1) || (bar&~3U)<0x1000 || bar>0xffc0)continue;
        uint16_t io=bar&~3U;
        /* Firmware need not enable port decode on a peripheral it did not boot.
           Probe config with I/O only. Do not enable DMA until the opt-in matches. */
        uint16_t cmd=pci(fn,4);
        out16(0xcfc,(cmd|1U)&~4U);
        unsigned i=0;
        if(rd32(io)&(1U<<5))while(i<6 && in8(io+20+i)==mac[i])i++;
        if(i!=6){out16(0xcfc,cmd);continue;}
        out16(0xcfc,(cmd|0x405U)&~2U);
        out8(io+18,0);
        if(in8(io+18))return;
        out8(io+18,1);out8(io+18,3);
        wr32(io+4,1U<<5); /* MAC only; 10-byte legacy header, no merged buffers */
        if(!attach_queue(io,0,&rx)||!attach_queue(io,1,&tx)){out8(io+18,0);return;}
        base=io;
        for(i=0;i<SLOT;i++)post(&rx,i,DMA_BYTES,2);
        out8(base+18,7);out16(base+16,0);
        logline("network: isolated Aster lab NIC ready");
        return;
    }
}
/* Allow only the configured IPv4/TCP lab service and address resolution.
 * This is deliberately not a raw networking API. */
static int allowed(const LabFrame *f){
    const uint8_t *p=f->data;
    if(f->size<42 || f->size>LAB_FRAME || memcmp(p+6,mac,6))return 0;
    if(p[12]==8 && p[13]==6)
        return p[21]==1 && !memcmp(p+28,local,4) && !memcmp(p+38,peer,4);
    return p[12]==8 && p[13]==0 && f->size>=54 && p[14]==0x45 &&
           !(p[20]&0xbf) && !p[21] && p[23]==6 &&
           !memcmp(p+26,local,4) && !memcmp(p+30,peer,4) &&
           p[36]==0 && p[37]==80;
}
int lab_call(uint64_t action,uint64_t address){
    if(current!=DESKTOP)return ERR_ACCESS;
    if(action==LAB_LINK_STATE)return !!base;
    if(!base)return ERR_ACCESS;
    if(action==LAB_LINK_SEND){
        if(!copy_from_user(&frame,address,sizeof frame))return ERR_POINTER;
        if(!allowed(&frame))return ERR_ACCESS;
        Used done;
        if(busy){
            int status=take(&tx,&done);
            if(status<0)return ERR_ACCESS;
            if(!status)return ERR_BUSY;
            if(done.id!=0){out8(base+18,0);base=0;return ERR_ACCESS;}
            busy=0;
        }
        memset(tx.data[0],0,HDR);
        memcpy(tx.data[0]+HDR,frame.data,frame.size);
        unsigned bytes=frame.size<60?60:frame.size;
        if(bytes>frame.size)memset(tx.data[0]+HDR+frame.size,0,bytes-frame.size);
        post(&tx,0,HDR+bytes,0);
        busy=1;out16(base+16,1);
        return 1;
    }
    if(action!=LAB_LINK_RECEIVE)return ERR_ACCESS;
    if(!access_ok(address,sizeof frame,1))return ERR_POINTER;
    Used done;
    int status=take(&rx,&done);
    if(status<=0)return status;
    if(done.id>=SLOT*2 || done.id%2){out8(base+18,0);base=0;return ERR_ACCESS;}
    memset(&frame,0,sizeof frame);
    if(done.length>HDR && done.length<=DMA_BYTES){
        frame.size=done.length-HDR;
        memcpy(frame.data,rx.data[done.id/2]+HDR,frame.size);
    }
    post(&rx,done.id/2,DMA_BYTES,2);out16(base+16,0);
    if(!frame.size)return 0;
    return copy_to_user(address,&frame,sizeof frame)?1:ERR_POINTER;
}
