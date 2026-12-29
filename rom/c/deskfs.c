/* SPDX-License-Identifier: Apache-2.0
 * deskfs.c - DeskFS, the filing system in the ROM with the templates of the
 * desktop's windows: DeskFS:Templates.Filer, Palette, Switcher and Wimp, to be
 * read, copied and changed in a program's own file.
 *
 * Written from the public RISC OS 2 descriptions only; the windows are those
 * of this ROM.  It is one of the filing systems of fscontrol.c from the start,
 * and is called as one in a module would be: see call() of fsmodule.c.
 */
#include "fs.h"
#include "wimp.h"

const fsystem desk_device = { .info = 21 | NULL_NAMES, .start = ~0u, .name = "DeskFS" };
u32 desk_directory __attribute__((section(".kernel_bss")));

static ERR(read_only, 0xC9, "DeskFS can only be read");
static ERR(no_file, 0xD6, "File not found");

/* ---- the files ---- */

/* One template: the numbers of its fonts would be at the first word, then an
 * entry for each window and 0.  Text is given from the start of the window. */
#define FILE_OF(icons, size) struct { u32 head[4], at, length, one; char name[12]; u32 end; \
    u32 window[22 + 8 * (icons)]; char text[size]; }
#define HEAD(n, icons, size) { ~0u, 0, 0, 0 }, 44, 88 + 32 * (icons) + (size), 1, n, 0
#define TITLE (I_TEXT | I_HCENTRE | I_VCENTRE)
#define COLOURS 0x01070207, 0x000C0103
#define BUTTON (I_TEXT | I_HCENTRE | I_VCENTRE | I_BORDER | I_FILL | 3 << 12 | 7 << 24 | 1u << 28)

static const FILE_OF(0, 4) filer = { HEAD("directory", 0, 4), {
    240, 400, 900, 700, 0, 0, ~0u,
    W_NEW | W_MOVE | W_BACK | W_CLOSE | W_TITLE | W_TOGGLE | W_VBAR | W_SIZE, COLOURS,
    0, -1000, 1280, 0, TITLE | I_INDIRECT, 6 << 12, 0, 0, 88, ~0u, 128, 0 }, "$\r" };
static const FILE_OF(0, 4) switcher = { HEAD("tasks", 0, 4), {
    240, 400, 1040, 700, 0, 0, ~0u,
    W_NEW | W_MOVE | W_BACK | W_CLOSE | W_TITLE | W_TOGGLE | W_VBAR, COLOURS,
    0, -1000, 800, 0, TITLE, 6 << 12, 0, 0, 0x6B736154, 0x73, 0, 0 }, "" };         /* "Tasks" */
/* What a program shows for its Save: OK, the name, and a sprite to drag */
static const FILE_OF(3, 24) palette = { HEAD("save", 3, 24), {
    400, 400, 664, 596, 0, 0, ~0u, W_NEW | W_MOVE | W_TITLE, COLOURS,
    0, -196, 264, 0, TITLE | I_INDIRECT, 0, 0, 0, 184, ~0u, 8, 3,
    196, -180, 256, -132, BUTTON, 0x4B4F, 0, 0,
    8, -180, 188, -132, I_TEXT | I_BORDER | I_VCENTRE | I_INDIRECT | 15 << 12 | 7u << 24, 192, 200, 128,
    98, -92, 166, -24, I_SPRITE | I_HCENTRE | I_VCENTRE | 6 << 12 | 7 << 24,
        0x656C6966, 0x6465665F, 0 },            /* "file_fed" */
    "Save as\0Palette\0A~ \0\0\0" };
static const FILE_OF(3, 36) wimp_ = { HEAD("error", 3, 36), {
    340, 392, 940, 632, 0, 0, ~0u, W_NEW | W_AUTO | W_TITLE | W_MOVE, COLOURS,
    0, -240, 600, 0, TITLE | I_INDIRECT, 0, 0, 0, 184, ~0u, 48, 3,
    8, -160, 592, -8, TITLE | I_INDIRECT | 7 << 24 | 1u << 28, 190, 192, 252,
    240, -216, 360, -168, BUTTON, 0x4B4F, 0, 0,
    80, -216, 220, -168, BUTTON, 0x636E6143, 0x6C65, 0 }, "Error\0\0\0L" };

enum { ROOT, TEMPLATES, FILES, NONE = FILES + 4 };      /* the objects */
static const char names[][12] = { "$", "Templates", "Filer", "Palette", "Switcher", "Wimp" };
static const struct { const void *data; u32 length; } files[] = {
    { &filer, sizeof filer }, { &palette, sizeof palette },
    { &switcher, sizeof switcher }, { &wimp_, sizeof wimp_ } };
enum { LOAD = 0xFFFFEC5D, EXEC = 0x4EC43500, ACCESS = 0x19 };   /* a template of 29 Dec 2026 */

/* ---- names ---- */

/* The object called s, which can have wildcards */
static u32 object(const char *s)
{
    u32 at = desk_directory;
    if (*s == '$' || *s == '%' || *s == '&' || *s == '@' || *s == '^') {
        if (*s != '@') at = ROOT;
        s++;
        if (*s) s++;
    }
    while (*s) {
        char part[32];
        u32 n, end, next = at == ROOT ? TEMPLATES : at == TEMPLATES ? FILES : NONE;
        for (n = 0; *s && *s != '.'; s++) if (n < 31) part[n++] = *s;
        part[n] = 0;
        if (*s) s++;
        end = next == TEMPLATES ? FILES : NONE;
        while (next < end && !fs_like(part, names[next])) next++;
        at = next < end ? next : NONE;
    }
    return at;
}
/* r[0] = its type, r[2-5] */
static void about(u32 o, u32 *r)
{
    r[0] = o >= NONE ? 0 : o < FILES ? DIRECTORY : FILE;
    if (!r[0]) return;
    r[2] = LOAD;
    r[3] = EXEC;
    r[4] = o < FILES ? 0 : files[o - FILES].length;
    r[5] = ACCESS;
}

/* ---- lists ---- */

static void say(const char *s, u32 width)
{
    u32 n;
    for (n = 0; s[n]; n++) os(OS_WriteC, s[n], 0, 0, 0);
    for (; n < width; n++) os(OS_WriteC, ' ', 0, 0, 0);
}
static void line(u32 o, int full)
{
    static const u32 time[2] = { EXEC, LOAD & 0xFF };
    char text[40];
    u32 r[11] = { (u32)time, (u32)text, sizeof text };
    say(names[o], 12);
    say(o < FILES ? "DLR/r " : "LR/r  ", 7);
    if (!full) return;
    say(o < FILES ? "" : "Template", 11);
    if (!swi(0x200C0, r)) say(text, 27);        /* OS_ConvertStandardDateAndTime */
    if (o >= FILES) {
        r[0] = files[o - FILES].length;
        r[1] = (u32)text;
        r[2] = sizeof text;
        if (!swi(0x200D8, r)) say(text, 0);     /* OS_ConvertCardinal4 */
        say(" bytes", 0);
    }
    os(OS_NewLine, 0, 0, 0, 0);
}
static void list(u32 at, int full)
{
    u32 o = at == ROOT ? TEMPLATES : FILES;
    say("Dir. DeskFS:$", 0);
    if (at) say(".Templates", 0);
    os(OS_NewLine, 0, 0, 0, 0);
    do line(o++, full); while (o > FILES && o < NONE);
    if (!full) os(OS_NewLine, 0, 0, 0, 0);
}
/* Reasons 14, 15 and 19: names, with all about them in the others */
static void entries(u32 at, u32 *r)
{
    u32 skip = r[0] == 14 ? 0 : r[0] == 15 ? 20 : 29, got = 0, room = r[5], i = r[4], n;
    u32 end = at == ROOT ? 1 : NONE - FILES, b[8], a[6];
    u8 *to = (u8 *)r[2];
    for (; i < end && got < r[3]; i++, got++) {
        u32 o = i + (at == ROOT ? TEMPLATES : FILES);
        n = skip + str_len(names[o]) + 1;
        if (skip) n = (n + 3) & ~3u;
        if (n > room) break;
        about(o, a);
        mem_copy(b, a + 2, 16);                 /* load, exec, length, access */
        b[4] = a[0];
        b[5] = o;
        b[6] = EXEC;
        b[7] = LOAD & 0xFF;
        mem_copy(to, b, skip);
        mem_copy(to + skip, names[o], str_len(names[o]) + 1);
        to += n;
        room -= n;
    }
    r[3] = got;
    r[4] = i >= end ? ~0u : i;
}

static err func(u32 *r)
{
    u32 why = r[0], o;
    if (why == 7 || why == 10 || why == 16) return 0;
    if (why == 8 || why == 9) return E(read_only);
    if (why > 6 && why != 14 && why != 15 && why != 19) return fs_bad_reason;
    o = object((const char *)r[1]);
    if (o >= NONE || (o >= FILES && why != 6)) return E(no_file);
    switch (why) {
    case 0: desk_directory = o; break;
    case 1: break;                              /* there is nothing to run */
    case 6: line(o, 1); break;
    case 2: case 3: case 4: case 5: list(o, why & 1); break;
    default: entries(o, r);
    }
    return 0;
}

/* ---- the calls ---- */

err desk_call(u32 which, u32 *r)
{
    u32 o, n;
    r[8] = 0;
    switch (which) {
    case OPEN:
        o = object((const char *)r[1]);
        r[1] = 0;
        if (o < FILES || o >= NONE) return 0;
        if (r[0]) return E(read_only);
        r[0] = 1u << 30;                        /* it can be read */
        r[1] = o;
        r[2] = 256;
        r[3] = files[o - FILES].length;
        r[4] = (r[3] + 255) & ~255u;
        return 0;
    case GET:
        o = r[1] - FILES;
        n = files[o].length - r[4];             /* with zeros after the end */
        if (n > r[3]) n = r[3];
        mem_set((void *)r[2], 0, r[3]);
        mem_copy((void *)r[2], (const u8 *)files[o].data + r[4], n);
        return 0;
    case ARGS:
        if (r[0] == 9) r[2] = LOAD, r[3] = EXEC;
        return r[0] == 3 || r[0] == 7 || r[0] == 8 ? E(read_only) : 0;
    case CLOSE: return 0;
    case WHOLE:
        if (r[0] != 5 && r[0] != 255) return E(read_only);
        o = object((const char *)r[1]);
        n = r[0];
        if (n == 255 && (o < FILES || o >= NONE)) return E(no_file);
        if (n == 255) mem_copy((void *)r[2], files[o - FILES].data, files[o - FILES].length);
        about(o, r);
        if (n == 255) r[6] = (u32)names[o];
        return 0;
    case FUNC: return func(r);
    }
    return E(read_only);
}

err deskfs_command(void)
{
    u32 r[11] = { 14, 21 };
    return swi(OS_FSControl, r);
}
