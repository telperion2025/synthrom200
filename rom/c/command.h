/* SPDX-License-Identifier: Apache-2.0
 * command.h - what the C code of star commands shares: utility.c.
 */
#ifndef COMMAND_H
#define COMMAND_H

typedef const oserror *err;
err  problem(u32 number, const char *text);     /* wimp.c */

void say(const char *s);
void say_line(const char *s);                   /* and a new line */
void say_name(const char *s, u32 width);        /* up to a control character, then spaces */
void say_hex(u32 v, u32 digits);
void say_number(u32 v, u32 width);
void new_line(void);
const char *skip(const char *s);                /* spaces */
u32  length_of(const char *s);                  /* of the word there */
/* Is the word at s that name, or cut short with a dot? */
int  is_word(const char *s, const char *name);
/* The number at *ps -> *v, and *ps = after it and the spaces; 0 if there is
 * none or it is more than most */
int  number_at(const char **ps, u32 *v, u32 most);
err  wrong_use(const char *text);

/* A module in memory: MN_* of ../modules.h */
typedef struct module {
    struct module *next;
    u32 *base;
    u32 private, service, commands, chunk, swi;
    char name[16];
    u32 card;                                   /* base of the expansion card it is from, or 0 */
} module;
#define LOADED  (*(module **)0x01807534)        /* OW_MODULES */
/* One of its commands: the words after the name */
struct command { u32 code, info, syntax, help; };
#define ONLY_CONFIG 0x40000000u                 /* of info: for *Configure and *Status */
#define HELP_CODE   0x20000000u
#define OF_FILES    0x80000000u
/* The command at *ps, with its name -> its words, and *ps = the one after it; 0
 * at the end */
const struct command *next_command(const char **ps, const char **name);
/* calls.S: module code with r0-r2 = r[], r10 and r11, r12 = private.  r[0] = r0;
 * r[2] = ~0 if it gave an error */
err  module_enter(u32 code, u32 *private, u32 *r, u32 r10, u32 r11);

/* manager.c */
void command_loop(int blank_ends);
void command_prompt(const char *prompt, int blank_ends, volatile const u32 *end);
void unplug_all(void);                          /* utility.c */
void country_reset(void);                       /* country.c */
err  country_called(const char *s, u32 *n);
void say_country(u32 n);
#endif
