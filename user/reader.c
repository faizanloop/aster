/* SPDX-License-Identifier: GPL-2.0-only */
/* Local documents, read-only media and an optional restricted QEMU link.
 * The guest requests only fixed routes. HTTPS and HTML extraction for web
 * pages run on the host. Remote content never enters the Home link parser. */
#include "apps.h"
#include "library.h"
#include "webdoc.h"

enum { HOME, MOVING, READ, BAD, LOCAL, PICK, LAB_DOC, WEB, MEDIA };
enum { WEB_INDEX=10, MEDIA_OPEN=11, WEB_OPEN=90, WEB_BACK=99 };
/* Navigation targets are small integers, never arbitrary guest URL strings. */
enum { WEB_MAX=8, URL_MAX=200 };
static char addresses[WEB_MAX][URL_MAX+1];
static unsigned address_count, back_stack[WEB_MAX], back_count;
static uint64_t reconnect_at;
enum { ARP=1,SYN,RESPONSE,DRAIN };
enum { ACK=16, FIN=1 };
#define CAP (12*1024 + 1024)
static const uint8_t mac[]={0x52,0x54,0,0x41,0x53,0x54};
static const uint8_t local[]={10,0,2,15}, remote[]={10,0,2,100};
static const uint8_t slirp_router[]={0x52,0x55,10,0,2,2};
static uint8_t link[6];
static LabFrame in,out;
static unsigned page, phase, mode, ack_pending, last_path, request_size, rsp_len;
static uint64_t limit, retry;
static uint32_t mine, theirs, request_seq, last_ack;
static unsigned port, attempt;
static char rsp[CAP+1], text_body[CAP+1], http_request[160];
static char fault[70];
static int scroll_row, scroll_limit;
_Static_assert(WEB_NAME_MAX==MAX_NAME,"Reader names must match Home names");
static WebDoc web,pending_web;
static char active_name[MAX_NAME], previous[8][MAX_NAME];
static unsigned history_count, show_links;
static char local_name[MAX_NAME], local_source[FILE_LEN], local_status[80];
enum { PICK_FIRST=24, PICK_ROW_HEIGHT=25 };
static char picker_names[MAX_FILES][MAX_NAME];
static int picker_count, picker_focus, picker_top, picker_origin;
static const char demo[] =
    "<style>body{background:#f4f4ef;color:#242b27;padding:28px}h1{color:#19493d}</style>"
    "<h1>Aster Field Notes</h1><p>HTML and CSS rendered on Aster's own kernel.</p>"
    "<h2>Open your own page</h2><p>Save a file ending in .html to Home, then choose Open HTML.</p>"
    "<p>This viewer does not run scripts or load remote resources.</p>";


static unsigned get16(const uint8_t *p){return (unsigned)p[0]*256+p[1];}
static uint32_t get32(const uint8_t *p){return (uint32_t)get16(p)<<16|get16(p+2);}
static void put16(uint8_t *p,unsigned n){p[0]=n>>8;p[1]=n;}
static void put32(uint8_t *p,uint32_t n){put16(p,n>>16);put16(p+2,n);}
static unsigned addsum(unsigned sum,const uint8_t *p,unsigned n){
    while(n>1){sum+=get16(p);p+=2;n-=2;}
    return n?sum+((unsigned)*p<<8):sum;
}
static unsigned fold(unsigned s){while(s>>16)s=(s&65535)+(s>>16);return (~s)&65535;}
static unsigned tcpsum(const uint8_t *ip,const uint8_t *tcp,unsigned n){
    return fold(addsum(addsum(6+n,ip+12,8),tcp,n));
}
static void eth(const uint8_t *dst,unsigned type,unsigned n){
    memset(&out,0,sizeof out);out.size=n;
    memcpy(out.data,dst,6);memcpy(out.data+6,mac,6);put16(out.data+12,type);
}
static int send_now(void){return os(SYS_LAB_NET,LAB_LINK_SEND,&out)==1;}
static int arp_request(void){
    static const uint8_t broadcast[]={255,255,255,255,255,255};
    eth(broadcast,0x806,42);
    uint8_t *p=out.data+14;
    put16(p,1);put16(p+2,0x800);p[4]=6;p[5]=4;put16(p+6,1);
    memcpy(p+8,mac,6);memcpy(p+14,local,4);memcpy(p+24,remote,4);
    return send_now();
}
static int wire(unsigned flags,uint32_t seq,const char *data,unsigned n){
    eth(link,0x800,54+n);
    uint8_t *ip=out.data+14,*t=ip+20;
    ip[0]=0x45;put16(ip+2,40+n);ip[6]=0x40;ip[8]=64;ip[9]=6;
    memcpy(ip+12,local,4);memcpy(ip+16,remote,4);put16(ip+10,fold(addsum(0,ip,20)));
    put16(t,port);put16(t+2,80);put32(t+4,seq);put32(t+8,(flags&ACK)?theirs:0);
    t[12]=0x50;t[13]=flags;put16(t+14,2048);
    if(n)memcpy(t+20,data,n);
    put16(t+16,tcpsum(ip,t,20+n));
    return send_now();
}
static int eqi(const char *a,const char *b,unsigned n){
    for(unsigned i=0;i<n;i++){
        unsigned x=(uint8_t)a[i],y=(uint8_t)b[i];
        if(x>='A' && x<='Z')x+=32;
        if(y>='A' && y<='Z')y+=32;
        if(x!=y)return 0;
    }
    return 1;
}
/* Validate the catalog independently of the host. For a page, require the
 * first line to match the chosen entry before exposing any of its text. */
static int web_response(char *body) {
    if(page==WEB_INDEX){
        const char prefix[]="aster://web\n# Web pages\n";
        if(!starts(body,prefix))return -1;
        char *p=body+sizeof prefix-1;
        unsigned count=0;
        while(*p){
            if(count>=WEB_MAX || *p!='1'+(int)count || !starts(p+1,". https://"))return -1;
            p+=3;
            unsigned n=0;
            while(*p && *p!='\n'){
                if(*p<'!' || *p>'~' || n>=URL_MAX)return -1;
                addresses[count][n++]=*p++;
            }
            if(n<=8)return -1;
            addresses[count++][n]=0;
            if(*p)p++;
        }
        if(!count)return -1;
        address_count=count;
    }else{
        unsigned slot=page-WEB_INDEX-1;
        if(slot>=address_count || !starts(body,addresses[slot]))return -1;
        if(body[strlen(addresses[slot])]!='\n')return -1;
    }
    char *p=body;
    while(*p && *p!='\n')p++;
    if(!*p || !p[1])return -1;
    memmove(body,p+1,strlen(p+1)+1);
    return 3;
}
/* Strict HTTP/1.x fixture: only bounded successful responses with identity
 * content. Only the fixed markup endpoint can supply inert HTML. */
static int response(void){
    if(rsp_len<16)return 0;
    if((memcmp(rsp,"HTTP/1.0 200 ",13) && memcmp(rsp,"HTTP/1.1 200 ",13)))return -1;
    unsigned end=0;
    for(unsigned i=0;i+3<rsp_len;i++)if(!memcmp(rsp+i,"\r\n\r\n",4)){end=i+4;break;}
    if(!end)return rsp_len>1024?-1:0;
    if(end>1024)return -1;
    int length=-1, type=0;
    for(unsigned i=0;i<end-2;){
        unsigned j=i;
        while(j+1<end && memcmp(rsp+j,"\r\n",2))j++;
        if(j+1>=end)return -1;
        if(j-i>=15 && eqi(rsp+i,"Content-Length:",15)){
            if(length>=0)return -1;
            unsigned k=i+15;
            while(k<j && rsp[k]==' ')k++;
            if(k==j)return -1;
            length=0;
            for(;k<j;k++){
                if(rsp[k]<'0'||rsp[k]>'9')return -1;
                length=length*10+rsp[k]-'0';
                if(length>(page>=WEB_INDEX?CAP-1024:3072))return -1;
            }
        }else if(j-i>=13 && eqi(rsp+i,"Content-Type:",13)){
            if(type)return -1;
            unsigned k=i+13;
            while(k<j && (rsp[k]==' ' || rsp[k]=='\t'))++k;
            unsigned e=k;
            while(e<j && rsp[e]!=';')++e;
            while(e>k && (rsp[e-1]==' ' || rsp[e-1]=='\t'))--e;
            if(e-k==10 && eqi(rsp+k,"text/plain",10))type=1;
            else if(e-k==9 && eqi(rsp+k,"text/html",9))type=2;
            else return -1;
        }else if((j-i>=18 && eqi(rsp+i,"Transfer-Encoding:",18)) ||
                (j-i>=17 && eqi(rsp+i,"Content-Encoding:",17)))return -1;
        i=j+2;
    }
    if(type!=(page==9?2:1) || length<0)return -1;
    if((unsigned)length>rsp_len-end)return 0;
    if((unsigned)length!=rsp_len-end)return -1;
    if(type==2){
        if(!web_document(rsp+end,(size_t)length,&pending_web))return -1;
        web=pending_web;
        return 2;
    }
    for(int i=0;i<length;i++){
        unsigned c=(uint8_t)rsp[end+i];
        text_body[i]=c=='\n'?'\n':c>=32 && c<=126?c:' ';
    }
    text_body[length]=0;return page>=WEB_INDEX?web_response(text_body):1;
}
static int fail(const char *msg){
    mode=BAD;phase=0;copy(fault,msg,sizeof fault);return 1;
}
static int on_packet(void){
    uint8_t *p=in.data;
    if(in.size<42 || memcmp(p,mac,6))return 0;
    if(phase==ARP && get16(p+12)==0x806 && get16(p+14)==1 && get16(p+16)==0x800 &&
        p[18]==6 && p[19]==4 && get16(p+20)==2 && !memcmp(p+22,p+6,6) &&
        !memcmp(p+28,remote,4)&&!memcmp(p+32,mac,6)&&!memcmp(p+38,local,4)){
        memcpy(link,p+6,6);phase=SYN;retry=0;return 0;
    }
    /* QEMU slirp forwards the fixed lab-IP TCP reply using its router MAC. */
    if(phase< SYN || in.size<54 || get16(p+12)!=0x800 ||
       (memcmp(p+6,link,6) && memcmp(p+6,slirp_router,6)))return 0;
    uint8_t *ip=p+14;
    unsigned n=get16(ip+2),ihl=(ip[0]&15)*4;
    if((ip[0]>>4)!=4 || ihl<20 || n<ihl+20 || n>in.size-14U || ip[9]!=6 ||
       (get16(ip+6)&0xbfff) || memcmp(ip+12,remote,4) || memcmp(ip+16,local,4) ||
       fold(addsum(0,ip,ihl)))return 0;
    uint8_t *t=ip+ihl;
    n-=ihl;
    unsigned skip=(t[12]>>4)*4,flags=t[13];
    if(skip<20 || skip>n || get16(t)!=80 || get16(t+2)!=port || tcpsum(ip,t,n))return 0;
    uint32_t seq=get32(t+4),ack=get32(t+8);
    if(phase==SYN){
        if(flags!=0x12 || ack!=mine+1)return 0;
        theirs=seq+1;mine++;request_seq=mine;last_ack=mine;
        phase=RESPONSE;retry=0;return 0;
    }
    if(!(flags&ACK) || (int32_t)(ack-mine)>0)return 0;
    if((int32_t)(ack-last_ack)>0)last_ack=ack;
    if((flags&4) && seq==theirs){if(mode==MOVING)return fail("The lab service closed the connection.");phase=0;return 0;}
    if(flags&2)return 0;
    unsigned size=n-skip;
    if(seq!=theirs){if(size || flags&FIN)ack_pending=1;return 0;}
    if(phase==RESPONSE && size){
        if(size>CAP-rsp_len)return fail("Response exceeds the reader limit.");
        memcpy(rsp+rsp_len,t+skip,size);rsp_len+=size;theirs+=size;ack_pending=1;
    }
    if(flags&FIN){theirs++;ack_pending=1;}
    if(phase==RESPONSE){
        int valid=response();
        if(valid<0)return fail(page>=WEB_INDEX?"Web pages unavailable. Launch with --web-page.":"Unsupported or malformed lab response.");
        if(valid){
            mode=valid==3?WEB:valid==2?LAB_DOC:READ;
            phase=DRAIN;scroll_row=0;
            /* QEMU's forwarded socket closes and reconnects between GETs. */
            reconnect_at=system_info.ticks+HZ+HZ/5;
            return 1;
        }
        if(flags&FIN)return fail("Lab response ended before the document.");
    }
    return 0;
}
int reader_tick(void){
    if(mode==MEDIA)return library_tick();
    if(!phase)return 0;
    uint64_t now=system_info.ticks;
    if(now>=limit){
        phase=0;
        return mode==MOVING?fail(page>=WEB_INDEX?"Web request timed out. Press R to retry.":"No lab response. Use the isolated QEMU launcher."):0;
    }
    if(phase==ARP && now>=retry){if(arp_request())retry=now+HZ/2;}
    if(phase==SYN && now>=retry){if(wire(2,mine,0,0))retry=now+HZ/2;}
    if(phase==RESPONSE && now>=retry && last_ack!=request_seq+request_size){
        if(wire(ACK|8,request_seq,http_request,request_size)){
            mine=request_seq+request_size;retry=now+HZ;ack_pending=0;
        }
    }
    if(phase==DRAIN){
        if(wire(ACK|FIN,mine,0,0))phase=0;
        return 0;
    }
    if(ack_pending && (phase==RESPONSE) && wire(ACK,mine,0,0))ack_pending=0;
    for(int i=0;i<4;i++){
        int got=os(SYS_LAB_NET,LAB_LINK_RECEIVE,&in);
        if(got!=1)break;
        int repaint=on_packet();
        if(repaint)return repaint;
    }
    return 0;
}
static void remember(void){
    if(mode!=LOCAL)return;
    if(history_count==8){
        memmove(previous,previous+1,sizeof(previous)-sizeof(previous[0]));
        history_count--;
    }
    copy(previous[history_count++],active_name,MAX_NAME);
}
static int show_document(const char *name,int push){
    unsigned n=strlen(name);
    if(n && !web_local_name(name,n)){
        copy(local_status,"Choose a Home filename ending in .html.",sizeof local_status);
        return 0;
    }
    const char *data=demo;
    if(n){
        int got=readfile(name,local_source);
        if(got<0){
            copy(local_status,"That HTML file was not found in Home.",sizeof local_status);
            return 0;
        }
        data=local_source;
    }
    if(!web_document(data,strlen(data),&pending_web)){
        copy(local_status,"Empty page or over the 8 KiB document limit.",sizeof local_status);
        return 0;
    }
    if(push && strcmp(name,active_name))remember();
    /* name can point into web.links. Copy before replacing the current page. */
    if(name!=active_name)copy(active_name,name,MAX_NAME);
    web=pending_web;
    phase=0;mode=LOCAL;scroll_row=0;show_links=0;local_status[0]=0;
    return 1;
}
static void pick_local(void){
    if(mode==PICK)return;
    picker_origin=mode==LOCAL||mode==READ||mode==LAB_DOC||mode==WEB?mode:HOME;
    phase=0;
    mode=PICK;
    local_name[0]=local_status[0]=0;
    picker_count=picker_top=0;
    picker_focus=-1;
    rescan();
    /* Snapshot only valid, flat Home HTML names; never accept a path or URL. */
    for(int i=0;i<files_count;i++){
        const char *name=directory[i].name;
        size_t n=0;
        while(n<MAX_NAME && name[n])n++;
        if(!web_local_name(name,n))continue;
        int pos=picker_count++;
        while(pos && strcmp(picker_names[pos-1],name)>0){
            copy(picker_names[pos],picker_names[pos-1],MAX_NAME);
            pos--;
        }
        copy(picker_names[pos],name,MAX_NAME);
    }
}
static void open_picked(const char *name){
    mode=picker_origin;
    if(!show_document(name,1))mode=PICK;
}
static void open_local(void){
    if(mode!=PICK)return;
    if(picker_focus>=0 && picker_focus<picker_count){
        open_picked(picker_names[picker_focus]);
        return;
    }
    if(!local_name[0]){
        if(picker_count)open_picked(picker_names[0]);
        else copy(local_status,"Enter a Home filename ending in .html.",sizeof local_status);
        return;
    }
    open_picked(local_name);
}
static void go_back(void){
    if(!history_count){
        copy(local_status,"No previous local page in this session.",sizeof local_status);
        return;
    }
    if(show_document(previous[history_count-1],0))history_count--;
}
static void load_route(unsigned route){
    page=last_path=route;
    history_count=show_links=scroll_row=0;
    if(os(SYS_LAB_NET,LAB_LINK_STATE,0)<=0){
        fail(page>=WEB_INDEX?"Offline. Launch with --web-page and an HTTPS URL.":"Offline. No opt-in lab network is attached.");
        return;
    }
    char path[12];
    if(page>WEB_INDEX)fmt(path,sizeof path,"/web/%u",page-WEB_INDEX);
    else copy(path,page==WEB_INDEX?"/web":page==9?"/markup":page==2?"/status":"/",sizeof path);
    fmt(http_request,sizeof http_request,"GET %s HTTP/1.0\r\nHost: 10.0.2.100\r\nConnection: close\r\n\r\n",path);
    request_size=strlen(http_request);
    rsp_len=ack_pending=0;
    port=49152U+(++attempt%12000U);mine=(uint32_t)system_info.ticks*65537U+attempt*17;
    theirs=0;
    limit=system_info.ticks+(page>=WEB_INDEX?16:7)*HZ;
    retry=reconnect_at;mode=MOVING;phase=ARP;
}
static int web_mode(void){
    return mode==WEB || ((mode==BAD || mode==MOVING) && page>=WEB_INDEX);
}
void reader_action(int dest){
    if(!dest){
        phase=0;mode=HOME;scroll_row=0;history_count=show_links=0;local_status[0]=0;
        back_count=address_count=last_path=page=0;
        return;
    }
    if(dest>=LIBRARY_FIRST){if(mode==MEDIA)library_action(dest);return;}
    if(dest==MEDIA_OPEN){phase=0;mode=MEDIA;library_open();return;}
    if(dest==WEB_INDEX){
        if(mode==MOVING)return;
        back_count=address_count=0;
        load_route(WEB_INDEX);
        return;
    }
    if(dest==WEB_BACK){
        if(mode!=MOVING && web_mode() && back_count)load_route(back_stack[--back_count]);
        return;
    }
    if(dest>=WEB_OPEN && dest<WEB_OPEN+WEB_MAX){
        unsigned index=(unsigned)(dest-WEB_OPEN);
        if(!web_mode() || mode==MOVING || index>=address_count)return;
        unsigned route=WEB_INDEX+1+index;
        if(route!=page){
            if(back_count==WEB_MAX){
                memmove(back_stack,back_stack+1,sizeof back_stack-sizeof back_stack[0]);
                back_count--;
            }
            back_stack[back_count++]=page;
        }
        load_route(route);
        return;
    }
    if(dest==4){pick_local();return;}
    if(dest==5){show_document("",1);return;}
    if(dest==6){open_local();return;}
    if(dest==7){if(mode==LOCAL){show_links=!show_links;local_status[0]=0;}return;}
    if(dest==8){if(mode==LOCAL)go_back();return;}
    if(dest>=PICK_FIRST){
        int index=dest-PICK_FIRST;
        if(mode==PICK && index<picker_count)open_picked(picker_names[index]);
        return;
    }
    if(dest>=16){
        unsigned index=(unsigned)(dest-16);
        if(mode==LOCAL && show_links && index<web.link_count)show_document(web.links[index],1);
        return;
    }
    if(mode==MOVING)return;
    if(dest==3)load_route(last_path?last_path:1);
    else if(dest==1 || dest==2 || dest==9)load_route(dest);
}
void reader_key(int key){
    if(mode==PICK){
        int n=strlen(local_name);
        if(key==27){mode=picker_origin;local_status[0]=0;return;}
        if(key==13 || key=='\n'){open_local();return;}
        if(key==K_UP || key==K_DOWN || key==K_PGUP || key==K_PGDN || key==K_HOME || key==K_END){
            if(!picker_count)return;
            if(key==K_HOME)picker_focus=0;
            else if(key==K_END)picker_focus=picker_count-1;
            else if(picker_focus<0)picker_focus=key==K_UP||key==K_PGUP?picker_count-1:0;
            else picker_focus=clamp(picker_focus+(key==K_UP?-1:key==K_DOWN?1:key==K_PGUP?-6:6),0,picker_count-1);
            local_status[0]=0;
            return;
        }
        if(key==8){picker_focus=-1;if(n)local_name[n-1]=0;}
        if(n<MAX_NAME-1 && ((key>='a' && key<='z') || (key>='A' && key<='Z') ||
           (key>='0' && key<='9') || key=='_' || key=='-' || key=='.')){
            picker_focus=-1;local_name[n++]=key;local_name[n]=0;
        }
        local_status[0]=0;
        return;
    }
    if(key=='h'){reader_action(0);return;}
    if(key=='w'){reader_action(WEB_INDEX);return;}
    if(key=='m'){reader_action(MEDIA_OPEN);return;}
    if(mode==MEDIA){library_key(key);return;}
    if(web_mode()){
        if(key>='1' && key<='8'){reader_action(WEB_OPEN+key-'1');return;}
        if(key=='b'){reader_action(WEB_BACK);return;}
    }
    if(mode==LOCAL){
        if(key==27 && show_links){reader_action(7);return;}
        if(key=='b'){reader_action(8);return;}
        if(key=='l'){reader_action(7);return;}
        if(key=='r'){show_document(active_name,0);return;}
        if(key>='1' && key<='8'){
            show_links=1;
            reader_action(16+key-'1');
            return;
        }
    }
    if(key==27)reader_action(0);
    else if(key=='o')reader_action(4);
    else if(key=='d')reader_action(5);
    else if(key=='1')reader_action(1);
    else if(key=='2')reader_action(2);
    else if(key=='3')reader_action(9);
    else if(key=='r')reader_action(3);
    else if(key==K_UP || key==K_PGUP)scroll_row=max(0,scroll_row-(key==K_UP?1:8));
    else if(key==K_DOWN || key==K_PGDN)scroll_row=min(scroll_limit,scroll_row+(key==K_DOWN?1:8));
    else if(key==K_HOME)scroll_row=0;
    else if(key==K_END)scroll_row=scroll_limit;
}
/* Word-wrap once for measurement, then draw the visible rows. This also
 * clamps End and page-down after a resize or a change in document length. */
static int rows(Rect canvas,const char *p,int paint){
    int styled=mode==LOCAL||mode==LAB_DOC;
    int padding=styled?(int)web.padding:18;
    int y=canvas.y+padding,x=canvas.x+padding,maxw=max(12,canvas.w-padding*2),index=0;
    int destination=-1, last=0, total=0;
    /* A screen fits fewer than 40 rows. Keep only the visible tail. */
    unsigned char heights[40];
    while(*p && (!paint || y+18<canvas.y+canvas.h)){
        char row[148];int n=0,w=0,style=BODY,space=-1;
        if(p[0]=='#' && p[1]==' '){p+=2;style=HEADING;}
        if(mode==WEB && page==WEB_INDEX && *p>='1' && *p<='8' && starts(p+1,". https://"))
            destination=*p-'1';
        while(p[n] && p[n]!='\n' && n<146){
            int d=advance(style,p[n]);
            if(w+d>maxw && n)break;
            if(p[n]==' ')space=n;
            w+=d;n++;
        }
        if(p[n] && p[n]!='\n' && space>0 && p[n]!=' ')n=space;
        memcpy(row,p,n);row[n]=0;p+=n;
        while(*p==' ')p++;
        int end=*p=='\n';
        if(end)p++;
        if(!paint){
            heights[index%40]=style==HEADING?32:23;
            total+=heights[index%40];
            while(total>canvas.h-padding && last<index)total-=heights[last++%40];
        }
        if(index++>=scroll_row && paint){
            Color ink=styled?(style==HEADING?web.heading:web.ink):ui.ink;
            if(destination>=0){
                Rect link_row=box(x-6,y-3,maxw+12,22);
                if(hit(link_row,READER_PAGE,WEB_OPEN+destination))fill(link_row,ui.gentle);
                ink=ui.accent;
            }
            text(x,y,style,ink,row);y+=style==HEADING?32:23;
        }
        if(end)destination=-1;
    }
    return last;
}
static void body_lines(Rect canvas,const char *p){
    scroll_limit=rows(canvas,p,0);
    scroll_row=min(scroll_row,scroll_limit);
    rows(canvas,p,1);
}
static int address_lines(int x,int y,int w,const char *s){
    while(*s){
        char line[URL_MAX+1];
        int length=0,px=0;
        while(s[length] && length<URL_MAX){
            px+=advance(SMALL,s[length]);
            if(length && px>w)break;
            length++;
        }
        memcpy(line,s,length);line[length]=0;s+=length;
        text(x,y,SMALL,ui.muted,line);
        y+=18;
    }
    return y;
}
void reader_view(Rect r){
    int x=r.x+22,y=r.y+16,w=r.w-44;
    int online=os(SYS_LAB_NET,LAB_LINK_STATE,0)>0;
    text(x,y,HEADING,ui.ink,"Aster Reader");
    right(x+w,y+6,SMALL,ui.muted,mode==MEDIA?"LOCAL MEDIA":!online?"OFFLINE":web_mode()?"WEB VIA HOST":"VM LINK");
    button(box(x,y+34,62,30),"Start",READER_PAGE,0,mode==HOME);
    button(box(x+70,y+34,104,30),"Open HTML",READER_PAGE,4,mode==PICK||mode==LOCAL);
    button(box(x+182,y+34,64,30),"Web",READER_PAGE,WEB_INDEX,web_mode());
    if(w>=324)button(box(x+254,y+34,70,30),"Media",READER_PAGE,MEDIA_OPEN,mode==MEDIA);
    if(mode==LOCAL){
        if(w>=406)button(box(x+332,y+34,74,30),"Links",READER_PAGE,7,show_links);
        if(w>=476)button(box(x+414,y+34,62,30),"Back",READER_PAGE,8,0);
    }else if(web_mode()){
        if(w>=406)button(box(x+332,y+34,74,30),"Reload",READER_PAGE,3,0);
        if(w>=476 && back_count)button(box(x+414,y+34,62,30),"Back",READER_PAGE,WEB_BACK,0);
    }else if(w>=418 && mode!=MEDIA)
        button(box(x+332,y+34,86,30),"Example",READER_PAGE,5,0);
    fill(box(x,y+76,w,1),ui.border);
    if(mode==MEDIA){
        library_view(box(x,y+88,w,r.h-112));
        return;
    }
    if(mode==PICK){
        text(x,y+91,BODY,ui.ink,"Open a local Home document");
        roundbox(box(x,y+120,w-79,33),5,ui.card,255);
        text(x+9,y+128,MONO,*local_name?ui.ink:ui.muted,*local_name?local_name:"Type a filename");
        button(box(x+w-71,y+120,71,33),"Open",READER_PAGE,6,1);
        if(local_status[0])text(x,y+167,SMALL,ui.muted,local_status);
        int top=y+214, size=max(0,(r.y+r.h-31-top)/PICK_ROW_HEIGHT);
        if(r.y+r.h-31>top){
            char count[36];fmt(count,sizeof count,"%d Home HTML files",picker_count);
            text(x,top-20,SMALL,ui.muted,count);
        }
        if(!picker_count && size)text(x,top+5,BODY,ui.muted,"No local HTML files in Home.");
        if(size){
            picker_top=clamp(picker_top,0,max(0,picker_count-size));
            if(picker_focus>=0){
                if(picker_focus<picker_top)picker_top=picker_focus;
                if(picker_focus>=picker_top+size)picker_top=picker_focus-size+1;
            }
            for(int i=0;i<size && picker_top+i<picker_count;i++){
                int index=picker_top+i;
                Rect row=box(x,top+PICK_ROW_HEIGHT*i,w,PICK_ROW_HEIGHT-2);
                int hot=hit(row,READER_PAGE,PICK_FIRST+index);
                fill(row,index==picker_focus?ui.gentle:hot?ui.hover:ui.card);
                if(index==picker_focus)fill(box(row.x,row.y,3,row.h),ui.accent);
                text(x+10,row.y+5,SMALL,ui.ink,picker_names[index]);
            }
        }
        text(x,r.y+r.h-23,SMALL,ui.muted,"Up / Down Select   Enter Open   Esc Cancel");
        return;
    }
    char location[URL_MAX+1];
    if(mode==LOCAL)fmt(location,sizeof location,"aster://home/%s",active_name[0]?active_name:"field-notes.html");
    else if(web_mode()){
        const char *url=page>WEB_INDEX && page-WEB_INDEX<=address_count?addresses[page-WEB_INDEX-1]:"aster://web";
        copy(location,url,sizeof location);
    }else copy(location,mode==HOME?"aster://start":page==9?"http://10.0.2.100/markup":page==2?"http://10.0.2.100/status":"http://10.0.2.100/",sizeof location);
    int top=address_lines(x,y+85,w,location)+5;
    Rect canvas=box(x,top,w,max(20,r.y+r.h-top-33));
    fill(canvas,(mode==LOCAL&&!show_links)||mode==LAB_DOC?web.background:ui.card);
    if(mode==LOCAL && show_links){
        text(x+14,y+121,BOLD,ui.ink,"Local links");
        if(!web.link_count)text(x+14,y+154,BODY,ui.muted,"No links to other Home HTML files.");
        for(unsigned i=0;i<web.link_count;i++){
            int row=y+147+(int)i*26;
            if(row+24>=r.y+r.h-36)break;
            char label[42];fmt(label,sizeof label,"%u. %s",i+1,web.links[i]);
            button(box(x+14,row,min(w-28,270),24),label,READER_PAGE,16+(int)i,0);
        }
    }else{
        const char *content=mode==HOME?"# Read without distractions\nO   Open a Home HTML file\nD   Read the example page\nW   Browse selected web pages via the host\nM   View pictures and play silent clips":
                    mode==LOCAL||mode==LAB_DOC?web.body:
                    mode==MOVING?(web_mode()?"# Loading web page\nWaiting for the host. Esc cancels.":"# Requesting lab document\nWaiting for the private HTTP service."):
                    mode==READ||mode==WEB?text_body:fault;
        body_lines(canvas,content);
    }
    const char *hint="H Start   /   Arrows and Page Up or Down scroll";
    if(mode==MOVING)hint="Esc cancels the request";
    else if(mode==LOCAL)hint=local_status[0]?local_status:show_links?"1-8 Open link  /  Esc Close links  /  B Back":"L Links  /  B Back  /  R Reload  /  Offline";
    else if(web_mode())hint="1-8 Open page    B Back    W Pages    R Reload    H Start";
    else if(online && (mode==HOME || mode==LAB_DOC || mode==READ || mode==BAD)){
        int row=r.y+r.h-29;
        text(x,row+7,SMALL,ui.muted,"Private lab");
        button(box(x+88,row,76,24),"1 Page",READER_PAGE,1,mode==READ&&page==1);
        button(box(x+172,row,86,24),"2 Status",READER_PAGE,2,mode==READ&&page==2);
        button(box(x+266,row,82,24),"3 HTML",READER_PAGE,9,mode==LAB_DOC);
        return;
    }
    else if(mode==HOME)hint="Local documents and media work offline.";
    text(x,r.y+r.h-23,SMALL,ui.muted,hint);
}
