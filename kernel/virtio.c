/* SPDX-License-Identifier: GPL-2.0-only */
/* Legacy/transitional VirtIO block and entropy transports on PCI bus 0, queue 0.
 * No user DMA. The queues and bounce buffers live in pinned kernel memory.
 * A firmware live boot without an explicitly attached VirtIO drive opens
 * neither AHCI nor ATA. The Home store also checks size and a 32-byte label. */
#include "kernel.h"
#define FEATURE_RO (1U<<5)
#define FEATURE_FLUSH (1U<<9)
#define SECTORS 128
#define MAX_QUEUE 1024
typedef struct PACKED {
    uint64_t addr;
    uint32_t len;
    uint16_t flags,next;
} Descriptor;
typedef struct PACKED {uint32_t type,reserved;uint64_t sector;} Request;
typedef struct {
    uint16_t io,size,seen;
    uint64_t sectors;
    uint8_t *data;
    Request req;
    volatile uint8_t status;
    uint8_t q[8*PAGE] ALIGNED(PAGE);
} Disk;
/* One buffer per device. Keep the entropy queue small to leave room in
   the fixed boot reservation for the third read-only block device. */
enum { READ_ONLY_DISKS=3, BLOCK_BYTES=SECTORS*512 };
static Disk home,rng,volumes[READ_ONLY_DISKS],builds;
static uint8_t entropy[PAGE] ALIGNED(PAGE);
static uint8_t buffers[2+READ_ONLY_DISKS][BLOCK_BYTES] ALIGNED(PAGE);
_Static_assert(LIBRARY_CHUNK+511 <= BLOCK_BYTES,"one unaligned media read");
static int labelled_builds;
static Disk *tools,*applications,*library;
static inline void out32(uint16_t port,uint32_t v){__asm__ volatile("outl %0,%1"::"a"(v),"Nd"(port));}
static inline uint32_t in32(uint16_t port){uint32_t v;__asm__ volatile("inl %1,%0":"=a"(v):"Nd"(port));return v;}
static uint32_t cfg(unsigned busdev,unsigned reg){
    out32(0xcf8,0x80000000U|(busdev<<8)|reg);return in32(0xcfc);
}
/* The device may only write to the published bounce area. */
static int issue(Disk *dev,uint32_t *used_bytes){
    uint16_t base=dev->io;
    Descriptor *table=(Descriptor*)dev->q;
    volatile uint16_t *avail=(volatile uint16_t*)(table+dev->size);
    volatile uint16_t *used=(volatile uint16_t*)UP((uintptr_t)(avail+3+dev->size));
    avail[0]=1;
    avail[2+dev->seen%dev->size]=0;
    __asm__ volatile("mfence":::"memory");
    avail[1]=dev->seen+1;
    __asm__ volatile("mfence":::"memory");
    out16(base+16,0);
    uint64_t start=sys.ticks;
    while(used[1]==dev->seen){
        if(sys.ticks-start>3*HZ){
            logline("virtio: timeout, device disabled");
            out8(base+18,0);dev->io=0;return 0;
        }
        __asm__ volatile("sti; pause; cli":::"memory");
    }
    __asm__ volatile("lfence":::"memory");
    if(used_bytes){
        volatile uint32_t *item=(volatile uint32_t*)(used+2+4*(dev->seen%dev->size));
        if(item[0])return 0;
        *used_bytes=item[1];
    }
    dev->seen++;
    (void)in8(base+19);
    return used[1]==dev->seen;
}
static int submit(Disk *dev,unsigned type,uint64_t lba,unsigned count){
    uint16_t base=dev->io;
    if(!base || count>SECTORS || lba>dev->sectors || count>dev->sectors-lba)return 0;
    Descriptor *table=(Descriptor*)dev->q;
    dev->req=(Request){type,0,lba};
    dev->status=0xff;
    table[0]=(Descriptor){(uintptr_t)&dev->req,sizeof(Request),1,count?1:2};
    table[1]=(Descriptor){(uintptr_t)dev->data,count*512,type?1:3,2};
    table[2]=(Descriptor){(uintptr_t)&dev->status,1,2,0};
    return issue(dev,NULL) && !dev->status;
}
int virtio_random(void *dst,size_t n){
    if(!rng.io)return 0;
    while(n){
        unsigned want=n>sizeof entropy?sizeof entropy:n;
        Descriptor *desc=(Descriptor*)rng.q;
        desc[0]=(Descriptor){(uintptr_t)rng.data,want,2,0};
        uint32_t got;
        if(!issue(&rng,&got) || !got || got>want)return 0;
        memcpy(dst,rng.data,got);
        memset(rng.data,0,got);
        dst=(uint8_t*)dst+got;n-=got;
    }
    return 1;
}
static void connect(unsigned fn) {
    uint32_t id=cfg(fn,0);
#ifdef ASTER_TRACE
    char trace[96];
    fmt(trace,96,"pci %u dev %x bar %x",fn,(uint64_t)id,(uint64_t)cfg(fn,16));
    logline(trace);
#endif
    int is_rng=id==0x10051af4;
    if(!is_rng && id!=0x10011af4)return;
    uint32_t bar=cfg(fn,0x10);
    if(!(bar&1) || (bar&~3U)<0x1000 || bar>0xffe0)return;
    uint16_t base=bar&~3U;
    uint16_t command=cfg(fn,4);
    out16(0xcfc,command|5);
    out8(base+18,0);
    if(in8(base+18)!=0)return;
    out8(base+18,1);
    out8(base+18,3);
    uint32_t features=in32(base);
    uint64_t cap=is_rng?0:in32(base+20)|((uint64_t)in32(base+24)<<32);
#ifdef ASTER_TRACE
    fmt(trace,96,"virtio features %x cap %l size %u pfn %u",(uint64_t)features,cap,in16(base+12),in32(base+8));
    logline(trace);
#endif
    Disk *dev;
    if(is_rng)dev=&rng;
    else if(features&FEATURE_RO){
        if(!cap||cap>2097152)return;
        unsigned slot=0;
        while(slot<sizeof volumes/sizeof *volumes && volumes[slot].io)slot++;
        if(slot==sizeof volumes/sizeof *volumes)return;
        dev=&volumes[slot];
    }else if(cap==131072 && (features&FEATURE_FLUSH)){
        dev=&builds;
    }else{
        if((cap!=2048 && cap!=16384) || !(features&FEATURE_FLUSH))return;
        dev=&home;
    }
    if(dev->io)return;
    out32(base+4,is_rng?0:features&(FEATURE_RO|FEATURE_FLUSH));
    out16(base+14,0);
    uint16_t n=in16(base+12);
    if(n<4 || n>MAX_QUEUE || (n&(n-1)) || in32(base+8))return;
    if(is_rng)dev->data=entropy;
    else if(dev==&home)dev->data=buffers[0];
    else if(dev==&builds)dev->data=buffers[1];
    else dev->data=buffers[2+(dev-volumes)];
    dev->io=base;dev->sectors=cap;dev->size=n;
    out32(base+8,(uintptr_t)dev->q/PAGE);
    out8(base+18,7);
    if(is_rng)logline("virtio: entropy source ready");
    else if(dev==&home)lognum("virtio: Home candidate sectors ",cap);
    else if(dev==&builds){
        if(submit(dev,0,0,1) && !memcmp(dev->data,"ASTBIN01-ASTER12-LOCAL-BUILDS-V1",32)){
            labelled_builds=1;
            logline("virtio: labelled Builds volume");
        }else logline("virtio: ignoring unlabelled Builds candidate");
    }else if(submit(dev,0,0,1)){
        if(!tools && !memcmp(dev->data,"ASTERPK1",8))tools=dev;
        else if(!applications && !memcmp(dev->data,"ASTAPP01",8))applications=dev;
        else if(!library && !memcmp(dev->data,"ASTMED01",8)){
            library=dev;
            logline("virtio: read-only media library");
        }else {logline("virtio: ignoring unknown or duplicate volume");return;}
        lognum("virtio: read-only volume sectors ",cap);
    }
}
void block_init(void){
    for(unsigned dev=0;dev<32;dev++){
        unsigned fn=dev<<3;
        if(cfg(fn,0)==~0U)continue;
        connect(fn);
        if(cfg(fn,12)&0x800000)for(unsigned j=1;j<8;j++)connect(fn+j);
    }
}
static uint64_t bytes(Disk *d){return d && d->io?d->sectors*512:0;}
static int read_bytes(Disk *d,size_t offset,void *dst,size_t n){
    if(offset>bytes(d) || n>bytes(d)-offset)return 0;
    while(n){
        size_t skip=offset%512;
        size_t count=BLOCK_BYTES-skip;
        if(count>n)count=n;
        if(!submit(d,0,offset/512,(count+skip+511)/512))return 0;
        memcpy(dst,d->data+skip,count);
        dst=(uint8_t*)dst+count;offset+=count;n-=count;
    }
    return 1;
}
/* Only the desktop can read this optional, separately labelled drive.
   Media parsing stays in ring 3. Never expose a DMA buffer or other disks. */
long library_call(uint64_t request,uint64_t dst){
    if(current!=DESKTOP)return ERR_ACCESS;
    uint64_t size=bytes(library);
    if(!request && !dst)return size;
    if(!size)return ERR_MISSING;
    LibraryRead r;
    if(!copy_from_user(&r,request,sizeof r))return ERR_POINTER;
    if(!r.length || r.length>LIBRARY_CHUNK || r.offset>size || r.length>size-r.offset)
        return ERR_SIZE;
    if(!access_ok(dst,r.length,true))return ERR_POINTER;
    unsigned skip=r.offset%512;
    if(!submit(library,0,r.offset/512,(skip+r.length+511)/512))return ERR_DISK;
    if(!copy_to_user(dst,library->data+skip,r.length))return ERR_POINTER;
    return r.length;
}
uint64_t volume_bytes(void){return bytes(tools);}
int volume_read(size_t offset,void *dst,size_t n){return read_bytes(tools,offset,dst,n);}
uint64_t application_bytes(void){return bytes(applications);}
int application_read(size_t offset,void *dst,size_t n){return read_bytes(applications,offset,dst,n);}
unsigned home_sectors(void){return home.io?home.sectors:0;}
int home_transfer(unsigned lba,void *ptr,unsigned count,int write){
    if(!home.io || !count || lba>=home.sectors || count>home.sectors-lba || (write && (!lba||sys.store!=STORED)))return 0;
    while(count){
        unsigned n=count>SECTORS?SECTORS:count;
        if(write)memcpy(home.data,ptr,n*512);
        if(!submit(&home,write,lba,n))return 0;
        if(!write)memcpy(ptr,home.data,n*512);
        ptr=(uint8_t*)ptr+n*512;lba+=n;count-=n;
    }
    return !write || submit(&home,4,0,0);
}

int build_attached(void){return labelled_builds && builds.io;}
int build_transfer(unsigned lba,void *ptr,unsigned count,int write){
    if(!build_attached() || !count || !lba || lba>=builds.sectors ||
       count>builds.sectors-lba || (write && sys.build_state!=STORED))return 0;
    while(count){
        unsigned n=count>SECTORS?SECTORS:count;
        if(write)memcpy(builds.data,ptr,n*512);
        if(!submit(&builds,write,lba,n))return 0;
        if(!write)memcpy(ptr,builds.data,n*512);
        ptr=(uint8_t*)ptr+n*512;lba+=n;count-=n;
    }
    return !write || submit(&builds,4,0,0);
}
