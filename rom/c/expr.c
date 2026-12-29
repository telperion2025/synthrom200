/* SPDX-License-Identifier: Apache-2.0
 * expr.c - BASIC's expressions, functions, variables and numbers as text.
 */
#include "basic.h"
#include "basic2.h"

/* ---- memory ---- */

char *temp(int len)                     /* gone at the end of the statement */
{
    char *p = (char *)ttop;
    u8 here;
    ttop += (len + 4) & ~3;
    if (ttop + 600 > &here)
        error(0, "No room for this expression");
    return p;
}

void *claim(u32 n)
{
    u8 *p = heap;
    n = (n + 3) & ~3u;
    if (n > (u32)(limit - heap) || heap > limit)
        error(0, "No room");
    heap += n;
    return p;
}

/* ---- values ---- */

int to_int(const val *v)
{
    if (v->t == V_INT) return v->u.i;
    if (v->t != V_FP) error(6, "Type mismatch: number needed");
    return fp_fix(v->u.f, 0);
}

fp to_fp(const val *v)
{
    if (v->t == V_FP) return v->u.f;
    if (v->t != V_INT) error(6, "Type mismatch: number needed");
    return fp_int(v->u.i);
}

static void set_int(val *v, int i) { v->t = V_INT; v->u.i = i; }
static void set_fp(val *v, fp f) { v->t = V_FP; v->u.f = f; }
static void set_str(val *v, char *p, int len) { v->t = V_STR; v->u.s.p = p; v->u.s.len = len; }

static void need_str(const val *v)
{
    if (v->t != V_STR) error(6, "Type mismatch: string needed");
}

void fp_error(int what)
{
    switch (what) {
    case FP_TOO_BIG:  error(20, "Number too big");
    case FP_DIV_0:    error(18, "Division by zero");
    case FP_NEG_ROOT: error(21, "Negative root");
    case FP_LOG:      error(22, "Logarithm range");
    default:          error(23, "Accuracy lost");
    }
}

/* ---- numbers as text ---- */

/* format: as @%: 1 byte places, 1 byte digits, 1 byte 0 G, 1 E, 2 F */
COLD int number_text(const val *v, char *out, int format)
{
    char d[20], *o = out;
    int digits = format >> 8 & 255, kind = format >> 16 & 3, e, n, i;
    fp f;
    if (kind == 0 && v->t == V_INT && (digits > 9 || digits == 0 ||
                         (v->u.i < 100000000 && v->u.i > -100000000 && digits == 9))) {
        u32 u = v->u.i < 0 ? 0u - (u32)v->u.i : (u32)v->u.i;
        n = 0;
        if (v->u.i < 0) *o++ = '-';
        do { d[n++] = (char)('0' + u % 10); u /= 10; } while (u);
        while (n) *o++ = d[--n];
        return (int)(o - out);
    }
    f = to_fp(v);
    if (kind == 2) {                    /* digits after the point */
        if (digits > 10) digits = 10;
        if (f.m) {
            fp_digits(f, 1, d, &e);     /* e may be one more after rounding */
            n = e + 1 + digits;
            if (n > 10) n = 10;
            if (n < 1) {
                fp half = fp_scale10(5, -digits - 1), a = f;
                a.s = 0;
                n = 0;
                if (fp_cmp(a, half) >= 0) { d[0] = '1'; n = 1; e = -digits; }
            } else {
                fp_digits(f, n, d, &i);
                if (i > e && n < 10) { n++; fp_digits(f, n, d, &i); }
                e = i;
            }
        } else {
            n = 0; e = 0;
        }
        if (f.s) *o++ = '-';
        if (n == 0) e = -1;
        for (i = e < 0 ? 0 : e; i >= -digits; i--) {
            int k = e - i;
            if (i == -1) *o++ = '.';
            *o++ = k >= 0 && k < n ? d[k] : '0';
        }
        return (int)(o - out);
    }
    if (digits == 0 || digits > 10) digits = kind ? 10 : 9;
    n = fp_digits(f, digits, d, &e);
    if (f.s) *o++ = '-';
    if (kind == 1) {
        while (n < digits) d[n++] = '0';
    } else {
        while (n > 1 && d[n - 1] == '0') n--;
        if (e >= -1 && e < digits) {    /* without exponent */
            if (e < 0) {
                *o++ = '0'; *o++ = '.';
                for (i = -1; i > e; i--) *o++ = '0';
                for (i = 0; i < n; i++) *o++ = d[i];
                return (int)(o - out);
            }
            for (i = 0; i < n || i <= e; i++) {
                if (i == e + 1) *o++ = '.';
                *o++ = i < n ? d[i] : '0';
            }
            return (int)(o - out);
        }
    }
    *o++ = d[0];
    if (n > 1) *o++ = '.';
    for (i = 1; i < n; i++) *o++ = d[i];
    *o++ = 'E';
    n = 2;
    if (e < 0) { *o++ = '-'; e = -e; n--; }
    if (e > 9) { *o++ = (char)('0' + e / 10); n--; }
    *o++ = (char)('0' + e % 10);
    if (kind == 1)
        while (n-- > 0) *o++ = ' ';
    return (int)(o - out);
}

static int hex_text(u32 n, char *out)
{
    int s = 28, k = 0;
    while (s && !(n >> s)) s -= 4;
    for (; s >= 0; s -= 4) out[k++] = "0123456789ABCDEF"[n >> s & 15];
    return k;
}

/* The number at *s, which moves on.  0: there is none. */
int number(const u8 **s, val *v)
{
    const u8 *p = *s;
    u64 m = 0;
    int e = 0, any = 0, real = 0;
    if (*p == '&') {
        u32 n = 0;
        p++;
        for (;; p++) {
            int c = *p;
            if (c >= '0' && c <= '9') c -= '0';
            else if (c >= 'A' && c <= 'F') c -= 'A' - 10;
            else if (c >= 'a' && c <= 'f') c -= 'a' - 10;
            else break;
            n = n << 4 | (u32)c;
            any = 1;
        }
        if (!any) error(28, "Bad hex or binary");
        *s = p;
        set_int(v, (int)n);
        return 1;
    }
    if (*p == '%') {
        u32 n = 0;
        for (p++; *p == '0' || *p == '1'; p++, any = 1) n = n << 1 | (*p & 1);
        if (!any) error(28, "Bad hex or binary");
        *s = p;
        set_int(v, (int)n);
        return 1;
    }
    for (;; p++) {
        if (*p >= '0' && *p <= '9') {
            any = 1;
            if (m < 1000000000000000000ull / 10) {
                m = m * 10 + (u32)(*p - '0');
                if (real) e--;
            } else if (!real) e++;
        } else if (*p == '.' && !real) real = 1;
        else break;
    }
    if (!any && !real) return 0;
    if (*p == 'E') {
        const u8 *q = p + 1;
        int neg = *q == '-', x = 0;
        if (*q == '-' || *q == '+') q++;
        if (*q >= '0' && *q <= '9') {
            while (*q >= '0' && *q <= '9') { if (x < 1000) x = x * 10 + *q - '0'; q++; }
            e += neg ? -x : x;
            p = q;
            real = 1;
        }
    }
    *s = p;
    if (!real && e == 0 && m <= 0x7FFFFFFFu) set_int(v, (int)m);
    else set_fp(v, fp_scale10(m, e));
    return 1;
}

/* VAL: with a sign */
void number_of(const char *p, int len, val *v)
{
    char *t = temp(len + 1);
    const u8 *s = (const u8 *)t;
    int neg = 0;
    mem_copy(t, p, (u32)len);
    t[len] = 0;
    while (*s == ' ') s++;
    if (*s == '-' || *s == '+') neg = *s++ == '-';
    while (*s == ' ') s++;
    if (*s == '&' || *s == '%' || !number(&s, v)) set_int(v, 0);
    if (neg) {
        if (v->t == V_INT) v->u.i = -v->u.i;
        else v->u.f = fp_neg(v->u.f);
    }
}

/* ---- variables ---- */

/* The rest of a name at pc is k letters long.  kind = L_* */
static var *find(const char *name, int len, int kind, int make)
{
    var **list = &names[(name[0] * 5 + name[len - 1] + len) & (NHASH - 1)], *v;
    static const u8 room[] = { 0, 4, 8, 8, 0, 0, 0, 4, 4, 4 };
    u32 head;
    for (v = *list; v; v = v->next)
        if (v->kind == kind && v->len == len && mem_cmp(v->name, name, (u32)len) == 0)
            return v;
    if (!make) return 0;
    head = (sizeof(var *) + 2 + (u32)len + 3) & ~3u;
    v = claim(head + room[kind]);
    v->next = *list; v->kind = (u8)kind; v->len = (u8)len;
    mem_copy(v->name, name, (u32)len);
    mem_set((u8 *)v + head, 0, room[kind]);
    *list = v;
    return v;
}

void *var_data(var *v)
{
    return (u8 *)v + ((sizeof(var *) + 2 + (u32)v->len + 3) & ~3u);
}

static int element(array *a, int kind, lval *l)
{
    int i, n = 0;
    static const u8 size[] = { 4, 5, 8 };
    if (!a) error(14, "Undimensioned array");
    for (i = 0; i < DIMS(a); i++) {
        int k;
        if (i) { if (spaces() != ',') error(15, "Incorrect number of subscripts"); pc++; }
        k = expr_int();
        if (k < 0 || k >= a->size[i]) error(15, "Subscript out of range");
        n = n * a->size[i] + k;
    }
    if (spaces() != ')') error(15, "Incorrect number of subscripts");
    pc++;
    l->k = kind - L_INTS + L_INT;
    l->a = ARRAY_DATA(a) + n * size[kind - L_INTS];
    return 1;
}

/* A variable, element or whole array at pc.  make 1: made if it is not there;
 * 2: for DIM, where an array has its bracket next. */
static int variable(lval *l, int make)
{
    const u8 *s = pc;
    int len, kind, c = *s;
    var *v;
    if (c == '@' && s[1] == '%') {
        l->k = L_INT; l->a = &vint[0]; pc += 2;
        return 1;
    }
    if (c >= 'A' && c <= 'Z' && s[1] == '%' && s[2] != '(') {
        l->k = L_INT; l->a = &vint[c - '@']; pc += 2;
        return 1;
    }
    if (!name_char(c) || (c >= '0' && c <= '9')) return 0;
    while (name_char(*s)) s++;
    len = (int)(s - pc);
    kind = L_FP;
    if (*s == '%') { kind = L_INT; s++; }
    else if (*s == '$') { kind = L_STR; s++; }
    if (*s == '(') { kind += L_INTS - L_INT; s++; }
    v = find((const char *)pc, len, kind, make && (kind < L_INTS || make == 2));
    if (!v) {
        if (kind >= L_INTS && make < 3) error(14, "Undimensioned array");
        return 0;
    }
    pc = s;
    l->k = kind; l->a = var_data(v);
    if (kind >= L_INTS) {
        if (make == 2) return 1;
        if (spaces() == ')') { pc++; return 1; }
        return element(*(array **)l->a, kind, l);
    }
    return 1;
}

static int operand(void);               /* an address or offset, integer */

int lvalue(lval *l, int make)
{
    int c = spaces(), k = L_NONE;
    if (c == '!') k = L_INT;
    else if (c == '?') k = L_BYTE;
    else if (c == '$') k = L_TEXT;
    else if (c == '|') k = L_REAL;
    if (k) {
        pc++;
        l->a = (void *)operand();
        l->k = k;
        return 1;
    }
    if (c == '(') {                     /* (a%)!4 */
        val v;
        pc++;
        expr(&v);
        need(')');
        l->a = (void *)to_int(&v);
        if (*pc != '!' && *pc != '?') syntax();
    } else {
        const u8 *s = pc;
        while (name_char(*s)) s++;
        if (*s == '%') s++;
        if (*s == '!' || *s == '?') {   /* base: it must be there */
            if (!variable(l, 0)) { pc = s; error(26, "Unknown or missing variable"); }
            goto based;
        }
        if (!variable(l, make)) return 0;
        if ((*pc != '!' && *pc != '?') || l->k == L_STR || l->k >= L_INTS) return 1;
    based:
        {
            val v;
            load(l, &v);
            l->a = (void *)to_int(&v);
        }
    }
    while (*pc == '!' || *pc == '?') {
        k = *pc++ == '!' ? L_INT : L_BYTE;
        l->a = (u8 *)l->a + operand();
        l->k = k;
        if (*pc == '!' || *pc == '?')
            l->a = (void *)(k == L_INT ? *(int *)l->a : *(u8 *)l->a);
    }
    return 1;
}

static int peek4(const u8 *a)
{
    if (((u32)a & 3) == 0) return *(const int *)a;
    return a[0] | a[1] << 8 | a[2] << 16 | a[3] << 24;
}

void load(const lval *l, val *v)
{
    switch (l->k) {
    case L_INT:  set_int(v, peek4(l->a)); break;
    case L_BYTE: set_int(v, *(u8 *)l->a); break;
    case L_FP:
    case L_REAL: set_fp(v, fp_get(l->a)); break;
    case L_STR: {
        strvar *s = l->a;
        strvar c;
        char *t;
        mem_copy(&c, s, sizeof c);
        t = temp(c.len);
        mem_copy(t, c.p, c.len);
        set_str(v, t, c.len);
        break;
    }
    case L_TEXT: {
        const char *p = l->a;
        int n = 0;
        char *t;
        while (n < 255 && p[n] != 13) n++;
        if (n == 255 && p[n] != 13) n = 0;
        t = temp(n);
        mem_copy(t, p, (u32)n);
        set_str(v, t, n);
        break;
    }
    default:
        v->t = V_ARRAY; v->et = l->k; v->u.a = *(array **)l->a;
        if (!v->u.a) error(14, "Undimensioned array");
    }
}

/* Text storage comes in sizes of 4 to 256 bytes; free ones are in lists. */
void free_text(strvar *s)
{
    if (s->room) {
        *(char **)s->p = freed[s->room - 1];
        freed[s->room - 1] = s->p;
    }
    s->room = 0; s->len = 0;
}

static void store_text(strvar *s, const char *p, int len)
{
    int room = (len + 3) >> 2, i;
    if (room > s->room) {
        char *t;
        i = room < 4 ? room : room < 16 ? (room + 3) & ~3 : (room + 15) & ~15;
        if (i > 64) i = 64;
        t = freed[i - 1];
        if (t) freed[i - 1] = *(char **)t;
        else t = claim((u32)i * 4);
        free_text(s);
        s->p = t; s->room = (u8)i;
    }
    mem_copy(s->p, p, (u32)len);
    s->len = (u8)len;
}

void store(const lval *l, const val *v)
{
    switch (l->k) {
    case L_INT: {
        u32 i = (u32)to_int(v);
        u8 *a = l->a;
        if (((u32)a & 3) == 0) *(u32 *)a = i;
        else { a[0] = (u8)i; a[1] = (u8)(i >> 8); a[2] = (u8)(i >> 16); a[3] = (u8)(i >> 24); }
        break;
    }
    case L_BYTE: *(u8 *)l->a = (u8)to_int(v); break;
    case L_FP:
    case L_REAL: fp_put(l->a, to_fp(v)); break;
    case L_STR: need_str(v); store_text(l->a, v->u.s.p, v->u.s.len); break;
    case L_TEXT:
        need_str(v);
        mem_copy(l->a, v->u.s.p, (u32)v->u.s.len);
        ((char *)l->a)[v->u.s.len] = 13;
        break;
    default: error(6, "Type mismatch between arrays");
    }
}

/* ---- reading the program ---- */

int comma(void)
{
    if (spaces() != ',') return 0;
    pc++;
    return 1;
}

void need(int c)
{
    if (spaces() != c) {
        if (c == ')') error(27, "Missing )");
        if (c == ',') error(5, "Missing ,");
        if (c == '#') error(45, "Missing #");
        syntax();
    }
    pc++;
}

int at_end(void)
{
    int c = spaces();
    return c == ':' || c == 13 || c == T_ELSE;
}

/* ---- functions ---- */

static void factor(val *v);

static int operand(void)
{
    val v;
    factor(&v);
    return to_int(&v);
}

static fp factor_fp(void)
{
    val v;
    factor(&v);
    return to_fp(&v);
}

static void factor_str(val *v)
{
    factor(v);
    need_str(v);
}

static u32 random(void)                 /* 33 bit shift register */
{
    int i;
    for (i = 0; i < 32; i++) {
        u32 bit = (seed[0] >> 19 ^ seed[1]) & 1;
        seed[1] = seed[0] >> 31;
        seed[0] = seed[0] << 1 | bit;
    }
    return seed[0];
}

static fp random_fp(void)
{
    u32 r = random();
    return fp_scale10(r, 0).m ? fp_mul(fp_scale10(r, 0), (fp){ 0x80000000u, 97, 0 }) : fp_int(0);
}

static int handle(void)                 /* #number */
{
    need('#');
    return operand();
}

static void left_right(val *v, int right)
{
    int n = 1, len;
    expr_str(v);
    len = v->u.s.len;
    if (comma()) n = expr_int();
    else if (!right) n = len - 1;
    need(')');
    if (n < 0) n = right ? 0 : len;
    if (n > len) n = len;
    if (right) v->u.s.p += len - n;
    v->u.s.len = n;
}

static void sum(val *v)
{
    int len = 0, i, n;
    array *a;
    u8 *d;
    if (spaces() == T_LEN) { len = 1; pc++; }
    if (spaces() == '(') { pc++; expr(v); need(')'); } else factor(v);
    if (v->t != V_ARRAY) error(6, "Type mismatch: array needed");
    a = v->u.a; d = ARRAY_DATA(a); n = TOTAL(a);
    if (v->et == L_INTS) {
        int t = 0;
        for (i = 0; i < n; i++) t += ((int *)d)[i];
        set_int(v, t);
    } else if (v->et == L_FPS) {
        fp t = fp_int(0);
        for (i = 0; i < n; i++) t = fp_add(t, fp_get(d + 5 * i));
        set_fp(v, t);
    } else {
        strvar *s = (strvar *)d;
        int t = 0;
        char *p;
        for (i = 0; i < n; i++) t += s[i].len;
        if (len) { set_int(v, t); return; }
        if (t > 255) error(19, "String too long");
        p = temp(t);
        set_str(v, p, t);
        for (i = 0; i < n; i++) { mem_copy(p, s[i].p, s[i].len); p += s[i].len; }
    }
}

static void dim_function(val *v)        /* DIM(a()), DIM(a(), n) */
{
    lval l;
    array *a;
    need('(');
    if (!variable(&l, 0) || l.k < L_INTS) error(6, "Type mismatch: array needed");
    a = *(array **)l.a;
    if (!a) error(14, "Undimensioned array");
    if (comma()) {
        int n = expr_int();
        if (n < 1 || n > DIMS(a)) error(15, "Subscript out of range");
        set_int(v, a->size[n - 1] - 1);
    } else {
        set_int(v, DIMS(a));
    }
    need(')');
}

static COLD int inkey(int n)
{
    u32 r[11];
    r[0] = 129; r[1] = (u32)n & 255; r[2] = (u32)n >> 8 & 255;
    fail(swi(OS_Byte, r));
    if (n == -256) return (int)(r[1] & 255);    /* the operating system */
    if (n < 0) return (r[1] & 255) == 255 ? -1 : 0;
    if (r[2] == 0) return (int)(r[1] & 255);
    if (r[2] == 27) { escape = 1; check_escape(); }
    return -1;
}

static int get(void)
{
    u32 r[11];
    fail(swi(OS_ReadC, r));
    if (r[10] & CARRY) { escape = 1; check_escape(); }
    return (int)r[0] & 255;
}

static void time_text(val *v)
{
    char *t = temp(32);
    int n = 0;
    t[0] = 0;
    os(OS_Word, 14, (u32)t, 0, 0);
    while (n < 31 && (u8)t[n] >= ' ') n++;
    set_str(v, t, n);
}

static void file_text(val *v, int h)    /* GET$#: a line */
{
    char *t = temp(256);
    int n = 0;
    while (n < 255) {
        u32 r[11];
        r[1] = (u32)h;
        fail(swi(OS_BGet, r));
        if (r[10] & CARRY || r[0] == 10 || r[0] == 13 || r[0] == 0) break;
        t[n++] = (char)r[0];
    }
    set_str(v, t, n);
}

static u32 args(int reason, int h)
{
    u32 r[11];
    r[0] = (u32)reason; r[1] = (u32)h;
    fail(swi(OS_Args, r));
    return r[2];
}

static void call_usr(val *v)
{
    u32 a = (u32)operand();
    set_int(v, call(a, 0));
}

static void eval(val *v)
{
    const u8 *old = pc;
    u8 *t;
    int len;
    val s;
    factor_str(&s);
    old = pc;
    s.u.s.p[s.u.s.len] = 0;
    t = (u8 *)temp(260);
    len = tokenise_expression(s.u.s.p, t);
    t[len] = 0xFF;
    pc = t;
    expr(v);
    pc = old;
}

static void function(val *v, int c);

/* Functions of a program can be deep inside each other, so this and what
 * leads to it should not need much of the stack. */
static void factor(val *v)
{
    int c = spaces(), i;
    lval l;
    if ((c >= '0' && c <= '9') || c == '.' || c == '&' || c == '%') {
        const u8 *s = pc;
        if (!number(&s, v)) syntax();
        pc = s;
        return;
    }
    if (c < 0x7F) {
        pc++;
        switch (c) {
        case '-':
            factor(v);
            if (v->t == V_INT && v->u.i != (int)0x80000000) v->u.i = -v->u.i;
            else if (v->t == V_ARRAY) syntax();
            else set_fp(v, fp_neg(to_fp(v)));
            return;
        case '+':
            factor(v);
            if (v->t == V_STR) need_str(v), error(6, "Type mismatch: number needed");
            return;
        case '(':
            expr(v);
            need(')');
            while (*pc == '!' || *pc == '?') {
                l.k = *pc++ == '!' ? L_INT : L_BYTE;
                i = to_int(v);
                l.a = (u8 *)i + operand();
                load(&l, v);
            }
            return;
        case '"': {
            const u8 *s = pc;
            char *t;
            int n = 0, k = 0;
            for (;; n++) {
                if (s[n] == 13) error(9, "Missing \"");
                if (s[n] == '"') { if (s[n + 1] != '"') break; n++; }
            }
            t = temp(n);
            for (i = 0; i < n; i++) { t[k++] = (char)s[i]; if (s[i] == '"') i++; }
            pc = s + n + 1;
            set_str(v, t, k);
            return;
        }
        }
        pc--;
        if (!lvalue(&l, 0)) {
            if (guess && name_char(c)) {
                while (name_char(*pc)) pc++;
                if (*pc == '%') pc++;
                v->t = V_INT; v->u.i = vint['P' - '@'];
                return;
            }
            if (name_char(c) || c == '@') error(26, "Unknown or missing variable");
            syntax();
        }
        load(&l, v);
        return;
    }
    pc++;
    if (c == T_FN) call_proc(T_FN, v);
    else function(v, c);
}

static __attribute__((noinline)) void function(val *v, int c)
{
    int i;
    fp f;
    val w;
    switch (c) {
    case T_ABS:
        factor(v);
        if (v->t == V_INT) { if (v->u.i < 0) v->u.i = -v->u.i; }
        else { f = to_fp(v); f.s = 0; set_fp(v, f); }
        return;
    case T_NOT: set_int(v, ~operand()); return;
    case T_SGN:
        factor(v);
        f = to_fp(v);
        set_int(v, f.m == 0 ? 0 : f.s ? -1 : 1);
        return;
    case T_INT:
        factor(v);
        if (v->t != V_INT) set_int(v, fp_fix(to_fp(v), 1));
        return;
    case T_SQR: set_fp(v, fp_sqr(factor_fp())); return;
    case T_SIN: set_fp(v, fp_sin(factor_fp())); return;
    case T_COS: set_fp(v, fp_cos(factor_fp())); return;
    case T_TAN: set_fp(v, fp_tan(factor_fp())); return;
    case T_ASN: set_fp(v, fp_asn(factor_fp())); return;
    case T_ACS: set_fp(v, fp_acs(factor_fp())); return;
    case T_ATN: set_fp(v, fp_atn(factor_fp())); return;
    case T_EXP: set_fp(v, fp_exp(factor_fp())); return;
    case T_LN:  set_fp(v, fp_ln(factor_fp())); return;
    case T_LOG: set_fp(v, fp_log(factor_fp())); return;
    case T_DEG: set_fp(v, fp_deg(factor_fp())); return;
    case T_RAD: set_fp(v, fp_rad(factor_fp())); return;
    case T_PI:  set_fp(v, fp_pi()); return;
    case T_TRUE: set_int(v, -1); return;
    case T_FALSE: set_int(v, 0); return;
    case T_LEN: factor_str(&w); set_int(v, w.u.s.len); return;
    case T_ASC: factor_str(&w); set_int(v, w.u.s.len ? (u8)w.u.s.p[0] : -1); return;
    case T_VAL: factor_str(&w); number_of(w.u.s.p, w.u.s.len, v); return;
    case T_CHRS: {
        char *t;
        i = operand();
        t = temp(1);
        t[0] = (char)i;
        set_str(v, t, 1);
        return;
    }
    case T_STRS: {
        int hex = 0;
        char *t;
        if (spaces() == '~') { hex = 1; pc++; }
        factor(&w);
        t = temp(32);
        i = vint[0] >> 24 ? vint[0] : 0x900;
        set_str(v, t, hex ? hex_text((u32)to_int(&w), t) : number_text(&w, t, i));
        return;
    }
    case T_STRINGS: {
        int n = expr_int(), len;
        char *t, *p;
        need(',');
        expr_str(&w);
        need(')');
        len = w.u.s.len;
        if (n < 0) n = 0;
        if (n > 255 || n * len > 255) error(19, "String too long");
        p = t = temp(n * len);
        for (i = 0; i < n; i++, p += len) mem_copy(p, w.u.s.p, (u32)len);
        set_str(v, t, n * len);
        return;
    }
    case T_LEFTS: left_right(v, 0); return;
    case T_RIGHTS: left_right(v, 1); return;
    case T_MIDS: {
        int from, n = 255;
        expr_str(v);
        need(',');
        from = expr_int();
        if (comma()) n = expr_int();
        need(')');
        if (from < 1) from = 1;
        if (from > v->u.s.len) { v->u.s.len = 0; return; }
        v->u.s.p += from - 1;
        v->u.s.len -= from - 1;
        if (n >= 0 && n < v->u.s.len) v->u.s.len = n;
        return;
    }
    case T_INSTR: {
        val x;
        int from = 1;
        expr_str(&w);
        need(',');
        expr_str(&x);
        if (comma()) from = expr_int();
        need(')');
        if (from < 1) from = 1;
        for (i = from - 1; i + x.u.s.len <= w.u.s.len; i++)
            if (mem_cmp(w.u.s.p + i, x.u.s.p, (u32)x.u.s.len) == 0) {
                set_int(v, i + 1);
                return;
            }
        set_int(v, 0);
        return;
    }
    case T_RND:
        if (*pc != '(') { set_int(v, (int)random()); return; }
        pc++;
        i = expr_int();
        need(')');
        if (i < 0) { seed[0] = (u32)i; seed[1] = 0; set_int(v, i); }
        else if (i == 0) set_fp(v, fp_mul(fp_scale10(seed[0], 0), (fp){ 0x80000000u, 97, 0 }));
        else if (i == 1) set_fp(v, random_fp());
        else set_int(v, (int)(random() % (u32)i) + 1);
        return;
    case T_TIME:
        if (*pc == '$') { pc++; time_text(v); return; }
        set_int(v, (int)(os(OS_ReadMonotonicTime, 0, 0, 0, 0) - time0));
        return;
    case T_EVAL: eval(v); return;
    case T_GET: set_int(v, get()); return;
    case T_GETS:
        if (spaces() == '#') { file_text(v, handle()); return; }
        i = get();
        goto one_char;
    case T_INKEY: i = operand(); set_int(v, inkey(i)); return;
    case T_INKEYS:
        i = inkey(operand());
        if (i < 0) { set_str(v, temp(0), 0); return; }
    one_char: {
        char *t = temp(1);
        t[0] = (char)i;
        set_str(v, t, 1);
        return;
    }
    case T_ERL: set_int(v, erl); return;
    case T_ERR: set_int(v, err); return;
    case T_REPORT: {
        int n;
        char *t;
        if (*pc != '$') syntax();
        pc++;
        n = (int)str_len(text);
        t = temp(n);
        mem_copy(t, text, (u32)n);
        set_str(v, t, n);
        return;
    }
    case T_COUNT: set_int(v, (int)count); return;
    case T_POS: case T_VPOS: {
        u32 r[11];
        r[0] = 134;
        fail(swi(OS_Byte, r));
        set_int(v, (int)(c == T_POS ? r[1] : r[2]) & 255);
        return;
    }
    case T_POINT: {
        u32 r[11];
        r[0] = (u32)expr_int(); need(','); r[1] = (u32)expr_int(); need(')');
        fail(swi(OS_ReadPoint, r));
        set_int(v, r[4] ? -1 : (int)r[2]);
        return;
    }
    case T_TO:                          /* TOP */
        if (*pc == 'P') { pc++; set_int(v, (int)top); return; }
        syntax();
    case T_PAGE: set_int(v, (int)page); return;
    case T_LOMEM: set_int(v, (int)lomem); return;
    case T_HIMEM: set_int(v, (int)himem); return;
    case T_END: set_int(v, (int)heap); return;
    case T_MODE: set_int(v, (int)os(OS_Byte, 135, 0, 0, 0) * 0 + mode_now()); return;
    case T_WIDTH: set_int(v, (int)width); return;
    case T_USR: call_usr(v); return;
    case T_DIM: dim_function(v); return;
    case T_OPENIN: case T_OPENOUT: case T_OPENUP: {
        u32 r[11];
        factor_str(&w);
        w.u.s.p[w.u.s.len] = 0;
        r[0] = c == T_OPENIN ? 0x40 : c == T_OPENOUT ? 0x80 : 0xC0;
        r[1] = (u32)w.u.s.p; r[2] = 0;
        fail(swi(OS_Find, r));
        set_int(v, (int)r[0]);
        return;
    }
    case T_PTR: { int h = handle(); set_int(v, (int)args(0, h)); return; }
    case T_EXT: { int h = handle(); set_int(v, (int)args(2, h)); return; }
    case T_EOF: { int h = handle(); set_int(v, args(5, h) ? -1 : 0); return; }
    case T_BGET: {
        u32 r[11];
        r[1] = (u32)handle();
        fail(swi(OS_BGet, r));
        set_int(v, r[10] & CARRY ? 254 : (int)r[0]);
        return;
    }
    case T_ADVAL: {
        u32 r[11];
        i = operand();
        r[0] = 128; r[1] = (u32)i; r[2] = (u32)i >> 8;
        fail(swi(OS_Byte, r));
        set_int(v, (int)((r[1] & 255) | (r[2] & 255) << 8));
        return;
    }
    case T_VDU: set_int(v, os_var(operand())); return;
    case T_ESCFN:
        c = *pc++;
        if (c == F_SUM) { sum(v); return; }
        set_int(v, sound_call(Sound_QBeat, 0, 0, 0, 0));        /* BEAT */
        return;
    case T_ESCST:
        c = *pc++;
        if (c == S_TINT) {
            u32 r[11];
            need('('); r[0] = (u32)expr_int(); need(','); r[1] = (u32)expr_int(); need(')');
                fail(swi(OS_ReadPoint, r));
            set_int(v, r[4] ? -1 : (int)r[3]);
            return;
        }
        set_int(v, c == S_BEATS ? sound_call(Sound_QBeat, -1, 0, 0, 0)
                                : sound_call(Sound_QTempo, 0, 0, 0, 0));
        return;
    }
    pc--;
    syntax();
}

COLD int sound_call(int number, int r0, int r1, int r2, int r3)
{
    u32 r[11] = { (u32)r0, (u32)r1, (u32)r2, (u32)r3 };
    fail(swi((u32)number, r));
    return (int)r[0];
}

/* ---- operators ---- */

static int both_int(const val *a, const val *b) { return a->t == V_INT && b->t == V_INT; }

static void join(val *a, const val *b)
{
    char *t;
    int n;
    need_str(b);
    n = a->u.s.len + b->u.s.len;
    if (n > 255) error(19, "String too long");
    t = temp(n);
    mem_copy(t, a->u.s.p, (u32)a->u.s.len);
    mem_copy(t + a->u.s.len, b->u.s.p, (u32)b->u.s.len);
    set_str(a, t, n);
}

/* a = a op b for two single values */
void operate(val *a, int op, const val *b)
{
    int x, y, r;
    switch (op) {
    case '+':
        if (a->t == V_STR) { join(a, b); return; }
        if (both_int(a, b)) {
            x = a->u.i; y = b->u.i; r = (int)((u32)x + (u32)y);
            if (((x ^ r) & (y ^ r)) >= 0) { a->u.i = r; return; }
        }
        set_fp(a, fp_add(to_fp(a), to_fp(b)));
        return;
    case '-':
        if (both_int(a, b)) {
            x = a->u.i; y = b->u.i; r = (int)((u32)x - (u32)y);
            if (((x ^ y) & (x ^ r)) >= 0) { a->u.i = r; return; }
        }
        set_fp(a, fp_sub(to_fp(a), to_fp(b)));
        return;
    case '*':
        if (both_int(a, b)) {
            x = a->u.i; y = b->u.i;
            if (x < 32768 && x >= -32768 && y < 32768 && y >= -32768) { a->u.i = x * y; return; }
            {
                fp p = fp_mul(fp_int(x), fp_int(y));
                if (fp_fits(p)) a->u.i = (int)((u32)x * (u32)y);
                else set_fp(a, p);
                return;
            }
        }
        set_fp(a, fp_mul(to_fp(a), to_fp(b)));
        return;
    case '/': set_fp(a, fp_div(to_fp(a), to_fp(b))); return;
    case '^': set_fp(a, fp_pow(to_fp(a), to_fp(b))); return;
    case T_DIV: case T_MOD:
        x = to_int(a); y = to_int(b);
        if (y == 0) error(18, "Division by zero");
        set_int(a, op == T_DIV ? x / y : x % y);
        return;
    }
}

static int kind_size(int k) { return k == L_INTS ? 4 : k == L_FPS ? 5 : 8; }

void array_get(const array *a, int et, int i, val *v)
{
    lval l;
    l.k = et - L_INTS + L_INT;
    l.a = ARRAY_DATA(a) + i * kind_size(et);
    load(&l, v);
}

/* How tightly the operator c binds, or 0 if it is none. */
static const u8 binding[128] = {
    ['^'] = 6, ['*'] = 5, ['/'] = 5, ['+'] = 4, ['-'] = 4,
    ['='] = 3, ['<'] = 3, ['>'] = 3
};
static inline int binds(int c)
{
    if (c < 128) return binding[c];
    if (c > T_OR) return 0;
    return c == T_DIV || c == T_MOD ? 5 : c == T_AND ? 2 : c == T_OR || c == T_EOR ? 1 : 0;
}

static void binary(val *v, int least);

/* v op what follows, for = < > and the shifts; after the first character */
static void compare(val *v, int c)
{
    val w;
    int d = *pc, r;
    if (c != '=' && d == c) {           /* << >> >>> */
        pc++;
        if (c == '>' && *pc == '>') { pc++; c = 'u'; }
        binary(&w, 4);
        d = to_int(&w);
        r = to_int(v);
        if (c == '<') r = d > 31 || d < 0 ? 0 : (int)((u32)r << d);
        else if (c == '>') r = r >> (d > 31 || d < 0 ? 31 : d);
        else r = d > 31 || d < 0 ? 0 : (int)((u32)r >> d);
        set_int(v, r);
        return;
    }
    r = c == '=' ? 2 : c == '<' ? 1 : 4;        /* less, equal, more */
    if (c != '=' && d == '=') { r |= 2; pc++; }
    if (c == '<' && d == '>') { r |= 4; pc++; }
    if (c == '=' && (d == '<' || d == '>')) { r |= d == '<' ? 1 : 4; pc++; }
    binary(&w, 4);
    if (v->t == V_STR) {
        int n;
        need_str(&w);
        n = v->u.s.len < w.u.s.len ? v->u.s.len : w.u.s.len;
        d = mem_cmp(v->u.s.p, w.u.s.p, (u32)n);
        if (d == 0) d = v->u.s.len - w.u.s.len;
    } else if (both_int(v, &w)) {
        d = v->u.i < w.u.i ? -1 : v->u.i > w.u.i;
    } else {
        d = fp_cmp(to_fp(v), to_fp(&w));
    }
    set_int(v, r & (d < 0 ? 1 : d == 0 ? 2 : 4) ? -1 : 0);
}

/* An expression of operators that bind at least so tightly. */
static void binary(val *v, int least)
{
    val w;
    int c, b, compared = 0;
    c = spaces();
    b = pc[1];
    if (c >= 'A' && c <= 'Z' && b == '%' && pc[2] != '(' && pc[2] != '!' && pc[2] != '?') {
        set_int(v, vint[c - '@']);      /* the most usual ones, quickly */
        pc += 2;
    } else if (c >= '0' && c <= '9' && b != '.' && (b < '0' || (b > '9' && b != 'E'))) {
        set_int(v, c - '0');
        pc++;
    } else {
        factor(v);
    }
    for (;;) {
        c = spaces();
        b = binds(c);
        if (b == 0 || b < least) return;
        if (compared && c == '=') return;       /* IF a$="" ="none" */
        if (v->t == V_ARRAY && b > 3) return;   /* the assignment deals with it */
        pc++;
        if (b == 3) { compared = c == '=' || *pc != c; compare(v, c); continue; }
        binary(&w, b + 1);
        if (b > 3) {
            if (w.t == V_ARRAY && b == 5) error(6, "Type mismatch between arrays");
            if (c == '-' && v->t == V_STR) error(6, "Type mismatch: number needed");
            operate(v, c, &w);
        } else {
            int x = to_int(v), y = to_int(&w);
            set_int(v, c == T_AND ? x & y : c == T_OR ? x | y : x ^ y);
        }
    }
}

void expr(val *v) { binary(v, 1); }

int expr_int(void)
{
    val v;
    expr(&v);
    return to_int(&v);
}

void expr_str(val *v)
{
    expr(v);
    need_str(v);
}

char *expr_name(void)
{
    val v;
    expr_str(&v);
    v.u.s.p[v.u.s.len] = 0;             /* temp has room for it */
    return v.u.s.p;
}

void factor_only(val *v) { factor(v); }

/* A variable for a new array, or its name's place for DIM. */
int array_name(lval *l) { return variable(l, 2); }
int any_variable(lval *l) { return variable(l, 1); }
