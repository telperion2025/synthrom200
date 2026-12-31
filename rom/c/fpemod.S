@ SPDX-License-Identifier: Apache-2.0
@ fpemod.S - the floating point emulator: what happens at an undefined
@ instruction.  librarymod.S has the module's header, and comes here.
        .syntax unified
        .arch   armv2
        .arm
@ In SVC mode, IRQs off, lr = after the instruction.  On the stack are the
@ address before the one to go on at if it is no floating point instruction,
@ and r12.  The emulated one may
@ store up to 48 bytes below a stack pointer that is this one, so they are
@ left free.
        .set    FRAME, 192
        .section .first, "ax"           @ at the start of the library
fpe_code:
        ldr     r12, [sp, #4]
        sub     sp, sp, #FRAME - 8
        stmia   sp, {r0-r12}
        add     r0, sp, #52
        stmia   r0, {r13, r14}^
        mov     r0, r0
        str     lr, [sp, #60]
        tst     lr, #3
        movne   r1, #0                  @ from SVC mode: its r13, but its
        addne   r1, sp, #FRAME          @ r14 is lost
        strne   r1, [sp, #52]
        bic     r2, lr, #0xFC000003
        ldr     r0, [r2, #-4]           @ the instruction
        and     r1, r0, #0x0F000000
        cmp     r1, #0x0E000000
        cmpne   r1, #0x0D000000
        cmpne   r1, #0x0C000000
        bne     other
        and     r1, r0, #0x0F00
        cmp     r1, #0x0100
        cmpne   r1, #0x0200
        bne     other
        tst     lr, #0x08000000
        moveq   r1, pc                  @ interrupts as they were
        biceq   r1, r1, #0x08000000
        .word   0x0331F000              @ teqeqp r1, #0
        mov     r1, sp
        bl      fpe_do
        cmp     r0, #1
        bcs     1f
        ldr     lr, [sp, #60]
        tst     lr, #3
        ldmiane sp, {r0-r13}
        movsne  pc, lr
        add     r0, sp, #52
        ldmia   r0, {r13, r14}^
        mov     r0, r0
        ldmia   sp, {r0-r12}
        add     sp, sp, #FRAME
        movs    pc, lr
1:      beq     other                   @ not one of ours
        ldr     lr, [sp, #60]           @ r0 = the error
        str     r0, [sp]
        add     r0, sp, #52
        ldmia   r0, {r13, r14}^
        mov     r0, r0
        ldmia   sp, {r0-r12}
        add     sp, sp, #FRAME
        bic     lr, lr, #0x0C000003     @ in USR mode
        and     lr, lr, #0xFC000000
        adr     r12, 2f
        orr     lr, lr, r12
        movs    pc, lr
2:      swi     0x2B                    @ OS_GenerateError
other:  ldr     lr, [sp, #60]
        ldmia   sp, {r0-r12}
        ldr     r12, [sp, #FRAME - 8]
        add     sp, sp, #FRAME
        bic     r12, r12, #0xFC000003
        add     pc, r12, #4
        .ltorg
