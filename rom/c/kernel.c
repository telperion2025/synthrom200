/* SPDX-License-Identifier: Apache-2.0
 * kernel.c - parts of the kernel in C: the mouse, the pointer, the text
 * cursor and the memory map.
 *
 * Written from the public RISC OS 2 descriptions and the VIDC and MEMC data
 * sheets only.  mksynthrom.c calls these functions in SVC mode through the
 * table in calls.S; a SWI gives them its registers and gets 0 or an error
 * back.
 */
#include "kernel.h"
#include "hooks.h"
#include "screen.h"

enum { SHAPES = 4, CLICKS = 8, PAGES = 256 };
enum { ADJUST = 1, MENU = 2, SELECT = 4 };
struct click { int x, y; u32 buttons, time; };

static struct {
    struct { u8 width, height, x, y; } shape[SHAPES];
    int x, y;                                   /* the mouse, in OS units from
                                                 * the bottom left corner */
    int px, py;                                 /* the pointer */
    int left, bottom, right, top;               /* where the mouse may go */
    int step_x, step_y;
    u32 buttons;
    u32 pointer;                                /* OS_Byte 106 */
    struct click clicks[CLICKS];
    u8 ecf[4][8], ecf_native;                   /* patterns, their rows downwards */
    int ecf_x, ecf_y;
    u32 first, count;
    u8 cursor_start, cursor_end, cursor_on, cursor_flash;
    u32 cursor_time;
    int hidden;                                 /* OS_RemoveCursors */
    u32 page_shift, pages;
    unsigned short map[PAGES];                  /* logical address / 4K */
} k __attribute__((section(".kernel_bss"), aligned(16)));

static int clamp(int v, int low, int high)
{
    return v < low ? low : v > high ? high : v;
}

/* The MEMC takes what it is told from the address; the data is the same. */
static void memc(u32 a)
{
    WORD(a) = a;
}

/* ---- the memory map ---- */

enum { NOWHERE = 0x1D00 };                      /* for pages not in use */

static u32 page_word(u32 page, u32 address, u32 protection)
{
    u32 shift = k.page_shift, l = address >> shift, word;
    if (shift == 15)
        word = (l & 0xFF) << 15 | (l >> 8 & 3) << 10 | (page & 15) << 3 | (page >> 4 & 1)
             | (page >> 5 & 1) << 2 | (page >> 6 & 1) << 1 | (page >> 7 & 1) << 7
             | (page >> 8 & 1) << 12;
    else if (shift == 14)
        word = (l & 0x1FF) << 14 | (l >> 9 & 3) << 10 | (page & 0x1F) << 2 | (page >> 5 & 3);
    else
        word = (l & 0x3FF) << 13 | (l >> 10 & 3) << 10 | (page & 0x3F) << 1 | (page >> 6 & 1);
    return 0x03800000 | word | protection << 8;
}
static void set_page(u32 page, u32 address, u32 protection)
{
    memc(page_word(page, address, protection));
    k.map[page] = address >> 12;
}

/* Where the start of the ROM has put the pages. */
static void read_pages(void)
{
    u32 ram = RAM, i;
    u32 heap = clamp(ram, 0x100000, 0x400000) >> 3;
    u32 low = heap == 0x20000 ? 0x10000 : 0;
    u32 end = ram > 0x100000 ? 0xA8000 : 0x58000;       /* of the screen */
    k.page_shift = ram > 0x200000 ? 15 : ram > 0x100000 ? 14 : 13;
    k.pages = ram >> k.page_shift;
    if (k.pages > PAGES) k.pages = PAGES;
    for (i = 0; i < k.pages; i++) {
        u32 p = i << k.page_shift, l;
        if (p < 0x8000)                         /* SVC stack, then sound: sound.h */
            l = k.page_shift != 13 ? 0x1C08000 - (1u << k.page_shift) - p
              : p == 0x6000 ? 0x1C00000 : p == 0x4000 ? 0x1C02000 : 0x1C04000 + p;
        else if (p < 0x28000 - low) l = p - 0x8000;
        else if (p < 0x28000) l = p - 0x28000 + 0x1840000 + heap;
        else if (p < 0x30000) l = p - 0x28000 + 0x1800000;
        else if (p < end) l = p - end + 0x2000000;
        else if (p < end + heap - low) l = p - end + 0x1840000;
        else l = p - (end - 0x20000) - heap;
        k.map[i] = l >> 12;
    }
    k_heap_back();
}

/* Programs that give the MEMC addresses themselves expect the screen at the
 * start of RAM.  What the boot has there changes places with the end of its
 * screen memory: the kernel's memory, and if that is larger than 160K the
 * module area up to its blocks, too.  The first 32K of it, with the buffers of
 * the sound and the pointer, stay below 512K, where the MEMC reaches them.  The
 * first part of the boot undoes it after a soft reset. */
void swap_pages(u8 *a, u8 *b, u32 size, u32 first, u32 second);
static void screen_first(void)
{
    u8 *const ram = (u8 *)0x2000000;
    u32 size = 1u << k.page_shift, i, l, more = RAM > 0x100000;
    u32 screen = more ? 0x78000 : 0x28000, up = more ? 0x78000 : 0x30000;
    u32 low = more ? 0x30000 : 0x28000;
    u32 irqs = irqs_off();                      /* the first page has what handlers count in */
    WORD(0x01807F18) = RAM;                     /* RS_RAM: they need it from now on */
    WORD(0x01807F7C) = 0xA55A5AA5;              /* RS_LOW */
    for (i = 0; i < low; i += size) {
        u32 from = i >> k.page_shift, to = (i + up) >> k.page_shift;
        l = (u32)k.map[from] << 12;
        swap_pages(ram + i, ram + i + up, size, page_word(from, NOWHERE << 12, 3),
                   page_word(to, l, i < 0x8000));
        k.map[to] = l >> 12;
        k.map[from] = NOWHERE;
        if (!i) irqs_back(irqs);
    }
    if (more) mem_copy(ram, ram + 0x30000, 0x20000);
    for (i = 0; i < screen; i += size) set_page(i >> k.page_shift, 0x2000000 - screen + i, 0);
    WORD(0x7A0) = 0x2000000;                    /* where the screen driver draws */
    memc(0x3600000);
    memc(0x3620000);
    memc(0x3640000 + ((WORD(0x7B0) - 16) >> 2));
}

/* Puts the buffers of the sound at 0x01F06000: sound.h.  The boot has them in a
 * page after the stack of SVC mode.  With pages of 8K that page is theirs alone.
 * Larger ones hold the stack too, which moves to the last page of the application
 * space: unlike the sound, and the pointer, it need not be below 512K. */
u32 k_page_at(u32 address);
static void sound_page(void)
{
    u32 shift = k.page_shift, page, last = k.pages - 1, irqs;
    u8 *const ram = (u8 *)0x2000000;
    if (shift == 13) {
        set_page(k_page_at(0x1C02000), 0x1F06000, 1);
        return;
    }
    page = k_page_at(0x1C00000);
    irqs = irqs_off();                          /* their stack moves as well */
    swap_pages(ram + (page << shift), ram + (last << shift), 1u << shift,
               page_word(page, shift == 15 ? 0x1F00000 : 0x1F04000, 1),
               page_word(last, 0x1C00000, 1));
    k.map[page] = shift == 15 ? 0x1F00 : 0x1F04;
    k.map[last] = 0x1C00;
    mem_copy(ram + (page << shift), ram + (last << shift), 0x1000);  /* the boot test's results */
    irqs_back(irqs);
}

/* For the window manager: address ~0 takes the page away. */
void k_put_page(u32 page, u32 address)
{
    if (address == ~0u) set_page(page, NOWHERE << 12, 3);
    else set_page(page, address, address >> 23 == 2 ? 2 : 0);   /* the RAM disc */
}
u32 k_address_of(u32 page)
{
    return k.map[page] == NOWHERE ? ~0u : (u32)k.map[page] << 12;
}
u32 k_page_shift(void) { return k.page_shift; }
u32 k_pages(void) { return k.pages; }
u32 k_physical(u32 address)
{
    u32 i, page = (1u << k.page_shift) - 1;
    for (i = 0; k.map[i] != (address & ~page) >> 12; i++) ;
    return (i << k.page_shift) + (address & page);
}
u32 k_page_at(u32 address)
{
    u32 i;
    for (i = 0; i < k.pages && k.map[i] != address >> 12; i++) ;
    return i;
}

/* OS_ReadMemMapInfo, OS_ReadMemMapEntries and OS_SetMemMapEntries: r0 = list
 * of page number, address and protection, ended by -1.  Pages at 32 MB or
 * above are taken out of the map. */
const oserror *k_read_map(swi_frame *f)
{
    if ((f->number & 0xFF) == 0x51) {
        f->r0 = 1u << k.page_shift;
        f->r1 = k.pages;
        return 0;
    }
    for (u32 *e = (u32 *)f->r0; e[0] != ~0u; e += 3) {
        u32 i, wanted = e[1] >> 12;
        i = e[0];
        if (i >= k.pages) {                     /* find it by its address */
            for (i = 0; i < k.pages && k.map[i] != wanted; i++) ;
            e[0] = i;
            if (i == k.pages) continue;
        }
        e[1] = (u32)k.map[i] << 12;
        e[2] = k.map[i] == NOWHERE ? 3 : 0;
    }
    return 0;
}
const oserror *k_set_map(swi_frame *f)
{
    for (const u32 *e = (const u32 *)f->r0; e[0] != ~0u; e += 3)
        if (e[0] < k.pages && (k.map[e[0]] & ~7) != 0x1C00         /* the stack, */
            && (k.map[e[0]] & ~7) != 0x1F00) {                      /* the sound */
            if (e[1] >= 0x2000000) set_page(e[0], NOWHERE << 12, 3);
            else set_page(e[0], e[1], e[2] & 3);
        }
    return 0;
}

/* ---- the mouse ---- */

static void stay_inside(void)
{
    k.x = clamp(k.x, k.left, k.right);
    k.y = clamp(k.y, k.bottom, k.top);
    if (!(k.pointer & 0x80)) { k.px = k.x; k.py = k.y; }
}

/* From the keyboard: how far it has moved, in 7 bits each. */
void k_mouse_move(int dx, int dy)
{
    k.x += (dx << 25 >> 25) * k.step_x;
    k.y += (dy << 25 >> 25) * k.step_y;
    stay_inside();
}

/* Key &70, &71 or &72, with bit 7 set if it is let go. */
void k_mouse_button(u32 key)
{
    u32 bit = SELECT >> (key & 3), r[11];
    if (key & 0x80) k.buttons &= ~bit; else k.buttons |= bit;
    if (k.count < CLICKS)
        k.clicks[(k.first + k.count++) % CLICKS] =
            (struct click){ k.x, k.y, k.buttons, TICKS };
    r[0] = 10;                                  /* event */
    r[1] = k.x - VD_ORGX;
    r[2] = k.y - VD_ORGY;
    r[3] = k.buttons;
    r[4] = TICKS;
    swi(0x22, r);
}

/* OS_Mouse: the oldest change of the buttons not yet read, or how it is. */
const oserror *k_mouse(swi_frame *f)
{
    struct click c = { k.x, k.y, k.buttons, TICKS };
    if (k.count) {
        c = k.clicks[k.first % CLICKS];
        k.first++;
        k.count--;
    }
    f->r0 = c.x - VD_ORGX;
    f->r1 = c.y - VD_ORGY;
    f->r2 = c.buttons;
    f->r3 = c.time;
    return 0;
}
void k_flush_mouse(void)
{
    k.count = 0;
}

static int signed16(const u8 *b)
{
    return (b[0] | b[1] << 8) << 16 >> 16;
}

/* A shape, in gaps of the memory that ../c/sound.h describes: 8 bytes a row.
 * With pages of 32K that is not below 512K, but what is before the buffers of the
 * sound is.  The hourglass wants the last two one after the other. */
enum { IMAGE = 256 };
static u8 *image(u32 n)
{
    if (k.page_shift == 15) return (u8 *)0x1F00000 + n * IMAGE;
    return (u8 *)(n ? 0x1C04100 + n * IMAGE : 0x1C06F00);
}

/* OS_Word 21: b[0] = what to do. */
void k_word21(u8 *b)
{
    int x, y;
    switch (b[0]) {
    case 0: {                                   /* define a shape */
        u32 n = b[1] - 1u, w = b[2], h = b[3], row, i;
        const u8 *from = (const u8 *)(b[6] | b[7] << 8 | b[8] << 16 | (u32)b[9] << 24);
        if (n >= SHAPES || w > 8 || h > 32) return;
        u8 *to = image(n);
        mem_set(to, 0, IMAGE);
        for (row = 0; row < h; row++, to += 8)
            for (i = 0; i < w; i++) to[i] = *from++;
        k.shape[n].width = w;
        k.shape[n].height = w ? h : 0;
        k.shape[n].x = b[4];
        k.shape[n].y = b[5];
        return;
    }
    case 1:                                     /* where the mouse may go */
        k.left = signed16(b + 1) + VD_ORGX;
        k.bottom = signed16(b + 3) + VD_ORGY;
        k.right = signed16(b + 5) + VD_ORGX;
        k.top = signed16(b + 7) + VD_ORGY;
        if (k.right < k.left) k.right = k.left;
        if (k.top < k.bottom) k.top = k.bottom;
        stay_inside();
        return;
    case 2:                                     /* steps */
        k.step_x = (s8)b[1];
        k.step_y = (s8)b[2];
        return;
    case 3:                                     /* set the mouse */
        k.x = signed16(b + 1) + VD_ORGX;
        k.y = signed16(b + 3) + VD_ORGY;
        stay_inside();
        return;
    case 5:                                     /* set the pointer */
        k.px = signed16(b + 1) + VD_ORGX;
        k.py = signed16(b + 3) + VD_ORGY;
        return;
    case 4: x = k.x, y = k.y; break;            /* read the mouse, */
    case 6: x = k.px, y = k.py; break;          /* the pointer */
    default: return;
    }
    x -= VD_ORGX;
    y -= VD_ORGY;
    b[1] = x;
    b[2] = x >> 8;
    b[3] = y;
    b[4] = y >> 8;
}

/* OS_Byte 106: which shape, 0 for none; bit 7: it does not follow the mouse.
 * -> what it was */
u32 k_byte106(u32 shape)
{
    u32 old = k.pointer;
    if ((shape & 0x7F) <= SHAPES) k.pointer = shape & 0xFF;
    stay_inside();
    return old;
}

static void show_pointer(void)
{
    int busy = hourglass_tick((u32 *)image(2));      /* pointer 3 or 4 */
    u32 n = busy < 0 ? (k.pointer & 0x7F) - 1 : (u32)busy + 2;
    u32 start = 0x3FF, end = 0x3FF;             /* never */
    u32 height, px = 16, py = 12;               /* where the hourglass points */
    if (busy >= 0) height = 32;
    else if (n < SHAPES) { height = k.shape[n].height; px = k.shape[n].x; py = k.shape[n].y; }
    else height = 0;
    if (height) {
        int x = (k.px >> VD_XEIG) - px, y;
        /* In modes 2, 4, 5, 6 and 10 a pixel is two of the hardware. */
        if (VD_BPC != VD_BPP && !TELETEXT) x = (k.px >> (VD_XEIG - 1)) - px;
        y = VD_YMAX - (k.py >> VD_YEIG) - py;
        if (VD_MONO) x = (k.px >> VD_XEIG >> 2) - px;   /* four of the screen */
        x += VD_POINTX;
        if (x < 0) x = 0;
        start = VD_POINTY + y;
        end = start + height;
        WORD(VIDC) = 0x98000000u | (x & 0x7FF) << 13;
        memc(0x03660000 + (k_physical((u32)image(n)) >> 2));
    }
    WORD(VIDC) = 0xB8000000u | (start & 0x3FF) << 14;
    WORD(VIDC) = 0xBC000000u | (end & 0x3FF) << 14;
}

/* ---- modes ---- */

/* The modes that each kind of monitor (*Configure MonitorType) shows, a bit for
 * each: 50 Hz, multi-sync, high resolution mono, VGA. */
static const u32 shown[4] = { 0x0103FFFF, 0x1F3FFFFF, 1u << 23, 0x1E000000 };
#define MONITOR (BYTE(0xD85) >> 2 & 3)
#define SHADOW  VD(0x110)                       /* VD_SHADOW: 128 + a mode was asked for */
#define TIMES   ((const unsigned short (*)[12])0x038798C0)  /* VD_TIMES */

/* Can VDU 22 select this mode?  Returns r0 and r1 of OS_CheckModeValid: 0 and
 * the mode if it can; ~0 and the mode it takes instead if this monitor does not
 * show it, or ~1 if that one is too large; ~1 and ~1 if there is not enough
 * memory. */
unsigned long long k_mode_check(u32 mode)
{
    static const u8 like[4] = { 0, 8, 12, 15 }; /* with 2 to 256 colours */
    u32 kind = MONITOR, other = mode, why = 0, depth, size;
    if (mode > 28 || !(shown[kind] >> mode & 1)) {
        u32 r[11] = { 0, 0, mode, kind };
        if (mode > 28 && other_mode(mode, kind)) {
            size = X.entry[7];
            goto known;
        }
        why = ~0u;
        depth = mode > 28 ? 0 : MODES[mode][5];
        other = service(0x51, r) && r[2] <= 28 ? r[2]   /* Service_ModeTranslation */
              : kind == 2 ? 23 : kind == 3 ? 25 + depth : like[depth];
    }
    size = MODES[other][7];
known:
    if (size > screen_size()) {
        if (!why) why = ~1u;
        other = ~1u;
    }
    return (unsigned long long)other << 32 | why;
}

/* ---- the text cursor ---- */

/* The bits of VD_CURSOR, what is on the screen: the cursor; or while the
 * arrow keys are used to copy, a block and a line at the input cursor */
enum { NORMAL = 1, OUTPUT = 2, INPUT = 4 };

static void invert(u32 x, u32 y, u32 row, u32 last)
{
    u32 w = 1u << VD_BPC, h = VD_CELLH;
    if (x >= COLS || y >= ROWS) return;
    u8 *at = (u8 *)SCREEN + (y * h + row) * BPR + x * w;
    for (; row <= last && row < h; row++, at += BPR)
        for (u32 i = 0; i < w; i++) at[i] ^= TELETEXT ? 0x77 : 0xFF;
}
static void show_cursors(u32 want)
{
    u32 change = want ^ VD_CURSOR, x, y, end = VD_CELLH - 1;
    if (change & NORMAL) invert(CUR_X, CUR_Y, k.cursor_start, k.cursor_end);
    if (change & OUTPUT) invert(CUR_X, CUR_Y, 0, end);
    copy_cursor(&x, &y);
    if (change & INPUT) invert(x, y, end, end);
    VD_CURSOR = want;
}

/* Called before anything reads or changes the screen, if the cursor is on
 * it. */
void k_hide_cursor(void)
{
    u32 were = irqs_off();
    show_cursors(0);
    k.cursor_time = 0;
    irqs_back(were);
}

/* Each vertical sync. */
void k_vsync(void)
{
    u32 period = k.cursor_flash == 2 ? 8 : 16, on, x, y;
    each_sync();
    if (VD_SPRITE) return;                      /* not the screen's sizes */
    show_pointer();
    if (!k.cursor_on || k.hidden > 0 || VD_FLAGS & 1) on = 0;
    else if (copy_cursor(&x, &y)) on = OUTPUT | (k.cursor_time & 8 ? 0 : INPUT);
    else on = k.cursor_flash != 1 && (k.cursor_flash == 0 || !(k.cursor_time & period));
    k.cursor_time++;
    if (on != VD_CURSOR) show_cursors(on);
}

/* ---- patterns (VDU 23,2-5, 11-15 and 17) ---- */

/* The rows of pattern n as words of pixels, the row at the bottom first, for
 * gp_span in ../vdu.h.  The fifth has the other four side by side. */
#define ECF(n, y) WORD(0x01807200 + (n) * 32 + (y) * 4)

static void make_patterns(void)
{
    u32 bits = 1u << VD_BPP, wide = 8 >> VD_BPP, size = 1u << VD_BPC, n, y, i, j;
    for (n = 0; n < 5; n++)
        for (y = 0; y < 8; y++) {
            u32 row = 7 - ((y - k.ecf_y) & 7), w = 0;
            for (i = 0; i < 32u >> VD_BPC; i++) {
                u32 x = (i - k.ecf_x) & (4 * wide - 1);
                u32 c = k.ecf[n < 4 ? n : x / wide][row] >> (x % wide * bits) & ((1u << bits) - 1);
                for (j = 0; j < size; j += bits) w |= c << (i * size + j);
            }
            ECF(n, y) = w;
        }
}
/* A byte with its pixels in the order of the BBC Micro -> in ours. */
static u8 native(u32 b)
{
    u32 bits = 1u << VD_BPP, wide = 8 >> VD_BPP, x, i, r = 0;
    if (bits == 8) return b;
    for (x = 0; x < wide; x++)
        for (i = 0; i < bits; i++)
            if (b & 0x80 >> x >> (bits - 1 - i) * wide) r |= 1u << (x * bits + i);
    return r;
}
/* Pattern n repeats two columns and four rows of pixels. */
static void simple_pattern(u32 n, const u8 *colour)
{
    u32 bits = 1u << VD_BPP, wide = 8 >> VD_BPP, x, y;
    u32 twice = bits == 1 && VD_XMAX > 320;     /* thin pixels: in pairs */
    for (y = 0; y < 8; y++) {
        u32 r = 0;
        for (x = 0; x < wide; x++)
            r |= (colour[y % 4 * 2 + (x >> twice) % 2] & ((1u << bits) - 1)) << (x * bits);
        k.ecf[n][y] = r;
    }
}
static void default_patterns(void)
{
    /* two colours and how they mix: 1 in 4, 2 in 4 or 3 in 4 of the second */
    static const u8 mix[4][4][3] = {
        { { 0, 1, 1 }, { 0, 1, 2 }, { 0, 1, 3 }, { 0, 1, 2 } },     /* greys */
        { { 1, 2, 1 }, { 1, 2, 2 }, { 1, 2, 3 }, { 2, 3, 2 } },
        { { 1, 3, 2 }, { 1, 7, 2 }, { 3, 2, 2 }, { 3, 7, 2 } },
        { { 0, 255, 1 }, { 0, 255, 2 }, { 0, 255, 3 }, { 0, 255, 2 } } };
    u32 n, i;
    for (n = 0; n < 4; n++) {
        const u8 *m = mix[VD_BPP & 3][n];
        u8 c[8];
        u32 which = m[2] == 1 ? 0x84 : m[2] == 2 ? 0x99 : 0x7B;
        for (i = 0; i < 8; i++) c[i] = m[which >> (7 - i) & 1];
        simple_pattern(n, c);
    }
    if (!VD_BPP)                                /* the last one: slanting lines */
        for (i = 0; i < 8; i++) k.ecf[3][i] = 0x11 << (i & 3);
}
static void new_mode_patterns(void)
{
    k.ecf_native = k.ecf_x = k.ecf_y = 0;
    default_patterns();
    make_patterns();
}
/* OS_SetECFOrigin: r0, r1 = the bottom left corner of a pattern */
static void set_ecf_origin(int x, int y)
{
    k.ecf_x = (x + (int)VD_ORGX) >> VD_XEIG;
    k.ecf_y = (y + (int)VD_ORGY) >> VD_YEIG;
    make_patterns();
}
const oserror *k_ecf_origin(swi_frame *f)
{
    set_ecf_origin(f->r0, f->r1);
    return 0;
}

/* VDU 23, but for 6, 17, 0-3 and 5, and 32 on: b = the bytes after 23. */
void k_vdu23(const u8 *b)
{
    if (b[0] == 25 || b[0] == 26) { font_code(b); return; }
    if (b[0] > 17 && b[0] != 27) {
        k_unknown_vdu(b);
        return;
    }
    if (b[0] == 7) { scroll_code(b + 1); return; }
    if (b[0] == 8) { clear_block(b + 1); return; }
    if (b[0] == 16) {                           /* how the cursor moves: vducodes.c */
        HOLD = (HOLD & 0x100) | (((HOLD & b[2]) ^ b[1]) & 0x7F);
        return;
    }
    if ((u32)b[0] - 9 < 2) {                    /* how long flashing colours last */
        BYTE(0x018006EA + 204 - b[0]) = b[1];
        return;
    }
    if (b[0] == 27) {                           /* choose a sprite, or get it */
        name_sprite(b[1], b[2]);
        return;
    }
    if (b[0] >= 2) {
        u32 n = b[0] - 2, i;
        if (n < 4)
            for (i = 0; i < 8; i++) k.ecf[n][i] = k.ecf_native ? b[1 + i] : native(b[1 + i]);
        else if (b[0] == 11) default_patterns();
        else if (b[0] < 16) simple_pattern(b[0] - 12, b + 1);
        else if (b[1] == 4) k.ecf_native = b[2] & 1;
        else if (b[1] == 6) {
            set_ecf_origin(signed16(b + 2), signed16(b + 4));
            return;
        } else if (b[1] == 7) {
            char_size(b + 2);
            return;
        }
        make_patterns();
        return;
    }
    if (b[0] == 1) {
        k.cursor_on = b[1] != 0;
        if (b[1] == 1 || b[1] == 3) k.cursor_flash = 3;
        if (b[1] == 2) k.cursor_flash = 0;
    } else if (b[1] == 10) {
        k.cursor_start = b[2] & 31;
        k.cursor_flash = b[2] >> 5 & 3;
    } else if (b[1] == 11) {
        k.cursor_end = b[2] & 31;
    }
}

/* OS_RemoveCursors and OS_RestoreCursors */
const oserror *k_cursors(swi_frame *f)
{
    if ((f->number & 0xFF) == 0x36) k.hidden++;
    else if (k.hidden) k.hidden--;
    return 0;
}

/* ---- starting ---- */

/* What *TV, *Shadow and *Configure say about the next modes */
static struct {
    s8 up;                                      /* lines */
    u8 interlace, vertical_sync, shadow;        /* 0 as usual */
} screen __attribute__((section(".kernel_bss")));

void screen_reset(int up, u32 interlace_off, u32 sync)
{
    screen.up = up;
    screen.interlace = !interlace_off;
    screen.vertical_sync = !sync;
    screen.shadow = 0;
}
void mouse_step(u32 n) { k.step_x = k.step_y = n; }
void no_scroll(u32 on) { HOLD = on; }

/* OS_Byte 114 and 144 */
void screen_byte(swi_frame *f)
{
    u32 was;
    if ((f->r0 & 0xFF) == 114) {
        was = !screen.shadow;
        screen.shadow = !(f->r1 & 0xFF);
        f->r1 = was;
        return;
    }
    was = (u8)screen.up;
    screen.up = f->r1;
    f->r1 = was;
    was = !screen.interlace;
    screen.interlace = !(f->r2 & 1);
    f->r2 = was;
}

/* The VIDC has been set for a mode at its usual place: moves it up or down, and
 * selects interlace and the kind of sync. */
static void adjust(void)
{
    const unsigned short *t = TIMES[(BLOCK(36) & 0x7F) > 28 ? 0 : MODES[BLOCK(36) & 0x7F][11]];
    int start = t[9] - screen.up, i;
    static const u8 at[4] = { 0xA8, 0xAC, 0xB0, 0xB4 };
    int v[4];
    if ((BLOCK(36) & 0x7F) > 28) { other_times(); return; }
    if (start <= t[7]) start = t[7] + 1;        /* not in the sync pulse */
    if (screen.up && start + VD_YMAX + 1 <= t[6]) {
        v[0] = t[8] - (t[9] - start);
        if (v[0] <= t[7]) v[0] = t[7] + 1;
        v[1] = start;
        v[2] = start + VD_YMAX + 1;
        v[3] = t[10] < v[2] ? v[2] : t[10];
        for (i = 0; i < 4; i++) WORD(VIDC) = (u32)at[i] << 24 | (u32)v[i] << 14;
        VD_POINTY = start;
    }
    if (screen.interlace || screen.vertical_sync)
        WORD(VIDC) = 0xE0000030 | t[11] | (VD_MONO ? 2 : VD_BPP) << 2
                   | screen.interlace << 6 | !screen.vertical_sync << 7;
}

/* A new mode: the mouse can go everywhere. */
void k_mode(void)
{
    if (VD_SPRITE) return;
    VD_CURSOR = 0;                              /* it went with the old mode */
    k_copy_end();
    HOLD &= 1;
    if (!TELETEXT) k_flash_default();
    adjust();
    k.left = k.bottom = 0;
    k.right = ((VD_XMAX + 1) << VD_XEIG) - 1;
    k.top = ((VD_YMAX + 1) << VD_YEIG) - 1;
    k.cursor_on = 1;
    k.cursor_flash = 3;
    k.cursor_start = VD_CELLH - 1;
    k.cursor_end = VD_CELLH - 1;
    k.cursor_time = 0;
    new_mode_patterns();
    stay_inside();
    if (SHADOW || screen.shadow) {         /* if there is room for it */
        os(OS_Byte, 112, 2, 0, 0);
        os(OS_Byte, 113, 2, 0, 0);
        SHADOW = 0;
    }
}
void k_start(void)
{
    k.step_x = k.step_y = 2;
    screen_reset(0, 1, 1);
    k.hidden = 0;
    wimp_reset();
    path_reset();
    disc_reset();
    hard_reset();
    read_pages();
    /* What the MEMC's control register has held since the boot: OS mode, video
     * DMA, refresh in the flyback and the page size.  OS_UpdateMEMC uses it. */
    WORD(0x114) = 0x036E1500 | (k.page_shift - 12) << 2;
    screen_first();
    sound_page();
    vdu_fonts_reset();
    sound_reset();
    font_reset();
    hourglass_reset();
    keys_reset();
    k_mode();
    k.x = (k.right + 1) / 2;
    k.y = (k.top + 1) / 2;
    stay_inside();
}

/* A processor exception, kind 1 to 4, at an address: the error for the handler
 * of a program. */
void k_fault(u32 kind, u32 at, oserror *e)
{
    static const char *const text[] = { "Undefined instruction", "Abort on instruction fetch",
                                        "Abort on data transfer", "Address exception" };
    const char *s = text[kind - 1];
    char *to = e->text;
    int i;
    e->number = 0x80000000 + kind - 1;
    while (*s) *to++ = *s++;
    for (s = " at &"; *s; ) *to++ = *s++;
    for (i = 28; i >= 0; i -= 4) *to++ = "0123456789ABCDEF"[at >> i & 15];
    *to = 0;
}
