/* SPDX-License-Identifier: Apache-2.0
 * teletext.c - mode 7: 40 by 25 characters, whose colours, height and
 * graphics come from codes 128 to 159 among them.
 *
 * Written from the public RISC OS 2 descriptions and the published teletext
 * standard only.  The screen has 640 by 250 pixels of 4 bits.  What each cell
 * holds is after them, in the same bank of screen memory, so a row can be
 * drawn again when a code in it changes.  Colours 8 to 15 are pairs that flash.
 */
#include "kernel.h"
#include "hooks.h"
#include "screen.h"

enum { WIDE = 40, HIGH = 25, LINE = 320 };
struct page {                                   /* a new mode clears it */
    u8 cell[HIGH][WIDE];                        /* 0 is a space */
    u8 kind[HIGH];                              /* ALONE, UPPER, LOWER */
    u8 pair[8];                                 /* 0, or foreground + 8 * background */
};
enum { ALONE, UPPER, LOWER, NONE };             /* rows of characters of double height */
#define P (*(struct page *)(SCREEN + HIGH * 10 * LINE))
#define PALETTE(n) WORD(0x1B00 + 4 * (n))

static u32 control(u32 c) { return c && !(c & 0x60); }

/* The colour for pixels that change from fore to back */
static u32 flashing(u32 fore, u32 back)
{
    u32 key = fore + 8 * back, i;
    if (!key || fore == back) return fore;
    for (i = 0; P.pair[i] != key; i++) {
        if (P.pair[i] && i < 7) continue;
        P.pair[i] = key;
        PALETTE(8 + i) = 1u << 31 | (PALETTE(back) & 0xFFF) << 16 | (PALETTE(fore) & 0xFFF);
        WORD(VIDC) = (8 + i) << 26 | (PALETTE(X.second ? back : fore) & 0xFFF);
        break;
    }
    return 8 + i;
}
/* Row n of 10 of character c, 8 pixels: how = 0 for letters, 1 for graphics,
 * 3 for separated ones */
static u32 shape(u32 c, u32 how, u32 n)
{
    static const u8 arrows[] = "\x08\x10\x3E\x10\x08\0\0\0" /* [ left */
                               "\x40\x40\x40\x4C\x42\x04\x0E\0"        /* \ half */
                               "\x08\x04\x3E\x04\x08\0\0\0"            /* ] right */
                               "\x08\x1C\x2A\x08\x08\0\0\0"            /* ^ up */
                               "\x24\x24\x7E\x24\x7E\x24\x24\0"        /* _ hash */
                               "\0\0\0\x7E\0\0\0\0"                    /* ` line */
                               "\x40\x40\x42\x46\x4A\x0E\x02\0"        /* { quarter */
                               "\x14\x14\x14\x14\x14\x14\x14\0"        /* | two lines */
                               "\x60\x10\x62\x16\x6A\x0E\x02\0"        /* } three quarters */
                               "\0\x08\0\x3E\0\x08\0";                 /* ~ divide */
    c &= 0x7F;
    if (how && c & 0x20) {
        u32 at = n < 3 ? 0 : n < 7 ? 2 : 4, bits = ((c & 0x1F) | (c & 0x40) >> 1) >> at & 3;
        bits = (bits & 1 ? 0xF0 : 0) | (bits & 2 ? 0x0F : 0);
        if (how == 3) bits = n == 2 || n == 6 || n == 9 ? 0 : bits & 0x77;
        return bits;
    }
    if (c == 127) return 0xFF;
    if (!n-- || n == 8) return 0;
    if (c - '[' < 6) return arrows[(c - '[') * 8 + n];
    if (c >= '{') return arrows[(c - '{' + 6) * 8 + n];
    return BYTE(0x03874400 + ((c == '#' ? 0xA3 : c) - 32) * 8 + n);
}
/* Draws row y from column x on: until last, and as long as what is shown may
 * depend on that one. */
static void draw(u32 y, u32 x, u32 last)
{
    static const u32 spread[16] = {
        0x00000000, 0xFF000000, 0x00FF0000, 0xFFFF0000, 0x0000FF00, 0xFF00FF00, 0x00FFFF00, 0xFFFFFF00,
        0x000000FF, 0xFF0000FF, 0x00FF00FF, 0xFFFF00FF, 0x0000FFFF, 0xFF00FFFF, 0x00FFFFFF, 0xFFFFFFFF };
    const u8 *row = P.cell[y];
    u32 fore = 7, back = 0, how = 0, apart = 0, tall = 0, flash = 0, hidden = 0, hold = 0;
    u32 kept = 0, kept_how = 0, i, n;
    for (i = 0; i < WIDE; i++) {
        u32 c = row[i], code = control(c) ? c & 31 : 32, show = c, show_how = how ? how | apart : 0;
        switch (code) {                         /* these work at once */
        case 0x09: flash = 0; break;
        case 0x0C: if (tall) kept = 0; tall = 0; break;
        case 0x18: hidden = 1; break;
        case 0x19: apart = 0; break;
        case 0x1A: apart = 2; break;
        case 0x1C: back = 0; break;
        case 0x1D: back = fore; break;
        case 0x1E: hold = 1; break;
        }
        if (code < 32) {
            show = hold && how ? kept : 0;
            show_how = kept_how;
        } else if (how && c & 0x20) {
            if (i > last) return;
            kept = c;
            kept_how = show_how;
        } else if (!c && i > last) return;
        if (i >= x) {
            u32 *at = (u32 *)(SCREEN + y * 10 * LINE + i * 8);
            u32 b = back * 0x11111111, f = (flash ? flashing(fore, back) : fore) * 0x11111111 ^ b;
            if (hidden || !show || (P.kind[y] == LOWER && !tall)) f = 0;
            for (n = 0; n < 10; n++, at += LINE / 4) {
                u32 s = f ? shape(show, show_how, tall ? (n >> 1) + (P.kind[y] == LOWER ? 5 : 0) : n) : 0;
                at[0] = (spread[s >> 4] & f) ^ b;
                at[1] = (spread[s & 15] & f) ^ b;
            }
        }
        switch (code) {                         /* and these for the next cell */
        case 1: case 2: case 3: case 4: case 5: case 6: case 7:
            fore = code; how = hidden = kept = 0; break;
        case 0x11: case 0x12: case 0x13: case 0x14: case 0x15: case 0x16: case 0x17:
            fore = code & 7; how = 1; hidden = 0; break;
        case 0x08: flash = 1; break;
        case 0x0D: if (!tall) kept = 0; tall = 1; break;
        case 0x1F: hold = 0; break;
        }
    }
}
/* What rows from y on are, and draws those that have become something else */
static void find_kinds(u32 y)
{
    u32 above = y ? P.kind[y - 1] : ALONE, kind, x;
    for (; y < HIGH; y++) {
        kind = ALONE;
        if (above == UPPER) kind = LOWER;
        else for (x = 0; x < WIDE; x++) if (P.cell[y][x] == 0x8D) kind = UPPER;
        above = kind;
        if (kind == P.kind[y]) continue;
        P.kind[y] = kind;
        draw(y, 0, WIDE);
    }
}
static void set(u32 x, u32 y, u32 c)
{
    u32 was = P.cell[y][x];
    P.cell[y][x] = c;
    draw(y, x, control(was) || control(c) ? WIDE : x);
    if (was == 0x8D || c == 0x8D) find_kinds(y);
}
/* Character c at the text cursor.  Three have other codes than in ASCII. */
void k_teletext(u32 c)
{
    if (CHANGED[0]) k_changed(0, 0, -1);
    set(CUR_X, CUR_Y, c == '#' ? '_' : c == '_' ? '`' : c == '`' ? '#' : c == ' ' ? 0 : c);
}
void teletext_blank(u32 x, u32 y) { set(x, y, 0); }
u32 teletext_char(u32 x, u32 y)
{
    u32 c = P.cell[y][x];
    return c == '_' ? '#' : c == '`' ? '_' : c == '#' ? '`' : c ? c : ' ';
}
static void window_again(void)
{
    int y;
    for (y = W_TOP; y <= W_BOTTOM; y++) { P.kind[y] = NONE; }
    find_kinds(W_TOP);
}
/* The pixels of the window are about to go up a line, or down. */
void teletext_scroll(u32 down)
{
    int y, n = W_BOTTOM - W_TOP, wide = W_RIGHT - W_LEFT + 1;
    for (y = 0; y < n; y++) {
        int to = down ? W_BOTTOM - y : W_TOP + y, from = down ? to - 1 : to + 1;
        mem_copy(&P.cell[to][W_LEFT], &P.cell[from][W_LEFT], wide);
        P.kind[to] = wide == WIDE ? P.kind[from] : NONE;
    }
}
/* The pixels of rows from to to of the window have been wiped. */
void k_teletext_blank(int from, int to)
{
    int y, wide = W_RIGHT - W_LEFT + 1;
    for (y = from; y <= to; y++) {
        mem_set(&P.cell[y][W_LEFT], 0, wide);
        P.kind[y] = wide == WIDE ? ALONE : NONE;
    }
    if (wide == WIDE && !from && to == HIGH - 1) mem_set(P.pair, 0, 8);
    else find_kinds(W_TOP);
}
void teletext_sideways(u32 left)
{
    int y, n = W_RIGHT - W_LEFT;
    for (y = W_TOP; y <= W_BOTTOM; y++) {
        u8 *at = &P.cell[y][W_LEFT];
        if (left) mem_copy(at, at + 1, n);
        else mem_copy(at + 1, at, n);
        at[left ? n : 0] = 0;
    }
    window_again();
}
