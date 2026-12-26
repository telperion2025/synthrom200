/* SPDX-License-Identifier: Apache-2.0
 * colour.c - the module ColourTrans: the colours of a screen mode that are
 * nearest to those wanted, or furthest from them.
 *
 * Written from the public descriptions only.  A palette entry is &BBGGRR00; the
 * hardware has 16 levels of each.  In 256 colours a colour number has bits of
 * its own for R3, G3, G2 and B3, and the palette's 16 entries give the rest; a
 * GCOL has the same bits in the order of GCOL and Tint: BBGGRRTT.
 */
#include "kernel.h"

typedef const oserror *err;
enum { NEAREST, FURTHEST };
enum { CURRENT = 0xFFFFFFFFu };
typedef struct {
    u32 bits;                                   /* log2 of the bits per pixel */
    int colours;                                /* in rgb: 16 in 256 colours */
    u8 rgb[16][3];                              /* 16 levels, * 16 */
} palette;

static const u8 order[8] = { 0, 1, 2, 4, 5, 6, 3, 7 };  /* GCOL bit -> pixel bit */

static u32 to_pixel(u32 gcol)
{
    u32 n = 0, i;
    for (i = 0; i < 8; i++) n |= (gcol >> i & 1) << order[i];
    return n;
}
static u32 to_gcol(u32 pixel)
{
    u32 n = 0, i;
    for (i = 0; i < 8; i++) n |= (pixel >> order[i] & 1) << i;
    return n;
}

/* ---- palettes ---- */

static void set_entry(palette *p, int i, u32 c)
{
    p->rgb[i][0] = c >> 8 & 0xF0;
    p->rgb[i][1] = c >> 16 & 0xF0;
    p->rgb[i][2] = c >> 24 & 0xF0;
}
static u32 default_entry(u32 bits, u32 i)
{
    static const u8 four[4] = { 0, 1, 3, 7 };
    if (bits == 3) {                            /* the tint, and R2 and B2 */
        u32 t = i & 3, red = t | (i & 4), blue = t | (i & 8) >> 1;
        return red << 12 | t << 20 | blue << 28;
    }
    if (bits == 0) i = i ? 7 : 0;
    if (bits == 1) i = four[i & 3];
    return (i & 1 ? 0xF000 : 0) | (i & 2 ? 0xF00000 : 0) | (i & 4 ? 0xF0000000 : 0);
}
/* The palette of a mode: that at list, with an entry every `step` words, 0 for
 * the default, or the current one */
static err read_palette(palette *p, u32 mode, u32 list, int step)
{
    static const oserror bad = { 0x19, "Bad mode" };
    u32 r[11] = { mode, 9 };
    int i;
    if (swi(OS_ReadModeVariable, r) || r[10] & CARRY) return &bad;
    p->bits = r[2] > 3 ? 3 : r[2];
    p->colours = p->bits == 0 ? 2 : p->bits == 1 ? 4 : 16;
    for (i = 0; i < p->colours; i++) {
        u32 c;
        if (list == CURRENT) {
            r[0] = i; r[1] = 16;
            c = swi(0x2F, r) ? 0 : r[2];
        } else c = list ? ((const u32 *)list)[i * step] : default_entry(p->bits, i);
        set_entry(p, i, c);
    }
    return 0;
}
/* The colour of a pixel, as in rgb */
static void colour_of(const palette *p, u32 n, u8 *c)
{
    const u8 *e = p->rgb[n & (p->colours - 1)];
    c[0] = e[0]; c[1] = e[1]; c[2] = e[2];
    if (p->bits < 3) return;
    c[0] = (c[0] & 0x70) | (n & 0x10) << 3;
    c[1] = (c[1] & 0x30) | (n & 0x60) << 1;
    c[2] = (c[2] & 0x70) | (n & 0x80);
}

/* ---- matching ---- */

/* The levels of RISC OS 2 are &00, &10 ... &F0, but many programs write &FF
 * for the most: both mean the same. */
static int level(u32 v)
{
    u32 low = v & 15, high = v >> 4 & 15;
    return (v & 0xFF) - (low < high ? low : high);
}
static int find(const palette *p, const int *want, int furthest)
{
    static const u8 weight[3] = { 2, 3, 1 };
    /* the pixel's own bits: what they add to the level, the bits of the pixel */
    static const u8 steps[3] = { 2, 4, 2 }, add[3] = { 0x80, 0x40, 0x80 }, keep[3] = { 0x70, 0x30, 0x70 };
    static const u8 place[3] = { 4, 5, 7 };
    int best = furthest ? -1 : 0x7FFFFFFF, found = 0, i, j, k;
    for (i = 0; i < p->colours; i++) {
        int all = 0, n = i;
        for (j = 0; j < 3; j++) {
            int d = p->rgb[i][j] - want[j], good;
            if (p->bits < 3) { all += weight[j] * d * d; continue; }
            good = furthest ? -1 : 0x7FFFFFFF;
            {
                int which = 0;
                for (k = 0; k < steps[j]; k++) {
                    d = (p->rgb[i][j] & keep[j]) + k * add[j] - want[j];
                    d *= d;
                    if (furthest ? d > good : d < good) { good = d; which = k; }
                }
                n |= which << place[j];
            }
            all += weight[j] * good;
        }
        if (furthest ? all > best : all < best) { best = all; found = n; }
        if (!all && !furthest) break;
    }
    return found;
}
static int match(const palette *p, u32 entry, int furthest)
{
    int want[3] = { level(entry >> 8), level(entry >> 16), level(entry >> 24) };
    return find(p, want, furthest);
}

/* ---- tables ---- */

typedef struct { u32 mode, list; int step; } source;

/* What r0, r1 and the flags r5 say about a sprite */
static err sprite_source(const u32 *r, source *s)
{
    u32 q[11] = { 0, r[0], r[1] };
    err e;
    int own = r[0] == 256;
    const u32 *sprite;
    q[0] = 24 + (own ? 0x000 : r[5] & 1 ? 0x200 : 0x100);   /* where is it? */
    if (r[5] & 1) sprite = (const u32 *)r[1];
    else {
        if ((e = swi(OS_SpriteOp, q))) return e;
        sprite = (const u32 *)q[2];
    }
    s->mode = sprite[10];
    s->step = 2;
    s->list = r[5] & 2 ? CURRENT : 0;
    if (sprite[8] > 44) s->list = (u32)(sprite + 11);
    return 0;
}
static err table(u32 *r, int gcols)
{
    source s = { r[0], r[1], 1 };
    palette from, to;
    err e;
    u32 i, n;
    if (r[0] >= 256 && r[0] != CURRENT && (e = sprite_source(r, &s))) return e;
    if ((e = read_palette(&from, s.mode, s.list, s.step))) return e;
    n = 1u << (1u << from.bits);
    if (!r[4]) { r[4] = n; return 0; }
    if ((e = read_palette(&to, r[2], r[3], 1))) return e;
    for (i = 0; i < n; i++) {
        u8 c[3];
        int want[3], k;
        colour_of(&from, i, c);
        want[0] = c[0]; want[1] = c[1]; want[2] = c[2];
        k = find(&to, want, 0);
        ((u8 *)r[4])[i] = gcols && to.bits == 3 ? to_gcol(k) : (u32)k;
    }
    return 0;
}

/* ---- fonts ---- */

/* The colours for text in colour `to` on `from`, with up to r3 steps between:
 * as many as there are in a row that go from one to the other. */
static err font_colours(u32 *r, int set)
{
    palette p;
    err e = read_palette(&p, CURRENT, CURRENT, 1);
    int most, n, i, j, back, last, down, found = 0, fore;
    u32 q[11];
    if (e) return e;
    most = (int)r[3] < 0 ? -(int)r[3] : (int)r[3];
    if (most > 14) most = 14;
    back = match(&p, r[1], 0);
    last = match(&p, r[2], 0);
    fore = last;
    if (p.bits == 3) {
        if (set) {
            /* The font manager has 16 colours of its own there. */
            q[0] = r[0]; q[1] = back; q[2] = most ? 1 : 15; q[3] = most;
            q[4] = r[1]; q[5] = r[2];
            if ((e = swi(Font_SetPalette, q))) return e;
            q[0] = r[0]; q[1] = back; q[2] = most ? 1 : 15; q[3] = most;
            if ((e = swi(Font_SetFontColours, q))) return e;
        }
        r[1] = back; r[2] = most ? 1 : 15; r[3] = most;
        return 0;
    }
    for (down = 0; down < 2; down++)
        for (n = most; n > (found < 0 ? -found : found); n--) {
            int first = down ? last + n : last - n, good = 1;
            if (first < 0 || first >= p.colours) continue;
            for (i = 0; i < n && good; i++) {
                int c = down ? first - i : first + i;
                if (c == back) good = 0;
                for (j = 0; j < 3; j++) {
                    int a = p.rgb[back][j], b = p.rgb[last][j];
                    int ideal = a + (b - a) * (i + 1) / (n + 1), d = p.rgb[c][j] - ideal;
                    if (d > 0x18 || d < -0x18) good = 0;
                }
            }
            if (good) { found = down ? -n : n; fore = first; break; }
        }
    r[1] = back; r[2] = fore; r[3] = found;
    if (!set) return 0;
    mem_copy(q, r, 16);
    return swi(Font_SetFontColours, q);
}

/* ---- calls ---- */

/* As GCOL and Tint do */
static void set_gcol(u32 gcol, u32 back, u32 action, u32 bits)
{
    u8 v[13] = { 18, action, 0, 23, 17, back ? 3 : 2, 0, 0, 0, 0, 0, 0, 0 };
    v[2] = (bits == 3 ? gcol >> 2 : gcol) | (back ? 128 : 0);
    v[6] = gcol << 6;
    os(OS_WriteN, (u32)v, bits == 3 ? 13 : 3, 0, 0);
}
err colour_swi(u32 *r, u32 number)
{
    static const oserror unknown = { 0x1E6, "Unknown ColourTrans call" };
    palette p;
    err e;
    u32 n;
    switch (number) {
    case 0: case 1: return table(r, number);
    case 2: case 3: case 4: case 5: case 6: case 7: case 8: case 9: case 10: case 11: {
        int for_mode = number == 5 || number == 6 || number >= 10;
        int gcol = number == 2 || number == 3 || number == 5 || number == 7 || number == 8 || number == 10;
        e = read_palette(&p, for_mode ? r[1] : CURRENT, for_mode ? r[2] : CURRENT, 1);
        if (e) return e;
        n = match(&p, r[0], number >= 7);
        if (gcol && p.bits == 3) n = to_gcol(n);
        r[0] = n;
        if (number == 3 || number == 8) {
            r[3] &= 0x80;
            set_gcol(n, r[3], r[4], p.bits);
            r[2] = p.bits;
        }
        return 0;
    }
    case 12: r[0] = to_pixel(r[0]); return 0;
    case 13: r[0] = to_gcol(r[0]); return 0;
    case 14: case 15: return font_colours(r, number == 15);
    case 16: return 0;                          /* nothing is kept */
    }
    return &unknown;
}
