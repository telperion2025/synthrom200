@ SPDX-License-Identifier: Apache-2.0
@ desktopmod.S - headers of the modules Desktop, Filer and TaskManager.
        .syntax unified
        .arch   armv2
        .arm
        .section .modules, "a"
        .word   filer_module, manager_module
        .section .modules.first, "a"
        .word   desktop_module

        .text
        .align  2
desktop_module:
        .word   0, 0, 0, 0
        .word   d_title - desktop_module, d_help - desktop_module
        .word   d_commands - desktop_module, 0, 0, 0, 0
filer_module:
        .word   0, 0, 0, 0
        .word   f_title - filer_module, f_help - filer_module
        .word   f_commands - filer_module, 0, 0, 0, 0
manager_module:
        .word   0, 0, 0, 0
        .word   m_title - manager_module, m_help - manager_module
        .word   0
        .word   0x42680
        .word   manager_entry - manager_module
        .word   m_names - manager_module
        .word   0
d_title:
        .asciz  "Desktop"
d_help: .asciz  "Desktop\t\t2.00 (25 Dec 2026) synthrom200"
f_title:
        .asciz  "Filer"
f_help: .asciz  "Filer\t\t2.00 (25 Dec 2026) synthrom200"
m_title:
        .asciz  "TaskManager"
m_help: .asciz  "Task Manager\t2.00 (25 Dec 2026) synthrom200"
m_names:
        .asciz  "TaskManager"
        .asciz  "TaskNameFromHandle"
        .asciz  "EnumerateTasks"
        .asciz  "Shutdown"
        .byte   0
        .align  2
d_commands:
        .asciz  "Desktop"
        .align  2
        .word   c_desktop - desktop_module
        .word   0x00FF0000
        .word   s_desktop - desktop_module
        .word   h_desktop - desktop_module
        .word   0
f_commands:
        .asciz  "Filer_OpenDir"
        .align  2
        .word   c_opendir - filer_module
        .word   0x00010001
        .word   s_opendir - filer_module
        .word   h_opendir - filer_module
        .asciz  "Filer_CloseDir"
        .align  2
        .word   c_closedir - filer_module
        .word   0x00010001
        .word   s_closedir - filer_module
        .word   h_closedir - filer_module
        .asciz  "Filer_Run"
        .align  2
        .word   c_run - filer_module
        .word   0x00FF0001
        .word   s_run - filer_module
        .word   h_run - filer_module
        .asciz  "Filer_Boot"
        .align  2
        .word   c_boot - filer_module
        .word   0x00010001
        .word   s_boot - filer_module
        .word   h_boot - filer_module
        .word   0
h_desktop:
        .ascii  "*Desktop starts the desktop, and in it a command or those of a file.\r"
s_desktop:
        .asciz  "Syntax: *Desktop [<command> | -File <filename>]"
h_opendir:
        .ascii  "*Filer_OpenDir opens a window with the files of a directory.\r"
s_opendir:
        .asciz  "Syntax: *Filer_OpenDir <directory>"
h_closedir:
        .ascii  "*Filer_CloseDir closes the window of a directory.\r"
s_closedir:
        .asciz  "Syntax: *Filer_CloseDir <directory>"
h_run:  .ascii  "*Filer_Run runs a file or application in the desktop.\r"
s_run:  .asciz  "Syntax: *Filer_Run <object>"
h_boot: .ascii  "*Filer_Boot makes an application known to the desktop.\r"
s_boot: .asciz  "Syntax: *Filer_Boot <application>"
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
        command c_desktop, desktop_command
        command c_opendir, filer_open_command
        command c_closedir, filer_close_command
        command c_run, filer_run_command
        command c_boot, filer_boot_command

manager_entry:
        stmfd   sp!, {r0-r9, lr}
        mov     r0, sp
        mov     r1, r11
        bl      manager_swi
        cmp     r0, #0
        strne   r0, [sp]
        ldmfd   sp!, {r0-r9, lr}
        orrsne  pc, lr, #0x10000000
        bics    pc, lr, #0x10000000

@ Calls a function that never returns, on an empty stack.
        .global fresh_stack
fresh_stack:
        ldr     sp, =0x01C02000         @ SVC_STACK in mksynthrom.c
        mov     lr, #0
        mov     pc, r0
        .ltorg
