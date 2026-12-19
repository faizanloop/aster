/* SPDX-License-Identifier: GPL-2.0-only */
#include "sandbox.h"
/* Vendor compilers and programs execute as separate preemptible user
   processes. The kernel only selects files, arguments and pipeline stages. */
enum { ARGS=32, PATH_CAP=MAX_NAME+8, UNITS=PROJECT_INPUTS+1 };
static struct {
    unsigned kind,stage,limit;
    int pending;
    uint64_t started,cpu,created,blocked;
    int reader,eof;
    char input[LINE_LEN+1];
    size_t pos,len;
    char executable[PATH_LEN];
    unsigned argc,unit,units;
    char build[MAX_NAME];
    int replace,view,debug;
    char points[7*PROJECT_BREAKS+1];
    char source[UNITS][PATH_CAP],object[UNITS][32],line[LINE_LEN];
    const char *args[ARGS];
} job;

uint64_t job_ticks(void){return job.cpu;}
unsigned script_budget(void){return (job.limit?job.limit:2)*HZ;}
static unsigned phase(void){
    if(job.reader)return RUN_READING;
    if(job.pending && !job.stage)return RUN_LOADING;
    if(job.kind==APP_CC || job.kind==APP_JAVA || job.kind==APP_RS ||
       job.kind==APP_GCC || job.kind==APP_CXX){
        if(!job.stage)return RUN_COMPILING;
        if((job.kind==APP_CXX || job.kind==APP_GCC) && job.stage==1)return RUN_ASSEMBLING;
        if(((job.kind==APP_CXX || job.kind==APP_GCC) && job.stage==2) || (job.kind==APP_RS && job.stage==1))return RUN_LINKING;
    }
    return RUN_EXECUTING;
}
void tool_status(RunStatus *status){
    status->phase=phase();
    status->kind=job.kind;
    status->flags=job.debug?PROJECT_DEBUG:job.view?PROJECT_WINDOW:0;
    status->percent=pack_progress();
    status->seconds=(sys.ticks-job.created)/HZ;
}
int tool_buffered(void){return job.eof || job.pos<job.len;}
int tool_reader(void){return job.reader;}
long tool_read(void *dst,size_t len){
    if(job.eof || !len)return 0;
    if(job.pos==job.len)return job.reader?-11:NEED_INPUT;
    if(len>job.len-job.pos)len=job.len-job.pos;
    memcpy(dst,job.input+job.pos,len);
    job.pos+=len;
    return len;
}
void tool_wait(void){
    logline("runtime: waiting for line input");
    job.reader=current;
    job.blocked=sys.ticks;
    tasks[current].wake=~0UL;
    tasks[current].yield=1;
    tasks[DESKTOP].wake=0;
}
long tool_input(const char *line,int eof){
    if(!job.reader)return ERR_CLOSED;
    if(eof)job.eof=1;
    else{
        char supplied[LINE_LEN];
        if(!copy_from_user(supplied,(uint64_t)line,LINE_LEN))return ERR_POINTER;
        line=supplied;
        size_t n=0;
        while(n<LINE_LEN && line[n]){
            if(line[n]<32 || line[n]>126)return ERR_SIZE;
            n++;
        }
        if(n>=LINE_LEN)return ERR_SIZE;
        memcpy(job.input,line,n);
        job.input[n]='\n';
        job.pos=0;job.len=n+1;
    }
    tasks[job.reader].wake=0;
    job.reader=0;
    job.started+=sys.ticks-job.blocked;
    return 0;
}
int tool_expired(void){
    return !job.reader && job.kind && tasks[RUNNER].alive && sys.ticks-job.started>(job.limit*3+5)*HZ;
}
int tool_cpu_tick(void){
    if(!job.kind)return tasks[RUNNER].ticks>=script_budget();
    return ++job.cpu>=script_budget() || tool_expired();
}
void tool_end(void){
    stop_threads();
    fs_reset();trim_cache();application_close();window_close();builds_close();
    memset(&job,0,sizeof job);
}
static int reject(const char *why){
    script_output(why,strlen(why));return 0;
}
static int launch_image(const char *path,Image image,const char *const *argv,unsigned seconds){
    fs_close_all();
    copy(job.executable,path,sizeof job.executable);
    Task *t=tasks+RUNNER;
    if(!load_image(t,&image,argv))return reject("Cannot load this ELF image (format or memory).");
    if(!audit_memory(RUNNER)){
        unload(t);return reject("Application permissions failed validation.");
    }
    static const char *const titles[] = {"MicroPython", "C example", "C++ example", "Rust example"};
    names[RUNNER]=job.kind<APP_JS?titles[job.kind]:job.executable;
    const char *base=path;
    for(const char *c=path;*c;c++)if(*c=='/')base=c+1;
    copy(t->task_name,base,sizeof t->task_name);
    job.limit=seconds;job.cpu=0;job.started=sys.ticks;
    char msg[320];
    fmt(msg,sizeof msg,"ELF %s ready in ring 3",names[RUNNER]);
    logline(msg);
    return 1;
}
static int launch(const char *path,const char *const *argv,unsigned seconds){
    Handle h;
    int rc=fs_lookup(path,&h);
    if(rc<0)return reject(rc==-5?"Application failed its checksum.":"Application not found.");
    Image image=fs_image(&h);
    return launch_image(path,image,argv,seconds);
}
const char *tool_path(void){return job.executable;}

/* No shell expansion. An empty quoted argument is preserved. The argument
   bytes and pointers both live in the job, never in a caller address space. */
static int arguments(const char *line){
    if(strlen(line)>=LINE_LEN)return reject("Argument string too long.");
    char *dst=job.line;
    while(*line){
        if(*line==' '){line++;continue;}
        if(job.argc==ARGS)return reject("At most 32 arguments.");
        job.args[job.argc++]=dst;
        char quote=0;
        while(*line && (*line!=' ' || quote)){
            char c=*line++;
            if(c=='\\' && quote!='\'' && *line)c=*line++;
            else if(quote && c==quote){quote=0;continue;}
            else if(!quote && (c=='\'' || c=='"')){quote=c;continue;}
            *dst++=c;
        }
        if(quote)return reject("Unclosed quote in arguments.");
        *dst++=0;
    }
    return 1;
}
static int run_with_args(unsigned limit,const char *const *cmd,Image *file){
    const char *argv[64];
    unsigned n=0;
    while(cmd[n] && n<30){argv[n]=cmd[n];n++;}
    if(cmd[n])return reject("Command too long.");
    for(unsigned i=0;i<job.argc;i++)argv[n++]=job.args[i];
    argv[n]=NULL;
    /* Only the final program sees the preview device. No compiler,
       assembler or linker in the chain can receive input events. */
    if(job.view){
        if(!window_preview(job.kind==APP_LOCAL?cmd[0]+7:job.source[0]+6,job.kind==APP_LOCAL))
            return reject("Window memory unavailable.");
        limit=300;
    }
    if(file)return launch_image(cmd[0],*file,argv,limit);
    return launch(cmd[0],argv,limit);
}
int tool_exec(const char *name,const char *args){
    fs_reset();
    job.kind=APP_ELF;job.created=sys.ticks;
    if(!store_name(name))return reject("Invalid application name.");
    char path[PATH_LEN];
    fmt(path,sizeof path,"/apps/%s",name);
    Image file;
    ProgramInfo info;
    int rc=application_open(name,&file,&info);
    if(rc==-12)return reject("Not enough memory for application.");
    if(rc<0)return reject("Application signature or file checksum failed.");
    if(!rc)return launch(path,NULL,2);
    if(!window_open(&info))return reject("Window memory unavailable.");
    if(info.abi!=3)return launch_image(path,file,NULL,info.capabilities?3600:6);
    if(!arguments(args))return 0;
    return run_with_args(10,(const char*const[]){path,NULL},&file);
}
int tool_local(const char *name,const char *args,int view){
    fs_reset();
    job.kind=APP_LOCAL;job.created=sys.ticks;job.view=view;
    if(!sys.build_state)return reject("Attach a labelled Builds disk first.");
    Image image;
    int rc=builds_open(name,&image);
    if(rc==ERR_FULL)return reject("Not enough memory to load this program.");
    if(rc==ERR_DISK)return reject("Local executable failed its checksum.");
    if(rc<0)return reject("Local program not found. Type builds.");
    if(!arguments(args))return 0;
    char path[PATH_CAP+8];
    fmt(path,sizeof path,"/local/%s",name);
    return run_with_args(10,(const char*const[]){path,NULL},&image);
}
static int has_suffix(const char *path,const char *suffix){
    size_t n=strlen(path),k=strlen(suffix);
    return n>=k && !strcmp(path+n-k,suffix);
}
static int translation_unit(unsigned kind,const char *path){
    if(kind==APP_CC || kind==APP_GCC)return has_suffix(path,".c");
    if(kind==APP_CXX)return has_suffix(path,".cpp")||has_suffix(path,".cc")||has_suffix(path,".cxx");
    if(kind==APP_JAVA)return has_suffix(path,".java");
    return 0;
}

int tool_export(const char *name,char *text){
    char path[PATH_CAP];
    fmt(path,sizeof path,"/work/%s",name);
    Handle h;
    if(fs_lookup(path,&h) || !h.node || !(h.mode&FT_REG))
        return reject("\nThe requested output file was not produced.");
    Image data=fs_image(&h);
    if(data.size>=sys.text_limit || !image_read(&data,0,text,data.size))
        return reject("\nThe requested file exceeds the Home text limit.");
    for(size_t i=0;i<data.size;i++)
        if((text[i]<32 || text[i]>126) && text[i]!='\n')
            return reject("\nOnly plain text files can be returned to Home.");
    text[data.size]=0;
    return 1;
}
int tool_begin(unsigned kind,const char *source,const RunRequest *request) {
    fs_reset();
    job.kind=kind;job.created=sys.ticks;
    if(kind<APP_JS){
        static const char *const paths[]={"/bin/micropython","/apps/hello.elf","/apps/squares.elf","/apps/fib.elf"};
        return launch(paths[kind],NULL,2);
    }
    if(kind==APP_UTIL)return launch("/apps/workshop.elf",NULL,2);
    static const char *const defaults[APP_COUNT]={
        [APP_JS]="main.js",[APP_CPYTHON]="main.py",[APP_CC]="main.c",[APP_GCC]="main.c",
        [APP_CXX]="main.cpp",[APP_RS]="main.rs",[APP_JAVA]="Main.java",[APP_JSX]="main.jsx",[APP_TS]="main.ts",[APP_TSX]="main.tsx"
    };
    const char *file=request && request->name[0]?request->name:defaults[kind];
    if(!file)return reject("Unavailable runtime.");
    fmt(job.source[0],PATH_CAP,"/work/%s",file);
    job.units=1;
    if(fs_create(job.source[0],source,strlen(source)))return reject("Not enough scratch memory.");
    if(request){
        job.view=!!(request->flags&PROJECT_WINDOW);
        job.debug=!!(request->flags&PROJECT_DEBUG);
        if(job.debug){
            for(int i=0;i<PROJECT_BREAKS;i++)if(request->points[i]){
                size_t len=strlen(job.points);
                fmt(job.points+len,sizeof job.points-len,"%s%u",len?",":"",request->points[i]);
            }
        }
        if(*request->build){
            int rc=builds_check(request->build,request->replace);
            if(rc==ERR_EXISTS)return reject("Local name already exists. Use rebuild to replace it.");
            if(rc==ERR_MISSING)return reject("No existing local build with that name.");
            if(rc==ERR_FULL)return reject("Builds disk full. Remove a local build first.");
            if(rc<0)return reject("Attach a writable labelled Builds disk first.");
            copy(job.build,request->build,MAX_NAME);
            job.replace=request->replace;
        }
        if(!arguments(request->args))return 0;
        if(request->output[0]){
            if(store_snapshot(request->output) || !strcmp(request->output,file))
                return reject("Output file already exists. Choose a new name.");
            if(sys.store==READ_FAIL)return reject("Home is read only.");
        }
        for(unsigned i=0;i<request->count;i++){
            char path[PATH_CAP];
            const char *name=request->files[i];
            const char *contents=store_snapshot(name);
            if(!contents){
                char msg[80];fmt(msg,sizeof msg,"Missing project input: %s",name);
                return reject(msg);
            }
            fmt(path,sizeof path,"/work/%s",name);
            if(!strcmp(path,job.source[0]))return reject("Duplicate project name.");
            if(fs_create(path,contents,strlen(contents)))return reject("Not enough scratch memory.");
            if(translation_unit(kind,name))copy(job.source[job.units++],path,PATH_CAP);
        }
    }
    for(unsigned u=0;u<job.units;u++)fmt(job.object[u],32,"/tmp/unit%u.o",u);
    job.pending=1;
    return tool_advance();
}

static int sources(unsigned limit,const char *const *cmd){
    const char *argv[64];
    unsigned n=0;
    while(*cmd)argv[n++]=*cmd++;
    for(unsigned i=0;i<job.units;i++)argv[n++]=job.source[i];
    argv[n]=NULL;
    return launch(argv[0],argv,limit);
}
static int link_gnu(void){
    /* musl rcrt1 applies the relative relocations in ring 3. Refuse text
       relocations and executable stacks. No external PT_INTERP dependency. */
    const char *argv[64]={"/bin/ld","--eh-frame-hdr","-m","elf_x86_64","-pie","--no-dynamic-linker",
        "-Bsymbolic","-z","text","-z","now","-z","relro","-z","noexecstack","--gc-sections",
        "-o","/tmp/program","/usr/lib/rcrt1.o","/usr/lib/crti.o","/usr/lib/crtbeginS.o","-L/usr/lib"};
    const char *tail[]={"-lm","--start-group","-lgcc","-lc","--end-group",
        "/usr/lib/crtendS.o","/usr/lib/crtn.o",NULL};
    unsigned n=0;
    while(argv[n])n++;
    if(job.kind==APP_RS){
        argv[n++]="/tmp/main.o";argv[n++]="-lstdlib";
    }else for(unsigned i=0;i<job.units;i++)argv[n++]=job.object[i];
    if(job.kind==APP_CXX)argv[n++]="-lstdc++";
    for(unsigned i=0;tail[i];i++)argv[n++]=tail[i];
    argv[n]=NULL;
    return launch(argv[0],argv,25);
}
#define LAUNCH(sec,cmd,...) launch(cmd,(const char *const[]){cmd, __VA_ARGS__, NULL},sec)
#define RUN(sec,...) run_with_args(sec,(const char *const[]){__VA_ARGS__,NULL},NULL)
#define COMPILE(sec,...) sources(sec,(const char *const[]){__VA_ARGS__,NULL})
static int finish_build(void){
    if(!job.build[0])return RUN(10,"/tmp/program");
    /* Validate the actual ELF without executing it. A program is only run
       by a separate explicit launch. Check it again at that point. */
    Handle h;
    if(fs_lookup("/tmp/program",&h)<0 || !h.node)return reject("The compiler did not produce an executable.");
    Image binary=fs_image(&h);
    if(binary.size>4UL*1024*1024)return reject("Builds can hold an executable up to 4 MiB.");
    Task *t=tasks+RUNNER;
    const char *args[]={"/tmp/program",NULL};
    if(!load_image(t,&binary,args))return reject("Compiler output failed ELF validation or lacked RAM.");
    int ok=audit_memory(RUNNER);
    unload(t);
    if(!ok)return reject("Program permissions failed validation.");
    int rc=builds_publish(job.build,job.source[0]+6,job.kind,&binary,job.replace);
    if(rc<0)return reject("Could not commit the executable. Check the Builds disk.");
    char msg[152];
    fmt(msg,sizeof msg,"%s %s (%l bytes) on Builds. Run with start %s",
        job.replace?"Rebuilt":"Built",job.build,binary.size,job.build);
    script_output(msg,strlen(msg));
    script_result(0);
    return 1;
}
int tool_advance(void){
    if(!job.pending)return reject("No next program.");
    if(!job.stage && !job.unit){
        int rc=pack_prepare(job.kind);
        if(rc<0)return reject(rc==-12?"Not enough RAM for this compiler.":"Tool volume I/O or checksum failed.");
        if(!rc)return 1;
    }
    job.pending=0;
    const char *main=job.source[0];
    if(job.kind==APP_JSX || job.kind==APP_TS || job.kind==APP_TSX)
        return RUN(8,"/bin/js","--std",job.view?"/lib/live.js":"/lib/render.js",main);
    if(job.kind==APP_JS){
        if(has_suffix(main,".mjs"))return RUN(10,"/bin/js","--std","-m",main);
        return RUN(10,"/bin/js","--std",main);
    }
    if(job.kind==APP_CPYTHON){
        if(job.debug)return RUN(60,"/bin/python3","-B","-S","-P","/lib/debug.py",job.points,main);
        return RUN(15,"/bin/python3","-B",main);
    }
    if(job.kind==APP_CC){
        if(!job.stage)return COMPILE(15,"/bin/tcc","-static","-L/usr/lib/tcc","-o","/tmp/program");
        return finish_build();
    }
    if(job.kind==APP_JAVA){
        if(!job.stage)return COMPILE(90,"/bin/java","-Xmx48M","-bootclasspath","/lib/java/rt.jar",
          "-cp","/lib/java/compiler.jar","org.codehaus.commons.compiler.tools.Javac",
          "-bootclasspath","/lib/java/rt.jar","-classpath","/lib/java/launch:/work","-source","8","-target","8","-encoding","UTF-8",
          "-d","/work");
        return RUN(15,"/bin/java","-Xmx24M","-bootclasspath","/lib/java/rt.jar","-cp","/lib/java/launch:/work","aster.Launch");
    }
    if(job.kind==APP_RS){
        switch(job.stage){
        case 0:
            if(pack_find("/rust/bin/rustc")<0)return reject("Attach the read-only Tools disk for Rust.");
            return LAUNCH(150,"/bin/musl","--library-path","/rust/lib","/rust/bin/rustc","--sysroot","/rust",
                "--edition=2021","--crate-name","app","--emit=obj","-Cpanic=abort","-Ccodegen-units=1","-Crelocation-model=pic",
                "-Cdebuginfo=0","--color=never","-o","/tmp/main.o",main);
        case 1:return link_gnu();
        default:return finish_build();
        }
    }
    if(job.kind==APP_CXX || job.kind==APP_GCC){
        const char *src=job.source[job.unit];
        switch(job.stage){
        case 0:
            if(job.kind==APP_GCC){
                if(pack_find("/bin/cc1")<0)return reject("Attach the read-only Tools disk for GCC.");
                return LAUNCH(30,"/bin/cc1","-quiet","-nostdinc","-isystem","/gcc","-isystem","/usr/include",
                    "-std=gnu17","-fPIE","-fstack-protector-strong","-fstack-clash-protection","-fdiagnostics-color=never","-fmax-errors=5","-o","/tmp/unit.s",src);
            }
            if(pack_find("/bin/cxx")<0)return reject("Attach the read-only Tools disk for C++.");
            return LAUNCH(60,"/bin/cxx","-quiet","-nostdinc","-isystem","/cxx",
                "-isystem","/cxx/x86_64-linux-musl","-isystem","/cxx/backward",
                "-isystem","/gcc","-isystem","/usr/include","-D_GNU_SOURCE",
                "-std=c++20","-fPIE","-fstack-protector-strong","-fstack-clash-protection","-fdiagnostics-color=never","-fmax-errors=5","-o","/tmp/unit.s",src);
        case 1:return LAUNCH(15,"/bin/as","--64","-o",job.object[job.unit],"/tmp/unit.s");
        case 2:return link_gnu();
        default:return finish_build();
        }
    }
    return reject("This compiler is not installed.");
}
void tool_exit(int status) {
    stop_threads();
    int gnu=job.kind==APP_CXX||job.kind==APP_GCC;
    if(!status && (((job.kind==APP_CC||job.kind==APP_JAVA) && job.stage==0) ||
                   (gnu && job.stage<3) || (job.kind==APP_RS && job.stage<2))) {
        if(gnu && job.stage==1 && job.unit+1<job.units){job.stage=0;job.unit++;}
        else job.stage++;
        job.pending=1;
        tasks[SHELL].wake=tasks[DESKTOP].wake=0;
        return;
    }
    if(status){
        char msg[64];fmt(msg,sizeof msg,"\nExit status %d",status);
        script_output(msg,strlen(msg));
    }
    script_result(status?1:0);
}
