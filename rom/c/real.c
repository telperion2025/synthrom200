/* SPDX-License-Identifier: Apache-2.0
 * real.c - arithmetic as in IEEE 754: see xfp.h.
 */
#include "xfp.h"
#include "sys.h"

#define TOP ((u64)1 << 63)

xf r_nan(void) { xf r; r.m = TOP | TOP >> 1; r.e = R_INF; r.s = 0; return r; }
xf r_inf(int s) { xf r; r.m = TOP; r.e = R_INF; r.s = s; return r; }
int r_is_nan(xf a) { return a.e == R_INF && a.m != TOP; }
int r_is_inf(xf a) { return a.e == R_INF && a.m == TOP; }
static xf zero(int s) { xf r; r.m = 0; r.e = 0; r.s = s; return r; }

/* ---- in memory ---- */

static xf get(u64 m, int e, int s, int max, int bias)   /* m: below the point, at the top */
{
    xf r;
    if (e == max) {
        r.m = TOP | m >> 1; r.e = R_INF; r.s = s;
        return r;
    }
    if (e == 0) {
        r = xnorm(m, 2 - bias - 1, s);
        r.s = s;
        return r;
    }
    r.m = TOP | m >> 1; r.e = e - bias + 1; r.s = s;
    return r;
}
xf r_get(u32 hi, u32 lo)
{
    return get((u64)hi << 44 | (u64)lo << 12, hi >> 20 & 0x7FF, hi >> 31, 0x7FF, 1023);
}
xf r_get_single(u32 w)
{
    return get((u64)w << 41, w >> 23 & 0xFF, w >> 31, 0xFF, 127);
}
COLD xf r_get_extended(const u32 *w)
{
    int e = w[0] & 0x7FFF, s = w[0] >> 31;
    u64 m = (u64)w[1] << 32 | w[2];
    xf r;
    if (e == 0x7FFF) {
        r.m = TOP | m; r.e = R_INF; r.s = s;
        return r;
    }
    r = xnorm(m, e - 16382, s);
    r.s = s;
    return r;
}

/* m to its first bits bits.  -> what was lost: 0 or 1; *up = a carry */
static u64 cut(u64 m, int bits, int s, int mode, int *up, int *lost)
{
    u64 unit, rest;
    int add;
    *up = *lost = 0;
    if (bits >= 64) return m;
    if (bits < 0) {                     /* only: is it more than nothing */
        rest = 1; unit = 0;
        *lost = m != 0;
        if (*lost && ((mode == TO_UP && !s) || (mode == TO_DOWN && s))) *up = 1;
        return 0;
    }
    unit = bits ? (u64)1 << (64 - bits) : 0;
    rest = bits ? m & (unit - 1) : m;
    m -= rest;
    if (!rest) return m;
    *lost = 1;
    if (mode == TO_NEAREST) {
        u64 half = bits ? unit >> 1 : TOP;
        add = rest > half || (rest == half && m & unit);
    } else
        add = mode == TO_ZERO ? 0 : (mode == TO_UP) == !s;
    if (add) {
        if (!bits) *up = 1;
        else {
            m += unit;
            if (m < unit) *up = 1;
        }
    }
    return m;
}

/* to a format with bits bits of mantissa and exponents of min to max */
static int put(xf a, int mode, int bits, int min, int max, u64 *m, int *e)
{
    int up, lost, what = 0, n = bits, small = 0;
    if (a.e == R_INF) { *m = a.m; *e = max + 1; return 0; }
    if (a.m == 0) { *m = 0; *e = min - 1; return 0; }
    if (a.e < min) {
        small = 1;
        n = bits - (min - a.e);
        if (n < -1) n = -1;
    }
    *m = cut(a.m, n, a.s, mode, &up, &lost);
    *e = a.e;
    if (lost) what |= R_INEXACT;
    if (small) {
        if (lost) what |= R_UNDER;
        if (n <= 0) {
            *m = up ? (u64)1 << (64 - bits) : 0;
        } else {
            *m >>= min - a.e;
            if (up) *m |= (u64)1 << (63 - (min - a.e) + 1);
        }
        *e = *m & TOP ? min : min - 1;
        return what;
    }
    if (up) { *m = TOP; ++*e; }
    if (*e > max) {
        what |= R_OVER | R_INEXACT;
        if (mode == TO_ZERO || (mode == TO_UP && a.s) || (mode == TO_DOWN && !a.s)) {
            *m = ~(((u64)1 << (64 - bits)) - 1);
            *e = max;
        } else {
            *m = TOP;
            *e = max + 1;
        }
    }
    return what;
}
int r_put(xf a, int mode, u32 *w)
{
    u64 m;
    int e, what = put(a, mode, 53, -1021, 1024, &m, &e);
    m <<= 1;
    w[0] = (u32)a.s << 31 | (u32)(e + 1022) << 20 | (u32)(m >> 44);
    w[1] = (u32)(m >> 12);
    if (r_is_nan(a)) w[0] |= 0x80000;
    return what;
}
int r_put_single(xf a, int mode, u32 *w)
{
    u64 m;
    int e, what = put(a, mode, 24, -125, 128, &m, &e);
    m <<= 1;
    w[0] = (u32)a.s << 31 | (u32)(e + 126) << 23 | (u32)(m >> 41);
    if (r_is_nan(a)) w[0] |= 0x400000;
    return what;
}
COLD void r_put_extended(xf a, u32 *w)
{
    w[0] = (u32)a.s << 31 | (a.e == R_INF ? 0x7FFF : a.m ? a.e + 16382 : 0);
    w[1] = (u32)(a.m >> 32);
    w[2] = (u32)a.m;
}

/* ---- rounding ---- */

xf r_round(xf a, int bits, int mode)
{
    int up, lost;
    if (a.e == R_INF || a.m == 0) return a;
    a.m = cut(a.m, bits, a.s, mode, &up, &lost);
    if (up) { a.m = TOP; a.e++; }
    return a;
}
xf r_whole(xf a, int mode)
{
    int up, lost;
    if (a.e == R_INF || a.m == 0 || a.e >= 64) return a;
    a.m = cut(a.m, a.e < 0 ? -1 : a.e, a.s, mode, &up, &lost);
    if (up) {
        a.m = TOP;
        a.e = a.e <= 0 ? 1 : a.e + 1;
    } else if (a.m == 0)
        a.e = 0;
    return a;
}
int r_int(xf a, int *lost)
{
    u32 u;
    *lost = 0;
    if (a.m == 0 || a.e <= 0) return 0;
    if (a.e > 32 || (a.e == 32 && !(a.s && a.m == TOP))) {
        *lost = 1;
        return a.s ? (int)0x80000000 : 0x7FFFFFFF;
    }
    u = (u32)(a.m >> (64 - a.e));
    return a.s ? (int)-u : (int)u;
}

/* ---- arithmetic ---- */

static int odd_one(xf a, xf b, xf *r)   /* a NaN: the result is that one */
{
    if (r_is_nan(a)) *r = a;
    else if (r_is_nan(b)) *r = b;
    else return 0;
    return 1;
}
xf r_add(xf a, xf b, int *what)
{
    xf r;
    int d;
    u64 y, lost;
    if (a.e == R_INF || b.e == R_INF) {
        if (odd_one(a, b, &r)) return r;
        if (a.e == R_INF && b.e == R_INF && a.s != b.s) { *what |= R_INVALID; return r_nan(); }
        return a.e == R_INF ? a : b;
    }
    if (a.m == 0 && b.m == 0) return a.s == b.s ? a : zero(0);
    if (a.m == 0) return b;
    if (b.m == 0) return a;
    if (a.e < b.e || (a.e == b.e && a.m < b.m)) { r = a; a = b; b = r; }
    d = a.e - b.e;
    if (d > 63) { y = 0; lost = 1; }
    else {
        y = b.m >> d;
        lost = d && (b.m << (64 - d)) != 0;
    }
    if (a.s == b.s) {
        u64 sum = a.m + y;
        if (sum < y || sum < a.m) {
            lost |= sum & 1;
            sum = sum >> 1 | TOP;
            a.e++;
        }
        a.m = sum | lost;
        return a;
    }
    if (d == 1 && !((a.m - y - lost) & TOP)) {  /* nothing is lost */
        a.m = (a.m << 1) - b.m;
        a.e--;
    } else
        a.m = (a.m - y - lost) | lost;
    if (a.m == 0) return zero(0);
    return xnorm(a.m, a.e, a.s);
}
xf r_mul(xf a, xf b, int *what)
{
    u32 ah, al, bh, bl;
    u64 hl, lh, ll, mid, top;
    xf r;
    int s = a.s ^ b.s;
    if (a.e == R_INF || b.e == R_INF) {
        if (odd_one(a, b, &r)) return r;
        if (a.m == 0 || b.m == 0) { *what |= R_INVALID; return r_nan(); }
        return r_inf(s);
    }
    if (a.m == 0 || b.m == 0) return zero(s);
    ah = (u32)(a.m >> 32); al = (u32)a.m; bh = (u32)(b.m >> 32); bl = (u32)b.m;
    hl = al ? (u64)bh * al : 0;
    lh = bl ? (u64)ah * bl : 0;
    ll = al && bl ? (u64)al * bl : 0;
    mid = (ll >> 32) + (u32)hl + (u32)lh;
    top = (u64)ah * bh + (hl >> 32) + (lh >> 32) + (mid >> 32);
    r.e = a.e + b.e;
    r.s = s;
    if (!(top & TOP)) {
        top = top << 1 | (mid >> 31 & 1);
        mid = (u64)(u32)mid << 1 & 0xFFFFFFFFu;
        r.e--;
    }
    r.m = top | ((u32)mid || (u32)ll);
    return r;
}
xf r_div(xf a, xf b, int *what)
{
    u64 q = 0, rem;
    int i, big = 0, s = a.s ^ b.s;
    xf r;
    if (a.e == R_INF || b.e == R_INF) {
        if (odd_one(a, b, &r)) return r;
        if (a.e == b.e) { *what |= R_INVALID; return r_nan(); }
        return a.e == R_INF ? r_inf(s) : zero(s);
    }
    if (b.m == 0) {
        if (a.m == 0) { *what |= R_INVALID; return r_nan(); }
        *what |= R_DIV0;
        return r_inf(s);
    }
    if (a.m == 0) return zero(s);
    r.e = a.e - b.e;
    r.s = s;
    rem = a.m;
    if (rem >= b.m) r.e++;
    else { big = 1; rem <<= 1; }
    {
        u32 rh = (u32)(rem >> 32), rl = (u32)rem, bh = (u32)(b.m >> 32), bl = (u32)b.m;
        u32 word = 0, first = 0;
        for (i = 0; i < 64; i++) {
            word <<= 1;
            if (big || rh > bh || (rh == bh && rl >= bl)) {
                rh = rh - bh - (rl < bl);
                rl -= bl;
                word |= 1;
            }
            if (i == 31) { first = word; word = 0; }
            big = rh >> 31;
            rh = rh << 1 | rl >> 31;
            rl <<= 1;
            if (!(rh | rl | big)) {     /* the rest is 0 */
                if (i < 31) { first = word << (31 - i); word = 0; }
                else if (i > 31) word <<= 63 - i;
                break;
            }
        }
        q = (u64)first << 32 | word;
        r.m = q | (rh || rl || big);
    }
    return r;
}
/* a - b * n, with n = a / b to 0 or to the nearest */
COLD xf r_rem(xf a, xf b, int nearest, int *what)
{
    xf r;
    u64 m;
    int e, big = 0, odd = 0;
    if (odd_one(a, b, &r)) return r;
    if (a.e == R_INF || b.m == 0) { *what |= R_INVALID; return r_nan(); }
    if (b.e == R_INF || a.m == 0) return a;
    if (a.e < b.e - 1) return a;
    m = a.m;
    e = a.e;
    if (e >= b.e) {
        for (;;) {
            odd = 0;
            if (big || m >= b.m) { m -= b.m; odd = 1; }
            if (e == b.e) break;
            big = (int)(m >> 63);
            m <<= 1;
            e--;
        }
        r = xnorm(m, e, a.s);
    } else r = a;
    if (nearest && r.m) {
        xf t = r, h = b;
        int c;
        t.s = 0; h.s = 0; h.e--;
        c = r_cmp(t, h);
        if (c > 0 || (c == 0 && odd)) {
            h.e++;
            h.s = !a.s;
            r = r_add(r, h, what);
        }
    }
    if (!r.m) r.s = a.s;
    return r;
}
COLD xf r_sqrt(xf a, int *what)
{
    u64 rem = 0, root = 0, m = a.m;
    int i;
    if (a.m == 0 || r_is_nan(a)) return a;
    if (a.s) { *what |= R_INVALID; return r_nan(); }
    if (a.e == R_INF) return a;
    if (a.e & 1) {                      /* m / 2: its first digit is 01 */
        rem = 0;
        rem = m >> 63;
        m <<= 1;
        a.e++;
    } else {
        rem = m >> 62;
        m <<= 2;
    }
    for (i = 0; i < 61; i++) {
        u64 bit = root << 2 | 1;
        root <<= 1;
        if (rem >= bit) { rem -= bit; root |= 1; }
        rem = rem << 2 | m >> 62;
        m <<= 2;
    }
    a.e /= 2;
    return xnorm(root << 3 | (rem || m), a.e, 0);
}
int r_cmp(xf a, xf b)
{
    int r;
    if (r_is_nan(a) || r_is_nan(b)) return 2;
    if (a.m == 0 && b.m == 0) return 0;
    if (a.m == 0) return b.s ? 1 : -1;
    if (b.m == 0 || a.s != b.s) return a.s ? -1 : 1;
    if (a.e != b.e) r = a.e > b.e ? 1 : -1;
    else if (a.m != b.m) r = a.m > b.m ? 1 : -1;
    else return 0;
    return a.s ? -r : r;
}

/* ---- decimal ---- */

/* 10^(27 n) is made from this, exact, so few steps are needed. */
static xf power(xf a, int n)
{
    int none = 0, neg = n < 0;
    xf p;
    if (neg) n = -n;
    while (n >= 27) {
        p = xten(27);
        a = neg ? r_div(a, p, &none) : r_mul(a, p, &none);
        n -= 27;
    }
    if (n) {
        p = xten(n);
        a = neg ? r_div(a, p, &none) : r_mul(a, p, &none);
    }
    return a;
}
COLD xf r_scale10(u64 m, int more, int exp10)        /* more: m is a little more */
{
    xf r = xnorm(m, 64, 0);
    if (!m) return r;
    if (more) r.m |= 1;
    if (exp10 > 400) return r_inf(0);
    if (exp10 < -400) return zero(0);
    return power(r, exp10);
}
/* n digits, or with fixed, those down to n after the point: at most 18.
 * -> how many; exp10 = the power of ten of the first.  0: rounds to 0 */
COLD int r_digits(xf a, int n, int fixed, char *out, int *exp10)
{
    u64 v, limit = 1;
    int e, i, k, want, up, lost;
    a.s = 0;
    if (a.m == 0) {
        *exp10 = 0;
        out[0] = '0';
        return 1;
    }
    e = (a.e - 1) * 30103;              /* maybe one too small */
    e = e >= 0 ? e / 100000 : -((-e + 99999) / 100000);
    for (;;) {
        xf x;
        want = fixed ? e + 1 + n : n;
        if (want > 18) want = 18;
        if (want < 0) return 0;
        for (limit = 1, i = 0; i < want; i++) limit *= 10;
        k = want - 1 - e;
        x = power(a, k);
        v = x.e < -1 ? 0 : x.e > 64 ? ~(u64)0 : cut(x.m, x.e, 0, TO_NEAREST, &up, &lost);
        if (x.e <= 0) v = x.e < 0 ? 0 : (u64)up;
        else if (x.e < 64) {
            v >>= 64 - x.e;
            if (up) v = (u64)1 << x.e;
        }
        if (v < limit) break;
        if (want == 0) {                /* rounds to one digit: a 1 */
            out[0] = '1';
            *exp10 = e + 1;
            return 1;
        }
        e++;
    }
    if (want == 0) return 0;
    if (v < limit / 10) return 0;
    for (i = want - 1; i >= 0; i--) {
        u32 r = 0, w;
        u64 q = 0;
        for (k = 3; k >= 0; k--) {      /* v / 10, 16 bits at a time */
            w = r << 16 | ((u32)(v >> (16 * k)) & 0xFFFF);
            r = w % 10;
            q = q << 16 | w / 10;
        }
        out[i] = (char)('0' + r);
        v = q;
    }
    *exp10 = e;
    return want;
}
