/* SPDX-License-Identifier: GPL-2.0-only */
#include "project.h"
#include "languages.h"

/* The editor keeps a separate run configuration with each tab. Settings
   remain local to the session. Opening a document never runs code or grants
   access to adjacent files. Only saved snapshots selected here are inputs. */
enum { RESET=-1, ACCEPT=-2, RUN=-3, ARGUMENTS=-4, DESTINATION=-5, PREV=-6, NEXT=-7 };
static RunRequest jobs[CODE_TABS], form;
static int first, focused, page, count, field, select_all;
static FileInfo files[MAX_FILES];

void project_clear(int id){memset(jobs+id,0,sizeof jobs[0]);}
static int checked(const RunRequest *r,const char *name){
    for(unsigned i=0;i<r->count;i++)if(!strcmp(r->files[i],name))return i;
    return -1;
}
static void remove_item(RunRequest *r,int i){
    if(i<0 || (unsigned)i>=r->count)return;
    r->count--;
    memmove(r->files[i],r->files+i+1,(r->count-i)*MAX_NAME);
    memset(r->files[r->count],0,MAX_NAME);
}
void project_rename(const char *before,const char *after){
    for(int id=0;id<CODE_TABS;id++){
        RunRequest *r=jobs+id;
        int i=checked(r,before);
        if(i<0)continue;
        if(!*after || checked(r,after)>=0)remove_item(r,i);
        else copy(r->files[i],after,MAX_NAME);
    }
}
RunRequest *project_current(int mode){
    RunRequest *r=jobs+tab_index;
    r->kind=mode;
    int native=language(filename);
    int match=native==mode || (native==APP_CC && mode==APP_GCC);
    copy(r->name,match?filename:"",MAX_NAME);
    remove_item(r,checked(r,filename));
    return r;
}
void project_open(void){
    rescan();
    first=focused=count=field=select_all=0;
    form=jobs[tab_index];
    for(int i=0;i<files_count;i++)
        if(strcmp(directory[i].name,filename))files[count++]=directory[i];
    /* A missing input remains a launch error unless the user removes it.
       Show its name in the panel so this can be done explicitly. */
    for(unsigned i=0;i<form.count && count<MAX_FILES;i++){
        int j=0;
        while(j<count && strcmp(files[j].name,form.files[i]))j++;
        if(j==count && strcmp(filename,form.files[i])){
            copy(files[count].name,form.files[i],MAX_NAME);
            files[count++].length=UINT32_MAX;
        }
    }
    remove_item(&form,checked(&form,filename));
    if(!count){field=1;select_all=1;}
}
static void toggle(int i){
    if(i<0 || i>=count)return;
    field=0;focused=i;
    int n=checked(&form,files[i].name);
    if(n>=0){remove_item(&form,n);return;}
    if(files[i].length==UINT32_MAX){notify("File no longer available");return;}
    if(form.count>=PROJECT_INPUTS){notify("Select up to 16 inputs");return;}
    copy(form.files[form.count++],files[i].name,MAX_NAME);
}
void project_click(int action){
    switch(action){
    case RESET:
        memset(&form,0,sizeof form);
        field=0;break;
    case ACCEPT:case RUN:
        for(int i=0;i<files_count;i++)if(!strcmp(directory[i].name,form.output)){
            notify("Choose a new output name");
            return;
        }
        jobs[tab_index]=form;
        edit_action(CLOSE_PANEL,0);
        if(action==RUN)request(RUN_CODE,0);
        break;
    case ARGUMENTS:case DESTINATION:
        field=action==ARGUMENTS?1:2;select_all=1;break;
    case PREV:case NEXT:
        focused=clamp(focused+(action==PREV?-page:page),0,max(0,count-1));
        field=0;break;
    default:toggle(action);
    }
}
void project_key(int key,int mods,const char *clipboard){
    if(key==27){edit_action(CLOSE_PANEL,0);return;}
    if(key==10){project_click(mods&CONTROL?RUN:ACCEPT);return;}
    if(key==9){
        field=(field+(mods&SHIFT?2:1))%3;
        select_all=1;return;
    }
    if(key==K_UP || key==K_DOWN || key==K_PGUP || key==K_PGDN){
        int delta=key==K_UP?-1:key==K_DOWN?1:key==K_PGUP?-page:page;
        focused=clamp(focused+delta,0,max(0,count-1));field=0;return;
    }
    if(!field){
        if(key==' ')toggle(focused);
        if(key==K_HOME)focused=0;
        if(key==K_END)focused=max(0,count-1);
        return;
    }
    char *s=field==1?form.args:form.output;
    int n=strlen(s),cap=field==1?LINE_LEN:MAX_NAME;
    if(key==8 || key==K_DEL){
        if(select_all)s[0]=0;
        else if(n)s[n-1]=0;
        select_all=0;
    }else if(mods&CONTROL){
        if((key|32)=='a')select_all=1;
        if((key|32)=='v'){
            if(strlen(clipboard)>=(unsigned)cap){notify("Value is too long");return;}
            for(const char *p=clipboard;*p;p++)if(*p=='\n'){notify("Paste one line here");return;}
            copy(s,clipboard,cap);select_all=0;
        }
    }else if(key>=32 && key<=126){
        if(field==2 && !((key>='A' && key<='Z') || (key>='a' && key<='z') ||
                (key>='0' && key<='9') || key=='_' || key=='-' || key=='.'))return;
        if(select_all)n=0;
        if(field==2 && key=='.' && !n)return;
        if(n<cap-1){s[n++]=key;s[n]=0;select_all=0;}
    }
}
static void entry(Rect r,const char *s,const char *hint,int which){
    int active=field==which;
    hit(r,PROJECT_ACTION,which==1?ARGUMENTS:DESTINATION);
    roundbox(r,7,active?ui.accent:ui.border,255);
    roundbox(box(r.x+1,r.y+1,r.w-2,r.h-2),6,ui.card,255);
    int cw=advance(CODE,'A');
    const char *part=s+max(0,(int)strlen(s)-(r.w-20)/cw);
    if(*part && select_all && active)
        fill(box(r.x+9,r.y+5,width(CODE,part)+1,r.h-10),ui.gentle);
    text(r.x+9,r.y+10,*part?CODE:SMALL,*part?ui.ink:ui.muted,*part?part:hint);
    if(active)fill(box(r.x+9+width(CODE,part),r.y+6,2,r.h-12),ui.accent);
}
void project_label(char *s,int cap){
    RunRequest *r=jobs+tab_index;
    if(r->count)fmt(s,cap,"Project  +%u",r->count);
    else copy(s,(r->args[0] || r->output[0])?"Project  *":"Project",cap);
}
void project_draw(Rect area){
    int w=min(554,area.w-20),h=min(390,area.h-14);
    int x=area.x+(area.w-w)/2,y=area.y+(area.h-h)/2;
    Rect r=box(x,y,w,h);
    shadow(r,13,23);
    roundbox(r,13,ui.border,255);
    roundbox(box(x+1,y+1,w-2,h-2),12,ui.bg,255);
    hit(r,IGNORE,0);
    text(x+16,y+15,LABEL,ui.ink,"Project inputs");
    char label[72];
    fmt(label,sizeof label,"%u / %u selected",form.count,PROJECT_INPUTS);
    right(x+w-16,y+16,SMALL,ui.muted,label);
    text(x+16,y+40,SMALL,ui.muted,"Only checked files are copied from Home for this run.");
    page=clamp((h-166)/27,2,8);
    first=clamp(first,max(0,focused-page+1),min(focused,max(0,count-page)));
    int row_y=y+60;
    roundbox(box(x+14,row_y-2,w-28,page*27+4),7,ui.card,255);
    if(!count)text(x+23,row_y+11,SMALL,ui.muted,"No other saved files");
    for(int i=0;i<page && first+i<count;i++){
        int j=first+i,yy=row_y+i*27;
        FileInfo *f=files+j;
        int active=j==focused && field==0;
        int yes=checked(&form,f->name)>=0;
        Rect item=box(x+16,yy,w-(count>page?68:32),26);
        int hot=hit(item,PROJECT_ACTION,j);
        if(active||hot)roundbox(item,6,active?ui.gentle:ui.hover,255);
        roundbox(box(x+23,yy+5,16,16),4,yes?ui.accent:ui.border,255);
        if(yes){
            line(x+26,yy+13,x+30,yy+17,2,0xffffff);
            line(x+30,yy+17,x+36,yy+9,2,0xffffff);
        }else roundbox(box(x+24,yy+6,14,14),3,ui.card,255);
        text(x+49,yy+7,CODE,ui.ink,f->name);
        if(f->length==UINT32_MAX)copy(label,"Missing",sizeof label);
        else fmt(label,sizeof label,"%u B",f->length);
        right(item.x+item.w-10,yy+8,SMALL,ui.muted,label);
    }
    if(count>page){
        button(box(x+w-46,row_y,29,26),"<",PROJECT_ACTION,PREV,0);
        button(box(x+w-46,row_y+page*27-26,29,26),">",PROJECT_ACTION,NEXT,0);
    }
    int base=y+h-96,mid=x+w-209;
    text(x+16,base,SMALL,ui.muted,"Arguments");
    text(mid,base,SMALL,ui.muted,"New output file");
    entry(box(x+14,base+17,mid-x-24,30),form.args,"Optional",1);
    entry(box(mid,base+17,195,30),form.output,"Optional",2);
    button(box(x+14,base+56,65,30),"Clear",PROJECT_ACTION,RESET,0);
    button(box(x+w-247,base+56,76,30),"Cancel",CLOSE_PANEL,0,0);
    button(box(x+w-165,base+56,73,30),"Apply",PROJECT_ACTION,ACCEPT,0);
    button(box(x+w-86,base+56,72,30),"Run",PROJECT_ACTION,RUN,1);
}
