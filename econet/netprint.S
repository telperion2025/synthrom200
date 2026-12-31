@ SPDX-License-Identifier: Apache-2.0
@ netprint.S - the header of the module NetPrint and its ways in: netprint.c.
        .include "module.S"
base:   .word   0, init - base, final - base, services - base
        .word   title - base, help - base, commands - base
        .word   0x40200, swis - base, names - base, 0, 0
title:
names:  .asciz  "NetPrint"
        .asciz  "ReadPSNumber"
        .asciz  "SetPSNumber"
        .asciz  "ReadPSName"
        .asciz  "SetPSName"
        .asciz  "ReadPSTimeouts"
        .asciz  "SetPSTimeouts"
        .byte   0
help:   .asciz  "NetPrint\t1.00 (30 Dec 2026)"
        .align
commands:                               @ the order of the numbers in netprint.c
        command PS, 0x10001, ps_syntax, ps_help
        command SetPS, 0x10001, setps_syntax, setps_help
        command PS, 0x40000000, cps_syntax, cps_help
        .word   0
ps_help:
        .ascii  "*PS changes the printer server, if the new one is there.\r"
ps_syntax:
        .asciz  "Syntax: *PS <printer server>"
setps_help:
        .ascii  "*SetPS changes the printer server, without looking for it.\r"
setps_syntax:
        .asciz  "Syntax: *SetPS <printer server>"
cps_help:
        .ascii  "*Configure PS sets the printer server to use after a reset.\r"
cps_syntax:
        .asciz  "Syntax: *Configure PS [<net>.]<station>|<name>"
        .align
        .global block
block:  .word   name - base, banner - base
        .word   e0 - base, 0, e2 - base, e3 - base, e4 - base, e5 - base
        @ special fields, a device, no name is needed, all names can be opened
        .word   12 | 4 << 8 | 1 << 31 | 1 << 30 | 1 << 29 | 1 << 28
        .word   e6 - base, e7 - base
name:   .asciz  "NetPrint"
banner: .asciz  "Network printers"
        .align

        .macro  way n
e\n:    mov     r11, #\n
        b       enter
        .endm
        way     0
        way     2
        way     3
        way     4
        way     5
        way     6
        way     7
@ err netprint_entry(u32 which, u32 *r): 1 = with C set.  r0-r7
enter:  stmfd   sp!, {r0-r7, lr}
        mov     r0, r11
        mov     r1, sp
        bl      netprint_entry
        mov     r11, r0
        ldmfd   sp!, {r0-r7, lr}
        cmp     r11, #1
        biclo   lr, lr, #0x30000000
        biceq   lr, lr, #0x10000000
        orreq   lr, lr, #0x20000000
        movhi   r0, r11
        orrhi   lr, lr, #0x10000000
        movs    pc, lr

        swi_entry netprint_swi
        service_entry netprint_service
        command_entry netprint_command
        ways_in netprint_start, netprint_finish
