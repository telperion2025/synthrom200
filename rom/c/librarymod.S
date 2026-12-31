@ SPDX-License-Identifier: Apache-2.0
@ librarymod.S - code that is packed in the ROM, and unpacked into the module area
@ when it is wanted: the unpacker, and the headers of the modules
@ SharedCLibrary and FPEmulator with the ways to their code.  library.c gets the
@ memory for it; pack.c packs it, and tells how.
        .syntax unified
        .arch   armv2
        .arm
        .section .modules, "a"
        .word   fpe_module, clib_module

        .set    LIBRARY, 0x03900000     @ where it is linked, as in link.ld
        .set    PIECES, 6               @ as in build.sh
        .set    FAR, 4
        .set    BYTES_BACK, 28
        .set    SAME, 63
        .text
        .align  2

@ ---- the module SharedCLibrary ----

clib_module:
        .word   0, 0, 0, 0
        .word   c_title - clib_module, c_help - clib_module, 0, 0x80680
        .word   c_entry - clib_module, c_names - clib_module, 0
c_title:
c_names:
        .asciz  "SharedCLibrary"
        .asciz  "LibInitAPCS_A"
        .asciz  "LibInitAPCS_R"
        .asciz  "LibInitModule"
        .byte   0
c_help: .asciz  "Shared C Library\t3.75 (25 Dec 2026) synthrom200"
        .align  2
@ r11 = 0-2: r0-r9 go to and come from the stack.
c_entry:
        stmfd   sp!, {r0-r9, lr}
        bl      library                 @ how much higher it is than linked
        ldr     r2, =ck_connect
        add     r2, r2, r0
        cmp     r0, #0
        ldreq   r0, =library_error
        movne   r0, r11
        movne   r1, sp
        movne   lr, pc
        movne   pc, r2
        cmp     r0, #0
        strne   r0, [sp]
        ldmfd   sp!, {r0-r9, lr}
        orrsne  pc, lr, #0x10000000
        bicseq  pc, lr, #0x10000000

@ ---- the module FPEmulator ----

fpe_module:
        .word   0, 0, 0, 0
        .word   f_title - fpe_module, f_help - fpe_module, 0, 0x40480
        .word   f_entry - fpe_module, f_names - fpe_module, 0
f_title:
f_names:
        .asciz  "FPEmulator"
        .asciz  "Version"
        .byte   0
f_help: .asciz  "Floating Point Emulator\t4.00 (25 Dec 2026) synthrom200"
        .align  2
f_entry:
        cmp     r11, #0
        moveq   r0, #0x400
        bicseq  pc, lr, #0x10000000
        adr     r0, bad_swi
        orrs    pc, lr, #0x10000000
bad_swi:
        .word   0x1E6
        .asciz  "Bad FPEmulator SWI"
        .align  2

@ An undefined instruction, as at fpe_code of fpemod.S, which this goes to: in SVC
@ mode, IRQs off, lr = after the instruction.  On the stack are the address
@ before the one to go on at if it is no floating point instruction, and r12.
        .global fpe_entry
fpe_entry:
        ldr     r12, =library_moved
        ldr     r12, [r12]
        cmp     r12, #0
        addne   pc, r12, #LIBRARY       @ fpe_code is its start
        stmfd   sp!, {r0-r3, lr}        @ the first one
        bic     r0, lr, #0xFC000003
        ldr     r0, [r0, #-4]
        and     r1, r0, #0x0F000000
        cmp     r1, #0x0E000000
        cmpne   r1, #0x0D000000
        cmpne   r1, #0x0C000000
        bne     1f
        and     r1, r0, #0x0F00
        cmp     r1, #0x0100
        cmpne   r1, #0x0200
        bne     1f
        tst     lr, #0x08000000
        moveq   r1, pc                  @ interrupts as they were
        biceq   r1, r1, #0x08000000
        .word   0x0331F000              @ teqeqp r1, #0
        mov     r0, r0
        bl      library
        mov     r1, pc
        orr     r1, r1, #0x08000000
        .word   0xE331F000              @ teqp r1, #0
        cmp     r0, #0
        ldmfdne sp!, {r0-r3, lr}
        bne     fpe_entry
1:      ldmfd   sp!, {r0-r3, lr}        @ not one of ours, or no memory
        ldmfd   sp!, {r12}
        bic     r12, r12, #0xFC000003
        add     r12, r12, #4
        str     r12, [sp, #-4]!
        ldr     r12, [sp, #4]
        ldr     pc, [sp], #8
        .ltorg

@ ---- the unpacker ----

@ void unpack(u32 which, u32 *to): in SVC mode.  The ROM is slow, so the codes and
@ the part that does the work go onto the stack, 2K in all, and that runs there.
        .global unpack, packed_size
unpack:
        stmfd   sp!, {r1, r4-r11, lr}
        mov     r11, sp
        ldr     r2, =packed
        add     r3, r2, r0, lsl #3
        ldmia   r3, {r0, r3}
        add     r0, r0, r2              @ its bits
        add     r3, r3, r1              @ its end
        ldr     r4, [r2], #8 * PIECES   @ the first bits are after the codes
        sub     r4, r4, #8 * PIECES
        bl      stack
        mov     r5, sp
        adr     r2, work
        mov     r4, #work_end - work
        bl      stack
        mov     r2, r5
        mov     lr, pc
        mov     pc, sp
        mov     sp, r11
        ldmfd   sp!, {r1, r4-r11, pc}
stack:  sub     sp, sp, r4              @ r4 bytes from r2 on
1:      subs    r4, r4, #4
        ldr     r6, [r2, r4]
        str     r6, [sp, r4]
        bne     1b
        mov     pc, lr

@ r0 = the next bits, r1 = to, r2 = the codes, r3 = the end, r4 = bits, and below
@ them a 1 and zeros; r5 = how far back the last repeat was.  Keeps r11.
work:   stmfd   sp!, {r1, lr}
        mov     r4, #0x80000000
next:   and     r6, r1, #3              @ there is a code for each byte of a word
        bl      value
        strbhs  r7, [r1], #1
        bhs     more
        bl      number
        add     r9, r7, #2              @ a repeat of so many
        mov     r6, #FAR
        bl      value
        cmp     r7, #SAME
        beq     repeat
        mov     r6, #2                  @ words back
        cmp     r7, #BYTES_BACK
        subhs   r7, r7, #BYTES_BACK
        movhs   r6, #0                  @ or bytes
        bl      number
        add     r7, r7, #1
        mov     r5, r7, lsl r6
repeat: ldrb    r7, [r1, -r5]
        strb    r7, [r1], #1
        subs    r9, r9, #1
        bne     repeat
more:   cmp     r1, r3
        blo     next
        ldmfd   sp!, {r1, lr}           @ the addresses and calls
        sub     r2, r3, r1              @ size
        sub     r5, r1, #LIBRARY        @ how much higher
1:      ldr     r0, [r1]
        sub     r4, r0, #LIBRARY
        cmp     r4, r2
        addlo   r0, r0, r5
        blo     2f
        and     r4, r0, #0xFF000000
        cmp     r4, #0xEB000000         @ BL
        cmpne   r4, #0x1B000000         @ BLNE
        bne     2f
        bic     r0, r0, #0xFF000000
        sub     r6, r0, #LIBRARY / 4
        cmp     r6, r2, lsr #2
        addlo   r0, r0, r5, asr #2
        sub     r0, r0, r1, lsr #2
        sub     r0, r0, #2
        bic     r0, r0, #0xFF000000
        orr     r0, r0, r4
2:      str     r0, [r1], #4
        cmp     r1, r3
        blo     1b
        mov     pc, lr

@ The next value of code r6 -> r7, LO: it stands for a length.  Uses r8, r10,
@ r12.
value:  ldr     r12, [r2, r6, lsl #2]
        add     r12, r12, r2            @ how many there are with 1 bit, 2 bits, ...
        add     r10, r12, #32           @ the values with this many bits
        mov     r7, #0
1:      movs    r4, r4, lsl #1
        ldreq   r4, [r0], #4
        adcseq  r4, r4, r4
        adc     r7, r7, r7
        ldrb    r8, [r12], #1
        cmp     r7, r8
        subhs   r7, r7, r8
        addhs   r10, r10, r8
        bhs     1b
        ldrb    r8, [r12, #15]          @ repeats come first
        cmp     r7, r8
        ldrb    r7, [r10, r7]
        mov     pc, lr
@ The number that value r7 stands for -> r7: 0 to 3, or its two top bits and how
@ many follow.  Uses r8.
number: subs    r8, r7, #4
        movlo   pc, lr
        mov     r8, r8, lsr #1
        and     r7, r7, #1
        orr     r7, r7, #2
1:      movs    r4, r4, lsl #1
        ldreq   r4, [r0], #4
        adcseq  r4, r4, r4
        adc     r7, r7, r7
        subs    r8, r8, #1
        bhs     1b
        mov     pc, lr
work_end:
@ u32 packed_size(u32 which)
packed_size:
        ldr     r1, =packed + 4
        ldr     r0, [r1, r0, lsl #3]
        mov     pc, lr
        .ltorg
