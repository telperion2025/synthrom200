@ SPDX-License-Identifier: Apache-2.0
@ start.S - the start of the programs FsTest and PrTest.
        .syntax unified
        .section .start, "ax"
        .global _start
_start: bl      main
        swi     0x11
