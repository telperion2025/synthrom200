/* SPDX-License-Identifier: Apache-2.0
 * link.ld - a program at &8000, or a module, with all its variables in the file. */
ENTRY(_start)
SECTIONS
{
    . = BASE;
    .image : { *crt.o(.text) *module.o(.text) *(.text .text.* .rodata .rodata.* .data .data.* .got .got.* .bss .bss.* COMMON)
               . = ALIGN(4); }
    _end = .;
    /DISCARD/ : { *(.comment) *(.ARM.*) *(.note*) }
}
