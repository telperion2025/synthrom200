/* SPDX-License-Identifier: Apache-2.0
 * sprops.c - the calls of OS_SpriteOp that ../sprites.h leaves to C: rows and
 * columns put in and taken out (31, 32, 45, 46, 54), one sprite added to
 * another (35), a pointer made of a sprite (36), and large characters (51).
 *
 * Written from the public RISC OS 2 descriptions only.  Not said there, so a
 * guess: the new row or column of a sprite with a mask is transparent; to add
 * a sprite it has to have the same height, or width.
 */
#include "kernel.h"

typedef struct { u32 size, count, first, free; } area;
typedef struct {
    u32 next; char name[12];
    u32 words, rows, left, right, image, mask, mode, palette[];     /* words, rows - 1 */
} sprite;

static ERR(bad_size, 0x8B, "Bad size or place of a sprite");
static ERR(no_room, 0x83, "Not enough room for sprites");
static ERR(no_sprite, 0x86, "Sprite doesn't exist");

static u32 mode_variable(u32 mode, u32 n)
{
    u32 r[11] = { mode, n };
    swi(OS_ReadModeVariable, r);
    return r[2];
}
static u32 bits_of(const sprite *s) { return 1u << mode_variable(s->mode, 9); }
static u32 width_of(const sprite *s) { return (s->words * 32 + s->right + 1 - s->left) / bits_of(s); }
static u32 row_size(const sprite *s) { return (s->words + 1) * 4; }

/* Makes a gap of n bytes at p, or closes one -> 0 if there is no room. */
static int gap(area *a, u8 *p, int n)
{
    u8 *end = (u8 *)a + a->free;
    if (n > 0 && a->free + n > a->size) return 0;
    if (n > 0) mem_copy(p + n, p, end - p);
    else mem_copy(p, p - n, end - (p - n));
    a->free += n;
    return 1;
}
static u32 get(const u8 *row, u32 bit, u32 bits)
{
    return row[bit >> 3] >> (bit & 7) & ((1u << bits) - 1);
}
static void put(u8 *row, u32 bit, u32 bits, u32 v)
{
    u32 all = ((1u << bits) - 1) << (bit & 7);
    row[bit >> 3] = (row[bit >> 3] & ~all) | v << (bit & 7);
}

/* by columns more at column at, or fewer; they start at bit left from now on. */
static const oserror *columns(area *a, sprite *s, u32 at, int by, u32 left)
{
    u32 bits = bits_of(s), old = width_of(s), width = old + by, rows = s->rows + 1;
    u32 was = row_size(s), end = left + width * bits, now = (end + 31) / 32 * 4;
    u32 planes = s->mask != s->image ? 2 : 1, first = s->left, i, x;
    int more = (int)((now - was) * rows * planes), wider = by > 0;
    u8 *data = (u8 *)s + (s->mask < s->image ? s->mask : s->image);
    if (at > old || (int)width <= 0 || (by < 0 && at - by > old)) return E(bad_size);
    if (more > 0) {
        if (!gap(a, (u8 *)s + s->next, more)) return E(no_room);
        s->next += more;
    }
    for (i = 0; i < rows * planes; i++) {       /* never over what is still needed */
        u32 n = wider ? rows * planes - 1 - i : i;
        u8 *from = data + n * was, *to = data + n * now;
        for (x = 0; x < width; x++) {
            u32 c = wider ? width - 1 - x : x;
            u32 v = c < at ? get(from, first + c * bits, bits)
                  : c < at + (wider ? by : 0) ? 0 : get(from, first + (c - by) * bits, bits);
            put(to, left + c * bits, bits, v);
        }
        for (x = end; x < now * 8; x++) put(to, x, 1, 0);
    }
    if (more < 0) {
        gap(a, (u8 *)s + s->next + more, more);
        s->next += more;
    }
    if (s->mask > s->image) s->mask += (now - was) * rows;
    else if (planes == 1) s->mask = s->image;
    else s->image += (now - was) * rows;
    s->words = now / 4 - 1;
    s->left = left;
    s->right = (end - 1) & 31;
    return 0;
}

/* n rows more under the first at rows, or fewer. */
static const oserror *rows(area *a, sprite *s, u32 at, int n)
{
    u32 size = row_size(s), masked = s->mask != s->image;
    u32 *plane[2] = { &s->image, &s->mask };
    int more = n * (int)size, i, last = s->mask > s->image;
    if (n < 0 ? at - n > s->rows + 1 || s->rows + 1 + n < 1 : at > s->rows + 1) return E(bad_size);
    if (n > 0 && a->free + more * (masked + 1) > a->size) return E(no_room);
    for (i = 0; i <= (int)masked; i++) {        /* the one behind first */
        u8 *p = (u8 *)s + *plane[masked ? i ^ last : 0] + at * size;
        gap(a, p, more);
        if (n > 0) mem_set(p, 0, more);
        s->next += more;
    }
    if (masked) *plane[last] += more;
    else s->mask = s->image;
    s->rows += n;
    return 0;
}

/* A sprite operation of the program that calls. */
static const oserror *operation(u32 n, area *a, sprite *s)
{
    u32 r[11] = { 512 + n, (u32)a, (u32)s };
    return swi(OS_SpriteOp, r);
}

/* The second sprite goes to the right of the first, or below it. */
static const oserror *append(area *a, sprite *s, sprite *t, u32 below)
{
    const oserror *e;
    u32 size, width = width_of(s), other = width_of(t), high = s->rows + 1, more = t->rows + 1, bits, x, y, n;
    if (s == t || s->mode != t->mode || (below ? width != other : high != more)) return E(bad_size);
    if ((s->mask != s->image) != (t->mask != t->image)) {
        sprite *p = s->mask == s->image ? s : t;
        size = p->next;
        if ((e = operation(29, a, p))) return e;
        if (p == s && t > s) t = (sprite *)((u8 *)t + s->next - size);
        if (p == t && s > t) s = (sprite *)((u8 *)s + t->next - size);
    }
    size = s->next;
    if ((e = below ? rows(a, s, high, more) : columns(a, s, width, other, s->left))) return e;
    if (t > s) t = (sprite *)((u8 *)t + s->next - size);
    bits = bits_of(s);
    for (n = 0; n < (s->mask != s->image ? 2 : 1); n++)
        for (y = 0; y < more; y++) {
            u8 *to = (u8 *)s + (n ? s->mask : s->image) + (below ? high + y : y) * row_size(s);
            const u8 *from = (u8 *)t + (n ? t->mask : t->image) + y * row_size(t);
            for (x = 0; x < other; x++)
                put(to, s->left + (below ? x : width + x) * bits, bits, get(from, t->left + x * bits, bits));
        }
    return operation(25, a, t);
}

/* flags: bits 0-3 which shape, 4: not its picture, 5: not its colours, 6: it is
 * not selected.  scale: times x, y, divided by x, y */
static const oserror *pointer(const sprite *s, const u32 *r)
{
    u32 flags = r[3], x, y, bits = bits_of(s), rows = s->rows + 1, width = width_of(s), scale[4];
    const u8 *table = (const u8 *)r[7], *image = (u8 *)s + s->image, *mask = (u8 *)s + s->mask;
    u8 picture[32][8], b[10] = { 0 };
    if (r[6]) mem_copy(scale, (void *)r[6], 16);
    else {
        scale[0] = 1u << mode_variable(s->mode, 4);
        scale[1] = 1u << mode_variable(s->mode, 5);
        scale[2] = 1u << VD_XEIG;
        scale[3] = 1u << VD_YEIG;
    }
    if (!scale[0] || !scale[1]) return E(bad_size);
    if (!(flags & 16)) {
        u32 ax = r[4], ay = r[5], high = 0, found = mask == image || s->left;
        mem_set(picture, 0, sizeof picture);
        for (y = 0; y < 32; y++) {
            u32 fy = y * scale[3] / scale[1];
            if (fy >= rows) break;
            for (x = 0; x < 32; x++) {
                u32 fx = x * scale[2] / scale[0], at = s->left + fx * bits, c;
                if (fx >= width) break;
                if (mask != image && !get(mask + fy * row_size(s), at, bits)) continue;
                if (!found) { found = 1; ax = fx; ay = fy; }
                c = get(image + fy * row_size(s), at, bits);
                if (table) c = table[c];
                put(picture[y], x * 2, 2, c & 3);
            }
            high = y + 1;
        }
        b[1] = flags & 15;
        b[2] = 8;
        b[3] = high;
        b[4] = ax * scale[0] / scale[2];
        b[5] = ay * scale[1] / scale[3];
        for (x = 0; x < 4; x++) b[6 + x] = (u32)picture >> 8 * x;
        os(OS_Word, 21, (u32)b, 0, 0);
    }
    if (!(flags & 32)) {
        u32 n = ((s->mask < s->image ? s->mask : s->image) - sizeof *s) / 8, i, c;
        for (i = 1; i < 4; i++) {
            c = i;
            if (table) for (c = 0; c < n && table[c] != i; c++) ;
            if (c >= n) continue;
            b[0] = i;
            b[1] = 25;
            for (x = 0; x < 3; x++) b[2 + x] = s->palette[c * 2] >> (8 + 8 * x);
            os(OS_Word, 12, (u32)b, 0, 0);
        }
    }
    if (!(flags & 64)) os(OS_Byte, 106, flags & 15, 0, 0);
    return 0;
}

/* Character c with its bottom left corner at x, y, in the graphics colour. */
static const oserror *character(u32 c, int x, int y, const u32 *scale)
{
    static const u32 same[4] = { 1, 1, 1, 1 };
    u32 cursor[6], i, row, from, to;
    u8 b[9] = { c };
    if (!scale) scale = same;
    if (!scale[2] || !scale[3]) return E(bad_size);
    os(OS_Word, 10, (u32)b, 0, 0);
    for (i = 0; i < 6; i++) cursor[i] = VD(0x68 + 4 * i);
    x >>= VD_XEIG;
    y >>= VD_YEIG;
    for (row = 0; row < 8; row++) {
        int y0 = y + (int)((7 - row) * scale[1] / scale[3]), y1 = y + (int)((8 - row) * scale[1] / scale[3]);
        for (from = 0; from < 8; from = to) {
            int x0, x1;
            for (to = from + 1; to < 8 && (b[1 + row] << to & 128) == (b[1 + row] << from & 128); to++) ;
            x0 = x + (int)(from * scale[0] / scale[2]);
            x1 = x + (int)(to * scale[0] / scale[2]);
            if (!(b[1 + row] << from & 128) || x1 == x0 || y1 == y0) continue;
            os(OS_Plot, 4, x0 << VD_XEIG, y0 << VD_YEIG, 0);
            os(OS_Plot, 101, (x1 - 1) << VD_XEIG, (y1 - 1) << VD_YEIG, 0);
        }
    }
    for (i = 0; i < 6; i++) VD(0x68 + 4 * i) = cursor[i];
    return 0;
}

/* The second sprite of a call: a name, or if the first is one an address */
static sprite *second(area *a, u32 name, u32 is_address)
{
    sprite *s = (sprite *)((u8 *)a + a->first);
    const u8 *p = (const u8 *)name;
    u32 n, i;
    if (is_address) return (sprite *)name;
    for (n = a->count; n; n--, s = (sprite *)((u8 *)s + s->next)) {
        for (i = 0; i < 12; i++) {
            u32 c = p[i] <= ' ' ? 0 : p[i], d = (u8)s->name[i];
            if ((c | (c - 'A' < 26u) << 5) != (d | (d - 'A' < 26u) << 5)) break;
            if (!c) i = 11;
        }
        if (i == 12) return s;
    }
    return 0;
}

/* r = r0-r7 of the call, where those of the next one go too */
const oserror *k_sprite_op(u32 *r, sprite *s, area *a)
{
    u32 keep[8], *frame = r + 0x1D0 / 4, was = *frame, n = r[0] & 0xFF;
    const oserror *e = 0;
    sprite *t;
    mem_copy(keep, r, sizeof keep);
    switch (n) {
    case 31: e = keep[3] > s->rows + 1 ? E(bad_size) : rows(a, s, s->rows + 1 - keep[3], 1); break;
    case 32: e = keep[3] > s->rows ? E(bad_size) : rows(a, s, s->rows - keep[3], -1); break;
    case 45: e = columns(a, s, keep[3], 1, s->left); break;
    case 46: e = columns(a, s, keep[3], -1, s->left); break;
    case 54: if (s->left) e = columns(a, s, 0, 0, 0); break;
    case 35:
        t = second(a, keep[3], (keep[0] & 0x300) == 0x200);
        e = t ? append(a, s, t, keep[4]) : E(no_sprite);
        break;
    case 36: e = pointer(s, keep); break;
    case 51: e = character(keep[1], keep[3], keep[4], (const u32 *)keep[6]); break;
    }
    mem_copy(r, keep, sizeof keep);
    *frame = was;
    return e;
}
