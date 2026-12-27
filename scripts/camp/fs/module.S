@ SPDX-License-Identifier: Apache-2.0
@ module.S - the header of the module MemFS and its ways in: memfs.c.
        .syntax unified
        .section .start, "ax"
base:   .word   0, init - base, final - base, 0
        .word   title - base, help - base, commands - base, 0
        .word   0, 0, 0
title:  .asciz  "MemFS"
help:   .asciz  "MemFS\t1.00 (27 Dec 2026)"
commands:
        .asciz  "Mem"
        .align
        .word   select - base, 0, mem_syntax - base, mem_help - base
        .asciz  "MemCheck"
        .align
        .word   check - base, 0, 0, check_help - base
        .asciz  "Free"                  @ only while it is selected
        .align
        .word   free - base, 0x80000000, 0, free_help - base
        .word   0
mem_help:
        .ascii  "*Mem selects the filing system in memory.\r"
mem_syntax:
        .asciz  "Syntax: *Mem"
check_help:
        .asciz  "*MemCheck tells of calls that were not as the manual has them."
free_help:
        .asciz  "*Free tells how many objects there are."
        .align
        .global block
block:  .word   title2 - base, banner - base
        .word   e0 - base, e1 - base, e2 - base, e3 - base, e4 - base, e5 - base
        .word   77 | 9 << 8 | 1 << 27 | 1 << 25
        .word   e6 - base, e7 - base
title2: .asciz  "Mem"
banner: .asciz  "Files in memory"
        .align

        .macro  way n
e\n:    mov     r11, #\n
        b       enter
        .endm
        way     0
        way     1
        way     2
        way     3
        way     4
        way     5
        way     6
        way     7
@ u32 entry(u32 which, u32 *r, workspace *): 0, 1 with C set or an error
enter:  stmfd   sp!, {r0-r7, lr}
        mov     r0, r11
        mov     r1, sp
        ldr     r2, [r12]
        bl      entry
        mov     r11, r0
        ldmfd   sp!, {r0-r7, lr}
        cmp     r11, #1
        biclo   lr, lr, #0x30000000
        biceq   lr, lr, #0x10000000
        orreq   lr, lr, #0x20000000
        movhi   r0, r11
        orrhi   lr, lr, #0x10000000
        mvn     r8, #0                  @ they may all change
        mov     r9, r8
        mov     r10, r8
        mov     r11, r8
        mov     r12, r8
        movs    pc, lr

init:   adr     r0, base
        mov     r1, r12
        adr     r11, start
        b       call
final:  ldr     r0, [r12]
        adr     r11, finish
        b       call
select: mov     r0, #0
        adr     r11, command
        b       call
check:  mov     r0, #1
        adr     r11, command
        b       call
free:   mov     r0, #2
        adr     r11, command
call:   ldr     r2, [r12]
        stmfd   sp!, {lr}
        mov     lr, pc
        mov     pc, r11
        ldmfd   sp!, {lr}
        cmp     r0, #0
        biceq   lr, lr, #0x10000000
        orrne   lr, lr, #0x10000000
        movs    pc, lr
start:  b       mem_start
finish: b       mem_finish
command:
        b       mem_command
