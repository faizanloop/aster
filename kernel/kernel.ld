/* SPDX-License-Identifier: GPL-2.0-only */
OUTPUT_FORMAT(elf64-x86-64)
ENTRY(entry)
PHDRS {
  code PT_LOAD FLAGS(5);
  ro PT_LOAD FLAGS(4);
  data PT_LOAD FLAGS(6);
}
SECTIONS {
  . = 0x100000;
  .text : { *(.entry) *(.text*) } :code
  . = ALIGN(4096);
  __ro_start = .;
  .rodata : { *(.rodata*) } :ro
  . = ALIGN(4096);
  __data_start = .;
  .data : { *(.data*) } :data
  __bss_start = .;
  .bss : { *(.bss*) *(COMMON) } :data
  __bss_end = .;
  ASSERT(__bss_end <= 0x400000, "kernel exceeds the UEFI reservation")
  /DISCARD/ : { *(.note*) *(.eh_frame*) *(.comment*) }
}
