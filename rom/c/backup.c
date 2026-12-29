/* SPDX-License-Identifier: Apache-2.0
 * backup.c - *Backup: copies what is in use of a floppy disc to another one of
 * the same format, in the same drive if there is only one.
 *
 * The map of the copy is taken away first and written last: a copy that was not
 * finished is no disc.  With one drive that also tells the two apart.
 */
#include "kernel.h"
#include "newmap.h"

typedef const oserror *err;
err problem(u32 number, const char *text);      /* wimp.c */
err disc_escape(void);                          /* floppy.c */
err disc_failed(u32 address);                   /* discop.c */
err take_application(const char *name);         /* fscontrol.c */

#define ON(d, s)   ((u32)(d) << 29 | (s))
#define MAP        ((const u8 *)0x3D00)         /* as in disc.c */
#define APP        ((u8 *)0x8000)
enum { UNIT = 4, MAPS = 8 };                    /* sectors: a step; what is written last */
enum { MOST = 3200 * 256, LEAST = 8192 };       /* bytes in memory */

typedef struct {
    u32 from, to, total, here;                  /* drives, sectors, 1 + the disc that is in */
    u8 start[MAPS * 256];                       /* of the disc to copy */
    u8 map[512];                                /* its free space, as an old map */
    u8 none[MAPS * 256];                        /* zeros */
} job;

static u32 get3(const u8 *p) { return p[0] | p[1] << 8 | (u32)p[2] << 16; }
static void print(const char *s) { os(OS_Write0, (u32)s, 0, 0, 0); }

static err move(u32 write, u32 d, u32 s, u8 *p, u32 n)
{
    return k_hard(write, ON(d, s), p, n) ? 0 : disc_failed(ON(d, s) << 8 | d << 29);
}
/* Is there something in the sectors from s on?  Those of the maps do not count. */
static int used(const job *j, u32 s)
{
    u32 i, at;
    if (s < MAPS) return 0;
    for (i = 0; i < j->map[0x1FE]; i += 3) {
        at = get3(j->map + i);
        if (s >= at && s + UNIT <= at + get3(j->map + 0x100 + i)) return 0;
    }
    return 1;
}
static err key(u32 *c)
{
    u32 r[11] = { 0 };
    err e = swi(OS_ReadC, r);
    if (e) return e;
    if (r[10] & CARRY) {
        print("\n\r");
        return disc_escape();
    }
    *c = r[0];
    return 0;
}
/* Asks for the disc to copy (0) or for the other one (1), if both go in the same
 * drive, until it is there. */
static err insert(job *j, u32 other, int first)
{
    u8 now[256];
    u32 c, d = other ? j->to : j->from, i;
    err e;
    if (j->from != j->to && !first) return 0;
    if (j->here == other + 1) return 0;
    for (;;) {
        if (j->from == j->to) {
            print(other ? "Insert the disc to copy to in drive " : "Insert the disc to copy from in drive ");
            os(OS_WriteC, '0' + d, 0, 0, 0);
            print(" and press Space");
            do if ((e = key(&c))) return e; while (c != ' ');
            print("\n\r");
            disc_changed(d);
            floppy_error(d);
        }
        if ((e = move(0, d, 0, now, 1))) return e;
        j->here = other + 1;
        if (!other) {
            if (!mem_cmp(now, j->start, 256)) return 0;
            print("That is another disc\n\r");
        } else if (first) {
            if (floppy_sectors(d) != j->total) return problem(0x108C8, "The two discs have different formats");
            if (j->from != j->to || mem_cmp(now, j->start, 256)) return 0;
            print("This may be the disc to copy from. Write to it (Y/N)? ");
            if ((e = key(&c))) return e;
            c &= 0xDF;
            os(OS_WriteC, c == 'Y' ? 'Y' : 'N', 0, 0, 0);
            print("\n\r");
            if (c == 'Y') return 0;
        } else {
            for (i = 0; i < 256 && !now[i]; i++) ;
            if (i == 256) return 0;             /* no map yet */
            print("That is another disc\n\r");
        }
    }
}
static err copy(job *j, u8 *room, u32 size)
{
    u32 s = 0, start, at, n, pass = 0;
    err e;
    while (s < j->total) {
        if ((e = insert(j, 0, 0))) return e;
        for (start = s, n = 0; s < j->total && n < size; s += UNIT) {
            if (!used(j, s)) continue;
            if ((e = move(0, j->from, s, room + n * 256, UNIT)) || (e = disc_escape())) return e;
            n += UNIT;
        }
        if ((e = insert(j, 1, !pass))) return e;
        if (!pass++) {
            disc_changed(j->to);
            if ((e = move(1, j->to, 0, j->none, MAPS))) return e;
        }
        for (at = start, n = 0; at < s; at += UNIT) {
            if (!used(j, at)) continue;
            if ((e = move(1, j->to, at, room + n * 256, UNIT)) || (e = disc_escape())) return e;
            n += UNIT;
        }
    }
    return move(1, j->to, 0, j->start, MAPS);
}
static const char *word(const char *s)
{
    while ((u8)*s > ' ') s++;
    while (*s == ' ') s++;
    return s;
}
/* *Backup <drive> <drive> [Q] */
err backup_command(const char *s)
{
    job *j;
    u32 from, to, size, r[11];
    u8 *room = 0;
    int quick;
    err e = 0;
    from = s[0] - '0';
    to = word(s)[0] - '0';
    if (from > 3 || to > 3 || (u8)s[1] > ' ' || (u8)word(s)[1] > ' ')
        return problem(0x108AC, "Only the discs in drives 0 to 3 can be copied");
    s = word(word(s));
    quick = (*s & 0xDF) == 'Q' && (u8)s[1] <= ' ';
    if ((u8)*s > ' ' && !quick) return problem(0xDC, "Syntax: *Backup <drive> <drive> [Q]");
    if (disc_in_use(from) || disc_in_use(to)) return problem(0x108C2, "Files on the disc are open");
    if (!(j = get_room(sizeof *j))) return problem(0x101, "No room in module area");
    mem_set(j->none, 0, sizeof j->none);
    j->from = from;
    j->to = to;
    j->here = 1;
    disc_changed(from);
    j->total = disc_size(from);
    if (!j->total) e = disc_failed(ON(from, 0));
    if (!e) {
        mem_copy(j->map, MAP, 512);
        e = move(0, from, 0, j->start, MAPS);
    }
    for (size = MOST; !e && size >= LEAST && !(room = get_room(size)); size >>= 1) ;
    if (!e && quick && size < MOST && !(e = take_application("Backup"))) {
        swi(OS_GetEnv, r);
        if (r[1] - (u32)APP > size || !room) {
            if (room) give_back(room);
            room = 0;
            size = r[1] - (u32)APP;
        }
        if (!e) e = copy(j, room ? room : APP, (size >> 10) * UNIT);
        give_back(j);
        if (room) give_back(room);
        disc_changed(to);
        print(e ? e->text : "The disc is copied");
        print("\n\r");
        os(OS_Exit, 0, 0, 0, 0);                /* there is nothing to go back to */
    }
    if (!e && !room) e = problem(0x101, "No room in module area");
    if (!e) e = copy(j, room, (size >> 10) * UNIT);
    if (room) give_back(room);
    give_back(j);
    disc_changed(to);
    if (!e) print("The disc is copied\n\r");
    return e;
}
