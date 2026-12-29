@ SPDX-License-Identifier: Apache-2.0
@ basicmod.S - the BASIC module: its header, start, handlers and CALL.
        .syntax unified
        .arch   armv2
        .arm
        .section .modules, "a"
        .word   basic_module

        .text
        .align  2
        .global basic_module
basic_module:
        .word   start - basic_module
        .word   0                       @ initialise, finalise, service
        .word   0
        .word   0
        .word   title - basic_module
        .word   help - basic_module
        .word   commands - basic_module
        .word   0
title:  .asciz  "BASIC"
help:   .asciz  "BBC BASIC V\t0.10 (25 Dec 2026) synthrom200"
        .align  2
commands:
        .asciz  "BASIC"
        .align  2
        .word   command - basic_module
        .word   0x00FF0000
        .word   syntax - basic_module
        .word   about - basic_module
        .word   0
about:  .ascii  "*BASIC starts the BBC BASIC interpreter.\r"
syntax: .asciz  "Syntax: *BASIC [-chain|-load|-quit] [<file name>]"
        .align  2

@ *BASIC: r0 = the rest of the line -> OS_Module 2, Enter
command:
        mov     r2, r0
        mov     r0, #2
        adr     r1, title
        stmfd   sp!, {lr}
        swi     0x2001E
        ldmfd   sp!, {pc}

        .set    BSS, 0x8000
start:                                  @ USR mode
        swi     0x10                    @ OS_GetEnv: r1 = end of memory
        bic     sp, r1, #3
        mov     r4, sp
        ldr     r0, =__bss_start
        ldr     r2, =__bss_end
        mov     r1, #0
        sub     r2, r2, r0
        bl      mem_set
        mov     r0, r4
        bl      basic

@ The handlers have to be in RAM: a jump to each.
        .global set_handlers
set_handlers:
        stmfd   sp!, {r4, lr}
        ldr     r4, =handlers
        ldr     r0, =0xE51FF004         @ LDR pc, [pc, #-4]
        adr     r1, error_handler
        str     r0, [r4]
        str     r1, [r4, #4]
        adr     r1, escape_handler
        str     r0, [r4, #8]
        str     r1, [r4, #12]
        mov     r0, #6
        mov     r1, r4
        mov     r2, #0
        ldr     r3, =error_buffer
        swi     0x20040                 @ OS_ChangeEnvironment
        ldr     r0, =old_handler
        stmia   r0, {r1-r3}
        mov     r0, #9
        add     r1, r4, #8
        ldr     r2, =escape
        mov     r3, #0
        swi     0x20040
        ldmfd   sp!, {r4, pc}

error_handler:                          @ USR mode
        ldr     r0, =error_stack
        ldr     sp, [r0]
        b       outer_error

escape_handler:                         @ r11 bit 6: Escape begins, or ends
        tst     r11, #0x40
        movne   r11, #1
        moveq   r11, #0
        strb    r11, [r12]
        mov     pc, lr

@ int call_code(u32 address, int *regs, struct param *list, int n): CALL and
@ USR.  r8 = ARGP, &8000; r9, r10 = the list; r11 = STRACC; r12 = LINE; r14 =
@ the table, which begins with the way back.
        .global call_code
call_code:
        stmfd   sp!, {r4-r12, lr}
        stmfd   sp!, {r0}
        mov     r12, r9
        mov     r10, r3
        mov     r9, r2
        mov     r8, #BSS
        ldr     r11, =text
        ldmia   r1, {r0-r7}
        adr     lr, table
        ldr     pc, [sp], #4
table:  b       back
        .word   text - BSS, page - BSS, top - BSS, lomem - BSS, himem - BSS, himem - BSS
        .word   heap - BSS, count - BSS, lists - BSS, escape - BSS, width - BSS
        b       call0
        b       call1
        b       call2
        b       call3
        b       call4
        b       call5
        b       call6
        b       call7
        .word   0
        .word   0                       @ &54
        b       call9
        b       call10
        b       call11
        b       call12
        b       call13
        b       call14
        b       call15
        b       call16
        b       call17
back:   ldmfd   sp!, {r4-r12, pc}
        .irp    n, 0, 1, 2, 3, 4, 5, 6, 7, 9, 10, 11, 12, 13, 14, 15, 16, 17
call\n: stmfd   sp!, {r0-r12, lr}
        mov     r0, #\n
        b       inside
        .endr
inside: mov     r1, sp
        bl      call_back
        teqp    r0, #0                  @ r0 = N, Z, C and V
        ldmfd   sp!, {r0-r12, pc}

        .global leave_basic, leave_with, on_stack
leave_basic:
        mov     r0, #0
        swi     0x11
leave_with:                             @ an error for the old error handler
        mov     r4, r0
        ldr     r3, =old_handler
        ldmia   r3, {r1-r3}
        mov     r0, #6
        swi     0x20040
        mov     r0, r4
        swi     0x2B                    @ OS_GenerateError
on_stack:                               @ (sp, f, argument of f)
        mov     sp, r0
        mov     r0, r2
        mov     pc, r1
        .ltorg

        .bss
        .align  2
handlers:
        .space  16
old_handler:
        .space  12
