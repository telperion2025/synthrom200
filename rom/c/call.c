/* SPDX-License-Identifier: Apache-2.0
 * call.c - CALL and USR: the list of variables, the calls to the BBC
 * Micro's operating system, and the parts of BASIC that machine code can call
 * through the table at r14 (basicmod.S).
 *
 * Written from the public descriptions of BBC BASIC V only.
 */
#include "basic.h"
#include "basic2.h"

struct param { u32 address, type; };
u32 lists[5];                                   /* TIMEOF: not used, local arrays, installed
                                                 * and other libraries, overlays */

static const unsigned short type_of[] = { 0, 4, 5, 0x80, 0, 0x81, 5, 0x104, 0x105, 0x180 };

/* A MOS call: which SWI, and how it takes A, X and Y -> what USR gives */
static int mos(u32 address)
{
    static const u8 calls[][2] = { { OS_Find, 1 }, { OS_GBPB, 0 }, { OS_BPut, 2 }, { OS_BGet, 2 }, { OS_Args, 0 },
        { OS_File, 0 }, { OS_ReadC, 0 }, { OS_WriteC, 0 }, { OS_NewLine, 0 }, { 0, 0 }, { OS_WriteC, 0 },
        { OS_Word, 1 }, { OS_Byte, 0 }, { OS_CLI, 3 } };
    u32 n = (address - 0xFFCE) / 3, a = (u32)vint[1] & 0xFF, x = (u32)vint['X' - '@'], y = (u32)vint['Y' - '@'];
    u32 r[11], how, swi_;
    if (address == 0xFFE7 || address == 0xFFE3) n = address == 0xFFE3 ? 7 : 8;
    else if (address >= 0xFFEE) n = (address - 0xFFEE) / 3 + 10;
    swi_ = calls[n][0];
    how = calls[n][1];
    if (address == 0xFFE3 && a == 13) swi_ = OS_NewLine;
    r[0] = a; r[1] = x; r[2] = y;
    if (how == 1 || how == 3) r[1] = x & 0xFFFFFF00 ? x : (x & 0xFF) | (y & 0xFF) << 8;
    if (how == 2) r[1] = y & 0xFF;
    if (how == 3) r[0] = r[1];
    fail(swi(swi_, r));
    return (int)((r[0] & 0xFF) | (r[1] & 0xFF) << 8 | (r[2] & 0xFF) << 16 | (r[10] >> 28) << 24);
}
int call(u32 address, int with)
{
    struct param list[32], t;
    int n = 0, i;
    lval l;
    while (with && comma()) {
        if (n == 32 || !lvalue(&l, 0)) error(26, "Unknown or missing variable");
        list[n].address = (u32)l.a;
        list[n++].type = type_of[l.k];
    }
    if (!n && address >= 0xFFCE && address <= 0xFFF7) return mos(address);
    for (i = 0; i < n / 2; i++) { t = list[i]; list[i] = list[n - 1 - i]; list[n - 1 - i] = t; }
    lists[3] = library_list();
    return call_code(address, &vint[1], list, n);
}

/* ---- from machine code ---- */

struct regs { u32 r[13]; };
#define STRING  0
#define INTEGER 0x40000000u
#define REAL    0x80000000u

static fp get_fp(const u32 *r)
{
    fp f = { r[0], (short)r[1], (short)(r[3] >> 31) };
    return f;
}
static void put_fp(u32 *r, fp f)
{
    r[0] = f.m;
    r[1] = (u32)f.e;
    r[2] = 0;
    r[3] = (u32)f.s << 31;
}
static u32 give(u32 *r, const val *v)
{
    if (v->t == V_STR) {
        mem_copy(text, v->u.s.p, (u32)v->u.s.len);
        r[2] = (u32)text + (u32)v->u.s.len;
        r[9] = STRING;
        return 1u << 30;                        /* Z */
    }
    if (v->t == V_INT) { r[0] = (u32)v->u.i; r[9] = INTEGER; return 0; }
    if (v->t == V_ARRAY) error(14, "Undimensioned array");
    put_fp(r, v->u.f);
    r[9] = REAL;
    return 1u << 31;                            /* N */
}
static lval place(u32 a, u32 type)
{
    lval l;
    l.a = (void *)a;
    for (l.k = L_BYTE; type_of[l.k] != type; )
        if (l.k == L_BYTE) l.k = L_INT;
        else if (l.k == L_STR) l.k = L_TEXT;
        else if (l.k >= L_TEXT) syntax();
        else l.k++;
    return l;
}
/* Call n of the table with the registers r -> N, Z, C and V */
u32 call_back(int n, u32 *r)
{
    val v;
    lval l;
    int c;
    switch (n) {
    case 0:                                     /* VARIND */
        l = place(r[0], r[9]);
        load(&l, &v);
        return give(r, &v);
    case 1:                                     /* STOREA */
        l = place(r[4], r[5]);
        if (r[9] == STRING) { v.t = V_STR; v.u.s.p = text; v.u.s.len = (int)(r[2] - (u32)text); }
        else if (r[9] == INTEGER) { v.t = V_INT; v.u.i = (int)r[0]; }
        else { v.t = V_FP; v.u.f = get_fp(r); }
        store(&l, &v);
        return 0;
    case 2:                                     /* STSTORE */
        l = place(r[4], 0x80);
        v.t = V_STR; v.u.s.p = (char *)r[3]; v.u.s.len = (int)(r[2] - r[3]);
        store(&l, &v);
        return 0;
    case 3:                                     /* LVBLNK, */
    case 4:                                     /* CREATE: the name is where the first left it */
        pc = (const u8 *)(n == 3 ? r[11] : r[4] - 1);
        c = spaces();
        r[4] = (u32)pc + 1;
        r[3] = name_char(pc[1]) ? pc[1] : 0;
        n = lvalue(&l, n == 4);
        r[10] = (u32)c;
        r[11] = (u32)pc;
        if (!n) return 1u << 30 | (name_char(c) && !(c >= '0' && c <= '9') ? 0 : CARRY);
        r[0] = (u32)l.a;
        r[9] = type_of[l.k];
        return 0;
    case 5:                                     /* EXPR */
        pc = (const u8 *)r[11];
        expr(&v);
        c = spaces();
        r[10] = (u32)c;
        r[11] = (u32)pc + 1;
        return give(r, &v);
    case 6: {                                   /* MATCH */
        const char *s = (const char *)r[1];
        u8 *to = (u8 *)r[2];
        n = (r[3] ? tokenise_expression : tokenise)(s, to);
        to[n - 1] = 13;
        while (*s != 13) s++;
        r[1] = (u32)s + 1;
        r[2] += (u32)n;
        r[5] = 0;
        return 0;
    }
    case 7: {                                   /* TOKENADDR */
        static char word[12];
        c = (int)r[0];
        if (c >= T_ESCFN && c <= T_ESCST) c = c << 8 | *(const u8 *)r[12]++;
        n = token_text(c, word);
        word[n] = 0x7F;
        r[0] = r[1] = (u32)word;
        return 0;
    }
    }
    {                                           /* FSTA to FSQRT */
        fp a = get_fp(r), b;
        if (n == 9) { fp_put((void *)r[9], a); return 0; }
        if (n == 15) { put_fp(r, fp_int((int)r[0])); r[9] = REAL; return 0; }
        if (n == 16) { r[0] = (u32)fp_fix(a, 0); r[9] = INTEGER; return 0; }
        if (n == 17) { put_fp(r, fp_sqr(a)); return 0; }
        b = fp_get((void *)r[9]);
        put_fp(r, n == 10 ? b : n == 11 ? fp_add(a, b) : n == 12 ? fp_sub(b, a) : n == 13 ? fp_mul(a, b)
                                                                                          : fp_div(b, a));
    }
    return 0;
}
