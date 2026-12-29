/* SPDX-License-Identifier: Apache-2.0
 * basic.h - the BASIC interpreter: what its parts share.
 *
 * Written from the public descriptions of BBC BASIC V only.  BASIC is an
 * application: its variables are at &8000 and the program is at PAGE, &8F00.
 *
 *   PAGE  program  TOP = LOMEM  variables ->        LIMIT  frames ->  <- stack  HIMEM
 *
 * r9 is the place in the program that is being executed, everywhere.
 */
#ifndef BASIC_H
#define BASIC_H
#include "sys.h"
#include "fp.h"

register const u8 *pc __asm__("r9");

enum { V_INT, V_FP, V_STR, V_ARRAY };           /* what a value is */

typedef struct {
    int t;
    union { int i; fp f; struct { char *p; int len; } s; struct array *a; } u;
    int et;                                     /* array: L_* of its elements */
} val;

typedef struct { char *p; u8 len, room, x, y; } strvar;     /* room * 4 bytes */

/* The pointer is to the sizes, with a 0 and the total after them, as machine
 * code called by CALL expects. */
typedef struct array { int size[1]; } array;
#define DIMS(a)  ((a)->size[-2])
#define TOTAL(a) ((a)->size[-1])
#define ARRAY_DATA(a) ((u8 *)((a)->size + DIMS(a) + 2))

enum { L_NONE, L_INT, L_FP, L_STR, L_BYTE, L_TEXT, L_REAL,     /* the last 3: ? $ | */
       L_INTS, L_FPS, L_STRS };                 /* whole arrays */
typedef struct { int k; void *a; } lval;

typedef struct var { struct var *next; u8 kind, len; char name[1]; } var;

/* ---- workspace, in basic.c ---- */
extern int      vint[27];                       /* @% A% to Z% */
extern u8      *page, *top, *lomem, *himem, *heap, *limit;
extern int      guess;                          /* unknown variables are P% */
extern int      opt;                            /* assembler */
extern u32      count, width;
extern char     line[256], text[256];
extern volatile u8 escape;

void error(int number, const char *what) __attribute__((noreturn));
void fail(const oserror *e);                    /* if there is one */
void syntax(void) __attribute__((noreturn));

/* ---- expressions ---- */
void expr(val *v);
int  expr_int(void);
void expr_str(val *v);                          /* a string */
char *expr_name(void);                          /* and with a 0 after it */
int  to_int(const val *v);
fp   to_fp(const val *v);
static inline int spaces(void)                  /* skips them -> next byte */
{
    while (*pc == ' ') pc++;
    return *pc;
}
int  comma(void);                               /* skips one if there is one */
void need(int c);
char *temp(int len);
int  number_text(const val *v, char *out, int format);
int  lvalue(lval *l, int make);                 /* 0: there is none */
void load(const lval *l, val *v);
void store(const lval *l, const val *v);
int  at_end(void);                              /* of a statement */
void *claim(u32 n);                             /* from the heap, word aligned */
int  name_char(int c);
int  sound_call(int number, int r0, int r1, int r2, int r3);   /* a SWI -> r0 */

extern u8 *sink;                                /* not 0: text goes there, up to limit */
void put(int c);
void put_text(const char *s);
void put_int(int n);
void newline(void);

/* ---- tokens.c ---- */
int  tokenise(const char *from, u8 *to);        /* -> length, with the 13 */
void list_line(const u8 *p, int len, int options);
int  line_ref(const u8 *p);                     /* after the &8D */
void put_line_ref(u8 *p, int n);
int  skip_token(const u8 *p);                   /* -> its length */
int  token_text(int t, char *to);               /* the word of a one byte token */

/* ---- assembler.c ---- */
void assemble(void);
void end_of_statement(void);

enum {
    T_OTHERWISE = 0x7F, T_AND, T_DIV, T_EOR, T_MOD, T_OR, T_ERROR, T_LINE,
    T_OFF, T_STEP, T_SPC, T_TAB, T_ELSE, T_THEN, T_LINENO, T_OPENIN, T_PTR,
    T_PAGE, T_TIME, T_LOMEM, T_HIMEM, T_ABS, T_ACS, T_ADVAL, T_ASC, T_ASN,
    T_ATN, T_BGET, T_COS, T_COUNT, T_DEG, T_ERL, T_ERR, T_EVAL, T_EXP, T_EXT,
    T_FALSE, T_FN, T_GET, T_INKEY, T_INSTR, T_INT, T_LEN, T_LN, T_LOG, T_NOT,
    T_OPENUP, T_OPENOUT, T_PI, T_POINT, T_POS, T_RAD, T_RND, T_SGN, T_SIN,
    T_SQR, T_TAN, T_TO, T_TRUE, T_USR, T_VAL, T_VPOS, T_CHRS, T_GETS,
    T_INKEYS, T_LEFTS, T_MIDS, T_RIGHTS, T_STRS, T_STRINGS, T_EOF, T_ESCFN,
    T_ESCCOM, T_ESCST, T_WHEN, T_OF, T_ENDCASE, T_BELSE, T_ENDIF, T_ENDWHILE,
    T_LPTR, T_LPAGE, T_LTIME, T_LLOMEM, T_LHIMEM, T_SOUND, T_BPUT, T_CALL,
    T_CHAIN, T_CLEAR, T_CLOSE, T_CLG, T_CLS, T_DATA, T_DEF, T_DIM, T_DRAW,
    T_END, T_ENDPROC, T_ENVELOPE, T_FOR, T_GOSUB, T_GOTO, T_GCOL, T_IF,
    T_INPUT, T_LET, T_LOCAL, T_MODE, T_MOVE, T_NEXT, T_ON, T_VDU, T_PLOT,
    T_PRINT, T_PROC, T_READ, T_REM, T_REPEAT, T_REPORT, T_RESTORE, T_RETURN,
    T_RUN, T_STOP, T_COLOUR, T_TRACE, T_UNTIL, T_WIDTH, T_OSCLI
};
enum { F_SUM = 0x8E, F_BEAT };
enum { C_APPEND = 0x8E, C_AUTO, C_CRUNCH, C_DELETE, C_EDIT, C_HELP, C_LIST,
       C_LOAD, C_LVAR, C_NEW, C_OLD, C_RENUMBER, C_SAVE, C_TEXTLOAD,
       C_TEXTSAVE, C_TWIN, C_TWINO, C_INSTALL };
enum { S_CASE = 0x8E, S_CIRCLE, S_FILL, S_ORIGIN, S_POINT, S_RECTANGLE,
       S_SWAP, S_WHILE, S_WAIT, S_MOUSE, S_QUIT, S_SYS, S_INSTALL, S_LIBRARY,
       S_TINT, S_ELLIPSE, S_BEATS, S_TEMPO, S_VOICES, S_VOICE, S_STEREO,
       S_OVERLAY };
#endif
