@ SPDX-License-Identifier: Apache-2.0
@ graphmod.S - the headers of the modules ColourTrans, Draw and Hourglass and
@ their SWIs, and the calls into the VDU drivers that Draw needs.
        .syntax unified
        .arch   armv2
        .arm
        .section .modules, "a"
        .word   colour_module, draw_module, hourglass_module

        .text
        .macro  module name, chunk, function
        .align  2
\name\()_module:
        .word   0, 0, 0, 0
        .word   \name\()_title - \name\()_module, \name\()_help - \name\()_module, 0
        .word   \chunk
        .word   \name\()_entry - \name\()_module, \name\()_names - \name\()_module, 0
\name\()_entry:                         @ r11 = the number in the chunk
        stmfd   sp!, {r12, lr}
        ldr     r12, =\function
        b       enter
        .ltorg
        .endm
        module  colour, 0x40740, colour_swi
        module  draw, 0x40700, draw_swi
        module  hourglass, 0x406C0, hourglass_swi

@ The function at r12 gets the registers and gives an error or 0.
        .global swi_enter
swi_enter:
enter:
        stmfd   sp!, {r0-r9}
        mov     r0, sp
        mov     r1, r11
        mov     r2, pc                  @ interrupts on, whatever the caller's
        bic     r2, r2, #0x08000000     @ state
        teqp    r2, #0
        mov     r0, r0
        mov     lr, pc
        mov     pc, r12
        cmp     r0, #0
        strne   r0, [sp]
        ldmfd   sp!, {r0-r9, r12, lr}
        orrsne  pc, lr, #0x10000000
        bics    pc, lr, #0x10000000

colour_title:   .asciz  "ColourTrans"
colour_help:    .asciz  "Colour Selection\t2.00 (27 Dec 2026) synthrom200"
colour_names:   .asciz  "ColourTrans", "SelectTable", "SelectGCOLTable", "ReturnGCOL"
        .asciz  "SetGCOL", "ReturnColourNumber", "ReturnGCOLForMode"
        .asciz  "ReturnColourNumberForMode", "ReturnOppGCOL", "SetOppGCOL"
        .asciz  "ReturnOppColourNumber", "ReturnOppGCOLForMode"
        .asciz  "ReturnOppColourNumberForMode", "GCOLToColourNumber"
        .asciz  "ColourNumberToGCOL", "ReturnFontColours", "SetFontColours"
        .asciz  "InvalidateCache"
        .byte   0
draw_title:     .asciz  "Draw"
draw_help:      .asciz  "Drawing\t\t2.00 (27 Dec 2026) synthrom200"
draw_names:     .asciz  "Draw", "ProcessPath", "ProcessPathFP", "Fill", "FillFP"
        .asciz  "Stroke", "StrokeFP", "StrokePath", "StrokePathFP"
        .asciz  "FlattenPath", "FlattenPathFP", "TransformPath", "TransformPathFP"
        .byte   0
hourglass_title: .asciz "Hourglass"
hourglass_help: .asciz  "Hourglass\t2.00 (27 Dec 2026) synthrom200"
hourglass_names: .asciz "Hourglass", "On", "Off", "Smash", "Start", "Percentage", "LEDs"
        .byte   0
        .align  2

@ void draw_colour(void): spans get the graphics colour and action.
@ void draw_span(int x0, int x1, int y): pixels, inside the graphics window.
@ gp_set and gp_span of ../vdu.h are at C_CALLS + 8.
@ void draw_colour_as(u32 action, u32 word): or those
        .global draw_colour, draw_span, draw_colour_as
draw_colour:
        stmfd   sp!, {r4-r11, lr}
        ldr     r11, =0x01800400
        ldr     r0, [r11, #0x40]        @ VD_GFA, VD_GFW
        ldr     r1, [r11, #0x38]
set:    ldr     r3, =0x038759FC
        b       call
draw_colour_as:
        stmfd   sp!, {r4-r11, lr}
        ldr     r11, =0x01800400
        b       set
draw_span:
        stmfd   sp!, {r4-r11, lr}
        ldr     r11, =0x01800400
        ldr     r3, =0x03875A00
call:   ldr     r12, [r3]
        mov     lr, pc
        mov     pc, r12
        ldmfd   sp!, {r4-r11, pc}
        .ltorg
