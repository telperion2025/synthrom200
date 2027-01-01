/* SPDX-License-Identifier: Apache-2.0
 * library.c - the Shared C Library and the floating point emulator are packed in
 * the ROM (pack.c).  The first program that uses them has them unpacked into the
 * module area by librarymod.S, and there they stay until a hard reset: programs and
 * modules keep the addresses of functions.
 */
#include "sys.h"
#include "library.h"

#define LINKED_AT 0x03900000u                   /* LIBRARY of link.ld */
extern u32 library_moved;                       /* link.ld: how much higher it is; 0: not there */
const struct { u32 number; char text[24]; } library_error = { 0x101, "No room in module area" };

u32 library(void)                               /* -> library_moved */
{
    u32 r[11] = { 6, 0, 0, 0 };
    if (library_moved) return library_moved;
    r[3] = packed_size(PACKED_LIBRARY);
    if (swi(OS_Module, r)) return 0;
    unpack(PACKED_LIBRARY, (u32 *)r[2]);
    return library_moved = r[2] - LINKED_AT;
}
void library_reset(void) { library_moved = 0; }
