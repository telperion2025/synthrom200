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
        .word   k_file_sector, k_sound, k_sound_word, k_bell
        .word   k_config, k_configure, k_boot
        .word   k_ram_area, k_filing_system
        .word   k_disc_map, k_address, k_set_option
        .word   k_fs_call, k_fs_command, k_fs_look, k_fs_whole, k_fs_base
        .word   k_print, k_print_char, k_print_type, k_print_buffer, k_flush, k_print_go
        .word   k_mode_check, k_first_mode, k_country_byte, k_plug_in, k_modules, k_help, k_syntax, k_tidy
        .word   k_shown, k_set_dir, k_mounted, k_dismount, k_show_char, k_keep_regs, k_plot_sprite
        .word   k_redirect, k_redirect_start, k_redirect_handler, k_redirect_none, k_alias_lines
        .word   k_obey_line, k_obey_end, k_closed, k_out, k_plot, k_input_end, k_escaped
        .word   k_typed, k_next_key, k_byte, k_readline, k_copy_end, k_scrolled
        .word   k_serial_go, k_serial_op, k_serial_byte, k_serial_out, k_escape_char
        .word   k_heap_back, k_heap_grow, k_transient
        .word   k_more, k_env_start, k_env_clear, k_exception
        .word   k_set_var, k_read_var, k_make_vars
        .word   k_buffer, k_unhooked, k_unknown_vdu, k_unknown_plot, k_error, k_new_mode, k_mode_set
        .word   k_flash_colour, k_paged, k_claim_screen, k_more_byte, k_more_word
        .word   k_sprite_op, k_changed, k_dictionary, k_cursor, k_draw_graphic, k_teletext, k_teletext_blank
        .word   k_font_plot, k_font_text
        .word   k_card_module, k_card_of, k_card_claim, k_card_irq, k_card_drop, k_card_settle
        .word   k_run, k_move, k_iic, k_vdu_address, k_colour_blocks, k_csd, k_kept, k_goes_inside, created_choose

@ gs.c: what OS_ReadVduVariables 166 gives.  Keeps all registers and the flags.
        .text
        .global hline_entry
hline_entry:
        stmfd   sp!, {r0-r12, lr}
        bl      hline
        ldmfd   sp!, {r0-r12, pc}^

@ const oserror *fs_enter(u32 routine, u32 private, u32 *r): a routine of a
@ filing system module, with r[0-7] and r12 = private -> r[0-7], r[8] = flags
        .text
        .global fs_enter
fs_enter:
        stmfd   sp!, {r2, r4-r11, lr}
        mov     r10, r0
        mov     r12, r1
        ldmia   r2, {r0-r7}
        teqp    pc, #3                  @ SVC mode, interrupts on
        mov     r0, r0
        mov     lr, pc
        mov     pc, r10
        ldr     r12, [sp], #4
        stmia   r12!, {r0-r7}
        mov     r1, pc
        str     r1, [r12]
        movvc   r0, #0
        ldmfd   sp!, {r4-r11, pc}

@ const oserror *enter_user(u32 code, const char *line, const char *tail,
@ char *work): calls code in user mode with r0 = line, r1 = tail, r12 = work
@ and r13 = its end, 1K later -> 0, or its error
        .text
        .global enter_user
enter_user:
        stmfd   sp!, {r4-r11, lr}
        sub     sp, sp, #8
        stmia   sp, {r13, r14}^         @ those of the program that asked
        mov     r0, r0
        mov     r4, r0
        mov     r0, r1
        mov     r1, r2
        mov     r12, r3
        add     r5, r3, #1024
        adr     r6, 1f
        stmfd   sp!, {r5, r6}
        ldmia   sp, {r13, r14}^
        mov     r0, r0
        add     sp, sp, #8
        movs    pc, r4                  @ interrupts on
1:      movvc   r0, #0
        swi     0x20016                 @ XOS_EnterOS
        ldmia   sp, {r13, r14}^
        mov     r0, r0
        add     sp, sp, #8
        ldmfd   sp!, {r4-r11, pc}

@ void swap_pages(void *a, void *b, u32 size, u32 first, u32 second): what is
@ in two physical pages changes places, then these words go to the MEMC.  The
@ stack can be in one of them.
        .text
        .global swap_pages
swap_pages:
        stmfd   sp!, {r4-r11, lr}
        ldr     r12, [sp, #36]
        teqp    pc, #0x0C000003         @ no interrupts
        mov     r0, r0
1:      ldmia   r0, {r4-r7}
        ldmia   r1, {r8-r11}
        stmia   r0!, {r8-r11}
        stmia   r1!, {r4-r7}
        subs    r2, r2, #16
        bne     1b
        str     r3, [r3]
        str     r12, [r12]
        ldmfd   sp!, {r4-r11, pc}^

@ void fdc_start(u32 write, u32 command, u8 *p, u32 n): gives the floppy disc
@ controller a command, and its bytes come or go by FIQ (fq_fiq of ../irq.h).
@ u32 fdc_stop(void): no more of them -> how many were left.  With IRQs off.
        .text
        .global fdc_start, fdc_stop, fdc_poll
fdc_start:
        stmfd   sp!, {r4, lr}
        ldr     r4, =0x03310000
        teqp    pc, #0x0C000001         @ FIQ mode
        mov     r0, r0
        mov     r8, r4
        mov     r9, r2
        mov     r10, r3
        mov     r12, #0x03200000
        mov     r13, r0
        teqp    pc, #0x08000003         @ SVC mode
        mov     r0, r0
        strb    r1, [r4]
        mov     r2, #0x03200000
        mov     r1, #1
        strb    r1, [r2, #0x38]         @ the controller has a byte, or needs one
        ldmfd   sp!, {r4, pc}
fdc_stop:
        mov     r2, #0x03200000
        mov     r1, #0
        strb    r1, [r2, #0x38]
        teqp    pc, #0x0C000001
        mov     r0, r0
        mov     r0, r10
        teqp    pc, #0x08000003
        mov     r0, r0
        mov     pc, lr
@ void fdc_poll(u32 which): iq_poll or iq_poll_b, which are at C_CALLS
fdc_poll:
        stmfd   sp!, {r4-r11, lr}
        ldr     r3, =0x038759F4
        ldr     r3, [r3, r0, lsl #2]
        mov     lr, pc
        mov     pc, r3
        ldmfd   sp!, {r4-r11, pc}
        .ltorg

@ void hdc_in(u8 *p, u32 port), void hdc_out(const u8 *p, u32 port): a sector
@ from or to the hard disc controller, as a DMA controller would, 16 bits at a
@ time, on both halves of the bus
        .global hdc_in, hdc_out
hdc_in:
        stmfd   sp!, {r4, r5, lr}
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

@ screen.h: void vdu_scroll(u32 down): vd_scroll of ../vdu.h, at C_CALLS + 32
        .global vdu_scroll
vdu_scroll:
        stmfd   sp!, {r4-r11, lr}
        ldr     r11, =0x01800400
        mov     r10, #0x780
        ldr     r3, =0x03875A14
        mov     lr, pc
        ldr     pc, [r3]
        ldmfd   sp!, {r4-r11, pc}

@ hooks.h: u32 vector(u32 v, u32 *r): iq_vector, which is at C_CALLS + 28
        .global vector
vector: stmfd   sp!, {r1, r4-r11, lr}
        mov     r12, r0
        mov     r11, r1
        ldmia   r11, {r0-r9}
        ldr     r10, =0x03875A10
        mov     lr, pc
        ldr     pc, [r10]
        ldr     r11, [sp], #4
        stmia   r11!, {r0-r9}
        mov     r0, pc
        str     r0, [r11]
        mov     r0, r12
        ldmfd   sp!, {r4-r11, pc}
        .ltorg

@ more.h: the handlers of a program
        .global handler_enter, exception_enter
handler_enter:
        ldr     sp, =0x01C02000         @ SVC_STACK in ../mksynthrom.c
        mov     r12, r1
        teqp    pc, #0x08000003         @ SVC mode, IRQs off
        mov     pc, r0
exception_enter:
        mov     sp, r0
        str     r1, [sp, #-4]
        ldmfd   sp!, {r0-r12, lr}
        ldr     pc, [sp, #-60]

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
