/* SPDX-License-Identifier: Apache-2.0
 * cache.c - sectors of the discs in drives 0 to 5 that were read before: those of
 * directories, as many as *Configure ADFSDirCache says, and of open files, as
 * ADFSbuffers says.  What is written goes to the disc at once, and here.
 *
 * Nothing tells that a floppy disc was changed, so its sectors count for a
 * second after the last time that the disc itself was used.
 */
#include "kernel.h"
#include "hooks.h"

void fdc_poll(u32 which);                       /* calls.S */

typedef struct {
    u32 kind;                                   /* that is read now, + 1, or 0 */
    u32 count[2], next[2];                      /* of files, of directories */
    u32 when[4];                                /* a disc was used, + 1 */
    u32 *tag;                                   /* number of the sector + 1, or 0 */
    u8 (*data)[256];
} cache;
enum { AHEAD = 4 };                             /* sectors read for one of a file */

/* After a reset, which freed the block, as there is no room while a program runs */
void cache_start(void)
{
    u32 n[2] = { BYTE(0xD00 + 137), BYTE(0xD00 + 196) }, all, usual = RAM > 0x100000 ? 16 : 4;
    cache *c;
    if (n[0] == 1) n[0] = usual;                /* these say so */
    if (n[1] == 0) n[1] = usual;
    n[0] *= 4; n[1] *= 4;                       /* of 1 KB */
    all = n[0] + n[1] + AHEAD;
    c = get_room(sizeof *c + all * 260);
    if (!c) return;
    mem_set(c, 0, sizeof *c + all * 4);
    c->count[0] = n[0];
    c->count[1] = n[1];
    c->tag = (u32 *)(c + 1);
    c->data = (u8 (*)[256])(c->tag + all);
    X.cache = c;
}
/* The place of a sector -> or 0 */
static u32 *there(const cache *c, u32 s)
{
    u32 *t, *end = c->tag + c->count[0] + c->count[1];
    for (t = c->tag; t < end; t++) if (*t == s + 1) return t;
    return 0;
}
void sectors_forget(u32 d)
{
    cache *c = X.cache;
    u32 *t;
    if (c) for (t = c->tag; t < c->tag + c->count[0] + c->count[1]; t++) if ((*t - 1) >> 29 == d) *t = 0;
}
static void keep(cache *c, u32 s, const u8 *p, u32 n, int all)
{
    for (; n--; s++, p += 256) {
        u32 *t = there(c, s), k = c->kind - 1;
        if (!t && all && c->count[k]) {
            t = c->tag + (k ? c->count[0] : 0) + c->next[k];
            if (++c->next[k] == c->count[k]) c->next[k] = 0;
            *t = s + 1;
        }
        if (t) mem_copy(c->data[t - c->tag], p, 256);
    }
}
/* *Load and others may run with interrupts off, and sound needs one each 10 ms. */
static void sound_goes_on(void)
{
    u32 irqs = irqs_off();
    fdc_poll(1);
    irqs_back(irqs);
}
/* n sectors of a disc, from or to p: disc_sectors() of hard.c, or without it */
u32 cache_sectors(u32 write, u32 s, u8 *p, u32 n)
{
    cache *c = X.cache;
    const u32 d = s >> 29;
    u32 i, ok, *t;
    if (!c || d > 5 || (!write && !c->kind)) return disc_sectors(write, s, p, n);
    if (d < 4 && TICKS - c->when[d] >= 100) sectors_forget(d);
    if (!write) {
        for (i = 0; i < n && there(c, s + i); i++) ;
        if (i == n) {
            for (i = 0; i < n; i++) t = there(c, s + i), mem_copy(p + i * 256, c->data[t - c->tag], 256);
            sound_goes_on();
            return 1;
        }
        if (n == 1 && c->kind == 1 && c->count[0]) {        /* a part of a file: what follows, too */
            u8 *ahead = c->data[c->count[0] + c->count[1]];
            const u32 first = s & -AHEAD;
            /* one at a time, so that interrupts are not off for long */
            for (i = 0; i < AHEAD && disc_sectors(0, first + i, ahead + i * 256, 1); i++) ;
            if (i == AHEAD) {
                if (d < 4) c->when[d] = TICKS;
                mem_copy(p, ahead + (s - first) * 256, 256);
                sound_goes_on();
                keep(c, first, ahead, AHEAD, 1);
                sound_goes_on();
                return 1;
            }
        }
    }
    ok = disc_sectors(write, s, p, n);
    if (d < 4) c->when[d] = TICKS;
    if (!ok) sectors_forget(d);
    else keep(c, s, p, n, !write && n <= 8);
    sound_goes_on();
    return ok;
}
/* The same for part of a file (kind 0) or a directory (1) */
u32 cached(u32 kind, u32 write, u32 s, u8 *p, u32 n)
{
    cache *c = X.cache;
    u32 ok;
    if (c) c->kind = kind + 1;
    ok = k_hard(write, s, p, n);
    if (c) c->kind = 0;
    return ok;
}
/* A sector for the kernel, by way of its buffer if only a part is wanted.  Whole
 * ones go straight to memory: sound would not go on while they were copied twice. */
u32 k_file_sector(u32 write, u32 s, u8 *p, u32 n)
{
    enum { OC_BUF = 0x7D00 };                   /* of ../oscalls.h */
    return (u32)p == OC_BUF ? cached(0, write, s, p, n) : k_hard(write, s, p, n);
}
