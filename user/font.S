/* SPDX-License-Identifier: GPL-2.0-only */
.section .rodata
.balign 16
.global font_atlas
font_atlas:
.incbin "user/fonts.bin"
.section .note.GNU-stack,"",@progbits
