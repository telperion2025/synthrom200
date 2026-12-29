/* SPDX-License-Identifier: Apache-2.0
 * redirect.c - the redirection of a command, as in "Cat { > file }", and the
 * devices null:, vdu:, rawvdu:, kbd: and rawkbd:; serial: and printer: are in
 * serial.c and printer.c.
 *
 * Written from the public RISC OS 2 descriptions only.
 *
 * OS_CLI gives a line that has some to k_redirect, which opens the files, does
 * the rest of it as a command of its own, and closes them.  They stay open for
 * longer if that starts a program, which ends in another place, or an Obey
 * file, whose commands are done later: what is open for whom is in a list.
 */
#include "fs.h"

#define IN       BYTE(0x0180753C)               /* OW_REDIRECT: handles, or 0 */
#define OUT      BYTE(0x0180753D)
#define EXEC     WORD(0x01807500)               /* OW_EXEC, OW_SPOOL, OW_OBEY */
#define SPOOL    WORD(0x01807504)
#define OBEYING  WORD(0x01807528)
#define LIMIT    WORD(0x17A0)                   /* of the memory of the program */
#define STREAMS  BYTE(0x018007D6)               /* OS_Byte 236, */
#define EFFECTS  BYTE(0x018007D0)               /* 230 */
#define DUMP     BYTE(0xD84)                    /* CMOS: DumpFormat */

#define DEPTH    WORD(0x0180752C)    /* aliases of aliases */
#define STACK    0x2000                         /* of SVC mode */

enum { COMMAND, PROGRAM, OBEY };
enum { INPUT = 1, OUTPUT = 2 };
typedef struct level {
    struct level *next;
    u32 kind, id;                               /* of the program, or the Obey file */
    u32 before;                                 /* the Obey file that the command was in */
    u8 what, in, out;                           /* INPUT, OUTPUT; the handles before it */
    /* Output to a file on a disc is written ROOM bytes at a time: ADFS has one
     * sector in memory, so that reading another file between two characters
     * would be a transfer for each. */
    u8 to;                                      /* the file; 0 if it is not on a disc */
    u32 held;
    u8 *buffer;
    u32 system;                                 /* for fs_after_command */
} level;
#define ROOM 1024
#define NOWHERE 0xFF                            /* OUT when it could not be written */
static struct {
    level *top, *parked;                        /* parked: for Obey files that come later */
    u32 program, busy;                          /* busy: a character goes to a file */
    u8 *line;                                   /* of kbd:, while that is open */
    u32 at, length;
} R __attribute__((section(".kernel_bss")));

ROM_ERROR(not_found, 0xD6, "File not found");
ROM_ERROR(escape, 0x11, "Escape");
ROM_ERROR(too_long, 0xFB, "Command line too long");
ROM_ERROR(too_many, 0x1A6, "Too many aliases");
ROM_ERROR(only_out, 0xFD, "Files cannot be saved there");

/* ---- what is open ---- */

static err shut(u32 handle)
{
    u32 r[11] = { 0, handle }, raised = RAISED;
    err e = handle && handle != NOWHERE ? swi(OS_Find, r) : 0;
    RAISED = raised;                            /* it is for the caller */
    return e;
}
/* What is held goes to the file. */
static err write_out(level *l)
{
    u32 r[11] = { 2, l->to, (u32)l->buffer, l->held };
    if (!l->held) return 0;
    l->held = 0;                                /* also if it cannot be written */
    return swi(OS_GBPB, r);
}
static void give_up(level *l)
{
    give_back(l->buffer);
    give_back(l);
}
/* The input or output before the last redirection */
static err pop(void)
{
    static oserror kept;
    level *l = R.top;
    u32 raised = RAISED;
    err first = keep(&kept, write_out(l)), e;
    RAISED = raised;
    u32 in = IN, out = OUT;
    R.top = l->next;
    fs_after_command(l->system);
    if (l->what & INPUT) IN = l->in; else in = 0;
    if (l->what & OUTPUT) OUT = l->out; else out = 0;
    shut(in);
    e = shut(out);
    give_up(l);
    return first ? first : e;
}
static void push(level *l, u32 in, u32 out)
{
    l->next = R.top;
    l->in = IN;
    l->out = OUT;
    R.top = l;
    if (l->what & INPUT) IN = in;
    if (l->what & OUTPUT) OUT = out;
}
/* A program begins: what was opened for the command is for all of it.  If it
 * was for an Obey file and this is one of its commands, the others come later. */
void k_redirect_start(void)                     /* from k_env_start */
{
    level *l;
    R.program++;
    for (l = R.top; l && l->kind == COMMAND; l = l->next) {
        u32 file = OBEYING;
        l->kind = PROGRAM;
        l->id = R.program;
        if (!file || file == l->before) continue;
        while (WORD(file) && WORD(file) != l->before) file = WORD(file);
        l->kind = OBEY;
        l->id = file;
    }
}
/* Its handler for errors or for the exit is called.  That may be the one of
 * another program, above its memory, that has started it. */
void k_redirect_handler(u32 handler)
{
    R.busy = 0;
    while (R.top && (R.top->kind == COMMAND
           || (handler >= LIMIT && R.top->kind == PROGRAM && R.top->id == R.program))) pop();
}
void redirect_program_end(void)
{
    R.busy = 0;
    while (R.top && R.top->kind != OBEY) pop();
}
/* Nothing any more, as before a message about a fault */
void k_redirect_none(void)
{
    level *l;
    R.busy = 0;
    while (R.top) pop();
    while ((l = R.parked)) {
        R.parked = l->next;
        shut(l->in);
        shut(l->out);
        give_up(l);
    }
}
/* The next line of an Obey file is done. */
void k_obey_line(u32 file)
{
    level **p, *l;
    for (p = &R.parked; (l = *p); p = &l->next)
        if (l->id == file) {
            *p = l->next;
            push(l, l->in, l->out);
            return;
        }
}
/* There are no more of them. */
void k_obey_end(u32 file)
{
    level *l;
    k_obey_line(file);                          /* it had none at all */
    for (l = R.top; l && !(l->kind == OBEY && l->id == file); l = l->next) ;
    if (!l) return;
    while (R.top != l) pop();
    pop();
}
/* A file is about to be closed. */
static void closed(level *l, u32 handle)
{
    u32 raised = RAISED;
    for (; l; l = l->next) {
        if (l->to == handle) {
            write_out(l);
            l->to = 0;
        }
        if (l->in == handle) l->in = 0;
        if (l->out == handle) l->out = 0;
    }
    RAISED = raised;
}
void k_closed(u32 handle)
{
    if (IN == handle) IN = 0;
    if (OUT == handle) OUT = 0;
    closed(R.top, handle);
    closed(R.parked, handle);
}
/* Each task has its own: kept, and those of another one */
void redirect_keep(u32 *to)
{
    to[0] = IN | OUT << 8;
    to[1] = (u32)R.top;
    to[2] = (u32)R.parked;
}
void redirect_set(const u32 *from)
{
    IN = from[0];
    OUT = from[0] >> 8;
    R.top = (level *)from[1];
    R.parked = (level *)from[2];
}
/* For a program with windows, which are on the screen */
void redirect_off(void)
{
    shut(IN);
    shut(OUT);
    OUT = 0;
}
int redirected(void) { return OUT != 0; }

/* ---- the command line ---- */

static err open_file(const char *name, u32 n, u32 how, u8 *handle)
{
    char text[256], path[256];
    u32 r[11];
    err e;
    if (n > sizeof text - 1) return too_long;
    mem_copy(text, name, n);
    text[n] = 0;
    r[0] = (u32)text;
    r[1] = (u32)path;
    r[2] = sizeof path - 1;
    if ((e = swi(OS_GSTrans, r))) return e;
    if (r[10] & CARRY) return too_long;
    path[r[2]] = 0;
    r[0] = how;
    r[1] = (u32)path;
    if ((e = swi(OS_Find, r))) return e;
    if (!r[0] && how == 0xC0) {                 /* to append to: a new one */
        r[0] = 0x80;
        r[1] = (u32)path;
        if ((e = swi(OS_Find, r))) return e;
    }
    if (!r[0]) return not_found;
    shut(*handle);
    *handle = r[1] = r[0];
    if (how != 0xC0) return 0;
    r[0] = 2;
    if ((e = swi(OS_Args, r))) return e;
    r[0] = 1;
    return swi(OS_Args, r);
}
/* One pair of braces at s: "{ > name < name }", with one space between all of
 * it -> its length, 0 if it is not one.  With l, opens the files. */
static u32 braces(const char *s, level *l, err *e)
{
    u32 at = 1, n, how;
    for (;;) {
        if (s[at++] != ' ') return 0;
        if (s[at] == '}') return at > 2 ? at + 1 : 0;
        how = s[at] == '<' ? 0x40 : s[at] != '>' ? 0 : s[at + 1] == '>' ? 0xC0 : 0x80;
        if (!how) return 0;
        at += how == 0xC0 ? 2 : 1;
        if (s[at++] != ' ') return 0;
        for (n = 0; (u8)s[at + n] > ' '; n++) ;
        if (!n || (n == 1 && s[at] == '}')) return 0;
        if (l && !*e) {
            l->what |= how == 0x40 ? INPUT : OUTPUT;
            *e = open_file(s + at, n, how, how == 0x40 ? &l->in : &l->out);
        }
        at += n;
    }
}
/* Commands inside others need the stack, and one may be in itself. */
static int too_deep(void)
{
    u32 here;
    return ((u32)&here & (STACK - 1)) < 0xE00;
}
/* What an alias stands for may be several lines.  Does all but the last, and
 * leaves that in text. */
err k_alias_lines(char *text)
{
    char all[256], *s = all, *next;
    u32 depth = DEPTH, r[11];
    err e;
    for (next = text; *next && *next != 13 && *next != 10; next++) ;
    if (!*next) return 0;
    mem_copy(all, text, str_len(text) + 1);
    for (;;) {
        for (next = s; *next && *next != 13 && *next != 10; next++) ;
        if (!*next) break;
        *next++ = 0;
        r[0] = too_deep() ? (u32)too_many : (u32)s;
        if ((e = swi(too_deep() ? OS_GenerateError : OS_CLI, r))) return e;
        s = next;
    }
    DEPTH = depth;
    mem_copy(text, s, str_len(s) + 1);
    return 0;
}
/* From OS_CLI: ~0 if the line has no redirection and no filing system before
 * the command.  If it has, the command has been done, unless it was a program:
 * 0, or an error */
err k_redirect(const char *s)
{
    const err none = (err)~0u;
    char line[256];
    oserror kept;
    u32 i, n = 0, size, before, system = 0, r[11];
    u32 raised = RAISED;
    const char *start;
    level *l = 0;
    err e = 0;
    while (*s == ' ' || *s == '*') s++;
    if (*s == '|') return none;
    for (i = 0; (u8)s[i] >= ' '; i++) if (s[i] == '{' && braces(s + i, 0, 0)) break;
    start = s;
    system = fs_for_command(&s, &e);
    if (e) return e;
    if ((u8)start[i] < ' ' && s == start) return none;
    if (too_deep()) {
        fs_after_command(system);
        return too_many;
    }
    if (!(l = get_room(sizeof *l))) {
        fs_after_command(system);
        return fs_no_memory;
    }
    mem_set(l, 0, sizeof *l);
    for (i = 0; (u8)s[i] >= ' ' && !e; ) {
        size = s[i] == '{' ? braces(s + i, l, &e) : 0;
        i += size;
        if (size) {
            if (n && line[n - 1] == ' ' && s[i] == ' ') i++;
        } else if (n == sizeof line - 1) e = too_long;
        else line[n++] = s[i++];
    }
    if (e) {
        e = keep(&kept, e);
        shut(l->in);
        shut(l->out);
        give_up(l);
        fs_after_command(system);
        return keep(ERROR, e);
    }
    while (n && line[n - 1] == ' ') n--;
    line[n] = 0;
    l->before = before = OBEYING;
    u8 in = l->in, out = l->out;
    if (out) {
        u32 a[11] = { 254, out };               /* on which filing system? */
        if (!swi(OS_Args, a) && ((a[2] & 0xFF) == 8 || (a[2] & 0xFF) == 23)
            && (l->buffer = get_room(ROOM))) l->to = out;
        RAISED = raised;
    }
    l->system = system;
    push(l, in, out);
    r[0] = (u32)line;
    e = keep(&kept, swi(OS_CLI, r));
    while (R.top && R.top != l) pop();
    if (R.top != l) return keep(ERROR, e);      /* it was closed for a new task */
    if (!e && OBEYING && OBEYING != before) {   /* its commands come later */
        in = l->what & INPUT ? IN : 0;
        out = l->what & OUTPUT ? OUT : 0;
        R.top = l->next;
        if (l->what & INPUT) IN = l->in;
        if (l->what & OUTPUT) OUT = l->out;
        l->in = in;
        l->out = out;
        l->kind = OBEY;
        l->id = OBEYING;
        l->next = R.parked;
        R.parked = l;
        return 0;
    }
    if (e) pop(); else e = keep(&kept, pop());  /* the end may not have been written */
    return keep(ERROR, e);
}

/* ---- characters ---- */

/* c is for the screen: also to the *Spool file.  Returns 1 if it is not for the
 * screen at all, as the output goes to a file.  A device that writes to the
 * screen itself gets there: busy. */
u32 k_out(u32 c)
{
    u32 all = OUT, handle = all ? all : SPOOL, raised = RAISED, r[11] = { c & 0xFF, handle };
    err e;
    level *l = R.top;
    if (R.busy || !handle || (!all && STREAMS & 0x10)) return 0;
    if (all == NOWHERE) return 1;
    if (all) while (l && !(l->what & OUTPUT)) l = l->next;
    R.busy = 1;
    if (all && l && l->to == all) {
        e = l->held == ROOM ? write_out(l) : 0;
        l->buffer[l->held++] = c;
    } else e = swi(OS_BPut, r);
    R.busy = 0;
    if (!e) return all;
    /* It cannot be written, as when the disc is full: say so, once. */
    oserror kept;
    keep(&kept, e);
    if (all) OUT = 0; else SPOOL = 0;
    os(OS_NewLine, 0, 0, 0, 0);
    os(OS_Write0, (u32)kept.text, 0, 0, 0);
    os(OS_NewLine, 0, 0, 0, 0);
    shut(handle);
    if (all && l) OUT = NOWHERE;
    RAISED = raised;                            /* so it is no error of the command */
    return all;
}
/* OS_Plot -> 1 if it has gone there, as VDU 25 */
u32 k_plot(u32 code, u32 x, u32 y)
{
    u8 b[6] = { 25, code, x, x >> 8, y, y >> 8 };
    if (R.busy || (!OUT && !SPOOL)) return 0;
    os(OS_WriteN, (u32)b, 6, 0, 0);
    return 1;
}
/* The file that input comes from, *Exec's or that of a command, is at its end. */
void k_input_end(void)
{
    u32 handle = IN ? IN : EXEC;
    if (IN) IN = 0; else EXEC = 0;
    shut(handle);
}
/* The user gave up. */
void k_escaped(void)
{
    u32 in = IN;
    if (!EFFECTS) k_flush(0);
    IN = 0;
    shut(in);
}

/* ---- the devices ---- */

enum { NUL = 13, PRINTER = 14, SERIAL = 15, VDU = 17, RAWVDU = 18, KBD = 19, RAWKBD = 20 };
#define DEVICE(n, s) { .info = (n) | OPEN_ANY | NULL_NAMES, .name = s }
const fsystem devices[DEVICES] = {
    DEVICE(NUL, "null"), DEVICE(PRINTER, "printer"), DEVICE(SERIAL, "serial"), DEVICE(VDU, "vdu"),
    DEVICE(RAWVDU, "rawvdu"), DEVICE(KBD, "kbd"), DEVICE(RAWKBD, "rawkbd") };
int is_device(const fsystem *s) { return s >= devices && s < devices + DEVICES; }

static err show(u32 number, u32 c)
{
    char text[8];
    u32 r[11] = { c }, format = DUMP;
    if (number == NUL) return 0;
    if (number == RAWVDU || (c >= ' ' && c < 127) || (c > 127 && format & 4))
        return swi(OS_WriteC, r);
    char *to = text;
    switch (format & 3) {
    case 0:
        if (c >= 0x80) *to++ = '|', *to++ = '!', c -= 0x80;
        if (c < ' ' || c == 127) *to++ = '|', c ^= 0x40;
        *to++ = c;
        break;
    case 1: *to++ = '.'; break;
    default:
        *to++ = '<';
        if (format & 1) *to++ = '&';
        r[1] = (u32)to;
        r[2] = 5;
        swi(format & 1 ? 0xD0 : 0xD5, r);       /* OS_ConvertHex2, OS_ConvertCardinal1 */
        to = (char *)r[1];
        *to++ = '>';
    }
    r[0] = (u32)text;
    r[1] = to - text;
    return swi(OS_WriteN, r);
}
/* A character or a line from the keyboard, though this is where the input
 * comes from */
static err typed(u32 number, u32 *r)
{
    u32 in = IN, exec = EXEC;
    err e;
    IN = 0;
    EXEC = 0;
    e = swi(number, r);
    IN = in;
    EXEC = exec;
    if (e || !(r[10] & CARRY)) return e;
    os(OS_Byte, 126, 0, 0, 0);
    os(OS_NewLine, 0, 0, 0, 0);
    return escape;
}
static err get(u32 number, u32 *r)
{
    u32 v[11] = { (u32)R.line, 254, 0, 255 };
    err e;
    if (number == NUL) { r[8] = CARRY; return 0; }
    if (number == RAWKBD) {
        if (!(e = typed(OS_ReadC, v))) r[0] = v[0];
        return e;
    }
    if (R.at == R.length) {
        if ((e = typed(OS_ReadLine, v))) return e;
        R.at = 0;
        R.length = v[1] + 1;
        R.line[v[1]] = 10;
    }
    r[0] = R.line[R.at++];
    if (r[0] == 4) r[8] = CARRY;                /* Ctrl-D: the end */
    return 0;
}
/* As a routine of a filing system in a module: see call() of fsmodule.c. */
err device_call(const fsystem *s, u32 which, u32 *r)
{
    u32 number = s->info & 0xFF, keys = number >= KBD;
    const u8 *p;
    err e = 0;
    if (number == PRINTER) return printer_call(which, r);
    if (number == SERIAL) return serial_call(which, r);
    r[8] = 0;
    switch (which) {
    case OPEN:
        r[1] = number == NUL || keys == !r[0];
        if (number == KBD && r[1]) {
            if (R.line) r[1] = 0;
            else if (!(R.line = get_room(256))) return fs_no_memory;
            else R.at = R.length = 0;
        }
        r[0] = number == NUL ? 3u << 30 : (keys ? 1u << 30 : 1u << 31) | 1u << 27;
        r[2] = 0;
        break;
    case GET: return get(number, r);
    case PUT: return show(number, r[0] & 0xFF);
    case ARGS:
        if (r[0] == 5 && (number == NUL || (number == KBD && R.at < R.length && R.line[R.at] == 4)))
            r[8] = CARRY;
        if (r[0] != 7) r[2] = r[3] = 0;
        break;
    case CLOSE:
        if (number != KBD) break;
        give_back(R.line);
        R.line = 0;
        break;
    case WHOLE:
        if (r[0] == 5) r[0] = 0;                /* there never is a file */
        else if (!r[0] && keys) return only_out;
        else if (!r[0])
            for (p = (const u8 *)r[4]; p < (const u8 *)r[5] && !e; p++) e = show(number, *p);
    }
    return e;
}
