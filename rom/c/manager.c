/* SPDX-License-Identifier: Apache-2.0
 * manager.c - *Desktop, and the task manager: the icon at the right of the
 * icon bar and the window with the tasks and their memory.
 *
 * It is a task like any other, but its code runs in SVC mode in the ROM and
 * it has no memory at &8000.
 */
#include "kernel.h"
#include "desktop.h"
#include "command.h"
#include "hooks.h"

/* ---- what the filer uses too ---- */

u32 wimp(int number, u32 r0, void *block, u32 r2, u32 r3)
{
    u32 r[11] = { r0, (u32)block, r2, r3 };
    return swi(0x400C0 + number, r) ? ~0u : r[0];
}
u32 wait_event(u32 mask, void *block, u32 time)
{
    return wimp(time ? 0x21 : 7, mask, block, now() + time, 0);
}
char *add(char *to, const char *s)
{
    while ((u8)*s >= ' ') *to++ = *s++;
    *to = 0;
    return to;
}
char *add_number(char *to, u32 n)
{
    if (n >= 10) to = add_number(to, n / 10);
    *to++ = '0' + n % 10;
    *to = 0;
    return to;
}
int same(const char *a, const char *b)
{
    for (;; a++, b++) {
        int c = (u8)*a, d = (u8)*b;
        if (c >= 'a' && c <= 'z') c -= 32;
        if (d >= 'a' && d <= 'z') d -= 32;
        if (c < ' ') c = 0;
        if (d < ' ') d = 0;
        if (c != d) return 0;
        if (!c) return 1;
    }
}
void complain(err e)
{
    u32 r[11] = { (u32)e, 1, (u32)W->now->name };
    if (e) swi(0x400C0 + 0x1F, r);
}
void menu_start(maker *m, u32 *space, u32 words, const char *title)
{
    mem_set(space, 0, 28);
    for (int i = 0; i < 12 && title[i]; i++) ((char *)space)[i] = title[i];
    space[3] = 0x00070207;
    space[4] = str_len(title) * 16;
    space[5] = 44;
    m->data = space;
    m->n = 0;
    m->end = (char *)(space + words);
}
static u32 *next_item(maker *m, u32 flags, const void *sub, int length)
{
    u32 *item = m->data + 7 + 6 * m->n++;
    if (m->n > 1) item[-6] &= ~(1u << 7);
    item[0] = (flags & 0xFF) | 1 << 7;
    item[1] = sub ? (u32)sub : ~0u;
    item[2] = I_TEXT | I_VCENTRE | I_FILL | 7 << 24 | (flags & M_SHADED ? I_SHADED : 0);
    if ((u32)length * 16 + 16 > m->data[4]) m->data[4] = length * 16 + 16;
    return item;
}
/* The texts are at the end of the space, from the top down. */
void menu_item(maker *m, u32 flags, const void *sub, const char *text)
{
    int n = str_len(text);
    u32 *item = next_item(m, flags, sub, n);
    m->end -= n + 1;
    add(m->end, text);
    item[2] |= I_INDIRECT;
    item[3] = (u32)m->end;
    item[4] = ~0u;
    item[5] = n + 1;
}
void menu_writable(maker *m, char *text, u32 size, const char *valid)
{
    u32 *item = next_item(m, 4, 0, size < 24 ? size : 24);
    item[2] |= I_INDIRECT;
    item[3] = (u32)text;
    item[4] = valid ? (u32)valid : ~0u;
    item[5] = size;
}

/* ---- the task manager ---- */

enum { ROW = 40, WIDE = 760, MOST = 24, NAME_WIDTH = 288, BARS = NAME_WIDTH + 96 };
enum { FREE, NEXT, RAM_BAR, FIRST };            /* the rows, FIRST: of the tasks */
typedef struct {
    u32 block[64];
    u32 window;
    int icon;
    u32 menu[64], info[48], modes[32], tasks[32];
    char line[128], mode[4];
    u32 known[MOST], memory[MOST];              /* as shown */
    int rows, chosen;
    int pulled;                                 /* the bar held by the mouse, or 0 */
    u32 leaving;                                /* when to give up waiting */
    char start[256];                            /* parameters of *Desktop */
} manager;
static manager *M __attribute__((section(".kernel_bss")));

static u32 kilobytes(u32 pages)
{
    return pages * W->page_size >> 10;
}
/* The rows: free memory, that for the next task, the RAM disc and the tasks. */
static int read_rows(void)
{
    int n = FIRST, changed = 0;
    u32 next = W->next_slot >> 10, seen[MOST], memory[MOST];
    seen[FREE] = 0; memory[FREE] = kilobytes(W->free);
    seen[NEXT] = 1; memory[NEXT] = next;
    seen[RAM_BAR] = 2; memory[RAM_BAR] = ram_disc_size() >> 10;
    for (task *t = W->tasks; t && n < MOST; t = t->next)
        if (t->known) { seen[n] = t->handle; memory[n++] = kilobytes(t->pages); }
    changed = n != M->rows || mem_cmp(seen, M->known, n * 4) || mem_cmp(memory, M->memory, n * 4);
    mem_copy(M->known, seen, n * 4);
    mem_copy(M->memory, memory, n * 4);
    M->rows = n;
    return changed;
}
static void draw_tasks(void)
{
    u32 *b = M->block, more;
    b[0] = M->window;
    for (more = wimp(8, 0, b, 0, 0); more && more != ~0u; more = wimp(10, 0, b, 0, 0)) {
        int x = b[1] - b[5], y = b[4] - b[6];
        for (int i = 0; i < M->rows; i++) {
            int top = y - 8 - i * ROW - (i >= FIRST ? 16 : 0), size = M->memory[i] / 4;
            const char *name = i == FREE ? "Free" : i == NEXT ? "Next" : "RAM disc";
            char text[16];
            if (i >= FIRST) { task *t = task_of(M->known[i]); name = t ? t->name : ""; }
            text_at(x + 12, top, name, text_length(name), 7);
            add(add_number(text, M->memory[i]), "K");
            text_at(x + NAME_WIDTH + 80 - str_len(text) * 16, top, text, str_len(text), 7);
            if (size > WIDE - BARS - 16) size = WIDE - BARS - 16;
            fill((box){ x + BARS, top - 28, x + BARS + (size & -4), top - 4 },
                 i >= FIRST ? 8 : i == FREE ? 10 : i == NEXT ? 11 : 14);
        }
        fill((box){ x, y - 16 - FIRST * ROW, x + WIDE, y - 12 - FIRST * ROW }, 4);
    }
}
static int height_of_rows(void)
{
    return M->rows * ROW + 32;
}
static void rows_changed(int always)
{
    u32 *b = M->block;
    if (!read_rows() && !always) return;
    u32 extent[4] = { 0, -(MOST * ROW + 32), WIDE, 0 };
    wimp(0x17, M->window, extent, 0, 0);
    b[0] = M->window;
    wimp(0x0B, 0, b, 0, 0);
    if (!(b[8] & W_OPEN) && !always) return;
    b[2] = b[4] - height_of_rows();
    if (always) b[7] = ~0u;
    wimp(5, 0, b, 0, 0);
    {
        u32 r[11] = { M->window, 0, -5000, WIDE, 0 };
        swi(0x400C0 + 0x11, r);
    }
}

static void open_menu(int x, int y)
{
    maker m, s;
    menu_start(&s, M->info, 48, "Info");
    menu_item(&s, 0, 0, "synthrom200 desktop");
    menu_item(&s, 0, 0, "Version 2.00");
    menu_start(&s, M->modes, 32, "Mode");
    add_number(M->mode, W->mode);
    menu_writable(&s, M->mode, 4, "A0-9");
    menu_start(&s, M->tasks, 32, "New task");
    menu_writable(&s, M->line, 100, 0);
    menu_start(&m, M->menu, 64, "Tasks");
    menu_item(&m, 0, M->info, "Info");
    menu_item(&m, 0, 0, "Task display");
    menu_item(&m, 0, M->tasks, "New task");
    menu_item(&m, M_LINE, M->modes, "Mode");
    if (M->chosen >= 0) {
        task *t = task_of(M->known[M->chosen]);
        char text[48];
        add(add(add(text, "Quit '"), t ? t->name : ""), "'");
        menu_item(&m, t && t != W->now ? 0 : M_SHADED, 0, text);
    }
    menu_item(&m, 0, 0, "Exit");
    wimp(0x14, 0, M->menu, x, y);
}
static void message(int reason, u32 to, u32 action)
{
    u32 b[5] = { 20, 0, 0, 0, action };
    wimp(0x27, reason, b, to, 0);
}
static void leave(void)
{
    message(E_MESSAGE, 0, 0);                   /* Message_Quit */
    M->leaving = now() + 200;
}
static void menu_choice(const u32 *b)
{
    u32 item = b[0];
    if (M->chosen < 0 && item >= 4) item++;
    switch (item) {
    case 1: rows_changed(1); break;
    case 2:
        if (b[1] == 0 && M->line[0] >= ' ') complain(start_task(M->line, 0));
        break;
    case 3:
        if (b[1] == 0) {
            u32 r[11] = { 10, (u32)M->mode };
            if (!swi(OS_ReadUnsigned, r) && r[2] <= 28 && r[2] != 3 && r[2] != 6 && r[2] != 7)
                wimp(0x23, r[2], 0, 0, 0);
        }
        break;
    case 4: message(E_MESSAGE, M->known[M->chosen], 0); break;
    case 5:                                     /* may it end? */
        message(E_RECORDED, 0, 8);
        break;
    }
}
static void make_window(void)
{
    static const u32 block[22] = { 240, 400, 240 + WIDE, 700, 0, 0, ~0u,
        W_NEW | W_MOVE | W_BACK | W_CLOSE | W_TITLE | W_TOGGLE | W_VBAR,
        0x01070207, 0x000C0103, 0, -1000, WIDE, 0, I_TEXT | I_HCENTRE | I_VCENTRE, 6 << 12,
        0, 0, 0x6B736154, 0x73, 0, 0 };         /* "Tasks" */
    static const u32 on_bar[9] = { ~0u, 0, 16, 68, 84, I_SPRITE | 3 << 12,
        0x74697773, 0x72656863, 0 };            /* "switcher" */
    M->window = wimp(1, 0, (void *)block, 0, 0);
    M->icon = wimp(2, 0, (void *)on_bar, 0, 0);
}

/* The row of the window at that height of the screen. */
static int row_at(int y)
{
    window *w = find_window(M->window);
    y = w->vis.y1 - w->sy - y - 8;
    if (y >= FIRST * ROW + 16) y -= 16;
    return y / ROW;
}
/* The bars of the next task and of the RAM disc can be pulled with Select. */
static void pull(void)
{
    window *w = find_window(M->window);
    u32 p[5], r[11];
    int size;
    wimp(0x0F, 0, p, 0, 0);
    size = ((int)p[0] - (w->vis.x0 - w->sx) - BARS) * 4;            /* in K */
    if (size < 0) size = 0;
    if (M->pulled == NEXT) {
        r[0] = r[2] = ~0u;
        r[1] = size << 10;
        swi(0x400C0 + 0x2C, r);
    } else if (M->pulled == RAM_BAR) {
        r[0] = 5;
        r[1] = (size << 10 & -W->page_size) - ram_disc_size();
        swi(0x2A, r);                           /* as far as it can */
    }
    if (!(p[2] & SELECT)) M->pulled = 0;
    rows_changed(0);
}

static void do_command(char *line)
{
    u32 r[11] = { (u32)line };
    err e = swi(OS_CLI, r);
    if (!e) return;
    os(OS_Write0, (u32)e->text, 0, 0, 0);
    os(OS_NewLine, 0, 0, 0, 0);
}
/* F12: commands until an empty line.  When a command was a program, this is
 * called again. */
static void command_line(void)
{
    char *line = W->now->line;
    for (;;) {
        /* a task that starts closes it */
        if (!W->text_window) command_window((u32)"Command line");
        command_window(1);
        u32 r[11] = { (u32)line, 255, ' ', 255 };
        os(OS_WriteC, '*', 0, 0, 0);
        if (swi(OS_ReadLine, r) || (r[10] & CARRY) || !r[1]) break;
        line[r[1]] = 0;
        do_command(line);
    }
    command_window(~0u);
}
/* *ShellCLI and *GOS: the same in the desktop.  Outside it, *Quit or a program
 * ends it, and an empty line if blank_ends; Escape then too, and if it is -1. */
void command_loop(int blank_ends)
{
    if (W) { complain(start_code(command_line, "Command line", 1)); return; }
    command_prompt("*", blank_ends, 0);
}
/* Takes commands until *end is not 0, if there is one */
void command_prompt(const char *prompt, int blank_ends, volatile const u32 *end)
{
    char line[256];
    while (!end || !*end) {
        u32 r[11] = { (u32)line, 255, ' ', 255 };
        os(OS_Write0, (u32)prompt, 0, 0, 0);
        if (swi(OS_ReadLine, r)) return;
        if (r[10] & CARRY) {                    /* Escape */
            os(OS_Byte, 126, 0, 0, 0);
            os(OS_NewLine, 0, 0, 0, 0);
            if (blank_ends) return;
            continue;
        }
        if (!r[1] && blank_ends > 0) return;
        line[r[1]] = 0;
        do_command(line);
    }
}

void manager_task(void)
{
    u32 *b = M->block, r;
    {
        u32 q[11] = { 200, 0x4B534154, (u32)"Task Manager" };
        swi(0x400C0, q);
    }
    make_window();
    M->chosen = -1;
    for (;;) {
        r = wait_event(0, b, M->pulled ? 5 : 50);
        if (M->leaving) {
            int others = 0;
            for (task *t = W->tasks; t; t = t->next) others += t->known && t != W->now;
            if (!others || (int)(now() - M->leaving) >= 0) return;
        }
        switch (r) {
        case E_NULL:
            if (M->pulled) pull();
            else rows_changed(0);
            break;
        case E_REDRAW: draw_tasks(); break;
        case E_OPEN: wimp(5, 0, b, 0, 0); break;
        case E_CLOSE: wimp(6, 0, b, 0, 0); break;
        case E_CLICK: {
            int x = b[0], y = b[1];
            M->chosen = -1;
            if (b[2] == MENU) {
                if (b[3] == M->window) {
                    int row = row_at(y);
                    if (row >= FIRST && row < M->rows) M->chosen = row;
                    open_menu(x - 64, y);
                } else
                    open_menu(x - 64, 96 + 40 + 5 * 44 + 24);
            } else if (b[3] == ~1u) rows_changed(1);
            else if (b[2] == SELECT << 4) {
                int row = row_at(y);
                if (row > FREE && row < FIRST) M->pulled = row;
            }
            break;
        }
        case E_MENU: menu_choice(b); break;
        case E_KEY:
            if (b[6] == 0x1CC) complain(start_code(command_line, "Command line", 1));     /* F12 */
            break;
        case E_MESSAGE: case E_RECORDED:
            if (b[4] == 0) leave();
            break;
        case E_ACK:
            if (b[4] == 8) leave();             /* nobody minds */
            break;
        }
    }
}

/* ---- SWIs ---- */

err manager_swi(u32 *r, u32 number)
{
    if (!W) return problem(0x284, "The desktop is not running");
    if (number == 0) {                          /* TaskNameFromHandle */
        task *t = task_of(r[0]);
        if (!t) return problem(0x285, "There is no such task");
        r[0] = (u32)t->name;
        return 0;
    }
    if (number == 1) {                          /* EnumerateTasks: r0 = which, */
        u32 *b = (u32 *)r[1], n = r[2];         /* r1 = 16 bytes for each */
        int i = 0;
        for (task *t = W->tasks; t; t = t->next, i++) {
            if (!t->known || i < (int)r[0]) continue;
            if (n < 16) { r[0] = i; r[1] = (u32)b; r[2] = n; return 0; }
            b[0] = t->handle;
            b[1] = (u32)t->name;
            b[2] = t->pages * W->page_size;
            b[3] = 0;
            b += 4;
            n -= 16;
        }
        r[0] = ~0u;
        r[1] = (u32)b;
        r[2] = n;
        return 0;
    }
    if (number == 2) {
        if (M) message(E_RECORDED, 0, 8);
        return 0;
    }
    return problem(0x1E6, "Unknown task manager call");
}

/* ---- *Desktop ---- */

/* In the place of the program that was running. */
static void desktop(void)
{
    u32 r[11];
    err e = desktop_starts();
    if (!e) {
        W->desktop = 1;
        boot_done();
        start_code(filer_task, "Filer", 0);
        for (;;) {                              /* tasks of other modules */
            r[1] = 0x49;
            if (swi(OS_ServiceCall, r) || r[1]) break;
            start_task((const char *)r[0], 0);
        }
        tell(0x4A, 0, 0, 0);                    /* Service_StartedWimp */
        if (M->start[0]) start_task(M->start, 0);
        manager_task();
        desktop_ends();
    }
    give_back(M);
    M = 0;
    os(OS_Exit, 0, 0, 0, 0);
    for (;;) ;
}
err desktop_command(const char *line)
{
    int n;
    if (W && (W->desktop || W->tasks->next)) return problem(0x28D, "The desktop is running already");
    M = get_room(sizeof *M);
    if (!M) return problem(0x280, "The window manager needs more memory");
    mem_set(M, 0, sizeof *M);
    for (n = 0; (u8)line[n] >= ' ' && n < 255; n++) M->start[n] = line[n];
    fresh_stack(desktop);
}
