/* SPDX-License-Identifier: Apache-2.0
 * link.ld - the C code in the ROM from CODE on: a list of its modules, 0 at
 * the end, the functions of the kernel, and then the code.  What does not fit
 * there is at LOW, before the code that ../mksynthrom.c makes, or at HIGH, the
 * end of the ROM.  Variables with
 * fixed addresses are those of BASIC, in its application space, and those of
 * the kernel in .kernel_bss, at K_BASE of ../kernel.h.
 */
LOW  = 0x03800100;
CODE = 0x03826000;
HIGH = 0x0387BE00;
ENTRY(basic_module)
SECTIONS
{
    . = LOW;
    .low : {
        */adfsmod.o(.text .text.* .rodata .rodata.*)
        */graphmod.o(.text .text.* .rodata .rodata.*)
        */colour.o(.text .text.* .rodata .rodata.*)
        */draw.o(.text .text.* .rodata .rodata.*)
        */newmap.o(.text .text.* .rodata .rodata.*)
        */floppy.o(.text .text.* .rodata .rodata.*)
        */hourglass.o(.text .text.* .rodata .rodata.*)
        */fscontrol.o(.text .text.* .rodata .rodata.*)
        */fsmodule.o(.text .text.* .rodata .rodata.*)
        . = ALIGN(4);
    }
    ASSERT(. <= 0x0380D400, "the C code before the rest is too large")
    . = HIGH;
    .high : {
        */config.o(.text .text.* .rodata .rodata.*)
        . = ALIGN(4);
    }
    ASSERT(. <= 0x03880000, "the C code at the end is too large")
    . = CODE;
    .image : {
        KEEP(*(.modules))
        LONG(0)
        . = 0x40;
        KEEP(*(.kernel))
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
    . = 0x01806300;
    .kbss (NOLOAD) : { *(.kernel_bss) }
    ASSERT(. <= 0x01807200, "the kernel has too many variables")
    /DISCARD/ : { *(.comment) *(.ARM.*) *(.note*) }
}
