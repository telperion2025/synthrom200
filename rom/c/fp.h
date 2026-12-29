/* SPDX-License-Identifier: Apache-2.0
 * fp.h - the 5-byte floating point numbers of BASIC.
 *
 * A number is m / 2^32 * 2^(e - 128), with the top bit of m set, or zero with
 * m = 0 and e = 0.  In memory it is m without that bit but with the sign in
 * its place, least significant byte first, and then e.
 */
#ifndef FP_H
#define FP_H

typedef unsigned int u32;
typedef unsigned long long u64;

/* For functions that need not be fast, in the files that are compiled to be */
#define COLD __attribute__((optimize("Os"), cold, noinline))

typedef struct { u32 m; short e; short s; } fp;         /* s: 1 = negative */

enum { FP_OK, FP_TOO_BIG, FP_DIV_0, FP_NEG_ROOT, FP_LOG, FP_LOST };
extern void fp_error(int what);

fp  fp_int(int i);
int fp_fix(fp a, int down);     /* towards 0, or down: INT */
int fp_fits(fp a);              /* can be an integer */
fp  fp_add(fp a, fp b);
fp  fp_sub(fp a, fp b);
fp  fp_mul(fp a, fp b);
fp  fp_div(fp a, fp b);
fp  fp_neg(fp a);
int fp_cmp(fp a, fp b);         /* -1, 0, 1 */
fp  fp_sqr(fp a);
fp  fp_ln(fp a);
fp  fp_log(fp a);
fp  fp_exp(fp a);
fp  fp_sin(fp a);
fp  fp_cos(fp a);
fp  fp_tan(fp a);
fp  fp_atn(fp a);
fp  fp_asn(fp a);
fp  fp_acs(fp a);
fp  fp_deg(fp a);
fp  fp_rad(fp a);
fp  fp_pow(fp a, fp b);
fp  fp_pi(void);
fp  fp_get(const void *p);
void fp_put(void *p, fp a);
/* Digits: a number of up to n digits -> text without point, and the power of
 * ten of its first digit.  Returns how many digits were written. */
int fp_digits(fp a, int n, char *out, int *exp10);
/* mant * 10^exp10 */
fp  fp_scale10(u64 mant, int exp10);
#endif
