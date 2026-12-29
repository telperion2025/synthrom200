/* SPDX-License-Identifier: Apache-2.0
 * basic.c - the BASIC interpreter: statements, procedures, errors, the
 * prompt and its commands.  See basic.h.
 */
#include "basic.h"
#include "basic2.h"

/* What is not done often, or takes long anyway, is made small. */

/* ---- workspace ---- */
int      vint[27];
u8      *page, *top, *lomem, *himem, *heap, *limit;
int      guess;
int      opt;
u32      count, width;
char     line[256], text[256];
static u8 typed[264];                   /* the line at the prompt, as tokens */
volatile u8 escape __attribute__((aligned(4)));
var     *names[NHASH];
char    *freed[64];
u8      *ttop;                          /* end of the temporary texts */
u32      seed[2], time0;
int      erl, err;

static u8 *ctop;                        /* end of the frames */
static u8 *memory_end;
static const u8 *data;                  /* for READ, or 0 */
static int listo, quit_after, trace;
static u8 *libraries;                   /* {next, program} */
u32 library_list(void) { return (u32)libraries; }

/* Things to be undone or gone back to, from LIMIT up; the last is ftop. */
enum { FR_PROC, FR_GOSUB, FR_FOR, FR_REPEAT, FR_WHILE, FR_LOCAL, FR_ERROR, FR_DATA };
typedef struct frame { struct frame *prev; int type; } frame;
typedef struct { frame f; const u8 *pc; } fr_loop;     /* also GOSUB and DATA */
typedef struct { frame f; const u8 *pc; lval l; int end, step; fp fend, fstep; } fr_for;
typedef struct { frame f; lval l; u32 old[2]; } fr_local;
typedef struct { const u8 *pc; u32 *context; u8 *ctop; frame *ftop; } handler;
typedef struct { frame f; handler h; } fr_error;
static frame *ftop;
static handler on_error;                /* pc = 0: none */

static u32 *context;                    /* of the innermost run() */
static jump base;                       /* the prompt */
static int returning;                   /* a FN or PROC ends */
static val result;                      /* of the FN */

typedef struct proc { struct proc *next; const u8 *name, *body; int len, kind; } proc;
static proc *procs;

/* ---- output ---- */

u8 *sink;
void put(int c)
{
    if (sink) {
        if (sink == limit) error(0, "No room");
        if (c != 13) *sink++ = (u8)c;
        return;
    }
    os(OS_WriteC, (u32)c, 0, 0, 0);
}

static void print(int c)                /* and count */
{
    if (width && count >= width) { put(13); put(10); count = 0; }
    put(c);
    count++;
}

static void vdu(int n, const u8 *p)
{
    while (n--) put(*p++);
}

void newline(void)
{
    put(10); put(13);
    count = 0;
}

void put_text(const char *s)
{
    while (*s) put(*s++);
}

void put_int(int n)
{
    val v;
    char t[16];
    int i, k;
    v.t = V_INT; v.u.i = n;
    k = number_text(&v, t, 0);
    for (i = 0; i < k; i++) put(t[i]);
}

/* ---- errors ---- */

static int line_of(const u8 *p)
{
    const u8 *l = page;
    if (p < page || p >= top) return 0;
    while (l[1] != 0xFF) {
        if (p < l + l[3]) return l[1] << 8 | l[2];
        l += l[3];
    }
    return 0;
}

static void unwind(frame *to);

static const u8 *here;                  /* the statement */

static void raise(int number) __attribute__((noreturn));
static COLD void raise(int number)
{
    err = number;
    erl = line_of(pc > page ? pc - 1 : pc);     /* pc may be after a statement */
    if (!erl) erl = line_of(here);      /* pc may be in the text of an EVAL */
    if (!on_error.pc)
        jump_to(base, 1);
    jump_to(on_error.context, 1);
}

void error(int number, const char *what)
{
    u32 n = str_len(what);
    mem_copy(text, what, n + 1);
    raise(number);
}

void fail(const oserror *e)
{
    int i;
    if (!e) return;
    for (i = 0; i < 250 && e->text[i]; i++) text[i] = e->text[i];
    text[i] = 0;
    if (e->number == 17) escape = 0;            /* that was this one */
    raise((int)e->number);
}

void syntax(void)
{
    error(16, "Syntax error");
}

/* The kernel comes here for errors that no SWI gave back, with the buffer
 * {pc, number, text}. */
u32 error_buffer[65];
u8 *error_stack;

void outer_error(void)
{
    pc = here;
    fail((const oserror *)(error_buffer + 1));
    error(0, "Error");
}

void check_escape(void)
{
    if (escape) {
        escape = 0;
        os(OS_Byte, 126, 0, 0, 0);
        error(17, "Escape");
    }
}

/* ---- the kernel ---- */

static void command(const char *s)
{
    u32 r[11];
    r[0] = (u32)s;
    fail(swi(OS_CLI, r));
}

int os_var(int n)
{
    int v[4];
    v[0] = n; v[1] = -1;
    os(OS_ReadVduVariables, (u32)v, (u32)(v + 2), 0, 0);
    return v[2];
}

int mode_now(void)
{
    u32 r[11];
    r[0] = 135;
    fail(swi(OS_Byte, r));
    return (int)r[2] & 255;
}

static void plot(int k, int x, int y)
{
    u32 r[11];
    r[0] = (u32)k; r[1] = (u32)x; r[2] = (u32)y;
    fail(swi(OS_Plot, r));
}

/* ---- memory ---- */

static void set_limit(void)             /* some is for the stack */
{
    int free = (int)((u32)(himem - heap) / 6);
    if (free < 3072) free = 3072;
    limit = (u8 *)(((u32)himem - (u32)free) & ~3u);
    if (limit < heap) limit = heap;
    ctop = ttop = limit;
    ftop = 0;
}

static void clear(void)
{
    int free;
    mem_set(names, 0, sizeof names);
    mem_set(freed, 0, sizeof freed);
    heap = (u8 *)(((u32)lomem + 3) & ~3u);
    free = himem - heap;
    if (free < 4096) {
        lomem = top;
        if (himem - top < 4096) himem = memory_end;
        heap = (u8 *)(((u32)lomem + 3) & ~3u);
        free = himem - heap;
    }
    set_limit();
    procs = 0;
    libraries = 0;
    data = 0;
    on_error.pc = 0;
}

static void find_top(void)
{
    u8 *p = page;
    for (;;) {
        if (p[0] != 13 || p + 4 > memory_end) error(0, "Bad program");
        if (p[1] == 0xFF) break;
        if (p[3] < 4) error(0, "Bad program");
        p += p[3];
    }
    top = p + 2;
    lomem = top;
}

static void new_program(void)
{
    page[0] = 13; page[1] = 0xFF;
    find_top();
    clear();
}

/* ---- frames ---- */

static void *push(int type, int size)
{
    frame *f = (frame *)ttop;
    u8 here;
    if (ttop + size + 1024 > &here) error(0, "Too many nested structures");
    f->prev = ftop; f->type = type;
    ftop = f;
    ctop = ttop = (u8 *)f + size;
    return f;
}

static void pop(void)                   /* the last one, putting things back */
{
    frame *f = ftop;
    if (f->type == FR_LOCAL) {
        fr_local *l = (fr_local *)f;
        if (l->l.k == L_STR) { free_text(l->l.a); mem_copy(l->l.a, l->old, 8); }
        else if (l->l.k == L_FP) mem_copy(l->l.a, l->old, 5);
        else if (l->l.k == L_BYTE) *(u8 *)l->l.a = (u8)l->old[0];
        else mem_copy(l->l.a, l->old, 4);
    } else if (f->type == FR_ERROR) {
        on_error = ((fr_error *)f)->h;
    } else if (f->type == FR_DATA) {
        data = ((fr_loop *)f)->pc;
    }
    ftop = f->prev;
    ctop = ttop = (u8 *)f;
}

static void unwind(frame *to)
{
    while (ftop != to && ftop) pop();
}

/* The last frame of that type in this FN or PROC, after dropping what came
 * after it, or 0.  Only loops may be dropped. */
static frame *back_to(int type)
{
    frame *f = ftop;
    while (f && f->type != type && f->type != FR_PROC && f->type != FR_GOSUB) f = f->prev;
    if (!f || f->type != type) return 0;
    while (ftop != f) pop();
    return f;
}

static void localise(const lval *l)     /* keep it, and start with nothing */
{
    fr_local *f = push(FR_LOCAL, sizeof(fr_local));
    f->l = *l;
    switch (l->k) {
    case L_STR: mem_copy(f->old, l->a, 8); mem_set(l->a, 0, 8); break;
    case L_FP: case L_REAL: f->l.k = L_FP; mem_copy(f->old, l->a, 5); mem_set(l->a, 0, 5); break;
    case L_BYTE: f->old[0] = *(u8 *)l->a; *(u8 *)l->a = 0; break;
    default: mem_copy(f->old, l->a, 4); mem_set(l->a, 0, 4);
    }
}

/* ---- finding things in the program ---- */

static const u8 *find_line(int n)
{
    const u8 *l = page;
    while (l[1] != 0xFF) {
        int k = l[1] << 8 | l[2];
        if (k == n) return l;
        if (k > n) break;
        l += l[3];
    }
    return 0;
}

static void go(int n)                   /* to a line */
{
    const u8 *l = find_line(n);
    if (!l) error(41, "No such line");
    pc = l + 4;
}

static int line_number(void)            /* at pc: written or worked out */
{
    if (spaces() == T_LINENO) {
        int n = line_ref(pc + 1);
        pc += 4;
        return n;
    }
    return expr_int();
}

static void skip_line(void)
{
    while (*pc != 13) pc += skip_token(pc);
}

static int next_line(void)              /* from a 13: 0 = there is none */
{
    if (pc[1] == 0xFF) return 0;
    pc += 4;
    return 1;
}

static int last_token(const u8 *p)      /* of the line */
{
    int c = 0;
    while (*p != 13) {
        if (*p != ' ') c = *p == T_LINENO || *p == '"' ? 0 : *p;
        p += skip_token(p);
    }
    return c;
}

/* To after the ELSE or ENDIF of the block that has just started. */
static void skip_if(int stop_at_else)
{
    int depth = 0;
    for (;;) {
        skip_line();
        if (!next_line()) error(49, "Missing ENDIF");
        spaces();
        if (*pc == T_ENDIF) {
            pc++;
            if (depth-- == 0) return;
        } else if (*pc == T_BELSE && depth == 0 && stop_at_else) {
            pc++;
            return;
        }
        if (last_token(pc) == T_THEN) depth++;
    }
}

static void skip_case(void)             /* to after ENDCASE */
{
    int depth = 0;
    for (;;) {
        skip_line();
        if (!next_line()) error(47, "Missing ENDCASE");
        if (spaces() == T_ENDCASE) {
            pc++;
            if (depth-- == 0) return;
        }
        if (last_token(pc) == T_OF) depth++;
    }
}

static void do_case(void)
{
    val v, w;
    int depth = 0;
    u8 *mark;
    expr(&v);
    if (spaces() != T_OF) error(48, "OF missing from CASE statement");
    pc++;
    spaces();
    if (*pc != 13) error(48, "CASE..OF statement must be the last thing on a line");
    mark = ttop;
    for (;;) {
        if (!next_line()) error(47, "Missing ENDCASE");
        spaces();
        if (*pc == T_ENDCASE) {
            if (depth-- == 0) { pc++; return; }
        } else if (depth == 0 && *pc == T_OTHERWISE) {
            pc++;
            return;
        } else if (depth == 0 && *pc == T_WHEN) {
            pc++;
            do {
                int same;
                ttop = mark;
                expr(&w);
                if (v.t == V_STR || w.t == V_STR) {
                    if (v.t != w.t) error(6, "Type mismatch: number needed");
                    same = v.u.s.len == w.u.s.len &&
                           mem_cmp(v.u.s.p, w.u.s.p, (u32)v.u.s.len) == 0;
                } else if (v.t == V_INT && w.t == V_INT) {
                    same = v.u.i == w.u.i;
                } else {
                    same = fp_cmp(to_fp(&v), to_fp(&w)) == 0;
                }
                if (same) {             /* the rest of the list is skipped */
                    int brackets = 0;
                    for (;;) {
                        int c = *pc;
                        if (c == 13 || (c == ':' && !brackets)) break;
                        if (c == '(') brackets++;
                        if (c == ')') brackets--;
                        if (!brackets && c != ',' && c != ' ' && at_end()) break;
                        pc += skip_token(pc);
                    }
                    return;
                }
            } while (comma());
        }
        if (last_token(pc) == T_OF) depth++;
        skip_line();
    }
}

static void do_while(void)
{
    const u8 *start = pc;
    if (expr_int()) {
        fr_loop *f = push(FR_WHILE, sizeof(fr_loop));
        f->pc = start;
    } else {
        int depth = 1;
        while (depth) {
            if (*pc == 13) {
                if (!next_line()) error(46, "Missing ENDWHILE");
                continue;
            }
            if (*pc == T_ENDWHILE) depth--;
            else if (*pc == T_ESCST && pc[1] == S_WHILE) depth++;
            pc += skip_token(pc);
        }
    }
}

/* ---- procedures and functions ---- */

static COLD proc *search(const u8 *l, const u8 *name, int len, int kind)
{
    for (; l[1] != 0xFF; l += l[3]) {
        const u8 *p = l + 4;
        int n = 0;
        while (*p == ' ') p++;
        if (*p != T_DEF) continue;
        p++;
        while (*p == ' ') p++;
        if (*p != kind) continue;
        p++;
        while (n < len && p[n] == name[n]) n++;
        if (n == len && !name_char(p[n]) && p[n] != '@') {
            proc *r = claim(sizeof *r);
            r->next = procs; procs = r;
            r->name = p; r->body = p + n; r->len = len; r->kind = kind;
            return r;
        }
    }
    return 0;
}

static proc *find_proc(int kind)
{
    const u8 *name = pc;
    int len = 0;
    proc *p;
    u8 *l;
    while (name_char(name[len]) || name[len] == '@') len++;
    for (p = procs; p; p = p->next)
        if (p->len == len && p->kind == kind && mem_cmp(p->name, name, (u32)len) == 0) break;
    if (!p) p = search(page, name, len, kind);
    for (l = libraries; l && !p; l = *(u8 **)l) p = search(l + 4, name, len, kind);
    if (!p) error(29, "No such function/procedure");
    pc += len;
    return p;
}

static void run(void);

struct param { struct param *next; lval to, from; val v; int back; };

void call_proc(int kind, val *v)
{
    proc *p = find_proc(kind);
    const u8 *def = p->body, *after;
    u8 *mark = ttop, *old_ctop = ctop;
    frame *here;
    struct param *first = 0, **last = &first, *a;
    if ((u8 *)&first - ttop < 1500) error(0, "No room for function/procedure call");
    while (*def == ' ') def++;
    if (*def == '(') {
        def++;
        if (spaces() != '(') error(31, "Incorrect number of arguments");
        pc++;
        for (;;) {
            const u8 *call;
            a = (struct param *)temp(sizeof *a);
            *last = a; last = &a->next; a->next = 0;
            a->back = 0;
            call = pc; pc = def;
            if (spaces() == T_RETURN) { a->back = 1; pc++; }
            {
                const u8 *s;            /* a whole array may be new */
                spaces();
                s = pc;
                while (name_char(*s)) s++;
                if (s > pc && (*s == '%' || *s == '$')) s++;
                if (s > pc && *s == '(') { array_name(&a->to); need(')'); }
                else if (!lvalue(&a->to, 1)) syntax();
            }
            def = pc; pc = call;
            if (a->back) {
                spaces();
                if (!lvalue(&a->from, 1)) syntax();
                if (a->to.k < L_INTS) load(&a->from, &a->v);
            } else {
                expr(&a->v);
            }
            if (a->to.k >= L_INTS) {
                if (a->back) load(&a->from, &a->v);
                if (a->v.t != V_ARRAY || a->v.et != a->to.k) error(6, "Type mismatch: array needed");
                a->back = 0;
            } else if ((a->to.k == L_STR || a->to.k == L_TEXT) != (a->v.t == V_STR)) {
                error(6, a->v.t == V_STR ? "Type mismatch: number needed"
                                         : "Type mismatch: string needed");
            }
            while (*def == ' ') def++;
            if (*def != ',') break;
            def++;
            if (!comma()) error(31, "Incorrect number of arguments");
        }
        if (*def == ')') def++;
        if (spaces() != ')') error(31, "Incorrect number of arguments");
        pc++;
    }
    after = pc;
    here = push(FR_PROC, sizeof(frame));
    for (a = first; a; a = a->next) localise(&a->to);
    for (a = first; a; a = a->next) {
        if (a->to.k >= L_INTS) *(array **)a->to.a = a->v.u.a;
        else store(&a->to, &a->v);
    }
    pc = def;
    result.t = -1;
    run();
    returning = 0;
    if (kind == T_FN && result.t < 0) error(7, "Not in a function");
    for (a = first; a; a = a->next)
        if (a->back) load(&a->to, &a->v);
    {
        val keep = result;
        unwind(here);
        ftop = here->prev;
        for (a = first; a; a = a->next)
            if (a->back) store(&a->from, &a->v);
        ttop = mark;
        ctop = old_ctop;
        if (kind == T_FN) {
            *v = keep;
            if (keep.t == V_STR) {
                char *t = (char *)mark; /* it is higher up: move it down */
                mem_copy(t, keep.u.s.p, (u32)keep.u.s.len);
                ttop = mark + ((keep.u.s.len + 4) & ~3);
                v->u.s.p = t;
            }
        }
    }
    pc = after;
}

/* ---- PRINT and INPUT ---- */

static void tab(void)
{
    int x = expr_int();
    if (comma()) {
        int y = expr_int();
        need(')');
        put(31); put(x); put(y);
        return;
    }
    need(')');
    if ((int)count > x) newline();
    while ((int)count < x) print(' ');
}

/* The ' TAB( and SPC that PRINT and INPUT have; 0: something else. */
static COLD int layout(void)
{
    int c = spaces();
    if (c == '\'') { pc++; newline(); return 1; }
    if (c == T_TAB) { pc++; tab(); return 1; }
    if (c == T_SPC) {
        val v;
        int n;
        pc++;
        factor_only(&v);
        n = to_int(&v);
        while (n-- > 0) print(' ');
        return 1;
    }
    return 0;
}

static void put_file(int h, int c)
{
    u32 r[11];
    r[0] = (u32)c; r[1] = (u32)h;
    fail(swi(OS_BPut, r));
}

static int get_file(int h)
{
    u32 r[11];
    r[1] = (u32)h;
    fail(swi(OS_BGet, r));
    if (r[10] & CARRY) error(223, "End of file");
    return (int)r[0] & 255;
}

/* A number goes to a file as &40 and 4 bytes, highest first, or &80 and 5 as
 * in memory; a text as 0, its length and its letters backwards. */
static void print_file(void)
{
    int h = expr_int(), i;
    val v;
    while (comma()) {
        expr(&v);
        if (v.t == V_INT) {
            put_file(h, 0x40);
            for (i = 24; i >= 0; i -= 8) put_file(h, (int)((u32)v.u.i >> i & 255));
        } else if (v.t == V_STR) {
            put_file(h, 0);
            put_file(h, v.u.s.len);
            for (i = v.u.s.len - 1; i >= 0; i--) put_file(h, (u8)v.u.s.p[i]);
        } else {
            u8 b[5];
            fp_put(b, to_fp(&v));
            put_file(h, 0x80);
            for (i = 0; i < 5; i++) put_file(h, b[i]);
        }
    }
}

static COLD void input_file(void)
{
    int h = expr_int(), i;
    while (comma()) {
        lval l;
        val v;
        int kind;
        if (!lvalue(&l, 1)) syntax();
        kind = get_file(h);
        if (kind == 0) {
            v.t = V_STR;
            v.u.s.len = get_file(h);
            v.u.s.p = temp(v.u.s.len);
            for (i = v.u.s.len - 1; i >= 0; i--) v.u.s.p[i] = (char)get_file(h);
        } else if (kind == 0x40) {
            u32 n = 0;
            for (i = 0; i < 4; i++) n = n << 8 | (u32)get_file(h);
            v.t = V_INT; v.u.i = (int)n;
        } else {
            u8 b[5];
            for (i = 0; i < 5; i++) b[i] = (u8)get_file(h);
            v.t = V_FP; v.u.f = fp_get(b);
        }
        store(&l, &v);
    }
}

static void do_print(void)
{
    int hex = 0, right = 1, more = 1;
    char t[48];
    val v;
    if (spaces() == '#') { pc++; print_file(); return; }
    while (!at_end()) {
        int c = *pc, i, n, field = vint[0] & 255;
        if (layout()) { more = 1; continue; }
        if (c == ';') { pc++; right = 0; hex = 0; more = 0; continue; }
        if (c == ',') {
            pc++; right = 1; hex = 0; more = 1;
            if (field) while (count % (u32)field) print(' ');
            continue;
        }
        if (c == '~') { pc++; hex = 1; continue; }
        more = 1;
        expr(&v);
        if (v.t == V_STR) {
            for (i = 0; i < v.u.s.len; i++) print(v.u.s.p[i]);
            continue;
        }
        if (v.t == V_ARRAY) error(6, "Type mismatch: number needed");
        if (hex) {
            u32 u = (u32)to_int(&v);
            int s = 28;
            while (s && !(u >> s)) s -= 4;
            for (n = 0; s >= 0; s -= 4) t[n++] = "0123456789ABCDEF"[u >> s & 15];
        } else {
            n = number_text(&v, t, vint[0]);
        }
        if (right) for (i = n; i < field; i++) print(' ');
        for (i = 0; i < n; i++) print(t[i]);
    }
    if (more || right) { if (more) newline(); }
}

static COLD int read_line(int max)
{
    u32 r[11];
    r[0] = (u32)line; r[1] = (u32)max; r[2] = 0; r[3] = 255;
    fail(swi(OS_ReadLine, r));
    if (r[10] & CARRY) { escape = 1; check_escape(); }
    line[r[1]] = 0;
    count = 0;
    return (int)r[1];
}

static COLD void do_input(int whole)
{
    const char *left = 0;               /* of what was typed */
    int question = 1;
    if (spaces() == '#') { pc++; input_file(); return; }
    if (spaces() == T_LINE) { pc++; whole = 1; }
    while (!at_end()) {
        lval l;
        val v;
        if (layout()) { left = 0; question = 0; continue; }
        if (*pc == ',' || *pc == ';') { pc++; question = 1; continue; }
        if (*pc == '"') {
            int i;
            expr(&v);
            for (i = 0; i < v.u.s.len; i++) print(v.u.s.p[i]);
            question = 0;
            left = 0;
            continue;
        }
        if (!lvalue(&l, 1)) syntax();
        if (!left || whole || !*left) {
            if (question) put('?');
            read_line(238);
            left = line;
        }
        question = 1;
        if (whole) {
            v.t = V_STR; v.u.s.p = line; v.u.s.len = (int)str_len(line);
            left = 0;
        } else {
            int n = 0;
            while (*left == ' ') left++;
            if (*left == '"') {
                char *t = temp(256);
                for (left++; *left && (*left != '"' || left[1] == '"'); left++) {
                    if (*left == '"') left++;
                    t[n++] = *left;
                }
                while (*left && *left != ',') left++;
                v.u.s.p = t;
            } else {
                v.u.s.p = (char *)left;
                while (left[n] && left[n] != ',') n++;
                left += n;
            }
            if (*left == ',') left++;
            v.t = V_STR; v.u.s.len = n;
        }
        if (l.k != L_STR && l.k != L_TEXT) {
            val w = v;
            number_of(w.u.s.p, w.u.s.len, &v);
        }
        store(&l, &v);
    }
}

/* ---- DATA ---- */

static void do_read(void)
{
    do {
        lval l;
        val v;
        const u8 *back, *s;
        if (!lvalue(&l, 1)) syntax();
        if (!data) data = page;
        /* data is at the start of a line, or at the comma or end after an item */
        s = data;
        if (*s != ',') {
            for (;;) {
                if (*s == 13) {
                    const u8 *p;
                    if (s[1] == 0xFF) error(42, "Out of data");
                    p = s + 4;
                    while (*p == ' ') p++;
                    if (*p == T_DATA) { s = p; break; }
                    s += s[3];
                    continue;
                }
                while (*s != 13) s++;
            }
        }
        s++;
        while (*s == ' ') s++;
        if (l.k == L_STR || l.k == L_TEXT) {
            int n = 0;
            char *t = temp(256);
            if (*s == '"') {
                for (s++; *s != 13 && (*s != '"' || s[1] == '"'); s++) {
                    if (*s == '"') s++;
                    t[n++] = (char)*s;
                }
                if (*s == '"') s++;
                while (*s != 13 && *s != ',') s++;
            } else {
                while (s[n] != 13 && s[n] != ',') { t[n] = (char)s[n]; n++; }
                s += n;
            }
            v.t = V_STR; v.u.s.p = t; v.u.s.len = n;
        } else {                        /* an expression, not yet in tokens */
            char *t = temp(256);
            u8 *u = (u8 *)temp(260);
            int n = 0, quote = 0;
            while (s[n] != 13 && (s[n] != ',' || quote)) {
                if (s[n] == '"') quote = !quote;
                t[n] = (char)s[n];
                n++;
            }
            t[n] = 0;
            s += n;
            n = tokenise_expression(t, u);
            u[n] = 0xFF;
            back = pc;
            pc = u;
            expr(&v);
            pc = back;
        }
        data = s;
        store(&l, &v);
    } while (comma());
}

int tokenise_expression(const char *s, u8 *to)
{
    char t[260];
    int n;
    t[0] = '=';                         /* so that no statement starts */
    n = (int)str_len(s);
    if (n > 250) n = 250;
    mem_copy(t + 1, s, (u32)n);
    t[n + 1] = 0;
    n = tokenise(t, to) - 1;
    mem_copy(to, to + 1, (u32)n);
    return n;
}

static COLD void do_restore(void)
{
    if (at_end()) { data = 0; return; }
    if (*pc == T_ERROR) {               /* what LOCAL ERROR kept */
        frame *f = back_to(FR_ERROR);
        pc++;
        if (!f) error(12, "ON ERROR LOCAL not kept");
        pop();
        return;
    }
    if (*pc == T_DATA || (*pc == T_LOCAL)) {
        frame *f = back_to(FR_DATA);
        pc++;
        if (f) pop();
        return;
    }
    if (*pc == '+') {                   /* the n-th line from the next one */
        int n;
        const u8 *p;
        pc++;
        n = expr_int();
        p = pc;
        while (*p != 13) p += skip_token(p);
        while (n-- > 0 && p[1] != 0xFF) p += p[3];
        data = p;
        return;
    }
    {
        int n = line_number();
        const u8 *l = find_line(n);
        if (!l) error(41, "No such line");
        data = l;
    }
}

/* ---- DIM and arrays ---- */

/* So much for the variables: some of what is for the stack, too, but only while
 * no loop, procedure or function is there. */
static COLD int room_for(u32 n)
{
    u8 here, *old = limit, *new = (u8 *)(((u32)heap + n + 67) & ~3u);
    if (n + 64 <= (u32)(limit - heap)) return 1;
    if (ctop != limit || n > (u32)(himem - heap) || new + 1700 > &here) return 0;
    new += (u32)(&here - new - 1700) / 4 * 3 & ~3u;    /* some for variables */
    ctop = ttop = limit = new;
    if (on_error.ctop == old) on_error.ctop = new;
    return 1;
}

static COLD void do_dim(void)
{
    do {
        lval l;
        const u8 *s;
        spaces();
        s = pc;
        while (name_char(*s)) s++;
        if (*s == '%' || *s == '$') s++;
        if (*s == '(') {
            int size[8], n = 0, total = 1, bytes, i;
            array *a;
            array_name(&l);
            if (*(array **)l.a) error(10, "Arrays cannot be redimensioned");
            do {
                i = expr_int();
                if (i < 0 || n == 8 || i > 0xFFFFFF) error(10, "Bad DIM statement");
                size[n++] = i + 1;
                total *= i + 1;
                if (total > 0xFFFFFF) error(11, "No room for this DIM");
            } while (comma());
            need(')');
            bytes = total * (l.k == L_INTS ? 4 : l.k == L_FPS ? 5 : 8);
            if (!room_for((u32)(8 + 4 * n + bytes))) error(11, "No room for this DIM");
            a = claim((u32)(16 + 4 * n + bytes));
            a = (array *)((int *)a + 2);
            DIMS(a) = n; TOTAL(a) = a->size[n + 1] = total; a->size[n] = 0;
            for (i = 0; i < n; i++) a->size[i] = size[i];
            mem_set(ARRAY_DATA(a), 0, (u32)bytes);
            *(array **)l.a = a;
        } else {                        /* bytes */
            val v;
            int n;
            u8 *p;
            if (!lvalue(&l, 1)) syntax();
            n = expr_int();
            if (n < -1) error(10, "Bad DIM statement");
            if (!room_for((u32)n + 1)) error(11, "No room for this DIM");
            p = claim((u32)n + 1);
            v.t = V_INT; v.u.i = (int)p;
            store(&l, &v);
        }
    } while (comma());
}

/* Whether the rest of the statement has a whole array in it. */
static int has_array(void)
{
    const u8 *s = pc;
    while (*s != 13 && *s != ':' && *s != T_ELSE) {
        if (*s == '(') {
            const u8 *t = s + 1;
            while (*t == ' ') t++;
            if (*t == ')') return 1;
        }
        s += skip_token(s);
    }
    return 0;
}

static void array_operand(val *v)       /* a() or something that is no array */
{
    if (spaces() == '(' || *pc == '-' || *pc >= 0x7F || (*pc >= '0' && *pc <= '9')
        || *pc == '"' || *pc == '&') {
        const u8 *s = pc;
        int c = *pc;
        if (c == '(') { pc++; expr(v); need(')'); return; }
        if (c == '-' || c >= 0x7F) { factor_only(v); return; }
        if (c == '"') { factor_only(v); return; }
        if (!number(&s, v)) syntax();
        pc = s;
        return;
    }
    factor_only(v);
}

static COLD void same_shape(const array *a, const val *v, int k)
{
    int i;
    const array *b = v->u.a;
    if ((v->et == L_STRS) != (k == L_STRS) || DIMS(a) != DIMS(b))
        error(6, "Type mismatch between arrays");
    for (i = 0; i < DIMS(a); i++)
        if (a->size[i] != b->size[i]) error(6, "Type mismatch between arrays");
}

static void put_element(array *a, int k, int i, const val *v)
{
    lval l;
    l.k = k - L_INTS + L_INT;
    l.a = ARRAY_DATA(a) + i * (k == L_INTS ? 4 : k == L_FPS ? 5 : 8);
    store(&l, v);
}

static void matrix(array *a, int k, const val *p, const val *q)
{
    array *b = p->u.a, *c = q->u.a;
    int rows = DIMS(b) == 2 ? b->size[0] : 1, inner = b->size[DIMS(b) - 1];
    int columns = DIMS(c) == 2 ? c->size[1] : 1, i, j, n;
    if (c->size[0] != inner || TOTAL(a) != rows * columns || k == L_STRS)
        error(6, "Type mismatch between arrays");
    for (i = 0; i < rows; i++)
        for (j = 0; j < columns; j++) {
            val t, x, y;
            t.t = V_INT; t.u.i = 0;
            for (n = 0; n < inner; n++) {
                array_get(b, p->et, i * inner + n, &x);
                array_get(c, q->et, n * columns + j, &y);
                operate(&x, '*', &y);
                operate(&t, '+', &x);
            }
            put_element(a, k, i * columns + j, &t);
        }
}

/* op: '=', or '+' or '-' for += and -= */
static void assign_array(const lval *l, int op)
{
    array *a = *(array **)l->a;
    val v, w, x, y;
    int k = l->k, n = TOTAL(a), i, second = 0, sign = 0, o = 0;
    u8 *mark;
    if (has_array()) {
        if (spaces() == '-') {
            pc++;
            sign = 1;
        }
        array_operand(&v);
        o = spaces();
        if (o == '+' || o == '-' || o == '*' || o == '/' || o == T_DIV || o == T_MOD || o == '.') {
            pc++;
            second = 1;
            array_operand(&w);
            if (o == '.') {
                if (v.t != V_ARRAY || w.t != V_ARRAY || v.u.a == a || w.u.a == a)
                    error(6, "Type mismatch between arrays");
                matrix(a, k, &v, &w);
                return;
            }
            if (w.t == V_ARRAY) same_shape(a, &w, k);
        }
        if (v.t == V_ARRAY) same_shape(a, &v, k);
    } else {
        expr(&v);
        if (op == '=' && spaces() == ',') {     /* a list */
            put_element(a, k, 0, &v);
            for (i = 1; comma(); i++) {
                if (i >= n) error(15, "Subscript out of range");
                expr(&v);
                put_element(a, k, i, &v);
            }
            return;
        }
    }
    mark = ttop;
    for (i = 0; i < n; i++) {
        ttop = mark;
        if (v.t == V_ARRAY) array_get(v.u.a, v.et, i, &x); else x = v;
        if (sign) { y.t = V_INT; y.u.i = 0; operate(&y, '-', &x); x = y; }
        if (second) {
            if (w.t == V_ARRAY) array_get(w.u.a, w.et, i, &y); else y = w;
            operate(&x, o, &y);
        }
        if (op != '=') {
            array_get(a, k, i, &y);
            operate(&y, op, &x);
            x = y;
        }
        put_element(a, k, i, &x);
    }
}

/* ---- assignment ---- */

static void assign(void)
{
    lval l;
    val v, w;
    int op;
    if (!lvalue(&l, 1)) syntax();
    op = spaces();
    if (op == '+' || op == '-') {
        if (pc[1] != '=') error(4, "Mistake");
        pc += 2;
    } else if (op == '=') {
        pc++;
    } else {
        error(4, "Mistake");
    }
    if (l.k >= L_INTS) { assign_array(&l, op); return; }
    if (l.a == &vint[0] && spaces() == '"') {   /* @%="G10.9" */
        int kind = 0, a = 0, b = 0, plus = 0;
        const char *s;
        expr_str(&v);
        v.u.s.p[v.u.s.len] = 0;
        s = v.u.s.p;
        if (*s == '+') { plus = 1; s++; }
        if ((*s | 32) == 'g') s++;
        else if ((*s | 32) == 'e') { kind = 1; s++; }
        else if ((*s | 32) == 'f') { kind = 2; s++; }
        while (*s >= '0' && *s <= '9') a = a * 10 + *s++ - '0';
        if (*s == '.') for (s++; *s >= '0' && *s <= '9'; s++) b = b * 10 + *s - '0';
        vint[0] = plus << 24 | kind << 16 | (b & 255) << 8 | (a & 255);
        return;
    }
    expr(&v);
    if (op != '=') {
        load(&l, &w);
        operate(&w, op, &v);
        v = w;
    }
    store(&l, &v);
    if (!at_end()) syntax();
}

/* ---- FOR ---- */

static void do_for(void)
{
    lval l;
    val v;
    fr_for *f, keep;
    frame *g;
    if (!lvalue(&l, 1) || l.k > L_FP) error(34, "Bad FOR control variable");
    need('=');
    expr(&v);
    store(&l, &v);
    if (spaces() != T_TO) error(36, "Missing TO");
    pc++;
    expr(&v);
    if (l.k == L_INT) keep.end = to_int(&v); else keep.fend = to_fp(&v);
    keep.step = 1; keep.fstep = fp_int(1);
    if (spaces() == T_STEP) {
        pc++;
        expr(&v);
        if (l.k == L_INT) keep.step = to_int(&v); else keep.fstep = to_fp(&v);
        if (l.k == L_INT ? keep.step == 0 : keep.fstep.m == 0) error(35, "The step cannot be zero");
    }
    /* one with the same variable is not ended but replaced */
    for (g = ftop; g && (g->type == FR_FOR || g->type == FR_REPEAT || g->type == FR_WHILE); g = g->prev)
        if (g->type == FR_FOR && ((fr_for *)g)->l.a == l.a) {
            unwind(g);
            pop();
            break;
        }
    ttop = ctop;
    f = push(FR_FOR, sizeof(fr_for));
    keep.f = f->f;
    keep.l = l;
    keep.pc = pc;
    *f = keep;
}

static void do_next(void)
{
    do {
        fr_for *f = (fr_for *)back_to(FR_FOR);
        int again;
        if (!f) error(32, "Not in a FOR loop");
        if (!at_end() && *pc != ',') {
            lval l;
            if (!lvalue(&l, 0)) error(26, "Unknown or missing variable");
            while (f->l.a != l.a) {
                pop();
                f = (fr_for *)back_to(FR_FOR);
                if (!f) error(33, "Can't match FOR");
            }
        }
        if (f->l.k == L_INT) {
            int *p = f->l.a, i = (int)((u32)*p + (u32)f->step);
            *p = i;
            again = f->step > 0 ? i <= f->end : i >= f->end;
        } else {
            fp x = fp_add(fp_get(f->l.a), f->fstep);
            fp_put(f->l.a, x);
            again = fp_cmp(x, f->fend);
            again = f->fstep.s ? again >= 0 : again <= 0;
        }
        if (again) { pc = f->pc; return; }
        pop();
    } while (comma());
}

/* ---- ON ---- */

static void do_on(void)
{
    int n, i;
    if (spaces() == T_ERROR) {
        int local = 0;
        pc++;
        if (spaces() == T_OFF) { pc++; on_error.pc = 0; return; }
        if (spaces() == T_LOCAL) { pc++; local = 1; }
        on_error.pc = pc;
        on_error.context = local ? context : base;
        on_error.ctop = local ? ctop : limit;
        on_error.ftop = local ? ftop : 0;
        skip_line();
        return;
    }
    n = expr_int();
    i = spaces();
    if (i == T_PROC) {
        int k = 1;
        while (k < n) {                 /* skip k - 1 calls */
            int depth = 0;
            while (*pc != 13 && *pc != T_ELSE && *pc != ':' && !(*pc == ',' && !depth)) {
                if (*pc == '(') depth++;
                if (*pc == ')') depth--;
                pc += skip_token(pc);
            }
            if (*pc != ',') break;
            pc++;
            k++;
        }
        if (n >= 1 && spaces() == T_PROC) {
            val v;
            pc++;
            call_proc(T_PROC, &v);
            while (*pc != 13 && *pc != ':') pc += skip_token(pc);
            return;
        }
    } else if (i == T_GOTO || i == T_GOSUB) {
        int k = 1, to = -1;
        pc++;
        do {
            int x = line_number();
            if (k++ == n) to = x;
        } while (comma());
        if (to >= 0) {
            if (i == T_GOSUB) {
                fr_loop *f;
                while (*pc != 13 && *pc != ':') pc += skip_token(pc);
                f = push(FR_GOSUB, sizeof(fr_loop));
                f->pc = pc;
            }
            go(to);
            return;
        }
    } else {
        error(39, "ON syntax");
    }
    if (spaces() == T_ELSE) { pc++; return; }
    error(40, "ON range");
}

/* ---- graphics and sound ---- */

static void two(int *x, int *y)
{
    *x = expr_int();
    need(',');
    *y = expr_int();
}

static int by(void)                     /* MOVE BY and so on */
{
    const u8 *s;
    spaces();
    s = pc;
    if (s[0] == 'B' && s[1] == 'Y' && !name_char(s[2])) { pc += 2; return 1; }
    return 0;
}

static void session(int how);
static COLD void set_himem(int more);
static const u8 *resume;

/* LEFT$(a$, n) =, RIGHT$(a$, n) = and MID$(a$, m, n) = change what is there. */
static COLD void replace(int token)
{
    lval l;
    val v, w;
    int from = 0, n = 255;
    char *t;
    if (!lvalue(&l, 0)) error(26, "Unknown or missing variable");
    if (token == T_MIDS) { need(','); from = expr_int() - 1; }
    if (comma()) n = expr_int();
    need(')');
    need('=');
    expr(&w);
    if (w.t != V_STR || (l.k != L_STR && l.k != L_TEXT))
        error(6, "Type mismatch: string needed");
    load(&l, &v);
    if (from < 0) from = 0;
    if (from > v.u.s.len) from = v.u.s.len;
    if (n < 0) n = 0;
    if (n > w.u.s.len) n = w.u.s.len;
    if (n > v.u.s.len - from) n = v.u.s.len - from;
    if (token == T_RIGHTS) from = v.u.s.len - n;
    t = temp(v.u.s.len);
    mem_copy(t, v.u.s.p, (u32)v.u.s.len);
    mem_copy(t + from, w.u.s.p, (u32)n);
    v.u.s.p = t;
    store(&l, &v);
}

static void do_vdu(void)
{
    while (!at_end()) {
        int n;
        if (*pc == '|') {
            pc++;
            for (n = 0; n < 9; n++) put(0);
            comma();
            continue;
        }
        n = expr_int();
        put(n & 255);
        if (spaces() == ';') { pc++; put(n >> 8 & 255); }
        else if (*pc == ',') pc++;
        else if (*pc == '|') continue;
    }
}

static COLD void do_colour(void)
{
    int n = expr_int();
    if (spaces() == T_ESCST && pc[1] == S_TINT) {
        pc += 2;
        put(17); put(n);
        {
            int t = expr_int();
            u8 b[10] = { 23, 17, 0, 0, 0, 0, 0, 0, 0, 0 };
            b[2] = n & 128 ? 1 : 0; b[3] = (u8)t;
            vdu(10, b);
        }
        return;
    }
    if (comma()) {
        int r = expr_int();
        u8 b[6];
        b[0] = 19; b[1] = (u8)n; b[2] = (u8)r; b[3] = b[4] = b[5] = 0;
        if (comma()) {
            b[2] = 16; b[3] = (u8)r; b[4] = (u8)expr_int();
            need(',');
            b[5] = (u8)expr_int();
        }
        vdu(6, b);
        return;
    }
    put(17); put(n);
}

static COLD void do_gcol(void)
{
    int a = 0, n = expr_int();
    if (comma()) { a = n; n = expr_int(); }
    put(18); put(a); put(n);
    if (spaces() == T_ESCST && pc[1] == S_TINT) {
        u8 b[10] = { 23, 17, 0, 0, 0, 0, 0, 0, 0, 0 };
        pc += 2;
        b[2] = n & 128 ? 3 : 2; b[3] = (u8)expr_int();
        vdu(10, b);
    }
}

static COLD void do_circle(void)
{
    int fill = 0, x, y, r;
    if (spaces() == T_ESCST && pc[1] == S_FILL) { pc += 2; fill = 8; }
    two(&x, &y);
    need(',');
    r = expr_int();
    plot(4, x, y);
    plot(145 + fill, r, 0);
    plot(4, x, y);
}

static COLD void do_ellipse(void)
{
    int fill = 0, x, y, a, b;
    if (spaces() == T_ESCST && pc[1] == S_FILL) { pc += 2; fill = 8; }
    two(&x, &y);
    need(',');
    two(&a, &b);
    if (comma()) {                      /* turned */
        val v;
        fp angle, s, c, pa, pb, top, side;
        expr(&v);
        angle = to_fp(&v);
        s = fp_sin(angle); c = fp_cos(angle);
        pa = fp_int(a); pb = fp_int(b);
        /* highest point, and the width at the centre */
        top = fp_sqr(fp_add(fp_mul(fp_mul(pa, s), fp_mul(pa, s)),
                            fp_mul(fp_mul(pb, c), fp_mul(pb, c))));
        if (top.m == 0) { side = pa; angle = fp_int(0); }
        else {
            side = fp_div(fp_mul(fp_sub(fp_mul(pa, pa), fp_mul(pb, pb)), fp_mul(s, c)), top);
            angle = side;
            side = fp_div(fp_mul(pa, pb), top);
        }
        plot(4, x, y);
        plot(4, x + fp_fix(side, 0), y);
        plot(197 + fill, x + fp_fix(angle, 0), y + fp_fix(top, 0));
        plot(4, x, y);
        return;
    }
    plot(4, x, y);
    plot(4, x + a, y);
    plot(197 + fill, x, y + b);
    plot(4, x, y);
}

static COLD void do_rectangle(void)
{
    int fill = 0, x, y, w, h, x2, y2;
    if (spaces() == T_ESCST && pc[1] == S_FILL) { pc += 2; fill = 1; }
    two(&x, &y);
    need(',');
    w = expr_int();
    h = comma() ? expr_int() : w;
    if (spaces() == T_TO) {             /* copy, or with FILL move */
        pc++;
        two(&x2, &y2);
        plot(4, x, y);
        plot(4, x + w, y + h);
        plot(fill ? 189 : 190, x2, y2);
        return;
    }
    plot(4, x, y);
    if (fill) {
        plot(96 + 1, w, h);
    } else {
        plot(9, w, 0); plot(9, 0, h); plot(9, -w, 0); plot(9, 0, -h);
    }
    if (fill) plot(4, x + w, y + h);
}

static COLD void do_mouse(void)
{
    int c = spaces(), k = 0;
    u8 b[10] = { 23, 0, 0, 0, 0, 0, 0, 0, 0, 0 };
    if (c == T_ON || c == T_OFF) {
        pc++;
        if (c == T_ON) k = at_end() ? 1 : expr_int();
        os(OS_Byte, 106, (u32)k, 0, 0);
        return;
    }
    if (c == T_TO) {
        int x, y;
        pc++;
        two(&x, &y);
        b[0] = 3; b[1] = (u8)x; b[2] = (u8)(x >> 8); b[3] = (u8)y; b[4] = (u8)(y >> 8);
        os(OS_Word, 21, (u32)b, 0, 0);
        return;
    }
    if (c == T_COLOUR) {
        int i;
        pc++;
        b[0] = 19; b[1] = (u8)expr_int(); b[2] = 25;
        for (i = 3; i < 6; i++) { need(','); b[i] = (u8)expr_int(); }
        vdu(6, b);
        return;
    }
    if (c == T_STEP) {
        int x;
        pc++;
        x = expr_int();
        b[0] = 2; b[1] = (u8)x; b[2] = (u8)(comma() ? expr_int() : x);
        os(OS_Word, 21, (u32)b, 0, 0);
        return;
    }
    if (c == T_ESCST && pc[1] == S_RECTANGLE) {
        int i, n[4];
        pc += 2;
        for (i = 0; i < 4; i++) { if (i) need(','); n[i] = expr_int(); }
        n[2] += n[0]; n[3] += n[1];
        b[0] = 1;
        for (i = 0; i < 4; i++) { b[1 + 2 * i] = (u8)n[i]; b[2 + 2 * i] = (u8)(n[i] >> 8); }
        os(OS_Word, 21, (u32)b, 0, 0);
        return;
    }
    {
        u32 r[11];
        int i;
        r[0] = r[1] = r[2] = r[3] = 0;
        fail(swi(OS_Mouse, r));
        for (i = 0; i < 4; i++) {
            lval l;
            val v;
            if (i && !comma()) { if (i < 3) need(','); break; }
            if (!lvalue(&l, 1)) syntax();
            v.t = V_INT; v.u.i = (int)r[i];
            store(&l, &v);
        }
    }
}

/* ---- SYS and CALL ---- */

static void do_sys(void)
{
    u32 r[11], number_;
    val v;
    int i, n = 0;
    expr(&v);
    if (v.t == V_STR) {
        u32 q[11];
        v.u.s.p[v.u.s.len] = 0;
        q[1] = (u32)v.u.s.p;
        fail(swi(OS_SWINumberFromString, q));
        number_ = q[0];
    } else {
        number_ = (u32)to_int(&v);
    }
    for (i = 0; i < 10; i++) r[i] = 0;
    while (comma()) {
        int c = spaces();
        if (n == 10) error(51, "SYS syntax error");
        if (c == ',') { n++; continue; }
        if (c == T_TO || at_end()) { n++; break; }
        expr(&v);
        if (v.t == V_STR) {
            /* with a zero, and room for what may be written over it */
            char *t = temp(256);
            mem_copy(t, v.u.s.p, (u32)v.u.s.len);
            t[v.u.s.len] = 0;
            r[n] = (u32)t;
        } else if (v.t == V_ARRAY) {
            r[n] = (u32)ARRAY_DATA(v.u.a);
        } else {
            r[n] = (u32)to_int(&v);
        }
        n++;
    }
    {
        const oserror *e = swi(number_, r);
        if (e && !(number_ & 0x20000)) fail(e);
        if (e) r[10] |= 0x10000000u;
    }
    if (spaces() != T_TO) return;
    pc++;
    for (i = 0; !at_end() && *pc != ';'; i++) {
        lval l;
        if (*pc == ',') { pc++; continue; }
        if (i == 10) error(51, "SYS syntax error");
        if (!lvalue(&l, 1)) syntax();
        if (l.k == L_STR || l.k == L_TEXT) {
            const u8 *s = (const u8 *)r[i];
            int k = 0;
            v.t = V_STR;
            v.u.s.p = temp(255);
            if (s) while (k < 255 && s[k] >= ' ') { v.u.s.p[k] = (char)s[k]; k++; }
            v.u.s.len = k;
        } else {
            v.t = V_INT; v.u.i = (int)r[i];
        }
        store(&l, &v);
        if (!comma()) break;
    }
    if (spaces() == ';') {
        lval l;
        pc++;
        if (!lvalue(&l, 1)) syntax();
        v.t = V_INT; v.u.i = (int)(r[10] >> 28);
        store(&l, &v);
    }
}

/* ---- programs ---- */

static COLD u32 file_info(const char *name, u32 *type)
{
    u32 r[11];
    r[0] = 17; r[1] = (u32)name;
    fail(swi(OS_File, r));
    if (r[0] != 1) {                    /* let the kernel say so */
        r[0] = 19; r[1] = (u32)name; r[2] = r[0] ? 1 : 0;
        error(214, "File not found");
    }
    *type = (r[2] >> 20) == 0xFFF ? r[2] >> 8 & 0xFFF : 0xFFFFFFFFu;
    return r[4];
}

static void load_at(const char *name, u8 *to, u32 room)
{
    u32 type, size = file_info(name, &type), r[11];
    if (size + 16 > room) error(0, "No room");
    r[0] = 16; r[1] = (u32)name; r[2] = (u32)to; r[3] = 0;
    fail(swi(OS_File, r));
}

static COLD void insert(int n, const u8 *t, int len);

/* A line of text goes into the program -> its number; n = the one before */
static int add_line(int n)
{
    const char *s = line;
    int k = 0;
    while (*s == ' ') s++;
    while (*s >= '0' && *s <= '9') k = k * 10 + *s++ - '0';
    if (s == line || k == 0) { s = line; k = n + 10; }
    insert(k, typed, tokenise(s, typed));
    return k;
}
/* @start,end: a program in memory, tokenised or text */
static COLD void load_memory(const char *s)
{
    u32 at[2] = { 0, 0 }, i, n = 0;
    const u8 *p, *end;
    int k = 0;
    for (i = 0, s++; i < 17; i++, s++)
        if (i != 8) at[i > 8] = at[i > 8] << 4 | ((*s & 15) + (*s > '9' ? 9 : 0));
    n = at[1] - at[0];
    if (at[1] < at[0] || n > (u32)(limit - page)) error(0, "No room");
    if (*(u8 *)at[0] == 13) {
        mem_copy(page, (void *)at[0], n);
        find_top();
        clear();
        return;
    }
    p = end = limit;                    /* out of the way */
    p -= n;
    mem_copy((void *)p, (void *)at[0], n);
    for (n = 0; p <= end; p++) {
        if (p < end && *p != 10 && *p != 13) { if (n < 250) line[n++] = (char)*p; continue; }
        line[n] = 0;
        if (n) k = add_line(k);
        n = 0;
    }
    clear();
}
static COLD void load_text(const char *name)
{
    u32 r[11];
    int h, n = 0, number_ = 0, end = 0;
    r[0] = 0x4C; r[1] = (u32)name; r[2] = 0;
    fail(swi(OS_Find, r));
    h = (int)r[0];
    if (!h) error(214, "File not found");
    while (!end) {
        r[1] = (u32)h;
        fail(swi(OS_BGet, r));
        end = (r[10] & CARRY) != 0;
        if (!end && r[0] != 10 && r[0] != 13) {
            if (n < 250) line[n++] = (char)r[0];
            continue;
        }
        if (end && n == 0) break;
        line[n] = 0;
        n = 0;
        number_ = add_line(number_);
    }
    r[0] = 0; r[1] = (u32)h;
    swi(OS_Find, r);
}

static COLD void load_program(const char *name)
{
    u32 type;
    file_info(name, &type);
    new_program();
    if (type == 0xFFF) {
        load_text(name);
    } else {
        load_at(name, page, (u32)(himem - page));
        find_top();
    }
    clear();
}

static COLD void library(int keep)
{
    char *name = expr_name();
    u32 type, size = file_info(name, &type);
    u8 *p = claim(size + 8);
    (void)keep;
    load_at(name, p + 4, size + 32);
    if (p[4] != 13) error(0, "Bad program");
    *(u8 **)p = libraries;
    libraries = p;
}

static COLD void save_program(void)
{
    u32 r[11];
    const char *name;
    if (at_end()) {                     /* from "REM > name" */
        const u8 *s = page + 4;
        int n = 0;
        while (*s != 13 && *s != '>') s++;
        if (*s == '>') s++;
        while (*s == ' ') s++;
        while (s[n] > ' ') { line[n] = (char)s[n]; n++; }
        line[n] = 0;
        name = line;
        if (!n) error(0, "No name for the program");
    } else {
        name = expr_name();
    }
    find_top();
    r[0] = 10; r[1] = (u32)name; r[2] = 0xFFB; r[4] = (u32)page; r[5] = (u32)top;
    fail(swi(OS_File, r));
}

static COLD void start(void)                 /* RUN */
{
    find_top();
    clear();
    pc = page;
}

/* A new line n, or none if len is 1. */
static COLD void insert(int n, const u8 *t, int len)
{
    u8 *l = page;
    int old = 0, new = 0;
    while (l[1] != 0xFF && (l[1] << 8 | l[2]) < n) l += l[3];
    if (l[1] != 0xFF && (l[1] << 8 | l[2]) == n) old = l[3];
    if (len > 1) new = len + 3;
    if (new > 255) error(0, "Line too long");
    if (top + new - old + 1024 > himem) error(0, "No room");
    mem_copy(l + new, l + old, (u32)(top - (l + old)));
    top += new - old;
    lomem = top;
    if (new) {
        l[0] = 13; l[1] = (u8)(n >> 8); l[2] = (u8)n; l[3] = (u8)new;
        mem_copy(l + 4, t, (u32)len - 1);
    }
}

static void range(int *from, int *to, int all)
{
    *from = 0; *to = all;
    if (spaces() == T_LINENO) { *from = *to = line_ref(pc + 1); pc += 4; }
    if (spaces() == ',' || *pc == '-') {
        pc++;
        *to = 65279;
        if (spaces() == T_LINENO) { *to = line_ref(pc + 1); pc += 4; }
    }
}

static COLD void do_list(void)
{
    int from, to, indent = 0;
    const u8 *l, *find = 0;
    int flen = 0;
    if (*pc == 'O') { pc++; listo = expr_int(); return; }
    range(&from, &to, 65279);
    if (spaces() == T_IF) {
        find = ++pc;
        while (pc[flen] != 13) flen++;
        pc += flen;
    }
    for (l = page; l[1] != 0xFF; l += l[3]) {
        int n = l[1] << 8 | l[2], len = l[3] - 4, i, show = 1;
        if (n < from) continue;
        if (n > to) break;
        if (flen) {
            show = 0;
            for (i = 0; i + flen <= len; i++)
                if (mem_cmp(l + 4 + i, find, (u32)flen) == 0) show = 1;
        }
        if (!show) continue;
        check_escape();
        if (!(listo & 8)) {
            for (i = n; i < 10000; i = i ? i * 10 : 1000) put(' ');
            put_int(n);
        }
        if (listo & 1) put(' ');
        for (i = 0; i < indent; i++) put(' ');
        list_line(l + 4, len, listo);
        newline();
    }
}

static COLD void renumber(void)
{
    int from = 10, step = 10, n;
    u8 *l, *p;
    if (spaces() == T_LINENO) { from = line_ref(pc + 1); pc += 4; }
    if (comma() && spaces() == T_LINENO) { step = line_ref(pc + 1); pc += 4; }
    for (n = from, l = page; l[1] != 0xFF; l += l[3], n += step)
        if (n > 65279 || step == 0) error(0, "RENUMBER needs smaller numbers");
    for (l = page; l[1] != 0xFF; l += l[3])
        for (p = l + 4; p < l + l[3]; p += skip_token(p)) {
            u8 *q;
            int k;
            if (*p != T_LINENO) continue;
            k = line_ref(p + 1);
            for (n = from, q = page; q[1] != 0xFF; q += q[3], n += step)
                if ((q[1] << 8 | q[2]) == k) break;
            if (q[1] == 0xFF) {
                put_text("Failed at "); put_int(l[1] << 8 | l[2]); newline();
            } else {
                put_line_ref(p + 1, n);
            }
        }
    for (n = from, l = page; l[1] != 0xFF; l += l[3], n += step) {
        l[1] = (u8)(n >> 8); l[2] = (u8)n;
    }
}

/* Can a be the end of one name or number, and b the start of another?  Then a
 * space between them stays, and in some other places. */
static COLD int wordy(int c)
{
    return (u32)((c | 32) - 'a') < 26 || (u32)(c - '0') < 10 || c == '_' || c == '`' || c == '@' || c == '.'
        || c == '&' || c == '%' || c == '$' || c == '(';
}
static COLD int apart(int a, int b)
{
    return (wordy(a) && wordy(b)) || (a == '"' && b == '"') || (a == T_TO && b == 'P')
        || (a == T_TIME && b == '$') || a == T_FN || a == T_PROC;
}
/* The program gets shorter, but does the same. */
static COLD void crunch(int what)
{
    enum { BEFORE = 1, WITHIN = 2, REMS = 4, STATEMENTS = 8, LINES = 16 };
    const u8 *l, *s, *k;
    u8 *to = page, *d, *p;
    int n, code = 0;                            /* in the assembler */
    find_top();
    for (l = page; l[1] != 0xFF; l = k) {
        int begin = 1, last = 0;
        const u8 *const next = l + l[3];
        const int high = l[1], low = l[2], first = l == page;
        for (s = l + 4, d = to + 4; *s != 13; ) {
            for (k = s; *k == ' '; k++) ;
            if (begin) {                        /* a statement */
                if (what & BEFORE || *k == 13) s = k;
                if (*k == T_REM && what & REMS && !first) break;
                if (*k == ':' && what & STATEMENTS) { s = k + 1; continue; }
                if (*k == '[' || *k == ']') code = *k == '[';
                begin = *k == '[' || *k == ':';
                n = *k == '*' ? 255 : (int)(k - s) + (*k == 13 ? 0 : skip_token(k));
            } else if (k > s) {
                if (what & WITHIN && !code && !apart(last, *k)) { s = k; continue; }
                n = (int)(k - s);
            } else {
                begin = *s == ':';
                n = (*s == '*' && last >= T_OTHERWISE) || (code && (*s == ';' || *s == '\\')) ? 255 : skip_token(s);
                if (code && n == 255) for (n = 1; s[n] != 13 && s[n] != ':'; n++) ;
            }
            if (n) last = *k == T_LINENO ? '0' : *k;
            for (; n-- && *s != 13; ) *d++ = *s++;
        }
        if (what & STATEMENTS && d > to + 4 && last == ':' && d[-1] == ':' && d[-2] != T_THEN) d--;
        to[0] = 13; to[1] = (u8)high; to[2] = (u8)low; to[3] = (u8)(d - to);
        to = d;
        k = next;
    }
    to[0] = 13; to[1] = 0xFF;
    top = to + 2;
    for (p = page + page[3]; what & LINES && page[1] != 0xFF && p[1] != 0xFF; ) {
        n = p[1] << 8 | p[2];
        if (p[3] == 4) {                        /* does the program go there? */
            for (l = page; l[1] != 0xFF; l += l[3]) {
                for (s = l + 4; *s != 13; s += skip_token(s))
                    if (*s == T_LINENO && line_ref(s + 1) == n) break;
                if (*s != 13) break;
            }
            if (l[1] == 0xFF) {
                mem_copy(p, p + 4, (u32)(top - (p + 4)));
                top -= 4;
                continue;
            }
        }
        p += p[3];
    }
}

static COLD void list_variables(void)
{
    int i;
    var *v;
    for (i = 0; i < 27; i++) {
        put('@' + i); put('%'); put('='); put_int(vint[i]); put(' ');
    }
    newline();
    for (i = 0; i < NHASH; i++)
        for (v = names[i]; v; v = v->next) {
            lval l;
            val x;
            char t[32];
            int k;
            for (k = 0; k < v->len; k++) put(v->name[k]);
            if (v->kind == L_INT || v->kind == L_INTS) put('%');
            if (v->kind == L_STR || v->kind == L_STRS) put('$');
            if (v->kind < L_INTS) {
                put('=');
                l.k = v->kind; l.a = var_data(v);
                load(&l, &x);
                if (x.t == V_STR) {
                    put('"');
                    for (k = 0; k < x.u.s.len; k++) put(x.u.s.p[k]);
                    put('"');
                } else {
                    int n = number_text(&x, t, 0x900);
                    for (k = 0; k < n; k++) put(t[k]);
                }
            } else {
                const array *a = *(array **)var_data(v);
                put('(');
                for (k = 0; a && k < DIMS(a); k++) {
                    if (k) put(',');
                    put_int(a->size[k] - 1);
                }
                put(')');
            }
            newline();
            ttop = ctop;
        }
}

static COLD void do_auto(void)
{
    int n = 10, step = 10;
    if (spaces() == T_LINENO) { n = line_ref(pc + 1); pc += 4; }
    if (comma() && spaces() == T_LINENO) { step = line_ref(pc + 1); pc += 4; }
    for (; n <= 65279; n += step) {
        int i;
        for (i = n; i < 10000; i *= 10) put(' ');
        put_int(n);
        put(' ');
        read_line(238);
        insert(n, typed, tokenise(line, typed));
        clear();
    }
}

/* The program as text */
static void list_all(int options)
{
    const u8 *l;
    for (l = page; l[1] != 0xFF; l += l[3]) {
        if (!(options & 8)) { put_int(l[1] << 8 | l[2]); put(' '); }
        list_line(l + 4, l[3] - 4, options);
        newline();
    }
}
/* TWIN, TWINO and EDIT start an editor with the command of that name.  It gets
 * where the program is in memory, as *BASIC does when the editor is done:
 * @start,end.  For EDIT it is not text, and what follows it is passed on. */
static void edit(int c, int options)
{
    char *t = temp(300);
    u32 at[2] = { 0, (u32)top }, i, n;
    u8 *from = page;
    int k;
    mem_copy(t, c == C_EDIT ? "EDIT @" : "TWIN @", 6);
    if (c != C_EDIT) {
        from = sink = heap;
        list_all(options);
        at[1] = (u32)sink;
        sink = 0;
    }
    n = at[1] - (u32)from;                      /* out of the way */
    if (c == C_EDIT && n > (u32)(limit - heap)) error(0, "No room");
    at[1] = (u32)limit;
    at[0] = at[1] - n;
    mem_copy((void *)at[0], from, n);
    for (n = 6, i = 0; i < 2; i++, t[n++] = i == 1 ? ',' : ' ')
        for (k = 28; k >= 0; k -= 4) t[n++] = "0123456789ABCDEF"[at[i] >> k & 15];
    if (c == C_EDIT) for (; *pc != 13; pc++) t[n++] = (char)*pc;
    t[n - (c != C_EDIT)] = 0;
    command(t);
}
static COLD void prompt_command(int c)
{
    int from, to;
    switch (c) {
    case C_NEW: new_program(); jump_to(base, 2);
    case C_OLD:
        page[1] = 0;
        find_top(); clear();
        jump_to(base, 2);
    case C_LIST: do_list(); return;
    case C_LOAD: case C_TEXTLOAD: load_program(expr_name()); jump_to(base, 2);
    case C_SAVE: save_program(); return;
    case C_TEXTSAVE: {
        char *name = expr_name();
        u32 r[11];
        r[0] = 0x80; r[1] = (u32)name; r[2] = 0;
        fail(swi(OS_Find, r));
        /* the output goes to the file as *Spool sends it */
        r[1] = r[0]; r[0] = 0;
        swi(OS_Find, r);
        {
            char *t = temp(260);
            mem_copy(t, "Spool ", 6);
            mem_copy(t + 6, name, str_len(name) + 1);
            command(t);
        }
        list_all(listo);
        command("Spool");
        r[0] = 18; r[1] = (u32)name; r[2] = 0xFFF;
        swi(OS_File, r);
        return;
    }
    case C_RENUMBER: renumber(); clear(); jump_to(base, 2);
    case C_DELETE:
        range(&from, &to, 0);
        for (; from <= to; from++)
            if (find_line(from)) insert(from, typed, 1);
        clear();
        jump_to(base, 2);
    case C_AUTO: do_auto(); return;
    case C_EDIT: case C_TWIN: edit(c, listo & ~8); return;
    case C_TWINO: edit(c, expr_int()); return;
    case C_LVAR: list_variables(); return;
    case C_INSTALL: library(1); return;
    case C_CRUNCH: crunch(at_end() ? 15 : expr_int()); clear(); jump_to(base, 2);
    case C_HELP:
        put_text("The program is from "); put_int((int)page);
        put_text(" to "); put_int((int)top);
        put_text(", variables use "); put_int(heap - lomem);
        put_text(" bytes and "); put_int(limit - heap); put_text(" are free.");
        newline();
        return;
    case C_APPEND: {
        char *name = expr_name();
        u8 *at = top - 2;
        int n = 0, step;
        const u8 *p;
        for (p = page; p[1] != 0xFF; p += p[3]) n = p[1] << 8 | p[2];
        load_at(name, at, (u32)(himem - at));
        step = 10;
        for (; at[1] != 0xFF; at += at[3]) { n += step; at[1] = (u8)(n >> 8); at[2] = (u8)n; }
        find_top(); clear();
        jump_to(base, 2);
    }
    default:
        error(0, "This command is not available");
    }
}

/* ---- statements ---- */

static void leave(int code) __attribute__((noreturn));
static void leave(int code)
{
    (void)code;
    leave_basic();
}

void end_of_statement(void)
{
    ttop = ctop;
    here = pc;
    if (escape) check_escape();
}

static void finish(void) __attribute__((noreturn));
static void finish(void)                /* END */
{
    jump_to(base, 3);
}

static void do_local(void)
{
    if (spaces() == T_ERROR) {
        fr_error *f;
        pc++;
        f = push(FR_ERROR, sizeof *f);
        f->h = on_error;
        return;
    }
    if (*pc == T_DATA) {
        fr_loop *f;
        pc++;
        f = push(FR_DATA, sizeof *f);
        f->pc = data;
        return;
    }
    do {
        lval l;
        const u8 *s;
        spaces();
        s = pc;
        while (name_char(*s)) s++;
        if (*s == '%' || *s == '$') s++;
        ttop = ctop;
        if (*s == '(') {
            const u8 *t = s + 1;
            while (*t == ' ') t++;
            if (*t != ')') syntax();
            array_name(&l);
            need(')');
        } else if (!lvalue(&l, 1)) {
            syntax();
        }
        localise(&l);
    } while (comma());
}

static void do_if(void)
{
    int yes = expr_int();
    if (spaces() == T_THEN) {
        const u8 *s = pc + 1;
        while (*s == ' ') s++;
        if (*s == 13) {                 /* a block */
            pc = s;
            if (!yes) skip_if(1);
            return;
        }
        pc++;
    }
    if (!yes) {
        while (*pc != 13 && *pc != T_ELSE) pc += skip_token(pc);
        if (*pc == 13) return;
        pc++;
    }
    if (spaces() == T_LINENO) go(line_number());
}

static COLD void star(void)
{
    char *t = temp(256);
    int n = 0;
    while (*pc == '*' || *pc == ' ') pc++;
    while (pc[n] != 13 && n < 255) { t[n] = (char)pc[n]; n++; }
    t[n] = 0;
    pc += n;
    command(t);
}

/* HIMEM=, and END=, which asks the window manager for memory if x is past
 * what there is; it does not give any back. */
static COLD void set_himem(int more)
{
    int x = expr_int() & ~3;
    if (more) {
        u32 r[10] = { (u32)x - 0x8000, ~0u };
        if (x <= (int)himem) return;
        if (x > (int)memory_end) {
            fail(swi(0x400EC, r));      /* Wimp_SlotSize */
            memory_end = (u8 *)(r[0] + 0x8000);
        }
        if (x > (int)memory_end) error(0, "No room");
        x = (int)memory_end;
    }
    if (ftop || x < (int)heap + 4096 || x > (int)memory_end)
        error(0, "Attempt to use badly placed HIMEM");
    himem = (u8 *)x;                    /* the stack moves too */
    if (!at_end()) syntax();
    resume = pc;
    set_limit();
    on_stack(himem, session, 1);
}

static COLD void do_end(void)
{
    if (spaces() == '=') { pc++; set_himem(1); return; }
    finish();
}

static int file_number(void)
{
    need('#');
    return expr_int();
}

static COLD void do_ptr(void)
{
    u32 r[11];
    int c = pc[-1];
    if (spaces() != '#') syntax();
    { val v; pc++; factor_only(&v); r[1] = (u32)to_int(&v); }
    need('=');
    r[0] = c == T_LPTR ? 1 : 3;
    r[2] = (u32)expr_int();
    fail(swi(OS_Args, r));
}

static void do_bput(void)
{
    val v;
    int h = file_number(), i;
    need(',');
    expr(&v);
    if (v.t == V_STR) {
        for (i = 0; i < v.u.s.len; i++) put_file(h, (u8)v.u.s.p[i]);
        if (spaces() == ';') pc++;
        else put_file(h, 10);
    } else {
        put_file(h, to_int(&v) & 255);
    }
}

/* Not a part of run(), as every PROC would take its variables on the stack. */
static __attribute__((noinline)) void extended(int c)
{
    int x, y;
    switch (c) {
    case S_CASE: do_case(); return;
    case S_WHILE: do_while(); return;
    case S_CIRCLE: do_circle(); return;
    case S_ELLIPSE: do_ellipse(); return;
    case S_RECTANGLE: do_rectangle(); return;
    case S_FILL:
        if (by()) { two(&x, &y); plot(129, x, y); }
        else { two(&x, &y); plot(133, x, y); }
        return;
    case S_ORIGIN:
        two(&x, &y);
        put(29); put(x & 255); put(x >> 8 & 255); put(y & 255); put(y >> 8 & 255);
        return;
    case S_POINT: {
        int k = 69;
        if (by()) k = 65;
        if (spaces() == T_TO) {         /* the pointer */
            u8 b[8];
            pc++;
            two(&x, &y);
            b[0] = 5; b[1] = (u8)x; b[2] = (u8)(x >> 8); b[3] = (u8)y; b[4] = (u8)(y >> 8);
            os(OS_Word, 21, (u32)b, 0, 0);
            return;
        }
        two(&x, &y);
        plot(k, x, y);
        return;
    }
    case S_SWAP: {
        lval a, b;
        val v, w;
        if (!lvalue(&a, 1)) syntax();
        need(',');
        if (!lvalue(&b, 1)) syntax();
        if (a.k >= L_INTS || b.k >= L_INTS) {
            void *t;
            if (a.k != b.k) error(6, "Type mismatch between arrays");
            t = *(void **)a.a; *(void **)a.a = *(void **)b.a; *(void **)b.a = t;
            return;
        }
        load(&a, &v); load(&b, &w);
        if ((v.t == V_STR) != (w.t == V_STR)) error(6, "Type mismatch: number needed");
        store(&a, &w); store(&b, &v);
        return;
    }
    case S_WAIT:
        if (!at_end()) {
            u32 t = os(OS_ReadMonotonicTime, 0, 0, 0, 0) + (u32)expr_int();
            while ((int)(os(OS_ReadMonotonicTime, 0, 0, 0, 0) - t) < 0) check_escape();
            return;
        }
        os(OS_Byte, 19, 0, 0, 0);
        return;
    case S_MOUSE: do_mouse(); return;
    case S_QUIT: leave(at_end() ? 0 : expr_int());
    case S_SYS: do_sys(); return;
    case S_LIBRARY: case S_INSTALL: library(c == S_INSTALL); return;
    case S_TINT: {
        u8 b[10] = { 23, 17, 0, 0, 0, 0, 0, 0, 0, 0 };
        two(&x, &y);
        b[2] = (u8)x; b[3] = (u8)y;
        vdu(10, b);
        return;
    }
    case S_VOICES: sound_call(Sound_Configure, expr_int(), 0, 0, 0); return;
    case S_VOICE:
        x = expr_int();
        need(',');
        sound_call(Sound_AttachNamedVoice, x, (int)expr_name(), 0, 0);
        return;
    case S_STEREO:
        two(&x, &y);
        sound_call(Sound_Stereo, x, y, 0, 0);
        return;
    case S_TEMPO: sound_call(Sound_QTempo, expr_int(), 0, 0, 0); return;
    case S_BEATS:
        x = expr_int();
        sound_call(Sound_QBeat, x > 0 ? x : -2, 0, 0, 0);
        return;
    default:
        error(0, "This statement is not available");
    }
}

static void statement(void)
{
    int c = spaces(), x, y, k;
    ttop = ctop;
    here = pc;
    if (escape) check_escape();
    if (c < 0x7F) {
        switch (c) {
        case 13: return;
        case ':': pc++; return;
        case '*': star(); return;
        case '[': pc++; assemble(); return;
        case '=':
            pc++;
            {
                val v;                  /* not result: there may be FNs in it */
                expr(&v);
                result = v;
            }
            if (result.t == V_ARRAY) error(6, "Type mismatch: number needed");
            {
                frame *f = ftop;
                while (f && f->type != FR_PROC) f = f->prev;
                if (!f) error(7, "Not in a function");
            }
            returning = 1;
            return;
        }
        assign();
        return;
    }
    pc++;
    switch (c) {
    case T_LET: assign(); break;
    case T_PRINT: do_print(); return;
    case T_IF: do_if(); return;
    case T_ELSE: skip_line(); return;   /* after the THEN part */
    case T_THEN: return;
    case T_BELSE: skip_if(0); return;
    case T_ENDIF: case T_ENDCASE: return;
    case T_WHEN: case T_OTHERWISE: skip_case(); return;
    case T_REM: case T_DATA: case T_DEF:
        if (c == T_DEF) skip_line();
        else while (*pc != 13) pc++;
        return;
    case T_FOR: do_for(); break;
    case T_NEXT: do_next(); return;
    case T_REPEAT: {
        fr_loop *f = push(FR_REPEAT, sizeof *f);
        f->pc = pc;
        return;
    }
    case T_UNTIL: {
        fr_loop *f;
        k = expr_int();
        ttop = ctop;
        f = (fr_loop *)back_to(FR_REPEAT);
        if (!f) error(43, "Not in a REPEAT loop");
        if (k) pop(); else pc = f->pc;
        return;
    }
    case T_ENDWHILE: {
        fr_loop *f = (fr_loop *)back_to(FR_WHILE);
        const u8 *after = pc;
        if (!f) error(46, "Not in a WHILE loop");
        pc = f->pc;
        if (!expr_int()) { pop(); pc = after; }
        return;
    }
    case T_PROC: { val v; call_proc(T_PROC, &v); break; }
    case T_ENDPROC: {
        frame *f = ftop;
        while (f && f->type != FR_PROC) f = f->prev;
        if (!f) error(13, "Not in a procedure");
        returning = 1;
        return;
    }
    case T_LOCAL: do_local(); break;
    case T_DIM: do_dim(); break;
    case T_GOTO: go(line_number()); return;
    case T_GOSUB: {
        fr_loop *f;
        k = line_number();
        f = push(FR_GOSUB, sizeof *f);
        f->pc = pc;
        go(k);
        return;
    }
    case T_RETURN: {
        fr_loop *f;
        frame *g = ftop;
        while (g && g->type != FR_GOSUB && g->type != FR_PROC) g = g->prev;
        if (!g || g->type != FR_GOSUB) error(38, "Not in a subroutine");
        unwind(g);
        f = (fr_loop *)g;
        pc = f->pc;
        pop();
        return;
    }
    case T_ON: {
        const u8 *s = pc;
        while (*s == ' ') s++;
        if (*s == ':' || *s == 13) { os(OS_WriteN, (u32)"\x17\1\1\0\0\0\0\0\0\0", 10, 0, 0); return; }
        do_on();
        return;
    }
    case T_OFF: os(OS_WriteN, (u32)"\x17\1\0\0\0\0\0\0\0\0", 10, 0, 0); return;
    case T_INPUT: do_input(0); return;
    case T_READ: do_read(); break;
    case T_RESTORE: do_restore(); break;
    case T_VDU: do_vdu(); return;
    case T_MODE: {
        val v;
        expr(&v);
        k = to_int(&v);
        put(22); put(k);
        count = 0;
        break;
    }
    case T_CLS: put(12); count = 0; break;
    case T_CLG: put(16); break;
    case T_COLOUR: do_colour(); break;
    case T_GCOL: do_gcol(); break;
    case T_MOVE: k = by() ? 0 : 4; two(&x, &y); plot(k, x, y); break;
    case T_DRAW: k = by() ? 1 : 5; two(&x, &y); plot(k, x, y); break;
    case T_PLOT:
        k = expr_int();
        need(',');
        two(&x, &y);
        plot(k, x, y);
        break;
    case T_OSCLI: command(expr_name()); break;
    case T_CLOSE: {
        u32 r[11];
        r[1] = (u32)file_number(); r[0] = 0;
        fail(swi(OS_Find, r));
        break;
    }
    case T_BPUT: do_bput(); break;
    case T_LPTR: case T_EXT: do_ptr(); break;
    case T_LTIME:
        if (*pc == '$') {
            val v;
            u8 b[32];
            pc++;
            need('=');
            expr_str(&v);
            k = v.u.s.len > 30 ? 30 : v.u.s.len;
            b[0] = (u8)k;
            mem_copy(b + 1, v.u.s.p, (u32)k);
            {
                u32 r[11];
                r[0] = 15; r[1] = (u32)b;
                fail(swi(OS_Word, r));
            }
            break;
        }
        need('=');
        time0 = os(OS_ReadMonotonicTime, 0, 0, 0, 0) - (u32)expr_int();
        break;
    case T_LPAGE: need('='); page = (u8 *)(((u32)expr_int() + 255) & ~255u); break;
    case T_LLOMEM:
        need('=');
        x = expr_int();
        if (x < (int)top || x > (int)himem - 4096) error(0, "Attempt to use badly placed LOMEM");
        lomem = (u8 *)x;
        clear();
        break;
    case T_LHIMEM: need('='); set_himem(0); break;
    case T_CLEAR: clear(); break;
    case T_RUN: start(); return;
    case T_CHAIN: load_program(expr_name()); pc = page; return;
    case T_END: do_end(); break;
    case T_STOP:
        put_text("Stopped at line "); put_int(line_of(pc)); newline();
        finish();
    case T_REPORT: newline(); put_text(text); count = str_len(text); break;
    case T_ERROR: {
        val v;
        int outside = spaces() == T_EXT;        /* for who started BASIC */
        if (outside) pc++;
        k = expr_int();
        need(',');
        expr_str(&v);
        mem_copy(line, v.u.s.p, (u32)v.u.s.len);
        line[v.u.s.len] = 0;
        if (outside) {
            error_buffer[0] = (u32)k;
            mem_copy(error_buffer + 1, line, (u32)v.u.s.len + 1);
            leave_with(error_buffer);
        }
        error(k, line);
    }
    case T_TRACE:
        if (spaces() == T_ON) { pc++; trace = 1; }
        else if (*pc == T_OFF) { pc++; trace = 0; }
        else { k = line_number(); trace = k ? 1 : 0; }
        break;
    case T_LEFTS: case T_RIGHTS: case T_MIDS: replace(c); break;
    case T_WIDTH: width = (u32)expr_int(); break;
    case T_CALL: call((u32)expr_int(), 1); break;
    case T_SOUND: case T_ENVELOPE:
        if (c == T_SOUND && (spaces() == T_ON || *pc == T_OFF)) {
            sound_call(Sound_Enable, *pc++ == T_ON ? 2 : 1, 0, 0, 0);
            break;
        }
        {
            int b[14], i = 0, most = c == T_SOUND ? 5 : 14;
            do b[i++] = expr_int(); while (i < most && comma());
            if (i < (c == T_SOUND ? 4 : 14)) syntax();
            if (c == T_SOUND) {                 /* now, or after b[4] beats */
                x = (b[0] & 0xFFFF) | b[1] << 16;
                y = (b[2] & 0xFFFF) | b[3] << 16;
                if (i == 4) sound_call(Sound_ControlPacked, x, y, 0, 0);
                else sound_call(Sound_QSchedule, b[4], 0, x, y);
            } else {
                u8 e[14];
                for (i = 0; i < 14; i++) e[i] = (u8)b[i];
                os(OS_Word, 8, (u32)e, 0, 0);
            }
        }
        break;
    case T_LINE: {                      /* LINE INPUT, LINE x, y, x, y */
        int x2, y2;
        if (spaces() == T_INPUT) { pc++; do_input(1); return; }
        two(&x, &y); need(','); two(&x2, &y2);
        plot(4, x, y); plot(5, x2, y2);
        break;
    }
    case T_ESCCOM: k = *pc++; prompt_command(k); return;
    case T_ESCST: k = *pc++; extended(k); if (k == S_CASE || k == S_WHILE) return; break;
    default: pc--; syntax();
    }
    if (!at_end()) syntax();
}

/* Statements until a FN or PROC ends. */
static void run(void)
{
    jump j;
    u32 *old = context;
    context = j;
    if (jump_set(j)) {                  /* ON ERROR LOCAL */
        context = j;
        unwind(on_error.ftop);
        ctop = ttop = on_error.ctop;
        pc = on_error.pc;
        returning = 0;
    }
    while (!returning) {
        if (*pc == 13) {
            if (!next_line()) finish();
            if (trace) { put('['); put_int(line_of(pc)); put(']'); put(' '); }
        }
        statement();
    }
    context = old;
}

/* ---- the start ---- */

static int word_is(const char **s, const char *w)
{
    const char *p = *s;
    while (*w) if ((*p++ | 32) != *w++) return 0;
    if (*p > ' ') return 0;
    while (*p == ' ') p++;
    *s = p;
    return 1;
}

static COLD void file_name(const char **s)   /* the next word -> line */
{
    int n = 0, quote = **s == '"';
    if (quote) (*s)++;
    while (**s && (quote ? **s != '"' : **s > ' ') && n < 250) line[n++] = *(*s)++;
    line[n] = 0;
}

/* -quit @start,end: a program that is in memory. */
static COLD void program_at(const char *s)
{
    u32 r[11] = { 16, (u32)s + 1 }, at;
    fail(swi(OS_ReadUnsigned, r));
    at = r[2];
    if (*(char *)r[1] != ',') error(0, "Bad program");
    r[0] = 16; r[1]++;
    fail(swi(OS_ReadUnsigned, r));
    if (at < 0x8000 || r[2] < at || r[2] - at > (u32)(himem - page)) error(0, "Bad program");
    if (at < (u32)page) error(0, "Bad program");
    mem_copy(page, (void *)at, r[2] - at);      /* down */
    find_top();
    clear();
}

/* The prompt, on a stack that ends at HIMEM.  how: 0 at the start, 1 to go on
 * at resume. */
static COLD void session(int how)
{
    const char *s = "";
    int again;
    error_stack = himem;
    again = jump_set(base);
    sink = 0;
    guess = 0;
    context = base;
    returning = 0;
    if (again == 0) {
        if (how == 1) {
            pc = resume;
            run();
        }
        s = (const char *)os(OS_GetEnv, 0, 0, 0, 0);
        while (*s > ' ') s++;           /* our own name */
        while (*s == ' ') s++;
        if (*s) {
            int go_on = 1;
            if (word_is(&s, "-quit")) quit_after = 1;
            else if (word_is(&s, "-load")) go_on = 0;
            else if (word_is(&s, "-chain")) ;
            else if (*s == '@' && s[9] == ',') { load_memory(s); s = ""; }
            else if (*s == '-') s = "";
            if (*s) {
                file_name(&s);
                if (line[0] == '@') program_at(line);
                else {
                    load_program(line);
                    if (quit_after) { crunch(15); clear(); }
                }
                if (go_on) { pc = page; run(); }
            }
        } else {
            put_text("BBC BASIC V for synthrom200"); newline();
            newline();
            put_text("Starting with "); put_int(himem - page); put_text(" bytes free.");
            newline(); newline();
        }
    }
    if (again == 1) {                   /* an error */
        if (on_error.pc) {
            unwind(0);
            ctop = ttop = limit;
            pc = on_error.pc;
            run();
        }
        if (quit_after) {
            u32 r[11], n = str_len(text);
            if (erl && n < 230) {
                val v;
                mem_copy(text + n, " at line ", 9);
                v.t = V_INT; v.u.i = erl;
                n += 9;
                n += (u32)number_text(&v, text + n, 0);
                text[n] = 0;
            }
            error_buffer[0] = (u32)err;
            mem_copy(error_buffer + 1, text, n + 1);
            r[0] = 3;                   /* Wimp_ReadSysInfo: the desktop shows it */
            if (!swi(0x400F2, r) && r[0]) leave_with(error_buffer);
            put_text(text); newline();
            leave(1);
        }
        newline();
        put_text(text);
        if (erl) { put_text(" at line "); put_int(erl); }
        newline();
    }
    if (again == 3 && quit_after) leave(0);
    for (;;) {
        const char *t;
        int n, len;
        returning = 0;
        unwind(0);
        ctop = ttop = limit;
        on_error.pc = 0;
        pc = typed;
        put('>');
        read_line(238);
        t = line;
        while (*t == ' ') t++;
        n = -1;
        if (*t >= '0' && *t <= '9') {
            n = 0;
            while (*t >= '0' && *t <= '9') {
                n = n * 10 + *t++ - '0';
                if (n > 65279) syntax();
            }
        }
        len = tokenise(t, typed);
        typed[len] = 0xFF;
        if (n >= 0) {
            insert(n, typed, len);
            clear();
            continue;
        }
        run();
    }
}

void basic(u8 *end)
{
    memory_end = himem = end;
    page = (u8 *)0x8F00;
    vint[0] = 0x90A;
    seed[0] = 0x32B17;
    set_handlers();
    new_program();
    session(0);
}
