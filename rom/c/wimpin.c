/* SPDX-License-Identifier: Apache-2.0
 * wimpin.c - what the user does: the mouse, dragging, menus, the caret and
 * the keys; and the boxes with an error.
 */
#include "kernel.h"
#include "wimp.h"
#include "hooks.h"

enum { D_MOVE = 1, D_SIZE, D_HSLIDER, D_VSLIDER, D_BOX, D_RUBBER, D_POINT };
enum { LATER = 30, DOUBLE = 100, NEAR = 16 };   /* 1/100 s, OS units */
enum { TICK_WIDTH = 24, ARROW_WIDTH = 24, DOTTED = 1 << 1, WRITABLE = 1 << 2,
       WARN = 1 << 3, EVEN_SHADED = 1 << 4, LAST = 1 << 7 };

static box moved(box b, int dx, int dy)
{
    return (box){ b.x0 + dx, b.y0 + dy, b.x1 + dx, b.y1 + dy };
}
static int far(int x, int y)
{
    x -= W->mx;
    y -= W->my;
    return x > NEAR || x < -NEAR || y > NEAR || y < -NEAR;
}

/* ---- what tasks are told ---- */

static task *owner_of(const window *w, int icon)
{
    return w == W->bar && icon >= 0 ? w->icon_owner[icon] : w == W->bar ? 0 : w->owner;
}
static void tell_click(const window *w, int icon, u32 buttons)
{
    u32 b[5] = { W->mx, W->my, buttons, handle_of(w), icon };
    task *t = owner_of(w, icon);
    if (t) post(t, E_CLICK, b, 5);
}
static void ask_open(const window *w, box v, int sx, int sy, u32 behind)
{
    u32 b[8] = { handle_of(w) };
    mem_copy(b + 1, &v, sizeof v);
    b[5] = sx;
    b[6] = sy;
    b[7] = behind;
    if (w->menu || w->owner == 0 || !w->owner->known) open_window((window *)w, v, sx, sy, behind);
    else post(w->owner, E_OPEN, b, 8);
}
/* As it is: behind the one that it is behind now. */
static u32 place_of(const window *w)
{
    const window *v;
    u32 above = ~0u;
    for (v = W->top; v && v != w; v = v->next) above = handle_of(v);
    return above;
}

/* ---- the caret and icons to type into ---- */

static void place_caret(void)
{
    const window *w = W->caret;
    const icon *ic = &w->icon[W->caret_icon];
    const char *s;
    u32 n;
    int width = ic->b.x1 - ic->b.x0;
    icon_text(ic, &s, &n);
    if (W->caret_index < 0 || W->caret_index > (int)n) W->caret_index = n;
    text_line(ic, &W->caret_y, &W->caret_height);
    W->caret_y += ic->b.y0;
    W->caret_x = ic->b.x0 + text_start(w, ic, width, s, n) + text_width(ic, s, W->caret_index);
}
void set_caret(window *w, int i, int x, int y, int height, int index)
{
    window *old = W->caret;
    u32 b[6] = { old ? handle_of(old) : 0, W->caret_icon, W->caret_x, W->caret_y,
                 W->caret_height, W->caret_index };
    if (old && old->flags & W_OPEN) caret_moved();
    if (old != w && old) {
        W->caret = 0;
        if (!old->menu) post(old->owner, E_LOSE, b, 6);
        spoil_part(old, P_TITLE);
    }
    W->caret = 0;
    if (!w) return;
    W->caret_icon = i;
    W->caret_x = x;
    W->caret_y = y;
    W->caret_height = height;
    W->caret_index = index;
    if (i >= 0 && i < w->icons) {
        task *was = W->mapped;
        use_task(w->owner);
        if (height == -1 || index != -1) {
            W->caret = w;
            place_caret();
        } else {                                /* the character at x */
            const char *s;
            u32 n;
            const icon *ic = &w->icon[i];
            icon_text(ic, &s, &n);
            x -= ic->b.x0 + text_start(w, ic, ic->b.x1 - ic->b.x0, s, n);
            for (index = 0; index < (int)n; index++)
                if (text_width(ic, s, index) + text_width(ic, s, index + 1) > 2 * x) break;
            W->caret_index = index;
            W->caret = w;
            place_caret();
        }
        if (was) use_task(was);
        spoil_work(w, w->icon[i].b);
    }
    W->caret = w;
    caret_moved();
    if (old != w) {
        b[0] = handle_of(w);
        b[1] = W->caret_icon;
        b[2] = W->caret_x;
        b[3] = W->caret_y;
        b[4] = W->caret_height;
        b[5] = W->caret_index;
        if (!w->menu) post(w->owner, E_GAIN, b, 6);
        spoil_part(w, P_TITLE);
    }
}

/* Is c one of the characters after A in the validation string? */
static int allowed(const icon *ic, int c)
{
    const char *v = validation(ic, 'A');
    int yes, on = 1;
    if (!v) return 1;
    yes = *v == '~';                            /* all but these */
    for (; (u8)*v >= ' ' && *v != ';'; v++) {
        int from, to;
        if (*v == '~') { on = !on; continue; }
        if (*v == '\\' && v[1]) v++;
        from = to = (u8)*v;
        if (v[1] == '-' && (u8)v[2] > ' ') {
            v += 2;
            if (*v == '\\' && v[1]) v++;
            to = (u8)*v;
        }
        if (c >= from && c <= to) yes = on;
    }
    return yes;
}
/* A key for the text that s points to, of n characters with room for most.
 * -> was it used? */
static int edit(char *s, int n, int most, u32 key, const icon *ic, int *index)
{
    int i = *index;
    if (i > n) i = n;
    if (i < 0) i = 0;
    switch (key) {
    case 8: case 127:                           /* the one before it */
        if (i) { mem_copy(s + i - 1, s + i, n - i + 1); i--; }
        break;
    case 0x18B:                                 /* Copy: the one after it */
        if (i < n) mem_copy(s + i, s + i + 1, n - i);
        break;
    case 21: s[0] = 13; i = 0; break;           /* Ctrl U */
    case 0x18C: if (i) i--; break;
    case 0x18D: if (i < n) i++; break;
    case 0x1AC: i = 0; break;                   /* with Ctrl */
    case 0x1AD: i = n; break;
    default:
        if (key < 32 || key > 255 || (ic && !allowed(ic, key))) return 0;
        if (n + 1 >= most) return 1;
        mem_copy(s + i + 1, s + i, n - i + 1);
        s[i++] = key;
    }
    *index = i;
    return 1;
}

/* ---- keys ---- */

static window *hot_after(window *w)
{
    for (w = w ? w->next : W->top; w; w = w->next)
        if ((w->flags & W_HOT) && !w->menu && w != W->bar) return w;
    return 0;
}
static void tell_key(window *w, u32 key)
{
    u32 b[7] = { handle_of(w), ~0u, 0, 0, 0, ~0u, key };
    if (w == W->caret) {
        b[1] = W->caret_icon;
        b[2] = W->caret_x;
        b[3] = W->caret_y;
        b[4] = W->caret_height;
        b[5] = W->caret_index;
    }
    post(w->owner, E_KEY, b, 7);
}
/* A key that nobody used so far: for the next window that wants such. */
void process_key(u32 key)
{
    window *w = hot_after(W->hot);
    W->hot = w;
    if (w) tell_key(w, key);
    else if (W->desktop) {                      /* the task manager's */
        u32 b[7] = { ~0u, ~0u, 0, 0, 0, ~0u, key };
        post(W->tasks, E_KEY, b, 7);
    }
}
static void choose(int level, int item, u32 buttons);
static void key_pressed(u32 key)
{
    window *w = W->caret;
    W->hot = 0;
    /* not a character that was typed with Alt: KA_LAST in ../irq.h */
    if (key >= 0x80 && !BYTE(0x16F7)) key += 0x100;
    if (W->menus && key == 27) { close_menus(0); return; }
    if (!w) { process_key(key); return; }
    if (w->menu) {                              /* an item to type into */
        const u32 *item = W->menu[w->menu - 1].data + 7 + W->caret_icon * 6;
        icon ic = { { 0, 0, 0, 0 }, item[2], { item[3], item[4], item[5] } };
        const char *s;
        u32 n;
        if (key == 13) { choose(w->menu - 1, W->caret_icon, SELECT); return; }
        use_task(w->owner);
        if (!(item[2] & I_INDIRECT)) return;
        icon_text(&ic, &s, &n);
        if (edit((char *)s, n, ic.data[2], key, &ic, &W->caret_index)) spoil(w, w->vis);
        return;
    }
    if (W->caret_icon >= 0 && W->caret_icon < w->icons
        && I_TYPE(w->icon[W->caret_icon].flags) >= 14) {
        icon *ic = &w->icon[W->caret_icon];
        const char *s;
        u32 n;
        use_task(w->owner);
        caret_moved();
        icon_text(ic, &s, &n);
        int used = edit((char *)s, n, ic->flags & I_INDIRECT ? (int)ic->data[2] : 13, key, ic,
                        &W->caret_index);
        place_caret();
        caret_moved();
        if (used) { spoil_work(w, ic->b); return; }
    }
    tell_key(w, key);
}

/* ---- dragging ---- */

/* *Configure WimpFlags: a bit for each of the first four; the window follows
 * the mouse, and no box is shown.  Bit 4: no beep with an error. */
#define WIMP_FLAGS BYTE(0xD00 + 194)
static int at_once(void)
{
    return W->drag.type < D_BOX && WIMP_FLAGS >> (W->drag.type - 1) & 1;
}
/* The box while dragging is drawn by inverting it, so that drawing it once
 * more takes it away. */
void show_drag(int on)
{
    if (W->drag.shown == on || (on && (!W->drag.type || W->drag.type >= D_POINT || at_once()))) return;
    W->drag.shown = on;
    whole_screen();
    box b = W->drag.b;
    static const u8 gcol[3] = { 18, 3, 0 };
    u8 v[3];
    mem_copy(v, gcol, 3);
    v[2] = W->colours > 16 ? 0x3F : W->colours - 1;
    os(OS_WriteN, (u32)v, 3, 0, 0);
    if (b.x1 - b.x0 <= 2 * W->dx || b.y1 - b.y0 <= 2 * W->dy) fill(b, ~0u);
    else frame(b, ~0u);
}
static int between(int v, int low, int high)
{
    return v > high ? high : v < low ? low : v;
}
static void drag_window(window *w, int type)
{
    W->drag.type = type;
    W->drag.w = w;
    W->drag.owner = w->owner;
    W->drag.x = W->mx;
    W->drag.y = W->my;
    W->drag.b = type == D_MOVE || type == D_SIZE ? outline(w)
        : slider_box(w, type == D_VSLIDER ? P_VBAR : P_HBAR);
    W->drag.shown = 0;
}
/* The lowest place of a slider, and how far it can go */
static int slider_room(window *w, int up, int *low)
{
    int part = up ? P_VBAR : P_HBAR;
    box o = part_box(w, part), s = slider_box(w, part);
    *low = up ? o.y0 + 2 * W->dy : o.x0 + 2 * W->dx;
    return up ? o.y1 - o.y0 - (s.y1 - s.y0) - 4 * W->dy : o.x1 - o.x0 - (s.x1 - s.x0) - 4 * W->dx;
}
/* Asks for the window to be as the box is: a drag of type 1 to 4. */
static void drag_window_to(window *w, int type, box b)
{
    box v = w->vis;
    if (type == D_MOVE || type == D_SIZE) {
        box o = outline(w);
        v.x0 += b.x0 - o.x0; v.x1 += b.x1 - o.x1; v.y0 += b.y0 - o.y0; v.y1 += b.y1 - o.y1;
        if (!mem_cmp(&v, &w->vis, sizeof v)) return;
        w->flags &= ~W_FULL;
        ask_open(w, v, w->sx, w->sy, place_of(w));
        return;
    }
    int up = type == D_VSLIDER, low, room = slider_room(w, up, &low);
    int all = up ? w->extent.y1 - w->extent.y0 - (v.y1 - v.y0) : w->extent.x1 - w->extent.x0 - (v.x1 - v.x0);
    int at = (up ? b.y0 : b.x0) - low;
    if (room <= 0) return;
    at = (all / room) * at + all % room * at / room;
    if (up) ask_open(w, v, w->sx, w->extent.y0 + at + v.y1 - v.y0, place_of(w));
    else ask_open(w, v, w->extent.x0 + at, w->sy, place_of(w));
}
/* Follows the mouse. */
void drag_step(void)
{
    int dx = W->mx - W->drag.x, dy = W->my - W->drag.y;
    window *w = W->drag.w;
    box b = W->drag.b, l = W->drag.limit;
    if (!W->drag.type) return;
    if ((dx || dy) && W->drag.type != D_POINT) {
        int least_x = w ? w->min_w + 2 * W->dx : 8, least_y = w ? w->min_h + 2 * W->dy : 8;
        switch (W->drag.type) {
        case D_MOVE:
            b = moved(b, dx, dy);
            if (!(w->flags & W_FREE)) {
                b.x0 = between(b.x0, 0, W->width - (W->drag.b.x1 - W->drag.b.x0));
                b.x1 = b.x0 + W->drag.b.x1 - W->drag.b.x0;
                b.y1 = between(b.y1, W->drag.b.y1 - W->drag.b.y0, W->height);
                b.y0 = b.y1 - (W->drag.b.y1 - W->drag.b.y0);
            }
            break;
        case D_SIZE:
            b.x1 = between(b.x1 + dx, b.x0 + least_x, W->width);
            b.y0 = between(b.y0 + dy, 0, b.y1 - least_y);
            break;
        case D_BOX:
            b = moved(b, dx, dy);
            if (l.x0 < l.x1) {
                int x = between(b.x0, l.x0, l.x1 - (b.x1 - b.x0));
                int y = between(b.y0, l.y0, l.y1 - (b.y1 - b.y0));
                b = moved(b, x - b.x0, y - b.y0);
            }
            break;
        case D_RUBBER:
            b.x1 += dx;
            b.y0 += dy;
            if (l.x0 < l.x1) {
                b.x1 = between(b.x1, l.x0, l.x1);
                b.y0 = between(b.y0, l.y0, l.y1);
            }
            break;
        case D_HSLIDER: case D_VSLIDER: {
            int up = W->drag.type == D_VSLIDER, low, room = slider_room(w, up, &low);
            if (room <= 0) return;
            if (up) b = moved(b, 0, between(b.y0 + dy, low, low + room) - b.y0);
            else b = moved(b, between(b.x0 + dx, low, low + room) - b.x0, 0);
            break;
        }
        }
        if (b.x0 != W->drag.b.x0 || b.y0 != W->drag.b.y0 || b.x1 != W->drag.b.x1 || b.y1 != W->drag.b.y1) {
            show_drag(0);
            /* The mouse may be ahead of the box: only what it did counts. */
            int r = W->drag.type == D_SIZE || W->drag.type == D_RUBBER;
            W->drag.x += r ? b.x1 - W->drag.b.x1 : b.x0 - W->drag.b.x0;
            W->drag.y += b.y0 - W->drag.b.y0;
            W->drag.b = b;
        }
        if (at_once() && !w->owner->events) drag_window_to(w, W->drag.type, b);
    }
    show_drag(1);
}
static void drag_ends(void)
{
    int type = W->drag.type;
    window *w = W->drag.w;
    box b = W->drag.b;
    show_drag(0);
    W->drag.type = 0;
    if (type && type < D_BOX) {
        drag_window_to(w, type, b);
    } else if (type >= D_BOX) {
        if (type == D_POINT) b = (box){ W->mx, W->my, W->mx, W->my };
        if (b.x0 > b.x1) { int t = b.x0; b.x0 = b.x1; b.x1 = t; }
        if (b.y0 > b.y1) { int t = b.y0; b.y0 = b.y1; b.y1 = t; }
        post(W->drag.owner, E_DRAG, (u32 *)&b, 4);
    }
}
/* Wimp_DragBox */
err drag_box(const u32 *b)
{
    int type;
    window *w;
    show_drag(0);
    W->drag.type = 0;
    if (!b) return 0;
    type = b[1];
    if (type < D_BOX) {
        if (!(w = find_window(b[0]))) return problem(0x289, "There is no such window");
        drag_window(w, type);
        return 0;
    }
    W->drag.w = 0;
    W->drag.owner = W->now;
    mem_copy(&W->drag.b, b + 2, 32);
    W->drag.x = W->mx;
    W->drag.y = W->my;
    W->drag.type = type > D_POINT ? D_POINT : type;
    return 0;
}

/* ---- menus ---- */

static const u32 *item_of(int level, int i)
{
    return W->menu[level].data + 7 + i * 6;
}
/* The box of an item on the screen; one with a line after it is higher. */
static box item_box(int level, int item)
{
    const menu *m = &W->menu[level];
    box b = m->w->vis;
    b.y1 += -m->w->sy;
    for (int i = 0; i <= item; i++) {
        if (i) b.y1 = b.y0;
        b.y0 = b.y1 - m->height - (i < item && (item_of(level, i)[0] & DOTTED) ? 24 : 0);
        if (i < item) b.y0 -= m->gap;
    }
    return b;
}
static int item_at(int level)
{
    const menu *m = &W->menu[level];
    use_task(W->menu_owner);
    if (W->mx < m->w->vis.x0 || W->mx >= m->w->vis.x1) return -1;
    if (W->my < m->w->vis.y0 || W->my >= m->w->vis.y1) return -1;
    for (int i = 0; i < m->count; i++) {
        box b = item_box(level, i);
        if (W->my >= b.y0 && W->my < b.y1) return i;
    }
    return -1;
}
void draw_menu(int level, box clip)
{
    const menu *m = &W->menu[level];
    const window *w = m->w;
    use_task(W->menu_owner);
    for (int i = 0; i < m->count; i++) {
        const u32 *item = item_of(level, i);
        box b = item_box(level, i), c = both(b, clip);
        int width = b.x1 - b.x0, x, y = (b.y0 + b.y1) / 2 & -W->dy;
        int lit = i == m->over && !(item[2] & I_SHADED) && !(item[0] & WRITABLE);
        icon ic = { { TICK_WIDTH, 0, width - ARROW_WIDTH, b.y1 - b.y0 },
                    item[2] & ~I_DELETED, { item[3], item[4], item[5] } };
        u32 ink = lit ? w->colour[3] & 15 : w->colour[2] & 15;
        if (!empty(&c)) {
            if (lit) {
                fill(b, w->colour[2] & 15);
                ic.flags |= I_SELECTED;
            }
            if (item[0] & 1)                    /* ticked */
                for (x = 0; x < 2; x++) {
                    draw_line(b.x0 + 4 + x * W->dx, y, b.x0 + 8 + x * W->dx, y - 8, ink);
                    draw_line(b.x0 + 8 + x * W->dx, y - 8, b.x0 + 18 + x * W->dx, y + 8, ink);
                }
            if ((int)item[1] > 0)
                for (x = 0; x < 12; x += W->dx)
                    fill((box){ b.x1 - 6 - x, y - (x & -W->dy), b.x1 - 6 - x + W->dx,
                                y + (x & -W->dy) + W->dy },
                         item[2] & I_SHADED && !(item[0] & EVEN_SHADED) ? 2 : ink);
            draw_icon(0, &ic, b.x0, b.y0, clip);
            if (w == W->caret && i == W->caret_icon) {
                const char *s;
                u32 n;
                icon_text(&ic, &s, &n);
                if (W->caret_index > (int)n) W->caret_index = n;
                x = b.x0 + TICK_WIDTH + text_start(0, &ic, width - TICK_WIDTH - ARROW_WIDTH, s, n)
                  + text_width(&ic, s, W->caret_index);
                fill((box){ x, b.y0, x + W->dx, b.y1 }, 11);
            }
        }
        if (item[0] & DOTTED)
            for (x = b.x0; x < b.x1; x += 16)
                fill((box){ x, (b.y0 - 12) & -W->dy, x + 8, ((b.y0 - 12) & -W->dy) + W->dy }, 4);
    }
}
void close_menus(int from)
{
    while (W->menus > from) {
        menu *m = &W->menu[--W->menus];
        window *w = m->w;
        m->w = 0;
        if (!w) continue;
        if (w->menu) {
            if (W->caret == w) set_caret(0, -1, 0, 0, 0, 0);
            delete_window(w);
        } else if (find_window((u32)w))
            close_window(w);
    }
}
/* x, y = the top left corner of the menu.  A window can be one too. */
err create_menu(const u32 *data, int x, int y, int level)
{
    menu *m = &W->menu[level];
    window *w;
    const u8 *c = (const u8 *)data + 12;
    int width, height = 0, i;
    if (level >= MENUS) return 0;
    close_menus(level);
    use_task(W->menu_owner);
    if ((w = find_window((u32)data))) {
        box v = w->vis;
        v = moved(v, x - v.x0, y - v.y1);
        if (v.x1 > W->width) v = moved(v, W->width - v.x1, 0);  /* all of it can be seen */
        if (v.y0 < 0) v = moved(v, 0, 4 - v.y0);
        m->w = w;
        m->data = 0;
        m->over = -1;
        W->menus = level + 1;
        w->menu = level + 1;                    /* so that it goes in front of them */
        open_window(w, v, w->sx, w->sy, ~0u);
        w->menu = 0;
        return 0;
    }
    m->data = data;
    m->height = data[5];
    m->gap = data[6];
    m->over = -1;
    for (m->count = 0; m->count < 64; ) {
        u32 f = data[7 + 6 * m->count++];
        height += m->height + m->gap + (f & DOTTED ? 24 : 0);
        if (f & LAST) break;
    }
    height -= m->gap;
    width = data[4] + TICK_WIDTH + ARROW_WIDTH;
    i = text_length((const char *)data);
    if (i > 12) i = 12;
    if (width < i * 16 + 16) width = i * 16 + 16;
    {
        u32 block[22] = { x, y - height, x + width, y, 0, 0, ~0u,
            W_NEW | W_MOVE | W_AUTO | W_TITLE | (height + BAR + 4 > W->height ? W_VBAR : 0),
            7 | c[1] << 8 | c[2] << 16 | (u32)c[3] << 24, 0x00000103 | c[1] << 16,
            0, -height, width, 0, I_TEXT | I_HCENTRE | I_VCENTRE, 0, 0, 32 | 32 << 16,
            data[0], data[1], data[2], 0 };
        box v;
        err e = new_window(block, &w);
        if (e) return e;
        w->owner = W->menu_owner;
        w->menu = level + 1;
        m->w = w;
        W->menus = level + 1;
        mem_copy(&v, block, sizeof v);
        open_window(w, v, 0, 0, ~0u);
    }
    return 0;
}
/* The items chosen on the way to this one, ended by -1. */
static u32 path(u32 *b, int level, int item)
{
    int i;
    for (i = 0; i < level; i++) b[i] = W->menu[i].over;
    b[i++] = item;
    b[i++] = ~0u;
    return i;
}
static void choose(int level, int item, u32 buttons)
{
    u32 b[MENUS + 2], n;
    const u32 *it = item_of(level, item);
    use_task(W->menu_owner);
    if (item < 0 || (it[2] & I_SHADED)) return;
    n = path(b, level, item);
    post(W->menu_owner, E_MENU, b, n);
    if (!(buttons & ADJUST)) close_menus(0);
}
static void open_submenu(int level, int item)
{
    const u32 *it;
    box b;
    use_task(W->menu_owner);
    it = item_of(level, item);
    if ((int)it[1] <= 0 || ((it[2] & I_SHADED) && !(it[0] & EVEN_SHADED))) return;
    b = item_box(level, item);
    if (it[0] & WARN) {
        u32 m[8 + MENUS + 2], n;
        m[3] = 0;
        m[4] = 0x400C0;
        m[5] = it[1];
        m[6] = b.x1;
        m[7] = b.y1;
        n = path(m + 8, level, item);
        m[0] = (8 + n) * 4;
        W->menu[level].over = item;
        send_message(E_MESSAGE, m, W->menu_owner->handle, 0, 0);
    } else
        create_menu((const u32 *)it[1], b.x1, b.y1, level + 1);
}
/* Follows the mouse through the menus.  -> is it over one of them? */
static int menu_step(window *w)
{
    int level, item;
    menu *m;
    if (!W->menus || !w || !w->menu) return 0;
    level = w->menu - 1;
    m = &W->menu[level];
    item = item_at(level);
    if (item != m->over) {
        box b;
        if (item < 0) return 1;                 /* it stays as it is */
        close_menus(level + 1);
        if (m->over >= 0) { b = item_box(level, m->over); spoil(w, b); }
        m->over = item;
        W->sub_open = 0;
        b = item_box(level, item);
        spoil(w, b);
        use_task(W->menu_owner);
        const u32 *it = item_of(level, item);
        if ((it[0] & WRITABLE) && !(it[2] & I_SHADED)) {
            set_caret(w, -1, 0, 0, 1 << 25, -1);
            W->caret_icon = item;
            W->caret_index = 255;
        } else if (W->caret == w)
            set_caret(0, -1, 0, 0, 0, 0);
    }
    if (item >= 0 && W->menus == level + 1 && W->mx >= w->vis.x1 - ARROW_WIDTH) {
        if (!W->sub_open) open_submenu(level, item);
        W->sub_open = 1;
    } else if (W->mx < w->vis.x1 - ARROW_WIDTH)
        W->sub_open = 0;
    return 1;
}

/* ---- the mouse ---- */

/* The tools of a window. */
static void scroll(window *w, int part, int page, int back)
{
    int sx = w->sx, sy = w->sy, dx = 0, dy = 0;
    if (part == P_UP) dy = 1;
    if (part == P_DOWN) dy = -1;
    if (part == P_LEFT) dx = -1;
    if (part == P_RIGHT) dx = 1;
    if (back) { dx = -dx; dy = -dy; }
    if (w->flags & (W_SCROLL | W_SCROLL_ONCE)) {
        u32 b[10] = { handle_of(w) };
        mem_copy(b + 1, &w->vis, 24);
        b[7] = place_of(w);
        b[8] = dx * (1 + page);
        b[9] = dy * (1 + page);
        post(w->owner, E_SCROLL, b, 10);
        return;
    }
    sx += dx * (page ? w->vis.x1 - w->vis.x0 : 32);
    sy += dy * (page ? w->vis.y1 - w->vis.y0 : 32);
    sx = between(sx, w->extent.x0, w->extent.x1 - (w->vis.x1 - w->vis.x0));
    sy = between(sy, w->extent.y0 + (w->vis.y1 - w->vis.y0), w->extent.y1);
    if (sx != w->sx || sy != w->sy) ask_open(w, w->vis, sx, sy, place_of(w));
}
static void toggle_size(window *w, int raise)
{
    box v = w->vis;
    u32 where = raise ? ~0u : place_of(w);
    if (w->flags & W_FULL) {
        w->flags &= ~W_FULL;
        v = w->before;
    } else {
        w->before = v;
        w->flags |= W_FULL;
        v.x1 = v.x0 + w->extent.x1 - w->extent.x0;
        v.y0 = v.y1 - (w->extent.y1 - w->extent.y0);
        if (!(w->flags & W_FREE) && v.y0 < W->dy + BAR) {    /* it grows upwards */
            int up = W->dy + BAR - v.y0, most = W->height - BAR - v.y1;
            if (up > most) up = most;
            v.y1 += up;
        }
    }
    spoil_part(w, P_TOGGLE);
    ask_open(w, v, w->sx, w->sy, where);
}
static void press_part(window *w, int part, u32 b)
{
    int select = b & SELECT;
    W->press.held = part;
    W->repeat = now() + LATER;
    switch (part) {
    case P_BACK: ask_open(w, w->vis, w->sx, w->sy, ~1u); break;
    case P_CLOSE: {
        u32 d[1] = { handle_of(w) };
        if (w->menu) close_menus(0); else post(w->owner, E_CLOSE, d, 1);
        break;
    }
    case P_TITLE:
        if (!(w->flags & W_MOVE)) break;
        if (select && w != W->top && !w->menu) ask_open(w, w->vis, w->sx, w->sy, ~0u);
        drag_window(w, D_MOVE);
        break;
    case P_SIZE:
        if (select && w != W->top) ask_open(w, w->vis, w->sx, w->sy, ~0u);
        drag_window(w, D_SIZE);
        break;
    case P_TOGGLE: toggle_size(w, select); break;
    case P_UP: case P_DOWN: case P_LEFT: case P_RIGHT:
        scroll(w, part, 0, !select);
        break;
    case P_VBAR: case P_HBAR: {
        box s = slider_box(w, part);
        if (part == P_VBAR ? W->my >= s.y0 && W->my < s.y1 : W->mx >= s.x0 && W->mx < s.x1)
            drag_window(w, part == P_VBAR ? D_VSLIDER : D_HSLIDER);
        else
            scroll(w, part == P_VBAR ? (W->my >= s.y1 ? P_UP : P_DOWN)
                                     : (W->mx < s.x0 ? P_LEFT : P_RIGHT), 1, !select);
        break;
    }
    }
}

/* Selects an icon, as its group and the button say. */
static void pick(window *w, int i, u32 b)
{
    u32 f = w->icon[i].flags, group = I_GROUP(f);
    if (!group) { set_icon(w, i, I_SELECTED, 0); return; }
    if (b == ADJUST && (f & I_ADJUST)) { set_icon(w, i, I_SELECTED, 0); return; }
    for (int j = 0; j < w->icons; j++)
        if (j != i && I_GROUP(w->icon[j].flags) == group
            && (w->icon[j].flags & (I_SELECTED | I_DELETED)) == I_SELECTED)
            set_icon(w, j, 0, I_SELECTED);
    if (!(f & I_SELECTED)) set_icon(w, i, I_SELECTED, I_SELECTED);
}
static u32 flags_of(const window *w, int i)
{
    return i >= 0 ? w->icon[i].flags : w->work_flags;
}
/* An icon that is lit while the button is held over it. */
static void light(window *w, int i)
{
    if (W->lit_w == w && W->lit == i) return;
    if (W->lit_w && W->lit < W->lit_w->icons) set_icon(W->lit_w, W->lit, 0, I_SELECTED);
    W->lit_w = 0;
    if (w && i >= 0) {
        set_icon(w, i, I_SELECTED, I_SELECTED);
        W->lit_w = w;
        W->lit = i;
    }
}
static void press(window *w, u32 b)
{
    int part, i = -1, twice, type;
    u32 f;
    if (!w) return;
    part = part_at(w, W->mx, W->my);
    if (part != P_WORK) {
        if (b != MENU) { W->press.w = w; W->press.b = b; press_part(w, part, b); return; }
    } else
        i = icon_at(w, W->mx, W->my);
    f = flags_of(w, i);
    if (i >= 0 && (f & I_SHADED)) return;
    if (b == MENU) { tell_click(w, i, MENU); W->press.w = 0; return; }
    type = I_TYPE(f);
    if (i >= 0 && !type) {                      /* as if it were not there */
        i = -1;
        f = w->work_flags;
        type = I_TYPE(f);
    }
    twice = W->press.w == w && W->press.icon == i && W->press.b == b && W->press.count == 1
        && now() - W->press.time < DOUBLE && !far(W->press.x, W->press.y);
    W->press.w = w;
    W->press.icon = i;
    W->press.b = b;
    W->press.x = W->mx;
    W->press.y = W->my;
    W->press.time = now();
    W->press.count = twice ? 2 : 1;
    W->press.held = 1;
    W->press.type = type;
    W->repeat = now() + LATER;
    switch (type) {
    case 1: case 2: case 3: case 6: case 9: tell_click(w, i, b); break;
    case 5: case 8:
        if (twice) tell_click(w, i, b);
        else if (i >= 0) pick(w, i, b);
        break;
    case 4: case 7: if (i >= 0) light(w, i); break;
    case 10: tell_click(w, i, twice ? b : b << 8); break;
    case 11:
        if (i >= 0 && !twice) pick(w, i, b);
        tell_click(w, i, b);
        break;
    case 14: case 15:
        if (i >= 0) set_caret(w, i, W->mx - w->vis.x0 + w->sx, 0, 0, -1);
        if (type == 14 || i < 0) tell_click(w, i, b);
        break;
    }
}
static void held(window *under)
{
    window *w = W->press.w;
    int part = W->press.held, type = W->press.type, i = W->press.icon;
    if (!w || !part || W->drag.type) return;
    if (part < 0) {
        if ((int)(now() - W->repeat) < 0) return;
        if ((part == P_UP || part == P_DOWN || part == P_LEFT || part == P_RIGHT) && under == w
            && part_at(w, W->mx, W->my) == part && !w->owner->events) {
            W->repeat = now() + 4;
            scroll(w, part, 0, W->press.b == ADJUST);
        }
        return;
    }
    if (type == 1 || type == 2) {
        if (type == 2 && (int)(now() - W->repeat) < 0) return;
        if (under == w && (i < 0 || icon_at(w, W->mx, W->my) == i) && w->owner && !owner_of(w, i)->events) {
            W->repeat = now() + 8;
            tell_click(w, i, W->press.b);
        }
        return;
    }
    if (part == 1 && (type == 6 || type == 7 || type == 8 || type == 10 || type == 11 || type == 14)
        && (now() - W->press.time > LATER || far(W->press.x, W->press.y))) {
        W->press.held = 2;                      /* a drag */
        W->press.count = 0;
        tell_click(w, i, W->press.b << 4);
        return;
    }
    if (type == 4 || type == 7) {
        int over = under == w && part_at(w, W->mx, W->my) == P_WORK ? icon_at(w, W->mx, W->my) : -1;
        if (over >= 0 && I_TYPE(w->icon[over].flags) != (u32)type) over = -1;
        light(w, over);
    }
}
static void released(void)
{
    window *w = W->press.w;
    if (W->drag.type) { drag_ends(); W->press.held = 0; return; }
    if (w && W->press.held == 1 && (W->press.type == 4 || W->press.type == 7) && W->lit_w == w) {
        int i = W->lit;
        light(0, -1);
        tell_click(w, i, W->press.b);
    }
    light(0, -1);
    W->press.held = 0;
}

static int read_mouse(void)
{
    u32 r[11];
    swi(OS_Mouse, r);
    W->mx = r[0];
    W->my = r[1];
    return r[2];
}

/* Looks at the mouse and the keyboard, once. */
void input_step(void)
{
    window *w;
    u32 b, new;
    u32 r[11];
    if (!W->width) return;
    b = read_mouse();
    w = window_at(W->mx, W->my);
    new = b & ~W->mb;
    if (b != W->mb) {
        u32 old = W->mb, q[11] = { W->mx, 0, b, TICKS, W->my };
        service(0x52, q);                       /* Service_MouseTrap */
        W->mb = b;
        if (old && !(b & old)) released();
        if (new) {
            new = new & SELECT ? SELECT : new & MENU ? MENU : ADJUST;
            if (w && w->menu) {
                int part = part_at(w, W->mx, W->my);
                menu_step(w);
                if (part == P_WORK) choose(w->menu - 1, item_at(w->menu - 1), new);
                else { W->press.w = w; W->press.b = new; W->press.held = 0; press_part(w, part, new); }
            } else {
                int own = 0;
                for (int i = 0; i < W->menus; i++) own |= W->menu[i].w == w;
                if (W->menus && !own) close_menus(0);
                press(w, new);
            }
        }
        w = window_at(W->mx, W->my);            /* a menu can be gone now */
    }
    if (W->drag.type) drag_step();
    else {
        if (b) held(w);
        menu_step(w);
        if (!b && w && !w->menu && part_at(w, W->mx, W->my) == P_WORK) {     /* pointing is enough */
            int i = icon_at(w, W->mx, W->my);
            light(w, i >= 0 && I_TYPE(w->icon[i].flags) == 9 && !(w->icon[i].flags & I_SHADED) ? i : -1);
        } else if (!b) light(0, -1);
        if (w != W->under) {
            u32 d[1];
            if (W->under && W->under != W->bar && !W->under->menu) {
                d[0] = handle_of(W->under);
                post(W->under->owner, E_LEAVE, d, 1);
            }
            W->under = w;
            if (w && w != W->bar && !w->menu) {
                d[0] = handle_of(w);
                post(w->owner, E_ENTER, d, 1);
            }
        }
    }
    r[0] = 129; r[1] = 0; r[2] = 0;
    swi(OS_Byte, r);
    if (!(r[2] & 0xFF)) key_pressed(r[1] & 0xFF);
}

/* ---- errors ---- */

static int say(const char *s)
{
    os(OS_WriteN, (u32)s, str_len(s), 0, 0);
    return 1;
}
/* A box with the error that stays until OK (-> 1) or Cancel (-> 2) is
 * chosen; other tasks wait. */
static int error_box(const oserror *e, u32 flags, const char *name)
{
    char title[48];
    static const char ok[] = "OK", cancel[] = "Cancel", wrap[] = "L";
    static const char from[] = "Error from ";
    window *w;
    err bad;
    int i, n = 0, result = 0, both_ = (flags & 3) == 3, old = -1;
    if (!(flags & 3)) flags |= 1;
    if (!W || !W->width) {                      /* no desktop yet */
        say(e->text);
        os(OS_NewLine, 0, 0, 0, 0);
        return 1;
    }
    if (!(WIMP_FLAGS & 16)) os(0x100 + 7, 0, 0, 0, 0);
    finish_redraw();
    show_drag(0);
    W->drag.type = 0;
    close_menus(0);
    if (!(flags & 16)) { mem_copy(title, from, sizeof from); n = sizeof from - 1; }
    for (i = 0; (u8)name[i] >= ' ' && n < 47; i++) title[n++] = name[i];
    title[n] = 0;
    int cx = W->width / 2 & -8, cy = W->height / 2 & -8;
    int plain = I_TEXT | I_HCENTRE | I_VCENTRE | I_BORDER | I_FILL | 3 << 12;
    u32 block[22 + 24] = { cx - 300, cy - 120, cx + 300, cy + 120, 0, 0, ~0u,
        W_NEW | W_AUTO | W_TITLE | W_MOVE, 0x01070207, 0x000C0103, 0, -240, 600, 0,
        I_TEXT | I_HCENTRE | I_VCENTRE | I_INDIRECT, 0, 0, 0,
        (u32)title, ~0u, n + 1, flags & 2 ? 3 : 2,
        8, -160, 592, -8, I_TEXT | I_HCENTRE | I_VCENTRE | I_INDIRECT | 7 << 24 | 1u << 28,
        (u32)e->text, (u32)wrap, 252,
        240, -216, 360, -168,
        (plain | I_INDIRECT) + (7 << 24), (u32)ok, ~0u, 3,
        80, -216, 220, -168, (plain | I_INDIRECT) + (7 << 24), (u32)cancel, ~0u, 7 };
    block[21] = 3;
    changed_look(LOOK_ERROR, block, 3);
    if (both_) block[30] += 140, block[32] += 160;
    else block[21] = 2;
    if ((flags & 3) == 2) mem_copy(block + 22 + 13, block + 22 + 21, 12);
    bad = new_window(block, &w);
    if (bad) return 1;
    n = ((int)block[2] - (int)block[0]) / 2 & -4;
    i = ((int)block[3] - (int)block[1]) / 2 & -4;
    open_window(w, (box){ cx - n, cy - i, cx + n, cy + i }, 0, 0, ~0u);
    os(OS_WriteC, 7, 0, 0, 0);
    while (!result) {
        u32 r[11], b;
        redraw_step();
        use_task(W->now);
        b = read_mouse();
        i = window_at(W->mx, W->my) == w ? icon_at(w, W->mx, W->my) : -1;
        if (b & ~old & (SELECT | ADJUST)) {
            if (i == 1) result = (flags & 3) == 2 ? 2 : 1;
            if (i == 2) result = 2;
        }
        old = b;
        r[0] = 129; r[1] = 0; r[2] = 0;
        swi(OS_Byte, r);
        if (!(r[2] & 0xFF)) {
            r[1] &= 0xFF;
            if (r[1] == 13) result = (flags & 3) == 2 || (both_ && (flags & 4)) ? 2 : 1;
            if (r[1] == 27) result = flags & 2 ? 2 : 1;
        }
    }
    delete_window(w);
    W->mb = 7;                                  /* this click is over */
    return result;
}

/* In the desktop: a disc is not in any drive -> 0 once the user says it is, or
 * ~0 if they cancel or there is nobody to ask */
u32 ask_for_disc(const char *name)
{
    static const char text[] = "Please insert disc adfs::";
    oserror e;
    char *to = e.text;
    if (!W || !W->width || W->text_window == 2) return ~0u;
    e.number = 0;
    mem_copy(to, text, sizeof text);
    to += sizeof text - 1;
    mem_copy(to, name, str_len(name) + 1);
    return report_error(&e, 16 | 3, "ADFS") == 1 ? 0 : ~0u;
}

/* It is on the screen even if the output of the task goes to a file.  If there
 * is a text window, the error is part of the text.  If nothing was printed so
 * far, the text window waits until the box is gone. */
int report_error(const oserror *e, u32 flags, const char *name)
{
    u32 mine[3], none[3] = { 0, 0, 0 };
    int was = W ? W->text_window : 0, result;
    redirect_keep(mine);
    redirect_set(none);
    if (was == 2) {
        os(OS_NewLine, 0, 0, 0, 0);
        say(e->text);
        command_window(0);
        result = (flags & 3) == 2 ? 2 : 1;
    } else {
        if (was) command_window(~0u);
        tell(0x57, 0, 0, 0);                    /* Service_WimpReportError */
        result = error_box(e, flags, name);
        tell(0x57, 1, 0, 0);
        if (was) command_window((u32)W->text_title);
    }
    redirect_set(mine);
    return result;
}

/* ---- text output of programs that are not for the desktop ---- */

/* Wimp_CommandWindow: r0 = title: a window opens when something is printed;
 * 0: close it when the user has read it, -1: at once. */
static void text_out(void)
{
    box v = { W->width / 8 & -16, W->height / 8 & -32, W->width * 7 / 8 & -16, W->height * 7 / 8 & -32 };
    box o = { v.x0 - W->dx, v.y0 - W->dy, v.x1 + W->dx, v.y1 + BAR };
    int cw = 16, ch = 32, n = text_length(W->text_title);
    u8 w[5] = { 28, v.x0 / cw, (W->height - v.y0) / ch - 1, v.x1 / cw - 1, (W->height - v.y1) / ch };
    whole_screen();
    fill(o, 2);
    frame(o, 7);
    frame((box){ o.x0, v.y1, o.x1, o.y1 }, 7);
    text_at((v.x0 + v.x1) / 2 - n * 8, v.y1 + 36, W->text_title, n, 7);
    os(0x100 + 4, 0, 0, 0, 0);                  /* text as text */
    os(OS_WriteN, (u32)w, 5, 0, 0);
    set_text_colour(7);
    set_text_colour(128);
    os(0x100 + 12, 0, 0, 0, 0);
}
/* Before each character of a program: called through WrchV. */
void wimp_wrch(void)
{
    if (!W || W->text_window != 1 || redirected()) return;
    W->text_window = 2;
    text_out();
}
err command_window(u32 title)
{
    int was = W->text_window;
    if (title > 1 && title != ~0u) {
        if (was == 2) { command_window(~0u); was = 0; }     /* of the command line */
        const char *s = (const char *)title;
        int n = text_length(s);
        if (n > 40) n = 40;
        mem_copy(W->text_title, s, n);
        W->text_title[n] = 0;
        redraw_step();                          /* where menus were */
        use_task(W->now);
        if (!was) os(OS_Claim, 3, (u32)wrch_entry, 0, 0);
        W->text_window = 1;
        if (W->width) desktop_keys(0);
        return 0;
    }
    if (title == 1) { if (was == 1) wimp_wrch(); return 0; }
    if (!was) return 0;
    W->text_window = 0;
    os(OS_Release, 3, (u32)wrch_entry, 0, 0);
    if (W->width) desktop_keys(1);
    if (was != 2) return 0;
    if (title == 0) {
        u32 r[11];
        say("\r\nPress SPACE or click mouse to continue");
        os(OS_Byte, 21, 0, 0, 0);
        while (read_mouse()) ;
        for (;;) {
            if (read_mouse()) break;
            r[0] = 129; r[1] = 0; r[2] = 0;
            swi(OS_Byte, r);
            if (!(r[2] & 0xFF)) break;
        }
        W->mb = 7;
    }
    if ((BLOCK(36) & 0x7F) != (u32)W->mode) {
        os(0x100 + 22, 0, 0, 0, 0);
        os(OS_WriteC, W->mode, 0, 0, 0);
    } else
        os(0x100 + 26, 0, 0, 0, 0);             /* text everywhere */
    os(0x100 + 5, 0, 0, 0, 0);
    screen_changed();
    return 0;
}
