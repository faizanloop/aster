/* SPDX-License-Identifier: GPL-2.0-only */
OUTPUT_FORMAT(elf64-x86-64)
ENTRY(_start)
PHDRS {
  code PT_LOAD FLAGS(5);
  ro PT_LOAD FLAGS(4);
  data PT_LOAD FLAGS(6);
}
SECTIONS {
  . = 0x40000000;
  .text : { *(.text*) } :code
  . = ALIGN(4096);
  .rodata : { *(.rodata*) } :ro
  . = ALIGN(4096);
  .data : { BYTE(0) *(.data*) } :data
  .bss : { *(.bss*) *(COMMON) } :data
  /DISCARD/ : { *(.note*) *(.eh_frame*) *(.comment*) }
}
