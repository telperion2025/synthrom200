@ SPDX-License-Identifier: Apache-2.0
@ loader.S - the loader of the card: it reads the ROM after its first 2K, a
@ page at a time.  Written from the public description of loaders.
@ r0 = byte, r1 = address, r11 = combined hardware address
        .syntax unified
        .arch   armv2
        .section .start, "ax"
        b       read
        b       write
        b       reset
        adr     r0, no                  @ there is nothing to call
        orrs    pc, lr, #0x10000000
read:   add     r2, r1, #0x800
        cmp     r2, #0x80000
        adrhs   r0, no
        orrshs  pc, lr, #0x10000000
        ldr     r3, space
        and     r3, r11, r3
        mov     r0, r2, lsr #11
        add     r0, r0, r0, lsl #16
        add     r3, r3, #0x3000
        str     r0, [r3]
        sub     r3, r3, #0x3000
        mov     r2, r2, lsl #21
        ldrb    r0, [r3, r2, lsr #19]
        bics    pc, lr, #0x10000000
write:  adr     r0, no
        orrs    pc, lr, #0x10000000
reset:  ldr     r3, space
        and     r3, r11, r3
        mov     r2, #0
        add     r3, r3, #0x3000
        str     r2, [r3]
        bics    pc, lr, #0x10000000
space:  .word   0x03FFF000
no:     .word   0x583
        .asciz  "This is read only"
        .align  2
