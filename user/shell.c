/* SPDX-License-Identifier: GPL-2.0-only */
#include "languages.h"
/* The GUI terminal owns the scrollback. This program receives text requests
   through a bounded kernel mailbox and sends exactly one reply per request. */
static char line[LINE_LEN], reply[REPLY_LEN], body[FILE_LEN], name[MAX_NAME];
static FileInfo files[MAX_FILES];
static Info si;
#define say(...) fmt(reply, sizeof reply, __VA_ARGS__)
static char *word(char **p) {
    while (**p == ' ')
        (*p)++;
    char *start = *p;
    while (**p && **p != ' ')
        (*p)++;
    if (**p)
        *(*p)++ = 0;
    while (**p == ' ')
        (*p)++;
    return start;
}
static int kind_for(const char *cmd){
    static const struct{const char *cmd;int kind;} commands[]={
        {"py",APP_PY},{"micropython",APP_PY},{"py3",APP_CPYTHON},{"python",APP_CPYTHON},
        {"python3",APP_CPYTHON},{"cc",APP_CC},{"c",APP_CC},{"gcc",APP_GCC},
        {"cpp",APP_CXX},{"c++",APP_CXX},{"rs",APP_RS},{"rust",APP_RS},
        {"js",APP_JS},{"javascript",APP_JS},{"java",APP_JAVA},{"react",APP_JSX},
        {"ts",APP_TS},{"tsx",APP_TSX},{"exec",APP_ELF},{"start",APP_LOCAL},{"run",APP_COUNT},{"preview",APP_COUNT},{"debug",APP_COUNT},{"build",APP_COUNT},{"rebuild",APP_COUNT}
    };
    for(unsigned i=0;i<sizeof commands/sizeof *commands;i++)
        if(!strcmp(cmd,commands[i].cmd))return commands[i].kind;
    return -1;
}
static int filename(char *result,const char *in){
    if(!*in || strlen(in)>=MAX_NAME){say("%s",describe(ERR_NAME));return 0;}
    copy(result,in,MAX_NAME);return 1;
}
static int project_request(RunRequest *req,int kind,char *args){
    char *file=word(&args);
    if(kind==APP_COUNT && !strcmp(file,"--gcc")){
        kind=APP_GCC;
        file=word(&args);
    }
    if(!filename(req->name,file))return 0;
    if(kind==APP_COUNT)kind=language(file);
    if(kind<0){say("Unsupported extension. Type dev for help.");return 0;}
    req->kind=kind;
    while(*args){
        char *next=word(&args);
        if(!strcmp(next,"--")){
            copy(req->args,args,sizeof req->args);
            break;
        }
        if(!strcmp(next,"-o")){
            if(*req->output){say("Specify a single output file.");return 0;}
            if(!filename(req->output,word(&args)))return 0;
            continue;
        }
        if(req->count==PROJECT_INPUTS){say("Select at most 16 project inputs.");return 0;}
        if(!filename(req->files[req->count++],next))return 0;
    }
    int rc=readfile(req->name,body);
    if(rc<0){say("%s",describe(rc));return 0;}
    return 1;
}
static void execute(const char *cmd,char *args){
    int kind=kind_for(cmd);
    if(!*args){say("Use run FILE or type dev for commands.");return;}
    int from_file=kind==APP_COUNT;
    if(kind!=APP_ELF && kind!=APP_LOCAL && !from_file){
        if(starts(args,"-c "))args+=3;
        else if(starts(args,"--file ")){args+=7;from_file=1;}
        else{
            char first[MAX_NAME];copy(first,args,sizeof first);
            for(char *p=first;*p;p++)if(*p==' '){*p=0;break;}
            int mode=language(first);
            from_file=mode==kind || (kind==APP_GCC && mode==APP_CC);
        }
    }
    int rc;
    if(kind==APP_LOCAL && starts(args,"--window ")){
        RunRequest req={.kind=APP_LOCAL,.flags=PROJECT_WINDOW};
        word(&args);
        if(!filename(req.name,word(&args)))return;
        copy(req.args,args,sizeof req.args);
        body[0]=0;
        rc=os(SYS_RUN_PROJECT,body,&req);
    }else if(from_file){
        RunRequest req={0};
        if(!strcmp(cmd,"preview"))req.flags=PROJECT_WINDOW;
        if(!strcmp(cmd,"debug"))req.flags=PROJECT_DEBUG;
        if(!strcmp(cmd,"build") || !strcmp(cmd,"rebuild")){
            if(!filename(req.build,word(&args)))return;
            req.replace=cmd[0]=='r';
            if(!*args){say("Use build NAME FILE.c and optionally other inputs.");return;}
        }
        if(!project_request(&req,kind,args))return;
        if(req.flags==PROJECT_DEBUG && req.kind!=APP_CPYTHON){
            say("Use debug FILE.py [INPUT...] [-- ARGUMENTS]");return;
        }
        if(*req.build && (*req.output || *req.args || (req.kind!=APP_CC && req.kind!=APP_GCC &&
           req.kind!=APP_RS && req.kind!=APP_CXX))){
            say("Build takes C, C++ or Rust sources. Pass arguments to start.");
            return;
        }
        rc=os(SYS_RUN_PROJECT,body,&req);
    }else{
        copy(body,args,FILE_LEN);
        rc=os(SYS_SCRIPT_RUN,body,kind);
    }
    if(rc<0){
        say("%s",rc==ERR_BUSY?"Program slot busy":rc==ERR_ACCESS?
            "This runtime does not accept project options.":rc==ERR_EXISTS?
            "Choose each input once.":describe(rc));
        return;
    }
    while(!os(SYS_SCRIPT_OUT,reply,0))wait_ticks(1);
}
static char lower_ascii(char c){
    return c>='A' && c<='Z'?c+'a'-'A':c;
}
static int contains(const char *s,const char *term){
    for(;*s;s++){
        int i=0;
        while(term[i] && lower_ascii(s[i])==lower_ascii(term[i]))i++;
        if(!term[i])return 1;
    }
    return 0;
}
static void signed_apps(const char *term,int details){
    static ProgramInfo entries[PROGRAM_LIMIT];
    int n=os(SYS_PROGRAMS,entries,0);
    if(n<0){say("Cannot read the signed catalog.");return;}
    if(!n){say("No signed apps available. Check the owner key and Programs disk.");return;}
    int found=0;
    for(int i=0;i<n;i++){
        const ProgramInfo *item=entries+i;
        if(details){
            if(strcmp(item->name,term))continue;
            say("%s   %s\n%s\n%s   /   %s\n%s\nRun with exec %s",item->title,item->version,item->summary,
                item->abi==3?"Hosted ELF":item->abi==1?"Native v1":"Native v2",
                item->capabilities?"Window and focused input":"Console only",
                "Signed catalog. File is checked again at launch.",item->name);
            return;
        }
        if(!contains(item->name,term) && !contains(item->title,term) &&
           !contains(item->summary,term))continue;
        int len=strlen(reply);
        if(found++==12){
            copy(reply+len,"\nMore matches. Try a longer search.",sizeof reply-len);
            break;
        }
        fmt(reply+len,sizeof reply-len,"%s%s   %s   %s",len?"\n":"",item->name,
            item->capabilities?"Window":"Console",item->title);
    }
    if(!found)say("No matching signed app. Try apps TEXT or appinfo NAME.");
}
static void run(void) {
    char *args = line, *cmd = word(&args);
    info(&si);
    reply[0] = 0;
    if (!*cmd)
        return;
    if (!strcmp(cmd, "help")) {
        say("about time uptime mem ps clear echo TEXT\n"
            "ls  cat FILE  write FILE TEXT  append FILE TEXT  rm FILE\n"
            "open files|code|calc|monitor|settings|reader   probe   bench   result\n"
            "dev   tools   project   apps [TEXT]   appinfo NAME   exec NAME ARGS\n"
            "builds   build NAME FILE   start NAME ARGS   rebuild NAME FILE\n"
            "preview FILE   start --window NAME   graphics   debug FILE.py\n"
            "run FILE   Ctrl+N to edit   Ctrl+Enter to run a draft\n"
            "Names are case sensitive. write replaces, rm deletes.");
    } else if(!strcmp(cmd,"graphics")){
        say("preview FILE [INPUT...] [-- ARGUMENTS]\n"
            "Or press Ctrl+Shift+R in Code. Esc stops the program.\n"
            "JSX and TSX use React with the Aster window renderer.\n"
            "Python   import aster     JS   import from /lib/aster.mjs\n"
            "C and C++   #include <aster.h>     Rust   /usr/lib/aster.rs\n"
            "Only preview and start --window grant /dev/aster.\n"
            "480 x 272 pixels   /   keys and clicks while focused");
    } else if (!strcmp(cmd,"project")){
        say("run MAIN [INPUT...] [-o OUTPUT] [-- ARGUMENTS]\n"
            "run price.py rates.py cart.csv -o bill.txt -- 15\n"
            "run app.cpp stats.cpp stats.h -- \"New York\" 103\n"
            "gcc start.c io.c io.h   or   run start.c io.c io.h\n"
            "Select up to 16 saved files. Programs work in /work.\n"
            "Only the named new text file can return to Home.\n"
            "Use Ctrl+D for EOF. Esc stops the active job.");
    } else if (!strcmp(cmd,"tools")){
        say("MicroPython: %s   CPython: %s\n"
            "JavaScript: %s   React/TS: %s   Java: %s\n"
            "Native compilers: C %s, GCC %s, C++ %s, Rust %s\n"
            "%u signed apps   /   Home %u files up to %u bytes each\n"
            "Entropy   %s   /   SMEP %s   /   SMAP %s   /   UMIP %s",
            si.tool_mask&(1U<<APP_PY)?"installed":"not installed",
            si.tool_mask&(1U<<APP_CPYTHON)?"installed":"not installed",
            si.tool_mask&(1U<<APP_JS)?"installed":"not installed",
            si.tool_mask&(1U<<APP_JSX)?"installed":"not installed",
            si.tool_mask&(1U<<APP_JAVA)?"installed":"not installed",
            si.tool_mask&(1U<<APP_CC)?"ready":"offline",
            si.tool_mask&(1U<<APP_GCC)?"ready":"offline",
            si.tool_mask&(1U<<APP_CXX)?"ready":"offline",
            si.tool_mask&(1U<<APP_RS)?"ready":"offline",
            si.program_count,si.file_limit,si.text_limit-1,
            si.entropy?"ready":"unavailable",si.smep?"on":"off",si.smap?"on":"off",si.umip?"on":"off");
    } else if(!strcmp(cmd,"builds")){
        BuildInfo table[BUILD_LIMIT];
        int n=os(SYS_BUILD_LIST,table,0);
        if(!si.build_state){say("Attach a writable labelled Builds disk.");return;}
        say("%d local programs   /   %s\nbuild NAME FILE    start NAME ARGS    rebuild NAME FILE\n"
            "remove-build NAME    /    Local binaries are unsigned.",n,
            si.build_state==STORED?"Builds connected":"Disk error");
        for(int i=0;i<n;i++){
            int len=strlen(reply);
            fmt(reply+len,sizeof reply-len,"\n%s   %s   %u B   %s",table[i].name,
                language_name(table[i].kind),table[i].size,table[i].source);
        }
    } else if(!strcmp(cmd,"remove-build")){
        if(!filename(name,args))return;
        int rc=os(SYS_BUILD_DELETE,name,0);
        if(rc<0)say("%s",describe(rc));else say("Removed local build %s",name);
    } else if (!strcmp(cmd,"appinfo")){
        signed_apps(args,1);
    } else if (!strcmp(cmd, "devcheck")) {
        /* Exercise process setup, IPC and reclamation with the smallest
         * example. Run with an otherwise idle desktop for a stable baseline. */
        uint32_t before = si.free_pages;
        copy(body, "test", FILE_LEN);
        for (int i = 0; i < 1000; i++) {
            if (os(SYS_SCRIPT_RUN, body, APP_C) < 0) {
                say("Program busy");
                return;
            }
            while (!os(SYS_SCRIPT_OUT, reply, 0))
                wait_ticks(1);
            if (strcmp(reply, "Hello, test! From C.")) {
                say("C example changed or failed");
                return;
            }
        }
        info(&si);
        say("1000 executions / free pages %u -> %u", before, si.free_pages);
    } else if (!strcmp(cmd, "dev")) {
        say("Aster Code   Ctrl+N   Choose language   Ctrl+L\n"
            "Run draft    Ctrl+Enter    Run selection   Ctrl+Shift+Enter\n"
            "Open a project   Type project for syntax and options.\n"
            "run NAME   .py .mpy .js .mjs .jsx .ts .tsx .c .cpp .rs .java\n"
            "Inline code   py3  py  js  react  ts  tsx  cc  gcc  cpp  rs  java\n"
            "Examples    py3 print(7**3)     js console.log(7**3)\n"
            "apps TEXT   Find signed apps     exec NAME ARGS   Start one\n"
            "tools   Report compiler, storage and security status");
    } else if (!strcmp(cmd, "app")) {
        char *what = word(&args);
        int kind = !strcmp(what, "c")      ? APP_C
                   : !strcmp(what, "cpp")  ? APP_CPP
                   : !strcmp(what, "rust") ? APP_RUST
                   : !strcmp(what, "kit")  ? APP_UTIL
                                           : -1;
        if (kind < 0) {
            say("Try app kit help, app c Aster, app cpp 5 or app rust 10");
            return;
        }
        copy(body, args, FILE_LEN);
        if (os(SYS_SCRIPT_RUN, body, kind) < 0) {
            say("Program slot busy");
            return;
        }
        while (!os(SYS_SCRIPT_OUT, reply, 0))
            wait_ticks(1);
    } else if (!strcmp(cmd,"apps")){
        if(*args)signed_apps(args,0);
        else os(SYS_APP_LIST,reply,0);
    } else if (kind_for(cmd)>=0){
        execute(cmd,args);
    } else if (!strcmp(cmd, "about") || !strcmp(cmd, "uname")) {
        say("Aster 12  %s  /  x86-64  /  %dx%d\n64-bit kernel, ring 3 shell, ELF64 programs, %s.",
            VERSION, si.w, si.h,
            si.store == STORED     ? "virtual disk"
            : si.store == VOLATILE ? "RAM session"
                                   : "read only");
    } else if (!strcmp(cmd, "time")) {
        Date d = si.date;
        say("%04d-%02d-%02d  %02d:%02d:%02d", d.year, d.month, d.day, d.hour, d.minute, d.second);
    } else if (!strcmp(cmd, "uptime")) {
        say("%l seconds, %l context switches", si.ticks / HZ, si.switches);
    } else if (!strcmp(cmd, "mem")) {
        say("%u / %u KiB free in page pool (%u pages in use)", 4 * si.free_pages,
            4 * si.usable_pages, si.usable_pages - si.free_pages);
    } else if (!strcmp(cmd, "ps")) {
        const char *names[] = {"desktop",    "shell",   "worker", "probe",
                               "calculator", "program", "code"};
        for (int i = 0; i < NTASK; i++)
            if (si.alive[i]) {
                int n = strlen(reply);
                fmt(reply + n, sizeof reply - n, "%d   %s   %l ticks\n", i + 1, names[i],
                    si.runs[i]);
            }
    } else if (!strcmp(cmd, "ls")) {
        int count = list(files);
        if (!count)
            say("No documents");
        for (int i = 0; i < count; i++) {
            int n = strlen(reply);
            fmt(reply + n, sizeof reply - n, "%s   %u B%s", files[i].name, files[i].length,
                i < count - 1 ? "\n" : "");
        }
    } else if (!strcmp(cmd, "echo"))
        say("%s", args);
    else if (!strcmp(cmd, "bench") || !strcmp(cmd, "probe")) {
        int id = cmd[0] == 'b' ? WORKER : PROBE;
        if (os(SYS_EXEC, id, 0) < 0)
            say("Program already running");
        else if (id == WORKER)
            say("Counting primes in a separate process. Type result to check.");
        else
            say("Running a memory protection test. Type result to check.");
    } else if (!strcmp(cmd, "result")) {
        say("Worker: %s  /  last prime count: %d\nProtected reads blocked: %d  /  timer "
            "preemptions: %d",
            si.alive[WORKER] ? "running" : "idle", si.result, si.fault_tests, si.preemptions);
    } else if (!strcmp(cmd, "cat") || !strcmp(cmd, "write") || !strcmp(cmd, "append") ||
               !strcmp(cmd, "rm")) {
        char *fn = word(&args);
        if (!*fn || strlen(fn) >= MAX_NAME) {
            say("%s", describe(ERR_NAME));
            return;
        }
        copy(name, fn, sizeof name);
        int rc;
        if (!strcmp(cmd, "rm")) {
            rc = unlink_file(name);
            if (rc < 0)
                say("%s", describe(rc));
            else
                say("Removed %s", name);
        } else if (!strcmp(cmd, "cat")) {
            rc = readfile(name, body);
            if (rc < 0)
                say("%s", describe(rc));
            else
                say("%s", body);
        } else {
            int pos = 0;
            if (!strcmp(cmd, "append")) {
                pos = readfile(name, body);
                if (pos < 0) {
                    say("%s", describe(pos));
                    return;
                }
                if (pos)
                    pos++;
            }
            if (pos + strlen(args) >= FILE_LEN) {
                say("Document full");
                return;
            }
            if (pos)
                body[pos - 1] = '\n';
            copy(body + pos, args, FILE_LEN - pos);
            rc = savefile(name, body);
            if (rc < 0)
                say("%s", describe(rc));
            else
                say("Saved %s (%u B) to %s", name, (unsigned)strlen(body),
                    si.store == STORED ? "disk" : "RAM");
        }
    } else
        say("Unknown command: %s. Type help.", cmd);
}
void _start(void) {
    for (;;) {
        if (os(SYS_RECEIVE, line, 0) == 1) {
            run();
            while (os(SYS_MESSAGE, reply, 0) == ERR_BUSY)
                wait_ticks(1);
        } else
            wait_ticks(HZ);
    }
}
