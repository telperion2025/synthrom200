/* SPDX-License-Identifier: Apache-2.0
 * MoreFS.c - a second filing system made with FileCore_Create, beside that of
 * CoreFS: one floppy disc drive, with sectors of 1024 bytes, and two hard discs,
 * all in memory.  Written from the public RISC OS 2 descriptions only.
 *
 * The disc in drive 0 is in E format until *MoreSwap puts another one there, in D
 * format.  Drive 4 is a small hard disc with an old map; that of drive 5 comes
 * from a file.
 */
#include "../../../rom/c/sys.h"

typedef const oserror *err;
enum { DISC_OP = 0x40540, CREATE, DRIVES, FREE_SPACE, FLOPPY_STRUCTURE, DESCRIBE };
enum { FLOP, SPARE, HARD, FILE, DISCS };
static const u32 sizes[DISCS] = { 800 * 1024, 80 * 1024, 128 * 1024, 320 * 1024 };
typedef struct {
    u32 word;                                   /* of FileCore's instance */
    u32 mistakes, swapped, sequence;
    u8 *disc[DISCS], record[DISCS][64];
} work;
extern const u32 block[] __attribute__((visibility("hidden")));
#define ERROR(name, number, text) \
    static const struct { u32 n; char t[sizeof text]; } name = { number, text }
ERROR(no_room, 0x101, "Memory full");
#define E(name) ((err)&name)
#define S(s) ((u32)(s))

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
u32 more_low(u32 which, u32 *r, work *w)
{
    u32 at = r[2] & 0x1FFFFFFF, n = r[4], d = which ? r[1] : r[2] >> 29, disc, small;
    disc = d == 0 ? w->swapped ? SPARE : FLOP : d == 4 ? HARD : d == 5 ? FILE : DISCS;
    if (disc == DISCS) return w->mistakes++, 0x80000000 | 0x10 << 24;
    if (which && r[0] == 1) {                   /* has it been changed? */
        r[3] = r[2] == w->sequence ? 1 : 4;
        r[3] |= 1 << 7;
        r[2] = w->sequence;
        return 0;
    }
    if (which && r[0] == 0) {
        if (d ? at != 0xC00 : at || ((u8 *)r[5])[3] != 2) w->mistakes++;
        if (n != 512) w->mistakes++;
        mem_copy((void *)r[3], w->disc[disc] + at, n);
        if (disc == HARD) mem_copy((u8 *)r[3] + 0x1C0, w->record[HARD], 64);
        if (disc == SPARE) mem_copy((void *)r[5], w->record[SPARE], 20);
        return 0;
    }
    if (which) return 0;
    small = d ? 255 : 1023;
    if ((r[1] & 15) > 2) return 0;
    if (((u8 *)r[5])[0] != (d ? 8 : 10)) w->mistakes++;
    if (at & small || n & small || at + n > sizes[disc]) return w->mistakes++, 0x80000000 | 0x10 << 24 | at >> 8;
    if ((r[1] & 15) == 1) mem_copy((void *)r[3], w->disc[disc] + at, n);
    if ((r[1] & 15) == 2) mem_copy(w->disc[disc] + at, (void *)r[3], n);
    if (r[1] & 15) r[3] += n;
    r[2] += n;
    r[4] = 0;
    return 0;
}

static err structure(work *w, u32 i, u32 log, u32 sectors, u32 heads, u32 kind, const char *name)
{
    u8 *k = w->record[i];
    u32 r[11];
    k[0] = log;
    k[1] = sectors;
    k[2] = heads;
    k[3] = 2;
    k[17] = sizes[i] >> 8;
    k[18] = sizes[i] >> 16;
    mem_copy(k + 22, name, str_len(name));
    r[0] = (u32)w->disc[i];
    r[1] = (u32)k;
    r[2] = kind;
    r[3] = 0;
    return swi(FLOPPY_STRUCTURE, r);
}
err more_start(u32 at, work **private)
{
    u32 i, r[11] = { 6, 0, 0, sizeof(work) };
    work *w;
    err e;
    if (*private) return 0;
    if (swi(OS_Module, r)) return E(no_room);
    *private = w = (work *)r[2];
    mem_set(w, 0, sizeof *w);
    for (i = 0; i < DISCS; i++) {
        r[0] = 6;
        r[3] = sizes[i];
        if (swi(OS_Module, r)) return E(no_room);
        w->disc[i] = (u8 *)r[2];
        mem_set(w->disc[i], 0, sizes[i]);
    }
    if ((e = structure(w, FLOP, 10, 5, 2, 0, "Flop"))) return e;
    if ((e = structure(w, SPARE, 10, 5, 2, 0x40, "Spare"))) return e;
    if ((e = structure(w, HARD, 8, 16, 2, 0x40, "Hard"))) return e;
    r[0] = 16;                                  /* the file */
    r[1] = (u32)"adfs::0.$.Image";
    r[2] = (u32)w->disc[FILE];
    r[3] = 0;
    if ((e = swi(OS_File, r))) return e;
    r[0] = (u32)block;
    r[1] = at;
    r[2] = (u32)private;
    r[3] = 1 | 2 << 8 | 5 << 16;
    r[4] = r[5] = 0;
    r[6] = 2;
    if ((e = swi(CREATE, r))) return e;
    w->word = r[0];
    return 0;
}
err more_finish(void)
{
    u32 r[11] = { 4, (u32)"FileCore%More" };
    return swi(OS_Module, r);
}

/* Files on all of the discs at once, written and read in turn */
static err files(work *w)
{
    static const char names[][16] = { "adfs::0.$.F", "Core::4.$.F", "More::0.$.F", "More::Hard.$.F", "More::5.$.F" };
    enum { N = 5, COUNT = 2000 };
    u32 h[N], i, j, k, wrong = 0, r[11];
    u8 b[700];
    err e;
    (void)w;
    for (i = 0; i < N; i++) {
        r[0] = 0x80; r[1] = S(names[i]);
        if ((e = swi(OS_Find, r))) return e;
        h[i] = r[0];
    }
    for (k = 0; k < COUNT; k += 100) for (i = 0; i < N; i++) for (j = k; j < k + 100; j++) {
        r[0] = j + 7 * i; r[1] = h[i];
        if ((e = swi(OS_BPut, r))) return e;
    }
    for (k = 0; k < 3; k++) for (i = 0; i < N; i++) {
        mem_set(b, 10 * k + i, sizeof b);
        r[0] = 2; r[1] = h[i]; r[2] = S(b); r[3] = sizeof b;
        if ((e = swi(OS_GBPB, r))) return e;
    }
    for (i = 0; i < N; i++) {
        r[0] = 0; r[1] = h[i];
        if ((e = swi(OS_Find, r))) return e;
        r[0] = 0x40; r[1] = S(names[i]);
        if ((e = swi(OS_Find, r))) return e;
        h[i] = r[0];
    }
    for (k = 0; k < COUNT; k += 100) for (i = 0; i < N; i++) for (j = k; j < k + 100; j++) {
        r[1] = h[i];
        if ((e = swi(OS_BGet, r))) return e;
        if ((r[0] & 0xFF) != ((j + 7 * i) & 0xFF)) wrong++;
    }
    for (k = 0; k < 3; k++) for (i = 0; i < N; i++) {
        r[0] = 4; r[1] = h[i]; r[2] = S(b); r[3] = sizeof b;
        if ((e = swi(OS_GBPB, r))) return e;
        if (r[3] || b[0] != 10 * k + i || b[sizeof b - 1] != b[0]) wrong++;
    }
    for (i = 0; i < N; i++) {
        r[0] = 254; r[1] = h[i];                /* its filing system */
        if ((e = swi(OS_Args, r))) return e;
        say_number(r[2] & 0xFF);
        r[0] = 0;
        if ((e = swi(OS_Find, r))) return e;
    }
    say_number(wrong);
    say("wrong\n\r");
    return 0;
}

err more_command(u32 which, const char *tail, work *w)
{
    u32 r[11] = { 14, (u32)"More" };
    err e;
    if (which == 0) return swi(OS_FSControl, r);
    if (which == 1) { w->swapped ^= 1; w->sequence++; return 0; }
    if (which == 2) return files(w);
    if (which == 3) {                           /* the hard disc of drive 5 to a file */
        r[0] = 10; r[1] = (u32)tail; r[2] = 0xFFD; r[4] = (u32)w->disc[FILE]; r[5] = r[4] + sizes[FILE];
        return swi(OS_File, r);
    }
    r[8] = w->word;
    if ((e = swi(DRIVES, r))) return e;
    say_number(r[0]);
    say_number(r[1]);
    say_number(r[2]);
    for (which = 0; which < 3; which++) {
        r[0] = (u32)(which == 0 ? ":0" : which == 1 ? "Hard" : ":5");
        if ((e = swi(FREE_SPACE, r))) return e;
        say_number(r[0]);
    }
    say_number(w->mistakes);
    say("mistakes\n\r");
    return 0;
}
