/* SPDX-License-Identifier: GPL-2.0-only */
.section .entry,"ax"
.globl entry
entry:
    cli
    cld
    mov %rdi,%r8
    /* Enable no-execute and supervisor write protection on both paths. */
    mov $0xc0000080,%ecx
    rdmsr
    or $0x800,%eax
    wrmsr
    mov %cr0,%rax
    and $-13,%rax
    or $0x10002,%rax
    mov %rax,%cr0
    mov %cr4,%rax
    or $0x600,%rax
    mov %rax,%cr4
    xor %eax,%eax
    mov $__bss_start,%edi
    mov $__bss_end,%ecx
    sub %edi,%ecx
    rep stosb
    lea boot_top(%rip),%rsp
    xor %rbp,%rbp
    mov %r8,%rdi
    call main
1:  hlt
    jmp 1b
.bss
.balign 16
.skip 32768
boot_top:
.text
.globl tables
tables:
    lgdt (%rdi)
    pushq $8
    lea 1f(%rip),%rax
    pushq %rax
    lretq
1:  mov $16,%eax
    mov %ax,%ds
    mov %ax,%es
    mov %ax,%ss
    xor %eax,%eax
    mov %ax,%fs
    mov %ax,%gs
    mov $40,%ax
    ltr %ax
    lidt (%rsi)
    ret

/* Normalize the exception frame whether or not the CPU supplies an error. */
.altmacro
.macro vector n
isr\n:
    .if (\n!=8)&&(\n!=10)&&(\n!=11)&&(\n!=12)&&(\n!=13)&&(\n!=14)&&(\n!=17)&&(\n!=21)&&(\n!=29)&&(\n!=30)
    pushq $0
    .endif
    pushq $\n
    jmp trap
.endm
.set i,0
.rept 256
    vector %i
    .set i,i+1
.endr
.section .rodata
.globl vectors
vectors:
.macro slot n
    .quad isr\n
.endm
.set i,0
.rept 256
    slot %i
    .set i,i+1
.endr
.text
trap:
    cld
    /* User-influenced AC must not be inherited by interrupt handlers.
       The processor has already saved the interrupted flags. */
    cmpb $0,smap_active(%rip)
    je 1f
    clac
1:
    push %rax
    push %rbx
    push %rcx
    push %rdx
    push %rbp
    push %rsi
    push %rdi
    push %r8
    push %r9
    push %r10
    push %r11
    push %r12
    push %r13
    push %r14
    push %r15
    mov %rsp,%rdi
    and $-16,%rsp
    call interrupt
    mov %rax,%rdi
.globl enter
enter:
    mov %rdi,%rsp
    pop %r15
    pop %r14
    pop %r13
    pop %r12
    pop %r11
    pop %r10
    pop %r9
    pop %r8
    pop %rdi
    pop %rsi
    pop %rbp
    pop %rdx
    pop %rcx
    pop %rbx
    pop %rax
    add $16,%rsp
    iretq
.section .note.GNU-stack,"",@progbits

/* AMD64 SYSCALL entry for the optional C library ABI. One logical CPU, as
   for the TSS. IF/TF/DF and AC are masked in IA32_FMASK before any store.
   Never dereference the incoming RSP. Return through the same IRET frame as
   interrupts so that scheduler, faults, and cancellation share one path. */
.text
.globl c_library_call
c_library_call:
    mov %rsp,syscall_user_stack(%rip)
    mov syscall_kernel_stack(%rip),%rsp
    pushq $27
    pushq syscall_user_stack(%rip)
    and $0xcd5,%r11
    or $0x202,%r11
    pushq %r11
    pushq $35
    pushq %rcx
    pushq $0
    pushq $256
    jmp trap
.bss
.balign 8
syscall_user_stack:
    .quad 0
