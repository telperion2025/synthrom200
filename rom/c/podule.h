/* SPDX-License-Identifier: Apache-2.0
 * podule.h - expansion cards: podule.c.
 */
#ifndef PODULE_H
#define PODULE_H

#define NO_MODULE 0x100u
u32  card_module(u32 slot, u32 n, u32 *at);
const char *card_module_name(void);             /* of the last one asked for */
const char *card_module_help(u32 slot, u32 at);
int  card_module_called(const char *s, u32 *slot, u32 *n);
void card_module_plug(u32 slot, u32 n, u32 out);
u32  card_module_load(u32 slot, u32 n);
void podules_reset(u32 hard);

/* podulemod.S */
err  loader_enter(u32 routine, u32 *r, u32 address, u32 *private);
void card_interrupt(u32 routine, u32 private);
#endif
