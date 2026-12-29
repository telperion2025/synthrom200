@ SPDX-License-Identifier: Apache-2.0
@ wimpmod.S - the window manager's module header, its SWIs, and going from one
@ task to another.
        .syntax unified
        .arch   armv2
        .arm
        .section .modules, "a"
        .word   wimp_module

        .text
        .align  2
wimp_module:
        .word   0
        .word   0
        .word   0
        .word   0
        .word   title - wimp_module
        .word   help - wimp_module
        .word   commands - wimp_module
        .word   0x400C0
        .word   swi_entry - wimp_module
        .word   names - wimp_module
        .word   0
title:  .asciz  "WindowManager"
help:   .asciz  "Window Manager\t2.00 (25 Dec 2026) synthrom200"
names:  .asciz  "Wimp"
        .asciz  "Initialise"
        .asciz  "CreateWindow"
        .asciz  "CreateIcon"
        .asciz  "DeleteWindow"
        .asciz  "DeleteIcon"
        .asciz  "OpenWindow"
        .asciz  "CloseWindow"
        .asciz  "Poll"
        .asciz  "RedrawWindow"
        .asciz  "UpdateWindow"
        .asciz  "GetRectangle"
        .asciz  "GetWindowState"
        .asciz  "GetWindowInfo"
        .asciz  "SetIconState"
        .asciz  "GetIconState"
        .asciz  "GetPointerInfo"
        .asciz  "DragBox"
        .asciz  "ForceRedraw"
        .asciz  "SetCaretPosition"
        .asciz  "GetCaretPosition"
        .asciz  "CreateMenu"
        .asciz  "DecodeMenu"
        .asciz  "WhichIcon"
        .asciz  "SetExtent"
        .asciz  "SetPointerShape"
        .asciz  "OpenTemplate"
        .asciz  "CloseTemplate"
        .asciz  "LoadTemplate"
        .asciz  "ProcessKey"
        .asciz  "CloseDown"
        .asciz  "StartTask"
        .asciz  "ReportError"
        .asciz  "GetWindowOutline"
        .asciz  "PollIdle"
        .asciz  "PlotIcon"
        .asciz  "SetMode"
        .asciz  "SetPalette"
        .asciz  "ReadPalette"
        .asciz  "SetColour"
        .asciz  "SendMessage"
        .asciz  "CreateSubMenu"
        .asciz  "SpriteOp"
        .asciz  "BaseOfSprites"
        .asciz  "BlockCopy"
        .asciz  "SlotSize"
        .asciz  "ReadPixTrans"
        .asciz  "ClaimFreeMemory"
        .asciz  "CommandWindow"
        .asciz  "TextColour"
        .asciz  "TransferBlock"
        .asciz  "ReadSysInfo"
        .asciz  "SetFontColours"
        .byte   0
        .align  2
commands:
        .asciz  "WimpSlot"
        .align  2
        .word   slot_command - wimp_module
        .word   0x000A0001
        .word   slot_syntax - wimp_module
        .word   slot_help - wimp_module
        .asciz  "WimpTask"
        .align  2
        .word   task_command - wimp_module
        .word   0x00FF0001
        .word   task_syntax - wimp_module
        .word   task_help - wimp_module
        .asciz  "IconSprites"
        .align  2
        .word   sprites_command - wimp_module
        .word   0x00010001
        .word   sprites_syntax - wimp_module
        .word   sprites_help - wimp_module
        .asciz  "Pointer"
        .align  2
        .word   pointer_command - wimp_module
        .word   0x00010000
        .word   pointer_syntax - wimp_module
        .word   pointer_help - wimp_module
        .asciz  "WimpPalette"
        .align  2
        .word   palette_command - wimp_module
        .word   0x00010001
        .word   palette_syntax - wimp_module
        .word   palette_help - wimp_module
        .word   0
palette_help:
        .ascii  "*WimpPalette gives the desktop the colours in a file of type Palette.\r"
palette_syntax:
        .asciz  "Syntax: *WimpPalette <file name>"
slot_help:
        .ascii  "*WimpSlot sets how much memory the task, or the next one, gets.\r"
slot_syntax:
        .asciz  "Syntax: *WimpSlot [[-min] <size>[K]] [[-max] <size>[K]] [[-next] <size>[K]]"
task_help:
        .ascii  "*WimpTask starts a task in the desktop.\r"
task_syntax:
        .asciz  "Syntax: *WimpTask <command>"
sprites_help:
        .ascii  "*IconSprites adds the sprites of a file to those for icons.\r"
sprites_syntax:
        .asciz  "Syntax: *IconSprites <file name>"
pointer_help:
        .ascii  "*Pointer turns the mouse pointer on, or off.\r"
pointer_syntax:
        .asciz  "Syntax: *Pointer [0|1]"
        .align  2

@ r0 = the rest of the line, r1 = number of parameters
        .macro  command name, function
\name:
        stmfd   sp!, {lr}
        bl      \function
        cmp     r0, #0
        ldmfd   sp!, {lr}
        orrsne  pc, lr, #0x10000000
        bicseq  pc, lr, #0x10000000
        .endm
        command slot_command, wimp_slot_command
        command task_command, wimp_task_command
        command sprites_command, wimp_sprites_command
        command pointer_command, wimp_pointer_command
        command palette_command, wimp_palette_command

@ SWI &400C0 + r11: wimp_swi gets the registers and gives an error or 0.
swi_entry:
        stmfd   sp!, {r0-r9, lr}
        mov     r0, sp
        mov     r1, r11
        mov     r2, pc                  @ interrupts on, whatever the caller's
        bic     r2, r2, #0x08000000     @ state
        teqp    r2, #0
        mov     r0, r0
        bl      wimp_swi
        cmp     r0, #0
        strne   r0, [sp]
        ldmfd   sp!, {r0-r9, lr}
        orrsne  pc, lr, #0x10000000
        bics    pc, lr, #0x10000000

@ On WrchV: the text window of a program opens before what it prints.
        .global wrch_entry
wrch_entry:
        stmfd   sp!, {r0-r3, r12, lr}
        bl      wimp_wrch
        ldmfd   sp!, {r0-r3, r12, lr}
        mov     pc, lr

        .set    T_SP, 0                 @ from task.sp
        .set    T_USR, 4
        .set    T_ROOM, 12
        .set    T_STACK, 16
        .set    SVC_STACK, 0x01C02000

@ void task_switch(task *from, task *to): keeps the stack of this mode in
@ from->stack (from->room bytes; the caller has made sure that it fits) and
@ goes on with that of the other task.
        .global task_switch, task_start, task_resume, stack_used
task_switch:
        stmfd   sp!, {r4-r11, lr}
        mov     r4, r1
        bl      save
        mov     r0, r4
task_resume:
        ldr     r1, =task_sp
        ldr     r1, [r1]
        add     r0, r0, r1
        ldr     r2, [r0, #T_SP]
        mov     sp, r2
        ldr     r1, [r0, #T_STACK]
        ldr     r3, =SVC_STACK
1:      cmp     r2, r3
        ldrlo   r12, [r1], #4
        strlo   r12, [r2], #4
        blo     1b
        add     r1, r0, #T_USR
        ldmia   r1, {r13, r14}^
        mov     r0, r0
        ldmfd   sp!, {r4-r11, pc}
save:                                   @ r0 = task
        ldr     r1, =task_sp
        ldr     r1, [r1]
        add     r0, r0, r1
        str     sp, [r0, #T_SP]
        add     r1, r0, #T_USR
        stmia   r1, {r13, r14}^
        mov     r0, r0
        ldr     r1, [r0, #T_STACK]
        mov     r2, sp
        ldr     r3, =SVC_STACK
1:      cmp     r2, r3
        ldrlo   r12, [r2], #4
        strlo   r12, [r1], #4
        blo     1b
        mov     pc, lr
@ void task_start(task *from, void (*f)(void)): calls f on an empty stack; from
@ goes on when something switches to it.
task_start:
        stmfd   sp!, {r4-r11, lr}
        mov     r4, r1
        bl      save
        ldr     sp, =SVC_STACK
        mov     lr, #0
        mov     pc, r4
stack_used:
        ldr     r0, =SVC_STACK + 64
        sub     r0, r0, sp
        mov     pc, lr
        .ltorg
