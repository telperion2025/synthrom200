/* SPDX-License-Identifier: Apache-2.0
 * link.ld - a network module */
SECTIONS
{
    . = BASE;
    .image : { KEEP(*(.start)) *(.text .text.* .rodata .rodata.* .data .data.* .got .got.* .bss .bss.* COMMON)
               . = ALIGN(4); }
    /DISCARD/ : { *(.comment) *(.ARM.*) *(.note*) }
}
