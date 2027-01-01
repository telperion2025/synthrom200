/* SPDX-License-Identifier: Apache-2.0
 * library.h - what is packed in the ROM: librarymod.S.
 */
#ifndef LIBRARY_H
#define LIBRARY_H
/* The pieces, in the order of build.sh; after the first, the network's modules */
enum { PACKED_LIBRARY, PACKED_NET, PACKED_END = PACKED_NET + 5 };
u32  packed_size(u32 which);                    /* unpacked */
void unpack(u32 which, u32 *to);                /* code for that address */
u32  library(void);
void library_reset(void);                       /* its memory has gone */
#endif
