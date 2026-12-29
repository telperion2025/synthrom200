@ SPDX-License-Identifier: Apache-2.0
@ adfsmod.S - the headers of the modules ADFS, with its commands for discs,
@ FileCore and RamFS, and their SWIs.  The rest of the filing systems is not a
@ module here.
        .syntax unified
        .set    OWN, 0x80000000         @ only while this filing system is selected
        .arch   armv2
        .arm
        .section .modules, "a"
        .word   adfs_module
        .section .modules.last, "a"     @ the numbers of the others stay
        .word   filecore_module, ramfs_module

        .include "header.S"

        header  adfs, "ADFS", "ADFS\t\t2.00 (29 Dec 2026) synthrom200", chunk=0x40240
        entry   adfs, "Back", back_command, 0, 0, "", "swaps the current and the previous directory.", flags=OWN
        entry   adfs, "Backup", backup_command, 2, 3, " <drive> <drive> [Q]", "copies a floppy disc to another one of the same format, all but its free\rspace. With twice the same drive it asks for the discs in turn.\rQ uses the memory of programs, too, so that it has to ask less often."
        entry   adfs, "Bye", bye_command, 0, 0, "", "closes all files and forgets the directories.", flags=OWN
        entry   adfs, "CheckMap", checkmap_command, 0, 1, " [<disc>]", "tells whether the map of a disc fits its directories.", flags=OWN
        entry   adfs, "Defect", defect_command, 2, 2, " <disc> <address>", "keeps a damaged place of a disc in E format from being used. A file there has to be deleted first.", flags=OWN
        entry   adfs, "Format", format_command, 1, 4, " <drive> [L|D|E [<name>]] [Y]", "makes a floppy disc ready for use. All that was on it is lost.\rL: 640K, 47 files in a directory; D: 800K, 77 files; E: the same, and files\rneed not be in one piece.  Without a letter it is E.\rY at the end: do not ask first."
        entry   adfs, "NameDisc", namedisc_command, 2, 2, " <disc> <name>", "gives a disc another name.", flags=OWN
        entry   adfs, "NameDisk", namedisc_command, 2, 2, " <disc> <name>", "is *NameDisc.", flags=OWN
        entry   adfs, "NoDir", nodir_command, 0, 0, "", "leaves the current directory unset.", flags=OWN
        entry   adfs, "NoLib", nolib_command, 0, 0, "", "leaves the library unset.", flags=OWN
        entry   adfs, "NoURD", nourd_command, 0, 0, "", "leaves the user root directory unset.", flags=OWN
        entry   adfs, "Title", title_command, 0, 255, " [<text>]", "gives the current directory a title.", flags=OWN
        entry   adfs, "URD", urd_command, 0, 1, " [<directory>]", "sets the user root directory, which & stands for.", flags=OWN
        entry   adfs, "Verify", verify_command, 0, 1, " [<disc>]", "reads all of a disc, and tells where it is damaged."
        .word   0

        header  filecore, "FileCore", "FileCore\t2.00 (29 Dec 2026) synthrom200", chunk=0x40540, init=1
        .word   0
        header  ramfs, "RamFS", "RamFS\t\t2.00 (29 Dec 2026) synthrom200", chunk=0x40780
        .word   0

        .text   1
@ r12 = the private word of an instance of FileCore, one for each filing system
@ that FileCore_Create makes
filecore_init:
        stmfd   sp!, {r0-r6, lr}
        ldr     lr, =created_begin
        b       1f
filecore_final:
        stmfd   sp!, {r0-r6, lr}
        ldr     lr, =created_end
1:      mov     r0, r12
        mov     r1, lr
        mov     lr, pc
        mov     pc, r1
        ldmfd   sp!, {r0-r6, lr}
        bics    pc, lr, #0x10000000
        .global created_nothing
created_nothing:
        movs    pc, lr
adfs_names:     .asciz  "ADFS", "DiscOp", "HDC", "Drives", "FreeSpace", "Retries", "DescribeDisc"
        .byte   0
filecore_names: .asciz  "FileCore", "DiscOp", "Create", "Drives", "FreeSpace", "FloppyStructure"
        .asciz  "DescribeDisc"
        .byte   0
ramfs_names:    .asciz  "RamFS", "DiscOp", "1", "Drives", "FreeSpace", "4", "DescribeDisc"
        .byte   0
        .align  2
        .global swi_enter
        .macro  swis m
\m\()_entry:                            @ r11 = the number in the chunk
        stmfd   sp!, {r12, lr}
        ldr     r12, =\m\()_swi
        ldr     pc, =swi_enter
        .endm
        swis    adfs
        swis    filecore
        swis    ramfs
        .ltorg
