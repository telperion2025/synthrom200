/* SPDX-License-Identifier: Apache-2.0
 * xfp.h - numbers with 64 bit mantissas.
 *
 * fp.c has the arithmetic for BASIC, which rounds to 32 bits at the end, and
 * the functions.  real.c has the arithmetic for the FPA emulator and the
 * Shared C Library, where the last bit of a result is also set if it is not
 * exact, so that rounding it to 53 or 24 bits is right.
 */
#ifndef XFP_H
#define XFP_H
#include "fp.h"

/* m / 2^64 * 2^e, top bit of m set, or 0 */
typedef struct { u64 m; int e; int s; } xf;

xf xnorm(u64 m, int e, int s);
xf xint(int i);
xf xconst(u32 hi, u32 lo, int e);
xf xneg(xf a);
xf xadd(xf a, xf b);
xf xmul(xf a, xf b);
xf xdiv(xf a, xf b);
xf xten(int n);                 /* 10^n */
xf xexp(xf a);
xf xln(xf a);
xf xsin(xf a, int quarter);     /* sin(a + quarter * pi / 2) */
xf xatn(xf a);

#define X_PI    xconst(0xC90FDAA2u, 0x2168C235u, 2)
#define X_PI2   xconst(0xC90FDAA2u, 0x2168C235u, 1)
#define X_LN2   xconst(0xB17217F7u, 0xD1CF79ACu, 0)
#define X_LOGE  xconst(0xDE5BD8A9u, 0x37287195u, -1)    /* log10 of e */
#define X_LN10  xconst(0x935D8DDDu, 0xAAA8AC17u, 2)

/* ---- real.c ---- */
#define R_INF 0x10000           /* e of infinity, and with other bits in m, NaN */
enum { TO_NEAREST, TO_UP, TO_DOWN, TO_ZERO };
enum { R_INVALID = 1, R_DIV0 = 2, R_OVER = 4, R_UNDER = 8, R_INEXACT = 16 };

xf  r_get(u32 hi, u32 lo);              /* a double, single, extended */
xf  r_get_single(u32 w);
xf  r_get_extended(const u32 *w);
int r_put(xf a, int mode, u32 *w);      /* gives R_... */
int r_put_single(xf a, int mode, u32 *w);
void r_put_extended(xf a, u32 *w);
xf  r_round(xf a, int bits, int mode);  /* the mantissa */
xf  r_whole(xf a, int mode);            /* to an integer */
int r_int(xf a, int *lost);             /* of an integer; lost: does not fit */
xf  r_add(xf a, xf b, int *what);
xf  r_mul(xf a, xf b, int *what);
xf  r_div(xf a, xf b, int *what);
xf  r_rem(xf a, xf b, int nearest, int *what);
xf  r_sqrt(xf a, int *what);
int r_cmp(xf a, xf b);                  /* -1, 0, 1, or 2: NaN */
xf  r_nan(void), r_inf(int s);
int r_is_nan(xf a), r_is_inf(xf a);
int r_digits(xf a, int n, int fixed, char *out, int *exp10);
xf  r_scale10(u64 m, int more, int exp10);

/* ---- realfn.c ---- */
xf  r_exp(xf x, int *what);
xf  r_log(xf x, int ten, int *what);
xf  r_trig(xf x, int which, int *what);         /* sin, cos, tan */
xf  r_atan(xf x, int *what);
xf  r_atan2(xf y, xf x, int *what);
xf  r_arc_sine(xf x, int cosine, int *what);
xf  r_hyper(xf x, int which, int *what);        /* sinh, cosh, tanh */
xf  r_pow(xf x, xf y, int *what);
#endif
