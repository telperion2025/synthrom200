@ SPDX-License-Identifier: Apache-2.0
@ netstatus.S - the module NetStatus: it claims EconetV and shows the hourglass
@ while the network is busy.
        .syntax unified
        .arch   armv2
        .section .start, "ax"
base:   .word   0, init - base, final - base, service - base
        .word   title - base, help - base, 0, 0
        .word   0, 0, 0
title:  .asciz  "NetStatus"
help:   .asciz  "NetStatus\t1.00 (30 Dec 2026)"
        .align
service:
        teq     r1, #0x27               @ Service_Reset
        movne   pc, lr
init:   stmfd   sp!, {r0-r2, lr}
        mov     r0, #0x21               @ EconetV
        adr     r1, active
        mov     r2, #0
        swi     0x2001F                 @ OS_Claim
        ldmfd   sp!, {r0-r2, lr}
        bics    pc, lr, #0x10000000
final:  stmfd   sp!, {r0-r2, lr}
        mov     r0, #0x21
        adr     r1, active
        mov     r2, #0
        swi     0x20020                 @ OS_Release
        ldmfd   sp!, {r0-r2, lr}
        bics    pc, lr, #0x10000000

@ r0 = what: its top 4 bits are the operation, the others 0 at the start, 1 on
@ the way and 2 at the end.  r1 = how many bytes, of all those at the start.
active: stmfd   sp!, {r0-r5, lr}
        and     r2, r0, #15
        mov     r3, r0, lsr #4
        cmp     r3, #6
        bhs     leds
        cmp     r2, #1
        bhi     off
        beq     part
        str     r1, all
        swi     0x606C0                 @ Hourglass_On
        b       out
off:    swi     0x606C1                 @ Hourglass_Off
        b       out
part:   ldr     r2, all                 @ 100 * r1 / all
        mov     r3, #100
        mul     r4, r1, r3
        mov     r0, #0
2:      subs    r4, r4, r2
        blo     3f
        add     r0, r0, #1
        cmp     r0, #99
        blo     2b
3:      swi     0x606C4                 @ Hourglass_Percentage
        b       out
leds:   mov     r0, #0
        cmp     r2, #0
        bne     1f
        cmp     r3, #6                  @ waiting for a broadcast: both
        moveq   r0, #3
        cmp     r3, #12                 @ sending: the lower one
        moveq   r0, #2
        cmp     r3, #13                 @ receiving: the upper one
        moveq   r0, #1
1:      mvn     r1, #3
        swi     0x606C5                 @ Hourglass_LEDs
out:    ldmfd   sp!, {r0-r5, pc}^
all:    .word   0
