@ SPDX-License-Identifier: Apache-2.0
@ deskmod.S - the header of the module DeskFS; deskfs.c is what it does.
        .syntax unified
        .arch   armv2
        .arm

        .section .modules, "a"
        .word   deskfs_module
        .include "header.S"

        header  deskfs, "DeskFS", "DeskFS\t\t2.00 (29 Dec 2026) synthrom200"
        entry   deskfs, "DeskFS", deskfs_command, 0, 0, "", "selects the filing system with the templates of the desktop."
        .word   0
