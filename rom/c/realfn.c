/* SPDX-License-Identifier: Apache-2.0
 * realfn.c - the functions of the FPA emulator and of math.h: see xfp.h.
 *
 * Infinite results are given as R_OVER, or R_DIV0 where the function has none.
 */
#include "xfp.h"

static xf half(xf a) { if (a.m) a.e--; return a; }
static int odd(xf a) { return a.e == R_INF; }
static xf bad(int *what) { *what |= R_INVALID; return r_nan(); }
static xf huge(int s, int *what) { *what |= R_OVER; return r_inf(s); }

static xf e_to(xf x)                    /* any size */
{
    if (x.e > 14) return x.s ? xint(0) : r_inf(0);
    return xexp(x);
}
xf r_exp(xf x, int *what)
{
    if (r_is_nan(x)) return bad(what);
    if (x.e > 14 && x.s) *what |= R_UNDER;
    x = e_to(x);
    if (odd(x)) *what |= R_OVER;
    return x;
}
xf r_log(xf x, int ten, int *what)
{
    if (r_is_nan(x) || (x.s && x.m)) return bad(what);
    if (!x.m) { *what |= R_DIV0; return r_inf(1); }
    if (odd(x)) return x;
    x = xln(x);
    return ten ? xmul(x, X_LOGE) : x;
}
xf r_trig(xf x, int which, int *what)   /* sin, cos, tan */
{
    if (x.e > 29) return bad(what);     /* no digits are left, or infinite */
    if (which == 2) {
        xf c = xsin(x, 1);
        if (!c.m) { *what |= R_DIV0; return r_inf(0); }
        return xdiv(xsin(x, 0), c);
    }
    return xsin(x, which);
}
xf r_atan(xf x, int *what)
{
    if (r_is_nan(x)) return bad(what);
    if (x.e > 100) { int s = x.s; x = X_PI2; x.s = s; return x; }
    if (x.e < -40) return x;
    return xatn(x);
}
xf r_atan2(xf y, xf x, int *what)
{
    xf r;
    int s = y.s;
    if (r_is_nan(x) || r_is_nan(y) || (!x.m && !y.m)) return bad(what);
    y.s = 0;
    if (!x.m) r = X_PI2;
    else {
        int minus = x.s, none = 0;
        x.s = 0;
        r = r_div(y, x, &none);
        if (r.m) r = r_atan(r, &none);
        if (minus) r = xadd(X_PI, xneg(r));
    }
    r.s = s;
    return r;
}
xf r_arc_sine(xf x, int cosine, int *what)
{
    xf one = xint(1), a = x, r;
    int none = 0;
    a.s = 0;
    if (r_is_nan(x) || r_cmp(a, one) > 0) return bad(what);
    if (r_cmp(a, one) == 0) { r = X_PI2; r.s = x.s; }
    else {                              /* atan(x / sqrt((1 - x) (1 + x))) */
        r = r_mul(r_add(one, xneg(a), &none), r_add(one, a, &none), &none);
        r = r_atan(xdiv(x, r_sqrt(r, &none)), &none);
    }
    return cosine ? xadd(X_PI2, xneg(r)) : r;
}
xf r_hyper(xf x, int which, int *what)  /* sinh, cosh, tanh */
{
    xf up, down;
    int none = 0;
    if (r_is_nan(x)) return bad(what);
    if (which == 2 && x.e > 5) { up = xint(1); up.s = x.s; return up; }
    if (x.e > 14) return huge(which == 0 && x.s, what);
    if (which != 1 && x.e < -6) {       /* x + x^3 / 6 ... to x^9 */
        xf x2 = xmul(x, x), sum = x, term = x;
        int i;
        for (i = 2; i < 10; i += 2) {
            term = xdiv(xmul(term, x2), xint(i * (i + 1)));
            sum = xadd(sum, term);
        }
        if (which == 0) return sum;     /* or / sqrt(1 + sinh^2) */
        return xdiv(sum, r_sqrt(xadd(xint(1), xmul(sum, sum)), &none));
    }
    up = e_to(x);
    down = e_to(xneg(x));
    if (which == 2) return xdiv(xadd(up, xneg(down)), xadd(up, down));
    return half(xadd(up, which ? down : xneg(down)));
}
xf r_pow(xf x, xf y, int *what)
{
    xf r;
    int whole, minus = 0, lost;
    if (r_is_nan(x) || r_is_nan(y)) return bad(what);
    if (!y.m) return xint(1);
    r = r_whole(y, TO_ZERO);
    whole = r_cmp(r, y) == 0;
    if (!x.m) {
        if (y.s) return bad(what);
        return x;
    }
    if (x.s) {
        if (!whole) return bad(what);
        minus = y.e <= 64 && y.e > 0 && y.m >> (64 - y.e) & 1;
        x.s = 0;
    }
    if (whole && y.e <= 6) {            /* exact if the result is */
        int n = r_int(y, &lost), none = 0;
        if (n < 0) n = -n;
        r = xint(1);
        for (;;) {
            if (n & 1) r = r_mul(r, x, &none);
            n >>= 1;
            if (!n) break;
            x = r_mul(x, x, &none);
        }
        if (y.s) r = r_div(xint(1), r, &none);
    } else {
        /* 2^(y (e + log2 m)): the whole part of y e is taken out first, for
         * otherwise the bits of a large exponent are missing at the end */
        int e = x.e, n = 0;
        xf part, frac;
        if (odd(x)) return y.s ? xint(0) : huge(minus, what);
        if (y.e > 80) y.e = 80;
        x.e = 0;
        if (x.m < 0xB504F333F9DE6484ull) { x.e = 1; e--; }
        part = xmul(y, xint(e));
        frac = xmul(y, xln(x));
        if (part.e > 20 || frac.e > 20) {
            r = xadd(xmul(part, X_LN2), frac);
            if (!r.m) r = xint(1);
            else if (r.s) { *what |= R_UNDER; r = xint(0); }
            else return huge(minus, what);
        } else {
            r = r_whole(part, TO_NEAREST);
            n = r_int(r, &lost);
            part = xadd(part, xneg(r));
            r = xexp(xadd(xmul(part, X_LN2), frac));
            if (r.m) r.e += n;
        }
    }
    r.s = r.m ? minus : 0;
    return r;
}
