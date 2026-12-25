/* SPDX-License-Identifier: Apache-2.0
 * link.ld - the C code in the ROM from CODE on: a list of its modules, 0 at
 * the end, and then the code.  Only BASIC may have variables with fixed
 * addresses: they are in its application space.
 */
CODE = 0x03825000;
ENTRY(basic_module)
SECTIONS
{
    . = CODE;
    .image : {
        KEEP(*(.modules))
        LONG(0)
        *(.text .text.*)
        *(.rodata .rodata.*)
        . = ALIGN(4);
    }
    .data : { *(.data .data.*) }
    ASSERT(SIZEOF(.data) == 0, "variables with a value would be in the ROM")
    ASSERT(. < 0x03870000, "the C code is too large")
    . = 0x8000;
    .bss (NOLOAD) : {
        __bss_start = .;
        *(.bss .bss.* COMMON)
        . = ALIGN(4);
        __bss_end = .;
    }
    ASSERT(. <= 0x8F00, "BASIC has too many variables")
    /DISCARD/ : { *(.comment) *(.ARM.*) *(.note*) }
}
