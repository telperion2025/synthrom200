/* SPDX-License-Identifier: Apache-2.0
 * more.c - the smaller SWIs: the handlers of a program, break points, the
 * exceptions of the processor.
 *
 * Written from the public RISC OS 2 descriptions only.  k_more gets most of
 * them from the dispatcher; the others are called in the middle of something.
 */
#include "kernel.h"
#include "command.h"
#include "more.h"
#include "hooks.h"

#define CSD     WORD(0x1F90)
#define LIBRARY WORD(0x1FB0)

/* ---- the environment of a program ----
 * Handler, its r12 and its buffer for each number of OS_ChangeEnvironment.  A
 * handler that is not set is 0 here, or DEFAULT, which only returns, and
 * programs always read DEFAULT. */
enum { LIMIT, UNDEFINED, EXCEPTION = 5, ERROR, CALLBACK, BREAK, ESCAPE, EVENT, EXIT, UNUSED,
       REGISTERS, APP_SPACE, CAO, UPCALL, SLOTS };
#define SLOT(n) ((u32 *)0x17A0 + 3 * (n))
#define DEFAULT 0x038759F0u                     /* OC_DEFAULT of ../oscalls.h */

static u32 set_if(u32 *to, u32 v)
{
    u32 was = *to;
    if (v) *to = v == DEFAULT ? 0 : v;
    return was;
}
/* r[0] = a number, r[1-3] = what to change, or 0 -> what it was */
static void environment(u32 *r)
{
    u32 n = r[0], *s = SLOT(n);
    if (n >= SLOTS) return;
    if (n == APP_SPACE) {
        r[1] = APP_END;
        return;
    }
    r[1] = set_if(s, r[1]);
    r[2] = set_if(s + 1, r[2]);
    r[3] = set_if(s + 2, r[3]);
    if (n && !r[1]) r[1] = n == REGISTERS ? (u32)debug_registers() : n == CAO ? 0x8000 : DEFAULT;
}
static u32 set_handler(u32 n, u32 handler, u32 *buffer)
{
    u32 r[4] = { n, handler, 0, buffer ? *buffer : 0 };
    environment(r);
    if (buffer) *buffer = r[3];
    return r[1];
}
/* A program starts, with its limit set.  Handlers above that, which are those
 * of one that has started it, stay. */
void k_env_start(void)
{
    u32 n, end = APP_END;
    BYTE(0x16C0) = 2;                           /* Escape enabled, none yet */
    k_redirect_start();
    for (n = 1; n < SLOTS; n++) {
        u32 *s = SLOT(n);
        if (*s < *SLOT(LIMIT) || *s >= end) s[0] = s[1] = s[2] = 0;
    }
}
void k_env_clear(void)
{
    mem_set(SLOT(UNDEFINED), 0, (SLOTS - 1) * 12);
}
/* An exception of the processor, 1 to 4, with r0-r12 and r14 as they were at r.
 * Returns if the program has no handler for it. */
void k_exception(u32 *r, u32 kind)
{
    if (RUNNING && *SLOT(kind)) exception_enter(r, *SLOT(kind));
}

static err break_point(swi_frame *f)
{
    u32 *s = SLOT(BREAK), *to = (u32 *)s[2];
    if (to) {
        mem_copy(to, &f->r0, 16);
        mem_copy(to + 4, &f->r4, 28);
        to[11] = ((u32 *)(f + 1))[0];
        to[12] = ((u32 *)(f + 1))[1];
        user_regs(to + 13);
        to[15] = f->lr;
        if (s[0]) handler_enter(s[0], s[1]);
    }
    say("Stopped at the break point at &");
    say_hex((f->lr & 0x03FFFFFC) - 4, 8);
    new_line();
    os(OS_Exit, 0, 0, 0, 0);
    return 0;
}

/* ---- system variables ----
 * They lie one after the other, as OC_VARS of ../oscalls.h has it. */
typedef struct {
    u32 type, length, special, size;            /* type + 1, or 0: free; size 0: the end */
    char name[48];
    u8 value[4];
} variable;
enum { NAMES = 48, HEAD = 64, CODE = 4, MOST = 256 };
#define VARS     ((variable *)0x01801000)
#define VARS_END 0x01803800u
#define EXPANDED ((const u8 *)0x01807700)       /* OW_VALUE */
#define AFTER(v) ((variable *)((u32)(v) + (v)->size))

static variable *var_room(u32 n)
{
    variable *v, *next;
    n = (n + 15) & ~15u;
    for (v = VARS; v->size; v = AFTER(v)) {
        if (v->type) continue;
        while ((next = AFTER(v))->size && !next->type) v->size += next->size;
        if (v->size < n) continue;
        if (v->size - n >= HEAD + 16) {
            u32 rest = v->size - n;
            v->size = n;
            next = AFTER(v);
            next->type = 0;
            next->size = rest;
        }
        return v;
    }
    if ((u32)v + n + 16 > VARS_END) return 0;
    v->size = n;
    return v;
}
static err var_call(variable *v, u32 entry, u32 *r)
{
    return fs_enter((u32)v->value + MOST + entry, 0, r);
}
/* OS_SetVarVal, with a string expanded: v = the variable, 0 for a new one. */
err k_set_var(swi_frame *f, variable *v)
{
    u32 type = f->r4, n = f->r2, room, i;
    const u8 *from = type ? (const u8 *)f->r1 : EXPANDED;
    const char *name = (const char *)f->r0;
    variable *old = v;
    if (type > 4 ? type != 16 : type == 3) return problem(0x122, "Bad variable type");
    if (type == 1) n = 4;
    if (type == 2) for (n = 0; from[n] >= ' ' && n < MOST - 1; n++) ;
    if (v && v->special == CODE && type != 16) {
        u32 r[9] = { 0, (u32)from, n };
        return var_call(v, 0, r);
    }
    room = HEAD + n + 1;
    if (type == 16) room += MOST;
    else if (n >= MOST) goto none;
    if (!v || v->size < room) {
        if (v) i = str_len(name = v->name);
        else for (i = 0; (u8)name[i] > ' '; i++) ;
        if (i >= NAMES || !(v = var_room(room))) goto none;
        mem_copy(v->name, name, i);
        v->name[i] = 0;
        if (old) old->type = 0;
    }
    v->special = type == 16 ? CODE : 0;
    v->length = type == 16 ? 0 : n;
    mem_copy(v->value + (type == 16 ? MOST : 0), from, n);
    if (type != 16) v->value[n] = 0;
    f->r4 = type &= 3;                          /* the others are strings */
    v->type = type + 1;
    f->r3 = (u32)v->name;
    return 0;
none:
    return problem(0x123, "No room for variable");
}
/* One that is code gets its value. */
void k_read_var(variable *v)
{
    u32 r[9] = { 0 };
    if (var_call(v, 4, r)) r[2] = 0;
    v->length = r[2] < MOST ? r[2] : MOST - 1;
    mem_copy(v->value, (const u8 *)r[0], v->length);
    v->value[v->length] = 0;
}
/* Those of the clock, which stay for ever */
void k_make_vars(void)
{
    static const char names[3][9] = { "Sys$Date", "Sys$Time", "Sys$Year" };
    u32 i;
    variable *v;
    for (v = VARS; v->size; v = AFTER(v)) if (v->special - 1 < 3) return;
    for (i = 0; i < 3; i++) {
        v = var_room(HEAD + 16);
        v->type = 1;
        v->special = i + 1;
        mem_copy(v->name, names[i], 9);
    }
}

/* ---- */

static void put_word(u8 *to, u32 v)
{
    mem_copy(to, &v, 4);
}
/* OS_GBPB 5, 7, 8 and 11 for ADFS and the RAM disc -> 1, or an error */
err more_names(swi_frame *f)
{
    u8 *to = (u8 *)f->r2;
    u32 r[11], n, at[3];
    char name[256], full[256];
    err e;
    if (f->r0 == 5 || f->r0 == 7) {
        const char *s = f->r0 == 5 ? disc_called(k_csd() >> 29)
                      : k_read_dir(LIBRARY ? k_get_dir(1) : 2) ? (const char *)0x4D18 : "";
        for (n = 0; s[n] > ' '; n++) ;
        if (f->r0 == 7) *to++ = 0;
        *to++ = n;
        mem_copy(to, s, n);
        to[n] = f->r0 == 5 ? disc_option(k_csd() >> 29) : 0;
        f->lr &= ~CARRY;
        return (err)1;
    }
    for (n = 0; f->r0 == 11 ? n < f->r3 : f->r3; ) {
        u32 block[16];
        r[0] = f->r0 == 8 ? 9 : 10;
        r[1] = f->r0 == 8 ? (u32)"" : f->r1;
        r[2] = (u32)block;
        r[3] = 1;
        r[4] = f->r4;
        r[5] = sizeof block;
        r[6] = f->r0 == 8 ? 0 : f->r6;
        if ((e = swi(OS_GBPB, r))) return e;
        if (!r[3]) {
            f->r4 = r[4];
            break;
        }
        if (f->r0 == 8) {
            u32 len = str_len((char *)block);
            *to++ = len;
            mem_copy(to, block, len);
            to += len;
            f->r3--;
        } else {
            u32 len = str_len((char *)(block + 5)), dir = str_len((char *)f->r1), all = (29 + len + 4) & ~3u;
            if (all > f->r5 || dir > 200) break;
            f->r5 -= all;
            mem_copy(to, block, 20);
            mem_copy(name, (char *)f->r1, dir);
            if (dir) name[dir++] = '.';
            mem_copy(name + dir, block + 5, len + 1);
            k_name(name, full);
            put_word(to + 20, k_resolve(full, at) ? at[0] : 0);
            mem_set(to + 24, 0, 5);
            if (block[0] >> 20 == 0xFFF) {
                put_word(to + 24, block[1]);
                to[28] = block[0];
            }
            mem_copy(to + 29, block + 5, len + 1);
            to += all;
            n++;
        }
        f->r4 = r[4];
        if (r[4] == ~0u) break;
    }
    if (f->r0 == 11) f->r3 = n;
    f->lr = f->r3 ? f->lr | CARRY : f->lr & ~CARRY;
    return (err)1;
}
/* OS_Args 6: room for a file of that size */
err more_size(swi_frame *f)
{
    u32 r[11], old, i;
    r[0] = 2;
    r[1] = f->r1;
    err e = swi(OS_Args, r);
    old = r[2];
    for (i = 0; !e && f->r2 > old && i < 2; i++) {
        r[0] = 3;
        r[2] = i ? old : f->r2;
        e = swi(OS_Args, r);
    }
    r[0] = 4;
    if (e || (e = swi(OS_Args, r))) return e;
    f->r2 = r[2];
    return (err)1;
}

const oserror *k_more(swi_frame *f)
{
    u32 r[4] = { f->r0, f->r1, f->r2, f->r3 };
    switch (f->number & 0xFF) {
    case 0x0F:                                  /* OS_Control */
        f->r0 = set_handler(ERROR, r[0], &r[1]);
        f->r1 = r[1];
        f->r2 = set_handler(ESCAPE, r[2], 0);
        f->r3 = set_handler(EVENT, r[3], 0);
        break;
    case 0x15:                                  /* OS_CallBack */
        f->r1 = set_handler(CALLBACK, r[1], &f->r0);
        break;
    case 0x17: return break_point(f);
    case 0x18:                                  /* OS_BreakCtrl */
        f->r1 = set_handler(BREAK, r[1], &f->r0);
        break;
    case 0x19:                                  /* OS_UnusedSWI */
        f->r0 = set_handler(UNUSED, r[0], 0);
        break;
    case OS_Module: return module_in_rom(f);
    case 0x3E:                                  /* OS_InstallKeyHandler: only remembered */
        if (r[0] != 1) f->r0 = X.keys ? X.keys : DEFAULT;       /* 1: the kind of keyboard */
        if (r[0] > 1) {
            X.keys = r[0];
            tell(0x44, 0, 1, 0);                /* Service_KeyHandler */
        }
        break;
    case 0x25: case 0x26: k_gs(f, f->number & 1); break;
    case 0xE9: case 0xEA: return k_station(f);
    case 0x40:
        environment(r);
        mem_copy(&f->r0, r, 16);
        break;
    case 0x5A: changed_box(f); break;
    case 0x55:                                  /* OS_ReadDefaultHandler */
        f->r1 = f->r2 = f->r3 = 0;
        if (r[0] == REGISTERS) f->r1 = (u32)debug_registers();
        else if (r[0] == CAO) f->r1 = 0x8000;
        else if (r[0] && r[0] < SLOTS && r[0] != APP_SPACE) f->r1 = DEFAULT;
        break;
    }
    return 0;
}

/* The dictionary of OS_PrettyPrint for r1 = 0: a byte with the length of the
 * entry, that byte included, and the text.  ESC 0 is the string at r2.  The public
 * list has no entry 22. */
u32 k_dictionary(u32 given)
{
    static const char words[] =
        "\015" "Syntax: *\033\0\0"
        "\007" " the \0"
        "\012" "director\0"
        "\017" "filing system\0"
        "\011" "current\0"
        "\076" " to a variable. Other types of values can be assigned with *\0"
        "\006" "file\0"
        "\012" "default \0"
        "\006" "tion\0"
        "\015" "*Configure \0"
        "\006" "name\0"
        "\011" " server\0"
        "\010" "number\0"
        "\017" "Syntax: *\033\0 <\0"
        "\062" " one or more files that match the given wildcard\0"
        "\007" " and \0"
        "\024" "relocatable module\0"
        "\055" "\rC(onfirm)\tprompt for confirmation of each \0"
        "\013" "sets the \0"
        "\034" "Syntax: *\033\0 [<disc spec.>]\0"
        "\055" ")\rV(erbose)\tprint information on each file \0"
        "\002" "\0"
        "\100" "spriteLandscape [<XScale> [<YScale> [<Margin> [<Threshold>]]]]\0"
        "\067" " is used to print a hard copy of the screen on EPSON-\0"
        "\047" ".\rOptions: (use ~ to force off, eg. ~\0"
        "\010" "printe\0"
        "\030" "Syntax: *\033\0 <filename>\0"
        "\010" "select\0"
        "\013" "xpression\0"
        "\017" "Syntax: *\033\0 [\0"
        "\010" "sprite\0"
        "\013" " displays\0"
        "\014" "free space\0"
        "\010" " (off)\0"
        "\011" "library\0"
        "\013" "parameter\0"
        "\010" "object\0"
        "\007" " all \0"
        "\006" "disc\0"
        "\006" " to \0"
        "\006" " is \0";
    return given ? given : (u32)words;
}
