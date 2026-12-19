/* SPDX-License-Identifier: GPL-2.0-only */
#include <string.h>
#include "api.h"
#include "py/compile.h"
#include "py/runtime.h"
#include "py/gc.h"
#include "py/cstack.h"
#include "py/mphal.h"

static char script[FILE_LEN], output[REPLY_LEN];
static unsigned written;
static unsigned char heap[512 * 1024] __attribute__((aligned(16)));

mp_uint_t mp_hal_stdout_tx_strn(const char *s, size_t len) {
    for (size_t i = 0; i < len && written < sizeof output - 1; i++) {
        unsigned char c = s[i];
        if (c == '\r')
            continue;
        output[written++] = (c == '\n' || (c >= 32 && c < 127)) ? c : '?';
    }
    return len;
}
void gc_collect(void) {
    /* __builtin_unwind_init spills the nonvolatile registers on x86-64.
       Scan the live part of this task's own stack, including the saved registers. */
    __builtin_unwind_init();
    uintptr_t sp;
    __asm__ volatile("mov %%rsp,%0" : "=r"(sp)::"memory");
    gc_collect_start();
    gc_collect_root((void **)sp, ((uintptr_t)MP_STATE_THREAD(stack_top) - sp) / sizeof(void *));
    gc_collect_end();
}
_Noreturn static void finish(int status) {
    if (written >= REPLY_LEN - 1) {
        static const char msg[] = "\n[output truncated]";
        memcpy(output + REPLY_LEN - sizeof msg, msg, sizeof msg);
    }
    if (written && output[written - 1] == '\n')
        output[written - 1] = 0;
    os(SYS_EXIT, output, status);
    for (;;) {
    }
}
void nlr_jump_fail(void *p) {
    strcpy(output, "Python runtime stopped");
    written = strlen(output);
    finish(1);
}
void _start(void) {
    if (os(SYS_LIST, 0, 0) != ERR_ACCESS || os(SYS_POLL, 0, 0) != ERR_ACCESS ||
        os(SYS_WRITE, 0, 0) != ERR_ACCESS || os(SYS_READ, 0, 0) != ERR_ACCESS ||
        os(SYS_EXEC, 0, 0) != ERR_ACCESS || os(SYS_POWER, 0, 0) != ERR_ACCESS)
        nlr_jump_fail(NULL);
    int size = os(SYS_SCRIPT_IN, script, 0);
    if (size < 0 || size >= FILE_LEN)
        nlr_jump_fail(NULL);
    /* The native ABI enters at the end of a page-aligned stack. Its
       address varies per launch. Include the complete entry frame in GC. */
    uintptr_t top=((uintptr_t)__builtin_frame_address(0) + 4095) & ~(uintptr_t)4095;
    mp_cstack_init_with_top((void *)top, 128 * 1024);
    gc_init(heap, heap + sizeof heap);
    mp_init();
    nlr_buf_t nlr;
    if (nlr_push(&nlr) == 0) {
        mp_lexer_t *lex = mp_lexer_new_from_str_len(MP_QSTR__lt_stdin_gt_, script, size, 0);
        qstr filename = lex->source_name;
        mp_parse_tree_t tree = mp_parse(lex, MP_PARSE_FILE_INPUT);
        mp_obj_t code = mp_compile(&tree, filename, false);
        mp_call_function_0(code);
        nlr_pop();
        finish(0);
    }
    mp_obj_print_exception(&mp_plat_print, MP_OBJ_FROM_PTR(nlr.ret_val));
    finish(1);
}
void mp_hal_stdout_tx_strn_cooked(const char *s, size_t n) {
    mp_hal_stdout_tx_strn(s, n);
}

double fabs(double v) {
    return __builtin_fabs(v);
}
double copysign(double v, double sign) {
    return __builtin_copysign(v, sign);
}
double nan(const char *tag) {
    return __builtin_nan("");
}
