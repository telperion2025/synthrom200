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
 * How a disc is divided is in the disc record in its boot block, at &C00.
 */
#include "kernel.h"
#include "newmap.h"

#define HDC(off)   WORD(0x032D0000 + (off))
#define COMMAND    HDC(0x00)
#define DATA_OUT   HDC(0x04)
#define STATUS     ((HDC(0x20) >> 8) & 0xFF)
#define DATA_IN    HDC(0x24)
#define IOC_IRQB   BYTE(0x03200020)
#define UNIT(n)    ((n) + 1)                    /* the controller's name for it */

enum { BUSY = 0x80, READY = 0x80 };             /* status, drive's status */
enum { SPECIFY = 0xE8, RECALIBRATE = 0xC8, SEEK = 0xC0, READ = 0x40,
       WRITE = 0x87, CHECK_DRIVE = 0x28, ABORT = 0xF0, RECALL = 0x08 };
enum { ABORTED = 4, NOT_READY = 0x20, CORRECTED = 0x48 };            /* errors */
enum { UNITS = 2, A_WHILE = 3000, SECONDS = 1200000 };  /* loops */

typedef struct { u32 heads, sectors, cylinders, at, known; } unit;
static struct {
    unit unit[UNITS];
    u32 there;                                  /* the controller is */
    u32 ready;                                  /* bit n: drive 4 + n */
    u32 chosen;                                 /* unit specified last, + 1 */
    u32 hurry;                                  /* no time for the sound */
} H __attribute__((section(".kernel_bss")));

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
    u32 c = u->cylinders - 1;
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
/* Sectors of one cylinder -> the error. */
static u32 access(u32 write, u32 n, u32 cylinder, u32 sector, u8 *p, u32 count)
{
    unit *u = &H.unit[n];
    u32 head = sector / u->sectors, i, loops;
    u8 to[4] = { UNIT(n), 0, cylinder >> 8, cylinder };
    u8 what[8] = { UNIT(n), head, cylinder >> 8, cylinder, head, sector - head * u->sectors,
                   count >> 8, count };
    if (!specify(n)) return 1;
    if (u->at != cylinder) {
        u->at = ~0u;
        if (!begin(SEEK, to, 4)) return 1;
        i = end(SECONDS, 0);
        if (i) return i;
        u->at = cylinder;
    }
    if (!begin(write ? WRITE : READ, what, 8)) return 1;
    for (i = 0; ; i++, p += 256) {
        if (!H.hurry) sound_wait();
        for (loops = SECONDS; loops && !(IOC_IRQB & 8); loops--) ;
        if (!loops || !(STATUS & BUSY)) break;
        if (i == count) break;                  /* it wants more? */
        if (write) hdc_out(p);
        else hdc_in(p);
    }
    i = end(A_WHILE, 0);
    return i;
}
static u32 with_retries(u32 write, u32 n, u32 cylinder, u32 sector, u8 *p, u32 count)
{
    u32 i, e = 0, irqs;
    for (i = 0; i < 8; i++) {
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
/* Finds out how the disc is divided. */
static int look(u32 n)
{
    unit *u = &H.unit[n];
    const u8 *b;
    u32 i, sum, size;
    u->heads = 8, u->sectors = 32, u->cylinders = 1024;
    H.chosen = 0;
    if (recalibrate(n)) return 0;
    b = (const u8 *)0x4F00;                     /* room for a sector */
    if (with_retries(0, n, 0, 12, (u8 *)b, 1)) return 0;
    for (sum = i = 0; i < 256; i++) sum = (sum & 0xFF) + (sum >> 8) + b[i];
    if (with_retries(0, n, 0, 13, (u8 *)b, 1)) return 0;
    for (i = 0; i < 255; i++) sum = (sum & 0xFF) + (sum >> 8) + b[i];
    if ((((sum & 0xFF) + (sum >> 8)) & 0xFF) != b[255]) return 0;
    size = b[0xD0] | b[0xD1] << 8 | b[0xD2] << 16 | (u32)b[0xD3] << 24;
    if (b[0xC0] != 8 || !b[0xC1] || !b[0xC2] || b[0xC2] > 8) return 0;
    u->sectors = b[0xC1];
    u->heads = b[0xC2];
    u->cylinders = (size >> 8) / (u->sectors * u->heads);
    H.chosen = 0;
    if (!u->cylinders || u->cylinders > 1024) return 0;
    u->known = 1;
    return 1;
}

/* Is there such a drive, turning? */
int hard_ready(u32 drive)
{
    u32 d = drive - 4;
    if (drive == 7) return ram_disc_size() != 0;
    if (d >= UNITS || d >= config_hard_discs() || !H.there) return 0;
    if (!(H.ready >> d & 1) && drive_status(d) & READY) H.ready |= 1 << d;
    return H.ready >> d & 1;
}
/* n sectors from or to p -> 1, or 0 if there was an error. */
u32 k_hard(u32 write, u32 sector, u8 *p, u32 n)
{
    u32 d = (sector >> 29) - 4, s = sector & 0x1FFFFFFF, per, cylinder, first, count;
    unit *u = &H.unit[d];
    if (sector >> 29 < 4) return (sector & NEW_OBJECT ? k_mapped : k_floppy)(write, sector, p, n);
    write = !!write;
    if (d == 3) return ram_disc_sectors(write, s, p, n);
    if (!hard_ready(d + 4)) return 0;           /* it may have started late */
    if (!u->known && !look(d)) return 0;
    per = u->sectors * u->heads;
    for (; n; n -= count, s += count, p += count * 256) {
        cylinder = s / per;
        first = s - cylinder * per;
        count = per - first < n ? per - first : n;
        if (cylinder >= u->cylinders) return 0;
        if (with_retries(write, d, cylinder, first, p, count)) return 0;
    }
    return 1;
}
int hard_present(u32 drive)
{
    if (drive == 7) return ram_disc_size() != 0;
    return drive >= 4 && drive - 4 < config_hard_discs() && H.ready >> (drive - 4) & 1;
}

/* At a reset.  Without a controller its status is no register. */
void hard_reset(void)
{
    u32 i;
    mem_set(&H, 0, sizeof H);
    for (i = 0; i < UNITS; i++)
        H.unit[i].heads = H.unit[i].sectors = 1, H.unit[i].cylinders = 1024;
    H.there = stop() && specify(0);
    if (!H.there) return;
    for (i = 0; i < UNITS; i++) if (drive_status(i) & READY) H.ready |= 1 << i;
}
