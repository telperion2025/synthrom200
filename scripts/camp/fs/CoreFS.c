/* SPDX-License-Identifier: Apache-2.0
 * CoreFS.c - a filing system that FileCore makes out of two routines, to test
 * FileCore_Create.  Its disc, a hard disc to FileCore, is in memory.  Written
 * from the public RISC OS 2 descriptions only.
 */
#include "../../../rom/c/sys.h"

typedef const oserror *err;
enum { DISC_OP = 0x40540, CREATE, DRIVES, FREE_SPACE, FLOPPY_STRUCTURE, DESCRIBE };
enum { SIZE = 128 * 1024, NAMED = 22 };
typedef struct {
    u32 word;                                   /* of FileCore's instance */
    u32 mistakes, reads, writes, fail;
    u8 record[64], disc[SIZE];
} work;
extern const u32 block[] __attribute__((visibility("hidden")));
#define ERROR(name, number, text) \
    static const struct { u32 n; char t[sizeof text]; } name = { number, text }
ERROR(no_room, 0x101, "Memory full"); ERROR(wrong, 0x1E6, "FileCore is wrong");
#define E(name) ((err)&name)

static void say(const char *s) { os(OS_Write0, (u32)s, 0, 0, 0); }
static void say_number(u32 v)
{
    char text[12];
    u32 r[11] = { v, (u32)text, sizeof text };
    swi(0xDC, r);                               /* OS_ConvertCardinal4 */
    say(text);
    say(" ");
}

/* 0: DiscOp, 1: the miscellaneous one */
u32 core_low(u32 which, u32 *r, work *w)
{
    u32 at = r[2] & 0x1FFFFFFF, n = r[4];
    if (which) {
        if (r[0]) return 0;
        if (r[1] != 4 || r[2] != (4u << 29 | 0xC00) || n != 512) w->mistakes++;
        mem_set((void *)r[3], 0, n);            /* there is none on the disc */
        mem_copy((u8 *)r[3] + 0x1C0, w->record, 64);
        return 0;
    }
    if (r[2] >> 29 != 4 || mem_cmp((void *)r[5], w->record, 20)) w->mistakes++;
    if ((r[1] & 15) > 2) return 0;
    if (at & 255 || n & 255 || at + n > SIZE) return 0x80000000 | 0x10 << 24 | at >> 8;
    if (w->fail) return w->fail--, 0x80000000 | 0x10 << 24 | at >> 8;
    if ((r[1] & 15) == 1) mem_copy((void *)r[3], w->disc + at, n), w->reads++;
    if ((r[1] & 15) == 2) mem_copy(w->disc + at, (void *)r[3], n), w->writes++;
    if (r[1] & 15) r[3] += n;
    r[2] += n;
    r[4] = 0;
    return 0;
}

err core_start(u32 at, work **private)
{
    static const char disc[] = "Memory";
    u32 r[11] = { 6, 0, 0, sizeof(work) };
    work *w;
    err e;
    if (*private) return 0;
    if (swi(OS_Module, r)) return E(no_room);
    *private = w = (work *)r[2];
    mem_set(w, 0, sizeof *w);
    w->record[0] = 8;
    w->record[1] = 16;
    w->record[2] = 2;
    w->record[18] = SIZE >> 16;
    mem_copy(w->record + NAMED, disc, sizeof disc - 1);
    r[0] = (u32)w->disc;
    r[1] = (u32)w->record;
    r[2] = 0x40;                                /* the old map, a new directory */
    r[3] = 0;
    if ((e = swi(FLOPPY_STRUCTURE, r))) return e;
    r[0] = (u32)block;
    r[1] = at;
    r[2] = (u32)private;
    r[3] = 1 << 8 | 4 << 16;                    /* one hard disc, drive 4 */
    r[4] = r[5] = 0;
    r[6] = 2;
    if ((e = swi(CREATE, r))) return e;
    w->word = r[0];
    return 0;
}
err core_finish(void)
{
    u32 r[11] = { 4, (u32)"FileCore%Core" };
    return swi(OS_Module, r);
}

err core_command(u32 which, u32 unused, work *w)
{
    u32 r[11] = { 14, (u32)"Core" };
    u8 b[512];
    err e;
    (void)unused;
    if (!which) return swi(OS_FSControl, r);
    r[8] = w->word;
    if ((e = swi(DRIVES, r))) return e;
    say_number(r[0]);
    say_number(r[1]);
    say_number(r[2]);
    r[0] = (u32)":4";
    if ((e = swi(FREE_SPACE, r))) return e;
    say_number(r[0]);
    r[0] = (u32)"Core::Memory";
    r[1] = (u32)b;
    if ((e = swi(DESCRIBE, r))) return e;
    if (mem_cmp(b, w->record, 3) || mem_cmp(b + 16, w->record + 16, 4)) return E(wrong);
    r[1] = 1;                                   /* two sectors, and again after errors */
    r[2] = 4u << 29 | 0x400;
    r[3] = (u32)b;
    r[4] = sizeof b;
    w->fail = 2;
    if ((e = swi(DISC_OP, r))) return e;
    if (mem_cmp(b, w->disc + 0x400, sizeof b) || r[2] != (4u << 29 | 0x600) || r[4]) return E(wrong);
    r[2] = 4u << 29 | SIZE;
    r[4] = 256;
    e = swi(DISC_OP, r);
    if (!e) return E(wrong);
    say(e->text);
    say(" ");
    say_number(w->mistakes);
    say(w->reads ? "done\n\r" : "not used\n\r");
    return 0;
}
