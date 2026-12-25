/* SPDX-License-Identifier: Apache-2.0
 * clibio.c - the Shared C Library: stdio.h, and the command line.
 *
 * getc() and putc() are macros in programs: they count icnt or ocnt down and
 * use ptr, and call __filbuf or __flsbuf below 0.  So ocnt stays 0 where
 * every character needs attention: on the screen, and in lines.
 *
 * A stream is idle, reading or writing.  pos is the place in the file of
 * base, and the filing system's own pointer is after what was read, or at pos.
 */
#include "clib.h"

#define SPARE 8                         /* for ungetc(), before base */
#define SIZE  4096
enum { FSEEK_SET, FSEEK_CUR, FSEEK_END };

/* ---- the screen and the keyboard ---- */

static void show(const u8 *s, u32 n)
{
    while (n) {
        u32 i = 0, r[10];
        while (i < n && s[i] != '\n') i++;
        if (i) {
            r[0] = (u32)s;
            r[1] = i;
            kn_os(OS_WriteN, r);
        }
        if (i < n) { kn_os(OS_NewLine, r); i++; }
        s += i;
        n -= i;
    }
}

/* ---- streams ---- */

static int wrong(FILE *f)
{
    f->flag |= F_ERR;
    f->icnt = f->ocnt = 0;
    return EOF;
}
static int room(FILE *f)                /* a buffer */
{
    int n = f->flag & F_NONE ? 8 : f->bufsiz ? f->bufsiz : f->flag & F_TTY ? 256 : SIZE;
    u8 *p;
    if (f->base) return 1;
    p = c_malloc(n + SPARE);
    if (!p && n > 256) p = c_malloc((n = 256) + SPARE);
    if (!p) return 0;
    f->base = f->ptr = p + SPARE;
    f->bufsiz = n;
    f->flag |= F_MINE;
    return 1;
}
static void drop(FILE *f)               /* the buffer */
{
    if (f->flag & F_MINE) c_free(f->base - SPARE);
    f->flag &= ~F_MINE;
    f->base = f->ptr = 0;
}
static int seek(FILE *f, int to)        /* the filing system's pointer */
{
    u32 r[10] = { 1, f->file, to };
    f->pos = to;
    return kn_os(OS_Args, r);
}
static int out(FILE *f, const u8 *s, u32 n)
{
    u32 b[5] = { (u32)s, n, 0, 0, 0 };
    if (f->flag & F_TTY) { show(s, n); return 0; }
    if (f->flag & F_APPEND) {
        u32 r[10] = { 2, f->file };
        kn_os(OS_Args, r);
        if (r[2] != (u32)f->pos) seek(f, r[2]);
    }
    if (k_osgbpb(2, f->file, b)) return wrong(f);
    f->pos += n;
    return 0;
}
static int flush(FILE *f)
{
    u32 n = f->ptr - f->base;
    if (!(f->flag & F_WRITING)) return 0;
    f->ptr = f->base;
    f->ocnt = f->flag & (F_NONE | F_LINE | F_TTY) ? 0 : f->bufsiz;
    return n ? out(f, f->base, n) : 0;
}
static void idle(FILE *f)               /* what was read ahead is forgotten */
{
    if (f->flag & F_READING && !(f->flag & F_TTY)) {
        int at = f->pos + (f->ptr - f->base);
        seek(f, at < 0 ? 0 : at);
    }
    if (f->flag & F_WRITING) flush(f);
    f->flag &= ~(F_READING | F_WRITING);
    f->icnt = f->ocnt = 0;
    f->ptr = f->base;
}
static int to_write(FILE *f)
{
    if ((f->flag & (F_OPEN | F_WRITE)) != (F_OPEN | F_WRITE)) { wrong(f); return 0; }
    if (f->flag & F_WRITING) return 1;
    if (!room(f)) { wrong(f); return 0; }
    idle(f);
    f->flag = (f->flag & ~F_EOF) | F_WRITING;
    f->ocnt = f->flag & (F_NONE | F_LINE | F_TTY) ? 0 : f->bufsiz;
    return 1;
}
static int to_read(FILE *f)
{
    if ((f->flag & (F_OPEN | F_READ)) != (F_OPEN | F_READ)) { wrong(f); return 0; }
    if (f->flag & F_READING) return 1;
    if (!room(f)) { wrong(f); return 0; }
    idle(f);
    f->flag |= F_READING;
    return 1;
}
static int load(FILE *f)                /* the next piece: 0 at the end */
{
    int n = f->flag & F_NONE ? 1 : f->bufsiz, got;
    f->pos += f->ptr - f->base;
    f->ptr = f->base;
    f->icnt = 0;
    if (f->flag & F_EOF && !(f->flag & F_TTY)) return 0;
    if (f->flag & F_TTY) {
        u32 r[10] = { (u32)f->base, f->bufsiz - 1, 4, 255 };
        int carry = 0;
        c_fflush(&LIB->file[1]);
        if (k_swi_c(OS_ReadLine, r, r, &carry)) { wrong(f); return 0; }
        if (carry || (r[1] && f->base[r[1] - 1] == 4)) { f->flag |= F_EOF; return 0; }
        f->base[r[1]] = '\n';
        got = r[1] + 1;
    } else {
        u32 b[5] = { (u32)f->base, n, 0, 0, 0 };
        if (k_osgbpb(4, f->file, b) == -2) { wrong(f); return 0; }
        got = n - b[1];
        if (got <= 0) { f->flag |= F_EOF; return 0; }
    }
    f->icnt = got;
    return got;
}

int c___filbuf(FILE *f)
{
    f->icnt = 0;
    if (!to_read(f) || !load(f)) return EOF;
    f->icnt--;
    return *f->ptr++;
}
int c_fgetc(FILE *f)
{
    if (f->icnt > 0) { f->icnt--; return *f->ptr++; }
    return c___filbuf(f);
}
int c___flsbuf(int c, FILE *f)
{
    u8 b = (u8)c;
    f->ocnt = 0;
    if (!to_write(f)) return EOF;
    if (f->flag & (F_TTY | F_NONE)) return out(f, &b, 1) ? EOF : b;
    if (f->ptr - f->base >= f->bufsiz && flush(f)) return EOF;
    *f->ptr++ = b;
    if (f->flag & F_LINE) { if (b == '\n' && flush(f)) return EOF; }
    else f->ocnt = f->bufsiz - (f->ptr - f->base);
    return b;
}
int c_fputc(int c, FILE *f)
{
    if (f->ocnt > 0) { f->ocnt--; return *f->ptr++ = (u8)c; }
    return c___flsbuf(c, f);
}
int c_getchar(void) { return c_fgetc(&LIB->file[0]); }
int c_putchar(int c) { return c_fputc(c, &LIB->file[1]); }
int c_ungetc(int c, FILE *f)
{
    if (c == EOF || !to_read(f) || f->ptr <= f->base - SPARE) return EOF;
    *--f->ptr = (u8)c;
    f->icnt++;
    f->flag &= ~F_EOF;
    return (u8)c;
}

u32 c_fwrite(const u8 *s, u32 size, u32 count, FILE *f)
{
    u32 n = size * count, left = n;
    if (!n || !to_write(f)) return 0;
    if (f->flag & (F_TTY | F_NONE)) return out(f, s, n) ? 0 : count;
    while (left) {
        u32 fits = f->bufsiz - (f->ptr - f->base);
        if (f->ptr == f->base && left >= (u32)f->bufsiz) {      /* past the buffer */
            if (out(f, s, left)) break;
            left = 0;
            continue;
        }
        if (fits > left) fits = left;
        mem_copy(f->ptr, s, fits);
        f->ptr += fits;
        s += fits;
        left -= fits;
        if (f->ptr - f->base >= f->bufsiz && flush(f)) break;
    }
    if (f->flag & F_LINE) flush(f);
    else f->ocnt = f->bufsiz - (f->ptr - f->base);
    return left ? (n - left) / size : count;
}
u32 c_fread(u8 *to, u32 size, u32 count, FILE *f)
{
    u32 n = size * count, left = n;
    if (!n) return 0;
    if (f->icnt < 0) f->icnt = 0;
    if (!to_read(f)) return 0;
    while (left) {
        u32 has = f->icnt;
        if (!has) {
            if (left >= (u32)f->bufsiz && !(f->flag & (F_TTY | F_EOF))) {
                u32 b[5] = { (u32)to, left, 0, 0, 0 }, got;
                f->pos += f->ptr - f->base;
                f->ptr = f->base;
                if (k_osgbpb(4, f->file, b) == -2) { wrong(f); break; }
                got = left - b[1];
                f->pos += got;
                to += got;
                left = b[1];
                if (left) { f->flag |= F_EOF; break; }
                continue;
            }
            if (!load(f)) break;
            continue;
        }
        if (has > left) has = left;
        mem_copy(to, f->ptr, has);
        f->ptr += has;
        f->icnt -= has;
        to += has;
        left -= has;
    }
    return left ? (n - left) / size : count;
}
int c_fputs(const char *s, FILE *f)
{
    u32 n = str_len(s);
    return n && c_fwrite((const u8 *)s, 1, n, f) != n ? EOF : 0;
}
int c_puts(const char *s)
{
    FILE *f = &LIB->file[1];
    return c_fputs(s, f) == EOF ? EOF : c_fputc('\n', f);
}
char *c_fgets(char *to, int n, FILE *f)
{
    char *t = to;
    int c = 0;
    while (--n > 0) {
        c = c_fgetc(f);
        if (c == EOF) break;
        *t++ = (char)c;
        if (c == '\n') break;
    }
    if (c == EOF && (t == to || f->flag & F_ERR)) return 0;
    *t = 0;
    return to;
}
char *c_gets(char *to)
{
    char *t = to;
    int c;
    while ((c = c_getchar()) != EOF && c != '\n') *t++ = (char)c;
    if (c == EOF && t == to) return 0;
    *t = 0;
    return to;
}

/* ---- opening and closing ---- */

static int same(const char *a, const char *b)
{
    for (; *b; a++, b++) if (*a != *b && (*a | 32) != *b) return 0;
    return !*a;
}
static int is_tty(const char *s)
{
    return same(s, ":tt") || same(s, "tt:") || same(s, "vdu:") || same(s, "rawvdu:")
        || same(s, "kbd:") || same(s, "rawkbd:");
}
static FILE *start(FILE *f, const char *name, const char *mode)
{
    int flags, plus = mode[1] == '+' || (mode[1] && mode[2] == '+');
    int text = mode[1] != 'b' && !(mode[1] && mode[2] == 'b'), handle = 0;
    mem_set(f, 0, sizeof *f);
    switch (mode[0]) {
    case 'r': flags = F_READ; break;
    case 'w': flags = F_WRITE; break;
    case 'a': flags = F_WRITE | F_APPEND; break;
    default: return 0;
    }
    if (plus) flags |= F_READ | F_WRITE;
    if (is_tty(name)) flags = (flags & ~F_APPEND) | F_TTY;
    else {
        if (mode[0] != 'w') {
            handle = k_osfind(flags & F_WRITE ? 0xCF : 0x4F, name);
            if (handle <= 0 && mode[0] == 'r') return 0;
        }
        if (handle <= 0) {
            u32 b[4] = { text ? 0xFFF : 0xFFD, 0, 0, 0 };
            handle = k_osfile(11, name, b) == -2 ? 0 : k_osfind(0xCF, name);
            if (handle <= 0) handle = k_osfind(0x83, name);
            if (handle <= 0) return 0;
        }
        if (flags & F_APPEND) {
            u32 r[10] = { 2, handle };
            f->file = handle;
            kn_os(OS_Args, r);
            seek(f, r[2]);
        }
        flags |= F_FULL;
    }
    f->file = handle;
    f->flag = flags | F_OPEN;
    return f;
}
FILE *c_fopen(const char *name, const char *mode)
{
    int i;
    for (i = 3; i < FILES; i++)
        if (!(LIB->file[i].flag & F_OPEN)) return start(&LIB->file[i], name, mode);
    return 0;
}
static char *temp_name(FILE *f) { return (char *)LIB->names[(f - LIB->file) % 3]; }
int c_fclose(FILE *f)
{
    int bad = 0;
    if (!(f->flag & F_OPEN)) return EOF;
    if (f->flag & F_WRITING) flush(f);
    bad = f->flag & F_ERR;
    drop(f);
    if (f->file) {
        u32 r[10] = { 0, f->file };
        if (kn_os(OS_Find, r)) bad = 1;
    }
    if (f->flag & F_DELETE) c_remove(temp_name(f));
    f->flag = f->icnt = f->ocnt = 0;
    f->file = 0;
    return bad ? EOF : 0;
}
FILE *c_freopen(const char *name, const char *mode, FILE *f)
{
    c_fclose(f);
    return start(f, name, mode);
}
int c_fflush(FILE *f)
{
    int i, bad = 0;
    if (!f) {
        for (i = 0; i < FILES; i++)
            if (LIB->file[i].flag & F_OPEN && flush(&LIB->file[i])) bad = EOF;
        return bad;
    }
    if (!(f->flag & F_OPEN)) return EOF;
    if (f->flag & F_READING && !(f->flag & F_TTY)) { idle(f); return 0; }
    return flush(f);
}
int c_setvbuf(FILE *f, u8 *buffer, int type, u32 size)
{
    if (type != F_FULL && type != F_LINE && type != F_NONE) return 1;
    idle(f);
    drop(f);
    f->flag = (f->flag & ~(F_FULL | F_LINE | F_NONE)) | type;
    f->bufsiz = 0;
    if (type != F_NONE) {
        if (buffer && size > 2 * SPARE) {
            f->base = f->ptr = buffer + SPARE;
            f->bufsiz = size - SPARE;
        } else if (size >= 64)
            f->bufsiz = size;
    }
    return 0;
}
void c_setbuf(FILE *f, u8 *buffer)
{
    c_setvbuf(f, buffer, buffer ? F_FULL : F_NONE, buffer ? SIZE : 0);
}

/* ---- the place ---- */

int c_ftell(FILE *f)
{
    if (f->flag & F_TTY || !(f->flag & F_OPEN)) { errno = EDOM; return -1; }
    if (f->flag & F_WRITING && f->flag & F_APPEND) flush(f);
    return f->pos + (f->ptr - f->base);
}
int c_fseek(FILE *f, int to, int from)
{
    if (f->flag & F_TTY || !(f->flag & F_OPEN)) return 1;
    if (f->icnt < 0) f->icnt = 0;
    if (from == FSEEK_CUR) to += c_ftell(f);
    if (f->flag & F_READING && from != FSEEK_END && to >= f->pos
        && to <= f->pos + (f->ptr - f->base) + f->icnt) {       /* it is in the buffer */
        u8 *p = f->base + (to - f->pos);
        f->icnt += f->ptr - p;
        f->ptr = p;
        f->flag &= ~F_EOF;
        return 0;
    }
    if (flush(f)) return 1;
    if (from == FSEEK_END) {
        u32 r[10] = { 2, f->file };
        if (kn_os(OS_Args, r)) return 1;
        to += r[2];
    }
    f->flag &= ~(F_READING | F_WRITING | F_EOF);
    f->icnt = f->ocnt = 0;
    f->ptr = f->base;
    if (to < 0) return 1;
    return seek(f, to) ? 1 : 0;
}
int c_fgetpos(FILE *f, int *p)
{
    int at = c_ftell(f);
    if (at < 0) return 1;
    *p = at;
    return 0;
}
int c_fsetpos(FILE *f, const int *p) { return c_fseek(f, *p, FSEEK_SET); }
void c_clearerr(FILE *f) { f->flag &= ~(F_ERR | F_EOF); }
void c_rewind(FILE *f) { c_fseek(f, 0, FSEEK_SET); c_clearerr(f); }
int c_feof(FILE *f) { return f->flag & F_EOF; }
int c_ferror(FILE *f) { return f->flag & F_ERR; }
void c_perror(const char *s)
{
    FILE *f = &LIB->file[2];
    if (s && *s) { c_fputs(s, f); c_fputs(": ", f); }
    c_fputs(c_strerror(errno), f);
    c_fputc('\n', f);
}

/* ---- files ---- */

int c_remove(const char *name)
{
    u32 b[4] = { 0, 0, 0, 0 };
    return k_osfile(6, name, b) <= 0;
}
int c_rename(const char *from, const char *to)
{
    u32 r[10] = { 25, (u32)from, (u32)to };
    return kn_os(OS_FSControl, r) ? 1 : 0;
}
char *c_tmpnam(char *to)
{
    struct lib *l = LIB;
    static const char set[] = "0123456789abcdef";
    u32 n, r[10] = { 0 };
    char *t;
    if (!to) to = l->temp_name;
    kn_os(OS_ReadMonotonicTime, r);
    n = (r[0] << 8) + ++l->temps;
    c_strcpy(to, k_getenv("Wimp$ScrapDir", l->number, 100) || !l->number[0] ? "" : "<Wimp$ScrapDir>.");
    t = to + str_len(to);
    c_strcpy(t, "c00000000");
    for (t += 8; n; n >>= 4) *t-- = set[n & 15];
    return to;
}
FILE *c_tmpfile(void)
{
    struct lib *l = LIB;
    FILE *f;
    char *name;
    int i;
    for (i = 3; i < FILES && l->file[i].flag & F_OPEN; i++) ;
    if (i == FILES) return 0;
    name = temp_name(&l->file[i]);
    for (f = &l->file[3]; f < &l->file[FILES]; f++)     /* the name is in use */
        if (f->flag & F_DELETE && temp_name(f) == name) return 0;
    c_tmpnam(name);
    f = c_fopen(name, "wb+");
    if (f) f->flag |= F_DELETE;
    return f;
}

void c_io_start(void)
{
    FILE *f = LIB->file;
    f[0].flag = F_OPEN | F_READ | F_TTY | F_LINE;
    f[1].flag = f[2].flag = F_OPEN | F_WRITE | F_TTY | F_LINE;
}
void c_io_end(void)
{
    int i;
    for (i = 0; i < FILES; i++) if (LIB->file[i].flag & F_OPEN) c_fclose(&LIB->file[i]);
}

/* ---- the command line ---- */

/* The main program: line is the command, with its name first. */
void c_main(const char *line, int (*program)(int, char **))
{
    u32 n = str_len(line), count = 0;
    char *to = c_malloc(n + 2), **argv = c_malloc((n / 2 + 3) * 4);
    FILE *f = LIB->file;
    if (!to || !argv) {
        static const oserror no_room = { 0x80E60B, "Not enough memory for the C library" };
        kn_unhandled(&no_room);
    }
    for (;;) {
        char *word = to;
        int quote = 0, redirect = 0;    /* 1 <, 2 >, 3 >>, + 4: stream 2, 8: both */
        while (*line == ' ') line++;
        if ((u8)*line < 32) break;
        if (count) {
            if (line[0] == '2' && line[1] == '>') { redirect = 4; line++; }
            if (*line == '<') { redirect = 1; line++; }
            else if (*line == '>') {
                redirect += 2;
                if (*++line == '>') { redirect++; line++; }
                else if (*line == '&') { redirect |= 8; line++; }
            }
            if (redirect) while (*line == ' ') line++;
        }
        for (; (u8)*line >= 32 && (quote || *line != ' '); line++) {
            if (quote ? *line == quote : *line == '"' || *line == '\'') {
                quote = quote ? 0 : *line;
                continue;
            }
            if (quote && *line == '\\' && (line[1] == quote || line[1] == '\\')) line++;
            *to++ = *line;
        }
        *to++ = 0;
        if (redirect) {
            FILE *s = redirect == 1 ? &f[0] : redirect & 4 ? &f[2] : &f[1];
            if (!c_freopen(word, redirect == 1 ? "r" : redirect & 1 ? "a" : "w", s)) {
                f[2].flag = F_OPEN | F_WRITE | F_TTY | F_LINE;
                c_fputs("Could not open ", &f[2]);
                c_fputs(word, &f[2]);
                c_fputc('\n', &f[2]);
                c_exit(1);
            }
            if (redirect & 8) { c_fclose(&f[2]); f[2] = f[1]; f[2].flag |= F_NONE; f[1].flag |= F_NONE; }
            to = word;
        } else
            argv[count++] = word;
    }
    argv[count] = 0;
    c_exit(ck_call((u32)program, count, (u32)argv, 0));
}
