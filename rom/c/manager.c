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

enum { ROW = 40, WIDE = 840, MOST = 64, NAME_WIDTH = 320, BARS = NAME_WIDTH + 96, SCALE = 4 };
/* What a row is about: one of these, or the handle of a task */
enum { APPS_TITLE, NEXT, FREE, MODULES_TITLE, HEAP_FREE, HEAP_BLOCK, SYSTEM_TITLE, SCREEN_ROW,
       CURSOR, STACK, HEAP, FONTS, SPRITES, RAM_BAR, APPS_FREE, APPS_USED, WORKSPACE, TOTAL, KINDS };
static const char *const row_names[KINDS] = { "Application tasks:", "Next", "Free", "Module tasks:",
    "Free in RMA", "Largest block", "System memory allocation:", "Screen memory",
    "Cursor/System/Sound", "System heap/stack", "Module area", "Font cache", "System sprites",
    "RAM disc", "Applications (free)", "Applications (used)", "System workspace", "Total" };
/* The number of the area for OS_ChangeDynamicArea + 1, for those with a red bar */
static const u8 areas[KINDS] = { [SCREEN_ROW] = 3, [HEAP] = 2, [FONTS] = 5, [SPRITES] = 4, [RAM_BAR] = 6 };
typedef struct { u32 what, memory; } row;       /* in K */
typedef struct {
    u32 block[64];
    u32 window;
    int icon;
    u32 menu[72], info[48], modes[32], tasks[32];
    char line[128], mode[4];
    row row[MOST];                              /* as shown */
    int rows;
    u32 chosen;                                 /* the task for Quit, or 0 */
    int pulled;                                 /* the bar held by the mouse, or 0 */
    u32 leaving;                                /* when to give up waiting */
    char start[256];                            /* parameters of *Desktop */
} manager;
static manager *M __attribute__((section(".kernel_bss")));

static int is_title(u32 what) { return what == APPS_TITLE || what == MODULES_TITLE || what == SYSTEM_TITLE; }
static int is_free(u32 what) { return what == NEXT || what == FREE; }
static int is_task(u32 what) { return what >= KINDS; }
static u32 area_size(u32 what)
{
    u32 r[11] = { areas[what] - 1 };
    return swi(0x5C, r) ? 0 : r[1];             /* OS_ReadDynamicArea */
}
/* The memory in K, by where it is */
static void read_memory(u32 *k)
{
    u32 r[11] = { 5 }, i, shift = k_page_shift();
    mem_set(k, 0, KINDS * 4);
    k[APPS_FREE] = W->free << shift >> 10;
    k[NEXT] = W->next_slot >> 10;               /* a part of what is free */
    if (k[NEXT] > k[APPS_FREE]) k[NEXT] = k[APPS_FREE];
    k[FREE] = k[APPS_FREE] - k[NEXT];
    if (!swi(0x1E, r)) {                        /* OS_Module */
        k[HEAP_FREE] = r[3] >> 10;
        k[HEAP_BLOCK] = r[2] >> 10;
    }
    for (i = SCREEN_ROW; i <= RAM_BAR; i++) if (areas[i]) k[i] = area_size(i) >> 10;
    for (task *t = W->tasks; t; t = t->next) k[APPS_USED] += t->pages << shift >> 10;
    k[TOTAL] = k_pages() << shift >> 10;
    for (i = 0; i < k_pages(); i++) {
        u32 at = k_address_of(i);
        if (at >= 0x1C00000 && at < 0x1E00000) k[STACK] += 1u << shift >> 10;
        if (at >= 0x1E00000 && at < 0x2000000 - area_size(SCREEN_ROW)) k[CURSOR] += 1u << shift >> 10;
    }
    k[WORKSPACE] = k[TOTAL] - k[SCREEN_ROW] - k[CURSOR] - k[STACK] - k[HEAP] - k[RAM_BAR]
                 - k[APPS_FREE] - k[APPS_USED];
}
static int add_tasks(row *to, int n, int modules)
{
    for (task *t = W->tasks; t && n < MOST - KINDS; t = t->next)
        if (t->known && (t->pages == 0) == modules) to[n++] = (row){ t->handle, t->pages * W->page_size >> 10 };
    return n;
}
static int read_rows(void)
{
    u32 k[KINDS];
    row now[MOST];
    int n = 0, changed;
    read_memory(k);
    for (u32 i = 0; i < KINDS; i++) {
        now[n++] = (row){ i, k[i] };
        if (is_title(i) && i != SYSTEM_TITLE) n = add_tasks(now, n, i == MODULES_TITLE);
    }
    changed = n != M->rows || mem_cmp(now, M->row, n * sizeof *now);
    mem_copy(M->row, now, n * sizeof *now);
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
            u32 what = M->row[i].what, memory = M->row[i].memory;
            int top = y - 8 - i * ROW, size = memory / SCALE;
            const char *name = is_task(what) ? "" : row_names[what];
            char text[16];
            if (top < (int)b[8] || top - ROW > (int)b[10]) continue;
            if (is_task(what)) { task *t = task_of(what); if (t) name = t->name; }
            text_at(x + (is_title(what) ? 12 : 28), top, name, text_length(name), 7);
            if (is_title(what)) continue;
            if (is_task(what) && !memory) continue;
            add(add_number(text, memory), "K");
            text_at(x + NAME_WIDTH + 96 - 16 - str_len(text) * 16, top, text, str_len(text), 7);
            if (what == TOTAL) continue;
            if (size > WIDE - BARS - 16) size = WIDE - BARS - 16;
            fill((box){ x + BARS, top - 28, x + BARS + (size & -4), top - 4 },
                 is_free(what) || (!is_task(what) && areas[what]) ? 11 : 10);
        }
    }
}
static void rows_changed(int always)
{
    u32 *b = M->block;
    if (!read_rows() && !always) return;
    u32 extent[4] = { 0, -(M->rows * ROW + 16), WIDE, 0 };
    b[0] = M->window;
    wimp(0x0B, 0, b, 0, 0);
    if (!(b[8] & W_OPEN) && !always) return;
    wimp(0x17, M->window, extent, 0, 0);
    if (always) b[7] = ~0u;
    wimp(5, 0, b, 0, 0);
    {
        u32 r[11] = { M->window, 0, -5000, WIDE, 0 };
        swi(0x400C0 + 0x11, r);
    }
}
void change_mode(u32 mode)
{
    u32 r[11] = { mode };
    swi(0x3F, r);                               /* OS_CheckModeValid */
    if (!(r[10] & CARRY) && mode != 3 && mode != 6 && mode != 7) wimp(0x23, mode, 0, 0, 0);
}
static void open_commands(void);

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
    menu_start(&m, M->menu, 72, "Tasks");
    menu_item(&m, 0, M->info, "Info");
    menu_item(&m, 0, 0, "Task display");
    menu_item(&m, 0, M->tasks, "New task");
    menu_item(&m, 0, M->modes, "Mode");
    menu_item(&m, M_LINE, 0, "*Commands");
    if (M->chosen) {
        task *t = task_of(M->chosen);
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
    if (!M->chosen && item >= 5) item++;
    switch (item) {
    case 1: rows_changed(1); break;
    case 2:
        if (b[1] == 0 && M->line[0] >= ' ') complain(start_task(M->line, 0));
        break;
    case 3:
        if (b[1] == 0) {
            u32 r[11] = { 10, (u32)M->mode };
            if (!swi(OS_ReadUnsigned, r)) change_mode(r[2]);
        }
        break;
    case 4: open_commands(); break;
    case 5: message(E_MESSAGE, M->chosen, 0); break;
    case 6:                                     /* may it end? */
        message(E_RECORDED, 0, 8);
        break;
    }
}
static void make_window(void)
{
    u32 block[22] = { 200, 240, 200 + WIDE, 900, 0, 0, ~0u,
        W_NEW | W_MOVE | W_BACK | W_CLOSE | W_TITLE | W_TOGGLE | W_VBAR,
        0x01070207, 0x000C0103, 0, -MOST * ROW, WIDE, 0, I_TEXT | I_HCENTRE | I_VCENTRE, 6 << 12,
        0, 0, 0x6B736154, 0x73, 0, 0 };         /* "Tasks" */
    static const u32 on_bar[9] = { ~0u, 0, 16, 68, 84, I_SPRITE | 3 << 12,
        0x74697773, 0x72656863, 0 };            /* "switcher" */
    changed_look(LOOK_TASKS, block, 0);
    M->window = wimp(1, 0, block, 0, 0);
    M->icon = wimp(2, 0, (void *)on_bar, 0, 0);
}

/* What the row of the window at that height of the screen is about */
static u32 row_at(int y)
{
    window *w = find_window(M->window);
    y = (w->vis.y1 - w->sy - y - 8) / ROW;
    return y >= 0 && y < M->rows ? M->row[y].what : APPS_TITLE;
}
/* The red bars can be set with Select. */
static void pull(void)
{
    window *w = find_window(M->window);
    u32 p[5], r[11];
    int size;
    wimp(0x0F, 0, p, 0, 0);
    size = ((int)p[0] - (w->vis.x0 - w->sx) - BARS) * SCALE;        /* in K */
    if (size < 0) size = 0;
    size <<= 10;
    if (is_free(M->pulled)) {
        int all = W->free * W->page_size;
        if (size > all) size = all;
        r[0] = r[2] = ~0u;
        r[1] = M->pulled == NEXT ? size : all - size;
        swi(0x400C0 + 0x2C, r);
    } else {
        r[0] = areas[M->pulled] - 1;
        r[1] = (size & -W->page_size) - area_size(M->pulled);
        if (r[1]) swi(0x2A, r);                 /* as far as it can */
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

static void open_commands(void) { complain(start_code(command_line, "Command line", 1)); }

void manager_task(void)
{
    u32 *b = M->block, r;
    {
        u32 q[11] = { 200, 0x4B534154, (u32)"Task Manager" };
        swi(0x400C0, q);
    }
    make_window();
    start_code(palette_task, "Palette Utility", 0);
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
            u32 what = b[3] == M->window ? row_at(y) : 0;
            M->chosen = 0;
            if (b[2] == MENU) {
                if (is_task(what)) M->chosen = what;
                open_menu(x - 64, b[3] == M->window ? y : 96 + 6 * 44 + 24);
            } else if (b[3] == ~1u) rows_changed(1);
            else if (is_free(what) || (!is_task(what) && areas[what])) M->pulled = what;
            break;
        }
        case E_MENU: menu_choice(b); break;
        case E_KEY:
            if (b[6] == 0x1CC) open_commands();                 /* F12 */
            if (b[6] == 0x1FC) message(E_RECORDED, 0, 8);       /* Shift-Ctrl-F12 */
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

/* The command after *Desktop, or those in a file after -File */
static void start_commands(void)
{
    static const char option[] = "-FILE ";
    char *s = M->start, line[256];
    u32 file, r[11], n;
    for (n = 0; option[n] && ((u8)s[n] & ~(n && n < 5 ? 32u : 0)) == (u8)option[n]; n++) ;
    if (option[n]) {
        if (*s) start_task(s, 0);
        return;
    }
    while (s[n] == ' ') n++;
    r[0] = 0x4F;                                /* an error if it is not there */
    r[1] = (u32)s + n;
    err e = swi(OS_Find, r);
    file = r[0];
    for (n = 0; !e; ) {
        r[1] = file;
        if ((e = swi(OS_BGet, r))) break;
        if (!(r[10] & CARRY) && r[0] >= ' ') {
            if (n < sizeof line - 1) line[n++] = r[0];
            continue;
        }
        line[n] = 0;
        if (n) complain(start_task(line, 0));
        n = 0;
        if (r[10] & CARRY) break;
    }
    if (file && !e) { r[0] = 0; r[1] = file; swi(OS_Find, r); }
    complain(e);
}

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
        start_commands();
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
    if (W && (W->desktop || W->tasks->next)) {  /* back to it */
        err e = (u8)*line < ' ' ? 0 : start_task(line, 0);
        if (e) return e;
        os(OS_Exit, 0, 0, 0, 0);
    }
    M = get_room(sizeof *M);
    if (!M) return problem(0x280, "The window manager needs more memory");
    mem_set(M, 0, sizeof *M);
    for (n = 0; (u8)line[n] >= ' ' && n < 255; n++) M->start[n] = line[n];
    fresh_stack(desktop);
}
