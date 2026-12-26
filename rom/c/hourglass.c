/* SPDX-License-Identifier: Apache-2.0
 * hourglass.c - the module Hourglass: a pointer that says that a program is
 * busy, with sand that runs through it.
 *
 * Written from the public descriptions only; its look is this project's own.
 * The kernel asks at each vertical sync whether to show it (k_vsync), so it
 * needs nothing of the program.  It is drawn where pointer shapes 3 and 4 are,
 * in turn, and hides the pointer without changing what OS_Byte 106 has set.
 */
#include "kernel.h"

enum { DELAY = 33, STEP = 6, TOP = 3, GLASS = 18, MIDDLE = 16 };
enum { CYAN = 0xFF0, BLUE = 0xF00 };            /* &BGR, colours 1 and 3 */
#define POINTER_COLOUR(n)  WORD(0x1B00 + 4 * (16 + (n)))    /* as set, &BGR */

static struct {
    u32 count;                                  /* of Hourglass_On */
    u32 due, waits, shown;
    u32 percent, lights;
    u32 vsyncs, step;
} G __attribute__((section(".kernel_bss")));

void hourglass_reset(void) { mem_set(&G, 0, sizeof G); G.percent = ~0u; }

static void bar(u32 *image, int y, int half, u32 colour)
{
    u8 *row = (u8 *)image + 8 * y;
    for (int x = MIDDLE - half; x < MIDDLE + half; x++)
        row[x >> 2] = (row[x >> 2] & ~(3 << 2 * (x & 3))) | colour << 2 * (x & 3);
}
static void digit(u32 *image, int x, u32 n)
{
    static const unsigned short rows[10] = { 075557, 022222, 071747, 071717, 055711,
                                             074717, 074757, 071111, 075757, 075717 };
    for (int i = 0; i < 15; i++)
        if (rows[n] >> (14 - i) & 1) {
            u8 *row = (u8 *)image + 8 * (26 + i / 3);
            int at = x + 2 * (i % 3);
            row[at >> 2] |= 1 << 2 * (at & 3);
            row[(at + 1) >> 2] |= 1 << 2 * ((at + 1) & 3);
        }
}
static void draw(u32 *image)
{
    static const u8 half[GLASS / 2] = { 9, 7, 7, 7, 6, 5, 4, 3, 2 };
    int i, step = G.step % 7;
    mem_set(image, 0, 256);
    for (i = 0; i < GLASS; i++) {
        int up = i < GLASS / 2, h = half[up ? i : GLASS - 1 - i];
        bar(image, TOP + i, h, 1);
        if (h == 9) continue;
        /* The sand: rows 2 to 8 of the upper half empty as those of the lower fill. */
        if (up ? i >= 2 + step : i >= GLASS - 2 - step) bar(image, TOP + i, h - 1, 3);
        else {
            bar(image, TOP + i, h - 1, 0);
            if (!up) bar(image, TOP + i, 1, 3);     /* what falls */
        }
    }
    for (i = 0; i < 2; i++) if (G.lights & 1) bar(image, i, 5, 1);
    for (i = 0; i < 2; i++) if (G.lights & 2) bar(image, TOP + GLASS + 1 + i, 5, 1);
    if (G.percent < 100) {
        u32 tens = 0, n = G.percent;
        while (n >= 10) { n -= 10; tens++; }
        digit(image, 9, tens);
        digit(image, 17, n);
    }
}

static void pointer_colours(u32 one, u32 three)
{
    WORD(VIDC) = 0x44000000u | (one & 0xFFF);
    WORD(VIDC) = 0x4C000000u | (three & 0xFFF);
}
/* Each vertical sync: images = those of pointers 3 and 4 -> which of them is
 * to be seen now, or -1. */
int hourglass_tick(u32 *images)
{
    if (!G.count) {
        if (G.shown) pointer_colours(POINTER_COLOUR(1), POINTER_COLOUR(3));
        G.shown = 0;
        return -1;
    }
    if (!G.shown) {
        if (!G.waits || (int)(TICKS - G.due) < 0) return -1;
        G.shown = 1;
        G.vsyncs = G.step = 0;
    }
    if (!G.vsyncs) {
        G.step++;
        draw(images + 64 * (G.step & 1));
        G.vsyncs = STEP;
    }
    G.vsyncs--;
    pointer_colours(CYAN, BLUE);
    return G.step & 1;
}

const oserror *hourglass_swi(u32 *r, u32 number)
{
    static const oserror unknown = { 0x1E6, "Unknown Hourglass call" };
    u32 irqs, old;
    switch (number) {
    case 0: case 3:                             /* On, Start: r0 = delay */
        old = number ? r[0] : DELAY;
        irqs = irqs_off();
        if (!G.count++) {
            G.waits = old;                      /* 0: not until it is off */
            G.due = TICKS + old;
        }
        irqs_back(irqs);
        return 0;
    case 1:                                     /* Off */
        if (!G.count || --G.count) return 0;
        G.percent = ~0u;
        G.lights = 0;
        return 0;
    case 2:                                     /* Smash */
        G.count = 0;
        G.percent = ~0u;
        G.lights = 0;
        return 0;
    case 4: G.percent = r[0]; return 0;
    case 5:                                     /* LEDs */
        old = G.lights;
        G.lights = (old & r[1]) ^ r[0];
        r[0] = old;
        return 0;
    }
    return &unknown;
}
