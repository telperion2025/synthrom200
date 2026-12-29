/* SPDX-License-Identifier: Apache-2.0
 * path.c - looks for files in several places: File$Path, the paths that
 * OS_File and OS_Find take, and names such as "Lib:Name", for which Lib$Path
 * says where.  Written from the public descriptions only.
 *
 * Called at the start of OS_File and OS_Find in ../oscalls.h, which do not
 * look anywhere else themselves.
 */
#include "kernel.h"

enum { LONGEST = 128, NOTHING = 16, INFO = 17 };        /* OS_File, no path */

/* Paths of paths; Lib$Path can name itself. */
static u32 depth __attribute__((section(".kernel_bss")));

void path_reset(void) { depth = 0; }

/* The variable called name, up to end, with more after it -> is there one? */
static int variable(const char *name, u32 n, const char *more, char *value)
{
    char full[48];
    u32 r[11], m = str_len(more);
    if (!n || n + m >= sizeof full) return 0;
    mem_copy(full, name, n);
    mem_copy(full + n, more, m + 1);
    r[0] = (u32)full;
    r[1] = (u32)value;
    r[2] = LONGEST - 1;
    r[3] = 0;
    r[4] = 3;
    if (swi(OS_ReadVarVal, r)) return 0;
    value[r[2]] = 0;
    return 1;
}
static u32 length(const char *s)
{
    u32 n;
    for (n = 0; (u8)s[n] > ' '; n++) ;
    return n;
}
/* The next place of the path at s and the name -> to.  Returns what follows
 * it, or 0 after the last. */
static const char *place(const char *s, const char *name, char *to)
{
    u32 n = 0, m = length(name);
    for (; (u8)*s >= ' ' && *s != ','; s++)
        if (*s != ' ' && n < LONGEST - 1) to[n++] = *s;
    if (n + m >= LONGEST) m = LONGEST - 1 - n;
    mem_copy(to + n, name, m);
    to[n + m] = 0;
    return *s == ',' ? s + 1 : 0;
}

/* f = the caller's registers.  Returns 0 to go on with them, 1 if the call has
 * been done, or an error. */
static const oserror *along_path(swi_frame *f)
{
    static const char file_path[] = "File$Path";
    const oserror *const done = (const oserror *)1;
    const oserror *e;
    char value[LONGEST], found[LONGEST];
    const char *name = (const char *)f->r1, *path = 0;
    u32 find = (f->number & 0xFF) == OS_Find, r[11], n, colon;
    u32 from = 3;                               /* 0: File$Path, 1: a path, 2: a variable */
    int reads = 0, prefix = 0;

    if (WORD(0x324) != 3) return 0;             /* not ADFS */
    if (find) {
        reads = (f->r0 & 0xC0) == 0x40;
        if (reads) from = f->r0 & 3;
        path = (const char *)f->r2;
    } else {
        u32 why = f->r0;
        reads = why == 5 || why == 0xFF || (why >= 12 && why <= 17);
        if (why == 5 || why == 0xFF) from = 0;
        else if (reads && why < 16) from = why < 14 ? 1 : 2;
        path = (const char *)f->r4;
    }
    while (*name == ' ') name++;
    n = length(name);
    for (colon = 0; colon < n && name[colon] != ':'; colon++) ;
    if (colon < n) {
        prefix = variable(name, colon, "$Path", value);
        if (prefix) { path = value; name += colon + 1; }
        else from = 3;                          /* a filing system or a disc */
    } else if (*name == '$' || *name == '&' || *name == '@' || *name == '^'
               || *name == '%' || *name == '\\' || *name == '-')
        from = 3;
    if (!prefix) {
        if (from == 0) path = variable(file_path, sizeof file_path - 1, "", value) ? value : 0;
        if (from == 2) path = variable(path, length(path), "", value) ? value : 0;
        if (from == 3 || (path && (u8)*path < ' ')) path = 0;
        if (!path && (find || f->r0 < 12 || f->r0 > 15)) return 0;
    }

    r[1] = (u32)name;
    if (path) {
        const char *s = path;
        while (reads && s) {
            s = place(s, name, found);
            r[0] = INFO;
            r[1] = (u32)found;
            if (!swi(OS_File, r) && r[0]) break;
            r[0] = 0;
        }
        if (!reads || !r[0]) place(path, name, found);  /* the first one */
        r[1] = (u32)found;
    }
    r[0] = f->r0;
    r[2] = f->r2;
    r[3] = f->r3;
    r[4] = f->r4;
    r[5] = f->r5;
    if (find) r[0] |= reads ? 3 : 0;
    else if (reads) r[0] = r[0] == 5 || (r[0] < 16 && (r[0] & 1)) || r[0] == INFO ? INFO : NOTHING;
    e = swi(find ? OS_Find : OS_File, r);
    if (e) return e;
    f->r0 = r[0];
    if (!find) { f->r2 = r[2]; f->r3 = r[3]; f->r4 = r[4]; f->r5 = r[5]; }
    return done;
}
/* Does the call for a name with a variable in it, such as <Obey$Dir>.File,
 * with that translated.  Returns 0 if there is none, or as along_path. */
const oserror *k_expanded(swi_frame *f)
{
    char name[256];
    const char *s = (const char *)f->r1;
    const oserror *e;
    u32 r[11] = { f->r1, (u32)name, 255 | 1u << 29 }, i;
    while (*s == ' ') s++;
    for (; *s != '<'; s++) if ((u8)*s <= ' ') return 0;
    if (swi(OS_GSTrans, r)) return 0;
    name[r[2] < 255 ? r[2] : 255] = 0;
    for (s = name; *s; s++) if (*s == '<') return 0;    /* or for ever */
    r[0] = f->r0; r[1] = (u32)name; r[2] = f->r2; r[3] = f->r3;
    for (i = 0; i < 6; i++) r[4 + i] = (&f->r4)[i];
    e = swi(f->number & 0xFF, r);
    if (e) return e;
    f->r0 = r[0]; f->r2 = r[2]; f->r3 = r[3]; f->r4 = r[4]; f->r5 = r[5];
    return (const oserror *)1;
}
const oserror *k_path(swi_frame *f)
{
    const oserror *e;
    if ((f->number & 0xFF) != OS_Find || f->r0) {
        e = k_expanded(f);
        if (e) {
            if ((u32)e == 1) WORD(0x1A08) = f->r11;
            return e;
        }
    }
    if (depth > 3 || ((f->number & 0xFF) == OS_Find && !f->r0)) return k_fs_call(f);
    depth++;
    e = along_path(f);
    depth--;
    if (!e) return k_fs_call(f);
    /* The dispatcher counts errors, and those here do not matter. */
    if ((u32)e <= 1) WORD(0x1A08) = f->r11;
    return e;
}
