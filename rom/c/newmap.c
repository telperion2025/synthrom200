/* SPDX-License-Identifier: Apache-2.0
 * newmap.c - floppy discs in E format: 800K with the new kind of map.
 * Written from the description in the RISC OS 3 Programmer's Reference Manual,
 * volume 2, chapter FileCore, only.
 *
 * The map is one block of 1024 bytes, with a copy after it: a header, the disc
 * record and an array of bits, each for a piece of the disc of (usually) 128
 * bytes.  The array is divided into fragments; each has its id in the first
 * bits, then zeros, and a 1 as its last bit.  All fragments with one id, from
 * the start of the disc on, are an object.  The id of a free fragment is the
 * distance to the next free one, or 0.  An address in a directory is an id and,
 * if several files share an object, the block in it, from 1 on.
 *
 * The kernel wants sectors of 256 bytes that follow each other.  An object gets
 * such numbers of its own, which k_mapped() turns into those of the disc:
 *   bits 29-31 drive, 28 set, 27 shared, 12-26 id, 0-11 sector in the object
 */
#include "kernel.h"
#include "newmap.h"

#define M       ((u8 *)0x5900)                  /* "new map" in ../mksynthrom.c */
#define RECORD  (M + 4)                         /* the disc record */
#define ID(s)   ((s) >> 12 & 0x7FFF)
#define OFF(s)  ((s) & 0xFFF)
enum { SIZE = 1024, HEAD = 8, START = 64 * 8 }; /* in bits, but for SIZE */
enum { OLDEST = 100 };                          /* ticks until it is read again */

static struct {
    u32 drive, when;                            /* whose map M is, + 1, or 0 */
    u32 bits, shift, end;                       /* of an id; bytes to a bit; of the array */
    u32 unit, least;                            /* bits: for 1024 bytes, and for a fragment */
    u32 number, from, at, count;                /* where a part of an object is */
} N __attribute__((section(".kernel_bss")));

void new_map_reset(void) { mem_set(&N, 0, sizeof N); }

/* ---- the array of bits ---- */

static u32 get(u32 at)
{
    const u8 *p = M + (at >> 3);
    return (p[0] | p[1] << 8 | (u32)p[2] << 16) >> (at & 7) & ((1u << N.bits) - 1);
}
static void set(u32 at, u32 v)
{
    u32 i;
    for (i = 0; i < N.bits; i++, at++, v >>= 1)
        M[at >> 3] = (M[at >> 3] & ~(1 << (at & 7))) | (v & 1) << (at & 7);
}
static u32 length(u32 at)
{
    u32 p = at + N.bits;
    while (p < N.end && !(M[p >> 3] >> (p & 7) & 1))
        p += !(p & 7) && !M[p >> 3] ? 8 : 1;
    return p + 1 - at;
}
/* Makes one fragment of n bits. */
static void fragment(u32 at, u32 n, u32 id)
{
    u32 p = at, last = at + n - 1;
    while (p <= last) {
        if (!(p & 7) && p + 7 <= last) M[p >> 3] = 0, p += 8;
        else M[p >> 3] &= ~(1 << (p & 7)), p++;
    }
    M[last >> 3] |= 1 << (last & 7);
    set(at, id);
}
/* The free fragment after that at at, or after the one at HEAD the first; or 0 */
static u32 next_free(u32 at)
{
    u32 n = get(at);
    return n ? at + n : 0;
}
static void link(u32 from, u32 to) { set(from, to ? to - from : 0); }
static u32 sectors(u32 bits) { return bits << N.shift >> 8; }

typedef struct { u32 at, n, free, next; } piece;
static piece first(void)
{
    piece p;
    p.at = START;
    p.next = next_free(HEAD);
    p.n = 0;
    p.free = 0;
    return p;
}
/* All fragments in turn -> 0 at the end */
static int step(piece *p)
{
    p->at += p->n;
    if (p->at >= N.end) return 0;
    p->n = length(p->at);
    p->free = p->at == p->next;
    if (p->free) p->next = next_free(p->at);
    return 1;
}

/* ---- the block ---- */

/* The sum of the words, with the carry added again, and its four bytes made one */
static u32 check(void)
{
    u32 sum[4] = { 0, 0, 0, 0 }, i, k;
    for (i = SIZE; i; ) {
        i -= 4;
        for (k = 0; k < 4; k++) {
            sum[k] += (i + k ? M[i + k] : 0) + (sum[(k + 3) & 3] >> 8);
            sum[(k + 3) & 3] &= 0xFF;
        }
    }
    return (sum[0] ^ sum[1] ^ sum[2] ^ sum[3]) & 0xFF;
}
/* What follows from the disc record */
static void shape(void)
{
    N.bits = RECORD[4];
    N.shift = RECORD[5];
    N.end = 8 * SIZE - (RECORD[10] | RECORD[11] << 8) + 32;
    N.unit = SIZE >> N.shift;
    N.least = (N.bits + N.unit) & -N.unit;
}
/* Is M such a map?  Only the size and shape of E format will do. */
static int good(void)
{
    u32 spare = RECORD[10] | RECORD[11] << 8, size = WORD(RECORD + 16), at, n;
    if (M[3] != 0xFF || RECORD[0] != 10 || RECORD[9] != 1 || RECORD[4] < 13
        || RECORD[4] > 15 || RECORD[5] < 7 || RECORD[5] > 10 || size > 800 * 1024 || size & 0x3FF
        || spare > 8 * SIZE - 480 || check() != M[0]) return 0;
    shape();
    if (N.end > 8 * SIZE || N.end - START < size >> N.shift) return 0;
    for (at = next_free(HEAD); at; at = n)      /* does the chain hold? */
        if (at < START || at >= N.end || ((n = next_free(at)) && n <= at)) return 0;
    for (at = START; at < N.end; at += length(at)) ;
    return at == N.end;
}
/* Has the disc in drive d such a map?  Then it is in M. */
int new_map(u32 d)
{
    u32 copy;
    if (d == 6 && N.drive == 7) return 1;       /* floppy_image() */
    if (d > 3) return 0;
    if (N.drive == d + 1 && TICKS - N.when < OLDEST) {
        N.when = TICKS;
        return 1;
    }
    N.drive = N.number = 0;
    if (!k_floppy(0, d << 29, M, 1) || floppy_sectors(d) != 3200) return 0;
    for (copy = 0; copy < 8; copy += 4) {
        if (!k_floppy(0, d << 29 | copy, M, 4)) continue;
        if (good()) {
            N.drive = d + 1;
            N.when = TICKS;
            return 1;
        }
        if (RECORD[0] != 10 || RECORD[9] != 1) return 0;    /* another kind */
    }
    return 0;
}
/* The kind of disc in drive d is not known any more. */
void new_map_forget(u32 d) { if (N.drive == d + 1) N.drive = 0; }

static int write_back(void)
{
    u32 d = N.drive - 1;
    N.number = 0;
    if (!++RECORD[20]) RECORD[21]++;            /* the disc is not what it was */
    M[0] = check();
    if (k_floppy(1, d << 29, M, 4) && k_floppy(1, d << 29 | 4, M, 4)) {
        N.when = TICKS;
        return 1;
    }
    N.drive = 0;
    return 0;
}
/* The map changed, but it cannot be finished. */
static u32 give_up(void) { N.drive = 0; return 0; }

/* ---- the numbers of objects ---- */

/* From and to what is in a directory; the drive is that of d. */
u32 new_number(u32 d, u32 address)
{
    u32 block = address & 0xFF;
    return (d & 0xE0000000u) | 1u << 28 | (block ? 1u << 27 | (block - 1) << 2 : 0)
        | (address >> 8 & 0x7FFF) << 12;
}
u32 new_address(u32 s)
{
    return ID(s) << 8 | (s & NEW_SHARED ? (OFF(s) >> 2) + 1 : 0);
}
u32 new_root(void) { return RECORD[12] | RECORD[13] << 8 | (u32)RECORD[14] << 16; }

/* n sectors of an object, from or to p */
u32 k_mapped(u32 write, u32 s, u8 *p, u32 n)
{
    u32 d = s >> 29, count, off = OFF(s), number = (s & ~(NEW_SHARED | 0xFFF)) + 1;
    piece q;
    if (!new_map(d)) return 0;
    for (; n; n -= count, off += count, p += count * 256) {
        if (N.number != number || off - N.from >= N.count) {
            N.number = number;
            N.from = 0;
            N.count = 0;
            for (q = first(); step(&q); ) {
                if (q.free || get(q.at) != ID(s)) continue;
                N.from += N.count;
                N.count = sectors(q.n);
                N.at = sectors(q.at - START);
                if (off - N.from < N.count) break;
            }
            if (off - N.from >= N.count) {
                N.number = 0;
                return 0;
            }
        }
        count = N.count - (off - N.from);
        if (count > n) count = n;
        if (!k_floppy(write, d << 29 | (N.at + off - N.from), p, count)) return 0;
    }
    return 1;
}

/* ---- space ---- */

/* Bits for n sectors */
static u32 needed(u32 n)
{
    u32 bits = ((n + 3) >> 2) * N.unit;
    return bits < N.least ? N.least : bits;
}
/* Takes up to want bits from the start of the free fragment at at, for id or
 * to make the fragment at grow longer.  before is the link to it.  Gives how
 * many; *p = the next free one. */
static u32 take(u32 before, u32 *p, u32 want, u32 id, u32 grow)
{
    u32 at = *p, n = length(at), next = next_free(at), used = n < want ? n : want;
    if (n - used < N.least) used = n;
    if (used < n) {
        fragment(at + used, n - used, 0);
        link(at + used, next);
        next = at + used;
    }
    if (grow) fragment(grow, at + used - grow, id);
    else fragment(at, used, id);
    link(before, next);
    *p = next;
    return used;
}
/* Takes bits from the free fragments from *p on.  No fragment is too small: a
 * little more is taken then. */
static u32 collect(u32 before, u32 p, u32 bits, u32 id)
{
    u32 used;
    while (bits) {
        if (!p) return give_up();
        used = take(before, &p, bits < N.least ? N.least : bits, id, 0);
        bits -= used < bits ? used : bits;
    }
    return 1;
}
/* n sectors for a new object -> its first, or 0 */
u32 new_allocate(u32 d, u32 n)
{
    u32 used[32768 / 32 / 32], id, bits, all = 0, before, p;
    const u32 ids = N.end / (N.bits + 1);       /* no more objects fit on the disc */
    piece q;
    if (n > 0xFFF) return 0;
    mem_set(used, 0, sizeof used);
    for (q = first(); step(&q); ) {
        if (q.free) all += q.n;
        else if ((id = get(q.at)) < ids) used[id >> 5] |= 1u << (id & 31);
    }
    bits = needed(n);
    if (all < bits) return 0;
    for (id = 3; id < ids && used[id >> 5] >> (id & 31) & 1; id++) ;
    if (id == ids) return 0;
    for (before = HEAD; (p = next_free(before)) && length(p) < bits; before = p) ;
    if (!p) p = next_free(before = HEAD);       /* in several places */
    if (!collect(before, p, bits, id) || !write_back()) return 0;
    return d << 29 | 1u << 28 | id << 12;
}
/* Makes room for n more sectors at s, the end of what is in use of an object
 * -> 1, or 0 if there is none after it on the disc. */
u32 new_extend(u32 s, u32 n)
{
    u32 end = OFF(s) + n, has = 0, last = 0, all = 0, bits, before, p;
    piece q;
    if (((OFF(s) + 3) ^ (end + 3)) < 4) return 1;   /* in the same block */
    if (s & NEW_SHARED || end > 0xFFF) return 0;
    for (q = first(); step(&q); ) {
        if (q.free) all += q.n;
        else if (get(q.at) == ID(s)) {
            has += q.n;
            last = q.at;
            all = 0;
        }
    }
    if (!last) return 0;
    bits = needed(end);
    if (bits <= has) return 1;
    bits -= has;
    if (all < bits) return 0;
    for (before = HEAD; (p = next_free(before)) && p < last; before = p) ;
    if (p == last + length(last)) {
        n = take(before, &p, bits, ID(s), last);
        bits -= n < bits ? n : bits;
    }
    return (!bits || collect(before, p, bits, ID(s))) && write_back();
}
/* n bits from at on are free. */
static void give(u32 at, u32 n)
{
    u32 before, next;
    for (before = HEAD; (next = next_free(before)) && next < at; before = next) ;
    if (next == at + n) {
        n += length(next);
        next = next_free(next);
    }
    if (before != HEAD && before + length(before) == at) {
        n += at - before;
        at = before;
    } else link(before, at);
    fragment(at, n, 0);
    link(at, next);
}
/* The object of s ends at s: at 0, it is gone. */
u32 new_release(u32 s)
{
    u32 keep = OFF(s) && !(s & NEW_SHARED) ? needed(OFF(s)) : 0, has, at, n, changed = 0;
    piece q;
    if (ID(s) < 3) return 0;                    /* the map, or damaged places */
    do {
        has = n = at = 0;
        for (q = first(); !n && step(&q); ) {
            if (q.free || get(q.at) != ID(s)) continue;
            has += q.n;
            if (has <= keep) continue;
            n = has - keep;                     /* of this one, at its end */
            if (n > q.n) n = q.n;
            if (n < q.n && q.n - n < N.least) n = q.n > N.least ? q.n - N.least : 0;
            at = q.at + q.n - n;
            if (n < N.least && at + n != q.next) n = 0;     /* too small */
            if (!n) keep = has;
            else if (n < q.n) fragment(q.at, q.n - n, ID(s));
        }
        if (n) give(at, n), changed = 1;
    } while (n);
    return !changed || write_back();
}

/* ---- as an old map, for all that only asks ---- */

/* What is free, the size, name and option, in the form of an old map at p */
void new_map_as_old(u8 *p)
{
    u32 at, i, k, v;
    mem_set(p, 0, 512);
    for (at = next_free(HEAD), i = 0; at && i < 246; at = next_free(at), i += 3)
        for (k = 0; k < 2; k++) {
            v = k ? sectors(length(at)) : sectors(at - START);
            p[k * 256 + i] = v;
            p[k * 256 + i + 1] = v >> 8;
        }
    p[0x1FE] = i;
    v = WORD(RECORD + 16) >> 8;
    p[0xFC] = v;
    p[0xFD] = v >> 8;
    for (i = 0; i < 10; i++) p[(i & 1 ? 0x1F6 : 0xF7) + i / 2] = RECORD[22 + i];
    p[0x1FD] = RECORD[7];
}
u32 new_option(u32 option)
{
    RECORD[7] = option;
    return write_back();
}

u32 new_name(const char *name)                  /* 10 characters */
{
    mem_copy(RECORD + 22, name, 10);
    return write_back();
}
/* ---- *CheckMap and *Defect ---- */

/* Which of the two maps on the disc are good: bits 0 and 1.  The first of
 * those is in M then. */
u32 new_copies(u32 d)
{
    u32 bits = 0;
    if (!new_map(d)) return 0;
    N.drive = 0;
    if (k_floppy(0, d << 29 | 4, M, 4) && good()) bits = 2;
    if (k_floppy(0, d << 29, M, 4) && good()) bits |= 1;
    new_map(d);
    return bits;
}
u32 new_repair(void) { return write_back(); }   /* both are as M is */

u32 new_free(void)
{
    u32 at, all = 0;
    for (at = next_free(HEAD); at; at = next_free(at)) all += length(at);
    return all << N.shift;
}
const u8 *new_record(void) { return RECORD; }

/* The object that sector at of the disc belongs to -> its number, with that of
 * the sector in it, or 0 if it is free, and *spare = the fragment there */
u32 new_holder(u32 d, u32 at, u32 *spare)
{
    const u32 bit = START + (at << 8 >> N.shift);
    u32 id = 0, off = 0, found = 0;
    piece q;
    for (q = first(); step(&q); )
        if (bit >= q.at && bit < q.at + q.n) {
            *spare = q.at;
            if (q.free) return 0;
            id = get(q.at);
            found = q.at;
        }
    if (!found) return ~0u;                     /* not on the disc */
    for (q = first(); step(&q) && q.at != found; )
        if (!q.free && get(q.at) == id) off += sectors(q.n);
    return d << 29 | 1u << 28 | id << 12 | (off + sectors(bit - found));
}
/* Sector at, in the free fragment at spare, will not be used: it and as much
 * as a fragment needs belong to object 1. */
u32 new_defect(u32 at, u32 spare)
{
    const u32 bit = START + (at << 8 >> N.shift), n = length(spare), end = spare + n;
    u32 next = next_free(spare), before, from, to;
    from = START + ((bit - START) & -N.unit);
    if (from + N.least > end) from = end - N.least;
    if (from - spare < N.least) from = spare;
    to = from + N.least;
    if (to <= bit) to = bit + 1;
    if (end - to < N.least) to = end;
    for (before = HEAD; next_free(before) != spare; before = next_free(before)) ;
    if (to < end) {
        fragment(to, end - to, 0);
        link(to, next);
        next = to;
    }
    fragment(from, to - from, 1);
    if (from > spare) {
        fragment(spare, from - spare, 0);
        link(spare, next);
        next = spare;
    }
    link(before, next);
    return write_back();
}
/* Marks what an object uses, and the maps and bad places, in used[] -> 0 if
 * there is less of it than n sectors */
u32 new_mark(u32 s, u32 n, u32 *used)
{
    u32 has = 0;
    piece q;
    if (!new_map(s >> 29)) return 0;
    for (q = first(); step(&q); )
        if (!q.free && get(q.at) == ID(s)) has += sectors(q.n);
    used[ID(s) >> 5] |= 1u << (ID(s) & 31);
    return has >= OFF(s) + n;
}
/* Is there an object that is not in used[]? */
u32 new_unknown(u32 d, const u32 *used)
{
    u32 id;
    piece q;
    if (!new_map(d)) return 1;
    for (q = first(); step(&q); )
        if (!q.free && (id = get(q.at)) > 2 && !(used[id >> 5] >> (id & 31) & 1)) return 1;
    return 0;
}

/* The map of a new disc in drive d; the root directory is missing yet. */
u32 new_map_create(u32 d, const char *name)
{
    static const u8 record[] = { 10, 5, 2, 2, 15, 7, 1, 0, 0, 1, 0x20, 5, 3, 2, 0, 0,
                                 0, 0x80, 12, 0 };
    u32 i;
    mem_set(M, 0, SIZE);
    M[2] = 0x80;                                /* ends the link in the header */
    M[3] = 0xFF;
    mem_copy(RECORD, record, sizeof record);
    RECORD[20] = TICKS;
    RECORD[21] = TICKS >> 8;
    for (i = 0; i < 10 && name[i]; i++) RECORD[22 + i] = name[i];
    shape();
    fragment(START, 4 * N.unit, 2);             /* the maps and the directory */
    fragment(START + 4 * N.unit, N.end - START - 4 * N.unit, 0);
    link(HEAD, START + 4 * N.unit);
    N.drive = d + 1;
    return write_back();
}
