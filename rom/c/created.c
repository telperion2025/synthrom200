/* SPDX-License-Identifier: Apache-2.0
 * created.c - FileCore_Create: a filing system like ADFS for the discs of a
 * module, as the one of an expansion card, which reads and writes sectors.
 *
 * Written from the public RISC OS 2 descriptions only.
 *
 * As the RAM disc is drive 7 to the rest of the code, the disc of such a filing
 * system is drive 6.  There is one of them, with one drive: the first of the
 * module's hard discs, or else drive 0.
 */
#include "fs.h"
#include "newmap.h"

typedef struct {
    u32 base, private, disc_op, misc;           /* the module's */
    u32 word;                                   /* the private word of our instance */
    u32 drives, drive, ready, when, error;
    u8 record[64], boot[512];
} created;
static created *C __attribute__((section(".kernel_bss")));
#define NAME ((char *)0x5D60)                   /* "name::", also for ../commands.h */
#define NUMBER BYTE(0x5D7C)

static ERR(too_many, 0x108D6, "There can only be one more filing system with discs");
static ERR(no_name, 0x108AA, "Bad parameters for the filing system");

u32 created_number(void) { return C ? NUMBER : 0; }
u32 created_drive(void) { return C ? C->drive : 6; }
u32 created_error(void) { return C ? C->error : 0; }
const u8 *created_record(void) { return C->record; }
int created_is(u32 word) { return C && C->word == word; }
void created_drives(u32 *r)
{
    r[0] = C->drives >> 16 & 0xFF;
    r[1] = C->drives & 0xFF;
    r[2] = C->drives >> 8 & 0xFF;
}
/* Is that its name, of n characters? */
int created_called(const char *s, u32 n)
{
    u32 i;
    if (!C) return 0;
    for (i = 0; i < n; i++) if (fold((u8)NAME[i]) != fold((u8)s[i])) return 0;
    return n && NAME[n] == ':';
}

static u32 enter(u32 routine, u32 *r)
{
    u32 raised = RAISED;
    err e = fs_enter(routine, C->private, r);
    RAISED = raised;
    C->error = e ? (u32)e < 0x100 ? (u32)e : (u32)e >> 31 ? (u32)e >> 24 & 0x3F : 0x10 : 0;
    return !e;
}
/* Looks at the disc -> 1, or 0 if there is none.  A floppy disc may have been
 * changed. */
int created_ready(void)
{
    u32 hard;
    if (!C) return 0;
    hard = C->drive > 3;
    if (C->ready && (hard || TICKS - C->when < 200)) return 1;
    u32 r[9] = { 0, C->drive, C->drive << 29 | (hard ? 0xC00 : 0), (u32)C->boot, 512, (u32)C->record };
    if (!hard) {
        mem_set(C->record, 0, sizeof C->record);
        C->record[3] = 2;                       /* double density */
    }
    disc_written(6);
    C->ready = enter(C->misc, r);
    if (hard) mem_copy(C->record, C->boot + 0x1C0, 64);
    C->when = TICKS;
    return C->ready;
}
/* n sectors of 256 bytes -> 1, or 0 */
int created_transfer(u32 write, u32 sector, u8 *p, u32 n)
{
    u32 tries, r[9];
    if (!created_ready()) return 0;
    for (tries = 0; tries < 3; tries++) {
        r[0] = 0;
        r[1] = write ? 2 : 1;
        r[2] = C->drive << 29 | (sector & 0x1FFFFF) << 8;
        r[3] = (u32)p;
        r[4] = n << 8;
        r[5] = (u32)C->record;
        r[6] = (u32)C->boot;
        r[7] = 0;
        if (enter(C->disc_op, r)) return 1;
    }
    return 0;
}

/* An instance of the module FileCore starts, or ends. */
void created_begin(u32 word) { if (C && !C->word) C->word = word; }
void created_end(u32 word)
{
    u32 i, r[11];
    if (!created_is(word)) return;
    for (i = 0; i < SLOTS; i++)
        if (SLOT(i, 0) && SLOT(i, 1) != IN_MODULE && WORD(RECORD(i) + 4) >> 29 == 6) {
            r[0] = 0;
            r[1] = i + 1;
            swi(OS_Find, r);
        }
    disc_written(6);
    fs_forget(2);
    give_back(C);
    C = 0;
}
/* At a reset without the modules */
void created_reset(void) { C = 0; }

/* The SWI */
err created_create(u32 *r)
{
    static const char title[] = "FileCore%";
    extern const u32 created_nothing[];
    const u32 *block = (const u32 *)r[0];
    const char *name = (const char *)(r[1] + block[1]);
    char instance[32];
    u32 n, a[11] = { 14, (u32)instance };
    err e;
    if (C) return E(too_many);
    for (n = 0; (u8)name[n] > ' '; n++) ;
    if (!n || n > 15) return E(no_name);
    if (fs_number_of(name, n)) return fs_exists;
    if (!(C = get_room(sizeof *C))) return fs_no_memory;
    mem_set(C, 0, sizeof *C);
    C->base = r[1];
    C->private = r[2];
    C->disc_op = r[1] + block[3];
    C->misc = r[1] + block[4];
    C->drives = r[3];
    C->drive = r[3] >> 8 & 0xFF ? 4 : 0;
    mem_copy(NAME, name, n);
    mem_copy(NAME + n, "::", 3);
    NUMBER = block[0] >> 24;
    disc_written(6);
    mem_copy(instance, title, sizeof title - 1);
    mem_copy(instance + sizeof title - 1, name, n);
    instance[sizeof title - 1 + n] = 0;
    if ((e = swi(OS_Module, a)) || !C->word) {
        give_back(C);
        C = 0;
        return e ? e : E(no_name);
    }
    r[0] = C->word;
    r[1] = r[2] = r[3] = (u32)created_nothing;  /* nothing goes on in the background */
    return 0;
}
