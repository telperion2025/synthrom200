/* SPDX-License-Identifier: Apache-2.0
 * whole.c - filing systems of modules that take whole path names: those with
 * bit 23 in their information word, such as HostFS of Arculator.
 *
 * They leave to this ROM what others do themselves: the current directory and
 * the library, wildcards, lists of files, access given as letters, and creating
 * a file that is then opened.  All that they see are names from $ on, of a disc
 * whose name they gave.  Between call() of fsmodule.c and the module.
 *
 * Written from public descriptions only.
 */
#include "fs.h"
#include "command.h"
#include "wimp.h"

ROM_ERROR(not_found, 0xD6, "File not found");
ROM_ERROR(cannot, 0xFD, "This filing system can't do that");

enum { CURRENT, LIB, USER, ONE, TWO, PART, NAMES, NAME = 256, DISC = 40 };
#define DIR_OF(s, i) ((s)->names + NAME * (i))
#define DIR(i) DIR_OF(s, i)                     /* ONE and TWO: names in use */
typedef struct { u32 load, exec, length, access, type; char name[NAME - 20]; } entry;

static err enter(fsystem *s, u32 which, u32 *r)
{
    return s->entry[which] ? fs_enter(s->entry[which], s->private, r) : cannot;
}
/* The root of a disc, or of the usual one: ":Disc.$" or "$" -> its length */
static err root(fsystem *s, const char *disc, char *to, u32 *n)
{
    u32 r[9] = { 23, 0, (u32)disc, 0, (u32)to + 1, 0, DISC };
    err e = enter(s, FUNC, r);
    if (e && disc) return e;
    *n = 0;
    if (!e && r[2]) {
        *to = ':';
        *n = str_len(to);                       /* the module wrote the rest */
        to[(*n)++] = '.';
    }
    to[(*n)++] = '$';
    to[*n] = 0;
    return 0;
}
/* One entry of a directory at a time -> 0 after the last */
static int next_entry(fsystem *s, const char *dir, u32 *at, entry *to)
{
    u32 r[9] = { 15, (u32)dir, (u32)to, 1, *at, sizeof *to };
    while (r[4] != ~0u) {
        u32 was = r[4];
        r[0] = 15;
        r[1] = (u32)dir;
        r[2] = (u32)to;
        r[3] = 1;
        r[5] = sizeof *to;
        r[6] = 0;
        if (enter(s, FUNC, r)) return 0;
        *at = r[4];
        if (r[3]) return 1;
        if (r[4] == was) r[4]++;                /* its name does not fit */
    }
    return 0;
}
/* name, from the directory it is in on, -> DIR(to), ONE or TWO.  pattern: its
 * leaf may stay one */
static err whole(fsystem *s, const char *name, u32 which, int pattern)
{
    u32 n, m, i, at;
    char *part, *to;
    entry found;
    err e;
    if (!s->names) {
        if (!(s->names = get_room(NAME * NAMES))) return fs_no_memory;
        for (i = CURRENT; i <= USER; i++) root(s, 0, DIR(i), &n);
    }
    part = DIR(PART);
    to = DIR(which);
    i = *name == '%' ? LIB : *name == '&' || *name == '$' ? USER : CURRENT;
    n = str_len(DIR(i));
    mem_copy(to, DIR(i), n);
    if (*name == ':') {
        for (m = 0; name[1 + m] && name[1 + m] != '.'; m++) ;
        if (m >= DISC) return fs_bad_name;
        mem_copy(part, name + 1, m);
        part[m] = 0;
        if ((e = root(s, part, to, &n))) return e;
        name += 1 + m;
        if (name[0] == '.' && name[1] == '$') name += 2;
    } else if (i != CURRENT || *name == '@') name++;
    else goto first;
    while (*name) {
        if (*name++ != '.') return fs_bad_name;
first:
        for (m = 0; name[m] && name[m] != '.'; m++) ;
        if (m == 1 && *name == '^') {
            if (to[n - 1] != '$' || (n > 1 && to[n - 2] != '.'))        /* not from $ */
                while (to[--n] != '.') ;
        } else if (m) {
            const char *part_of = name;
            u32 k = m;
            if (n + 1 + m >= NAME) return fs_bad_name;
            mem_copy(part, name, m);
            part[m] = 0;
            if ((name[m] || !pattern) && fs_wild(part)) {
                to[n] = 0;
                for (at = 0; next_entry(s, to, &at, &found); )
                    if (fs_like(part, found.name)) {
                        part_of = found.name;
                        k = str_len(part_of);
                        break;
                    }
            }
            if (n + 1 + k >= NAME) return fs_bad_name;
            to[n++] = '.';
            mem_copy(to + n, part_of, k);
            n += k;
        }
        name += m;
    }
    to[n] = 0;
    return 0;
}
/* The same for others -> 0 if there is none.  second: until the next one, both
 * are there */
const char *whole_name(fsystem *s, const char *name, int second)
{
    return whole(s, name, ONE + second, 1) ? 0 : DIR(ONE + second);
}

/* ---- lists ---- */

/* One object: its name and access, or all about it */
static void show(const entry *e, int all)
{
    static const char letters[] = "DLWR/wr";
    char text[40], *t = text;
    u32 a = e->access, has = (e->type == DIRECTORY) | (a & 8) >> 2 | (a & 2) << 1 | (a & 1) << 3 | 16
                             | (a & 0x20) | (a & 0x10) << 2, i, r[11];
    for (i = 0; i < 7; i++) if (has >> i & 1) *t++ = letters[i];
    *t = 0;
    i = str_len(e->name) + 1;
    if (i < (all ? 12 : 11)) i = all ? 12 : 11;
    say_name(e->name, i);
    say_name(text, 8);
    if (!all) {                                 /* columns of 20 */
        for (i += 9; i > 20; i -= 20) ;
        say_name("", 21 - i);
        return;
    }
    if (e->load >> 20 == 0xFFF) {
        r[0] = 18;
        r[2] = e->load >> 8;
        swi(OS_FSControl, r);
        text[8] = 0;
        mem_copy(text, r + 2, 8);
        say_name(e->type == DIRECTORY ? "" : text, 9);
        r[4] = e->exec;
        r[5] = e->load & 0xFF;
        r[0] = (u32)(r + 4);
        r[1] = (u32)text;
        r[2] = sizeof text;
        r[3] = (u32)"%24:%MI:%SE %DY-%M3-%CE%YR";
        if (!swi(0xC1, r)) say(text);           /* OS_ConvertDateAndTime */
    } else {
        say_hex(e->load, 8);
        say(" ");
        say_hex(e->exec, 8);
        say_name("", 12);
    }
    if (e->type != DIRECTORY) {
        say_number(e->length, 7);
        say(" bytes");
    }
    new_line();
}
/* What in the directory dir is like the pattern -> how many */
static u32 list(fsystem *s, const char *dir, const char *pattern, int all)
{
    entry e;
    u32 at = 0, n = 0;
    while (next_entry(s, dir, &at, &e))
        if (fs_like(pattern, e.name)) {
            show(&e, all);
            n++;
        }
    return n;
}
static u32 boot_option(fsystem *s)
{
    u32 r[9] = { 27, (u32)DIR(CURRENT) };
    return enter(s, FUNC, r) ? 0 : r[2] & 3;
}
static void catalogue(fsystem *s, const char *dir, int all)
{
    static const char *const options[] = { "00 (Off)", "01 (Load)", "02 (Run)", "03 (Exec)" };
    static const char heads[][6] = { "CSD  ", "Lib. ", "URD  " };
    int i;
    for (i = -1; i <= USER; i++) {
        say(i < 0 ? "Dir. " : heads[i]);
        say_name(s->name, 0);
        say(":");
        say(i < 0 ? dir : DIR(i));
        if (i < 0) {
            say("  Option ");
            say(options[boot_option(s)]);
        }
        new_line();
    }
    if (list(s, dir, "*", all) && !all) new_line();
}

/* ---- the calls ---- */

/* The object called name: r[0], r[2-5] */
static err look(fsystem *s, const char *name, u32 *r)
{
    mem_set(r, 0, 9 * 4);
    r[0] = 5;
    r[1] = (u32)name;
    return enter(s, WHOLE, r);
}
/* The last part of a name: it is cut off, or 0 */
static char *leaf_of(char *name)
{
    u32 n = str_len(name);
    while (n && name[n] != '.') n--;
    if (!n) return 0;
    name[n] = 0;
    return name + n + 1;
}
static void put_name(u8 *to, const char *text, u32 n, u32 after)
{
    *to++ = n;
    mem_copy(to, text, n);
    to[n] = after;
}
/* *Access: r[2] = letters, for all that is like the name */
static err access(fsystem *s, const char *letters)
{
    u32 access = 0, public = 0, at = 0, any = 0, r[9];
    char *leaf = leaf_of(DIR(ONE));
    entry *e = (entry *)DIR(TWO);
    err bad;
    for (; (u8)*letters > ' '; letters++) {
        u32 c = fold((u8)*letters);
        if (c == '/') public = 4;
        access |= c == 'L' ? LOCKED : c == 'W' ? 2 << public : c == 'R' ? 1 << public : 0;
    }
    while (leaf && next_entry(s, DIR(ONE), &at, e)) {
        u32 n = str_len(DIR(ONE));
        if (!fs_like(leaf, e->name)) continue;
        any = 1;
        mem_copy(DIR(PART), DIR(ONE), n);
        DIR(PART)[n++] = '.';
        if (n + str_len(e->name) >= NAME) return fs_bad_name;
        mem_copy(DIR(PART) + n, e->name, str_len(e->name) + 1);
        r[0] = 1;
        r[1] = (u32)DIR(PART);
        r[2] = e->load;
        r[3] = e->exec;
        r[5] = access;
        r[6] = 0;
        if ((bad = enter(s, WHOLE, r))) return bad;
    }
    return any ? 0 : not_found;
}
static err function(fsystem *s, u32 *r)
{
    const char *name = (const char *)r[1];
    char *one, *leaf;
    u32 why = r[0], q[9];
    u8 *to = (u8 *)r[2];
    err e;
    if (why == 7) return r[1] == 4 ? cannot : 0;
    if (why == 10 || why > 20) return enter(s, FUNC, r);
    if (why >= 16 && why <= 18) return 0;
    if (why >= 11 && why <= 13) name = "";
    if (why < 2 && !*name) name = "&";
    if ((why == 4 || why == 5) && !*name) name = "%";
    if ((e = whole(s, name, ONE, why == 6 || why == 9 || why == 20))) return e;
    one = DIR(ONE);
    r[1] = (u32)one;
    r[6] = r[7] = 0;
    if (why < 6 || (why >= 14 && !r[4])) {
        if ((e = look(s, one, q))) return e;
        if (why != 20 && q[0] != DIRECTORY) return not_found;
    }
    switch (why) {
    case 0: case 1:
        mem_copy(DIR(why), one, NAME);
        return 0;
    case 2: case 3: case 4: case 5:
        catalogue(s, one, why & 1);
        return 0;
    case 6: case 20:
        leaf = leaf_of(one);
        return leaf && list(s, one, leaf, 1) ? 0 : not_found;
    case 8:
        if ((e = whole(s, (const char *)to, TWO, 0))) return e;
        r[2] = (u32)DIR(TWO);
        break;
    case 9: return access(s, (const char *)to);
    case 11:                                    /* the name of the disc */
        for (why = 1; one[why] != '.' && one[why]; why++) ;
        put_name(to, one + 1, *one == ':' ? why - 1 : 0, boot_option(s));
        return 0;
    case 12: case 13:                           /* of the directories */
        mem_copy(one, DIR(why - 12), NAME);
        leaf = leaf_of(one);
        if (!leaf) leaf = one;
        *to = 0;
        put_name(to + 1, leaf, str_len(leaf), 0);
        return 0;
    }
    return enter(s, FUNC, r);
}

/* As the routine which of the module, with r[0-7] */
err whole_call(fsystem *s, u32 which, u32 *r)
{
    u32 why = r[0], q[9], given = r[2];
    err e;
    r[8] = 0;
    if (which == FUNC) return function(s, r);
    if (which == ARGS) {
        if (why == 4) r[0] = 7, r[2] = given = 0;       /* how large is it? */
        e = enter(s, which, r);
        if (why == 7 && r[2] < given) r[2] = given;     /* it grows with what is written */
        return e;
    }
    if (which != OPEN && which != WHOLE) return enter(s, which, r);
    if ((e = whole(s, (const char *)r[1], ONE, 0))) return e;
    r[1] = (u32)DIR(ONE);
    r[6] = 0;
    if (which == OPEN || (why >= 2 && why <= 4)) {
        if ((e = look(s, DIR(ONE), q))) return e;
        if (which == OPEN) {
            if (q[0] == DIRECTORY) return cannot;
            if (why == 1) {                     /* it is made first, as Data */
                q[0] = 7;
                q[1] = r[1];
                q[2] = fs_time(q + 3) | 0xFFD00;
                q[4] = q[5] = q[6] = 0;
                if ((e = enter(s, WHOLE, q))) return e;
                r[0] = 2;
            }
        } else {
            if (!q[0]) return 0;
            r[0] = 1;
            if (why != 2) r[2] = q[2];
            if (why != 3) r[3] = q[3];
            if (why != 4) r[5] = q[5];
        }
    }
    return enter(s, which, r);
}

/* ---- *ShowFree -fs <filing system> <disc> ---- */

err showfree_command(const char *s)
{
    static const char *const words[] = { "Free ", "Used ", "Size " };
    fsystem *f;
    u32 r[9], size[3], i, window;
    err e;
    s = skip(s);
    if (length_of(s) != 3 || fold(s[1]) != 'F' || fold(s[2]) != 'S') return cannot;
    s = skip(s + 3);
    if (!(f = fs_called(s, length_of(s)))) return fs_no_system;
    if (!(f->info & WHOLE_NAMES)) return cannot;
    if ((e = whole(f, "$", ONE, 0))) return e;
    r[0] = 35;                                  /* in 64 bits */
    r[1] = (u32)DIR_OF(f, ONE);
    if ((e = enter(f, FUNC, r))) return e;
    size[0] = r[0] >> 10 | r[1] << 22;
    size[2] = r[3] >> 10 | r[4] << 22;
    size[1] = size[2] - size[0];
    /* A task that shows no text, such as that of HostFS, gets a window for it. */
    if ((window = W && W->width && !W->text_window)) command_window((u32)f->name);
    for (i = 0; i < 3; i++) {
        say(words[i]);
        say_number(size[i], 10);
        say_line("K");
    }
    if (window) command_window(0);
    return 0;
}
