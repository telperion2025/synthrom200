/* SPDX-License-Identifier: Apache-2.0
 * hard.c - the ST506 hard discs of the A400 machines, drives 4 and 5.
 *
 * Written from Hitachi's data sheet of the controller, the HD63463, and
 * Acorn's A440 service manual: the controller is on the 16 bit I/O bus at
 * &032D0000, with address lines for its register select (A2), its read/write
 * line (A5) and its DMA acknowledge (A3); in the DMA cycles, which the
 * processor makes, the read/write line has the opposite sense.  Its request
 * is bit 3 of the IOC's IRQ B; it is polled here.
 *
 * Drive 4 is the controller's unit 1: found by asking it for each unit's state in
 * Arculator.  There its status bit for the end of a command is not always set,
 * so only the busy bit is waited for.
 *
 * Drive 7, the RAM disc, and the floppy drives come through here too.
 *
 * How a disc is divided is in the disc record in its boot block, at &C00, with
 * a list of its damaged sectors and what this controller should be told.  The
 * controller itself is limited to 8 heads and 1024 cylinders.
 */
#include "kernel.h"
#include "newmap.h"

#define HDC(off)   WORD(H.base + (off))
#define COMMAND    HDC(0x00)
#define DATA_OUT   HDC(0x04)
#define STATUS     ((HDC(0x20) >> 8) & 0xFF)
#define DATA_IN    HDC(0x24)
#define REQUEST    (BYTE(H.poll) & H.poll_bits)   /* bit 3 of the IOC's IRQ B */
#define UNIT(n)    ((n) + 1)                    /* the controller's name for it */

enum { BUSY = 0x80, READY = 0x80 };             /* status, drive's status */
enum { SPECIFY = 0xE8, RECALIBRATE = 0xC8, SEEK = 0xC0, READ = 0x40,
       WRITE = 0x87, CHECK_DRIVE = 0x28, ABORT = 0xF0, RECALL = 0x08,
       READ_ID = 0x60, WRITE_FORMAT = 0xA3 };
enum { ABORTED = 4, NOT_READY = 0x20, NO_SECTOR = 0x58, CORRECTED = 0x48 };            /* errors */
enum { UNITS = 2, A_WHILE = 3000, SECONDS = 1200000 };  /* loops */

/* more: 0, or the first &1C0 bytes of the boot block, the damaged sectors and
 * the parameters.  known: 1, or 2 if the damaged sectors are in the new kind of
 * map and count like all others */
typedef struct { u32 heads, sectors, cylinders, at, known; const u8 *more; } unit;
static struct {
    unit unit[UNITS];
    u32 base, poll, poll_bits;                  /* the controller, and its request */
    u32 error;                                  /* of the last command, 0 if none */
    u32 there;                                  /* the controller is */
    u32 ready;                                  /* bit n: drive 4 + n */
    u32 chosen;                                 /* unit specified last, + 1 */
    u32 hurry;                                  /* no time for the sound */
} H __attribute__((section(".kernel_bss")));

#define NUMBER(s) ((s) & 0x1FFFFFFFu)
/* ADFS_Retries: how often again, a byte each: hard discs, floppy discs, those
 * just put in, and the check after *Format */
u32 disc_retries __attribute__((section(".kernel_bss")));
static void find_drives(void);

static void sound_wait(void)
{
    u32 irqs;
    if (H.hurry || !(BYTE(0x03200024) & 2)) return;
    irqs = irqs_off();
    if (BYTE(0x03200024) & 2) k_sound(1);
    irqs_back(irqs);
}
/* Waits until the bits of mask of the status are clear -> 1, or 0. */
static int wait(u32 mask, u32 loops)
{
    while (loops--) {
        if (!(STATUS & mask)) return 1;
        sound_wait();
    }
    return 0;
}
static int recall(void)
{
    COMMAND = RECALL | RECALL << 16;
    return wait(0xFE, A_WHILE);
}
static int stop(void)
{
    COMMAND = ABORT | ABORT << 16;
    if (!wait(BUSY, A_WHILE) || (DATA_IN & 0xFF) != ABORTED) return 0;
    return recall();
}
/* Starts a command with n bytes of parameters, an even number. */
static int begin(u32 code, const u8 *p, u32 n)
{
    u32 i, w;
    if (STATUS & 0xFE && !recall() && !stop()) return 0;
    for (i = 0; i < n; i += 2) {
        w = p[i] << 8 | p[i + 1];
        DATA_OUT = w | w << 16;
    }
    COMMAND = code | code << 16;
    return 1;
}
/* Waits for its end -> the error, 0 if none; r = the next two bytes. */
static u32 end(u32 loops, u32 *r)
{
    u32 e, more;
    if (!wait(BUSY, loops)) {
        stop();
        return 1;
    }
    e = DATA_IN & 0xFF;
    more = DATA_IN & 0xFFFF;                    /* unit, or head */
    more = more << 16 | (DATA_IN & 0xFFFF);
    if (r) *r = more;
    return recall() ? e : 1;
}

/* Tells the controller about a drive.  Error correction, address marks not in
 * the check, bytes by DMA in blocks, 125 us between steps. */
static int specify(u32 n)
{
    const unit *u = &H.unit[n];
    const u8 *m = u->more ? u->more + 0x1B0 : 0;
    u32 c = u->cylinders - 1, v;
    u8 p[16];
    if (H.chosen == n + 1) return 1;
    H.chosen = 0;
    if (!stop()) return 0;                      /* or it may write by mistake */
    p[0] = 0x1F;
    p[1] = 0xC2;
    p[2] = 0;
    p[3] = 0x0F;
    p[4] = 10 << 2 | c >> 8;                    /* six turns to find a sector */
    p[5] = c;
    p[6] = u->heads - 1;
    p[7] = u->sectors - 1;
    p[8] = 28 << 3 | 1;                         /* 10 us steps, 256 bytes */
    p[9] = 16;                                  /* gaps */
    p[10] = 10;
    p[11] = 15;
    p[12] = p[14] = c >> 8;                     /* low current and precomp */
    p[13] = p[15] = c;
    if (m && m[4] >= 8 && m[5] >= 9) {          /* the disc has its own */
        p[2] = m[3];
        p[8] = (m[6] & 7) == 1 ? m[6] : m[6] << 3 | 1;
        p[9] = m[7];
        p[10] = m[4];
        p[11] = m[5];
        if ((v = m[8] | m[9] << 8) < c) p[12] = v >> 8, p[13] = v;
        if ((v = m[10] | m[11] << 8) < c) p[14] = v >> 8, p[15] = v;
    }
    if (!begin(SPECIFY, p, 16) || !wait(BUSY, A_WHILE) || !recall())
        return 0;
    H.chosen = n + 1;
    return 1;
}
static u32 recalibrate(u32 n)
{
    u8 p[2] = { UNIT(n), 0 };
    H.unit[n].at = 0;
    return begin(RECALIBRATE, p, 2) ? end(2 * SECONDS, 0) : 1;
}
static u32 seek(u32 n, u32 cylinder)
{
    unit *u = &H.unit[n];
    u8 to[4] = { UNIT(n), 0, cylinder >> 8, cylinder };
    u32 e;
    if (u->at == cylinder) return 0;
    u->at = ~0u;
    e = begin(SEEK, to, 4) ? end(SECONDS, 0) : 1;
    if (!e) u->at = cylinder;
    return e;
}
/* Sectors of one cylinder -> the error. */
static u32 access(u32 write, u32 n, u32 cylinder, u32 sector, u8 *p, u32 count)
{
    unit *u = &H.unit[n];
    u32 head = sector / u->sectors, i, loops;
    u8 what[8] = { UNIT(n), head, cylinder >> 8, cylinder, head, sector - head * u->sectors,
                   count >> 8, count };
    if (!specify(n)) return 1;
    if ((i = seek(n, cylinder))) return i;
    if (!begin(write ? WRITE : READ, what, 8)) return 1;
    for (i = 0; ; i++, p += 256) {
        if (!H.hurry) sound_wait();
        for (loops = SECONDS; loops && !REQUEST; loops--) ;
        if (!loops || !(STATUS & BUSY)) break;
        if (i == count) break;                  /* it wants more? */
        if (write) hdc_out(p, H.base + 0x28);
        else hdc_in(p, H.base + 8);
    }
    i = end(A_WHILE, 0);
    return i;
}
static u32 with_retries(u32 write, u32 n, u32 cylinder, u32 sector, u8 *p, u32 count)
{
    u32 i, e = 0, irqs;
    for (i = 0; i <= (disc_retries & 0xFF) || i < 2; i++) {
        irqs = i ? irqs_off() : 0;              /* it may have been too slow */
        H.hurry = i;
        e = access(write, n, cylinder, sector, p, count);
        H.hurry = 0;
        if (i) irqs_back(irqs);
        if (!e) return 0;
        if (e == CORRECTED && count == 1) return 0;     /* the data are right */
        if (count > 1) {
            if (!i) continue;
            for (i = 0;                         /* find the bad one */ i < count; i++) {
                e = with_retries(write, n, cylinder, sector + i, p + 256 * i, 1);
                if (e) return e;
            }
            return 0;
        }
        if (e == NOT_READY) break;
        if (i & 1) {
            H.chosen = 0;
            if (specify(n)) recalibrate(n);
        }
    }
    return e;
}

static u32 drive_status(u32 n)
{
    u8 p[2] = { UNIT(n), 0 };
    u32 r;
    if (!specify(n) || !begin(CHECK_DRIVE, p, 2) || end(A_WHILE, &r)) return 0;
    return r >> 24 == UNIT(n) ? r >> 8 & 0xFF : 0;    /* US 00 DST 00 */
}
static int look(u32 n);
static u32 word(const u8 *p) { return p[0] | p[1] << 8 | p[2] << 16 | (u32)p[3] << 24; }
/* A list of damaged sectors ends with one that is not on the disc. */
static u32 defect(const u8 *more, u32 i)
{
    u32 v = i < 0x1B0 / 4 ? word(more + 4 * i) : ~0u;
    return v < 0x20000000 ? v >> 8 : ~0u;
}
/* Unit n is divided as a disc record says -> 1, or 0 if that cannot be. */
static int divide(u32 n, const u8 *record, const u8 *more)
{
    unit *u = &H.unit[n];
    u32 all = word(record + 16) >> 8, per = record[1] * record[2], i;
    if (record[0] != 8 || !per || record[2] > 8) return 0;
    if (more && !record[4]) for (i = 0; defect(more, i) != ~0u; i++) all++;
    all = (all + per - 1) / per;
    if (!all || all > 1024) return 0;
    u->sectors = record[1];
    u->heads = record[2];
    u->cylinders = all;
    u->more = more;
    H.chosen = 0;
    return u->known = record[4] ? 2 : 1;        /* bits of an id */
}
/* For calls from outside: the disc in a drive is as a record says, with what
 * follows it there if more is 1.  keep: 6 words, for the way back -> 1, or 0 */
int hard_divide(u32 drive, const u8 *record, int more, u32 *keep)
{
    unit *u = &H.unit[drive - 4];
    if (!hard_ready(drive)) return 0;
    if (keep) mem_copy(keep, u, sizeof *u);
    return divide(drive - 4, record, more ? record + 64 : u->more);
}
/* From now on: with the list and parameters that follow it */
int hard_specify(u32 drive, const u8 *record)
{
    unit *u = &H.unit[drive - 4];
    if (!u->more) u->more = get_room(0x1C0);
    if (!u->more) return 0;
    mem_copy((u8 *)u->more, record + 64, 0x1C0);
    return divide(drive - 4, record, u->more);
}
void hard_as_before(u32 drive, const u32 *keep)
{
    u32 at = H.unit[drive - 4].at;
    mem_copy(&H.unit[drive - 4], keep, sizeof(unit));
    H.unit[drive - 4].at = at;
    H.chosen = 0;
}
/* The boot block of a disc, from what is known, for DescribeDisc: heads,
 * sectors to a track -> 1, or 0 */
int hard_shape(u32 drive, u32 *heads, u32 *sectors)
{
    const unit *u = &H.unit[drive - 4];
    if (!hard_ready(drive) || (!u->known && !look(drive - 4))) return 0;
    *heads = u->heads;
    *sectors = u->sectors;
    return 1;
}
/* Finds out how the disc is divided. */
static int look(u32 n)
{
    unit *u = &H.unit[n];
    const u8 *b;
    u8 *defects;
    u32 i, sum;
    u->heads = 8, u->sectors = 32, u->cylinders = 1024;
    H.chosen = 0;
    if (recalibrate(n)) return 0;
    b = (const u8 *)0x4F00;                     /* room for a sector */
    if (with_retries(0, n, 0, 12, (u8 *)b, 1)) return 0;
    if (!u->more) u->more = get_room(0x1C0);
    defects = (u8 *)u->more;
    if (defects) mem_copy(defects, b, 256);
    else if (defect(b, 0) != ~0u) return 0;     /* they have to be known */
    for (sum = i = 0; i < 256; i++) sum = (sum & 0xFF) + (sum >> 8) + b[i];
    if (with_retries(0, n, 0, 13, (u8 *)b, 1)) return 0;
    if (defects) mem_copy(defects + 256, b, 0xC0);
    for (i = 0; i < 255; i++) sum = (sum & 0xFF) + (sum >> 8) + b[i];
    if ((((sum & 0xFF) + (sum >> 8)) & 0xFF) != b[255]) return 0;
    return divide(n, b + 0xC0, defects);
}

/* Is there such a drive, turning? */
int hard_ready(u32 drive)
{
    u32 d = drive - 4;
    if (drive == 7) return ram_disc_size() != 0;
    if (drive == 6) return created_ready();
    if (d >= UNITS || d >= config_hard_discs() || !H.there) return 0;
    if (!(H.ready >> d & 1) && drive_status(d) & READY) H.ready |= 1 << d;
    return H.ready >> d & 1;
}
/* n sectors from or to p -> 1, or 0 if there was an error. */
u32 k_hard(u32 write, u32 sector, u8 *p, u32 n)
{
    if (sector & NEW_OBJECT) return k_mapped(write, sector, p, n);
    return cache_sectors(write, sector, p, n);
}
/* and those of the disc itself */
u32 disc_sectors(u32 write, u32 sector, u8 *p, u32 n)
{
    u32 d = (sector >> 29) - 4, s = sector & 0x1FFFFFFF, per, cylinder, first, count;
    unit *u = &H.unit[d];
    if (sector >> 29 < 4 || d == 2) return k_floppy(write, sector, p, n);
    write = !!write;
    H.error = NOT_READY;
    if (d == 3) return ram_disc_sectors(write, s, p, n);
    if (!hard_ready(d + 4)) return 0;           /* it may have started late */
    if (!u->known && !look(d)) return 0;
    per = u->sectors * u->heads;
    for (; n; n -= count, s += count, p += count * 256) {
        u32 at = s, i, bad = ~0u;               /* damaged sectors do not count */
        if (u->more && u->known == 1) for (i = 0; (bad = defect(u->more, i)) <= at; i++) at++;
        cylinder = at / per;
        first = at - cylinder * per;
        count = per - first < n ? per - first : n;
        if (count > bad - at) count = bad - at;
        if (cylinder >= u->cylinders) { H.error = NO_SECTOR; return 0; }
        if ((H.error = with_retries(write, d, cylinder, first, p, count))) return 0;
    }
    return 1;
}
u32 hard_error(void) { return H.error; }
/* What DiscOp does with a whole track, at sector: 3 = its ids to p, 4 = formats
 * it with those at p, 5 = goes there, 6 = to track 0 -> 1, or 0.  An id is the
 * cylinder, high byte first, the head and the sector. */
int hard_track(u32 op, u32 sector, u8 *p)
{
    u32 d = (sector >> 29) - 4, s = NUMBER(sector) / H.unit[d].sectors, i, k, v, loops;
    unit *u = &H.unit[d];
    u32 cylinder = s / u->heads, head = s - cylinder * u->heads;
    u8 read[6] = { UNIT(d), head, 0, 0, 0, u->sectors }, format[4] = { UNIT(d), head, 0, u->sectors };
    u8 ids[256];
    H.error = NOT_READY;
    if (!hard_ready(d + 4) || (!u->known && !look(d))) return 0;
    H.error = 1;
    if (!specify(d)) return 0;
    if (op == 6) return !(H.error = recalibrate(d));
    if (cylinder >= u->cylinders) { H.error = NO_SECTOR; return 0; }
    if ((H.error = seek(d, cylinder)) || op == 5) return !H.error;
    if (op == 4) {
        mem_set(ids, 0, sizeof ids);
        mem_copy(ids, p, 4 * u->sectors);
    }
    if (!(op == 4 ? begin(WRITE_FORMAT, format, 4) : begin(READ_ID, read, 6))) return 0;
    for (i = 0; i < u->sectors; i += op == 4 ? 64 : 1) {
        for (loops = SECONDS; loops && !REQUEST; loops--) ;
        if (!loops || !(STATUS & BUSY)) break;
        if (op == 4) hdc_out(ids, H.base + 0x28);
        else for (k = 0; k < 2; k++) {
            v = HDC(8);
            *p++ = v;
            *p++ = v >> 8;
        }
    }
    return !(H.error = end(SECONDS, 0));
}
/* ADFS_HDC: another controller, which is polled, too. */
void hard_controller(u32 base, u32 poll, u32 bits)
{
    H.base = base;
    H.poll = poll;
    H.poll_bits = bits;
    H.ready = H.chosen = 0;
    mem_set(H.unit, 0, sizeof H.unit);
    find_drives();
}
int hard_present(u32 drive)
{
    if (drive == 7) return ram_disc_size() != 0;
    return drive >= 4 && drive - 4 < config_hard_discs() && H.ready >> (drive - 4) & 1;
}

static void find_drives(void)
{
    u32 i;
    for (i = 0; i < UNITS; i++)
        H.unit[i].heads = H.unit[i].sectors = 1, H.unit[i].cylinders = 1024;
    H.there = stop() && specify(0);
    if (!H.there) return;
    for (i = 0; i < UNITS; i++) if (drive_status(i) & READY) H.ready |= 1 << i;
}
/* At a reset.  Without a controller its status is no register. */
void hard_reset(void)
{
    mem_set(&H, 0, sizeof H);
    H.base = 0x032D0000;
    H.poll = 0x03200020;
    H.poll_bits = 8;
    disc_retries = 0x02010507;
    find_drives();
}
