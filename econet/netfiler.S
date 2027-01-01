@ SPDX-License-Identifier: Apache-2.0
@ netfiler.S - the header of the module NetFiler and its ways in: netfiler.c.
        .include "module.S"
base:   .word   start - base, init - base, final - base, services - base
        .word   title - base, help - base, commands - base
        .word   0, 0, 0, 0, 0
title:  .asciz  "NetFiler"
help:   .asciz  "NetFiler\t1.01 (01 Jan 2027)"
        .align
commands:
        command Desktop_NetFiler, 0, desktop_help, desktop_help
        .word   0
desktop_help:
        .asciz  "*Desktop_NetFiler is what the filer starts the network's icon with. Use *Desktop."
        .align
@ The task, in user mode
start:  adr     r0, base
        bl      netfiler_stack
        mov     sp, r0
        bl      netfiler_task
        swi     0x11                    @ OS_Exit

        service_entry netfiler_service
        command_entry netfiler_command
        ways_in netfiler_start, netfiler_finish

@ EventV: r0 = 16 and r2 = 0 is a letter from Notify of another station
        .global netfiler_event_v
netfiler_event_v:
        teq     r0, #16
        teqeq   r2, #0
        movne   pc, lr
        stmfd   sp!, {r0-r11, lr}
        mov     r0, r1
        mov     r1, r3
        mov     r2, r4
        bl      netfiler_heard
        cmp     r0, #0
        ldmfd   sp!, {r0-r11, lr}
        moveq   pc, lr                  @ to the module Econet
        ldmfd   sp!, {pc}
