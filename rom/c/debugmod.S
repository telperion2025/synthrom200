@ SPDX-License-Identifier: Apache-2.0
@ debugmod.S - the header of the module Debugger, and what a break point does.
        .syntax unified
        .arch   armv2
        .arm

        .section .modules, "a"
        .word   debug_module
        .include "header.S"

        header  debug, "Debugger", "Debugger\t2.00 (29 Dec 2026) synthrom200", chunk=0x40380
        entry   debug, "BreakClr", breakclr_command, 0, 1, " [<address>|<register>]", "removes a break point, or all of them."
        entry   debug, "BreakList", breaklist_command, 0, 0, "", "lists the break points."
        entry   debug, "BreakSet", breakset_command, 1, 1, " <address>|<register>", "stops the program when it comes to that instruction, which has to be in RAM."
        entry   debug, "Continue", continue_command, 0, 0, "", "goes on after a break point."
        entry   debug, "Debug", debug_command, 0, 0, "", "takes commands until Escape."
        entry   debug, "InitStore", initstore_command, 0, 1, " [<value>|<register>]", "fills the memory for programs with a word."
        entry   debug, "Memory", memory_command, 1, 5, " [B] <address> [[+|-]<address or length> [+<length>]]", "shows memory as words, or as bytes."
        entry   debug, "MemoryA", memorya_command, 1, 3, " [B] <address> [<value>]", "shows memory and changes it, a word or a byte at a time."
        entry   debug, "MemoryI", memoryi_command, 1, 4, " <address> [[+|-]<address or length> [+<length>]]", "shows memory as instructions."
        entry   debug, "ShowRegs", showregs_command, 0, 0, "", "shows the registers of the program that was stopped last."
        .word   0
debug_names:    .asciz  "Debugger", "Disassemble"
        .byte   0
        .align  2
debug_entry:
        cmp     r11, #0
        beq     1f
        adr     r0, bad_number
        orrs    pc, lr, #0x10000000
1:      stmfd   sp!, {r0, r3, r12, lr}
        bl      disassemble
        mov     r2, r0
        ldr     r1, =disasm_text
        ldmfd   sp!, {r0, r3, r12, lr}
        bics    pc, lr, #0x10000000
bad_number:
        .word   0x1E6
        .asciz  "Unknown Debugger operation"
        .align  2

@ A break point, debug.c, has kept r14 and comes here with r14 = where the
@ others go: any mode, any interrupt state.
        .global break_entry, resume, user_regs
break_entry:
        bic     lr, lr, #0xFC000003
        stmia   lr, {r0-r13}
        mov     r1, lr
        mov     r0, pc
        swi     0x20016                 @ OS_EnterOS
        teqp    pc, #3
        mov     r0, r0
        mov     r2, sp
        b       break_hit

@ void user_regs(u32 *to): r13 and r14 of USR mode
user_regs:
        stmia   r0, {r13, r14}^
        mov     r0, r0
        movs    pc, lr

@ void resume(u32 *r, u32 svc_sp): goes on with r0-r15 = r[], which is changed
resume:
        ldr     r3, [r0, #60]
        ands    r2, r3, #3
        beq     1f
        orr     r2, r2, #0x0C000000
        teqp    r2, #0
        mov     r0, r0
        mov     lr, r0
        ldmia   lr, {r0-r15}^
1:      teqp    pc, #0x0C000003
        mov     r0, r0
        mov     sp, r1
        add     r2, r0, #52
        ldmia   r2, {r13, r14}^
        mov     r0, r0
        str     r3, [r0, #52]
        mov     lr, r0
        ldmia   lr, {r0-r12, pc}^
        .ltorg
