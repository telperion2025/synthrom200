@ SPDX-License-Identifier: Apache-2.0
@ CardLdr.S - the loader of the expansion card scripts/testcard.c, written from
@ the public description of loaders.  The code space is what follows the first
@ 2K of the ROM, and then the RAM.
@ r0 = byte, r1 = address, r11 = combined hardware address, r12 -> a word
        .syntax unified
        .arch   armv2
        .set    WINDOW, 0x800
        .set    ROM_END, 0x20000 - WINDOW
        .set    RAM_END, 0x28000 - WINDOW
        .section .start, "ax"
base:   b       read
        b       write
        b       reset
@ CallLoader: r0 + r1, r2 = what the first call was, and how many of these there
@ have been, from r12's word
        add     r0, r0, r1
        ldr     r3, [r12]
        add     r3, r3, #1
        str     r3, [r12]
        mov     r1, r3
        ldr     r2, first
        bics    pc, lr, #0x10000000
first:  .word   -1                      @ address, + &40000000 for a write, &80000000: reset

note:   ldr     r3, first
        cmn     r3, #1
        streq   r2, first
        mov     pc, lr
@ r10 = the base of the card, the latch = the page of r1, r2 = the place there
page:   ldr     r3, =0x03FFF000
        and     r10, r11, r3
        add     r2, r1, #WINDOW
        mov     r2, r2, lsr #11
        add     r3, r10, #0x3000
        strb    r2, [r3]
        mov     r2, r1, lsl #21
        mov     r2, r2, lsr #21
        mov     pc, lr
read:   str     lr, [sp, #-4]!
        mov     r2, r1
        bl      note
        cmp     r1, #RAM_END & 0xFF000
        ldr     lr, [sp], #4
        adrhs   r0, too_big
        orrshs  pc, lr, #0x10000000
        str     lr, [sp, #-4]!
        bl      page
        ldrb    r0, [r10, r2, lsl #2]
        ldr     lr, [sp], #4
        bics    pc, lr, #0x10000000
write:  str     lr, [sp, #-4]!
        orr     r2, r1, #0x40000000
        bl      note
        ldr     r3, =ROM_END
        cmp     r1, r3
        ldr     lr, [sp], #4
        adrlo   r0, not_ram
        orrslo  pc, lr, #0x10000000
        cmp     r1, #RAM_END & 0xFF000
        movhs   r0, #0                  @ allowed, when there is no room for a text
        orrshs  pc, lr, #0x10000000
        str     lr, [sp, #-4]!
        bl      page
        strb    r0, [r10, r2, lsl #2]
        ldr     lr, [sp], #4
        bics    pc, lr, #0x10000000
reset:  str     lr, [sp, #-4]!
        mov     r2, #0x80000000
        bl      note
        ldr     r3, =0x03FFF000
        and     r3, r11, r3
        mov     r2, #0                  @ page 0
        add     r3, r3, #0x3000
        strb    r2, [r3]
        ldr     lr, [sp], #4
        bics    pc, lr, #0x10000000
        .align  2
too_big:
        .word   0x584
        .asciz  "Address too big"
        .align  2
not_ram:
        .word   0x583
        .asciz  "Read only device"
        .align  2
        .ltorg
