/* SPDX-License-Identifier: Apache-2.0
 * assembler.c - the assembler between [ and ] of a BASIC program: the
 * instructions of the ARM2 and SWP.
 */
#include "basic.h"
#include "basic2.h"

#define PP vint['P' - '@']
#define OO vint['O' - '@']
#define LL vint['L' - '@']

enum { K_ALU, K_MOV, K_CMP, K_BRANCH, K_LDR, K_LDM, K_SWI, K_MUL, K_MLA, K_SWP,
       K_ADR, K_BYTES, K_HALVES, K_WORDS, K_TEXT, K_ALIGN, K_OPT, K_NOP };

static const struct op { char name[6]; u8 kind, code; } ops[] = {
    { "AND", K_ALU, 0 }, { "EOR", K_ALU, 1 }, { "SUB", K_ALU, 2 }, { "RSB", K_ALU, 3 },
    { "ADD", K_ALU, 4 }, { "ADC", K_ALU, 5 }, { "SBC", K_ALU, 6 }, { "RSC", K_ALU, 7 },
    { "TST", K_CMP, 8 }, { "TEQ", K_CMP, 9 }, { "CMP", K_CMP, 10 }, { "CMN", K_CMP, 11 },
    { "ORR", K_ALU, 12 }, { "MOV", K_MOV, 13 }, { "BIC", K_ALU, 14 }, { "MVN", K_MOV, 15 },
    { "BL", K_BRANCH, 1 }, { "B", K_BRANCH, 0 }, { "LDR", K_LDR, 1 }, { "STR", K_LDR, 0 },
    { "LDM", K_LDM, 1 }, { "STM", K_LDM, 0 }, { "SWI", K_SWI, 0 }, { "MUL", K_MUL, 0 },
    { "MLA", K_MLA, 0 }, { "SWP", K_SWP, 0 }, { "ADR", K_ADR, 0 },
    { "EQUB", K_BYTES, 0 }, { "EQUW", K_HALVES, 0 }, { "EQUD", K_WORDS, 0 },
    { "EQUS", K_TEXT, 0 }, { "DCB", K_BYTES, 0 }, { "DCW", K_HALVES, 0 },
    { "DCD", K_WORDS, 0 }, { "ALIGN", K_ALIGN, 0 }, { "OPT", K_OPT, 0 },
    { "NOP", K_NOP, 0 }
};
static const char conditions[] = "EQNECSCCMIPLVSVCHILSGELTGTLEALNVHSLO";
static const char modes[] = "IAIBDADBFDEDFAEA";
/* P and U of the modes, for loading and for storing */
static const u8 load_mode[] = { 1, 3, 0, 2, 1, 3, 0, 2 };
static const u8 store_mode[] = { 1, 3, 0, 2, 2, 0, 3, 1 };

static int bad(void) { return opt & 2; }

static void complain(int number, const char *what)
{
    if (bad()) error(number, what);
}

static int upper(int c) { return c >= 'a' && c <= 'z' ? c - 32 : c; }

/* The word at pc, in capitals and with tokens spelled out -> its end.  Letters
 * whose case is not that of the first one stay small. */
static const u8 *word(char *to, int room)
{
    const u8 *s = pc;
    int n = 0, small = 0;
    while (n < room - 11) {
        if (name_char(*s)) {
            int c = *s++, u = upper(c);
            if (!n) small = c != u;
            to[n++] = (char)(u >= 'A' && u <= 'Z' && (c != u) != small ? u + 32 : u);
        }
        else if (*s >= 0x7F && *s != T_LINENO && !(*s >= T_ESCFN && *s <= T_ESCST))
            n += token_text(*s++, to + n);
        else break;
    }
    to[n] = 0;
    return s;
}

static void emit(u32 w, int size)
{
    u8 *a = (u8 *)(opt & 4 ? OO : PP);
    int i;
    if (opt & 8 && (int)a + size > LL) error(8, "Assembler limit reached");
    for (i = 0; i < size; i++) a[i] = (u8)(w >> 8 * i);
    PP += size;
    if (opt & 4) OO += size;
}

static int one_reg(int listed)               /* in a list, 0-3 is four of them */
{
    char t[24];
    const u8 *s;
    int n;
    if (spaces() == '(') {              /* (link)! */
        pc++;
        n = expr_int();
        need(')');
        goto check;
    }
    s = word(t, sizeof t);
    if (t[0] == 'R' && t[1] >= '0' && t[1] <= '9') {
        n = t[1] - '0';
        if (t[2] >= '0' && t[2] <= '9') { n = n * 10 + t[2] - '0'; if (t[3]) n = 16; }
        else if (t[2]) n = 16;
        if (n < 16) { pc = s; return n; }
    }
    if (t[2] == 0) {
        if (t[0] == 'P' && upper(t[1]) == 'C') { pc = s; return 15; }
        if (t[0] == 'L' && upper(t[1]) == 'R') { pc = s; return 14; }
        if (t[0] == 'S' && upper(t[1]) == 'P') { pc = s; return 13; }
    }
    if (listed) {
        val v;
        factor_only(&v);
        n = to_int(&v);
    } else n = expr_int();
check:
    if (n < 0 || n > 15) error(3, "Bad register");
    return n;
}
static int reg(void) { return one_reg(0); }

static u32 immediate(u32 v)
{
    u32 r;
    for (r = 0; r < 16; r++) {
        u32 x = r ? v << 2 * r | v >> (32 - 2 * r) : v;
        if (x < 256) return r << 8 | x;
    }
    complain(2, "Bad immediate constant");
    return 0;
}

static u32 shift(int by_register)       /* after the comma: LSL #n and so on */
{
    char t[24];
    u32 k;
    spaces();
    pc = word(t, sizeof t);
    if (t[0] == 'R' && t[1] == 'R' && t[2] == 'X') return 3u << 5;
    if (t[0] == 'L' && t[1] == 'S' && t[2] == 'L') k = 0;
    else if (t[0] == 'A' && t[1] == 'S' && t[2] == 'L') k = 0;
    else if (t[0] == 'L' && t[1] == 'S' && t[2] == 'R') k = 1;
    else if (t[0] == 'A' && t[1] == 'S' && t[2] == 'R') k = 2;
    else if (t[0] == 'R' && t[1] == 'O' && t[2] == 'R') k = 3;
    else error(4, "Bad shift");
    if (spaces() == '#') {
        int n;
        pc++;
        n = expr_int();
        if (n == 0) return 0;
        if (n < 0 || n > 32 || (n == 32 && (k == 0 || k == 3))) {
            complain(4, "Bad shift");
            n = 1;
        }
        return (u32)(n & 31) << 7 | k << 5;
    }
    if (!by_register) error(4, "Bad shift");
    return (u32)reg() << 8 | k << 5 | 1u << 4;
}

static u32 operand2(void)
{
    u32 r;
    if (spaces() == '#') {
        u32 v;
        pc++;
        v = (u32)expr_int();
        if (comma()) return 1u << 25 | (u32)(expr_int() >> 1 & 15) << 8 | (v & 255);
        return 1u << 25 | immediate(v);
    }
    r = (u32)reg();
    if (comma()) r |= shift(1);
    return r;
}

/* From here to address a: the 12 bits and U of LDR. */
static u32 near(int a)
{
    int d = a - (PP + 8);
    u32 up = 1u << 23;
    if (d < 0) { d = -d; up = 0; }
    if (d > 4095) { complain(1, "Address out of range"); d = 0; }
    return up | (u32)d;
}

static u32 address(int translate)
{
    u32 n, w = 0, pre = translate ? 0 : 1u << 24;
    if (spaces() != '[') return 1u << 24 | 15u << 16 | near(expr_int());
    pc++;
    n = (u32)reg() << 16;
    if (spaces() == ']') {
        pc++;
        if (!comma()) {
            if (spaces() == '!') { pc++; return n | pre | 1u << 23 | 1u << 21; }
            return n | pre | 1u << 23 | (translate ? 1u << 21 : 0);
        }
        pre = 0;
        w = translate ? 1u << 21 : 0;
    } else {
        need(',');
    }
    if (spaces() == '#') {
        int d;
        pc++;
        d = expr_int();
        if (d < 0) d = -d; else w |= 1u << 23;
        if (d > 4095) { complain(1, "Bad address offset"); d = 0; }
        w |= (u32)d;
    } else {
        w |= 1u << 25;
        if (spaces() == '-') pc++;
        else { if (*pc == '+') pc++; w |= 1u << 23; }
        w |= (u32)reg();
        if (comma()) w |= shift(0);
    }
    if (pre) {
        need(']');
        if (spaces() == '!') { pc++; w |= 1u << 21; }
    }
    return n | w | pre;
}

static u32 register_list(void)
{
    u32 list = 0;
    if (spaces() != '{') return (u32)expr_int() & 0xFFFF;
    pc++;
    for (;;) {
        int a, b;
        if (spaces() == '}') break;
        a = b = one_reg(1);
        if (spaces() == '-') { pc++; b = one_reg(1); }
        if (b < a) { int t = a; a = b; b = t; }
        for (; a <= b; a++) list |= 1u << a;
        if (!comma()) break;
    }
    need('}');
    return list;
}

static void align(void)
{
    while (PP & 3) emit(0, 1);
}

static int same(const char *a, const char *b, int n)
{
    while (n--) if (*a++ != *b++) return 0;
    return 1;
}

/* The instruction whose name is t, the word at from.  What comes after a name
 * needs no space, as in OPTpass% or MOVR0,#1. */
static void instruction(const char *t, const u8 *from)
{
    unsigned i, last = sizeof ops / sizeof ops[0];
    for (i = 0; i < 2 * last; i++) {
        const struct op *o = &ops[i % last];
        const char *s = t;
        u32 cond = 14, w;
        int n = 0, c, mode = -1, flag = 0;
        while (n < 6 && o->name[n] && s[n] == o->name[n]) n++;
        if (n < 6 && o->name[n]) continue;
        s += n;
        if (o->kind < K_BYTES && s[0] && s[1])
            for (c = 0; c < 18; c++)
                if (same(s, conditions + 2 * c, 2)) {
                    cond = c < 16 ? (u32)c : (u32)c - 14;       /* HS LO = CS CC */
                    s += 2;
                    break;
                }
        cond <<= 28;
        /* what else may follow the name */
        switch (o->kind) {
        case K_ALU: case K_MOV: case K_MUL: case K_MLA:
            if (*s == 'S') { flag = 1; s++; }
            break;
        case K_CMP:
            if (*s == 'S') s++;
            if (*s == 'P') { flag = 1; s++; }
            break;
        case K_LDR:
            if (*s == 'B') { flag |= 1; s++; }
            if (*s == 'T') { flag |= 2; s++; }
            break;
        case K_SWP:
            if (*s == 'B') { flag = 1; s++; }
            break;
        case K_LDM:
            for (c = 0; c < 8 && s[0]; c++)
                if (same(s, modes + 2 * c, 2)) { mode = c; s += 2; break; }
            if (mode < 0) continue;
            break;
        case K_ADR:
            if (*s == 'L') s++;
            break;
        }
        if (*s) {
            char spelled[12];
            if (i < last) continue;
            if (o->kind == K_BRANCH && o->code && (*s == 'E' || *s == 'T' || *s == 'S')) continue;
            for (n = (int)(s - t); n > 0; from++) n -= *from < 0x7F ? 1 : token_text(*from, spelled);
            if (n) continue;
            pc = from;
        }
        if (o->kind < K_BYTES || o->kind == K_NOP) align();
        switch (o->kind) {
        case K_ALU: {
            u32 d = (u32)reg(), a;
            need(',');
            a = (u32)reg();
            need(',');
            emit(cond | (u32)o->code << 21 | (u32)flag << 20 | a << 16 | d << 12 | operand2(), 4);
            return;
        }
        case K_MOV: {
            u32 d = (u32)reg();
            need(',');
            emit(cond | (u32)o->code << 21 | (u32)flag << 20 | d << 12 | operand2(), 4);
            return;
        }
        case K_CMP: {
            u32 a = (u32)reg();
            need(',');
            emit(cond | (u32)o->code << 21 | 1u << 20 | a << 16 | (flag ? 0xF000u : 0)
                 | operand2(), 4);
            return;
        }
        case K_BRANCH: {
            /* A label can follow odd bytes: the instruction after it is at
             * the next word. */
            int d = expr_int() + 3 - (PP + 8);
            emit(cond | (o->code ? 0xB000000u : 0xA000000u) | ((u32)d >> 2 & 0xFFFFFF), 4);
            return;
        }
        case K_LDR: {
            u32 d = (u32)reg();
            need(',');
            emit(cond | 1u << 26 | (u32)o->code << 20 | (u32)(flag & 1) << 22 | d << 12
                 | address(flag & 2), 4);
            return;
        }
        case K_LDM:
            w = cond | 1u << 27 | (u32)o->code << 20 | (u32)reg() << 16
                | (u32)(o->code ? load_mode : store_mode)[mode] << 23;
            if (spaces() == '!') { pc++; w |= 1u << 21; }
            need(',');
            w |= register_list();
            if (spaces() == '^') { pc++; w |= 1u << 22; }
            emit(w, 4);
            return;
        case K_SWI: {
            val v;
            expr(&v);
            if (v.t == V_STR) {
                u32 r[11];
                v.u.s.p[v.u.s.len] = 0;
                r[1] = (u32)v.u.s.p;
                fail(swi(OS_SWINumberFromString, r));
                w = r[0];
            } else {
                w = (u32)to_int(&v);
            }
            emit(cond | 15u << 24 | (w & 0xFFFFFF), 4);
            return;
        }
        case K_MUL: case K_MLA: {
            u32 d = (u32)reg(), m, a = 0;
            need(',');
            m = (u32)reg();
            need(',');
            w = (u32)reg();
            if (o->kind == K_MLA) { need(','); a = 1u << 21 | (u32)reg() << 12; }
            if (d == m) complain(3, "Bad register");
            emit(cond | (u32)flag << 20 | d << 16 | w << 8 | 9u << 4 | m | a, 4);
            return;
        }
        case K_SWP: {
            u32 d = (u32)reg(), m;
            need(',');
            m = (u32)reg();
            need(',');
            need('[');
            w = (u32)reg();
            need(']');
            emit(cond | 1u << 24 | (u32)flag << 22 | w << 16 | d << 12 | 9u << 4 | m, 4);
            return;
        }
        case K_ADR: {
            u32 r = (u32)reg();
            int d;
            need(',');
            d = expr_int() - (PP + 8);
            w = d < 0 ? 2u << 21 | immediate((u32)-d) : 4u << 21 | immediate((u32)d);
            emit(cond | 1u << 25 | w | 15u << 16 | r << 12, 4);
            return;
        }
        case K_BYTES: case K_HALVES: case K_WORDS: case K_TEXT:
            do {
                val v;
                expr(&v);
                if (v.t == V_STR) {
                    int k;
                    for (k = 0; k < v.u.s.len; k++) emit((u8)v.u.s.p[k], 1);
                } else {
                    emit((u32)to_int(&v), o->kind == K_HALVES ? 2 : o->kind == K_WORDS ? 4 : 1);
                }
            } while (comma());
            return;
        case K_ALIGN: align(); return;
        case K_OPT: opt = expr_int(); return;
        case K_NOP: emit(0xE1A00000u, 4); return;
        }
    }
    error(1, "No such mnemonic");
}

static void put_hex(u32 v)
{
    int s;
    for (s = 28; s >= 0; s -= 4) put("0123456789ABCDEF"[v >> s & 15]);
}

static void show(int at, const u8 *from)
{
    const u8 *a = (u8 *)(opt & 4 ? OO - (PP - at) : at);
    int n = PP - at, i;
    put_hex((u32)at);
    put(' ');
    if (n >= 4) put_hex((u32)(a[0] | a[1] << 8 | a[2] << 16 | a[3] << 24));
    else for (i = 0; i < 8; i++) put(' ');
    put(' ');
    list_line(from, (int)(pc - from), 0);
    newline();
}

void assemble(void)
{
    opt = 3;
    guess = 0;
    if (at_end() && *pc == ':') pc++;
    for (;;) {
        char t[32];
        const u8 *from;
        int c = spaces(), at = PP;
        end_of_statement();             /* temporary texts and Escape */
        if (c == 13) {
            if (pc[1] == 0xFF) error(0, "Missing ]");
            pc += 4;
            continue;
        }
        if (c == ':') { pc++; continue; }
        if (c == ']') { pc++; guess = 0; return; }
        from = pc;
        guess = !bad();
        if (c == '.') {
            lval l;
            val v;
            pc++;
            if (!lvalue(&l, 1)) syntax();
            v.t = V_INT; v.u.i = PP;
            store(&l, &v);
            c = spaces();
        }
        if (c == ';' || c == '\\' || c == T_REM) {      /* a comment */
            while (*pc != 13 && *pc != ':') pc++;
        } else if (c != ':' && c != 13 && c != ']') {
            if (c == '=') { pc++; instruction("EQUB", pc); }
            else if (c == T_FN) {       /* a macro: only what it assembles counts */
                val v;
                expr(&v);
            }
            else {
                const u8 *s = word(t, sizeof t), *from = pc;
                if (s == pc) syntax();
                pc = s;
                instruction(t, from);
            }
            c = spaces();
            if (c == ';' || c == '\\' || c == T_REM)
                while (*pc != 13 && *pc != ':') pc++;
            else if (c != ':' && c != 13 && c != ']') syntax();
        }
        if (opt & 1) show(at, from);
    }
}
