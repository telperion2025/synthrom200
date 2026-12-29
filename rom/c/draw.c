/* SPDX-License-Identifier: Apache-2.0
 * draw.c - the module Draw: paths of lines and Bezier curves, filled and
 * stroked onto the screen, or as other paths.
 *
 * Written from the public descriptions only.  A path goes through these
 * stages, each of which hands its elements to the next: read_path, flatten,
 * dash, thicken, transform and the sink, which is a buffer, a count, a box or
 * the edges of what is to be painted.
 */
#include "kernel.h"
#include "hooks.h"

err   problem(u32 number, const char *text);    /* wimp.c */
void *get_room(u32 n);
void  give_back(void *p);
int   scaled(int a, int b, int c);              /* fontdraw.c: a * b / c */
int   divided(int a, int b);
void  draw_colour(void);                        /* calls.S */
void  draw_span(int x0, int x1, int y);

enum { END, CONTINUED, MOVE, MOVE_ASIDE, CLOSE_GAP, CLOSE, CURVE, GAP, LINE };
enum { DO_CLOSE = 1 << 27, DO_FLATTEN = 1 << 28, DO_THICKEN = 1 << 29, DO_REFLATTEN = 1 << 30 };
enum { TO_BUFFER, TO_COUNT, TO_BOX, TO_SCREEN };
enum { FLATNESS = 0x80, ONE = 1 << 14, FAR = 1 << 21, SEEN = 1 << 20 };

typedef struct { int x, y; } point;
typedef struct { point p, n; } corner;          /* n: to the right of the line from p */
typedef struct edge {                           /* from the lower end, in 1/256 pixel */
    int x0, y0, x1, y1;
    struct edge *next;
    int x, step, rest, sum;                     /* x at the middle of the row */
    short last;                                 /* row */
    s8 turn;                                    /* down 1, up -1, not counted 0: a
                                                 * path to the left counts up */
    u8 line;                                    /* is it drawn? */
} edge;
typedef struct { void *at; int n, room; } list;

typedef struct {
    err e;
    u32 style;
    int flat, half;                             /* half the width */
    const int *matrix;
    int sink, each;                             /* each: paint every subpath by itself */
    u32 *out;
    int bytes;
    int box[4];                                 /* x0, y0, x1, y1 */
    /* dash */
    const int *dashes;
    int dash, left, on;
    point dash_at, dash_start;
    /* thicken */
    int join, cap[2], limit;
    const u8 *caps;
    int drawn, aside;                           /* of the line in corners */
    list corners;
    /* what comes out */
    point at, start, now;                       /* now: before the matrix */
    int open, counts;
    list edges;
    int orgx, orgy, need_line, window[4];
} drawing;

/* ---- numbers ---- */

static int size(int v) { return v < 0 ? -v : v; }
static int root(u32 v)
{
    u32 r = 0, bit = 1u << 30;
    while (bit > v) bit >>= 2;
    for (; bit; bit >>= 2)
        if (v >= r + bit) { v -= r + bit; r = (r >> 1) + bit; }
        else r >>= 1;
    return r;
}
/* The length of a to b; n = half the width at right angles to it */
static int measure(const drawing *d, point a, point b, point *n)
{
    int x = b.x - a.x, y = b.y - a.y, s = 0, r;
    int most = size(x) > size(y) ? size(x) : size(y);
    if (!most) return 0;
    while (most < 1 << 14) { most <<= 1; s++; }
    while (most >= 1 << 15) { most >>= 1; s--; }
    if (s >= 0) { x <<= s; y <<= s; }
    else { x >>= -s; y >>= -s; }
    r = root(x * x + y * y);
    if (n) { n->x = scaled(y, d->half, r); n->y = -scaled(x, d->half, r); }
    return s >= 0 ? r >> s : r << -s;
}
static point plus(point a, point b) { return (point){ a.x + b.x, a.y + b.y }; }
static point minus(point a, point b) { return (point){ a.x - b.x, a.y - b.y }; }
static point left_of(point n) { return (point){ -n.y, n.x }; }
static point part(point n, int k, int of) { return (point){ scaled(n.x, k, of), scaled(n.y, k, of) }; }

/* Room for another item of so many bytes at the end of the list */
static void *another(drawing *d, list *l, int bytes)
{
    if (d->e) return 0;
    if (l->n == l->room) {
        int room = l->room ? 2 * l->room : 32;
        void *p = get_room(room * bytes);
        if (!p) { d->e = problem(0x980, "No room in RMA"); return 0; }
        mem_copy(p, l->at, l->n * bytes);
        give_back(l->at);
        l->at = p;
        l->room = room;
    }
    return (u8 *)l->at + l->n++ * bytes;
}

/* ---- painting ---- */

static void add_edge(drawing *d, point a, point b, int turn, int line)
{
    edge *e;
    int first, last;
    turn = -turn;
    if (a.y > b.y) { point t = a; a = b; b = t; turn = -turn; }
    if (size(a.x) > FAR || size(b.x) > FAR || size(a.y) > FAR || size(b.y) > FAR) {
        point m = { (a.x >> 1) + (b.x >> 1), (a.y >> 1) + (b.y >> 1) };
        if (a.y > SEEN || b.y < -SEEN || (a.x > SEEN && b.x > SEEN)) return;
        if (a.x < -SEEN && b.x < -SEEN) {
            a.x = b.x = -FAR;
            if (a.y < -FAR) a.y = -FAR;
            if (b.y > FAR) b.y = FAR;
        } else {
            add_edge(d, a, m, turn, line);
            add_edge(d, m, b, turn, line);
            return;
        }
    }
    if (!d->need_line) line = 0;
    if (line) { first = a.y >> 8; last = b.y >> 8; }
    else {                                      /* rows with their middle in it */
        if (!turn) return;
        first = (a.y + 127) >> 8;
        last = ((b.y + 127) >> 8) - 1;
    }
    if (first < d->window[1]) first = d->window[1];
    if (last > d->window[3]) last = d->window[3];
    if (first > last) return;
    if (a.x >> 8 > d->window[2] && b.x >> 8 > d->window[2]) return;
    if (!(e = another(d, &d->edges, sizeof *e))) return;
    *e = (edge){ .x0 = a.x, .y0 = a.y, .x1 = b.x, .y1 = b.y, .x = first, .last = last,
                 .turn = turn, .line = line };
}

static void start_edge(edge *e, int row)
{
    int dx = e->x1 - e->x0, dy = e->y1 - e->y0, t = row * 256 + 128 - e->y0;
    e->x = e->x0;
    e->step = e->rest = e->sum = 0;
    if (!dy) return;
    e->x += t < 0 ? -scaled(dx, -t, dy) : scaled(dx, t, dy);
    e->step = divided(256 * dx, dy);
    e->rest = 256 * dx - e->step * dy;
}
static void set_bits(const drawing *d, u32 *bits, int a, int b)
{
    if (a < d->window[0]) a = d->window[0];
    if (b > d->window[2]) b = d->window[2];
    if (a > b) return;
    u32 first = ~0u << (a & 31), last = ~0u >> (31 - (b & 31));
    for (a >>= 5, b >>= 5; a < b; a++, first = ~0u) bits[a] |= first;
    bits[a] |= first & last;
}
/* The pixels of a thin line in a row: one in each row or column */
static void mark_line(const drawing *d, u32 *bits, const edge *e, int row)
{
    int dx = e->x1 - e->x0, dy = e->y1 - e->y0, middle = row * 256 + 128;
    int least = dx < 0 ? e->x1 : e->x0, most = dx < 0 ? e->x0 : e->x1;
    if (size(dx) > dy) {
        int a = least, b = most;
        if (dy) {
            int half = e->step >> 1, p = e->x - half, q = p + e->step;
            a = p < q ? p : q;
            b = (p < q ? q : p) + 1;
            if (a < least) a = least;
            if (b > most) b = most;
        }
        set_bits(d, bits, (a + 127) >> 8, ((b + 127) >> 8) - 1);
    } else if (middle >= e->y0 && middle < e->y1) set_bits(d, bits, e->x >> 8, e->x >> 8);
    if (e->y0 >> 8 == row) set_bits(d, bits, e->x0 >> 8, e->x0 >> 8);
    if (e->y1 >> 8 == row) set_bits(d, bits, e->x1 >> 8, e->x1 >> 8);
}
static int inside(int rule, int turns)
{
    switch (rule) {
    case 0: return turns != 0;
    case 1: return turns < 0;
    case 2: return turns & 1;
    }
    return turns > 0;
}
static void paint_bits(const u32 *bits, int words, int row)
{
    int x = 0, all = words * 32, from = -1;
    while (x < all) {
        u32 w = bits[x >> 5];
        if (!(x & 31) && w == (from < 0 ? 0 : ~0u)) { x += 32; continue; }
        if (w >> (x & 31) & 1) { if (from < 0) from = x; }
        else if (from >= 0) { draw_span(from, x - 1, row); from = -1; }
        x++;
    }
    if (from >= 0) draw_span(from, all - 1, row);
}
/* Paints all edges, and forgets them. */
static void paint(drawing *d)
{
    u32 what = d->style >> 2 & 15;              /* outside, its boundary, inside's, inside */
    int bottom = d->window[1], top = d->window[3], row, rows, i, n = d->edges.n, active = 0;
    int words = (d->window[2] >> 5) + 1, plain = !d->need_line && !(what & 1);
    edge *all = d->edges.at, **heads, **now;
    u32 *in, *on;
    d->edges.n = 0;
    if (d->e || bottom > top || (!n && !(what & 1))) return;
    if (!(what & 1)) {
        int low = top, high = bottom;
        for (i = 0; i < n; i++) {
            if (all[i].x < low) low = all[i].x;
            if (all[i].last > high) high = all[i].last;
        }
        bottom = low;
        top = high;
    }
    rows = top - bottom + 1;
    heads = get_room(4 * (rows + n + 2 * words));
    if (!heads) { d->e = problem(0x980, "No room in RMA"); return; }
    now = heads + rows;
    in = (u32 *)(now + n);
    on = in + words;
    mem_set(heads, 0, 4 * rows);
    for (i = 0; i < n; i++) {
        edge **h = &heads[all[i].x - bottom];
        all[i].next = *h;
        *h = &all[i];
    }
    draw_colour();
    for (row = bottom; row <= top; row++) {
        int middle = row * 256 + 128, turns = 0, from = 0, a = 0, b = -1;
        edge *e;
        for (e = heads[row - bottom]; e; e = e->next) {
            start_edge(e, row);
            now[active++] = e;
        }
        if (!plain) mem_set(in, 0, 8 * words);
        for (i = 1; i < active; i++) {
            int j = i;
            for (e = now[i]; j && now[j - 1]->x > e->x; j--) now[j] = now[j - 1];
            now[j] = e;
        }
        for (i = n = 0; i <= active; i++) {
            int was = inside(d->style & 3, turns), is, x;
            e = i < active ? now[i] : 0;
            if (e && d->need_line && e->line) mark_line(d, on, e, row);
            if (!e || (e->turn && middle >= e->y0 && middle < e->y1)) {
                /* Edges to the right of the window have been left out. */
                x = e ? (e->x + 127) >> 8 : d->window[2] + 1;
                if (e) turns += e->turn;
                is = e && inside(d->style & 3, turns);
                if (is && !was) from = x;
                if (was && !is && from < x) {
                    if (!plain) set_bits(d, in, from, x - 1);
                    else if (from <= b + 1 && b >= a) b = x - 1;
                    else {
                        if (b >= a) draw_span(a, b, row);
                        a = from;
                        b = x - 1;
                    }
                }
            }
            if (!e) break;
            e->x += e->step;
            e->sum += e->rest;
            if (e->sum >= e->y1 - e->y0 && e->rest) { e->sum -= e->y1 - e->y0; e->x++; }
            if (e->last > row) now[n++] = e;
        }
        active = n;
        if (plain) { if (b >= a) draw_span(a, b, row); continue; }
        for (i = 0; i < words; i++) {
            u32 p = in[i], q = on[i];
            in[i] = (what & 1 ? ~p & ~q : 0) | (what & 2 ? ~p & q : 0)
                  | (what & 4 ? p & q : 0) | (what & 8 ? p & ~q : 0);
        }
        paint_bits(in, words, row);
    }
    give_back(heads);
}

/* ---- what comes out ---- */

static int times(int a, int m)
{
    return m == 0x10000 ? a : !m ? 0 : (int)(((long long)a * m + 0x8000) >> 16);
}
static point transformed(const int *m, point p)
{
    if (!m) return p;
    return (point){ times(p.x, m[0]) + times(p.y, m[2]) + m[4],
                    times(p.x, m[1]) + times(p.y, m[3]) + m[5] };
}
static void draw_to(drawing *d, point p, int counts, int line)
{
    add_edge(d, d->at, p, counts, line);
    d->at = p;
}
static void end_shape(drawing *d)               /* joined up, but not drawn there */
{
    if (d->open) draw_to(d, d->start, d->counts, 0);
    d->open = 0;
}
static void put(drawing *d, int type, const point *p)
{
    int n = type == CURVE ? 3 : type == CLOSE || type == CLOSE_GAP ? 0 : 1, i;
    point q[3];
    if (d->e) return;
    for (i = 0; i < n; i++) q[i] = transformed(d->matrix, p[i]);
    switch (d->sink) {
    case TO_BUFFER:
        d->bytes -= 4 + 8 * n;
        if (d->bytes < 0) { d->e = problem(0x984, "There is no room for the path"); return; }
        *d->out++ = type;
        mem_copy(d->out, q, 8 * n);
        d->out += 2 * n;
        return;
    case TO_COUNT:
        d->bytes += 4 + 8 * n;
        return;
    case TO_BOX:
        for (i = 0; i < n; i++) {
            if (q[i].x < d->box[0]) d->box[0] = q[i].x;
            if (q[i].y < d->box[1]) d->box[1] = q[i].y;
            if (q[i].x > d->box[2]) d->box[2] = q[i].x;
            if (q[i].y > d->box[3]) d->box[3] = q[i].y;
        }
        return;
    }
    for (i = 0; i < n; i++) {                   /* in 1/256 pixel */
        q[i].x = (q[i].x >> VD_XEIG) + d->orgx;
        q[i].y = (q[i].y >> VD_YEIG) + d->orgy;
    }
    switch (type) {
    case MOVE: case MOVE_ASIDE:
        end_shape(d);
        d->at = d->start = q[0];
        d->counts = type == MOVE;
        return;
    case CLOSE:
        draw_to(d, d->start, d->counts, 1);
        d->open = 0;
        return;
    case CLOSE_GAP: end_shape(d); return;
    }
    d->open = 1;
    draw_to(d, q[n - 1], d->counts, type != GAP);
}

/* ---- curves ---- */

typedef void stage(drawing *d, int type, const point *p);

static void halve(drawing *d, const point *p, int times, stage *next)
{
    point a[7];
    if (!times) { next(d, LINE, p + 3); return; }
#define MIDDLE(c) \
    a[0].c = p[0].c; a[6].c = p[3].c; \
    a[1].c = (p[0].c + p[1].c) >> 1; a[5].c = (p[2].c + p[3].c) >> 1; \
    a[3].c = (p[1].c + p[2].c) >> 1; \
    a[2].c = (a[1].c + a[3].c) >> 1; a[4].c = (a[3].c + a[5].c) >> 1; \
    a[3].c = (a[2].c + a[4].c) >> 1;
    MIDDLE(x)
    MIDDLE(y)
    halve(d, a, times - 1, next);
    halve(d, a + 3, times - 1, next);
}
/* From p[0] to p[3] as 2^n lines: they are not further from it than d->flat */
static void curve(drawing *d, const point *p, stage *next)
{
    int far = 0, n = 0, i;
    for (i = 0; i < 2; i++) {
        int x = size(p[i].x - 2 * p[i + 1].x + p[i + 2].x);
        int y = size(p[i].y - 2 * p[i + 1].y + p[i + 2].y);
        int v = x > y ? x + (y >> 1) : y + (x >> 1);
        if (v > far) far = v;
    }
    for (far -= far >> 2; far > d->flat && n < 8; far >>= 2) n++;
    halve(d, p, n, next);
}
static void reflatten(drawing *d, int type, const point *p)
{
    if (type == CURVE && d->style & DO_REFLATTEN) {
        point q[4] = { d->now, p[0], p[1], p[2] };
        curve(d, q, put);
    } else put(d, type, p);
    if (type != CLOSE && type != CLOSE_GAP) d->now = p[type == CURVE ? 2 : 0];
}

/* ---- wide lines ----
 * The outline goes along the right of the line, around its end and back along
 * the other side; a closed line has two outlines. */

static void to(drawing *d, point p) { reflatten(d, LINE, &p); }

/* The cosine of the angle from n to m, in ONE, and what says if it is to the
 * left (> 0) */
static int cosine(const drawing *d, point n, point m, int *side)
{
    n = part(n, ONE, d->half);
    m = part(m, ONE, d->half);
    if (side) *side = (n.x * m.y >> 14) - (n.y * m.x >> 14);
    return (n.x * m.x >> 14) + (n.y * m.y >> 14);
}
/* Around b to the left, from b + n to b + m */
static void arc(drawing *d, point b, point n, point m)
{
    int c = cosine(d, n, m, 0), co, si, k;
    point q[3];
    if (c > ONE) c = ONE;
    if (c < 0) {
        point half = c < -16000 ? left_of(n)
                   : part(plus(n, m), ONE / 2, root((u32)(ONE + c) << 13));
        arc(d, b, n, half);
        arc(d, b, half, m);
        return;
    }
    co = root((u32)(ONE + c) << 13);            /* of half the angle */
    si = root((u32)(ONE - c) << 13);
    k = 4 * si * ONE / (3 * (ONE + co));
    q[0] = plus(plus(b, n), part(left_of(n), k, ONE));
    q[2] = plus(b, m);
    q[1] = minus(q[2], part(left_of(m), k, ONE));
    reflatten(d, CURVE, q);
}
static void join(drawing *d, point b, point n, point m)
{
    point end = plus(b, m);
    int side, c;
    if (size(n.x - m.x) < 0x60 && size(n.y - m.y) < 0x60) { to(d, end); return; }
    c = cosine(d, n, m, &side);
    if (side < 0) to(d, b);                     /* the inner side */
    else if (d->join == 1) { arc(d, b, n, m); return; }
    else if (d->join == 0) {
        c = (ONE + c) >> 1;
        if (c > 0 && c * ONE >= d->limit * d->limit)
            to(d, plus(b, part(plus(n, m), ONE / 2, c)));
    }
    to(d, end);
}
/* From b + n to b - n */
static void cap(drawing *d, point b, point n, int end)
{
    point ahead = left_of(n), none = { 0, 0 };
    switch (d->cap[end]) {
    case 1: arc(d, b, n, minus(none, n)); return;
    case 2:
        b = plus(b, ahead);
        to(d, plus(b, n));
        break;
    case 3: {                                   /* in 1/256 of the width */
        const u8 *t = d->caps + 8 + 4 * end;
        point wide = part(n, 2 * (t[0] | t[1] << 8), 256);
        to(d, plus(b, wide));
        to(d, plus(b, part(ahead, 2 * (t[2] | t[3] << 8), 256)));
        to(d, minus(b, wide));
    }
    }
    to(d, minus(b, n));
}
static void end_line(drawing *d, int closed)
{
    corner *p = d->corners.at;
    int n = d->corners.n, lines, i, start = d->aside ? MOVE_ASIDE : MOVE;
    point none = { 0, 0 }, q;
    d->corners.n = 0;
    if (d->e || !n) return;
    if (closed && n > 1 && p[0].p.x == p[n - 1].p.x && p[0].p.y == p[n - 1].p.y) n--;
    if (n == 1) {                               /* a dot */
        if (!d->drawn || !(d->cap[0] | d->cap[1])) return;
        p[0].n = (point){ 0, -d->half };
        q = plus(p[0].p, p[0].n);
        reflatten(d, start, &q);
        cap(d, p[0].p, p[0].n, 1);
        cap(d, p[0].p, minus(none, p[0].n), 0);
        reflatten(d, CLOSE, 0);
        return;
    }
    lines = closed ? n : n - 1;
#define NEXT(i) ((i) + 1 == n ? 0 : (i) + 1)
    for (i = 0; i < lines; i++) measure(d, p[i].p, p[NEXT(i)].p, &p[i].n);
    q = plus(p[0].p, p[0].n);
    reflatten(d, start, &q);
    for (i = 0; i < lines; i++) {
        point b = p[NEXT(i)].p;
        to(d, plus(b, p[i].n));
        if (i + 1 < lines || closed) join(d, b, p[i].n, p[NEXT(i)].n);
    }
    if (closed) {
        reflatten(d, CLOSE, 0);
        q = minus(p[0].p, p[n - 1].n);
        reflatten(d, start, &q);
    } else cap(d, p[n - 1].p, p[lines - 1].n, 1);
    for (i = lines - 1; i >= 0; i--) {
        to(d, minus(p[i].p, p[i].n));
        if (i || closed)
            join(d, p[i].p, minus(none, p[i].n), minus(none, p[i ? i - 1 : n - 1].n));
    }
    if (!closed) cap(d, p[0].p, minus(none, p[0].n), 0);
    reflatten(d, CLOSE, 0);
}
static void add_corner(drawing *d, point p)
{
    corner *c = d->corners.at;
    int n = d->corners.n;
    if (n && c[n - 1].p.x == p.x && c[n - 1].p.y == p.y) return;
    if ((c = another(d, &d->corners, sizeof *c))) c->p = p;
}
static void thicken(drawing *d, int type, const point *p)
{
    if (!(d->style & DO_THICKEN)) { reflatten(d, type, p); return; }
    switch (type) {
    case CLOSE: d->drawn = 1; end_line(d, 1); return;
    case CLOSE_GAP: end_line(d, 0); return;
    case MOVE: case MOVE_ASIDE: d->aside = type == MOVE_ASIDE; /* fall through */
    case GAP: end_line(d, 0); d->drawn = 0; break;
    default: d->drawn = 1;
    }
    add_corner(d, *p);
}

/* ---- dashes ---- */

static void next_dash(drawing *d)
{
    d->dash = d->dash + 1 >= d->dashes[1] ? 0 : d->dash + 1;
    d->on = !d->on;
    d->left = d->dashes[2 + d->dash];
}
static void dash_line(drawing *d, point p)
{
    int all = measure(d, d->dash_at, p, 0), done = 0;
    while (all - done > d->left && !d->e) {
        done += d->left;
        point q = plus(d->dash_at, part(minus(p, d->dash_at), done, all));
        if (d->on) thicken(d, LINE, &q);
        next_dash(d);
        if (d->on) thicken(d, MOVE, &q);
    }
    d->left -= all - done;
    if (d->on) thicken(d, LINE, &p);
    d->dash_at = p;
}
static void dash(drawing *d, int type, const point *p)
{
    int skip;
    if (!d->dashes) { thicken(d, type, p); return; }
    switch (type) {
    case MOVE: case MOVE_ASIDE:
        d->dash_start = *p;
        d->dash = 0;
        d->on = 1;
        d->left = d->dashes[2];
        for (skip = d->dashes[0]; skip > 0 && skip >= d->left; ) { skip -= d->left; next_dash(d); }
        if (skip > 0) d->left -= skip;
        /* fall through */
    case GAP:
        d->dash_at = *p;
        if (d->on) thicken(d, type == GAP ? MOVE : type, p);
        return;
    case CLOSE: dash_line(d, d->dash_start); return;
    case LINE: dash_line(d, *p);
    }
}

/* ---- paths ---- */

static void end_subpath(drawing *d, int open)
{
    if (open && d->style & DO_CLOSE) dash(d, CLOSE, 0);
    if (d->style & DO_THICKEN) end_line(d, 0);
    if (d->sink == TO_SCREEN) {
        end_shape(d);
        if (d->each) paint(d);
    }
}
static err bad_path(void) { return problem(0x982, "The path has an unknown element"); }

static void read_path(drawing *d, const u32 *p)
{
    point at = { 0, 0 }, start = at;
    int open = 0;
    while (!d->e) {
        int type = *p & 0xFF;
        const point *q = (const point *)(p + 1);
        switch (type) {
        case END: end_subpath(d, open); return;
        case CONTINUED: p = (const u32 *)p[1]; continue;
        case MOVE: case MOVE_ASIDE:
            end_subpath(d, open);
            open = 0;
            at = start = *q;
            break;
        case CLOSE: case CLOSE_GAP: open = 0; at = start; break;
        case CURVE: {
            point c[4] = { at, q[0], q[1], q[2] };
            open = 1;
            at = q[2];
            p += 7;
            if (d->style & (DO_FLATTEN | DO_THICKEN) || d->dashes || d->sink == TO_SCREEN)
                curve(d, c, dash);
            else dash(d, CURVE, q);
            continue;
        }
        case GAP: case LINE: open = 1; at = *q; break;
        default: d->e = bad_path(); return;
        }
        dash(d, type, q);
        p += type == CLOSE || type == CLOSE_GAP ? 1 : 3;
    }
}
/* Only its points change. */
static err in_place(u32 *p, const int *m)
{
    for (;;) {
        int type = *p & 0xFF, n = type == CURVE ? 3 : type == CLOSE || type == CLOSE_GAP ? 0 : 1;
        if (type == END) return 0;
        if (type == CONTINUED) { p = (u32 *)p[1]; continue; }
        if (type > LINE) return bad_path();
        for (p++; n; n--, p += 2) *(point *)p = transformed(m, *(point *)p);
    }
}

/* Draw_ProcessPath */
static err process(u32 *r)
{
    drawing d;
    const u8 *caps = (const u8 *)r[5];
    const int *dashes = (const int *)r[6];
    u32 *box = 0;
    int i, all = 0;
    if (r[1] >> 31) return problem(0x983, "Draw has no floating point");
    if (dashes) for (i = 0; i < dashes[1]; i++) all += dashes[2 + i];
    if (all <= 0) dashes = 0;
    if (!r[7]) {
        if (dashes || (r[1] & DO_THICKEN && r[4]))
            return problem(0x985, "This cannot be done in the place of the path");
        return in_place((u32 *)r[0], (const int *)r[2]);
    }
    mem_set(&d, 0, sizeof d);
    d.style = r[1];
    d.matrix = (const int *)r[2];
    d.flat = r[3] ? r[3] : FLATNESS;
    d.half = r[4] >> 1;
    if (!d.half) d.style &= ~DO_THICKEN;
    d.dashes = dashes;
    if (caps) {
        int limit = *(const int *)(caps + 4);
        d.caps = caps;
        d.join = caps[0];
        d.cap[0] = caps[1];
        d.cap[1] = caps[2];
        d.limit = limit < 0xD000 ? 20000 : (int)((1u << 30) / (u32)limit);
    } else d.join = 2;
    if (r[7] == 1 || r[7] == 2) {
        d.sink = TO_SCREEN;
        d.each = r[7] == 2;
        d.style |= DO_REFLATTEN;
        if (!(d.style & 0x3C)) d.style |= 0x30;
        d.need_line = (d.style >> 2 ^ d.style >> 3) & 1 || (d.style >> 4 ^ d.style >> 5) & 1;
        d.orgx = (int)(VD_ORGX << 8) >> VD_XEIG;
        d.orgy = (int)(VD_ORGY << 8) >> VD_YEIG;
        for (i = 0; i < 4; i++) d.window[i] = VD(0x50 + 4 * i);
        k_hide_cursor();
    } else if (r[7] == 3) {
        d.sink = TO_COUNT;
        d.bytes = 8;                            /* the end */
    } else if (r[7] >> 31) {
        d.sink = TO_BOX;
        box = (u32 *)(r[7] & 0x7FFFFFFF);
        d.box[0] = d.box[1] = 0x7FFFFFFF;
        d.box[2] = d.box[3] = -0x7FFFFFFF - 1;
    } else {
        d.sink = TO_BUFFER;
        d.out = (u32 *)r[7];
        d.bytes = d.out[1];
    }
    read_path(&d, (const u32 *)r[0]);
    if (d.sink == TO_SCREEN && !d.each) paint(&d);
    give_back(d.corners.at);
    give_back(d.edges.at);
    if (d.e) return d.e;
    if (d.sink == TO_COUNT) r[0] = d.bytes;
    if (box) mem_copy(box, d.box, 16);
    if (d.sink == TO_BUFFER) {
        d.out[0] = 0;
        d.out[1] = d.bytes;
        r[0] = (u32)d.out;
    }
    return 0;
}

static err draw(u32 *r, u32 number);
/* Through DrawV, whose claimants get the number in r8 */
err draw_swi(u32 *r, u32 number)
{
    u32 q[11];
    mem_copy(q, r, 40);
    q[8] = number;
    q[10] = 0;
    if (!hook(0x20, q)) return draw(r, number);
    mem_copy(r, q, 32);
    return q[10] & OVERFLOW ? (err)q[0] : 0;
}
static err draw(u32 *r, u32 number)
{
    u32 q[8] = { r[0], 0, 0, 0, 0, 0, 0, 0 };
    err e;
    switch (number) {
    case 0: return process(r);
    case 2:                                     /* Fill */
        q[1] = r[1] | DO_CLOSE | DO_FLATTEN;
        q[2] = r[2];
        q[3] = r[3];
        q[7] = 1;
        return process(q);
    case 4:                                     /* Stroke */
        mem_copy(q, r, 7 * 4);
        q[1] &= 0x7FFFFFFF;
        if (!(q[1] & 0x3C)) q[1] |= r[4] ? 0x30 : 0x18;
        q[1] |= DO_FLATTEN | DO_THICKEN | DO_REFLATTEN;
        q[7] = r[1] >> 31 ? 1 : 2;
        return process(q);
    case 6:                                     /* StrokePath */
        mem_copy(q + 2, r + 2, 5 * 4);
        q[1] = DO_FLATTEN | DO_THICKEN | DO_REFLATTEN;
        break;
    case 8:                                     /* FlattenPath */
        q[1] = DO_FLATTEN;
        q[3] = r[2];
        break;
    case 10:                                    /* TransformPath */
        if (!r[1]) return in_place((u32 *)r[0], (const int *)r[2]);
        q[2] = r[2];
        break;
    case 1: case 3: case 5: case 7: case 9: case 11:
        return problem(0x983, "Draw has no floating point");
    default:
        return problem(0x1E6, "Unknown Draw call");
    }
    q[7] = r[1] ? r[1] : 3;
    if (!(e = process(q))) r[0] = q[0];
    return e;
}
