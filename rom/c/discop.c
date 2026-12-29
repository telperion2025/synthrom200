/* SPDX-License-Identifier: Apache-2.0
 * discop.c - the SWIs of ADFS, FileCore and RamFS: reading, writing and
 * verifying a disc by its addresses, whole tracks, and what a disc is like.
 *
 * Written from the RISC OS 2 Programmer's Reference Manual only, chapters
 * FileCore, ADFS and RamFS.  The three modules share all of this; which of them
 * is meant, ram, is a group as fs_group has it: 1 is the RAM disc, drive 7 of disc.c.
 *
 * An address is in bytes, with the drive in the top three bits.
 */
#include "kernel.h"
#include "newmap.h"

typedef const oserror *err;
err problem(u32 number, const char *text);      /* wimp.c */
err disc_escape(void);                          /* floppy.c */

#define BYTES(a)   ((a) & 0x1FFFFFFFu)
#define ON(d, s)   ((u32)(d) << 29 | (s))
#define MAP        ((const u8 *)0x3D00)         /* as in disc.c */
#define CSD        WORD(0x1F90)

enum { VERIFY, READ, WRITE, READ_TRACK, WRITE_TRACK, SEEK, RESTORE, STEP_IN, STEP_OUT, SPECIFY = 15 };
enum { DEFECTS = 1, SCATTER = 2, NO_ESCAPE = 4, WAIT = 8 };     /* options */
enum { NO_DISC = 0x100, PROTECTED = 0x40, NOT_READY = 0x20 };   /* what floppy.c and hard.c say */
enum { RAM_DRIVE = 7, PIECE = 0x4000, VERIFIED = 0x1000, TRACK_SIZE = 6400, TRACK_ROOM = 7000 };

/* The start of a disc record */
typedef struct { u8 log, sectors, heads, density; } shape;
static const shape floppies[2] = { { 8, 16, 1, 2 }, { 10, 5, 2, 2 } };

static err bad(void) { return problem(0x108AA, "Bad parameters for the disc"); }
static u32 get4(const u8 *p) { return p[0] | p[1] << 8 | p[2] << 16 | (u32)p[3] << 24; }
static u32 get3(const u8 *p) { return get4(p) & 0xFFFFFF; }

static void digits(char *to, u32 v, u32 n)
{
    while (n--) to[n] = "0123456789ABCDEF"[v & 15], v >>= 4;
}
/* The error after something at an address did not work */
err disc_failed(u32 address)
{
    static const char form[] = "Disc error 00 at :0/00000000";
    char text[sizeof form];
    u32 d = address >> 29, base = d == RAM_DRIVE ? 0x11700 : 0x10800, e = 0x10;
    if (d < 4) e = floppy_error(d);
    else if (d < 7) e = d == 6 ? created_error() : hard_error();
    if (d < 4 && e & NO_DISC) return problem(base + 0xD5, "There is no disc in the drive");
    if (d < 4 && e & PROTECTED) return problem(base + 0xC9, "The disc is protected");
    if (d > 3 && d < 7 && e == NOT_READY) return problem(base + 0xD3, "The drive is not ready");
    mem_copy(text, form, sizeof text);
    digits(text + 11, d < 4 ? e & 0x1C : e, 2);
    text[18] = '0' + (d == RAM_DRIVE ? 0 : d == 6 ? created_drive() : d);
    digits(text + 20, BYTES(address), 8);
    return problem(base + 0xC7, text);
}

/* Where a sector is on a disc of that shape.  With one head all of side 0 comes
 * first. */
static int find(const shape *s, u32 address, floppy_place *a)
{
    u32 n = BYTES(address) >> s->log, track = n / s->sectors;
    a->drive = address >> 29;
    a->sector = n - track * s->sectors;
    a->side = s->heads == 2 ? track & 1 : track >= 80;
    a->track = s->heads == 2 ? track >> 1 : a->side ? track - 80 : track;
    a->single = s->density == 1;
    return a->track < 80;
}
/* n sectors of 1 << s->log bytes at an address -> 1, or 0 */
static int pieces(const shape *s, int other, u32 op, u32 address, u8 *p, u32 n)
{
    u32 size = 1u << s->log, step, irqs, ok;
    floppy_place a;
    for (; n; n -= step, address += step * size, p += step * size) {
        step = 1;
        if (other && address >> 29 < 4) {
            if (!find(s, address, &a) || !floppy_do(&a, op == WRITE ? 2 : 1, p, size)) return 0;
            continue;
        }
        step = n;
        irqs = irqs_off();
        ok = k_hard(op == WRITE, ON(address >> 29, BYTES(address) >> 8), p, step << (s->log - 8));
        irqs_back(irqs);
        if (!ok) return 0;
    }
    return 1;
}
/* The part of the sector at an address that n bytes are */
static int part(const shape *s, int other, u32 op, u32 address, u8 *p, u32 n)
{
    u8 room[1024];
    if (!pieces(s, other, op ? READ : VERIFY, address, room, 1)) return 0;
    if (op == READ) mem_copy(p, room, n);
    if (op != WRITE) return 1;
    mem_copy(room, p, n);
    return pieces(s, other, WRITE, address, room, 1);
}

/* Verifies (reads to room), reads or writes r[4] bytes.  What r says goes on with each piece, so
 * that it is right after an error, too. */
static err transfer(u32 *r, u32 op, u32 options, const shape *s, int other, u32 drive, u8 *room)
{
    u32 size = 1u << s->log, one[2] = { r[3], r[4] }, *list = options & SCATTER ? (u32 *)r[3] : one;
    u32 n, single = 0;
    int ok;
    err e;
    while (r[4]) {
        u32 address = ON(drive, BYTES(r[2]));
        if (!(options & NO_ESCAPE) && (e = disc_escape())) return e;
        if (op && !list[1]) {
            if (!(options & SCATTER)) break;
            list += 2;
            r[3] = (u32)list;
            continue;
        }
        n = op && list[1] < r[4] ? list[1] : r[4];
        if (n > (op ? PIECE : VERIFIED)) n = op ? PIECE : VERIFIED;
        if (n > size) n &= -size;
        if (single) n = n > size ? size : n;
        if (n < size) ok = part(s, other, op, address, (u8 *)list[0], n);
        else ok = pieces(s, other, op, address, op ? (u8 *)list[0] : room, n >> s->log);
        if (!ok) {
            e = disc_failed(address);
            if (options & WAIT && drive < 4 && floppy_error(drive) & NO_DISC) continue;
            if (n <= size || (drive < 4 && floppy_error(drive) & (NO_DISC | PROTECTED))) return e;
            single = 1;                         /* to find the one that is bad */
            continue;
        }
        r[2] += n;
        r[4] -= n;
        if (op) {
            list[0] += n;
            list[1] -= n;
            if (!(options & SCATTER)) r[3] += n;
            else if (!list[1]) r[3] = (u32)(list += 2);
        }
    }
    return 0;
}
/* The rest of what DiscOp does, with a whole track */
static err track(u32 *r, u32 op, const shape *s, u32 drive)
{
    floppy_place a;
    u32 address = ON(drive, BYTES(r[2])), irqs;
    int ok;
    if (drive == RAM_DRIVE) return op == SEEK || op == RESTORE ? 0 : bad();
    if (drive > 3) {
        if (op > RESTORE) return bad();
        irqs = irqs_off();
        ok = hard_track(op, ON(drive, BYTES(address) >> 8), (u8 *)r[3]);
        irqs_back(irqs);
        return ok ? 0 : disc_failed(address);
    }
    if (!find(s, address, &a)) return bad();
    ok = floppy_do(&a, op, (u8 *)r[3], op == READ_TRACK ? TRACK_SIZE : TRACK_ROOM);
    return ok ? 0 : disc_failed(address);
}
static err disc_op(u32 *r, u32 ram)
{
    u32 op = r[1] & 15, options = r[1] >> 4 & 15, drive = r[2] >> 29, keep[6];
    const u8 *record = (const u8 *)(r[1] >> 6 & ~3u);
    const shape *s = (const shape *)record;
    err e;
    if (op > STEP_OUT && op != SPECIFY) return problem(0x108A0, "Unknown disc operation");
    if (ram ? ram > 1 ? !created_choose_drive(ram, drive) || !created_ready() : drive || !hard_ready(7)
            : drive > 5 || (drive > 3 && !hard_ready(drive)))
        return problem(0x108AC, "There is no such drive");
    if (ram) drive = ram > 1 ? 6 : RAM_DRIVE;
    if (op == SPECIFY)
        return record && !ram && drive > 3 && hard_specify(drive, record) ? 0 : bad();
    if (drive < 4) {
        if (!record) {
            if (op != RESTORE && op != STEP_IN && op != STEP_OUT) floppy_look(ON(drive, BYTES(r[2]) >> 8));
            s = &floppies[floppy_sectors(drive) == 3200];
        } else if (s->log < 7 || s->log > 10 || !s->sectors || !s->heads || s->heads > 2 || s->density > 2)
            return bad();
    } else {
        if (!record || ram) s = &floppies[0], record = 0;
        if (record && !hard_divide(drive, record, options & DEFECTS, keep)) return bad();
    }
    if (op <= WRITE && BYTES(r[2]) & ((1u << s->log) - 1)) e = bad();
    else if (op <= WRITE) {
        u8 *room = op ? 0 : get_room(VERIFIED);
        if (op || room) e = transfer(r, op, options, s, record != 0, drive, room);
        else e = problem(0x101, "No room in module area");
        if (room) give_back(room);
    }
    else e = track(r, op, s, drive);
    if (record && drive > 3) hard_as_before(drive, keep);
    if (op == WRITE || op == WRITE_TRACK) disc_written(drive);
    return e;
}

/* ---- about discs ---- */

/* The drive of the disc that s names, or 8 */
static u32 drive_of(const char *s, u32 ram)
{
    int d = disc_find(s, ram);
    return d < 0 ? 8 : d;
}
static err no_disc(void) { return disc_missing(); }

static err free_space(u32 *r, u32 ram)
{
    u32 d = drive_of((const char *)r[0], ram), i, n, all = 0, most = 0;
    if (d > 7) return no_disc();
    if (!disc_size(d)) return disc_failed(ON(d, 0));
    if (new_map(d)) all = most = new_free();    /* it need not be in one piece */
    else for (i = 0; i < MAP[0x1FE]; i += 3) {
        n = get3(MAP + 0x100 + i) << 8;
        all += n;
        if (n > most) most = n;
    }
    r[0] = all;
    r[1] = most;
    return 0;
}
static err describe(u32 *r, u32 ram)
{
    u32 d = drive_of((const char *)r[0], ram), size, i, heads = 1, sectors = 16;
    u8 *to = (u8 *)r[1];
    if (d > 7) return no_disc();
    size = disc_size(d);
    if (!size) return disc_failed(ON(d, 0));
    if (d > 3 && d < 6 && !hard_shape(d, &heads, &sectors)) return disc_failed(ON(d, 0));
    if (new_map(d)) { mem_copy(to, new_record(), 60); mem_set(to + 60, 0, 4); return 0; }
    mem_set(to, 0, 64);
    if (d < 4) mem_copy(to, &floppies[size == 3200], 4);
    else if (d == 6) mem_copy(to, created_record(), 12);
    else to[0] = 8, to[1] = sectors, to[2] = heads;
    i = disc_root(d) << 8;
    to[12] = i, to[13] = i >> 8;
    size <<= 8;
    for (i = 0; i < 4; i++) to[16 + i] = size >> 8 * i;
    to[20] = MAP[0x1FB];
    to[21] = MAP[0x1FC];
    for (i = 0; i < 10; i++) to[22 + i] = MAP[(i & 1 ? 0x1F6 : 0xF7) + i / 2];
    return 0;
}
static err drives(u32 *r, u32 ram)
{
    u32 d;
    if (ram > 1) { created_drives(r, ram); return 0; }
    r[0] = ram ? 0 : config_drive();
    r[1] = ram ? (u32)hard_present(RAM_DRIVE) : config_floppies();
    for (r[2] = 0, d = 4; !ram && d < 6; d++) r[2] += hard_present(d);
    return 0;
}
/* The map and root directory of an empty floppy disc in memory */
static err structure(u32 *r)
{
    const u8 *record = (const u8 *)r[1];
    const u32 *bad_at = (const u32 *)r[3];
    u32 kind = r[2] & 0x40 ? !(r[2] & 0x80) : 2, total = get4(record + 16) >> 8, i, spare, at;
    char name[12];
    if (kind == 2 && (r[2] & 0x80 || total != 3200)) return bad();
    if (total < 16) return bad();
    for (i = 0; i < 10 && record[22 + i] > ' '; i++) name[i] = record[22 + i];
    name[i] = 0;
    floppy_image((u8 *)r[0]);
    i = new_disc(6, total, kind, name);
    if (i && kind == 2 && bad_at)
        for (; *bad_at < 0x20000000; bad_at++) {
            at = *bad_at >> 8;
            /* a place next to the last one can be out of use already */
            if (!new_holder(6, at, &spare)) i = i && new_defect(at, spare);
            else if (at < 16) i = 0;
        }
    disc_written(6);
    floppy_image(0);
    if (!i) return bad();
    r[3] = kind == 2 ? 0x1000 : kind ? 0xC00 : 0x700;
    return 0;
}

err created_create(u32 *r);
static err common(u32 *r, u32 number, u32 ram)
{
    switch (number) {
    case 0: return disc_op(r, ram);
    case 2: return drives(r, ram);
    case 3: return free_space(r, ram);
    case 5: return describe(r, ram);
    }
    return problem(0x1E6, "Unknown SWI");
}
/* The functions of modules.S; r = r0 to r9 */
err adfs_swi(u32 *r, u32 number)
{
    u32 was = disc_retries;
    if (number == 1) {
        hard_controller(r[2], r[3], r[4]);      /* it is polled */
        disc_written(4);
        disc_written(5);
        return 0;
    }
    if (number != 4) return common(r, number, 0);
    r[1] &= r[0];
    r[2] = was;
    r[3] = disc_retries = (was & ~r[0]) ^ r[1];
    return 0;
}
err ramfs_swi(u32 *r, u32 number) { return common(r, number, 1); }
err filecore_swi(u32 *r, u32 number)
{
    if (number == 4) return structure(r);
    if (number == 1) return created_create(r);
    return common(r, number, created_group(r[8]));
}
