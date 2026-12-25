@ SPDX-License-Identifier: Apache-2.0
@ module.S - the header and the entries of a module in C, as chapter 83 of the
@ RISC OS Programmer's Reference Manual describes them.  In the workspace are
@ its size and the two words from the stack that belong to the library.
        .syntax unified
        .arch   armv2
        .arm
        .text
        .global _start
_start:
        .word   start
        .word   init
        .word   final
        .word   0
        .word   title
        .word   help
        .word   commands
        .word   0
        .word   0
        .word   0
        .word   0
title:  .asciz  "CModule"
help:   .asciz  "CModule\t1.00 (25 Dec 2026)"
        .align  2
commands:
        .asciz  "CModCall"
        .align  2
        .word   command
        .word   0x00FF0000
        .word   0
        .word   about
        .asciz  "CModRun"
        .align  2
        .word   run
        .word   0x00FF0000
        .word   0
        .word   about
        .word   0
about:  .asciz  "A test of modules in C."
        .align  2

init:   stmfd   sp!, {r7-r11, lr}
        mov     sl, sp, lsr #20
        mov     sl, sl, lsl #20
        ldmia   sl, {r4, r5}
        stmfd   sp!, {r4, r5}
        mov     r0, #6                  @ claim workspace
        mov     r3, #64
        swi     0x2001E
        bvs     1f
        str     r2, [r12]
        str     r3, [r2]
        mov     r9, r2
        add     r1, r2, #16
        add     r2, r9, #64
        bl      stubs_address
        mvn     r3, #0
        mov     r4, #0
        mvn     r5, #0
        mov     r6, #0x40000
        swi     0xA0682                 @ XSharedCLibrary_LibInitModule
        bvs     1f
        add     r8, r1, #20
        ldmia   r8, {r7, r8}
        str     r7, [r9, #4]
        str     r8, [r9, #8]
        adr     r0, kernel_init
        bl      call_moduleinit
        bl      _clib_initialise
        bl      module_start
        mov     r2, r0
1:      ldmfd   sp!, {r4, r5}
        mov     sl, sp, lsr #20
        mov     sl, sl, lsl #20
        stmia   sl, {r4, r5}
        ldmfd   sp!, {r7-r11, lr}
        bicsvc  pc, lr, #0x10000000
        orrsvs  pc, lr, #0x10000000

call_moduleinit:                        @ it returns to the address on the stack
        stmfd   sp!, {lr}
        b       _kernel_moduleinit

@ Calls the C function r3 with r0-r2, in SVC mode; r12 = private word
call:   stmfd   sp!, {r4-r11, lr}
        mov     sl, sp, lsr #20
        mov     sl, sl, lsl #20
        ldmia   sl, {r4, r5}
        stmfd   sp!, {r4, r5}
        ldr     r12, [r12]
        ldmib   r12, {r4, r5}
        stmia   sl, {r4, r5}
        mov     r6, sl
        add     sl, sl, #540
        mov     fp, #0
        mov     lr, pc
        mov     pc, r3
        ldmfd   sp!, {r4, r5}
        stmia   r6, {r4, r5}
        ldmfd   sp!, {r4-r11, lr}
        cmp     r0, #0
        bicseq  pc, lr, #0x10000000
        orrsne  pc, lr, #0x10000000
command:
        adr     r3, 1f
        b       call
1:      b       module_command
final:  adr     r3, 1f
        mov     r0, r12
        b       call
1:      stmfd   sp!, {lr}
        bl      _clib_finalisemodule
        mov     r0, #0
        ldmfd   sp!, {pc}
run:    mov     r2, r0
        mov     r0, #2                  @ OS_Module 2: enter it
        adr     r1, title
        stmfd   sp!, {lr}
        swi     0x2001E
        ldmfd   sp!, {pc}

start:  adr     r0, kernel_init
        mov     r8, r12
        mvn     r12, #0
        mov     r6, #0x40000
        b       _kernel_entermodule
        .align  2

kernel_init:
        .word   0, 0, 0
        .word   24, 0, 0, 0, 0, 0       @ language: filled in by stubs_address
name:   .asciz  "C"
        .align  2
c_init: mov     r0, sp
        mov     r1, #0
        mov     r2, #0
        stmfd   sp!, {lr}
        bl      _clib_initialise
        adr     r0, c_run
        ldmfd   sp!, {pc}
c_run:  bl      _kernel_command_string
        adr     r1, 1f
        b       _main
1:      b       module_main

@ The module is at any address: puts the real ones into the tables.
stubs_address:
        stmfd   sp!, {r1, r2, r3, lr}
        adr     r0, _start
        adrl    r1, kernel_init
        str     r0, [r1]
        add     r2, r1, #12
        str     r2, [r1, #4]
        add     r3, r2, #24
        str     r3, [r1, #8]
        str     r3, [r2, #12]
        adr     r3, c_init
        str     r3, [r2, #16]
        ldr     r1, 3f
        add     r1, r1, r0
        add     r1, r1, #4
        mov     r3, #4
1:      ldr     r2, [r1]
        add     r2, r2, r0
        str     r2, [r1], #4
        subs    r3, r3, #1
        bne     1b
        add     r1, r1, #4
        mov     r3, #4
2:      ldr     r2, [r1]
        add     r2, r2, r0
        str     r2, [r1], #4
        subs    r3, r3, #1
        bne     2b
        ldr     r1, 3f
        add     r0, r0, r1
        ldmfd   sp!, {r1, r2, r3, pc}
3:      .word   stubs                   @ from the start of the module
