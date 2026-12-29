@ SPDX-License-Identifier: Apache-2.0
@ more.S - the header of the module MoreFS and its ways in: MoreFS.c.
        .syntax unified
        .section .start, "ax"
        .global base
base:   .word   0, init - base, final - base, 0
        .word   title - base, help - base, commands - base, 0
        .word   0, 0, 0
title:  .asciz  "MoreFS"
help:   .asciz  "MoreFS\t1.00 (29 Dec 2026)"
        .macro  entry name, least, most
        .asciz  "\name"
        .align
        .word   c\@ - base, \least | \most << 16, 0, about - base
        .subsection 1
c\@:    mov     r1, r0
        mov     r0, #(. - 4 - ways) / 12
        b       go
        .subsection 0
        .endm
        .subsection 1
ways:
        .subsection 0
commands:
        entry   More, 0, 0
        entry   MoreSwap, 0, 0
        entry   MoreFiles, 0, 0
        entry   MoreSave, 1, 1
        entry   MoreCheck, 0, 0
        .word   0
about:  .asciz  "These commands try a filing system made with FileCore."
        .align
        .global block
block:  .word   78 << 24 | 3            @ needs FIQ
        .word   name - base, banner - base, discop - base, miscop - base
name:   .asciz  "More"
banner: .asciz  "Three discs in memory"
        .align

@ u32 low(u32 which, u32 *r, workspace *): 0 or an error.  r0 to r7 are at r.
discop: stmfd   sp!, {r0-r11, lr}
        mov     r0, #0
        b       1f
miscop: stmfd   sp!, {r0-r11, lr}
        mov     r0, #1
1:      mov     r1, sp
        ldr     r2, [r12]
        bl      more_low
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
go:     adr     r11, command
call:   ldr     r2, [r12]
        stmfd   sp!, {lr}
        mov     lr, pc
        mov     pc, r11
        ldmfd   sp!, {lr}
        cmp     r0, #0
        biceq   lr, lr, #0x10000000
        orrne   lr, lr, #0x10000000
        movs    pc, lr
start:  b       more_start
finish: b       more_finish
command:
        b       more_command
