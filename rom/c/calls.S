@ SPDX-License-Identifier: Apache-2.0
@ calls.S - addresses of the C functions that mksynthrom.c calls, in the
@ order of kernel_calls in ../kernel.h.
        .syntax unified
        .arch   armv2
        .arm
        .section .kernel, "a"
        .word   k_start, k_mode, k_vsync, k_hide_cursor
        .word   k_mouse_move, k_mouse_button, k_mouse, k_word21
        .word   k_byte106, k_vdu23, k_cursors, k_flush_mouse
        .word   k_read_map, k_set_map, k_program_end
        .word   k_ecf_origin, k_path, fpe_entry
        .word   k_fault, k_fscontrol
        .word   k_name, k_drive, k_disc_name, k_resolve, k_read_dir
        .word   k_write_dir, k_allocate, k_extend, k_release, k_save
        .word   k_delete, k_mkdir, k_rename, k_compact
        .word   k_hard, k_sound, k_sound_word, k_bell
        .word   k_config, k_configure, k_boot
        .word   k_ram_area, k_filing_system

@ int disc_sector(u32 write, u32 sector, u8 *p): x_read or x_write of
@ ../mksynthrom.c, which are at DISC_CALLS
        .text
        .global disc_sector
disc_sector:
        stmfd   sp!, {r4-r11, lr}
        mov     r5, r1
        mov     r7, r2
        ldr     r3, =0x038759F4
        ldr     r3, [r3, r0, lsl #2]
        mov     lr, pc
        mov     pc, r3
        ldmfd   sp!, {r4-r11, pc}
        .ltorg

@ void hdc_in(u8 *p), void hdc_out(const u8 *p): a sector from or to the hard
@ disc controller, as a DMA controller would, 16 bits at a time
        .global hdc_in, hdc_out
hdc_in:
        stmfd   sp!, {r4, r5, lr}
        ldr     r1, =0x032D0008
        mov     r2, #64
        tst     r0, #3
        bne     2f
1:      ldr     r3, [r1]
        ldr     r4, [r1]
        mov     r3, r3, lsl #16
        mov     r3, r3, lsr #16
        orr     r3, r3, r4, lsl #16
        str     r3, [r0], #4
        subs    r2, r2, #1
        bne     1b
        ldmfd   sp!, {r4, r5, pc}
2:      mov     r2, #128
3:      ldr     r3, [r1]
        strb    r3, [r0], #1
        mov     r3, r3, lsr #8
        strb    r3, [r0], #1
        subs    r2, r2, #1
        bne     3b
        ldmfd   sp!, {r4, r5, pc}
hdc_out:
        stmfd   sp!, {r4, r5, lr}
        ldr     r1, =0x032D0028         @ data on both halves of the bus
        mov     r2, #64
        tst     r0, #3
        bne     2f
1:      ldr     r3, [r0], #4
        mov     r4, r3, lsl #16
        orr     r4, r4, r4, lsr #16
        str     r4, [r1]
        mov     r3, r3, lsr #16
        orr     r3, r3, r3, lsl #16
        str     r3, [r1]
        subs    r2, r2, #1
        bne     1b
        ldmfd   sp!, {r4, r5, pc}
2:      mov     r2, #128
3:      ldrb    r3, [r0], #1
        ldrb    r4, [r0], #1
        orr     r3, r3, r4, lsl #8
        orr     r3, r3, r3, lsl #16
        str     r3, [r1]
        subs    r2, r2, #1
        bne     3b
        ldmfd   sp!, {r4, r5, pc}

        .global irqs_off, irqs_back
irqs_off:
        mov     r0, pc
        orr     r1, r0, #0x08000000
        .word   0xE331F000              @ teqp r1, #0
        mov     pc, lr
irqs_back:
        .word   0xE330F000              @ teqp r0, #0
        mov     r0, r0
        mov     pc, lr
        .ltorg
