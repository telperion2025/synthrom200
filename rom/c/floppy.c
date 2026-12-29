/* SPDX-License-Identifier: Apache-2.0
 * floppy.c - floppy discs in drives 0 to 3: their sectors, *Format and *Verify.
 *
 * Written from the data sheet of the WD1772 and the public descriptions of the
 * ADFS disc formats only.  A disc has 80 tracks on each of 2 sides, with 16
 * sectors of 256 bytes (L, 640K) or 5 of 1024 (D and E, 800K; see newmap.c for
 * how they differ).  Which of them it is
 * shows from what is read: every read has room for 1024 bytes.
 *
 * The bytes come and go by FIQ (fdc_start in calls.S).  The controller works on
 * after the last one: a command given then would be lost, so it has to be idle
 * first.  IRQs are off, as in any SWI; poll does what cannot wait.
 */
#include "kernel.h"
#include "hooks.h"

err   problem(u32 number, const char *text);    /* wimp.c */
void *get_room(u32 n);
void  give_back(void *p);
void  fdc_start(u32 write, u32 command, u8 *p, u32 n);  /* calls.S */
u32   fdc_stop(void);                           /* gives the bytes left */
void  fdc_poll(u32 which);

#define COMMAND    BYTE(0x03310000)
#define STATUS     BYTE(0x03310000)
#define TRACK      BYTE(0x03310004)
#define SECTOR     BYTE(0x03310008)
#define DATA       BYTE(0x0331000C)
#define LATCH_A    BYTE(0x03250040)             /* drive, side and motor, all inverted */
#define LATCH_B    BYTE(0x03250018)
#define IOC_A      BYTE(0x03200010)
#define IOC_B      BYTE(0x03200024)
#define HELD       ((u8 *)0x5500)               /* "floppy block" in mksynthrom.c */
#define ON(d, s)   ((u32)(d) << 29 | (s))
#define NUMBER(s)  ((s) & 0x1FFFFFFFu)

enum { RESTORE = 0x00, SEEK = 0x10, STEP_IN = 0x50, STEP_OUT = 0x70, READ = 0x80, WRITE = 0xA0,
       READ_TRACK = 0xE4, FORMAT = 0xF4, STOP = 0xD0 };
enum { BUSY = 1, LOST = 4, BAD_DATA = 8, NOT_FOUND = 0x10, PROTECTED = 0x40, NEVER = 0x100 };
enum { SECOND = 100000 };                       /* turns of a waiting loop, about */
enum { TRACKS = 80, BLOCK = 1024, UNKNOWN = 255, STARTED = 0x466C6F70 };

typedef struct { u32 count, size, code, total; } shape;
static const shape shapes[2] = { { 16, 256, 1, 2560 }, { 5, 1024, 3, 3200 } };

static struct {
    u32 started;                                /* the rest is good */
    u8 kind[4];                                 /* of the disc: L or D, */
    u8 head[4];                                 /* the track, */
    u32 empty[4];                               /* 0, or until when nothing is tried */
    u32 good;                                   /* bit n: the last try was */
    u32 held, when, changed;                    /* block in HELD + 1, or 0 */
    u32 status;                                 /* of the last command */
    u8 *image;                                  /* of the start of a disc, drive 6 */
    u32 last, last_when;                        /* drive + 1 that was in use */
    u32 single;                                 /* density, if not 0 */
} S __attribute__((section(".kernel_bss")));

/* The clock, the keyboard and the sound */
static void poll(void)
{
    if (IOC_A & 0x28) fdc_poll(0);
    if (IOC_B & 0x82) fdc_poll(1);
}
static int idle(u32 loops)
{
    while (STATUS & BUSY) {
        if (!loops--) { COMMAND = STOP; return 0; }
        poll();
    }
    return 1;
}
/* A command with bytes from or to p -> how many of them were left; S.status =
 * NEVER if it did not end. */
static u32 run(u32 write, u32 command, u8 *p, u32 n, u32 loops)
{
    u32 left;
    int ended;
    fdc_start(write, command, p, n);
    ended = idle(loops);
    left = fdc_stop();
    S.status = ended ? STATUS : NEVER;
    return left;
}
static void select(u32 d, u32 side)
{
    LATCH_A = (0x0F ^ 1 << d) | (side ? 0 : 0x10);
    LATCH_B = S.single ? 0x0A : 0x08;
    idle(SECOND / 20);
}
/* Moves the heads -> 1, or 0 if there is no disc: then it never ends. */
static int place(u32 d, u32 track, u32 side)
{
    u32 far;
    select(d, side);
    S.status = NEVER;
    if (S.head[d] >= TRACKS) {
        COMMAND = RESTORE | config_step(d);
        if (!idle(3 * SECOND)) return 0;
        S.head[d] = 0;
    }
    far = track > S.head[d] ? track - S.head[d] : S.head[d] - track;
    TRACK = S.head[d];
    DATA = track;
    S.head[d] = UNKNOWN;
    COMMAND = SEEK | config_step(d);
    if (!idle(SECOND + far * (SECOND / 40))) return 0;
    S.head[d] = track;
    return 1;
}
/* Where sector s, of 256 bytes, is -> the sector there, or -1. */
static int find(u32 kind, u32 s, u32 *track, u32 *side)
{
    if (s >= shapes[kind].total) return -1;
    if (kind) {
        u32 half = (s >> 2) / 5;
        *track = half >> 1;
        *side = half & 1;
        return (s >> 2) - half * 5;
    }
    *side = s >= 80 * 16;                       /* all of side 0 first */
    *track = (s >> 4) - (*side ? 80 : 0);
    return s & 15;
}

/* How often a sector is tried: the byte of disc_retries at bit at says how often
 * again */
static u32 tries_of(u32 at) { return (disc_retries >> at & 0xFF) + 1; }

/* Reads the sector with s into HELD, as the disc in drive d has it. */
static int get(u32 d, u32 s)
{
    u32 tries = tries_of(S.good >> d & 1 ? 8 : 16), track, side, got = 0;
    int n;
    S.held = 0;
    if (S.empty[d]) {
        if (S.empty[d] - TICKS - 1 < 100) return 0;
        S.empty[d] = 0;
    }
    for (; tries; tries--) {
        n = find(S.kind[d], s, &track, &side);
        if (n < 0) {                            /* perhaps it is the other kind */
            S.kind[d] ^= 1;
            if ((n = find(S.kind[d], s, &track, &side)) < 0) break;
        }
        if (place(d, track, side)) {
            SECTOR = n;
            got = BLOCK - run(0, READ, HELD, BLOCK, S.good >> d & 1 ? 2 * SECOND : SECOND / 2);
        }
        if (S.status == NEVER) {
            S.good &= ~(1u << d);
            /* While booting the clock does not run yet. */
            S.empty[d] = TICKS ? TICKS + 101 : 0;
            return 0;
        }
        if (!(S.status & (NOT_FOUND | BAD_DATA | LOST)) && got == shapes[S.kind[d]].size) {
            S.good |= 1u << d;
            S.when = TICKS;
            S.held = (S.kind[d] ? ON(d, s & ~3u) : ON(d, s)) + 1;
            return 1;
        }
        if (got == 256) S.kind[d] = 0;
        else if (got == 1024) S.kind[d] = 1;
        else if (S.status & NOT_FOUND) S.kind[d] ^= 1;
    }
    S.good &= ~(1u << d);
    return 0;
}
static int put(u32 d, u32 s, u8 *p)
{
    u32 tries, track, side;
    const shape *k = &shapes[S.kind[d]];
    int n = find(S.kind[d], s, &track, &side);
    if (n < 0) return 0;
    for (tries = tries_of(8); tries; tries--) {
        if (!place(d, track, side)) return 0;
        SECTOR = n;
        if (!run(1, WRITE, p, k->size, 2 * SECOND) && !(S.status & 0x15C)) return 1;
        if (S.status & (PROTECTED | NEVER)) return 0;
    }
    return 0;
}
static int flush(void)
{
    u32 s = S.held - 1;
    if (!S.changed) return 1;
    S.changed = 0;
    if (put(s >> 29, NUMBER(s), HELD)) return 1;
    S.held = 0;
    return 0;
}

static void begin(void)
{
    if (S.started == STARTED) return;
    mem_set(&S, 0, sizeof S);
    mem_set(S.head, UNKNOWN, 4);
    S.good = 15;
    S.started = STARTED;
}
static int transfer(u32 write, u32 sector, u8 *p, u32 n)
{
    u32 d = sector >> 29, s = NUMBER(sector), step;
    begin();
    if (d == 6) {
        if (write) mem_copy(S.image + s * 256, p, n * 256);
        else mem_copy(p, S.image + s * 256, n * 256);
        return 1;
    }
    for (; n; n -= step, s += step, p += step * 256) {
        u32 of = S.kind[d] ? s & ~3u : s;
        int have = S.held == ON(d, of) + 1 && (S.changed || TICKS - S.when < 50);
        step = 1;
        if (write && !S.kind[d]) {
            if (!flush() || !put(d, s, p)) return 0;
            S.held = 0;
        } else if (write && !(s & 3) && n >= 4) {
            if (have) S.changed = 0;            /* all of it is new */
            if (!flush() || !put(d, s, p)) return 0;
            S.held = 0;
            step = 4;
        } else {
            if (!have && (!flush() || !get(d, s))) return 0;
            u8 *at = HELD + (S.kind[d] ? (s & 3) << 8 : 0);
            if (!write) { mem_copy(p, at, 256); continue; }
            if (!S.kind[d]) return 0;           /* another disc */
            mem_copy(at, p, 256);
            S.changed = 1;
            S.when = TICKS;
            /* 2: more will come, to the sectors after this one, or at least
             * to the directory. */
            if (((n == 1 && write != 2) || (s & 3) == 3) && !flush()) return 0;
        }
    }
    S.last = d + 1;
    S.last_when = TICKS;
    return 1;
}
/* n sectors of 256 bytes from or to p -> 1, or 0 if there was an error. */
u32 k_floppy(u32 write, u32 sector, u8 *p, u32 n)
{
    u32 irqs, ok;
    if (sector >> 29 == 6 && !S.image) return created_transfer(write, NUMBER(sector), p, n);
    tell(0x0C, 0, 0, 0);                        /* Service_ClaimFIQ and ReleaseFIQ */
    irqs = irqs_off();
    ok = transfer(write, sector, p, n);
    irqs_back(irqs);
    tell(0x0B, 0, 0, 0);
    return ok;
}
/* What DiscOp does with a disc of any shape: op 1 = reads a sector of size
 * bytes, 2 = writes it, 3 = reads a track, 4 = writes one, 5 = goes there, 6 =
 * to track 0, 7 = a track in, 8 = out.  sector is for the first two only.
 * -> 1, or 0 if there was an error, which floppy_error() tells */
static int do_track(const floppy_place *a, u32 op, u8 *p, u32 size)
{
    u32 d = a->drive, tries, left;
    if (!flush()) return 0;
    S.held = 0;
    S.empty[d] = 0;
    if (op >= 6) {
        select(d, 0);
        S.status = NEVER;
        COMMAND = (op == 6 ? RESTORE : op == 7 ? STEP_IN : STEP_OUT) | config_step(d);
        if (!idle(3 * SECOND)) { S.head[d] = UNKNOWN; return 0; }
        S.status = 0;
        if (op == 6) S.head[d] = 0;
        else if (S.head[d] < TRACKS) S.head[d] = op == 7 ? S.head[d] + 1 : S.head[d] - !!S.head[d];
        return 1;
    }
    for (tries = tries_of(8); tries; tries--) {
        if (!place(d, a->track, a->side)) return 0;
        S.status = 0;
        if (op == 5) return 1;
        SECTOR = a->sector;
        left = run(op == 2 || op == 4, op == 1 ? READ : op == 2 ? WRITE : op == 3 ? READ_TRACK
                   : FORMAT | (a->track < 40 ? 2 : 0), p, size, 2 * SECOND);
        if (!(S.status & (NEVER | NOT_FOUND | BAD_DATA | LOST | (op & 1 ? 0 : PROTECTED)))
            && (op > 2 || !left)) return 1;
        if (S.status & NEVER || (S.status & PROTECTED && !(op & 1))) return 0;
        if (!(S.status & (NOT_FOUND | BAD_DATA | LOST))) S.status |= LOST;
    }
    return 0;
}
int floppy_do(const floppy_place *a, u32 op, u8 *p, u32 size)
{
    u32 irqs = irqs_off();
    int ok;
    begin();
    S.single = a->single;
    ok = do_track(a, op, p, size);
    S.single = 0;
    irqs_back(irqs);
    return ok;
}
/* What went wrong last: the bits of the controller's status, or &100 if there
 * was no disc.  It is tried again at once. */
u32 floppy_error(u32 d)
{
    S.empty[d] = 0;
    return S.status;
}
/* The kind of the disc is found out again, from that sector, if it may be
 * another one. */
void floppy_look(u32 sector)
{
    u8 room[256];
    begin();
    if (S.last == (sector >> 29) + 1 && TICKS - S.last_when < 200) return;
    S.empty[sector >> 29] = 0;
    k_floppy(0, sector, room, 1);
}
void floppy_image(u8 *p) { begin(); S.image = p; }
u32 floppy_sectors(u32 d) { return shapes[S.kind[d]].total; }

/* ---- *Format ---- */

static u8 *fill(u8 *p, u32 v, u32 n) { mem_set(p, v, n); return p + n; }

/* What the controller gets to write a track: F5 makes the mark before an
 * address or data, F7 the two bytes of their check. */
static u32 build(u8 *start, const shape *k, u32 track, u32 side)
{
    u32 i, gap = k->code == 1 ? 50 : 90;
    u8 *p = fill(start, 0x4E, 60);
    for (i = 0; i < k->count; i++) {
        p = fill(p, 0, 12);
        p = fill(p, 0xF5, 3);
        *p++ = 0xFE;
        *p++ = track;
        *p++ = side;
        *p++ = i;
        *p++ = k->code;
        *p++ = 0xF7;
        p = fill(p, 0x4E, 22);
        p = fill(p, 0, 12);
        p = fill(p, 0xF5, 3);
        *p++ = 0xFB;
        p = fill(p, 0xE5, k->size);
        *p++ = 0xF7;
        p = fill(p, 0x4E, gap);
    }
    return fill(p, 0x4E, 700) - start;          /* the drive may be slow */
}
static err trouble(void)
{
    if (S.status & PROTECTED) return problem(0x108C9, "The disc is protected");
    if (S.status == NEVER) return problem(0x108D5, "There is no disc in the drive");
    return problem(0x108C7, "The disc is damaged");
}
/* Writes a track on one side, and reads it again. */
static err format_track(u8 *room, u32 d, u32 kind, u32 track, u32 side)
{
    const shape *k = &shapes[kind];
    u32 n = build(room, k, track, side), tries, i, irqs = irqs_off();
    err e = 0;
    for (tries = tries_of(24); tries; tries--) {
        e = 0;
        if (!place(d, track, side)) { e = trouble(); break; }
        run(1, FORMAT | (track < 40 ? 2 : 0), room, n, 2 * SECOND);
        if (S.status & (PROTECTED | NEVER)) { e = trouble(); break; }
        for (i = 0; i < k->count; i++) {
            SECTOR = i;
            if (run(0, READ, HELD, BLOCK, 2 * SECOND) != BLOCK - k->size
                || S.status & (NOT_FOUND | BAD_DATA | LOST | NEVER)) { e = trouble(); break; }
        }
        if (!e) break;
    }
    irqs_back(irqs);
    return e;
}

static void print(const char *s) { os(OS_Write0, (u32)s, 0, 0, 0); }
static void two(char *to, u32 n) { to[0] = '0' + n / 10; to[1] = '0' + n % 10; }
err disc_escape(void)
{
    u32 r[11] = { 0 };
    swi(OS_ReadEscapeState, r);
    if (!(r[10] & CARRY)) return 0;
    os(OS_Byte, 126, 0, 0, 0);
    return problem(17, "Escape");
}
static const char *spaces(const char *s) { while (*s == ' ') s++; return s; }
static u32 word_end(u32 c) { return c <= ' '; }

/* A name for a disc that was given none: the time */
static void timely(char *name)
{
    u8 time[8] = { 3 };
    u32 r[11] = { 14, (u32)time };
    static const char form[] = "%24_%MI_%W3";
    swi(OS_Word, r);
    r[0] = (u32)time; r[1] = (u32)name; r[2] = 12; r[3] = (u32)form;
    if (swi(0xC1, r)) mem_copy(name, "Unnamed", 8);
    name[10] = 0;
}
/* *Format <drive> [L|D|E [<name>]] [Y] */
err format_command(const char *s)
{
    static const char text[] = "This will take all from the disc in drive ";
    char name[12], line[16];
    u32 d, kind = 1, map = 1, i, track, r[11], sure = 0;
    const char *p;
    u8 *room;
    err e = 0;
    s = spaces(s);
    d = *s++ - '0';
    if (d > 3 || !word_end((u8)*s)) return problem(0x108AC, "Only the discs in drives 0 to 3 can be formatted");
    s = spaces(s);
    name[0] = 0;
    for (i = 0; (u8)*s > ' '; i++, s = spaces(p)) {
        u32 c = *s & 0xDF;
        for (p = s; !word_end((u8)*p); p++) ;
        if (p == s + 1 && c == 'Y' && *spaces(p) < ' ') sure = 1;
        else if (!i && p == s + 1) {
            if (c != 'L' && c != 'D' && c != 'E')
                return problem(0x108C8, "The format is L (640K), D or E (800K)");
            kind = c != 'L';
            map = c == 'E';
        } else if (!name[0] && p - s <= 10) {
            mem_copy(name, s, p - s);
            name[p - s] = 0;
        } else return problem(0xDC, "Syntax: *Format <drive> [L|D|E [<name>]] [Y]");
    }
    if (disc_in_use(d)) return problem(0x108C2, "Files on the disc are open");
    if (!sure) {
        print(text);
        os(OS_WriteC, '0' + d, 0, 0, 0);
        print(". Go on (Y/N)? ");
        mem_set(r, 0, sizeof r);
        if ((e = swi(OS_ReadC, r))) return e;
        if (r[10] & CARRY) return disc_escape();
        i = r[0] & 0xDF;
        os(OS_WriteC, i == 'Y' ? 'Y' : 'N', 0, 0, 0);
        os(OS_NewLine, 0, 0, 0, 0);
        if (i != 'Y') return 0;
    }
    if (!name[0]) timely(name);
    if (!(room = get_room(7000))) return problem(0x201, "There is not enough memory to format a disc");
    k_floppy(0, ON(d, 0), HELD, 1);             /* writes what is held */
    S.held = 0;
    S.empty[d] = 0;
    S.head[d] = UNKNOWN;
    disc_changed(d);
    mem_copy(line, "\rTrack 00", 10);
    for (track = 0; track < TRACKS && !e; track++) {
        two(line + 7, track);
        print(line);
        e = format_track(room, d, kind, track, 0);
        if (!e) e = format_track(room, d, kind, track, 1);
        if (!e) e = disc_escape();
    }
    give_back(room);
    S.held = 0;
    print("\n\r");
    if (e) return e;
    S.kind[d] = kind;
    S.good |= 1u << d;
    if (!new_disc(d, shapes[kind].total, kind + map, name)) return trouble();
    print("The disc is formatted: ");
    print(name);
    print("\n\r");
    return 0;
}

/* ---- *Verify ---- */

err verify_command(const char *s)
{
    u32 at = k_drive(s), n, total, bad = 0, i;
    u8 *room;
    char line[24];
    err e = 0;
    s = spaces(s);
    if (at & 1) return disc_missing();
    if (!(total = disc_size(at >> 29))) return problem(0x108D5, "There is no such disc");
    if (!(room = get_room(1024))) return problem(0x201, "There is not enough memory to verify a disc");
    for (n = 0; n < total && !e; n += 4) {
        if (!(n & 63)) e = disc_escape();
        if (k_hard(0, at | n, room, 4)) continue;
        bad++;
        mem_copy(line, "Damaged at &", 12);
        for (i = 0; i < 8; i++) line[12 + i] = "0123456789ABCDEF"[n << 8 >> (28 - 4 * i) & 15];
        mem_copy(line + 20, "\n\r", 3);
        print(line);
    }
    give_back(room);
    if (e) return e;
    if (bad) return problem(0x108C7, "The disc is damaged");
    print("The disc is good\n\r");
    return 0;
}
