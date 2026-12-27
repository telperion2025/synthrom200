@ SPDX-License-Identifier: Apache-2.0
@ adfsmod.S - the header of the module ADFS: commands for discs.  The rest of
@ the filing system is not a module here.
        .syntax unified
        .arch   armv2
        .arm
        .section .modules, "a"
        .word   adfs_module

        .text
        .align  2
        .global adfs_module
adfs_module:
        .word   0, 0, 0, 0
        .word   a_title - adfs_module, a_help - adfs_module
        .word   a_commands - adfs_module, 0, 0, 0, 0
a_title: .asciz "ADFS"
a_help: .asciz  "ADFS\t\t2.00 (27 Dec 2026) synthrom200"
        .align  2
a_commands:
        .asciz  "Format"
        .align  2
        .word   c_format - adfs_module, 0x00040001, s_format - adfs_module, h_format - adfs_module
        .asciz  "Verify"
        .align  2
        .word   c_verify - adfs_module, 0x00010000, s_verify - adfs_module, h_verify - adfs_module
        .word   0
h_format:
        .ascii  "*Format makes a floppy disc ready for use.  All that was on it is lost.\r"
        .ascii  "L: 640K, 47 files in a directory; D: 800K, 77 files; E: the same, and files\r"
        .ascii  "need not be in one piece.  Without a letter it is E.\r"
        .ascii  "Y at the end: do not ask first.\r"
s_format: .asciz "Syntax: *Format <drive> [L|D|E [<name>]] [Y]"
h_verify:
        .ascii  "*Verify reads all of a disc, and tells where it is damaged.\r"
s_verify: .asciz "Syntax: *Verify [<disc>]"
        .align  2

        .macro  command name, function
\name:
        stmfd   sp!, {lr}
        ldr     r12, =\function
        mov     lr, pc
        mov     pc, r12
        cmp     r0, #0
        ldmfd   sp!, {lr}
        orrsne  pc, lr, #0x10000000
        bicseq  pc, lr, #0x10000000
        .ltorg
        .endm
        command c_format, format_command
        command c_verify, verify_command
