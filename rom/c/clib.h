/* SPDX-License-Identifier: Apache-2.0
 * clib.h - the Shared C Library: what its parts share.
 *
 * Written from chapter 83 of the RISC OS Programmer's Reference Manual and the
 * C standard of 1989.  Programs jump into the library through tables, which
 * SharedCLibrary_LibInitAPCS_R fills with branches to the entries in
 * clibmod.S.  The library runs on the stack of the program, with its register
 * conventions (APCS-R): r10 is the limit of the stack, and the condition flags
 * are kept, for which build.sh changes the returns the compiler makes.
 *
 * The stack may have only 512 bytes left, so frames have to be small, or the
 * entry in clibmod.S asks for more.  The variables are in the program: 540
 * bytes below r10 is the address of struct kern.
 */
#ifndef CLIB_H
#define CLIB_H
#include "sys.h"

typedef unsigned long long u64;
typedef __builtin_va_list va_list;
#define va_start(v, l) __builtin_va_start(v, l)
#define va_arg(v, t)   __builtin_va_arg(v, t)

/* A double as the program passes it: the word with the exponent first. */
typedef struct { u32 hi, lo; } dbl;
typedef u64 dret;                       /* the same in r0 and r1 */

/* ---- stdio.h ---- */
typedef struct {
    u8 *ptr;                            /* getc() and putc() are macros that */
    int icnt, ocnt, flag;               /* use these */
    u8 *base;
    int file;
    int pos;                            /* of the start of the buffer */
    int bufsiz;
    int signature;
    int extra;                          /* a character that was put back + 1 */
} FILE;
enum { F_READ = 1, F_WRITE = 2, F_OPEN = 4, F_APPEND = 8, F_MINE = 0x10, F_TTY = 0x20,
       F_EOF = 0x40, F_ERR = 0x80, F_FULL = 0x100, F_LINE = 0x200, F_NONE = 0x400,
       F_READING = 0x800, F_WRITING = 0x1000, F_DELETE = 0x2000, F_BUFFER = 0x4000 };
#define FILES 16
#define EOF (-1)

struct tm { int sec, min, hour, mday, mon, year, wday, yday, isdst; };

/* ---- the variables ---- */
struct chunk {                          /* of the stack */
    u32 mark;
    struct chunk *next, *prev;
    u32 size;
    void (*free)(void *);
    struct kern *kern;                  /* 540 below the limit */
    u32 client;                         /* what a module adds to addresses */
    u32 back;                           /* where the function really returns */
    u32 spare[4];
};
#define CHUNK_MARK 0xF60690FFu
#define SL_OFFSET 560

struct free { u32 size; struct free *next; };   /* of the heap; size with it */

struct lib {                            /* at most 0xB48 bytes */
    int err;                            /* errno */
    FILE file[FILES];                   /* 0x004: stdin, stdout, stderr */
    u32 unused[3];
    u8 ctype[260];                      /* 0x290 */
    const u32 *vector;                  /* of the program */
    void (*handler[12])(int);           /* signals */
    void (*at_exit[33])(void);
    int exits;
    u32 seed;
    char *token;                        /* strtok */
    struct tm tm;
    char time_text[32];
    char temp_name[24];
    int temps;
    char error_text[40];
    u32 start;                          /* clock() */
    char *line;                         /* the keyboard: a line and what is left */
    int line_at, line_len;
    u32 conv[12];                       /* localeconv */
    char number[400];                   /* printf: digits */
    u8 names[3][40];                    /* tmpfile */
};
struct kern {                           /* at most 0x31C bytes */
    struct lib *lib;
    const u32 *init;                    /* image base, languages, their end */
    u32 module;                         /* not 0: a module's */
    u8 *heap, *brk, *heap_end;
    struct free *free;
    struct chunk *root, *kept;
    int code, installed, escape, trapped;
    void *(*alloc)(u32);
    void (*release)(void *);
    int (*extend)(int, void **);
    u32 vector;                         /* kernel entries of the program */
    u32 old[6][3];                      /* handlers before */
    int have_error;
    oserror last;
    struct { u32 pc; oserror e; } error;        /* the error handler's */
    u32 regs[17];                       /* the callback's */
    u8 *saved;                          /* a module runs as a program: what was here */
    u32 jumps[8];                       /* to the handlers, which have to be in RAM */
};
register u32 *sl __asm__("r10");
#define K   (*(struct kern **)(sl - 135))
#define LIB (K->lib)
#define errno (LIB->err)
enum { EDOM = 1, ERANGE, ESIGNUM };

/* ctype.h */
enum { C_SPACE = 1, C_PUNCT = 2, C_BLANK = 4, C_LOWER = 8, C_UPPER = 16, C_DIGIT = 32,
       C_CNTRL = 64, C_HEX = 128 };
#define IS(c, what) (LIB->ctype[(u8)(c)] & (what))

/* signal.h */
enum { SIGABRT = 1, SIGFPE, SIGILL, SIGINT, SIGSEGV, SIGTERM, SIGSTAK, SIGUSR1, SIGUSR2,
       SIGOSERROR };

/* ---- clibmod.S ---- */
int   ck_swi(u32 number, const u32 *in, u32 *out, int *carry);  /* 0 or an error */
u32   ck_call(u32 f, u32 r0, u32 r1, u32 r2);   /* a function of the program */
void  ck_jump(void *f, void *stack) __attribute__((noreturn));
extern const u32 ck_entries[], cl_entries[];
void  ck_error_entry(void), ck_escape_entry(void), ck_exit_entry(void), ck_callback_entry(void);
void  c_ctype_make(void);
int   ck_run(char *command, u32 limit, struct kern *k);  /* a command as a child */

/* ---- clibkern.c ---- */
oserror *kn_swi(u32 number, const u32 *in, u32 *out);
int   kn_os(u32 number, u32 *r);        /* 0, or -2 after an error */
void  kn_exit(void) __attribute__((noreturn));
int   kn_system(char *s, int chain);
char *kn_command(void);
void  kn_unhandled(const oserror *e) __attribute__((noreturn));
extern const oserror ck_div0;
void  k_raise_error(oserror *e);
u32   k_alloc(u32 words, void **block);
oserror *k_getenv(const char *name, char *buffer, u32 size);
int   k_unwind(u32 *b, const char ***language);
const char *k_procname(u32 pc);

int   k_osgbpb(int op, u32 handle, u32 *b);
int   k_osword(int op, int *data);
int   k_osfind(int op, const char *name);
int   k_osfile(int op, const char *name, u32 *b);
oserror *k_swi_c(u32 number, const u32 *in, u32 *out, int *carry);

/* ---- the C functions ---- */
void *c_malloc(u32 n);
void  c_free(void *p);
void *c_realloc(void *p, u32 n);
void  c_exit(int code) __attribute__((noreturn));
int   c_raise(int n);
char *c_strerror(int n);
int   c_fflush(FILE *f);
int   c_fclose(FILE *f);
int   c_fputc(int c, FILE *f);
int   c_fgetc(FILE *f);
int   c_ungetc(int c, FILE *f);
int   c_fputs(const char *s, FILE *f);
FILE *c_freopen(const char *name, const char *mode, FILE *f);
int   c_vfprintf(FILE *f, const char *s, va_list v);
int   c_vsprintf(char *to, const char *s, va_list v);
int   c_remove(const char *name);
void  c_io_start(void), c_io_end(void);
u32   c_strtoul(const char *s, char **end, int base);
u32   c_strlen(const char *s);
int   c_strcmp(const char *a, const char *b);
char *c_strcpy(char *to, const char *from);
#endif
