/* SPDX-License-Identifier: Apache-2.0
 * desktop.h - what the filer and the task manager share.
 */
#ifndef DESKTOP_H
#define DESKTOP_H
#include "wimp.h"

/* A SWI of the window manager with r1 = block; gives r0, or ~0 for an error. */
u32 wimp(int number, u32 r0, void *block, u32 r2, u32 r3);
u32 wait_event(u32 mask, void *block, u32 time);        /* until then at most */

/* Text ended by 0, in buffers of any size that is large enough. */
char *add(char *to, const char *s);             /* gives its end */
char *add_number(char *to, u32 n);
int   same(const char *a, const char *b);       /* ignores case */

void  complain(err e);                          /* shows it, if there is one */

/* Menus are built in a buffer: */
typedef struct { u32 *data; int n; char *text, *end; } maker;
void menu_start(maker *m, u32 *space, u32 words, const char *title);
void menu_item(maker *m, u32 flags, const void *sub, const char *text);
void menu_writable(maker *m, char *text, u32 size, const char *valid);
enum { M_TICK = 1, M_LINE = 2, M_SHADED = 256 };

void filer_task(void);
void manager_task(void);
void palette_task(void);
void change_mode(u32 mode);                     /* if there is such a mode */
err  desktop_command(const char *line);
err  filer_open_command(const char *name);
err  filer_close_command(const char *name);
err  filer_run_command(const char *name);
err  filer_boot_command(const char *name);
err  manager_swi(u32 *r, u32 number);
void fresh_stack(void (*f)(void)) __attribute__((noreturn));
#endif
