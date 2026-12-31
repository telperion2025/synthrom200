@ SPDX-License-Identifier: Apache-2.0
@ module.S - the ways into a network module, for the *.S file of each.
        .syntax unified
        .arch   armv2
        .section .start, "ax"

        .global base

        .macro  swi_entry routine       @ err routine(u32 which, u32 *r): r0-r9
swis:   stmfd   sp!, {r0-r9, lr}
        mov     r0, r11
        mov     r1, sp
        bl      \routine
        cmp     r0, #0
        strne   r0, [sp]
        ldmfd   sp!, {r0-r9, lr}
        b       leave
        .endm
        .macro  service_entry routine   @ void routine(u32 which, u32 *r): r0-r8
services:
        stmfd   sp!, {r0-r8, lr}
        mov     r0, r1
        mov     r1, sp
        bl      \routine
        ldmfd   sp!, {r0-r8, lr}
        movs    pc, lr
        .endm
        .macro  ways_in start, finish   @ err start(u32 *base, u32 card), err finish(void)
init:   stmfd   sp!, {r7-r11, lr}
        adr     r0, base
        mov     r1, r11
        bl      \start
        cmp     r0, #0
        ldmfd   sp!, {r7-r11, lr}
        b       leave
final:  stmfd   sp!, {r7-r11, lr}
        bl      \finish
        cmp     r0, #0
        ldmfd   sp!, {r7-r11, lr}
leave:  biceq   lr, lr, #0x10000000     @ V says whether r0 is an error
        orrne   lr, lr, #0x10000000
        movs    pc, lr
        .endm
@ err routine(const char *parameters, u32 how many, u32 which)
        .macro  command_entry routine
command:
        stmfd   sp!, {lr}
        bl      \routine
        cmp     r0, #0
        ldmfd   sp!, {lr}
        b       leave
        .endm
        .macro  command name, info, syntax, help
        .asciz  "\name"
        .align
        .word   c\@ - base, \info, \syntax - base, \help - base
        .subsection 1
c\@:    mov     r2, #(. - ways) / 8
        b       command
        .subsection 0
        .endm
        .subsection 1
ways:
        .subsection 0
