/* SPDX-License-Identifier: GPL-2.0-only */
#pragma once
#include "kernel.h"

/* One private filesystem per job. Only /work and /tmp are writable. Even
   the compiler receives copies of the selected inputs, never Home handles. */
#define PATH_LEN 256
#define FDS 96
#define FILE_QUOTA (32UL * 1024 * 1024)
#define FT_SOCK 0140000
#define FT_FIFO 0010000
#define FT_DIR 0040000
#define FT_REG 0100000
#define FT_CHR 0020000
#define FT_MASK 0170000
#define O_CREATE 64
#define O_EXCL 128
#define O_TRUNC 512
#define O_APPEND 1024
#define O_NONBLOCK 2048
#define O_DIRECTORY 65536
#define O_CLOEXEC 524288
#define AT_CWD -100

typedef struct Node {
    char path[PATH_LEN];
    uint64_t blocks[FILE_QUOTA/(PAGE*512)];
    size_t size;
    unsigned mode, ino;
    uint64_t atime, mtime, ctime;
} Node;
/* Open file descriptions own the offset and access mode. Descriptors can
   share a description through dup while holding distinct close-on-exec bits. */
typedef struct {
    int refs,flags;
    size_t pos;
    unsigned mode;
    char path[PATH_LEN];
    Image image;
    Node *node;
    struct Endpoint *channel;
    struct Selector *selector;
} Handle;
extern char workdir[PATH_LEN];
void fs_reset(void);
void fs_close_all(void);
int fs_path(char *,int,const char *);
int fs_lookup(const char *,Handle *);
int fs_open(const char *,int,unsigned);
int fs_create(const char *,const void *,size_t);
int fs_remove(const char *,int);
int fs_rename(const char *,const char *,int);
int fs_mkdir(const char *,unsigned);
long fs_write(int,const void *,size_t);
long fs_read(int,void *,size_t);
long fs_seek(int,long,int);
long fs_list(int,void *,size_t);
long fs_truncate(Handle *,size_t);
int fs_valid(int);
Image fs_image(Handle *);
Handle *fs_handle(int);
int fs_close(int);
int fs_dup(int,int,int,int);
int fs_fcntl(int,int,uint64_t);
int fs_umask(int);
int fs_chmod(Handle *,unsigned);
uint64_t fs_id(const char *);
uint64_t runtime_now(void);
uint64_t job_ticks(void);

int fs_attach(const Handle *,int);
void channel_changed(void);
long channel_wait(uint64_t);
int window_device(void);
int window_readable(void);
int window_writable(void);
long window_read(void *,size_t,int);
long window_write(const void *,size_t,int);
long channel_call(Frame *);
long channel_data(Handle *,void *,size_t,int,unsigned);
void channel_close(Handle *);
int tool_buffered(void);
int tool_reader(void);
long fs_space(Handle *,uint64_t);
long fs_reserve(int,unsigned,size_t,size_t);
long fs_copy(int,uint64_t,int,uint64_t,size_t,int);
