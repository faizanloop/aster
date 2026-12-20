/* SPDX-License-Identifier: GPL-2.0-only */
#include "apps.h"
#include "languages.h"
FileInfo directory[MAX_FILES];
int files_count;
int system_tab;
ProgramInfo installed[PROGRAM_LIMIT];
int installed_count;
BuildInfo local_apps[BUILD_LIMIT];
int local_count;
static AsterFrame frame;
static char window_title[48];
static int has_frame;
static Rect surface;
int first_file,choice=-1;
static int file_jump;
static char file_prefix[MAX_NAME];
int undo_count;
#define SCROLL_LINES 384
static char input[LINE_LEN], output[REPLY_LEN], history[16][LINE_LEN], scroll[SCROLL_LINES][96];
static char live[REPLY_LEN], held_input[LINE_LEN];
static RunStatus running;
static unsigned displayed;
static char debug_prompt[48];
static int held_position;
static int in_len, cur, busy, nrows, back, hist_count, hist_pos;
static int scroll_width = 65;
static const char *ops[] = {"C", "+/-", "<", "/", "7", "8", "9", "*", "4", "5",
                            "6", "-",   "1", "2", "3", "+", "0", ".", "="};
static CalcView answer = {.display = "0"};
static int samples[60];
static int sample_tick = -1;
static const char *store_label(void) {
    if (system_info.uefi && system_info.store==VOLATILE)
        return "Live USB   /   Files clear on restart";
    return system_info.store == STORED     ? "Home disk connected"
           : system_info.store == VOLATILE ? "Live session   /   Files clear on restart"
                                           : "Disk error   /   Read only";
}
/* Share one row count between rendering, paging and selected-row scrolling. */
static int file_capacity(void) {
    /* Window body starts below desktop.c's 45-pixel frame. */
    return max(1, (win[FILES].bounds.h - 45 - 154) / 42);
}
static void files_focus(int row, int capacity) {
    if (!files_count) {
        choice = -1;
        first_file = 0;
        return;
    }
    choice = clamp(row, 0, files_count - 1);
    first_file = clamp(first_file, choice - capacity + 1, choice);
    first_file = clamp(first_file, 0, max(0, files_count - capacity));
}
void rescan(void) {
    char previous[MAX_NAME] = {0};
    if (choice >= 0 && choice < files_count)
        copy(previous, directory[choice].name, sizeof previous);
    local_count=clamp(os(SYS_BUILD_LIST,local_apps,0),0,BUILD_LIMIT);
    files_count = clamp(list(directory), 0, MAX_FILES);
    if (!files_count) {
        choice = -1;
        first_file = 0;
    } else if (previous[0]) {
        for (int i = 0; i < files_count; i++)
            if (!strcmp(previous, directory[i].name)) {
                choice = i;
                return;
            }
        /* Do not silently target another document if this one was removed. */
        choice = -1;
    }
}
static void welcome(Rect b) {
    int x = b.x + 26, y = b.y + 21;
    icon(WELCOME, x, y + 1, 56);
    text(x + 73, y + 2, TITLE, ui.ink, "Aster 12");
    text(x + 75, y + 42, BODY, ui.muted,
         "x86-64 desktop");
    int vx = x + 84 + width(TITLE, "Aster 12");
    roundbox(box(vx, y + 5, 56, 22), 10, ui.gentle, 255);
    centered(vx + 28, y + 11, SMALL, dark ? 0xacccff : ui.accent, VERSION);
    button(box(b.x + b.w - 125, y + 43, 105, 30), "Try Python", PY_EXAMPLE, 0, 1);
    y += 85;
    const int apps[] = {NOTES, FILES, TERM};
    const char *names[] = {"New file", "Browse files", "Open Terminal"};
    const char *keys[] = {"Ctrl + N", "F2", "F4"};
    roundbox(box(x - 4, y - 1, b.w - 44, 160), 14, ui.border, 255);
    roundbox(box(x - 3, y, b.w - 46, 158), 13, ui.card, 255);
    for (int i = 0; i < 3; i++) {
        Rect r = box(x - 2, y + i * 53, b.w - 48, 51);
        if (hit(r, i == 0 ? NEW_DOC : LAUNCH, apps[i]))
            roundbox(r, 12, ui.hover, 255);
        icon(apps[i], x + 13, y + i * 53 + 11, 30);
        text(x + 56, y + i * 53 + 20, BOLD, ui.ink, names[i]);
        keycap(b.x + b.w - 37, y + i * 53 + 14, keys[i]);
        if (i < 2)
            row_line(x + 55, y + i * 53 + 52, b.w - 104);
    }
    int bottom = b.y + b.h - 32;
    disk(x + 4, bottom + 5, 4, system_info.store == STORED ? 0x12b388 : 0xe59530);
    text(x + 18, bottom, SMALL, ui.muted, store_label());
    Rect status = box(b.x + b.w - 115, bottom - 10, 97, 32);
    if (hit(status, STATUS_TAB, 1))
        roundbox(status, 8, ui.hover, 255);
    right(b.x + b.w - 25, bottom, BOLD, dark ? 0x98c6ff : ui.accent, "System  >");
}
static void files_view(Rect b) {
    int x = b.x + 24, y = b.y + 21, w = b.w - 48;
    text(x, y, HEADING, ui.ink, "Documents");
    if (undo_count && w > 380) {
        char undo[24];
        fmt(undo, sizeof undo, "Undo (%d)", undo_count);
        button(box(x + w - 233, y - 9, 114, 34), undo, RESTORE_FILE, 0, 0);
    }
    button(box(x + w - 110, y - 9, 110, 34), "+   New file", NEW_DOC, 0, 1);
    int capacity = file_capacity();
    int actions = w >= 430 ? 150 : 84;
    first_file = clamp(first_file, 0, max(0, files_count - capacity));
    if (choice >= 0)
        files_focus(choice, capacity);
    y += 49;
    text(x + 7, y, SMALL, ui.muted, "Name");
    right(x + w - actions, y, SMALL, ui.muted, "Size");
    row_line(x, y + 21, w);
    y += 23;
    if (!files_count)
        centered(x + w / 2, y + 54, BODY, ui.muted, "Create a note to get started.");
    for (int i = 0; i < capacity && i + first_file < files_count; i++) {
        int j = first_file + i;
        Rect r = box(x, y, w - actions + 9, 40);
        int hovering = hit(r, LOAD_DOC, j);
        if (hovering || j == choice)
            roundbox(r, 8, j == choice ? ui.gentle : ui.hover, 255);
        if (j == choice)
            roundbox(box(x + 1, y + 9, 3, 22), 1, ui.accent, 255);
        icon(NOTES, x + 6, y + 8, 24);
        char short_name[MAX_NAME + 4];
        copy(short_name, directory[j].name, sizeof short_name);
        int nch = strlen(short_name);
        if (width(BODY, short_name) > w - actions - 111) {
            while (nch > 1 && width(BODY, short_name) > w - actions - 125)
                short_name[--nch] = 0;
            copy(short_name + nch, "...", 4);
        }
        text(x + 42, y + 15, BODY, ui.ink, short_name);
        char size[24];
        fmt(size, sizeof size, "%u B", directory[j].length);
        right(x + w - actions, y + 15, SMALL, ui.muted, size);
        if (actions == 150) {
            Rect rename = box(x + w - 136, y + 4, 70, 32);
            int focus = hit(rename, RENAME_DOC, j);
            if (focus)
                roundbox(rename, 8, ui.hover, 255);
            centered(rename.x + 35, y + 15, SMALL, focus ? ui.ink : ui.muted, "Rename");
        }
        Rect del = box(x + w - 63, y + 4, 63, 32);
        int hover = hit(del, REMOVE_DOC, j);
        if (hover)
            roundbox(del, 8, 0xe94a4a, 32);
        centered(del.x + 31, y + 15, SMALL, hover ? 0xe55252 : ui.muted, "Delete");
        row_line(x, y + 41, w);
        y += 42;
    }
    char label[85];
    fmt(label, sizeof label, "%d of %d slots    /    %s", files_count, system_info.file_limit,
        system_info.store == STORED     ? "Home disk"
        : system_info.store == VOLATILE ? "RAM only"
                                        : "Read only");
    int footer = b.y + b.h - 44;
    row_line(x, footer - 8, w);
    if (file_jump) {
        char prompt[MAX_NAME + 16];
        fmt(prompt, sizeof prompt, "Jump: %s", file_prefix);
        text(x, footer, SMALL, ui.ink, prompt);
        if (w >= 420)
            right(x + w, footer, SMALL, ui.muted, "Enter  Select   /   Esc  Cancel");
    } else if (files_count) {
        if (w >= 420)
            right(x + w, footer, SMALL, ui.muted, "/  Jump");
        const char *keys = choice < 0 ? "Arrows to select a file"
                           : "Enter Open   Ctrl+D Copy   Ctrl+R Rename   Del Delete";
        text(x, footer, SMALL, ui.muted, width(SMALL, keys) <= w - (w >= 420 ? 65 : 0) ? keys : "Enter to open");
    }
    text(x, footer + 19, SMALL, ui.muted, label);
    if (files_count > capacity) {
        button(box(x + w - 133, b.y + b.h - 40, 62, 32), "Prev", SCROLL, -capacity, 0);
        button(box(x + w - 65, b.y + b.h - 40, 65, 32), "Next", SCROLL, capacity, 0);
    }
}
static void push_line(const char *s) {
    do {
        if (nrows == SCROLL_LINES) {
            memmove(scroll, scroll + 1, (SCROLL_LINES-1) * sizeof *scroll);
            nrows--;
        }
        int n = 0;
        while (*s && *s != '\n' && n < scroll_width)
            scroll[nrows][n++] = *s++;
        scroll[nrows++][n] = 0;
        if (*s == '\n')
            s++;
    } while (*s);
    back = 0;
}
int terminal_busy(void){return busy;}
int terminal_execute(const char *source,int kind,const char *filename,const RunRequest *settings){
    if(busy){notify("Terminal is busy");return 0;}
    int rc=settings?os(SYS_RUN_PROJECT,source,settings):os(SYS_SCRIPT_RUN,source,kind);
    if(rc<0){
        notify(rc==ERR_ACCESS?"This language does not accept project inputs.":describe(rc));
        return 0;
    }
    if(!nrows)push_line("Aster Shell   /   Type help for commands.");
    char title[100];
    if(kind==APP_ELF)fmt(title,sizeof title,"$ exec %s",source);
    else if(kind==APP_LOCAL)fmt(title,sizeof title,"$ start %s",source);
    else if(settings && settings->flags==PROJECT_DEBUG)
        fmt(title,sizeof title,"$ debug %s",*filename?filename:"main.py");
    else if(settings && *settings->build)
        fmt(title,sizeof title,"$ build %s   /   %s",settings->build,language_name(kind));
    else fmt(title,sizeof title,"$ %s  /  %s",language_name(kind),*filename?filename:"Current draft");
    push_line(title);
    copy(held_input,input,LINE_LEN);held_position=cur;
    cur=in_len=input[0]=0;
    busy=(kind==APP_ELF || kind==APP_LOCAL)?3:2;
    launch(TERM);
    return 1;
}
void launch_installed(int id){
    static char name[FILE_LEN];
    if(id>=PROGRAM_LIMIT && id<PROGRAM_LIMIT+local_count){
        copy(name,local_apps[id-PROGRAM_LIMIT].name,MAX_NAME);
        terminal_execute(name,APP_LOCAL,name,NULL);
        return;
    }
    if(id<0 || id>=installed_count)return;
    copy(name,installed[id].name,MAX_NAME);
    terminal_execute(name,APP_ELF,installed[id].title,NULL);
}
void window_click(void){
    if(!has_frame)return;
    AsterEvent e={.type=ASTER_CLICK,.x=mouse_x-surface.x,.y=mouse_y-surface.y};
    os(SYS_WINDOW_FORWARD,&e,0);
}
static void render_window(Rect b){
    int x=b.x+(b.w-ASTER_WIDTH)/2,y=b.y+38+(b.h-48-ASTER_HEIGHT)/2;
    surface=box(x,y,ASTER_WIDTH,ASTER_HEIGHT);
    if(x<b.x || y<b.y || y+ASTER_HEIGHT>b.y+b.h){
        text(b.x+16,b.y+16,SMALL,0xffffff,"Maximize this window with F10");
        return;
    }
    char title[52];copy(title,window_title,sizeof title);
    int n=strlen(title);
    while(n && width(BOLD,title)>b.w-220)title[--n]=0;
    disk(b.x+21,b.y+20,4,has_frame==FRAME_SIGNED?0x67e2bf:0x90baff);
    text(b.x+34,b.y+15,BOLD,0xf2f6ff,title);
    right(b.x+b.w-102,b.y+15,SMALL,0x9eb8d8,
          has_frame==FRAME_SIGNED?"Signed app":has_frame==FRAME_LOCAL?"Local build":"Preview");
    button(box(b.x+b.w-86,b.y+5,73,30),"Stop",STOP_CODE,0,2);
    roundbox(box(x-2,y-2,ASTER_WIDTH+4,ASTER_HEIGHT+4),3,0x3b5478,255);
    for(int i=0;i<ASTER_HEIGHT;i++)memcpy(pixels+(y+i)*W+x,frame[i],sizeof frame[i]);
    hit(surface,WINDOW_CLICK,0);
}
static void terminal(Rect b) {
    int x = b.x + 19, y = b.y + 18, capacity = (b.h - 25) / 20;
    roundbox(b, 13, 0x0d182a, 255);
    fill(box(b.x, b.y, b.w, 17), 0x0d182a);
    if(has_frame && running.phase!=RUN_READING){render_window(b);return;}
    scroll_width = clamp((b.w - 42) / advance(MONO, 'A'), 24, 94);
    if (!nrows)
        push_line("Aster Shell   /   Type help for commands.");
    int wrapped = 0, source[4*SCROLL_LINES], offset[4*SCROLL_LINES];
    for (int i = 0; i < nrows; i++) {
        int len = strlen(scroll[i]);
        for (int j = 0; j < max(1, len); j += scroll_width) {
            source[wrapped] = i;
            offset[wrapped++] = j;
        }
    }
    back = clamp(back, 0, max(0, wrapped - capacity + 1));
    int start = max(0, wrapped - capacity + 1 - back);
    for (int j = start; j < wrapped - back; j++) {
        int i = source[j];
        char part[96];
        copy(part, scroll[i] + offset[j], scroll_width + 1);
        Color c = starts(scroll[i], "$ ")                 ? 0x70e5cf
                  : starts(scroll[i], "> ")                ? 0x90bffe
                  : i == 0 && starts(scroll[i], "Aster") ? 0x90bffe
                                                         : 0xdce7f9;
        text(x, y, MONO, c, part);
        y += 20;
    }
    if (back) {
        text(x, y, CODE, 0x84a5c9, "Page Down to return to the prompt");
        return;
    }
    if (busy && running.phase!=RUN_READING) {
        const char *phases[]={"Starting","Verifying tools","Compiling","Assembling","Linking","Running"};
        char message[108];
        if(running.phase==RUN_LOADING)
            fmt(message,sizeof message,"Verifying tools  %u%%   /   Esc to stop",running.percent);
        else
            fmt(message,sizeof message,"%s   %u s   /   Esc to stop",phases[running.phase],running.seconds);
        text(x, y, CODE, 0x70e5cf, message);
        return;
    }
    const char *prompt=busy?"> ":"$ ";
    if(busy && *debug_prompt && (int)strlen(debug_prompt)<scroll_width-12)prompt=debug_prompt;
    text(x,y,MONO,0x70e5cf,prompt);
    int input_x=x+width(MONO,prompt);
    int space=scroll_width-(int)strlen(prompt);
    int off=max(0,cur-space+1);
    char view[100];
    copy(view,input+off,space+1);
    text(input_x,y,MONO,0xf4f7fb,view);
    fill(box(input_x+(cur-off)*advance(MONO,'A'),y-3,2,18),0x69e3c9);
}
static void submit(void) {
    char line[LINE_LEN + 4];
    fmt(line, sizeof line, "$ %s", input);
    push_line(line);
    if (in_len) {
        copy(history[hist_count % 16], input, LINE_LEN);
        hist_count++;
    }
    hist_pos = hist_count;
    if (!strcmp(input, "clear")) {
        nrows = 0;
        push_line("Aster Shell");
    } else if (starts(input, "open ")) {
        static const char *const apps[APPS] = {
            [WELCOME]="welcome", [FILES]="files", [NOTES]="notes", [TERM]="terminal",
            [CALC]="calc", [MONITOR]="monitor", [SETTINGS]="settings", [READER]="reader"
        };
        const char *target=!strcmp(input+5,"code")?"notes":input+5;
        int i=0;
        while (i < APPS && (!apps[i] || strcmp(target,apps[i])))
            i++;
        if (i < APPS)
            launch(i);
        else
            push_line("Use open files, code, terminal, calc, monitor, settings or reader.");
    } else if (in_len) {
        int rc = os(SYS_MESSAGE, input, 0);
        if (rc < 0)
            push_line("Shell is busy.");
        else
            busy = 1;
    }
    input[0] = 0;
    cur = in_len = 0;
}
static void terminal_key(int k,int mods) {
    if(busy && (k==27 || ((mods&CONTROL) && (k|32)=='c'))){
        if(os(SYS_SCRIPT_STOP,0,0)==0){
            cur=in_len=input[0]=0;
            running.phase=RUN_IDLE;
        }
        return;
    }
    if(has_frame && running.phase!=RUN_READING){
        AsterEvent e={.type=ASTER_KEY,.key=k,.modifiers=mods};
        os(SYS_WINDOW_FORWARD,&e,0);
        return;
    }
    if (k == K_PGUP || k == K_PGDN) {
        back = max(0, back + (k == K_PGUP ? 6 : -6));
        return;
    }
    back = 0;
    if(busy){
        if(running.phase!=RUN_READING)return;
        int eof=(mods&CONTROL) && (k|32)=='d';
        if(k==10 || eof){
            if(os(SYS_RUN_INPUT,input,eof)==0){
                char line[LINE_LEN+4];
                fmt(line,sizeof line,"> %s",eof?"[end of input]":input);
                push_line(line);
                if(running.flags==PROJECT_DEBUG){
                    displayed=0;
                    debug_prompt[0]=0;
                    workspace_pause(NULL);
                }
                cur=in_len=input[0]=0;
                running.phase=RUN_EXECUTING;
            }
            return;
        }
        if(k==K_UP || k==K_DOWN || (mods&CONTROL))return;
    }
    if (k == 10)
        submit();
    else if (k == K_LEFT)
        cur = max(0, cur - 1);
    else if (k == K_RIGHT)
        cur = min(in_len, cur + 1);
    else if (k == K_HOME)
        cur = 0;
    else if (k == K_END)
        cur = in_len;
    else if (k == K_UP || k == K_DOWN) {
        hist_pos = clamp(hist_pos + (k == K_UP ? -1 : 1), max(0, hist_count - 16), hist_count);
        copy(input, hist_pos == hist_count ? "" : history[hist_pos % 16], LINE_LEN);
        cur = in_len = strlen(input);
    } else if ((k == 8 && cur) || (k == K_DEL && cur < in_len)) {
        if (k == 8)
            cur--;
        memmove(input + cur, input + cur + 1, in_len - cur);
        in_len--;
    } else if (k >= 32 && k <= 126 && in_len < LINE_LEN - 1) {
        memmove(input + cur + 1, input + cur, in_len - cur + 1);
        input[cur++] = k;
        in_len++;
    }
}
static void calc_key(int key) {
    if (os(SYS_CALC_KEY, key, 0) == ERR_BUSY)
        notify("Calculator input is full");
}
static void calculator(Rect b) {
    Rect area = box(b.x + 16, b.y + 13, b.w - 32, b.h - 30);
    roundbox(box(area.x, area.y, area.w, 80), 12, ui.card, 255);
    if (answer.op) {
        char s[] = {answer.op, 0};
        text(area.x + 13, area.y + 17, LABEL, ui.accent, s);
    }
    right(area.x + area.w - 15, area.y + 31, TITLE, ui.ink, answer.display);
    for (int i = 0; i < 19; i++) {
        int col = i % 4, row = i / 4, step = (area.h - 82) / 5, width = (area.w + 7) / 4;
        Rect r = box(area.x + col * width, area.y + 89 + row * step, width * (i == 18 ? 2 : 1) - 7,
                     step - 7);
        int hover = hit(r, CALC_KEY, i);
        Color bg = i == 18 ? ui.accent : col == 3 ? ui.gentle : ui.card;
        roundbox(r, 11, hover ? mix(bg, ui.accent, 44) : bg, 255);
        centered(r.x + r.w / 2, r.y + (r.h - 12) / 2, LABEL,
                 i == 18    ? 0xffffff
                 : col == 3 ? ui.accent
                            : ui.ink,
                 ops[i]);
    }
}
static void monitor(Rect b) {
    int x = b.x + 23, y = b.y + 21, w = b.w - 46;
    char s[90];
    text(x, y, HEADING, ui.ink, "System monitor");
    fmt(s, sizeof s, "Uptime   %02l:%02l:%02l", system_info.ticks / 360000,
        system_info.ticks / 6000 % 60, system_info.ticks / 100 % 60);
    right(x + w, y + 4, BOLD, ui.muted, s);
    y += 41;
    roundbox(box(x, y, w, 111), 13, ui.card, 255);
    fmt(s, sizeof s, "User CPU    %d%%", system_info.cpu_busy);
    text(x + 16, y + 15, BOLD, ui.ink, s);
    right(x + w - 16, y + 15, SMALL, ui.muted, "Guest user ticks / 60 seconds");
    for (int i = 0; i < 60; i++) {
        int a = x + 16 + (w - 32) * i / 60, z = x + 16 + (w - 32) * (i + 1) / 60;
        int h = samples[i] * 55 / 100 + 3;
        roundbox(box(a, y + 95 - h, z - a - 2, h), 1, ui.accent, 200);
    }
    y += b.h < 440 ? 117 : 135;
    unsigned total=system_info.usable_pages, free=min(total,system_info.free_pages);
    unsigned used=total-free;
    unsigned full=total?(unsigned)((uint64_t)used*100/total):0;
    fmt(s, sizeof s, "%u%% used   /   %u MiB free",full,free/256);
    info_line(x,y,w,"Guest page pool",s);
    roundbox(box(x,y+25,w,4),2,ui.hover,255);
    if(full)roundbox(box(x,y+25,max(2,w*(int)full/100),4),2,ui.accent,255);
    fmt(s, sizeof s, "%l KiB",system_info.written_sectors/2);
    info_line(x, y + 36, w, "Home writes this boot", s);
    fmt(s, sizeof s, "%d", system_info.fault_tests);
    info_line(x, y + 72, w, "Protection tests passed", s);
    subheading(x, y + (b.h < 440 ? 103 : 125), "User processes");
    const char *names[] = {"Desktop", "Shell", "Worker", "Probe", "Calculator", "Program", "Code"};
    int n = 0;
    int count = 0;
    for (int i = 0; i < NTASK; i++)
        count += !!system_info.alive[i];
    int start = b.h < 440 ? 131 : 155;
    int spacing = count > 1 ? clamp((b.y + b.h - y - start - 21) / (count - 1), 16, 29) : 29;
    for (int i = 0; i < NTASK; i++)
        if (system_info.alive[i]) {
            fmt(s, sizeof s, "%l CPU ticks", system_info.runs[i]);
            info_line(x, y + start + n * spacing, w, names[i], s);
            n++;
        }
}
static void status_view(Rect b) {
    int x = b.x + 23, y = b.y + 19, w = b.w - 46;
    text(x, y, HEADING, ui.ink, "System status");
    button(box(x + w - 128, y - 8, 128, 34), "Appearance", STATUS_TAB, 0, 0);
    y += 38;
    roundbox(box(x, y, w, 63), 12, ui.card, 255);
    disk(x + 19, y + 21, 5, system_info.protections ? 0x19ac88 : 0xee9430);
    text(x + 34, y + 16, BOLD, ui.ink,
         system_info.protections ? "Memory checks passed" : "Memory status unavailable");
    text(x + 34, y + 39, SMALL, ui.muted, "Page permissions and stack guards checked at boot");
    y += 82;
    int space = b.h >= 440 ? 36 : 31;
    info_line(x, y, w, "Boot path",
              system_info.uefi ? "UEFI   /   Live USB" : "Legacy BIOS   /   CD");
    info_line(x, y + space, w, "Firmware Secure Boot",
              system_info.verified ? "Reported active"
              : system_info.uefi   ? "Unverified"
                                   : "Unavailable");
    info_line(x, y + space * 2, w, "Process memory", "Separate page tables");
    info_line(x, y + space * 3, w, "System calls", "Restricted by program");
    info_line(x, y + space * 4, w, "Network",
              os(SYS_LAB_NET,LAB_LINK_STATE,0)>0 ? "Restricted Reader link" : "Offline");
    info_line(x, y + space * 5, w, "Documents",
              system_info.store == STORED      ? "Home disk   /   Unencrypted"
              : system_info.store == READ_FAIL ? "Read only"
                                               : "Memory only");
    char n[40];
    fmt(n, sizeof n, "%d", system_info.fault_tests);
    info_line(x, y + space * 6, w, "Isolation tests passed", n);
    y += space * 7 + 6;
    text(x, y, SMALL, ui.muted, "Run probe in Terminal to test isolation.");
    if (b.h >= 440)
        text(x, y + 24, SMALL, ui.muted, "Experimental build. Keep sensitive files elsewhere.");
}
static void appearance_row(int x, int y, int w, const char *name, const char *first,
                           const char *second, int action, int chosen) {
    text(x, y + 11, BODY, ui.ink, name);
    button(box(x + w - 164, y, 80, 32), first, action, 0, !chosen);
    button(box(x + w - 80, y, 80, 32), second, action, 1, chosen);
}
static void settings(Rect b) {
    if (system_tab) {
        status_view(b);
        return;
    }
    int x = b.x + 23, w = b.w - 46, y = b.y + 19;
    text(x, y, HEADING, ui.ink, "Appearance");
    button(box(x + w - 128, y - 8, 128, 34), "System status", STATUS_TAB, 1, 0);
    const char *names[] = {"Stillwater", "Graphite", "Dune"};
    const char *keys[] = {"1", "2", "3"};
    Color swatch[] = {0x233735, 0x292d35, 0x403932};
    Color glow[] = {0x82c9b0, 0xaab8db, 0xffbc86};
    int col = (w + 12) / 3;
    for (int i = 0; i < 3; i++) {
        Rect r = box(x + i * col, y + 40, col - 12, 60);
        int hover = hit(box(r.x, r.y, r.w, r.h + 24), PALETTE, i);
        roundbox(r, 10, i == scene ? ui.accent : hover ? ui.muted : ui.border, 255);
        roundbox(box(r.x + 3, r.y + 3, r.w - 6, r.h - 6), 7, swatch[i], 255);
        gradient(box(r.x + 3, r.y + 3, r.w - 6, 54), 7, swatch[i], glow[i]);
        keycap(r.x + r.w - 8, r.y + 8, keys[i]);
        centered(r.x + r.w / 2, r.y + r.h + 9, BOLD, i == scene ? ui.accent : ui.muted, names[i]);
    }
    row_line(x, y + 130, w);
    appearance_row(x, y + 141, w, "Window theme   /   L D", "Light", "Dark", LIGHTDARK, dark);
    appearance_row(x, y + 181, w, "Contrast   /   C", "Standard", "High", CONTRAST, high_contrast);
    int bottom = y + 221;
    row_line(x, bottom, w);
    text(x, bottom + 15, BODY, ui.muted, "Draft recovery   /   J");
    button(box(x + w - 164, bottom + 4, 164, 32), system_info.store != STORED || system_info.home_version != 2 ?
           "Needs Home v2" : system_info.journal_enabled ? "On" : "Off",
           JOURNAL_TOGGLE, 0, system_info.journal_enabled);
    if (b.h >= 319) {
        text(x, bottom + 55, SMALL, ui.muted, "Contrast lasts for this session.");
        button(box(x + w - 99, bottom + 44, 99, 31), "Reset   /   0", PALETTE, -1, 0);
    }
}
void render_app(int app, Rect b) {
    switch (app) {
    case WELCOME:
        welcome(b);
        break;
    case FILES:
        files_view(b);
        break;
    case NOTES:
        workspace_view(b);
        break;
    case TERM:
        terminal(b);
        break;
    case CALC:
        calculator(b);
        break;
    case MONITOR:
        monitor(b);
        break;
    case READER:
        reader_view(b);
        break;
    case SETTINGS:
        settings(b);
        break;
    }
}
static unsigned ascii_lower(unsigned c) {
    return c >= 'A' && c <= 'Z' ? c + ('a' - 'A') : c;
}
static int filename_prefix(const char *name, const char *prefix) {
    while (*prefix) {
        if (ascii_lower((unsigned char)*name) != ascii_lower((unsigned char)*prefix))
            return 0;
        name++;
        prefix++;
    }
    return 1;
}
static void files_key(int key, int mods) {
    if (mods & ALT)
        return;
    if (file_jump) {
        if (mods & CONTROL)
            return;
        int len = strlen(file_prefix);
        if (key == 27) {
            file_jump = 0;
        } else if (key == 10 && len) {
            for (int i = 0; i < files_count; i++)
                if (filename_prefix(directory[i].name, file_prefix)) {
                    files_focus(i, file_capacity());
                    file_jump = 0;
                    return;
                }
            notify("No filename starts with that text");
        } else if (key == 8 && len) {
            file_prefix[len - 1] = 0;
        } else if (key >= 32 && key <= 126 && len < (int)sizeof file_prefix - 1) {
            file_prefix[len] = key;
            file_prefix[len + 1] = 0;
        }
        return;
    }
    if (mods & CONTROL) {
        if ((key | 32) == 'z')
            request(RESTORE_FILE, 0);
        else if ((key | 32) == 'd' && choice >= 0)
            request(DUPLICATE_FILE, choice);
        else if ((key | 32) == 'r' && choice >= 0)
            request(RENAME_DOC, choice);
        return;
    }
    if (!files_count)
        return;
    if (key == '/') {
        file_prefix[0] = 0;
        file_jump = 1;
        return;
    }
    int capacity = file_capacity();
    if (key == K_HOME || key == K_END) {
        files_focus(key == K_HOME ? 0 : files_count - 1, capacity);
    } else if (key == K_DOWN || key == K_PGDN || key == K_UP || key == K_PGUP) {
        int from = choice < 0 ? first_file : choice;
        int distance = key == K_DOWN ? 1 : key == K_UP ? -1
                       : key == K_PGDN ? capacity : -capacity;
        /* Focus the current page's first row on the first arrow press. */
        if (choice < 0 && (key == K_DOWN || key == K_UP))
            distance = 0;
        files_focus(from + distance, capacity);
    } else if (choice >= 0) {
        if (key == 10)
            request(LOAD_DOC, choice);
        else if (key == K_DEL)
            request(REMOVE_DOC, choice);
    }
}
void app_key(int app, int key, int mods) {
    if(app==READER && !(mods & (CONTROL|ALT))) reader_key(key);
    if(app==TERM){
        if((mods&CONTROL) && key=='.')workspace_error();
        else terminal_key(key,mods);
    }
    if(app==NOTES)workspace_key(key,mods);
    if (app == CALC)
        calc_key(key);
    if (app == FILES)
        files_key(key, mods);
}

void debug_command(const char *command){
    if(!busy || running.phase!=RUN_READING || running.flags!=PROJECT_DEBUG)return;
    if(in_len){notify("Finish the pending command first");launch(TERM);return;}
    copy(input,command,LINE_LEN);
    cur=in_len=strlen(input);
    terminal_key(10,0);
    launch(TERM);
}
void calc_button(int i) {
    calc_key(i == 1 ? '~' : i == 2 ? 8 : ops[i][0]);
}
int app_tick(void) {
    int refresh = 0;
    if (os(SYS_CALC_STATE, &answer, 0) == 1) {
        if (answer.too_long)
            notify("Maximum 6 digits before decimal");
        refresh = win[CALC].shown;
    }
    int status=0;
    if (busy && os(busy >= 2 ? SYS_SCRIPT_OUT : SYS_RECEIVE, output, busy==2?&status:NULL) == 1) {
        workspace_pause(NULL);
        if(busy==2)workspace_result(output,status);
        if(displayed && live[displayed-1]=='\n' && displayed==strlen(output)+1)displayed--;
        if(displayed>strlen(output) || memcmp(live,output,displayed))displayed=0;
        if(output[displayed])push_line(output+displayed);
        cur=in_len=input[0]=0;
        if(busy>=2){
            copy(input,held_input,LINE_LEN);
            in_len=strlen(input);
            cur=clamp(held_position,0,in_len);
        }
        busy=0;displayed=0;has_frame=0;debug_prompt[0]=0;
        memset(&running,0,sizeof running);
        rescan();
        refresh=1;
    }else if(busy){
        int status=os(SYS_WINDOW_FETCH,frame,window_title);
        if(status>0){has_frame=status;refresh=1;}
        else if(status<0 && has_frame){has_frame=0;refresh=1;}
        RunStatus now;
        if(os(SYS_RUN_STATUS,&now,0)==1 && memcmp(&now,&running,sizeof now)){
            refresh|=now.phase!=running.phase || now.seconds!=running.seconds ||
                (now.phase==RUN_LOADING && now.percent/2!=running.percent/2);
            running=now;
            if(now.bytes>displayed && os(SYS_RUN_STATUS,&now,live)==1){
                unsigned end=now.bytes;
                if(now.flags==PROJECT_DEBUG && now.phase==RUN_READING && end<REPLY_LEN){
                    unsigned from=end;
                    while(from>displayed && live[from-1]!='\n')from--;
                    if((starts(live+from,"debug ") || starts(live+from,"inspect ")) &&
                       end-from<sizeof debug_prompt && end>=3 && !strcmp(live+end-3," > ")){
                        copy(debug_prompt,live+from,sizeof debug_prompt);
                        if(busy==2)workspace_pause(live);
                        end=from;
                    }
                }
                if(now.phase!=RUN_READING)
                    while(end>displayed && live[end-1]!='\n')end--;
                if(end>displayed){
                    char saved=live[end];
                    live[end]=0;
                    push_line(live+displayed);
                    live[end]=saved;
                    displayed=end;
                    refresh=1;
                }
                if(*debug_prompt)displayed=now.bytes;
            }
        }
    }
    if ((int)(system_info.ticks / HZ) != sample_tick) {
        sample_tick = system_info.ticks / HZ;
        memmove(samples, samples + 1, sizeof(int) * 59);
        samples[59] = system_info.cpu_busy;
        refresh |= win[MONITOR].shown || (win[SETTINGS].shown && system_tab);
    }
    return refresh;
}
