@ SPDX-License-Identifier: Apache-2.0
@ adfsmod.S - the header of the module ADFS: commands for discs.  The rest of
@ the filing system is not a module here.
        .syntax unified
        .set    OWN, 0x80000000         @ only while this filing system is selected
        .arch   armv2
        .arm
        .section .modules, "a"
        .word   adfs_module

        .include "header.S"

        header  adfs, "ADFS", "ADFS\t\t2.00 (29 Dec 2026) synthrom200"
        entry   adfs, "Back", back_command, 0, 0, "", "swaps the current and the previous directory.", flags=OWN
        entry   adfs, "Bye", bye_command, 0, 0, "", "closes all files and forgets the directories.", flags=OWN
        entry   adfs, "CheckMap", checkmap_command, 0, 1, " [<disc>]", "tells whether the map of a disc fits its directories.", flags=OWN
        entry   adfs, "Defect", defect_command, 2, 2, " <disc> <address>", "keeps a damaged place of a disc in E format from being used. A file there has to be deleted first.", flags=OWN
        entry   adfs, "Format", format_command, 1, 4, " <drive> [L|D|E [<name>]] [Y]", "makes a floppy disc ready for use. All that was on it is lost.\rL: 640K, 47 files in a directory; D: 800K, 77 files; E: the same, and files\rneed not be in one piece.  Without a letter it is E.\rY at the end: do not ask first."
        entry   adfs, "NameDisc", namedisc_command, 2, 2, " <disc> <name>", "gives a disc another name.", flags=OWN
        entry   adfs, "NameDisk", namedisc_command, 2, 2, " <disc> <name>", "is *NameDisc.", flags=OWN
        entry   adfs, "NoDir", nodir_command, 0, 0, "", "leaves the current directory unset.", flags=OWN
        entry   adfs, "NoLib", nolib_command, 0, 0, "", "leaves the library unset.", flags=OWN
        entry   adfs, "NoURD", nourd_command, 0, 0, "", "leaves the user root directory unset.", flags=OWN
        entry   adfs, "Title", title_command, 0, 255, " [<text>]", "gives the current directory a title.", flags=OWN
        entry   adfs, "URD", urd_command, 0, 1, " [<directory>]", "sets the user root directory, which & stands for.", flags=OWN
        entry   adfs, "Verify", verify_command, 0, 1, " [<disc>]", "reads all of a disc, and tells where it is damaged."
        .word   0
