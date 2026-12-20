/* SPDX-License-Identifier: GPL-2.0-only */
#include "kernel.h"

Info sys;
Task tasks[MAX_TASKS];
int current;
const char *names[MAX_TASKS] = {"Desktop",    "Shell",       "Worker", "Probe",
                            "Calculator", "MicroPython", "Notes"};
extern uint8_t desktop_elf[], desktop_end[], shell_elf[], shell_end[], worker_elf[], worker_end[],
    probe_elf[], probe_end[], calculator_elf[], calculator_end[],
    editor_elf[], editor_end[];
static const uint8_t *start[NTASK] = {desktop_elf,    shell_elf,  worker_elf, probe_elf,
                                      calculator_elf, NULL, editor_elf};
static const uint8_t *end[NTASK] = {desktop_end,    shell_end,  worker_end, probe_end,
                                    calculator_end, NULL, editor_end};
static char messages[2][REPLY_LEN];
static unsigned have[2], busy, quantum;
static int ready;

static void serial(char c) {
    for (int i = 0; i < 30000; i++)
        if (in8(0x3fd) & 32) {
            out8(0x3f8, c);
            break;
        }
}
void logline(const char *s) {
    while (*s)
        serial(*s++);
    serial('\r');
    serial('\n');
}
void lognum(const char *s, uint64_t n) {
    char b[120];
    fmt(b, sizeof b, "%s%l", s, n);
    logline(b);
}
_Noreturn void panic(const char *s) {
    __asm__ volatile("cli");
    logline("KERNEL PANIC");
    logline(s);
    for (;;)
        __asm__ volatile("hlt");
}
void spawn(int id) {
    Task *t = &tasks[id];
    if (t->root)
        unload(t);
    load_elf(t, start[id], end[id] - start[id]);
    if (!audit_memory(id))
        panic("New program failed memory checks");
    char b[100];
    fmt(b, sizeof b, "ELF %s ready in ring 3", names[id]);
    logline(b);
}
static void activate(int n) {
    current = n;
    Task *t = tasks + n;
    set_stack((uintptr_t)(t->stack + KSTACK));
    cr3(t->root);
    set_tls(t->tls);
    __asm__ volatile("fxrstor64 (%0)" ::"r"(t->fx) : "memory");
}
static Frame *schedule(Frame *r) {
    Task *prev = tasks + current;
    prev->regs = r;
    quantum = 0;
    for (;;) {
        for (int i = 1; i <= MAX_TASKS; i++) {
            int id = (current + i) % MAX_TASKS;
            if ((session_locked() && id!=DESKTOP) || !tasks[id].alive || tasks[id].wake > sys.ticks)
                continue;
            wake_due(tasks+id);
            if (id == current)
                return r;
            __asm__ volatile("fxsave64 (%0)" ::"r"(prev->fx) : "memory");
            if (r->vec == 32)
                sys.preemptions++;
            activate(id);
            sys.switches++;
            if (!prev->alive) {
                if(prev>=tasks+NTASK) {
                    prev->root=0;
                    if(!tasks[RUNNER].alive)unload(tasks+RUNNER);
                } else unload(prev);
            }
            return tasks[id].regs;
        }
        /* IRQs on this kernel stack only update wakeups. */
        __asm__ volatile("sti; hlt; cli" ::: "memory");
    }
}
static int present(uint64_t pixels, uint64_t rect) {
    if (current != DESKTOP)
        return ERR_ACCESS;
    Rect b;
    if (!copy_from_user(&b,rect,sizeof b))return ERR_POINTER;
    if (b.x < 0 || b.y < 0 || b.w < 1 || b.h < 1 || b.x >= sys.w || b.y >= sys.h ||
        b.w > sys.w - b.x || b.h > sys.h - b.y)
        return ERR_SIZE;
    if (!access_ok(pixels, (size_t)sys.w * sys.h * 4, 0))
        return ERR_POINTER;
    for (int y = b.y; y < b.y + b.h; y++) {
        uint32_t *dest = fb + y * stride + b.x;
        uint64_t src=pixels+4UL*(y*sys.w+b.x);
        if(!rgb)copy_from_user(dest,src,b.w*4);
        else{
            uint32_t row[MAX_W];
            copy_from_user(row,src,b.w*4);
            for(int i=0;i<b.w;i++)
                dest[i]=((row[i]&255)<<16)|(row[i]&0xff00)|((row[i]>>16)&255);
        }
    }
    return 0;
}
/* Grant each embedded program only the calls it needs. The dispatcher rejects
 * any new call until its role is explicitly assigned. Per-call validation
 * still checks pointers, lengths and destinations. */
#define ALLOW(x) (1ULL << (x))
#define INTERACTIVE                                                                                \
    (ALLOW(SYS_INFO) | ALLOW(SYS_WAIT) | ALLOW(SYS_LIST) | ALLOW(SYS_READ) | ALLOW(SYS_WRITE) |    \
     ALLOW(SYS_UNLINK) | ALLOW(SYS_MESSAGE) | ALLOW(SYS_RECEIVE))
static const uint64_t grants[NTASK] = {
    [DESKTOP] = ALLOW(SYS_LIBRARY) | ALLOW(SYS_SESSION) | ALLOW(SYS_LAB_NET) | ALLOW(SYS_BUILD_LIST) | ALLOW(SYS_JOURNAL) | ALLOW(SYS_RUN_PROJECT) | ALLOW(SYS_WINDOW_FETCH) | ALLOW(SYS_WINDOW_FORWARD) | ALLOW(SYS_PROGRAMS) | ALLOW(SYS_RUN_STATUS) | ALLOW(SYS_RUN_INPUT) | ALLOW(SYS_SCRIPT_STOP) | ALLOW(SYS_APP_LIST) | (INTERACTIVE & ~ALLOW(SYS_WRITE)) | ALLOW(SYS_SAFE_SAVE) | ALLOW(SYS_NOTE_START) |
                ALLOW(SYS_NOTE_END) | ALLOW(SYS_NOTE_SEND) | ALLOW(SYS_NOTE_POP) |
                ALLOW(SYS_SCRIPT_RUN) | ALLOW(SYS_SCRIPT_OUT) | ALLOW(SYS_POLL) | ALLOW(SYS_BLIT) |
                ALLOW(SYS_THEME) | ALLOW(SYS_POWER) | ALLOW(SYS_READY) | ALLOW(SYS_RENAME) |
                ALLOW(SYS_CALC_KEY) | ALLOW(SYS_CALC_STATE),
    [SHELL] = ALLOW(SYS_BUILD_LIST) | ALLOW(SYS_BUILD_DELETE) | ALLOW(SYS_RUN_PROJECT) | ALLOW(SYS_PROGRAMS) | ALLOW(SYS_APP_LIST) | INTERACTIVE | ALLOW(SYS_EXEC) | ALLOW(SYS_SCRIPT_RUN) | ALLOW(SYS_SCRIPT_OUT),
    [RUNNER] = ALLOW(SYS_SCRIPT_IN) | ALLOW(SYS_EXIT) | ALLOW(SYS_APP_PAINT) |
               ALLOW(SYS_APP_EVENT) | ALLOW(SYS_WAIT),
    [EDITOR] = ALLOW(SYS_NOTE_FETCH) | ALLOW(SYS_NOTE_REPLY) | ALLOW(SYS_WAIT) | ALLOW(SYS_EXIT),
    [WORKER] = ALLOW(SYS_EXIT),
    [PROBE] = ALLOW(SYS_EXIT) | ALLOW(SYS_INFO),
    [CALCULATOR] = ALLOW(SYS_CALC_READ) | ALLOW(SYS_CALC_RENDER) | ALLOW(SYS_WAIT)};
_Static_assert(SYS_COUNT <= 64, "extend system call masks");
/* A fixed pair of endpoints. Only the desktop writes key events. The
 * calculator can return a bounded display value, never a pointer or command. */
enum { KEY_CAPACITY = 128 };
static uint8_t calc_keys[KEY_CAPACITY];
static unsigned calc_head, calc_count;
static CalcView calc_view;
static int calc_dirty;

static int calculator_key(uint64_t k) {
    if (!((k >= '0' && k <= '9') || k == '.' || k == '+' || k == '-' || k == '*' || k == '/' ||
          k == '=' || k == '~' || k == 'c' || k == 'C' || k == 8 || k == 10 || k == 27))
        return 0;
    if (!tasks[CALCULATOR].alive) {
        calc_count = calc_head = calc_dirty = 0;
        spawn(CALCULATOR);
    }
    if (calc_count == KEY_CAPACITY)
        return ERR_BUSY;
    calc_keys[(calc_head + calc_count) % KEY_CAPACITY] = k;
    calc_count++;
    tasks[CALCULATOR].wake = 0;
    return OK;
}
static int calculator_render(uintptr_t p) {
    CalcView v;
    if(!copy_from_user(&v,p,sizeof v))return ERR_POINTER;
    if (v.op && v.op != '+' && v.op != '-' && v.op != '*' && v.op != '/')
        return ERR_NAME;
    /* At most 11 characters (including a possible minus sign). */
    v.display[11] = 0;
    for (int i = 0; v.display[i]; i++)
        if (v.display[i] < 32 || v.display[i] > 126)
            return ERR_NAME;
    if (calc_dirty && calc_view.too_long)
        v.too_long = 1;
    calc_view = v;
    calc_dirty = 1;
    tasks[DESKTOP].wake = 0;
    return OK;
}

static int64_t call(Frame *r) {
    uint64_t a = r->rdi, b = r->rsi;
    switch (r->rax) {
    case SYS_SESSION:return session_call(a,b);
    case SYS_LIBRARY:return library_call(a,b);
    case SYS_LAB_NET:return lab_call(a,b);
    case SYS_APP_PAINT:case SYS_APP_EVENT:case SYS_WINDOW_FETCH:case SYS_WINDOW_FORWARD:
        return window_call(r->rax,a,b);
    case SYS_BUILD_LIST:case SYS_BUILD_DELETE:return builds_call(r->rax,a);
    case SYS_JOURNAL:return journal_call(a,b);
    case SYS_SAFE_SAVE:
        return safe_save(a,b);
    case SYS_SCRIPT_STOP:
    case SYS_RUN_STATUS:
    case SYS_RUN_INPUT:
    case SYS_PROGRAMS:
    case SYS_APP_LIST:
    case SYS_SCRIPT_RUN:
    case SYS_RUN_PROJECT:
    case SYS_SCRIPT_IN:
    case SYS_SCRIPT_OUT:
    case SYS_NOTE_START:
    case SYS_NOTE_END:
    case SYS_NOTE_SEND:
    case SYS_NOTE_FETCH:
    case SYS_NOTE_REPLY:
    case SYS_NOTE_POP:
        return service_call(r->rax, a, b);
    case SYS_CALC_KEY:
        return calculator_key(a);
    case SYS_CALC_READ: {
        if (!calc_count)
            return 0;
        int k = calc_keys[calc_head];
        calc_head = (calc_head + 1) % KEY_CAPACITY;
        calc_count--;
        return k;
    }
    case SYS_CALC_RENDER:
        return calculator_render(a);
    case SYS_CALC_STATE:
        if (!calc_dirty)
            return 0;
        if (!access_ok(a, sizeof(CalcView), true))
            return ERR_POINTER;
        copy_to_user(a,&calc_view,sizeof calc_view);
        calc_dirty = 0;
        return 1;
    case SYS_INFO:
        if (!access_ok(a, sizeof(Info), 1))
            return ERR_POINTER;
        for (int i = 0; i < NTASK; i++) {
            sys.runs[i] = tasks[i].ticks;
            sys.alive[i] = tasks[i].alive;
        }
        copy_to_user(a,&sys,sizeof sys);
        return 0;
    case SYS_POLL:
        if (current != DESKTOP)
            return ERR_ACCESS;
        if(!access_ok(a,sizeof(Event),1))return ERR_POINTER;
        Event event;
        if(!poll(&event))return 0;
        copy_to_user(a,&event,sizeof event);
        memset(&event,0,sizeof event);
        return 1;
    case SYS_BLIT:
        return present(a, b);
    case SYS_LIST:
    case SYS_READ:
    case SYS_WRITE:
    case SYS_RENAME:
    case SYS_UNLINK:
        return current <= SHELL ? fileop(r->rax,a,b) : ERR_ACCESS;
    case SYS_MESSAGE:
    case SYS_RECEIVE: {
        if (current > SHELL)
            return ERR_ACCESS;
        int send = r->rax == SYS_MESSAGE, target = send ? 1 - current : current;
        int size = target == SHELL ? LINE_LEN : REPLY_LEN;
        if (!access_ok(a, size, !send))
            return ERR_POINTER;
        if (send) {
            if (have[target])
                return ERR_BUSY;
            copy_from_user(messages[target],a,size);
            messages[target][size-1]=0;
            have[target] = 1;
            tasks[target].wake = 0;
        } else {
            if (!have[target])
                return 0;
            copy_to_user(a,messages[target],strlen(messages[target])+1);
            memset(messages[target],0,size);
            have[target] = 0;
        }
        return 1;
    }
    case SYS_EXEC:
        if (current != SHELL || (a != WORKER && a != PROBE))
            return ERR_ACCESS;
        if (tasks[a].alive)
            return ERR_BUSY;
        spawn(a);
        return 0;
    case SYS_THEME:
        return current == DESKTOP ? preferences(a, b) : ERR_ACCESS;
    case SYS_READY:
        if (current != DESKTOP)
            return ERR_ACCESS;
        if (!ready) {
            lognum("allocated KiB at desktop ", (sys.usable_pages - sys.free_pages) * 4UL);
            logline("Aster desktop ready");
        }
        ready = 1;
        return 0;
    case SYS_POWER:
        if (current != DESKTOP)
            return ERR_ACCESS;
        if (a == 1) {
            logline("Reboot");
            out8(0x64, 0xfe);
        } else if (a == 2) {
            logline("Power off");
            out16(0x604, 0x2000);
            out16(0xb004, 0x2000);
            out16(0x4004, 0x3400);
        }
        return ERR_ACCESS;
    default:
        return ERR_ACCESS;
    }
}
static const char *fault_reason(const Frame *r, uint64_t address) {
    switch (r->vec) {
    case 0: return "integer division error";
    case 6: return "invalid instruction";
    case 13: return "protection fault";
    case 14:
        if (DOWN(address)==tasks[runner_id(current)?RUNNER:current].guard_va)
            return "stack limit reached";
        if (r->err & 16) return "invalid code address";
        return r->err & 2 ? "invalid memory write" : "invalid memory read";
    default: return "processor exception";
    }
}
Frame *interrupt(Frame *r) {
    int user = (r->cs & 3) == 3;
    /* An untrusted stack pointer must never make the supervisor IRET
       fault. This check also covers timer interrupts between syscalls. */
    if(user && runner_id(current) && (r->rsp>=USER_HI || r->rip>=USER_HI)){
        if(r->vec>=32 && r->vec<48){
            if(r->vec>=40)out8(0xa0,0x20);
            out8(0x20,0x20);
        }
        logline("runtime: rejected invalid return address");
        service_fault(current, "invalid return address");
        return schedule(r);
    }
    if (r->vec < 32) {
        uint64_t cr2;
        __asm__ volatile("mov %%cr2,%0" : "=r"(cr2));
        if (user && (runner_id(current) || current == EDITOR)) {
            char desc[144];
            const char *reason=fault_reason(r,cr2);
            fmt(desc,sizeof desc,"user trap %l / %s / %s",r->vec,names[current],reason);
            logline(desc);
            service_fault(current,reason);
        } else if (user && current == PROBE && r->vec == 14 && (r->err & 7) == 5 &&
                   cr2 == 0x100000) {
            sys.fault_tests++;
            logline("PASS: restricted calls and invalid destinations refused");
            logline("PASS: user probe blocked from supervisor memory");
        } else {
            char desc[160];
            fmt(desc, sizeof desc, "fault %l error %x at %x cr2 %x in %s", r->vec, r->err, r->rip,
                cr2, user ? names[current] : "kernel");
            logline(desc);
            if (!user || current == DESKTOP)
                panic("Unrecoverable fault");
        }
        tasks[current].alive = 0;
        return schedule(r);
    }
    if (r->vec >= 32 && r->vec < 48) {
        if (r->vec == 32) {
            sys.ticks++;
            if (user) {
                tasks[current].ticks++;
                busy++;
                quantum++;
            }
            if (user && runner_id(current) && tool_cpu_tick()) {
                script_finish(0, 2);
                tasks[current].alive = 0;
                out8(0x20, 0x20);
                return schedule(r);
            }
            if (sys.ticks % HZ == 0) {
                sys.cpu_busy = busy;
                busy = 0;
                sys.date = realtime();
            }
        }
        if (r->vec == 33 || r->vec == 44)
            input_irq();
        if (r->vec >= 40)
            out8(0xa0, 0x20);
        out8(0x20, 0x20);
        if (user && r->vec == 32 && quantum >= 2) {
            return schedule(r);
        }
        return r;
    }
    if(r->vec==256 && user){
        if(session_locked()){r->rax=-13;return schedule(r);}
        if(!runner_id(current) || !tasks[current].hosted)r->rax=-38;
        else {
            long result=runtime_call(r);
            Task *t=tasks+current;
            if(result!=WAIT_IO)t->io_deadline=0;
            if(result==WAIT_IO){
                r->rip-=2;
                t->wake=t->io_deadline;
                t->yield=1;
            }else if(result==NEED_INPUT){
                /* Restart the guest's two-byte SYSCALL instruction once a
                   line arrives. All buffers are revalidated on resume. */
                r->rip-=2;
                tool_wait();
            }else r->rax=result;
            if(!tasks[current].alive || tasks[current].yield){
                tasks[current].yield=0;
                return schedule(r);
            }
        }
        return r;
    }
    if (r->vec == 128 && user) {
        if(current>=NTASK || tasks[current].hosted){r->rax=ERR_ACCESS;return r;}
        if (r->rax >= SYS_COUNT || !(grants[current] & ALLOW(r->rax))) {
            r->rax = ERR_ACCESS;
            return r;
        }
        if (session_locked()) {
            const uint64_t allowed=ALLOW(SYS_SESSION)|ALLOW(SYS_POLL)|ALLOW(SYS_WAIT)|ALLOW(SYS_BLIT)|ALLOW(SYS_INFO);
            if (current!=DESKTOP || !(allowed & ALLOW(r->rax))) {r->rax=ERR_ACCESS;return r;}
        }
        if (r->rax == SYS_WAIT) {
            if(current==RUNNER && !window_ready()){r->rax=ERR_ACCESS;return r;}
            uint64_t delay = r->rdi > HZ ? HZ : r->rdi;
            if (!session_locked() && (window_pending(current) || service_pending(current) || (current <= SHELL && have[current]) ||
                (current == CALCULATOR && calc_count) || (current == DESKTOP && calc_dirty)))
                delay = 0;
            tasks[current].wake = sys.ticks + delay;
            r->rax = 0;
            return schedule(r);
        }
        if (r->rax == SYS_EXIT && current >= WORKER) {
            tasks[current].alive = 0;
            if (current == RUNNER)
                script_finish(r->rdi, !!r->rsi);
            if (current == EDITOR)
                service_fault(current,NULL);
            if (current == WORKER) {
                sys.result = (int)r->rdi;
                lognum("worker: primes below 1000000 = ", r->rdi);
            }
            return schedule(r);
        }
        r->rax = call(r);
    }
    return r;
}
__attribute__((no_stack_protector)) void main(const BootInfo *boot) {
    out8(0x3f9, 0);
    out8(0x3fb, 0x80);
    out8(0x3f8, 1);
    out8(0x3f9, 0);
    out8(0x3fb, 3);
    out8(0x3fa, 0xc7);
    out8(0x3fc, 0x0b);
    logline("Aster 12 " VERSION " / x86-64 long mode");
    arch_init();
    memory_init(boot);
    block_init();
    lab_init();
    harden();
    pack_extra();
    /* Publish availability without extending the user Info ABI. This reports
       catalog presence, not a guarantee of library or runtime completeness. */
    static const struct { unsigned kind; const char *image, *support; } runtime[]={
        {APP_PY,"/bin/micropython",NULL}, {APP_CPYTHON,"/bin/python3","/usr/lib/python313.zip"},
        {APP_JS,"/bin/js",NULL}, {APP_JSX,"/bin/js","/lib/render.js"},
        {APP_TS,"/bin/js","/lib/render.js"}, {APP_TSX,"/bin/js","/lib/render.js"},
        {APP_CC,"/bin/tcc",NULL}, {APP_JAVA,"/bin/java","/lib/java/rt.jar"},
        {APP_CXX,"/bin/cxx","/bin/ld"}, {APP_GCC,"/bin/cc1","/bin/ld"},
        {APP_RS,"/rust/bin/rustc","/bin/ld"},
    };
    for(unsigned i=0;i<sizeof runtime/sizeof *runtime;i++)
        if(pack_find(runtime[i].image)>=0 && (!runtime[i].support || pack_find(runtime[i].support)>=0))
            sys.tool_mask|=1U<<runtime[i].kind;
    applications_init();
    builds_init();
    store_init();
    io_init();
    sys.date = realtime();
    spawn(DESKTOP);
    spawn(SHELL);
    activate(DESKTOP);
    if (!audit_memory(DESKTOP) || !audit_memory(SHELL))
        panic("Page permission audit failed");
    sys.protections = 1;
    logline("PASS: kernel and user page permissions, null page and stack guards");
    enter(tasks[DESKTOP].regs);
}
