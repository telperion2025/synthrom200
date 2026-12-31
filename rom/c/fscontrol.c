/* SPDX-License-Identifier: Apache-2.0
 * fscontrol.c - OS_FSControl: the current and temporary filing systems, file
 * types, closing everything, and copying, wiping and counting files.
 *
 * Written from the public RISC OS 2 descriptions only.  The calls that are
 * like a command are that command of ../commands.h.  Which filing system names
 * without one belong to is kept here: ADFS, RAM or that of a module, which
 * fsmodule.c calls.
 *
 * Called through ../kernel.h, once the prompt has started.
 */
#include "fs.h"
#include "hooks.h"

#define CSD        WORD(0x1F90)
#define LIBRARY    WORD(0x1FB0)
#define COMMAND    ((char *)0x7104)             /* R2_EXPAND of ../mksynthrom.c */
#define RUN        ((err)1)                     /* then: do what COMMAND says */
#define APP        0x8000u
/* C_CALLS of ../kernel.h */
#define file_command  (*(u32 (**)(const char *))0x03875A04)     /* 0: no such one */
#define other_command (*(u32 (**)(const char *))0x03875A08)
#define reset_handlers (*(void (**)(void))0x03875A0C)
extern const u32 adfs_module[];
err enter_user(u32 code, const char *line, const char *tail, char *work);   /* calls.S */

const struct short_error fs_bad_name_ = { 0xCC, "Bad name" },
    fs_exists_ = { 0xC4, "Already exists" },
    fs_no_system_ = { 0xF8, "Filing system not present" },
    fs_bad_reason_ = { 2, "Bad reason code" },
    fs_overflow_ = { 0x1E4, "Buffer overflow" },
    fs_no_memory_ = { 0x101, "No room in module area" };
ROM_ERROR(bad_control, 0x401, "Bad reason for OS_FSControl");     /* ArcFS looks for it */
ROM_ERROR(escape, 0x11, "Escape");
ROM_ERROR(itself, 0x1C1, "Can't copy into itself");
ROM_ERROR(not_running, 0x1C5, "Unable to start application");
ROM_ERROR(bad_system, 0xF9, "Bad filing system name");
ROM_ERROR(no_ram, 0x1C4, "There is no RAM disc");
ROM_ERROR(too_many, 0xFB, "Too many filing systems");
ROM_ERROR(bad_type, 0xFC, "Bad file type");
ROM_ERROR(disc_error, 0xC7, "Disc error");
ROM_ERROR(not_found, 0xD6, "File not found");

/* Filing systems of modules; the one that is selected, or 0 for ADFS and RAM;
 * the one to go back to, as which() has it, or 0; and the number of one that
 * was selected when its module went. */
fsystem *systems[MODULES] __attribute__((section(".kernel_bss")));
static fsystem *active __attribute__((section(".kernel_bss")));
static u32 back __attribute__((section(".kernel_bss")));
static u32 gone __attribute__((section(".kernel_bss")));

const struct file_type file_types[] = {
    { 0xFFF, "Text" }, { 0xFFE, "Command" }, { 0xFFD, "Data" }, { 0xFFC, "Utility" },
    { 0xFFB, "BASIC" }, { 0xFFA, "Module" }, { 0xFF9, "Sprite" }, { 0xFF8, "Absolute" },
    { 0xFF7, "BBC font" }, { 0xFF6, "Font" }, { 0xFF5, "PoScript" }, { 0xFF4, "Printout" },
    { 0xFF2, "Config" }, { 0xFED, "Palette" }, { 0xFEC, "Template" }, { 0xFEB, "Obey" },
    { 0xFEA, "Desktop" }, { 0xAFF, "DrawFile" }, { 0, "" } };

u32 fold(u32 c) { return c - 'a' < 26 ? c - 32 : c; }
/* The word at s, which ends before a space. */
u32 word_length(const char *s)
{
    u32 n;
    for (n = 0; (u8)s[n] > ' '; n++) ;
    return n;
}
const char *no_spaces(const char *s)
{
    while (*s == ' ') s++;
    return s;
}
/* Errors of SWIs are at ERROR, where the next one goes, too. */
err keep(oserror *to, err e)
{
    if (!e) return 0;
    to->number = e->number;
    mem_copy(to->text, e->text, str_len(e->text) + 1);
    return to;
}
static void say(const char *s) { os(OS_Write0, (u32)s, 0, 0, 0); }
static void say_number(u32 n)
{
    char text[11], *p = text + 10;
    *p = 0;
    do {
        u32 q = 0, i;                           /* n / 10, without a library */
        for (i = 32; i--; ) {
            u32 t = 10u << i;
            if (t >> i == 10 && n >= t) n -= t, q |= 1u << i;
        }
        *--p = '0' + n;
        n = q;
    } while (n);
    say(p);
}

/* ---- filing systems ---- */

static u32 on_ram(void) { return csd_group(); }
/* The number of the filing system of discs that a sector is on */
u32 disc_system(u32 sector)
{
    u32 g = fs_group(sector);
    return g > 1 ? created_number(g) : g ? RAMFS : ADFS;
}
/* and that of the open file i */
u32 file_system(u32 i)
{
    u32 on = WORD(RECORD(i) + 4);
    return on >> 29 == 6 ? created_number(2 + (FILE_UNIT(i) >> 3)) : disc_system(on);
}
fsystem *fs_active(void) { return active; }
u32 fs_number(void) { return active ? active->info & 0xFF : disc_system(k_csd()); }
/* Is that all of the name s, of n characters? */
static int is_name(const char *name, const char *s, u32 n)
{
    u32 i;
    for (i = 0; i < n; i++) if (fold((u8)name[i]) != fold((u8)s[i])) return 0;
    return (u8)name[n] <= ' ';
}
/* Where in systems it is; MODULES: nowhere */
static u32 place(const char *s, u32 n)
{
    u32 i;
    for (i = 0; i < MODULES; i++) if (systems[i] && is_name(systems[i]->name, s, n)) break;
    return i;
}
fsystem *fs_called(const char *s, u32 n)
{
    u32 i = place(s, n);
    if (i < MODULES) return systems[i];
    for (i = 0; i < DEVICES; i++)
        if (is_name(devices[i].name, s, n)) return (fsystem *)&devices[i];
    return 0;
}
/* The number of the filing system s, of n characters, or 0 */
u32 fs_number_of(const char *s, u32 n)
{
    fsystem *f = fs_called(s, n);
    u32 i;
    if (is_name("adfs", s, n)) return ADFS;
    if (is_name("ram", s, n)) return RAMFS;
    if ((i = created_called(s, n))) return created_number(i);
    return f ? f->info & 0xFF : 0;
}
/* The group with that number, or 0 */
static u32 created_numbered(u32 number)
{
    u32 g;
    for (g = 2; number && g < 10; g++) if (created_number(g) == number) return g;
    return 0;
}
static const char *name_of(u32 number)
{
    u32 i;
    if (number == ADFS) return "adfs";
    if (number == RAMFS) return "ram";
    if ((i = created_numbered(number))) return created_name(i);
    for (i = 0; i < DEVICES; i++)
        if (number == (devices[i].info & 0xFF)) return devices[i].name;
    for (i = 0; i < MODULES; i++)
        if (systems[i] && (systems[i]->info & 0xFF) == number) return systems[i]->name;
    return 0;
}
static int in_name(u32 c)
{
    return fold(c) - 'A' < 26 || c - '0' < 10 || c == '_' || c == '$';
}
/* The name of a filing system up to one of # : - or a control character ->
 * its length, 0 if it is not one.  control: only up to that */
static u32 system_name(const char *s, u32 control)
{
    u32 n;
    for (n = 0; in_name((u8)s[n]); n++) ;
    if ((u8)s[n] < ' ') return n;
    return !control && (s[n] == '#' || s[n] == ':' || s[n] == '-') ? n : 0;
}

enum { CREATED = 3 + MODULES };
/* The selected one: 1 for ADFS, 2 for RAM, then those of modules, and from
 * CREATED on those of created.c */
static u32 which(void)
{
    u32 i;
    if (!active) return (i = on_ram()) > 1 ? CREATED - 2 + i : 1 + i;
    for (i = 0; systems[i] != active; i++) ;
    return 3 + i;
}
/* Selects that one -> 0 if there is none.  Nothing to go back to any more. */
static u32 go(u32 to)
{
    if (to < 3 || to >= CREATED) return k_filing_system(to >= CREATED ? to - CREATED + 2 : to - 1);
    k_filing_system(on_ram());
    active = systems[to - 3];
    return 1;
}
/* The one with that number becomes the temporary filing system. */
static err use(u32 number)
{
    u32 was = which(), kept = back, i = number == RAMFS ? 2 : 1, asked = 0, g = created_numbered(number);
    if (g) i = CREATED - 2 + g;
    else if (number != ADFS && number != RAMFS) {
look:
        for (i = 0; i < MODULES; i++)
            if (systems[i] && (systems[i]->info & 0xFF) == number) break;
        if (i == MODULES && !asked) {           /* Service_StartUpFS */
            tell(0x12, 0, number, 0);
            asked = 1;
            goto look;
        }
        if (i == MODULES) return fs_no_system;
        i += 3;
    }
    if (!go(i)) return no_ram;
    back = kept ? kept : was;
    if (back == i) back = 0;
    return 0;
}
/* Another one of ADFS and RAM has been selected, or none. */
void fs_selected(void)
{
    active = 0;
    back = 0;
}
void fs_restore(void) { if (back) go(back); }
/* At a reset; after a soft one the modules are still there. */
void fs_reset(u32 soft)
{
    fs_selected();
    gone = 0;
    if (soft) return;
    mem_set(systems, 0, sizeof systems);
    systems[MODULES - 1] = (fsystem *)&desk_device;
    desk_directory = 0;
}

/* What comes before a name: "adfs:", "adfs#field:", "-adfs-" or
 * "-adfs#field-".  Returns its length, 0 if there is nothing; *name, *n = the
 * filing system and *special = the field or 0. */
u32 fs_prefix(const char *s, const char **name, u32 *n, const char **special)
{
    u32 i = *s == '-', end = i ? '-' : ':';
    *name = s + i;
    *special = 0;
    while (in_name((u8)s[i])) i++;
    *n = s + i - *name;
    if (s[i] == '#' && *n) {
        *special = s + ++i;
        while ((u8)s[i] > ' ' && s[i] != (char)end) i++;
    }
    return *n && s[i] == (char)end ? i + 1 : 0;
}
/* Lib: can be a filing system, or a path in Lib$Path. */
static int is_path(const char *s, u32 n)
{
    char name[48];
    u32 r[11] = { (u32)name, 0, ~0u, 0, 0 };
    if (n > 40) return 0;
    mem_copy(name, s, n);
    mem_copy(name + n, "$Path", 6);
    return !swi(OS_ReadVarVal, r);
}
/* A command *s with "adfs:", "-adfs-" or a module's name before it: moves *s
 * past that, unless what follows can only be the name of a file.  Returns what fs_after_command needs to select the filing system
 * from before again, or 0. */
u32 fs_for_command(const char **s, err *e)
{
    const char *name, *special;
    u32 n, was, kept = back, length = fs_prefix(*s, &name, &n, &special), number;
    const char *word = *s + length;
    u32 raised = RAISED;
    if (!length) return 0;
    while (in_name((u8)*word)) word++;
    if (word == *s + length || (u8)word[*word == '.'] > ' ') return 0;
    was = is_path(name, n);
    RAISED = raised;
    if (was) return 0;
    number = fs_number_of(name, n);
    if (!number) {
        char module[32];
        u32 r[11] = { 18, (u32)module };
        if (special) n = *s + length - 1 - special, name = special;     /* -Module#name- */
        if (n >= sizeof module) return 0;
        mem_copy(module, name, n);
        module[n] = 0;
        if (!swi(OS_Module, r)) *s += length;
        RAISED = raised;
        return 0;
    }
    if (is_device(fs_called(name, n))) return 0;
    was = fs_is_none() ? 0 : which();
    if ((*e = use(number))) return 0;
    *s += length;
    return 1u << 24 | which() << 16 | was << 8 | kept;
}
void fs_after_command(u32 state)
{
    u32 was = state >> 8 & 0xFF;
    if (!state || which() != (state >> 16 & 0xFF)) return;      /* it selected another one */
    if (was) go(was);
    else fs_none(), fs_selected();
    back = state & 0xFF;
}
static err temporary(swi_frame *f)
{
    const char *s = no_spaces((const char *)f->r1), *name, *special;
    u32 n, length = fs_prefix(s, &name, &n, &special), was = fs_number(), number;
    err e;
    if (!length || is_path(name, n)) {
        f->r2 = ~0u;
        f->r3 = 0;
        return 0;
    }
    number = fs_number_of(name, n);
    if ((e = number ? use(number) : fs_no_system)) return e;
    f->r1 = (u32)s + length;
    f->r2 = was;
    f->r3 = (u32)special;
    return 0;
}
/* 13: r1 = its number or name -> number, and r2 = 0 if there is none */
static err look_for(swi_frame *f)
{
    u32 number = f->r1, n;
    if (number >= 0x100) {
        const char *s = (const char *)number;
        if (!(n = system_name(s, f->r2))) return bad_system;
        number = fs_number_of(s, n);
        if (number) f->r1 = number;
        f->r2 = (u32)(number ? name_of(number) : 0);
    } else f->r2 = (u32)name_of(number);
    return 0;
}
static err select(u32 name)
{
    u32 n;
    err e;
    if (!name) {
        fs_none();
        fs_selected();
        return 0;
    }
    if (name >= 0x100) {
        const char *s = (const char *)name;
        if (!(n = system_name(s, 0))) return bad_system;
        name = fs_number_of(s, n);
        if (!name) return fs_no_system;
    }
    e = use(name);
    if (!e) back = 0;
    return e;
}
static err add_system(u32 base, u32 block, u32 private)
{
    const u32 *from = (const u32 *)(base + block);
    const char *name = (const char *)(base + from[0]);
    u32 n = system_name(name, 1), i, at = MODULES, r[11] = { 6, 0, 0, sizeof(fsystem) };
    fsystem *s;
    if (!n) return bad_system;
    if (is_name("adfs", name, n) || is_name("ram", name, n) || created_called(name, n)
        || is_name(desk_device.name, name, n)) return fs_exists;
    for (i = MODULES; i--; ) if (!systems[i]) at = i;
    i = place(name, n);
    if (i < MODULES) at = i;                    /* it comes in its place */
    if (at == MODULES) return too_many;
    s = systems[at];
    if (!s) {
        if (swi(OS_Module, r)) return fs_no_memory;
        s = (fsystem *)r[2];
        s->names = 0;
    }
    s->base = base;
    s->private = private;
    s->name = name;
    s->start = from[1] == ~0u ? ~0u : base + from[1];
    s->info = from[8];
    /* The information word is between the routines. */
    for (i = 0; i < ENTRIES; i++) {
        u32 entry = from[i < FUNC ? 2 + i : 3 + i];
        s->entry[i] = entry && entry != ~0u ? base + entry : 0;
    }
    systems[at] = s;
    if (gone == (s->info & 0xFF) && fs_is_none()) go(3 + at);
    gone = 0;
    return 0;
}
static err remove_system(u32 name)
{
    const char *s = (const char *)name;
    u32 n, i, r[11] = { 7 };
    if (name < 0x100 || !(n = system_name(s, 1))) return bad_system;
    i = place(s, n);
    if (i >= MODULES - 1) return 0;             /* never a reason not to end */
    fs_close_files(systems[i]);
    if (back == 3 + i) back = 0;
    if (active == systems[i]) {
        if (back) fs_restore();
        else {
            gone = active->info & 0xFF;
            fs_none();
            fs_selected();
        }
    }
    give_back(systems[i]->names);
    r[2] = (u32)systems[i];
    systems[i] = 0;
    swi(OS_Module, r);
    return 0;
}

/* The module of the selected one, whose commands for that work, or 0 */
u32 k_fs_base(void) { return active ? active->base : fs_is_none() ? 0 : (u32)adfs_module; }

/* ---- commands ---- */

/* The command called name with the words a and b, as if typed; c comes right
 * before a. */
static err command(const char *name, const char *c, const char *a, const char *b)
{
    char line[PATH * 2 + 24], *to = line;
    u32 n = str_len(name), raised = RAISED;
    mem_copy(to, name, n);
    to += n;
    *to++ = ' ';
    n = str_len(c);
    mem_copy(to, c, n);
    to += n;
    a = no_spaces(a);
    if ((n = word_length(a)) > PATH) return fs_bad_name;
    mem_copy(to, a, n);
    to += n;
    if (b) {
        *to++ = ' ';
        b = no_spaces(b);
        if ((n = word_length(b)) > PATH) return fs_bad_name;
        mem_copy(to, b, n);
        to += n;
    }
    *to = 0;
    if (!file_command(line)) return fs_no_system;
    return RAISED == raised ? 0 : DONE;
}
/* 0 and 1: r1 = directory or nothing; the filing system goes with it. */
err fs_set_directory(const char *s, u32 library)
{
    const char *name, *special;
    u32 n, r[3], was = which(), kept = back, length;
    char path[PATH + 5];
    err e = 0;
    s = no_spaces(s);
    if (library) {
        if (!word_length(s) && !active) {
            k_name("$.Library", path);
            s = k_resolve(path, r) ? "$.Library" : "$";
        }
        return command("Lib", "", s, 0);
    }
    length = fs_prefix(s, &name, &n, &special);
    if (length && (n = fs_number_of(name, n))) {
        e = use(n);
        if (e) return e;
        /* "adfs:" is where it was */
        if (active) e = s[length] ? fs_func_name(active, 0, s, 0) : 0;
        else if ((u8)s[length] > ' ') e = command("Dir", "", s + length, 0);
        if (e) {
            go(was);
            back = kept;
        }
    } else if (active) e = fs_func_name(active, 0, s, 0);
    else e = command("Dir", "", s, 0);
    if (!e) back = 0;
    return e;
}
/* 10 */
static err option(u32 number, u32 value)
{
    char line[8] = "Opt n,v";
    u32 raised = RAISED;
    if (active && number != 1) {
        err e = fs_func(active, 7, number, value);
        if (e || number) return e;
    }
    if ((number > 1 && number != 4) || value > 9) return fs_bad_reason;
    line[4] = '0' + number;
    line[6] = '0' + (number ? value : 0);
    other_command(line);
    return RAISED == raised ? 0 : DONE;
}
/* 4: "/name words" is left in COMMAND. */
static err run(const char *s)
{
    u32 n;
    s = no_spaces(s);
    if (!word_length(s)) return fs_bad_name;
    for (n = 0; (u8)s[n] >= ' ' && n < 255; n++) ;
    mem_copy(COMMAND + 1, s, n);
    COMMAND[0] = '/';
    COMMAND[n + 1] = 0;
    return RUN;
}
/* 15: what the start of the ROM does with *Opt 4 */
static err boot(void)
{
    u32 what;
    if (active) return fs_func(active, 10, 0, 0);
    what = disc_option(k_csd() >> 29);
    if (what == 2) return run("$.!Boot");
    return what ? command(what == 1 ? "Load" : "Exec", "", "$.!Boot", 0) : 0;
}

/* ---- applications ---- */

/* 2: may another application start?  Then the environment is made ready:
 * tail = its parameters, name = the command. */
static err start_application(const char *tail, u32 object, const char *name)
{
    char line[256];
    u8 time[5];
    u32 n = 0, i, r[11] = { 256, (u32)tail, object };
    swi(0x33, r);                               /* UpCall_NewApplication */
    if (!r[0]) return not_running;
    r[1] = 0x2A;                                /* Service_NewApplication */
    r[2] = object;
    swi(OS_ServiceCall, r);
    if (!r[1]) return not_running;
    reset_handlers();
    for (i = 0; i < 2; i++) {
        const char *s = no_spaces(i ? tail : name);
        if (i && n < 255) line[n++] = ' ';
        for (; (u8)*s >= ' ' && n < 255; s++) line[n++] = *s;
    }
    line[n] = 0;
    mem_set(time, 3, 1);                        /* the clock, in centiseconds */
    os(OS_Word, 14, (u32)time, 0, 0);
    os(0x48, (u32)line, (u32)time, 0, 0);       /* OS_WriteEnv */
    fs_restore();
    return 0;
}

/* ---- file types ---- */

static void type_variable(char *to, u32 type)
{
    static const char hex[] = "0123456789ABCDEF";
    mem_copy(to, "File$Type_XXX", 14);
    to[10] = hex[type >> 8 & 15];
    to[11] = hex[type >> 4 & 15];
    to[12] = hex[type & 15];
}
/* 18: r2 = type -> r2, r3 = its name, with spaces after it */
static void type_name(swi_frame *f)
{
    char variable[16], text[256];
    const struct file_type *t;
    u32 type = f->r2 & 0xFFF, r[11] = { 0, 0x42, type };
    swi(OS_ServiceCall, r);                     /* Service_LookupFileType */
    if (!r[1]) {
        f->r2 = r[2];
        f->r3 = r[3];
        return;
    }
    type_variable(variable, type);
    r[0] = (u32)variable;
    r[1] = (u32)text;
    r[2] = sizeof text;
    r[3] = 0;
    r[4] = 3;
    if (!swi(OS_ReadVarVal, r)) {
        if (r[2] < 8) mem_set(text + r[2], ' ', 8 - r[2]);
    } else {
        mem_set(text, ' ', 8);
        for (t = file_types; t->type && t->type != type; t++) ;
        if (t->type) mem_copy(text, t->name, str_len(t->name));
        else {
            text[0] = '&';
            mem_copy(text + 1, variable + 10, 3);
        }
    }
    mem_copy(&f->r2, text, 4);
    mem_copy(&f->r3, text + 4, 4);
}
/* 31: the name or number at s -> *type */
static err type_number(const char *s, u32 *type)
{
    const struct file_type *t;
    char value[256], pattern[] = "File$Type_*";
    u32 n, i, r[11];
    s = no_spaces(s);
    for (n = 0; (u8)s[n] >= ' '; n++) ;
    while (n && s[n - 1] == ' ') n--;
    if (!n) return bad_type;
    r[3] = 0;
    for (;;) {
        r[0] = (u32)pattern;
        r[1] = (u32)value;
        r[2] = sizeof value - 1;
        r[4] = 3;
        if (swi(OS_ReadVarVal, r)) break;
        value[r[2]] = 0;
        for (i = 0; i < n && fold((u8)value[i]) == fold((u8)s[i]); i++) ;
        if (i == n && !*no_spaces(value + n)) {
            r[0] = 16;
            r[1] = r[3] + 10;                   /* the name of the variable */
            if (swi(OS_ReadUnsigned, r)) return bad_type;
            *type = r[2] & 0xFFF;
            return 0;
        }
    }
    for (t = file_types; t->type; t++)
        if (str_len(t->name) == n) {
            for (i = 0; i < n && fold((u8)t->name[i]) == fold((u8)s[i]); i++) ;
            if (i < n) continue;
            *type = t->type;
            return 0;
        }
    r[0] = 16;
    r[1] = (u32)s;
    if (swi(OS_ReadUnsigned, r) || r[1] != (u32)s + n || r[2] > 0xFFF) return bad_type;
    *type = r[2];
    return 0;
}

/* ---- open files ---- */

/* 21: r1 = handle -> r1, r2 = that of the filing system, and which one */
static void inner_handle(swi_frame *f)
{
    u32 i = f->r1 - 1;
    if (i >= SLOTS || !SLOT(i, 0)) {
        f->r1 = f->r2 = 0;
        return;
    }
    if (SLOT(i, 1) == IN_MODULE) {
        f->r1 = WORD(RECORD(i) + 8);            /* inner and s of its stream */
        f->r2 = ((fsystem *)WORD(RECORD(i) + 4))->info;
        return;
    }
    f->r1 = RECORD(i);
    f->r2 = SLOTS << 8 | file_system(i);
}
/* 22: all that can be closed -> the first error */
static err close_all(void)
{
    oserror kept;
    u32 i, r[11];
    err e, first = 0;
    for (i = 0; i < SLOTS; i++) {
        if (!SLOT(i, 0)) continue;
        r[0] = 0;
        r[1] = i + 1;
        if ((e = swi(OS_Find, r)) && !first) {
            first = keep(&kept, e);
        }
    }
    return keep(ERROR, first);
}
/* 23 */
static err shut_down(void)
{
    err e = close_all();
    u32 i;
    for (i = 0; i < MODULES; i++) if (systems[i]) fs_func(systems[i], 16, 0, 0);
    fs_restore();
    disc_reset();
    CSD = fs_group(CSD) ? CSD : 0;
    LIBRARY = fs_group(LIBRARY) ? LIBRARY : 0;
    return e;
}

/* ---- *Copy, *Wipe and *Count ---- */

enum { LEAF = 100 };
typedef struct { u32 load, exec, length, access, type; char name[LEAF]; } entry;
typedef struct {
    u32 what, mask, files, bytes;
    u32 from_length, to_length;                 /* of the directories in from and to */
    u32 all;                                    /* to: the leaf is that of the source */
    unsigned long long start, end, now;
    char *buffer;
    u32 size, got, app;                         /* got: from the module area */
    char from[PATH + 1], to[PATH + 1];
    oserror error;
} job;

/* As the load address of a file without a type, and the exec address */
u32 fs_time(u32 *exec)
{
    u8 now[5] = { 3 };
    os(OS_Word, 14, (u32)now, 0, 0);
    *exec = now[0] | now[1] << 8 | now[2] << 16 | (u32)now[3] << 24;
    return 0xFFF00000 | now[4];
}
static err check_escape(void)
{
    u32 r[11];
    swi(OS_ReadEscapeState, r);
    if (!(r[10] & CARRY)) return 0;
    os(OS_Byte, 126, 0, 0, 0);
    return escape;
}
/* OS_File: r[0] = why, and r[1] is path */
static err file(u32 why, const char *path, u32 *r)
{
    r[0] = why;
    r[1] = (u32)path;
    return swi(OS_File, r);
}
static err set_access(const char *path, u32 access)
{
    u32 r[11];
    r[5] = access;
    return file(4, path, r);
}
static int same(const char *a, const char *b, int into)
{
    return fs_of(a) || fs_of(b) ? fs_same(a, b, into) : disc_same(a, b, into);
}
/* path, of n characters, and the name after it */
static err join(char *path, u32 n, const char *name)
{
    u32 m = str_len(name);
    if (n + m >= PATH) return fs_bad_name;
    mem_copy(path + n, name, m + 1);
    return 0;
}
static int stamped(u32 load) { return load >> 20 == 0xFFF; }
static unsigned long long stamp(u32 load, u32 exec)
{
    return (unsigned long long)(load & 0xFF) << 32 | exec;
}
/* Waits for one of keys and writes the word it stands for -> *which */
static err answer(const char *keys, const char *const *words, u32 *which)
{
    u32 r[11], i;
    err e;
    for (;;) {
        if ((e = swi(0x59, r))) return e;       /* OS_Confirm */
        if (r[10] & CARRY) {
            os(OS_Byte, 126, 0, 0, 0);
            os(OS_NewLine, 0, 0, 0, 0);
            return escape;
        }
        for (i = 0; keys[i]; i++)
            if (r[0] == (u8)keys[i]) {
                say(words[i]);
                os(OS_NewLine, 0, 0, 0, 0);
                *which = i;
                return 0;
            }
    }
}
/* Asks for each object: *which = 0: yes, 1: no, 2: yes and do not ask again,
 * 3: no more here */
static err ask(job *j, const entry *e, u32 *which)
{
    static const char *const words[] = { "Yes", "No", "Quiet", "Abandon" };
    static const char *const verbs[] = { "Copy ", "Delete ", "Count " };
    say(verbs[j->what - COPY]);
    say(e->type == DIRECTORY ? "directory " : "file ");
    say(j->from);
    if (j->what == COPY) {
        say(" as ");
        say(j->to);
    }
    say(" (Yes/No/Quiet/Abandon) ? ");
    return answer("ynqa", words, which);
}
static err overwrite(job *j, u32 access, u32 *no)
{
    static const char *const words[] = { "Yes", "No" };
    say("File ");
    say(j->to);
    say(" already exists");
    if (access & LOCKED) say(" and is locked");
    say(". Overwrite (Y/N) ? ");
    return answer("yn", words, no);
}
static err media(job *j, const char *which)
{
    u32 r[11];
    err e;
    if (!(j->mask & MEDIA)) return 0;
    say("Insert the ");
    say(which);
    say(" disc and press a key");
    e = swi(0x59, r);
    os(OS_NewLine, 0, 0, 0, 0);
    if (!e && r[10] & CARRY) {
        os(OS_Byte, 126, 0, 0, 0);
        e = escape;
    }
    return e;
}

/* For *Backup */
err take_application(const char *name) { return start_application("", 0, name); }

/* Memory for n bytes, or for a part of them at a time. */
static err get_buffer(job *j, u32 n)
{
    u32 size, r[11];
    err e;
    if (j->size) return 0;                      /* that of the caller */
    n = (n + 1023) & ~1023u;
    if (!n) n = 1024;
    for (size = n; size >= 1024; size = (size >> 1) & ~1023u)
        if ((j->got = (u32)get_room(size))) break;
    j->buffer = (char *)j->got;
    j->size = j->got ? size : 0;
    if (j->size < n && j->mask & USE_APP) {     /* the caller's memory, then */
        give_back((void *)j->got);
        j->got = 0;
        if ((e = start_application("", 0, "Copy"))) return e;
        swi(OS_GetEnv, r);
        j->app = 1;
        j->buffer = (char *)APP;
        j->size = r[1] - APP;
    }
    return j->size ? 0 : fs_no_memory;
}
static void free_buffer(job *j)
{
    if (!j->got) return;
    give_back((void *)j->got);
    j->got = j->size = 0;
}

static err close_file(u32 handle)
{
    u32 r[11] = { 0, handle };
    return swi(OS_Find, r);
}
/* A file that is longer than the memory for it */
static err copy_parts(job *j, const entry *e, u32 *r)
{
    u32 in, out, left = e->length, n;
    err bad;
    r[2] = e->load;
    r[3] = e->exec;
    r[4] = 0;
    r[5] = e->length;
    if ((bad = file(7, j->to, r))) return bad;
    r[0] = 0x43;
    r[1] = (u32)j->from;
    if ((bad = swi(OS_Find, r))) return bad;
    if (!(in = r[0])) return disc_error;
    r[0] = 0xC3;
    r[1] = (u32)j->to;
    bad = swi(OS_Find, r);
    out = bad ? 0 : r[0];
    if (!bad && !out) bad = disc_error;
    while (!bad && left) {
        n = left < j->size ? left : j->size;
        r[0] = 4;
        r[1] = in;
        r[2] = (u32)j->buffer;
        r[3] = n;
        if ((bad = swi(OS_GBPB, r))) break;
        r[0] = 2;
        r[1] = out;
        r[2] = (u32)j->buffer;
        r[3] = n;
        if ((bad = swi(OS_GBPB, r))) break;
        left -= n;
        bad = check_escape();
    }
    if (bad) bad = keep(&j->error, bad);
    close_file(in);
    if (out) {
        err late = close_file(out);
        if (!bad) bad = late;
    }
    return bad;
}
/* The file from, which e is about, becomes to. */
static err copy_file(job *j, const entry *e, u32 *skip)
{
    u32 r[11], old, access = 0;
    entry new = *e;
    err bad;
    if ((bad = media(j, "destination")) || (bad = file(17, j->to, r))) return bad;
    old = r[0];
    if (old == DIRECTORY) return fs_exists;
    if (old) {
        access = r[5];
        if (j->mask & NEWER && stamped(r[2]) && stamped(e->load)
            && stamp(e->load, e->exec) <= stamp(r[2], r[3])) {
            *skip = 1;
            return 0;
        }
        if (same(j->from, j->to, 0)) return itself;      /* it would be lost */
        if (!(j->mask & (FORCE | SILENT))) {
            if ((bad = overwrite(j, access, skip)) || *skip) return bad;
        } else if (!(j->mask & FORCE)) return fs_exists;
        if ((access & (LOCKED | READ_WRITE)) != READ_WRITE
            && (bad = set_access(j->to, READ_WRITE))) return bad;
    }
    if (j->mask & STAMP && stamped(e->load)) {
        new.load = (e->load & ~0xFFu) | (u32)(j->now >> 32);
        new.exec = (u32)j->now;
    }
    if ((bad = media(j, "source")) || (bad = get_buffer(j, e->length))) return bad;
    if (e->length <= j->size) {
        r[2] = (u32)j->buffer;
        r[3] = 0;
        bad = file(16, j->from, r);
        if (!bad) bad = media(j, "destination");
        if (!bad) {
            r[2] = new.load;
            r[3] = new.exec;
            r[4] = (u32)j->buffer;
            r[5] = r[4] + e->length;
            bad = file(0, j->to, r);
        }
    } else {
        bad = copy_parts(j, &new, r);
        if (bad) {                              /* half of it is of no use */
            bad = keep(&j->error, bad);
            file(6, j->to, r);
        } else {
            r[2] = new.load;
            r[3] = new.exec;
            r[5] = READ_WRITE;
            bad = file(1, j->to, r);
        }
    }
    if (bad) {
        bad = keep(&j->error, bad);
        free_buffer(j);
        return bad;
    }
    free_buffer(j);
    if (j->mask & NO_ACCESS) return old && access != READ_WRITE ? set_access(j->to, access) : 0;
    return set_access(j->to, e->access);
}
static err delete(job *j, const entry *e)
{
    u32 r[11];
    err bad;
    if (j->mask & FORCE && e->access & LOCKED
        && (bad = set_access(j->from, e->type == DIRECTORY ? 0 : READ_WRITE))) return bad;
    bad = file(6, j->from, r);
    /* A directory where something has been kept stays, too. */
    return bad && e->type == DIRECTORY && bad->number == 0xB4 ? 0 : bad;
}

static err walk(job *j, const char *pattern, u32 confirm);

static err visit_directory(job *j, const entry *e, u32 confirm)
{
    u32 from = j->from_length, to = j->to_length, all = j->all, r[11];
    err bad = 0;
    if (e->access & LOCKED && !(j->mask & FORCE)
        && (j->what == WIPE || (j->what == COPY && j->mask & MOVE))) {
        r[0] = 0;
        return file(6, j->from, r);             /* before it is empty: "Locked" */
    }
    if (j->what == COPY) {
        u32 old;
        if ((bad = file(17, j->to, r))) return bad;
        if ((old = r[0]) == FILE) return fs_exists;
        if (!old) {
            r[4] = 0;
            if ((bad = file(8, j->to, r))) return bad;
        }
        if (same(j->from, j->to, 1)) {
            if (!old) file(6, j->to, r);
            return itself;
        }
    }
    j->from_length = str_len(j->from);
    if ((bad = join(j->from, j->from_length++, "."))) return bad;
    if (j->what == COPY) {
        j->to_length = str_len(j->to);
        if ((bad = join(j->to, j->to_length++, "."))) return bad;
        j->all = 1;
    }
    bad = walk(j, "*", confirm);
    j->from[j->from_length - 1] = 0;
    j->from_length = from;
    if (j->what == COPY) {
        j->to[j->to_length - 1] = 0;
        j->to_length = to;
        j->all = all;
        if (!bad && e->access & LOCKED && !(j->mask & NO_ACCESS)) bad = set_access(j->to, LOCKED);
    }
    if (!bad && e->name[0] && (j->what == WIPE || (j->what == COPY && j->mask & MOVE)))
        bad = delete(j, e);
    return bad;
}
static err visit_file(job *j, const entry *e)
{
    u32 skip = 0;
    err bad = 0;
    if (j->what == COPY) bad = copy_file(j, e, &skip);
    if (bad || skip) return bad;
    if (j->mask & VERBOSE) {
        static const char *const done[] = { "", " deleted, ", " counted, " };
        say("File ");
        say(j->from);
        if (j->what == COPY) {
            say(" copied as ");
            say(j->to);
            say(", ");
        } else say(done[j->what - COPY]);
        say_number(e->length);
        say(e->length == 1 ? " byte\r\n" : " bytes\r\n");
    }
    if (j->what == WIPE || (j->what == COPY && j->mask & MOVE)) bad = delete(j, e);
    if (!bad) {
        j->files++;
        j->bytes += e->length;
    }
    return bad;
}
/* Everything in the directory from that is like the pattern.  The names are in
 * order, and files can come and go meanwhile: what comes next is what has a
 * later name than the last one.  In the directory of a module they may be in
 * any order, but what follows an object takes its place when that goes, and it
 * can come again when a new one is before it. */
static err walk(job *j, const char *pattern, u32 confirm)
{
    char last[LEAF];
    entry e;
    u32 r[11], next = 0, i, n = j->from_length, which, any, at;
    err bad;
    last[0] = 0;
    for (;;) {
        if ((bad = check_escape())) return bad;
        if (n && j->from[n - 1] == '.') j->from[n - 1] = 0;
        else j->from[n] = 0;
        any = !!fs_of(n ? j->from : "@");
        r[0] = 10;
        r[1] = (u32)(n ? j->from : "@");
        r[2] = (u32)&e;
        r[3] = 1;
        r[4] = next;
        r[5] = sizeof e;
        r[6] = (u32)pattern;
        bad = swi(OS_GBPB, r);
        if (n && !j->from[n - 1]) j->from[n - 1] = '.';
        if (bad) return bad;
        at = next;
        next = r[4];
        if (!r[3]) {
            if (next == ~0u) return 0;
            continue;
        }
        for (i = 0; e.name[i] && fold((u8)e.name[i]) == fold((u8)last[i]); i++) ;
        if (any ? e.name[i] || last[i] : fold((u8)e.name[i]) > fold((u8)last[i])) {
            mem_copy(last, e.name, sizeof last);
            if ((bad = join(j->from, n, e.name))) return bad;
            if (j->all && (bad = join(j->to, j->to_length, e.name))) return bad;
            which = 0;
            if (e.type == DIRECTORY) {
                if (!(j->mask & RECURSE)) which = 1;
            } else if ((j->what == COPY && j->mask & STRUCTURE)
                       || (j->mask & TIMES && stamped(e.load)
                           && (stamp(e.load, e.exec) < j->start || stamp(e.load, e.exec) > j->end)))
                which = 1;
            if (!which && confirm) {
                if ((bad = ask(j, &e, &which))) return bad;
                if (which == 3) return 0;
                if (which == 2) which = confirm = 0;
            }
            if (!which) {
                bad = e.type == DIRECTORY ? visit_directory(j, &e, confirm) : visit_file(j, &e);
                if (bad) return bad;
                if (!any) {
                    if (next && next != ~0u) next--;
                } else if (j->what == WIPE || (j->what == COPY && j->mask & MOVE)) {
                    if ((bad = file(17, j->from, r))) return bad;
                    if (!r[0]) next = at;
                }
            }
        }
        if (next == ~0u) return 0;
    }
}

/* s, up to a space -> to, and where its leaf starts */
static err take(char *to, const char *s, u32 *leaf)
{
    u32 n, i;
    s = no_spaces(s);
    n = word_length(s);
    if (!n || n >= PATH) return fs_bad_name;
    mem_copy(to, s, n);
    to[n] = 0;
    for (i = n; i && to[i - 1] != '.' && to[i - 1] != ':'; i--) ;
    *leaf = i;
    return i == n && to[n - 1] == '.' ? fs_bad_name : 0;
}
static err tree(swi_frame *f)
{
    static const char *const did[] = { " copied", " deleted", " counted" };
    job j;
    char pattern[PATH + 1], *leaf;
    u32 r[11];
    err e;
    mem_set(&j, 0, (char *)j.from - (char *)&j);
    j.what = f->r0;
    j.mask = f->r3;
    if (j.mask & SILENT) j.mask &= ~(CONFIRM | VERBOSE | MEDIA);
    if (j.mask & TIMES) {
        j.start = stamp(f->r5, f->r4);
        j.end = stamp(f->r7, f->r6);
    }
    j.now = fs_time(r);
    j.now = (j.now & 0xFF) << 32 | *r;
    if ((e = take(j.from, (const char *)f->r1, &j.from_length))) return e;
    leaf = j.from + j.from_length;
    mem_copy(pattern, leaf, str_len(leaf) + 1);
    if (j.what == COPY) {
        if ((e = take(j.to, (const char *)f->r2, &j.to_length))) return e;
        leaf = j.to + j.to_length;
        if (leaf[0] == '*' && !leaf[1]) j.all = 1;
        else for (; *leaf; leaf++) if (*leaf == '*' || *leaf == '#') return fs_bad_name;
        if (j.mask & USER_BUFFER && f->r8) {
            j.buffer = (char *)WORD(f->r8);
            j.size = WORD(f->r8 + 4);
        }
    }
    if (!pattern[1] && (*pattern == '$' || *pattern == '@' || *pattern == '%' || *pattern == '&'
                        || *pattern == '^')) {
        /* All that is in a directory without a name */
        entry top;
        mem_set(&top, 0, sizeof top);
        top.type = DIRECTORY;
        if (j.what != COPY || j.all) {
            j.from_length = str_len(j.from);
            e = join(j.from, j.from_length++, ".");
            if (!e) e = walk(&j, "*", j.mask & CONFIRM);
        } else e = visit_directory(&j, &top, j.mask & CONFIRM);
    } else if (!word_length(pattern)) e = fs_bad_name;
    else {
        for (leaf = pattern; *leaf && *leaf != '*' && *leaf != '#'; leaf++) ;
        if (!*leaf && !(e = file(17, j.from, r)) && !r[0]) {
            e = not_found;
        }
        if (!e) e = walk(&j, pattern, j.mask & CONFIRM);
    }
    if (!e && j.mask & (j.what == COUNT ? TOTAL : VERBOSE | TOTAL)) {
        say_number(j.files);
        say(j.files == 1 ? " file" : " files");
        say(did[j.what - COPY]);
        say(", total ");
        say_number(j.bytes);
        say(j.bytes == 1 ? " byte\r\n" : " bytes\r\n");
    }
    if (j.what == COUNT && !e) {
        f->r2 = j.bytes;
        f->r3 = j.files;
    }
    if (j.app) {                                /* there is nothing to go back to */
        r[0] = r[1] = r[2] = 0;
        if (!e) swi(OS_Exit, r);
        f->number &= ~0x20000u;                 /* an error ends the program */
    }
    return keep(ERROR, e);                     /* its text may be in j */
}

/* The same for a command */
err fs_tree(u32 what, const char *from, const char *to, u32 mask)
{
    swi_frame f;
    mem_set(&f, 0, sizeof f);
    f.r0 = what;
    f.r1 = (u32)from;
    f.r2 = (u32)to;
    f.r3 = mask;
    return tree(&f);
}

/* ---- transient programs ---- */

/* Runs a file of type &FFC: line = its whole name and the parameters.  It is
 * loaded into the module area, runs in user mode with 1K for itself and its
 * stack, and returns to where the command came from. */
err k_transient(const char *line)
{
    enum { WORK = 1024 };
    u32 r[11] = { 17, (u32)line }, raised = RAISED, size, n = str_len(line) + 1;
    char *block, *text;
    err e = swi(OS_File, r);
    if (e) return e;
    if (r[0] != 1) return not_found;
    size = (r[4] + 3) & ~3u;
    r[0] = 6;
    r[3] = size + WORK + n;
    if ((e = swi(OS_Module, r))) return e;
    block = (char *)r[2];
    text = block + size + WORK;
    mem_copy(text, line, n);
    r[0] = 16;
    r[1] = (u32)line;
    r[2] = (u32)block;
    r[3] = 0;
    if (size) e = swi(OS_File, r);
    if (size && !e) {
        const char *tail = text;
        while ((u8)*tail > ' ') tail++;
        e = enter_user((u32)block, text, no_spaces(tail), block + size);
        if (e) e = keep(ERROR, e);              /* it can be in the block */
    }
    r[0] = 7;
    r[2] = (u32)block;
    swi(OS_Module, r);
    RAISED = raised;
    return e;
}

/* ---- the call ---- */

err k_fscontrol(swi_frame *f)
{
    const char *a = (const char *)f->r1, *b = (const char *)f->r2;
    u32 n;
    err e = 0;
    if (f->r0 < 2 || (f->r0 >= 5 && f->r0 <= 9)) {
        e = k_expanded(f);
        if (e) {
            if (e == DONE) return 0;
            RAISED = f->r11;
            return e;
        }
    }
    switch (f->r0) {
    case 0: case 1:
        e = fs_set_directory(a, f->r0);
        break;
    case 2: e = start_application(a, f->r2, (const char *)f->r3); break;
    case 4: e = run(a); break;
    case 5: e = command("Cat", "", a, 0); break;
    case 6: e = command("Ex", "", a, 0); break;
    case 7: case 8:
        a = no_spaces(a);
        if (active) e = fs_func_name(active, f->r0 - 3, a, 0);
        else e = command(f->r0 == 7 ? "Cat" : "Ex", word_length(a) ? "%." : "%", a, 0);
        break;
    case 9: case 24: case 25: case 32:
        if (!word_length(no_spaces(a)) || (f->r0 == 25 && !word_length(no_spaces(b)))) e = fs_bad_name;
        else if (f->r0 == 24) e = command("Access", "", a, b);
        else if (f->r0 == 25) e = command("Rename", "", a, b);
        else e = command(f->r0 == 9 ? "Info" : "FileInfo", "", a, 0);
        break;
    case 10: e = option(f->r1, f->r2); break;
    case 11: e = temporary(f); break;
    case 12: e = add_system(f->r1, f->r2, f->r3); break;
    case 13: e = look_for(f); break;
    case 14: e = select(f->r1); break;
    case 15: e = boot(); break;
    case 16: e = remove_system(f->r1); break;
    case 17:                                    /* its commands are found anyway */
        if (f->r1 < 0x100 || !(n = system_name(a, 0))) e = bad_system;
        else if (!fs_number_of(a, n)) e = fs_no_system;
        break;
    case 18: type_name(f); break;
    case 19: fs_restore(); break;
    case 20:
        f->r1 = k_fs_base();
        f->r2 = active ? active->private : (u32)&back;
        break;
    case 21: inner_handle(f); break;
    case 22: e = close_all(); break;
    case 23: e = shut_down(); break;
    case 26: case 27: case 28:
        e = tree(f);
        break;
    case 31: e = type_number(a, &f->r2); break;
    case 33: {
        const char *name = name_of(f->r1);
        n = name ? word_length(name) : 0;
        if (!f->r3 || n >= f->r3) { e = fs_overflow; break; }
        mem_copy((char *)f->r2, name, n);
        ((char *)f->r2)[n] = 0;
        break;
    }
    default: e = bad_control;
    }
    if (e == DONE) return 0;
    RAISED = f->r11;                            /* the others do not matter */
    return e;
}
