/* SPDX-License-Identifier: Apache-2.0
 * clibkern.c - the Shared C Library: connecting a program, and the language
 * independent functions, _kernel_...
 */
#include "clib.h"

#define PLACE(f, n) _Static_assert(__builtin_offsetof(struct kern, f) == (n), #f)
PLACE(root, 28); PLACE(escape, 44); PLACE(error, 400); PLACE(regs, 660);
_Static_assert(sizeof(struct kern) <= 0x31C && sizeof(struct lib) <= 0xB48, "variables");
_Static_assert(__builtin_offsetof(struct lib, ctype) == 0x290, "ctype");

const oserror ck_div0 = { 0x80000020, "Divide by zero" };

/* ---- connecting ---- */

struct stub { int id; u32 *vector, *vector_end; u32 data, data_end; };

/* What later libraries have after the functions of this one. */
static void no_function(void)
{
    static const oserror e = { 0x80E60F, "Not in this version of the C library" };
    k_raise_error((oserror *)&e);
}

/* SharedCLibrary_LibInit...: number 0, 1: a program, 2: a module.
 * r0 = stubs, r1 = memory, r2 = its end, r3 = what is to be 0, r4, r5 = the
 * variables of a module, r6 = size of the stack in K << 16. */
const oserror *ck_connect(u32 number, u32 *r)
{
    static const oserror unknown = { 0x80E60A, "Unknown part of the Shared C Library" };
    static const oserror no_room = { 0x80E60B, "Not enough memory for the C library" };
    static const oserror bad = { 0x1E6, "Bad SharedCLibrary SWI" };
    const struct stub *s;
    struct kern *k = 0;
    struct lib *l = 0;
    struct chunk *c;
    u32 at = (r[1] + 3) & ~3u, client = 0, size, kv = 0, lv = 0;
    int moved = (int)r[5] > (int)r[4];
    if (number > 2) return &bad;
    if (moved) {
        size = (r[5] - r[4] + 3) & ~3u;
        if (at + size > r[2]) return &no_room;
        mem_copy((void *)at, (const void *)r[4], r[5] - r[4]);
        mem_set((void *)(at + size), 0, r[2] - at - size);
        client = at - r[4];
    }
    for (s = (const struct stub *)r[0]; s->id != -1; s++) {
        u32 n = 0, i, count = s->vector_end - s->vector;
        const u32 *entry;
        if (s->id == 1) { entry = ck_entries; n = 48; k = (struct kern *)(s->data + client); }
        else if (s->id == 2) { entry = cl_entries; n = 183; l = (struct lib *)(s->data + client); }
        else return &unknown;
        if (n > count) n = count;
        for (i = 0; i < count; i++) {
            u32 to = i < n ? entry[i] : (u32)no_function;
            s->vector[i] = 0xEA000000 | (((to - (u32)&s->vector[i] - 8) >> 2) & 0xFFFFFF);
        }
        if (s->id == 1) kv = (u32)s->vector; else lv = (u32)s->vector;
    }
    if (!k) return &unknown;
    mem_set(k, 0, sizeof *k);
    if (l) { mem_set(l, 0, sizeof *l); l->vector = (const u32 *)lv; }
    k->lib = l;
    k->vector = kv;
    if (number == 2) {                          /* the stack of the system */
        k->module = 1;
        c = (struct chunk *)((u32)__builtin_frame_address(0) >> 20 << 20);
        r[0] = r[2];
        r[1] = (u32)c;
        r[6] = 6;                               /* the version, which programs compare */
        c->kern = k;
        c->client = client;
        return 0;
    }
    if (moved) at += (r[5] - r[4] + 3) & ~3u;
    size = (r[6] >> 16) * 1024;
    if (size < 4096) size = 4096;
    if (at + size > r[2]) return &no_room;
    c = (struct chunk *)at;
    mem_set(c, 0, sizeof *c);
    c->mark = CHUNK_MARK;
    c->size = size;
    c->kern = k;
    c->client = client;
    k->root = c;
    r[0] = r[2];
    r[1] = at;
    r[2] = at + size;
    r[6] = 6;                               /* the version, which programs compare */
    return 0;
}

/* ---- starting and ending ---- */

static char *command_line(void);

/* A language of the program. */
struct language { u32 size, start, end; const char *name; u32 init, final, trap, uncaught, event; };

/* The handlers for errors, Escape, the end and callbacks. */
static const u8 which[] = { 6, 9, 11, 7 };
static void handlers(int on)
{
    struct kern *k = K;
    u32 i, r[10];
    void (*const to[])(void) = { ck_error_entry, ck_escape_entry, ck_exit_entry,
                                 ck_callback_entry };
    if (k->installed == on) return;
    k->installed = on;
    for (i = 0; i < 4; i++) {
        r[0] = which[i];
        if (on) {
            k->jumps[i] = 0xE59FF008;           /* ldr pc, [pc, #8] */
            k->jumps[i + 4] = (u32)to[i];
            r[1] = (u32)&k->jumps[i];
            r[2] = (u32)k;
            r[3] = i == 0 ? (u32)&k->error : i == 3 ? (u32)k->regs : 0;
        } else
            mem_copy(r + 1, k->old[i], 12);
        ck_swi(OS_ChangeEnvironment, r, r, 0);
        if (on) mem_copy(k->old[i], r + 1, 12);
    }
}
static void leave(void);
static void init_languages(const u32 *init, u32 *go)
{
    u32 at = init[1];
    while (at < init[2]) {
        const struct language *l = (const struct language *)at;
        if (l->size < 20) break;
        if (l->init) {
            u32 f = ck_call(l->init, 0, 0, 0);
            if (f && go) *go = f;
        }
        at += l->size;
    }
}
void ck_start(const u32 *init, struct chunk *root, u8 *top, u8 *end)
{
    struct kern *k = K;
    u32 go = 0;
    k->init = init;
    k->root = root;
    k->heap = k->brk = (u8 *)(((u32)top + 159 * 4 + 7) & ~7u);
    k->heap_end = (u8 *)((u32)end & ~7u);
    if (k->heap > k->heap_end) k->heap = k->brk = k->heap_end;
    {                                           /* in the first of the 159 words */
        const char *from = command_line();
        u32 i;
        for (i = 0; i < 255 && from[i]; i++) top[i] = (u8)from[i];
        top[i] = 0;
    }
    if (k->module && k->brk + sizeof *k + sizeof *k->lib <= k->heap_end) {
        k->saved = k->brk;                      /* the module goes on with it after the end */
        mem_copy(k->saved, k, sizeof *k);
        if (k->lib) mem_copy(k->saved + sizeof *k, k->lib, sizeof *k->lib);
        k->heap = k->brk += sizeof *k + sizeof *k->lib;
    }
    handlers(1);
    init_languages(init, &go);
    if (go) ck_jump((void *)go, top);
    {
        static const oserror e = { 0x80E60C, "No main program" };
        kn_unhandled(&e);
    }
}
static void leave(void)
{
    struct kern *k = K;
    u8 *saved = k->saved;
    handlers(0);
    if (!saved) return;
    mem_copy(k, saved, sizeof *k);
    if (k->lib) mem_copy(k->lib, saved + sizeof *k, sizeof *k->lib);
    k->saved = 0;
}
void kn_exit(void)
{
    struct kern *k = K;
    u32 r[10] = { 0 };
    if (k->init) {
        const u32 *init = k->init;
        u32 at = init[1];
        k->init = 0;
        while (at < init[2]) {
            const struct language *l = (const struct language *)at;
            if (l->size < 24) break;
            if (l->final) ck_call(l->final, 0, 0, 0);
            at += l->size;
        }
    }
    r[1] = 0x58454241;                          /* "ABEX" */
    r[2] = k->code;
    leave();
    ck_swi(OS_Exit | 0x80000000, r, r, 0);
    for (;;) ;
}
void k_exit(void) { kn_exit(); }
void k_setreturncode(u32 code) { K->code = code; }
void k_exittraphandler(void) { K->trapped = 0; }
void c__clib_finalisemodule(void)
{
    c_io_end();
}

/* ---- the stack ---- */

struct chunk *ck_more_stack(u32 size)
{
    struct kern *k = K;
    struct chunk *c = k->kept, *now = (struct chunk *)((u32)sl - SL_OFFSET);
    size += SL_OFFSET + 1024;
    if (size < 4096) size = 4096;
    if (c && c->size >= size) k->kept = 0;
    else {
        c = k->alloc ? (void *)ck_call((u32)k->alloc, size, 0, 0) : c_malloc(size);
        if (!c) {
            static const oserror full = { 0x80E60D, "Stack overflow" };
            kn_unhandled(&full);
        }
        c->size = size;
        c->free = k->alloc ? k->release : c_free;
    }
    c->mark = CHUNK_MARK;
    c->next = 0;
    c->prev = now;
    c->kern = now->kern;
    c->client = now->client;
    now->next = c;
    return c;
}
void ck_less_stack(struct chunk *c)     /* c has been left; one is kept */
{
    struct kern *k = K;
    struct chunk *old = k->kept;
    if (c->prev) c->prev->next = 0;
    k->kept = c;
    if (old && old->free) ck_call((u32)old->free, (u32)old, 0, 0);
}
/* longjmp: the stack limit will be this one.  The chunks after it can go, but
 * the one in use now has to stay readable: it is the one that is kept. */
void ck_unwind_to(u32 *limit)
{
    struct chunk *c = (struct chunk *)((u32)sl - SL_OFFSET);
    K->trapped = 0;
    if (c->mark != CHUNK_MARK) return;          /* the stack of the system */
    while ((u32)c + SL_OFFSET != (u32)limit && c->prev) {
        struct chunk *before = c->prev;
        ck_less_stack(c);
        c = before;
    }
}
struct chunk *k_current_stack_chunk(void) { return (struct chunk *)((u32)sl - SL_OFFSET); }

/* The registers a function will see when the one at b->fp returns. */
int k_unwind(u32 *b, const char ***language)   /* r4-r9, fp, sp, pc, sl */
{
    static const char *const name = "C";
    const u32 *fp = (const u32 *)(b[6] & 0x03FFFFFC);
    u32 pc, where, *code;
    int i;
    if (!fp) return 0;
    if ((u32)fp < 0x8000 || (u32)fp >= 0x02000000) return -1;
    where = fp[0] & 0x03FFFFFC;                 /* 12 after the store */
    code = (u32 *)(where - 12);
    if (where >= 0x8000 && (code[0] & 0xFFFFD800) == 0xE92DD800) {
        const u32 *p = fp - 4;                  /* the registers stored below fp */
        for (i = 9; i >= 4; i--) if (code[0] >> i & 1) b[i - 4] = *p--;
    }
    pc = fp[-1];
    if ((pc & 0x03FFFFFC) >= 0x03800000) {      /* it had more stack */
        struct chunk *c = (struct chunk *)(b[9] - SL_OFFSET);
        if (c->mark == CHUNK_MARK && c->prev) {
            pc = c->back;
            b[9] = (u32)c->prev + SL_OFFSET;
        }
    }
    b[8] = pc;
    b[7] = fp[-2];
    b[6] = fp[-3];
    if (language) *language = (const char **)&name;
    return b[6] ? 1 : 0;
}
/* The compiler puts the name before a function, and after it its length. */
const char *k_procname(u32 pc)
{
    const u32 *p = (const u32 *)(pc & 0x03FFFFFC);
    int i;
    for (i = 0; i < 4096 && (u32)p > 0x8000; i++, p--)
        if (p[0] >> 16 == 0xFF00 && (p[0] & 0xFFFF) < 256) return (const char *)p - (p[0] & 0xFFFF);
    return 0;
}
const char *k_language(u32 pc) { (void)pc; return "C"; }

/* ---- memory ---- */

void k_register_allocs(void *(*alloc)(u32), void (*release)(void *))
{
    K->alloc = alloc;
    K->release = release;
}
void *k_register_slotextend(int (*f)(int, void **))
{
    void *old = K->extend;
    K->extend = f;
    return old;
}
/* A piece of the memory after the program, in words: at least 2048 if it can,
 * and otherwise as much as there is. */
u32 k_alloc(u32 words, void **block)
{
    struct kern *k = K;
    u32 size;
    if (words < 2048) words = 2048;
    size = (u32)(k->heap_end - k->brk) / 4;
    if (size < words && k->extend) {
        void *p = 0;
        u32 got = ck_call((u32)k->extend, words * 4, (u32)&p, 0);
        if (got >= words * 4) {
            if (p == k->heap_end) k->heap_end += got & ~7u;
            else { *block = p; return got / 4; }
        }
        size = (u32)(k->heap_end - k->brk) / 4;
    }
    if (size > words) size = words;
    size &= ~1u;
    *block = k->brk;
    k->brk += size * 4;
    return size;
}

/* ---- errors ---- */

static void remember(const oserror *e)
{
    struct kern *k = K;
    if (&k->last != e) mem_copy(&k->last, e, sizeof k->last);
    k->have_error = 1;
}
oserror *k_last_oserror(void)
{
    struct kern *k = K;
    if (!k->have_error) return 0;
    k->have_error = 0;
    return &k->last;
}
/* Nobody wants it: the program ends. */
void kn_unhandled(const oserror *e)
{
    struct kern *k = K;
    u32 r[10];
    oserror copy;
    if (k->lib) c_io_end();
    k->init = 0;
    k->code = 1;
    mem_copy(&copy, e, sizeof copy);
    leave();
    r[0] = (u32)&copy;
    ck_swi(OS_GenerateError | 0x80000000, r, r, 0);
    for (;;) ;
}
/* An error of a SWI, or an instruction that went wrong. */
void ck_error(void)
{
    struct kern *k = K;
    u32 n = k->error.e.number;
    int signal = SIGOSERROR;
    if (k->trapped > 2) kn_unhandled(&k->error.e);
    k->trapped++;
    remember(&k->error.e);
    if (n == 0x80000000) signal = SIGILL;
    else if (n > 0x80000000 && n <= 0x80000003) signal = SIGSEGV;
    else if (n == 0x80000020 || (n >= 0x80000200 && n < 0x80000300)) signal = SIGFPE;
    if (k->lib && c_raise(signal) == 0) {
        k->trapped = 0;
        c_exit(1);
    }
    kn_unhandled(&k->error.e);
}
void ck_escape(void)
{
    if (K->lib) c_raise(SIGINT);
}
int k_escape_seen(void)
{
    struct kern *k = K;
    int was = k->escape;
    k->escape = 0;
    return was;
}
void k_raise_error(oserror *e)
{
    u32 r[10];
    if (!e) return;
    r[0] = (u32)e;
    ck_swi(OS_GenerateError | 0x80000000, r, r, 0);
}

/* ---- calls to the system ---- */

oserror *k_swi_c(u32 number, const u32 *in, u32 *out, int *carry)
{
    int e = ck_swi(number, in, out, carry);
    if (!e) return 0;
    remember((const oserror *)e);
    return &K->last;
}
oserror *k_swi(u32 number, const u32 *in, u32 *out) { return k_swi_c(number, in, out, 0); }
oserror *kn_swi(u32 number, const u32 *in, u32 *out) { return k_swi_c(number, in, out, 0); }
int kn_os(u32 number, u32 *r) { return k_swi_c(number, r, r, 0) ? -2 : 0; }

int k_osbyte(int op, int x, int y)
{
    u32 r[10] = { op, x, y };
    int carry = 0;
    if (k_swi_c(OS_Byte, r, r, &carry)) return -2;
    return (r[1] & 255) | (r[2] & 255) << 8 | carry << 16;
}
int k_osrdch(void)
{
    u32 r[10] = { 0 };
    int carry = 0;
    if (k_swi_c(OS_ReadC, r, r, &carry)) return -2;
    return carry ? r[0] == 27 ? -27 : -1 : (int)(r[0] & 255);
}
int k_oswrch(int c)
{
    u32 r[10] = { c };
    return kn_os(OS_WriteC, r);
}
int k_osbget(u32 handle)
{
    u32 r[10] = { 0, handle };
    int carry = 0;
    if (k_swi_c(OS_BGet, r, r, &carry)) return -2;
    return carry ? -1 : (int)(r[0] & 255);
}
int k_osbput(int c, u32 handle)
{
    u32 r[10] = { c, handle };
    return kn_os(OS_BPut, r);
}
int k_osgbpb(int op, u32 handle, u32 *b)       /* address, bytes, position, size, name */
{
    u32 r[10] = { op, handle, b[0], b[1], b[2], b[3], b[4] };
    int carry = 0;
    if (k_swi_c(OS_GBPB, r, r, &carry)) return -2;
    mem_copy(b, r + 2, 20);
    return carry ? -1 : 0;
}
int k_osword(int op, int *data)
{
    u32 r[10] = { op, (u32)data };
    return kn_os(OS_Word, r) ? -2 : (int)r[1];
}
int k_osfind(int op, const char *name)
{
    u32 r[10] = { op, (u32)name };
    return kn_os(OS_Find, r) ? -2 : (int)r[0];
}
int k_osfile(int op, const char *name, u32 *b)
{
    u32 r[10] = { op, (u32)name, b[0], b[1], b[2], b[3] };
    if (kn_os(OS_File, r)) return -2;
    mem_copy(b, r + 2, 16);
    return r[0];
}
int k_osargs(int op, u32 handle, int arg)
{
    u32 r[10] = { op, handle, arg };
    if (kn_os(OS_Args, r)) return -2;
    return op == 0 && !handle ? r[0] : r[2];
}
int k_oscli(const char *s)
{
    u32 r[10] = { (u32)s };
    return kn_os(OS_CLI, r) ? -2 : 1;
}
oserror *k_getenv(const char *name, char *buffer, u32 size)
{
    u32 r[10] = { (u32)name, (u32)buffer, size - 1, 0, 3 };
    oserror *e = kn_swi(OS_ReadVarVal, r, r);
    buffer[e ? 0 : r[2]] = 0;
    return e;
}
oserror *k_setenv(const char *name, const char *value)
{
    u32 r[10] = { (u32)name, (u32)value, value ? str_len(value) : ~0u, 0, 0 };
    return kn_swi(OS_SetVarVal, r, r);
}
static char *command_line(void)
{
    u32 r[10] = { 0 };
    kn_os(OS_GetEnv, r);
    return (char *)r[0];
}
char *kn_command(void)                  /* a copy: another command changes the original */
{
    if (K->root) return (char *)K->root + K->root->size;
    return command_line();
}
char *k_command_string(void) { return kn_command(); }
int k_hostos(void) { return 6; }
int k_fpavailable(void) { return 1; }

int kn_system(char *s, int chain)
{
    struct kern *k = K;
    int result, i;
    u32 was[2][10];
    if (chain) {
        u32 r[10] = { (u32)s };
        handlers(0);
        if (!ck_swi(OS_CLI, r, r, 0)) k->code = 0;
        kn_exit();
    }
    handlers(0);
    for (i = 0; i < 2; i++) {                   /* ck_run changes these */
        was[i][0] = i ? 11 : 6;
        was[i][1] = was[i][2] = was[i][3] = 0;
        ck_swi(OS_ChangeEnvironment, was[i], was[i], 0);
    }
    result = ck_run(s, (u32)k->brk, k);
    for (i = 0; i < 2; i++) ck_swi(OS_ChangeEnvironment, was[i], was[i], 0);
    handlers(1);
    if (result) remember(&k->error.e);
    return result;
}
int k_system(char *s, int chain) { return kn_system(s, chain); }

/* ---- modules ---- */

/* From k_moduleinit, with sl right. */
void ck_module_start(const u32 *init)
{
    K->init = init;
    init_languages(init, 0);
}
/* The module is started as the application, in USR mode without a stack: the
 * root chunk goes to the start of its memory, and the variables are those of
 * the module.  block: its workspace, with the words from +20 and +24 of the
 * stack at +4 and +8. */
void ck_module_enter(struct chunk *c, u32 size, const u32 *block)
{
    mem_set(c, 0, sizeof *c);
    c->mark = CHUNK_MARK;
    c->size = size;
    c->kern = (struct kern *)block[1];
    c->client = block[2];
}
