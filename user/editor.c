/* SPDX-License-Identifier: GPL-2.0-only */
#include "api.h"
/* Aster's edit service only sees the current document. Operations that
   replace a whole selection, paste or reindent multiple lines are atomic.
   Undo data is bounded in bytes as well as in number of gestures. */
static NoteView doc;
static union {
    NoteView initial;
    char text[FILE_LEN];
} payload;
typedef struct {
    int at, removed, added, before, after, bytes;
} Change;
enum { STEPS = 1024, CAPACITY = 4 * FILE_LEN };
static Change history[STEPS];
static char arena[CAPACITY];
static int used, cursor, filled;

static void apply(Change c, int forward) {
    int take = forward ? c.removed : c.added;
    int put = forward ? c.added : c.removed;
    const char *part = arena + c.bytes + (forward ? c.removed : 0);
    memmove(doc.text + c.at + put, doc.text + c.at + take, doc.length - c.at - take + 1);
    if (put)
        memcpy(doc.text + c.at, part, put);
    doc.length += put - take;
    doc.pos = forward ? c.after : c.before;
}

static void record(int start, int end, const char *s, int n, int before, int after) {
    int removed = end - start;
    if (start < 0 || end < start || end > doc.length || n < 0 ||
        n >= FILE_LEN || doc.length - removed + n >= FILE_LEN)
        return;
    if (!removed && !n)
        return;
    if (cursor < used)
        filled = history[cursor].bytes;
    used = cursor;
    int count = removed + n;
    int discard = 0;
    /* Reclaim a block of entries together to avoid shifting the entire
       history on every keystroke after the first thousand edits. */
    while (discard < used && (filled - history[discard].bytes + count > CAPACITY ||
                              (used == STEPS && discard < STEPS / 4)))
        discard++;
    if (discard) {
        int skip = discard == used ? filled : history[discard].bytes;
        filled -= skip;
        memmove(arena, arena + skip, filled);
        used -= discard;
        cursor = used;
        memmove(history, history + discard, used * sizeof(Change));
        for (int i = 0; i < used; i++)
            history[i].bytes -= skip;
    }
    Change c = {start, removed, n, before, after, filled};
    memcpy(arena + filled, doc.text + start, removed);
    if (n)
        memcpy(arena + filled + removed, s, n);
    filled += count;
    history[cursor++] = c;
    used = cursor;
    apply(c, 1);
}

static void edit(NoteCommand c) {
    int pos = doc.pos = c.pos;
    if (c.op == NOTE_INIT) {
        /* Only resume the undo log if the desktop still has precisely our
           acknowledged text. Replacing the buffer invalidates all offsets. */
        if(doc.length!=payload.initial.length || memcmp(doc.text,payload.initial.text,doc.length))
            used=cursor=filled=0;
        memcpy(&doc, &payload.initial, offsetof(NoteView,text)+payload.initial.length+1);
    } else if (c.op == NOTE_UNDO && cursor)
        apply(history[--cursor], 0);
    else if (c.op == NOTE_REDO && cursor < used)
        apply(history[cursor++], 1);
    else if (c.op == NOTE_REPLACE)
        record(pos, c.end, payload.text, c.size, c.before, c.after);
    else if (c.op == NOTE_INSERT) {
        char ch = c.ch;
        record(pos, pos, &ch, 1, pos, pos + 1);
    } else if ((c.op == NOTE_BACK && pos > 0) || (c.op == NOTE_DELETE && pos < doc.length)) {
        int i = pos - (c.op == NOTE_BACK);
        record(i, i + 1, NULL, 0, pos, i);
    } else if (c.op == NOTE_CHECK) {
        /* An explicit opt-in test of recovery from a user-mode exception. */
        __asm__ volatile("ud2");
    }
}
void _start(void) {
    const int denied[] = {SYS_LIST,       SYS_READ,       SYS_WRITE,       SYS_SAFE_SAVE,
                          SYS_UNLINK,     SYS_RENAME,     SYS_POLL,        SYS_BLIT,
                          SYS_MESSAGE,    SYS_SCRIPT_RUN, SYS_NOTE_START,  SYS_NOTE_SEND,
                          SYS_NOTE_END,   SYS_RUN_INPUT,  SYS_RUN_STATUS,  SYS_SCRIPT_STOP};
    for (size_t i = 0; i < sizeof denied / sizeof *denied; i++)
        if (os(denied[i], 0, 0) != ERR_ACCESS)
            os(SYS_EXIT, 1, 0);
    for (;;) {
        NoteCommand cmd;
        if (os(SYS_NOTE_FETCH, &cmd, &payload) != 1) {
            wait_ticks(HZ);
            continue;
        }
        edit(cmd);
        if (os(SYS_NOTE_REPLY, &doc, cmd.session) < 0)
            os(SYS_EXIT, 1, 0);
    }
}
