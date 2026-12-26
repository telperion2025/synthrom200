@ SPDX-License-Identifier: Apache-2.0
@ fontmod.S - the header of the module FontManager, its SWIs and commands.
        .syntax unified
        .arch   armv2
        .arm
        .section .modules, "a"
        .word   font_module

        .text
        .align  2
font_module:
        .word   0, 0, 0, 0
        .word   title - font_module, help - font_module, commands - font_module
        .word   0x40080
        .word   swi_entry - font_module, names - font_module, 0
title:  .asciz  "FontManager"
help:   .asciz  "Font Manager\t2.00 (26 Dec 2026) synthrom200"
names:  .asciz  "Font", "CacheAddr", "FindFont", "LoseFont", "ReadDefn", "ReadInfo"
        .asciz  "StringWidth", "Paint", "Caret", "ConverttoOS", "Converttopoints"
        .asciz  "SetFont", "CurrentFont", "FutureFont", "FindCaret", "CharBBox"
        .asciz  "ReadScaleFactor", "SetScaleFactor", "ListFonts", "SetFontColours"
        .asciz  "SetPalette", "ReadThresholds", "SetThresholds", "FindCaretJ"
        .asciz  "StringBBox", "ReadColourTable", "MakeBitmap", "UnCacheFile"
        .asciz  "SetFontMax", "ReadFontMax", "ReadFontPrefix"
        .byte   0
        .align  2
commands:
        .asciz  "FontCat"
        .align  2
        .word   c_cat - font_module, 0x00010000, s_cat - font_module, h_cat - font_module
        .asciz  "FontList"
        .align  2
        .word   c_list - font_module, 0, s_list - font_module, h_list - font_module
        .word   0
h_cat:  .ascii  "*FontCat lists the fonts in a directory, or in those of Font$Path.\r"
s_cat:  .asciz  "Syntax: *FontCat [<directory>]"
h_list: .ascii  "*FontList shows the fonts in use and how full the font cache is.\r"
s_list: .asciz  "Syntax: *FontList"
        .align  2

        .macro  command name, function
\name:
        stmfd   sp!, {lr}
        bl      \function
        cmp     r0, #0
        ldmfd   sp!, {lr}
        orrsne  pc, lr, #0x10000000
        bicseq  pc, lr, #0x10000000
        .endm
        command c_cat, font_cat_command
        command c_list, font_list_command

@ SWI &40080 + r11: font_swi gets the registers and gives an error or 0.
swi_entry:
        stmfd   sp!, {r0-r9, lr}
        mov     r0, sp
        mov     r1, r11
        mov     r2, pc                  @ interrupts on, whatever the caller's
        bic     r2, r2, #0x08000000     @ state
        teqp    r2, #0
        mov     r0, r0
        bl      font_swi
        cmp     r0, #0
        strne   r0, [sp]
        ldmfd   sp!, {r0-r9, lr}
        orrsne  pc, lr, #0x10000000
        bics    pc, lr, #0x10000000
