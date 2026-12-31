@ SPDX-License-Identifier: Apache-2.0
@ econet.S - the header of the module Econet and its ways in: econet.c.
        .include "module.S"
base:   .word   0, init - base, final - base, services - base
        .word   title - base, help - base, commands - base
        .word   0x40000, swis - base, names - base, 0, 0
title:
names:  .asciz  "Econet"
        .asciz  "CreateReceive"
        .asciz  "ExamineReceive"
        .asciz  "ReadReceive"
        .asciz  "AbandonReceive"
        .asciz  "WaitForReception"
        .asciz  "EnumerateReceive"
        .asciz  "StartTransmit"
        .asciz  "PollTransmit"
        .asciz  "AbandonTransmit"
        .asciz  "DoTransmit"
        .asciz  "ReadLocalStationAndNet"
        .asciz  "ConvertStatusToString"
        .asciz  "ConvertStatusToError"
        .asciz  "ReadProtection"
        .asciz  "SetProtection"
        .asciz  "ReadStationNumber"
        .asciz  "PrintBanner"
        .asciz  "Reserved"
        .asciz  "ReleasePort"
        .asciz  "AllocatePort"
        .asciz  "DeAllocatePort"
        .asciz  "ClaimPort"
        .asciz  "StartImmediate"
        .asciz  "DoImmediate"
        .byte   0
help:   .asciz  "Econet\t1.00 (30 Dec 2026)"
        .align
commands:
        command Station, 0, station_help, station_help
        .word   0
station_help:
        .asciz  "*Station tells the number of this station, and whether the network is there."
        .align

        swi_entry econet_swi
        service_entry econet_service
        command_entry econet_command
        ways_in econet_start, econet_finish

@ The card asks for an interrupt.  It can come in IRQ mode, where a SWI would
@ change r14 of SVC mode.
        .global econet_card_irq
econet_card_irq:
        stmfd   sp!, {r0-r11, lr}
        mov     r9, pc
        orr     r1, r9, #3
        orr     r1, r1, #0x08000000
        .word   0xE331F000              @ teqp r1, #0
        mov     r0, r0
        stmfd   sp!, {r9, lr}
        bl      econet_interrupt
        ldmfd   sp!, {r9, lr}
        .word   0xE339F000              @ teqp r9, #0
        mov     r0, r0
        ldmfd   sp!, {r0-r11, pc}

@ EventV: r0 = 16 is an OS procedure call from another station
        .global econet_event_v
econet_event_v:
        teq     r0, #16
        movne   pc, lr
        stmfd   sp!, {r0-r11, lr}
        mov     r0, r2
        bl      econet_os_call
        ldmfd   sp!, {r0-r11, pc}

@ void econet_jump(u32 *arguments, u32 address, u32 station, u32 net)
        .global econet_jump
econet_jump:
        stmfd   sp!, {r4-r11, lr}
        mov     r4, r3
        mov     r3, r2
        mov     r2, r1
        mov     r1, r0
        mov     lr, pc
        mov     pc, r2
        ldmfd   sp!, {r4-r11, pc}

@ u32 irqs_off(void), irqs_on(void): what they were; void irqs_set(u32)
        .global irqs_off, irqs_on, irqs_set
irqs_off:
        mov     r0, pc
        orr     r1, r0, #0x08000000
        b       1f
irqs_on:
        mov     r0, pc
        bic     r1, r0, #0x08000000
        b       1f
irqs_set:
        mov     r1, pc
        bic     r1, r1, #0x08000000
        orr     r1, r1, r0
1:      .word   0xE331F000              @ teqp r1, #0
        and     r0, r0, #0x08000000
        mov     pc, lr
@ void econet_registers(u32 *to): 20 words, as Econet_GetRegisters has them:
@ those of the program, but r0-r12 are as they are here
        .global econet_registers
econet_registers:
        stmia   r0, {r0-r12}
        add     r1, r0, #52
        stmia   r1, {r13, r14}^
        mov     r0, r0
        str     lr, [r0, #60]
        str     sp, [r0, #72]
        str     lr, [r0, #76]
        mov     r2, pc
        bic     r3, r2, #3
        orr     r3, r3, #2
        orr     r3, r3, #0x08000000
        .word   0xE333F000              @ teqp r3, #0
        mov     r0, r0
        str     sp, [r1, #12]
        str     lr, [r1, #16]
        .word   0xE332F000              @ teqp r2, #0
        mov     r0, r0
        mov     pc, lr
@ void econet_fail(const u32 *error)
        .global econet_fail
econet_fail:
        swi     0x2B                    @ OS_GenerateError
        mov     pc, lr
