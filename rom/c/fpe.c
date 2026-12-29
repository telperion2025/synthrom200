/* SPDX-License-Identifier: Apache-2.0
 * fpe.c - emulates the floating point coprocessor FPA10 and the status
 * register of its predecessors, for programs with its instructions.
 *
 * Written from the description of its instructions in ARM's data sheets.
 * Results in extended precision may differ in the last bit of 64.
 */
#include "xfp.h"
#include "sys.h"

#define ENABLED(status) ((status) >> 16 & 31)
static struct {
    xf f[8];
    u32 status, control;
} fpa __attribute__((section(".kernel_bss"), aligned(8)));

#define F(n) fpa.f[(n) & 7]
#define NOT_OURS ((const oserror *)1)

static const struct { u32 number; char text[44]; } errors[] = {
    { 0x80000200, "Floating point exception: invalid operation" },
    { 0x80000202, "Floating point exception: divide by zero" },
    { 0x80000201, "Floating point exception: overflow" },
    { 0x80000203, "Floating point exception: underflow" },
    { 0x80000204, "Floating point exception: inexact result" } };

static const oserror *happened(int what)
{
    int i, now = what & ENABLED(fpa.status);
    fpa.status |= what & ~now;
    for (i = 0; now; i++, now >>= 1) if (now & 1) return (const oserror *)&errors[i];
    return 0;
}

/* ---- packed decimal: sign, 4 digits of exponent, and 19 ---- */

static void put_packed(xf x, u32 *to)
{
    char d[20];
    int e = 0, n, i, minus = 0;
    u32 w;
    if (x.e == R_INF) {
        to[0] = (u32)x.s << 31 | 0x7FFFF000;
        to[1] = r_is_nan(x) ? 0x80000000 : 0;
        to[2] = 0;
        return;
    }
    n = r_digits(x, 18, 0, d, &e);
    if (e < 0) { minus = 1; e = -e; }
    w = (u32)x.s << 31 | (u32)minus << 30 | (u32)(e / 1000) << 24 | (u32)(e / 100 % 10) << 20
        | (u32)(e / 10 % 10) << 16 | (u32)(e % 10) << 12;
    for (i = 0; i < 19; i++) {
        u32 c = i < n ? (u32)(d[i] - '0') : 0;
        if (i < 3) w |= c << (8 - 4 * i);
        else {
            if ((i - 3) % 8 == 0) { *to++ = w; w = 0; }
            w = w << 4 | c;
        }
    }
    *to = w;
}
static xf get_packed(const u32 *p)
{
    u64 m = 0;
    int i, e = 0;
    xf x;
    if ((p[0] & 0x7FFFF000) == 0x7FFFF000) {
        x = p[1] | p[2] ? r_nan() : r_inf(0);
        x.s = (int)(p[0] >> 31);
        return x;
    }
    for (i = 24; i >= 12; i -= 4) e = e * 10 + (p[0] >> i & 15);
    if (p[0] >> 30 & 1) e = -e;
    for (i = 0; i < 19; i++) {
        u32 at = i < 3 ? p[0] >> (8 - 4 * i) : p[1 + (i - 3) / 8] >> (28 - 4 * ((i - 3) % 8));
        m = (m << 3) + (m << 1) + (at & 15);
    }
    x = r_scale10(m, 0, e - 18);
    x.s = (int)(p[0] >> 31);
    return x;
}

/* ---- loading and storing ---- */

static const oserror *transfer(u32 i, u32 *r)
{
    static const u8 words[] = { 1, 2, 3, 3 };
    int n = i >> 16 & 15, fd = i >> 12 & 7, load = i >> 20 & 1, what = 0, k;
    u32 kind = (i >> 21 & 2) | (i >> 15 & 1), offset = (i & 255) << 2, base, *p;
    base = n == 15 ? (r[15] & 0x03FFFFFC) + 4 : r[n];
    p = (u32 *)((i >> 24 & 1 ? i >> 23 & 1 ? base + offset : base - offset : base) & ~3u);
    if ((i >> 8 & 15) == 2) {           /* LFM, SFM: 1 to 4 registers */
        for (k = kind ? (int)kind : 4; k; k--, fd++, p += 3) {
            if (load) F(fd) = r_get_extended(p);
            else r_put_extended(F(fd), p);
        }
    } else if (load) {
        xf x;
        switch (kind) {
        case 0: x = r_get_single(p[0]); break;
        case 1: x = r_get(p[0], p[1]); break;
        case 2: x = r_get_extended(p); break;
        default: x = get_packed(p);
        }
        F(fd) = x;
    } else {
        u32 w[3];
        switch (kind) {
        case 0: what = r_put_single(F(fd), TO_NEAREST, w); break;
        case 1: what = r_put(F(fd), TO_NEAREST, w); break;
        case 2: r_put_extended(F(fd), w); break;
        default: put_packed(F(fd), w);
        }
        for (k = 0; k < words[kind]; k++) p[k] = w[k];
    }
    if (n != 15 && (i >> 21 & 1 || !(i >> 24 & 1))) r[n] = i >> 23 & 1 ? base + offset : base - offset;
    return what ? happened(what) : 0;
}

/* ---- arithmetic ---- */

static xf operand(u32 i)
{
    if (i & 8) {
        static const u8 value[] = { 0, 1, 2, 3, 4, 5, 1, 10 };
        xf x = xint(value[i & 7]);
        if ((i & 7) == 6) x.e--;        /* 0.5 */
        return x;
    }
    return F(i);
}
/* to the precision of the instruction */
static xf rounded(xf x, u32 i, int *what)
{
    int precision = (i >> 18 & 2) | (i >> 7 & 1), mode = i >> 5 & 3;
    u32 w[2];
    if (x.e == R_INF) return x;
    if (precision == 0) {
        *what |= r_put_single(x, mode, w);
        return r_get_single(w[0]);
    }
    if (precision == 1) {
        if (!(x.m & 0x7FF) && x.e > -1000 && x.e < 1000) return x;      /* it fits */
        *what |= r_put(x, mode, w);
        return r_get(w[0], w[1]);
    }
    if (x.e > 16384) { *what |= R_OVER; return r_inf(x.s); }
    if (x.e < -16381 && x.m) { *what |= R_UNDER; x.m = 0; x.e = 0; }
    return x;
}
static const oserror *operate(u32 i)
{
    xf a = F(i >> 16), b = operand(i), x;
    int what = 0, op = (int)(i >> 20 & 15), up;
    if (!(i >> 15 & 1)) switch (op) {
        case 0: x = r_add(a, b, &what); break;
        case 1: case 9: x = r_mul(a, b, &what); break;
        case 2: b.s ^= 1; x = r_add(a, b, &what); break;
        case 3: a.s ^= 1; x = r_add(b, a, &what); break;
        case 4: case 10: x = r_div(a, b, &what); break;
        case 5: case 11: x = r_div(b, a, &what); break;
        case 6: x = r_pow(a, b, &what); break;
        case 7: x = r_pow(b, a, &what); break;
        case 8: x = r_rem(a, b, 1, &what); break;
        case 12: x = r_atan2(b, a, &what); break;
        default: return NOT_OURS;
    } else switch (op) {
        case 0: x = b; break;
        case 1: x = b; x.s ^= 1; break;
        case 2: x = b; x.s = 0; break;
        case 3: case 14:                /* RND, URD */
            up = b.s;
            x = r_whole(b, (int)(i >> 5 & 3));
            x.s = up;
            break;
        case 4: x = r_sqrt(b, &what); break;
        case 5: x = r_log(b, 1, &what); break;
        case 6: x = r_log(b, 0, &what); break;
        case 7: x = r_exp(b, &what); break;
        case 8: case 9: case 10: x = r_trig(b, op - 8, &what); break;
        case 11: case 12: x = r_arc_sine(b, op - 11, &what); break;
        case 13: x = r_atan(b, &what); break;
        default: x = b;                 /* NRM */
    }
    x = rounded(x, i, &what);
    if (what) {
        const oserror *e = happened(what);
        if (e) return e;
    }
    F(i >> 12) = x;
    return 0;
}

/* ---- to and from the registers of the processor ---- */

static const oserror *move(u32 i, u32 *r)
{
    u32 *rd = &r[i >> 12 & 15];
    int op = (int)(i >> 20 & 15), what = 0;
    if ((i >> 12 & 15) == 15 && op & 1 && op >= 8) {    /* CMF, CNF, CMFE, CNFE */
        xf a = F(i >> 16), b = operand(i);
        int c;
        if (op & 2) b.s ^= 1;
        if (op < 9 || op > 15) return NOT_OURS;
        c = r_cmp(a, b);
        if (c == 2 && op >= 13) what = R_INVALID;
        r[15] = (r[15] & 0x0FFFFFFF)
            | (c < 0 ? 0x80000000 : c == 0 ? 0x60000000 : c == 1 ? 0x20000000 : 0x10000000);
        return what ? happened(what) : 0;
    }
    switch (op) {
    case 0: {                           /* FLT */
        xf x = rounded(xint((int)*rd), i, &what);
        F(i >> 16) = x;
        return what ? happened(what) : 0;
    }
    case 1: {                           /* FIX */
        xf x = operand(i);
        int lost, n;
        if (r_is_nan(x)) { n = 0; lost = 1; }
        else n = r_int(r_whole(x, (int)(i >> 5 & 3)), &lost);
        if (lost) {
            const oserror *e = happened(R_INVALID);
            if (e) return e;
        }
        *rd = (u32)n;
        return 0;
    }
    case 2: fpa.status = (*rd & 0x001F1F1F) | 0x01000000; return 0;     /* WFS */
    case 3: *rd = fpa.status | 0x01000000; return 0;                    /* RFS */
    case 4: fpa.control = *rd; return 0;                                /* WFC */
    case 5: *rd = fpa.control; return 0;                                /* RFC */
    }
    return NOT_OURS;
}

/* The instruction i with the registers r: they change; r[15] is the address
 * after it, with the flags.  -> 0, an error, or 1: it is another one. */
const oserror *fpe_do(u32 i, u32 *r)
{
    if ((i >> 24 & 15) != 14) return transfer(i, r);
    if ((i >> 8 & 15) != 1) return NOT_OURS;
    return i & 16 ? move(i, r) : operate(i);
}
