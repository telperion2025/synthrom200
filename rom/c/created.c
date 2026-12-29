/* SPDX-License-Identifier: Apache-2.0
 * created.c - FileCore_Create: filing systems like ADFS for the discs of
 * modules, as those of expansion cards, which read and write sectors.
 *
 * Written from the public RISC OS 2 descriptions only.
 *
 * As the RAM disc is drive 7 to the rest of the code, a disc of such a filing
 * system is drive 6: that of the chosen unit, a number for the filing system
 * and its drive.  created_choose() makes it another one.  Whoever keeps the
 * sector of a directory or file for later keeps the unit with it: disc.c for
 * the current directory and others, ../oscalls.h for open files.  A name that
 * k_name has made has the unit in it.
 */
#include "fs.h"
#include "hooks.h"
#include "newmap.h"

typedef struct {
    u8 *boot;                                   /* 512 bytes from &C00, or from 0 */
    u32 ready, when, sequence;
    u8 record[64];
} disc;
typedef struct {
    u32 base, private, disc_op, misc, flags;    /* the module's */
    u32 word;                                   /* the private word of our instance */
    u32 drives, error, number;
    u32 dir, dir_unit;                          /* where names start while it is not selected */
    char name[20];                              /* "name::" */
    disc disc[8];
} created;
enum { MOST = 8, WINNIE_FIQ = 1, FLOPPY_FIQ = 2 };
#define LIST   (*(created ***)0x01807F0C)       /* RS_CREATED of ../irq.h: a soft reset keeps it */
#define UNIT   CREATED_UNIT
#define NAME   ((char *)0x5D60)                 /* that of the chosen one, for ../commands.h */
#define NUMBER BYTE(0x5D7C)
/* The sector of the buffer for open files, + 1, and whether it is to be written:
 * OC_TAG and OC_STATE of ../oscalls.h */
#define BUFFER ((u8 *)0x7D00)
#define TAG    WORD(0x7E40)
#define TO_DO  WORD(0x01803884)

ROM_ERROR(too_many, 0x108D6, "No room for more filing systems with discs");
ROM_ERROR(no_name, 0x108AA, "Bad parameters for the filing system");

static created *at(u32 i) { return LIST && i < MOST ? LIST[i] : 0; }
static created *chosen(void) { return at(UNIT >> 3); }
static u32 floppies(const created *c) { return c->drives & 0xFF; }
static u32 hard_discs(const created *c) { return c->drives >> 8 & 0xFF; }
static int has(const created *c, u32 d) { return d < 4 ? d < floppies(c) : d < 8 && d - 4 < hard_discs(c); }

/* g is a group, as fs_group gives it: 2 for the first of these */
int created_there(u32 g) { return g > 1 && at(g - 2); }
u32 created_number(u32 g) { return created_there(g) ? at(g - 2)->number : 0; }
const char *created_name(u32 g) { return at(g - 2)->name; }
u32 created_drive(void) { return UNIT & 7; }
u32 created_error(void) { return chosen() ? chosen()->error : 0; }
const u8 *created_record(void) { return chosen()->disc[UNIT & 7].record; }
/* The group with that private word, or 0 */
u32 created_group(u32 word)
{
    u32 i;
    for (i = 0; word && i < MOST; i++) if (at(i) && at(i)->word == word) return i + 2;
    return 0;
}
/* The group with that name, of n characters, or 0 */
u32 created_called(const char *s, u32 n)
{
    u32 i, k;
    for (i = 0; n && i < MOST; i++) {
        if (!at(i)) continue;
        for (k = 0; k < n && fold((u8)at(i)->name[k]) == fold((u8)s[k]); k++) ;
        if (k == n && at(i)->name[n] == ':') return i + 2;
    }
    return 0;
}
void created_drives(u32 *r, u32 g)
{
    const created *c = at(g - 2);
    r[0] = c->drives >> 16 & 0xFF;
    r[1] = floppies(c);
    r[2] = hard_discs(c);
}

/* Drive 6 is another disc from now on. */
void created_choose(u32 unit)
{
    const created *c = at(unit >> 3);
    if (unit == UNIT && (!c || NUMBER == c->number)) return;
    if (TAG && (TAG - 1) >> 29 == 6) {
        if (TO_DO) k_hard(1, TAG - 1, BUFFER, 1);
        TO_DO = TAG = 0;
    }
    disc_written(6);
    UNIT = unit;
    if (!c) return;
    mem_copy(NAME, c->name, sizeof c->name);
    NUMBER = c->number;
}
/* Drive d of a group -> 1, or 0 if it has none such */
int created_choose_drive(u32 g, u32 d)
{
    if (!created_there(g) || !has(at(g - 2), d)) return 0;
    created_choose((g - 2) << 3 | d);
    return 1;
}
/* Its directory, which disc.c wants to have or to change */
u32 created_directory(u32 g)
{
    const created *c = at(g - 2);
    if (!c) return 2;
    created_choose(c->dir_unit);
    return c->dir;
}
void created_leave(u32 dir, u32 unit)
{
    created *c = at(unit >> 3);
    if (c) c->dir = dir, c->dir_unit = unit;
}

static u32 enter(u32 routine, u32 *r)
{
    created *c = chosen();
    u32 raised = RAISED, claim = c->flags & (UNIT & 4 ? WINNIE_FIQ : FLOPPY_FIQ), irqs = irqs_off();
    err e;
    if (claim) tell(0x0C, 0, 0, 0);             /* Service_ClaimFIQ and ReleaseFIQ */
    e = fs_enter(routine, c->private, r);
    irqs_back(irqs);
    if (claim) tell(0x0B, 0, 0, 0);
    RAISED = raised;
    c->error = e ? (u32)e < 0x100 ? (u32)e : (u32)e >> 31 ? (u32)e >> 24 & 0x3F : 0x10 : 0;
    return !e;
}
/* Looks at the disc -> 1, or 0 if there is none.  A floppy disc may have been
 * changed. */
int created_ready(void)
{
    created *c = chosen();
    const u32 d = UNIT & 7, hard = d > 3;
    disc *k;
    if (!c || !has(c, d)) return 0;
    k = &c->disc[d];
    if (k->ready && (hard || TICKS - k->when < 200)) return 1;
    if (!k->boot && !(k->boot = get_room(512))) return 0;
    if (!hard) {
        u32 p[9] = { 1, d, k->sequence };
        enter(c->misc, p);                      /* has it been changed? */
        k->sequence = p[2];
        k->when = TICKS;
        if (k->ready && p[3] & 1) return 1;
        mem_set(k->record, 0, sizeof k->record);
        k->record[3] = 2;                       /* double density */
    }
    u32 r[9] = { 0, d, d << 29 | (hard ? 0xC00 : 0), (u32)k->boot, 512, (u32)k->record };
    disc_written(6);
    k->ready = enter(c->misc, r);
    if (hard) mem_copy(k->record, k->boot + 0x1C0, 64);
    else if (!k->record[0]) {                   /* its map has the rest */
        u32 density = k->record[3];
        mem_copy(k->record, k->boot + 4, 60);
        k->record[3] = density;
    }
    if (k->record[0] < 8 || k->record[0] > 10) k->record[0] = 8;
    k->when = TICKS;
    return k->ready;
}
/* A disc that is to be written in larger pieces than of 256 bytes: how many
 * of those are one */
u32 created_step(void) { return 1u << (created_record()[0] - 8); }

static int transfer(u32 write, u32 sector, u8 *p, u32 n)
{
    created *c = chosen();
    const u32 d = UNIT & 7;
    u32 tries, r[9];
    for (tries = 0; tries < 3; tries++) {
        r[0] = 0;
        r[1] = write ? 2 : 1;
        r[2] = d << 29 | (sector & 0x1FFFFF) << 8;
        r[3] = (u32)p;
        r[4] = n << 8;
        r[5] = (u32)c->disc[d].record;
        r[6] = (u32)c->disc[d].boot;
        r[7] = 0;
        if (enter(c->disc_op, r)) return 1;
    }
    return 0;
}
/* n sectors of 256 bytes -> 1, or 0 */
int created_transfer(u32 write, u32 sector, u8 *p, u32 n)
{
    u32 step, k, off;
    u8 *room = 0;
    int ok = 1;
    if (!created_ready()) return 0;
    step = created_step();
    for (; n && ok; n -= k, sector += k, p += k * 256) {
        off = sector & (step - 1);
        k = n & -step;
        if (!off && k) { ok = transfer(write, sector, p, k); continue; }
        k = step - off < n ? step - off : n;    /* a part of one */
        if (!room && !(room = get_room(1024))) return 0;
        ok = transfer(0, sector - off, room, step);
        if (!write) mem_copy(p, room + off * 256, k * 256);
        else if (ok) {
            mem_copy(room + off * 256, p, k * 256);
            ok = transfer(1, sector - off, room, step);
        }
    }
    if (room) give_back(room);
    return ok;
}

/* An instance of the module FileCore starts, or ends. */
void created_begin(u32 word)
{
    u32 i;
    for (i = 0; i < MOST; i++) if (at(i) && !at(i)->word) at(i)->word = word;
}
static void drop(u32 i)
{
    created *c = at(i);
    u32 d;
    for (d = 0; d < 8; d++) if (c->disc[d].boot) give_back(c->disc[d].boot);
    LIST[i] = 0;
    give_back(c);
}
void created_end(u32 word)
{
    u32 g = created_group(word), i, r[11];
    if (!g) return;
    for (i = 0; i < SLOTS; i++)
        if (SLOT(i, 0) && SLOT(i, 1) != IN_MODULE && WORD(RECORD(i) + 4) >> 29 == 6
            && FILE_UNIT(i) >> 3 == g - 2) {
            r[0] = 0;
            r[1] = i + 1;
            swi(OS_Find, r);
        }
    disc_written(6);
    fs_forget(g);
    drop(g - 2);
}
/* At a reset; after a soft one the modules are still there, but the discs may
 * be others. */
void created_reset(u32 soft)
{
    u32 i, d;
    if (!soft) LIST = 0;
    for (i = 0; i < MOST; i++) if (at(i)) {
        at(i)->dir = ON_CREATED | 2;
        for (d = 0; d < 8; d++) at(i)->disc[d].ready = 0;
    }
}

/* The SWI */
err created_create(u32 *r)
{
    static const char title[] = "FileCore%";
    extern const u32 created_nothing[];
    const u32 *block = (const u32 *)r[0];
    const char *name = (const char *)(r[1] + block[1]);
    char instance[32];
    u32 n, i, d, a[11] = { 14, (u32)instance };
    created *c;
    err e;
    for (n = 0; (u8)name[n] > ' '; n++) ;
    if (!n || n > 15) return no_name;
    if (fs_number_of(name, n)) return fs_exists;
    if (!LIST) {
        if (!(LIST = get_room(MOST * 4))) return fs_no_memory;
        mem_set(LIST, 0, MOST * 4);
    }
    for (i = 0; i < MOST && at(i); i++) ;
    if (i == MOST) return too_many;
    if (!(c = get_room(sizeof *c))) return fs_no_memory;
    mem_set(c, 0, sizeof *c);
    LIST[i] = c;
    c->base = r[1];
    c->private = r[2];
    c->disc_op = r[1] + block[3];
    c->misc = r[1] + block[4];
    c->flags = block[0];
    c->drives = r[3];
    c->number = block[0] >> 24;
    d = r[3] >> 16 & 0xFF;
    if (!has(c, d)) d = hard_discs(c) ? 4 : 0;
    c->dir = ON_CREATED | 2;
    c->dir_unit = i << 3 | d;
    mem_copy(c->name, name, n);
    mem_copy(c->name + n, "::", 3);
    if (UNIT >> 3 == i) NUMBER = 0;             /* one before had it */
    mem_copy(instance, title, sizeof title - 1);
    mem_copy(instance + sizeof title - 1, name, n);
    instance[sizeof title - 1 + n] = 0;
    if ((e = swi(OS_Module, a)) || !c->word) {
        drop(i);
        return e ? e : no_name;
    }
    r[0] = c->word;
    r[1] = r[2] = r[3] = (u32)created_nothing;  /* nothing goes on in the background */
    return 0;
}
