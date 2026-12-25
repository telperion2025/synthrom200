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
