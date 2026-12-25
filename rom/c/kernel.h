/* SPDX-License-Identifier: Apache-2.0
 * kernel.h - what the C parts of the kernel share.
 */
#ifndef KERNEL_H
#define KERNEL_H
#include "sys.h"

typedef signed char s8;

/* The registers of a SWI, as the dispatcher in mksynthrom.c stacks them. */
typedef struct { u32 r4, r5, r6, r7, r8, r9, r10, lr, r11, number, r0, r1, r2, r3; } swi_frame;

#define WORD(a) (*(volatile u32 *)(a))
#define BYTE(a) (*(volatile u8 *)(a))

/* The screen driver's workspace: vdu.h */
#define VD(off)     WORD(0x01800400 + (off))
#define VD_FLAGS    VD(0x01C)
#define VD_BPP      VD(0x020)
#define VD_BPC      VD(0x024)
#define VD_XEIG     VD(0x028)
#define VD_YEIG     VD(0x02C)
#define VD_ORGX     VD(0x048)
#define VD_ORGY     VD(0x04C)
#define VD_XMAX     VD(0x0B4)
#define VD_YMAX     VD(0x0B8)
#define VD_CELLH    VD(0x0BC)
#define VD_SPRITE   VD(0x0F4)
#define VD_CURSOR   VD(0x0F8)
#define APP_END     VD(0x0FC)
#define BLOCK(off)  WORD(0x780 + (off))
#define COLS   BLOCK(0)
#define ROWS   BLOCK(4)
#define CUR_X  BLOCK(24)
#define CUR_Y  BLOCK(28)
#define SCREEN BLOCK(32)
#define BPR    BLOCK(40)

#define TICKS   WORD(0x3A0)
#define RAM     WORD(0x20)
#define VIDC    0x03400000u

void wimp_reset(void);                          /* wimp.c: no desktop */
void path_reset(void);                          /* path.c */
#endif
