/* SPDX-License-Identifier: Apache-2.0
 * areas.c - the memory areas that can change their size: the module area, the
 * screen and the RAM disc.
 *
 * Written from the public RISC OS 2 descriptions only: OS_ReadDynamicArea,
 * OS_ChangeDynamicArea, and *Configure RMASize, ScreenSize and RamFsSize for
 * the next reset.  Pages come from the end of the application space, or in the
 * desktop from the free ones, and go back there.
 *
 * The screen is special: it has the first pages of RAM, in their order.  If one
 * that it needs is in use, what is in there moves to another page.  The other
 * areas never get such pages.
 *
 * What a soft reset has to know is at RS_BASE of ../irq.h: how much more memory
 * than at first the module area has and which pages, and those of the RAM disc.
 * It starts with all pages where the boot puts them, and only moves these
 * again.
 */
#include "kernel.h"
#include "wimp.h"
#include "hooks.h"
#include "library.h"

#define RAM_DISC    0x1000000u
#define HEAP        0x1840000u                  /* the module area's blocks */
#define HEAP_TOP    0x1C00000u
#define SCREEN_END  0x2000000u
#define DISC_SIZE   WORD(0x01807F24)            /* RS_DISC: bytes */
#define SCREEN_SIZE WORD(0x01807F28)            /* RS_SCREEN: bytes */
#define HEAP_MORE   WORD(0x01807F2C)            /* RS_HEAP: bytes */
#define HEAP_PAGE   ((volatile u8 *)0x01807F30) /* RS_HEAP_PAGES */
#define DISC_PAGE   ((volatile u8 *)0x01807F80) /* RS_PAGES */
#define RUNNING     WORD(0x1A1C)                /* a program is */
#define MODE_SIZE   BLOCK(48)                   /* bytes that the mode needs */
enum { DISC_MOST = 128, HEAP_MOST = 72, LEAST_LEFT = 0x20000 };     /* pages, bytes */
enum { USUAL_SCREEN = 160 * 1024 };

struct block { u32 size, used; struct block *next; };

static u32 page_size(void) { return 1u << k_page_shift(); }
/* The most memory for the screen, which the boot has mapped for it. */
static u32 screen_most(void) { return RAM > 0x100000 ? 0x78000 : 0x28000; }
u32 screen_size(void) { return SCREEN_SIZE; }
static int for_screen(u32 page) { return page << k_page_shift() < screen_most(); }
static u32 heap_first(void)                     /* what the boot gives it */
{
    return (RAM < 0x100000 ? 0x100000 : RAM > 0x400000 ? 0x400000 : RAM) >> 3;
}

/* What is in a page goes to another one, which takes its place. */
static void move_page(u32 from, u32 to)
{
    u32 size = page_size(), i, at = k_address_of(from);
    task *t;
    mem_copy((u8 *)0x2000000 + to * size, (u8 *)0x2000000 + from * size, size);
    k_put_page(from, ~0u);
    k_put_page(to, at);
    for (i = 0; i < DISC_SIZE / size; i++) if (DISC_PAGE[i] == from) DISC_PAGE[i] = to;
    for (i = 0; i < HEAP_MORE / size; i++) if (HEAP_PAGE[i] == from) HEAP_PAGE[i] = to;
    if (!W) return;
    for (t = W->tasks; t; t = t->next)
        for (i = 0; i < t->pages; i++) if (t->page[i] == from) t->page[i] = to;
}

static void new_end(u32 end)
{
    if (ENV[0] == APP_END) ENV[0] = end;
    APP_END = end;
}
/* Pages come from the application space: without the desktop, or if all it has
 * is the program or prompt that was there before, as after *IconSprites. */
static int from_program(void)
{
    return !W || (!W->free && !W->tasks->next && !W->tasks->known);
}
/* The program gets a page more, or loses its last one. */
static void add_page(u32 page)
{
    k_put_page(page, APP_END);
    if (W) W->tasks->page[W->tasks->pages++] = page;
    new_end(APP_END + page_size());
}
/* The last page of the application space, or a free one -> it, or ~0. */
static u32 last_page(void)
{
    u32 size = page_size(), page;
    if (!from_program()) return W->free ? W->free_page[--W->free] : ~0u;
    if (APP_END < 0x8000 + LEAST_LEFT + size) return ~0u;
    page = k_page_at(APP_END - size);
    new_end(APP_END - size);
    if (W) W->tasks->pages--;
    k_put_page(page, ~0u);
    return page;
}
/* The same, but not one that the screen could need. */
static u32 take_page(void)
{
    int program = from_program();
    u32 page = last_page(), size = page_size(), at, i, other;
    if (page == ~0u || !for_screen(page)) return page;
    if (!program) {
        for (i = 0; i < W->free; i++)
            if (!for_screen(W->free_page[i])) {
                other = W->free_page[i];
                W->free_page[i] = page;
                return other;
            }
        W->free++;
        return ~0u;
    }
    for (at = APP_END - size; at >= 0x8000; at -= size)
        if (!for_screen(other = k_page_at(at))) {
            move_page(other, page);
            return other;
        }
    add_page(page);
    return ~0u;
}
static void give_page(u32 page)
{
    if (from_program()) add_page(page);
    else {
        k_put_page(page, ~0u);
        W->free_page[W->free++] = page;
    }
}

/* ---- each area: n pages more, or fewer if less than 0 -> how many it was ---- */

static u32 change_disc(int n)
{
    u32 size = page_size(), old = DISC_SIZE / size, now = old, least, page;
    if (n > 0) {
        for (; n && now < DISC_MOST && (page = take_page()) != ~0u; n--, now++) {
            DISC_PAGE[now] = page;
            DISC_SIZE = (now + 1) * size;
            k_put_page(page, RAM_DISC + now * size);
        }
        if (now > old) disc_in_memory(DISC_SIZE >> 8, !old);
        return now - old;
    }
    least = (disc_least(7) * 256 + size - 1) / size;
    for (; n && now > least; n++) {
        DISC_SIZE = --now * size;
        give_page(DISC_PAGE[now]);
    }
    if (now < old) {
        if (now) disc_in_memory(DISC_SIZE >> 8, 0);
        else ram_disc_gone();
    }
    return old - now;
}

static u32 change_heap(int n)
{
    u32 size = page_size(), start = HEAP + heap_first(), old = HEAP_MORE / size, now = old, page;
    struct block *b = (struct block *)HEAP, *before = 0;
    while (b->next) { before = b; b = b->next; }
    if (n > 0) {
        for (; n && now < HEAP_MOST && start + (now + 1) * size <= HEAP_TOP
               && (page = take_page()) != ~0u; n--, now++) {
            HEAP_PAGE[now] = page;
            HEAP_MORE = (now + 1) * size;
            k_put_page(page, start + now * size);
        }
        if (now == old) return 0;
        if (!b->used) b->size += (now - old) * size;
        else {
            b->next = (struct block *)(start + old * size);
            *b->next = (struct block){ (now - old) * size - sizeof *b, 0, 0 };
        }
        return now - old;
    }
    for (; n && now && !b->used && b->size + sizeof *b >= size; n++) {
        if (b->size >= size) b->size -= size;
        else if (b->size + sizeof *b == size && before) before->next = 0;
        else break;
        HEAP_MORE = --now * size;
        give_page(HEAP_PAGE[now]);
        if (before && !before->next) break;
    }
    return old - now;
}

/* The pages of the screen, now that there are n. */
static void put_screen(u32 n)
{
    u32 size = page_size(), i, old = SCREEN_SIZE / size;
    SCREEN_SIZE = n * size;
    WORD(0x164) = WORD(0x10C0) = SCREEN_END - n * size;     /* some programs look here */
    for (i = 0; i < n; i++) {                   /* never two at one address */
        u32 page = n > old ? i : n - 1 - i;
        k_put_page(page, SCREEN_END - (n - page) * size);
    }
}
static u32 change_screen(int n)
{
    u32 size = page_size(), old = SCREEN_SIZE / size, now = old, i, least, bank;
    if (n > 0) {
        for (; n && now < screen_most() / size; n--, now++) {
            u32 page = now, other;
            for (i = 0; W && i < W->free && W->free_page[i] != page; i++) ;
            if (W && i < W->free) W->free_page[i] = W->free_page[--W->free];
            else {
                if ((other = last_page()) == ~0u) break;
                if (other != page) move_page(page, other);
            }
            k_put_page(page, ~0u);
        }
        if (now > old) put_screen(now);
        return now - old;
    }
    least = (MODE_SIZE + size - 1) / size;
    for (; n && now > least; n++) now--;
    if (now == old) return 0;
    for (i = 112; i < 114; i++) {               /* the banks in use */
        bank = BYTE(0x01800790 + i - 166 + 250 - 112);
        if (bank * MODE_SIZE > now * size) os(OS_Byte, i, 1, 0, 0);
    }
    for (i = now; i < old; i++) k_put_page(i, ~0u);
    put_screen(now);
    for (i = now; i < old; i++) give_page(i);
    return old - now;
}

/* ---- resets ---- */

/* The module area gets its pages back, with all where the boot puts them. */
void k_heap_back(void)
{
    u32 size = page_size(), i;
    for (i = 0; i < HEAP_MORE / size; i++)
        k_put_page(HEAP_PAGE[i], HEAP + heap_first() + i * size);
}

/* Later, with the configured sizes in pages, 0 for the usual one.  soft: the
 * module area and the RAM disc stay as they were. */
void areas_reset(u32 soft, u32 heap, u32 screen, u32 disc)
{
    enum { NOT_FREE, FREE };
    u8 use[256];
    u32 size = page_size(), n = k_pages(), i, at, page, count = 0, most;
    ram_disc_forget();
    created_reset(soft);
    fs_reset(soft);
    for (i = 0; i < n; i++) {
        at = k_address_of(i);
        use[i] = at >= 0x8000 && at < RAM_DISC ? FREE : NOT_FREE;
        count += use[i];
    }
    if (soft) disc = DISC_SIZE / size;
    else library_reset();
    most = count - LEAST_LEFT / size;
    if (disc > most) disc = most;
    if (disc > DISC_MOST) disc = DISC_MOST;
    DISC_SIZE = disc * size;
    for (page = n, i = 0; i < disc; i++) {
        if (!soft) {
            do page--; while (!use[page]);
            DISC_PAGE[i] = page;
        }
        use[DISC_PAGE[i]] = NOT_FREE;
        k_put_page(DISC_PAGE[i], RAM_DISC + i * size);
    }
    most = screen_most() / size;
    screen = screen ? screen : USUAL_SCREEN / size;
    at = (MODE_SIZE + size - 1) / size;
    if (screen < at) screen = at;
    for (i = 0; i < most && k_address_of(i) >= SCREEN_END - screen_most(); i++) ;
    if (screen > i) screen = i;                 /* some went elsewhere */
    for (; i-- > screen; ) {
        use[i] = FREE;
        k_put_page(i, ~0u);
    }
    put_screen(screen);
    /* The application space starts with those that the screen could need. */
    at = 0x8000;
    for (count = 0; count < 2; count++)
        for (i = 0; i < n; i++)
            if (use[i] && for_screen(i) == !count) {
                k_put_page(i, at);
                at += size;
            }
    APP_END = ENV[0] = at;
    if (!soft && heap) change_heap(heap);
    if (disc) disc_in_memory(DISC_SIZE >> 8, !soft);
}

/* ---- the calls ---- */

/* OS_ReadRAMFsLimits, OS_ReadDynamicArea and OS_ChangeDynamicArea: r0 = area,
 * r1 = bytes, less than 0 to make it smaller -> r1 = bytes moved */
const oserror *k_ram_area(swi_frame *f)
{
    ROM_ERROR(no_move, 0x1C0, "Unable to move memory");
    ROM_ERROR(in_use, 0x1C1, "Memory in use");
    ROM_ERROR(unknown, 0x1C2, "Unknown memory area");
    u32 number = f->number & 0xFF, size = page_size(), had = DISC_SIZE, bytes, moved;
    int by = f->r1, pages;
    if (number == 0x4A) {
        f->r0 = RAM_DISC;
        f->r1 = RAM_DISC + had;
        return 0;
    }
    if (number == 0x5C) {
        static const u32 start[6] = { 0x1C00000, HEAP, 0, 0x1400000, 0x1E00000, RAM_DISC };
        u32 area = f->r0;
        if (area > 5) return unknown;
        f->r0 = area == 2 ? SCREEN_END - SCREEN_SIZE : start[area];
        if (area == 4) { f->r1 = font_cache(0); return 0; }
        if (area == 3) { f->r0 = (u32)sprite_area(&f->r1); return 0; }
        f->r1 = area == 1 ? heap_first() + HEAP_MORE : area == 2 ? SCREEN_SIZE
              : area == 5 ? had : 0;
        return 0;
    }
    if (!by) return 0;
    if (f->r0 < 1 || f->r0 > 5) return no_move;
    if (from_program() && RUNNING && by > 0 && f->r0 != 3 && f->r0 != 4) {              /* it may agree */
        u32 r[11] = { 257, f->r1 }, q[11] = { by, 0, ENV[3 * 15] ? ENV[3 * 15] : 0x8000 };
        if (service(0x11, q)) return in_use;             /* Service_Memory */
        if (swi(0x33, r) || r[0]) return in_use;
    }
    if (by > 0x1000000) by = 0x1000000;
    if (by < -0x1000000) by = -0x1000000;
    pages = (by + (int)size - 1) >> k_page_shift();     /* up, also if it is less than 0 */
    bytes = (pages < 0 ? -pages : pages) * size;
    if (f->r0 == 3) moved = sprite_change(pages * (int)size);
    else if (f->r0 == 4) {
        int had = font_cache(0);
        moved = font_cache(pages * (int)size) - had;
        if ((int)moved < 0) moved = -moved;
    }
    else moved = size * (f->r0 == 1 ? change_heap(pages) : f->r0 == 2 ? change_screen(pages)
                                               : change_disc(pages));
    f->r1 = moved;
    if (moved) {
        os(OS_ServiceCall, 0, 0x4E, 0, 0);      /* Service_MemoryMoved */
        if (!had != !DISC_SIZE) filer_discs();
    }
    return moved < bytes ? no_move : 0;
}

/* There is no block of that size in the module area -> 1 if it is larger now. */
u32 k_heap_grow(u32 bytes)
{
    u32 size;
    if (!k_page_shift() || (RUNNING && from_program()) || bytes > HEAP_TOP - HEAP) return 0;
    size = page_size();
    return change_heap((bytes + sizeof(struct block) + size - 1) / size);
}
