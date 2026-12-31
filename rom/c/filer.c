/* SPDX-License-Identifier: Apache-2.0
 * filer.c - the filer: the disc on the icon bar and windows with the files of
 * directories.  A task of the ROM, as the task manager is.
 */
#include "kernel.h"
#include "desktop.h"
#include "hooks.h"

enum { LARGE, SMALL, FULL };
enum { BY_NAME, BY_TYPE, BY_SIZE, BY_DATE };
enum { STEP = 26, PATH = 256, MENU_WORDS = 256, CELLS = 4, LEAF = 44 };
enum { RAM_DRIVE = 7, A_DISCS = 0x5A440 };     /* our own message */
typedef struct {
    u32 load, exec, length, attributes, type;   /* 1 file, 2 directory */
    char name[LEAF];                            /* those on the host are long */
    int selected;
} entry;
typedef struct dir {
    struct dir *next;
    u32 window;
    int n, across, shown, sorted, wide;         /* wide: more for long names */
    char path[PATH];
    entry *e;
} dir;

typedef struct {
    u32 block[64];
    dir *dirs;
    int drive_icons[8], drive;                  /* or -1; that of the menu */
    u32 menu[MENU_WORDS], display[MENU_WORDS], files[MENU_WORDS], copy[32], rename[32],
        info[MENU_WORDS], create[32], type[32], access[64], options[48];
    char new_name[LEAF], dir_name[LEAF], copy_name[PATH], type_name[12];
    dir *of;                                    /* what the menu is for */
    int menu_only;                              /* the menu selected its file */
    dir *dragged;                               /* from there; 0: a box that */
    dir *boxed;                                 /* selects files here */
    int drag_adjust;
    int shown, sorted;                          /* for new windows */
    char text[64], valid[24];                   /* of the icon being drawn */
    char line[2 * PATH + 32];
    char booted[1024];                          /* names of applications, 0 */
    u32 booted_end;
    dir *saving;                                /* a task saves there */
    int confirm, verbose;                       /* Options */
    u32 access_window, flags;                   /* of its icons */
} filer;
static filer *F __attribute__((section(".kernel_bss")));
static u32 filer_handle __attribute__((section(".kernel_bss")));

static u32 type_of(const entry *e)
{
    if (e->type == 2) return e->name[0] == '!' ? 0x2000 : 0x1000;
    if (e->load >> 20 != 0xFFF) return 0x3000;  /* it has addresses instead */
    return e->load >> 8 & 0xFFF;
}
static err run_command(const char *line)
{
    u32 r[11] = { (u32)line };
    return swi(OS_CLI, r);
}

/* ---- directories ---- */

static int before(const dir *d, const entry *a, const entry *b)
{
    u32 x = 0, y = 0;
    if (d->sorted == BY_TYPE) { x = type_of(a); y = type_of(b); }
    if (d->sorted == BY_SIZE) { x = b->length; y = a->length; }
    if (d->sorted == BY_DATE) {                 /* the latest first */
        x = b->load & 0xFF; y = a->load & 0xFF;
        if (x == y) { x = b->exec; y = a->exec; }
    }
    if (x != y) return x < y;
    for (int i = 0; i < LEAF; i++) {
        int c = (u8)a->name[i], e = (u8)b->name[i];
        if (c >= 'a' && c <= 'z') c -= 32;
        if (e >= 'a' && e <= 'z') e -= 32;
        if (c != e) return c < e;
        if (!c) break;
    }
    return 0;
}
static void sort(dir *d)
{
    for (int i = 1; i < d->n; i++) {
        entry e = d->e[i];
        int j;
        for (j = i; j && before(d, &e, &d->e[j - 1]); j--) d->e[j] = d->e[j - 1];
        d->e[j] = e;
    }
}
static err read_dir(dir *d)
{
    u32 r[11] = { 10, (u32)d->path, 0, 1, 0, 0, 0 };
    d->n = d->wide = 0;
    for (;;) {
        u32 *b = F->block;
        int i;
        r[0] = 10; r[1] = (u32)d->path; r[2] = (u32)b; r[3] = 1; r[5] = sizeof F->block; r[6] = 0;
        err e = swi(OS_GBPB, r);
        if (e && e->number == 0x1E4) { r[4]++; continue; }      /* its name does not fit */
        if (e) return e;
        if (r[3]) {
            entry *n;
            if (d->n % STEP == 0) {             /* there is room for so many more */
                if (!(n = get_room((d->n + STEP) * sizeof *n))) break;
                mem_copy(n, d->e, d->n * sizeof *n);
                give_back(d->e);
                d->e = n;
            }
            n = &d->e[d->n++];
            mem_set(n, 0, sizeof *n);
            mem_copy(n, b, 20);
            for (i = 0; i < LEAF - 1 && ((u8 *)(b + 5))[i] > ' '; i++) n->name[i] = ((char *)(b + 5))[i];
            if (i > 11 && (i = (i - 11) * 16) > d->wide) d->wide = i;
        }
        if ((int)r[4] < 0) break;
        if (!r[3]) break;
    }
    sort(d);
    return 0;
}
static char *path_of(char *to, const dir *d, const entry *e)
{
    return add(add(add(to, d->path), "."), e->name);
}

/* ---- the windows ---- */

static void cell(const dir *d, int *w, int *h)
{
    *w = (d->shown == LARGE ? 192 : d->shown == SMALL ? 240 : 1040) + d->wide;
    *h = d->shown == LARGE ? 112 : 44;
}
static box place(const dir *d, int i)
{
    int w, h, x, y;
    cell(d, &w, &h);
    x = i % d->across * w;
    y = -4 - i / d->across * h;
    return (box){ x, y - h, x + w, y };
}
static int rows(const dir *d)
{
    return (d->n + d->across - 1) / d->across;
}
static dir *dir_of(u32 window)
{
    dir *d;
    for (d = F->dirs; d && d->window != window; d = d->next) ;
    return d;
}
static dir *dir_called(const char *path)
{
    dir *d;
    for (d = F->dirs; d && !same(d->path, path); d = d->next) ;
    return d;
}
static int selected(const dir *d)
{
    int n = 0;
    for (int i = 0; i < d->n; i++) n += d->e[i].selected;
    return n;
}
static void redraw_entry(const dir *d, int i)
{
    box b = place(d, i);
    u32 r[11] = { d->window, b.x0, b.y0, b.x1, b.y1 };
    swi(0x400C0 + 0x11, r);
}
static void select(dir *d, int i, int on)
{
    if (d->e[i].selected == on) return;
    d->e[i].selected = on;
    redraw_entry(d, i);
}
static void select_all(dir *d, int on)
{
    for (int i = 0; i < d->n; i++) select(d, i, on);
}
static void all_again(const dir *d)
{
    u32 r[11] = { d->window, 0, -100000, 4000, 0 };
    swi(0x400C0 + 0x11, r);
}

/* Fits the rows into the width and tells the window how large it can be. */
static void arrange(dir *d, int width)
{
    int w, h;
    u32 e[4];
    cell(d, &w, &h);
    d->across = width / w;
    if (d->across < 1) d->across = 1;
    if (d->across > d->n && d->n) d->across = d->n < CELLS ? CELLS : d->n;
    h = rows(d) * h + 8;
    e[0] = 0;
    e[1] = -(h < 120 ? 120 : h);
    e[2] = d->shown == FULL ? w : 6 * w;
    e[3] = 0;
    wimp(0x17, d->window, e, 0, 0);
}
static void open_dir(u32 *b)
{
    dir *d = dir_of(b[0]);
    int was = d ? d->across : 0;
    if (d) arrange(d, b[3] - b[1]);
    wimp(5, 0, b, 0, 0);
    if (d && d->across != was) all_again(d);
}
static void changed(dir *d)
{
    u32 *b = F->block;
    b[0] = d->window;
    wimp(0x0B, 0, b, 0, 0);
    arrange(d, b[3] - b[1]);
    wimp(5, 0, b, 0, 0);
    all_again(d);
}
static void read_again(dir *d)
{
    err e = read_dir(d);
    changed(d);
    complain(e);
}
/* After something has been written to that directory. */
static void refresh(const char *path)
{
    dir *d = dir_called(path);
    if (d) read_again(d);
}
static void close_dir(dir *d)
{
    dir **p;
    u32 b[1] = { d->window };
    wimp(3, 0, b, 0, 0);
    for (p = &F->dirs; *p != d; p = &(*p)->next) ;
    *p = d->next;
    if (F->of == d) F->of = 0;
    if (F->dragged == d) F->dragged = 0;
    if (F->boxed == d) F->boxed = 0;
    if (F->saving == d) F->saving = 0;
    give_back(d->e);
    give_back(d);
}

/* Applications become known when the directory that they are in is opened:
 * their !Boot runs, or their !Sprites are read. */
static void boot(const char *app)
{
    char *p = F->line;
    const char *q = app;
    u32 r[11];
    for (const char *s = app; *s; s++) if (*s == '.') q = s + 1;
    for (u32 i = 0; i < F->booted_end; i += str_len(F->booted + i) + 1)
        if (same(F->booted + i, q)) return;
    if (F->booted_end + LEAF < sizeof F->booted)
        F->booted_end = add(F->booted + F->booted_end, q) - F->booted + 1;
    p = add(add(add(p, "Run "), app), ".!Boot");
    r[0] = 5; r[1] = (u32)F->line + 4;
    if (!swi(OS_File, r) && r[0] == 1) { start_task(F->line, 0); return; }
    add(add(add(F->line, "IconSprites "), app), ".!Sprites");
    r[0] = 5; r[1] = (u32)F->line + 12;
    if (!swi(OS_File, r) && r[0] == 1) run_command(F->line);
}

static void new_dir(const char *path)
{
    dir *d = dir_called(path);
    u32 *b = F->block;
    err e;
    int w, h, x, y, n;
    if (d) {                                    /* to the front with it */
        b[0] = d->window;
        wimp(0x0B, 0, b, 0, 0);
        b[7] = ~0u;
        wimp(5, 0, b, 0, 0);
        return;
    }
    d = get_room(sizeof *d);
    if (!d) { complain(problem(0x280, "The filer needs more memory")); return; }
    mem_set(d, 0, sizeof *d);
    add(d->path, path);
    d->shown = F->shown;
    d->sorted = F->sorted;
    d->across = CELLS;
    e = read_dir(d);
    if (e) { give_back(d->e); give_back(d); complain(e); return; }
    cell(d, &w, &h);
    n = 0;
    for (dir *o = F->dirs; o; o = o->next) n++;
    x = 80 + n % 6 * 48;
    y = 900 - n % 6 * 48;
    if (d->across * w > 1120) d->across = 1120 / w;     /* long names */
    if (d->shown == FULL || !d->across) d->across = 1;
    h = rows(d) * h + 8;
    if (h < 120) h = 120;
    if (h > 460) h = 460;
    {
        u32 block[22] = { x, y - h, x + d->across * w, y, 0, 0, ~0u,
            W_NEW | W_MOVE | W_BACK | W_CLOSE | W_TITLE | W_TOGGLE | W_VBAR | W_SIZE,
            0x01070207, 0x000C0103, 0, -5000, 1200, 0,
            I_TEXT | I_HCENTRE | I_VCENTRE | I_INDIRECT, 10 << 12, 0, 192 | 112 << 16,
            (u32)d->path, ~0u, PATH, 0 };
        changed_look(LOOK_DIRECTORY, block, 1);
        d->window = wimp(1, 0, block, 0, 0);
        if (d->window == ~0u) { give_back(d->e); give_back(d); return; }
        d->next = F->dirs;
        F->dirs = d;
        mem_copy(b + 1, block, 28);
        b[0] = d->window;
        open_dir(b);
    }
    for (int i = 0; i < d->n; i++)
        if (type_of(&d->e[i]) == 0x2000) {
            char app[PATH];
            path_of(app, d, &d->e[i]);
            boot(app);
        }
}

/* The name of an entry's sprite. */
static void sprite_name(const entry *e, int small, char *name)
{
    static const char hex[] = "0123456789abcdef";
    u32 t = type_of(e);
    char full[LEAF + 4];
    if (t == 0x2000) {
        char *p = small ? add(full, "sm") : full;
        p = add(p, e->name);
        full[12] = 0;
        if (find_sprite(full, 0)) { add(name, full); return; }
        add(name, small ? "small_app" : "application");
        return;
    }
    if (t == 0x1000) { add(name, small ? "small_dir" : "directory"); return; }
    name = add(name, small ? "small_" : "file_");
    if (t < 0x1000) {
        name[0] = hex[t >> 8];
        name[1] = hex[t >> 4 & 15];
        name[2] = hex[t & 15];
        name[3] = 0;
        if (find_sprite(name - (small ? 6 : 5), 0)) return;
    }
    add(name, "xxx");
}

static char *type_text(char *to, u32 t)
{
    static const char hex[] = "0123456789ABCDEF";
    const struct file_type *k;
    char name[16] = "File$Type_XXX";
    u32 r[11] = { (u32)name, (u32)to, 9, 0, 0 };
    if (t == 0x2000) return add(to, "Application");
    if (t == 0x1000) return add(to, "Directory");
    if (t == 0x3000) return add(to, "No type");
    name[10] = hex[t >> 8];
    name[11] = hex[t >> 4 & 15];
    name[12] = hex[t & 15];
    if (!swi(OS_ReadVarVal, r) && r[2] < 9) {
        to[r[2]] = 0;
        for (int i = r[2] - 1; i >= 0 && to[i] == ' '; i--) to[i] = 0;
        return to + str_len(to);
    }
    for (k = file_types; k->type; k++)
        if (k->type == t) return add(to, k->name);
    return add(add(to, "&"), name + 10);
}
static char *size_text(char *to, u32 n)
{
    if (n < 10240) return add_number(to, n);
    if (n < 1048576) return add(add_number(to, (n + 512) >> 10), "K");
    return add(add_number(to, (n + 524288) >> 20), "M");
}
static char *access_text(char *to, u32 a)
{
    if (a & 8) *to++ = 'L';
    if (a & 2) *to++ = 'W';
    if (a & 1) *to++ = 'R';
    *to++ = '/';
    if (a & 0x20) *to++ = 'w';
    if (a & 0x10) *to++ = 'r';
    *to = 0;
    return to;
}
static char *date_text(char *to, const entry *e)
{
    u32 time[2] = { e->exec, e->load & 0xFF };
    u32 r[11] = { (u32)time, (u32)to, 32, (u32)"%24:%MI %DY %M3 %CE%YR" };
    if (e->load >> 20 != 0xFFF || swi(0xC1, r)) { *to = 0; return to; }
    return to + str_len(to);
}

static void draw_entry(const dir *d, int i)
{
    const entry *e = &d->e[i];
    box b = place(d, i);
    icon ic = { b, I_TEXT | I_SPRITE | I_INDIRECT | I_VCENTRE | 7 << 24 | 1u << 28,
                { (u32)F->text, (u32)F->valid, 64 } };
    F->valid[0] = 'S';
    sprite_name(e, d->shown != LARGE, F->valid + 1);
    add(F->text, e->name);
    if (e->selected) ic.flags |= I_SELECTED;
    if (d->shown == LARGE) ic.flags = (ic.flags & ~I_VCENTRE) | I_HCENTRE;
    if (d->shown == LARGE) { ic.b.y0 += 4; ic.b.y1 -= 4; }
    else ic.b.x0 += 8;
    if (d->shown == FULL) ic.b.x1 = ic.b.x0 + 232 + d->wide;
    wimp(0x22, 0, &ic, 0, 0);
    if (d->shown == FULL) {
        char text[40];
        int x = F->block[1] - F->block[5] + b.x0 + d->wide, y = F->block[4] - F->block[6] + b.y1 - 6;
        text_at(x + 256, y, text, access_text(text, e->attributes) - text, 7);
        int n = size_text(text, e->length) - text;
        if (e->type == 1) text_at(x + 464 - n * 16, y, text, n, 7);
        text_at(x + 488, y, text, type_text(text, type_of(e)) - text, 7);
        n = date_text(text, e) - text;
        text_at(x + 672, y, text, n, 7);
    }
}
static void draw_dir(void)
{
    u32 *b = F->block, more;
    dir *d = dir_of(b[0]);
    for (more = wimp(8, 0, b, 0, 0); more && more != ~0u; more = wimp(10, 0, b, 0, 0)) {
        int x = b[1] - b[5], y = b[4] - b[6];
        box c = { b[7] - x, b[8] - y, b[9] - x, b[10] - y };
        for (int i = 0; d && i < d->n; i++) {
            box o = both(place(d, i), c);
            if (!empty(&o)) draw_entry(d, i);
        }
    }
}

/* ---- what can be done with files ---- */

static void task_command(const char *command, const char *path)
{
    char line[PATH + 16];
    add(add(line, command), path);
    complain(start_task(line, 0));
}
static void open_file(const dir *d, const char *path, u32 type)
{
    u32 m[64];
    mem_set(m, 0, sizeof m);
    m[4] = 5;                                   /* Message_DataOpen: does a task */
    m[5] = d->window;                           /* want it? */
    m[7] = W->mx;
    m[8] = W->my;
    m[10] = type < 0x1000 ? type : ~0u;
    char *end = add((char *)(m + 11), path);
    m[0] = (end + 4 - (char *)m) & ~3;
    wimp(0x27, E_RECORDED, m, 0, 0);
}
static void open_entry(dir *d, int i, int inside, int close)
{
    const entry *e = &d->e[i];
    char path[PATH];
    u32 t = type_of(e);
    path_of(path, d, e);
    select(d, i, 0);
    if (t == 0x1000 || (t == 0x2000 && inside)) {
        if (close) close_dir(d);
        new_dir(path);
        return;
    }
    if (t == 0x2000) {
        boot(path);
        task_command("Run ", path);
    } else open_file(d, path, t);
    if (close) close_dir(d);
}

/* What is printed meanwhile comes in a window of its own. */
static void finish(dir *d)
{
    command_window(0);
    select_all(d, 0);
}
static int stopped(err e)                       /* by this error? */
{
    u32 r[11] = { (u32)e, 3, (u32)"Filer" };
    return e && (swi(0x400C0 + 0x1F, r) || r[1] == 2);
}
static char *add_options(char *to, const char *more)
{
    to = add(to, F->confirm ? " C" : " ~C");
    return add(add(to, F->verbose ? "V" : "~V"), more);
}
/* command + each selected file + rest */
static void for_each(dir *d, const char *command, const char *rest)
{
    command_window((u32)command);
    for (int i = 0; i < d->n; i++) {
        if (!d->e[i].selected) continue;
        add(path_of(add(F->line, command), d, &d->e[i]), rest);
        if (stopped(run_command(F->line))) break;
    }
    finish(d);
}
static void copy_files(dir *from, const char *to, int move)
{
    command_window((u32)(move ? "Move" : "Copy"));
    for (int i = 0; i < from->n; i++) {
        if (!from->e[i].selected) continue;
        char *p = path_of(add(F->line, "Copy "), from, &from->e[i]);
        p = add(add(add(p, " "), to), ".");
        add_options(add(p, from->e[i].name), move ? "DR" : "~DR");
        if (stopped(run_command(F->line))) break;
    }
    finish(from);
    refresh(to);
    if (move) refresh(from->path);
}
static void say(const char *s) { os(OS_Write0, (u32)s, 0, 0, 0); }
/* Count: of those selected, or all */
static void count_files(dir *d, int all)
{
    enum { COUNT = 28, RECURSE = 1, VERBOSE = 16 };
    u32 files = 0, bytes = 0;
    char text[64];
    command_window((u32)"Count");
    for (int i = 0; i < d->n; i++) {
        if (!all && !d->e[i].selected) continue;
        path_of(F->line, d, &d->e[i]);
        u32 r[11] = { COUNT, (u32)F->line, 0, RECURSE | VERBOSE };
        if (stopped(swi(OS_FSControl, r))) break;
        bytes += r[2];
        files += r[3];
    }
    add(add_number(add(add_number(text, files), files == 1 ? " file, " : " files, "), bytes), " bytes in total");
    say(text);
    finish(d);
}
/* The window for the access: a box and its name for each flag, and Update */
enum { FLAGS = 5 };
static const u8 flag_bits[FLAGS] = { 8, 1, 2, 0x10, 0x20 };
static void make_access(void)
{
    static const char *const names[FLAGS] = {
        "Locked", "Owner read", "Owner write", "Public read", "Public write" };
    static const u32 block[22] = { 400, 400, 672, 716, 0, 0, ~0u, W_NEW | W_MOVE | W_AUTO | W_TITLE,
        0x01070207, 0x000C0103, 0, -316, 272, 0, I_TEXT | I_HCENTRE | I_VCENTRE, 0, 0, 0,
        0x65636341, 0x7373, 0, 0 };             /* "Access" */
    static const u32 update[9] = { 0, 64, -304, 208, -256, I_TEXT | I_HCENTRE | I_VCENTRE | I_BORDER
        | I_FILL | 3 << 12 | 7 << 24 | 1u << 28, 0x61647055, 0x6574, 0 };       /* "Update" */
    u32 w = F->access_window = wimp(1, 0, (void *)block, 0, 0);
    for (int i = 0; i < FLAGS; i++) {
        u32 icon[9] = { w, 8, -52 - 48 * i, 52, -8 - 48 * i, I_TEXT | I_SPRITE | I_VCENTRE | I_INDIRECT
            | 3 << 12 | 7 << 24 | 1u << 28, (u32)"", (u32)"Soptoff,opton", 1 };
        wimp(2, 0, icon, 0, 0);
        icon[1] = 56;                           /* the name does not change */
        icon[3] = 264;
        icon[5] &= ~I_SPRITE;
        icon[6] = (u32)names[i];
        icon[7] = ~0u;
        icon[8] = 16;
        wimp(2, 0, icon, 0, 0);
    }
    {
        u32 icon[9];
        mem_copy(icon, update, sizeof icon);
        icon[0] = w;
        wimp(2, 0, icon, 0, 0);
    }
}
static void show_flag(int i)
{
    u32 b[4] = { F->access_window, 2 * i, F->flags & flag_bits[i] ? I_SELECTED : 0, I_SELECTED };
    wimp(0x0D, 0, b, 0, 0);
}
static void access_clicked(u32 icon)
{
    char text[12] = " ";
    dir *d = F->of;
    if (icon < 2 * FLAGS) {
        F->flags ^= flag_bits[icon / 2];
        show_flag(icon / 2);
    } else if (icon == 2 * FLAGS && d) {
        access_text(text + 1, F->flags);
        wimp(0x14, 0, (void *)~0u, 0, 0);
        for_each(d, "Access ", text);
        read_again(d);
    }
}
static void offer(dir *d, u32 window, int i, int x, int y)
{
    u32 m[64];
    for (int j = 0; j < d->n; j++) {
        const entry *e = &d->e[j];
        if (!e->selected) continue;
        mem_set(m, 0, sizeof m);
        m[4] = 3;                               /* Message_DataLoad */
        m[5] = window;
        m[6] = i;
        m[7] = x;
        m[8] = y;
        m[9] = e->length;
        m[10] = type_of(e);
        char *end = path_of((char *)(m + 11), d, e);
        m[0] = (end + 4 - (char *)m) & ~3;
        wimp(0x27, E_RECORDED, m, window, i);
    }
    select_all(d, 0);
}

/* ---- menus ---- */

static void sort_and_display(maker *m, const dir *d)
{
    static const char *const names[] = { "Large icons", "Small icons", "Full info",
        "Sort by name", "Sort by type", "Sort by size", "Sort by date" };
    menu_start(m, F->display, MENU_WORDS, "Display");
    for (int i = 0; i < 7; i++)
        menu_item(m, (i == 2 ? M_LINE : 0) | (i < 3 ? d->shown == i : d->sorted == i - 3), 0, names[i]);
}
static void info_menu(const dir *d, int i)
{
    maker m;
    const entry *e = &d->e[i];
    char text[64];
    menu_start(&m, F->info, MENU_WORDS, "Info");
    menu_item(&m, 0, 0, e->name);
    type_text(add(text, "Type   "), type_of(e));
    menu_item(&m, 0, 0, text);
    add_number(add(text, "Size   "), e->length);
    menu_item(&m, 0, 0, text);
    access_text(add(text, "Access "), e->attributes);
    menu_item(&m, 0, 0, text);
    date_text(add(text, "Date   "), e);
    menu_item(&m, 0, 0, text);
}
static void open_menu(dir *d, int i, int x, int y)
{
    maker m, s;
    char text[LEAF + 16];
    const char *kind = 0;
    int n;
    if (i >= 0 && !selected(d)) { select(d, i, 1); F->menu_only = 1; }
    else F->menu_only = 0;
    n = selected(d);
    for (i = 0; i < d->n && !d->e[i].selected; i++) ;
    F->of = d;
    sort_and_display(&s, d);
    if (n) {
        kind = d->e[i].type != 2 ? "File" : d->e[i].name[0] == '!' ? "App." : "Dir.";
        add(F->copy_name, d->e[i].name);
        add(F->new_name, d->e[i].name);
        type_text(F->type_name, type_of(&d->e[i]));
        info_menu(d, i);
        menu_start(&s, F->copy, 32, "Copy as");
        menu_writable(&s, F->copy_name, LEAF, "A~ ");
        menu_start(&s, F->rename, 32, "Rename as");
        menu_writable(&s, F->new_name, LEAF, "A~ ");
        menu_start(&s, F->type, 32, "Type");
        menu_writable(&s, F->type_name, 9, "A~ ");
        F->flags = d->e[i].attributes;
        for (int j = 0; j < FLAGS; j++) show_flag(j);
        menu_start(&s, F->files, MENU_WORDS, n == 1 ? kind : "Selection");
        menu_item(&s, n == 1 ? 0 : M_SHADED, n == 1 ? F->copy : 0, "Copy");
        menu_item(&s, n == 1 ? 0 : M_SHADED, n == 1 ? F->rename : 0, "Rename");
        menu_item(&s, 0, 0, "Delete");
        menu_item(&s, 0, (void *)F->access_window, "Access");
        menu_item(&s, 0, F->type, "Set type");
        menu_item(&s, 0, 0, "Stamp");
        menu_item(&s, n == 1 ? 0 : M_SHADED, n == 1 ? F->info : 0, "Info");
        menu_item(&s, 0, 0, "Count");
        if (n == 1 && type_of(&d->e[i]) == 0x2000) {
            u32 r[11] = { 5, (u32)F->line };
            add(path_of(F->line, d, &d->e[i]), ".!Help");
            if (!swi(OS_File, r) && r[0] == 1) menu_item(&s, 0, 0, "Help");
        }
    }
    menu_start(&s, F->create, 32, "New dir");
    menu_writable(&s, F->dir_name, LEAF, "A~ ");
    add(F->dir_name, "Directory");
    menu_start(&m, F->menu, MENU_WORDS, "Filer");
    menu_item(&m, 0, F->display, "Display");
    if (n == 1) add(add(add(add(text, kind), " '"), d->e[i].name), "'");
    else add(text, "Selection");
    menu_item(&m, n ? 0 : M_SHADED, n ? F->files : 0, text);
    menu_item(&m, d->n ? 0 : M_SHADED, 0, "Select all");
    menu_item(&m, n ? M_LINE : M_LINE | M_SHADED, 0, "Clear selection");
    menu_item(&m, 0, F->create, "New directory");
    menu_item(&m, same(d->path + str_len(d->path) - 1, "$") ? M_SHADED : 0, 0, "Open parent");
    menu_item(&m, 0, 0, "Read again");
    menu_start(&s, F->options, 48, "Options");
    menu_item(&s, F->confirm, 0, "Confirm");
    menu_item(&s, F->verbose, 0, "Verbose");
    menu_item(&m, 0, F->options, "Options");
    menu_item(&m, d->n ? 0 : M_SHADED, 0, "Count");
    wimp(0x14, 0, F->menu, x, y);
}
static char *disc_path(char *to, int drive)
{
    to = add(to, drive == RAM_DRIVE ? "ram::0" : "adfs::0");
    if (drive != RAM_DRIVE) to[-1] += drive;
    return to;
}
static void open_disc(int drive)
{
    char path[12];
    add(disc_path(path, drive), ".$");
    new_dir(path);
}
/* The drive of an icon on the icon bar, or -1. */
static int drive_of(u32 icon)
{
    int i;
    for (i = 7; i >= 0 && F->drive_icons[i] != (int)icon; i--) ;
    return i;
}
/* Is the directory on the disc in that drive? */
static int is_on(const dir *d, int drive)
{
    char path[12], name[PATH];
    int n = disc_path(path, drive) - path;
    mem_copy(name, d->path, sizeof name);
    if (name[n] == '.') name[n] = 0;
    if (same(name, path)) return 1;
    add(add(name, drive == RAM_DRIVE ? "ram::" : "adfs::"), disc_called(drive));
    mem_copy(F->line, d->path, PATH);
    F->line[str_len(name)] = 0;
    return same(name, F->line);
}
static void disc_menu(int x)
{
    maker m, s;
    F->of = 0;
    menu_start(&m, F->menu, MENU_WORDS, F->drive == RAM_DRIVE ? "RAM" : "ADFS");
    menu_item(&m, 0, 0, "Open $");
    menu_item(&m, 0, 0, "Free space");
    menu_item(&m, 0, 0, "Compact");
    if (F->drive != RAM_DRIVE) {
        menu_item(&m, 0, 0, "Dismount");
        menu_item(&m, 0, 0, "Verify");
        menu_start(&s, F->create, 32, "Name disc");
        menu_writable(&s, F->dir_name, 11, "A~ ");
        F->dir_name[0] = 0;
        k_disc_name(F->drive << 29, F->dir_name);
        menu_item(&m, 0, F->create, "Name disc");
    }
    if (F->drive < 4) {
        static const char drives[4][3] = { ":0", ":1", ":2", ":3" };
        u32 i;
        menu_start(&s, F->access, 64, "Format");
        menu_item(&s, 0, 0, "640K (L)");
        menu_item(&s, 0, 0, "800K (D)");
        menu_item(&s, 0, 0, "800K (E)");
        menu_item(&m, 0, F->access, "Format");
        menu_start(&s, F->rename, 32, "Backup to");
        for (i = 0; i < 4 && (!i || i < config_floppies()); i++) menu_item(&s, 0, 0, drives[i]);
        menu_item(&m, 0, F->rename, "Backup");
    }
    wimp(0x14, 0, F->menu, x, 96 + m.n * 44);
}
static void open_parent(const dir *d)
{
    char path[PATH];
    int n = add(path, d->path) - path;
    while (n && path[n] != '.') n--;
    path[n] = 0;
    if (n) new_dir(path);
}
static void file_choice(dir *d, const u32 *b)
{
    int i;
    char path[PATH];
    for (i = 0; i < d->n && !d->e[i].selected; i++) ;
    if (i == d->n) return;
    path_of(path, d, &d->e[i]);
    switch (b[0]) {
    case 0:
        if (b[1] || same(F->copy_name, d->e[i].name)) return;
        add(add(add(add(add(add(F->line, "Copy "), path), " "), d->path), "."), F->copy_name);
        add_options(F->line + str_len(F->line), "~DR");
        command_window((u32)"Copy");
        stopped(run_command(F->line));
        finish(d);
        break;
    case 1:
        if (b[1]) return;
        add(add(add(add(add(add(F->line, "Rename "), path), " "), d->path), "."), F->new_name);
        complain(run_command(F->line));
        break;
    case 2:
        add_options(path, "R");
        for_each(d, "Wipe ", path);
        break;
    case 4:
        if (b[1]) return;
        add(add(path, " "), F->type_name);
        for_each(d, "SetType ", path);
        break;
    case 5: for_each(d, "Stamp ", ""); break;
    case 7: count_files(d, 0); return;
    case 8: {
        u32 r[11] = { 5, (u32)path };
        add(path + str_len(path), ".!Help");
        if (!swi(OS_File, r)) open_file(d, path, r[2] >> 20 == 0xFFF ? r[2] >> 8 & 0xFFF : 0x3000);
        select_all(d, 0);
        return;
    }
    default: return;
    }
    read_again(d);
}
static void menu_choice(const u32 *b)
{
    dir *d = F->of;
    if (!d) {
        char name[12];
        disc_path(add(name, " "), F->drive);
        if (b[0] == 0) open_disc(F->drive);
        if (b[0] == 1) task_command("Free", name);
        if (b[0] == 2) task_command("Compact", name);
        if (b[0] == 3 || (b[0] == 6 && (int)b[1] >= 0)) {
            dir *next;
            for (d = F->dirs; d; d = next) {
                next = d->next;
                if (is_on(d, F->drive)) close_dir(d);
            }
            F->booted_end = 0;
        }
        if (b[0] == 3) {
            add(add(F->line, "Dismount"), name);
            complain(run_command(F->line));
        }
        if (b[0] == 4) task_command("Verify", name);
        if (b[0] == 5 && !b[1]) {
            add(add(add(add(F->line, "adfs:NameDisc"), name), " "), F->dir_name);
            complain(run_command(F->line));
        }
        if (b[0] == 7 && (int)b[1] >= 0) {
            name[0] = '0' + F->drive;
            name[1] = ' ';
            name[2] = '0' + b[1];
            name[3] = 0;
            task_command("Backup ", name);
        }
        if (b[0] == 6 && (int)b[1] >= 0) {
            name[0] = '0' + F->drive;           /* it asks before it starts */
            add(name + 1, b[1] == 2 ? " E" : b[1] ? " D" : " L");
            task_command("Format ", name);
        }
        return;
    }
    switch (b[0]) {
    case 0:
        if ((int)b[1] < 0) return;
        if (b[1] < 3) F->shown = d->shown = b[1];
        else { F->sorted = d->sorted = b[1] - 3; sort(d); }
        changed(d);
        break;
    case 1: file_choice(d, b + 1); break;
    case 2: select_all(d, 1); break;
    case 3: select_all(d, 0); break;
    case 4:
        if (b[1]) return;
        add(add(add(add(F->line, "CDir "), d->path), "."), F->dir_name);
        complain(run_command(F->line));
        read_again(d);
        break;
    case 5: open_parent(d); break;
    case 6: read_again(d); break;
    case 7:
        if (b[1] == 0) F->confirm ^= 1;
        if (b[1] == 1) F->verbose ^= 1;
        break;
    case 8: count_files(d, 1); break;
    }
}

/* ---- events ---- */

static int shift(void)
{
    u32 r[11] = { 129, 0xFF, 0xFF };
    swi(OS_Byte, r);
    return (r[1] & 0xFF) == 0xFF;
}
static void clicked(const u32 *b)
{
    dir *d = dir_of(b[3]);
    int x = b[0], y = b[1], i, over = -1;
    u32 what = b[2];
    window *w;
    if (b[3] == ~1u) {
        i = drive_of(b[4]);
        if (i < 0) return;
        F->drive = i;
        if (what == MENU) disc_menu(x - 64);
        else open_disc(i);
        return;
    }
    if (b[3] == F->access_window) {
        if (what != MENU) access_clicked(b[4]);
        return;
    }
    if (!d || !(w = find_window(d->window))) return;
    x -= w->vis.x0 - w->sx;
    y -= w->vis.y1 - w->sy;
    for (i = 0; i < d->n; i++) {
        box c = place(d, i);
        if (x >= c.x0 && x < c.x1 && y >= c.y0 && y < c.y1) over = i;
    }
    if (what != MENU && F->menu_only) F->menu_only = 0;
    switch (what) {
    case MENU: open_menu(d, over, b[0] - 64, b[1]); break;
    case SELECT << 8:
        if (over < 0) select_all(d, 0);
        else if (!d->e[over].selected) { select_all(d, 0); select(d, over, 1); }
        break;
    case ADJUST << 8:
        if (over >= 0) select(d, over, !d->e[over].selected);
        break;
    case SELECT: case ADJUST:
        if (over >= 0) open_entry(d, over, shift(), what == ADJUST);
        break;
    case SELECT << 4: case ADJUST << 4: {
        u32 q[10] = { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 };
        if (over >= 0) {
            box c = place(d, over);
            select(d, over, 1);
            F->dragged = d;
            F->boxed = 0;
            q[1] = 5;
            q[2] = c.x0 + w->vis.x0 - w->sx;
            q[3] = c.y0 + w->vis.y1 - w->sy;
            q[4] = q[2] + c.x1 - c.x0;
            q[5] = q[3] + c.y1 - c.y0;
        } else {
            F->boxed = d;
            F->dragged = 0;
            q[1] = 6;
            q[2] = q[4] = b[0];
            q[3] = q[5] = b[1];
            mem_copy(q + 6, &w->vis, 16);
        }
        F->drag_adjust = what == ADJUST << 4;
        wimp(0x10, 0, q, 0, 0);
        break;
    }
    }
}
static void dropped(const u32 *b)
{
    dir *d = F->dragged, *to;
    if (F->boxed) {
        window *w = find_window(F->boxed->window);
        int ox = w->vis.x0 - w->sx, oy = w->vis.y1 - w->sy;
        box c = { b[0] - ox, b[1] - oy, b[2] - ox, b[3] - oy };
        for (int i = 0; i < F->boxed->n; i++) {
            box o = both(place(F->boxed, i), c);
            if (!empty(&o)) select(F->boxed, i, F->drag_adjust ? !F->boxed->e[i].selected : 1);
        }
        F->boxed = 0;
        return;
    }
    F->dragged = 0;
    if (!d) return;
    u32 p[5];
    wimp(0x0F, 0, p, 0, 0);
    to = dir_of(p[3]);
    if (to == d || p[3] == ~0u) return;
    if (to) copy_files(d, to->path, shift());
    else offer(d, p[3], p[4], p[0], p[1]);
}
/* The RAM disc has an icon while there is one. */
static void show_ram_disc(void)
{
    static const u32 icon[9] = { ~1u, 0, 0, 80, 100, I_SPRITE | I_TEXT | I_HCENTRE | I_INDIRECT
        | 3 << 12 | 7 << 24 | 1u << 28, (u32)"RAM", (u32)"Sramdisc", 4 };
    int *i = &F->drive_icons[RAM_DRIVE];
    if (hard_present(RAM_DRIVE) == (*i >= 0)) return;
    if (*i < 0) *i = wimp(2, 0, (void *)icon, 0, 0);
    else {
        dir *d, *next;
        u32 which[2] = { ~1u, *i };
        wimp(4, 0, which, 0, 0);
        *i = -1;
        for (d = F->dirs; d; d = next) {
            next = d->next;
            if (is_on(d, RAM_DRIVE)) close_dir(d);
        }
    }
}

static void message(u32 *b)
{
    dir *d;
    switch (b[4]) {
    case 1:                                     /* DataSave: to one of ours */
        if (!(d = dir_of(b[5]))) return;
        F->saving = d;
        {
            char name[LEAF];
            int n = text_length((char *)(b + 11));
            if (n > LEAF - 1) n = LEAF - 1;
            mem_copy(name, b + 11, n);
            name[n] = 0;
            char *end = add(add(add((char *)(b + 11), d->path), "."), name);
            b[0] = (end + 4 - (char *)b) & ~3;
            b[3] = b[2];
            b[4] = 2;
            wimp(0x27, E_MESSAGE, b, b[1], 0);
        }
        break;
    case 3:                                     /* DataLoad: it is there now */
        if (!(d = dir_of(b[5]))) return;
        b[3] = b[2];
        b[4] = 4;
        wimp(0x27, E_MESSAGE, b, b[1], 0);
        read_again(d);
        break;
    case 0x400: new_dir((char *)(b + 7)); break;
    case 0x401: if ((d = dir_called((char *)(b + 5)))) close_dir(d); break;
    case 0x402: boot((char *)(b + 5)); break;
    case A_DISCS: show_ram_disc(); break;
    }
}

void filer_task(void)
{
    static const char names[7][3] = { ":0", ":1", ":2", ":3", ":4", ":5", ":6" };
    int i;
    u32 q[11] = { 200, 0x4B534154, (u32)"Filer" }, *b;
    u32 cmos[11] = { 161, 135 };
    F = get_room(sizeof *F);
    if (!F) return;
    mem_set(F, 0, sizeof *F);
    swi(0x400C0, q);
    filer_handle = q[1];
    F->drive_icons[RAM_DRIVE] = -1;
    swi(OS_Byte, cmos);                         /* *Configure Floppies */
    for (i = 0; i < RAM_DRIVE; i++) {
        u32 icon[9] = { ~1u, 0, 0, 80, 100, I_SPRITE | I_TEXT | I_HCENTRE | I_INDIRECT
            | 3 << 12 | 7 << 24 | 1u << 28, (u32)names[i], (u32)"Sfloppydisc", 3 };
        F->drive_icons[i] = -1;
        if (i >= 4) {
            u32 look[6] = { 5, (u32)names[i] };         /* a disc that was */
            icon[7] = (u32)"Sharddisc";
            if (!hard_present(i)) swi(OS_File, look);   /* not ready then? */
        }
        if (!i || (i < 4 ? i < (int)(cmos[2] & 7) : hard_present(i))) F->drive_icons[i] = wimp(2, 0, icon, 0, 0);
    }
    show_ram_disc();
    make_access();
    for (i = 0; i < 16; i++) {                  /* Service_StartFiler: tasks of its own */
        u32 r[11] = { filer_handle };           /* one that fails asks again and again */
        if (!service(0x4B, r)) break;
        start_task((const char *)r[0], 0);
    }
    tell(0x4C, 0, 0, 0);
    b = F->block;
    for (;;) {
        switch (wait_event(1, b, 0)) {
        case E_REDRAW: draw_dir(); break;
        case E_OPEN: open_dir(b); break;
        case E_CLOSE: {
            dir *d = dir_of(b[0]);
            if (!d) break;
            if (W->press.b == ADJUST) open_parent(d);
            close_dir(d);
            break;
        }
        case E_CLICK: clicked(b); break;
        case E_DRAG: dropped(b); break;
        case E_MENU: menu_choice(b); break;
        case E_KEY: wimp(0x1C, b[6], 0, 0, 0); break;
        case E_ACK:                             /* no task wants the file */
            if (b[4] == 5) task_command("Run ", (char *)(b + 11));
            break;
        case E_MESSAGE: case E_RECORDED:
            if (b[4] == 0) {
                while (F->dirs) close_dir(F->dirs);
                give_back(F);
                F = 0;
                tell(0x4F, 0, 0, 0);            /* Service_FilerDying */
                return;
            }
            message(b);
            break;
        }
    }
}

/* ---- *Filer_... ---- */

static err tell_filer(u32 action, const char *name, int at)
{
    u32 m[64];
    char *end;
    int n = text_length(name);
    if (!W || !F) return problem(0x284, "The desktop is not running");
    if (n > 200) return problem(0x28E, "The name is too long");
    mem_set(m, 0, sizeof m);
    m[4] = action;
    end = (char *)(m + at);
    mem_copy(end, name, n);
    m[0] = (at * 4 + n + 4) & ~3;
    return send_message(E_MESSAGE, m, filer_handle, 0, 0);
}
/* The RAM disc has come or gone. */
void filer_discs(void) { if (W && F) tell_filer(A_DISCS, "", 5); }
err filer_open_command(const char *name) { return tell_filer(0x400, name, 7); }
err filer_close_command(const char *name) { return tell_filer(0x401, name, 5); }
err filer_boot_command(const char *name) { return tell_filer(0x402, name, 5); }
err filer_run_command(const char *name)
{
    char line[260];
    if (!W) return problem(0x284, "The desktop is not running");
    if (text_length(name) > 250) return problem(0x28E, "The name is too long");
    add(add(line, "Run "), name);
    return start_task(line, 0);
}
