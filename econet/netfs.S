@ SPDX-License-Identifier: Apache-2.0
@ netfs.S - the header of the module NetFS and its ways in: netfs.c.
        .include "module.S"
base:   .word   0, init - base, final - base, services - base
        .word   title - base, help - base, commands - base
        .word   0x40040, swis - base, names - base, 0, 0
title:
names:  .asciz  "NetFS"
        .asciz  "ReadFSNumber"
        .asciz  "SetFSNumber"
        .asciz  "ReadFSName"
        .asciz  "SetFSName"
        .asciz  "ReadCurrentContext"
        .asciz  "SetCurrentContext"
        .asciz  "ReadFSTimeouts"
        .asciz  "SetFSTimeouts"
        .asciz  "DoFSOp"
        .asciz  "EnumerateFSList"
        .asciz  "EnumerateFSCache"
        .asciz  "ConvertDate"
        .asciz  "DoFSOpToGivenFS"
        .byte   0
help:   .asciz  "NetFS\t1.00 (30 Dec 2026)"
        .align
        .set    CONFIGURE, 0x40000000
        .set    SELECTED, 0x80000000    @ only while Net is the filing system
commands:                               @ the order of the numbers in netfs.c
        command Net, 0, net_syntax, net_help
        command FS, 0x10000, fs_syntax, fs_help
        command ListFS, 0, listfs_syntax, listfs_help
        command I, 0x50002, iam_syntax, iam_help
        command Logon, SELECTED | 0x40001, logon_syntax, logon_help
        command Bye, SELECTED | 0x10000, bye_syntax, bye_help
        command Pass, SELECTED | 0x20000, pass_syntax, pass_help
        command SDisc, SELECTED | 0x10001, sdisc_syntax, sdisc_help
        command Mount, SELECTED | 0x10001, mount_syntax, mount_help
        command Free, SELECTED | 0x20000, free_syntax, free_help
        command FS, CONFIGURE, cfs_syntax, cfs_help
        command Lib, CONFIGURE, clib_syntax, clib_help
        .word   0
net_help:
        .ascii  "*Net selects the Network Filing System.\r"
net_syntax:
        .asciz  "Syntax: *Net"
fs_help:
        .ascii  "*FS selects a file server, or tells which ones are in use.\r"
fs_syntax:
        .asciz  "Syntax: *FS [[:]<file server>]"
listfs_help:
        .ascii  "*ListFS lists the file servers on the network.\r"
listfs_syntax:
        .asciz  "Syntax: *ListFS"
iam_help:
        .ascii  "*I am selects the Network Filing System and logs on to a file server.\r"
iam_syntax:
        .asciz  "Syntax: *I am [[:]<station number>|:<file server name>] <user name> [:|<password>]"
logon_help:
        .ascii  "*Logon logs on to a file server.\r"
logon_syntax:
        .asciz  "Syntax: *Logon [[:]<station number>|:<file server name>] <user name> [:|<password>]"
bye_help:
        .ascii  "*Bye ends the use of a file server.\r"
bye_syntax:
        .asciz  "Syntax: *Bye [[:]<file server>]"
pass_help:
        .ascii  "*Pass changes your password on the file server.\r"
pass_syntax:
        .asciz  "Syntax: *Pass [<old password> [<new password>]]"
sdisc_help:
        .ascii  "*SDisc selects a disc of the file server.\r"
sdisc_syntax:
        .asciz  "Syntax: *SDisc [:]<disc name>"
mount_help:
        .ascii  "*Mount selects a disc of the file server.\r"
mount_syntax:
        .asciz  "Syntax: *Mount [:]<disc name>"
free_help:
        .ascii  "*Free tells how much room there is on the file server.\r"
free_syntax:
        .asciz  "Syntax: *Free [:<file server>] [<user name>]"
cfs_help:
        .ascii  "*Configure FS sets the file server to use after a reset.\r"
cfs_syntax:
        .asciz  "Syntax: *Configure FS [<net>.]<station>|<name>"
clib_help:
        .ascii  "*Configure Lib 1 has $.ArthurLib as the library, if there is one.\r"
clib_syntax:
        .asciz  "Syntax: *Configure Lib 0|1"
        .align
        .global block
block:  .word   name - base, banner - base
        .word   e0 - base, e1 - base, e2 - base, e3 - base, e4 - base, e5 - base
        @ special fields, no name is allowed, FSEntry_Func 20
        .word   5 | 24 << 8 | 1 << 31 | 1 << 29 | 1 << 25
        .word   e6 - base, 0
name:   .asciz  "Net"
banner: .asciz  "Synthrom Network Filing System"
        .align

        .macro  way n
e\n:    mov     r11, #\n
        b       enter
        .endm
        way     0
        way     1
        way     2
        way     3
        way     4
        way     5
        way     6
@ err netfs_entry(u32 which, u32 *r): 1 = with C set.  r0-r7
enter:  stmfd   sp!, {r0-r7, lr}
        mov     r0, r11
        mov     r1, sp
        bl      netfs_entry
        mov     r11, r0
        ldmfd   sp!, {r0-r7, lr}
        cmp     r11, #1
        biclo   lr, lr, #0x30000000
        biceq   lr, lr, #0x10000000
        orreq   lr, lr, #0x20000000
        movhi   r0, r11
        orrhi   lr, lr, #0x10000000
        movs    pc, lr

        swi_entry netfs_swi
        service_entry netfs_service
        command_entry netfs_command
        ways_in netfs_start, netfs_finish
