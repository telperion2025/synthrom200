@ SPDX-License-Identifier: Apache-2.0
@ rom.S - the functions of rom/c/crt.S for the network modules: those in the ROM,
@ wherever the module is.  build.sh gives their addresses as rom_*.
        .syntax unified
        .arch   armv2
        .irp    name, swi, os, mem_copy, mem_set, memset, str_len, __aeabi_uidiv, __aeabi_uidivmod, __aeabi_lmul
        .section .text.\name, "ax"
        .global \name
\name: ldr     pc, 1f
1:      .word   rom_\name
        .endr
