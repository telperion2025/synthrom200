/* SPDX-License-Identifier: Apache-2.0
 * clibmath.c - the Shared C Library: math.h, and numbers from text.
 *
 * All doubles come in two registers; clibmod.S moves the result to f0.
 */
#include "xfp.h"
#include "clib.h"

#define D xf x = r_get(hi, lo)

static dret give(xf a)
{
    u32 w[2];
    if (r_put(a, TO_NEAREST, w) & R_OVER) {
        errno = ERANGE;
        w[0] = (w[0] & 0x80000000) | 0x7FEFFFFF;        /* HUGE_VAL */
        w[1] = 0xFFFFFFFF;
    }
    return (u64)w[1] << 32 | w[0];
}
static dret domain(void)
{
    errno = EDOM;
    return (u64)0xFFFFFFFF << 32 | 0xFFEFFFFF;          /* -HUGE_VAL */
}
static int odd(xf a) { return a.e == R_INF; }
static dret with(xf x, int what)         /* the result, or errno */
{
    if (what & R_INVALID) return domain();
    if (what & (R_DIV0 | R_OVER)) {
        dret d = give(xconst(0x80000000, 0, 5000));
        return x.s ? d | 0x80000000 : d;
    }
    return give(x);
}

#define ONE(name, call) \
    dret name(u32 hi, u32 lo) { int what = 0; D; x = call; return with(x, what); }
ONE(c_exp, r_exp(x, &what))
ONE(c_log, r_log(x, 0, &what))
ONE(c_log10, r_log(x, 1, &what))
ONE(c_sin, r_trig(x, 0, &what))
ONE(c_cos, r_trig(x, 1, &what))
ONE(c_tan, r_trig(x, 2, &what))
ONE(c_atan, r_atan(x, &what))
ONE(c_asin, r_arc_sine(x, 0, &what))
ONE(c_acos, r_arc_sine(x, 1, &what))
ONE(c_sinh, r_hyper(x, 0, &what))
ONE(c_cosh, r_hyper(x, 1, &what))
ONE(c_tanh, r_hyper(x, 2, &what))
ONE(c_sqrt, r_sqrt(x, &what))
dret c_atan2(u32 hi, u32 lo, u32 xh, u32 xl)
{
    int what = 0;
    xf r = r_atan2(r_get(hi, lo), r_get(xh, xl), &what);
    return with(r, what);
}
dret c_pow(u32 hi, u32 lo, u32 yh, u32 yl)
{
    int what = 0;
    xf r = r_pow(r_get(hi, lo), r_get(yh, yl), &what);
    return with(r, what);
}

dret c_frexp(u32 hi, u32 lo, int *e)
{
    D;
    *e = 0;
    if (!x.m || odd(x)) return (u64)lo << 32 | hi;
    *e = x.e;
    x.e = 0;
    return give(x);
}
dret c_ldexp(u32 hi, u32 lo, int e)
{
    D;
    if (!x.m || odd(x)) return (u64)lo << 32 | hi;
    if (e > 5000) e = 5000;
    if (e < -5000) e = -5000;
    x.e += e;
    return give(x);
}
dret c_modf(u32 hi, u32 lo, u32 *whole)
{
    int none = 0;
    D;
    xf w = r_whole(x, TO_ZERO);
    r_put(w, TO_NEAREST, whole);
    if (odd(x)) return (u64)hi & 0x80000000;
    x = r_add(x, xneg(w), &none);
    x.s = hi >> 31;
    return give(x);
}
dret c_ceil(u32 hi, u32 lo) { D; return odd(x) ? (u64)lo << 32 | hi : give(r_whole(x, TO_UP)); }
dret c_floor(u32 hi, u32 lo) { D; return odd(x) ? (u64)lo << 32 | hi : give(r_whole(x, TO_DOWN)); }
dret c_fabs(u32 hi, u32 lo) { return (u64)lo << 32 | (hi & 0x7FFFFFFF); }
dret c_fmod(u32 hi, u32 lo, u32 yh, u32 yl)
{
    int what = 0;
    xf x = r_get(hi, lo), y = r_get(yh, yl);
    x = r_rem(x, y, 0, &what);
    return what || odd(x) ? domain() : give(x);
}

/* ---- text ---- */

/* Digits of a number, up to n characters, are taken from s: gives how many,
 * and the number; 0 if there is none. */
int cn_number(const char *s, u32 n, xf *to)
{
    u32 i = 0, digits = 0;
    int minus = 0, exp = 0, point = 0, more = 0;
    u64 m = 0;
#define C(i) ((i) < n ? s[i] : 0)
    if (C(i) == '+' || C(i) == '-') minus = s[i++] == '-';
    for (;; i++) {
        int c = C(i);
        if (c == '.' && !point) { point = 1; continue; }
        if (c < '0' || c > '9') break;
        digits++;
        if (m < 1000000000000000000ull) {
            m = (m << 3) + (m << 1) + (u32)(c - '0');
            exp -= point;
        } else {
            more |= c != '0';
            exp += !point;
        }
    }
    if (!digits) return 0;
    if ((C(i) | 32) == 'e') {
        u32 j = i + 1;
        int e = 0, sign = 1;
        if (C(j) == '+' || C(j) == '-') sign = s[j++] == '-' ? -1 : 1;
        if (C(j) >= '0' && C(j) <= '9') {
            for (; C(j) >= '0' && C(j) <= '9'; j++) if (e < 10000) e = e * 10 + s[j] - '0';
            exp += sign * e;
            i = j;
        }
    }
#undef C
    *to = r_scale10(m, more, exp);
    to->s = minus;
    return i;
}
dret c_strtod(const char *s, char **end)
{
    xf x = xint(0);
    const char *at = s;
    int n;
    while (IS(*at, C_SPACE)) at++;
    n = cn_number(at, ~0u, &x);
    if (end) *end = (char *)(n ? at + n : s);
    return give(x);
}
dret c_atof(const char *s)
{
    int was = errno;
    dret d = c_strtod(s, 0);
    errno = was;
    return d;
}
dret c_difftime(u32 a, u32 b)
{
    xf x = xnorm(a > b ? a - b : b - a, 64, a < b);
    return give(x);
}
