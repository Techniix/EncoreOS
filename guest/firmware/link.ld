/* EncoreOS firmware for the paravirt machine.
 * Copyright (c) 2026 Techniix. SPDX-License-Identifier: MIT */
OUTPUT_FORMAT("elf32-powerpc")
OUTPUT_ARCH(powerpc:common)
ENTRY(_start)

/* The firmware runs from ROM (0xfff00000, 1 MiB) with its data and stack
   in RAM at 0x00e00000 (the first 14 MiB stay free for Mac OS's own use
   of low memory and the ROM's placement; adjusted once the memory map
   for the ROM handover is settled). */
MEMORY {
    rom (rx) : ORIGIN = 0xfff00000, LENGTH = 1M
    ram (rw) : ORIGIN = 0x00e00000, LENGTH = 1M
}

SECTIONS {
    .vectors 0xfff00000 : { KEEP(*(.vectors)) } > rom
    /* 0xfff04000-0xfff08000 is the MacIO NVRAM, which the machine maps
       over the ROM (as on mac99): code starts above it */
    .text 0xfff08000 : { *(.text .text.*) } > rom
    .rodata : { *(.rodata .rodata.*) . = ALIGN(4); } > rom
    _data_load = LOADADDR(.data);
    .data : { _data_start = .; *(.data .data.* .sdata .sdata.*) _data_end = .; } > ram AT > rom
    .bss (NOLOAD) : { _bss_start = .; *(.bss .bss.* .sbss .sbss.* COMMON) _bss_end = .; } > ram
    _stack_top = ORIGIN(ram) + LENGTH(ram) - 64;
    /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) }
}
