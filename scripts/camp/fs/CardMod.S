@ SPDX-License-Identifier: Apache-2.0
@ CardMod.S - a module in the ROM of an expansion card.  It counts the interrupts
@ of the card.  PoTest.c reads the words from "from" on.
        .syntax unified
        .arch   armv2
        .section .start, "ax"
base:   .word   0, init - base, final - base, service - base
        .word   title - base, help - base, commands - base, 0
        .word   0, 0, 0, 0
from:   .word   0                       @ &30: r11 when it started
count:  .word   0                       @ &34: interrupts
ioc:    .word   0                       @ &38: r3 of the last one,
state:  .word   0                       @ &3C: and the processor's state
        .word   routine - base          @ &40
words:  .space  16                      @ &44: how its parameters start
title:  .asciz  "CardMod"
help:   .asciz  "CardMod\t1.23 (29 Dec 2026)"
commands:
        .asciz  "CardMod"
        .align  2
        .word   say - base, 0, 0, say_help - base
        .word   0
say_help:
        .asciz  "*CardMod says something."
        .align  2
say:    stmfd   sp!, {lr}
        swi     0x20001
        .asciz  "Said by a module of a card\n\r"
        .align  2
        ldmfd   sp!, {pc}
service:
        teq     r1, #0x27               @ Service_Reset
        movne   pc, lr
        stmfd   sp!, {r0-r4, lr}
        mov     r0, #253
        mov     r1, #0
        mov     r2, #255
        swi     0x20006                 @ OS_Byte: a soft one?
        cmp     r1, #0
        bleq    claim
        ldmfd   sp!, {r0-r4, pc}^
init:   stmfd   sp!, {r7-r11, lr}
        str     r11, from
        adr     r1, words
        mov     r2, #15
1:      ldrb    r0, [r10], #1
        cmp     r0, #32
        movlo   r0, #0
        strb    r0, [r1], #1
        subshs  r2, r2, #1
        bhi     1b
        bl      claim
        ldmfd   sp!, {r7-r11, pc}
claim:  stmfd   sp!, {lr}
        bl      registers
        swi     0x2004B                 @ OS_ClaimDeviceVector
        ldmfdvs sp!, {pc}
        mov     r0, pc
        orr     r1, r0, #0x08000000
        .word   0xE331F000              @ teqp r1, #0
        mov     r2, #0x03200000
        ldrb    r3, [r2, #0x28]
        orr     r3, r3, #0x20
        strb    r3, [r2, #0x28]
        .word   0xE330F000              @ teqp r0, #0
        mov     r0, r0
        cmp     r0, r0                  @ V clear
        ldmfd   sp!, {pc}
final:  stmfd   sp!, {lr}
        bl      registers
        swi     0x2004C                 @ OS_ReleaseDeviceVector
        cmp     r0, r0
        ldmfd   sp!, {pc}
registers:
        mov     r0, #13
        adr     r1, routine
        mov     r2, r12
        ldr     r3, from
        add     r3, r3, #0x2000
        mov     r4, #1
        mov     pc, lr
routine:
        str     r3, ioc
        mov     r0, pc
        str     r0, state
        ldr     r0, count
        add     r0, r0, #1
        str     r0, count
        ldr     r0, from
        add     r0, r0, #0x2000
        mov     r1, #0
        strb    r1, [r0]                @ the card stops asking
        mov     pc, lr
