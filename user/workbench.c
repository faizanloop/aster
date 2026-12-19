/* SPDX-License-Identifier: GPL-2.0-only */
#include "apps.h"
#include "syntax.h"
#include "project.h"

/* Code owns its tabs and acknowledges every edit before changing the last
   recoverable view. The edit service has no access to file names, parked
   drafts, the clipboard, or the program runner. */
enum { TABS=CODE_TABS, INPUT=80, SUGGESTIONS=96, VISIBLE=6 };
enum Panel { NO_PANEL, LANGUAGES, QUICK_OPEN, COMMANDS, COMPLETION, FIND, REPLACE, JUMP, PROJECT };
enum { ACTION_VIEW=-1, ACTION_DEBUG=-2, ACTION_STEP=-3, ACTION_NEXT=-4, ACTION_GO=-5, ACTION_QUIT=-6 };
enum Commands { PICK_LANGUAGE, PICK_FILE, FIND_TEXT, CHANGE_TEXT, GO_TO, TOGGLE_INDENT,
                DUPLICATE, COMMENT_LINES, INSERT_BOILERPLATE, SEE_ERROR, NEW_TAB,
                SAVE_AS, SHOW_KEYS, RUN_CURRENT, RUN_MARKED, EDIT_PROJECT, BUILD_LOCAL, PREVIEW_CURRENT, DEBUG_CURRENT, BREAK_HERE, COMMAND_COUNT };
static const char *const commands[COMMAND_COUNT]={
    "Choose language","Open a file","Find","Find and replace","Go to line",
    "Toggle auto indent","Duplicate line","Toggle line comments","Insert starter code",
    "Go to last error","Open a new tab","Save a copy","Keyboard shortcuts","Run file",
    "Run selection","Project inputs and arguments","Build local application","Preview in a window",
    "Debug Python","Toggle breakpoint"
};
static const char *const shortcuts[COMMAND_COUNT]={
    "Ctrl+L","Ctrl+P","Ctrl+F","Ctrl+H","Ctrl+G","Ctrl+I","Ctrl+D","Ctrl+/",
    "Ctrl+B","Ctrl+.","Ctrl+T","Ctrl+Shift+S","Ctrl+Shift+P","Ctrl+Enter","Ctrl+Shift+Enter","Ctrl+Shift+O","Ctrl+Shift+B","Ctrl+Shift+R",
    "Ctrl+Shift+D","Ctrl+;"
};
static const int modes[]={TEXT_MODE,APP_CPYTHON,APP_PY,APP_CC,APP_GCC,APP_CXX,APP_RS,APP_JS,APP_JSX,APP_JAVA,APP_TS,APP_TSX};
#define MODE_COUNT ((int)(sizeof modes/sizeof modes[0]))
typedef struct {
    char body[FILE_LEN],saved[FILE_LEN],name[MAX_NAME];
    int position,scroll,mode,changed,mark;
    unsigned version;
} Parked;
static Parked tabs[TABS];
static int tab_count=2,example[CODE_TABS];
int tab_index,other_dirty,modified,select_name;
char filename[MAX_NAME],draft_name[MAX_NAME],pending_name[MAX_NAME];
static char content[FILE_LEN],baseline[FILE_LEN],clipboard[FILE_LEN],scratch[FILE_LEN];
static NoteView view;
static SaveRequest save;
static uint64_t session;
static unsigned version,serial;
static int pos,length,mark=-1,mode=TEXT_MODE,auto_indent=1;
static uint8_t tokens[FILE_LEN];
static int wrap[FILE_LEN+2],logical[FILE_LEN+2],nlines,caret,first_line,cols=60,rows=12,preferred=-1;
static Rect paper;
static int gutter,drag_text,drag_scroll,stale=1,previous_cols;
static int panel,option,option_count,field,typed,completion_start,option_first;
static char filter[INPUT],query[INPUT],substitute[INPUT],suggestions[SUGGESTIONS][48];
static int options[SUGGESTIONS];
static unsigned running_version;
static int running_tab,diagnostic,diagnostic_tab,run_base;
static unsigned diagnostic_version;
static char diagnostic_message[128];
static char build_name[MAX_NAME];
static char debugging_file[MAX_NAME];
static int paused_line,postmortem;
static unsigned points[TABS][PROJECT_BREAKS];

static void open_panel(int);
static void choose(int);
static void perform(int);
static void find_match(int);
static void replace_match(int);
static void goto_line(int);
static void schedule_copy(int);
static void changed(void){
    schedule_copy(tab_index);
    version=++serial;
    stale=1;
    mark=preferred=-1;
}
static int selected(void){return mark>=0 && mark!=pos;}
static int left(void){return selected()?min(mark,pos):pos;}
static int end_selection(void){return selected()?max(mark,pos):pos;}
static int line_start(int p){while(p>0 && content[p-1]!='\n')p--;return p;}
static int line_stop(int p){while(p<length && content[p]!='\n')p++;return p;}
static int number_at(int p){
    int n=1;
    for(int i=0;i<p;i++)if(content[i]=='\n')n++;
    return n;
}
static void toggle_point(int line){
    if(mode!=APP_CPYTHON){notify("Breakpoints are available in Python");return;}
    int free=PROJECT_BREAKS;
    unsigned *saved=points[tab_index];
    for(int i=0;i<PROJECT_BREAKS;i++){
        if(saved[i]==(unsigned)line){saved[i]=0;return;}
        if(!saved[i] && free==PROJECT_BREAKS)free=i;
    }
    if(free==PROJECT_BREAKS)notify("Up to eight breakpoints per file");
    else saved[free]=line;
}
static int breakpoint(int line){
    if(mode!=APP_CPYTHON)return 0;
    for(int i=0;i<PROJECT_BREAKS;i++)if(points[tab_index][i]==(unsigned)line)return 1;
    return 0;
}
/* The edit worker can produce a new view from a paste, undo or redo.
   Anchor a break to the nearest surviving logical line of that view. */
static void move_points(const char *old,const char *next){
    unsigned *saved=points[tab_index];
    int i=0;
    while(i<PROJECT_BREAKS && !saved[i])i++;
    if(i==PROJECT_BREAKS)return;
    int a=0,b=strlen(old),c=strlen(next);
    unsigned start=1;
    while(a<b && a<c && old[a]==next[a]){
        if(old[a]=='\n')start++;
        a++;
    }
    while(b>a && c>a && old[b-1]==next[c-1]){b--;c--;}
    unsigned removed=0,added=0;
    for(int j=a;j<b;j++)removed+=old[j]=='\n';
    for(int j=a;j<c;j++)added+=next[j]=='\n';
    if(!removed && !added)return;
    for(int j=0;j<PROJECT_BREAKS;j++){
        unsigned line=saved[j];
        if(line<start)continue;
        if(line>start+removed || (line==start+removed && (!a || old[a-1]=='\n')))
            saved[j]=line-removed+added;
        else if(line>start+added || (line==start && removed && !added && (!a || old[a-1]=='\n')))
            saved[j]=0;
    }
}
static void layout(void){
    if(stale || previous_cols!=cols){
        if(stale)tokenize(content,mode,tokens);
        int ln=1;
        nlines=1;wrap[0]=0;logical[0]=1;
        for(int i=0;i<length;i++){
            if(content[i]=='\n')ln++;
            else if(i+1-wrap[nlines-1]<cols || content[i+1]=='\n' || i+1==length)continue;
            logical[nlines]=ln;
            wrap[nlines++]=i+1;
        }
        wrap[nlines]=length;
        previous_cols=cols;stale=0;
    }
    int lo=0,hi=nlines;
    while(lo+1<hi){
        int mid=(lo+hi)/2;
        if(wrap[mid]<=pos)lo=mid;else hi=mid;
    }
    caret=lo;
}
static int line_end(int row){
    int end=wrap[row+1];
    return end>wrap[row] && content[end-1]=='\n'?end-1:end;
}
static void into_view(void){
    layout();
    first_line=clamp(first_line,max(0,caret-rows+1),min(caret,max(0,nlines-rows)));
}
static void reset_tools(void){
    panel=NO_PANEL;drag_text=drag_scroll=0;mark=preferred=-1;
}
static int collect_view(void){
    for(int i=0;i<50;i++){
        int rc=os(SYS_NOTE_POP,&view,session);
        if(rc==1){
            length=view.length;pos=view.pos;
            if(strcmp(content,view.text)){
                move_points(content,view.text);
                memcpy(content,view.text,length+1);
                modified=strcmp(content,baseline)!=0;
                changed();
            }
            return 1;
        }
        if(rc<0)break;
        wait_ticks(1);
    }
    return 0;
}
static int start_editor(void){
    view.length=length;view.pos=pos;
    memcpy(view.text,content,length+1);
    uint64_t previous=session;
    long generation=os(SYS_NOTE_START,&view,tab_index);
    if(previous && os(SYS_NOTE_POP,&view,previous)!=ERR_CLOSED)generation=0;
    session=generation>0?generation:0;
    if(!session || !collect_view()){
        os(SYS_NOTE_END,0,0);session=0;
        notify("Edit service unavailable. Your draft is still here.");
        return 0;
    }
    return 1;
}
static int send_edit(NoteCommand c,const char *s){
    if(!session && !start_editor())return 0;
    c.session=session;
    if(os(SYS_NOTE_SEND,&c,s)<0 || !collect_view()){
        if(start_editor())notify("Editor restarted. Draft recovered in memory.");
        return 0;
    }
    mark=preferred=-1;
    into_view();
    return 1;
}
static int replace_at(int a,int b,const char *s,int n,int after){
    if(a<0 || a>b || b>length || n<0 || n>=FILE_LEN || length-(b-a)+n>=FILE_LEN){
        notify("Document limit reached. Edit cancelled.");
        return 0;
    }
    return send_edit((NoteCommand){.op=NOTE_REPLACE,.pos=a,.end=b,.size=n,.after=after,.before=pos},s);
}
static void insert(const char *s,int n){replace_at(left(),end_selection(),s,n,left()+n);}
static void update_dirty(void){
    other_dirty=0;
    for(int i=0;i<tab_count;i++)if(i!=tab_index && tabs[i].changed)other_dirty=1;
}
static void switch_tab(int id){
    if(id<0 || id>=tab_count || id==tab_index)return;
    Parked *old=tabs+tab_index,*next=tabs+id;
    memcpy(old->body,content,length+1);copy(old->saved,baseline,FILE_LEN);
    copy(old->name,filename,MAX_NAME);
    old->position=pos;old->scroll=first_line;old->mode=mode;
    old->changed=modified;old->mark=mark;old->version=version;
    tab_index=id;
    reset_tools();
    copy(content,next->body,FILE_LEN);copy(baseline,next->saved,FILE_LEN);
    copy(filename,next->name,MAX_NAME);
    length=strlen(content);pos=next->position;first_line=next->scroll;
    mode=next->version?next->mode:TEXT_MODE;modified=next->changed;
    mark=next->version?next->mark:-1;
    version=next->version?next->version:++serial;
    stale=1;
    update_dirty();
    start_editor();into_view();launch(NOTES);
}
/* A quiet period batches edits. A second deadline still captures progress
   while the user types continuously. A saved or discarded draft is erased. */
static uint64_t quiet[TABS],deadline[TABS];
static Draft recovery;
static char recovered_name[TABS][MAX_NAME];
static int paused;

static void schedule_copy(int id){
    if(!system_info.journal_enabled || paused)return;
    quiet[id]=system_info.ticks+2*HZ;
    if(!deadline[id])deadline[id]=system_info.ticks+15*HZ;
}
static void forgotten(int id){
    deadline[id]=quiet[id]=0;
    recovered_name[id][0]=0;
    if(system_info.journal_enabled && (system_info.draft_mask&(1U<<id))){
        if(os(SYS_JOURNAL,DRAFT_ERASE|(id<<8),0)<0){
            paused=1;notify("Could not clear a recovery copy. Check Home.");
        }else system_info.draft_mask&=~(1U<<id);
    }
}
void erase_drafts(void){
    for(int i=0;i<TABS;i++)forgotten(i);
}
void recovery_toggle(int enable){
    int rc=os(SYS_JOURNAL,enable?DRAFT_ON:DRAFT_OFF,0);
    info(&system_info);
    if(rc<0){paused=1;notify("Could not change draft recovery. Check Home.");return;}
    paused=0;
    for(int i=0;i<tab_count;i++){
        deadline[i]=quiet[i]=0;
        if(enable && (i==tab_index?modified:tabs[i].changed))schedule_copy(i);
    }
    notify(enable?"Draft recovery on. Copies are unencrypted.":"Draft recovery off. Recovery slots cleared.");
}
int recovery_tick(void){
    if(paused || !system_info.journal_enabled || modal==RECOVERY || modal==ERASE_DRAFTS)return 0;
    for(int i=0;i<tab_count;i++){
        if(!quiet[i] || (system_info.ticks<quiet[i] && system_info.ticks<deadline[i]))continue;
        int active=i==tab_index;
        quiet[i]=deadline[i]=0;
        if(!(active?modified:tabs[i].changed)){
            forgotten(i);
            return 1;
        }
        const char *file=active?filename:tabs[i].name;
        const char *body=active?content:tabs[i].body;
        recovery.length=active?(unsigned)length:strlen(body);
        recovery.pos=active?pos:tabs[i].position;
        recovery.mode=active?mode:tabs[i].mode;
        copy(recovery.name,*file?file:recovered_name[i],MAX_NAME);
        memcpy(recovery.text,body,recovery.length+1);
        int rc=os(SYS_JOURNAL,DRAFT_PUT|(i<<8),&recovery);
        memset(&recovery,0,sizeof recovery);
        if(rc<0){
            paused=1;
            notify("Draft recovery paused after a disk error. Save manually.");
        }else system_info.draft_mask|=1U<<i;
        return 1;
    }
    return 0;
}
/* Called only at the initial recovery prompt. Restored buffers are new
   unsaved copies. They have no authority to overwrite their original. */
void recover_drafts(int show){
    int chosen=-1,unavailable=0;
    for(int i=0;i<TABS;i++){
        if(!(system_info.draft_mask&(1U<<i)))continue;
        if(os(SYS_JOURNAL,DRAFT_GET|(i<<8),&recovery)<0){unavailable++;continue;}
        if(chosen<0)chosen=i;
        tab_count=max(tab_count,i+1);
        copy(recovered_name[i],recovery.name[0]?recovery.name:"Untitled",MAX_NAME);
        if(i==tab_index){
            memcpy(content,recovery.text,recovery.length+1);
            length=recovery.length;pos=recovery.pos;
            mode=recovery.mode;modified=1;
            version=++serial;stale=1;
        }else{
            Parked *p=tabs+i;
            memcpy(p->body,recovery.text,recovery.length+1);
            p->position=recovery.pos;p->mode=recovery.mode;
            p->mark=-1;p->changed=1;p->version=++serial;
        }
    }
    memset(&recovery,0,sizeof recovery);
    if(chosen>=0){
        if(chosen!=tab_index)switch_tab(chosen);
        else {start_editor();into_view();launch(NOTES);}
        update_dirty();
        if(!show)launch(WELCOME);
    }
    if(unavailable){paused=1;notify("Some recovery files could not be opened. Check Home.");}
    else notify(show?"Recovered as new drafts. Save a copy with Ctrl+S.":"Recovery copies are in Code. Press F3 to view.");
}

static void new_tab(void){
    for(int i=1;i<tab_count;i++){
        int j=(tab_index+i)%tab_count;
        if(!tabs[j].body[0] && !tabs[j].name[0] && !tabs[j].changed){switch_tab(j);return;}
    }
    if(tab_count>=TABS){notify("Four tabs in use. Save a file before replacing it.");return;}
    int id=tab_count++;
    switch_tab(id);
}
void close_editor(void){
    forgotten(tab_index);
    memset(points[tab_index],0,sizeof points[tab_index]);
    project_clear(tab_index);example[tab_index]=0;
    os(SYS_NOTE_END,0,0);session=0;
    filename[0]=0;first_line=pos=length=modified=0;mode=TEXT_MODE;
    memset(content,0,sizeof content);memset(baseline,0,sizeof baseline);
    memset(&view,0,sizeof view);
    reset_tools();changed();update_dirty();
}
static int safe_write(const char *name,const char *body,int create){
    save.create=create;
    copy(save.after,body,FILE_LEN);
    if(!create)copy(save.before,baseline,FILE_LEN);
    return os(SYS_SAFE_SAVE,name,&save);
}
static void save_as(const char *name){
    if((unsigned)length>=system_info.text_limit){
        notify("This Home disk holds 4095 characters per file. Use a v2 disk.");
        return;
    }
    int rc=safe_write(name,content,name!=filename);
    if(rc<0){notify(describe(rc));return;}
    forgotten(tab_index);
    example[tab_index]=0;
    if(name!=filename)copy(filename,name,MAX_NAME);
    int next=language(filename);
    if(next!=APP_CC || mode!=APP_GCC)mode=next;
    stale=1;
    copy(baseline,content,sizeof baseline);modified=0;
    hide_dialog();rescan();
    notify(system_info.store==STORED?"Saved to Home disk":"Saved in memory until restart");
}
static void new_document(int code){
    if(code==LOAD_DOC){
        int rc=readfile(pending_name,content);
        if(rc<0){notify(describe(rc));return;}
        length=rc;
        copy(filename,pending_name,MAX_NAME);
    }else{
        length=0;content[0]=filename[0]=0;
    }
    reset_tools();
    forgotten(tab_index);
    memset(points[tab_index],0,sizeof points[tab_index]);
    project_clear(tab_index);example[tab_index]=code==PY_EXAMPLE;
    mode=language(filename);
    copy(baseline,content,sizeof baseline);
    modified=pos=first_line=0;
    if(code==PY_EXAMPLE){
        mode=(system_info.tool_mask&(1U<<APP_CPYTHON))?APP_CPYTHON:APP_PY;
        const char *example_name=mode==APP_CPYTHON?"CPython":"MicroPython";
        fmt(content,FILE_LEN,"# %s example. Run with Ctrl + Enter.\n\ndef square(n):\n"
            "    return n * n\n\nfor i in range(1, 6):\n    print(i, 'squared =', square(i))\n",
            example_name);
        length=pos=strlen(content);modified=1;
    }
    changed();if(!modified)quiet[tab_index]=deadline[tab_index]=0;
    start_editor();into_view();launch(NOTES);
}
static void rename_references(const char *old,const char *name){
    project_rename(old,name);
    if(!strcmp(old,filename)){
        copy(filename,name,MAX_NAME);
        if(!*name){baseline[0]=0;modified=!!length;}
        else mode=language(name);
        stale=1;
    }
    for(int i=0;i<tab_count;i++){
        if(i==tab_index || strcmp(tabs[i].name,old))continue;
        copy(tabs[i].name,name,MAX_NAME);
        if(!*name){tabs[i].saved[0]=0;tabs[i].changed=!!tabs[i].body[0];}
        else tabs[i].mode=language(name);
    }
    update_dirty();
}
/* Newest deletion is restored first. Keep the entry if the save fails. */
enum { UNDO_LIMIT = 8 };
static struct { char name[MAX_NAME], body[FILE_LEN]; } deleted[UNDO_LIMIT];
static int undo_next;

static void duplicate_saved_file(void) {
    int rc = readfile(pending_name, scratch);
    if (rc < 0) { notify(describe(rc)); return; }
    int len = strlen(pending_name), dot = len;
    for (int i = 1; i < len; ++i)
        if (pending_name[i] == '.') dot = i;
    /* Preserve a normal extension. Long extensions count as part of the base. */
    if (len - dot > MAX_NAME - 6) dot = len;
    for (int i = 1; i <= MAX_FILES + 1; ++i) {
        char name[MAX_NAME] = {0}, suffix[MAX_NAME];
        fmt(suffix, sizeof suffix, "-%d%s", i, pending_name + dot);
        int keep = min(dot, MAX_NAME - 1 - (int)strlen(suffix));
        copy(name, pending_name, keep + 1);
        copy(name + keep, suffix, MAX_NAME - keep);
        rc = safe_write(name, scratch, 1);
        if (rc == ERR_EXISTS) continue;
        if (rc < 0) { notify(describe(rc)); return; }
        rescan();
        char message[64];
        fmt(message, sizeof message, "Saved copy: %s", name);
        notify(message);
        return;
    }
    notify("No unused copy name");
}

static void remove_file(void){
    int rc=readfile(pending_name,scratch);
    if(rc>=0)rc=unlink_file(pending_name);
    if(rc<0)notify(describe(rc));
    else{
        rename_references(pending_name,"");
        memset(&deleted[undo_next], 0, sizeof deleted[0]);
        copy(deleted[undo_next].name, pending_name, MAX_NAME);
        copy(deleted[undo_next].body, scratch, FILE_LEN);
        undo_next = (undo_next + 1) % UNDO_LIMIT;
        if (undo_count < UNDO_LIMIT) ++undo_count;
        notify("Deleted. Ctrl + Z in Files restores it.");
    }
    hide_dialog();rescan();
}
static void set_caret(void){
    int row=clamp((mouse_y-paper.y-10)/22+first_line,0,nlines-1);
    int col=max(0,(mouse_x-paper.x-13-gutter)/advance(MONO,'A'));
    pos=min(wrap[row]+col,line_end(row));
    preferred=-1;into_view();
}
static void scroll_to_mouse(void){
    int to=(mouse_y-paper.y-6)*nlines/max(1,paper.h-12);
    first_line=clamp(to-rows/2,0,max(0,nlines-rows));
}
int workspace_drag(int held){
    if(!held){drag_text=drag_scroll=0;return 0;}
    if(drag_scroll){scroll_to_mouse();return 1;}
    if(!drag_text)return 0;
    if(mouse_y<paper.y+8)first_line=max(0,first_line-1);
    if(mouse_y>paper.y+paper.h-8)first_line=min(max(0,nlines-rows),first_line+1);
    set_caret();
    return 1;
}
void edit_action(int code,int arg){
    switch(code){
    case SWITCH_TAB:switch_tab(arg);break;
    case ADD_TAB:new_tab();break;
    case CODE_OPTIONS:
        if(arg==ACTION_VIEW)perform(PREVIEW_CURRENT);
        else if(arg==ACTION_DEBUG)perform(DEBUG_CURRENT);
        else if(arg==ACTION_STEP)debug_command("step");
        else if(arg==ACTION_NEXT)debug_command("next");
        else if(arg==ACTION_GO)debug_command("continue");
        else if(arg==ACTION_QUIT)debug_command("quit");
        else open_panel(arg);
        break;
    case PROJECT_ACTION:if(panel==PROJECT)project_click(arg);break;
    case SEARCH_FIELD:field=arg;typed=0;break;
    case CHOOSE_OPTION:choose(arg);break;
    case CLOSE_PANEL:panel=NO_PANEL;break;
    case GO_ERROR:workspace_error();break;
    case FIND_NEXT:find_match(1);break;
    case FIND_PREV:find_match(-1);break;
    case REPLACE_ONE:replace_match(0);break;
    case REPLACE_ALL:replace_match(1);break;
    case DUPLICATE_FILE: duplicate_saved_file(); break;
    case RESTORE_FILE:{
        if(!undo_count){notify("No recent deletion");return;}
        int last = (undo_next + UNDO_LIMIT - 1) % UNDO_LIMIT;
        int rc=safe_write(deleted[last].name,deleted[last].body,1);
        if(rc<0){notify(describe(rc));return;}
        memset(&deleted[last],0,sizeof deleted[0]);
        undo_next = last;
        --undo_count;
        rescan();notify("Document restored");
        break;
    }
    case NEW_DOC:case LOAD_DOC:case PY_EXAMPLE:new_document(code);break;
    case SAVE_DOC:case SAVE_COPY:{
        if(code==SAVE_DOC && *filename){save_as(filename);return;}
        rescan();
        int n=1;
        for(;;){
            fmt(draft_name,sizeof draft_name,mode<0?"Note%d.%s":"Code%d.%s",n++,file_suffix(mode));
            int i=0;
            while(i<files_count && strcmp(directory[i].name,draft_name))i++;
            if(i==files_count)break;
        }
        select_name=1;modal=NAMING;break;
    }
    case CONFIRM:
        if(modal==BUILD_NAMING){
            if(!*draft_name){notify("Type a new program name");return;}
            copy(build_name,draft_name,MAX_NAME);
            hide_dialog();
            request(RUN_CODE,0);
        }else if(modal==RENAMING){
            int rc=os(SYS_RENAME,pending_name,draft_name);
            if(rc<0){notify(describe(rc));return;}
            rename_references(pending_name,draft_name);
            hide_dialog();rescan();notify("Document renamed");
        }else if(modal==NAMING){
            rescan();
            for(int i=0;i<files_count;i++)if(!strcmp(directory[i].name,draft_name)){
                notify("That name is already in use");return;
            }
            save_as(draft_name);
        }else if(modal==DELETING)remove_file();
        break;
    case SCROLL:first_file=max(0,first_file+arg);choice=-1;break;
    case SCROLL_CODE:drag_scroll=1;scroll_to_mouse();break;
    case EDIT:
        panel=NO_PANEL;
        if(mode==APP_CPYTHON && mouse_x<paper.x+gutter+3){
            int row=clamp((mouse_y-paper.y-10)/22+first_line,0,nlines-1);
            toggle_point(logical[row]);
        }else{set_caret();mark=pos;drag_text=1;}
        break;
    }
}

static void copy_selection(int cut){
    int a=left(),b=end_selection();
    if(!selected()){
        a=line_start(pos);b=line_stop(pos);
        if(b<length)b++;
    }
    if(a==b)return;
    memcpy(clipboard,content+a,b-a);clipboard[b-a]=0;
    if(cut)replace_at(a,b,NULL,0,a);
    else notify("Copied in Aster");
}
static void duplicate(void){
    int a=left(),b=end_selection();
    if(selected()){
        if(replace_at(b,b,content+a,b-a,b+(b-a)))mark=b;
        return;
    }
    a=line_start(pos);b=line_stop(pos);
    scratch[0]='\n';memcpy(scratch+1,content+a,b-a);
    replace_at(b,b,scratch,b-a+1,pos+b-a+1);
}
static int word_edge(int at,int direction){
    if(direction<0){
        while(at>0 && !identifier(content[at-1]))at--;
        while(at>0 && identifier(content[at-1]))at--;
    }else{
        while(at<length && identifier(content[at]))at++;
        while(at<length && !identifier(content[at]))at++;
    }
    return at;
}
static void move_to(int dest,int selecting){
    if(!selecting)mark=-1;
    else if(mark<0)mark=pos;
    pos=clamp(dest,0,length);into_view();
}
static void newline(void){
    int p=left(),start=line_start(p);
    int indent=0;
    if(mode!=TEXT_MODE && auto_indent){
        while(start+indent<p && content[start+indent]==' ' && indent<256)indent++;
        int tail=p;
        while(tail>start && content[tail-1]==' ')tail--;
        int py=mode==APP_PY || mode==APP_CPYTHON;
        if(tail>start && ((py && content[tail-1]==':') || content[tail-1]=='{' ||
                          content[tail-1]=='(' || content[tail-1]=='['))indent+=4;
    }
    scratch[0]='\n';memset(scratch+1,' ',indent);
    insert(scratch,indent+1);
}
/* Apply a whole batch in one revision. The original text survives any
   length check, including indenting a selection at the document limit. */
static void revise_lines(int how){
    int a=line_start(left()),b=end_selection();
    if(b<=a || !selected() || content[b-1]!='\n')b=line_stop(b);
    const char *prefix=(mode==APP_CPYTHON || mode==APP_PY || mode==TEXT_MODE)?"# ":"// ";
    int plen=strlen(prefix),uncomment=how==0;
    for(int i=a;i<b && uncomment;){
        while(i<b && content[i]==' ')i++;
        if(i<b && content[i]!='\n' && !starts(content+i,prefix))uncomment=0;
        i=min(b,line_stop(i)+1);
    }
    int out=0,start=0;
    for(int i=a;i<b || (i==a && a==b);){
        int stop=min(b,line_stop(i));
        int spaces=0;
        while(i+spaces<stop && content[i+spaces]==' ')spaces++;
        const char *add=how>0?"    ":how==0 && !uncomment?prefix:"";
        int remove=how<0?min(4,spaces):uncomment && starts(content+i+spaces,prefix)?plen:0;
        int lead=how==0?spaces:0;
        int count=strlen(add);
        if(out+count+stop-i-remove+1>=FILE_LEN){notify("Selection exceeds the document limit");return;}
        memcpy(scratch+out,content+i,lead);out+=lead;
        memcpy(scratch+out,add,count);out+=count;
        int rest=stop-i-lead-remove;
        memcpy(scratch+out,content+i+lead+remove,rest);out+=rest;
        if(i==a)start=count-remove;
        if(stop==b)break;
        scratch[out++]='\n';
        i=stop+1;
    }
    int keep=selected();
    if(replace_at(a,b,scratch,out,keep?a+out:clamp(pos+start,a,a+out)) && keep)mark=a;
}
static void goto_line(int n){
    if(n<1){notify("Enter a line number");return;}
    int i=0;
    while(n>1 && i<length)if(content[i++]=='\n')n--;
    if(n>1){notify("Line is outside this file");return;}
    panel=NO_PANEL;move_to(i,0);preferred=-1;
}
static int matches_text(int i,int n){
    return i>=0 && n && i<=length-n && !memcmp(content+i,query,n);
}
static int count_matches(void){
    int n=strlen(query),matches=0;
    if(n)for(int i=0;i+n<=length;i++)if(matches_text(i,n)){matches++;i+=n-1;}
    return matches;
}
static void find_match(int direction){
    int n=strlen(query);
    if(!n)return;
    int start=direction<0?left()-1:end_selection();
    for(int j=0;j<=length;j++){
        int i=(start+direction*j+(length+1))%(length+1);
        if(matches_text(i,n)){
            mark=i;pos=i+n;
            into_view();return;
        }
    }
    notify("No matches");
}
static void replace_match(int all){
    int n=strlen(query),add=strlen(substitute);
    if(!n)return;
    if(!all){
        if(end_selection()-left()!=n || !matches_text(left(),n))find_match(1);
        if(end_selection()-left()!=n || !matches_text(left(),n))return;
        insert(substitute,add);find_match(1);
        return;
    }
    int used=0,replacements=0;
    for(int i=0;i<length;){
        int take=matches_text(i,n);
        int size=take?add:1;
        if(used+size>=FILE_LEN){notify("Replacements would exceed the document limit");return;}
        memcpy(scratch+used,take?substitute:content+i,size);
        used+=size;i+=take?n:1;replacements+=take;
    }
    if(!replacements){notify("No matches");return;}
    if(replace_at(0,length,scratch,used,min(used,pos))){
        char status[64];
        fmt(status,sizeof status,"Replaced %d matches",replacements);
        notify(status);panel=NO_PANEL;
    }
}
static int fold(int c){return c>='A' && c<='Z'?c+32:c;}
/* Exact names and file extensions take precedence over partial matches.
   In particular, "c" must reach C and "java" must reach Java. */
static int rank(const char *s,const char *needle){
    if(!*needle)return 0;
    for(int i=0;s[i];i++){
        int j=0;
        while(s[i+j] && needle[j] && fold(s[i+j])==fold(needle[j]))j++;
        if(!needle[j])return i?2:s[j]?1:0;
    }
    return 3;
}
static int contains(const char *s,const char *needle){return rank(s,needle)<3;}
static void suggest(const char *s,int n){
    int prefix=pos-completion_start;
    if(n<=prefix || n>=(int)sizeof suggestions[0] || option_count==SUGGESTIONS ||
       memcmp(s,content+completion_start,prefix))return;
    for(int i=0;i<option_count;i++)
        if(!memcmp(s,suggestions[i],n) && !suggestions[i][n])return;
    memcpy(suggestions[option_count],s,n);
    suggestions[option_count][n]=0;
    options[option_count]=option_count;
    option_count++;
}
static void suggest_from(const char *s){
    while(*s && option_count<SUGGESTIONS){
        if(!identifier(*s)){s++;continue;}
        const char *start=s;
        while(identifier(*s))s++;
        suggest(start,s-start);
    }
}
static void update_options(void){
    option=option_first=option_count=0;
    if(panel==LANGUAGES){
        const char *ext=filter+(*filter=='.');
        for(int score=0;score<3;score++)for(int i=0;i<MODE_COUNT;i++){
            int current=modes[i];
            if(min(rank(language_name(current),filter),rank(file_suffix(current),ext))==score)
                options[option_count++]=current;
        }
    }else if(panel==QUICK_OPEN){
        for(int score=0;score<3;score++)for(int i=0;i<files_count;i++)
            if(rank(directory[i].name,filter)==score)options[option_count++]=i;
    }else if(panel==COMMANDS){
        for(int i=0;i<COMMAND_COUNT;i++)
            if(contains(commands[i],filter))options[option_count++]=i;
    }else if(panel==COMPLETION){
        completion_start=pos;
        while(completion_start && identifier(content[completion_start-1]))completion_start--;
        suggest_from(content);
        suggest_from(language_words(mode));
        if(mode==APP_PY || mode==APP_CPYTHON)
            suggest_from("print range input int float len str enumerate zip sum list dict set sorted reversed");
        else if(mode==APP_JS || mode==APP_JSX || mode==APP_TS || mode==APP_TSX)
            suggest_from("console log JSON stringify map filter reduce React useState useMemo");
        else if(mode==APP_RS)suggest_from("println Result String Option Vec collect iter");
        else if(mode==APP_JAVA)suggest_from("System out println String Integer");
        else suggest_from("include size_t int printf puts char std cout string vector");
    }
}
static void open_panel(int next){
    panel=next;field=typed=0;filter[0]=0;
    if(panel==FIND || panel==REPLACE){
        int n=end_selection()-left();
        if(n>0 && n<INPUT){
            int one_line=1;
            for(int i=left();i<end_selection();i++)if(content[i]=='\n')one_line=0;
            if(one_line){memcpy(query,content+left(),n);query[n]=0;}
        }
        if(panel==REPLACE)substitute[0]=0;
    }
    if(panel==QUICK_OPEN)rescan();
    if(panel==PROJECT)project_open();
    update_options();
}
static void choose(int row){
    if(row<0 || row>=option_count)return;
    int value=options[row],old=panel;
    panel=NO_PANEL;
    if(old==LANGUAGES){
        mode=value;stale=1;into_view();
    }else if(old==QUICK_OPEN){
        for(int i=0;i<tab_count;i++){
            const char *name=i==tab_index?filename:tabs[i].name;
            if(!strcmp(name,directory[value].name)){switch_tab(i);return;}
        }
        if(modified && tab_count<TABS)new_tab();
        request(LOAD_DOC,value);
    }else if(old==COMMANDS)perform(value);
    else if(old==COMPLETION){
        int n=strlen(suggestions[value]);
        replace_at(completion_start,pos,suggestions[value],n,completion_start+n);
    }
}
static char *panel_input(void){
    return panel==FIND || panel==REPLACE?(field?substitute:query):filter;
}
static void panel_key(int k,int mods){
    if(panel==PROJECT){project_key(k,mods,clipboard);return;}
    if(k==27){panel=NO_PANEL;mark=-1;into_view();return;}
    if(panel==REPLACE && k==9){field^=1;typed=0;return;}
    if(k==10 || (panel==COMPLETION && k==9)){
        if(panel==FIND)find_match(mods&SHIFT?-1:1);
        else if(panel==REPLACE){
            if(!field){find_match(1);field=1;typed=0;}
            else replace_match(!!(mods&CONTROL));
        }else if(panel==JUMP){
            int n=0;
            for(int i=0;filter[i] && n<=FILE_LEN;i++)n=10*n+filter[i]-'0';
            goto_line(n);
        }else choose(option);
        return;
    }
    if(panel==LANGUAGES && (k==K_LEFT || k==K_RIGHT)){
        int half=(option_count+1)/2;
        if(k==K_RIGHT && option+half<option_count)option+=half;
        if(k==K_LEFT && option>=half)option-=half;
        return;
    }
    if(k==K_HOME || k==K_END){
        option=k==K_HOME?0:max(0,option_count-1);
        return;
    }
    if(k==K_UP || k==K_DOWN || k==K_PGUP || k==K_PGDN){
        if(panel==FIND || panel==REPLACE){find_match(k==K_UP?-1:1);return;}
        int delta=k==K_UP?-1:k==K_DOWN?1:k==K_PGUP?-VISIBLE:VISIBLE;
        if(option_count)option=(option+option_count*VISIBLE+delta)%option_count;
        return;
    }
    if(panel==COMPLETION){panel=NO_PANEL;workspace_key(k,mods);return;}
    char *s=panel_input();
    int n=strlen(s);
    if((mods&CONTROL) && (k|32)=='v'){
        if(strlen(clipboard)<INPUT)copy(s,clipboard,INPUT);
        typed=1;
    }else if(k==8 || k==K_DEL){
        if(!typed)s[0]=0;
        else if(n)s[n-1]=0;
        typed=1;
    }else if(!(mods&CONTROL) && k>=32 && k<=126){
        if(panel==JUMP && (k<'0' || k>'9'))return;
        if(!typed)n=0;
        if(n<INPUT-1){s[n++]=k;s[n]=0;}
        typed=1;
    }
    update_options();
}

static int selection_only,preview_requested,debug_requested;
void run_notes(void){
    int part=selection_only;selection_only=0;
    int preview=preview_requested;preview_requested=0;
    int debug=debug_requested;debug_requested=0;
    char target[MAX_NAME];copy(target,build_name,sizeof target);build_name[0]=0;
    if(terminal_busy()){notify("Terminal is busy");return;}
    if(!length || (part && !selected())){notify(part?"Select some code first":"Write code before running");return;}
    int lang=mode;
    if(debug && lang!=APP_CPYTHON){notify("Choose Python to start its debugger");return;}
    if(preview && (lang==APP_PY || lang==TEXT_MODE)){
        notify("Choose a hosted language to preview");open_panel(LANGUAGES);return;
    }
    if(lang==TEXT_MODE){
        if(filename[0]){open_panel(LANGUAGES);return;}
        lang=APP_PY;
        mode=lang;stale=1;
    }
    const char *program=content;
    run_base=0;
    if(part){
        int n=end_selection()-left();
        memcpy(scratch,content+left(),n);scratch[n]=0;
        program=scratch;run_base=number_at(left())-1;
    }
    RunRequest config=*project_current(lang);
    config.flags=preview?PROJECT_WINDOW:debug?PROJECT_DEBUG:0;
    if(debug)memcpy(config.points,points[tab_index],sizeof config.points);
    if(*target){
        copy(config.build,target,MAX_NAME);
        config.output[0]=config.args[0]=0;
    }
    if(terminal_execute(program,lang,filename,&config)){
        running_tab=tab_index;running_version=version;diagnostic=0;
        paused_line=0;
        copy(debugging_file,debug?(*config.name?config.name:"main.py"):"",MAX_NAME);
    }
}
static int decimal(const char *s){
    int n=0;
    while(*s>='0' && *s<='9' && n<=FILE_LEN)n=10*n+*s++-'0';
    return n>FILE_LEN?0:n;
}
/* Consume a position hint only from a debugger this tab launched. A
   prompt never changes a document, the caret, or which editor owns focus. */
void workspace_pause(const char *output){
    paused_line=0;
    if(!output || !*debugging_file)return;
    const char *line=output;
    for(const char *p=output;*p;p++)if(*p=='\n')line=p+1;
    postmortem=starts(line,"inspect ");
    if(!postmortem && !starts(line,"debug "))return;
    line+=postmortem?8:6;
    if(!starts(line,debugging_file))return;
    const char *p=line+strlen(debugging_file);
    if(*p!=':')return;
    int at=decimal(++p);
    while(*p>='0' && *p<='9')p++;
    if(!at || strcmp(p," > "))return;
    paused_line=at;
    if(tab_index!=running_tab || version!=running_version)return;
    layout();
    int row=0;
    while(row<nlines && logical[row]<at)row++;
    if(row==nlines){paused_line=0;return;}
    if(row<first_line || row>=first_line+rows)
        first_line=clamp(row-rows/3,0,max(0,nlines-rows));
}
static int debug_here(void){
    return paused_line && tab_index==running_tab && version==running_version?paused_line:0;
}
void workspace_result(const char *output,int status){
    if(!status || status==2 || status==4)return;
    int ln=0;
    const char *detail=output;
    for(const char *p=output;*p;p++){
        if(starts(p,"line ") || starts(p,"Line ")){
            int n=decimal(p+5);if(n)ln=n;
        }
        if(starts(p,"error: ") || starts(p,"Error: "))detail=p;
        if(starts(p,"/work/") || starts(p,"main.") || starts(p,"Main.java")){
            while(*p && *p!=':' && *p!='\n' && *p!='"')p++;
            if(!*p)break;
            if(*p==':' && decimal(p+1))ln=decimal(p+1);
        }
    }
    if(!ln)return;
    diagnostic=ln+run_base;diagnostic_tab=running_tab;diagnostic_version=running_version;
    int n=0;
    while(*detail && *detail!='\n' && n<(int)sizeof diagnostic_message-1)diagnostic_message[n++]=*detail++;
    diagnostic_message[n]=0;
}
void workspace_error(void){
    if(!diagnostic){notify("No error line reported");return;}
    unsigned active=diagnostic_tab==tab_index?version:tabs[diagnostic_tab].version;
    if(active!=diagnostic_version){notify("The source changed since this error");return;}
    switch_tab(diagnostic_tab);launch(NOTES);goto_line(diagnostic);
    mark=pos;pos=line_stop(pos);into_view();
}
static void starter(void){
    if(length && !(left()==0 && end_selection()==length)){notify("Select all to replace this file with starter code");return;}
    const char *s=NULL;
    switch(mode){
    case APP_PY:case APP_CPYTHON:s="def main():\n    pass\n\nmain()\n";break;
    case APP_CC:case APP_GCC:s="#include <stdio.h>\n\nint main(void) {\n    \n    return 0;\n}\n";break;
    case APP_CXX:s="#include <iostream>\n\nint main() {\n    \n    return 0;\n}\n";break;
    case APP_RS:s="fn main() {\n    \n}\n";break;
    case APP_JS:s="function main() {\n    \n}\n\nmain()\n";break;
    case APP_TS:s="function square(value: number) {\n    return value * value\n}\nconsole.log(square(7))\n";break;
    case APP_TSX:case APP_JSX:s="export default function App() {\n    return <main></main>\n}\n";break;
    case APP_JAVA:s="public class Main {\n    public static void main(String[] args) {\n        \n    }\n}\n";break;
    default:open_panel(LANGUAGES);return;
    }
    int target=0;
    for(int i=0;s[i];i++){
        if(s[i]==' ' && s[i+1]=='\n'){target=i+1;break;}
        if(starts(s+i,"pass")){target=i+4;break;}
        if(starts(s+i,"</main>")){target=i;break;}
    }
    if(replace_at(0,length,s,strlen(s),target) && (mode==APP_PY || mode==APP_CPYTHON))mark=pos-4;
}
static void perform(int what){
    switch(what){
    case PICK_LANGUAGE:open_panel(LANGUAGES);break;
    case EDIT_PROJECT:open_panel(PROJECT);break;
    case BUILD_LOCAL:{
        if(terminal_busy()){notify("Terminal is busy");break;}
        if(system_info.build_state!=STORED){notify("Attach a writable Builds disk");break;}
        if(mode!=APP_CC && mode!=APP_GCC && mode!=APP_CXX && mode!=APP_RS){
            notify("Build supports C, C++ and Rust");break;
        }
        if(!length){notify("Write a program before building");break;}
        copy(draft_name,filename[0]?filename:"program",MAX_NAME);
        for(int i=0;draft_name[i];i++)if(draft_name[i]=='.'){draft_name[i]=0;break;}
        select_name=1;modal=BUILD_NAMING;
        break;
    }
    case PICK_FILE:open_panel(QUICK_OPEN);break;
    case FIND_TEXT:open_panel(FIND);break;
    case CHANGE_TEXT:open_panel(REPLACE);break;
    case GO_TO:open_panel(JUMP);break;
    case TOGGLE_INDENT:auto_indent=!auto_indent;notify(auto_indent?"Auto indent on":"Auto indent off");break;
    case DUPLICATE:duplicate();break;
    case COMMENT_LINES:revise_lines(0);break;
    case INSERT_BOILERPLATE:starter();break;
    case SEE_ERROR:workspace_error();break;
    case NEW_TAB:new_tab();break;
    case SAVE_AS:request(SAVE_COPY,0);break;
    case SHOW_KEYS:open_panel(COMMANDS);break;
    case BREAK_HERE:toggle_point(number_at(pos));break;
    case RUN_CURRENT:case RUN_MARKED:case PREVIEW_CURRENT:case DEBUG_CURRENT:
        debug_requested=what==DEBUG_CURRENT;
        preview_requested=what==PREVIEW_CURRENT;
        selection_only=what==RUN_MARKED;
        request(RUN_CODE,0);break;
    }
}
void workspace_key(int k,int mods){
    if(panel!=NO_PANEL){panel_key(k,mods);return;}
    int ctrl=mods&CONTROL,shift=mods&SHIFT;
    if(ctrl){
        if(k==9){switch_tab((tab_index+tab_count+(shift?-1:1))%tab_count);return;}
        if(k==10){perform(shift?RUN_MARKED:RUN_CURRENT);return;}
        if(k==32){open_panel(COMPLETION);return;}
        if(k=='/'){revise_lines(0);return;}
        if(k=='.'){workspace_error();return;}
        if(k==';'){perform(BREAK_HERE);return;}
        if(k=='[' || k==']'){revise_lines(k=='['?-1:1);return;}
        switch(k|32){
        case 'a':mark=0;pos=length;into_view();return;
        case 'c':copy_selection(0);return;
        case 'x':copy_selection(1);return;
        case 'v':if(*clipboard)insert(clipboard,strlen(clipboard));return;
        case 'l':open_panel(LANGUAGES);return;
        case 'o':open_panel(shift?PROJECT:QUICK_OPEN);return;
        case 'p':open_panel(shift?COMMANDS:QUICK_OPEN);return;
        case 't':new_tab();return;
        case 'r':if(shift)perform(PREVIEW_CURRENT);return;
        case 'b':if(shift)perform(BUILD_LOCAL);else starter();return;
        case 'd':if(shift)perform(DEBUG_CURRENT);else duplicate();return;
        case 'i':perform(TOGGLE_INDENT);return;
        case 'f':open_panel(FIND);return;
        case 'h':open_panel(REPLACE);return;
        case 'g':open_panel(JUMP);return;
        case 'z':case 'y':
            send_edit((NoteCommand){.op=shift || (k|32)=='y'?NOTE_REDO:NOTE_UNDO,.pos=pos},NULL);
            return;
        case 'k':
            if(shift)send_edit((NoteCommand){.op=NOTE_CHECK,.pos=pos},NULL);
            return;
        }
    }
    layout();
    if(k!=K_UP && k!=K_DOWN && k!=K_PGUP && k!=K_PGDN)preferred=-1;
    if(k==27){mark=-1;into_view();}
    else if(k==K_LEFT || k==K_RIGHT){
        int delta=k==K_LEFT?-1:1;
        int target=!shift && selected()?(delta<0?left():end_selection()):
                   ctrl?word_edge(pos,delta):pos+delta;
        move_to(target,shift);
    }else if(k==K_HOME)move_to(ctrl?0:wrap[caret],shift);
    else if(k==K_END)move_to(ctrl?length:line_end(caret),shift);
    else if(k==K_UP || k==K_DOWN || k==K_PGUP || k==K_PGDN){
        if(preferred<0)preferred=pos-wrap[caret];
        int delta=k==K_UP?-1:k==K_DOWN?1:k==K_PGUP?-rows:rows;
        int j=clamp(caret+delta,0,nlines-1);
        move_to(min(wrap[j]+preferred,line_end(j)),shift);
    }else if(k==8 || k==K_DEL){
        int a=left(),b=end_selection();
        if(!selected()){
            if(k==8)a=ctrl?word_edge(pos,-1):max(0,pos-1);
            else b=ctrl?word_edge(pos,1):min(length,pos+1);
        }
        if(a!=b)replace_at(a,b,NULL,0,a);
    }else if(!ctrl && k==9){
        if(selected() || shift)revise_lines(shift?-1:1);
        else insert("    ",4-(pos-line_start(pos))%4);
    }else if(!ctrl && k==10)newline();
    else if(!ctrl && k>=32 && k<=126){
        char c=k;insert(&c,1);
    }
}

/* Rendering uses the compositor primitives and built-in fonts. The screen
   coordinates are shared with hit-testing for wrapped rows and selections. */
static void shortened(int x,int y,int font,Color color,const char *source,int available){
    if(available<15)return;
    char s[164];copy(s,source,sizeof s-3);
    int n=strlen(s);
    if(width(font,s)>available){
        while(n && width(font,s)>available-width(font,"..."))s[--n]=0;
        copy(s+n,"...",4);
    }
    text(x,y,font,color,s);
}
void workspace_tabs(Rect r){
    int x=r.x+98;
    int w=min(132,(r.w-254)/tab_count);
    for(int i=0;i<tab_count;i++){
        int active=i==tab_index;
        const char *name=active?filename:tabs[i].name;
        int dirty=active?modified:tabs[i].changed;
        Rect tab=box(x,r.y+7,w-4,30);
        int hot=hit(tab,SWITCH_TAB,i);
        char fallback[24];
        fmt(fallback,sizeof fallback,"Draft %d",i+1);
        roundbox(tab,8,active?ui.gentle:hot?ui.hover:ui.card,255);
        shortened(x+10,r.y+17,SMALL,active?(dark?0xa6ccff:ui.accent):ui.muted,
                  name[0]?name:fallback,w-(dirty?32:20));
        if(dirty)disk(x+w-15,r.y+22,3,ui.accent);
        x+=w;
    }
    if(tab_count<TABS){
        Rect add=box(x+2,r.y+7,30,30);
        if(hit(add,ADD_TAB,0))roundbox(add,7,ui.hover,255);
        centered(x+17,r.y+14,BODY,ui.muted,"+");
    }
}
static void field_box(Rect r,const char *s,const char *hint,int active){
    roundbox(r,7,active?ui.accent:ui.border,255);
    roundbox(box(r.x+1,r.y+1,r.w-2,r.h-2),6,ui.card,255);
    int cw=advance(CODE,'A');
    const char *part=s+max(0,(int)strlen(s)-(r.w-24)/cw);
    if(*part && !typed && active)
        fill(box(r.x+9,r.y+5,width(CODE,part)+1,r.h-10),ui.gentle);
    if(*part)text(r.x+9,r.y+10,CODE,ui.ink,part);
    else shortened(r.x+10,r.y+10,SMALL,ui.muted,hint,r.w-20);
    if(active)fill(box(r.x+8+width(CODE,part),r.y+6,2,r.h-12),ui.accent);
}
static void search_bar(void){
    int x=paper.x,y=paper.y-38,w=paper.w;
    int replace=panel==REPLACE;
    int field_w=replace?(w-202)/2:w-183;
    hit(box(x,y,field_w,31),SEARCH_FIELD,0);
    field_box(box(x,y,field_w,31),query,"Find",field==0);
    x+=field_w+5;
    if(replace){
        hit(box(x,y,field_w,31),SEARCH_FIELD,1);
        field_box(box(x,y,field_w,31),substitute,"Replace with",field==1);
        x+=field_w+5;
        button(box(x,y,87,31),"Replace",REPLACE_ONE,0,0);
        button(box(x+92,y,55,31),"All",REPLACE_ALL,0,1);
    }else{
        char count[18];fmt(count,sizeof count,"%d",count_matches());
        centered(x+23,y+11,SMALL,ui.muted,count);
        button(box(x+46,y,38,31),"<",FIND_PREV,0,0);
        button(box(x+89,y,38,31),">",FIND_NEXT,0,0);
    }
    button(box(paper.x+w-35,y,35,31),"x",CLOSE_PANEL,0,0);
}
static void palette(void){
    int grid=panel==LANGUAGES;
    int w=min(grid?530:466,paper.w-18);
    int visible=clamp((paper.h-98)/32,2,8);
    int column=grid?(option_count+1)/2:option_count;
    int lines=panel==JUMP?0:max(1,min(visible,column));
    int x=paper.x+(paper.w-w)/2,y=paper.y+6,h=83+lines*32;
    Rect r=box(x,y,w,h);
    shadow(r,12,24);
    roundbox(r,12,ui.border,255);
    roundbox(box(x+1,y+1,w-2,h-2),11,ui.bg,255);
    hit(r,IGNORE,0);
    const char *caption=panel==LANGUAGES?"Language":panel==QUICK_OPEN?"Open file":
                        panel==COMPLETION?"Complete":panel==JUMP?"Go to line":"Commands";
    text(x+15,y+13,BOLD,ui.ink,caption);
    char count[56];
    if(panel==JUMP)copy(count,"Enter to jump    Esc to close",sizeof count);
    else fmt(count,sizeof count,"%d of %d    /    Esc to close",option_count?option+1:0,option_count);
    right(x+w-15,y+14,SMALL,ui.muted,count);
    if(panel!=COMPLETION)field_box(box(x+12,y+34,w-24,32),filter,
                           panel==JUMP?"Line number":"Type to filter, then press Enter",1);
    else text(x+15,y+44,SMALL,ui.muted,"Names in this document and language keywords");
    y+=74;
    if(!option_count && panel!=JUMP)text(x+15,y+9,SMALL,ui.muted,"No matches");
    int focus=column?option%column:0;
    option_first=clamp(option_first,max(0,focus-visible+1),min(focus,max(0,column-visible)));
    int cell=grid?(w-20)/2:w-18;
    for(int row=0;row<option_count;row++){
        int i=row%column-option_first;
        if(i<0 || i>=visible)continue;
        int id=options[row],selected=row==option;
        Rect item=box(x+9+(row/column)*(cell+2),y+32*i,cell,31);
        int hover=hit(item,CHOOSE_OPTION,row);
        if(selected || hover)roundbox(item,7,selected?ui.gentle:ui.hover,255);
        char hint[60];hint[0]=0;
        const char *label="";
        if(panel==LANGUAGES){
            label=language_name(id);
            int offline=id>=0 && !(system_info.tool_mask&(1U<<id));
            fmt(hint,sizeof hint,"%s.%s",offline?"Offline   ":"",file_suffix(id));
            if(id==mode)disk(item.x+10,item.y+15,3,ui.accent);
        }else if(panel==COMMANDS){
            label=commands[id];copy(hint,shortcuts[id],sizeof hint);
        }else if(panel==QUICK_OPEN){
            label=directory[id].name;fmt(hint,sizeof hint,"%u B",directory[id].length);
        }else label=suggestions[id];
        shortened(item.x+(grid?20:12),item.y+10,BOLD,selected?(dark?0xaad2ff:ui.accent):ui.ink,
                  label,cell-width(SMALL,hint)-44);
        right(item.x+cell-13,item.y+11,SMALL,ui.muted,hint);
    }
}
static void draw_span(int x,int y,int cw,int first,int end,int a,int b,Color color){
    a=max(a,first);b=min(b,end);
    if(a>=b)return;
    fill(box(x+(a-first)*cw,y-4,(b-a)*cw,21),color);
}
static void paint_source(void){
    int cw=advance(MONO,'A'),x=paper.x+17+gutter;
    int pair_at=pos;
    if(pair_at==length || tokens[pair_at]!=PUNCT)pair_at--;
    int partner=matching_pair(content,tokens,length,pair_at);
    int first=left(),last=end_selection();
    int is_code=mode>=0;
    int error=diagnostic && diagnostic_tab==tab_index && diagnostic_version==version?diagnostic:0;
    if(is_code)fill(box(paper.x+gutter+3,paper.y+10,1,paper.h-20),ui.border);
    if(!length)shortened(x+3,paper.y+18,MONO,ui.muted,
        is_code?"Ctrl+B for starter code":"Write here or choose a language with Ctrl+L",paper.w-gutter-43);
    for(int i=0;i<rows && i+first_line<nlines;i++){
        int row=i+first_line,a=wrap[row],b=line_end(row),y=paper.y+18+22*i;
        int line=logical[row];
        if(is_code && line==debug_here())
            fill(box(x-7,y-5,paper.w-gutter-22,22),dark?0x463b20:0xfff2bb);
        else if(is_code && row==caret)fill(box(x-7,y-5,paper.w-gutter-22,22),mix(ui.card,ui.gentle,145));
        if(is_code && (!row || content[a-1]=='\n')){
            char label[12];
            fmt(label,sizeof label,"%d",line);
            right(paper.x+gutter-6,y+1,CODE,line==error?0xd03944:row==caret?ui.accent:ui.muted,label);
            if(breakpoint(line))disk(paper.x+10,y+6,5,0xe04555);
            else if(line==error)disk(paper.x+9,y+6,3,0xe24149);
            if(line==debug_here())fill(box(paper.x+gutter+2,y-4,3,19),0xe49b16);
        }
        if(panel==FIND || panel==REPLACE){
            int n=strlen(query);
            if(n)for(int j=max(0,a-n+1);j<b;j++)if(matches_text(j,n)){
                draw_span(x,y,cw,a,b,j,j+n,dark?0x63451e:0xffe9a3);j+=n-1;
            }
        }
        if(partner>=0){
            draw_span(x,y,cw,a,b,pair_at,pair_at+1,dark?0x315579:0xc9e2fd);
            draw_span(x,y,cw,a,b,partner,partner+1,dark?0x315579:0xc9e2fd);
        }
        if(selected())draw_span(x,y,cw,a,b+(content[b]=='\n'),first,last,dark?0x364f84:0xc6dcff);
        for(int j=a;j<b;){
            int k=j++;
            while(j<b && tokens[j]==tokens[k])j++;
            char span[160];
            int n=min(j-k,159);memcpy(span,content+k,n);span[n]=0;
            text(x+(k-a)*cw,y,MONO,token_color(tokens[k],dark),span);
        }
        if(row==caret && panel==NO_PANEL)
            fill(box(x-1+(pos-a)*cw,y-3,2,19),ui.accent);
    }
    if(nlines>rows){
        int height=max(14,(paper.h-12)*rows/nlines);
        int sy=paper.y+6+(paper.h-height-12)*first_line/(nlines-rows);
        int hot=hit(box(paper.x+paper.w-13,paper.y+3,12,paper.h-6),SCROLL_CODE,0);
        roundbox(box(paper.x+paper.w-9,sy,5,height),2,ui.muted,hot?240:155);
    }
}
void workspace_view(Rect b){
    int x=b.x+19,y=b.y+9,end=b.x+b.w-19,wide=b.w>=590;
    int run_x=end-(wide?285:217),language_x=run_x-(wide?126:108);
    char label[MAX_NAME+16];
    if(filename[0])copy(label,filename,sizeof label);
    else if(recovered_name[tab_index][0])fmt(label,sizeof label,"Copy of %s",recovered_name[tab_index]);
    else if((mode==APP_PY || mode==APP_CPYTHON) && example[tab_index])copy(label,"Example.py",sizeof label);
    else fmt(label,sizeof label,"Untitled.%s",file_suffix(mode));
    shortened(x+2,y+12,LABEL,ui.ink,label,language_x-x-11);
    button(box(language_x,y,run_x-language_x-7,34),language_name(mode),CODE_OPTIONS,LANGUAGES,0);
    int busy=terminal_busy();
    button(box(run_x,y,wide?88:66,34),busy?"Stop":">  Run",busy?STOP_CODE:RUN_CODE,0,busy?2:1);
    Rect extra_action=box(run_x+(wide?95:72),y,wide?60:39,34);
    if(mode==APP_JSX || mode==APP_TSX)
        button(extra_action,"View",CODE_OPTIONS,ACTION_VIEW,0);
    else if(mode==APP_CPYTHON && wide && !busy)
        button(extra_action,"Debug",CODE_OPTIONS,ACTION_DEBUG,0);
    else button(extra_action,wide?"New":"+",NEW_DOC,0,0);
    button(box(end-(wide?123:100),y,wide?76:58,34),"Save",SAVE_DOC,0,0);
    button(box(end-(wide?40:36),y,wide?40:36,34),"...",CODE_OPTIONS,COMMANDS,0);
    int extra=panel==FIND || panel==REPLACE?39:0;
    paper=box(x,b.y+55+extra,b.w-38,b.h-98-extra);
    roundbox(paper,10,ui.border,255);
    roundbox(box(x+1,paper.y+1,paper.w-2,paper.h-2),9,ui.card,255);
    hit(paper,EDIT,0);
    gutter=mode<0?0:length>9999?59:47;
    int prev_rows=rows;
    cols=clamp((paper.w-40-gutter)/advance(MONO,'A'),12,148);
    rows=max(1,(paper.h-25)/22);
    if(stale || previous_cols!=cols || prev_rows!=rows)into_view();
    else layout();
    paint_source();
    char status[100];
    int bottom=b.y+b.h-26;
    const char *state=modified?"Unsaved":!filename[0]?"New file":system_info.store==STORED?"Saved":"In memory";
    if(modified && system_info.journal_enabled && !paused && !quiet[tab_index] &&
       (system_info.draft_mask&(1U<<tab_index)))state="Recovery copy";
    fmt(status,sizeof status,"%s    /    Ln %d, Col %d    /    %d %s",state,logical[caret],
        pos-line_start(pos)+1,selected()?end_selection()-left():length,selected()?"selected":"chars");
    if(debug_here() && postmortem){
        fmt(status,sizeof status,"Exception on line %d",paused_line);
        shortened(x+2,bottom,SMALL,dark?0xff989c:0xb72034,status,paper.w-145);
        button(box(end-122,bottom-8,122,27),"End session",CODE_OPTIONS,ACTION_QUIT,1);
    }else if(debug_here()){
        fmt(status,sizeof status,"Paused on line %d",paused_line);
        shortened(x+2,bottom,SMALL,ui.ink,status,paper.w-250);
        button(box(end-238,bottom-8,65,27),"Step",CODE_OPTIONS,ACTION_STEP,0);
        button(box(end-165,bottom-8,65,27),"Next",CODE_OPTIONS,ACTION_NEXT,0);
        button(box(end-92,bottom-8,92,27),"Continue",CODE_OPTIONS,ACTION_GO,1);
    }else if(diagnostic && diagnostic_version==version && diagnostic_tab==tab_index){
        fmt(status,sizeof status,"Line %d   %s",diagnostic,diagnostic_message);
        hit(box(x,bottom-7,paper.w-124,26),GO_ERROR,0);
        shortened(x+2,bottom,SMALL,dark?0xff989c:0xb72034,status,paper.w-135);
        right(end,bottom,SMALL,ui.muted,"Ctrl+. to jump");
    }else{
        int available=paper.w-(wide?219:106);
        shortened(x+2,bottom,SMALL,ui.muted,status,available);
        if(wide)right(end-112,bottom,SMALL,ui.muted,mode<0?"Ctrl+P   Open":"Ctrl+Enter   Run");
        char project[24];project_label(project,sizeof project);
        Rect action=box(end-97,bottom-8,97,27);
        int hot=hit(action,CODE_OPTIONS,PROJECT);
        roundbox(action,7,hot?ui.hover:ui.gentle,255);
        centered(end-48,bottom+1,SMALL,dark?0xaad2ff:ui.accent,project);
    }
    if(panel==PROJECT)project_draw(paper);
    else if(extra)search_bar();
    else if(panel!=NO_PANEL)palette();
}
