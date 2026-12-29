/* SPDX-License-Identifier: Apache-2.0
 * clibtext.c - the Shared C Library: string.h, ctype.h, stdlib.h, signal.h
 * and locale.h.
 */
#include "clib.h"

/* ---- string.h ---- */

void *c_memcpy(void *to, const void *from, u32 n) { return mem_copy(to, from, n); }
void *c_memmove(void *to, const void *from, u32 n) { return mem_copy(to, from, n); }
int   c_memcmp(const void *a, const void *b, u32 n) { return mem_cmp(a, b, n); }
void *c_memset(void *to, int c, u32 n) { mem_set(to, c, n); return to; }
void  c_memset_words(u32 *to, u32 w, u32 n) { for (; n >= 4; n -= 4) *to++ = w; }
u32   c_strlen(const char *s) { return str_len(s); }

char *c_strcpy(char *to, const char *from)
{
    char *t = to;
    while ((*t++ = *from++)) ;
    return to;
}
char *c_strncpy(char *to, const char *from, u32 n)
{
    char *t = to;
    while (n && *from) { *t++ = *from++; n--; }
    while (n) { *t++ = 0; n--; }
    return to;
}
char *c_strcat(char *to, const char *from)
{
    c_strcpy(to + str_len(to), from);
    return to;
}
char *c_strncat(char *to, const char *from, u32 n)
{
    char *t = to + str_len(to);
    while (n && *from) { *t++ = *from++; n--; }
    *t = 0;
    return to;
}
int c_strcmp(const char *a, const char *b)
{
    while (*a && *a == *b) { a++; b++; }
    return *(const u8 *)a - *(const u8 *)b;
}
int c_strncmp(const char *a, const char *b, u32 n)
{
    while (n && *a && *a == *b) { a++; b++; n--; }
    return n ? *(const u8 *)a - *(const u8 *)b : 0;
}
void *c_memchr(const u8 *s, int c, u32 n)
{
    for (; n; n--, s++) if (*s == (u8)c) return (void *)s;
    return 0;
}
char *c_strchr(const char *s, int c)
{
    for (;; s++) {
        if (*s == (char)c) return (char *)s;
        if (!*s) return 0;
    }
}
char *c_strrchr(const char *s, int c)
{
    const char *found = 0;
    for (;; s++) {
        if (*s == (char)c) found = s;
        if (!*s) return (char *)found;
    }
}
static u32 span(const char *s, const char *set, int in)
{
    u32 n;
    for (n = 0; s[n]; n++) if ((c_strchr(set, s[n]) != 0) != in) break;
    return n;
}
u32 c_strspn(const char *s, const char *set) { return span(s, set, 1); }
u32 c_strcspn(const char *s, const char *set) { return span(s, set, 0); }
char *c_strpbrk(const char *s, const char *set)
{
    s += span(s, set, 0);
    return *s ? (char *)s : 0;
}
char *c_strstr(const char *s, const char *what)
{
    u32 n = str_len(what);
    if (!n) return (char *)s;
    for (; *s; s++) if (*s == *what && !c_strncmp(s, what, n)) return (char *)s;
    return 0;
}
char *c_strtok(char *s, const char *set)
{
    struct lib *l = LIB;
    if (!s) s = l->token;
    if (!s) return 0;
    s += span(s, set, 1);
    if (!*s) { l->token = 0; return 0; }
    l->token = s + span(s, set, 0);
    if (*l->token) *l->token++ = 0;
    else l->token = 0;
    return s;
}
u32 c_strxfrm(char *to, const char *from, u32 n)
{
    u32 length = str_len(from);
    if (n) c_strncpy(to, from, n);
    return length;
}
char *c_strerror(int n)
{
    static const char *const text[] = { "No error (errno = 0)", "EDOM - function argument out of range",
        "ERANGE - function result not representable", "ESIGNUM - illegal signal number to signal() or raise()" };
    struct kern *k = K;
    char *to = k->lib->error_text;
    if ((u32)n < 4) return (char *)text[n];
    if (k->have_error) return k->last.text;
    c_strcpy(to, "Error ");
    to += 6;
    if (n < 0) { *to++ = '-'; n = -n; }
    {
        char digits[12];
        int i = 0;
        u32 u = n;
        do { digits[i++] = (char)('0' + u % 10); u /= 10; } while (u);
        while (i) *to++ = digits[--i];
        *to = 0;
    }
    return k->lib->error_text;
}

/* ---- ctype.h ---- */

void c_ctype_make(void)
{
    u8 *t = LIB->ctype;
    int c;
    for (c = 0; c < 256; c++) {
        int a = 0;
        if (c < 32 || c == 127) a = C_CNTRL;
        if (c >= 9 && c <= 13) a |= C_SPACE;
        if (c == ' ') a = C_SPACE | C_BLANK;
        if (c > 32 && c < 127) {
            if (c >= '0' && c <= '9') a = C_DIGIT;
            else if (c >= 'A' && c <= 'Z') a = C_UPPER | (c <= 'F' ? C_HEX : 0);
            else if (c >= 'a' && c <= 'z') a = C_LOWER | (c <= 'f' ? C_HEX : 0);
            else a = C_PUNCT;
        }
        t[c] = (u8)a;
    }
}
int c_isalnum(int c)  { return IS(c, C_LOWER | C_UPPER | C_DIGIT); }
int c_isalpha(int c)  { return IS(c, C_LOWER | C_UPPER); }
int c_iscntrl(int c)  { return IS(c, C_CNTRL); }
int c_isdigit(int c)  { return IS(c, C_DIGIT); }
int c_isgraph(int c)  { return IS(c, C_LOWER | C_UPPER | C_DIGIT | C_PUNCT); }
int c_islower(int c)  { return IS(c, C_LOWER); }
int c_isprint(int c)  { return IS(c, C_LOWER | C_UPPER | C_DIGIT | C_PUNCT | C_BLANK); }
int c_ispunct(int c)  { return IS(c, C_PUNCT); }
int c_isspace(int c)  { return IS(c, C_SPACE); }
int c_isupper(int c)  { return IS(c, C_UPPER); }
int c_isxdigit(int c) { return IS(c, C_DIGIT | C_HEX); }
int c_tolower(int c)  { return IS(c, C_UPPER) ? c + 32 : c; }
int c_toupper(int c)  { return IS(c, C_LOWER) ? c - 32 : c; }

/* ---- numbers ---- */

static u32 whole(const char *s, char **end, int base, int with_sign)
{
    const char *at = s;
    u32 n = 0, limit;
    int minus = 0, any = 0, over = 0;
    while (IS(*at, C_SPACE)) at++;
    if (*at == '+' || *at == '-') minus = *at++ == '-';
    if ((base == 0 || base == 16) && at[0] == '0' && (at[1] | 32) == 'x' && c_isxdigit(at[2])) {
        at += 2;
        base = 16;
    } else if (base == 0)
        base = *at == '0' ? 8 : 10;
    limit = 0xFFFFFFFFu / (u32)base;
    for (;; at++) {
        int d = *at;
        if (d >= '0' && d <= '9') d -= '0';
        else if ((d | 32) >= 'a' && (d | 32) <= 'z') d = (d | 32) - 'a' + 10;
        else break;
        if (d >= base) break;
        any = 1;
        if (n > limit || n * (u32)base > 0xFFFFFFFFu - (u32)d) over = 1;
        n = n * (u32)base + (u32)d;
    }
    if (end) *end = (char *)(any ? at : s);
    if (with_sign && n > 0x7FFFFFFFu + (u32)minus) over = 1;
    if (over) {
        errno = ERANGE;
        return with_sign ? 0x7FFFFFFFu + (u32)minus : 0xFFFFFFFFu;
    }
    return minus ? -n : n;
}
int c_strtol(const char *s, char **end, int base) { return (int)whole(s, end, base, 1); }
u32 c_strtoul(const char *s, char **end, int base) { return whole(s, end, base, 0); }
int c_atoi(const char *s)
{
    int was = errno, n = c_strtol(s, 0, 10);
    errno = was;
    return n;
}
int c_abs(int n) { return n < 0 ? -n : n; }
struct quotient { int quot, rem; };
struct quotient c_div(int a, int b)             /* in memory, at the hidden r0 */
{
    struct quotient q;
    if (!b) k_raise_error((oserror *)&ck_div0);
    q.quot = a / b;
    q.rem = a - q.quot * b;
    return q;
}
int c_rand(void)
{
    u32 s = LIB->seed * 1103515245u + 12345u;
    LIB->seed = s;
    return (int)((s >> 16 & 0x7FFF) | (s << 13 & 0x7FFF8000 & 0x7FFFFFFF));
}
void c_srand(u32 seed) { LIB->seed = seed; }

/* ---- searching and sorting ---- */

typedef int (*order)(const void *, const void *);
#define ORDER(f, a, b) ((int)ck_call((u32)(f), (u32)(a), (u32)(b), 0))

void *c_bsearch(const void *key, const u8 *base, u32 n, u32 size, order f)
{
    while (n) {
        const u8 *mid = base + (n >> 1) * size;
        int c = ORDER(f, key, mid);
        if (c == 0) return (void *)mid;
        if (c > 0) { base = mid + size; n--; }
        n >>= 1;
    }
    return 0;
}
static void swap(u8 *a, u8 *b, u32 size)
{
    if (!(((u32)a | (u32)b | size) & 3))
        for (; size; size -= 4, a += 4, b += 4) {
            u32 t = *(u32 *)a;
            *(u32 *)a = *(u32 *)b;
            *(u32 *)b = t;
        }
    else
        for (; size; size--) { u8 t = *a; *a++ = *b; *b++ = t; }
}
/* A heap sort: it needs no more stack for many elements than for few. */
void c_qsort(u8 *base, u32 n, u32 size, order f)
{
    u32 start = n >> 1, end = n;
    if (n < 2 || !size) return;
    if (n <= 8) {
        u8 *a, *b, *top = base + n * size;
        for (a = base + size; a < top; a += size)
            for (b = a; b > base && ORDER(f, b - size, b) > 0; b -= size) swap(b - size, b, size);
        return;
    }
    for (;;) {
        u32 at, child;
        if (start) start--;
        else {
            if (--end == 0) return;
            swap(base, base + end * size, size);
        }
        for (at = start; (child = 2 * at + 1) < end; at = child) {
            u8 *c = base + child * size;
            if (child + 1 < end && ORDER(f, c, c + size) < 0) { child++; c += size; }
            if (ORDER(f, base + at * size, c) >= 0) break;
            swap(base + at * size, c, size);
        }
    }
}

/* ---- memory: a block is its size and then the data, both at 8 n ---- */

#define HEAD 8
static u8 *more(struct kern *k, u32 size)
{
    void *p;
    u32 got = k_alloc(size / 4, &p) * 4;
    (void)k;
    if (!got) return 0;
    if (got < 16) return 0;
    *(u32 *)p = got;
    c_free((u8 *)p + HEAD);
    return p;
}
void *c_malloc(u32 n)
{
    struct kern *k = K;
    struct free **at, *f;
    u32 size = (n + HEAD + 7) & ~7u;
    if (n > 0x7FFFFFF0) return 0;
    if (size < 16) size = 16;
    if (k->module) {
        u32 r[10] = { 6, 0, 0, n };
        return !n || ck_swi(OS_Module, r, r, 0) ? 0 : (void *)r[2];
    }
    for (;;) {
        for (at = &k->free; (f = *at); at = &f->next) if (f->size >= size) break;
        if (f) break;
        /* the new memory is often behind the last free block */
        if (!more(k, size)) return 0;
        for (f = k->free; f && f->size < size; f = f->next) ;
        if (!f && k->brk == k->heap_end && !k->extend) return 0;
    }
    if (f->size >= size + 16) {         /* the rest stays */
        struct free *rest = (struct free *)((u8 *)f + size);
        rest->size = f->size - size;
        rest->next = f->next;
        *at = rest;
        f->size = size;
    } else
        *at = f->next;
    return (u8 *)f + HEAD;
}
void c_free(void *p)
{
    struct kern *k = K;
    struct free *b, *before = 0, *f;
    if (!p) return;
    if (k->module) {
        u32 r[10] = { 7, 0, (u32)p };
        ck_swi(OS_Module, r, r, 0);
        return;
    }
    b = (struct free *)((u8 *)p - HEAD);
    for (f = k->free; f && f < b; f = f->next) before = f;
    if (f && (u8 *)b + b->size == (u8 *)f) { b->size += f->size; b->next = f->next; }
    else b->next = f;
    if (before && (u8 *)before + before->size == (u8 *)b) {
        before->size += b->size;
        before->next = b->next;
    } else if (before) before->next = b;
    else k->free = b;
}
void *c_calloc(u32 n, u32 size)
{
    void *p;
    if (size && n > 0x7FFFFFF0 / size) return 0;
    p = c_malloc(n * size);
    if (p) mem_set(p, 0, n * size);
    return p;
}
void *c_realloc(void *p, u32 n)
{
    void *q;
    u32 old;
    if (!p) return c_malloc(n);
    if (!n) { c_free(p); return 0; }
    if (K->module) old = ((u32 *)p)[-1] - 4;    /* size of a block in the RMA */
    else {
        old = ((u32 *)p)[-2] - HEAD;
        if (n <= old && old - n < 64) return p;
    }
    q = c_malloc(n);
    if (!q) return 0;
    mem_copy(q, p, old < n ? old : n);
    c_free(p);
    return q;
}

/* ---- the end ---- */

int c_atexit(void (*f)(void))
{
    struct lib *l = LIB;
    if (l->exits == 33) return 1;
    l->at_exit[l->exits++] = f;
    return 0;
}
void c_finalise(void)
{
    struct lib *l = LIB;
    while (l->exits) ck_call((u32)l->at_exit[--l->exits], 0, 0, 0);
    c_io_end();
}
void c_exit(int code)
{
    c_finalise();
    K->code = code;
    kn_exit();
}
void c_abort(void)
{
    c_raise(SIGABRT);
    c_exit(1);
}
void c___assert(const char *what, const char *file, int line)
{
    FILE *f = &LIB->file[2];
    char digits[12];
    c_fputs("*** assertion failed: ", f);
    c_fputs(what, f);
    c_fputs(", file ", f);
    c_fputs(file, f);
    c_fputs(", line ", f);
    {
        int i = 11;
        u32 u = line;
        digits[i] = 0;
        do { digits[--i] = (char)('0' + u % 10); u /= 10; } while (u);
        c_fputs(digits + i, f);
    }
    c_fputc('\n', f);
    c_abort();
}
char *c_getenv(const char *name)
{
    char *to = LIB->number;
    return k_getenv(name, to, sizeof LIB->number) ? 0 : to;
}
int c_system(char *s)
{
    int chain = 0, r;
    if (!s) return 1;
    if (!c_strncmp(s, "CHAIN:", 6) || !c_strncmp(s, "chain:", 6)) { chain = 1; s += 6; }
    else if (!c_strncmp(s, "CALL:", 5) || !c_strncmp(s, "call:", 5)) s += 5;
    c_fflush(0);
    if (chain) c_finalise();
    r = kn_system(s, chain);
    return r;
}

/* ---- signal.h ---- */

typedef void (*handler)(int);
#define IGNORE   (LIB->vector + 125)    /* what the names of signal.h are */
#define NOT_OK   (LIB->vector + 126)
#define DEFAULT  (LIB->vector + 127)

handler c_signal(int n, handler f)
{
    struct lib *l = LIB;
    handler old;
    if (n < 1 || n > 10) { errno = ESIGNUM; return (handler)NOT_OK; }
    old = l->handler[n];
    l->handler[n] = f;
    return old ? old : (handler)DEFAULT;
}
/* -> 0; if nothing is to be done about it the program ends. */
int c_raise(int n)
{
    struct lib *l = LIB;
    handler f;
    static const char *const text[] = { 0, "Abnormal termination (abort() function)",
        "Arithmetic error", "Illegal instruction", "Escape", "Illegal address (e.g. wild pointer)",
        "Termination request", "Stack overflow", "User-defined signal 1", "User-defined signal 2" };
    oserror e;
    if (n < 1 || n > 10) { errno = ESIGNUM; return ESIGNUM; }
    f = l->handler[n];
    if (f == (handler)IGNORE) return 0;
    if (f && f != (handler)DEFAULT) {
        l->handler[n] = 0;
        ck_call((u32)f, n, 0, 0);
        return 0;
    }
    if (n == SIGABRT || n == SIGTERM) {
        if (n == SIGABRT) { c_fputs(text[1], l->file + 2); c_fputc('\n', l->file + 2); }
        c_exit(1);
    }
    if (n == SIGOSERROR || (K->trapped && K->have_error)) kn_unhandled(&K->last);
    e.number = n == SIGINT ? 17 : 0x80E610 + (u32)n;
    c_strcpy(e.text, text[n]);
    kn_unhandled(&e);
}
void c_trap(int code, u32 *regs)        /* of a language: errors come another way */
{
    (void)code; (void)regs;
}
int c_event(int code, u32 *regs) { (void)code; (void)regs; return 0; }

void c__backtrace(int why, int *where, u32 *b)
{
    FILE *f = &LIB->file[2];
    (void)why; (void)where;
    c_fputs("\nPostmortem requested\n", f);
    while (k_unwind(b, 0) > 0) {
        const char *name = k_procname(b[8]);
        c_fputs("  in function ", f);
        c_fputs(name ? name : "?", f);
        c_fputc('\n', f);
    }
    c_exit(1);
}

/* The checks of the compiler's -zr option. */
static void check(u32 p, u32 size, int write)
{
    static const struct { u32 number; char text[16]; } bad[] = { { 0x80800E90, "Illegal read" }, { 0x80800E91, "Illegal write" } };
    if (p < 0x8000 || p >= 0x04000000 || p & (size - 1)) k_raise_error((oserror *)&bad[write]);
}
u32 c__rd1chk(u32 p) { check(p, 1, 0); return p; }
u32 c__rd2chk(u32 p) { check(p, 2, 0); return p; }
u32 c__rd4chk(u32 p) { check(p, 4, 0); return p; }
u32 c__wr1chk(u32 p) { check(p, 1, 1); return p; }
u32 c__wr2chk(u32 p) { check(p, 2, 1); return p; }
u32 c__wr4chk(u32 p) { check(p, 4, 1); return p; }

/* ---- locale.h, and characters of several bytes: there are none ---- */

char *c_setlocale(int what, const char *name)
{
    (void)what;
    if (!name || !*name || (name[0] == 'C' && !name[1])) return "C";
    return 0;
}
/* struct lconv: 10 strings and 8 characters */
void *c_localeconv(void)
{
    struct lib *l = LIB;
    int i;
    l->conv[0] = (u32)".";
    for (i = 1; i < 10; i++) l->conv[i] = (u32)"";
    l->conv[10] = l->conv[11] = 0xFFFFFFFFu;
    return l->conv;
}
int c_mbtowc(int *to, const char *s, u32 n)
{
    if (!s) return 0;
    if (!n) return -1;
    if (to) *to = (u8)*s;
    return *s != 0;
}
int c_mblen(const char *s, u32 n) { return c_mbtowc(0, s, n); }
int c_wctomb(char *s, int c)
{
    if (!s) return 0;
    *s = (char)c;
    return 1;
}
u32 c_mbstowcs(int *to, const u8 *s, u32 n)
{
    u32 i;
    for (i = 0; i < n; i++) if (!(to[i] = s[i])) break;
    return i;
}
u32 c_wcstombs(char *to, const int *s, u32 n)
{
    u32 i;
    for (i = 0; i < n; i++) if (!(to[i] = (char)s[i])) break;
    return i;
}

const char *c__clib_version(void) { return "Shared C Library vsn 3.75 [synthrom200]\n"; }

void c__clib_initialise(void)
{
    struct lib *l = LIB;
    u32 r[10] = { 0 };
    c_ctype_make();
    l->seed = 1;
    kn_os(OS_ReadMonotonicTime, r);
    l->start = r[0];
    c_io_start();
}
