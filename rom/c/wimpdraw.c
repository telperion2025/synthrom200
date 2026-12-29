/* SPDX-License-Identifier: Apache-2.0
 * wimpdraw.c - what the window manager draws: colours, text, sprites, icons
 * and the borders of windows.  The look of the tools is this ROM's own.
 */
#include "kernel.h"
#include "wimp.h"

static int variable(int n)
{
    u32 r[11] = { ~0u, n };
    swi(OS_ReadModeVariable, r);
    return r[2];
}

/* ---- colours ---- */

const u32 desktop_palette[20] = {               /* &BBGGRR00 */
    0xFFFFFF00, 0xDDDDDD00, 0xBBBBBB00, 0x99999900, 0x77777700, 0x55555500, 0x33333300, 0,
    0x99440000, 0x00EEEE00, 0x00CC0000, 0x0000DD00, 0xBBEEEE00, 0x00885500, 0x00BBFF00, 0xFFBB0000,
    0x77777700, 0xFFFF0000, 0x99000000, 0x0000FF00
};

static void vdu19(int n, int what, u32 c)
{
    u8 v[6] = { 19, n, what, c >> 8, c >> 16, c >> 24 };
    os(OS_WriteN, (u32)v, 6, 0, 0);
}
static int distance(u32 a, int r, int g, int b)
{
    r -= a >> 8 & 0xFF; g -= a >> 16 & 0xFF; b -= a >> 24;
    return 3 * r * r + 6 * g * g + b * b;
}
/* W->colour[] = GCOL number, tint << 8, for each of the 16 colours. */
void set_palette(void)
{
    int i;
    for (i = 0; i < 16; i++) {
        u32 c = W->palette[i];
        if (W->colours == 16) {
            vdu19(i, 16, c);
            W->colour[i] = i;
        } else if (W->colours > 16) {
            int best = 0x7FFFFFFF;
            for (int n = 0; n < 256; n++) {
                int tint = n & 3, d;
                d = distance(c, ((n >> 2 & 3) * 4 + tint) * 17, ((n >> 4 & 3) * 4 + tint) * 17,
                             ((n >> 6 & 3) * 4 + tint) * 17);
                if (d < best) { best = d; W->colour[i] = n >> 2 | tint << 8; }
            }
        } else {
            int bright = ((c >> 8 & 0xFF) * 3 + (c >> 16 & 0xFF) * 6 + (c >> 24)) / 10;
            W->colour[i] = W->colours == 2 ? bright < 128 : (255 - bright + 42) / 85;
        }
    }
    if (W->colours <= 4)
        for (i = 0; i < W->colours; i++) {
            u32 v = 255 - 255 * i / (W->colours - 1);
            vdu19(i, 16, v << 8 | v << 16 | v << 24);
        }
    vdu19(0, 24, W->palette[16]);
    for (i = 1; i < 4; i++) vdu19(i, 25, W->palette[16 + i]);
}
void read_mode(void)
{
    W->mode = BLOCK(36) & 0x7F;
    W->dx = 1 << variable(4);
    W->dy = 1 << variable(5);
    W->width = (variable(11) + 1) * W->dx;
    W->height = (variable(12) + 1) * W->dy;
    W->colours = variable(3) == 63 ? 256 : variable(3) + 1;
}
/* c = colour, + 128: the background, + action << 4 */
void set_colour(u32 c)
{
    u32 k = W->colour[c & 15];
    u8 v[13] = { 18, c >> 4 & 7, (k & 0xFF) | (c & 128), 23, 17, c & 128 ? 3 : 2, k >> 8 << 6 };
    os(OS_WriteN, (u32)v, W->colours > 16 ? 13 : 3, 0, 0);
}
void set_text_colour(u32 c)
{
    u32 k = W->colour[c & 15];
    u8 v[12] = { 17, (k & 0xFF) | (c & 128), 23, 17, c & 128 ? 1 : 0, k >> 8 << 6 };
    os(OS_WriteN, (u32)v, W->colours > 16 ? 12 : 2, 0, 0);
}

/* A new mode: all has to be drawn again. */
void screen_changed(void)
{
    window *w;
    if (!W->palette[0]) mem_copy(W->palette, desktop_palette, sizeof desktop_palette);
    read_mode();
    set_palette();
    /* text at the graphics cursor, which goes on past the edge */
    os(OS_WriteN, (u32)"\5\27\20\100\277\0\0\0\0\0\0", 11, 0, 0);
    W->drawing = 0;
    W->drag.shown = 0;
    W->dirty.n = 0;
    for (w = W->top; w; ) {                     /* back onto the screen */
        window *next = w->next;
        if (w == W->bar)
            open_window(w, (box){ W->dx, W->dy, W->width - W->dx, w->vis.y1 }, w->sx, w->sy, ~2u);
        else
            open_window(w, w->vis, w->sx, w->sy, ~2u);
        w = next;
    }
    arrange_bar();
    W->dirty.n = 1;
    W->dirty.b[0] = screen_box();
    whole_screen();
}

/* ---- shapes ---- */

void fill(box b, u32 colour)
{
    if (b.x0 >= b.x1 || b.y0 >= b.y1) return;
    if (colour != ~0u) set_colour(colour);
    os(OS_Plot, 4, b.x0, b.y0, 0);
    os(OS_Plot, 101, b.x1 - W->dx, b.y1 - W->dy, 0);
}
void draw_line(int x0, int y0, int x1, int y1, u32 colour)
{
    set_colour(colour);
    os(OS_Plot, 4, x0, y0, 0);
    os(OS_Plot, 5, x1, y1, 0);
}
/* The edge of b, inside it. */
void frame(box b, u32 colour)
{
    int dx = W->dx, dy = W->dy;
    if (colour != ~0u) set_colour(colour);
    fill((box){ b.x0, b.y0, b.x1, b.y0 + dy }, ~0u);
    fill((box){ b.x0, b.y1 - dy, b.x1, b.y1 }, ~0u);
    fill((box){ b.x0, b.y0 + dy, b.x0 + dx, b.y1 - dy }, ~0u);
    fill((box){ b.x1 - dx, b.y0 + dy, b.x1, b.y1 - dy }, ~0u);
}

/* ---- text ---- */

int text_length(const char *s)
{
    int n;
    for (n = 0; (u8)s[n] >= ' '; n++) ;
    return n;
}
/* x, y = the top left corner of n characters of 16 by 32.  In modes with square
 * pixels they are only 16 high, in the middle of that. */
void text_at(int x, int y, const char *s, int n, u32 colour)
{
    int skip = (W->clip.x0 - x) / 16, most;
    if (skip > 0) { x += skip * 16; s += skip; n -= skip; }
    most = (W->clip.x1 - x + 15) / 16;
    if (n > most) n = most;
    if (n <= 0 || y <= W->clip.y0 || y - 32 >= W->clip.y1) return;
    set_colour(colour);
    os(OS_Plot, 4, x, y - (W->dy == 2 ? 10 : W->dy), 0);
    os(OS_WriteN, (u32)s, n, 0, 0);
}

/* The text of an icon, or its sprite's name if it has no text. */
void icon_text(const icon *i, const char **s, u32 *n)
{
    u32 most = 12;
    *s = (const char *)i->data;
    if (i->flags & I_INDIRECT) { *s = (const char *)i->data[0]; most = 4096; }
    for (*n = 0; *n < most && (u8)(*s)[*n] >= ' '; ++*n) ;
}
/* Finds the validation command with this letter: what follows it, or 0. */
const char *validation(const icon *i, char letter)
{
    const char *v = (const char *)i->data[1];
    if (!(i->flags & I_INDIRECT) || !(i->flags & I_TEXT) || (int)v <= 0) return 0;
    for (;;) {
        if ((*v & 0xDF) == letter) return v + 1;
        for (; (u8)*v >= ' ' && *v != ';'; v++)
            if (*v == '\\' && v[1]) v++;
        if (*v++ != ';') return 0;
    }
}
/* The shades from one of the 16 colours to another, for the font manager: what
 * is between two greys, or in 256 colours all that there are. */
void font_colours(u32 back, u32 fore)
{
    int b = W->colour[back & 15], f = W->colour[fore & 15], n = f - b;
    u32 r[11] = { 0, 0, 1, 14, W->palette[back & 15], W->palette[fore & 15] };
    if (W->colours > 16) swi(Font_SetPalette, r);
    else {
        if (W->colours == 16 && (b > 7 || f > 7)) n = 0;
        r[1] = b;
        r[2] = n > 0 ? b + 1 : n < 0 ? b - 1 : f;
        r[3] = n > 0 ? n - 1 : n < 0 ? n + 1 : 0;
    }
    r[0] = 0;
    swi(Font_SetFontColours, r);
}
/* The font of an icon: its lowest and highest point, from the line that the
 * text stands on -> is there one? */
static int font_height(const icon *ic, int *low, int *high)
{
    u32 r[11] = { ic->flags >> 24 };
    if (!(ic->flags & I_FONT) || swi(Font_ReadInfo, r)) return 0;
    *low = r[2];
    *high = r[4];
    return 1;
}
/* n characters of the text of an icon in OS units */
int text_width(const icon *ic, const char *s, int n)
{
    u32 r[11] = { ic->flags >> 24 };
    if (!n || !(ic->flags & I_FONT) || swi(Font_SetFont, r)) return n * 16;
    r[1] = (u32)s;
    r[2] = r[3] = 100000000;
    r[4] = ~0u;
    r[5] = n;
    if (swi(Font_StringWidth, r)) return n * 16;
    return (r[2] + 399) / 400;
}
/* Where and how high the caret is in an icon, from its bottom */
void text_line(const icon *ic, int *y, int *height)
{
    int room = ic->b.y1 - ic->b.y0, low, high;
    *height = font_height(ic, &low, &high) ? high - low : 40;
    *y = ic->flags & I_VCENTRE ? (room - *height) / 2 & -W->dy : *height == 40 ? -4 : 0;
}
/* A line of the text of an icon at x, y as for text_at. */
static void icon_line(const icon *ic, int x, int y, const char *s, int n, u32 ink, u32 paper)
{
    char line[256];
    int low, high;
    u32 r[11] = { ic->flags >> 24 };
    if (!font_height(ic, &low, &high) || swi(Font_SetFont, r)) {
        text_at(x, y, s, n, ink);
        return;
    }
    if (n > 255) n = 255;
    mem_copy(line, s, n);
    line[n] = 0;
    font_colours(paper, ink);
    r[1] = (u32)line;
    r[2] = 16;
    r[3] = x;
    r[4] = ic->flags & I_VCENTRE ? y - 16 - (high - low) / 2 - low : y - 32 - low;
    swi(Font_Paint, r);
}
/* Where a line of n characters starts in the icon, from its left edge. */
int text_start(const window *w, const icon *ic, int width, const char *s, int n)
{
    int size = text_width(ic, s, n), at = 4;
    if (I_TYPE(ic->flags) >= 14 && size > width - 8) {
        int last = w && W->caret == w && W->caret_icon >= 0 && &w->icon[W->caret_icon] == ic
            ? W->caret_index : 0;
        at = width - 8 - text_width(ic, s, last);         /* the caret can be seen */
        return at > 4 ? 4 : at;
    }
    if (ic->flags & I_HCENTRE) at = (width - size) / 2;
    else if (ic->flags & I_RIGHT) at = width - size - 4;
    return at & -W->dx;
}

/* ---- sprites ---- */

/* The mode variables of a sprite's mode that matter here. */
static int depth(int mode, int *dx, int *dy)
{
    u32 r[11] = { mode, 9 };
    int bits;
    swi(OS_ReadModeVariable, r);
    bits = r[2];
    r[0] = mode; r[1] = 4; r[2] = 1;
    swi(OS_ReadModeVariable, r);
    *dx = 1 << r[2];
    r[0] = mode; r[1] = 5; r[2] = 2;
    swi(OS_ReadModeVariable, r);
    *dy = 1 << r[2];
    return bits;
}
/* The byte for colour c of the 16 in the memory of the screen. */
static u8 pixel(int c)
{
    u32 k = W->colour[c];
    if (W->colours <= 16) return k;
    /* BBGGRR and the tint: b3 g3 g2 r3 b2 r2 t t */
    return (k >> 5 & 1) << 7 | (k >> 2 & 3) << 5 | (k >> 1 & 1) << 4 | (k >> 4 & 1) << 3
         | (k & 1) << 2 | k >> 8;
}
/* table[] = pixels of the screen for those of a sprite of that depth. */
static void make_table(u8 *table, int bits, u32 flags)
{
    static const u8 lit[16] = { 4, 5, 5, 6, 6, 7, 7, 0, 7, 13, 13, 4, 5, 7, 11, 8 };
    static const u8 grey[16] = { 0, 1, 1, 2, 2, 2, 3, 3, 2, 1, 2, 2, 1, 2, 1, 1 };
    for (int i = 0; i < 1 << (1 << bits); i++) {
        int c = bits == 0 ? i * 7 : bits == 1 ? i * 2 + (i == 3) : i & 15;
        if (bits == 3) { table[i] = i; continue; }
        if (flags & I_SELECTED) c = lit[c];
        if (flags & I_SHADED) c = grey[c];
        table[i] = pixel(c);
    }
}
static const u32 *in_area(const char *name, const u32 *area)
{
    const u32 *s = (const u32 *)((const u8 *)area + area[2]);
    for (u32 n = area[1]; n; n--) {
        const char *a = (const char *)(s + 1);
        int i;
        for (i = 0; i < 12; i++) {
            int c = (u8)name[i], d = (u8)a[i];
            if (c >= 'A' && c <= 'Z') c += 32;
            if (d >= 'A' && d <= 'Z') d += 32;
            if (c <= ' ' || c == ',' || c == ';' || c == 127) c = 0;
            if (c != d) break;
            if (!c) return s;
        }
        if (i == 12) return s;
        s = (const u32 *)((const u8 *)s + s[0]);
    }
    return 0;
}
/* In that area, or if it is 1 (or 0) in the pool: that of *IconSprites, then
 * that of the ROM. */
u32 *find_sprite(const char *name, const u32 *area)
{
    const u32 *s = 0;
    if ((u32)area > 1) return (u32 *)in_area(name, area);
    if (W->sprites) s = in_area(name, W->sprites);
    if (!s) s = in_area(name, rom_sprites);
    return (u32 *)s;
}
/* Its size in OS units, plotted with the flags of an icon. */
void sprite_size(const u32 *s, u32 flags, int *width, int *height)
{
    int dx, dy, bits = depth(s[10], &dx, &dy), half = (flags & I_HALF) != 0;
    *width = ((s[4] * 32 + s[7] - s[6] + 1) >> bits) * dx >> half;
    *height = (s[5] + 1) * dy >> half;
}
void plot_sprite(const u32 *s, int x, int y, u32 flags)
{
    static u8 table[256] __attribute__((section(".kernel_bss")));
    int dx, dy, bits = depth(s[10], &dx, &dy), half = flags & I_HALF ? 2 : 1;
    u32 scale[4] = { dx, dy, W->dx * half, W->dy * half };
    u32 r[11] = { 512 + 52, (u32)rom_sprites, (u32)s, x, y, 8, (u32)scale, (u32)table };
    make_table(table, bits, flags);
    if (bits == 3 && W->colours > 16) r[7] = 0;
    swi(OS_SpriteOp, r);
}

/* Wimp_ReadPixTrans */
err pixel_table(u32 *r)
{
    const u32 *s = (const u32 *)r[2];
    int dx, dy, bits;
    if (!(r[0] & 0x200)) s = find_sprite((const char *)r[2], r[0] & 0x100 ? (const u32 *)r[1] : 0);
    if (!s) return problem(0x86, "Sprite doesn't exist");
    bits = depth(s[10], &dx, &dy);
    if (r[6]) {
        u32 *scale = (u32 *)r[6];
        scale[0] = dx; scale[1] = dy; scale[2] = W->dx; scale[3] = W->dy;
    }
    if (r[7] && bits < 3) make_table((u8 *)r[7], bits, 0);
    return 0;
}
/* Wimp_SpriteOp: the sprite is one of the pool, by its name. */
err sprite_op(u32 *r)
{
    u32 in[11], reason = r[0] & 0xFF;
    const u32 *s;
    err e;
    if (reason == 11) return wimp_sprites_command((const char *)r[2]);
    s = find_sprite((const char *)r[2], 0);
    if (!s) return problem(0x86, "Sprite doesn't exist");
    mem_copy(in, r, 40);
    in[0] = 512 + reason;
    in[1] = (u32)rom_sprites;
    in[2] = (u32)s;
    e = swi(OS_SpriteOp, in);
    if (!e) mem_copy(r + 3, in + 3, 16);
    r[1] = (u32)rom_sprites;
    r[2] = (u32)s;
    return e;
}

/* ---- icons ---- */

/* The lines of an icon whose text is broken at spaces: each call gives the
 * length of the next one. */
static int one_line(const char *s, int most)
{
    int n, space = 0;
    for (n = 0; (u8)s[n] >= ' ' && n <= most; n++)
        if (s[n] == ' ') space = n;
    if ((u8)s[n] < ' ' && n <= most) return n;
    return space ? space : most > 0 ? most : 1;
}

static int digit(int c)                         /* hexadecimal */
{
    return c >= '0' && c <= '9' ? c - '0' : (c & 0xDF) >= 'A' && (c & 0xDF) <= 'F' ? (c & 0xDF) - 55 : 0;
}
void draw_icon(const window *w, const icon *ic, int ox, int oy, box clip)
{
    box b = { ic->b.x0 + ox, ic->b.y0 + oy, ic->b.x1 + ox, ic->b.y1 + oy };
    int width = b.x1 - b.x0, height = b.y1 - b.y0, x, y, n;
    u32 f = ic->flags, ink = f >> 24 & 15, paper = f >> 28, len;
    const char *s, *v;
    box old = clip;
    if (f & I_DELETED) return;
    if (f & I_FONT) {
        ink = 7;
        paper = w ? w->colour[3] & 15 : 0;
        if ((v = validation(ic, 'F'))) { paper = digit(v[0]); ink = digit(v[1]); }
    }
    if (f & I_SELECTED) { u32 c = ink; ink = paper; paper = c; }
    if (f & I_SHADED) ink = paper == 2 || paper == 3 ? 4 : 2;
    if (f & I_FILL) fill(b, paper);
    if (f & I_SPRITE) {
        char name[13];
        const u32 *area = w ? (const u32 *)w->sprites : 0, *sprite = 0;
        int sw = 0, sh = 0;
        icon_text(ic, &s, &len);
        if (f & I_TEXT) {
            if ((v = validation(ic, 'S'))) {
                const char *second = v;
                while ((u8)*second > ' ' && *second != ';' && *second != ',') second++;
                if ((f & I_SELECTED) && *second == ',' && (sprite = find_sprite(second + 1, area)))
                    f &= ~I_SELECTED;
                else sprite = find_sprite(v, area);
            } else sprite = find_sprite(s, area);
        } else if (f & I_INDIRECT) {
            area = (const u32 *)ic->data[1];
            if (ic->data[2]) {
                n = ic->data[2] > 12 ? 12 : ic->data[2];
                mem_copy(name, s, n);
                name[n] = 0;
                sprite = find_sprite(name, area);
            } else sprite = (const u32 *)ic->data[0];
        } else {
            mem_copy(name, ic->data, 12);
            name[12] = 0;
            sprite = find_sprite(name, area);
        }
        if (sprite) {
            sprite_size(sprite, f, &sw, &sh);
            if (f & I_HCENTRE) x = (width - sw) / 2;
            else x = f & I_RIGHT ? width - sw : 0;
            if (f & I_VCENTRE) y = (height - sh) / 2;
            else y = f & I_TEXT ? height - sh : 0;
            plot_sprite(sprite, b.x0 + (x & -W->dx), b.y0 + (y & -W->dy), f);
        }
        if (!(f & I_TEXT)) goto edge;
        if ((f & I_VCENTRE) && !(f & I_HCENTRE)) {      /* beside it */
            sw = (sw + 4) & -W->dx;
            if (f & I_RIGHT) b.x1 -= sw; else b.x0 += sw;
            width -= sw;
        }
        if (f & I_SELECTED) {                   /* only the text is lit */
            n = text_width(ic, s, len) + 8;
            x = f & I_HCENTRE ? (width - n) / 2 : f & I_RIGHT ? width - n : 0;
            y = f & I_VCENTRE ? (height - 32) / 2 : 0;
            if (x < 0) x = 0;
            if (n > width) n = width;
            fill((box){ b.x0 + (x & -W->dx), b.y0 + (y & -W->dy), b.x0 + ((x + n) & -W->dx),
                        b.y0 + (y & -W->dy) + 32 }, paper);
        }
    }
    if (f & I_TEXT) {
        icon_text(ic, &s, &len);
        int long_one = text_width(ic, s, len) > width;
        if (long_one) {                         /* it ends at the edge */
            box in = both(b, old);
            if (empty(&in)) goto edge;
            set_clip(in);
        }
        if ((v = validation(ic, 'L'))) {        /* several lines */
            const char *t;
            int lines = 0, most = (width - 8) / 16;
            for (t = s; *t; t += n, t += *t == ' ') {
                n = one_line(t, most);
                if (!n) break;
                lines++;
            }
            y = f & I_VCENTRE ? (height + lines * 32) / 2 & -W->dy : height;
            for (t = s; lines--; t += n, t += *t == ' ', y -= 32) {
                n = one_line(t, most);
                icon_line(ic, b.x0 + text_start(0, ic, width, t, n), b.y0 + y, t, n, ink, paper);
            }
        } else {
            x = b.x0 + text_start(w, ic, width, s, len);
            y = b.y0 + (f & I_VCENTRE ? (height - 32) / 2 & -W->dy : 0) + 32;
            if ((v = validation(ic, 'D')) && len) {     /* not to be read */
                char hide[64];
                if (len > 64) len = 64;
                mem_set(hide, (u8)*v >= ' ' ? *v : '-', len);
                icon_line(ic, x, y, hide, len, ink, paper);
            } else
                icon_line(ic, x, y, s, len, ink, paper);
        }
        if (long_one) set_clip(old);
    }
edge:
    if (f & I_BORDER)
        frame((box){ ic->b.x0 + ox, ic->b.y0 + oy, ic->b.x1 + ox, ic->b.y1 + oy },
              f & I_SHADED ? 2 : f & I_FONT ? 7 : f >> 24 & 15);
}

/* ---- borders ---- */

/* The part of a bar that its slider covers. */
box slider_box(const window *w, int part)
{
    box b = part_box(w, part);
    int up = part == P_VBAR, room, all, seen, at, size;
    if (b.x0 >= b.x1) return b;
    b.x0 += 2 * W->dx; b.x1 -= 2 * W->dx; b.y0 += 2 * W->dy; b.y1 -= 2 * W->dy;
    room = up ? b.y1 - b.y0 : b.x1 - b.x0;
    all = up ? w->extent.y1 - w->extent.y0 : w->extent.x1 - w->extent.x0;
    seen = up ? w->vis.y1 - w->vis.y0 : w->vis.x1 - w->vis.x0;
    at = up ? w->sy - seen - w->extent.y0 : w->sx - w->extent.x0;
    if (all <= 0 || room <= 0) return b;
    while (all > 0x7FFF) { all >>= 1; seen >>= 1; at >>= 1; }
    size = room * seen / all;
    if (size < 24) size = 24;
    if (size > room) size = room;
    at = all > seen ? (room - size) * at / (all - seen) : 0;
    if (up) { b.y0 += at & -W->dy; b.y1 = b.y0 + (size & -W->dy); }
    else { b.x0 += at & -W->dx; b.x1 = b.x0 + (size & -W->dx); }
    return b;
}

static void tool(const window *w, int part, u32 paper)
{
    box b = part_box(w, part);
    u32 ink = w->colour[0] & 15;
    int dx = W->dx, dy = W->dy, x, y, i;
    if (empty(&b)) return;
    box c = both(b, W->clip);
    if (empty(&c)) return;
    fill(b, paper);
    frame(b, ink);
    x = (b.x0 + b.x1) / 2 & -dx;
    y = (b.y0 + b.y1) / 2 & -dy;
    switch (part) {
    case P_BACK:                                /* one behind another */
        frame((box){ x - 4, y - 4, x + 12, y + 12 }, ink);
        fill((box){ x - 12, y - 12, x + 4, y + 4 }, 0);
        frame((box){ x - 12, y - 12, x + 4, y + 4 }, ink);
        break;
    case P_CLOSE:
        for (i = 0; i < 2; i++) {
            draw_line(x - 10 + i * dx, y - 8, x + 8 + i * dx, y + 8, ink);
            draw_line(x - 10 + i * dx, y + 8, x + 8 + i * dx, y - 8, ink);
        }
        break;
    case P_TOGGLE:
        frame((box){ x - 12, y - 12, x + 12, y + 12 }, ink);
        if (!(w->flags & W_FULL)) fill((box){ x - 12, y - 12, x, y }, ink);
        break;
    case P_SIZE:
        frame((box){ x - 12, y - 12, x + 12, y + 12 }, ink);
        frame((box){ x - 12, y, x, y + 12 }, ink);
        break;
    case P_UP: case P_DOWN:
        for (i = 0; i < 16; i += dy) {
            int h = part == P_UP ? y + 8 - i - dy : y - 8 + i;
            fill((box){ x - (i & -dx) , h, x + (i & -dx) + dx, h + dy }, ink);
        }
        break;
    case P_LEFT: case P_RIGHT:
        for (i = 0; i < 16; i += dx) {
            int h = part == P_LEFT ? x - 8 + i : x + 8 - i - dx;
            fill((box){ h, y - (i & -dy), h + dx, y + (i & -dy) + dy }, ink);
        }
        break;
    case P_VBAR: case P_HBAR:
        b = slider_box(w, part);
        fill(b, w->colour[5] & 15);
        frame(b, ink);
        break;
    case P_TITLE: {
        icon t = { { 0, 0, b.x1 - b.x0, BAR }, w->title_flags, { 0, 0, 0 } };
        const char *s;
        u32 n;
        int at;
        mem_copy(t.data, w->title, 12);
        t.flags &= ~0xF000;
        icon_text(&t, &s, &n);
        if (!(t.flags & I_TEXT)) break;
        t.flags |= I_VCENTRE;
        if (text_width(&t, s, n) > b.x1 - b.x0 - 8) t.flags &= ~I_HCENTRE;
        at = b.x0 + text_start(0, &t, b.x1 - b.x0, s, n);
        box old = W->clip, in = { b.x0 + dx, b.y0, b.x1 - dx, b.y1 };
        in = both(in, old);
        if (empty(&in)) break;
        set_clip(in);
        icon_line(&t, at, b.y0 + BAR / 2 + 16, s, n, ink, paper);
        set_clip(old);
        break;
    }
    default:
        break;
    }
}
/* All but the work area, inside the clip. */
void draw_border(const window *w)
{
    static const s8 parts[] = { P_BACK, P_CLOSE, P_TITLE, P_TOGGLE, P_SIZE,
                                P_UP, P_DOWN, P_LEFT, P_RIGHT };
    box o = outline(w);
    u32 paper = W->caret == w || (W->caret && W->caret->owner == w->owner && (w->flags & W_PANE))
        ? w->colour[6] & 15 : w->colour[1] & 15;
    if (w->colour[0] == 255) return;
    frame((box){ o.x0, o.y0, o.x1, w->vis.y1 + W->dy }, w->colour[0] & 15);
    frame((box){ w->vis.x0 - W->dx, w->vis.y0 - W->dy, w->vis.x1 + W->dx, w->vis.y1 + W->dy }, ~0u);
    for (u32 i = 0; i < sizeof parts; i++)
        tool(w, parts[i], parts[i] == P_TITLE ? paper : w->colour[1] & 15);
    tool(w, P_VBAR, w->colour[4] & 15);
    tool(w, P_HBAR, w->colour[4] & 15);
    if ((w->flags & W_VBAR) && (w->flags & W_HBAR) && !(w->flags & W_SIZE))
        fill((box){ w->vis.x1 + W->dx, o.y0 + W->dy, o.x1 - W->dx, w->vis.y0 - W->dy }, w->colour[1] & 15);
}

/* ---- the pointer ---- */

void wimp_pointer(int on)
{
    static const char arrow[] =                 /* 16 wide */
        "11              " "121             " "1221            " "12221           "
        "122221          " "1222221         " "12222221        " "122222221       "
        "1222222221      " "122222111111    " "12212221        " "121 12221       "
        "11  12221       " "     12221      " "     12221      " "      111       ";
    u8 image[128], block[12] = { 0, 1, 4, 16, 0, 0 };
    if (on) {
        /* Mode 23 has pointers of black (1) and white (3), and their pixels are
         * four of its own wide: half of the columns, and each row twice. */
        int mono = (BLOCK(36) & 0x7F) == 23;
        mem_set(image, 0, sizeof image);
        for (int i = 0; i < 256; i++) {
            u32 c = arrow[i] == ' ' ? 0 : arrow[i] == '1' ? 1 : mono ? 3 : 2;
            int x = i & 15, y = i >> 4;
            if (!mono) image[y * 4 + x / 4] |= c << 2 * (x & 3);
            else if (!(x & 1))
                image[y * 8 + x / 8] |= c << (x & 6), image[y * 8 + 4 + x / 8] |= c << (x & 6);
        }
        if (mono) block[3] = 32;
        u32 a = (u32)image;
        for (int i = 0; i < 4; i++) block[6 + i] = a >> 8 * i;
        os(OS_Word, 21, (u32)block, 0, 0);
    }
    os(OS_Byte, 106, on ? 1 : 0, 0, 0);
}
