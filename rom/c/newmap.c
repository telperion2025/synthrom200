/* SPDX-License-Identifier: Apache-2.0
 * newmap.c - discs with the new kind of map: E format, floppy discs of 800K and
 * hard discs.  Written only from the description in the RISC OS 3 Programmer's
 * Reference Manual, volume 2, chapter FileCore, and the page "Disc Map New" of
 * the documentation at RISC OS Open.
 *
 * The map has zones of one sector each, one on a floppy disc and more on a hard
 * disc, and there is a copy after it.  A zone has a header and an array of bits,
 * each for a piece of the disc of (usually) 128 bytes; the first has the disc
 * record, too.  The array is divided into fragments; each has its id in the
 * first bits, then zeros, and a 1 as its last bit.  All fragments with one id
 * are an object; their order begins in the zone that the id belongs to, goes on
 * to the last zone and then from the first one on.  The id of a free fragment is
 * the distance to the next free one in the zone, or 0.  An address in a
 * directory is an id and, if several files share an object, the block in it,
 * from 1 on.
 *
 * The kernel wants sectors of 256 bytes that follow each other.  An object gets
 * such numbers of its own, which k_mapped() turns into those of the disc:
 *   bits 29-31 drive, 28 set, 27 shared, 12-26 id, 0-11 sector in the object
 * In place of its id, a file of more than 1 MB, on a hard disc, has one of 64
 * numbers from BIG on, one for each MB.  No object may have them as its id:
 * N->big has the id for each 64.  A file of more than 64 MB is not found.  An
 * entry of a file that is not open can go to another one.
 */
#include "kernel.h"
#include "newmap.h"

#define LOW_M   ((u8 *)0x5900)                  /* "new map" in ../mksynthrom.c */
#define M       (N->map)
#define RECORD  (M + 4)                         /* the disc record */
#define ID(s)   ((s) >> 12 & 0x7FFF)
#define OFF(s)  ((s) & 0xFFF)
enum { SIZE = 1024, HEAD = 8, IDS = 0x8000 };   /* the size of a floppy disc's; in bits */
enum { MOST = 512 << 20, OLDEST = 100, BIG = 0x6000, BIGS = 128, NO_ZONE = 0xFF };    /* ticks until it is read again */

typedef struct {
    u32 when;                                   /* the map was read or used */
    u8 *map;
    u8 drive;                                   /* whose map M is, + 1, or 0 */
    u8 bits, shift, zones;                      /* of an id; bytes to a bit */
    u8 low, high;                               /* zones that have changed, or NO_ZONE */
    u8 unit, block;                             /* the least piece: bits, sectors */
    u32 least, zone, use, end;                  /* bits: a fragment, a zone, its part for the disc, its array */
    u32 start;                                  /* the sector where the map is */
    u32 each, ids;                              /* ids of a zone, and of the disc */
    u32 number, from, at, count;                /* where a part of an object is */
    unsigned short *big;                        /* on a hard disc; the last tells which goes next */
} state;
static state floppy __attribute__((section(".kernel_bss")));
static state *N __attribute__((section(".kernel_bss")));
static state *hard[3] __attribute__((section(".kernel_bss")));
#define NONE ((state *)1)                       /* the disc has another map */

void new_map_reset(void)
{
    mem_set(&floppy, 0, sizeof floppy);
    mem_set(hard, 0, sizeof hard);              /* the module area is new, too */
    N = &floppy;
    M = LOW_M;
}
static u32 head(u32 zone) { return zone * N->zone + HEAD; }
static u32 zone_of(u32 at) { return N->zones == 1 ? 0 : at / N->zone; }
/* Between a place in the map and a sector */
static u32 sectors(u32 bits) { return N->shift > 8 ? bits << (N->shift - 8) : bits >> (8 - N->shift); }
static u32 sector_of(u32 at)
{
    u32 z = zone_of(at);
    return sectors(z * N->use + at - z * N->zone - 512);
}
static u32 bit_of(u32 sector)
{
    u32 at = (sector << 8 >> N->shift) + 480, z = at / N->use;
    return z * N->zone + at - z * N->use + 32;
}

/* ---- the array of bits ---- */

static u32 get(u32 at)
{
    const u8 *p = M + (at >> 3);
    return (p[0] | p[1] << 8 | (u32)p[2] << 16) >> (at & 7) & ((1u << N->bits) - 1);
}
static void set(u32 at, u32 v)
{
    u32 i, z = zone_of(at);
    if (z < N->low) N->low = z;
    if (z > N->high || N->high == NO_ZONE) N->high = z;
    for (i = 0; i < N->bits; i++, at++, v >>= 1)
        M[at >> 3] = (M[at >> 3] & ~(1 << (at & 7))) | (v & 1) << (at & 7);
}
static u32 length(u32 at)
{
    u32 p = at + N->bits, end = zone_of(at) * N->zone + N->end;
    while (p < end && !(M[p >> 3] >> (p & 7) & 1))
        p += !(p & 31) && !*(const u32 *)(M + (p >> 3)) ? 32 : !(p & 7) && !M[p >> 3] ? 8 : 1;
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

typedef struct { u32 at, n, free, next, zone, left, end; } piece;
static void enter(piece *p, u32 z)
{
    p->zone = z;
    p->at = z * N->zone + (z ? 32 : 512);
    p->end = z * N->zone + N->end;
    p->next = next_free(head(z));
    p->n = 0;
}
static piece from(u32 z)
{
    piece p;
    enter(&p, z);
    p.free = 0;
    p.left = N->zones;
    return p;
}
static piece first(void) { return from(0); }
/* All fragments in turn, to the last zone and from the first on -> 0 at the end */
static int step(piece *p)
{
    p->at += p->n;
    while (p->at >= p->end) {
        if (!--p->left) return 0;
        enter(p, p->zone + 1 == N->zones ? 0 : p->zone + 1);
    }
    p->n = length(p->at);
    p->free = p->at == p->next;
    if (p->free) p->next = next_free(p->at);
    return 1;
}
/* The zone where the object with that id begins */
static u32 home(u32 id)
{
    u32 z = N->zones == 1 ? 0 : id == 2 ? N->zones >> 1 : id / N->each;
    return z < N->zones ? z : 0;
}
/* The next one of the object id -> 0 at the end */
static int step_id(piece *p, u32 id)
{
    while (step(p)) if (!p->free && get(p->at) == id) return 1;
    return 0;
}
/* The id of the object that s is in, and *off = the sector in it */
static u32 id_of(u32 s, u32 *off)
{
    u32 id = ID(s);
    *off = OFF(s);
    if (id < BIG || !N->big) return id;
    *off += (id & 63) << 12;
    return N->big[(id - BIG) >> 6];
}
/* Is a file with entry i of N->big open?  Its number would change. */
static int big_open(u32 i)
{
    u32 k, s;
    for (k = 0; k < 16; k++) {
        s = WORD(0x5200 + 8 * k);
        if (WORD(0x5100 + 16 * k) && WORD(0x5104 + 16 * k) == 0x3700 && s & NEW_OBJECT
            && ID(s) >= BIG && (ID(s) - BIG) >> 6 == i && s >> 29 == N->drive - 1u) return 1;
    }
    return 0;
}
/* The number in place of an id, which is another one for a big file.  New: it
 * is one from now on.  Without room it is one that no object has. */
static u32 big_of(u32 id, int is_new)
{
    u32 i, at = 0;
    if (!N->big) return id;
    for (i = BIGS; i--; ) {
        if (N->big[i] == id) return BIG + (i << 6);
        if (!N->big[i]) at = i + 1;
    }
    if (!is_new) return id;
    for (i = BIGS; !at && i--; ) {              /* the one that has waited longest */
        N->big[BIGS] = (N->big[BIGS] + 1) & (BIGS - 1);
        if (!big_open(N->big[BIGS])) at = N->big[BIGS] + 1;
    }
    if (!at) return BIG - 1;
    N->big[at - 1] = id;
    return BIG + ((at - 1) << 6);
}

/* ---- the block ---- */

/* The sum of the words, with the carry added again, and its four bytes made one */
static u32 check(const u8 *m)
{
    u32 sum[4] = { 0, 0, 0, 0 }, i, k;
    for (i = N->zone >> 3; i; ) {
        i -= 4;
        for (k = 0; k < 4; k++) {
            sum[k] += (i + k ? m[i + k] : 0) + (sum[(k + 3) & 3] >> 8);
            sum[(k + 3) & 3] &= 0xFF;
        }
    }
    return (sum[0] ^ sum[1] ^ sum[2] ^ sum[3]) & 0xFF;
}
/* What follows from the disc record */
static void shape(const u8 *r)
{
    u32 size = 1u << r[0];
    N->bits = r[4];
    N->shift = r[5];
    N->zones = r[9];
    N->zone = 8 * size;
    N->use = N->zone - (r[10] | r[11] << 8);
    N->end = N->use + 32;
    N->unit = size >> N->shift ? size >> N->shift : 1;
    N->block = N->unit << N->shift >> 8;
    N->least = (N->bits + N->unit) & -N->unit;
    N->each = N->use / (N->bits + 1);
    N->ids = N->zones == 1 ? N->end / (N->bits + 1) : N->each * N->zones;
    N->start = N->zones == 1 ? 0 : sectors((N->zones >> 1) * N->use - 480);
}
/* Can that be the record of a disc whose map is here? */
static int fits(const u8 *r, u32 most)
{
    u32 size = WORD(r + 16), bits = 8u << r[0], spare = r[10] | r[11] << 8;
    return r[0] >= 8 && r[0] <= 10 && r[9] && r[9] < 128 && r[4] >= r[0] + 3 && r[4] < 16 && r[5] >= 6
        && r[5] <= 12 && size && !(size & 0xFF) && size <= most && spare >= 32 && spare <= bits - 480;
}
/* Is M such a map? */
static int good(void)
{
    u32 z, at, n, cross = 0, size = WORD(RECORD + 16), all = 0;
    if (!fits(RECORD, N == &floppy ? 800 * 1024 : MOST)) return 0;
    if (N == &floppy && (RECORD[0] != 10 || RECORD[9] != 1)) return 0;
    shape(RECORD);
    for (z = 0; z < N->zones; z++) {
        const u8 *m = M + (z * N->zone >> 3);
        const u32 first = z * N->zone + (z ? 32 : 512), end = z * N->zone + N->end;
        if (check(m) != m[0]) return 0;
        cross ^= m[3];
        for (at = next_free(head(z)); at; at = n)       /* does the chain hold? */
            if (at < first || at >= end || ((n = next_free(at)) && n <= at)) return 0;
        for (at = first; at < end; at += length(at)) ;
        if (at != end) return 0;
        all += end - first;
    }
    return cross == 0xFF && N->ids < BIG - 1 && all >= size >> N->shift;
}
static u32 map_sectors(void) { return N->zones * N->zone >> 11; }
/* The map of a hard disc, whose boot block says what kind it is */
static int look(u32 d)
{
    state **to = &hard[d - 4], *s = *to;
    u32 boot[128], copy, room;
    const u8 *r = (const u8 *)boot + 0x1C0;
    if (d == 6 && !created_ready()) return 0;
    if (s == NONE) return 0;
    if (s && s->drive) { N = s; return 1; }
    if (d == 6) r = created_record();
    else if (!k_hard(0, d << 29 | 12, (u8 *)boot, 2)) return 0;
    if (!fits(r, MOST)) goto none;
    room = r[9] << r[0];
    if (!s || s->zones * s->zone >> 3 != room) {
        state *old = s;
        if (!(s = get_room(sizeof *s + BIGS * 2 + 4 + room))) return 0;
        mem_set(s, 0, sizeof *s + BIGS * 2 + 2);
        s->big = (void *)(s + 1);
        s->map = (u8 *)(s->big + BIGS + 2);
        if (old) {                              /* files of another unit are open */
            mem_copy(s->big, old->big, BIGS * 2 + 2);
            give_back(old);
        }
        *to = s;
    }
    N = s;
    shape(r);
    for (copy = 0; copy < 2; copy++) {
        if (!k_hard(0, d << 29 | (N->start + copy * map_sectors()), M, map_sectors()) || !good()) continue;
        N->drive = d + 1;
        N->number = 0;
        N->low = N->high = NO_ZONE;
        return 1;
    }
    N = &floppy;
    if (d != 6 || created_drive() > 3) return 0;
none:
    if (d == 6 && s) N = &floppy;               /* those of another unit are kept */
    else {
        if (s) give_back(s);
        *to = NONE;
    }
    return 0;
}
/* Has the disc in drive d such a map?  Then it is in M. */
int new_map(u32 d)
{
    u32 copy;
    N = &floppy;
    if (d == 6 && N->drive == 7) return 1;      /* floppy_image() */
    if (d > 3) return d < 7 && look(d);
    if (N->drive == d + 1 && TICKS - N->when < OLDEST) {
        N->when = TICKS;
        return 1;
    }
    N->drive = N->number = 0;
    if (!k_hard(0, d << 29, M, 1) || floppy_sectors(d) != 3200) return 0;
    for (copy = 0; copy < 8; copy += 4) {
        if (!k_hard(0, d << 29 | copy, M, 4)) continue;
        if (good()) {
            N->drive = d + 1;
            N->when = TICKS;
            return 1;
        }
        if (RECORD[0] != 10 || RECORD[9] != 1) return 0;    /* another kind */
    }
    return 0;
}
/* The kind of disc in drive d is not known any more. */
void new_map_forget(u32 d)
{
    sectors_forget(d);
    if (floppy.drive == d + 1) floppy.drive = 0;
    if (d - 4 > 2) return;
    if (hard[d - 4] == NONE) hard[d - 4] = 0;
    if (hard[d - 4]) hard[d - 4]->drive = 0;
    N = &floppy;
}

/* Writes the zones that have changed. */
static int write_back(void)
{
    const u32 d = N->drive - 1, size = N->zone >> 3;
    u32 z, n, copy;
    N->number = 0;
    if (N == &floppy) {
        N->low = N->high = 0;
        if (!++RECORD[20]) RECORD[21]++;        /* the disc is not what it was */
    } else {
        /* The cross check bytes change with the zones, but all of them together
         * stay 0xFF: this takes two zones. */
        if (N->low == NO_ZONE) return 1;
        if (N->low == N->high && N->zones > 1) { if (N->low) N->low--; else N->high++; }
        z = TICKS << 1 | 1;
        M[N->low * size + 3] ^= z;
        if (N->low != N->high) M[N->high * size + 3] ^= z;
        else M[3] = 0xFF;
    }
    n = (N->high - N->low + 1) * size;
    for (z = N->low * size; z < (N->high + 1) * size; z += size) M[z] = check(M + z);
    z = N->low * size;
    N->low = N->high = NO_ZONE;
    for (copy = 0; copy < 2; copy++)
        if (!k_hard(1, d << 29 | (N->start + copy * map_sectors() + (z >> 8)), M + z, n >> 8)) {
            new_map_forget(d);
            return 0;
        }
    N->when = TICKS;
    return 1;
}
/* The map changed, but it cannot be finished. */
static u32 give_up(void) { new_map_forget(N->drive - 1); return 0; }

/* ---- the numbers of objects ---- */

/* From and to what is in a directory; the drive is that of d. */
u32 new_number(u32 d, u32 address)
{
    u32 block = address & 0xFF, id = address >> 8 & 0x7FFF;
    new_map(d >> 29);
    if (block) block = (block - 1) << (RECORD[0] - 8) | NEW_SHARED;
    else id = big_of(id, 0);
    return (d & 0xE0000000u) | NEW_OBJECT | block | id << 12;
}
/* The same for a file of that length */
u32 new_start(u32 d, u32 address, u32 length)
{
    if (length > 64 << 20) address = (BIG - 1) << 8;
    if (length > 0xFFFFF && new_map(d >> 29)) big_of(address >> 8 & 0x7FFF, 1);
    return new_number(d, address);
}
u32 new_address(u32 s)
{
    u32 off, id;
    new_map(s >> 29);
    id = id_of(s, &off);
    return id << 8 | (s & NEW_SHARED ? (OFF(s) >> (RECORD[0] - 8)) + 1 : 0);
}
u32 new_root(void) { return RECORD[12] | RECORD[13] << 8 | (u32)RECORD[14] << 16; }

/* n sectors of an object, from or to p */
u32 k_mapped(u32 write, u32 s, u8 *p, u32 n)
{
    u32 d = s >> 29, count, off, number = (s & ~(NEW_SHARED | 0xFFF)) + 1, id;
    piece q;
    if (!new_map(d)) return 0;
    id = id_of(s, &off);
    for (; n; n -= count, off += count, p += count * 256) {
        if (N->number != number || off - N->from >= N->count) {
            N->number = number;
            N->from = 0;
            N->count = 0;
            for (q = from(home(id)); step_id(&q, id); ) {
                N->from += N->count;
                N->count = sectors(q.n);
                N->at = sector_of(q.at);
                if (off - N->from < N->count) break;
            }
            if (off - N->from >= N->count) {
                N->number = 0;
                return 0;
            }
        }
        count = N->count - (off - N->from);
        if (count > n) count = n;
        if (!k_hard(write, d << 29 | (N->at + off - N->from), p, count)) return 0;
    }
    return 1;
}

/* ---- space ---- */

/* Bits for n sectors */
static u32 needed(u32 n)
{
    u32 bits = 0, blocks = (n + N->block - 1) & -N->block;
    bits = N->shift > 8 ? blocks >> (N->shift - 8) : blocks << (8 - N->shift);
    return bits < N->least ? N->least : bits;
}
/* Takes up to want bits from the start of the free fragment at at, for id or
 * to make the fragment at grow longer.  before is the link to it.  Gives how
 * many; *p = the next free one. */
static u32 take(u32 before, u32 *p, u32 want, u32 id, u32 grow)
{
    u32 at = *p, n = length(at), next = next_free(at), used = n < want ? n : want;
    if (n - used < N->least) used = n;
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
/* Takes bits from the free fragments from p on, in left zones from z on.  No
 * fragment is too small: a little more is taken then. */
static u32 collect(u32 z, u32 left, u32 before, u32 p, u32 bits, u32 id)
{
    u32 used;
    while (bits) {
        while (!p) {
            if (!--left) return give_up();
            if (++z == N->zones) z = 0;
            p = next_free(before = head(z));
        }
        used = take(before, &p, bits < N->least ? N->least : bits, id, 0);
        bits -= used < bits ? used : bits;
    }
    return 1;
}
/* n sectors for a new object -> its first, or 0 */
u32 new_allocate(u32 d, u32 n)
{
    const u32 bits = needed(n);
    u32 id = 0, all = 0, before, p, z, i, most = 0, where = 0, *used;
    piece q;
    for (q = first(); step(&q); ) if (q.free) {
        all += q.n;
        /* the first that is large enough, or else the largest */
        if (q.n > most && most < bits) most = q.n, where = q.zone;
    }
    if (all < bits || !(used = get_room(IDS / 8))) return 0;
    mem_set(used, 0, IDS / 8);
    used[0] = 7;
    for (q = first(); step(&q); ) if (!q.free) i = get(q.at), used[i >> 5] |= 1u << (i & 31);
    /* an id from that zone, or the next that has one */
    for (z = where, i = 0; i < N->zones && !id; i++) {
        const u32 end = N->zones == 1 ? N->ids : (z + 1) * N->each;
        for (id = z * N->each; id < end && used[id >> 5] >> (id & 31) & 1; id++) ;
        if (id == end) {
            id = 0;
            if (++z == N->zones) z = 0;
        }
    }
    give_back(used);
    if (!id) return 0;
    if (most < bits) where = z;                 /* its pieces are in order from there on */
    for (before = head(where); (p = next_free(before)) && length(p) < bits; before = p) ;
    if (!p) p = next_free(before = head(where));
    if (!collect(where, N->zones, before, p, bits, id) || !write_back()) return 0;
    return d << 29 | NEW_OBJECT | big_of(id, n > 0xFFF) << 12;
}
/* Makes room for n more sectors at s, the end of what is in use of an object
 * -> 1, or 0 if there is none after it on the disc. */
u32 new_extend(u32 s, u32 n)
{
    u32 off, id = id_of(s, &off), end = off + n, has = 0, last = 0, all = 0, bits, before, p, z = 0, left = 0;
    piece q;
    if (!(((off + N->block - 1) ^ (end + N->block - 1)) & -N->block)) return 1;   /* in the same block */
    if (s & NEW_SHARED || (ID(s) < BIG && end > 0xFFF)) return 0;
    for (q = from(home(id)); step(&q); ) {
        if (q.free) all += q.n;
        else if (get(q.at) == id) {
            has += q.n;
            last = q.at;
            z = q.zone;
            left = q.left;
            all = 0;
        }
    }
    if (!last) return 0;
    bits = needed(end);
    if (bits <= has) return 1;
    bits -= has;
    if (all < bits) return 0;
    for (before = head(z); (p = next_free(before)) && p < last; before = p) ;
    if (p == last + length(last)) {
        n = take(before, &p, bits, id, last);
        bits -= n < bits ? n : bits;
    }
    return (!bits || collect(z, left, before, p, bits, id)) && write_back();
}
/* n bits from at on are free. */
static void give(u32 at, u32 n)
{
    const u32 start = head(zone_of(at));
    u32 before, next;
    for (before = start; (next = next_free(before)) && next < at; before = next) ;
    if (next == at + n) {
        n += length(next);
        next = next_free(next);
    }
    if (before != start && before + length(before) == at) {
        n += at - before;
        at = before;
    } else link(before, at);
    fragment(at, n, 0);
    link(at, next);
}
/* The object of s ends at s: at 0, it is gone. */
u32 new_release(u32 s)
{
    u32 off, id = id_of(s, &off), keep = off && !(s & NEW_SHARED) ? needed(off) : 0, has, at, n, changed = 0;
    piece q;
    if (id < 3) return 0;                    /* the map, or damaged places */
    do {
        has = n = at = 0;
        for (q = from(home(id)); !n && step_id(&q, id); ) {
            has += q.n;
            if (has <= keep) continue;
            n = has - keep;                     /* of this one, at its end */
            if (n > q.n) n = q.n;
            if (n < q.n && q.n - n < N->least) n = q.n > N->least ? q.n - N->least : 0;
            at = q.at + q.n - n;
            if (n < N->least && at + n != q.next) n = 0;     /* too small */
            if (!n) keep = has;
            else if (n < q.n) fragment(q.at, q.n - n, id);
        }
        if (n) give(at, n), changed = 1;
    } while (n);
    if (!keep && ID(s) >= BIG && N->big && !big_open((ID(s) - BIG) >> 6)) N->big[(ID(s) - BIG) >> 6] = 0;
    return !changed || write_back();
}

/* ---- as an old map, for all that only asks ---- */

static void put3(u8 *p, u32 v) { p[0] = v, p[1] = v >> 8, p[2] = v >> 16; }
/* What is free, the size, name and option, in the form of an old map at p */
void new_map_as_old(u8 *p)
{
    u32 i = 0, v;
    piece q;
    mem_set(p, 0, 512);
    for (q = first(); step(&q); ) if (q.free) {
        if (i == 246) i -= 3;                   /* no more fit: the last stands for all */
        else put3(p + i, sector_of(q.at));
        v = WORD(p + 0x100 + i) & 0xFFFFFF;
        put3(p + 0x100 + i, v + sectors(q.n));
        i += 3;
    }
    p[0x1FE] = i;
    v = WORD(RECORD + 16) >> 8;
    put3(p + 0xFC, v);
    for (i = 0; i < 10; i++) p[(i & 1 ? 0x1F6 : 0xF7) + i / 2] = RECORD[22 + i];
    p[0x1FD] = RECORD[7];
}
u32 new_option(u32 option)
{
    N->low = N->high = 0;
    RECORD[7] = option;
    return write_back();
}

u32 new_name(const char *name)                  /* 10 characters */
{
    N->low = N->high = 0;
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
    if (k_hard(0, d << 29 | (N->start + map_sectors()), M, map_sectors()) && good()) bits = 2;
    if (k_hard(0, d << 29 | N->start, M, map_sectors()) && good()) bits |= 1;
    new_map_forget(d);
    new_map(d);
    return bits;
}
u32 new_repair(void)
{
    N->low = 0;
    N->high = N->zones - 1;
    return write_back();
}

u32 new_free(void)
{
    u32 all = 0;
    piece q;
    for (q = first(); step(&q); ) if (q.free) all += q.n;
    return all << N->shift;
}
const u8 *new_record(void) { return RECORD; }

/* The object that sector at of the disc belongs to -> its number, with that of
 * the sector in it, or 0 if it is free, and *spare = the fragment there */
u32 new_holder(u32 d, u32 at, u32 *spare)
{
    const u32 bit = bit_of(at);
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
    for (q = from(home(id)); step_id(&q, id) && q.at != found; ) off += sectors(q.n);
    return new_start(d << 29, id << 8, off << 8) + off + sectors(bit - found);
}
/* Sector at, in the free fragment at spare, will not be used: it and as much
 * as a fragment needs belong to object 1. */
u32 new_defect(u32 at, u32 spare)
{
    const u32 bit = bit_of(at), n = length(spare), end = spare + n, base = zone_of(at = bit) * N->zone;
    u32 next = next_free(spare), before, begin, to;
    begin = base + ((bit - base) & -N->unit);
    if (begin + N->least > end) begin = end - N->least;
    if (begin - spare < N->least) begin = spare;
    to = begin + N->least;
    if (to <= bit) to = bit + 1;
    if (end - to < N->least) to = end;
    for (before = base + HEAD; next_free(before) != spare; before = next_free(before)) ;
    if (to < end) {
        fragment(to, end - to, 0);
        link(to, next);
        next = to;
    }
    fragment(begin, to - begin, 1);
    if (begin > spare) {
        fragment(spare, begin - spare, 0);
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
    u32 has = 0, id, off;
    piece q;
    if (!new_map(s >> 29)) return 0;
    id = id_of(s, &off);
    for (q = first(); step_id(&q, id); ) has += sectors(q.n);
    used[id >> 5] |= 1u << (id & 31);
    return has >= off + n;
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
    N = &floppy;
    mem_set(M, 0, SIZE);
    M[2] = 0x80;                                /* ends the link in the header */
    M[3] = 0xFF;
    mem_copy(RECORD, record, sizeof record);
    RECORD[20] = TICKS;
    RECORD[21] = TICKS >> 8;
    for (i = 0; i < 10 && name[i]; i++) RECORD[22 + i] = name[i];
    shape(RECORD);
    fragment(512, 4 * N->unit, 2);             /* the maps and the directory */
    fragment(512 + 4 * N->unit, N->end - 512 - 4 * N->unit, 0);
    link(HEAD, 512 + 4 * N->unit);
    N->drive = d + 1;
    return write_back();
}

/* *Compact: an object that is in several pieces goes to a free place that is
 * large enough for all of it, and any other one to such a place nearer to the
 * start of the disc.  It keeps its id, so no directory changes. */
u32 new_compact(u32 d)
{
    u32 last = 0, moved = 0, id, pieces, bits, before = 0, p, at, z;
    piece q, o;
    if (!new_map(d)) return 0;
again:
    for (q = first(); step(&q); ) {
        if (q.at <= last || q.free || (id = get(q.at)) < 3) continue;
        last = q.at;
        pieces = bits = 0;
        for (o = from(home(id)); step_id(&o, id); ) pieces++, bits += o.n;
        for (z = p = 0; z < N->zones && !p; z++)
            for (before = head(z); (p = next_free(before)) && length(p) < bits; before = p) ;
        if (!p || (pieces < 2 && p > last)) continue;
        for (at = d << 29 | sector_of(p), o = from(home(id)); step_id(&o, id); at += sectors(o.n))
            if (!k_move(d << 29 | sector_of(o.at), at, sectors(o.n))) return 0;
        at = p;
        take(before, &p, bits, id, 0);
        for (; pieces--; give(o.at, o.n))
            for (o = first(); step_id(&o, id) && o.at == at; ) ;
        if (!write_back()) return 0;
        moved = 1;
        goto again;
    }
    if (moved) {
        last = moved = 0;
        goto again;
    }
    return 1;
}
