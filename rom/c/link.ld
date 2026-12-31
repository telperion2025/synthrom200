/* SPDX-License-Identifier: Apache-2.0
 * link.ld - the C code in the ROM from CODE on: a list of its modules, 0 at
 * the end, the functions of the kernel, and then the code.  What does not fit
 * there is at LOW, before the code that ../mksynthrom.c makes, at HIGH, the end
 * of the ROM, or in gaps.  Variables with
 * fixed addresses are those of BASIC, in its application space, and those of
 * the kernel in .kernel_bss, at K_BASE of ../kernel.h.
 * .library is linked where nothing is: pack.c packs it, and librarymod.S unpacks it
 * into the module area.  build.sh puts what is packed after .image.
 */
LOW  = 0x03800100;
CODE = 0x03820980;
IN_ROM = CODE;
LIBRARY = DEFINED(ELSEWHERE) ? 0x03A00000 : 0x03900000;     /* also in librarymod.S and pack.c */
library_moved = 0x01807F78;                     /* RS_LIBRARY of ../irq.h */
HIGH = 0x0387BE00;
ENTRY(basic_module)
SECTIONS
{
    . = LOW;
    .low : {
        */floppy.o(.text .text.* .rodata .rodata.*)
        */graphmod.o(.text .text.* .rodata .rodata.*)
        */draw.o(.text .text.*)
        */newmap.o(.text .text.*)
        */keys.o(.text .text.*)
        */fscontrol.o(.text .text.*)
        */fontdraw.o(.text.make_bitmap)
        */fsmodule.o(.text .text.*)
        . = ALIGN(4);
    }
    ASSERT(. <= 0x0380DA00, "the C code before the rest is too large")
    /* Between the tables of ../mksynthrom.c, as in c_parts of ../modules.h */
    . = 0x03870400;
    .gap1 : {
        */country.o(.rodata .rodata.*)
        */backup.o(.text .text.* .rodata .rodata.*)
        */printer.o(.text .text.* .rodata .rodata.*)
        */basic.o(.text.unlikely.load_text)
        */cache.o(.text.cached .text.sectors_forget .text.k_file_sector .text.cache_start)
        . = ALIGN(4);
    }
    ASSERT(. <= 0x03872000, "the C code in gap 1 is too large")
    . = 0x03875A20;
    .gap7 : { */ramdisc.o(.text .text.* .rodata .rodata.*)
            */gs.o(.text.k_iic .text.nine) }
    ASSERT(. <= 0x03875E00, "the C code in gap 7 is too large")
    . = 0x03876100;
    .gap8 : { */voices.o(.text .text.* .rodata .rodata.*) }
    ASSERT(. <= 0x03876400, "the C code in gap 8 is too large")
    . = 0x03875700;
    .gap9 : { */gs.o(.text.k_gs .text.hline) }
    ASSERT(. <= 0x038759F0, "the C code in gap 9 is too large")
    . = 0x03876A00;
    .gap2 : { */debugmod.o(.text .text.*) */deskmod.o(.text .text.*) */fontmod.o(.text .text.*)
            */wimp.o(.text.read_looks .text.changed_look .text.look_of)
            */basic.o(.text.unlikely.crunch .text.unlikely.apart .text.unlikely.wordy)
            */basic.o(.text.unlikely.set_himem .text.unlikely.replace .text.unlikely.do_auto)
            */whole.o(.text.root) }
    ASSERT(. <= 0x03878000, "the C code in gap 2 is too large")
    . = 0x038789C0;
    .gap3 : { */hourglass.o(.text .text.* .rodata .rodata.*)
            */basic.o(.text.unlikely.room_for) */whole.o(.text.next_entry) }
    ASSERT(. <= 0x03879000, "the C code in gap 3 is too large")
    . = 0x03872100;
    .gap4 : { */hooks.o(.text .text.* .rodata .rodata.*) */more.o(.text .text.*)
            */cache.o(.text.cache_sectors .text.keep* .text.there*) }
    ASSERT(. <= 0x03874400, "the C code in gap 4 is too large")
    . = 0x0387A900;
    .gap5 : { */sprite.o(.text .text.* .rodata .rodata.*) */path.o(.text .text.* .rodata .rodata.*)
            */basic.o(.text.unlikely.list_variables .text.unlikely.renumber) }
    ASSERT(. <= 0x0387BA00, "the C code in gap 5 is too large")
    . = HIGH;
    .high : {
        */config.o(.text .text.* .rodata .rodata.*)
        */call.o(.text .text.* .rodata .rodata.*)
        */debug.o(.text .text.* .rodata .rodata.*)
        */disasm.o(.text .text.* .rodata .rodata.*)
        . = ALIGN(4);
    }
    ASSERT(. <= 0x03880000, "the C code at the end is too large")
    . = LIBRARY;
    .library : {
        KEEP(*/fpemod.o(.first))
        */real.o(.text .text.* .rodata .rodata.*)
        */realfn.o(.text .text.* .rodata .rodata.*)
        */fpe.o(.text .text.* .rodata .rodata.*)
        */clib*.o(.text .text.* .rodata .rodata.*)
        . = ALIGN(4);
    }
    . = CODE;
    .image : {
        KEEP(*/commandmod.o(.modules.first))
        KEEP(*/desktopmod.o(.modules.first))
        KEEP(*/basicmod.o(.modules))
        KEEP(*(.modules))
        KEEP(*(.modules.last))
        LONG(0)
        . = 0x80;
        KEEP(*(.kernel))
        *(.text .text.*)
        *(.rodata .rodata.*)
        . = ALIGN(4);
        packed = .;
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
