/* SPDX-License-Identifier: Apache-2.0
 * more.h - what more.c needs of the assembler code and of debug.c.
 */
#ifndef MORE_H
#define MORE_H

typedef const oserror *err;

#define RUNNING WORD(0x1A1C)

/* calls.S.  These do not return: a handler in SVC mode with its r12, and one
 * for an exception, with the registers at r and r14 as after it. */
void handler_enter(u32 handler, u32 private) __attribute__((noreturn));
void exception_enter(u32 *r, u32 handler) __attribute__((noreturn));
void k_redirect_start(void);                    /* redirect.c */
u32 *debug_registers(void);                     /* debug.c */
void user_regs(u32 *to);
err  module_in_rom(swi_frame *f);               /* utility.c */
err  fs_enter(u32 routine, u32 private, u32 *r);    /* calls.S: r0-r7, then flags */
u32  k_read_dir(u32 sector);
void k_gs(swi_frame *f, u32 start);               /* gs.c */
const oserror *k_station(swi_frame *f);
/* more.c */
err  more_names(swi_frame *f);
err  more_size(swi_frame *f);
#endif
