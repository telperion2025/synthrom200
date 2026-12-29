/* SPDX-License-Identifier: Apache-2.0
 * fscommand.c - commands about directories and discs that few need: *Back,
 * *URD, *NoDir, *NoLib, *NoURD, *Title, *NameDisc, *CheckMap, *Defect and *Bye
 * of the module ADFS, and *LCat and *LEx.
 *
 * Written from the public descriptions of the commands and the disc formats
 * only.  *Title keeps a title on the disc; no command shows it yet.
 */
#include "kernel.h"
#include "command.h"
#include "newmap.h"

#define CSD WORD(0x1F90)
enum { OLD_IDS = 32768 / 32 };                  /* words with a bit for each object */

void k_set_dir(u32 sector, u32 which);          /* disc.c */
void no_directory(void);
int  directory_back(void);
int  rename_disc(u32 drive, const char *name);
int  set_title(u32 dir, const char *title, u32 n);
int  disc_walk(u32 dir, char *path, char *end, int (*f)(u32, u32, const char *, int, void *), void *data);
int  old_overlap(u32 s, u32 n);

static err disc_error(void) { return problem(0x108C7, "Disc error"); }

/* ---- directories ---- */

static err in_library(const char *command, const char *s)
{
    char line[256];
    u32 at = str_len(command), n = length_of(s), r[11] = { (u32)line };
    if (at + n > 250) return problem(0xCC, "Bad name");
    mem_copy(line, command, at);
    if (n) line[at++] = '.';
    mem_copy(line + at, s, n);
    line[at + n] = 0;
    return swi(OS_CLI, r);
}
err lcat_command(const char *s) { return in_library("Cat %", skip(s)); }
err lex_command(const char *s) { return in_library("Ex %", skip(s)); }

err back_command(void) { return directory_back() ? 0 : problem(0xD6, "There is no directory to go back to"); }
err nodir_command(void) { return no_directory(), (err)0; }
err nolib_command(void) { return k_set_dir(0, 1), (err)0; }
err nourd_command(void) { return k_set_dir(0, 2), (err)0; }
err urd_command(const char *s)
{
    char name[256], to[0x84];
    u32 r[3], n = length_of(s);
    if (!n) return k_set_dir((CSD & 0xE0000000u) | 2, 2), (err)0;
    if (n > 120) return problem(0xCC, "Bad name");
    mem_copy(name, s, n);
    name[n] = 0;
    k_name(name, to);
    if (!k_resolve(to, r)) return problem(0xD6, "File not found");
    if (r[2] && !(((u8 *)r[2])[3] & 0x80)) return problem(0xBE, "Not a directory");
    k_set_dir(r[0], 2);
    return 0;
}
err title_command(const char *s)
{
    u32 n;
    for (n = 0; (u8)s[n] >= ' ' && n < 19; n++) ;
    return set_title(CSD ? CSD : 2, s, n) ? 0 : disc_error();
}
err bye_command(void)
{
    u32 r[11] = { 0 };
    err e = swi(OS_Find, r);                    /* closes everything */
    no_directory();
    k_set_dir(0, 1);
    k_set_dir(0, 2);
    return e;
}

/* ---- discs ---- */

/* The drive at *ps, and *ps = after it; ~0 if there is none */
static u8 unread __attribute__((section(".kernel_bss")));
static u32 drive_at(const char **ps)
{
    u32 at = k_drive(*ps);
    *ps = skip(*ps + length_of(*ps));
    unread = !(at & 1);
    return at & 1 || !disc_size(at >> 29) ? ~0u : at >> 29;
}
/* After drive_at gave ~0 */
static err no_disc(void)
{
    return unread ? problem(0x108D5, "There is no such disc") : disc_missing();
}

err namedisc_command(const char *s)
{
    char name[12];
    u32 d = drive_at(&s), n = length_of(s), i;
    if (d == ~0u) return no_disc();
    if (n > 10) return problem(0x108C6, "The name of a disc has up to 10 letters");
    for (i = 0; i < n; i++)
        if (s[i] == ':' || s[i] == '.' || s[i] == '*' || s[i] == '#' || s[i] == '$' || s[i] == '&'
            || s[i] == '@' || s[i] == '%' || s[i] == '^') return problem(0xCC, "Bad name");
    mem_copy(name, s, n);
    name[n] = 0;
    if (disc_in_use(d)) return problem(0x108C2, "Files on the disc are open");
    return rename_disc(d, name) ? 0 : disc_error();
}

typedef struct { u32 *used; int is_new, wrong; } checking;
static int check_one(u32 s, u32 n, const char *path, int is_dir, void *data)
{
    checking *c = data;
    (void)is_dir;
    if (!n || (c->is_new ? new_mark(s, n, c->used) : !old_overlap(s, n))) return 1;
    say(path);
    say_line(" does not fit the map");
    c->wrong = 1;
    return 1;
}
err checkmap_command(const char *s)
{
    char path[256] = "$";
    u32 d = drive_at(&s), copies = 3;
    checking c = { 0, 0, 0 };
    err e = 0;
    if (d == ~0u) return no_disc();
    c.is_new = new_map(d);
    if (c.is_new && (copies = new_copies(d)) != 3) {
        u32 r[11] = { 0 };
        say(copies == 1 ? "The second" : "The first");
        say(" copy of the map is damaged. Write it again (Y/N)? ");
        if ((e = swi(OS_ReadC, r))) return e;
        if (r[10] & CARRY) {
            os(OS_Byte, 126, 0, 0, 0);
            return problem(0x11, "Escape");
        }
        new_line();
        if ((r[0] & 0xDF) == 'Y' && (!new_map(d) || !new_repair())) return disc_error();
    }
    if (!(c.used = get_room(OLD_IDS * 4))) return problem(0x101, "No room in module area");
    mem_set(c.used, 0, OLD_IDS * 4);
    if (!disc_walk(d << 29 | 2, path, path + 1, check_one, &c)) e = disc_error();
    else if (c.is_new && new_unknown(d, c.used)) {
        say_line("The map has space in use that no file has");
        c.wrong = 1;
    }
    give_back(c.used);
    if (e) return e;
    if (c.wrong) return problem(0x108A9, "The map does not fit the directories");
    say_line("The map is good");
    return 0;
}

typedef struct { u32 holder; int found; } search;
static int is_it(u32 s, u32 n, const char *path, int is_dir, void *data)
{
    search *f = data;
    const u32 off = (f->holder - s) & 0x07FFFFFF;   /* the sector in it */
    if ((((s ^ f->holder) & 0x07FFF000) && off >= n) || !n) return 1;
    say(path);
    if (is_dir || off >= n) say(" must be moved");
    else {
        say(" has a defect at offset ");
        say_hex(off << 8, 8);
    }
    new_line();
    f->found = 1;
    return 1;
}
err defect_command(const char *s)
{
    char path[256] = "$";
    u32 d = drive_at(&s), at = 0, digit, spare, holder;
    search f;
    if (d == ~0u) return no_disc();
    if (*s == '&') s++;
    for (digit = 0; (u8)*s > ' '; s++, digit++) {
        u32 c = *s & 0xDF, v = *s >= '0' && *s <= '9' ? (u32)*s - '0' : c - 'A' < 6 ? c - 'A' + 10 : 16;
        if (v > 15 || digit == 8) goto bad;
        at = at << 4 | v;
    }
    if (!digit || at & 0xFF || at >> 8 >= disc_size(d)) goto bad;
    at >>= 8;
    if (!new_map(d)) return problem(0x108D3, "Only discs in E format can have a defect marked");
    holder = new_holder(d, at, &spare);
    if (!holder) return new_defect(at, spare) ? 0 : disc_error();
    if (holder == ~0u) goto bad;
    if ((holder >> 12 & 0x7FFF) == 1) return say_line("This place is marked already"), (err)0;
    if ((holder >> 12 & 0x7FFF) == 2) return problem(0x108D4, "The map or $ is there: the disc must not be used");
    f.holder = holder;
    f.found = 0;
    if (!disc_walk(d << 29 | 2, path, path + 1, is_it, &f)) return disc_error();
    if (!f.found) say_line("Something that no file has is there: see *CheckMap");
    return 0;
bad:
    return problem(0x108A6, "The address is not one of a sector on the disc");
}
