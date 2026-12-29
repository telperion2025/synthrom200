/* SPDX-License-Identifier: Apache-2.0
 * config.c - what the battery-backed memory says: *Configure, *Status, and
 * what is started after a reset.
 *
 * Written from the public RISC OS 2 descriptions only.  ../clock.h copies the
 * memory of the clock chip to CMOS when the prompt starts; OS_Byte 162 changes
 * both.
 */
#include "kernel.h"

#define CMOS    ((u8 *)0xD00)                   /* CMOS_RAM of ../bytes.h */
#define CSD     WORD(0x1F90)                    /* the current directory */
#define HELD    BYTE(0x16E2)                    /* key that repeats: ../irq.h */
#define RESET   BYTE(0x018007E7)                 /* 0: it was a soft one */
#define KIND    WORD(0x01807F1C)                 /* the same, before that is set */
#define PRINTER ((u8 *)0x018007DF)              /* OS_Byte 245 and 246, */
#define NO_IGNORE BYTE(0x018007A0)              /* and 182, bit 7 */
#define KEYS    BYTE(0x168C)                    /* bit 1: Caps Lock is on */

enum { SIZE = 240, YEAR = 128 };                /* bytes; two for the year */
enum { NUMBER = 0xFF };                         /* the option takes one */
enum { FLAGS = 15, ALL = 2 };                   /* a byte; its bit: Ignore without a number */

static const struct option { char name[12]; u8 at, shift, bits, value; } options[] = {
    { "Boot", 16, 4, 1, 1 },
    { "Caps", 11, 3, 3, 4 },
    { "Delay", 12, 0, 8, NUMBER },
    { "Drive", 11, 0, 3, NUMBER },
    { "Floppies", 135, 0, 3, NUMBER },          /* the drives on the icon bar */
    { "FontSize", 134, 0, 8, NUMBER },          /* the font cache, in 4K */
    { "Ignore", 14, 0, 8, NUMBER },             /* not printed */
    { "Language", 185, 0, 8, NUMBER },
    { "MonitorType", 133, 2, 2, NUMBER },       /* for the next change of mode */
    { "NoBoot", 16, 4, 1, 0 },
    { "NoCaps", 11, 3, 3, 2 },
    { "Print", 15, 5, 3, NUMBER },              /* the kind of printer */
    { "RamFsSize", 144, 0, 8, NUMBER },         /* the RAM disc, in pages */
    { "Repeat", 13, 0, 8, NUMBER },
    { "RMASize", 146, 0, 8, NUMBER },           /* more for modules, in pages */
    { "ScreenSize", 143, 0, 8, NUMBER },        /* in pages; 0: 160K */
    { "SystemSize", 145, 0, 8, NUMBER } };      /* not used */
enum { BOOT, CAPS, DELAY, DRIVE, FLOPPIES, FONTSIZE, IGNORE, LANGUAGE, MONITOR, NOBOOT, NOCAPS,
       PRINT, RAMSIZE, REPEAT, RMASIZE, SCREENSIZE, SYSTEMSIZE, OPTIONS };

enum { BOOT_FILE, START, PROMPT };              /* what k_boot does next */
static u8 step __attribute__((section(".kernel_bss")));

static u32 mask(const struct option *o)
{
    return ((1u << o->bits) - 1) << o->shift;
}
static u32 value(u32 n)
{
    const struct option *o = &options[n];
    return (CMOS[o->at] & mask(o)) >> o->shift;
}

/* When the prompt starts; there = the clock chip gave its memory.  Returns 1
 * if that was blank: then it gets what CMOS has now, the defaults. */
u32 k_config(u32 there)
{
    static const struct { u8 at, value; } first[] = {
        { 1, 0xFE }, { 3, 0xEB }, { 5, 8 },     /* file server, printer, ADFS */
        { 10, 0x10 }, { 11, 0x10 }, { 12, 32 }, { 13, 8 }, { 14, 10 }, { 15, 0x20 },
        { 132, 4 }, { 133, 1 }, { 134, 6 }, { 135, 1 },
        { 148, 0xF0 }, { 185, 3 }, { 186, 1 } };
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
    KEYS = (KEYS & ~2) | (value(CAPS) == 2 || !value(CAPS) ? 0 : 2);
    step = BOOT_FILE;
    return there && blank;
}

/* ---- *Configure and *Status ---- */

static int letter(int c) { return c >= 'a' && c <= 'z' ? c - 32 : c; }

/* The option at *ps, which may be cut short with a dot; or OPTIONS. */
static u32 find(const char **ps)
{
    u32 n, i;
    for (n = 0; n < OPTIONS; n++) {
        const char *s = *ps, *name = options[n].name;
        for (i = 0; name[i] && letter(s[i]) == letter(name[i]); i++) ;
        if (i && s[i] == '.') i++;
        else if (name[i] || (u8)s[i] > ' ') continue;
        *ps = s + i;
        return n;
    }
    return OPTIONS;
}
static const char *spaces(const char *s)
{
    while (*s == ' ') s++;
    return s;
}
static void text(const char *s) { os(OS_Write0, (u32)s, 0, 0, 0); }
static int in_pages(u32 n)
{
    return n == RAMSIZE || n == RMASIZE || n == SCREENSIZE || n == SYSTEMSIZE;
}
/* What a number stands for, in K; 0 = for itself. */
static u32 unit(u32 n)
{
    return n == FONTSIZE ? 4 : in_pages(n) ? (1u << k_page_shift()) >> 10 : 0;
}
static void show(u32 n)
{
    static const char gap[] = "           ";
    char digits[6];
    u32 v = value(n) * (unit(n) ? unit(n) : 1), i = 4;
    if (n == IGNORE && CMOS[FLAGS] & ALL) text("No");
    text(options[n].name);
    if (options[n].value == NUMBER && !(n == IGNORE && CMOS[FLAGS] & ALL)) {
        text(n == MONITOR ? " " : gap + str_len(options[n].name));
        digits[4] = unit(n) ? 'K' : 0;
        digits[5] = 0;
        do digits[--i] = '0' + v % 10; while (v /= 10);
        text(digits + i);
    }
    os(OS_NewLine, 0, 0, 0, 0);
}
/* Which of two such as Boot and NoBoot it is. */
static int is_set(u32 n)
{
    return options[n].value == NUMBER || options[n].value == value(n)
        || (n == NOCAPS && !value(n));
}

static const oserror *change(u32 at, u32 byte)
{
    u32 r[11] = { 162, at, byte };
    return swi(OS_Byte, r);
}

/* The rest of the line is s -> 0 or an error. */
const oserror *k_configure(const char *s, u32 status)
{
    static const oserror unknown = { 0xDC, "Unknown configuration option" },
                         number = { 0xDC, "This option needs a number" },
                         large = { 0xDC, "The number is too large" },
                         more = { 0xDC, "Too many parameters" };
    const struct option *o;
    u32 r[11], n, v;
    s = spaces(s);
    if ((u8)*s < ' ') {
        if (!status) text("Configuration options:\n\r");
        for (n = 0; n < OPTIONS; n++) {
            if (status) {
                if (is_set(n)) show(n);
            } else {
                text(options[n].name);
                text(options[n].value != NUMBER ? "\n\r" : unit(n) ? " <size>K\n\r"
                     : n == IGNORE ? " [<number>]\n\r" : " <number>\n\r");
            }
        }
        return 0;
    }
    n = find(&s);
    if (n == OPTIONS) return &unknown;
    o = &options[n];
    s = spaces(s);
    v = o->value;
    if (status) {
        if ((u8)*s >= ' ') return &more;
        if (!is_set(n)) n = n == BOOT ? NOBOOT : n == CAPS ? NOCAPS : n == NOBOOT ? BOOT : CAPS;
        show(n);
        return 0;
    }
    if (n == IGNORE && (u8)*s < ' ') return change(FLAGS, CMOS[FLAGS] | ALL);
    if (v == NUMBER) {
        r[0] = 10;
        r[1] = (u32)s;
        r[2] = 0;
        if ((u8)*s < ' ' || swi(OS_ReadUnsigned, r) || r[1] == (u32)s) return &number;
        v = r[2];
        s = (const char *)r[1];
        if (n == FONTSIZE || (in_pages(n) && letter(*s) == 'K')) {
            v = (v + unit(n) - 1) / unit(n);
            s += letter(*s) == 'K';
        }
        if (v >> o->bits) return &large;
        s = spaces(s);
    }
    if ((u8)*s >= ' ') return &more;
    if (n == IGNORE) change(FLAGS, CMOS[FLAGS] & ~ALL);
    return change(o->at, (CMOS[o->at] & ~mask(o)) | v << o->shift);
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
    const char *s;
    u32 i, option;
    if (step == BOOT_FILE) {
        step = START;
        for (i = 0; i < 15; i++) os(OS_Byte, 19, 0, 0, 0);      /* the keyboard starts */
        os(OS_Byte, 247, 1, 0, 0);              /* Break, if down, has been seen */
        if (!RESET && down(-2)) return 3;       /* the switch, with Ctrl */
        os(0x30, 0, 0x27, 0, 0);                /* to the modules: a reset */
        if (down(-92)) {
            step = PROMPT;
            HELD = 0;
            os(OS_Byte, 21, 0, 0, 0);           /* it is not part of a command */
        }
        CSD = value(DRIVE) << 29 | 2;
        if (value(BOOT) != (u32)down(-1)) {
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
    s = value(LANGUAGE) == 1 ? "BASIC" : "Desktop";
    mem_copy(line, s, str_len(s) + 1);
    return 1;
}
/* The desktop has started: it is not started again when it ends. */
void boot_done(void) { step = PROMPT; }
