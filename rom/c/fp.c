/* SPDX-License-Identifier: Apache-2.0
 * fp.c - floating point for BASIC: see fp.h.
 *
 * The functions work with 64 bit mantissas and round once at the end.
 */
#include "xfp.h"

/* ---- helpers ---- */

static int top32(u32 x)                 /* leading zeros, x not 0 */
{
    int n = 0;
    if (!(x >> 16)) { n += 16; x <<= 16; }
    if (!(x >> 24)) { n += 8; x <<= 8; }
    if (!(x >> 28)) { n += 4; x <<= 4; }
    if (!(x >> 30)) { n += 2; x <<= 2; }
    if (!(x >> 31)) n++;
    return n;
}

static fp zero(void)
{
    fp r;
    r.m = 0; r.e = 0; r.s = 0;
    return r;
}

static fp make(u64 m, int e, int s)     /* m / 2^64 * 2^(e - 128) */
{
    fp r;
    u32 hi, lo;
    int n;
    if (m == 0)
        return zero();
    hi = (u32)(m >> 32);
    if (hi == 0) {
        m <<= 32;
        e -= 32;
        hi = (u32)(m >> 32);
    }
    n = top32(hi);
    if (n) {
        m <<= n;
        e -= n;
    }
    hi = (u32)(m >> 32);
    lo = (u32)m;
    if (lo & 0x80000000u && (lo != 0x80000000u || hi & 1))
        if (++hi == 0) {
            hi = 0x80000000u;
            e++;
        }
    if (e > 255)
        fp_error(FP_TOO_BIG);
    if (e < 1)
        return zero();
    r.m = hi; r.e = (short)e; r.s = (short)s;
    return r;
}

fp fp_int(int i)
{
    fp r;
    u32 u = i < 0 ? 0u - (u32)i : (u32)i;
    int n;
    if (i == 0)
        return zero();
    n = top32(u);
    r.m = u << n;
    r.e = (short)(160 - n);
    r.s = i < 0;
    return r;
}

int fp_fits(fp a)
{
    return a.e < 160 || (a.e == 160 && a.s && a.m == 0x80000000u);
}

int fp_fix(fp a, int down)
{
    u32 u, lost;
    if (a.e <= 128)
        return down && a.s && a.m ? -1 : 0;
    if (!fp_fits(a))
        fp_error(FP_TOO_BIG);
    if (a.e == 160)
        return (int)0x80000000u;
    u = a.m >> (160 - a.e);
    lost = a.m << (a.e - 128);
    if (down && a.s && lost)
        u++;
    return a.s ? (int)(0u - u) : (int)u;
}

fp fp_neg(fp a)
{
    if (a.m)
        a.s = !a.s;
    return a;
}

fp fp_add(fp a, fp b)
{
    fp t;
    u64 x, y;
    int d;
    if (a.m == 0) return b;
    if (b.m == 0) return a;
    if (a.e < b.e || (a.e == b.e && a.m < b.m)) { t = a; a = b; b = t; }
    d = a.e - b.e;
    if (d > 40)
        return a;
    x = (u64)a.m << 31;                 /* room for a carry */
    y = (u64)b.m << 31;
    if (d) {
        u64 rest = y & (((u64)1 << d) - 1);
        y >>= d;
        if (rest) y |= 1;
    }
    x = a.s == b.s ? x + y : x - y;
    return make(x, a.e + 1, a.s);
}

fp fp_sub(fp a, fp b)
{
    return fp_add(a, fp_neg(b));
}

fp fp_mul(fp a, fp b)
{
    if (a.m == 0 || b.m == 0)
        return zero();
    return make((u64)a.m * b.m, a.e + b.e - 128, a.s ^ b.s);
}

fp fp_div(fp a, fp b)
{
    u32 r, q = 0;
    int i, e = a.e - b.e + 129, big;
    u64 m;
    if (b.m == 0)
        fp_error(FP_DIV_0);
    if (a.m == 0)
        return zero();
    /* 33 bits of quotient and whether something is left */
    r = a.m;
    big = 0;
    m = 0;
    for (i = 0; i < 34; i++) {
        int bit = 0;
        if (big || r >= b.m) { r -= b.m; bit = 1; }
        m = m << 1 | (u32)bit;
        big = r >> 31;
        r <<= 1;
    }
    (void)q;
    m <<= 30;
    if (r || big)
        m |= 1;
    return make(m, e, a.s ^ b.s);
}

int fp_cmp(fp a, fp b)
{
    int r;
    if (a.m == 0 && b.m == 0) return 0;
    if (a.m == 0) return b.s ? 1 : -1;
    if (b.m == 0) return a.s ? -1 : 1;
    if (a.s != b.s) return a.s ? -1 : 1;
    if (a.e != b.e) r = a.e > b.e ? 1 : -1;
    else if (a.m != b.m) r = a.m > b.m ? 1 : -1;
    else return 0;
    return a.s ? -r : r;
}

fp fp_get(const void *p)
{
    const unsigned char *b = p;
    fp r;
    u32 m = b[0] | (u32)b[1] << 8 | (u32)b[2] << 16 | (u32)b[3] << 24;
    if (b[4] == 0)
        return fp_int((int)m);          /* an integer kept as such */
    r.s = (short)(m >> 31);
    r.m = m | 0x80000000u;
    r.e = b[4];
    return r;
}

void fp_put(void *p, fp a)
{
    unsigned char *b = p;
    u32 m = a.m ? (a.m & 0x7FFFFFFFu) | (u32)a.s << 31 : 0;
    b[0] = (unsigned char)m;
    b[1] = (unsigned char)(m >> 8);
    b[2] = (unsigned char)(m >> 16);
    b[3] = (unsigned char)(m >> 24);
    b[4] = (unsigned char)a.e;
}

fp fp_sqr(fp a)
{
    u64 rem, root, bit;
    int e, i;
    if (a.m == 0)
        return a;
    if (a.s)
        fp_error(FP_NEG_ROOT);
    /* root of m or m / 2, so that the exponent is even */
    e = a.e - 128;
    rem = a.m;
    if (e & 1) { e++; }
    else rem <<= 1;
    /* rem / 2^33, 1/4 <= it < 1: 34 bits of root, two at a time */
    root = 0;
    {
        u64 r = 0;
        for (i = 0; i < 34; i++) {
            r = r << 2 | ((rem >> 31) & 3);
            rem = (rem << 2) & 0x1FFFFFFFFull;
            root <<= 1;
            bit = root << 1 | 1;
            if (r >= bit) { r -= bit; root |= 1; }
        }
        root <<= 30;
        if (r) root |= 1;
    }
    return make(root, e / 2 + 128, 0);
}

/* ---- 64 bit mantissas ---- */

static xf xzero(void) { xf r; r.m = 0; r.e = 0; r.s = 0; return r; }

xf xnorm(u64 m, int e, int s)
{
    xf r;
    int n;
    if (m == 0)
        return xzero();
    if (!(m >> 32)) { m <<= 32; e -= 32; }
    n = top32((u32)(m >> 32));
    r.m = m << n; r.e = e - n; r.s = s;
    return r;
}

static xf xof(fp a)
{
    xf r;
    r.m = (u64)a.m << 32; r.e = a.m ? a.e - 128 : 0; r.s = a.s;
    return r;
}

static fp xround(xf a) { return a.m ? make(a.m, a.e + 128, a.s) : zero(); }

static u64 high(u64 a, u64 b)           /* a * b / 2^64 */
{
    u32 ah = (u32)(a >> 32), al = (u32)a, bh = (u32)(b >> 32), bl = (u32)b;
    u64 hh = (u64)ah * bh, hl = (u64)ah * bl, lh = (u64)al * bh, ll = (u64)al * bl;
    u64 mid = (ll >> 32) + (u32)hl + (u32)lh;
    return hh + (hl >> 32) + (lh >> 32) + (mid >> 32);
}

xf xmul(xf a, xf b)
{
    if (a.m == 0 || b.m == 0)
        return xzero();
    return xnorm(high(a.m, b.m), a.e + b.e, a.s ^ b.s);
}

xf xadd(xf a, xf b)
{
    xf t;
    int d;
    u64 x, y;
    if (a.m == 0) return b;
    if (b.m == 0) return a;
    if (a.e < b.e || (a.e == b.e && a.m < b.m)) { t = a; a = b; b = t; }
    d = a.e - b.e;
    if (d > 63)
        return a;
    x = a.m >> 1;
    y = b.m >> 1 >> d;
    return xnorm(a.s == b.s ? x + y : x - y, a.e + 1, a.s);
}

xf xneg(xf a) { if (a.m) a.s = !a.s; return a; }

xf xdiv(xf a, xf b)
{
    u64 r = a.m, q = 0;
    int i, big = 0;
    if (b.m == 0)
        fp_error(FP_DIV_0);
    if (a.m == 0)
        return a;
    for (i = 0; i < 64; i++) {
        q <<= 1;
        if (big || r >= b.m) { r -= b.m; q |= 1; }
        big = (int)(r >> 63);
        r <<= 1;
    }
    return xnorm(q, a.e - b.e + 1, a.s ^ b.s);
}

xf xint(int i)
{
    return xof(fp_int(i));
}

xf xconst(u32 hi, u32 lo, int e)
{
    xf r;
    r.m = (u64)hi << 32 | lo; r.e = e; r.s = 0;
    return r;
}

/* x * (1 + x2 / (a1) + x2^2 / (a1 a2) ...): sums while the terms matter.
 * kind 0: sin, 1: exp, 2: atan, 3: atanh */
static xf series(xf x, int kind)
{
    xf x2 = xmul(x, x), term = x, sum = x;
    int n = 1;
    if (x.m == 0)
        return kind == 1 ? xint(1) : x;
    if (kind == 1)
        sum = xadd(xint(1), x);
    for (;;) {
        xf add;
        switch (kind) {
        case 0:
            term = xneg(xdiv(xmul(term, x2), xint((n + 1) * (n + 2))));
            n += 2;
            add = term;
            break;
        case 1:
            n++;
            term = xdiv(xmul(term, x), xint(n));
            add = term;
            break;
        default:
            term = xmul(term, x2);
            if (kind == 2)
                term = xneg(term);
            n += 2;
            add = xdiv(term, xint(n));
        }
        if (add.m == 0 || add.e < sum.e - 64)
            break;
        sum = xadd(sum, add);
    }
    return sum;
}

/* a = n * unit + rest, rest between -unit / 2 and unit / 2;
 * unit = first + rest */
static xf reduce(xf a, xf unit, xf first, xf rest, int *n)
{
    xf q = xdiv(a, unit);
    int i;
    q.s = 0;
    q = xadd(q, xconst(0x80000000u, 0, 0));
    if (q.e > 30)
        fp_error(FP_LOST);
    i = q.e <= 0 ? 0 : (int)(q.m >> (64 - q.e));
    if (a.s)
        i = -i;
    *n = i;
    /* first has 32 bits, so that this is exact */
    a = xadd(a, xneg(xmul(xint(i), first)));
    return xadd(a, xneg(xmul(xint(i), rest)));
}

/* Functions that need not be fast, as those they call take the time */
#define SMALL __attribute__((optimize("Os")))

xf xexp(xf a)
{
    int n;
    xf r = reduce(a, X_LN2, xconst(0xB17217F7u, 0, 0),
                  xconst(0xD1CF79ABu, 0xC9E3B398u, -32), &n);
    if (n > 1 << 24) fp_error(FP_TOO_BIG);
    if (n < -(1 << 24)) return xzero();
    r = series(r, 1);
    r.e += n;
    return r;
}

SMALL xf xln(xf a)
{
    int e = a.e;
    xf r;
    if (a.m == 0 || a.s)
        fp_error(FP_LOG);
    a.e = 0;                            /* 0.5 to 1 */
    if (a.m < 0xB504F333F9DE6484ull) { a.e = 1; e--; }
    /* ln x = 2 atanh((x - 1) / (x + 1)) */
    r = xdiv(xadd(a, xneg(xint(1))), xadd(a, xint(1)));
    r = series(r, 3);
    if (r.m) r.e++;
    return xadd(r, xmul(xint(e), X_LN2));
}

SMALL xf xsin(xf a, int quarter)       /* sin(a + quarter * pi / 2) */
{
    int n;
    xf r = reduce(a, X_PI2, xconst(0xC90FDAA2u, 0, 1),
                  xconst(0x85A308D3u, 0x13198A2Eu, -33), &n);
    n += quarter;
    if (n & 1) {                        /* cos r = 1 - 2 sin(r / 2)^2 */
        if (r.m) r.e--;
        r = series(r, 0);
        r = xmul(r, r);
        if (r.m) r.e++;
        r = xadd(xint(1), xneg(r));
    } else {
        r = series(r, 0);
    }
    return n & 2 ? xneg(r) : r;
}

SMALL xf xatn(xf a)
{
    int s = a.s, inv = 0, half = 0;
    a.s = 0;
    if (a.e > 1 || (a.e == 1 && a.m > (u64)1 << 63)) {
        a = xdiv(xint(1), a);
        inv = 1;
    }
    if (a.e > -1) {         /* atan x = pi/4 - atan((1 - x) / (1 + x)) */
        a = xdiv(xadd(xint(1), xneg(a)), xadd(xint(1), a));
        half = 1;
    }
    a = series(a, 2);
    if (half) {
        xf q = X_PI2;
        q.e--;
        a = xadd(q, xneg(a));
    }
    if (inv)
        a = xadd(X_PI2, xneg(a));
    return s ? xneg(a) : a;
}

fp fp_ln(fp a)  { return xround(xln(xof(a))); }
fp fp_log(fp a) { return xround(xmul(xln(xof(a)), X_LOGE)); }
fp fp_exp(fp a) { return xround(xexp(xof(a))); }
fp fp_sin(fp a) { return xround(xsin(xof(a), 0)); }
fp fp_cos(fp a) { return xround(xsin(xof(a), 1)); }
SMALL fp fp_tan(fp a) { return xround(xdiv(xsin(xof(a), 0), xsin(xof(a), 1))); }
fp fp_atn(fp a) { return xround(xatn(xof(a))); }
fp fp_pi(void)  { return xround(X_PI); }
SMALL fp fp_deg(fp a) { return xround(xdiv(xmul(xof(a), xint(180)), X_PI)); }
SMALL fp fp_rad(fp a) { return xround(xdiv(xmul(xof(a), X_PI), xint(180))); }

SMALL fp fp_asn(fp a)                         /* atan(a / sqr(1 - a * a)) */
{
    fp one = fp_int(1), r;
    if (a.s ? fp_cmp(a, fp_neg(one)) < 0 : fp_cmp(a, one) > 0)
        fp_error(FP_NEG_ROOT);
    if (a.m == 0x80000000u && a.e == 129) {
        r = xround(X_PI2);
        r.s = a.s;
        return r;
    }
    r = fp_sqr(fp_mul(fp_sub(one, a), fp_add(one, a)));
    return xround(xatn(xdiv(xof(a), xof(r))));
}

SMALL fp fp_acs(fp a)
{
    return xround(xadd(X_PI2, xneg(xof(fp_asn(a)))));
}

SMALL fp fp_pow(fp a, fp b)
{
    if (b.m == 0)
        return fp_int(1);
    if (fp_fits(b) && fp_cmp(fp_int(fp_fix(b, 0)), b) == 0) {
        int n = fp_fix(b, 0), neg = n < 0;
        if (neg) n = -n;
        if (n < 256) {
            xf r = xint(1), x = xof(a);
            for (; n; n >>= 1) {
                if (n & 1) r = xmul(r, x);
                if (n > 1) x = xmul(x, x);
                if (r.e > 5000 || x.e > 5000) fp_error(FP_TOO_BIG);
            }
            if (neg) r = xdiv(xint(1), r);
            return xround(r);
        }
        if (a.s) {
            fp r = fp_pow(fp_neg(a), b);
            if (fp_fix(b, 0) & 1) r = fp_neg(r);
            return r;
        }
    }
    if (a.m == 0)
        return a;
    return xround(xexp(xmul(xln(xof(a)), xof(b))));
}

SMALL xf xten(int n)
{
    xf r = xint(1), t = xint(10);
    int neg = n < 0;
    if (neg) n = -n;
    for (; n; n >>= 1) {
        if (n & 1) r = xmul(r, t);
        t = xmul(t, t);
    }
    return neg ? xdiv(xint(1), r) : r;
}

fp fp_scale10(u64 mant, int exp10)
{
    xf r = xnorm(mant, 64, 0);
    if (mant == 0)
        return zero();
    if (exp10 > 60) fp_error(FP_TOO_BIG);
    if (exp10 < -80) return zero();
    /* 10^27 and less are exact, so this rounds correctly */
    if (exp10 < 0)
        r = xdiv(r, xten(-exp10));
    else
        r = xmul(r, xten(exp10));
    return xround(r);
}

SMALL int fp_digits(fp a, int n, char *out, int *exp10)
{
    xf x;
    u64 v, limit = 1;
    int e, i, k;
    if (a.m == 0) {
        *exp10 = 0;
        out[0] = '0';
        return 1;
    }
    /* log10 of 2 is 0.30103; this may be one too small */
    e = (a.e - 129) * 30103;
    e = e >= 0 ? e / 100000 : -((-e + 99999) / 100000);
    for (i = 0; i < n; i++) limit *= 10;
    for (;;) {
        k = n - 1 - e;
        x = xof(a);
        x.s = 0;
        x = k >= 0 ? xmul(x, xten(k)) : xdiv(x, xten(-k));
        x = xadd(x, xconst(0x80000000u, 0x400u, 0));     /* round */
        v = x.e <= 0 ? 0 : x.e >= 64 ? x.m : x.m >> (64 - x.e);
        if (v < limit)
            break;
        e++;
    }
    for (i = n - 1; i >= 0; i--) {
        u64 q = v / 10;
        out[i] = (char)('0' + (int)(v - q * 10));
        v = q;
    }
    *exp10 = e;
    return n;
}
