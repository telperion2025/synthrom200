/* SPDX-License-Identifier: Apache-2.0
 * link.ld - a program at &8000, or a module */
SECTIONS
{
    . = BASE;
    .image : { *(.start) *(.text .text.* .rodata .rodata.* .data .data.* .got .got.* .bss .bss.* COMMON)
               . = ALIGN(4); }
    /DISCARD/ : { *(.comment) *(.ARM.*) *(.note*) }
}
