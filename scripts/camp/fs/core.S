@ SPDX-License-Identifier: Apache-2.0
@ core.S - the header of the module CoreFS and its ways in: CoreFS.c.
        .syntax unified
        .section .start, "ax"
        .global base
base:   .word   0, init - base, final - base, 0
        .word   title - base, help - base, commands - base, 0
        .word   0, 0, 0
title:  .asciz  "CoreFS"
help:   .asciz  "CoreFS\t1.00 (29 Dec 2026)"
commands:
        .asciz  "Core"
        .align
        .word   select - base, 0, 0, core_help - base
        .asciz  "CoreCheck"
        .align
        .word   check - base, 0, 0, check_help - base
        .word   0
core_help:
        .asciz  "*Core selects the filing system of a disc in memory, made with FileCore."
check_help:
        .asciz  "*CoreCheck tries the SWIs of FileCore on it."
        .align
        .global block
block:  .word   77 << 24
        .word   name - base, banner - base, discop - base, miscop - base
name:   .asciz  "Core"
banner: .asciz  "A disc in memory"
        .align

@ u32 low(u32 which, u32 *r, workspace *): 0 or an error.  r0 to r7 are at r.
discop: stmfd   sp!, {r0-r11, lr}
        mov     r0, #0
        b       1f
miscop: stmfd   sp!, {r0-r11, lr}
        mov     r0, #1
1:      mov     r1, sp
        ldr     r2, [r12]
        bl      core_low
        cmp     r0, #0
        str     r0, [sp]
        ldmfd   sp!, {r0-r11, lr}
        bicseq  pc, lr, #0x10000000
        orrs    pc, lr, #0x10000000

init:   adr     r0, base
        mov     r1, r12
        adr     r11, start
        b       call
final:  adr     r11, finish
        b       call
select: mov     r0, #0
        adr     r11, command
        b       call
check:  mov     r0, #1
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
start:  b       core_start
finish: b       core_finish
command:
        b       core_command
