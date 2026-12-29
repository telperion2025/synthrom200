/* SPDX-License-Identifier: Apache-2.0
 * font.c - the font manager: finding and loading fonts, its cache, measuring
 * and painting strings, and the SWIs.
 *
 * Written from the public descriptions only.  A font is a directory in one of
 * the places that Font$Path names, with the widths of its characters in
 * IntMetrics and their shapes in Outlines, or in x90y45 as pixels.
 */
#include "font.h"

font_state *F __attribute__((section(".kernel_bss")));
static oserror error_block __attribute__((section(".kernel_bss")));

enum { LEAST_CACHE = 32 * 1024, MOST_CACHE = 1024 * 1024, SCALE = 400 };
enum { EXTERNAL = 16 };                         /* flag: OS units */

static int half(const u8 *p) { return p[0] | (signed char)p[1] << 8; }

err font_problem(u32 number, const char *text)
{
    error_block.number = number;
    mem_copy(error_block.text, text, str_len(text) + 1);
    return &error_block;
}
static err no_room(void)
{
    return font_problem(0x201, "The font manager needs more memory");
}
static err not_found(const char *name)
{
    static const char start[] = "Font '", end[] = "' not found";
    char *t = error_block.text;
    int n;
    mem_copy(t, start, 6);
    for (n = 0; n < NAME && (u8)name[n] > ' '; n++) t[6 + n] = name[n];
    mem_copy(t + 6 + n, end, sizeof end);
    error_block.number = 0x20C;
    return &error_block;
}

/* ---- memory ---- */

static void *claim(u32 n)
{
    return get_room(n);
}
void font_give_back(void *p)
{
    u32 r[11] = { 7, 0, (u32)p };
    if (p) swi(OS_Module, r);
}
/* Takes the piece used longest ago out of the cache -> was there one? */
static int cache_drop(void)
{
    entry **oldest = 0, **p, *e;
    u32 age = 0;
    for (int i = 0; i < HASH; i++)
        for (p = &F->cache[i]; (e = *p); p = &e->next) {
            u32 a = e->owner ? F->clock - e->used + 1 : ~0u;
            if (!e->locked && a > age) { age = a; oldest = p; }
        }
    if (!oldest) return 0;
    e = *oldest;
    *oldest = e->next;
    F->cache_used -= e->size;
    font_give_back(e);
    return 1;
}
void *font_room(u32 n)
{
    void *p;
    while (!(p = claim(n)))
        if (!cache_drop()) return 0;
    return p;
}
static entry **chain(const void *owner, u32 key)
{
    return &F->cache[(((u32)owner >> 4) + key + (key >> 10)) % HASH];
}
entry *cache_find(const void *owner, u32 key)
{
    entry *e;
    for (e = *chain(owner, key); e; e = e->next)
        if (e->owner == owner && e->key == key) { e->used = ++F->clock; return e; }
    return 0;
}
entry *cache_new(const void *owner, u32 key, u32 size)
{
    u32 n = sizeof(entry) + size;
    entry *e, **p;
    while (F->cache_used + n > (F->cache_size > F->most[0] ? F->cache_size : F->most[0]) && cache_drop()) ;
    if (!(e = font_room(n))) return 0;
    p = chain(owner, key);
    *e = (entry){ *p, owner, key, n, ++F->clock, 0, { 0 } };
    *p = e;
    F->cache_used += n;
    return e;
}
static void cache_forget(const void *owner)     /* 0: all */
{
    for (int i = 0; i < HASH; i++)
        for (entry *e = F->cache[i]; e; e = e->next)
            if (!owner || e->owner == owner) e->owner = 0;
}

/* ---- files ---- */

/* How long a file is; -1: there is none */
static int length_of(const char *name)
{
    u32 r[11] = { 5, (u32)name };
    return swi(OS_File, r) || r[0] != 1 ? -1 : (int)r[4];
}
void file_name(const face *a, const char *file, char *to)
{
    u32 n = str_len(a->place);
    mem_copy(to, a->place, n);
    mem_copy(to + n, file, str_len(file) + 1);
}
u32 file_size(const face *a, const char *file)
{
    char name[PATH];
    int n;
    file_name(a, file, name);
    n = length_of(name);
    return n < 0 ? 0 : n;
}
err load_part(const face *a, const char *file, u32 at, void *to, u32 n)
{
    char name[PATH];
    u32 r[11] = { 0x43, (u32)name }, handle;
    err e, e2;
    file_name(a, file, name);
    if ((e = swi(OS_Find, r))) return e;
    if (!(handle = r[0])) return not_found(a->name);
    r[0] = 3; r[1] = handle; r[2] = (u32)to; r[3] = n; r[4] = at;
    e = swi(OS_GBPB, r);
    if (!e && r[3]) e = font_problem(0x20E, "Font data is not complete");
    if (e && e != &error_block) e = font_problem(e->number, e->text);
    r[0] = 0; r[1] = handle;
    e2 = swi(OS_Find, r);
    return e ? e : e2;
}
static int variable(const char *name, char *value)
{
    u32 r[11] = { (u32)name, (u32)value, PATH - 1, 0, 3 };
    if (swi(OS_ReadVarVal, r)) return 0;
    value[r[2]] = 0;
    return 1;
}
/* Font$Path, or the directory of Font$Prefix */
static void font_path(char *path)
{
    if (variable("Font$Path", path)) return;
    path[0] = 0;
    variable("Font$Prefix", path);
}
/* The next place of the path at s -> to, with a dot -> what follows, or 0 */
static const char *place(const char *s, char *to)
{
    int n = 0;
    while (*s == ' ' || *s == ',') s++;
    if ((u8)*s < ' ') return 0;
    for (; (u8)*s >= ' ' && *s != ','; s++)
        if (*s != ' ' && n < PATH - NAME - 16) to[n++] = *s;
    if (to[n - 1] != '.' && to[n - 1] != ':') to[n++] = '.';
    to[n] = 0;
    return s;
}
static int letter(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }
static int same_name(const char *a, const char *b)
{
    for (; letter(*a) == letter(*b); a++, b++)
        if ((u8)*a <= ' ') return 1;
    return (u8)*a <= ' ' && (u8)*b <= ' ';
}

/* ---- fonts ---- */

/* Reads the tables of IntMetrics, n bytes long. */
static err read_metrics(face *a, u32 n)
{
    const u8 *m = a->metrics, *s, *end = m + n;
    int flags = m[49] ? m[50] : 0, count = m[48] | (m[49] ? m[51] << 8 : 0);
    if (n < 52) goto bad;
    if (!count) count = 256;
    s = m + 52;
    if (flags & 32) {
        int size = s[0] | s[1] << 8;
        s += 2;
        a->map = size >= 256 ? s : 0;
        s += size;
    } else {
        a->map = s;
        s += 256;
    }
    if (!(flags & 1)) { a->box = s; s += 8 * count; }
    if (!(flags & 2)) { a->dx = s; s += 2 * count; }
    if (!(flags & 4)) { a->dy = s; s += 2 * count; }
    a->count = count;
    if (s <= end) return 0;
bad:
    return font_problem(0x20E, "Font data is not of a known kind");
}
static err find_face(const char *name, face **found)
{
    char path[PATH], where[PATH];
    const char *s = path;
    face *a;
    int n = 0, size = -1;
    u32 at;
    err e;
    for (a = F->faces; a; a = a->next)
        if (same_name(a->name, name)) { *found = a; return 0; }
    while ((u8)name[n] > ' ') n++;
    if (!n || n >= NAME) return not_found(name);
    for (font_path(path); (s = place(s, where)); ) {
        static const char file[] = "IntMetrics";
        at = str_len(where);
        mem_copy(where + at, name, n);
        at += n;
        where[at++] = '.';
        mem_copy(where + at, file, sizeof file);
        size = length_of(where);
        where[at] = 0;
        if (size >= 0) break;
    }
    if (size < 0) return not_found(name);
    a = font_room(sizeof *a + at);
    if (!a) return no_room();
    mem_set(a, 0, sizeof *a);
    mem_copy(a->name, name, n);
    mem_copy(a->place, where, at + 1);
    if (!(a->metrics = font_room(size + 1))) { font_give_back(a); return no_room(); }
    e = load_part(a, "IntMetrics", 0, a->metrics, size);
    if (!e) e = read_metrics(a, size);
    if (!e) {
        if (file_size(a, "Outlines")) { a->outlines = 1; e = open_outlines(a); }
        else if (!open_bitmaps(a)) e = not_found(name);
    }
    if (e) {
        font_give_back(a->metrics);
        font_give_back(a);
        return e;
    }
    a->next = F->faces;
    F->faces = a;
    *found = a;
    return 0;
}
/* Faces that no handle stands for */
static void drop_faces(void)
{
    face **p, *a;
    for (p = &F->faces; (a = *p); ) {
        int i;
        for (i = 1; i < FONTS && !(F->fonts[i] && F->fonts[i]->face == a); i++) ;
        if (i < FONTS) { p = &a->next; continue; }
        *p = a->next;
        cache_forget(a);
        font_give_back(a->metrics);
        font_give_back(a);
    }
}
err find_font(u32 *r)
{
    const char *name = (const char *)r[1];
    int res_x = (int)r[4], res_y = (int)r[5], mode = res_x <= 0 && res_y <= 0;
    int i, spare = 0, old = 0;
    face *a = 0;
    font *f;
    err e;
    while (*name == ' ') name++;
    if (res_x <= 0) res_x = 180 >> VD_XEIG;
    if (res_y <= 0) res_y = 180 >> VD_YEIG;
    if ((int)r[2] <= 0 || (int)r[3] <= 0 || r[2] > 16 * 2000 || r[3] > 16 * 2000)
        return font_problem(0x20F, "This size of a font is not possible");
    if ((e = find_face(name, &a))) { drop_faces(); return e; }
    for (i = 1; i < FONTS; i++) {
        f = F->fonts[i];
        if (!f) { if (!spare) spare = i; continue; }
        if (f->face == a && f->size_x == (int)r[2] && f->size_y == (int)r[3]
            && f->res_x == res_x && f->res_y == res_y && f->from_mode == mode) goto found;
        if (!f->users && (!old || f->used < F->fonts[old]->used)) old = i;
    }
    i = spare ? spare : old;
    if (!i) return font_problem(0x205, "There are too many fonts in use");
    if (!(f = F->fonts[i])) {
        if (!(f = font_room(sizeof *f))) return no_room();
        F->fonts[i] = f;
    } else cache_forget(f);
    *f = (font){ .face = a, .size_x = r[2], .size_y = r[3], .res_x = res_x, .res_y = res_y, .from_mode = mode };
    choose(f);
    if (!spare) drop_faces();
found:
    f->users++;
    f->used = ++F->clock;
    F->now.handle = i;
    r[0] = i;
    r[4] = res_x;
    r[5] = res_y;
    return 0;
}
/* The font of a handle; one made for the screen follows its mode. */
font *font_of(u32 handle)
{
    font *f = handle < FONTS ? F->fonts[handle] : 0;
    if (!f || !f->users) return 0;
    if (f->from_mode && !VD_SPRITE
        && (f->res_x != 180 >> VD_XEIG || f->res_y != 180 >> VD_YEIG)) {
        cache_forget(f);
        f->res_x = 180 >> VD_XEIG;
        f->res_y = 180 >> VD_YEIG;
        choose(f);
    }
    return f;
}
/* The files or the numbers of Font_SetFontMax have changed. */
void settle(void)
{
    cache_forget(0);
    for (int i = 1; i < FONTS; i++) if (F->fonts[i]) choose(F->fonts[i]);
}
static err bad_handle(void)
{
    return font_problem(0x206, "Undefined font handle");
}

/* ---- measuring ---- */

static int entry_of(const face *a, int c)
{
    int i = a->map ? a->map[c] : c;
    return i < a->count ? i : 0;
}
static int across(const font *f, int c)         /* how far a character moves on */
{
    const face *a = f->face;
    return a->dx ? half(a->dx + 2 * entry_of(a, c)) * f->size_x / 16 : 0;
}
static int upwards(const font *f, int c)
{
    const face *a = f->face;
    return a->dy ? half(a->dy + 2 * entry_of(a, c)) * f->size_y / 16 : 0;
}
static int char_box(font *f, int c, int *b)
{
    const face *a = f->face;
    int i, px[4];
    if (a->box) {
        const u8 *s = a->box + 2 * entry_of(a, c);
        for (i = 0; i < 4; i++) b[i] = half(s + 2 * i * a->count) * (i & 1 ? f->size_y : f->size_x) / 16;
        return b[2] > b[0];
    }
    if (!glyph_box(f, c, px)) return 0;
    for (i = 0; i < 4; i++) b[i] = px[i] * 72000 / (i & 1 ? f->res_y : f->res_x);
    return 1;
}

/* Going through a string: what holds at s */
typedef struct {
    const u8 *s;
    int x, y;
    style style;
    font *font;
    int line_at, line_size;                     /* of the underline */
} walk;
enum { END, CHARACTER, CONTROL };

static int three(const u8 *s) { return s[0] | s[1] << 8 | (signed char)s[2] << 16; }

static err start_walk(walk *w, const u8 *s)
{
    *w = (walk){ s, 0, 0, F->now, font_of(F->now.handle), 0, 0 };
    return w->font ? 0 : bad_handle();
}
/* What is at w->s; goes past a control sequence, but not a character. */
static err look(walk *w, int *what)
{
    const u8 *s = w->s;
    int c = *s;
    *what = CONTROL;
    if (c >= ' ') { *what = CHARACTER; return 0; }
    switch (c) {
    case 0: case 10: case 13: *what = END; return 0;
    case 9: w->x += three(s + 1); w->s += 4; return 0;
    case 11: w->y += three(s + 1); w->s += 4; return 0;
    case 17:
        if (s[1] & 128) w->style.back = s[1] & 127; else w->style.fore = s[1];
        w->s += 2;
        return 0;
    case 18:
        w->style.back = s[1]; w->style.fore = s[2]; w->style.offset = (signed char)s[3];
        w->s += 4;
        return 0;
    case 21:
        for (s++; *s >= ' '; s++) ;
        w->s = *s ? s + 1 : s;
        return 0;
    case 25: w->line_at = (signed char)s[1]; w->line_size = s[2]; w->s += 3; return 0;
    case 26:
        w->style.handle = s[1];
        w->s += 2;
        return (w->font = font_of(s[1])) ? 0 : bad_handle();
    }
    return font_problem(0x209, "Illegal control character in a font string");
}
static void step(walk *w)
{
    int c = *w->s++;
    w->x += across(w->font, c);
    w->y += upwards(w->font, c);
}

static int beyond(int at, int limit) { return limit < 0 ? at < limit : at > limit; }

static err string_width(u32 *r)
{
    const u8 *start = (const u8 *)r[1];
    int split = r[4], what, count = 0, kept = 0;
    walk w, last;
    err e = start_walk(&w, start);
    if (e) return e;
    for (last = w;;) {
        walk before = w;
        if (w.s - start >= (int)r[5]) break;
        if ((e = look(&w, &what))) return e;
        if (what == END) break;
        if (what == CHARACTER) {
            if (split < 0 || *w.s == split) { last = w; kept = count; }
            step(&w);
            if (split < 0 || before.s[0] == split) count++;
        }
        if (beyond(w.x, r[2]) || beyond(w.y, r[3])) { w = last; count = kept; break; }
    }
    F->later = w.style;
    r[1] = (u32)w.s;
    r[2] = w.x;
    r[3] = w.y;
    r[4] = count;
    r[5] = w.s - start;
    return 0;
}
/* The place in the string nearest to x, y; more = added to each space */
static err find_caret(u32 *r, int more_x, int more_y)
{
    const u8 *start = (const u8 *)r[1];
    int x = r[2], y = r[3], what, count = 0, best_count = 0, near = 0x7FFFFFFF;
    walk w, best;
    err e = start_walk(&w, start);
    if (e) return e;
    for (best = w;;) {
        int d = (w.x > x ? w.x - x : x - w.x) + (w.y > y ? w.y - y : y - w.y);
        if (d < near) { near = d; best = w; best_count = count; }
        do e = look(&w, &what); while (!e && what == CONTROL);
        if (e) return e;
        if (what == END) break;
        if (*w.s == ' ') { w.x += more_x; w.y += more_y; }
        step(&w);
        count++;
    }
    F->later = best.style;
    r[1] = (u32)best.s;
    r[2] = best.x;
    r[3] = best.y;
    r[4] = best_count;
    r[5] = best.s - start;
    return 0;
}
static err string_box(u32 *r)
{
    int box[4] = { 0x7FFFFFFF, 0x7FFFFFFF, -0x7FFFFFFF, -0x7FFFFFFF }, b[4], what;
    walk w;
    err e = start_walk(&w, (const u8 *)r[1]);
    if (e) return e;
    for (;;) {
        if ((e = look(&w, &what))) return e;
        if (what == END) break;
        if (what != CHARACTER) continue;
        if (char_box(w.font, *w.s, b)) {
            if (b[0] + w.x < box[0]) box[0] = b[0] + w.x;
            if (b[1] + w.y < box[1]) box[1] = b[1] + w.y;
            if (b[2] + w.x > box[2]) box[2] = b[2] + w.x;
            if (b[3] + w.y > box[3]) box[3] = b[3] + w.y;
        }
        step(&w);
    }
    if (box[0] > box[2]) mem_set(box, 0, sizeof box);
    F->later = w.style;
    mem_copy(r + 1, box, sizeof box);
    return 0;
}

/* ---- colours ---- */

/* The pixel of the 256 nearest to &BBGGRR00.  Each of the four tints has four
 * steps of red, green and blue, which are looked at one by one. */
static int nearest(u32 c)
{
    static const u8 bits[3][4] = { { 0, 4, 16, 20 }, { 0, 32, 64, 96 }, { 0, 8, 128, 136 } };
    static const u8 weight[3] = { 3, 6, 1 };
    int best = 0x7FFFFFFF, found = 0;
    for (int tint = 0; tint < 4; tint++) {
        int all = 0, pixel = tint;
        for (int i = 0; i < 3; i++) {
            int v = c >> (8 + 8 * i) & 0xFF, near = 0x7FFFFFFF, step = 0;
            for (int k = 0; k < 4; k++) {
                int d = (4 * k + tint) * 17 - v;
                if (d * d < near) { near = d * d; step = k; }
            }
            all += weight[i] * near;
            pixel |= bits[i][step];
        }
        if (all < best) { best = all; found = pixel; }
    }
    return found;
}
static void set_thresholds(int offset)
{
    int n = (offset < 0 ? -offset : offset) & 15, i;
    F->shades = n;
    mem_set(F->threshold, 16, 16);
    if (n == 15) n = 14;
    for (i = 0; i <= n; i++) F->threshold[i] = 16 * (i + 1) / (n + 2);
}
static int pixel_of(int colour)
{
    int bits = 1 << VD_BPC;
    if (bits == 8) return F->pseudo[colour & 15];
    return colour & (bits > 4 ? 15 : (1 << bits) - 1);
}
static void make_shades(const style *c, shades *s)
{
    int n = c->offset < 0 ? -c->offset : c->offset, i, k;
    if (n != F->shades) set_thresholds(n);
    if (n > 14) n = 14;
    for (i = 0; i < 16; i++) {
        for (k = 0; k <= n && F->threshold[k] <= i; k++) ;
        s->value[i] = k ? pixel_of(c->fore + (c->offset < 0 ? 1 - k : k - 1)) : -1;
    }
}
static err set_palette(const u32 *r)
{
    int n = (int)r[3] < 0 ? -(int)r[3] : (int)r[3], i, j, all = VD_BPC == 3;
    if (n > 14) n = 14;
    for (i = 0; i <= n + 1; i++) {
        int number = i ? (int)r[2] + ((int)r[3] < 0 ? 1 - i : i - 1) : (int)r[1];
        u32 c = 0;
        for (j = 8; j < 32; j += 8) {
            int a = r[4] >> j & 0xFF, b = r[5] >> j & 0xFF;
            c |= (u32)(a + (b - a) * i / (n + 1)) << j;
        }
        if (all) {
            if (i) F->pseudo[number & 15] = nearest(c);
        } else {
            u8 v[6] = { 19, number, 16, c >> 8, c >> 16, c >> 24 };
            os(OS_WriteN, (u32)v, 6, 0, 0);
        }
    }
    return 0;
}

/* ---- painting ---- */

/* Graphics point n back, in pixels: 0 is the last */
#define POINT_X(n) ((int)VD(0x60 + 8 * (n)))
#define POINT_Y(n) ((int)VD(0x64 + 8 * (n)))

/* Millipoints from the origin -> pixels from the corner of the screen */
static int pixel_x(int x)
{
    int size = F->scale_x << VD_XEIG;
    return divided(x + (int)VD_ORGX * F->scale_x + size / 2, size);
}
/* The same for a character, in quarters of a pixel, if there is one for each */
static int quarter(int at, int origin, int scale, int eig, int quarters)
{
    int size = scale << eig;
    at += origin * scale;
    return quarters ? divided(at * 4 + size / 2, size) : 4 * divided(at + size / 2, size);
}
static int pixel_y(int y)
{
    int size = F->scale_y << VD_YEIG;
    return divided(y + (int)VD_ORGY * F->scale_y + size / 2, size);
}
static err paint(const u32 *r)
{
    int flags = r[2], x = r[3], y = r[4], what, more = 0, rest = 0, moved = 0;
    walk w;
    shades s;
    err e = start_walk(&w, (const u8 *)r[1]);
    if (e) return e;
    if (flags & EXTERNAL) { x *= F->scale_x; y *= F->scale_y; }
    if (flags & 1) {                            /* up to the graphics cursor */
        int spaces = 0, room = (int)VD(0x78) * F->scale_x - x;
        for (;;) {
            if ((e = look(&w, &what))) return e;
            if (what == END) break;
            if (what == CHARACTER) { spaces += *w.s == ' '; step(&w); }
        }
        if (spaces) { more = divided(room - w.x, spaces); rest = room - w.x - more * spaces; }
        start_walk(&w, (const u8 *)r[1]);
    }
    k_hide_cursor();
    if (flags & 2)
        block(POINT_X(2), POINT_Y(2), POINT_X(1) - 1, POINT_Y(1) - 1, pixel_of(w.style.back), 0);
    make_shades(&w.style, &s);
    for (;;) {
        int c, from, across_4, up_4;
        if ((e = look(&w, &what)) || what == END) break;
        if (what == CONTROL) { make_shades(&w.style, &s); continue; }
        c = *w.s;
        from = w.x + moved;
        across_4 = quarter(x + from, VD_ORGX, F->scale_x, VD_XEIG, w.font->sub_x);
        up_4 = quarter(y + w.y, VD_ORGY, F->scale_y, VD_YEIG, w.font->sub_y);
        if ((e = draw_glyph(w.font, c | (across_4 & 3) << 8 | (up_4 & 3) << 10, across_4 >> 2, up_4 >> 2, &s))) break;
        step(&w);
        if (c == ' ') { moved += more + (rest > 0); rest--; }
        if (w.line_size) {
            int high = pixel_y(y + w.y + (w.line_at * w.font->size_y * 125 >> 9));
            int thick = w.line_size * w.font->size_y * w.font->res_y / (256 * 1152);
            if (thick < 1) thick = 1;
            block(pixel_x(x + from), high - thick, pixel_x(x + w.x + moved) - 1, high - 1, s.value[15], 0);
        }
    }
    F->now = F->later = w.style;
    return e;
}
static err caret(const u32 *r)
{
    int x = r[3], y = r[4], high = (int)r[1] >> VD_YEIG, side = 4 >> VD_XEIG;
    if (r[2] & EXTERNAL) { x *= F->scale_x; y *= F->scale_y; }
    x = pixel_x(x); y = pixel_y(y);
    if (high < 3) high = 3;
    if (side < 1) side = 1;
    k_hide_cursor();
    block(x, y + 1, x, y + high - 2, r[0], 1);  /* a line with a foot and a head */
    block(x - side, y, x + side, y, r[0], 1);
    block(x - side, y + high - 1, x + side, y + high - 1, r[0], 1);
    return 0;
}

/* ---- the list of fonts ---- */

static void clear_list(void)
{
    struct listed *l;
    while ((l = F->list)) { F->list = l->next; font_give_back(l); }
}
/* Adds what is in the directory path[0..at], its dot included; the name of a
 * font starts at path[name]. */
static err add_fonts(char *path, u32 at, u32 name, int depth)
{
    char leaf[16];
    u32 r[11], next = 0;
    int found = 0;
    err e;
    while (next != ~0u) {
        struct { u32 load, exec, length, attributes, type; char name[24]; } info;
        path[at - 1] = path[at - 1] == '.' ? 0 : path[at - 1];
        path[at] = 0;
        r[0] = 10; r[1] = (u32)path; r[2] = (u32)&info; r[3] = 1;
        r[4] = next; r[5] = sizeof info; r[6] = 0;
        e = swi(OS_GBPB, r);
        if (!path[at - 1]) path[at - 1] = '.';
        if (e) return e;
        next = r[4];
        if (!r[3]) continue;
        info.name[10] = 0;
        mem_copy(leaf, info.name, 11);
        if (info.type == 1 && !found && at > name && same_name(leaf, "IntMetrics")) {
            struct listed *l = font_room(sizeof *l), **p;
            u32 n = at - 1 - name;
            if (!l) return no_room();
            if (n >= NAME) n = NAME - 1;
            mem_set(l, 0, sizeof *l);
            mem_copy(l->name, path + name, n);
            for (p = &F->list; *p; p = &(*p)->next)
                if (same_name((*p)->name, l->name)) break;
            if (*p) font_give_back(l); else *p = l;
            found = 1;
        } else if (info.type == 2 && depth < 5 && at + 12 < PATH - 16) {
            u32 n = str_len(leaf);
            mem_copy(path + at, leaf, n);
            path[at + n] = '.';
            if ((e = add_fonts(path, at + n + 1, name, depth + 1))) return e;
        }
    }
    return 0;
}
static err make_list(const char *path)
{
    char where[PATH];
    clear_list();
    while ((path = place(path, where))) {
        u32 n = str_len(where);
        err e = add_fonts(where, n, n, 0);
        /* A place that is not there has no fonts. */
        if (e && e->number != 0xD6 && e->number != 0x108D6) return e;
    }
    return 0;
}
static err list_fonts(u32 *r)
{
    struct listed *l;
    u32 n = r[2];
    char *to = (char *)r[1];
    if (n > 0xFFFF) return font_problem(0x210, "This use of Font_ListFonts is not possible");
    if (!n) {
        char path[PATH];
        err e;
        font_path(path);
        if ((e = make_list((int)r[3] > 0 ? (const char *)r[3] : path))) return e;
    }
    for (l = F->list; l && n; n--) l = l->next;
    if (!l) { r[2] = ~0u; clear_list(); return 0; }
    n = str_len(l->name);
    mem_copy(to, l->name, n);
    to[n] = 13;
    r[2]++;
    return 0;
}

/* ---- the start, SWIs and commands ---- */

static int start(void);
void font_reset(void) { F = 0; }

/* The size of the cache.  It is a limit: the memory is in the module area. */
u32 font_cache(int more)
{
    u32 size;
    if (more && !F) start();
    if (!F) {
        size = BYTE(0xD00 + 134) * 4096;
        return size < LEAST_CACHE ? LEAST_CACHE : size;
    }
    size = more < 0 && (u32)-more > F->cache_size ? 0 : F->cache_size + more;
    if (size > MOST_CACHE) size = MOST_CACHE;
    F->cache_size = size;
    while (F->cache_used > size && cache_drop()) ;
    return size;
}

static int start(void)
{
    F = claim(sizeof *F);
    if (!F) return 0;
    mem_set(F, 0, sizeof *F);
    F->cache_size = BYTE(0xD00 + 134) * 4096;       /* *Configure FontSize */
    if (F->cache_size < LEAST_CACHE) F->cache_size = LEAST_CACHE;
    F->scale_x = F->scale_y = SCALE;
    F->now = F->later = (style){ 0, 0, 1, 0 };
    set_thresholds(0);
    for (int i = 0; i < 16; i++) {              /* white to black */
        u32 v = 255 - 17 * i;
        F->pseudo[i] = nearest(v << 8 | v << 16 | v << 24);
    }
    F->most[0] = BYTE(0xD00 + 197) * 4096;      /* FontMax, FontMax1 to 5 */
    for (int i = 1; i < 6; i++) F->most[i] = BYTE(0xD00 + 197 + i) * 72 * 16;
    for (int i = 2; i < 4; i++) if (!F->most[i]) F->most[i] = ~0u >> 1;     /* 0: no limit */
    return 1;
}
err font_swi(u32 *r, u32 number)
{
    font *f;
    int b[4], i;
    if (!F && !start()) return no_room();
    switch (number) {
    case 0x00: r[0] = 200; r[3] = F->cache_used;
        r[2] = F->cache_size > r[3] ? F->cache_size : r[3];
        return 0;
    case 0x01: return find_font(r);
    case 0x02:
        if (!font_of(r[0])) return bad_handle();
        F->fonts[r[0]]->users--;
        return 0;
    case 0x03:                                  /* Font_ReadDefn */
        if (!(f = font_of(r[0]))) return bad_handle();
        i = str_len(f->face->name);
        mem_copy((char *)r[1], f->face->name, i);
        ((char *)r[1])[i] = 13;
        r[2] = f->size_x; r[3] = f->size_y; r[4] = f->res_x; r[5] = f->res_y;
        r[6] = F->clock - f->used; r[7] = f->users;
        return 0;
    case 0x04:                                  /* Font_ReadInfo */
        if (!(f = font_of(r[0]))) return bad_handle();
        font_box(f, b);
        for (i = 0; i < 4; i++) r[1 + i] = b[i] * 180 / (i & 1 ? f->res_y : f->res_x);
        return 0;
    case 0x05: return string_width(r);
    case 0x06: return paint(r);
    case 0x07: return caret(r);
    case 0x08: r[1] = divided(r[1], F->scale_x); r[2] = divided(r[2], F->scale_y); return 0;
    case 0x09: r[1] *= F->scale_x; r[2] *= F->scale_y; return 0;
    case 0x0A:
        if (!font_of(r[0])) return bad_handle();
        F->now.handle = r[0];
        return 0;
    case 0x0B: case 0x0C: mem_copy(r, number == 0x0B ? &F->now : &F->later, sizeof F->now); return 0;
    case 0x0D: return find_caret(r, 0, 0);
    case 0x0E:                                  /* Font_CharBBox */
        if (!(f = font_of(r[0]))) return bad_handle();
        mem_set(b, 0, sizeof b);
        if (r[2] & EXTERNAL) {
            glyph_box(f, r[1] & 0xFF, b);
            for (i = 0; i < 4; i++) b[i] = b[i] * 180 / (i & 1 ? f->res_y : f->res_x);
        } else char_box(f, r[1] & 0xFF, b);
        mem_copy(r + 1, b, sizeof b);
        return 0;
    case 0x0F: r[1] = F->scale_x; r[2] = F->scale_y; return 0;
    case 0x10:
        if ((int)r[1] > 0) F->scale_x = r[1];
        if ((int)r[2] > 0) F->scale_y = r[2];
        return 0;
    case 0x11: return list_fonts(r);
    case 0x12:                                  /* Font_SetFontColours */
        if (r[0]) {
            if (!font_of(r[0])) return bad_handle();
            F->now.handle = r[0];
        }
        if ((int)r[3] < -14 || (int)r[3] > 14)
            return font_problem(0x211, "The offset of font colours must be from -14 to 14");
        F->now.back = r[1]; F->now.fore = r[2]; F->now.offset = r[3];
        return 0;
    case 0x13: return set_palette(r);
    case 0x14: {                                /* Font_ReadThresholds */
        u8 *to = (u8 *)r[1];
        *to++ = F->shades;
        for (i = 0; i < 15 && F->threshold[i] < 16; i++) *to++ = F->threshold[i];
        *to = 0xFF;
        return 0;
    }
    case 0x15: {
        const u8 *from = (const u8 *)r[1];
        F->shades = *from++ & 15;
        mem_set(F->threshold, 16, 16);
        for (i = 0; i < 15 && *from < 16; i++) F->threshold[i] = *from++;
        return 0;
    }
    case 0x16: return find_caret(r, r[4], r[5]);
    case 0x17: return string_box(r);
    case 0x18: {                                /* Font_ReadColourTable */
        shades s;
        make_shades(&F->now, &s);
        for (i = 0; i < 16; i++) ((u8 *)r[1])[i] = s.value[i] < 0 ? pixel_of(F->now.back) : s.value[i];
        return 0;
    }
    case 0x19: return make_bitmap(r);
    case 0x1A: settle(); return 0;              /* read again when needed */
    case 0x1B:
        for (i = 0; i < 8; i++) if (r[i] != ~0u) F->most[i] = r[i];
        settle();
        return 0;
    case 0x1C: mem_copy(r, F->most, sizeof F->most); return 0;
    case 0x1D:                                  /* Font_ReadFontPrefix */
        if (!(f = font_of(r[0]))) return bad_handle();
        i = str_len(f->face->place);
        if ((int)r[2] <= i) return font_problem(0x1E4, "Buffer overflow");
        mem_copy((char *)r[1], f->face->place, i + 1);
        r[1] += i;
        r[2] -= i;
        return 0;
    }
    return font_problem(0x1E6, "Unknown font manager call");
}

static void text(const char *s) { os(OS_Write0, (u32)s, 0, 0, 0); }
static void new_line(void) { os(OS_NewLine, 0, 0, 0, 0); }
static void put_number(u32 v)
{
    char d[12];
    int i = 11;
    d[i] = 0;
    do d[--i] = '0' + v % 10; while (v /= 10);
    text(d + i);
}
static void put_size(int v)                     /* in 1/16 point */
{
    put_number(v >> 4);
    if (v & 15) { os(OS_WriteC, '.', 0, 0, 0); put_number((v & 15) * 10 / 16); }
}
err font_cat_command(const char *s, u32 given)
{
    char path[PATH];
    u32 n = 0;
    err e;
    if (!F && !start()) return no_room();
    font_path(path);
    if (given) {
        for (; (u8)s[n] > ' ' && n < PATH - 1; n++) path[n] = s[n];
        path[n] = 0;
    }
    if ((e = make_list(path))) return e;
    if (!F->list) text("No fonts found\n\r");
    for (struct listed *l = F->list; l; l = l->next) { text(l->name); new_line(); }
    clear_list();
    return 0;
}
err font_list_command(void)
{
    int any = 0;
    if (!F && !start()) return no_room();
    for (int i = 1; i < FONTS; i++) {
        const font *f = F->fonts[i];
        if (!f) continue;
        if (!any++) text("No. Name                                    Used by  Dots/inch  Size\n\r");
        if (i < 10) text(" ");
        put_number(i);
        text(i < 100 ? "  " : " ");
        text(f->face->name);
        for (u32 n = str_len(f->face->name); n < NAME; n++) text(" ");
        put_number(f->users);
        text(f->users < 10 ? "        " : "       ");
        put_number(f->res_x); text(" x "); put_number(f->res_y);
        text(f->res_x < 100 ? "    " : "  ");
        put_size(f->size_x);
        if (f->size_y != f->size_x) { text(" x "); put_size(f->size_y); }
        text(" point");
        new_line();
    }
    text("Font cache: ");
    put_number((F->cache_used + 1023) >> 10);
    text(" Kbytes used of ");
    put_number(F->cache_size >> 10);
    text(" Kbytes\n\r");
    return 0;
}
