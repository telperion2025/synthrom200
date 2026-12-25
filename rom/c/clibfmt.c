/* SPDX-License-Identifier: Apache-2.0
 * clibfmt.c - the Shared C Library: printf and scanf.
 */
#include "xfp.h"
#include "clib.h"

int cn_number(const char *s, u32 n, xf *to);

/* ---- printf ---- */

struct out { FILE *f; char *to; int n; };

static void put(struct out *o, int c)
{
    o->n++;
    if (o->f) c_fputc(c, o->f);
    else *o->to++ = (char)c;
}
static void fill(struct out *o, int c, int n) { while (n-- > 0) put(o, c); }

enum { LEFT = 1, PLUS = 2, BLANK = 4, OTHER = 8, ZERO = 16 };

/* A number: its sign, zeros up to the width if flag 0, n characters. */
static void field(struct out *o, const char *sign, int zeros, const char *s, int n, int width,
                  int flags)
{
    int all = str_len(sign) + zeros + n;
    if (flags & ZERO && !(flags & LEFT) && width > all) { zeros += width - all; all = width; }
    if (!(flags & LEFT)) fill(o, ' ', width - all);
    while (*sign) put(o, *sign++);
    fill(o, '0', zeros);
    while (n-- > 0) put(o, *s++);
    if (flags & LEFT) fill(o, ' ', width - all);
}
static void real(struct out *o, xf x, int kind, int width, int prec, int flags)
{
    char digits[20], tail[8];
    const char *sign = x.s ? "-" : flags & PLUS ? "+" : flags & BLANK ? " " : "";
    int upper = kind < 'a', n, e, i, left, right, tails = 0, all, point, g = 0;
    kind |= 32;
    if (x.e == R_INF) {
        const char *s = r_is_nan(x) ? "nan" : "inf";
        if (upper) s = r_is_nan(x) ? "NAN" : "INF";
        field(o, sign, 0, s, 3, width, flags & ~ZERO);
        return;
    }
    if (prec < 0) prec = 6;
    if (kind == 'g') {
        g = 1;
        if (!prec) prec = 1;
        n = r_digits(x, prec, 0, digits, &e);
        if (e < -4 || e >= prec) { kind = 'e'; prec--; }
        else { kind = 'f'; prec -= 1 + e; }
        while (n > 1 && digits[n - 1] == '0') n--;
        if (!(flags & OTHER)) {         /* no zeros at the end */
            int need = kind == 'e' ? n - 1 : n - 1 - e;
            if (need < 0) need = 0;
            if (prec > need) prec = need;
        }
    } else if (kind == 'e')
        n = r_digits(x, prec > 17 ? 18 : prec + 1, 0, digits, &e);
    else {
        n = r_digits(x, prec, 1, digits, &e);
        if (!n) { digits[0] = '0'; n = 1; e = 0; }
    }
    if (kind == 'e') {
        int a = e < 0 ? -e : e;
        tail[tails++] = upper ? 'E' : 'e';
        tail[tails++] = e < 0 ? '-' : '+';
        if (a >= 100) { tail[tails++] = (char)('0' + a / 100); a %= 100; }
        tail[tails++] = (char)('0' + a / 10);
        tail[tails++] = (char)('0' + a % 10);
        e = 0;
    }
    (void)g;
    left = e < 0 ? 1 : e + 1;           /* digits before the point */
    right = prec;
    point = right || flags & OTHER;
    all = str_len(sign) + left + point + right + tails;
    if (!(flags & (LEFT | ZERO))) fill(o, ' ', width - all);
    while (*sign) put(o, *sign++);
    if (flags & ZERO && !(flags & LEFT)) fill(o, '0', width - all);
    for (i = e < 0 ? e : 0; left; left--, i++) put(o, i >= 0 && i < n ? digits[i] : '0');
    if (e < 0) i = e + 1;
    if (point) put(o, '.');
    for (; right; right--, i++) put(o, i >= 0 && i < n ? digits[i] : '0');
    for (i = 0; i < tails; i++) put(o, tail[i]);
    if (flags & LEFT) fill(o, ' ', width - all);
}

static int format(struct out *o, const char *s, va_list v)
{
    for (; *s; s++) {
        int flags = 0, width = 0, prec = -1, size = 0, c;
        char text[12];
        const char *sign = "";
        if (*s != '%') { put(o, *s); continue; }
        for (;;) {
            c = *++s;
            if (c == '-') flags |= LEFT;
            else if (c == '+') flags |= PLUS;
            else if (c == ' ') flags |= BLANK;
            else if (c == '#') flags |= OTHER;
            else if (c == '0') flags |= ZERO;
            else break;
        }
        if (c == '*') {
            width = va_arg(v, int);
            if (width < 0) { flags |= LEFT; width = -width; }
            c = *++s;
        } else
            for (; c >= '0' && c <= '9'; c = *++s) width = width * 10 + c - '0';
        if (c == '.') {
            c = *++s;
            prec = 0;
            if (c == '*') { prec = va_arg(v, int); c = *++s; }
            else for (; c >= '0' && c <= '9'; c = *++s) prec = prec * 10 + c - '0';
        }
        if (c == 'h' || c == 'l' || c == 'L') { size = c; c = *++s; }
        switch (c) {
        case 'd': case 'i': case 'u': case 'x': case 'X': case 'o': case 'p': {
            u32 n = va_arg(v, u32), base = 10;
            int i = sizeof text, count;
            const char *set = "0123456789abcdef";
            if (c == 'p') {
                if (prec < 0) prec = 8;
                size = 0;
                if (flags & OTHER) sign = "@";
            }
            if (c == 'd' || c == 'i') {
                if (size == 'h') n = (u32)((int)(n << 16) >> 16);
                if ((int)n < 0) { sign = "-"; n = -n; }
                else if (flags & PLUS) sign = "+";
                else if (flags & BLANK) sign = " ";
            } else if (size == 'h') n &= 0xFFFF;
            if (c == 'x' || c == 'X' || c == 'p') base = 16;
            if (c == 'X') set = "0123456789ABCDEF";
            if (c == 'o') base = 8;
            if (base == 16 && c != 'p' && flags & OTHER && n) sign = c == 'X' ? "0X" : "0x";
            if (prec >= 0) flags &= ~ZERO;
            while (n) { text[--i] = set[n % base]; n /= base; }
            count = sizeof text - i;
            if (prec < 0) prec = 1;
            if (c == 'o' && flags & OTHER && prec <= count) prec = count + 1;
            field(o, sign, prec > count ? prec - count : 0, text + i, count, width, flags);
            break;
        }
        case 'c':
            text[0] = (char)va_arg(v, int);
            field(o, "", 0, text, 1, width, flags & LEFT);
            break;
        case 's': {
            const char *t = va_arg(v, const char *);
            int n;
            if (!t) t = "(null)";
            for (n = 0; n != prec && t[n]; n++) ;
            field(o, "", 0, t, n, width, flags & LEFT);
            break;
        }
        case 'n':
            if (size == 'h') {
                u8 *to = va_arg(v, u8 *);
                to[0] = (u8)o->n;
                to[1] = (u8)(o->n >> 8);
            } else
                *va_arg(v, int *) = o->n;
            break;
        case 'e': case 'E': case 'f': case 'F': case 'g': case 'G': {
            u32 hi = va_arg(v, u32), lo = va_arg(v, u32);
            real(o, r_get(hi, lo), c, width, prec, flags);
            break;
        }
        case 0:
            return o->n;
        default:
            put(o, c);
        }
    }
    return o->n;
}
int c_vfprintf(FILE *f, const char *s, va_list v)
{
    struct out o = { f, 0, 0 };
    int n = format(&o, s, v);
    return f->flag & F_ERR ? -1 : n;
}
int c_vsprintf(char *to, const char *s, va_list v)
{
    struct out o = { 0, to, 0 };
    int n = format(&o, s, v);
    *o.to = 0;
    return n;
}
int c_vprintf_(const char *s, va_list v) { return c_vfprintf(&LIB->file[1], s, v); }

/* ---- scanf ---- */

struct in { FILE *f; const u8 *s; int n, back; };

static int get(struct in *i)
{
    int c;
    if (i->f) c = c_fgetc(i->f);
    else c = *i->s ? *i->s++ : EOF;
    i->back = c;
    if (c != EOF) i->n++;
    return c;
}
static void unget(struct in *i, int c)
{
    if (c == EOF) return;
    i->n--;
    if (i->f) c_ungetc(c, i->f);
    else i->s--;
}
static int scan(struct in *in, const char *s, va_list v)
{
    int done = 0, any = 0, c;
    char *text = LIB->number;
    for (; *s; s++) {
        int keep = 1, width = 0, size = 0, base = 10, n = 0;
        if (IS(*s, C_SPACE)) {
            do c = get(in); while (c != EOF && IS(c, C_SPACE));
            unget(in, c);
            continue;
        }
        if (*s != '%' || s[1] == '%') {
            if (*s == '%') {
                s++;
                do c = get(in); while (c != EOF && IS(c, C_SPACE));
            } else c = get(in);
            if (c != (u8)*s) {
                unget(in, c);
                return c == EOF && !any ? EOF : done;
            }
            continue;
        }
        s++;
        if (*s == '*') { keep = 0; s++; }
        for (; *s >= '0' && *s <= '9'; s++) width = width * 10 + *s - '0';
        if (*s == 'h' || *s == 'l' || *s == 'L') size = *s++;
        if (*s == 'n') {
            if (keep) {
                u8 *to = va_arg(v, u8 *);
                if (size == 'h') { to[0] = (u8)in->n; to[1] = (u8)(in->n >> 8); }
                else *(int *)to = in->n;
            }
            continue;
        }
        if (*s != 'c' && *s != '[') {
            do c = get(in); while (c != EOF && IS(c, C_SPACE));
        } else c = get(in);
        if (c == EOF) return any ? done : EOF;
        switch (*s) {
        case 'c': {
            char *to = keep ? va_arg(v, char *) : 0;
            if (!width) width = 1;
            for (;;) {
                if (keep) *to++ = (char)c;
                if (!--width) break;
                c = get(in);
                if (c == EOF) return any ? done : EOF;
            }
            break;
        }
        case 's': {
            char *to = keep ? va_arg(v, char *) : 0;
            if (!width) width = 0x7FFFFFFF;
            while (c != EOF && !IS(c, C_SPACE)) {
                if (!width--) break;
                if (keep) *to++ = (char)c;
                c = get(in);
            }
            unget(in, c);
            if (keep) *to = 0;
            break;
        }
        case '[': {
            char *to = keep ? va_arg(v, char *) : 0;
            const u8 *set, *p;
            int not = 0;
            if (!width) width = 0x7FFFFFFF;
            if (*++s == '^') { not = 1; s++; }
            set = (const u8 *)s;
            if (*s) s++;                /* a ] may be the first */
            while (*s && *s != ']') s++;
            if (!*s) return done;
            while (c != EOF) {
                int in_set = 0;
                for (p = set; p < (const u8 *)s; p++) {
                    if (p[1] == '-' && p + 2 < (const u8 *)s) {
                        if (c >= p[0] && c <= p[2]) in_set = 1;
                        p += 2;
                    } else if (c == *p) in_set = 1;
                }
                if (in_set == not || n == width) break;
                if (keep) *to++ = (char)c;
                n++;
                c = get(in);
            }
            unget(in, c);
            if (!n) return done;
            if (keep) *to = 0;
            break;
        }
        case 'e': case 'E': case 'f': case 'F': case 'g': case 'G': {
            xf x;
            int state = 0, digits = 0;  /* 0: sign, 1: digits, 2: after the point,
                                         * 3: sign of the exponent, 4: exponent */
            if (!width || width > 380) width = 380;
            for (;; c = get(in)) {
                if (c == EOF || n == width) break;
                if (IS(c, C_DIGIT)) {
                    if (state == 0) state = 1;
                    if (state == 3) state = 4;
                    digits = 1;
                } else if ((c == '+' || c == '-') && (state == 0 || state == 3)) state++;
                else if (c == '.' && state < 2) state = 2;
                else if ((c | 32) == 'e' && digits && state < 3) state = 3;
                else break;
                text[n++] = (char)c;
            }
            unget(in, c);
            if (!cn_number(text, n, &x)) return done;
            if (keep) {
                u32 *to = va_arg(v, u32 *);
                if (size == 'l' || size == 'L') r_put(x, TO_NEAREST, to);
                else r_put_single(x, TO_NEAREST, to);
            }
            break;
        }
        case 'p': case 'x': case 'X': base = 16; goto number;
        case 'o': base = 8; goto number;
        case 'i': base = 0; goto number;
        case 'd': case 'u':
        number: {
            int digits = 0;
            u32 value;
            if (!width || width > 40) width = 40;
            for (;; c = get(in)) {
                int d;
                if (c == EOF || n == width) break;
                if ((c == '+' || c == '-') && n == 0) { text[n++] = (char)c; continue; }
                if ((c | 32) == 'x' && digits == 1 && text[n - 1] == '0' && base != 10 && base != 8) {
                    base = 16;
                    text[n++] = (char)c;
                    digits = 2;
                    continue;
                }
                d = c >= '0' && c <= '9' ? c - '0' : IS(c, C_HEX) ? (c | 32) - 'a' + 10 : 99;
                if (base == 0) base = d ? 10 : -8;      /* 0 may be followed by x */
                if (base == -8 && digits) base = 8;
                if (d >= (base == -8 ? 8 : base)) break;
                digits += digits < 3 ? digits ? 2 : 1 : 0;
                text[n++] = (char)c;
            }
            unget(in, c);
            if (!digits) return done;
            text[n] = 0;
            value = c_strtoul(text, 0, base == -8 ? 8 : base);
            if (keep) {
                u8 *to = va_arg(v, u8 *);
                if (size == 'h') { to[0] = (u8)value; to[1] = (u8)(value >> 8); }
                else *(u32 *)to = value;
            }
            break;
        }
        default:
            return done;
        }
        any = 1;
        if (keep) done++;
    }
    return done;
}
int c_vfscanf(FILE *f, const char *s, va_list v)
{
    struct in i = { f, 0, 0, 0 };
    return scan(&i, s, v);
}
int c_vsscanf(const char *from, const char *s, va_list v)
{
    struct in i = { 0, (const u8 *)from, 0, 0 };
    return scan(&i, s, v);
}

/* ---- packed decimal: _stfp, _ldfp ---- */

/* s, exponent of 4 digits (BCD), 19 digits: sign bits 31 and 30, exponent in
 * bits 29-16 of the first word, then the digits. */
void c__stfp(u32 hi, u32 lo, u32 *to)
{
    char d[20];
    int e = 0, n, i;
    xf x = r_get(hi, lo);
    u32 minus = 0, w;
    n = r_digits(x, 17, 0, d, &e);
    if (e < 0) { minus = 1; e = -e; }
    w = (u32)x.s << 31 | minus << 30;
    w |= (u32)(e / 100) << 20 | (u32)(e / 10 % 10) << 16 | (u32)(e % 10) << 12;
    for (i = 0; i < 19; i++) {
        u32 c = i < n ? d[i] - '0' : 0;
        if (i < 3) w |= c << (8 - 4 * i);
        else {
            if ((i - 3) % 8 == 0) { *to++ = w; w = 0; }
            w = w << 4 | c;
        }
    }
    *to = w;
}
dret c__ldfp(const u32 *p)
{
    u64 m = 0;
    u32 w = p[0], out[2];
    int i, e = (w >> 20 & 15) * 100 + (w >> 16 & 15) * 10 + (w >> 12 & 15);
    xf x;
    if (w >> 30 & 1) e = -e;
    for (i = 0; i < 19; i++) {
        u32 at = i < 3 ? p[0] >> (8 - 4 * i) : p[1 + (i - 3) / 8] >> (28 - 4 * ((i - 3) % 8));
        m = (m << 3) + (m << 1) + (at & 15);
    }
    x = r_scale10(m, 0, e - 18);
    x.s = w >> 31;
    r_put(x, TO_NEAREST, out);
    return (u64)out[1] << 32 | out[0];
}
