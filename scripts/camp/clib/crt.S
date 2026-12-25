@ SPDX-License-Identifier: Apache-2.0
@ crt.S - connects a test program with the Shared C Library, as the stubs of a
@ C compiler do.
        .syntax unified
        .arch   armv2
        .arm
        .text
        .global _start
_start:
        ldr     r1, =_end
        mov     r5, r1
        swi     0x10                    @ OS_GetEnv
        mov     r2, r1
        mov     r1, r5
        ldr     r0, =stubs
        mvn     r3, #0
        mov     r4, #0
        mvn     r5, #0
        mov     r6, #0x100000           @ a stack of 16K
        swi     0x80681                 @ SharedCLibrary_LibInitAPCS_R
        mov     r4, r0
        adr     r0, kernel_init
        mov     r3, #0
        b       _kernel_init
kernel_init:
        .word   0x8000, languages, languages_end
languages:
        .word   24, 0, 0, name, c_init, 0
languages_end:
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
        ldr     r1, =main
        b       _main
        .ltorg
