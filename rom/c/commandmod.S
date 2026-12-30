@ SPDX-License-Identifier: Apache-2.0
@ commandmod.S - headers of the modules whose commands are written in C:
@ UtilityModule, FileSwitch, International, ShellCLI and Free, and what their code
@ needs that C cannot say.
        .syntax unified
        .arch   armv2
        .arm

        .section .modules.first, "a"
        .word   utility_module, switch_module
        .section .modules, "a"
        .word   country_module, shell_module, free_module
        .include "header.S"

        header  utility, "UtilityModule", "Utility Module\t2.00 (29 Dec 2026) synthrom200"
        entry   utility, "Go", go_command, 0, 255, " [<hexadecimal address>] [; <environment>]", "enters a program in memory, usually at 8000."
        entry   utility, "GOS", gos_command, 0, 0, "", "takes commands until *Quit, in place of a program."
        entry   utility, "Quit", quit_command, 0, 0, "", "leaves the program."
        entry   utility, "RMFaster", rmfaster_command, 1, 1, " <module>", "is accepted, but the modules of this ROM stay where they are."
        entry   utility, "ROMModules", rommodules_command, 0, 0, "", "lists the modules in the ROM, also those that are not in use."
        entry   utility, "Shadow", shadow_command, 0, 1, " [0|1]", "0 or nothing: new screen modes use the second bank of the screen memory. 1: they do not."
        entry   utility, "TV", tv_command, 0, 3, " [<lines up> [[,]<interlace off>]]", "moves the picture up, or down with 255 to 252, from the next change of mode on."
        entry   utility, "Unplug", unplug_command, 0, 1, " [<module>]", "keeps a module of the ROM from starting, until *RMReInit. Without a name it lists those that do not start."
        .word   0

        header  switch, "FileSwitch", "FileSwitch\t2.00 (29 Dec 2026) synthrom200", init=1
        entry   switch, "LCat", lcat_command, 0, 1, " [<directory>]", "lists a directory in the library."
        entry   switch, "LEx", lex_command, 0, 1, " [<directory>]", "lists a directory in the library, with all about each file."
        .word   0

        header  country, "International", "International\t2.00 (29 Dec 2026) synthrom200", service=1
        entry   country, "Alphabet", alphabet_command, 0, 1, " [<country>|<alphabet>]", "selects how the characters from 128 on look, or tells which alphabet is in use."
        entry   country, "Alphabets", alphabets_command, 0, 0, "", "lists the alphabets."
        entry   country, "Countries", countries_command, 0, 0, "", "lists the countries."
        entry   country, "Country", country_command, 0, 1, " [<country>]", "selects the alphabet and the keyboard of a country, or tells which country is in use."
        entry   country, "Keyboard", keyboard_command, 0, 1, " [<country>]", "selects the keyboard of a country, or tells which one is in use. Layouts other than that of the UK need a module."
        .word   0

        header  shell, "ShellCLI", "ShellCLI\t2.00 (29 Dec 2026) synthrom200", chunk=0x405C0
        entry   shell, "ShellCLI", shellcli_command, 0, 0, "", "takes commands until an empty line."
        .word   0
shell_names:    .asciz  "Shell", "Create", "Destroy"
        .byte   0
        .align  2
@ Of RISC OS 3, but HostFS does not start without its SWIs.  There is nothing to
@ do for them: *ShowFree asks the filing system.
        header  free, "Free", "Free\t\t2.00 (30 Dec 2026) synthrom200", chunk=0x444C0
        entry   free, "ShowFree", showfree_command, 3, 3, " -fs <filing system> <disc>", "tells how much room there is on a disc of a module's filing system."
        .word   0
free_names:     .asciz  "Free", "Register", "DeRegister"
        .byte   0
        .align  2
shell_entry:                            @ only for the module's own use: nothing
free_entry:
        bics    pc, lr, #0x10000000

@ *RMReInit FileSwitch: filing systems are to say again that they are there.
switch_init:
        stmfd   sp!, {r1, lr}
        mov     r1, #0x40               @ Service_FSRedeclare
        swi     0x20030
        ldmfd   sp!, {r1, lr}
switch_final:
        bics    pc, lr, #0x10000000

country_entry:
        stmfd   sp!, {r0-r8, r12, lr}
        mov     r0, sp
        bl      country_service
        ldmfd   sp!, {r0-r8, r12, pc}

@ err module_enter(u32 code, u32 *private, u32 *r, u32 r10, u32 r11): code of a
@ module with r0-r2 = r[], in SVC mode with interrupts on -> r[0], 0 or its
@ error, and then r[2] = ~0
        .global module_enter
module_enter:
        stmfd   sp!, {r2, r4-r11, lr}
        mov     r4, r0
        mov     r12, r1
        mov     r10, r3
        ldr     r11, [sp, #40]
        ldmia   r2, {r0-r2}
        teqp    pc, #3
        mov     r0, r0
        mov     lr, pc
        mov     pc, r4
        ldr     r12, [sp], #4
        str     r0, [r12]
        mvnvs   r1, #0
        strvs   r1, [r12, #8]
        movvc   r0, #0
        ldmfd   sp!, {r4-r11, pc}

@ void program_start(u32 at): enters a program in USR mode with the usual
@ handlers, as OS_Module 2 does
        .global program_start
program_start:
        mov     r4, r0
        ldr     r12, =0x038759F4
        mov     lr, pc
        ldr     pc, [r12, #24]          @ oc_env_start
        ldr     sp, =0x01C02000         @ SVC_STACK
        teqp    pc, #0
        mov     r0, r0
        mov     sp, #0x7000             @ USR_STACK
        mov     lr, pc
        mov     pc, r4
        swi     0x11                    @ OS_Exit
        .ltorg
