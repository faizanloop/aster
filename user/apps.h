/* SPDX-License-Identifier: GPL-2.0-only */
#pragma once
#include "ui.h"
typedef struct {
    Rect bounds, normal;
    int shown, large, opened;
} Window;
enum { CODE_TABS=JOURNAL_SLOTS };
enum Action {
    NONE,
    FOCUS,
    DRAG,
    CLOSE,
    MINIMIZE,
    EXPAND,
    START_MENU,
    SHOW_TIME,
    POWER,
    LAUNCH,
    DOCK,
    NEW_DOC,
    LOAD_DOC,
    SAVE_DOC,
    PY_EXAMPLE,
    RUN_CODE,
    STOP_CODE,
    CODE_OPTIONS,
    PROJECT_ACTION,
    SEARCH_FIELD,
    CHOOSE_OPTION,
    SCROLL_CODE,
    FIND_NEXT,
    FIND_PREV,
    REPLACE_ONE,
    REPLACE_ALL,
    CLOSE_PANEL,
    GO_ERROR,
    ADD_TAB,
    EXEC_APP,
    WINDOW_CLICK,
    RESTORE_FILE,
    DUPLICATE_FILE,
    JOURNAL_TOGGLE,
    RECOVERY_DISCARD,
    SWITCH_TAB,
    REMOVE_DOC,
    EDIT,
    SCROLL,
    CALC_KEY,
    PALETTE,
    LIGHTDARK,
    CONTRAST,
    CONFIRM,
    CANCEL,
    POWER_OFF,
    RESTART,
    ACCEPT_LOSS,
    NAMEBOX,
    RENAME_DOC,
    SAVE_COPY,
    STATUS_TAB,
    TOGGLE_DESKTOP,
    READER_SHORTCUT,
    READER_PAGE,
    IGNORE
};
enum Modal { NORMAL, NAMING, RENAMING, DELETING, LOSING, POWER_MENU, RECOVERY, ERASE_DRAFTS, CHANGE_RECOVERY, BUILD_NAMING };
typedef struct {
    Color bg, card, ink, muted, border, hover, accent, gentle;
} Theme;
extern Theme ui;
extern int system_tab, tab_index, other_dirty;
extern int dark, scene, high_contrast, modal, mouse_x, mouse_y;
extern Window win[APPS];
extern const char *titles[APPS];
extern FileInfo directory[MAX_FILES];
extern int files_count;
extern char filename[MAX_NAME], draft_name[MAX_NAME], pending_name[MAX_NAME];
extern int modified, select_name;
extern char banner[100];
extern uint64_t banner_until;
void notify(const char *s);
void rescan(void);
void request(int action, int argument);
void run_action(int action, int arg);
void hide_dialog(void);
void launch(int app);
void render_app(int app, Rect b);
void app_key(int app, int key, int mods);
int app_tick(void);
void edit_action(int code, int arg);
int hit(Rect r, int action, int arg);
void button(Rect r, const char *label, int action, int arg, int primary);
void keycap(int right, int y, const char *s);
void subheading(int x, int y, const char *s);
void row_line(int x, int y, int w);
void info_line(int x, int y, int w, const char *name, const char *value);
void calc_button(int);
void close_editor(void);
void recover_drafts(int);
void erase_drafts(void);
int recovery_tick(void);
void recovery_toggle(int);
void run_notes(void);
extern int first_file,choice;
extern int undo_count;
void workspace_tabs(Rect);
void workspace_key(int,int);
void workspace_view(Rect);
void workspace_result(const char *,int);
void workspace_error(void);
void workspace_pause(const char *);
void debug_command(const char *);
int workspace_drag(int);
int terminal_busy(void);
int terminal_execute(const char *,int,const char *,const RunRequest *);
extern ProgramInfo installed[PROGRAM_LIMIT];
extern int installed_count;
extern BuildInfo local_apps[BUILD_LIMIT];
extern int local_count;
void launch_installed(int);
void window_click(void);

void reader_view(Rect);
void reader_action(int);
void reader_key(int);
int reader_tick(void);
