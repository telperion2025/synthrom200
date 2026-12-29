/* SPDX-License-Identifier: Apache-2.0
 * keys.c - from the keys to characters: Shift and Ctrl with the function keys,
 * what OS_Byte 4, 219 and 221 to 228 make of them, cursor editing with the
 * arrows and Copy, and OS_ReadLine.
 *
 * Written from the public RISC OS 2 descriptions only.
 *
 * The keyboard buffer has characters below &80 and codes of keys from there
 * on; a character above that was made with Alt, and has a bit in LITERAL.
 */
#include "kernel.h"
#include "hooks.h"

#define HEAD     BYTE(0x1684)                   /* the next one to read */
#define COUNT    BYTE(0x1688)
#define SHIFTS   BYTE(0x168C)                   /* 1: Shift, 4: Ctrl */
#define BUFFER   ((volatile u8 *)0x1690)
#define LITERAL  WORD(0x16F0)                   /* KA_LITERAL, KA_LAST of ../irq.h */
#define LAST     BYTE(0x16F7)
#define KEY_POS  WORD(0x01807508)               /* OW_KEYPOS and OW_KEYLEN */
#define KEY_LEN  WORD(0x0180750C)
#define BY(n)    BYTE(0x018006EA + (n))         /* a variable of OS_Byte */
enum { ROOM = 32, COPY = 0x8B, LEFT, RIGHT, DOWN, UP, TAB_KEY = 0x26 };
#define NONE     (~0u)
#define SOFT     0x100u

static struct {
    u32 pending;                                /* + 1: it comes after a 0 */
    int x, y;                                   /* the input cursor */
    u8 on;                                      /* there is one */
} C __attribute__((section(".kernel_bss")));

/* ---- cursor editing ---- */

/* The text window at &780: left, bottom, right, top */
#define W_LEFT   ((int)BLOCK(8))
#define W_BOTTOM ((int)BLOCK(12))
#define W_RIGHT  ((int)BLOCK(16))
#define W_TOP    ((int)BLOCK(20))

int copy_cursor(u32 *x, u32 *y)
{
    *x = C.x;
    *y = C.y;
    return C.on;
}
/* A carriage return or a new mode ends it. */
void k_copy_end(void)
{
    if (!C.on) return;
    k_hide_cursor();
    C.on = 0;
}
/* The text has moved up by a row, or down.  The input cursor goes with it. */
void k_scrolled(u32 down)
{
    if (CHANGED[0]) k_changed(W_TOP, W_BOTTOM, -2);
    if (!down && C.y > W_TOP) C.y--;
    if (down && C.y < W_BOTTOM) C.y++;
}
static void move(u32 key)
{
    k_hide_cursor();
    if (!C.on) {
        C.x = CUR_X;
        C.y = CUR_Y;
        C.on = 1;
    }
    if (C.x < W_LEFT || C.x > W_RIGHT) C.x = W_LEFT;    /* there is another window */
    if (C.y < W_TOP || C.y > W_BOTTOM) C.y = W_TOP;
    if (key == LEFT && --C.x < W_LEFT) C.x = W_RIGHT, key = UP;
    if (key == RIGHT && ++C.x > W_RIGHT) C.x = W_LEFT, key = DOWN;
    if (key == UP && --C.y < W_TOP) C.y = W_BOTTOM;
    if (key == DOWN && ++C.y > W_BOTTOM) C.y = W_TOP;
}
/* The character at the input cursor, or at the only one; 0: none is like it */
static u32 read_char(void)
{
    u32 x = C.on ? (u32)C.x : CUR_X, y = C.on ? (u32)C.y : CUR_Y, h = VD_CELLH;
    u32 row, i, c, bits = 1u << VD_BPC;
    u8 shape[8];
    k_hide_cursor();
    if (x >= COLS || y >= ROWS) return 0;
    const u8 *at = (const u8 *)SCREEN + y * h * BPR + x * bits;
    u32 back = VD(0x034);                       /* VD_TBW */
    for (row = 0; row < 8; row++, at += h == 16 ? BPR * 2 : BPR) {
        u32 s = 0;
        for (i = 0; i < 8 * bits; i++)          /* the leftmost pixel is in the low bits */
            if ((at[i >> 3] ^ back >> (i & 24)) >> (i & 7) & 1) s |= 0x80u >> (i >> VD_BPC);
        shape[row] = s;
    }
    for (c = 32; c < 256; c++)
        if (c != 127 && !mem_cmp(shape, (const u8 *)0x7400 + (c - 32) * 8, 8)) return c;
    return 0;
}

/* ---- the buffer ---- */

void keys_reset(void)
{
    static const u8 first[8] = { 1, 0xD0, 0xE0, 0xF0, 1, 0x80, 0x90, 0 };
    u32 i;
    for (i = 0; i < 8; i++) BY(221 + i) = first[i];
    BY(219) = 9;
    C.pending = 0;
    C.on = 0;
}
/* For the desktop: every key gives its own code.  For programs: as usual */
void desktop_keys(int on)
{
    u32 i;
    k_copy_end();
    keys_reset();
    BY(237) = on ? 2 : 0;
    if (!on) return;
    BY(219) = 0x8A;
    for (i = 0; i < 8; i++) BY(221 + i) = i < 4 ? 0xC0 + 16 * i : 0x40 + 16 * i;
}

/* A key was pressed: c = its character or code; literal: made with Alt.  With
 * IRQs off, on any stack */
void k_typed(u32 c, u32 key, u32 literal)
{
    static const u8 keypad[11] = { 0xCD, COPY, DOWN, 0x9E, LEFT, 0, RIGHT, 30, UP, 0x9F, 127 };
    u32 at, shifts = SHIFTS, from_pad, r[11];
    if (key == 0x22 || key == 0x0E) {           /* Num Lock, Scroll Lock */
        SHIFTS = shifts ^ (key == 0x22 ? 32 : 64);
        return;
    }
    if (BY(201)) return;
    from_pad = key - 0x23 < 3 || key - 0x37 < 4 || key - 0x48 < 4 || key - 0x5A < 3 || key - 0x65 < 3;
    if (from_pad && !literal) {
        at = c == '.' ? 10 : c - '0';
        if (shifts & 32 && at < 11) {
            if (!(c = keypad[at])) return;
        } else c = (c - 48 + BY(238)) & 0xFF;
    }
    if (!literal) {
        if (key == TAB_KEY) c = BY(219);
        else if (shifts & 4 && c < 0x80) {
            if (c - 'a' < 26) c -= 32;
            if (c - '@' < 32) c &= 31;
        }
        if (c - 0xA3 < 2) literal = 1;          /* the pound and currency signs */
        else if (c >= 0x80 && !(c - COPY < 5 && BY(237) != 2)) {
            if (from_pad && BY(254)) shifts = 0;
            if (shifts & 1) c ^= 0x10;
            if (shifts & 4) c ^= 0x20;
        }
    }
    r[0] = c;
    r[1] = r[10] = 0;
    if (hook(0x14, r)) goto entered;
    c = r[0] & 0xFF;
    if (COUNT >= ROOM) { os_event(1, 0, c); return; }
    at = (HEAD + COUNT) % ROOM;
    BUFFER[at] = c;
    LITERAL = (LITERAL & ~(1u << at)) | literal << at;
    COUNT++;
entered:
    os_event(2, 0, c);
}

/* The next character of the buffer; NONE, or SOFT + n: the text of key n */
u32 k_next_key(void)
{
    for (;;) {
        u32 c, literal, value, i, r[11];
        if (C.pending) {
            c = C.pending - 1;
            C.pending = 0;
            return c;
        }
        if (BY(177)) {                          /* from the serial port; 181: as they are */
            if ((c = k_serial_next()) == NONE) return NONE;
            LAST = literal = BY(181) != 0;
        } else {
            r[1] = r[10] = 0;
            if (hook(0x15, r)) {
                if (r[10] & CARRY) return NONE;
                c = r[2] & 0xFF;
                LAST = literal = 0;
                goto got;
            }
            if (!COUNT) return NONE;
            c = BUFFER[HEAD];
            LAST = literal = LITERAL >> HEAD & 1;
            HEAD = (HEAD + 1) % ROOM;
            COUNT--;
        }
    got:
        if (literal) return c;
        if (c < 0x80) {
            if (!c) for (i = 221; i < 229; i++) if (BY(i) == 2) C.pending = 1;
            return c;
        }
        if (c - COPY < 5 && BY(237) != 2) {
            if (BY(237)) return c - COPY + 135;
            if (VD_FLAGS & 1) continue;         /* not in VDU 5 mode */
            if (c != COPY) { move(c); continue; }
            if (!C.on) continue;
            if ((c = read_char())) { move(RIGHT); return c; }
            os(0x100 + 7, 0, 0, 0, 0);
            continue;
        }
        value = BY(c >= 0xC0 ? 221 + (c >> 4) - 12 : 225 + (c >> 4) - 8);
        if (!value) continue;
        if (value == 1) return SOFT | (c & 15);
        if (value == 2) { C.pending = c + 1; return 0; }
        return ((c & 15) + value) & 0xFF;
    }
}

/* ---- OS_Byte ---- */

/* r = r1 and r2 */
void k_byte(u32 *r, u32 code)
{
    u32 flags = VD_FLAGS, left;
    switch (code) {
    case 117:                                   /* how the screen is used */
        r[0] = (flags & 4) >> 2 | (flags & 16) >> 2 | (flags & 1) << 5 | (flags & 2) << 6 | (C.on ? 0x40 : 0);
        if (W_LEFT || W_TOP || W_RIGHT != (int)COLS - 1 || W_BOTTOM != (int)ROWS - 1) r[0] |= 8;
        break;
    case 134: case 165:                         /* the input cursor, the output cursor */
        left = code == 134 && C.on;
        r[0] = (left ? C.x : (int)CUR_X) - W_LEFT;
        r[1] = (left ? C.y : (int)CUR_Y) - W_TOP;
        break;
    case 135:
        r[0] = read_char();
        r[1] = BLOCK(36);
        break;
    case 216:                                   /* what is left of a function key */
        left = KEY_POS < KEY_LEN ? KEY_LEN - KEY_POS : 0;
        code = ((left & r[1]) ^ r[0]) & 0xFF;
        if (code < left) KEY_LEN = KEY_POS + code;
        r[0] = left;
        r[1] = BY(217);
    }
}

/* ---- OS_ReadLine ---- */

/* r0 = buffer, with bit 31 set: characters that are not allowed are not echoed,
 * bit 30: r4 is echoed for those that are; r1 = how many fit, r2, r3 = lowest
 * and highest one */
const oserror *k_readline(swi_frame *f)
{
    u8 *to = (u8 *)(f->r0 & 0x3FFFFFFF);
    u32 r[11], n = 0, c;
    for (;;) {
        const oserror *e = swi(OS_ReadC, r);
        if (e) return e;
        c = r[0] & 0xFF;
        if (r[10] & CARRY || c == 13 || c == 10) break;
        if (c == 8 || c == 127) {
            if (!n) continue;
            n--;
            c = 127;
        } else if (c == 21) {
            for (; n; n--) os(OS_WriteC, 127, 0, 0, 0);
            continue;
        } else if (c < (f->r2 & 0xFF) || c > (f->r3 & 0xFF)) {
            if (f->r0 >> 31) continue;
        } else if (n >= f->r1) c = 7;
        else {
            to[n++] = c;
            if (f->r0 >> 30 & 1) c = f->r4 & 0xFF;
        }
        os(OS_WriteC, c, 0, 0, 0);
    }
    f->lr &= ~CARRY;
    if (r[10] & CARRY) f->lr |= CARRY;
    else os(OS_NewLine, 0, 0, 0, 0);
    to[n] = 13;
    f->r0 = (u32)to;
    f->r1 = n;
    return 0;
}
