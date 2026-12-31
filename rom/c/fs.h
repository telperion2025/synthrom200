/* SPDX-License-Identifier: Apache-2.0
 * fs.h - what fscontrol.c and fsmodule.c share: the filing systems of modules
 * and names that begin with one.
 */
#ifndef FS_H
#define FS_H
#include "kernel.h"

typedef const oserror *err;

#define RAISED     WORD(0x1A08)                 /* how many errors there were */
#define ERROR      ((oserror *)0x7B00)          /* R2_ERRBLK */
#define DONE       ((err)2)                     /* the error has been raised */
/* The slots of open files, OC_SLOTS of ../oscalls.h: state, data, extent and
 * pointer; and their records of 32 bytes, OC_FILES */
#define SLOT(i, w) WORD(0x5100 + 16 * (i) + 4 * (w))
#define RECORD(i)  (0x5300 + 32 * (i))
#define IN_MODULE  0x3600u                      /* OC_MODULE: the data of such a file */

enum { ADFS = 8, RAMFS = 23, PATH = 127, MODULES = 9, SLOTS = 16 };
enum { FILE = 1, DIRECTORY = 2, READ_WRITE = 3, LOCKED = 8 };

/* A filing system of a module, from the block it gave to OS_FSControl 12.
 * Its routines are in the order of that block. */
enum { OPEN, GET, PUT, ARGS, CLOSE, WHOLE, FUNC, GBPB, ENTRIES };
typedef struct {
    u32 base, private, info, start;             /* start: text for a reset, or ~0 */
    const char *name;
    u32 entry[ENTRIES];                         /* 0: it has none */
    char *names;                                /* whole.c: its directories */
} fsystem;
/* Of the information word */
#define WHOLE_NAMES (1u << 23)                  /* names are from $ on: whole.c */
#define FULL_INFO  (1u << 25)                   /* Func 20 */
#define TELL_FLUSH (1u << 27)                   /* Args 6 */
#define OPEN_ANY   (1u << 28)                   /* even if there is no such file */
#define NULL_NAMES (1u << 29)
extern fsystem *systems[MODULES];

/* fsmodule.c */
err fs_enter(u32 routine, u32 private, u32 *r); /* calls.S: r0-r7, then flags */
err fs_func(fsystem *s, u32 why, u32 a, u32 b);
err fs_func_name(fsystem *s, u32 why, const char *name, const char *with);
fsystem *fs_of(const char *name);               /* 0: ADFS or RAM */
int fs_wild(const char *s);                     /* wildcards in the leaf */
int fs_like(const char *pattern, const char *s); /* s ends with 0 */
void fs_close_files(fsystem *s);
int fs_same(const char *a, const char *b, int into);
/* whole.c */
err whole_call(fsystem *s, u32 which, u32 *r);
const char *whole_name(fsystem *s, const char *name, int second);
/* redirect.c: the devices are like filing systems of modules */
enum { DEVICES = 7 };
extern const fsystem devices[DEVICES];
int is_device(const fsystem *s);
err device_call(const fsystem *s, u32 which, u32 *r);
/* printer.c */
err printer_call(u32 which, u32 *r);
err serial_call(u32 which, u32 *r);             /* serial.c */
/* deskfs.c */
extern const fsystem desk_device;               /* the last one of systems */
extern u32 desk_directory;                      /* what is selected there */
err desk_call(u32 which, u32 *r);
/* fscontrol.c */
extern const struct short_error { u32 n; char t[28]; } fs_bad_name_, fs_exists_,
    fs_no_system_, fs_bad_reason_, fs_no_memory_, fs_overflow_;
#define fs_bad_name ((err)&fs_bad_name_)
#define fs_exists ((err)&fs_exists_)
#define fs_no_system ((err)&fs_no_system_)
#define fs_bad_reason ((err)&fs_bad_reason_)
#define fs_no_memory ((err)&fs_no_memory_)
#define fs_overflow ((err)&fs_overflow_)
u32 fold(u32 c);
u32 word_length(const char *s);
const char *no_spaces(const char *s);
err keep(oserror *to, err e);
u32 disc_system(u32 sector);
u32 file_system(u32 i);
u32 fs_for_command(const char **s, err *e);
void fs_after_command(u32 state);
u32 fs_prefix(const char *s, const char **name, u32 *n, const char **special);
u32 fs_number_of(const char *s, u32 n);
fsystem *fs_called(const char *s, u32 n);
fsystem *fs_active(void);                       /* names without one are there; 0: ADFS or RAM */
u32 fs_number(void);                            /* of that one, or ADFS or RAM */
err fs_set_directory(const char *s, u32 library);
err fs_tree(u32 what, const char *from, const char *to, u32 mask);
u32 fs_time(u32 *exec);                         /* now, as in a load and an exec address */
enum { RECURSE = 1, FORCE = 2, TIMES = 4, CONFIRM = 8, VERBOSE = 16, USE_APP = 32, MEDIA = 64,
       MOVE = 128, SILENT = 256, NO_ACCESS = 512, STAMP = 1024, STRUCTURE = 2048, NEWER = 4096,
       USER_BUFFER = 8192, TOTAL = 16384 };
enum { COPY = 26, WIPE, COUNT };
#endif
