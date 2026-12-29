/* SPDX-License-Identifier: Apache-2.0
 * ramdisc.c - the RAM disc, drive 7 of disc.c: a disc like the others, with its
 * sectors in memory from RAM_DISC on.
 *
 * Written from the public RISC OS 2 descriptions only: *Configure RamFsSize says
 * how large it is from the next hard reset on, and OS_ChangeDynamicArea, area
 * 5, changes the size at once.  Its pages are taken from the end of the
 * application space, or in the desktop from the free ones.
 *
 * Which pages it has is kept at RS_DISC of ../irq.h, which a soft reset leaves
 * alone.  That reset puts the pages back where application space was, so they
 * are only moved again and the files are still there.
 */
#include "kernel.h"
#include "wimp.h"

#define RAM_DISC   0x1000000u
#define DISC_SIZE  WORD(0x01807F24)             /* RS_DISC: bytes */
#define DISC_PAGE  ((volatile u8 *)0x01807F80)  /* RS_PAGES */
#define RUNNING    WORD(0x1A1C)                 /* a program is */
#define CSD        WORD(0x1F90)
#define LIBRARY    WORD(0x1FB0)
enum { MOST = 128, LEAST_LEFT = 0x20000 };  /* pages, bytes */

/* The current directory of the filing system that is not the current one. */
static u32 others[3] __attribute__((section(".kernel_bss")));
/* No filing system is selected while CSD is 0 and this is not: 1 + CSD then. */
static u32 none __attribute__((section(".kernel_bss")));

static u32 page_size(void) { return 1u << k_page_shift(); }
u32 ram_disc_size(void) { return DISC_SIZE; }

/* n sectors from or to p -> 1, or 0 if there are none. */
u32 ram_disc_sectors(u32 write, u32 sector, u8 *p, u32 n)
{
    u8 *at = (u8 *)(RAM_DISC + (sector << 8));
    if (sector + n > DISC_SIZE >> 8) return 0;
    if (write) mem_copy(at, p, n << 8);
    else mem_copy(p, at, n << 8);
    return 1;
}

static void put(u32 i) { k_put_page(DISC_PAGE[i], RAM_DISC + (i << k_page_shift())); }

/* At a reset, with all pages where the boot puts them.  soft: with the pages
 * and the files it had; otherwise a new one of that many pages. */
void ram_disc_reset(u32 soft, u32 pages)
{
    u32 size = page_size(), top = APP_END, to, i, n;
    mem_set(others, 0, sizeof others);
    none = 0;
    if (!soft) created_reset();
    fs_reset(soft);
    if (soft) pages = DISC_SIZE >> k_page_shift();
    n = (top - 0x8000 - LEAST_LEFT) / size;
    if (pages > n) pages = n;
    if (pages > MOST) pages = MOST;
    DISC_SIZE = pages * size;
    if (!pages) return;
    for (i = 0; i < pages; i++) {
        if (!soft) DISC_PAGE[i] = k_page_at(top - (pages - i) * size);
        put(i);
    }
    /* What application space has beyond its new end goes to its holes. */
    APP_END = ENV[0] = top - pages * size;
    for (to = 0x8000; to < APP_END; to += size)
        if (k_page_at(to) == k_pages()) {
            do top -= size; while (k_page_at(top) == k_pages());
            k_put_page(k_page_at(top), to);
        }
    disc_in_memory(DISC_SIZE >> 8, !soft);
}

/* Makes it larger or smaller by up to that many pages -> how many it was. */
static u32 change(int pages)
{
    u32 size = page_size(), old = DISC_SIZE / size, n = old, least, page;
    if (pages > 0) {
        for (; pages && n < MOST; pages--, n++) {
            if (W) {
                if (!W->free) break;
                page = W->free_page[--W->free];
            } else {
                if (APP_END < 0x8000 + LEAST_LEFT + size) break;
                APP_END = ENV[0] = APP_END - size;
                page = k_page_at(APP_END);
            }
            DISC_PAGE[n] = page;
            put(n);
        }
        if (n > old) {
            DISC_SIZE = n * size;
            disc_in_memory(DISC_SIZE >> 8, !old);
        }
        return n - old;
    }
    least = (disc_least(7) * 256 + size - 1) / size;
    for (; pages && n > least; pages++) {
        page = DISC_PAGE[--n];
        if (W) {
            k_put_page(page, ~0u);
            W->free_page[W->free++] = page;
        } else {
            k_put_page(page, APP_END);
            APP_END = ENV[0] = APP_END + size;
        }
    }
    if (n < old) {
        DISC_SIZE = n * size;
        if (n) disc_in_memory(DISC_SIZE >> 8, 0);
        else {
            disc_reset();
            fs_forget(1);
        }
    }
    return old - n;
}

/* OS_ReadRAMFsLimits, OS_ReadDynamicArea 5 and OS_ChangeDynamicArea: r0 = area,
 * r1 = bytes, less than 0 to make it smaller -> r1 = bytes moved */
const oserror *k_ram_area(swi_frame *f)
{
    static const oserror no_move = { 0x1C0, "Unable to move memory" },
                         in_use = { 0x1C1, "Memory in use" };
    u32 number = f->number & 0xFF, size = page_size(), had = DISC_SIZE, bytes, moved;
    int by = f->r1;
    if (number == 0x4A || number == 0x5C) {
        f->r0 = RAM_DISC;
        f->r1 = number == 0x4A ? RAM_DISC + had : had;
        return 0;
    }
    if (!by) return 0;
    if (f->r0 != 5) return &no_move;
    if (!W && RUNNING) return &in_use;
    bytes = by < 0 ? -(u32)by : (u32)by;
    moved = change(by < 0 ? -(int)((bytes + size - 1) / size) : (int)((bytes + size - 1) / size)) * size;
    f->r1 = moved;
    if (moved) {
        os(0x30, 0, 0x4E, 0, 0);                /* Service_MemoryMoved */
        if (!had != !DISC_SIZE) filer_discs();
    }
    return moved < bytes ? &no_move : 0;
}

/* *RAM and *ADFS: the current directory is on the RAM disc, or not -> 0 if
 * there is none. */
u32 k_filing_system(u32 ram)
{
    u32 was;
    if (ram && !hard_ready(8 - ram)) return 0;
    if (fs_is_none()) CSD = none - 1;
    none = 0;
    was = CSD;
    fs_selected();
    if (fs_group(was) == ram) return 1;
    others[fs_group(was)] = was;
    CSD = other_directory(ram);
    return 1;
}
/* OS_FSControl 14 with 0: names without a filing system are errors until one
 * is selected, or a directory. */
void fs_none(void)
{
    if (!fs_is_none()) none = 1 + CSD;
    CSD = 0;
}
int fs_is_none(void) { return none && !CSD; }
/* Where names of that filing system start if it is not the current one. */
u32 other_directory(u32 ram)
{
    return others[ram] ? others[ram] : ram ? (8 - ram) << 29 | 2 : 2;
}
/* That filing system is not there any more. */
void fs_forget(u32 ram)
{
    if (fs_group(CSD) == ram) CSD = other_directory(0);
    if (fs_group(LIBRARY) == ram) LIBRARY = 0;
    others[ram] = 0;
}
