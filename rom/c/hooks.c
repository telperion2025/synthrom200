/* SPDX-License-Identifier: Apache-2.0
 * hooks.c - where the kernel asks others: the vectors for buffers and for what
 * the VDU drivers do not know, service calls and events; and the OS_Byte and
 * OS_Word codes that are rare, which end in a service call too.
 *
 * Written from the public RISC OS 2 descriptions only.
 */
#include "kernel.h"
#include "command.h"
#include "hooks.h"

#define BY(n)    BYTE(0x018006EA + (n))         /* a variable of OS_Byte */
#define IRQS_ON  WORD(0x01807D00)               /* IQ_ON, IQ_CLAIMED, IQ_FLAGS of ../irq.h */
#define CLAIMED  WORD(0x01807D1C)
#define CV_FLAGS WORD(0x01807F04)
#define SHIFTS   BYTE(0x168C)                   /* 1: Shift, 2: Caps Lock, 4: Ctrl, 8: Alt,
                                                 * 16: ShCaps, 32: Num Lock is off, 64: Scroll Lock */
#define PALETTE(n) WORD(0x1B00 + 4 * (n))       /* &BGR; with bit 31, the second one from bit 16 */
#define ERRORS   WORD(0x1A08)                   /* so far; a SWI that adds to them has failed */
#define SCREEN_BASE 0x02000000u                 /* where the hardware has it */

/* ---- vectors ---- */

/* The claimants of vector v get r[0-9] and C and V as in r[10] -> 1 if one
 * kept the call; r[] is what they left. */
u32 hook(u32 v, u32 *r)
{
    u32 was = CV_FLAGS, f = r[10], kept, errors = ERRORS;
    if (!CLAIMED || X.direct) return 0;
    CV_FLAGS = (f & CARRY ? 0xC0000000u : 0) ^ (f & OVERFLOW ? 0x40000000u : 0);
    kept = vector(v, r);
    CV_FLAGS = was;
    ERRORS = errors;
    return kept;
}
/* OS_Byte without asking them -> the flags */
static u32 direct(u32 *r)
{
    X.direct = 1;
    swi(OS_Byte, r);
    X.direct = 0;
    return r[10];
}
static void empty(u32 n)
{
    u32 r[11] = { 21, n };
    direct(r);
}
/* OS_Byte 138, 145, 152, 153, 128, 21 and 15 through InsV, RemV and CnpV -> 1
 * if that was all */
static void answer(swi_frame *f, u32 flags)
{
    f->lr = (f->lr & ~CARRY) | (flags & CARRY);
}
u32 k_buffer(swi_frame *f)
{
    u32 r[11] = { f->r2, f->r1 }, code = f->r0 & 0xFF, n = f->r1 & 0xFF;
    r[1] = n;
    r[10] = 0;
    if (!CLAIMED || X.direct) return 0;
    switch (code) {
    case 138: case 153:
        if (code == 153 && n < 2 && k_escape_char(r[0] & 0xFF)) { answer(f, 0); return 1; }
        if (hook(0x14, r)) { answer(f, r[10]); return 1; }
        f->r1 = r[1];
        f->r2 = r[0];
        break;
    case 145: case 152:
        if (code == 145 && !n) return 0;        /* k_next_key does it */
        if (code == 152) r[10] = OVERFLOW;
        if (hook(0x15, r)) {
            if (!(r[10] & CARRY)) f->r2 = code == 152 ? r[0] : r[2];
            answer(f, r[10]);
            return 1;
        }
        f->r1 = r[1];
        break;
    case 128:
        if (n < 0xF6) break;
        r[1] = n = 255 - n;                     /* what an input buffer has, or the */
        if (n > 1 && n != 9) r[10] = CARRY;     /* room in one for output */
        if (hook(0x16, r)) { f->r1 = r[1]; f->r2 = r[2]; return 1; }
        break;
    case 21: case 15:
        r[10] = OVERFLOW;
        if (code == 21) return hook(0x16, r);
        for (n = 0; n < (f->r1 & 0xFF ? 2 : 10); n++) {
            r[1] = n;
            r[10] = OVERFLOW;
            if (!hook(0x16, r)) empty(n);
        }
        return 1;
    }
    return 0;
}
/* OS_CallAVector for one that nobody kept: r = r0-r9; flags = those it came with.
 * -> the flags for its caller */
u32 k_unhooked(u32 *r, u32 v, u32 flags)
{
    u32 q[11];
    if (v - 0x14 > 2) return flags;
    q[1] = r[1];
    if (v == 0x14) { q[0] = 138; q[2] = r[0]; return direct(q); }
    if (v == 0x15) {
        q[0] = flags & OVERFLOW ? 152 : 145;
        direct(q);
        if (!(q[10] & CARRY)) r[flags & OVERFLOW ? 0 : 2] = q[2];
        return q[10] & ~OVERFLOW;
    }
    if (flags & OVERFLOW) { empty(r[1]); return flags & ~OVERFLOW; }
    q[0] = 128;
    q[1] = 255 - r[1];
    direct(q);
    r[1] = q[1] & 0xFF;
    r[2] = q[2] & 0xFF;
    return flags;
}
/* VDU 23 or a plot code that is not known */
void k_unknown_vdu(const u8 *b)
{
    u32 r[11] = { b[0], (u32)b };
    r[10] = 0;
    hook(0x17, r);
}
void k_unknown_plot(u32 code)
{
    u32 r[11] = { code };
    r[10] = 0;
    hook(0x19, r);
}

/* ---- service calls and events ---- */

/* Service call n with r[0] and r[2] on -> 1 if it is claimed */
int service(u32 n, u32 *r)
{
    if (!IRQS_ON) return 0;
    r[1] = n;
    return !swi(OS_ServiceCall, r) && !r[1];
}
void tell(u32 n, u32 r0, u32 r2, u32 r3)
{
    u32 r[11] = { r0, 0, r2, r3 };
    service(n, r);
}
void os_event(u32 n, u32 a, u32 b)
{
    if (WORD(0x1AA0) >> n & 1) os(0x22, n, a, b, 0);        /* OS_GenerateEvent */
}
/* An error is on its way to the handler of the program. */
void k_error(void)
{
    u32 r[11] = { 0x7B00 };                     /* R2_ERRBLK */
    r[10] = 0;
    tell(6, 0x7B00, 0, 0);
    hook(1, r);
}

/* ---- the screen ---- */

/* VDU 22, mode: as k_mode_check, or -1 if a module forbids it */
unsigned long long k_new_mode(u32 mode)
{
    u32 r[11] = { 0, 0, mode, 0 };
    if (service(0x4D, r)) return ~0ull;
    BY(217) = 0;
    return k_mode_check(mode);
}
void k_mode_set(void)
{
    X.claimed = 0;
    tell(0x46, 0, BLOCK(36), BYTE(0xD85) >> 2 & 3);
}
/* A mode that only a module knows: X.mode, and its entry for vd_mode_entry of
 * ../vdu.h -> 1 if there is one */
int other_mode(u32 mode, u32 monitor)
{
    static const u8 from[12] = { 1, 2, 11, 12, 6, 9, 10, 7, 4, 5 };
    u32 r[11] = { 0, 0, mode, monitor }, i, *p, *list;
    X.mode = 0;
    if (!service(0x50, r)) return 0;
    p = (u32 *)r[4];
    list = (u32 *)r[3];
    if (p[0] || list[0] || p[1] > 28 || list[1] > 28) return 0;
    for (i = 0; i < 12; i++) X.entry[i] = MODES[p[1]][i];
    X.entry[11] = MODES[list[1]][11];
    for (p += 2; *p != ~0u; p += 2)
        for (i = 0; i < 10; i++) if (from[i] == p[0]) X.entry[i] = p[1] + (i < 4);
    X.vidc = list + 2;
    X.mode = mode;
    return 1;
}
/* What its list says for the VIDC */
void other_times(void)
{
    static const u8 before[4] = { 14, 6, 2, 0 };
    for (u32 *p = X.vidc; *p != ~0u; p++) {
        u32 v = *p >> 14 & 0x3FF;
        WORD(VIDC) = *p;
        if (*p >> 24 == 0x8C) VD_LEFT = 2 * v + before[VD_BPP & 3] - 1;
        if (*p >> 24 == 0xAC) VD_POINTY = v;
    }
}

/* VDU 19, colour, 8 to 15 or 17 to 18, red, green, blue: one that flashes */
void k_flash_colour(const u8 *b)
{
    static const unsigned short bbc[8] = { 0x000, 0x00F, 0x0F0, 0x0FF, 0xF00, 0xF0F, 0xFF0, 0xFFF };
    u32 n = b[0] & 15, was = PALETTE(n), first = was & 0xFFF, c = b[2] >> 4 | (b[3] & 0xF0) | (b[4] & 0xF0) << 4;
    u32 second = was >> 31 ? was >> 16 & 0xFFF : first;
    if (VD_SPRITE) return;
    if (b[1] < 16) { first = bbc[b[1] & 7]; second = first ^ 0xFFF; }
    else if (b[1] == 17) first = c;
    else second = c;
    PALETTE(n) = 1u << 31 | second << 16 | first;
    if (!VD_MONO) WORD(VIDC) = n << 26 | (X.second ? second : first);
}
void k_flash_default(void)                      /* the upper eight of 16 colours */
{
    u8 b[5] = { 0 };
    if (VD_BPP == 2 && !VD_MONO) for (b[0] = b[1] = 8; b[0] < 16; b[0]++, b[1]++) k_flash_colour(b);
}
/* Each vertical sync: OS_Byte 9 and 10, 193 to 195 */
static void flash(void)
{
    u32 n;
    if (!BY(193)) {                             /* 0: for ever, or until that changes */
        BY(193) = BY(195 - X.second);
        return;
    }
    if (--BY(193)) return;
    X.second ^= 1;
    BY(193) = BY(195 - X.second);
    if (VD_MONO) return;
    for (n = 0; n < 16; n++) {
        u32 c = PALETTE(n);
        if (c >> 31) WORD(VIDC) = n << 26 | ((X.second ? c >> 16 : c) & 0xFFF);
    }
}
/* The lights of the keyboard, when it expects nothing else */
static void lights(void)
{
    u32 s = SHIFTS, want = 8 | (s >> 1 & 1) | (s & 32 ? 0 : 2) | (s >> 4 & 4);
    if (want == X.lights || BYTE(0x16E0) || (BYTE(0x03200020) & 0xC0) != 0x40) return;
    X.lights = want;
    BYTE(0x03200004) = want & 7;
}
void each_sync(void)
{
    BY(176)--;
    if (!VD_SPRITE) flash();
    lights();
}
/* In paged mode the text is about to go up. */
void k_paged(void)
{
    u32 room = BLOCK(12) - BLOCK(20);
    if (++BY(217) < (room > 3 ? room - room / 4 : 1)) return;
    while (!(SHIFTS & 1) && !(BYTE(0x16C0) & 1)) os(OS_Byte, 19, 0, 0, 0);
    BY(217) = 0;
}
/* OS_ClaimScreenMemory: what the mode does not use, if no other bank was used */
const oserror *k_claim_screen(swi_frame *f)
{
    u32 size = BLOCK(48), all = screen_size(), room = all - size;
    int no = 0;
    if (f->r0) X.claimed = 0;
    else {
        no = X.claimed || BY(250) > 1 || BY(251) > 1 || f->r1 > room;
        if (!no) { X.claimed = 1; f->r2 = 0x2000000 - all + size; }
        f->r1 = X.claimed && no ? 0 : room;
    }
    answer(f, no ? CARRY : 0);
    return 0;
}

/* ---- OS_ChangedBox ---- */

static void join(int x0, int y0, int x1, int y1)
{
    int *b = CHANGED + 1;
    if (x0 > x1 || y0 > y1) return;
    if (x0 < b[0]) b[0] = x0;
    if (y0 < b[1]) b[1] = y0;
    if (x1 > b[2]) b[2] = x1;
    if (y1 > b[3]) b[3] = y1;
}
/* What a program draws, if the box is on: pixels from to to of a row, counted
 * from the bottom, or for a row less than 0: -1 the character at the cursor, -2
 * rows of the text window, -3 a sprite, with from = its scale or 0. */
void k_changed(int from, int to, int row)
{
    int left = from, right = to, bottom = row, top = row;
    if (row == -1 || row == -2) {
        int w = 8, h = VD_CELLH;
        left = row == -1 ? (int)CUR_X : (int)BLOCK(8);
        right = row == -1 ? (int)CUR_X : (int)BLOCK(16);
        if (row == -1) from = to = CUR_Y;
        join(left * w, VD_YMAX + 1 - (to + 1) * h, right * w + w - 1, VD_YMAX - from * h);
        return;
    }
    if (row == -3) {
        const u32 *s = (const u32 *)from, *sp = (const u32 *)0x01807300;
        u32 w = sp[0x44 / 4], h = sp[0x48 / 4];
        if (s && s[2] && s[3]) { w = (w * s[0] + s[2] - 1) / s[2]; h = (h * s[1] + s[3] - 1) / s[3]; }
        left = sp[0x3C / 4];
        bottom = sp[0x40 / 4];
        right = left + w - 1;
        top = bottom + h - 1;
    }
    if (left < (int)VD(0x50)) left = VD(0x50);              /* the graphics window */
    if (bottom < (int)VD(0x54)) bottom = VD(0x54);
    if (right > (int)VD(0x58)) right = VD(0x58);
    if (top > (int)VD(0x5C)) top = VD(0x5C);
    join(left, bottom, right, top);
}
/* r0 = 0: off, 1: on, 2: nothing has changed, -1: read -> r0 = off or on before,
 * r1 -> all of it */
void changed_box(swi_frame *f)
{
    u32 n = f->r0;
    int *b = CHANGED;
    f->r0 = b[0];
    f->r1 = (u32)b;
    if (n < 2) b[0] = n;
    if (n == 2 || (n == 1 && !f->r0)) {
        b[1] = b[2] = 0x7FFFFFFF;
        b[3] = b[4] = -0x7FFFFFFF;
    }
}

/* ---- OS_Byte ---- */

static u32 vdu_byte(u32 n)
{
    if (n == 85) return BLOCK(36) & 0xFF;
    if (n < 8) return VD(0x50 + n / 2 * 4) >> (n & 1) * 8 & 0xFF;   /* VD_WL */
    if (n < 12) return BLOCK(8 + (n - 8) * 4);
    if (n < 16) return VD(0x48 + (n - 12) / 2 * 4) >> (n & 1) * 8 & 0xFF;
    return 0;
}
/* Those that bytes.h does not do: f->r1, r2 -> 0 if the assembler code has it */
u32 k_more_byte(swi_frame *f, u32 code)
{
    u32 a = f->r1, b = f->r2, was, i;
    u32 r[11] = { 0, 0, code, a, b };
    switch (code) {
    case 13: case 14: case 124: case 125: case 126: case 129: case 128:
        return 0;
    case 18:                                    /* no function keys */
        for (i = 0; i < 16; i++) {
            char name[8] = "Key$0";
            name[4 + (i > 9)] = '0' + i % 10;
            if (i > 9) name[4] = '1';
            swi(0x24, (u32[11]){ (u32)name, 0, ~0u });      /* OS_SetVarVal */
        }
        WORD(0x0180750C) = 0;                   /* OW_KEYLEN */
        ERRORS = f->r11;                        /* some were not set */
        return 1;
    case 118:                                   /* the lights: always as they should be */
        return 1;
    case 120:                                   /* the key that is down does not repeat */
        BYTE(0x16E2) = 0;
        return 1;
    case 139:
        os(OS_FSControl, 10, a, b, 0);
        return 1;
    case 160:
        f->r1 = vdu_byte(a & 0xFF);
        f->r2 = vdu_byte((a & 0xFF) + 1);
        return 1;
    case 163:
        if (a != 242) return 1;
        if (b == 65) {
            sprite_area(&f->r2);
            f->r1 = 0xC0 | (VD_DOTLEN & 63);
        } else if (b == 66) chosen_size(&f->r1);
        else if (!b) {                          /* the usual pattern */
            VD(0xB0) = 0;
            VD(0xA8) = VD(0xAC) = 0xAAAAAAAA;
            VD_DOTLEN = 8;
        }
        else if (b < 65) VD_DOTLEN = b;
        return 1;
    case 202:                                   /* of the keys that lock or shift */
        i = SHIFTS;
        was = (i >> 3 & 1) | (i & 64) >> 5 | (i & 32) >> 3 | (i & 1) << 3 | (~i & 2) << 3 | 32
            | (i & 4) << 4 | (~i & 16) << 3;
        a = (was & b) ^ a;
        SHIFTS = (a & 1) << 3 | (a & 2) << 5 | (a & 4) << 3 | (a >> 3 & 1) | (~a & 16) >> 3
            | (a & 64) >> 4 | (~a & 128) >> 3;
        f->r1 = was;
        f->r2 = BY(203);
        return 1;
    case 218:                                   /* - the bytes a VDU code still needs */
        was = -VD(0) & 0xFF;
        if (!(((was & b) ^ a) & 0xFF)) VD(0) = 0;
        f->r1 = was;
        f->r2 = BY(219);
        return 1;
    case 243:                                   /* which of two clocks is going on */
        f->r1 = TICKS & 1 ? 5 : 10;
        f->r2 = BY(244);
        return 1;
    }
    if (service(7, r)) { f->r1 = r[3]; f->r2 = r[4]; }
    return 1;
}

/* ---- OS_Word ---- */

static int half(const u8 *p) { return (s8)p[1] * 256 + p[0]; }
static u8 *put_half(u8 *p, u32 v) { p[0] = v; p[1] = v >> 8; return p + 2; }

void k_more_word(swi_frame *f)
{
    u8 *b = (u8 *)f->r1;
    u32 r[11], at, size, i;
    err e;
    switch (f->r0 & 0xFF) {
    case 0:                                     /* a line: where, how much, lowest, highest */
        r[0] = b[0] | b[1] << 8; r[1] = b[2]; r[2] = b[3]; r[3] = b[4];
        e = swi(OS_ReadLine, r);
        if (e) return;                          /* fails too */
        f->r2 = r[1];
        answer(f, r[10]);
        return;
    case 9:                                     /* the colour of a point */
        r[0] = half(b); r[1] = half(b + 2);
        e = swi(OS_ReadPoint, r);
        b[4] = e || r[4] ? 255 : r[2];
        ERRORS = f->r11;
        return;
    case 13:                                    /* the last points: before, now */
        b = put_half(b, (VD(0x68) << VD_XEIG) - VD_ORGX);
        b = put_half(b, (VD(0x6C) << VD_YEIG) - VD_ORGY);
        b = put_half(b, VD(0x78));
        put_half(b, VD(0x7C));
        return;
    case 22:                                    /* where the screen is: 1 to write to, 2 to show */
        at = b[1] | b[2] << 8 | b[3] << 16 | b[4] << 24;
        size = BLOCK(48);
        if (at & 15 || at > 0x80000 || at + size > screen_size()) return;
        k_hide_cursor();
        if (b[0] & 1) SCREEN = SCREEN_BASE + at;
        if (b[0] & 2) {                         /* MEMC: next, start, end */
            u32 a = 0x03600000 + ((SCREEN_BASE - 0x02000000 + at) >> 2);
            for (i = 0; i < 2; i++) WORD(a + i * 0x20000) = 0;
            WORD(a + 0x40000 + ((size - 16) >> 2)) = 0;
        }
        return;
    }
    r[2] = f->r0 & 0xFF;
    r[3] = f->r1;
    service(8, r);
}
