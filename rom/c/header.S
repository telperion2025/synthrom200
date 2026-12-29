@ SPDX-License-Identifier: Apache-2.0
@ header.S - macros for the headers of modules and their tables of commands.
@ The tables are in .text 0; what they point to follows in .text 1.

        .macro  header m, title, help, service=0, chunk=0, init=0
        .text   0
        .align  2
        .global \m\()_module
\m\()_module:
        .if     \init
        .word   0, \m\()_init - \m\()_module, \m\()_final - \m\()_module
        .else
        .word   0, 0, 0
        .endif
        .if     \service
        .word   \m\()_entry - \m\()_module
        .else
        .word   0
        .endif
        .word   \m\()_title - \m\()_module, \m\()_help - \m\()_module
        .word   \m\()_commands - \m\()_module, \chunk
        .if     \chunk
        .word   \m\()_entry - \m\()_module, \m\()_names - \m\()_module, 0
        .else
        .word   0, 0, 0
        .endif
\m\()_title: .asciz "\title"
\m\()_help: .asciz  "\help"
        .align  2
\m\()_commands:
        .endm

@ A command of module m: its function, which gets the rest of the line and
@ gives 0 or an error, the fewest and the most words, what follows its name
@ (after a space), and what it does
        .macro  entry m, name, function, least, most, words, about, flags=0
        .asciz  "\name"
        .align  2
        .word   L\@code - \m\()_module, \flags | \most << 16 | \least
        .word   L\@syntax - \m\()_module, L\@help - \m\()_module
        .text   1
L\@help: .ascii "*\name \about\r"
L\@syntax: .asciz "Syntax: *\name\words"
        .align  2
L\@code:
        str     lr, [sp, #-4]!
        bl      \function
        b       command_end
        .text   0
        .endm

        .text   1
command_end:
        cmp     r0, #0
        ldr     lr, [sp], #4
        orrsne  pc, lr, #0x10000000
        bicseq  pc, lr, #0x10000000
        .text   0
