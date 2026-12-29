/* SPDX-License-Identifier: Apache-2.0
 * debug.c - the commands of the module Debugger, but for the disassembler.
 *
 * Written from the public RISC OS 2 descriptions only.  A break point is a
 * branch to code in the module area that keeps r14 and calls break_entry in
 * debugmod.S; the registers go to the place that OS_ChangeEnvironment 13 has
 * set, or else to one of the kernel.
 */
#include "kernel.h"
#include "command.h"
#include "more.h"

enum { POINTS = 16, APP = 0x8000, PC_BITS = 0x03FFFFFC };
typedef struct {
    u32 code[2], r[15];                         /* r0 to r14 */
    u32 at, old, out[3];                        /* the instruction, and on */
} point;
static struct {
    point *points;                              /* or 0: none yet */
    u32 r[16], svc_sp, stopped, go_on;
} D __attribute__((section(".kernel_bss")));

void break_entry(void);
void resume(u32 *r, u32 svc_sp) __attribute__((noreturn));
u32  disassemble(u32 word, u32 at);             /* disasm.c */
extern char disasm_text[];

u32 *debug_registers(void) { return D.r; }
static u32 *registers(void)
{
    u32 r[11] = { 13, 0, 0, 0 };                /* OS_ChangeEnvironment */
    swi(0x40, r);
    return (u32 *)r[1];
}
static int is_memory(u32 from, u32 to)
{
    u32 r[11] = { from, to };
    if (from >= 0x03800000 && to <= 0x04000000 && from <= to) return 1;     /* the ROM */
    return !swi(0x3A, r) && !(r[10] & CARRY);   /* OS_ValidateAddress */
}
/* A processor exception at r[13] - back; r = r0 to r12 and r14 of SVC mode */
void k_keep_regs(const u32 *r, u32 back)
{
    u32 *to = registers();
    mem_copy(to, r, 52);
    if (r[13] & 3) to[13] = (u32)(r + 14), to[14] = 0;      /* that one is lost */
    else user_regs(to + 13);
    to[15] = ((r[13] - back) & PC_BITS) | (r[13] & ~PC_BITS);
    D.stopped = 0;
}

/* ---- numbers ---- */

/* A hexadecimal number or a register -> 1, and *ps after it and the spaces */
static int value_at(const char **ps, u32 *v)
{
    static const char names[][3] = { "SP", "LR", "PC" };
    const char *s = skip(*ps);
    u32 n = length_of(s), i, word = 0;
    for (i = 0; i < n && s[i] != '+' && s[i] != '-'; i++) ;
    n = i;
    for (i = 0; i < 3; i++)
        if (n == 2 && (s[0] & 0xDF) == names[i][0] && (s[1] & 0xDF) == names[i][1]) { i += 13; goto found; }
    if ((*s & 0xDF) == 'R' && n >= 2 && n <= 3) {
        i = s[1] - '0';
        if (n == 3) i = i * 10 + s[2] - '0';
        if (i < 16) goto found;
    }
    for (i = *s == '&'; i < n; i++) {
        u32 c = s[i], d = c - '0' < 10 ? c - '0' : (c & 0xDF) - 'A' < 6 ? (c & 0xDF) - 'A' + 10 : 16;
        if (d > 15) return 0;
        word = word << 4 | d;
    }
    if (i == (*s == '&')) return 0;
    goto end;
found:
    word = registers()[i];
    if (i == 15 || (i == 14 && n == 2 && (*s & 0xDF) == 'L')) word &= PC_BITS;
end:
    *v = word;
    *ps = skip(s + n);
    return 1;
}
static err bad(void) { return problem(0x1E7, "That is not a hexadecimal number or a register"); }
static err bad_address(void) { return problem(0x1E8, "There is no memory at that address"); }
static int byte_mode(const char **ps)
{
    const char *s = skip(*ps);
    if ((*s & 0xDF) != 'B' || s[1] != ' ') return 0;
    *ps = skip(s + 1);
    return 1;
}
/* <from> [[+|-]<to> [+<length>]] */
static err range(const char *s, u32 *from, u32 *to, u32 usual)
{
    u32 v;
    char sign;
    if (!value_at(&s, from)) return bad();
    *to = *from + usual;
    if (*s) {
        sign = *s;
        if (sign == '+' || sign == '-') s++;
        if (!value_at(&s, &v)) return bad();
        *to = sign == '+' ? *from + v : sign == '-' ? *from - v : v;
        if (*s == '+') {
            s++;
            *from = *to;
            if (!value_at(&s, &v)) return bad();
            *to = *from + v;
        } else if (sign == '-') v = *from, *from = *to, *to = v;
        if (length_of(s)) return bad();
    }
    if (*to < *from || !is_memory(*from, *to)) return bad_address();
    return 0;
}

/* ---- *Memory, *MemoryI, *MemoryA and *InitStore ---- */

static void say_text(const u8 *p, u32 n)
{
    while (n--) {
        u32 c = *p++;
        os(OS_WriteC, c < 32 || c == 127 ? '.' : c, 0, 0, 0);
    }
}
static int escape(void)
{
    u32 r[11];
    if (swi(0x2C, r) || !(r[10] & CARRY)) return 0;     /* OS_ReadEscapeState */
    os(OS_Byte, 126, 0, 0, 0);
    return 1;
}
static err escaped(void) { return problem(0x11, "Escape"); }

err memory_command(const char *s)
{
    u32 from, to, bytes = byte_mode(&s), i;
    err e = range(s, &from, &to, 256);
    if (e) return e;
    if (!bytes) from &= ~3u;
    say_line(bytes ? "Address  : 00 01 02 03 04 05 06 07 08 09 0A 0B 0C 0D 0E 0F : ASCII data"
                   : "Address  : 3 2 1 0  7 6 5 4  B A 9 8  F E D C  : ASCII data");
    for (; from < to; from += 16) {
        if (escape()) return escaped();
        say_hex(from, 8);
        say(" : ");
        for (i = 0; i < 16; i += bytes ? 1 : 4) {
            if (bytes) say_hex(BYTE(from + i), 2);
            else say_hex(WORD(from + i), 8);
            say(" ");
        }
        say(": ");
        say_text((const u8 *)from, 16);
        new_line();
    }
    return 0;
}
static void instruction(u32 at)
{
    say_text((const u8 *)at, 4);
    say(" : ");
    say_hex(WORD(at), 8);
    say(" : ");
    disassemble(WORD(at), at);
    say_line(disasm_text);
}
err memoryi_command(const char *s)
{
    u32 from, to;
    err e = range(s, &from, &to, 24 * 4);
    if (e) return e;
    for (from &= ~3u; from < to; from += 4) {
        if (escape()) return escaped();
        say_hex(from, 8);
        say(" : ");
        instruction(from);
    }
    return 0;
}
err memorya_command(const char *s)
{
    char line[32];
    u32 at, v, bytes = byte_mode(&s), step = bytes ? 1 : 4, up = 1;
    if (!value_at(&s, &at)) return bad();
    if (!bytes) at &= ~3u;
    if (*s) {
        if (!value_at(&s, &v) || length_of(s)) return bad();
        if (!is_memory(at, at + step) || at >= 0x02000000) return bad_address();
        if (bytes) BYTE(at) = v; else WORD(at) = v;
        return 0;
    }
    for (;;) {
        u32 r[11] = { (u32)line, 30, ' ', 126 };
        if (!is_memory(at, at + step)) return bad_address();
        say(up ? "+ " : "- ");
        say_hex(at, 8);
        say(" : ");
        if (bytes) {
            say_text((const u8 *)at, 1);
            say(" : ");
            say_hex(BYTE(at), 2);
            new_line();
        } else instruction(at);
        say("  Enter new value : ");
        if (swi(OS_ReadLine, r)) return 0;
        if (r[10] & CARRY) { os(OS_Byte, 126, 0, 0, 0); return escaped(); }
        line[r[1]] = 0;
        s = skip(line);
        if (*s == '.') return 0;
        if (*s == '+') up = 1;
        else if (*s == '-') up = 0;
        else if (*s) {
            if (!value_at(&s, &v) || length_of(s)) { say_line("That is not a number"); continue; }
            if (at >= 0x02000000) return bad_address();
            if (bytes) BYTE(at) = v; else WORD(at) = v;
        }
        at += up ? step : -step;
    }
}
err initstore_command(const char *s)
{
    u32 v = 0xE1000090, r[11], at;
    s = skip(s);
    if (*s && !value_at(&s, &v)) return bad();
    swi(0x10, r);                               /* OS_GetEnv */
    for (at = APP; at < r[1]; at += 4) WORD(at) = v;
    return 0;
}

/* ---- break points ---- */

static u32 branch(u32 from, u32 to) { return (to - from - 8) >> 2 & 0xFFFFFF; }
static point *at_point(u32 at)
{
    u32 i;
    for (i = 0; D.points && i < POINTS; i++) if (D.points[i].at == at) return &D.points[i];
    return 0;
}
static void clear(point *p)
{
    if (is_memory(p->at, p->at + 4) && WORD(p->at) == (0xEA000000 | branch(p->at, (u32)p->code)))
        WORD(p->at) = p->old;                   /* else another program is there */
    p->at = 0;
}
err breakset_command(const char *s)
{
    u32 at;
    point *p;
    if (!value_at(&s, &at)) return bad();
    if (at & 3 || !at || at >= 0x02000000 || !is_memory(at, at + 4)) return problem(0x1E9, "Bad breakpoint address");
    if (at_point(at)) return 0;
    if (!D.points) {
        if (!(D.points = get_room(POINTS * sizeof *p))) return problem(0x101, "No room in module area");
        mem_set(D.points, 0, POINTS * sizeof *p);
    }
    if (!(p = at_point(0))) return problem(0x1EA, "There are 16 break points already");
    p->code[0] = 0xE58FE038;                    /* str r14, r[14] */
    p->code[1] = 0xEB000000 | branch((u32)&p->code[1], (u32)break_entry);
    p->at = at;
    p->old = WORD(at);
    p->out[0] = p->old;
    p->out[1] = 0xE51FF004;                     /* ldr pc, the next word */
    p->out[2] = at + 4;
    WORD(at) = 0xEA000000 | branch(at, (u32)p->code);
    return 0;
}
err breakclr_command(const char *s)
{
    u32 at, i;
    point *p;
    if (*skip(s)) {
        if (!value_at(&s, &at)) return bad();
        if (!(p = at_point(at)) || !at) return problem(0x1EB, "There is no break point there");
        clear(p);
        return 0;
    }
    say("Clear all breakpoints [Y/<anything>]? ");
    i = os(OS_ReadC, 0, 0, 0, 0);
    new_line();
    if ((i & 0xDF) == 'Y')
        for (i = 0; D.points && i < POINTS; i++) if (D.points[i].at) clear(&D.points[i]);
    return 0;
}
err breaklist_command(void)
{
    u32 i, n = 0;
    for (i = 0; D.points && i < POINTS; i++) {
        if (!D.points[i].at) continue;
        if (!n++) say_line("Address     Old Data");
        say_hex(D.points[i].at, 8);
        say("    ");
        say_hex(D.points[i].old, 8);
        new_line();
    }
    if (!n) say_line("No breakpoints are set");
    return 0;
}
err showregs_command(void)
{
    static const char modes[4][4] = { "USR", "FIQ", "IRQ", "SVC" };
    u32 *r = registers(), i;
    say("Register dump (stored at &");
    say_hex((u32)r, 8);
    say_line(") is:");
    for (i = 0; i < 16; i++) {
        say("R");
        say_number(i, 0);
        say(i < 10 ? "  = " : " = ");
        say_hex(r[i], 8);
        if (i % 4 == 3) new_line(); else say(" ");
    }
    say("Mode ");
    say(modes[r[15] & 3]);
    say(" flags set : ");
    for (i = 0; i < 6; i++) os(OS_WriteC, "NZCVIF"[i] | (r[15] << i >> 31 ? 0 : 32), 0, 0, 0);
    new_line();
    return 0;
}
/* From break_entry: the flags and the mode, the registers in a break point, and
 * where the stack of SVC mode is */
void __attribute__((noreturn)) break_hit(u32 flags, u32 *r, u32 svc_sp)
{
    point *p = (point *)(r - 2);
    u32 *to = registers();
    mem_copy(to, r, 60);
    to[15] = p->at | (flags & ~PC_BITS);
    D.svc_sp = svc_sp;
    D.stopped = 1;
    D.go_on = 0;
    say("Stopped at break point set at &");
    say_hex(p->at, 8);
    new_line();
    showregs_command();
    command_prompt("Debug*", 0, &D.go_on);
    if (D.go_on) {
        mem_copy(D.r, registers(), 64);
        if (D.go_on != 1) D.r[15] = (D.r[15] & ~PC_BITS) | D.go_on;
        D.go_on = D.stopped = 0;
        resume(D.r, D.svc_sp);
    }
    os(0x11, 0, 0, 0, 0);                       /* OS_Exit */
    for (;;) ;
}
err continue_command(void)
{
    u32 key, at = registers()[15] & PC_BITS;
    point *p;
    if (!D.stopped) return problem(0x1EC, "No program is at a break point");
    if (!(p = at_point(at))) { D.go_on = 1; return 0; }
    say("Continue from breakpoint set at &");
    say_hex(at, 8);
    new_line();
    say("Execute out of line? [Y/<anything>]? ");
    key = os(OS_ReadC, 0, 0, 0, 0);
    new_line();
    if ((key & 0xDF) == 'Y') D.go_on = (u32)p->out;
    return 0;
}
err debug_command(void) { return command_prompt("Debug*", -1, 0), (err)0; }
