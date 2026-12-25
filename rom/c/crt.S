@ SPDX-License-Identifier: Apache-2.0
@ crt.S - what C code needs below it: calling SWIs, division, copying and
@ jumps.  For the ARM2: 26 bit addresses, no half words, no long multiply.
        .syntax unified
        .arch   armv2
        .arm
        .text

@ const oserror *swi(u32 number, u32 *r)
        .global swi
swi:
        stmfd   sp!, {r1, r4-r11, lr}
        ldr     r3, =0xE1A0F00B         @ mov pc, r11
        orr     r2, r0, #0xEF000000
        orr     r2, r2, #0x20000
        stmfd   sp!, {r2, r3}
        mov     r10, r1
        adr     r11, 1f
        ldmia   r10, {r0-r9}
        mov     pc, sp
1:      ldr     r11, [sp, #8]
        stmia   r11!, {r0-r9}
        movvc   r0, #0
        mov     r2, pc
        str     r2, [r11]
        add     sp, sp, #12
        ldmfd   sp!, {r4-r11, pc}

@ u32 os(u32 number, u32 r0, u32 r1, u32 r2, u32 r3): X form, gives r0
        .global os
os:
        stmfd   sp!, {r4-r11, lr}
        ldr     r4, [sp, #36]
        ldr     r5, =0xE1A0F00B
        orr     r12, r0, #0xEF000000
        orr     r12, r12, #0x20000
        stmfd   sp!, {r5}
        stmfd   sp!, {r12}
        adr     r11, 1f
        mov     r0, r1
        mov     r1, r2
        mov     r2, r3
        mov     r3, r4
        mov     r4, #0
        mov     r5, #0
        mov     pc, sp
1:      add     sp, sp, #8
        ldmfd   sp!, {r4-r11, pc}

@ int jump_set(u32 *), void jump_to(u32 *, int)
        .global jump_set, jump_to
jump_set:
        stmia   r0, {r4-r11, sp, lr}
        mov     r0, #0
        mov     pc, lr
jump_to:
        ldmia   r0, {r4-r11, sp, lr}
        mov     r0, r1
        mov     pc, lr

@ r0 / r1, unsigned: r0 = quotient, r1 = remainder
        .global __aeabi_uidiv, __aeabi_uidivmod, __aeabi_idiv, __aeabi_idivmod
__aeabi_uidiv:
__aeabi_uidivmod:
        cmp     r1, #0
        moveq   r0, #0
        moveq   pc, lr
        mov     r2, r1                  @ shifted divisor
        mov     r3, #1
        cmp     r2, r0
        bhs     2f
1:      cmp     r2, #0x80000000
        cmplo   r2, r0
        movlo   r2, r2, lsl #1
        movlo   r3, r3, lsl #1
        blo     1b
2:      mov     r12, #0
3:      cmp     r0, r2
        subhs   r0, r0, r2
        orrhs   r12, r12, r3
        movs    r3, r3, lsr #1
        movne   r2, r2, lsr #1
        bne     3b
        mov     r1, r0
        mov     r0, r12
        mov     pc, lr
__aeabi_idiv:
__aeabi_idivmod:                        @ the remainder has the sign of r0
        stmfd   sp!, {r4, lr}
        and     r4, r0, #0x80000000
        eor     r4, r4, r1, lsr #1      @ bit 31: remainder, 30 (eor 31): quotient
        cmp     r0, #0
        rsblt   r0, r0, #0
        cmp     r1, #0
        rsblt   r1, r1, #0
        bl      __aeabi_uidivmod
        teq     r4, r4, lsl #1          @ N: bit 31 differs from bit 30
        rsbmi   r0, r0, #0
        tst     r4, #0x80000000
        rsbne   r1, r1, #0
        ldmfd   sp!, {r4, pc}

@ 64 bits, r0 = low
        .global __aeabi_lmul, __aeabi_llsl, __aeabi_llsr, __aeabi_lasr
__aeabi_lmul:                           @ (r1:r0) * (r3:r2)
        stmfd   sp!, {r4-r6, lr}
        mul     r4, r1, r2
        mul     r12, r3, r0
        add     r4, r4, r12             @ what goes to the high word only
        mov     r5, r0, lsr #16         @ a = r5 r0, b = r6 r2
        mov     r6, r2, lsr #16
        bic     r0, r0, r5, lsl #16
        bic     r2, r2, r6, lsl #16
        mul     r1, r5, r6              @ high
        mul     r3, r0, r6
        mul     r12, r5, r2
        mul     lr, r0, r2              @ low
        adds    r3, r3, r12
        addcs   r1, r1, #0x10000
        adds    r0, lr, r3, lsl #16
        adc     r1, r1, r3, lsr #16
        add     r1, r1, r4
        ldmfd   sp!, {r4-r6, pc}
__aeabi_llsl:
        subs    r3, r2, #32
        rsb     r12, r2, #32
        movmi   r1, r1, lsl r2
        orrmi   r1, r1, r0, lsr r12
        movpl   r1, r0, lsl r3
        mov     r0, r0, lsl r2
        mov     pc, lr
__aeabi_llsr:
        subs    r3, r2, #32
        rsb     r12, r2, #32
        movmi   r0, r0, lsr r2
        orrmi   r0, r0, r1, lsl r12
        movpl   r0, r1, lsr r3
        mov     r1, r1, lsr r2
        mov     pc, lr
__aeabi_lasr:
        subs    r3, r2, #32
        rsb     r12, r2, #32
        movmi   r0, r0, lsr r2
        orrmi   r0, r0, r1, lsl r12
        movpl   r0, r1, asr r3
        mov     r1, r1, asr r2
        mov     pc, lr

@ u64 / u64: r1:r0 / r3:r2 -> quotient r1:r0, remainder r3:r2
        .global __aeabi_uldivmod
__aeabi_uldivmod:
        stmfd   sp!, {r4-r8, lr}
        mov     r4, #0                  @ r5:r4 = remainder
        mov     r5, #0
        mov     r6, #64
1:      adds    r0, r0, r0
        adcs    r1, r1, r1
        adcs    r4, r4, r4
        adcs    r5, r5, r5
        mov     r12, #0
        movcs   r12, #1
        subs    r7, r4, r2
        sbcs    r8, r5, r3
        orrcs   r12, r12, #1
        cmp     r12, #0
        movne   r4, r7
        movne   r5, r8
        orrne   r0, r0, #1
        subs    r6, r6, #1
        bne     1b
        mov     r2, r4
        mov     r3, r5
        ldmfd   sp!, {r4-r8, pc}

@ void *mem_copy(void *to, const void *from, u32 n)
        .global mem_copy, memcpy, memmove, mem_set, memset
mem_copy:
memcpy:
memmove:
        cmp     r0, r1
        moveq   pc, lr
        stmfd   sp!, {r0, r4-r9, lr}
        bhi     5f
        orr     r3, r0, r1
        tst     r3, #3
        bne     3f
1:      subs    r2, r2, #32
        ldmiahs r1!, {r3-r9, r12}
        stmiahs r0!, {r3-r9, r12}
        bhs     1b
        add     r2, r2, #32
2:      subs    r2, r2, #4
        ldrhs   r3, [r1], #4
        strhs   r3, [r0], #4
        bhs     2b
        add     r2, r2, #4
3:      subs    r2, r2, #1
        ldrbhs  r3, [r1], #1
        strbhs  r3, [r0], #1
        bhs     3b
        ldmfd   sp!, {r0, r4-r9, pc}
5:      add     r0, r0, r2              @ from the end
        add     r1, r1, r2
        orr     r3, r0, r1
        orr     r3, r3, r2
        tst     r3, #3
        bne     7f
6:      subs    r2, r2, #4
        ldrhs   r3, [r1, #-4]!
        strhs   r3, [r0, #-4]!
        bhs     6b
        ldmfd   sp!, {r0, r4-r9, pc}
7:      subs    r2, r2, #1
        ldrbhs  r3, [r1, #-1]!
        strbhs  r3, [r0, #-1]!
        bhs     7b
        ldmfd   sp!, {r0, r4-r9, pc}
mem_set:
memset:
        mov     r3, r0
        and     r1, r1, #255
        orr     r1, r1, r1, lsl #8
        orr     r1, r1, r1, lsl #16
1:      tst     r3, #3
        beq     2f
        subs    r2, r2, #1
        movlo   pc, lr
        strb    r1, [r3], #1
        b       1b
2:      subs    r2, r2, #4
        strhs   r1, [r3], #4
        bhs     2b
        adds    r2, r2, #4
3:      subs    r2, r2, #1
        strbhs  r1, [r3], #1
        bhs     3b
        mov     pc, lr

        .global mem_cmp, str_len
mem_cmp:
1:      subs    r2, r2, #1
        movlo   r0, #0
        movlo   pc, lr
        ldrb    r3, [r0], #1
        ldrb    r12, [r1], #1
        subs    r3, r3, r12
        beq     1b
        mov     r0, r3
        mov     pc, lr
str_len:
        mov     r1, r0
1:      ldrb    r2, [r0], #1
        cmp     r2, #0
        bne     1b
        sub     r0, r0, r1
        sub     r0, r0, #1
        mov     pc, lr
        .ltorg
