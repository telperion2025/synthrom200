@ SPDX-License-Identifier: Apache-2.0
@ spritemod.S - the header of the module SpriteUtils
        .syntax unified
        .arch   armv2
        .arm

        .section .modules, "a"
        .word   sprite_module
        .include "header.S"

        header  sprite, "SpriteUtils", "SpriteUtils\t2.00 (29 Dec 2026) synthrom200"
        entry   sprite, "SChoose", schoose_command, 1, 1, " <name>", "selects the sprite that VDU 25,232 to 239 draw."
        entry   sprite, "SCopy", scopy_command, 2, 2, " <name> <new name>", "copies a sprite."
        entry   sprite, "SDelete", sdelete_command, 1, 255, " <name> [<name> ...]", "deletes sprites."
        entry   sprite, "SFlipX", sflipx_command, 1, 1, " <name>", "turns a sprite upside down."
        entry   sprite, "SFlipY", sflipy_command, 1, 1, " <name>", "changes the left and the right of a sprite."
        entry   sprite, "SGet", sget_command, 1, 1, " <name>", "makes a sprite from the screen, between the last two points."
        entry   sprite, "SInfo", sinfo_command, 0, 0, "", "tells how large the system sprite area is."
        entry   sprite, "SList", slist_command, 0, 0, "", "lists the sprites in the system sprite area."
        entry   sprite, "SLoad", sload_command, 1, 1, " <file name>", "loads sprites, in place of those there are."
        entry   sprite, "SMerge", smerge_command, 1, 1, " <file name>", "adds the sprites of a file."
        entry   sprite, "SNew", snew_command, 0, 0, "", "deletes all sprites."
        entry   sprite, "SRename", srename_command, 2, 2, " <name> <new name>", "gives a sprite another name."
        entry   sprite, "SSave", ssave_command, 1, 1, " <file name>", "saves the sprites."
        .word   0
