/* SPDX-License-Identifier: Apache-2.0
 * wimp.c - the window manager: tasks and their memory, Wimp_Poll, messages
 * and the SWIs.
 *
 * Written from the public RISC OS 2 descriptions only.  A task waits inside
 * Wimp_Poll, with its stack of SVC mode kept aside (task_switch) and its
 * memory not mapped.  A new task runs in Wimp_StartTask of another one until
 * it polls for the first time or ends.
 */
#include "kernel.h"
#include "wimp.h"
#include "hooks.h"
#include "command.h"

wimp_state *W __attribute__((section(".kernel_bss")));
static oserror error_block __attribute__((section(".kernel_bss")));
const u32 task_sp = __builtin_offsetof(task, sp);

#define RUNNING   WORD(0x1A1C)
#define OBEYING   WORD(0x01807528)
#define RAISED    ((const oserror *)0x1A00)     /* number, address of text */

void *get_room(u32 n)
{
    u32 r[11] = { 6, 0, 0, n };
    if (swi(OS_Module, r)) return 0;
    ((u32 *)r[2])[-2] = 2;                      /* KERNEL_BLOCK of ../irq.h */
    return (void *)r[2];
}
void give_back(void *p)
{
    u32 r[11] = { 7, 0, (u32)p };
    if (p) swi(OS_Module, r);
}
err problem(u32 number, const char *text)
{
    error_block.number = number;
    mem_copy(error_block.text, text, str_len(text) + 1);
    return &error_block;
}
static err no_room(void)
{
    return problem(0x280, "The window manager needs more memory");
}
u32 now(void)
{
    return TICKS;
}

/* Is name (ended by a control character) like the pattern?  Ignores case. */
static int upper(int c)
{
    return c >= 'a' && c <= 'z' ? c - 32 : c;
}
int wild(const char *p, const char *s)
{
    for (; *p > ' '; p++, s++) {
        if (*p == '*') {
            for (p++;; s++) {
                if (wild(p, s)) return 1;
                if (*s < ' ') return 0;
            }
        }
        if (*s < ' ' || (*p != '#' && upper(*p) != upper(*s))) return 0;
    }
    return *s < ' ';
}

/* ---- memory ---- */

void use_task(task *t)
{
    u32 i;
    if (W->mapped == t) return;
    if (W->mapped)
        for (i = 0; i < W->mapped->pages; i++) k_put_page(W->mapped->page[i], ~0u);
    for (i = 0; i < t->pages; i++) k_put_page(t->page[i], 0x8000 + i * W->page_size);
    W->mapped = t;
}

/* Gives the task, which is mapped, this much memory if there is as much. */
static void set_slot(task *t, u32 size)
{
    u32 n = (size + W->page_size - 1) / W->page_size;
    if (size > 0x1000000) n = MAX_PAGES;
    while (t->pages > n) {
        u8 page = t->page[--t->pages];
        k_put_page(page, ~0u);
        W->free_page[W->free++] = page;
    }
    while (t->pages < n && W->free && t->pages < MAX_PAGES) {
        u8 page = W->free_page[--W->free];
        k_put_page(page, 0x8000 + t->pages * W->page_size);
        t->page[t->pages++] = page;
    }
}
static void slot_changed(void)
{
    APP_END = 0x8000 + W->now->pages * W->page_size;
    ENV[0] = APP_END;
}

/* ---- tasks ---- */

static task *new_task(void)
{
    task *t = get_room(sizeof *t), **p;
    if (!t) return 0;
    mem_set(t, 0, sizeof *t);
    t->handle = 0x54000000 + (++W->handles << 8);
    t->line[0] = 0;
    for (p = &W->tasks; *p; p = &(*p)->next) ;
    *p = t;
    return t;
}
task *task_of(u32 handle)
{
    task *t;
    for (t = W->tasks; t && t->handle != handle; t = t->next) ;
    return t;
}

static void keep_environment(void)
{
    task *t = W->now;
    mem_copy(t->env, ENV, sizeof t->env);
    t->running = RUNNING;
    t->obey = OBEYING;
    t->app_end = APP_END;
    redirect_keep(t->redirect);
}
static void set_environment(void)
{
    task *t = W->now;
    mem_copy(ENV, t->env, sizeof t->env);
    RUNNING = t->running;
    OBEYING = t->obey;
    APP_END = t->app_end;
    redirect_set(t->redirect);
}
static int room_for_stack(task *t)
{
    u32 n = stack_used() + 64;
    if (n > t->room) {
        u32 *s = get_room(n + 256);
        if (!s) return 0;
        give_back(t->stack);
        t->stack = s;
        t->room = n + 256;
    }
    return 1;
}
static void go_to(task *t)
{
    task *from = W->now;
    use_task(t);
    if (t == from) return;
    if (!room_for_stack(from)) { use_task(from); return; }
    keep_environment();
    W->now = t;
    set_environment();
    task_switch(from, t);
}

void wimp_reset(void)
{
    W = 0;
}
/* The sprites in the ROM, as pack() of art.py left them */
extern const u32 art_size;
extern const u8 packed_art[];
static void unpack(u8 *to)
{
    const u8 *p = packed_art, *end = to + art_size;
    while (to < end) {
        u32 n = *p++;
        const u8 *from = p;
        if (n < 128) p += ++n;
        else {
            n -= 125;
            from = to - (p[0] | p[1] << 8);
            p += 2;
        }
        while (n--) *to++ = *from++;            /* they can overlap */
    }
}
static void start_wimp(void)
{
    u32 r[11], a;
    task *t;
    u32 *art = get_room(art_size);
    if (!art) return;
    W = get_room(sizeof *W);
    if (!W) { give_back(art); return; }
    unpack((u8 *)art);
    mem_set(W, 0, sizeof *W);
    W->art = art;
    swi(0x51, r);
    W->page_size = r[0];
    W->next_slot = 640 * 1024;
    t = new_task();
    if (!t) { give_back(art); give_back(W); W = 0; return; }
    for (a = 0x8000; a < APP_END; a += W->page_size) t->page[t->pages++] = k_page_at(a);
    W->now = W->mapped = t;
}
/* The mode, colours and keys of the desktop, for the first task. */
static void start_screen(void)
{
    desktop_keys(1);
    os(OS_Byte, 229, 1, 0, 0);                  /* no Escape */
    if (BLOCK(36) != config_wimp_mode()) {
        os(0x100 + 22, 0, 0, 0, 0);
        os(OS_WriteC, config_wimp_mode(), 0, 0, 0);
    }
    screen_changed();
    wimp_pointer(1);
}
static void stop_wimp(void)
{
    task *t = W->now;
    use_task(t);
    set_slot(t, ~0u);
    slot_changed();
    if (W->width) {
        os(OS_Byte, 229, 0, 0, 0);
        os(OS_Byte, 106, 0, 0, 0);
        os(0x100 + 22, 0, 0, 0, 0);
        os(OS_WriteC, config_mode(), 0, 0, 0);
    }
    command_window(~0u);
    if (W->width) desktop_keys(0);
    give_back(W->sprites);
    give_back(W->art);
    give_back((void *)W->template);
    give_back(t->stack);
    give_back(t);
    give_back(W);
    W = 0;
}

static void drop_events(task *t)
{
    event *e;
    while ((e = t->events)) { t->events = e->next; give_back(e); }
    if (t->unanswered) give_back(t->unanswered);
    t->unanswered = 0;
}
/* What Wimp_ClaimFreeMemory gave is free again. */
enum { CLAIMED = 0x1400000 };                   /* nothing else is there */
static void free_again(void)
{
    u32 i, page;
    for (i = CLAIMED; i < CLAIMED + 0x400000 && (page = k_page_at(i)) != k_pages(); i += W->page_size) {
        k_put_page(page, ~0u);
        W->free_page[W->free++] = page;
    }
}
static void forget_windows(task *t)
{
    free_again();
    window *w, *next;
    int i;
    if (W->menus && W->menu_owner == t) close_menus(0);
    if (W->drag.type && W->drag.owner == t) { show_drag(0); W->drag.type = 0; }
    for (w = W->all_windows; w; w = next) {
        next = w->all;
        if (w->owner == t && w != W->bar) delete_window(w);
    }
    if (W->bar) {
        for (i = 0; i < W->bar->icons; i++)
            if (W->bar->icon_owner[i] == t) W->bar->icon[i].flags |= I_DELETED;
        arrange_bar();
    }
}
static void tell_all(u32 action, task *t)
{
    u32 b[12];
    mem_set(b, 0, sizeof b);
    b[0] = 48;
    b[4] = action;
    b[5] = 0x8000 + t->pages * W->page_size;
    b[6] = t->pages * W->page_size;
    mem_copy(b + 7, t->name, 20);
    send_message(E_MESSAGE, b, 0, 0, 0);
}

static void schedule(void);

/* The task that is mapped has ended.  Comes back only if it was the last. */
static void end_task(void)
{
    task *t = W->now, *parent = t->parent, **p;
    k_redirect_none();
    command_window(0);
    if (W->width && (BLOCK(36) & 0x7F) != (u32)W->mode) {
        os(0x100 + 22, 0, 0, 0, 0);
        os(OS_WriteC, W->mode, 0, 0, 0);
        screen_changed();
    }
    if (t->known) {
        tell(0x53, 0, t->handle, 0);            /* Service_WimpCloseDown */
        tell_all(0x400C3, t);
    }
    forget_windows(t);
    drop_events(t);
    if (t == W->tasks && !t->next) { stop_wimp(); return; }
    use_task(t);
    set_slot(t, 0);
    for (p = &W->tasks; *p != t; p = &(*p)->next) ;
    *p = t->next;
    W->mapped = 0;
    give_back(t->stack);
    give_back(t);
    for (task *u = W->tasks; u; u = u->next)
        if (u->parent == t) u->parent = 0;
    W->now = 0;
    W->started = 0;
    if (parent) {
        use_task(parent);
        W->now = parent;
        set_environment();
        task_resume(parent);
    }
    schedule();
}

/* Runs the command of a new task, and the commands of an Obey file that it
 * was, each of which may be a program that never comes back here. */
static err command(const char *line)
{
    u32 r[11] = { (u32)line };
    return swi(OS_CLI, r);
}
static void rest_of_commands(err e)
{
    task *t = W->now;
    for (;;) {
        u32 r[11] = { 255, (u32)t->line, 0 };
        if (e) {
            r[2] = 1;                           /* no more, and nowhere else to */
            swi(OS_Word, r);
            report_error(e, 1, t->name);
            return;
        }
        e = swi(OS_Word, r);
        if (!e) {
            if (r[2] != 1) return;
            e = command(t->line);
        }
    }
}
static void run_task(void)
{
    if (W->now->code) W->now->code();
    else {
        if (W->width) command_window((u32)W->now->line);
        rest_of_commands(command(W->now->line));
    }
    end_task();
    os(OS_Exit, 0, 0, 0, 0);                    /* it was the last: the prompt */
}

/* From the kernel when a program ends, on an empty stack: why = 1, with an
 * error that nobody dealt with. */
void k_program_end(int why)
{
    oserror e;
    redirect_program_end();
    fs_restore();
    if (!W) return;
    if (!W->tasks->next) {                      /* the prompt goes on */
        forget_windows(W->now);
        stop_wimp();
        return;
    }
    if (why) {
        e.number = RAISED->number;
        const char *s = *(const char **)RAISED->text;
        u32 n = str_len(s);
        if (n > 250) n = 250;
        mem_copy(e.text, s, n);
        e.text[n] = 0;
    }
    use_task(W->now);
    mem_set(ENV + 1, 0, sizeof W->now->env - 4);
    if (W->now->code) {                         /* the command line goes on */
        if (why) report_error(&e, 1, W->now->name);
        W->now->code();
    } else
        rest_of_commands(why ? &e : 0);
    end_task();
}

static err start(const char *line, void (*code)(void), u32 slot, u32 *handle)
{
    task *t, *from = W->now;
    u32 n;
    for (n = 0; line[n] >= ' ' && n < sizeof t->line - 1; n++) ;
    if (!room_for_stack(from) || !(t = new_task())) return no_room();
    mem_copy(t->line, line, n);
    t->line[n] = 0;
    keep_environment();
    t->parent = from;
    t->code = code;
    use_task(t);
    set_slot(t, slot);
    if (slot && !t->pages) {
        task **p;
        for (p = &W->tasks; *p != t; p = &(*p)->next) ;
        *p = t->next;
        give_back(t);
        W->mapped = 0;
        use_task(from);
        return problem(0x281, "No memory is free for a new task");
    }
    W->now = t;
    set_environment();
    slot_changed();
    task_start(from, run_task);
    use_task(from);
    if (handle) *handle = W->started;
    return 0;
}
err start_task(const char *line, u32 *handle)
{
    return start(line, 0, W->next_slot, handle);
}
/* A task of the ROM: f runs in SVC mode, with or without memory at &8000. */
err start_code(void (*f)(void), const char *name, int memory)
{
    return start(name, f, memory ? W->next_slot : 0, 0);
}

/* The program that calls this becomes the first task of the desktop. */
err desktop_starts(void)
{
    if (!W) start_wimp();
    if (!W) return no_room();
    mem_set(ENV + 1, 0, sizeof W->now->env - 4);
    set_slot(W->now, 0);
    slot_changed();
    return 0;
}
/* The end of it, for all tasks that are still there. */
void desktop_ends(void)
{
    task *t;
    u32 mine[3];
    while ((t = W->now == W->tasks ? W->tasks->next : W->tasks)) {
        task **p;
        use_task(t);
        redirect_keep(mine);
        redirect_set(t->redirect);
        k_redirect_none();
        redirect_set(mine);
        forget_windows(t);
        drop_events(t);
        set_slot(t, 0);
        for (p = &W->tasks; *p != t; p = &(*p)->next) ;
        *p = t->next;
        W->mapped = 0;
        give_back(t->stack);
        give_back(t);
    }
    stop_wimp();
}

/* A task whose name is in a module runs there: it does not need the memory for
 * programs, unless the module claims Service_Memory. */
static void in_module(u32 name)
{
    module *m;
    u32 q[11] = { -(APP_END - 0x8000), 0, 0 };
    if (name < 0x01800000 || W->now->code) return;
    for (m = LOADED; m; m = m->next)            /* the last one before it */
        if ((u32)m->base <= name && (u32)m->base > q[2]) q[2] = (u32)m->base;
    if (!q[2] || service(0x11, q)) return;
    set_slot(W->now, 0);
    slot_changed();
}
static err initialise(u32 *r)
{
    task *t = W->now;
    const char *name = (const char *)r[2];
    u32 n;
    if (r[1] != 0x4B534154 && r[0] < 200) name = "";
    for (n = 0; name[n] >= ' ' && n < sizeof t->name - 1; n++) t->name[n] = name[n];
    t->name[n] = 0;
    command_window(~0u);
    redirect_off();
    if (!W->width) start_screen();
    if (!t->known) in_module(r[2]);
    t->known = 1;
    r[0] = 200;
    r[1] = t->handle;
    tell_all(0x400C2, t);
    return 0;
}

/* ---- events ---- */

void post(task *t, int reason, const u32 *data, u32 words)
{
    event *e, **p;
    if (!t) return;
    for (p = &t->events; *p; p = &(*p)->next)   /* only the latest of these */
        if ((reason == E_OPEN || reason == E_SCROLL) && (*p)->reason == reason
            && (*p)->data[0] == data[0]) {
            mem_copy((*p)->data, data, words * 4);
            return;
        }
    e = get_room(sizeof *e + words * 4);
    if (!e) return;
    e->next = 0;
    e->reason = reason;
    e->words = words;
    e->from = 0;
    e->all = 0;
    mem_copy(e->data, data, words * 4);
    *p = e;
}

static void post_recorded(task *t, task *from, const u32 *b, u32 words, int all)
{
    event *e;
    post(t, E_RECORDED, b, words);
    for (e = t->events; e && e->next; e = e->next) ;
    if (e) { e->from = from; e->all = all; }
}
/* A recorded message for all: t or the next one after it gets it, or if there
 * is none, its sender gets it back. */
static void pass_on(task *t, task *from, const u32 *b, u32 words)
{
    for (; t && (!t->known || t == from); t = t->next) ;
    if (t) post_recorded(t, from, b, words, 1);
    else post(from, E_ACK, b, words);
}

/* b: size, sender, its number, that of the message it answers, what */
err send_message(int reason, const u32 *block, u32 to, int i, u32 *got)
{
    task *t = 0, *me = W->now;
    window *w;
    u32 *b = (u32 *)block;
    u32 words = b[0] >> 2;
    b[1] = me->handle;
    b[2] = ++W->refs;
    if (words < 5 || words > 64) return problem(0x282, "Bad size of a message");
    if (me->unanswered && b[3] && b[3] == me->unanswered->data[2]) {
        give_back(me->unanswered);
        me->unanswered = 0;
    }
    if (reason == E_ACK) return 0;
    if (to == ~1u) {
        if (W->bar && i >= 0 && i < W->bar->icons) t = W->bar->icon_owner[i];
    } else if (to) {
        t = task_of(to);
        if (!t && (w = find_window(to))) t = w->owner;
    }
    if (to && !t) return problem(0x283, "There is no such task or window");
    if (got) *got = t ? t->handle : 0;
    if (reason == E_RECORDED) {                 /* one after the other */
        if (t) post_recorded(t, me, b, words, 0);
        else pass_on(W->tasks, me, b, words);
    } else if (t)
        post(t, reason, b, words);
    else
        for (t = W->tasks; t; t = t->next)
            if (t->known) post(t, E_MESSAGE, b, words);
    return 0;
}

/* The next event for t that it wants, taken out of its list. */
static event *take_event(task *t)
{
    event **p = &t->events, *e;
    while ((e = *p)) {
        if (!(t->mask >> e->reason & 1)) {
            *p = e->next;
            return e;
        }
        if (e->reason == E_REDRAW || e->reason == E_CLICK || e->reason == E_KEY) p = &e->next;
        else { *p = e->next; give_back(e); }
    }
    return 0;
}

static task *after(task *t)
{
    return t && t->next ? t->next : W->tasks;
}

/* Finds who gets the next event, puts it into its hands and goes there. */
static void schedule(void)
{
    task *t, *start;
    event *e;
    int n, i;
    for (;;) {
        input_step();
        for (n = 0, t = W->tasks; t; t = t->next) n++;
        start = after(W->turn && task_of(W->turn) ? task_of(W->turn) : 0);
        for (i = 0, t = start; i < n; i++, t = after(t)) {
            if (!t->waiting || !(e = take_event(t))) continue;
            use_task(t);
            t->reason = e->reason;
            mem_copy(t->block, e->data, e->words * 4);
            if (e->reason == E_RECORDED) t->unanswered = e;
            else give_back(e);
            goto found;
        }
        {
            window *w = redraw_step();
            if (w) {
                t = w->owner;
                use_task(t);
                t->reason = E_REDRAW;
                t->block[0] = handle_of(w);
                goto found;
            }
        }
        for (i = 0, t = start; i < n; i++, t = after(t))
            if (t->waiting && !(t->mask & 1) && (int)(now() - t->wake) >= 0) {
                t->reason = E_NULL;
                goto found;
            }
    }
found:
    W->turn = t->handle;
    t->waiting = 0;
    if (W->now == t) { use_task(t); return; }
    if (!W->now) {
        use_task(t);
        W->now = t;
        set_environment();
        task_resume(t);
    }
    go_to(t);
}

static err poll(u32 *r, int idle)
{
    task *t = W->now, *p = t->parent;
    if (!t->known) return problem(0x284, "Wimp_Initialise was not called");
    finish_redraw();
    t->mask = r[0];
    t->block = (u32 *)r[1];
    t->wake = idle ? r[2] : now();
    if (t->unanswered) {
        event *e = t->unanswered;
        t->unanswered = 0;
        for (task *u = W->tasks; u; u = u->next)
            if (u == e->from) {
                if (e->all) pass_on(t->next, u, e->data, e->words);
                else post(u, E_ACK, e->data, e->words);
            }
        give_back(e);
    }
    t->waiting = 1;
    if (p) {
        t->parent = 0;
        W->started = t->handle;
        go_to(p);
    } else
        schedule();
    r[0] = t->reason;
    return 0;
}

/* ---- copying between tasks ---- */

static u8 *seen_by(task *t, u32 a)
{
    if (a >= 0x8000 && (a - 0x8000) / W->page_size < t->pages) {
        u32 o = a - 0x8000;
        return (u8 *)0x2000000 + t->page[o / W->page_size] * W->page_size + o % W->page_size;
    }
    return (u8 *)a;
}
static err transfer(u32 *r)
{
    task *from = task_of(r[0]), *to = task_of(r[2]);
    u32 a = r[1], b = r[3], n = r[4], size = W->page_size;
    if (!from || !to) return problem(0x285, "There is no such task");
    while (n) {
        u32 part = size - a % size;
        if (part > size - b % size) part = size - b % size;
        if (part > n) part = n;
        mem_copy(seen_by(to, b), seen_by(from, a), part);
        a += part; b += part; n -= part;
    }
    return 0;
}

/* ---- templates ---- */

static err open_template(const char *name)
{
    u32 r[11] = { 5, (u32)name }, n;
    u8 *p;
    err e = swi(OS_File, r);
    if (e) return e;
    if (r[0] != 1) return problem(0xD6, "File not found");
    n = r[4];
    give_back((void *)W->template);
    W->template = 0;
    p = get_room(n + 4);
    if (!p) return no_room();
    r[0] = 16; r[1] = (u32)name; r[2] = (u32)p; r[3] = 0;
    e = swi(OS_File, r);
    if (e) { give_back(p); return e; }
    W->template = p;
    W->template_size = n;
    return 0;
}
/* Moves a word that is an offset into the template, and what it points to, to
 * the space for indirected data.  end = 0: only counts what that needs. */
static err place(u32 *data, const u8 *from, u32 n, u32 *space, u32 end)
{
    const char *s = (const char *)from;
    for (u32 i = 0; i < 2; i++) {
        u32 len;
        if (i == 1 && (int)data[1] <= 0) break;
        if (data[i] >= n) return problem(0x286, "Bad template");
        s = (const char *)from + data[i];
        for (len = 0; s[len] >= ' '; len++) ;
        len++;
        if (i == 0 && data[2] > len && data[2] < 4096) len = data[2];
        if (end) {
            if (*space + len > end) return problem(0x287, "No room for the text of a template");
            mem_copy((void *)*space, s, len);
            data[i] = *space;
        }
        *space += len;
    }
    return 0;
}
/* The number of a font in the file becomes its handle, counted in used[]. */
static err place_font(u32 *flags, u8 *used)
{
    u32 at = *(const u32 *)W->template, r[11];
    const u32 *f;
    err e;
    if (!(*flags & I_FONT)) return 0;
    at += ((*flags >> 24) - 1) * 48;            /* size, 40 letters */
    if (at + 48 > W->template_size) return problem(0x286, "Bad template");
    f = (const u32 *)(W->template + at);
    r[1] = (u32)(f + 2); r[2] = f[0]; r[3] = f[1]; r[4] = r[5] = 0;
    if ((e = swi(Font_FindFont, r))) return e;
    *flags = (*flags & 0xFFFFFF) | r[0] << 24;
    if ((int)used > 0) used[r[0]]++;
    return 0;
}
/* A word of a template file, where a window can start at any byte. */
static u32 word_in(const u8 *p)
{
    u32 w;
    mem_copy(&w, p, 4);
    return w;
}

static err load_template(u32 *r)
{
    const u32 *entry;
    const char *wanted = (const char *)r[5];
    if (!W->template) return problem(0x288, "No template file is open");
    entry = (const u32 *)(W->template + (r[6] ? r[6] : 16));
    for (; entry[0]; entry += 6) {
        const char *name = (const char *)(entry + 3);
        char full[13];
        mem_copy(full, name, 12);
        full[12] = 0;
        if (entry[2] != 1 || !wild(wanted, full)) continue;
        const u8 *from = W->template + entry[0];
        u32 n = entry[1], i, icons = word_in(from + 84), size = 88 + icons * 32;
        err e;
        if ((int)r[1] <= 0) {                   /* how much is needed */
            r[1] = size;
            r[2] = 0;
            for (i = 0; i <= icons; i++) {      /* the title, then the icons */
                u32 data[3];
                mem_copy(data, from + (i ? 76 + 32 * i : 72), 12);
                if ((word_in(from + (i ? 72 + 32 * i : 56)) & I_INDIRECT) && (e = place(data, from, n, &r[2], 0)))
                    return e;
            }
            r[6] = (const u8 *)(entry + 6) - W->template;
            return 0;
        }
        u32 *b = (u32 *)r[1];
        mem_copy(b, from, size);
        if ((b[14] & I_INDIRECT) && (e = place(b + 18, from, n, &r[2], r[3]))) return e;
        if ((e = place_font(&b[14], (u8 *)r[4]))) return e;
        for (i = 0; i < icons; i++) {
            u32 *ic = b + 22 + 8 * i;
            if ((ic[4] & I_INDIRECT) && (e = place(ic + 5, from, n, &r[2], r[3]))) return e;
            if ((e = place_font(&ic[4], (u8 *)r[4]))) return e;
        }
        for (i = 0; i < 12 && full[i] >= ' '; i++) ((char *)wanted)[i] = full[i];
        if (i < 12) ((char *)wanted)[i] = 13;
        r[6] = (const u8 *)(entry + 6) - W->template;
        return 0;
    }
    r[6] = 0;
    return 0;
}

/* Wimp$Path can name other places for the files of DeskFS:Templates: the windows
 * in those are the desktop's.  They are read once, when it starts. */
static void read_looks(void)
{
    static const char is[] = "DeskFS:";
    static const char *const file[] = { "Wimp:Templates.Filer", "Wimp:Templates.Palette",
                                        "Wimp:Templates.Switcher", "Wimp:Templates.Wimp" };
    static const char *const name[] = { "directory", "save", "tasks", "error" };
    const u8 *old = W->template;
    const u32 old_size = W->template_size;
    char text[13];
    u32 i, r[11] = { (u32)"Wimp$Path", (u32)text, sizeof text, 0, 3 };
    W->looked = 1;
    if (!swi(OS_ReadVarVal, r)) {
        for (i = 0; i < sizeof is - 1 && i < r[2] && !((text[i] ^ is[i]) & ~0x20); i++) ;
        if (i == r[2]) return;                  /* it is as usual */
    }
    for (i = 0; i < 4; i++) {
        W->template = 0;
        if (!open_template(file[i])) {
            u32 *p;
            mem_copy(text, name[i], str_len(name[i]) + 1);
            r[1] = r[6] = 0;
            r[5] = (u32)text;
            if (!load_template(r) && r[6] && (p = get_room(r[1] + r[2]))) {
                r[3] = (u32)p + r[1] + r[2];
                r[2] = (u32)p + r[1];
                r[1] = (u32)p;
                r[4] = r[6] = 0;
                if (load_template(r)) give_back(p);
                else W->look[i] = p;
            }
        }
        give_back((void *)W->template);
    }
    W->template = old;
    W->template_size = old_size;
}
static void look_of(u32 *flags, const u32 *new_flags, u32 *data, const u32 *new_data, u32 kept)
{
    enum { WHAT = I_TEXT | I_SPRITE | I_INDIRECT };
    if (kept) *flags = (*new_flags & ~WHAT) | (*flags & WHAT);
    else {
        *flags = *new_flags;
        mem_copy(data, new_data, 12);
    }
}
/* Makes a window of the desktop, which is about to be made, look as its template
 * says.  Bit n + 1 of kept: icon n still shows what it did, bit 0: the title. */
void changed_look(u32 which, u32 *b, u32 kept)
{
    const u32 *from;
    u32 n;
    if (!W->looked) read_looks();
    if (!(from = W->look[which])) return;
    n = b[21] < from[21] ? b[21] : from[21];
    if (which) {                                /* a directory has the size of its list */
        mem_copy(b, from, 16);
        mem_copy(b + 10, from + 10, 16);
    }
    mem_copy(b + 7, from + 7, 12);              /* what it has, colours */
    b[15] = from[15];
    look_of(b + 14, from + 14, b + 18, from + 18, kept & 1);
    for (b += 22, from += 22; n--; b += 8, from += 8) {
        mem_copy(b, from, 16);
        look_of(b + 4, from + 4, b + 5, from + 5, (kept >>= 1) & 1);
    }
}

/* ---- the SWIs ---- */

static err bad_window(void)
{
    return problem(0x289, "There is no such window");
}

/* handle, visible area, scroll offsets, the window above it, flags */
static void window_state(const window *w, u32 *b)
{
    const window *v;
    region *r = &W->other;
    b[0] = handle_of(w);
    mem_copy(b + 1, &w->vis, 24);
    b[7] = ~0u;
    for (v = W->top; v && v != w; v = v->next) b[7] = handle_of(v);
    if (!v) b[7] = ~0u;
    b[8] = w->flags & ~(W_TOP | W_FOCUS);
    if (W->caret == w) b[8] |= W_FOCUS;
    if (w->flags & W_OPEN) {
        box o = outline(w);
        visible(w, r);
        if (r->n == 1 && !mem_cmp(r->b, &o, sizeof o)) b[8] |= W_TOP;
    }
}
static err rectangle(u32 *r, window *w, int update, box part)
{
    u32 *b = (u32 *)r[1];
    finish_redraw();
    visible(w, &W->list);
    keep_in(&W->list, w->vis);
    if (update) keep_in(&W->list, part);
    else {
        region *d = &W->work;
        int i, n = 0;
        /* what is spoilt of it */
        *d = W->list;
        W->list.n = 0;
        for (i = 0; i < W->dirty.n; i++)
            for (int j = 0; j < d->n && n < MAX_BOXES; j++) {
                box v = both(W->dirty.b[i], d->b[j]);
                if (!empty(&v)) W->list.b[n++] = v;
            }
        W->list.n = n;
        for (i = 0; i < n; i++) subtract(&W->dirty, W->list.b[i]);
    }
    W->drawing = w;
    W->update = update;
    W->next_box = 0;
    b[0] = handle_of(w);
    r[0] = next_rectangle(b);
    return 0;
}

static u32 size_of(const char **s)
{
    u32 r[11] = { 10, (u32)*s };
    const char *p = *s;
    while (*p == ' ') p++;
    r[1] = (u32)p;
    if (swi(OS_ReadUnsigned, r)) return 0;
    p = (const char *)r[1];
    if (*p == 'K' || *p == 'k') { p++; r[2] <<= 10; }
    else if (*p == 'M' || *p == 'm') { p++; r[2] <<= 20; }
    *s = p;
    return r[2];
}
err wimp_slot_command(const char *s)
{
    u32 value[3] = { 0, 0, 0 }, set = 0, which = 0;
    for (;;) {
        while (*s == ' ') s++;
        if (*s < ' ') break;
        if (*s == '-') {
            int c = upper(s[1]);
            which = c == 'N' ? 2 : s[2] == 'a' || s[2] == 'A' ? 1 : 0;
            while (*s > ' ') s++;
            continue;
        }
        const char *before = s;
        value[which] = size_of(&s);
        if (s == before) return problem(0x28A, "Bad size");
        set |= 1u << which;
        which++;
        if (which > 2) which = 0;
    }
    if (!W) return 0;                           /* no desktop: it has it all */
    if (set & 4) W->next_slot = value[2];
    if (set & 3) {
        u32 least = value[0] ? value[0] : value[1], most = value[1] ? value[1] : value[0];
        u32 have = (W->now->pages + W->free) * W->page_size;
        if (most < least) most = least;
        if (least > have) {
            static const char text[] = "This needs at least 00000K of free memory";
            err e = problem(0x28B, text);
            u32 k = (least + 1023) >> 10;
            for (char *p = (char *)e->text + 25; p > e->text + 20; p--, k /= 10)
                p[-1] = '0' + k % 10;
            return e;
        }
        use_task(W->now);
        set_slot(W->now, most);
        slot_changed();
    }
    return 0;
}
err wimp_task_command(const char *s)
{
    if (!W) return command(s);
    return start_task(s, 0);
}
err wimp_sprites_command(const char *s)
{
    u32 r[11] = { 5, (u32)s }, *pool, size;
    err e = swi(OS_File, r);
    if (e) return e;
    if (r[0] != 1) return problem(0xD6, "File not found");
    if ((e = sprite_file(r))) return e;
    if (!W) start_wimp();
    if (!W) return no_room();
    size = r[4] + (W->sprites ? W->sprites[0] : 16) + 4;
    pool = get_room(size);
    if (!pool) return no_room();
    if (W->sprites) mem_copy(pool, W->sprites, W->sprites[3]);
    else { pool[1] = 0; pool[2] = pool[3] = 16; }
    pool[0] = size;
    r[0] = 256 + 11; r[1] = (u32)pool; r[2] = (u32)s;
    e = swi(OS_SpriteOp, r);
    if (e) { give_back(pool); return e; }
    give_back(W->sprites);
    W->sprites = pool;
    return 0;
}
err wimp_pointer_command(const char *s)
{
    while (*s == ' ') s++;
    wimp_pointer(*s != '0');
    return 0;
}

/* 20 colours, of 3 bytes: red, green and blue; or as VDU 19 has them */
err wimp_palette_command(const char *s)
{
    u32 r[11] = { 5, (u32)s }, i, step;
    u8 data[120];
    err e = swi(OS_File, r);
    if (e) return e;
    if (r[0] != 1) return problem(0xD6, "File not found");
    if ((r[2] >> 8 & 0xFFF) != 0xFED || r[2] >> 20 != 0xFFF || (r[4] != 60 && r[4] != 120)) goto bad;
    step = r[4] / 20;
    r[0] = 16; r[1] = (u32)s; r[2] = (u32)data; r[3] = 0;
    if ((e = swi(OS_File, r))) return e;
    for (i = 0; step == 6 && i < 20; i++) if (data[6 * i] != 19) goto bad;
    if (!W) start_wimp();
    if (!W) return no_room();
    for (i = 0; i < 20; i++) {
        const u8 *c = data + step * i + step - 3;
        W->palette[i] = c[0] << 8 | c[1] << 16 | (u32)c[2] << 24;
    }
    if (W->width) {
        u32 m[5] = { 20, 0, 0, 0, 9 };          /* Message_PaletteChange */
        set_palette();
        send_message(E_MESSAGE, m, 0, 0, 0);
        spoil(0, screen_box());
    }
    return 0;
bad:
    return problem(0x28D, "Error in palette file");
}

/* Wimp_ClaimFreeMemory: all free pages come to one place, if they are at least
 * r1 bytes -> r1 = bytes, r2 = where, or 0 */
static void claim_free(u32 *r)
{
    u32 i = r[1];
    r[2] = 0;
    r[1] = k_page_at(CLAIMED) != k_pages() ? 0 : W->free * W->page_size;
    if (!r[1] || i > r[1]) return;
    for (i = CLAIMED; W->free; i += W->page_size) k_put_page(W->free_page[--W->free], i);
    r[2] = CLAIMED;
}

static err swis(u32 *r, u32 number)
{
    u32 *b = (u32 *)r[1];
    window *w;
    err e;
    int i;
    switch (number) {
    case 0x00: return initialise(r);
    case 0x01:
        e = new_window(b, &w);
        if (!e) r[0] = handle_of(w);
        return e;
    case 0x02: {                                /* Wimp_CreateIcon */
        int at = (int)b[0];
        if (at <= -5 && at >= -8) at = at < -6 ? -1 : -2;       /* RISC OS 3: with a priority */
        w = at == -1 || at == -2 ? W->bar : find_window(b[0]);
        if (at < 0 && !W->bar) {
            make_bar();
            w = W->bar;
        }
        if (!w) return bad_window();
        e = new_icon(w, b + 1, &i);
        if (e) return e;
        if (w == W->bar) {
            w->icon_owner[i] = W->now;
            bar_side(i, at == -2);
            arrange_bar();
        }
        r[0] = i;
        return 0;
    }
    case 0x03:
        if (!(w = find_window(b[0]))) return bad_window();
        delete_window(w);
        return 0;
    case 0x04:
        if (!(w = find_window(b[0]))) return bad_window();
        i = b[1];
        if (i < 0 || i >= w->icons) return problem(0x28C, "There is no such icon");
        if (w == W->bar) {
            w->icon[i].flags |= I_DELETED;
            arrange_bar();
        } else {
            w->icon[i].flags |= I_DELETED;
            while (w->icons && (w->icon[w->icons - 1].flags & I_DELETED)) w->icons--;
        }
        return 0;
    case 0x05: {                                /* Wimp_OpenWindow */
        box v;
        if (!(w = find_window(b[0]))) return bad_window();
        mem_copy(&v, b + 1, sizeof v);
        open_window(w, v, b[5], b[6], b[7]);
        mem_copy(b + 1, &w->vis, 24);
        return 0;
    }
    case 0x06:
        if (!(w = find_window(b[0]))) return bad_window();
        close_window(w);
        return 0;
    case 0x07: return poll(r, 0);
    case 0x21: return poll(r, 1);
    case 0x08:
        if (!(w = find_window(b[0]))) return bad_window();
        return rectangle(r, w, 0, w->vis);
    case 0x09: {
        box v;
        if (!(w = find_window(b[0]))) return bad_window();
        int ox = w->vis.x0 - w->sx, oy = w->vis.y1 - w->sy;
        v.x0 = (int)b[1] + ox; v.y0 = (int)b[2] + oy;
        v.x1 = (int)b[3] + ox; v.y1 = (int)b[4] + oy;
        return rectangle(r, w, 1, v);
    }
    case 0x0A:
        r[0] = next_rectangle(b);
        return 0;
    case 0x0B:
        if (!(w = find_window(b[0]))) return bad_window();
        window_state(w, b);
        return 0;
    case 0x0C: {                                /* Wimp_GetWindowInfo */
        u32 *out = (u32 *)(r[1] & ~1u);
        if (!(w = find_window(out[0]))) return bad_window();
        window_state(w, out);
        mem_copy((u8 *)(out + 9), w->colour, 8);
        mem_copy(out + 11, &w->extent, 16);
        out[15] = w->title_flags;
        out[16] = w->work_flags;
        out[17] = w->sprites;
        out[18] = w->min_w | w->min_h << 16;
        mem_copy(out + 19, w->title, 12);
        out[22] = w->icons;
        if (!(r[1] & 1)) mem_copy(out + 23, w->icon, w->icons * 32);
        return 0;
    }
    case 0x0D:
        if (!(w = b[0] == ~0u ? W->bar : find_window(b[0]))) return bad_window();
        if (b[1] >= (u32)w->icons) return problem(0x28C, "There is no such icon");
        set_icon(w, b[1], b[2], b[3]);
        return 0;
    case 0x0E:
        if (!(w = b[0] == ~0u ? W->bar : find_window(b[0]))) return bad_window();
        if (b[1] >= (u32)w->icons) return problem(0x28C, "There is no such icon");
        mem_copy(b + 2, &w->icon[b[1]], 32);
        return 0;
    case 0x0F: {                                /* Wimp_GetPointerInfo */
        w = window_at(W->mx, W->my);
        b[0] = W->mx;
        b[1] = W->my;
        b[2] = W->mb;
        b[3] = w ? handle_of(w) : ~0u;
        b[4] = ~0u;
        if (w) {
            int part = part_at(w, W->mx, W->my);
            b[4] = part == P_WORK ? icon_at(w, W->mx, W->my) : part;
        }
        return 0;
    }
    case 0x10: return drag_box((int)r[1] <= 0 ? 0 : b);
    case 0x11: {                                /* Wimp_ForceRedraw */
        box v = { r[1], r[2], r[3], r[4] };
        if (r[0] == ~0u) spoil(0, v);
        else {
            if (!(w = find_window(r[0]))) return bad_window();
            spoil_work(w, v);
        }
        return 0;
    }
    case 0x12:
        w = r[0] == ~0u ? 0 : find_window(r[0]);
        if (!w && r[0] != ~0u) return bad_window();
        set_caret(w, r[1], r[2], r[3], r[4], r[5]);
        return 0;
    case 0x13:
        b[0] = W->caret ? handle_of(W->caret) : ~0u;
        b[1] = W->caret_icon;
        b[2] = W->caret_x;
        b[3] = W->caret_y;
        b[4] = W->caret_height;
        b[5] = W->caret_index;
        return 0;
    case 0x14:
        if ((int)r[1] <= 0) { close_menus(0); return 0; }
        close_menus(0);
        W->menu_owner = W->now;
        W->menu_icon = -1;
        return create_menu(b, r[2], r[3], 0);
    case 0x28: return create_menu(b, r[2], r[3], W->menus);
    case 0x15: {                                /* Wimp_DecodeMenu */
        const int *choice = (const int *)r[2];
        char *out = (char *)r[3];
        const u32 *m = b;
        for (; *choice >= 0 && m; choice++) {
            const u32 *item = m + 7 + *choice * 6;
            const char *s = item[2] & I_INDIRECT ? (const char *)item[3] : (const char *)(item + 3);
            for (i = 0; s[i] >= ' ' && (i < 12 || (item[2] & I_INDIRECT)); i++) *out++ = s[i];
            if (choice[1] >= 0) *out++ = '.';
            m = (int)item[1] > 0x8000 ? (const u32 *)item[1] : 0;
        }
        *out = 13;
        return 0;
    }
    case 0x16: {                                /* Wimp_WhichIcon */
        u32 *out = b;
        if (!(w = find_window(r[0]))) return bad_window();
        for (i = 0; i < w->icons; i++)
            if (!(w->icon[i].flags & I_DELETED) && (w->icon[i].flags & r[2]) == r[3]) *out++ = i;
        *out = ~0u;
        return 0;
    }
    case 0x17: {
        if (!(w = find_window(r[0]))) return bad_window();
        box old = w->extent;
        mem_copy(&w->extent, b, 16);
        if ((w->flags & W_OPEN) && mem_cmp(&old, b, 16)) {
            spoil_part(w, P_VBAR);
            spoil_part(w, P_HBAR);
        }
        return 0;
    }
    case 0x18: {                                /* Wimp_SetPointerShape */
        u8 block[12];
        const u8 *from = (const u8 *)r[1];
        block[0] = 0;
        block[1] = r[0];
        block[2] = r[2] / 4;
        block[3] = r[3];
        block[4] = r[4];
        block[5] = r[5];
        for (i = 0; i < 4; i++) block[6 + i] = (u32)from >> 8 * i;
        if (r[1] != ~0u) os(OS_Word, 21, (u32)block, 0, 0);
        os(OS_Byte, 106, r[0], 0, 0);
        return 0;
    }
    case 0x19: return open_template((const char *)r[1]);
    case 0x1A:
        give_back((void *)W->template);
        W->template = 0;
        return 0;
    case 0x1B: return load_template(r);
    case 0x1C: process_key(r[0]); return 0;
    case 0x1D: {
        task *t = W->now;
        if (r[1] == 0x4B534154 && !(t = task_of(r[0]))) return problem(0x285, "There is no such task");
        if (t->known) {
            tell(0x53, 0, t->handle, 0);
            tell_all(0x400C3, t);
        }
        forget_windows(t);
        drop_events(t);
        t->known = 0;
        if (!W->tasks->next) stop_wimp();       /* it was the last */
        return 0;
    }
    case 0x1E: return start_task((const char *)r[0], &r[0]);
    case 0x1F:
        r[1] = report_error((const oserror *)r[0], r[1], (const char *)r[2]);
        return 0;
    case 0x20: {
        box o;
        if (!(w = find_window(b[0]))) return bad_window();
        o = outline(w);
        mem_copy(b + 1, &o, sizeof o);
        return 0;
    }
    case 0x22: {                                /* Wimp_PlotIcon */
        const icon *ic = (const icon *)b;
        w = W->drawing;
        if (w) draw_icon(w, ic, w->vis.x0 - w->sx, w->vis.y1 - w->sy, W->clip);
        else draw_icon(0, ic, 0, 0, screen_box());
        return 0;
    }
    case 0x23:
        os(0x100 + 22, 0, 0, 0, 0);
        os(OS_WriteC, r[0], 0, 0, 0);
        screen_changed();
        {
            u32 m[5] = { 20, 0, 0, 0, 0x400C1 };
            send_message(E_MESSAGE, m, 0, 0, 0);
        }
        return 0;
    case 0x24:
        mem_copy(W->palette, b, 80);
        set_palette();
        return 0;
    case 0x25: mem_copy(b, W->palette, 80); return 0;
    case 0x26: set_colour(r[0]); return 0;
    case 0x27: return send_message(r[0], b, r[2], r[3], &r[2]);
    case 0x29: return sprite_op(r);
    case 0x2A:
        r[0] = (u32)rom_sprites;
        r[1] = (u32)(W->sprites ? W->sprites : rom_sprites);
        return 0;
    case 0x2B: {                                /* Wimp_BlockCopy */
        if (!(w = find_window(r[0]))) return bad_window();
        int ox = w->vis.x0 - w->sx, oy = w->vis.y1 - w->sy;
        int dx = (int)r[5] - (int)r[1], dy = (int)r[6] - (int)r[2];
        box to = { (int)r[5] + ox, (int)r[6] + oy,
                   (int)r[5] + (int)r[3] - (int)r[1] + ox, (int)r[6] + (int)r[4] - (int)r[2] + oy };
        move_part(w, to, dx, dy);
        return 0;
    }
    case 0x2C:                                  /* Wimp_SlotSize */
        use_task(W->now);
        if ((int)r[0] >= 0) { set_slot(W->now, r[0]); slot_changed(); }
        if ((int)r[1] >= 0) W->next_slot = r[1];
        r[0] = W->now->pages * W->page_size;
        r[1] = W->next_slot < W->free * W->page_size ? W->next_slot : W->free * W->page_size;
        r[2] = W->free * W->page_size;
        return 0;
    case 0x2D: return pixel_table(r);
    case 0x2E:                                  /* Wimp_ClaimFreeMemory */
        if (r[0]) claim_free(r);
        else free_again();
        return 0;
    case 0x2F: return command_window(r[0]);
    case 0x30: set_text_colour(r[0]); return 0;
    case 0x31: return transfer(r);
    case 0x32: {
        u32 n = 0;
        for (task *t = W->tasks; t; t = t->next) n += t->known;
        r[0] = r[0] == 0 ? n : r[0] == 1 ? (u32)W->mode : r[0] == 3 ? (u32)W->desktop : 0;
        return 0;
    }
    case 0x33: font_colours(r[1], r[2]); return 0;
    }
    return problem(0x1E6, "Unknown window manager call");
}

err wimp_swi(u32 *r, u32 number)
{
    err e;
    if (!W) start_wimp();
    if (!W) return no_room();
    e = swis(r, number);
    if (W && W->now && W->mapped != W->now) use_task(W->now);
    return e;
}
