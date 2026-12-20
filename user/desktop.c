/* SPDX-License-Identifier: GPL-2.0-only */
#include "appearance.h"
Info system_info;
Window win[APPS];
int dark, scene, high_contrast, modal, mouse_x, mouse_y;
Theme ui;
static void select_theme(void) {
    ui = appearance_colors[high_contrast][dark];
}
const char *titles[APPS] = {"Welcome",    "Files",   "Code",   "Terminal",
                            "Calculator", "Monitor", "Settings", "Reader"};
static const char *months[] = {"",        "January",  "February", "March",  "April",
                               "May",     "June",     "July",     "August", "September",
                               "October", "November", "December"};
static int order[APPS], visible, menu, cal, drag = -1, grab_x, grab_y, buttons;
static int deferred, detail, selected;
static char query[24];
enum { SEARCH_ALL, SEARCH_APPS, SEARCH_FILES, SEARCH_ACTIONS, SEARCH_COUNT };
static int scope;
static const char *scope_names[] = {"All", "Apps", "Files", "Actions"};
static int saved_order[APPS], saved_count;
static int snap_preview, refresh = 1;
enum { FREE, MAXIMIZED, LEFT_HALF, RIGHT_HALF };
static int tileable(int app) {
    return app >= 0 && app != WELCOME && app != CALC;
}
static Rect tile_rect(int mode) {
    int half = (W - 28) / 2;
    if (mode == MAXIMIZED)
        return box(9, 48, W - 18, H - 148);
    return box(mode == LEFT_HALF ? 9 : W - half - 9, 48, half, H - 148);
}
static void arrange(int app, int mode) {
    if (!tileable(app))
        return;
    Window *w = win + app;
    if (mode >= LEFT_HALF && W < 1024) {
        notify("Split view needs a wider screen");
        return;
    }
    if (mode == FREE) {
        if (w->large)
            w->bounds = w->normal;
    } else {
        if (!w->large)
            w->normal = w->bounds;
        w->bounds = tile_rect(mode);
    }
    w->large = mode;
    refresh = 1;
}

char banner[100];
uint64_t banner_until;
typedef struct {
    Rect area;
    int action, arg, app;
} Target;
static Target targets[256];
static int ntargets, drawing, hover = -1;
static int top(void) {
    return visible ? order[visible - 1] : -1;
}
static int find_target(void) {
    for (int i = ntargets - 1; i >= 0; i--)
        if (inside(targets[i].area, mouse_x, mouse_y))
            return i;
    return -1;
}
int hit(Rect r, int code, int arg) {
    if (ntargets < 256)
        targets[ntargets++] = (Target){r, code, arg, drawing};
    if (modal && drawing != -3)
        return 0;
    if ((menu || cal) && drawing >= 0)
        return 0;
    return (drawing < 0 || drawing == top()) && inside(r, mouse_x, mouse_y);
}
void notify(const char *s) {
    copy(banner, s, sizeof banner);
    banner_until = system_info.ticks + 225;
    refresh = 1;
}
void hide_dialog(void) {
    modal = NORMAL;
    refresh = 1;
}
static void remove_visible(int app) {
    if (!win[app].shown)
        return;
    int i = 0;
    while (i < visible && order[i] != app)
        i++;
    if (i < visible) {
        visible--;
        for (; i < visible; i++)
            order[i] = order[i + 1];
    }
    win[app].shown = 0;
    refresh = 1;
}
static void fit_settings(void) {
    Window *settings = &win[SETTINGS];
    Rect *free = settings->large ? &settings->normal : &settings->bounds;
    free->h = min(system_tab ? 504 : 380, H - 146);
    free->y = clamp(free->y, 49, H - free->h - 94);
}
void launch(int app) {
    if (app < 0 || app >= APPS)
        return;
    menu = cal = saved_count = 0;
    remove_visible(app);
    win[app].shown = win[app].opened = 1;
    order[visible++] = app;
    if (app == FILES)
        rescan();
    if (app == SETTINGS)
        fit_settings();
    refresh = 1;
}
static void show_menu(void) {
    rescan();
    menu = !menu;
    scope = SEARCH_ALL;
    cal = 0;
    selected = 0;
    query[0] = 0;
    refresh = 1;
}
void request(int code, int arg) {
    if (code == LOAD_DOC || code == REMOVE_DOC || code == RENAME_DOC || code == DUPLICATE_FILE) {
        if (arg < 0 || arg >= files_count)
            return;
        copy(pending_name, directory[arg].name, MAX_NAME);
    }
    if ((modified || (other_dirty && (code == RESTART || code == POWER_OFF))) &&
        (code == PY_EXAMPLE || code == NEW_DOC || code == LOAD_DOC ||
         (code == CLOSE && arg == NOTES) || code == POWER_OFF || code == RESTART)) {
        modal = LOSING;
        deferred = code;
        detail = arg;
        menu = cal = 0;
        refresh = 1;
        return;
    }
    run_action(code, arg);
}
void run_action(int code, int arg) {
    refresh = 1;
    if (code != START_MENU && code != SHOW_TIME && code != IGNORE)
        menu = cal = 0;
    switch (code) {
    case START_MENU:
        show_menu();
        break;
    case SHOW_TIME:
        menu = 0;
        cal = !cal;
        break;
    case FOCUS:
    case LAUNCH:
        launch(arg);
        break;
    case DOCK:
        if (arg == top())
            remove_visible(arg);
        else
            launch(arg);
        break;
    case READER_SHORTCUT:
        launch(READER);
        reader_action(0);
        reader_key(arg);
        break;
    case READER_PAGE:
        reader_action(arg);
        break;
    case CLOSE:
        if (arg == READER) reader_action(0);
        if (arg == NOTES)
            close_editor();
        remove_visible(arg);
        win[arg].opened = 0;
        break;
    case MINIMIZE:
        remove_visible(arg);
        break;
    case EXPAND:
        arrange(arg, win[arg].large ? FREE : MAXIMIZED);
        break;
    case TOGGLE_DESKTOP:
        if (visible) {
            saved_count = visible;
            for (int i = 0; i < visible; i++) {
                saved_order[i] = order[i];
                win[order[i]].shown = 0;
            }
            visible = 0;
        } else {
            for (int i = 0; i < saved_count; i++) {
                order[i] = saved_order[i];
                win[order[i]].shown = 1;
            }
            visible = saved_count;
            saved_count = 0;
        }
        break;
    case DRAG:
        if (win[arg].large) {
            int frac = (mouse_x - win[arg].bounds.x) * 100 / win[arg].bounds.w;
            arrange(arg, FREE);
            Rect *r = &win[arg].bounds;
            r->x = clamp(mouse_x - r->w * frac / 100, 0, W - r->w);
            r->y = clamp(mouse_y - 22, 40, H - r->h - 91);
        }
        drag = arg;
        grab_x = mouse_x - win[arg].bounds.x;
        grab_y = mouse_y - win[arg].bounds.y;
        break;
    case RUN_CODE:
        if (W >= 1024) {
            arrange(NOTES, LEFT_HALF);
            arrange(TERM, RIGHT_HALF);
        }
        run_notes();
        break;
    case EXEC_APP:
        launch_installed(arg);break;
    case WINDOW_CLICK:
        window_click();break;
    case STOP_CODE:
        os(SYS_SCRIPT_STOP,0,0);
        break;
    case CODE_OPTIONS:
    case PROJECT_ACTION:
    case SEARCH_FIELD:
    case CHOOSE_OPTION:
    case SCROLL_CODE:
    case FIND_NEXT:
    case FIND_PREV:
    case REPLACE_ONE:
    case REPLACE_ALL:
    case CLOSE_PANEL:
    case GO_ERROR:
    case ADD_TAB:
    case SWITCH_TAB:
    case DUPLICATE_FILE:
    case RESTORE_FILE:
    case PY_EXAMPLE:
    case LOAD_DOC:
    case NEW_DOC:
    case SAVE_COPY:
    case SAVE_DOC:
    case EDIT:
    case SCROLL:
        edit_action(code, arg);
        break;
    case RENAME_DOC:
        copy(draft_name, pending_name, MAX_NAME);
        select_name = 1;
        modal = RENAMING;
        break;
    case STATUS_TAB:
        system_tab = arg;
        launch(SETTINGS);
        break;
    case REMOVE_DOC:
        modal = DELETING;
        break;
    case JOURNAL_TOGGLE:
        if(system_info.store==STORED && system_info.home_version==2)modal=CHANGE_RECOVERY;
        else notify("Draft recovery needs a writable 8 MiB Home disk.");
        break;
    case RECOVERY_DISCARD:
        modal=ERASE_DRAFTS;
        break;
    case CONFIRM:
        if(modal==RECOVERY){
            hide_dialog();recover_drafts(1);
        }else if(modal==ERASE_DRAFTS){
            hide_dialog();erase_drafts();
        }else if(modal==CHANGE_RECOVERY){
            hide_dialog();recovery_toggle(!system_info.journal_enabled);
        }else if (modal == LOSING) {
            hide_dialog();
            run_action(deferred, detail);
        } else
            edit_action(code, arg);
        break;
    case CANCEL:
        if(modal==ERASE_DRAFTS){modal=RECOVERY;break;}
        hide_dialog();
        break;
    case POWER:
        modal = POWER_MENU;
        break;
    case RESTART:
    case POWER_OFF:
        hide_dialog();
        erase_drafts();
        os(SYS_POWER, code == RESTART ? 1 : 2, 0);
        notify("Close the virtual machine to finish.");
        break;
    case CALC_KEY:
        calc_button(arg);
        break;
    case CONTRAST:
        high_contrast = !!arg;
        select_theme();
        break;
    case PALETTE:
    case LIGHTDARK: {
        int reset = code == PALETTE && arg < 0;
        int next_scene = code == PALETTE ? clamp(arg, 0, 2) : scene;
        dark = reset ? 0 : code == LIGHTDARK ? !!arg : dark;
        if (reset)
            high_contrast = 0;
        select_theme();
        if (os(SYS_THEME, next_scene, dark) < 0)
            notify("Appearance could not be saved to disk");
        if (scene != next_scene) {
            scene = next_scene;
            landscape(scene);
        }
        break;
    }
    case NAMEBOX:
        select_name = 0;
        break;
    }
}
void button(Rect r, const char *label, int action, int arg, int primary) {
    int hot = hit(r, action, arg);
    Color color = primary == 2 ? 0xd23b45 : ui.accent;
    if (primary)
        roundbox(r, 9, hot ? mix(color, 0x091934, 38) : color, 255);
    else {
        roundbox(r, 9, ui.border, 255);
        roundbox(box(r.x + 1, r.y + 1, r.w - 2, r.h - 2), 8, hot ? ui.hover : ui.card, 255);
    }
    centered(r.x + r.w / 2, r.y + (r.h - 10) / 2, BOLD, primary == 1 && dark ? 0x112721 : primary ? 0xffffff : ui.ink, label);
}
void row_line(int x, int y, int w) {
    fill(box(x, y, w, 1), ui.border);
}
void subheading(int x, int y, const char *s) {
    text(x, y, LABEL, ui.ink, s);
}
void info_line(int x, int y, int w, const char *name, const char *value) {
    text(x, y, BODY, ui.muted, name);
    right(x + w, y, BOLD, ui.ink, value);
    row_line(x, y + 22, w);
}
void keycap(int right_x, int y, const char *s) {
    int w = width(SMALL, s) + 17;
    roundbox(box(right_x - w, y, w, 24), 6, ui.bg, 255);
    centered(right_x - w / 2, y + 7, SMALL, ui.muted, s);
}
static void window(int app) {
    drawing = app;
    Rect r = win[app].bounds;
    int x = r.x, y = r.y, w = r.w;
    int active = top() == app;
    shadow(r, 16, active ? 30 : 17);
    roundbox(r, 16, active ? (dark ? 0x57746d : 0xfafbf7) : ui.border, 255);
    roundbox(box(x + 1, y + 1, w - 2, r.h - 2), 15, ui.bg, 255);
    hit(r, FOCUS, app);
    hit(box(x, y, w, 44), DRAG, app);
    icon(app, x + 15, y + 12, 20);
    text(x + 44, y + 17, BOLD, active ? ui.ink : ui.muted, titles[app]);
    if(app==NOTES)workspace_tabs(r);
    int end = x + w - 27;
    for (int i = 0; i < 3; i++) {
        if (i == 1 && (app == WELCOME || app == CALC))
            continue;
        int offset = (app == WELCOME || app == CALC) && i == 2 ? 1 : i;
        int a = end - offset * 34, b = y + 22;
        int hover = hit(box(a - 15, b - 15, 30, 30),
                        i == 0   ? CLOSE
                        : i == 1 ? EXPAND
                                 : MINIMIZE,
                        app);
        Color c = ui.muted;
        if (hover) {
            roundbox(box(a - 15, b - 15, 30, 30), 8, i == 0 ? 0xe3444c : ui.hover, 255);
            c = i == 0 ? 0xffffff : ui.ink;
        }
        if (i == 0) {
            line(a - 4, b - 4, a + 4, b + 4, 2, c);
            line(a - 4, b + 4, a + 4, b - 4, 2, c);
        } else if (i == 1) {
            if (win[app].large) {
                roundbox(box(a - 3, b - 6, 10, 10), 2, c, 255);
                roundbox(box(a - 2, b - 5, 8, 8), 1, hover ? ui.hover : ui.bg, 255);
            }
            roundbox(box(a - 5, b - 5 + !!win[app].large * 2, 11, 10), 2, c, 255);
            roundbox(box(a - 4, b - 4 + !!win[app].large * 2, 9, 8), 1, hover ? ui.hover : ui.bg,
                     255);
        } else
            fill(box(a - 5, b, 11, 2), c);
    }
    row_line(x + 1, y + 43, w - 2);
    Rect body = box(x + 1, y + 44, w - 2, r.h - 45);
    clip = body;
    render_app(app, body);
    clip = box(0, 0, W, H);
    drawing = -1;
}
static void power_icon(int x, int y, Color c) {
    const int dx[] = {-4, -7, -8, -7, -4, 0, 4, 7, 8, 7, 4},
              dy[] = {-7, -4, 0, 4, 7, 8, 7, 4, 0, -4, -7};
    for (int i = 1; i < 11; i++)
        line(x + dx[i - 1], y + dy[i - 1], x + dx[i], y + dy[i], 2, c);
    line(x, y - 9, x, y, 2, c);
}
static void topbar(void) {
    drawing = -1;
    fill(box(0, 0, W, 40), 0x102024);
    roundbox(box(0, 39, W, 1), 0, 0xffffff, 23);
    if (hit(box(9, 4, 102, 32), START_MENU, 0) || menu)
        roundbox(box(9, 4, 102, 32), 8, 0xffffff, 40);
    symbol(29, 20, 11, high_contrast ? 0xffffff : 0x97e6c6);
    text(50, 14, LABEL, 0xffffff, "Aster");
    roundbox(box(113, 12, 1, 16), 0, 0xffffff, 67);
    text(132, 15, BOLD, 0xe4edff, top() < 0 ? "Desktop" : titles[top()]);
    int sx = W - 320;
    Rect status = box(sx - 10, 5, 89, 30);
    int hot = hit(status, STATUS_TAB, 1);
    roundbox(status, 15, 0xffffff, hot ? 62 : 25);
    disk(sx + 5, 20, 3,
         system_info.store == STORED      ? 0x82e8ca
         : system_info.store == READ_FAIL ? 0xff9999
                                          : 0xffd08b);
    text(sx + 15, 15, SMALL, 0xf0f6ff,
         system_info.store == STORED      ? "Home"
         : system_info.store == READ_FAIL ? "Disk error"
         : system_info.uefi               ? "Live USB"
                                          : "Live CD");
    Date d = system_info.date;
    char tm[60], abbr[4];
    copy(abbr, months[clamp(d.month, 1, 12)], 4);
    fmt(tm, sizeof tm, "%s %d     %d:%02d %s", abbr, d.day, (d.hour + 11) % 12 + 1, d.minute,
        d.hour >= 12 ? "PM" : "AM");
    int len = width(BOLD, tm);
    if (hit(box(W - 71 - len, 4, len + 18, 32), SHOW_TIME, 0) || cal)
        roundbox(box(W - 71 - len, 4, len + 18, 32), 8, 0xffffff, 40);
    right(W - 62, 15, BOLD, 0xffffff, tm);
    roundbox(box(W - 48, 12, 1, 16), 0, 0xffffff, 62);
    if (hit(box(W - 41, 4, 33, 32), POWER, 0))
        roundbox(box(W - 41, 4, 33, 32), 8, 0xffffff, 48);
    power_icon(W - 25, 20, 0xffffff);
}
static void dock(void) {
    int bw = 412, x = (W - bw) / 2, y = H - 84;
    Rect r = box(x, y, bw, 68);
    shadow(r, 22, 30);
    roundbox(r, 22, 0xffffff, 85);
    roundbox(box(x + 1, y + 1, bw - 2, 66), 21, 0x0b191e, high_contrast ? 255 : 231);
    hit(r, IGNORE, 0);
    roundbox(box(x + 69, y + 14, 1, 40), 0, 0xffffff, 65);
    for (int app = 0; app < READER; app++) {
        int ix = x + 14 + app * 55 + (app ? 11 : 0);
        Rect area = box(ix - 5, y + 4, 52, 60);
        int over = hit(area, app ? DOCK : START_MENU, app);
        if (app && app == top())
            roundbox(box(ix - 5, y + 6, 52, 53), 14, 0x90ffd1, 44);
        if (over || (!app && menu))
            roundbox(box(ix - 5, y + 6, 52, 53), 14, 0xffffff, 33);
        icon(app, ix, y + 11, 42);
        if (app && win[app].opened) {
            int mark = app == top() ? 20 : 6;
            roundbox(box(ix + 21 - mark/2, y + 59, mark, 3), 1,
                     app == top() ? 0x92ffd2 : 0xd1dfd9, 255);
        }
        if (over && !menu && !modal && drag < 0) {
            const char *name = app ? titles[app] : "Apps";
            int w = width(BOLD, name) + 24;
            roundbox(box(ix + 21 - w / 2, y - 40, w, 30), 10, 0x0b1932, 230);
            centered(ix + 21, y - 30, BOLD, 0xffffff, name);
        }
    }
}
static int matches(const char *name) {
    if (!query[0])
        return 1;
    for (; *name; name++) {
        int j = 0;
        while (query[j] && name[j] && ((name[j] | 32) == (query[j] | 32)))
            j++;
        if (!query[j])
            return 1;
    }
    return 0;
}
enum {
    MEDIA_ACTION=APPS+MAX_FILES+3, WEB_ACTION,
    PROGRAM_START, LOCAL_START=PROGRAM_START+PROGRAM_LIMIT
};
static int candidates(int *ids) {
    int n = 0;
    int apps = scope == SEARCH_ALL || scope == SEARCH_APPS;
    for (int i = 0; apps && i < APPS; i++)
        if (matches(titles[i]) || (i==NOTES && (matches("Notes") || matches("Aster Code editor"))))
            ids[n++] = i;
    if (scope == SEARCH_FILES || (scope == SEARCH_ALL && query[0])) {
        for (int i = 0; i < files_count; i++)
            if (matches(directory[i].name))
                ids[n++] = APPS + i;
    }
    if (scope == SEARCH_ACTIONS || (scope == SEARCH_ALL && query[0])) {
        if (matches("Python example"))
            ids[n++] = APPS + MAX_FILES + 2;
        if (matches("System status"))
            ids[n++] = APPS + MAX_FILES;
        if (matches("Show desktop"))
            ids[n++] = APPS + MAX_FILES + 1;
        if (matches("Media library") || matches("Photos images videos"))
            ids[n++] = MEDIA_ACTION;
        if (matches("Web pages"))
            ids[n++] = WEB_ACTION;
    }
    if (!apps) return n;
    for(int i=0;i<installed_count;i++)
        if(!query[0] || matches(installed[i].name) || matches(installed[i].title))
            ids[n++]=PROGRAM_START+i;
    for(int i=0;i<local_count;i++)
        if(!query[0] || matches(local_apps[i].name))ids[n++]=LOCAL_START+i;
    return n;
}
static void choose(int id) {
    if(id>=PROGRAM_START)request(EXEC_APP,id-PROGRAM_START);
    else if (id == MEDIA_ACTION || id == WEB_ACTION)
        request(READER_SHORTCUT, id == MEDIA_ACTION ? 'm' : 'w');
    else if (id == APPS + MAX_FILES + 2)
        request(PY_EXAMPLE, 0);
    else if (id == APPS + MAX_FILES)
        request(STATUS_TAB, 1);
    else if (id == APPS + MAX_FILES + 1)
        request(TOGGLE_DESKTOP, 0);
    else if (id >= APPS)
        request(LOAD_DOC, id - APPS);
    else
        request(LAUNCH, id);
}
static void launcher(void) {
    drawing = -2;
    int ids[LOCAL_START + BUILD_LIMIT], n = candidates(ids);
    int w = 452, h = 458 - 43 * (7 - clamp(n, 3, 7)), x = (W - w) / 2, y = H - 97 - h;
    Rect r = box(x, y, w, h);
    shadow(r, 21, 48);
    roundbox(r, 21, ui.border, 255);
    roundbox(box(x + 1, y + 1, w - 2, h - 2), 20, ui.bg, 255);
    hit(r, IGNORE, 0);
    roundbox(box(x + 17, y + 17, w - 34, 48), 13, ui.accent, 255);
    roundbox(box(x + 19, y + 19, w - 38, 44), 11, ui.card, 255);
    roundbox(box(x + 33, y + 32, 15, 15), 7, ui.muted, 255);
    disk(x + 40, y + 39, 5, ui.card);
    line(x + 46, y + 44, x + 51, y + 49, 2, ui.muted);
    const char *q = query;
    while (*q && width(BODY, q) > w - 154)
        q++;
    text(x + 65, y + 35, BODY, query[0] ? ui.ink : ui.muted,
         query[0] ? q : scope == SEARCH_FILES ? "Search Home files" :
         scope == SEARCH_ACTIONS ? "Search actions" : scope == SEARCH_APPS ?
         "Search applications" : "Find apps, files and actions");
    int qwidth = query[0] ? width(BODY, q) : 0;
    fill(box(x + 62 + qwidth + (qwidth ? 4 : 0), y + 31, 2, 20), ui.accent);
    keycap(x + w - 30, y + 29, "Esc");
    if (selected >= n)
        selected = 0;
    int first = clamp(selected - 6, 0, max(0, n - 7));
    char count[50];
    fmt(count, sizeof count, "%s   /   %d of %d", scope_names[scope], n ? selected+1 : 0, n);
    right(x+w-28, y+83, SMALL, ui.muted, "Tab   Change filter");
    text(x + 27, y + 83, BOLD, ui.muted, count);
    if (!n) {
        centered(W / 2, y + 140, HEADING, ui.ink, "No matches");
        centered(W / 2, y + 176, BODY, ui.muted, "Try part of an app or document name.");
    }
    for (int i = first; i < min(n, first + 7); i++) {
        int id = ids[i], yy = y + 105 + (i - first) * 43;
        int file = id >= APPS && id < APPS + MAX_FILES;
        int external=id>=PROGRAM_START;
        int action = id >= APPS + MAX_FILES;
        int example = id == APPS + MAX_FILES + 2;
        int reader = id == MEDIA_ACTION || id == WEB_ACTION;
        int a = reader ? READER : external ? TERM : example ? TERM : action ? SETTINGS : file ? NOTES : id;
        Rect row = box(x + 16, yy, w - 32, 41);
        int over = hit(row,
                       reader ? READER_SHORTCUT : external ? EXEC_APP : example  ? PY_EXAMPLE
                       : action ? (id == APPS + MAX_FILES ? STATUS_TAB : TOGGLE_DESKTOP)
                       : file   ? LOAD_DOC
                                : LAUNCH,
                       reader ? (id == MEDIA_ACTION ? 'm' : 'w') : external ? id-PROGRAM_START : action ? 1
                       : file ? id - APPS
                              : id);
        if (selected == i || over)
            roundbox(row, 11, selected == i ? ui.gentle : ui.hover, 255);
        if (selected == i)
            roundbox(box(x + 17, yy + 10, 3, 21), 1, ui.accent, 255);
        icon(a, x + 31, yy + 7, 27);
        const char *title = reader ? (id == MEDIA_ACTION ? "Media library" : "Web pages") :
                            id>=LOCAL_START?local_apps[id-LOCAL_START].name:external ? installed[id-PROGRAM_START].title : example  ? "Python example"
                            : action ? (id == APPS + MAX_FILES ? "System status" : "Show desktop")
                            : file   ? directory[id - APPS].name
                                     : titles[a];
        char visible_name[52];copy(visible_name,title,sizeof visible_name);
        int len=strlen(visible_name);
        while(len && width(BOLD,visible_name)>w-221)visible_name[--len]=0;
        text(x + 72, yy + 15, BOLD, ui.ink, visible_name);
        char hotkey[24];
        if(id>=LOCAL_START)copy(hotkey,"Local build",sizeof hotkey);
        else if(external)copy(hotkey,installed[id-PROGRAM_START].capabilities?"Signed window":"Signed console",sizeof hotkey);
        else if (reader)
            copy(hotkey, "Reader", sizeof hotkey);
        else if (example)
            copy(hotkey, "Ctrl + Shift + N", sizeof hotkey);
        else if (file)
            copy(hotkey, "Document", sizeof hotkey);
        else
            fmt(hotkey, sizeof hotkey, "F%d",
                action ? (id == APPS + MAX_FILES ? 11 : 9) : (a ? a + 1 : 8));
        if(!external && !example && !action && !file && (a==READER || a==WELCOME))copy(hotkey,"Open",sizeof hotkey);
        right(x + w - 31, yy + 15, SMALL, ui.muted, hotkey);
    }
    row_line(x + 22, y + h - 45, w - 44);
    text(x + 27, y + h - 27, SMALL, ui.muted, "Enter   Open      Ctrl+U   Clear");
    Rect b = box(x + w - 176, y + h - 40, 158, 34);
    if (hit(b, TOGGLE_DESKTOP, 0))
        roundbox(b, 9, ui.hover, 255);
    right(x + w - 28, y + h - 27, BOLD, dark ? 0x9ec8ff : ui.accent,
          saved_count ? "Restore windows   F9" : "Show desktop   F9");
    drawing = -1;
}
static void calendar(void) {
    drawing = -2;
    int x = W - 300, y = 49;
    Rect r = box(x, y, 284, 290);
    shadow(r, 17, 38);
    roundbox(r, 17, ui.card, 255);
    hit(r, IGNORE, 0);
    Date d = system_info.date;
    int m = clamp(d.month, 1, 12), yr = d.year - (m < 3);
    const int offsets[] = {0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4};
    int start = (yr + yr / 4 - yr / 100 + yr / 400 + offsets[m - 1] + 1) % 7;
    int days[] = {31, 28 + (d.year % 4 == 0 && (d.year % 100 != 0 || d.year % 400 == 0)),
                  31, 30,
                  31, 30,
                  31, 31,
                  30, 31,
                  30, 31};
    const char *days_short[] = {"Su", "Mo", "Tu", "We", "Th", "Fr", "Sa"};
    char buf[40];
    fmt(buf, sizeof buf, "%s %d", months[m], d.year);
    text(x + 23, y + 23, LABEL, ui.ink, buf);
    for (int i = 0; i < 7; i++)
        centered(x + 34 + i * 36, y + 61, SMALL, ui.muted, days_short[i]);
    for (int i = 0; i < days[m - 1]; i++) {
        int px = x + 34 + (i + start) % 7 * 36, py = y + 96 + (i + start) / 7 * 32;
        if (d.day == i + 1)
            disk(px, py + 5, 14, ui.accent);
        fmt(buf, sizeof buf, "%d", i + 1);
        centered(px, py, BOLD, i + 1 == d.day ? 0xffffff : ui.ink, buf);
    }
}
static void dialog(void) {
    drawing = -3;
    Rect screen = box(0, 0, W, H);
    hit(screen, IGNORE, 0);
    roundbox(screen, 0, 0x06132b, 117);
    int w = 420, h = (modal == NAMING || modal == RENAMING || modal==BUILD_NAMING) ? 213 : 176, x = (W - w) / 2,
        y = (H - h) / 2;
    Rect r = box(x, y, w, h);
    shadow(r, 17, 44);
    roundbox(r, 17, ui.bg, 255);
    if(modal==RECOVERY || modal==ERASE_DRAFTS || modal==CHANGE_RECOVERY){
        int restore=modal==RECOVERY;
        int erase=modal==ERASE_DRAFTS;
        int enable=!system_info.journal_enabled;
        const char *title=restore?"Recover drafts?":erase?"Discard recovery copies?":
            enable?"Turn on draft recovery?":"Turn off draft recovery?";
        const char *line1=restore?"Open separate copies without replacing saved files.":erase?
            "This will clear all recovery slots on your Home disk.":enable?
            "Unsaved text will go to the unencrypted Home disk.":
            "All recovery slots will be cleared from this disk.";
        const char *line2=restore?(system_info.journal_degraded?"A damaged copy was skipped.":"Esc opens them in the background."):
            erase?"Saved documents will stay intact.":enable?
            "Aster will save a copy after a pause in typing.":
            "Current drafts will stay in memory until you close them.";
        text(x+22,y+22,HEADING,ui.ink,title);
        text(x+22,y+62,SMALL,ui.ink,line1);
        text(x+22,y+84,SMALL,ui.muted,line2);
        button(box(x+114,y+h-56,132,35),restore?"Discard...":"Cancel",restore?RECOVERY_DISCARD:CANCEL,0,0);
        button(box(x+254,y+h-56,144,35),restore?"Open copies":erase?"Discard":enable?"Turn on":"Turn off",
               CONFIRM,0,restore||(!erase && enable)?1:2);
        return;
    }
    const char *heading = modal == RENAMING   ? "Rename document"
                          : modal == BUILD_NAMING ? "Build local program"
                          : modal == NAMING   ? "Save file"
                          : modal == DELETING ? "Delete this file?"
                          : modal == LOSING   ? "Discard unsaved changes?"
                                              : "Power";
    text(x + 24, y + 24, HEADING, ui.ink, heading);
    if ((modal == NAMING || modal == RENAMING || modal==BUILD_NAMING)) {
        text(x + 24, y + 65, BODY, ui.muted, modal==BUILD_NAMING?"New program name":"File name");
        Rect field = box(x + 24, y + 89, w - 48, 42);
        hit(field, NAMEBOX, 0);
        roundbox(field, 8, ui.accent, 255);
        roundbox(box(field.x + 2, field.y + 2, field.w - 4, 38), 7, ui.card, 255);
        int end = width(MONO, draft_name);
        if (select_name)
            roundbox(box(x + 35, y + 98, end + 4, 24), 3, ui.gentle, 255);
        text(x + 37, y + 105, MONO, ui.ink, draft_name);
        fill(box(x + 38 + end, y + 101, 2, 18), ui.accent);
    } else {
        const char *msg = modal == DELETING ? pending_name
                          : modal == LOSING
                              ? (other_dirty && (deferred == RESTART || deferred == POWER_OFF)
                                     ? "You have unsaved notes in another tab."
                                     : "Cancel to return to Code and save your work.")
                          : system_info.store == STORED ? "Saved files will stay on your Home disk."
                                                        : "Files in this session will be lost.";
        text(x + 24, y + 68, BODY, ui.muted, msg);
    }
    int by = y + h - 60;
    if (modal == POWER_MENU) {
        button(box(x + 24, by, 106, 37), "Cancel", CANCEL, 0, 0);
        button(box(x + 143, by, 115, 37), "Restart", RESTART, 0, 0);
        button(box(x + 270, by, 126, 37), "Shut down", POWER_OFF, 0, 2);
    } else {
        button(box(x + w - 245, by, 100, 37), "Cancel", CANCEL, 0, 0);
        button(box(x + w - 132, by, 108, 37),
               modal == RENAMING   ? "Rename"
               : modal == BUILD_NAMING ? "Build"
               : modal == NAMING   ? "Save"
               : modal == DELETING ? "Delete"
                                   : "Discard",
               CONFIRM, 0, (modal == NAMING || modal == RENAMING || modal==BUILD_NAMING) ? 1 : 2);
    }
}
enum { LOCK_UI_NONE, LOCK_UI_SET, LOCK_UI_REPEAT, LOCK_UI_PROMPT };
static int lock_ui;
static SessionSecret lock_input, lock_first;
static const char *lock_message;

static void wipe_secret(void *p,size_t n){
    volatile unsigned char *b=p;
    while(n--)*b++=0;
}
static void close_lock_ui(void){
    lock_ui=LOCK_UI_NONE;lock_message=0;
    wipe_secret(&lock_input,sizeof lock_input);wipe_secret(&lock_first,sizeof lock_first);
}
static void lock_key(int k,int mods){
    if(mods&(CONTROL|ALT))return;
    if(k==27 && lock_ui!=LOCK_UI_PROMPT){close_lock_ui();return;}
    if(k==8 && lock_input.length){lock_input.bytes[--lock_input.length]=0;return;}
    if(k>=32 && k<=126 && lock_input.length<SESSION_PASS_MAX){
        lock_input.bytes[lock_input.length++]=(char)k;
        lock_message=0;return;
    }
    if(k!=10)return;
    if(lock_ui!=LOCK_UI_PROMPT && lock_input.length<SESSION_PASS_MIN){
        lock_message="Use at least 12 characters.";return;
    }
    if(lock_ui==LOCK_UI_SET){
        lock_first=lock_input;
        wipe_secret(&lock_input,sizeof lock_input);
        lock_ui=LOCK_UI_REPEAT;lock_message=0;return;
    }
    if(lock_ui==LOCK_UI_REPEAT){
        int diff=lock_first.length!=lock_input.length;
        for(unsigned i=0;i<SESSION_PASS_MAX;i++)diff|=lock_input.bytes[i]^lock_first.bytes[i];
        long rc=diff?SESSION_WRONG:os(SYS_SESSION,SESSION_ENROLL,&lock_input);
        wipe_secret(&lock_input,sizeof lock_input);wipe_secret(&lock_first,sizeof lock_first);
        if(rc==0){
            lock_ui=LOCK_UI_PROMPT;lock_message=0;return;
        }
        lock_ui=LOCK_UI_SET;
        lock_message=diff?"Passphrases did not match. Start again.":
           rc==ERR_BUSY?"Wait for the current program to finish.":
           rc==ERR_FULL?"Not enough guest RAM to arm the lock.":
           rc==SESSION_NO_ENTROPY?"No secure random source. Lock not armed.":"Lock could not be armed.";
        return;
    }
    long rc=os(SYS_SESSION,SESSION_UNLOCK,&lock_input);
    wipe_secret(&lock_input,sizeof lock_input);
    if(rc==0){close_lock_ui();return;}
    lock_message=rc==SESSION_RETRY?"Wait before trying again.":"Passphrase not accepted.";
}
static void show_lock(void){
    const Color bg=0x152220, card=0x20332d, white=0xecf3ee, quiet=0xb3cec0;
    fill(box(0,0,W,H),bg);
    int w=min(486,W-44), h=265, x=(W-w)/2, y=(H-h)/2;
    roundbox(box(x,y,w,h),14,card,255);
    text(x+26,y+27,BOLD,quiet,"ASTER12  /  SESSION");
    text(x+26,y+60,HEADING,white,lock_ui==LOCK_UI_PROMPT?"Session locked":
         lock_ui==LOCK_UI_REPEAT?"Confirm passphrase":"Set a session passphrase");
    text(x+26,y+99,SMALL,quiet,lock_ui==LOCK_UI_PROMPT?"Unlock to return to the desktop.":
         lock_ui==LOCK_UI_REPEAT?"Type the same passphrase again.":"12 to 64 printable characters. This boot only.");
    fill(box(x+26,y+133,w-52,43),bg);
    char masked[25];
    unsigned n=min(24,lock_input.length);
    for(unsigned i=0;i<n;i++)masked[i]='*';
    masked[n]=0;
    text(x+39,y+146,MONO,white,n?masked:"Passphrase");
    if(lock_message)text(x+26,y+187,SMALL,0xf9c99e,lock_message);
    text(x+26,y+226,BOLD,quiet,lock_ui==LOCK_UI_PROMPT?"Enter  Unlock":"Enter  Continue     Esc  Cancel");
}

static void compose(void) {
    ntargets = 0;
    drawing = -1;
    if(lock_ui){
        show_lock();
        hover=-1;refresh=0;
        return;
    }
    memcpy(pixels, wall, W * H * 4);
    for (int i = 0; i < visible; i++)
        window(order[i]);
    if (snap_preview) {
        Rect p = tile_rect(snap_preview);
        roundbox(p, 16, 0x9bd8bf, 110);
        roundbox(box(p.x + 3, p.y + 3, p.w - 6, p.h - 6), 13, 0x224e44, 44);
    }
    topbar();
    dock();
    if (menu)
        launcher();
    if (cal)
        calendar();
    if (modal)
        dialog();
    if (banner[0]) {
        int w = width(BOLD, banner) + 36;
        roundbox(box((W - w) / 2, 54, w, 39), 13, 0x0a1931, 235);
        centered(W / 2, 68, BOLD, 0xffffff, banner);
    }
    hover = find_target();
    refresh = 0;
}
static void keys(int k, int mods) {
    refresh = 1;
    if(lock_ui){lock_key(k,mods);return;}
    if(k==K_F8 && !(mods&(CONTROL|ALT)) && !modal){
        long current_lock=os(SYS_SESSION,SESSION_STATUS,0);
        menu=cal=snap_preview=buttons=0;drag=-1;
        if(current_lock==SESSION_UNARMED)lock_ui=LOCK_UI_SET;
        else if(os(SYS_SESSION,SESSION_LOCK,0)==0)lock_ui=LOCK_UI_PROMPT;
        else notify("Wait for the current program to finish.");
        if(lock_ui)reader_action(0);
        return;
    }
    if (modal) {
        if (k == 27) {
            if(modal==RECOVERY){hide_dialog();recover_drafts(0);return;}
            if(modal==ERASE_DRAFTS){modal=RECOVERY;return;}
            hide_dialog();
            return;
        }
        if(modal==RECOVERY && (k|32)=='d'){modal=ERASE_DRAFTS;return;}
        if (k == 10 && modal != POWER_MENU) {
            run_action(CONFIRM, 0);
            return;
        }
        if (modal == POWER_MENU && (k == 'r' || k == 's')) {
            request(k == 'r' ? RESTART : POWER_OFF, 0);
            return;
        }
        if ((modal == NAMING || modal == RENAMING || modal==BUILD_NAMING)) {
            int n = strlen(draft_name);
            if (k == 8 || k == K_DEL) {
                if (select_name)
                    draft_name[0] = 0;
                else if (n)
                    draft_name[n - 1] = 0;
                select_name = 0;
            } else if (k >= 32 && k <= 126) {
                if (select_name) {
                    n = 0;
                    select_name = 0;
                }
                if (n < MAX_NAME - 1) {
                    draft_name[n] = k;
                    draft_name[n + 1] = 0;
                }
            }
        }
        return;
    }
    if (k == K_F11) {
        run_action(STATUS_TAB, 1);
        return;
    }
    if (k == K_F7 && !(mods & ALT)) {
        run_action(STATUS_TAB, 0);
        return;
    }
    if (k == K_F9) {
        run_action(TOGGLE_DESKTOP, 0);
        return;
    }
    if (k == K_F10 && tileable(top())) {
        run_action(EXPAND, top());
        return;
    }
    if ((mods & ALT) && tileable(top()) &&
        (k == K_LEFT || k == K_RIGHT || k == K_UP || k == K_DOWN)) {
        arrange(top(), k == K_LEFT    ? LEFT_HALF
                       : k == K_RIGHT ? RIGHT_HALF
                       : k == K_UP    ? MAXIMIZED
                                      : FREE);
        return;
    }
    if (k == K_F12) {
        request(POWER, 0);
        return;
    }
    if ((mods & CONTROL) && !(mods & ALT) && (k == 'k' || k == 'K')) {
        menu = 0;
        show_menu();
        return;
    }
    if (k == K_F1 || k == K_MENU) {
        show_menu();
        return;
    }
    if (k == 27 && (menu || cal)) {
        menu = cal = 0;
        return;
    }
    if (k >= K_F2 && k <= K_F8 && !(mods & ALT)) {
        launch(k == K_F8 ? 0 : k - K_F1);
        return;
    }
    if (menu) {
        int ids[LOCAL_START + BUILD_LIMIT], n = candidates(ids);
        if (n && k == 10) {
            choose(ids[selected % n]);
            return;
        }
        if (n && (k == K_UP || k == K_DOWN)) {
            selected = (selected + n + (k == K_DOWN ? 1 : -1)) % n;
            return;
        }
        if (k == 9) {
            scope = (scope + ((mods & SHIFT) ? SEARCH_COUNT-1 : 1)) % SEARCH_COUNT;
            selected = 0;
            return;
        }
        if (n && (k == K_HOME || k == K_END || k == K_PGUP || k == K_PGDN)) {
            selected = k == K_HOME ? 0 : k == K_END ? n-1 :
                       clamp(selected + (k == K_PGUP ? -7 : 7), 0, n-1);
            return;
        }
        if (mods & (CONTROL | ALT)) {
            if ((mods & CONTROL) && (k == 'u' || k == 'U')) {
                query[0] = 0;
                selected = 0;
            }
            return;
        }
        int i = strlen(query);
        if (k == 8 && i)
            query[i - 1] = 0;
        if (k >= 32 && k <= 126 && i < 23) {
            query[i] = k;
            query[i + 1] = 0;
        }
        selected = 0;
        return;
    }
    cal = 0;
    if ((mods & ALT) && k == 9 && visible) {
        launch(order[0]);
        return;
    }
    if ((mods & ALT) && k == K_F4 && visible) {
        request(CLOSE, top());
        return;
    }
    if ((mods & CONTROL) && ((k | 32) == 'n')) {
        request((mods & SHIFT) ? PY_EXAMPLE : NEW_DOC, 0);
        return;
    }
    if ((mods & CONTROL) && ((k | 32) == 's') && top() == NOTES) {
        request((mods & SHIFT) ? SAVE_COPY : SAVE_DOC, 0);
        return;
    }
    if (top() == SETTINGS) {
        if (k == 9 && !(mods & (CONTROL | ALT))) {
            run_action(STATUS_TAB, !system_tab);
            return;
        }
        if (!system_tab) {
            AppearanceCommand command = appearance_shortcut(k, mods, scene, high_contrast);
            if (command.action != NONE) {
                run_action(command.action, command.arg);
                return;
            }
        }
    }
    if (top() >= 0)
        app_key(top(), k, mods);
}
static void handle(Event e) {
    if (e.kind == KEYDOWN) {
        keys(e.key, e.mods);
        return;
    }
    if(lock_ui)return;
    mouse_x = e.x;
    mouse_y = e.y;
    int pressed = (e.buttons & 1) && !(buttons & 1);
    int right_click = (e.buttons & 2) && !(buttons & 2);
    buttons = e.buttons;
    if(!pressed && workspace_drag(!modal && top()==NOTES && (buttons&1))){
        refresh=1;
        return;
    }
    if (!(buttons & 1) && drag >= 0) {
        if (snap_preview)
            arrange(drag, snap_preview);
        snap_preview = 0;
        drag = -1;
        refresh = 1;
    }
    if (drag >= 0) {
        Rect *r = &win[drag].bounds;
        if (tileable(drag)) {
            snap_preview = mouse_y < 25       ? MAXIMIZED
                           : W < 1024         ? FREE
                           : mouse_x < 16     ? LEFT_HALF
                           : mouse_x > W - 16 ? RIGHT_HALF
                                              : FREE;
        }
        r->x = clamp(mouse_x - grab_x, 0, W - r->w);
        r->y = clamp(mouse_y - grab_y, 40, H - 91 - r->h);
        refresh = 1;
        return;
    }
    int idx = find_target();
    if (idx != hover) {
        refresh = 1;
        hover = idx;
    }
    if (right_click && !modal && idx < 0) {
        launch(SETTINGS);
        return;
    }
    if (!pressed)
        return;
    if (idx < 0) {
        menu = cal = 0;
        refresh = 1;
        return;
    }
    Target a = targets[idx];
    if ((menu || cal) && a.app >= 0) {
        menu = cal = 0;
        refresh = 1;
        return;
    }
    if (a.app >= 0 && a.app != top())
        launch(a.app);
    request(a.action, a.arg);
}
static void show_cursor(int full, int oldx, int oldy) {
    Color saved[24 * 16];
    int x = mouse_x, y = mouse_y, w = min(16, W - x), h = min(24, H - y);
    if (!full)
        update(box(oldx, oldy, min(16, W - oldx), min(24, H - oldy)));
    for (int j = 0; j < h; j++)
        memcpy(saved + j * 16, pixels + (y + j) * W + x, w * 4);
    cursor(x, y);
    update(full ? box(0, 0, W, H) : box(x, y, w, h));
    for (int j = 0; j < h; j++)
        memcpy(pixels + (y + j) * W + x, saved + j * 16, w * 4);
}
void _start(void) {
    info(&system_info);
    installed_count=clamp(os(SYS_PROGRAMS,installed,0),0,PROGRAM_LIMIT);
    W = system_info.w;
    H = system_info.h;
    clip = box(0, 0, W, H);
    scene = clamp(system_info.scene, 0, 2);
    dark = !!system_info.dark;
    select_theme();
    mouse_x = W / 2;
    mouse_y = H / 2;
    landscape(scene);
    const int widths[] = {428, 590, 650, 668, 332, 522, 544, 670};
    const int heights[] = {358, 456, 481, 429, 482, 503, 504, 518};
    for (int i = 0; i < APPS; i++) {
        int w = min(widths[i], W - 42), h = min(heights[i], H - 146);
        int x = i == 0 ? W * 9 / 100 : clamp((W - w) / 2 + (i - 3) * 28, 19, W - w - 19);
        int y = clamp((H - h) / 2 - 20 + (i % 3 - 1) * 13, 49, H - h - 94);
        win[i].bounds = box(x, y, w, h);
    }
    rescan();
    launch(WELCOME);
    if(system_info.draft_mask)modal=RECOVERY;
    else if(system_info.journal_degraded)notify("Damaged draft recovery data. Saved documents are separate.");
    compose();
    show_cursor(1, 0, 0);
    os(SYS_READY, 0, 0);
    for (;;) {
        Event e={0};
        int oldx = mouse_x, oldy = mouse_y, minute = system_info.date.minute;
        info(&system_info);
        if (!lock_ui && recovery_tick())refresh=1;
        int apps_changed=lock_ui?0:app_tick();
        int reader_changed=lock_ui?0:reader_tick();
        if (system_info.date.minute != minute || apps_changed || reader_changed)
            refresh = 1;
        if (banner[0] && banner_until <= system_info.ticks) {
            banner[0] = 0;
            refresh = 1;
        }
        for (int n = 0; n < 64 && os(SYS_POLL, &e, 0) == 1; n++) {
            int split=(e.kind==BUTTON || (e.kind==KEYDOWN && (e.key==10 || e.key>=K_F1)));
            handle(e);
            wipe_secret(&e,sizeof e);
            if(split)break;
        }
        if (refresh) {
            compose();
            show_cursor(1, oldx, oldy);
        } else if (mouse_x != oldx || mouse_y != oldy)
            show_cursor(0, oldx, oldy);
        wait_ticks(1);
    }
}
