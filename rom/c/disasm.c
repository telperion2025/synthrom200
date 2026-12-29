/* SPDX-License-Identifier: Apache-2.0
 * disasm.c - what an instruction of the ARM 2 and 3 says, and of the floating
 * point unit, whose number is 1: SWI Debugger_Disassemble.
 *
 * Written from the public descriptions of the instructions only.
 */
#include "kernel.h"

char disasm_text[80] __attribute__((section(".kernel_bss")));
static char *to __attribute__((section(".kernel_bss")));
#define FIELD(n) (w >> (n) & 15)
#define BIT(n) (w >> (n) & 1)

static void put(const char *s) { while (*s && to < disasm_text + 78) *to++ = *s++; }
static void letter(u32 c) { if (to < disasm_text + 78) *to++ = c; }
static void part(const char *s, u32 n, u32 each)
{
    for (s += n * each, n = 0; n < each && s[n] > ' '; n++) letter(s[n]);
}
static void number(u32 v, u32 hex)
{
    if (v >= (hex ? 16 : 10)) number(hex ? v >> 4 : v / 10, hex);
    letter("0123456789ABCDEF"[hex ? v & 15 : v % 10]);
}
static void constant(u32 v)
{
    if (v > 9) letter('&');
    number(v, v > 9);
}
static void reg(u32 n) { if (n == 15) put("PC"); else { letter('R'); number(n, 0); } }
static void address(u32 a)
{
    u32 i;
    letter('&');
    for (i = 8; i--; ) letter("0123456789ABCDEF"[a >> 4 * i & 15]);
}
static void coprocessor(u32 n, u32 v) { letter(n); number(v, 0); }
static void condition(u32 w)
{
    if (w >> 28 != 14) part("EQNECSCCMIPLVSVCHILSGELTGTLE  NV", w >> 28, 2);
}
static void operands(void)                      /* in column 8 */
{
    do letter(' '); while (to < disasm_text + 8);
}
static void shifted(u32 w)
{
    u32 kind = w >> 5 & 3, n = w >> 7 & 31;
    reg(w & 15);
    if (!(w & 0xFF0)) return;
    letter(',');
    if (!BIT(4) && kind == 3 && !n) { put("RRX"); return; }
    part("LSLLSRASRROR", kind, 3);
    letter(' ');
    if (BIT(4)) reg(FIELD(8));
    else { letter('#'); number(n ? n : 32, 0); }
}
/* [Rn, offset] of LDR, LDC and LDF; the offset has shift more bits below it */
static void indexed(u32 w, u32 at, u32 offset, int by_reg, u32 pre, u32 back)
{
    if (FIELD(16) == 15 && pre && !back && !by_reg) {
        address((at + 8 + (BIT(23) ? offset : -offset)) & 0x03FFFFFF);
        return;
    }
    letter('[');
    reg(FIELD(16));
    if (!pre) letter(']');
    if (by_reg || offset) {
        letter(',');
        if (!by_reg) letter('#');
        if (!BIT(23)) letter('-');
        if (by_reg) shifted(w); else constant(offset);
    }
    if (pre) letter(']');
    if (pre && back) letter('!');
}
static void registers_in(u32 w)
{
    u32 i, last, some = 0;
    letter('{');
    for (i = 0; i < 16; i = last + 1) {
        last = i;
        if (!BIT(i)) continue;
        while (last < 14 && w >> (last + 1) & 1) last++;
        if (some++) letter(',');
        reg(i);
        if (last > i) { letter(last > i + 1 ? '-' : ','); reg(last); }
    }
    letter('}');
}

static int processing(u32 w)
{
    u32 op = FIELD(21), test = op >> 2 == 2, v, n;
    if (!BIT(25) && (w & 0x90) == 0x90) {
        if ((w & 0x0FC000F0) == 0x90) {
            put(BIT(21) ? "MLA" : "MUL");
            condition(w);
            if (BIT(20)) letter('S');
            operands();
            reg(FIELD(16)); letter(','); reg(w & 15); letter(','); reg(FIELD(8));
            if (BIT(21)) { letter(','); reg(FIELD(12)); }
            return 1;
        }
        if ((w & 0x0FB00FF0) != 0x01000090) return 0;
        put("SWP");
        condition(w);
        if (BIT(22)) letter('B');
        operands();
        reg(FIELD(12)); letter(','); reg(w & 15); put(",["); reg(FIELD(16)); letter(']');
        return 1;
    }
    if (test && !BIT(20)) return 0;
    part("ANDEORSUBRSBADDADCSBCRSCTSTTEQCMPCMNORRMOVBICMVN", op, 3);
    condition(w);
    if (test) { if (FIELD(12) == 15) letter('P'); }
    else if (BIT(20)) letter('S');
    operands();
    if (!test) { reg(FIELD(12)); letter(','); }
    if (op != 13 && op != 15) { reg(FIELD(16)); letter(','); }
    if (BIT(25)) {
        v = w & 0xFF;
        n = FIELD(8) * 2;
        letter('#');
        constant(n ? v >> n | v << (32 - n) : v);
    } else shifted(w);
    return 1;
}
static void fp_reg(u32 n) { letter('F'); number(n & 7, 0); }
static void fp_last(u32 w)                      /* a register or a constant */
{
    if (!BIT(3)) { fp_reg(w); return; }
    letter('#');
    if ((w & 7) == 6) put("0.5"); else number((w & 7) == 7 ? 10 : w & 7, 0);
}
static void precision(u32 w)
{
    letter(BIT(19) ? 'E' : BIT(7) ? 'D' : 'S');
    part("  P M Z ", w >> 5 & 3, 2);
}
static int floating(u32 w)
{
    u32 op = FIELD(20);
    if (!BIT(4)) {
        if (!BIT(15) && op > 12) return 0;
        if (BIT(15)) part("MVFMNFABSRNDSQTLOGLGNEXPSINCOSTANASNACSATNURDNRM", op, 3);
        else part("ADFMUFSUFRSFDVFRDFPOWRPWRMFFMLFDVFRDPOL", op, 3);
        condition(w);
        precision(w);
        operands();
        fp_reg(FIELD(12)); letter(',');
        if (!BIT(15)) { fp_reg(FIELD(16)); letter(','); }
        fp_last(w);
        return 1;
    }
    if (FIELD(12) == 15 && (op & 9) == 9) {
        put(BIT(21) ? "CNF" : "CMF");
        condition(w);
        if (BIT(22)) letter('E');
        operands();
        fp_reg(FIELD(16)); letter(','); fp_last(w);
        return 1;
    }
    if (op > 5) return 0;
    part("FLTFIXWFSRFSWFCRFC", op, 3);
    condition(w);
    if (!op) precision(w);
    else if (op == 1) part("  P M Z ", w >> 5 & 3, 2);
    operands();
    if (!op) { fp_reg(FIELD(16)); letter(','); }
    reg(FIELD(12));
    if (op == 1) { letter(','); fp_last(w); }
    return 1;
}
static int known(u32 w, u32 at)
{
    u32 one = FIELD(8) == 1;
    switch (w >> 25 & 7) {
    case 0: case 1: return processing(w);
    case 2: case 3:
        if (BIT(25) && BIT(4)) return 0;
        put(BIT(20) ? "LDR" : "STR");
        condition(w);
        if (BIT(22)) letter('B');
        if (!BIT(24) && BIT(21)) letter('T');
        operands();
        reg(FIELD(12)); letter(',');
        indexed(w, at, w & 0xFFF, BIT(25), BIT(24), BIT(21));
        return 1;
    case 4:
        put(BIT(20) ? "LDM" : "STM");
        condition(w);
        part("DAIADBIB", w >> 23 & 3, 2);
        operands();
        reg(FIELD(16));
        if (BIT(21)) letter('!');
        letter(',');
        registers_in(w);
        if (BIT(22)) letter('^');
        return 1;
    case 5:
        put(BIT(24) ? "BL" : "B");
        condition(w);
        operands();
        address((at + 8 + ((w & 0xFFFFFF) << 2)) & 0x03FFFFFF);
        return 1;
    case 6:
        put(BIT(20) ? "LD" : "ST");
        letter(one ? 'F' : 'C');
        condition(w);
        if (one) letter("SDEP"[BIT(22) * 2 + BIT(15)]);
        else if (BIT(22)) letter('L');
        operands();
        if (one) fp_reg(FIELD(12));
        else { coprocessor('P', FIELD(8)); letter(','); coprocessor('C', FIELD(12)); }
        letter(',');
        indexed(w, at, (w & 0xFF) << 2, 0, BIT(24), BIT(21));
        return 1;
    }
    if (BIT(24)) {
        u32 r[11] = { w & 0xFFFFFF };
        put("SWI");
        condition(w);
        operands();
        r[1] = (u32)to;
        r[2] = 48;
        if (swi(0x38, r)) { address(r[0]); return 1; }
        while (*to) to++;
        return 1;
    }
    if (one) return floating(w);
    put(!BIT(4) ? "CDP" : BIT(20) ? "MRC" : "MCR");
    condition(w);
    operands();
    coprocessor('P', FIELD(8)); letter(',');
    number(BIT(4) ? w >> 21 & 7 : FIELD(20), 0); letter(',');
    if (BIT(4)) reg(FIELD(12)); else coprocessor('C', FIELD(12));
    letter(','); coprocessor('C', FIELD(16));
    letter(','); coprocessor('C', w & 15);
    letter(','); number(w >> 5 & 7, 0);
    return 1;
}
/* -> the length of disasm_text, with the 0 at its end */
u32 disassemble(u32 w, u32 at)
{
    to = disasm_text;
    if (!known(w, at)) { to = disasm_text; put("Undefined instruction"); }
    *to++ = 0;
    return to - disasm_text;
}
