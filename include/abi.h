/* SPDX-License-Identifier: GPL-2.0-only */
#pragma once
#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include "surface.h"

#define MAX_W 1280
#define MAX_H 768
#define MAX_FILES 64
#define MAX_NAME 24
#define FILE_LEN 32768
#define LINE_LEN 512
#define REPLY_LEN 8192
#define NTASK 7
#define HZ 100
#define VERSION "0.4.2"

enum syscall {
    SYS_INFO,
    SYS_POLL,
    SYS_WAIT,
    SYS_BLIT,
    SYS_LIST,
    SYS_READ,
    SYS_WRITE,
    SYS_UNLINK,
    SYS_MESSAGE,
    SYS_RECEIVE,
    SYS_POWER,
    SYS_EXIT,
    SYS_EXEC,
    SYS_READY,
    SYS_THEME,
    SYS_RENAME,
    SYS_CALC_KEY,
    SYS_CALC_READ,
    SYS_CALC_RENDER,
    SYS_CALC_STATE,
    SYS_SCRIPT_RUN,
    SYS_SCRIPT_IN,
    SYS_SCRIPT_OUT,
    SYS_NOTE_START,
    SYS_NOTE_END,
    SYS_NOTE_SEND,
    SYS_NOTE_FETCH,
    SYS_NOTE_REPLY,
    SYS_NOTE_POP,
    SYS_SAFE_SAVE,
    SYS_SCRIPT_STOP,
    SYS_APP_LIST,
    SYS_RUN_STATUS,
    SYS_RUN_INPUT,
    SYS_PROGRAMS,
    SYS_APP_PAINT,
    SYS_APP_EVENT,
    SYS_WINDOW_FETCH,
    SYS_WINDOW_FORWARD,
    SYS_RUN_PROJECT,
    SYS_JOURNAL,
    SYS_BUILD_LIST,
    SYS_BUILD_DELETE,
    SYS_LAB_NET,
    SYS_SESSION,
    SYS_LIBRARY,
    SYS_COUNT
};
/* SYS_LIBRARY(0,0) returns the read-only volume size in bytes.
   SYS_LIBRARY(&request,dst) reads one bounded span for the desktop. */
#define LIBRARY_CHUNK (63U * 1024)
typedef struct { uint32_t offset, length; } LibraryRead;
#define SESSION_PASS_MAX 64
#define SESSION_PASS_MIN 12
enum { SESSION_STATUS, SESSION_ENROLL, SESSION_LOCK, SESSION_UNLOCK };
enum { SESSION_UNARMED, SESSION_ARMED, SESSION_LOCKED };
enum { SESSION_WRONG=-20, SESSION_RETRY=-21, SESSION_NO_ENTROPY=-22 };
typedef struct {
    unsigned length;
    char bytes[SESSION_PASS_MAX];
} SessionSecret;
enum { KEYDOWN = 1, MOTION, BUTTON };
enum {
    K_LEFT = 128,
    K_RIGHT,
    K_UP,
    K_DOWN,
    K_DEL,
    K_HOME,
    K_END,
    K_F1,
    K_F2,
    K_F3,
    K_F4,
    K_F5,
    K_F6,
    K_F7,
    K_F8,
    K_F9,
    K_F10,
    K_F11,
    K_F12,
    K_MENU,
    K_PGUP,
    K_PGDN
};
enum { SHIFT = 1, CONTROL = 2, ALT = 4 };
enum {
    OK,
    ERR_NAME = -1,
    ERR_FULL = -2,
    ERR_DISK = -3,
    ERR_MISSING = -4,
    ERR_SIZE = -5,
    ERR_ACCESS = -6,
    ERR_BUSY = -7,
    ERR_POINTER = -8,
    ERR_EXISTS = -9,
    ERR_CONFLICT = -10,
    ERR_CLOSED = -11
};
enum { APP_PY, APP_C, APP_CPP, APP_RUST, APP_JS, APP_CPYTHON, APP_CC, APP_ELF, APP_CXX, APP_RS, APP_JAVA, APP_JSX, APP_GCC, APP_TS, APP_TSX, APP_LOCAL, APP_UTIL, APP_COUNT };
enum { RUN_IDLE, RUN_LOADING, RUN_COMPILING, RUN_ASSEMBLING, RUN_LINKING, RUN_EXECUTING, RUN_READING };
/* A project grants snapshots of named inputs and, optionally, the right
   to return one new text file. The runtime never receives a Home handle. */
#define PROJECT_INPUTS 16
enum { PROJECT_WINDOW=1, PROJECT_DEBUG=2 };
#define PROJECT_BREAKS 8
enum { FRAME_SIGNED=1, FRAME_PREVIEW, FRAME_LOCAL };
typedef struct {
    unsigned kind, count;
    char name[MAX_NAME], files[PROJECT_INPUTS][MAX_NAME];
    char output[MAX_NAME], args[LINE_LEN];
    char build[MAX_NAME];
    unsigned replace,flags;
    unsigned points[PROJECT_BREAKS];
} RunRequest;
typedef struct {
    unsigned phase, kind, percent, bytes, seconds, flags;
} RunStatus;
enum { DESKTOP, SHELL, WORKER, PROBE, CALCULATOR, RUNNER, EDITOR };
/* The editor knows only its active text and cursor. Paths remain in the desktop. */
enum { NOTE_INIT, NOTE_INSERT, NOTE_BACK, NOTE_DELETE, NOTE_UNDO, NOTE_REDO, NOTE_CHECK, NOTE_REPLACE };
typedef struct {
    int pos, length;
    char text[FILE_LEN];
} NoteView;
typedef struct {
    uint64_t session;
    int op, pos, ch;
    int end, size, after, before;
} NoteCommand;
typedef struct {
    char before[FILE_LEN], after[FILE_LEN];
    int create;
} SaveRequest;
typedef struct {
    char display[24], op;
    uint8_t too_long;
} CalcView;
enum { VOLATILE, STORED, READ_FAIL };
#define JOURNAL_SLOTS 4
enum { DRAFT_ON=1, DRAFT_OFF, DRAFT_GET, DRAFT_PUT, DRAFT_ERASE };
typedef struct {
    unsigned length,pos;
    int mode;
    char name[MAX_NAME],text[FILE_LEN];
} Draft;
typedef struct {
    int kind, key, mods, x, y, buttons;
} Event;
typedef struct {
    char name[MAX_NAME];
    uint32_t length;
} FileInfo;
typedef struct {
    int year, month, day, hour, minute, second;
} Date;
#define BUILD_LIMIT 14
typedef struct {
    char name[MAX_NAME], source[MAX_NAME];
    unsigned size, kind;
} BuildInfo;
#define PROGRAM_LIMIT 128
typedef struct {
    char name[MAX_NAME],title[48],summary[48],version[16];
    uint16_t abi,capabilities;
} ProgramInfo;
typedef struct {
    int w, h, store, mouse, cpu_busy, scene, dark, uefi, protections, verified;
    uint32_t usable_pages, free_pages;
    unsigned file_limit, text_limit, home_version, program_count, tool_mask;
    uint64_t store_generation, written_sectors;
    uint64_t ticks, switches, runs[NTASK];
    int alive[NTASK], preemptions, fault_tests, result;
    Date date;
    int entropy, smep, umip;
    int journal_enabled, journal_degraded;
    unsigned draft_mask;
    int build_state;
    unsigned build_count;
    int smap;
    uint64_t build_version;
} Info;
typedef struct {
    int x, y, w, h;
} Rect;

void *memset(void *, int, size_t);
void *memcpy(void *, const void *, size_t);
void *memmove(void *, const void *, size_t);
int memcmp(const void *, const void *, size_t);
size_t strlen(const char *);
int strcmp(const char *, const char *);
int starts(const char *, const char *);
void copy(char *, const char *, int);
void fmt(char *, int, const char *, ...);
int min(int, int);
int max(int, int);
int clamp(int, int, int);

/* Desktop-only, fixed-lab link. No raw sockets are granted to user programs. */
enum { LAB_LINK_STATE, LAB_LINK_SEND, LAB_LINK_RECEIVE };
#define LAB_FRAME 1514
typedef struct { uint16_t size; uint8_t data[LAB_FRAME]; } LabFrame;
