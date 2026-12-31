/* SPDX-License-Identifier: Apache-2.0
 * utility.c - commands about modules and the machine: *Help, *Modules, which
 * the kernel has, and those of the module UtilityModule.
 *
 * Written from the public RISC OS 2 descriptions only.  *RMFaster has nothing
 * to do here: the modules in this ROM share code and the kernel uses parts of
 * them, so one of them cannot be moved.
 */
#include "kernel.h"
#include "command.h"
#include "more.h"
#include "podule.h"

extern u32 *IN_ROM[];                           /* all in the ROM, 0 at the end */
#define ROM     0x03800000u
#define CMOS    ((u8 *)0xD00)
#define PROGRAM WORD(0x1A1C)                    /* not 0: one is running */
#define AT(m, word) ((const char *)(m) + (m)[word])
enum { INIT = 1, FINAL, SERVICE, TITLE, HELP, COMMANDS };       /* words of a header */
enum { NEED = 1, UNPLUGGED = 173 };             /* 32 bits of the CMOS memory */

void program_start(u32 at) __attribute__((noreturn));

/* ---- what all commands use ---- */

void say(const char *s) { os(OS_Write0, (u32)s, 0, 0, 0); }
void new_line(void) { os(OS_NewLine, 0, 0, 0, 0); }
void say_line(const char *s) { say(s); new_line(); }
void say_name(const char *s, u32 width)
{
    for (; (u8)*s >= ' ' || width; ) {
        if (width) width--;
        os(OS_WriteC, (u8)*s >= ' ' ? *s++ : ' ', 0, 0, 0);
    }
}
void say_hex(u32 v, u32 digits)
{
    while (digits--) os(OS_WriteC, "0123456789ABCDEF"[v >> 4 * digits & 15], 0, 0, 0);
}
void say_number(u32 v, u32 width)
{
    char text[12];
    u32 r[11] = { v, (u32)text, 12 }, n;
    swi(0xD8, r);                               /* OS_ConvertCardinal4 */
    for (n = str_len(text); n < width; n++) say(" ");
    say(text);
}
const char *skip(const char *s) { while (*s == ' ') s++; return s; }
u32 length_of(const char *s) { u32 n = 0; while ((u8)s[n] > ' ') n++; return n; }
static u32 upper(u32 c) { return c - 'a' < 26 ? c - 32 : c; }
int is_word(const char *s, const char *name)
{
    for (; (u8)*name > ' ' && upper((u8)*s) == upper((u8)*name); s++, name++) ;
    return *s == '.' || ((u8)*name <= ' ' && (u8)*s <= ' ');
}
int number_at(const char **ps, u32 *v, u32 most)
{
    u32 r[11] = { 10, (u32)skip(*ps) };
    const char *from = (const char *)r[1];
    if ((u8)*from <= ' ' || swi(OS_ReadUnsigned, r) || r[1] == (u32)from || r[2] > most) return 0;
    *v = r[2];
    *ps = skip((const char *)r[1]);
    return 1;
}
err wrong_use(const char *text) { return problem(0xDC, text); }

/* ---- modules ---- */

static int in_rom(const module *m) { return (u32)m->base - ROM < 0x80000; }
static module *loaded(const u32 *base)
{
    module *m;
    for (m = LOADED; m; m = m->next) if (m->base == base) break;
    return m;
}
/* The module of the ROM called s -> its number there from 0 on, or ~0 */
static u32 rom_module(const char *s)
{
    u32 i;
    for (i = 0; IN_ROM[i]; i++) if (is_word(s, AT(IN_ROM[i], TITLE))) return i;
    return ~0u;
}
static int unplugged(u32 i) { return CMOS[UNPLUGGED + (i >> 3)] >> (i & 7) & 1; }
static void plug(u32 i, u32 out)
{
    u32 at = UNPLUGGED + (i >> 3), bit = 1u << (i & 7);
    os(OS_Byte, 162, at, (CMOS[at] & ~bit) | (out ? bit : 0), 0);
}
static err kill(const char *title)
{
    u32 r[11] = { 4, (u32)title };
    return swi(OS_Module, r);
}
static err no_module(void) { return problem(0x102, "Module not found"); }

/* Those that are unplugged go, when the memory of the clock has been read. */
void unplug_all(void)
{
    u32 i;
    for (i = 0; IN_ROM[i]; i++)
        if (unplugged(i) && loaded(IN_ROM[i])) kill(AT(IN_ROM[i], TITLE));
}
/* *RMReInit: a module of the ROM or of a card that is called s but is not
 * there may come back -> its address, or 0 */
u32 k_plug_in(const char *s)
{
    u32 i = rom_module(s);
    module *m;
    u32 slot = 0, n = 0;
    if (i == ~0u && !card_module_called(s, &slot, &n)) return 0;
    for (m = LOADED; m; m = m->next) if (is_word(s, AT(m->base, TITLE))) return 0;
    if (i == ~0u) {
        card_module_plug(slot, n, 0);
        return card_module_load(slot, n);
    }
    if (unplugged(i)) plug(i, 0);
    return (u32)IN_ROM[i];
}

err k_modules(void)
{
    module *m, *before = 0;
    u32 n = 0;
    say_line("No. Position Workspace Name");
    for (m = LOADED; m; before = m, m = m->next) {
        if (before && before->base == m->base) say("   ");
        else say_number(++n, 3);
        say(" "); say_hex((u32)m->base, 8);
        say(" "); say_hex(m->private, 8);
        say("  "); say_name(AT(m->base, TITLE), 0);
        if (mem_cmp(m->name, "Base", 5)) { say("%"); say(m->name); }
        new_line();
    }
    return 0;
}
static const char *state(u32 v) { return v == ~0u ? "Unplugged" : v ? "Active" : "Dormant"; }
err rommodules_command(void)
{
    u32 i, slot, at, v;
    say_line("No. Position      Module Name      Status");
    for (i = 0; IN_ROM[i]; i++) {
        say_number(i + 1, 3);
        say(" System ROM    ");
        say_name(AT(IN_ROM[i], TITLE), 17);
        say_line(state(unplugged(i) ? ~0u : (u32)loaded(IN_ROM[i])));
    }
    for (slot = 0; slot <= 4; slot++)
        for (i = 0; (v = card_module(slot, i, &at)) != NO_MODULE; i++) {
            say_number(i + 1, 3);
            if (slot == 4) say(" Extn ROM      ");
            else {
                say(" Podule ");
                say_number(slot, 0);
                say("      ");
            }
            say_name(card_module_name(), 17);
            if (str_len(card_module_name()) >= 17) say(" ");
            say_line(state(v));
        }
    return 0;
}
/* OS_Module 19 and 20: r1 = number in section r2, -1: the ROM, or a card */
err module_in_rom(swi_frame *f)
{
    u32 i = f->r1, v = 0, slot = f->r2 == ~1u ? 4 : f->r2;     /* -2: the extension ROM */
    const char *s;
    if (slot != ~0u) {
        u32 at, is = card_module(slot, i, &at);
        if (is == NO_MODULE) goto none;
        f->r4 = is;
        f->r5 = at;
        f->r3 = (u32)card_module_name();
        s = f->r0 == 19 ? "" : card_module_help(slot, at);
    } else {
        for (v = 0; IN_ROM[v]; v++) ;
        if (i >= v) goto none;
        f->r3 = (u32)AT(IN_ROM[i], TITLE);
        f->r4 = unplugged(i) ? ~0u : loaded(IN_ROM[i]) ? 1 : 0;
        if (f->r0 == 20) f->r5 = 0;
        s = AT(IN_ROM[i], HELP);
    }
    f->r1++;
    if (f->r0 == 19) return 0;
    for (; *s && *s != '\t'; s++) ;
    for (v = 0; *s && *s != '('; s++)
        if ((u8)(*s - '0') < 10) v = v << 4 | (*s - '0');
    f->r6 = v << 8;
    if (slot != ~0u) card_module(slot, i, &v);        /* its name again */
    return 0;
none:
    return problem(0x107, "No more modules");
}
err unplug_command(const char *s)
{
    u32 i, slot, n, any = 0, any_at;
    if (!length_of(s)) {
        for (i = 0; IN_ROM[i]; i++) {
            if (!unplugged(i)) continue;
            say_name(AT(IN_ROM[i], TITLE), 0);
            new_line();
            any = 1;
        }
        for (slot = 0; slot <= 4; slot++)
            for (i = 0; (n = card_module(slot, i, &any_at)) != NO_MODULE; i++)
                if (n == ~0u) { say_line(card_module_name()); any = 1; }
        if (!any) say_line("No modules are unplugged");
        return 0;
    }
    if ((i = rom_module(s)) == ~0u) {
        if (!card_module_called(s, &slot, &n)) return no_module();
        any = card_module(slot, n, &any_at) == 1;
        card_module_plug(slot, n, 1);
        return any ? kill(card_module_name()) : 0;
    }
    plug(i, 1);
    return loaded(IN_ROM[i]) ? kill(AT(IN_ROM[i], TITLE)) : 0;
}
err rmfaster_command(const char *s) { return rom_module(s) == ~0u ? no_module() : 0; }

/* ---- *RMTidy ---- */

typedef struct block { u32 size, used; struct block *next; } block;     /* of the module area */
#define FIRST ((block *)0x01840000)             /* HEAP_BASE */

static err finish(module *m)
{
    u32 r[3] = { 0, 0, 0 }, free[11] = { 7, 0, m->private };
    err e = m->base[FINAL] ? module_enter((u32)m->base + m->base[FINAL], &m->private, r, 0, 0) : 0;
    if (e) return e;
    if (m->private) swi(OS_Module, free);
    m->private = 0;
    return 0;
}
static err begin(module *m)
{
    module *n;
    u32 r[3] = { (u32)"", 0, 0 }, number = 0;
    for (n = LOADED; n != m; n = n->next) number += n->base == m->base;
    return m->base[INIT] ? module_enter((u32)m->base + m->base[INIT], &m->private, r, r[0], m->card ? m->card : number)
                         : 0;
}
static void moved(module *m, u32 by)            /* its code is that much lower */
{
    m->base = (u32 *)((u32)m->base - by);
    if (m->service) m->service -= by;
    if (m->commands) m->commands -= by;
    if (m->swi) m->swi -= by;
}
/* May block b, with its data at p, move by so many bytes?  Then what points to
 * it follows. */
static int follow(u32 p, u32 by)
{
    module *m, **link;
    int any = 0;
    for (link = &LOADED; (m = *link); link = &m->next)
        if ((u32)m == p) { *link = (module *)(p - by); return 1; }
    for (m = LOADED; m; m = m->next) if ((u32)m->base == p) { moved(m, by); any = 1; }
    return any;
}
/* All modules in memory end, move together and start again.  What programs
 * and the kernel have claimed stays where it is. */
err k_tidy(void)
{
    module *m, *stop = 0;
    block *b, *n;
    module **link;
    err e = 0, first = 0;
    for (m = LOADED; m && !e; m = m->next)
        if (!in_rom(m) && (e = finish(m))) stop = m;
    if (e) {                                    /* one does not want to */
        first = problem(e->number, e->text);
        for (m = LOADED; m != stop; m = m->next) if (!in_rom(m)) begin(m);
        return first;
    }
    for (b = FIRST; b; ) {
        n = b->next;
        if (b->used || !n) { b = n; continue; }
        if (!n->used) {                         /* two free ones are one */
            b->size += n->size + sizeof(block);
            b->next = n->next;
            continue;
        }
        if (follow((u32)(n + 1), b->size + sizeof(block))) {
            u32 room = b->size, size = n->size, used = n->used;
            block *after = n->next;
            mem_copy(b + 1, n + 1, size);
            b->size = size;
            b->used = used;
            n = (block *)((u32)(b + 1) + size);
            n->size = room;
            n->used = 0;
            n->next = after;
            b->next = n;
        }
        b = n;
    }
    for (link = &LOADED; (m = *link); ) {
        if (in_rom(m) || !(e = begin(m))) { link = &m->next; continue; }
        if (!first) first = problem(e->number, e->text);
        *link = m->next;                        /* without this one, then */
        e = 0;
        give_back(m);
    }
    return first;
}

/* ---- the machine ---- */

err tv_command(const char *s)
{
    u32 up = 0, off = 1;
    if (length_of(s)) {
        if (!number_at(&s, &up, 255) || (up > 3 && up < 252)) goto bad;
        if (*s == ',') s++;
        if (length_of(s) && !number_at(&s, &off, 1)) goto bad;
    }
    if (!length_of(s)) {
        os(OS_Byte, 144, up, off, 0);
        return 0;
    }
bad:
    return wrong_use("Syntax: *TV [<lines up> [[,]<interlace off>]]");
}
err shadow_command(const char *s)
{
    u32 off = 0;
    if ((length_of(s) && !number_at(&s, &off, 1)) || length_of(s)) return wrong_use("Syntax: *Shadow [0|1]");
    os(OS_Byte, 114, off, 0, 0);
    return 0;
}
err quit_command(void)
{
    u32 r[11] = { 0 };
    return swi(OS_Exit, r);
}
/* Outside the desktop and without a program it is the prompt already. */
err gos_command(void)
{
    if (PROGRAM) command_loop(0);
    return 0;
}
err shellcli_command(void)
{
    command_loop(1);
    return 0;
}
/* *Go [<address>] [;<text>] */
err go_command(const char *s)
{
    char *to = (char *)0x7C00;                  /* R2_ENVSTR, for OS_GetEnv */
    u32 at = 0, n = 0, digit;
    s = skip(s);
    for (; (digit = upper((u8)*s)) > ' ' && digit != ';'; s++, n++) {
        digit = digit - '0' < 10 ? digit - '0' : digit - 'A' < 6 ? digit - 'A' + 10 : 16;
        if (digit > 15 || n == 8) return wrong_use("Syntax: *Go [<hexadecimal address>] [; <environment>]");
        at = at << 4 | digit;
    }
    if (!n) at = 0x8000;
    s = skip(s);
    if (*s == ';') s = skip(s + 1);
    for (n = 0; (u8)s[n] >= ' ' && n < 255; n++) to[n] = s[n];
    to[n] = 0;
    PROGRAM = 1;
    program_start(at);
}

/* ---- *Help ---- */

/* A command of the kernel, name, 0, its arguments, 0, as cm_tables of
 * ../commands.h: what comes after it */
static const char *after(const char *t)
{
    t += str_len(t) + 1;
    return t + str_len(t) + 1;
}
void k_syntax(const char *t, char *to)          /* 100 characters */
{
    static const char start[] = "Syntax: *";
    const u32 n = str_len(t), first = sizeof start - 1;
    mem_copy(to, start, first);
    mem_copy(to + first, t, n);
    to[first + n] = ' ';
    mem_copy(to + first + n + 1, t + n + 1, str_len(t + n + 1) + 1);
}

/* A text that goes on over lines and has tabs, up to a 0 */
static void text(const char *s)
{
    for (; *s; s++) {
        if (*s == 13) new_line();
        else os(OS_WriteC, (u8)*s < ' ' ? ' ' : (u8)*s, 0, 0, 0);
    }
    new_line();
}
static void head(const char *name)
{
    say("==> Help on keyword ");
    say_name(name, 0);
    new_line();
}
const struct command *next_command(const char **ps, const char **name)
{
    const struct command *c;
    if (!**ps) return 0;
    *name = *ps;
    c = (const struct command *)(((u32)*ps + str_len(*ps) + 4) & ~3u);
    *ps = (const char *)(c + 1);
    return c;
}
static err command_help(module *m, const struct command *c, const char *name)
{
    u32 r[3];
    char *room;
    err e;
    head(name);
    if (c->help && c->info & HELP_CODE) {
        if (!(room = get_room(512))) return problem(0x101, "No room in module area");
        r[0] = (u32)room; r[1] = 512; r[2] = 0;
        e = module_enter((u32)m->base + c->help, &m->private, r, 0, 0);
        if (!e && r[0]) text((const char *)r[0]);
        give_back(room);
        if (e || r[0]) return e;
    } else if (c->help) return text((const char *)m->base + c->help), (err)0;
    if (c->syntax) text((const char *)m->base + c->syntax);
    return 0;
}
/* The names of the commands that are about files, or the others */
static void columns(const char *name, u32 *at)
{
    if (*at == 5) { new_line(); *at = 0; }
    say_name(name, 15);
    ++*at;
}
static void lists(const char *t, u32 count, u32 first, int files)
{
    const char *s, *name;
    const struct command *c;
    module *m;
    u32 i, at = 0;
    for (i = 0; i < count; i++, t = after(t)) if ((i < first) == files) columns(t, &at);
    for (m = LOADED; m; m = m->next) {
        if (!m->commands || (m->next && m->next->base == m->base)) continue;
        for (s = (const char *)m->commands; (c = next_command(&s, &name)); )
            if (c->code && !(c->info & ONLY_CONFIG) && !(c->info & OF_FILES) == !files)
                columns(name, &at);
    }
    new_line();
}
static void module_line(module *m) { text(m->base[HELP] ? AT(m->base, HELP) : AT(m->base, TITLE)); }

static err help_on(const char *s, const char *t, u32 count, u32 first)
{
    const char *p, *name;
    const struct command *c;
    module *m;
    u32 i, found = 0, r[11];
    err e;
    if (is_word(s, "Commands") && ++found) {
        head("Commands");
        lists(t, count, first, 0);
    }
    if (is_word(s, "FileCommands") && ++found) {
        head("FileCommands");
        lists(t, count, first, 1);
    }
    if (is_word(s, "Modules") && ++found) {
        head("Modules");
        for (m = LOADED; m; m = m->next)
            if (!m->next || m->next->base != m->base) module_line(m);
    }
    if (is_word(s, "Syntax") && ++found) {
        head("Syntax");
        say_line("<name>  something to be given, such as the name of a file");
        say_line("[ ]     what may be left out");
        say_line("a|b     one of them");
        say_line("A command can be cut short with a dot, such as *Mod. for *Modules.");
    }
    for (i = 0; i < count; i++, t = after(t)) {
        char syntax[100];
        if (!is_word(s, t)) continue;
        head(t);
        k_syntax(t, syntax);
        say_line(syntax);
        found = 1;
    }
    for (m = LOADED; m; m = m->next) {
        if (m->next && m->next->base == m->base) continue;
        if (is_word(s, AT(m->base, TITLE))) {
            found = 1;
            head(AT(m->base, TITLE));
            say("Module is: ");
            module_line(m);
            if (m->commands && *(const char *)m->commands) {
                for (p = (const char *)m->commands; (c = next_command(&p, &name)); ) {
                    say("  ");
                    say_name(name, 0);
                    new_line();
                }
            }
        }
        if (!m->commands) continue;
        for (p = (const char *)m->commands; (c = next_command(&p, &name)); ) {
            if (!is_word(s, name)) continue;
            found = 1;
            if ((e = command_help(m, c, name))) return e;
        }
    }
    r[0] = (u32)s;
    r[1] = 9;                                   /* Service_Help */
    swi(OS_ServiceCall, r);
    if (!found && r[1]) say_line("No help found.");
    return 0;
}
/* t = the commands of the kernel, count of them; from first on they are not
 * about files. */
err k_help(const char *s, const char *t, u32 count, u32 first)
{
    static const char *const subjects[] = { "Commands", "FileCommands", "Modules", "Syntax" };
    char word[64];
    u32 n, i;
    err e = 0;
    s = skip(s);
    if (!length_of(s)) {
        say_line("*Help <subject> tells about a command or a module, or:");
        for (i = 0; i < 4; i++) { say("  *Help "); say_line(subjects[i]); }
        WORD(0x3A8) = i;                        /* arculator-test.sh looks there */
        return 0;
    }
    for (; !e && (n = length_of(s)); s = skip(s + n)) {
        for (i = 0; i < n && i < sizeof word - 1; i++) word[i] = s[i];
        word[i] = 0;
        e = help_on(word, t, count, first);
    }
    return e;
}
