@ SPDX-License-Identifier: Apache-2.0
@ podulemod.S - the header of the module Podule, its SWIs, and the ways into the
@ code of a card: its loader and its interrupt routine.
        .syntax unified
        .arch   armv2
        .arm
        .section .modules, "a"
        .word   podule_module
        .include "header.S"

        header  podule, "Podule", "Podule Manager\t2.00 (29 Dec 2026) synthrom200", chunk=0x40280
        entry   podule, "PoduleLoad", poduleload_command, 2, 3, " <expansion card number> <filename> [<offset>]", "copies a file into the memory of an expansion card."
        entry   podule, "Podules", podules_command, 0, 0, "", "tells which expansion cards there are."
        entry   podule, "PoduleSave", podulesave_command, 3, 4, " <expansion card number> <filename> <size> [<offset>]", "copies the memory of an expansion card into a file."
        .word   0
podule_names:   .asciz  "Podule", "ReadID", "ReadHeader", "EnumerateChunks", "ReadChunk"
        .asciz  "ReadBytes", "WriteBytes", "CallLoader", "RawRead", "RawWrite", "HardwareAddress"
        .byte   0
        .align  2
@ r11 = the number in the chunk.  Interrupts stay as they are.
podule_entry:
        stmfd   sp!, {r0-r9, r12, lr}
        mov     r0, sp
        mov     r1, r11
        bl      podule_swi
        cmp     r0, #0
        strne   r0, [sp]
        ldmfd   sp!, {r0-r9, r12, lr}
        orrsne  pc, lr, #0x10000000
        bics    pc, lr, #0x10000000

@ err loader_enter(u32 routine, u32 *r, u32 address, u32 *private): with r0-r2 =
@ r[], r11 = address and r12 = private -> r[0-2]
        .text
        .global loader_enter, card_interrupt
loader_enter:
        stmfd   sp!, {r1, r4-r11, lr}
        mov     r10, r0
        mov     r11, r2
        mov     r12, r3
        ldmia   r1, {r0-r2}
        mov     r3, pc
        bic     r3, r3, #0xF0000000
        .word   0xE333F000              @ teqp r3, #0: V clear, the rest stays
        mov     r0, r0
        mov     lr, pc
        mov     pc, r10
        ldr     r12, [sp], #4
        stmia   r12, {r0-r2}
        movvc   r0, #0
        bvc     1f
        cmp     r0, #0                  @ a short of room loader has no text
        ldreq   r0, =loader_error
1:      ldmfd   sp!, {r4-r11, pc}

@ void card_interrupt(u32 routine, u32 private): r3 = IOC, interrupts are off
card_interrupt:
        stmfd   sp!, {r4-r11, lr}
        mov     r12, r1
        mov     r3, #0x03200000
        mov     lr, pc
        mov     pc, r0
        ldmfd   sp!, {r4-r11, pc}
        .ltorg
