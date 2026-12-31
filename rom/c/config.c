/* SPDX-License-Identifier: Apache-2.0
 * config.c - what the battery-backed memory says: *Configure, *Status, and
 * what is started after a reset.
 *
 * Written from the public RISC OS 2 descriptions only.  ../clock.h copies the
 * memory of the clock chip to CMOS when the prompt starts; OS_Byte 162 changes
 * both.
 */
#include "kernel.h"
#include "command.h"
#include "hooks.h"
#include "podule.h"

#define CMOS    ((u8 *)0xD00)                   /* CMOS_RAM of ../bytes.h */
#define CSD     WORD(0x1F90)                    /* the current directory */
#define HELD    BYTE(0x16E2)                    /* key that repeats: ../irq.h */
#define RESET   BYTE(0x018007E7)                 /* 0: it was a soft one */
#define KIND    WORD(0x01807F1C)                 /* the same, before that is set */
#define PRINTER ((u8 *)0x018007DF)              /* OS_Byte 245 and 246, */
#define NO_IGNORE BYTE(0x018007A0)              /* and 182, bit 7 */
#define KEYS    BYTE(0x168C)                    /* bit 1: Caps Lock is on */
#define SHIFT_CAPS 16                           /* and with it Shift gives small letters */

enum { SIZE = 240, YEAR = 128 };                /* bytes; two for the year */
enum { FLAGS = 15, ALL = 2 };                   /* a byte; its bit: Ignore without a number */

/* What an option takes: nothing, and then it is value; a number up to most;
 * one or kilobytes, in units of value K, 0: pages; or what its name says. */
enum { FLAG, NUMBER, MEMORY, NAMED };
static const struct option { char name[13]; u8 kind, at, shift, bits, value, most; } options[] = {
    { "ADFSbuffers", NUMBER, 137, 0, 8, 0, 255 },
    { "ADFSDirCache", MEMORY, 196, 0, 8, 1, 255 },
    { "Baud", NUMBER, 15, 2, 3, 0, 8 },         /* kept without the 1 */
    { "Boot", FLAG, 16, 4, 1, 1, 0 },
    { "Caps", FLAG, 11, 3, 3, 4, 0 },
    { "Country", NAMED, 186, 0, 8, 0, 255 },
    { "Data", NUMBER, 16, 5, 3, 0, 7 },
    { "Delay", NUMBER, 12, 0, 8, 0, 255 },
    { "Dir", FLAG, 11, 6, 1, 0, 0 },
    { "Drive", NUMBER, 11, 0, 3, 0, 7 },
    { "DumpFormat", NUMBER, 132, 0, 4, 0, 15 },
    { "FileSystem", NAMED, 5, 0, 8, 0, 255 },
    { "Floppies", NUMBER, 135, 0, 3, 0, 7 },    /* the drives on the icon bar */
    { "FontMax", MEMORY, 197, 0, 8, 4, 255 },
    { "FontMax1", NUMBER, 198, 0, 8, 0, 255 },
    { "FontMax2", NUMBER, 199, 0, 8, 0, 255 },
    { "FontMax3", NUMBER, 200, 0, 8, 0, 255 },
    { "FontMax4", NUMBER, 201, 0, 8, 0, 255 },
    { "FontMax5", NUMBER, 202, 0, 8, 0, 255 },
    { "FontSize", MEMORY, 134, 0, 8, 4, 255 },  /* the font cache */
    { "HardDiscs", NUMBER, 135, 3, 3, 0, 2 },   /* 0: those that are there */
    { "Ignore", NUMBER, 14, 0, 8, 0, 255 },     /* not printed */
    { "Language", NUMBER, 185, 0, 8, 0, 255 },
    { "Loud", FLAG, 16, 1, 1, 1, 0 },
    { "Mode", NAMED, 10, 0, 4, 0, 31 },         /* its bit 4 is bit 1 of byte 133 */
    { "MonitorType", NUMBER, 133, 2, 2, 0, 3 }, /* for the next change of mode */
    { "MouseStep", NAMED, 191, 0, 8, 2, 127 },
    { "NoBoot", FLAG, 16, 4, 1, 0, 0 },
    { "NoCaps", FLAG, 11, 3, 3, 2, 0 },
    { "NoDir", FLAG, 11, 6, 1, 1, 0 },
    { "NoScroll", FLAG, 16, 3, 1, 1, 0 },
    { "Print", NUMBER, 15, 5, 3, 0, 7 },        /* the kind of printer */
    { "Quiet", FLAG, 16, 1, 1, 0, 0 },
    { "RamFsSize", MEMORY, 144, 0, 8, 0, 255 }, /* the RAM disc */
    { "Repeat", NUMBER, 13, 0, 8, 0, 255 },
    { "RMASize", MEMORY, 146, 0, 8, 0, 255 },   /* more for modules */
    { "ScreenSize", MEMORY, 143, 0, 8, 0, 255 },        /* 0: 160K */
    { "Scroll", FLAG, 16, 3, 1, 0, 0 },
    { "ShCaps", FLAG, 11, 3, 3, 1, 0 },
    { "SoundDefault", NAMED, 148, 0, 8, 0, 255 },
    { "SpriteSize", MEMORY, 147, 0, 7, 0, 127 },
    { "Step", NAMED, 136, 0, 8, 0, 255 },       /* 2 bits for each floppy drive */
    { "Sync", NUMBER, 133, 0, 1, 0, 1 },
    { "SystemSize", MEMORY, 145, 0, 8, 0, 255 },        /* not used */
    { "TV", NAMED, 10, 4, 4, 0, 255 },
    { "WimpFlags", NUMBER, 194, 0, 5, 0, 31 },
    { "WimpMode", NAMED, 193, 0, 8, 12, 127 } };
enum { BUFFERS, DIRCACHE, BAUD, BOOT, CAPS, COUNTRY, DATA, DELAY, DIR, DRIVE, DUMP, FILES, FLOPPIES,
       FONTMAX, FONTMAX1, FONTMAX2, FONTMAX3, FONTMAX4, FONTMAX5, FONTSIZE, HARD, IGNORE,
       LANGUAGE, LOUD, MODE, MONITOR, MOUSE, NOBOOT, NOCAPS, NODIR, NOSCROLL, PRINT, QUIET,
       RAMSIZE, REPEAT, RMASIZE, SCREENSIZE, SCROLL, SHCAPS, SOUND, SPRITES, STEP, SYNC, SYSTEMSIZE, TV, WIMPFLAGS, WIMPMODE,
       OPTIONS };
#define MODE_TOP 2                              /* of byte 133 */

enum { ADFS = 8, BASIC = 4 };                   /* a filing system, a module in the ROM */
enum { BOOT_FILE, START, PROMPT };              /* what k_boot does next */
static u8 step __attribute__((section(".kernel_bss")));

static u32 mask(const struct option *o)
{
    return ((1u << o->bits) - 1) << o->shift;
}
/* MouseStep and WimpMode are kept so that 0 is their default. */
static u32 value(u32 n)
{
    const struct option *o = &options[n];
    u32 v = (CMOS[o->at] & mask(o)) >> o->shift;
    if (n == MOUSE || n == WIMPMODE) v ^= o->value;
    if (n == MODE) v |= (u32)(CMOS[133] & MODE_TOP) << 3;
    return v;
}
u32 config_mode(void) { return value(MODE); }
/* One that has room for windows; else 12 */
u32 config_wimp_mode(void)
{
    u32 mode = value(WIMPMODE);
    return mode > 28 || mode == 3 || mode == 6 || mode == 7 ? 12 : mode;
}
/* How many hard discs there may be; without *Configure HardDiscs as many as
 * there are */
u32 config_hard_discs(void) { return value(HARD) ? value(HARD) : 4; }
u32 config_drive(void) { return value(DRIVE); }
u32 config_floppies(void) { return value(FLOPPIES); }
/* The step rate of floppy drive d, as the drives' controller has it */
u32 config_step(u32 d) { return CMOS[136] >> 2 * d & 3; }

/* A character of a file for *Type and *List, or for *Dump, as *Configure
 * DumpFormat says */
void k_show_char(u32 c, u32 dump)
{
    u32 f = CMOS[132], low;
    if (f & 8) c &= 0x7F;
    low = c & 0x7F;
    if (c < 32 || low == 127 || (c > 127 && !(f & 4))) {
        if (dump || (f & 3) == 1) c = '.';
        else if (f & 2) {
            say(f & 1 ? "<&" : "<");
            if (f & 1) say_hex(c, 2); else say_number(c, 0);
            c = '>';
        } else {
            if (c > 127) say("|!");
            if (low < 32 || low == 127) say("|");
            c = low < 32 ? low + 64 : low == 127 ? '?' : low;
        }
    }
    os(OS_WriteC, c, 0, 0, 0);
}

/* When the prompt starts; there = the clock chip gave its memory.  Returns 1
 * if that was blank: then it gets what CMOS has now, the defaults. */
u32 k_config(u32 there)
{
    static const struct { u8 at, value; } first[] = {
        { 1, 0xFE }, { 3, 0xEB }, { 5, 8 },     /* file server, printer, ADFS */
        { 10, 0x10 }, { 11, 0x10 }, { 12, 32 }, { 13, 8 }, { 14, 10 }, { 15, 0x2C }, { 16, 0x82 },
        { 132, 4 }, { 133, 1 }, { 134, 6 }, { 135, 1 },
        { 136, 0xFF }, { 137, 1 }, { 147, 1 }, { 148, 0xF0 }, { 185, 3 }, { 186, 1 } };
    u32 r[11], i, blank = 1;
    for (i = 1; i < SIZE - 1; i++)
        if (i - YEAR >= 2 && CMOS[i] != CMOS[0]) blank = 0;
    if (!there || blank) {
        for (i = 0; i < SIZE; i++)
            if (i - YEAR >= 2) CMOS[i] = 0;
        for (i = 0; i < sizeof first / sizeof first[0]; i++) CMOS[first[i].at] = first[i].value;
    }
    for (i = 0; i < 2; i++) {
        r[0] = 196 + i;                         /* auto-repeat delay and rate */
        r[1] = value(i ? REPEAT : DELAY);
        r[2] = 0;
        swi(OS_Byte, r);
    }
    if (KIND) {                                 /* else they stay as they were */
        PRINTER[0] = value(PRINT);
        PRINTER[1] = value(IGNORE);
        NO_IGNORE = CMOS[FLAGS] & ALL ? 0x80 : 0;
    }
    areas_reset(!KIND, value(RMASIZE), value(SCREENSIZE), value(RAMSIZE));
    serial_reset(value(BAUD) + 1, value(DATA));
    sprite_reset(value(SPRITES));
    sound_default(value(SOUND));
    os(OS_Byte, 212, value(LOUD) ? 0x90 : 0xD0, 0, 0);
    mouse_step(value(MOUSE));
    no_scroll(value(NOSCROLL));
    KEYS = (KEYS & ~(2 | SHIFT_CAPS)) | (value(CAPS) == 2 || !value(CAPS) ? 0 : 2)
         | (value(CAPS) == 1 ? SHIFT_CAPS : 0);
    step = BOOT_FILE;
    return there && blank;
}

/* The mode to start with, or ~0 if the screen is right as it is */
u32 k_first_mode(void)
{
    u32 mode = value(MODE), b[2];
    unsigned long long to = k_mode_check(mode);
    b[0] = CMOS[10] & 0xF0;                     /* TV 0,1 */
    b[1] = CMOS[133] & 1;                       /* Sync 1 */
    screen_reset((s8)CMOS[10] >> 5, CMOS[10] >> 4 & 1, b[1]);
    if ((u32)to) mode = to >> 32;
    if ((int)mode < 0 || (mode == (BLOCK(36) & 0x7F) && b[0] == 0x10 && b[1])) return ~0u;
    return mode;
}

/* ---- *Configure and *Status ---- */

/* The option at *ps, which may be cut short with a dot; or OPTIONS. */
static u32 find(const char **ps)
{
    u32 n;
    const char *s = *ps;
    for (n = 0; n < OPTIONS; n++) {
        if (!is_word(s, options[n].name)) continue;
        while ((u8)*s > ' ' && *s != '.') s++;
        *ps = skip(s + (*s == '.'));
        return n;
    }
    return OPTIONS;
}
/* What one stands for, in K */
static u32 unit(const struct option *o)
{
    return o->value ? o->value : (1u << k_page_shift()) >> 10;
}
static u32 step_time(u32 code) { return "\6\14\2\3"[code]; }  /* ms */
static void show(u32 n)
{
    const struct option *o = &options[n];
    u32 v = value(n) + (n == BAUD), r[11];
    if (n == IGNORE && CMOS[FLAGS] & ALL) { say_line("NoIgnore"); return; }
    if (o->kind == FLAG) { say_line(o->name); return; }
    say_name(o->name, str_len(o->name) < 10 ? 11 : str_len(o->name) + 1);
    switch (n) {
    case COUNTRY: say_country(v); return;
    case FILES:
        r[0] = 13; r[1] = v; r[2] = 0;
        if (!swi(OS_FSControl, r) && r[2]) { say_line((const char *)r[2]); return; }
        break;
    case SOUND:
        say_number(v >> 7, 0);
        say_number(v >> 4 & 7, 2);
        say(" ");
        v = (v & 15) + 1;
        break;
    case STEP:
        for (r[0] = 0; r[0] < 3; r[0]++) {
            say_number(step_time(v >> 2 * r[0] & 3), 0);
            say(" ");
        }
        v = step_time(v >> 6);
        break;
    case TV:
        say_number((u8)((s8)CMOS[10] >> 5), 0);
        say(",");
        v &= 1;
        break;
    }
    say_number(o->kind == MEMORY ? v * unit(o) : v, 0);
    say_line(o->kind == MEMORY ? "K" : "");
}
/* Which of two or three such as Boot and NoBoot it is */
static int is_set(u32 n)
{
    return options[n].kind != FLAG || options[n].value == value(n)
        || (n == NOCAPS && !value(n));
}

static err change(u32 at, u32 byte)
{
    u32 r[11] = { 162, at, byte };
    return swi(OS_Byte, r);
}

/* Options of modules in memory, such as *Configure WaveSynth: their commands
 * for that.  s = the line, or 0 for a list of them; status: *Status.  Returns 0
 * if there is none, or 1 and *e. */
static const char *const wrong[] = { "Bad configuration option", "Numeric parameter needed",
                                     "Configuration parameter too large", "Too many parameters" };
static int of_modules(const char *s, u32 status, err *e)
{
    module *m;
    const char *p, *name;
    const struct command *c;
    u32 r[3];
    for (m = LOADED; m; m = m->next) {
        if (!m->commands || (m->next && m->next->base == m->base)) continue;
        for (p = (const char *)m->commands; (c = next_command(&p, &name)); ) {
            if (!(c->info & ONLY_CONFIG) || !c->code || (s && !is_word(s, name))) continue;
            r[0] = status;
            if (s && !status) {
                while ((u8)*s > ' ' && *s != '.') s++;
                r[0] = (u32)skip(s + (*s == '.'));
            }
            r[1] = r[2] = 0;
            *e = module_enter((u32)m->base + c->code, &m->private, r, 0, 0);
            if (!s) { *e = 0; continue; }
            if ((u32)*e < 4 && r[2] == ~0u) *e = problem(0xDC, wrong[(u32)*e]);
            return 1;
        }
    }
    return 0;
}

/* The number of milliseconds, and the drive, or for all */
static err set_step(const char *s)
{
    u32 ms, drive, code = 1, v = CMOS[136], i;
    if (!number_at(&s, &ms, 255)) goto bad;
    for (i = 0; i < 4; i++)                     /* the fastest that is not faster */
        if (step_time(i) >= ms && step_time(i) < step_time(code)) code = i;
    if (!length_of(s)) return change(136, code * 0x55);
    if (!number_at(&s, &drive, 3) || length_of(s)) goto bad;
    return change(136, (v & ~(3 << 2 * drive)) | code << 2 * drive);
bad:
    return wrong_use("Syntax: *Configure Step <milliseconds> [<drive>]");
}
static err set_sound(const char *s)
{
    u32 speaker, volume, voice;
    if (!number_at(&s, &speaker, 1) || !number_at(&s, &volume, 7) || !number_at(&s, &voice, 16)
        || !voice || length_of(s))
        return wrong_use("Syntax: *Configure SoundDefault <speaker> <volume> <voice>");
    return change(148, speaker << 7 | volume << 4 | (voice - 1));
}
static err set_tv(const char *s)
{
    u32 up = 0, off = 1;
    if (length_of(s)) {
        if (!number_at(&s, &up, 255) || (up > 3 && up < 252)) goto bad;
        if (*s == ',') s = skip(s + 1);
        if (length_of(s) && !number_at(&s, &off, 1)) goto bad;
        if (length_of(s)) goto bad;
    }
    return change(10, (CMOS[10] & 15) | off << 4 | (up & 7) << 5);
bad:
    return wrong_use("Syntax: *Configure TV [<lines up> [[,]<interlace off>]]");
}

/* The rest of the line is s -> 0 or an error. */
err k_configure(const char *s, u32 status)
{
    static const char *const takes[] = { "", " <number>", " <size>K", 0 };
    const struct option *o;
    err e = 0;
    u32 n, v, r[11];
    s = skip(s);
    if (!length_of(s)) {
        if (!status) say_line("Configuration options:");
        for (n = 0; n < OPTIONS; n++) {
            o = &options[n];
            if (status) {
                if (is_set(n)) show(n);
                continue;
            }
            say(o->name);
            say_line(n == IGNORE ? " [<number>]" : n == COUNTRY ? " <country>"
                     : n == FILES ? " <name>|<number>" : n == SOUND ? " <speaker> <volume> <voice>"
                     : n == STEP ? " <milliseconds> [<drive>]" : n == TV ? " [<lines up> [[,]<interlace off>]]"
                     : o->kind == NAMED ? takes[NUMBER] : takes[o->kind]);
        }
        of_modules(0, status, &e);
        tell(0x28 + status, 0, 0, 0);           /* Service_UKConfig, UKStatus */
        return 0;
    }
    r[0] = (u32)s;
    n = find(&s);
    if (n == OPTIONS) {
        if (of_modules((const char *)r[0], status, &e)) return e;
        if (service(0x28 + status, r)) {
            if (status || (int)r[0] < 0) return 0;
            return r[0] < 4 ? problem(0xDC, wrong[r[0]]) : (err)r[0];
        }
        return problem(0xDC, "Unknown configuration option");
    }
    o = &options[n];
    if (status) {
        if (length_of(s)) goto more;
        if (!is_set(n))                         /* the other one */
            for (v = 0; v < OPTIONS; v++)
                if (options[v].at == o->at && options[v].shift == o->shift
                    && options[v].kind == FLAG && is_set(v)) n = v;
        show(n);
        return 0;
    }
    v = o->value;
    switch (n) {
    case IGNORE:
        if (!length_of(s)) return change(FLAGS, CMOS[FLAGS] | ALL);
        break;
    case STEP: return set_step(s);
    case SOUND: return set_sound(s);
    case TV: return set_tv(s);
    case COUNTRY:
        if ((e = country_called(s, &v))) return e;
        s = skip(s + length_of(s));
        goto last;
    case FILES:
        if (*s >= '0' && *s <= '9') break;
        r[0] = 13; r[1] = (u32)s; r[2] = 0;
        if ((e = swi(OS_FSControl, r))) return e;
        if (!r[2]) return problem(0xF8, "Filing system not present");
        v = r[1];
        s = skip(s + length_of(s));
        goto last;
    }
    if (o->kind != FLAG) {
        if (!number_at(&s, &v, ~0u)) return problem(0xDC, "This option needs a number");
        /* 4K for a font's memory, whether or not it says K */
        if (o->kind == MEMORY && (*s == 'K' || *s == 'k' || n == FONTSIZE)) {
            u32 each = unit(o), k = v;
            for (v = 0; k && v <= 256; v++) k = k > each ? k - each : 0;
            if (*s == 'K' || *s == 'k') s = skip(s + 1);
        }
        if (v > o->most || (n == MOUSE && !v)) return problem(0xDC, "The number is too large");
        if (n == BAUD) v = v ? v - 1 : 6;       /* 0 is 9600, as 7 is */
    }
last:
    if (length_of(s)) goto more;
    if (n == IGNORE) change(FLAGS, CMOS[FLAGS] & ~ALL);
    if (n == MODE) change(133, (CMOS[133] & ~MODE_TOP) | (v >> 3 & MODE_TOP));
    if (n == MOUSE || n == WIMPMODE) v ^= o->value;
    return change(o->at, (CMOS[o->at] & ~mask(o)) | (v << o->shift & mask(o)));
more:
    return problem(0xDC, "Too many parameters");
}

/* ---- after a reset ---- */

static int down(int key)                        /* as BASIC's INKEY */
{
    u32 r[11];
    r[0] = 129;
    r[1] = key & 0xFF;
    r[2] = 0xFF;
    return !swi(OS_Byte, r) && (r[1] & 0xFF) == 0xFF;
}
/* The prompt asks for the next command to start with -> 1, or 0 for no more.
 * First that of the start-up option of the disc, *Opt 4, and then the
 * language: 0 is the prompt, as it is with * of the number keys held down. */
u32 k_boot(char *line)
{
    static const char commands[3][14] = { "Load $.!Boot", "Run $.!Boot", "Exec $.!Boot" };
    static const char path[] = "Wimp$Path";
    const char *s;
    u32 i, option, options;
    if (step == BOOT_FILE) {
        step = START;
        for (i = 0; i < 15; i++) os(OS_Byte, 19, 0, 0, 0);      /* the keyboard starts */
        os(OS_Byte, 247, 1, 0, 0);              /* Break, if down, has been seen */
        if (!RESET && down(-2)) return 3;       /* the switch, with Ctrl */
        podules_reset(RESET);
        if (!RESET) os(0x30, 0, 0x40, 0, 0);    /* filing systems: add yourselves again */
        os(0x30, 0, 0x27, 0, 0);                /* to the modules: a reset */
        if (down(-92)) {
            step = PROMPT;
            HELD = 0;
            os(OS_Byte, 21, 0, 0, 0);           /* it is not part of a command */
        }
        unplug_all();
        country_reset();
        cache_start();
        /* the start-up options, which stay until a hard reset */
        options = RESET ? value(BOOT) ? 0 : 8 : BYTE(0x01807F23);
        BYTE(0x018006EA + 255) = options;
        if (RESET)                              /* after others the variables stay */
            swi(OS_SetVarVal, (u32[11]){ (u32)path, (u32)"DeskFS:", 7 });
        CSD = value(DRIVE) << 29 | 2;
        WORD(0x1FB0) = 2;                       /* the library: $, which counts as none */
        if (value(NODIR)) no_directory();
        if (value(FILES) != ADFS) os(OS_FSControl, 14, value(FILES), 0, 0);
        if ((int)(options >> 3 & 1) == down(-1)) {
            option = disc_option(value(DRIVE));
            if (option == 3) step = PROMPT;  /* the file goes on there */
            if (option) {
                mem_copy(line, commands[option - 1], sizeof commands[0]);
                return 1;
            }
        }
    }
    if (step != START) return 0;
    step = PROMPT;
    if (!value(LANGUAGE)) return 0;
    s = value(LANGUAGE) == BASIC ? "BASIC" : "Desktop";
    mem_copy(line, s, str_len(s) + 1);
    return 1;
}
/* The desktop has started: it is not started again when it ends. */
void boot_done(void) { step = PROMPT; }
