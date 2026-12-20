/* SPDX-License-Identifier: GPL-2.0-only */
#include "kernel.h"

/* One active job. Only the desktop can supply a line or stop the job.
 * The runner receives no Home handles or desktop device capabilities. */
static struct {
    int owner, ready, size, used, running, status, debugging;
    char src[FILE_LEN], out[REPLY_LEN], export[MAX_NAME];
} script;
static struct {
    uint64_t generation;
    NoteCommand cmd;
    NoteView snapshot;
    char replacement[FILE_LEN];
    int phase;
} note;
enum { IDLE, QUEUED, PROCESSING, REPLIED };
static union {
    NoteView view;
    char text[FILE_LEN];
} incoming;

/* Each open document keeps a separate ring 3 address space, including its
 * bounded undo buffer. Only one can run or talk to the desktop. Schedule
 * always suspends a user task at a complete return frame. Save that frame
 * and the task metadata, never its kernel stack or unmapped guard page. */
static struct {
    uint8_t context[offsetof(Task,guard)];
    Frame frame;
    int present;
} parked[JOURNAL_SLOTS];
static unsigned active_doc;

static int printable(char ch) {
    return (ch >= 32 && ch <= 126) || ch == '\n';
}

static const char truncated[]="\n[output truncated]";
int script_output_full(void){return script.used==REPLY_LEN-1;}

void script_output(const char *s,size_t len){
    for(size_t i=0;i<len && script.used<REPLY_LEN-1;i++){
        char ch=s[i];
        if(ch=='\r')continue;
        script.out[script.used++]=ch=='\t'?' ':printable(ch)?ch:'?';
    }
    script.out[script.used]=0;
}
void script_result(int status){
    memset(script.src, 0, sizeof script.src);
    if(!status && *script.export && !tool_export(script.export,script.src))
        status=1;
    if(script_output_full())memcpy(script.out+REPLY_LEN-sizeof truncated,truncated,sizeof truncated);
    if(script.used && script.out[script.used-1]=='\n')script.out[--script.used]=0;
    if(!*script.out)copy(script.out,status?"Program error":"Done (no output)",REPLY_LEN);
    script.status=status;
    script.ready = 1;
    script.running = 0;
    tool_end();
    tasks[script.owner].wake = 0;
}
/* Preserve the final kernel diagnostic even when stdout consumed the whole
   capture buffer. Reserve one byte to avoid the normal truncation marker. */
static void script_notice(const char *msg){
    size_t len=strlen(msg);
    if(len>REPLY_LEN-sizeof truncated-3)len=REPLY_LEN-sizeof truncated-3;
    if(script.used+len+1>REPLY_LEN-2){
        script.used=REPLY_LEN-2-len-sizeof truncated;
        script_output(truncated,sizeof truncated-1);
    }
    if(script.used && script.out[script.used-1]!='\n')script_output("\n",1);
    script_output(msg,len);
}
void script_finish(uint64_t ptr, int status) {
    if(status==2) {
        char msg[72];
        fmt(msg,sizeof msg,"Time limit reached (%u seconds of CPU).",script_budget()/HZ);
        script_notice(msg);
    }else if(status==4){
        script_notice("Stopped by user.");
    }else{
        int n=user_string(incoming.text,ptr,REPLY_LEN);
        if(n==-14){
            script_notice("Program stopped (invalid output buffer).");
            status=3;
        }else script_output(incoming.text,n<0?REPLY_LEN:n);
        memset(incoming.text,0,REPLY_LEN);
    }
    script_result(status);
}
int service_running(void){return script.running;}
static int start_script(uint64_t ptr, uint64_t kind, const RunRequest *request) {
    if (kind >= APP_COUNT)
        return ERR_ACCESS;
    if (script.running || tasks[RUNNER].alive || script.ready)
        return ERR_BUSY;
    if(!access_ok(ptr,FILE_LEN,false))return ERR_POINTER;
    const char *src=incoming.text;
    int len=user_string(incoming.text,ptr,FILE_LEN);
    if(len<0)return len==-14?ERR_POINTER:ERR_SIZE;
    for(int i=0;i<len;i++)if(!printable(src[i]))return ERR_SIZE;
    if(request) {
        if(request->flags && request->flags!=PROJECT_DEBUG && request->flags!=PROJECT_WINDOW)
            return ERR_ACCESS;
        if(request->flags==PROJECT_DEBUG){
            if(kind!=APP_CPYTHON || request->build[0] || request->replace)return ERR_ACCESS;
            for(int i=0;i<PROJECT_BREAKS;i++)if(request->points[i]>FILE_LEN)return ERR_SIZE;
        }
        if(request->flags&PROJECT_WINDOW){
            if(request->build[0] || request->replace)return ERR_ACCESS;
            switch(kind){
            case APP_CPYTHON:case APP_CC:case APP_GCC:case APP_CXX:case APP_RS:
            case APP_JS:case APP_JSX:case APP_TS:case APP_TSX:case APP_JAVA:
                break;
            case APP_LOCAL:
                if(!request->name[0] || request->count || request->output[0] || len)return ERR_ACCESS;
                break;
            default:return ERR_ACCESS;
            }
        }else if(kind==APP_LOCAL)return ERR_ACCESS;
        if(request->build[0]){
            if(!store_name(request->build))return ERR_NAME;
            if((kind!=APP_CC && kind!=APP_CXX && kind!=APP_GCC && kind!=APP_RS) ||
                request->replace>1 || request->output[0] || request->args[0])return ERR_ACCESS;
        }
        if(kind==APP_ELF || kind==APP_UTIL || (kind<APP_JS && (kind!=APP_PY || request->count ||
            request->args[0] || request->output[0])))return ERR_ACCESS;
        if(request->count>PROJECT_INPUTS || (request->name[0] && !store_name(request->name)))
            return ERR_NAME;
        for(int i=0;i<LINE_LEN;i++){
            char c=request->args[i];
            if(!c)break;
            if(i==LINE_LEN-1 || c<32 || c>126)return ERR_SIZE;
        }
        for(unsigned i=0;i<request->count;i++){
            if(!store_name(request->files[i]))return ERR_NAME;
            if(!strcmp(request->name,request->files[i]))return ERR_EXISTS;
            for(unsigned j=0;j<i;j++)if(!strcmp(request->files[i],request->files[j]))return ERR_EXISTS;
        }
        if(request->output[0]){
            if(!store_name(request->output))return ERR_NAME;
            copy(script.export,request->output,MAX_NAME);
        }
    }
    script.debugging=request && request->flags==PROJECT_DEBUG;
    script.owner = current;
    script.size = len;
    memcpy(script.src, src, len + 1);
    script.running=1;
    {
        if(kind==APP_LOCAL && request){
            if(!tool_local(request->name,request->args,1))script_result(1);
        }else if(kind==APP_ELF || kind==APP_LOCAL){
            int n=0;
            while(script.src[n] && script.src[n]!=' ')n++;
            if(!n || n>=MAX_NAME) { memset(&script,0,sizeof script);return ERR_NAME; }
            char name[MAX_NAME];
            memcpy(name,script.src,n);name[n]=0;
            if(script.src[n])n++;
            memmove(script.src,script.src+n,len-n+1);script.size=len-n;
            if(!(kind==APP_LOCAL?tool_local(name,script.src,0):tool_exec(name,script.src)))script_result(1);
        }else if(!tool_begin(kind,script.src,request))script_result(1);
    }
    return OK;
}

static void detach(void) {
    tasks[EDITOR].alive = 0;
    if (tasks[EDITOR].root)
        unload(tasks + EDITOR);
    memset(&note.cmd, 0, sizeof note.cmd);
    memset(&note.snapshot, 0, sizeof note.snapshot);
    memset(note.replacement,0,sizeof note.replacement);
    note.phase = IDLE;
    note.generation++;
}
static void select_document(unsigned index,const NoteView *view){
    Task *editor=tasks+EDITOR;
    if(index!=active_doc && editor->alive && note.phase==IDLE){
        memcpy(parked[active_doc].context,editor,offsetof(Task,guard));
        parked[active_doc].frame=*editor->regs;
        parked[active_doc].present=1;
        editor->root=0; /* owned by the suspended tab until resume */
    }
    detach();
    active_doc=index;
    memcpy(&note.snapshot,view,offsetof(NoteView,text)+view->length+1);
    note.cmd=(NoteCommand){.session=note.generation,.op=NOTE_INIT,.pos=note.snapshot.pos};
    note.phase=QUEUED;
    if(parked[index].present){
        memcpy(editor,parked[index].context,offsetof(Task,guard));
        editor->regs=(Frame*)(editor->stack+KSTACK)-1;
        *editor->regs=parked[index].frame;
        editor->wake=0;
        memset(parked+index,0,sizeof parked[index]);
    }else spawn(EDITOR);
}
void service_fault(int id, const char *reason) {
    if (runner_id(id)) {
        char msg[96];
        fmt(msg,sizeof msg,"Program stopped (%s).",reason);
        script_notice(msg);
        script_result(3);
    }
    if (id == EDITOR) {
        /* The scheduler will release the current address space on switch. */
        note.phase = IDLE;
        note.generation++;
        tasks[DESKTOP].wake = 0;
        logline("Notes process stopped, desktop retained draft");
    }
}
int service_pending(int id) {
    return (id == EDITOR && note.phase == QUEUED) || (id == DESKTOP && note.phase == REPLIED) ||
           ((script.ready || (script.running && !tasks[RUNNER].alive)) && script.owner == id);
}
static int valid_view(const NoteView *v) {
    if (v->length < 0 || v->length >= FILE_LEN || v->pos < 0 || v->pos > v->length ||
        v->text[v->length])
        return 0;
    for (int j = 0; j < v->length; j++)
        if (!printable(v->text[j]))
            return 0;
    return 1;
}
static void copy_view(NoteView *dst,const NoteView *src){
    memcpy(dst,src,offsetof(NoteView,text)+src->length+1);
}
static int incoming_view(uint64_t ptr){
    NoteView *v=&incoming.view;
    if(!access_ok(ptr,sizeof *v,0) ||
       !copy_from_user(v,ptr,offsetof(NoteView,text)))return ERR_POINTER;
    if(v->length<0 || v->length>=FILE_LEN)return ERR_SIZE;
    if(!copy_from_user(v->text,ptr+offsetof(NoteView,text),v->length+1))return ERR_POINTER;
    return valid_view(v)?OK:ERR_SIZE;
}
static int outgoing_view(uint64_t ptr){
    return access_ok(ptr,sizeof(NoteView),1) &&
        copy_to_user(ptr,&note.snapshot,offsetof(NoteView,text)+note.snapshot.length+1);
}
int64_t service_call(unsigned op, uint64_t a, uint64_t b) {
    switch (op) {
    case SYS_RUN_INPUT:{
        if(!script.running)return ERR_CLOSED;
        int rc=tool_input((const char*)a,b!=0);
        /* On a debug command the desktop has consumed the previous prompt.
           Give the next stop its own output quota so long sessions still
           show stack traces and expressions. Scrollback is desktop-owned. */
        if(!rc && script.debugging)script.out[0]=script.used=0;
        return rc;
    }
    case SYS_RUN_STATUS:{
        if(!script.running)return 0;
        if(!access_ok(a,sizeof(RunStatus),1) || (b && !access_ok(b,REPLY_LEN,1)))return ERR_POINTER;
        RunStatus state={.bytes=script.used};
        tool_status(&state);
        copy_to_user(a,&state,sizeof state);
        if(b)copy_to_user(b,script.out,script.used+1);
        return 1;
    }
    case SYS_SCRIPT_STOP:
        if(!script.running)return ERR_CLOSED;
        if(tasks[RUNNER].root)unload(tasks+RUNNER);
        script_finish(0,4);
        return 0;
    case SYS_PROGRAMS:{
        if(!sys.program_count)return 0;
        if(!access_ok(a,sys.program_count*sizeof(ProgramInfo),true))return ERR_POINTER;
        for(unsigned i=0;i<sys.program_count;i++)copy_to_user(a+i*sizeof(ProgramInfo),application_info(i),sizeof(ProgramInfo));
        return sys.program_count;
    }
    case SYS_APP_LIST:{
        if(!access_ok(a,REPLY_LEN,true))return ERR_POINTER;
        char *d=incoming.text;
        int length=0;
        for(unsigned i=0;pack_name(i);i++){
            const char *path=pack_name(i);
            if(!starts(path,"/apps/"))continue;
            if(length+strlen(path)+2>=REPLY_LEN)break;
            if(length)d[length++]='\n';
            copy(d+length,path+6,REPLY_LEN-length);
            length+=strlen(path+6);
        }
        for(unsigned i=0;i<sys.program_count;i++){
            const ProgramInfo *item=application_info(i);
            if(length+100>=REPLY_LEN)break;
            if(length)d[length++]='\n';
            fmt(d+length,REPLY_LEN-length,"%s   %s %s",item->name,item->title,item->version);
            length+=strlen(d+length);
        }
        if(!length)copy(d,"No applications in this volume.",REPLY_LEN);
        copy_to_user(a,d,strlen(d)+1);
        return 0;
    }
    case SYS_SCRIPT_RUN:
        return start_script(a, b, NULL);
    case SYS_RUN_PROJECT:{
        RunRequest request;
        if(!copy_from_user(&request,b,sizeof request))return ERR_POINTER;
        return start_script(a,request.kind,&request);
    }
    case SYS_SCRIPT_IN:
        if (!access_ok(a, script.size+1, true))
            return ERR_POINTER;
        copy_to_user(a,script.src,script.size+1);
        return script.size;
    case SYS_SCRIPT_OUT:
        if (current != script.owner)
            return ERR_ACCESS;
        if(script.running && tool_expired()){
            if(tasks[RUNNER].root)unload(tasks+RUNNER);
            script_finish(0,2);
        }
        if(script.running && !tasks[RUNNER].alive && !tool_advance())script_result(1);
        if (!script.ready)
            return 0;
        if (!access_ok(a, REPLY_LEN, true))
            return ERR_POINTER;
        if(b && !access_ok(b,sizeof(int),true))return ERR_POINTER;
        if(!script.status && *script.export){
            int rc=store_export(script.export,script.src);
            char msg[128];
            if(rc<0){
                script.status=1;
                fmt(msg,sizeof msg,"\nCould not save %s. %s",script.export,
                    rc==ERR_EXISTS?"File already exists.":rc==ERR_FULL?"No free slots.":"Write failed.");
            }else fmt(msg,sizeof msg,"\nSaved %s to %s",script.export,sys.store==STORED?"disk":"RAM");
            size_t n=strlen(msg);
            if(script.used+n>=REPLY_LEN)script.used=REPLY_LEN-n-1;
            script_output(msg,n);
        }
        if(b)copy_to_user(b,&script.status,sizeof script.status);
        lognum("script: exit status ", script.status);
#ifdef ASTER_TRACE
        logline(script.out);
#endif
        copy_to_user(a,script.out,REPLY_LEN);
        memset(&script, 0, sizeof script);
        return 1;
    case SYS_NOTE_END:
        detach();
        return OK;
    case SYS_NOTE_START:{
        if(b>=JOURNAL_SLOTS)return ERR_SIZE;
        int rc=incoming_view(a);
        if(rc<0)return rc;
        select_document(b,&incoming.view);
        return note.generation;
    }
    case SYS_NOTE_SEND: {
        NoteCommand c;
        if(!copy_from_user(&c,a,sizeof c))return ERR_POINTER;
        if (c.session != note.generation || !tasks[EDITOR].alive)
            return ERR_CLOSED;
        if (note.phase != IDLE)
            return ERR_BUSY;
        if (c.op <= NOTE_INIT || c.op > NOTE_REPLACE || c.pos < 0 || c.pos > note.snapshot.length ||
            (c.op == NOTE_INSERT && (c.ch < 0 || c.ch > 126 || !printable(c.ch))))
            return ERR_SIZE;
        if(c.op==NOTE_REPLACE){
            int n=note.snapshot.length;
            if(c.end<c.pos || c.end>n || c.size<0 || c.size>=FILE_LEN ||
               c.before<0 || c.before>n || c.after<0 || c.after>n-(c.end-c.pos)+c.size ||
               n-(c.end-c.pos)+c.size>=FILE_LEN)return ERR_SIZE;
            if(!copy_from_user(note.replacement,b,c.size))return ERR_POINTER;
            for(int i=0;i<c.size;i++)if(!printable(note.replacement[i]))return ERR_SIZE;
        }
        note.cmd = c;
        note.phase = QUEUED;
        tasks[EDITOR].wake = 0;
        return OK;
    }
    case SYS_NOTE_FETCH:
        if (note.phase != QUEUED)
            return 0;
        if (!access_ok(a, sizeof(NoteCommand), true))
            return ERR_POINTER;
        if (note.cmd.op == NOTE_INIT) {
            if(!outgoing_view(b))return ERR_POINTER;
        }else if(note.cmd.op==NOTE_REPLACE && note.cmd.size){
            if(!copy_to_user(b,note.replacement,note.cmd.size))return ERR_POINTER;
        }
        copy_to_user(a,&note.cmd,sizeof note.cmd);
        note.phase = PROCESSING;
        return 1;
    case SYS_NOTE_REPLY:{
        if (b != note.generation || note.phase != PROCESSING)
            return ERR_CLOSED;
        int rc=incoming_view(a);
        if(rc<0)return rc;
        copy_view(&note.snapshot,&incoming.view);
        note.phase = REPLIED;
        tasks[DESKTOP].wake = 0;
        return OK;
    }
    case SYS_NOTE_POP:
        if (b != note.generation || !tasks[EDITOR].alive)
            return ERR_CLOSED;
        if (note.phase != REPLIED)
            return 0;
        if(!outgoing_view(a))return ERR_POINTER;
        note.phase = IDLE;
        return 1;
    default:
        return ERR_ACCESS;
    }
}
