/* SPDX-License-Identifier: Apache-2.0
 * wimpwin.c - windows: where they are, what of them can be seen, and drawing
 * what is spoilt.
 */
#include "wimp.h"

/* ---- boxes and regions ---- */

int empty(const box *b)
{
    return b->x0 >= b->x1 || b->y0 >= b->y1;
}
box both(box a, box b)
{
    if (b.x0 > a.x0) a.x0 = b.x0;
    if (b.y0 > a.y0) a.y0 = b.y0;
    if (b.x1 < a.x1) a.x1 = b.x1;
    if (b.y1 < a.y1) a.y1 = b.y1;
    return a;
}
static box moved(box b, int dx, int dy)
{
    b.x0 += dx; b.x1 += dx; b.y0 += dy; b.y1 += dy;
    return b;
}
static void put(region *r, int x0, int y0, int x1, int y1)
{
    if (x0 < x1 && y0 < y1 && r->n < MAX_BOXES) r->b[r->n++] = (box){ x0, y0, x1, y1 };
}
void subtract(region *r, box b)
{
    int i, n = r->n, kept = 0;
    if (empty(&b)) return;
    for (i = 0; i < n; i++) {
        box a = r->b[i], c = both(a, b);
        if (empty(&c)) { r->b[kept++] = a; continue; }
        r->b[i].x1 = r->b[i].x0;                /* it goes; the rest of it: */
        put(r, a.x0, c.y1, a.x1, a.y1);
        put(r, a.x0, a.y0, a.x1, c.y0);
        put(r, a.x0, c.y0, c.x0, c.y1);
        put(r, c.x1, c.y0, a.x1, c.y1);
    }
    for (; i < r->n; i++) r->b[kept++] = r->b[i];
    r->n = kept;
}
void keep_in(region *r, box b)
{
    int i, n = 0;
    for (i = 0; i < r->n; i++) {
        box a = both(r->b[i], b);
        if (!empty(&a)) r->b[n++] = a;
    }
    r->n = n;
}
void add_box(region *r, box b)
{
    if (empty(&b)) return;
    if (r->n > MAX_BOXES - 16) {                /* one that holds all of them */
        box a = r->b[0];
        for (int i = 1; i < r->n; i++) {
            box c = r->b[i];
            if (c.x0 < a.x0) a.x0 = c.x0;
            if (c.y0 < a.y0) a.y0 = c.y0;
            if (c.x1 > a.x1) a.x1 = c.x1;
            if (c.y1 > a.y1) a.y1 = c.y1;
        }
        r->b[0] = a;
        r->n = 1;
    }
    subtract(r, b);
    put(r, b.x0, b.y0, b.x1, b.y1);
}
/* What is in a but not in b becomes spoilt.  Uses W->list. */
static void spoil_rest(const region *a, const region *b)
{
    region *t = &W->list;
    for (int i = 0; i < a->n; i++) {
        t->n = 1;
        t->b[0] = a->b[i];
        for (int j = 0; j < b->n; j++) subtract(t, b->b[j]);
        for (int j = 0; j < t->n; j++) add_box(&W->dirty, t->b[j]);
    }
}

box screen_box(void)
{
    return (box){ 0, 0, W->width, W->height };
}

/* ---- the parts of a window ---- */

box outline(const window *w)
{
    box b = w->vis;
    b.x0 -= W->dx;
    b.y0 -= w->flags & W_HBAR ? BAR : W->dy;
    b.x1 += w->flags & W_VBAR ? BAR : W->dx;
    b.y1 += w->flags & W_TITLE ? BAR : W->dy;
    return b;
}
/* They share their lines with those next to them. */
box part_box(const window *w, int part)
{
    box o = outline(w), v = w->vis, b = { 0, 0, 0, 0 };
    int dx = W->dx, dy = W->dy;
    u32 f = w->flags, needs = 0;
    switch (part) {
    case P_WORK: return v;
    case P_BACK: case P_CLOSE: case P_TITLE: case P_TOGGLE:
        b = (box){ o.x0, v.y1, o.x1, o.y1 };
        needs = W_TITLE;
        if (part == P_BACK) { b.x1 = b.x0 + BAR; needs |= W_BACK; break; }
        if (f & W_BACK) b.x0 += BAR - dx;
        if (part == P_CLOSE) { b.x1 = b.x0 + BAR; needs |= W_CLOSE; break; }
        if (f & W_CLOSE) b.x0 += BAR - dx;
        if (part == P_TOGGLE) { b.x0 = b.x1 - BAR; needs |= W_TOGGLE; break; }
        if (f & W_TOGGLE) b.x1 -= BAR - dx;
        break;
    case P_UP: case P_VBAR: case P_DOWN:
        b = (box){ v.x1, v.y0 - dy, o.x1, v.y1 + dy };
        needs = W_VBAR;
        if (!(f & W_HBAR) && (f & W_SIZE)) b.y0 += BAR;
        if (part == P_UP) b.y0 = b.y1 - BAR;
        else if (part == P_DOWN) b.y1 = b.y0 + BAR;
        else { b.y0 += BAR - dy; b.y1 -= BAR - dy; }
        break;
    case P_SIZE:
        needs = W_SIZE;
        if (!(f & (W_VBAR | W_HBAR))) return b;
        b = (box){ o.x1 - BAR, o.y0, o.x1, o.y0 + BAR };
        break;
    case P_LEFT: case P_HBAR: case P_RIGHT:
        b = (box){ o.x0, o.y0, v.x1 + dx, v.y0 };
        needs = W_HBAR;
        if (!(f & W_VBAR) && (f & W_SIZE)) b.x1 -= BAR;
        if (part == P_LEFT) b.x1 = b.x0 + BAR;
        else if (part == P_RIGHT) b.x0 = b.x1 - BAR;
        else { b.x0 += BAR - dx; b.x1 -= BAR - dx; }
        break;
    default:
        return b;
    }
    if ((f & needs) != needs) b.x1 = b.x0;
    return b;
}
static int inside(const box *b, int x, int y)
{
    return x >= b->x0 && x < b->x1 && y >= b->y0 && y < b->y1;
}
int part_at(const window *w, int x, int y)
{
    for (int part = P_WORK; part > P_CORNER; part--) {
        box b = part_box(w, part);
        if (inside(&b, x, y)) return part;
    }
    return P_CORNER;
}
int icon_at(const window *w, int x, int y)
{
    x -= w->vis.x0 - w->sx;
    y -= w->vis.y1 - w->sy;
    for (int i = w->icons - 1; i >= 0; i--)
        if (!(w->icon[i].flags & I_DELETED) && inside(&w->icon[i].b, x, y)) return i;
    return -1;
}
window *window_at(int x, int y)
{
    window *w;
    for (w = W->top; w; w = w->next) {
        box o = outline(w);
        if (inside(&o, x, y)) return w;
    }
    return 0;
}

window *find_window(u32 handle)
{
    window *w;
    if (handle == ~1u) return W->bar;
    for (w = W->all_windows; w; w = w->all)
        if ((u32)w == handle && !w->menu) return w;
    return 0;
}
u32 handle_of(const window *w)
{
    return w == W->bar ? ~1u : (u32)w;
}

/* What of an open window is not behind others. */
void visible(const window *w, region *r)
{
    const window *v;
    box o = outline(w), s = both(o, screen_box());
    r->n = 0;
    if (!(w->flags & W_OPEN) || empty(&s)) return;
    r->n = 1;
    r->b[0] = s;
    for (v = W->top; v && v != w; v = v->next) subtract(r, outline(v));
}

/* ---- what has to be drawn again ---- */

/* Box b of the screen, where it is window w or, if w is 0, whatever it is. */
void spoil(const window *w, box b)
{
    if (!w) { add_box(&W->dirty, both(b, screen_box())); return; }
    visible(w, &W->other);
    keep_in(&W->other, b);
    for (int i = 0; i < W->other.n; i++) add_box(&W->dirty, W->other.b[i]);
}
void spoil_work(const window *w, box b)
{
    spoil(w, both(moved(b, w->vis.x0 - w->sx, w->vis.y1 - w->sy), w->vis));
}
void spoil_part(const window *w, int part)
{
    box b = part_box(w, part);
    if (!empty(&b)) spoil(w, b);
}

void set_clip(box b)
{
    u8 v[9];
    int x1 = b.x1 - W->dx, y1 = b.y1 - W->dy;
    v[0] = 24;
    v[1] = b.x0; v[2] = b.x0 >> 8; v[3] = b.y0; v[4] = b.y0 >> 8;
    v[5] = x1; v[6] = x1 >> 8; v[7] = y1; v[8] = y1 >> 8;
    os(OS_WriteN, (u32)v, 9, 0, 0);
    W->clip = b;
}
void whole_screen(void)
{
    static const u8 v[5] = { 29, 0, 0, 0, 0 };
    os(OS_WriteN, (u32)v, 5, 0, 0);
    set_clip(screen_box());
}

/* ---- the caret ---- */

static box caret_box(void)
{
    const window *w = W->caret;
    int h = W->caret_height & 0xFFFF, y = W->caret_y;
    if (!w || (W->caret_height & 1 << 25) || !(w->flags & W_OPEN)) return (box){ 0, 0, 0, 0 };
    return moved((box){ W->caret_x - 2 * W->dx, y, W->caret_x + 3 * W->dx, y + h },
                 w->vis.x0 - w->sx, w->vis.y1 - w->sy);
}
/* Inverts it inside the clip, which is set. */
static void invert_caret(void)
{
    box b = caret_box(), c = both(b, W->clip);
    if (empty(&c)) return;
    os(0x100 + 18, 0, 0, 0, 0);                 /* GCOL 3, colour */
    os(OS_WriteC, 3, 0, 0, 0);
    os(OS_WriteC, W->colours > 16 ? 0x33 : W->colours == 16 ? 11 : 1, 0, 0, 0);
    fill((box){ b.x0 + 2 * W->dx, b.y0 + W->dy, b.x1 - 2 * W->dx, b.y1 - W->dy }, ~0u);
    fill((box){ b.x0, b.y0, b.x1, b.y0 + W->dy }, ~0u);
    fill((box){ b.x0, b.y1 - W->dy, b.x1, b.y1 }, ~0u);
}
/* Inverts it where it can be seen and nothing is spoilt. */
void caret_moved(void)
{
    region *r = &W->other;
    int i;
    if (!W->caret || !(W->caret->flags & W_OPEN)) return;
    visible(W->caret, r);
    keep_in(r, both(W->caret->vis, caret_box()));
    for (i = 0; i < W->dirty.n; i++) subtract(r, W->dirty.b[i]);
    for (i = 0; i < r->n; i++) {
        set_clip(r->b[i]);
        invert_caret();
    }
    if (r->n) whole_screen();
}

/* ---- drawing ---- */

static void draw_work(window *w, box b)
{
    int ox = w->vis.x0 - w->sx, oy = w->vis.y1 - w->sy, i;
    set_clip(b);
    if (w->colour[3] != 255) fill(b, w->colour[3] & 15);
    if (w->menu) draw_menu(w->menu - 1, b);
    for (i = 0; i < w->icons; i++) {
        const icon *ic = &w->icon[i];
        box c = both(moved(ic->b, ox, oy), b);
        if ((ic->flags & I_DELETED) || empty(&c)) continue;
        if (w == W->bar) use_task(w->icon_owner[i]);
        draw_icon(w, ic, ox, oy, b);
    }
}

/* Draws what the window manager can draw itself.  Gives a window whose task
 * has to do the rest, or 0. */
window *redraw_step(void)
{
    window *w, *asks = 0;
    region *r = &W->work, *d = &W->dirty;
    int i, j;
    if (!d->n) return 0;
    show_drag(0);
    for (w = W->top; w && d->n; w = w->next) {
        region *l = &W->list;
        visible(w, r);
        l->n = 0;
        for (i = 0; i < r->n; i++)
            for (j = 0; j < d->n && l->n < MAX_BOXES; j++) {
                box b = both(r->b[i], d->b[j]);
                if (!empty(&b)) l->b[l->n++] = b;
            }
        if (!l->n) continue;
        use_task(w->owner);
        for (i = 0; i < l->n; i++) {
            box b = l->b[i], v = both(b, w->vis);
            if (v.x0 != b.x0 || v.x1 != b.x1 || v.y0 != b.y0 || v.y1 != b.y1) {
                set_clip(b);
                draw_border(w);
            }
            if (!empty(&v) && ((w->flags & W_AUTO) || w->menu)) {
                draw_work(w, v);
                if (w == W->caret) invert_caret();
            }
        }
        r->n = 0;
        for (i = 0; i < l->n; i++) r->b[r->n++] = l->b[i];
        if (!((w->flags & W_AUTO) || w->menu)) {
            subtract(r, w->vis);
            keep_in(l, w->vis);
            if (l->n && !asks && w->owner->waiting && !(w->owner->mask & 2)) asks = w;
        }
        for (i = 0; i < r->n; i++) subtract(d, r->b[i]);
    }
    *r = *d;                                    /* the background */
    for (w = W->top; w; w = w->next) subtract(r, outline(w));
    for (i = 0; i < r->n; i++) {
        set_clip(r->b[i]);
        fill(r->b[i], 4);
        subtract(d, r->b[i]);
    }
    whole_screen();
    return asks;
}

/* The next box for a task that draws; 0 if there are no more. */
int next_rectangle(u32 *b)
{
    window *w = W->drawing;
    box c;
    if (!w) return 0;
    if (W->next_box && w == W->caret) invert_caret();
    if (W->next_box >= W->list.n) {
        W->drawing = 0;
        whole_screen();
        return 0;
    }
    c = W->list.b[W->next_box++];
    if (W->update) {
        set_clip(c);
        if (w == W->caret) invert_caret();
    } else
        draw_work(w, c);
    b[0] = handle_of(w);
    mem_copy(b + 1, &w->vis, 24);
    mem_copy(b + 7, &c, 16);
    return 1;
}
/* A task that stopped drawing before the end. */
void finish_redraw(void)
{
    if (!W->drawing) return;
    if (W->next_box && W->drawing == W->caret) invert_caret();
    if (!W->update)
        for (; W->next_box < W->list.n; W->next_box++) add_box(&W->dirty, W->list.b[W->next_box]);
    W->drawing = 0;
    whole_screen();
}

/* ---- opening and closing ---- */

/* Fills box to with what is dx, dy to the left and below of it. */
void copy_box(box to, int dx, int dy)
{
    os(OS_Plot, 4, to.x0 - dx, to.y0 - dy, 0);
    os(OS_Plot, 4, to.x1 - W->dx - dx, to.y1 - W->dy - dy, 0);
    os(OS_Plot, 190, to.x0, to.y0, 0);
}
/* The same for a part of a window, as far as it can be seen. */
void move_part(window *w, box to, int dx, int dy)
{
    region *r = &W->work, *l = &W->list;
    int i, best = -1, size = 0;
    if (!(w->flags & W_OPEN)) return;
    finish_redraw();
    show_drag(0);
    visible(w, r);
    keep_in(r, w->vis);
    l->n = 0;
    for (i = 0; i < r->n; i++)
        for (int j = 0; j < r->n; j++) {
            box c = both(moved(r->b[j], dx, dy), both(r->b[i], to));
            if (!empty(&c) && l->n < MAX_BOXES) l->b[l->n++] = c;
        }
    for (i = 0; i < W->dirty.n; i++) subtract(l, moved(W->dirty.b[i], dx, dy));
    for (i = 0; i < l->n; i++) {
        int n = ((l->b[i].x1 - l->b[i].x0) >> 1) * ((l->b[i].y1 - l->b[i].y0) >> 2);
        if (n > size) { size = n; best = i; }
    }
    if (W->caret == w) caret_moved();
    keep_in(r, to);
    if (best >= 0) {
        box b = l->b[best];
        whole_screen();
        copy_box(b, dx, dy);
        subtract(r, b);
    }
    for (i = 0; i < r->n; i++) add_box(&W->dirty, r->b[i]);
    if (W->caret == w) caret_moved();
}

static int limit(int v, int low, int high)
{
    return v > high ? high : v < low ? low : v;
}
/* Makes the visible area and scroll offsets of w possible ones. */
static void fit(window *w)
{
    box *v = &w->vis;
    int width = v->x1 - v->x0, height = v->y1 - v->y0;
    box *e = &w->extent;
    int ax = ~(W->dx - 1), ay = ~(W->dy - 1);
    int bx = w->flags & W_VBAR ? BAR : W->dx, by = w->flags & W_HBAR ? BAR : W->dy;
    int top = w->flags & W_TITLE ? BAR : W->dy;
    int wide = e->x1 - e->x0, high = e->y1 - e->y0;
    if (!(w->flags & W_FREE)) {
        if (wide > W->width - bx - W->dx) wide = W->width - bx - W->dx;
        if (high > W->height - by - top) high = W->height - by - top;
    }
    width = limit(width, w->min_w < wide ? w->min_w : wide, wide) & ax;
    height = limit(height, w->min_h < high ? w->min_h : high, high) & ay;
    v->x0 &= ax;
    v->y1 &= ay;
    if (!(w->flags & W_FREE)) {
        v->x0 = limit(v->x0, W->dx, W->width - bx - width);
        v->y1 = limit(v->y1, by + height, W->height - top);
    }
    v->x1 = v->x0 + width;
    v->y0 = v->y1 - height;
    w->sx = limit(w->sx & ax, e->x0, e->x1 - width);
    w->sy = limit(w->sy & ay, e->y0 + height, e->y1);
}

static void take_out(window *w)
{
    window **p;
    for (p = &W->top; *p && *p != w; p = &(*p)->next) ;
    if (*p) *p = w->next;
}

void open_window(window *w, box vis, int sx, int sy, u32 behind)
{
    region *a = &W->work, *b = &W->other, *l = &W->list;
    window old = *w, *v, **p;
    int was = w->flags & W_OPEN, i;
    finish_redraw();
    show_drag(0);
    if (w == W->caret) caret_moved();
    a->n = 0;
    if (was) visible(w, a);
    w->vis = vis;
    w->sx = sx;
    w->sy = sy;
    fit(w);
    /* Its place: ~0 at the top, ~1 at the bottom, or behind a window. */
    if (!was || behind != (u32)w) {
        window *above = behind == ~0u || behind == ~1u ? 0 : find_window(behind);
        if (was && above == w) above = 0;
        if (!(was && behind == ~2u)) {
            if (was) take_out(w);
            p = &W->top;
            if (behind == ~1u) while (*p) p = &(*p)->next;
            else if (above && (above->flags & W_OPEN)) {
                for (v = W->top; v && v != above; v = v->next) ;
                if (v) p = &v->next;
            } else if (!w->menu)                /* menus stay in front */
                while (*p && (*p)->menu) p = &(*p)->next;
            /* only backdrops go below a backdrop */
            if (!(w->flags & W_BACKDROP)) {
                window **q;
                for (q = &W->top; q != p; q = &(*q)->next)
                    if ((*q)->flags & W_BACKDROP) { p = q; break; }
            }
            w->next = *p;
            *p = w;
        }
    }
    w->flags |= W_OPEN;
    visible(w, b);
    if (was) {
        int same = !mem_cmp(&old.vis, &w->vis, 24);
        int whole = old.sx == w->sx && old.sy == w->sy
            && old.vis.x1 - old.vis.x0 == w->vis.x1 - w->vis.x0
            && old.vis.y1 - old.vis.y0 == w->vis.y1 - w->vis.y0;
        int dx = w->vis.x0 - w->sx - old.vis.x0 + old.sx;
        int dy = w->vis.y1 - w->sy - old.vis.y1 + old.sy;
        region *keep = a;
        if (!same) {
            int best = -1, size = 0;
            keep = l;
            l->n = 0;
            for (i = 0; i < a->n; i++) {
                box s = whole ? a->b[i] : both(a->b[i], old.vis);
                s = moved(s, dx, dy);
                if (!whole) s = both(s, w->vis);
                for (int j = 0; j < b->n; j++) {
                    box c = both(s, b->b[j]);
                    if (!empty(&c) && l->n < MAX_BOXES) l->b[l->n++] = c;
                }
            }
            for (i = 0; i < W->dirty.n; i++) subtract(l, moved(W->dirty.b[i], dx, dy));
            if (dx || dy) {
                for (i = 0; i < l->n; i++) {
                    int n = ((l->b[i].x1 - l->b[i].x0) >> 1) * ((l->b[i].y1 - l->b[i].y0) >> 2);
                    if (n > size) { size = n; best = i; }
                }
                if (best >= 0) {
                    l->b[0] = l->b[best];
                    l->n = 1;
                    whole_screen();
                    copy_box(l->b[0], dx, dy);
                } else
                    l->n = 0;
            }
        }
        {
            W->kept = *keep;
            spoil_rest(b, &W->kept);
            spoil_rest(a, b);
        }
    } else
        for (i = 0; i < b->n; i++) add_box(&W->dirty, b->b[i]);
    if (w == W->caret) caret_moved();
}
void close_window(window *w)
{
    if (!(w->flags & W_OPEN)) return;
    finish_redraw();
    show_drag(0);
    visible(w, &W->other);
    for (int i = 0; i < W->other.n; i++) add_box(&W->dirty, W->other.b[i]);
    take_out(w);
    w->flags &= ~W_OPEN;
    if (W->caret == w) set_caret(0, -1, 0, 0, 0, 0);
    if (W->under == w) W->under = 0;
    if (W->lit_w == w) W->lit_w = 0;
}
void delete_window(window *w)
{
    window **p;
    close_window(w);
    for (p = &W->all_windows; *p && *p != w; p = &(*p)->all) ;
    if (*p) *p = w->all;
    if (W->press.w == w) W->press.w = 0;
    if (W->drag.w == w) { W->drag.w = 0; W->drag.type = 0; }
    give_back(w->icon);
    give_back(w->icon_owner);
    give_back(w);
}

/* ---- making them ---- */

err new_window(const u32 *b, window **out)
{
    window *w = get_room(sizeof *w);
    int i;
    if (!w) return problem(0x280, "The window manager needs more memory");
    mem_set(w, 0, sizeof *w);
    w->owner = W->now;
    mem_copy(&w->vis, b, 24);
    w->flags = b[7] & ~(W_OPEN | W_TOP | W_FULL | W_FOCUS);
    if (!(w->flags & W_NEW)) {                  /* as in the first Arthur */
        u32 f = w->flags & 0xFFFF;
        w->flags = f | W_NEW;
        if (f & 1) w->flags |= W_TITLE | (f & 1 << 7 ? 0 : W_BACK | W_CLOSE);
        if (f & 4) w->flags |= W_VBAR;
        if (f & 8) w->flags |= W_HBAR;
        if ((f & 12) == 12) w->flags |= W_SIZE | W_TOGGLE;
    }
    if (w->flags & (W_BACK | W_CLOSE | W_TOGGLE)) w->flags |= W_TITLE;
    mem_copy(w->colour, b + 8, 8);
    if (w->colour[0] == 255) w->flags &= ~(W_TITLE | W_BACK | W_CLOSE | W_TOGGLE | W_VBAR | W_HBAR | W_SIZE);
    mem_copy(&w->extent, b + 10, 16);
    w->title_flags = b[14];
    w->work_flags = b[15];
    w->sprites = b[16];
    w->min_w = b[17];
    w->min_h = b[17] >> 16;
    if (!w->min_w) w->min_w = 64;
    if (!w->min_h) w->min_h = 32;
    mem_copy(w->title, b + 18, 12);
    w->all = W->all_windows;
    W->all_windows = w;
    for (i = 0; i < (int)b[21]; i++) {
        int n;
        err e = new_icon(w, b + 22 + 8 * i, &n);
        if (e) { delete_window(w); return e; }
    }
    *out = w;
    return 0;
}
err new_icon(window *w, const u32 *b, int *out)
{
    int i;
    for (i = 0; i < w->icons && !(w->icon[i].flags & I_DELETED); i++) ;
    if (i == w->room) {
        int room = w->room + (w == W->bar ? 16 : 8) + w->room / 2;
        icon *n = get_room(room * sizeof *n);
        task **o = w == W->bar ? get_room(room * 4) : 0;
        if (!n || (w == W->bar && (!o || room > 64)))
            return problem(0x280, "The window manager needs more memory");
        if (w->icons) mem_copy(n, w->icon, w->icons * sizeof *n);
        if (o && w->icons) mem_copy(o, w->icon_owner, w->icons * 4);
        give_back(w->icon);
        give_back(w->icon_owner);
        w->icon = n;
        w->icon_owner = o;
        w->room = room;
    }
    mem_copy(&w->icon[i], b, 32);
    w->icon[i].flags &= ~I_DELETED;
    if (i == w->icons) w->icons++;
    *out = i;
    return 0;
}
void set_icon(window *w, int i, u32 eor, u32 clear)
{
    icon *ic = &w->icon[i];
    u32 old = ic->flags;
    ic->flags = (old & ~clear) ^ eor;
    if (ic->flags != old || !eor) spoil_work(w, ic->b);
}

/* ---- the icon bar ---- */

void make_bar(void)
{
    static const u32 block[22] = { 2, 4, 1000, 132, 0, 104, ~0u,
        W_NEW | W_AUTO | W_FREE, 0x02070207, 0x000C0103, 0, -24u, 4096, 104, 0, 3 << 12 };
    window *w;
    if (new_window(block, &w)) return;
    W->bar = w;
    w->owner = W->tasks;
    open_window(w, (box){ W->dx, W->dy, W->width - W->dx, 132 }, 0, 104, ~1u);
}
void bar_side(int i, int left)
{
    W->bar_left[i] = left;
}
/* Puts the icons side by side, from both ends. */
void arrange_bar(void)
{
    window *w = W->bar;
    int left = 16, right, i;
    if (!w) return;
    right = w->vis.x1 - w->vis.x0 - 16;
    for (i = 0; i < w->icons; i++) {
        icon *ic = &w->icon[i];
        int width = ic->b.x1 - ic->b.x0, x;
        if (ic->flags & I_DELETED) continue;
        if (W->bar_left[i]) { x = left; left += width + 16; }
        else { right -= width; x = right; right -= 16; }
        if (x != ic->b.x0) spoil_work(w, ic->b);
        ic->b.x0 = x;
        ic->b.x1 = x + width;
        spoil_work(w, ic->b);
    }
    spoil(w, w->vis);
}
