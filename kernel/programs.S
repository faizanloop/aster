/* SPDX-License-Identifier: GPL-2.0-only */
.section .rodata
.balign 16
.global desktop_elf,desktop_end
desktop_elf:
.incbin "build/desktop.elf"
desktop_end:
.balign 16
.global shell_elf,shell_end
shell_elf:
.incbin "build/shell.elf"
shell_end:
.balign 16
.global worker_elf,worker_end
worker_elf:
.incbin "build/worker.elf"
worker_end:
.balign 16
.global probe_elf,probe_end
probe_elf:
.incbin "build/probe.elf"
probe_end:
.balign 16
.global calculator_elf,calculator_end
calculator_elf:
.incbin "build/calculator.elf"
calculator_end:
.balign 16
.global editor_elf,editor_end
editor_elf:
.incbin "build/editor.elf"
editor_end:
.section .note.GNU-stack,"",@progbits
