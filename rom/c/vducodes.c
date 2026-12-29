/* SPDX-License-Identifier: Apache-2.0
 * vducodes.c - the text and the graphics cursor and what moves them, VDU 5
 * characters, and VDU 23,7, 23,8, 23,16 and 23,17,7.
 *
 * Written from the public RISC OS 2 descriptions only.  ../vdu.h calls these
 * functions, and prints characters itself while VD_HOLD is 0.
 */
#include "kernel.h"
#include "hooks.h"
#include "screen.h"

/* VD_HOLD: what VDU 23,16 sets, and PENDING */
enum { PROTECT = 1, LEFTWARDS = 2, UPWARDS = 4, TURNED = 8, NO_SCROLL = 16, STAY = 32, NO_EDGE = 64,
       PENDING = 0x100 };                       /* a new line is due */
#define SIZE    ((int *)&VD(0x0D0))             /* VD_CHARS: of VDU 5 characters: x, y; */
#define SPACE   ((int *)&VD(0x0D8))             /* and how far apart they are */
#define WIN     ((int *)&VD(0x050))             /* VD_WL: left, bottom, right, top */
#define POINT   ((int *)&VD(0x060))             /* VD_P0: x, y */
#define GRAPHIC (VD_FLAGS & 1)

/* Axis 0 is X, the way of the text; 1 is Y, from line to line. */
static u32 vertical(u32 axis) { return axis ^ (HOLD >> 3 & 1); }
/* 1: that way is right or down; -1: left or up */
static int sign(u32 v) { return HOLD & (v ? UPWARDS : LEFTWARDS) ? -1 : 1; }

static void put(u32 v, int at)
{
    if (v) { CUR_Y = at; BYTE(0x74) = at * VD_CELLH; }
    else { CUR_X = at; BYTE(0x70) = at; }
}
/* The edge of the window where axis v starts, if s = 1, or ends */
static int text_edge(u32 v, int s) { return v ? s > 0 ? W_TOP : W_BOTTOM : s > 0 ? W_LEFT : W_RIGHT; }
static int graphic_edge(u32 v, int s)
{
    return v ? s > 0 ? WIN[3] : WIN[1] + SIZE[1] - 1 : s > 0 ? WIN[0] : WIN[2] - SIZE[0] + 1;
}
/* One character or line on (d = 1) or back (-1) */
static void move(u32 axis, int d)
{
    u32 v = vertical(axis);
    int s = d * sign(v), at;
    if (GRAPHIC) {
        at = POINT[v] + (v ? -s : s) * SPACE[v];
        if (!(HOLD & NO_EDGE) && (v ? s > 0 ? at < WIN[1] : at > WIN[3] : s > 0 ? at > WIN[2] : at < WIN[0])) {
            POINT[v] = graphic_edge(v, s);
            if (!axis) move(1, d);
        } else POINT[v] = at;
        return;
    }
    at = (v ? CUR_Y : CUR_X) + s;
    if (s > 0 ? at > text_edge(v, -1) : at < text_edge(v, 1)) {
        if (!axis || HOLD & NO_SCROLL) at = text_edge(v, s);
        else {
            if (d > 0 && VD_FLAGS & 16) k_paged();
            scroll(0, (v ? 2 : 0) + (s > 0), 0);
            return;
        }
        put(v, at);
        if (!axis) move(1, d);
        return;
    }
    put(v, at);
}
static void start_of(u32 axis)
{
    u32 v = vertical(axis);
    if (GRAPHIC) POINT[v] = graphic_edge(v, sign(v));
    else put(v, text_edge(v, sign(v)));
}
/* VDU 8 to 11, 13, 30, 31 and 127.  Or 0: the new line that is due, if there
 * is one; 1: after a character; 2: the text cursor goes home. */
void k_cursor(u32 code, const u8 *b)
{
    u32 due = HOLD & PENDING, v, n;
    HOLD &= ~PENDING;
    if (due && !GRAPHIC) {
        if (code == 0 || code == 9) { move(0, 1); return; }
        if (code == 8 || code == 127) return;
    }
    switch (code) {
    case 1:
        if (HOLD & STAY) return;
        v = vertical(0);
        if (!GRAPHIC && HOLD & PROTECT && (int)(v ? CUR_Y : CUR_X) == text_edge(v, -sign(v))) {
            HOLD |= PENDING;
            return;
        }
        /* fall through */
    case 9: move(0, 1); break;
    case 2:
        for (v = 0; v < 2; v++) put(v, text_edge(v, sign(v)));
        return;
    case 8: case 127: move(0, -1); break;
    case 10: move(1, 1); break;
    case 11: move(1, -1); break;
    case 13: k_copy_end(); start_of(0); break;
    case 31:
        if (!GRAPHIC) {
            for (n = 0; n < 2; n++) {
                v = vertical(n);
                if (b[n] > (v ? W_BOTTOM - W_TOP : W_RIGHT - W_LEFT)) return;
            }
            for (n = 0; n < 2; n++) {
                v = vertical(n);
                put(v, text_edge(v, sign(v)) + sign(v) * b[n]);
            }
            return;
        }
        /* fall through */
    case 30:
        start_of(0);
        start_of(1);
        if (code == 31)
            for (n = 0; n < 2; n++) {
                v = vertical(n);
                POINT[v] += (v ? -sign(v) : sign(v)) * SPACE[v] * b[n];
            }
        break;
    }
    if (GRAPHIC) {
        VD(0x078) = (POINT[0] << VD_XEIG) - VD_ORGX;        /* VD_EX, VD_EY */
        VD(0x07C) = (POINT[1] << VD_YEIG) - VD_ORGY;
    }
}

/* A character in VDU 5 mode, with its top left corner at the point; 127: its
 * place is wiped. */
void k_draw_graphic(u32 c)
{
    const u8 *shape = (const u8 *)0x7400 + (c - 32) * 8;
    int w = SIZE[0], h = SIZE[1], y, i, from;
    draw_colour_as(c == 127 ? 0 : VD(0x040), VD(c == 127 ? 0x03C : 0x038));     /* VD_GBW; VD_GFA, VD_GFW */
    for (y = 0; y < h; y++) {
        u32 row = c == 127 ? 0xFF : shape[h == 8 ? y : y * 8 / h] ;
        for (i = 0, from = -1; i <= 8; i++, row <<= 1)
            if (row & 0x80) { if (from < 0) from = i; }
            else if (from >= 0) {
                int x0 = from, x1 = i;
                if (w != 8) { x0 = x0 * w / 8; x1 = x1 * w / 8; }
                if (x1 > x0) draw_span(POINT[0] + x0, POINT[0] + x1 - 1, POINT[1] - y);
                from = -1;
            }
    }
}
/* VDU 23,17,7: what (2: size, 4: spacing), x; y; */
void char_size(const u8 *b)
{
    u32 i;
    for (i = 0; i < 2; i++) {
        int n = b[1 + 2 * i] | b[2 + 2 * i] << 8;
        if (b[0] & 2 && n) SIZE[i] = n;
        if (b[0] & 4) SPACE[i] = n;
    }
}

/* n bytes of the background from at on */
static void blank(u8 *at, u32 n) { mem_set(at, VD(0x034), n); }         /* VD_TBW */

/* The text window (all = 0) or the screen goes right, left, down or up by a
 * character; or right or left by a byte, if byte is 1. */
void scroll(u32 all, u32 how, u32 byte)
{
    u32 kept[4], *w = (u32 *)&BLOCK(8), y, i, n, wide;
    for (i = 0; i < 4; i++) kept[i] = w[i];
    if (all) { w[0] = w[3] = 0; w[1] = ROWS - 1; w[2] = COLS - 1; }
    if (how & 2) vdu_scroll(!(how & 1));
    else {
        if (CHANGED[0]) k_changed(W_TOP, W_BOTTOM, -2);
        if (TELETEXT) teletext_sideways(how);
        else {
            n = byte ? 1 : 1u << VD_BPC;
            wide = (W_RIGHT - W_LEFT + 1) << VD_BPC;
            u8 *at = (u8 *)SCREEN + W_TOP * VD_CELLH * BPR + (W_LEFT << VD_BPC);
            for (y = (W_BOTTOM - W_TOP + 1) * VD_CELLH; y; y--, at += BPR) {
                if (how) mem_copy(at, at + n, wide - n);
                else mem_copy(at + n, at, wide - n);
                blank(how ? at + wide - n : at, n);
            }
        }
    }
    for (i = 0; i < 4; i++) w[i] = kept[i];
}
/* VDU 23,7: extent, direction, movement.  4 to 7: along X and Y */
void scroll_code(const u8 *b)
{
    u32 how = b[1];
    if (how > 7) return;
    if (how >= 4) {
        u32 v = vertical(how >> 1 & 1);
        how = (v ? 2 : 0) + ((how & 1) ^ (sign(v) < 0));
    }
    scroll(b[0] & 1, how, b[2] & 1);
}

/* VDU 23,8: clears a block, from one place to another as if by printing */
void clear_block(const u8 *b)
{
    u32 vx = vertical(0), i, n;
    int size[2], cur[2], pos[2], at, end;
    for (i = 0; i < 2; i++) {
        u32 v = i ^ vx;
        size[i] = v ? W_BOTTOM - W_TOP + 1 : W_RIGHT - W_LEFT + 1;
        cur[i] = ((int)(v ? CUR_Y : CUR_X) - text_edge(v, sign(v))) * sign(v);
    }
    for (i = 0; i < 2; i++) {
        int x = (b[i] & 3) == 0 ? 0 : (b[i] & 3) == 1 ? cur[0] : size[0];
        int y = b[i] >> 2 == 0 ? 0 : b[i] >> 2 == 1 ? cur[1] : size[1] - 1;
        x += (s8)b[2 + 2 * i];
        y += (s8)b[3 + 2 * i];
        if (x < 0) x = 0;
        if (x > size[0]) x = size[0];
        pos[i] = y * size[0] + x;
    }
    at = pos[0] < 0 ? 0 : pos[0];
    end = pos[1] > size[0] * size[1] ? size[0] * size[1] : pos[1];
    for (; at < end; at++) {
        int l[2] = { at % size[0], at / size[0] };
        u32 x = text_edge(0, sign(0)) + sign(0) * l[vx], y = text_edge(1, sign(1)) + sign(1) * l[!vx];
        if (TELETEXT) teletext_blank(x, y);
        else {
            u8 *p = (u8 *)SCREEN + y * VD_CELLH * BPR + (x << VD_BPC);
            for (n = VD_CELLH; n; n--, p += BPR) blank(p, 1u << VD_BPC);
        }
    }
    if (CHANGED[0]) k_changed(W_TOP, W_BOTTOM, -2);
}

/* ---- the VDU codes of the font manager ----
 * VDU 23,26 and VDU 25,&D0 to &D7 have a text after them, up to a control
 * character, or up to 0, 10 or 13.  VD_NEED is -1 until it has come. */
struct fonts {
    u8 paint, after;                            /* it is to be painted; its next byte is the
                                                 * number of a font */
    u8 set[8];                                  /* of VDU 23,26 */
    u8 handle[256];                             /* font manager's, for each of theirs */
    u32 n;
    char text[256];
};
#define T (*(struct fonts **)&VD(0x0E0))        /* VD_FONTS */

void vdu_fonts_reset(void) { T = 0; }
static int text_follows(u32 paint)
{
    if (!T) {
        if (!(T = get_room(sizeof *T))) return 0;
        mem_set(T, 0, sizeof *T);
    }
    T->paint = paint;
    T->after = 0;
    T->n = 0;
    VD(0) = ~0u;                                /* VD_NEED */
    return 1;
}
void k_font_plot(void) { text_follows(1); }
void k_font_text(u32 c)
{
    u32 r[11];
    if (T->paint && T->after) { c = T->handle[c]; T->after = 0; }
    else if (T->paint ? c && c != 10 && c != 13 : c >= 32) T->after = c == 26;
    else {
        T->text[T->n] = 0;
        VD(0) = 0;
        r[1] = (u32)T->text;
        if (T->paint) {
            r[2] = 16;                          /* OS units */
            r[3] = VD(0x078);
            r[4] = VD(0x07C);
            swi(Font_Paint, r);
            return;
        }
        r[2] = T->set[1] * (T->set[4] ? T->set[4] : 16);        /* 1/16 points */
        r[3] = T->set[1] * (T->set[5] ? T->set[5] : 16);
        r[4] = T->set[2];
        r[5] = T->set[3];
        if (swi(Font_FindFont, r)) return;
        T->handle[T->set[0]] = r[0];
        swi(Font_SetFont, r);
        return;
    }
    if (T->n < 255) T->text[T->n++] = c;
}
/* VDU 23,25 and 23,26: b = the bytes after 23 */
void font_code(const u8 *b)
{
    u32 r[11], i;
    if (b[0] == 26) {
        if (text_follows(0)) mem_copy(T->set, b + 1, 8);
    } else if (b[1] & 0x80) {
        r[1] = b[1] & 15;
        r[2] = b[2];
        r[3] = (VD_BPP > 1 ? 15 : VD_BPP ? 3 : 1) - r[2];       /* the colours that there are */
        if (r[3] > 14) r[3] = 14;
        for (i = 0; i < 2; i++) r[4 + i] = b[3 + 3 * i] << 8 | b[4 + 3 * i] << 16 | (u32)b[5 + 3 * i] << 24;
        swi(Font_SetPalette, r);
    } else {
        u8 list[10];
        mem_copy(list, b + 1, 8);
        list[0] = (1 << (b[1] & 7)) - 2;        /* colours between the two */
        list[8] = 0xFF;
        r[1] = (u32)list;
        swi(0x40095, r);                        /* Font_SetThresholds */
    }
}
