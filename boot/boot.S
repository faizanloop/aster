/* SPDX-License-Identifier: GPL-2.0-only */
/* BIOS El Torito entry. The first 2048 bytes are loaded by the firmware.
   Keep the E820 records and selected VBE block in low memory for the kernel. */
.intel_syntax noprefix
.code16
.section .text
.global _start
_start:
    ljmp 0, offset real
real:
    cli
    xor ax, ax
    mov ds, ax
    mov es, ax
    mov ss, ax
    mov sp, 0x7c00
    cld
    mov [drive], dl
    sti
    mov si, offset loading
    call print
    mov eax, 0x80000000
    cpuid
    cmp eax, 0x80000001
    jb cpu_error
    mov eax, 0x80000001
    cpuid
    bt edx, 29
    jnc cpu_error
    bt edx, 20
    jnc cpu_error

    xor ebx, ebx
    mov di, 0x5000
    mov word ptr [0x4ff0], 0
map_next:
    mov dword ptr es:[di+20], 1
    mov eax, 0xe820
    mov edx, 0x534d4150
    mov ecx, 24
    int 0x15
    jc end_map
    cmp eax, 0x534d4150
    jne end_map
    cmp ecx, 20
    jb end_map
    add di, 24
    inc word ptr [0x4ff0]
    cmp di, 0x5c00
    jae end_map
    test ebx, ebx
    jnz map_next
end_map:
    cmp word ptr [0x4ff0], 0
    je mem_error

    /* 16 CD blocks at a time. No transfer crosses a 64 KiB boundary. */
read_next:
    mov word ptr [packet+2],16
    mov si, offset packet
    mov dl, [drive]
    mov ah, 0x42
    int 0x13
    jc read_error
    add word ptr [packet+6], 0x800
    add dword ptr [packet+8], 16
    dec word ptr [chunks]
    jnz read_next
    /* Stream the read-only application volume through one low bounce page.
       A20 and a temporary protected-mode segment let us copy above 1 MiB
       while leaving the BIOS kernel window and its independent cap intact. */
    in al, 0x92
    or al, 2
    and al, 0xfe
    out 0x92, al
    mov si, 0x5000
    mov cx, [0x4ff0]
pack_ram:
    cmp dword ptr [si+16], 1
    jne pack_skip
    test byte ptr [si+20], 1
    jz pack_skip
    cmp dword ptr [si+4], 0
    jne pack_skip
    cmp dword ptr [si], 0x100000
    ja pack_skip
    cmp dword ptr [si+12], 0
    jne pack_begin
    mov eax, [si]
    add eax, [si+8]
    jc pack_begin
    cmp eax, 0x400000 + PACK_CHUNKS * 32768
    jae pack_begin
pack_skip:
    add si, 24
    loop pack_ram
    jmp mem_error
pack_begin:
    mov dword ptr [0x4fe8], PACK_CHUNKS * 32768
    mov word ptr [packet+6],0x9000
pack_read:
    mov word ptr [packet+2],16
    mov si,offset packet
    mov dl,[drive]
    mov ah,0x42
    int 0x13
    jc read_error
    cli
    lgdt [gdtr]
    mov eax,cr0
    or al,1
    mov cr0,eax
    ljmp 0x08,offset pack_copy
.code32
pack_copy:
    mov ax,0x10
    mov ds,ax
    mov es,ax
    cld
    mov esi,0x90000
    mov edi,[pack_dst]
    mov ecx,8192
    rep movsd
    mov [pack_dst],edi
    ljmp 0x20,offset pack_return
.code16
pack_return:
    mov ax,0x28
    mov ds,ax
    mov es,ax
    mov eax,cr0
    and al,0xfe
    mov cr0,eax
    ljmp 0, offset pack_real
pack_real:
    xor ax,ax
    mov ds,ax
    mov es,ax
    mov ss,ax
    sti
    add dword ptr [packet+8],16
    dec word ptr [pack_left]
    jnz pack_read
    mov di, 0x6200
    mov dword ptr [di], 0x32454256
    mov ax, 0x4f00
    int 0x10
    cmp ax, 0x004f
    jne vbe_error
    mov si, offset modes
next_size:
    lodsw
    test ax, ax
    jz vbe_error
    mov [width], ax
    lodsw
    mov [height], ax
    mov [next_pair], si
    mov ax, [0x6210]
    mov fs, ax
    mov bp, [0x620e]
next_mode:
    mov cx, fs:[bp]
    add bp, 2
    cmp cx, 0xffff
    jne check_mode
    mov si, [next_pair]
    jmp next_size
check_mode:
    push bp
    push fs
    push cx
    mov ax, 0x4f01
    mov di, 0x6000
    int 0x10
    pop cx
    pop fs
    pop bp
    cmp ax, 0x004f
    jne next_mode
    mov ax, [0x6000]
    and ax, 0x91
    cmp ax, 0x91
    jne next_mode
    mov ax, [width]
    cmp ax, [0x6012]
    jne next_mode
    mov ax, [height]
    cmp ax, [0x6014]
    jne next_mode
    cmp byte ptr [0x6019], 32
    jne next_mode
    cmp byte ptr [0x601b], 6
    jne next_mode
    cmp byte ptr [0x6020], 16
    jne next_mode
    cmp byte ptr [0x6022], 8
    jne next_mode
    cmp byte ptr [0x6024], 0
    jne next_mode
    mov bx, cx
    or bx, 0x4000
    mov ax, 0x4f02
    int 0x10
    cmp ax, 0x004f
    jne vbe_error
    cli
    in al, 0x92
    or al, 2
    and al, 0xfe
    out 0x92, al
    lgdt [gdtr]
    mov eax, cr0
    or eax, 1
    mov cr0, eax
    ljmp 0x08, offset protected

cpu_error:
    mov si, offset badcpu
    jmp fail
mem_error:
    mov si, offset badmem
    jmp fail
read_error:
    mov si, offset baddisk
    jmp fail
vbe_error:
    mov si, offset badvideo
fail:
    call print
    cli
1:  hlt
    jmp 1b
print:
    lodsb
    test al, al
    jz 2f
    mov ah, 0x0e
    xor bx, bx
    int 0x10
    jmp print
2:  ret
.align 8
gdt:
    .quad 0, 0x00cf9a000000ffff, 0x00cf92000000ffff, 0x00af9a000000ffff
    .quad 0x00009a000000ffff, 0x000092000000ffff
gdtr:
    .word 47
    .long gdt
.align 4
packet:
    .byte 16, 0
    .word 16, 0, 0x1000
    .quad 25
pack_dst: .long 0x400000
pack_left: .word PACK_CHUNKS
drive: .byte 0
chunks: .word KERNEL_CHUNKS
modes: .word 1280,720,1024,768,800,600,0
width: .word 0
height: .word 0
next_pair: .word 0
loading: .asciz "Aster 12  /  Starting...\r\n"
badcpu: .asciz "Select a 64-bit CPU with NX."
badmem: .asciz "Insufficient contiguous RAM or no E820 map."
baddisk: .asciz "Could not read the boot CD."
badvideo: .asciz "Use standard VGA with 16 MB video RAM."

.code32
protected:
    mov ax, 0x10
    mov ds, ax
    mov es, ax
    mov ss, ax
    mov esp, 0x90000
    cld
    mov esi, 0x10000
    mov edi, 0x100000
    mov ecx, KERNEL_CHUNKS * 8192
    rep movsd
    /* Temporary 1 GiB identity map. */
    xor eax, eax
    mov edi, 0x1000
    mov ecx, 3072
    rep stosd
    mov dword ptr [0x1000], 0x2003
    mov dword ptr [0x2000], 0x3003
    mov edi, 0x3000
    mov eax, 0x83
    mov ecx, 512
1:  mov [edi], eax
    add edi, 8
    add eax, 0x200000
    loop 1b
    mov eax, cr4
    or eax, 0x620
    mov cr4, eax
    mov eax, 0x1000
    mov cr3, eax
    mov ecx, 0xc0000080
    rdmsr
    or eax, 0x900
    wrmsr
    mov eax, cr0
    and eax, 0xfffffff3
    or eax, 0x80010003
    mov cr0, eax
    xor edi,edi
    ljmp 0x18, 0x100000
.org 2048
