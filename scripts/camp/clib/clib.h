/* SPDX-License-Identifier: Apache-2.0
 * clib.h - the C library as the test programs use it.
 */
typedef unsigned int size_t;
typedef unsigned char u8;
typedef unsigned int u32;
typedef __builtin_va_list va_list;
#define va_start(v, l) __builtin_va_start(v, l)
#define va_end(v)      __builtin_va_end(v)
#define NULL ((void *)0)
#define EOF (-1)

typedef struct { u8 *ptr; int icnt, ocnt, flag, more[6]; } FILE;
extern FILE stdin[], stdout[], stderr[];
extern int errno;
enum { EDOM = 1, ERANGE, ESIGNUM };

int printf(const char *, ...), sprintf(char *, const char *, ...);
int fprintf(FILE *, const char *, ...), scanf(const char *, ...);
int fscanf(FILE *, const char *, ...), sscanf(const char *, const char *, ...);
int vprintf(const char *, va_list), vfprintf(FILE *, const char *, va_list);
int vsprintf(char *, const char *, va_list);
FILE *fopen(const char *, const char *), *freopen(const char *, const char *, FILE *);
FILE *tmpfile(void);
int fclose(FILE *), fflush(FILE *), setvbuf(FILE *, char *, int, size_t);
void setbuf(FILE *, char *);
int fgetc(FILE *), fputc(int, FILE *), ungetc(int, FILE *), putchar(int), getchar(void);
int __filbuf(FILE *), __flsbuf(int, FILE *);
#define getc(p)    (--(p)->icnt >= 0 ? *(p)->ptr++ : __filbuf(p))
#define putc(c, p) (--(p)->ocnt >= 0 ? (*(p)->ptr++ = (u8)(c)) : __flsbuf(c, p))
char *fgets(char *, int, FILE *), *gets(char *);
int fputs(const char *, FILE *), puts(const char *);
size_t fread(void *, size_t, size_t, FILE *), fwrite(const void *, size_t, size_t, FILE *);
int fseek(FILE *, long, int);
long ftell(FILE *);
void rewind(FILE *), clearerr(FILE *), perror(const char *);
int fgetpos(FILE *, long *), fsetpos(FILE *, const long *);
int feof(FILE *), ferror(FILE *), remove(const char *), rename(const char *, const char *);
char *tmpnam(char *);

void *memcpy(void *, const void *, size_t), *memmove(void *, const void *, size_t);
void *memset(void *, int, size_t), *memchr(const void *, int, size_t);
int memcmp(const void *, const void *, size_t), strcmp(const char *, const char *);
int strncmp(const char *, const char *, size_t), strcoll(const char *, const char *);
char *strcpy(char *, const char *), *strncpy(char *, const char *, size_t);
char *strcat(char *, const char *), *strncat(char *, const char *, size_t);
char *strchr(const char *, int), *strrchr(const char *, int), *strstr(const char *, const char *);
char *strpbrk(const char *, const char *), *strtok(char *, const char *), *strerror(int);
size_t strlen(const char *), strspn(const char *, const char *);
size_t strcspn(const char *, const char *), strxfrm(char *, const char *, size_t);

int isalnum(int), isalpha(int), iscntrl(int), isdigit(int), isgraph(int), islower(int);
int isprint(int), ispunct(int), isspace(int), isupper(int), isxdigit(int);
int tolower(int), toupper(int);

typedef struct { int quot, rem; } div_t;
void *malloc(size_t), *calloc(size_t, size_t), *realloc(void *, size_t);
void free(void *);
int atoi(const char *), abs(int), rand(void), system(const char *), atexit(void (*)(void));
long strtol(const char *, char **, int);
unsigned long strtoul(const char *, char **, int);
double atof(const char *), strtod(const char *, char **);
div_t div(int, int);
void srand(unsigned), abort(void) __attribute__((noreturn)), exit(int) __attribute__((noreturn));
char *getenv(const char *);
void *bsearch(const void *, const void *, size_t, size_t, int (*)(const void *, const void *));
void qsort(void *, size_t, size_t, int (*)(const void *, const void *));

typedef unsigned int time_t;
struct tm { int sec, min, hour, mday, mon, year, wday, yday, isdst; };
u32 clock(void);
time_t time(time_t *), mktime(struct tm *);
double difftime(time_t, time_t);
struct tm *localtime(const time_t *), *gmtime(const time_t *);
char *asctime(const struct tm *), *ctime(const time_t *);
size_t strftime(char *, size_t, const char *, const struct tm *);

typedef void (*handler)(int);
extern int __ignore_signal_handler[], __error_signal_marker[], __default_signal_handler[];
#define SIG_IGN ((handler)__ignore_signal_handler)
#define SIG_ERR ((handler)__error_signal_marker)
#define SIG_DFL ((handler)__default_signal_handler)
enum { SIGABRT = 1, SIGFPE, SIGILL, SIGINT, SIGSEGV, SIGTERM, SIGSTAK, SIGUSR1, SIGUSR2,
       SIGOSERROR };
handler signal(int, handler);
int raise(int);
typedef int jmp_buf[22];
int setjmp(jmp_buf) __attribute__((returns_twice));
void longjmp(jmp_buf, int) __attribute__((noreturn));

double acos(double), asin(double), atan(double), atan2(double, double), cos(double);
double sin(double), tan(double), cosh(double), sinh(double), tanh(double), exp(double);
double frexp(double, int *), ldexp(double, int), log(double), log10(double);
double modf(double, void *), pow(double, double), sqrt(double), ceil(double);
double fabs(double), floor(double), fmod(double, double);

typedef struct { int errnum; char errmess[252]; } os_error;
typedef struct { int r[10]; } regs;
os_error *_kernel_swi(int, const regs *, regs *), *_kernel_swi_c(int, const regs *, regs *, int *);
os_error *_kernel_last_oserror(void), *_kernel_getenv(const char *, char *, u32);
os_error *_kernel_setenv(const char *, const char *);
int _kernel_osbyte(int, int, int), _kernel_oscli(const char *), _kernel_osargs(int, u32, int);
int _kernel_osfind(int, const char *), _kernel_osbget(u32), _kernel_osbput(int, u32);
int _kernel_osfile(int, const char *, u32 *), _kernel_osgbpb(int, u32, u32 *);
int _kernel_osword(int, int *), _kernel_escape_seen(void), _kernel_irqs_disabled(void);
u32 _kernel_alloc(u32, void **);
char *_kernel_command_string(void);
void _kernel_raise_error(os_error *);
u32 _kernel_udiv10(u32), _kernel_urem(u32, u32);
char *_clib_version(void);
void _stfp(double, void *);
double _ldfp(void *);
int deep(int), large(int);                 /* crt.S */

/* gcc and the library pass doubles in different ways */
#define D(x) (__extension__({ union { double d; u32 w[2]; } u_; u_.d = (x); u_.w[1]; })), \
             (__extension__({ union { double d; u32 w[2]; } v_; v_.d = (x); v_.w[0]; }))
