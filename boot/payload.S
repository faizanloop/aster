/* SPDX-License-Identifier: GPL-2.0-only */
.section .rodata
.balign 16
.global payload,payload_end
payload:
.incbin "build/kernel.bin"
payload_end:
.balign 4096
.global volume,volume_end
volume:
.incbin "build/Apps.pack"
volume_end:
.section .data
.balign 8
/* The PE loader relocates this address when mapping the image. */
.quad payload
