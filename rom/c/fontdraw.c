/* SPDX-License-Identifier: Apache-2.0
 * fontdraw.c - characters from the files of a font as pixels in 16 levels,
 * and onto the screen.
 *
 * Written from the public descriptions of the files only.  An outline is
 * filled with the even-odd rule: LINES lines are looked at in each row of
 * pixels, where the edges cross them is measured in 1/256 pixel, and what is
 * covered of each pixel is added up.  The scaffold of a font (hints for small
 * sizes) and paths that are only stroked are not used.
 */
#include "font.h"
#include "hooks.h"

enum { LINES = 4, BAND = 16, CROSS = 24 };      /* a band: rows done at a time */
enum { CACHED = 8192, WIDEST = 2000 };          /* larger ones go straight to the screen */

static int half(const u8 *p) { return p[0] | (signed char)p[1] << 8; }
static u32 word(const u8 *p) { return p[0] | p[1] << 8 | p[2] << 16 | (u32)p[3] << 24; }

int divided(int a, int b)
{
    int q = a / b;
    return a - q * b < 0 ? q - 1 : q;
}
/* In 64 bits, for b, c > 0 */
int scaled(int a, int b, int c)
{
    u32 n = a < 0 ? -a : a, m = b, high, low, rest, i, q = 0;
    u32 mid, t = (n & 0xFFFF) * (m & 0xFFFF);
    mid = (n >> 16) * (m & 0xFFFF) + (t >> 16);
    high = (n >> 16) * (m >> 16) + (mid >> 16);
    mid = (mid & 0xFFFF) + (n & 0xFFFF) * (m >> 16);
    high += mid >> 16;
    low = mid << 16 | (t & 0xFFFF);
    t = low + (c >> 1);
    if (t < low) high++;
    low = t;
    if (!high) q = low / (u32)c;
    else for (rest = high, i = 0; i < 32; i++) {
        u32 top = rest >> 31;
        rest = rest << 1 | low >> 31;
        low <<= 1;
        q <<= 1;
        if (top || rest >= (u32)c) { rest -= c; q |= 1; }
    }
    return a < 0 ? -(int)q : (int)q;
}

/* ---- the files ---- */

err open_outlines(face *a)
{
    u8 h[56];
    err e = load_part(a, "Outlines", 0, h, 52);
    int i, n;
    if (e) return e;
    if (word(h) != 0x544E4F46 || h[4]) return font_problem(0x20E, "Font data is not of a known kind");
    a->version = h[5];
    a->design = half(h + 6);
    if (a->design <= 0) a->design = 500;
    for (i = 0; i < 4; i++) a->bounds[i] = half(h + 8 + 2 * i);
    if (a->version < 8) {
        a->chunks = 8;
        for (i = 0; i < 9; i++) a->chunk[i] = word(h + 16 + 4 * i);
        return 0;
    }
    n = word(h + 20);
    if (n < 1 || n > 8) n = n < 1 ? 1 : 8;
    a->chunks = n;
    return load_part(a, "Outlines", word(h + 16), a->chunk, 4 * n + 4);
}
/* The 32 characters with this one: the offsets are at the start. */
static const u8 *chunk_of(const face *a, int c, u32 *size, entry **keep, err *e)
{
    int n = c >> 5;
    u32 at, key = 0x10000 + n;
    entry *p;
    *e = 0;
    if (n >= a->chunks || a->chunk[n + 1] <= a->chunk[n]) return 0;
    at = a->chunk[n];
    *size = a->chunk[n + 1] - at;
    if (a->version >= 7) { at += 4; *size -= 4; }
    if (*size < 128 || *size > 0x40000) return 0;
    p = cache_find(a, key);
    if (!p) {
        if (!(p = cache_new(a, key, *size + 8))) {
            *e = font_problem(0x201, "There is no room to load the font");
            return 0;
        }
        if ((*e = load_part(a, "Outlines", at, p->data, *size))) { p->owner = 0; return 0; }
        mem_set((u8 *)p->data + *size, 0, 8);   /* what is cut off ends */
    }
    *keep = p;
    return (const u8 *)p->data;
}

/* ---- outlines ---- */

typedef struct { int x, step; short first, last; } edge;
typedef struct {
    const face *a;
    int scale_x, scale_y;                       /* 1/65536 pixel for a unit */
    int sub_x, sub_y;                           /* 1/256 pixel */
    int steps;                                  /* log2 of the lines for a curve */
    int measure;                                /* only count, and find the box */
    int x0, y0, x1, y1;                         /* 1/256 pixel */
    int left, bottom;                           /* of the pixels, in 1/256 */
    u32 count, room;
    edge *edge;
    err error;
} pen;

/* From xa, ya to xb, yb in 1/256 pixel */
static void add_edge(pen *p, int xa, int ya, int xb, int yb)
{
    enum { GAP = 256 / LINES };
    int first, last, t;
    edge *e;
    if (ya > yb) { t = ya; ya = yb; yb = t; t = xa; xa = xb; xb = t; }
    first = (ya - p->bottom + GAP / 2 - 1) >> 6;        /* lines at 32, 96, ... */
    last = (yb - p->bottom + GAP / 2 - 1) >> 6;
    if (first >= last || p->count >= p->room) return;
    e = &p->edge[p->count++];
    e->first = first;
    e->last = last;
    t = first * GAP + GAP / 2 + p->bottom - ya;
    e->x = (xa - p->left) * 64 + (xb - xa) * t / (yb - ya) * 64;
    e->step = last - first > 1 ? (xb - xa) * 64 / (yb - ya) * 64
                               + (xb - xa) * 64 % (yb - ya) * 64 / (yb - ya) : 0;
}
static void point(pen *p, int *x, int *y, int dx, int dy)
{
    *x = ((*x + dx) * p->scale_x >> 8) + p->sub_x;
    *y = ((*y + dy) * p->scale_y >> 8) + p->sub_y;
    if (!p->measure) return;
    if (*x < p->x0) p->x0 = *x;
    if (*x > p->x1) p->x1 = *x;
    if (*y < p->y0) p->y0 = *y;
    if (*y > p->y1) p->y1 = *y;
}
static const u8 *pair(const u8 *s, int wide, int *x, int *y)
{
    if (!wide) { *x = (signed char)s[0]; *y = (signed char)s[1]; return s + 2; }
    *x = (int)(s[0] << 20 | s[1] << 28) >> 20;
    *y = (int)(s[2] << 24 | (s[1] & 0xF0) << 16) >> 20;
    return s + 3;
}
/* Character c with its origin at dx, dy -> is there one? */
static int outline(pen *p, int c, int dx, int dy, int depth)
{
    entry *keep;
    u32 size, at;
    const u8 *base = chunk_of(p->a, c, &size, &keep, &p->error), *s, *end;
    int flags, wide, kind, x, y, sx = 0, sy = 0, px = 0, py = 0, open = 0;
    if (!base || !(at = word(base + 4 * (c & 31))) || at >= size) return 0;
    if (depth > 3) return 1;
    keep->locked++;
    s = base + at;
    end = base + size;
    flags = *s++;
    wide = flags & 1;
    if (!(flags & 8)) { keep->locked--; return 0; }
    if (flags & 0x10) outline(p, *s++, dx, dy, depth + 1);
    if (flags & 0x20) {
        int accent = *s++;
        s = pair(s, wide, &x, &y);
        outline(p, accent, dx + x, dy + y, depth + 1);
    }
    if (flags & 0x10) { keep->locked--; return 1; }
    s = pair(pair(s, wide, &x, &y), wide, &x, &y);      /* the box */
    for (; s < end; ) {
        int b = *s++;
        kind = b & 3;
        if (kind < 2 && open && !p->measure) add_edge(p, px, py, sx, sy);
        if (!kind) {
            if (b & 4)                          /* paths to be stroked */
                for (; s < end && (kind = *s++ & 3); )
                    s += (wide ? 3 : 2) * (kind == 3 ? 3 : 1);
            if (b & 8)
                while (s < end && (kind = *s++)) {
                    s = pair(s, wide, &x, &y);
                    outline(p, kind, dx + x, dy + y, depth + 1);
                }
            break;
        }
        s = pair(s, wide, &x, &y);
        point(p, &x, &y, dx, dy);
        if (kind == 1) { sx = x; sy = y; open = 1; p->count += p->measure; }
        else if (kind == 2) {
            if (p->measure) p->count++;
            else add_edge(p, px, py, x, y);
        } else {
            int x2, y2, x3, y3, i, n = 1 << p->steps, ax = px, ay = py;
            s = pair(s, wide, &x2, &y2);
            point(p, &x2, &y2, dx, dy);
            s = pair(s, wide, &x3, &y3);
            point(p, &x3, &y3, dx, dy);
            if (p->measure) p->count += n;
            else {
                int cx = 3 * (x - px), cy = 3 * (y - py);       /* its polynomial */
                int bx = 3 * (x2 - x) - cx, by = 3 * (y2 - y) - cy;
                int kx = x3 - px - cx - bx, ky = y3 - py - cy - by;
                for (i = 1; i <= n; i++) {
                    int qx = px + ((((((kx * i >> p->steps) + bx) * i) >> p->steps) + cx) * i >> p->steps);
                    int qy = py + ((((((ky * i >> p->steps) + by) * i) >> p->steps) + cy) * i >> p->steps);
                    if (i == n) { qx = x3; qy = y3; }
                    add_edge(p, ax, ay, qx, qy);
                    ax = qx; ay = qy;
                }
            }
            x = x3; y = y3;
        }
        px = x; py = y;
    }
    keep->locked--;
    return 1;
}

/* ---- pixels ---- */

typedef struct {
    int x0, y0, x1, y1;                         /* the graphics window */
    u8 *screen;                                 /* row 0 */
    int row, bits, twice;
} target;

static target the_screen(void)
{
    target t = { VD(0x50), VD(0x54), VD(0x58), VD(0x5C), 0, BPR, VD_BPC, 1 << VD_BPP };
    t.screen = (u8 *)SCREEN + VD_YMAX * t.row;
    if (t.twice == 1 << t.bits) t.twice = 0;
    return t;
}
/* One row of levels at pixel x, y; two in a byte if packed */
static void put_row(const target *t, const u8 *level, int packed, int n, int x, int y, const shades *s)
{
    int i = 0, bits = 1 << t->bits, mask = (1 << bits) - 1;
    u8 *row = t->screen - y * t->row;
    if (y < t->y0 || y > t->y1) return;
    if (x < t->x0) i = t->x0 - x;
    if (x + n > t->x1 + 1) n = t->x1 + 1 - x;
    if (CHANGED[0]) k_changed(x + i, x + n - 1, y);
    for (; i < n; i++) {
        int k, v = packed ? level[i >> 1] : level[i];
        if (!v) { if (packed) i |= 1; continue; }
        if (packed) v = i & 1 ? v >> 4 : v & 15;
        if ((v = s->value[v]) < 0) continue;
        if (t->twice) v |= v << t->twice;
        if (bits == 8) { row[x + i] = v; continue; }
        k = (x + i) << t->bits;
        row[k >> 3] = (row[k >> 3] & ~(mask << (k & 7))) | v << (k & 7);
    }
}
/* All pixels from x0, y0 to x1, y1 get this value, or are inverted by it. */
void block(int x0, int y0, int x1, int y1, u32 value, int invert)
{
    target t = the_screen();
    int x, bits = 1 << t.bits, mask = (1 << bits) - 1;
    if (x0 < t.x0) x0 = t.x0;
    if (y0 < t.y0) y0 = t.y0;
    if (x1 > t.x1) x1 = t.x1;
    if (y1 > t.y1) y1 = t.y1;
    value &= mask;
    if (t.twice && !invert) value |= value << t.twice;
    for (; y0 <= y1; y0++) {
        if (CHANGED[0]) k_changed(x0, x1, y0);
        u8 *row = t.screen - y0 * t.row;
        for (x = x0; x <= x1; x++) {
            int k = x << t.bits;
            u8 *b = &row[k >> 3];
            if (bits == 8 && !invert) *b = value;
            else *b = invert ? *b ^ value << (k & 7) : (*b & ~(mask << (k & 7))) | value << (k & 7);
        }
    }
}

/* Where rows of levels go: into g, or onto the screen */
typedef struct { glyph *g; const target *t; const shades *s; int x, y, w, plain; } sink;

static void row_done(const sink *k, const u8 *level, int row)
{
    if (k->g) {
        u8 *to = k->g->pixel + row * ((k->w + 1) >> 1);
        for (int i = 0; i < k->w; i += 2) *to++ = level[i] | level[i + 1] << 4;
    } else put_row(k->t, level, 0, k->w, k->x, k->y + row, k->s);
}

/* The edges as w by h pixels */
static err fill_outline(pen *p, int w, int h, const sink *k)
{
    u32 lines = BAND * LINES;
    int *cross = font_room(lines * CROSS * 4 + lines + (w + 2) * 9), *cover, *full;
    u8 *count, *level;
    int band, i, j;
    if (!cross) return font_problem(0x201, "There is no room to draw the character");
    cover = cross + lines * CROSS;
    full = cover + w + 2;
    count = (u8 *)(full + w + 2);
    level = count + lines;
    for (band = 0; band < h; band += BAND) {
        int from = band * LINES, to = from + lines;
        mem_set(count, 0, lines);
        for (u32 n = 0; n < p->count; n++) {
            edge *e = &p->edge[n];
            int last = e->last < to ? e->last : to;
            for (; e->first < last; e->first++, e->x += e->step) {
                int l = e->first - from, x = e->x >> 6, *at;
                if (l < 0 || count[l] == CROSS) continue;
                x = x < 0 ? 0 : x > w << 8 ? w << 8 : x;
                at = cross + l * CROSS + count[l]++;
                for (; at > cross + l * CROSS && at[-1] > x; at--) *at = at[-1];
                *at = x;
            }
        }
        for (i = 0; i < BAND && band + i < h; i++) {
            int sum = 0, any = 0;
            for (j = 0; j < LINES; j++) any |= count[i * LINES + j];
            if (!any) {
                if (k->g) { mem_set(level, 0, w + 2); row_done(k, level, band + i); }
                continue;
            }
            mem_set(cover, 0, (w + 2) * 8);
            for (j = 0; j < LINES; j++) {
                int l = i * LINES + j, *at = cross + l * CROSS;
                for (int n = count[l]; n > 1; n -= 2, at += 2) {
                    int a = at[0], b = at[1];
                    if (a >> 8 == b >> 8) cover[a >> 8] += b - a;
                    else {
                        cover[a >> 8] += 256 - (a & 255);
                        cover[b >> 8] += b & 255;
                        full[(a >> 8) + 1] += 256;
                        full[b >> 8] -= 256;
                    }
                }
            }
            for (j = 0; j < w; j++) {
                sum += full[j];
                level[j] = ((sum + cover[j]) * 15 + 128 * LINES) / (256 * LINES);
                if (k->plain) level[j] = level[j] > 7 ? 15 : 0;
            }
            level[w] = 0;
            row_done(k, level, band + i);
        }
    }
    font_give_back(cross);
    return 0;
}

/* ---- the file x90y45: pixels for some sizes ---- */

/* The size of f nearest to what is wanted: its entry in the index */
static const u8 *size_for(const font *f, entry **keep)
{
    entry *index = cache_find(f->face, 0x20000);
    u32 n;
    const u8 *s, *best = 0;
    if (!index) {
        if (!(n = file_size(f->face, "x90y45"))) return 0;
        if (n > 512) n = 512;
        if (!(index = cache_new(f->face, 0x20000, n + 4))) return 0;
        mem_set(index->data, 0, n + 4);
        if (load_part(f->face, "x90y45", 0, index->data, n)) { index->owner = 0; return 0; }
    }
    for (s = (u8 *)index->data; s + 16 <= (u8 *)index->data + index->size - 4 && *s; s += 16)
        if (!best || (s[0] * 16 >= f->size_x ? best[0] * 16 < f->size_x || s[0] < best[0]
                                             : best[0] < s[0]))
            best = s;
    *keep = index;
    return best;
}
/* and the block of its characters */
static const u8 *bitmaps_for(const font *f, int *size, entry **keep)
{
    entry *index, *p;
    u32 n;
    const u8 *best = size_for(f, &index);
    if (!best) return 0;
    *size = best[0];
    p = cache_find(f->face, 0x20000 + best[0]);
    if (!p) {
        u32 at = word(best + 8);
        n = word(best + 12);
        *size = best[0];
        if (n < 532 || n > 0x40000) return 0;
        index->locked++;
        p = cache_new(f->face, 0x20000 + best[0], n);
        index->locked--;
        if (!p) return 0;
        if (load_part(f->face, "x90y45", at, p->data, n)) { p->owner = 0; return 0; }
    }
    *keep = p;
    return (const u8 *)p->data;
}
int open_bitmaps(face *a)
{
    return file_size(a, "x90y45") >= 16;
}
/* Character c, made smaller or larger if its size is not in the file */
static entry *from_bitmap(font *f, int c)
{
    entry *keep, *made = 0;
    int size, x0, y0, w, h, i, j, u, v, x1, y1, first = 0xFFFF;
    const u8 *b = bitmaps_for(f, &size, &keep), *s;
    int res_x, res_y, to_x, to_y, of_x, of_y;
    glyph *g;
    if (!b) return 0;
    for (i = 0; i < 256; i++) {
        j = b[20 + 2 * i] | b[21 + 2 * i] << 8;
        if (j && j < first) first = j;
    }
    j = b[20 + 2 * c] | b[21 + 2 * c] << 8;
    if (!j) return 0;
    s = b + 532 + j - first;
    if (s + 4 > b + keep->size) return 0;
    x0 = (signed char)s[0]; y0 = (signed char)s[1]; w = s[2]; h = s[3];
    s += 4;
    if (s + (w * h + 1) / 2 > b + keep->size) return 0;
    res_x = word(b + 8); res_y = word(b + 12);
    if (res_x < 1 || res_x > 1000 || res_y < 1 || res_y > 1000) { res_x = 90; res_y = 45; }
    to_x = f->size_x * f->res_x; of_x = size * 16 * res_x;      /* of_x pixels become to_x */
    to_y = f->size_y * f->res_y; of_y = size * 16 * res_y;
    x1 = -divided(-(x0 + w) * to_x, of_x);
    y1 = -divided(-(y0 + h) * to_y, of_y);
    u = divided(x0 * to_x, of_x);
    v = divided(y0 * to_y, of_y);
    if (x1 - u > 255 || y1 - v > 255) return 0;
    keep->locked++;
    made = cache_new(f, c, sizeof *g + ((x1 - u + 1) >> 1) * (y1 - v));
    keep->locked--;
    if (!made) return 0;
    g = (glyph *)made->data;
    g->x = u; g->y = v; g->w = x1 - u; g->h = y1 - v;
    mem_set(g->pixel, 0, ((g->w + 1) >> 1) * g->h);
    for (j = 0; j < g->h; j++) {
        /* What one pixel covers of the file's, in 1/16 */
        int ya = divided((v + j) * of_y * 16, to_y) - y0 * 16;
        int yb = divided((v + j + 1) * of_y * 16, to_y) - y0 * 16;
        for (i = 0; i < g->w; i++) {
            int xa = divided((u + i) * of_x * 16, to_x) - x0 * 16;
            int xb = divided((u + i + 1) * of_x * 16, to_x) - x0 * 16;
            int sum = 0, all = (xb - xa) * (yb - ya);
            for (int q = ya >> 4; q << 4 < yb; q++) {
                int part = ((q + 1) << 4 < yb ? (q + 1) << 4 : yb) - (q << 4 > ya ? q << 4 : ya);
                if (q < 0 || q >= h) continue;
                for (int r = xa >> 4; r << 4 < xb; r++) {
                    int wide = ((r + 1) << 4 < xb ? (r + 1) << 4 : xb) - (r << 4 > xa ? r << 4 : xa);
                    int at = q * w + r;
                    if (r < 0 || r >= w) continue;
                    sum += (s[at >> 1] >> (at & 1) * 4 & 15) * part * wide;
                }
            }
            if (all) g->pixel[j * ((g->w + 1) >> 1) + (i >> 1)] |= (sum + all / 2) / all << (i & 1) * 4;
        }
    }
    return made;
}

/* ---- the files f9999x9999 and b9999x9999: pixels for one size ---- */

/* The numbers are the size in 1/16 pixel. */
static void sheet_name(const font *f, int kind, char *to)
{
    u32 r[11] = { f->size_x * f->res_x / 72, (u32)to + 1, 8 };
    *to = kind;
    swi(0xD8, r);
    to = (char *)r[1];
    *to++ = 'x';
    r[0] = f->size_y * f->res_y / 72;
    r[1] = (u32)to;
    r[2] = 8;
    swi(0xD8, r);
}
/* What to take the characters of f from */
void choose(font *f)
{
    const u32 *most = F->most, high = f->size_y * f->res_y;
    char name[20];
    entry *keep;
    const u8 *s;
    int i;
    f->plain = high > most[2];
    f->direct = high > most[3];
    f->file = f->bitmap = 0;
    for (i = 0; i < 2 && !f->file; i++) {
        sheet_name(f, i == f->plain ? 'f' : 'b', name);
        if (file_size(f->face, name) > 52) f->file = name[0];
    }
    if (f->file) {
        u8 h[8];
        if (!load_part(f->face, name, 0, h, 8) && word(h) == 0x544E4F46 && (h[4] == 1 || h[4] == 4)) {
            f->sub_x = h[6] & 1;
            f->sub_y = h[6] >> 1 & 1;
            f->direct = 0;
            return;
        }
        f->file = 0;
    }
    f->sub_x = (u32)(f->size_x * f->res_x) <= most[4];
    f->sub_y = high <= most[5];
    if (!f->face->outlines) f->bitmap = 1;
    else if (!f->sub_x && !f->sub_y && (s = size_for(f, &keep)))
        f->bitmap = high <= most[1]
            || (s[0] * 16 == f->size_x && s[0] * 16 == f->size_y && s[2] == f->res_x && s[3] == f->res_y);
    if (f->bitmap) f->sub_x = f->sub_y = f->direct = 0;
}
static u32 nibble(const u8 **s, int *half_way)
{
    return (*half_way ^= 1) ? **s & 15 : *(*s)++ >> 4;
}
/* A number of the packed form -> how many times the row comes again too */
static u32 packed(const u8 **s, int *odd, u32 f, u32 *again)
{
    u32 i = nibble(s, odd), n = 0;
    if (i > 13) {
        *again = i == 14 ? packed(s, odd, f, again) : 1;
        return packed(s, odd, f, again);
    }
    if (i > f) return (i - f - 1) * 16 + nibble(s, odd) + f + 1;
    if (i) return i;
    do i++; while (!(n = nibble(s, odd)) && i < 8);
    while (i--) n = n << 4 | nibble(s, odd);
    return n + (13 - f) * 16 + f - 15;
}
static entry *from_sheet(font *f, int c)
{
    char name[20];
    entry *p, *made = 0;
    const u8 *b, *s;
    u32 n = c >> 5 & 7, head[9], at, i, area;
    int flags, x, y, w, h, quick, down = f->sub_y ? 4 : 1;
    glyph *g;
    sheet_name(f, f->file, name);
    if (!(p = cache_find(f, 0x10000 + n))) {
        if (load_part(f->face, name, 16, head, 36) || head[n + 1] <= head[n]) return 0;
        at = head[n + 1] - head[n];
        if (at > 0x100000 || !(p = cache_new(f, 0x10000 + n, at + 8))) return 0;
        if (load_part(f->face, name, head[n], p->data, at)) { p->owner = 0; return 0; }
    }
    b = (const u8 *)p->data;
    i = 32 * ((c >> 8 & 3) * down + (c >> 10 & 3)) + (c & 31);
    if (!(at = word(b + 4 * i)) || at + 5 > p->size) return 0;
    s = b + at;
    flags = *s++;
    s = pair(pair(s, flags & 1, &x, &y), flags & 1, &w, &h);
    if (!(flags & 1)) w &= 255, h &= 255;
    if (flags & 8 || w < 1 || h < 1) return 0;
    area = w * h;
    quick = flags >> 4;
    if (!quick && s + (flags & 2 ? (area + 7) >> 3 : (area + 1) >> 1) > b + p->size) return 0;
    p->locked++;
    made = cache_new(f, c, sizeof *g + ((w + 1) >> 1) * h);
    p->locked--;
    if (!made) return 0;
    g = (glyph *)made->data;
    g->x = x; g->y = y; g->w = w; g->h = h;
    mem_set(g->pixel, 0, ((w + 1) >> 1) * h);
    {
        int black = !(flags & 4), odd = 0, row = (w + 1) >> 1;      /* the first run changes it */
        u32 run = 0, again = 0, k, v;
        for (y = 0; y < h; y++) {
            u8 *to = g->pixel + y * row;
            for (x = 0; x < w; x++) {
                k = y * w + x;
                if (quick) {
                    if (!run) {
                        if (s >= b + p->size) return made;
                        run = packed(&s, &odd, quick, &again);
                        black ^= 1;
                    }
                    run--;
                    v = black ? 15 : 0;
                } else if (flags & 2) v = s[k >> 3] >> (k & 7) & 1 ? 15 : 0;
                else v = s[k >> 1] >> (k & 1) * 4 & 15;
                to[x >> 1] |= v << (x & 1) * 4;
            }
            for (; quick && again && y + 1 < h; again--, y++, to += row) mem_copy(to + row, to, row);
            again = 0;
        }
    }
    return made;
}

/* ---- characters ---- */

/* c: the character, + 256 and + 1024 for each quarter of a pixel */
static err start_pen(pen *p, font *f, int c, int *there)
{
    face *a = f->face;
    int em = f->size_x * f->res_x > f->size_y * f->res_y ? f->size_x * f->res_x : f->size_y * f->res_y;
    mem_set(p, 0, sizeof *p);
    p->a = a;
    p->scale_x = scaled(f->size_x * f->res_x, 65536, 1152 * a->design);
    p->scale_y = scaled(f->size_y * f->res_y, 65536, 1152 * a->design);
    p->steps = em < 24 * 1152 ? 2 : em < 100 * 1152 ? 3 : 4;
    p->sub_x = (c >> 8 & 3) * 64;
    p->sub_y = (c >> 10 & 3) * 64;
    p->measure = 1;
    p->x0 = p->y0 = 0x7FFFFFFF;
    p->x1 = p->y1 = -0x7FFFFFFF;
    *there = outline(p, c & 255, 0, 0, 0) && p->x1 >= p->x0;
    return p->error;
}
/* Character c on the screen (if s is not 0) with its origin at pixel x, y */
static err character(font *f, int c, int x, int y, const shades *s, int *box, int *there)
{
    entry *n = cache_find(f, c);
    target t = the_screen();
    err e = 0;
    *there = 1;
    if (!n && (f->file || f->bitmap)) n = (f->file ? from_sheet : from_bitmap)(f, c);
    else if (!n) {
        pen p;
        int w, h, px, py;
        u32 size;
        sink k = { 0, &t, s, 0, 0, 0, f->plain | f->direct };
        if ((e = start_pen(&p, f, c, there)) || !*there) return e;
        px = p.x0 >> 8; py = p.y0 >> 8;
        w = ((p.x1 + 255) >> 8) - px;
        h = ((p.y1 + 255) >> 8) - py;
        if (w < 1) w = 1;
        if (h < 1) h = 1;
        if (box) { box[0] = px; box[1] = py; box[2] = px + w; box[3] = py + h; }
        if (!s && box) return 0;                /* neither: it is only to be kept */
        if (w > WIDEST || h > WIDEST) return font_problem(0x210, "The character is too large");
        size = ((w + 1) >> 1) * h;
        p.left = px << 8; p.bottom = py << 8;
        p.measure = 0;
        p.room = p.count;
        p.count = 0;
        k.w = w;
        if ((size <= CACHED && !f->direct) || !s) {
            if ((n = cache_new(f, c, sizeof(glyph) + size))) {
                k.g = (glyph *)n->data;
                k.g->x = px; k.g->y = py; k.g->w = w; k.g->h = h;
                n->locked++;
            }
        }
        if (!k.g && !s) return font_problem(0x201, "There is no room to draw the character");
        if (!k.g) { k.x = x + px; k.y = y + py; }
        if (!(p.edge = font_room(p.room * sizeof(edge) + 4)))
            e = font_problem(0x201, "There is no room to draw the character");
        else {
            outline(&p, c & 255, 0, 0, 0);
            e = p.error ? p.error : fill_outline(&p, w, h, &k);
            font_give_back(p.edge);
        }
        if (n) n->locked--;
        if (e && n) n->owner = 0;
        if (e || !n) return e;
    }
    if (!n) { *there = 0; return 0; }
    const glyph *g = (const glyph *)n->data;
    if (box) { box[0] = g->x; box[1] = g->y; box[2] = g->x + g->w; box[3] = g->y + g->h; }
    if (s && x + g->x <= t.x1 && x + g->x + g->w > t.x0)
        for (int i = 0; i < g->h; i++)
            put_row(&t, g->pixel + i * ((g->w + 1) >> 1), 1, g->w, x + g->x, y + g->y + i, s);
    return 0;
}
err draw_glyph(font *f, int c, int x, int y, const shades *s)
{
    int there;
    return character(f, c, x, y, s, 0, &there);
}
int glyph_box(font *f, int c, int *b)
{
    int there;
    return !character(f, c, 0, 0, 0, b, &there) && there;
}
/* What any character of the font may cover */
void font_box(const font *f, int *b)
{
    face *a = f->face;
    int sx = f->size_x * f->res_x, sy = f->size_y * f->res_y;
    if (a->outlines && a->bounds[2] > 0) {
        int em = 1152 * a->design;
        b[0] = divided(a->bounds[0] * (sx >> 4), em >> 4);
        b[1] = divided(a->bounds[1] * (sy >> 4), em >> 4);
        b[2] = -divided(-(a->bounds[0] + a->bounds[2]) * (sx >> 4), em >> 4);
        b[3] = -divided(-(a->bounds[1] + a->bounds[3]) * (sy >> 4), em >> 4);
        return;
    }
    b[0] = 0; b[1] = divided(-sy / 4, 1152); b[2] = -divided(-sx, 1152); b[3] = -divided(-sy, 1152);
}

/* ---- Font_MakeBitmap ---- */

typedef struct { u32 file, at, n; u8 *room; } output;
enum { ROOM = 16384 };

static err put(u32 file, u32 at, const void *from, u32 n)
{
    u32 r[11] = { 1, file, (u32)from, n, at };
    return swi(OS_GBPB, r);
}
static err flush(output *o)
{
    err e = o->n ? put(o->file, o->at, o->room, o->n) : 0;
    o->at += o->n;
    o->n = 0;
    return e;
}
/* Character c as it is in such a file */
static err put_character(output *o, const glyph *g, int kind)
{
    const u32 wide = g->x < -128 || g->x > 127 || g->y < -128 || g->y > 127 || g->w > 127 || g->h > 127;
    const u32 size = g->w * g->h, plain = kind == 'b';
    u32 n = 0, i, x, y, k;
    u8 *b;
    err e;
    if (size > (ROOM - 16) * 2) return font_problem(0x210, "The character is too large");
    if (o->n + 16 + (size >> 1) > ROOM && (e = flush(o))) return e;
    b = o->room + o->n;
    mem_set(b, 0, 16 + (size >> 1));
    b[n++] = wide | plain << 1;
    for (i = 0; i < 2; i++) {
        x = i ? g->w : g->x;
        y = i ? g->h : g->y;
        b[n++] = x;
        if (wide) { b[n++] = (x >> 8 & 15) | y << 4; b[n++] = y >> 4; }
        else b[n++] = y;
    }
    for (b += n, i = y = 0; y < (u32)g->h; y++) for (x = 0; x < (u32)g->w; x++, i++) {
        k = g->pixel[y * ((g->w + 1) >> 1) + (x >> 1)] >> (x & 1) * 4 & 15;
        if (!plain) b[i >> 1] |= k << (i & 1) * 4;
        else if (k > 7) b[i >> 3] |= 1 << (i & 7);
    }
    o->n += (n + (plain ? (size + 7) >> 3 : (size + 1) >> 1) + 3) & ~3u;
    return 0;
}
static err put_all(font *f, u32 file, int kind)
{
    static const char is[] = "Pixels for one size";
    struct {
        u32 word;
        u8 bits, version, flags, zero;
        short box[4];
        u32 chunk[9];
        unsigned short n, size_x, res_x, size_y, res_y;
        char name[NAME + sizeof is + 2];
    } h;
    u32 start, i, n, *index, all = (f->sub_x ? 4 : 1) * (f->sub_y ? 4 : 1) * 32;
    output o = { file, (sizeof h + 3) & ~3u, 0, 0 };
    int b[4], there;
    err e = 0;
    mem_set(&h, 0, sizeof h);
    h.word = 0x544E4F46;
    h.bits = kind == 'b' ? 1 : 4;
    h.version = 4;
    h.flags = f->sub_x | f->sub_y << 1;
    font_box(f, b);
    for (i = 0; i < 4; i++) h.box[i] = i < 2 ? b[i] : b[i] - b[i - 2] + 1;
    h.n = 10;
    h.size_x = f->size_x; h.res_x = f->res_x; h.size_y = f->size_y; h.res_y = f->res_y;
    n = str_len(f->face->name);
    mem_copy(h.name, f->face->name, n + 1);
    mem_copy(h.name + n + 1, is, sizeof is);
    if (!(index = font_room(all * 4 + ROOM))) return font_problem(0x201, "There is no room to make the file");
    o.room = (u8 *)(index + all);
    for (n = 0; n < 8 && !e; n++) {
        h.chunk[n] = start = o.at;
        o.at += all * 4;                        /* comes last */
        for (i = 0; i < all && !e; i++) {
            u32 sub = i >> 5, down = f->sub_y ? 2 : 0, c = n << 5 | (i & 31);
            entry *k;
            index[i] = 0;
            c |= (sub >> down) << 8 | (sub & ((1 << down) - 1)) << 10;
            e = character(f, c, 0, 0, 0, 0, &there);
            if (e || !there || !(k = cache_find(f, c))) continue;
            index[i] = o.at + o.n - start;
            e = put_character(&o, (glyph *)k->data, kind);
        }
        if (!e) e = flush(&o);
        if (o.at == start + all * 4) o.at = start;      /* there are none */
        else if (!e) e = put(file, start, index, all * 4);
    }
    h.chunk[8] = o.at;
    if (!e) e = put(file, 0, &h, sizeof h);
    font_give_back(index);
    return e;
}
err make_bitmap(const u32 *r)
{
    u32 q[11] = { 0, r[1], r[2], r[3], r[4], r[5] }, handle, flags = r[6];
    char file[20], name[PATH];
    const style now = F->now;
    font *f;
    int kind = flags & 1 ? 'f' : 'b';
    err e, e2;
    if (flags >> 4 || (int)r[4] < 1 || (int)r[5] < 1) return font_problem(0x210, "This use of Font_MakeBitmap is not possible");
    if (r[1] < FONTS) {
        if (!(f = font_of(r[1]))) return font_problem(0x206, "Undefined font handle");
        q[1] = (u32)f->face->name;
    }
    if ((e = find_font(q))) return e;
    F->now = now;
    handle = q[0];
    f = F->fonts[handle];
    sheet_name(f, kind, file);
    file_name(f->face, file, name);
    q[0] = 6;                                   /* the old one goes */
    q[1] = (u32)name;
    e = swi(OS_File, q);
    if (!e && !(flags & 8)) {
        settle();
        f->file = f->direct = 0;
        f->bitmap = !f->face->outlines;
        f->sub_x = !f->bitmap && flags & 2;
        f->sub_y = !f->bitmap && flags & 4;
        f->plain = kind == 'b';
        q[0] = 0x83;
        q[1] = (u32)name;
        if (!(e = swi(OS_Find, q))) {
            u32 to = q[0];
            e = put_all(f, to, kind);
            q[0] = 0;
            q[1] = to;
            e2 = swi(OS_Find, q);
            if (!e) e = e2;
            q[0] = e ? 6 : 18;                  /* with its type */
            q[1] = (u32)name;
            q[2] = 0xFF6;
            e2 = swi(OS_File, q);
            if (!e) e = e2;
        }
    }
    f->users--;
    settle();
    return e;
}
