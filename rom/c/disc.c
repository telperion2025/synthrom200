/* SPDX-License-Identifier: Apache-2.0
 * disc.c - files and directories on ADFS discs in drives 0 to 3 (floppy
 * discs), 4 to 6 (hard discs) and 7 (the RAM disc).  Written from the public
 * descriptions of the disc format only.  The old free space map is here, and
 * newmap.c has that of E format; what a file has there gets numbers with
 * NEW_OBJECT as its sectors.
 *
 * A sector number, everywhere in the kernel, is that of 256 bytes on a disc,
 * with the drive in the top three bits.  Sector 2 stands for the root
 * directory of every disc, also of those that have it at sector 4.
 *
 * Old directories have 47 entries and end each name with its attributes in
 * the top bits; new ones have 77 and an attribute byte.  In memory both look
 * like the old ones, at DIR.
 *
 * Called through ../kernel.h, by ../oscalls.h and ../commands.h.
 */
#include "kernel.h"
#include "newmap.h"

#define DRIVE(s)   ((s) & 0xE0000000u)
#define NUMBER(s)  ((s) & 0x1FFFFFFFu)
#define ON(d, s)   ((u32)(d) << 29 | (s))
#define DIR        ((u8 *)0x4400)               /* OC_DIR of ../oscalls.h */
#define INFO       ((dir_info *)0x4D00)         /* OC_DINFO */
#define SCRATCH    ((u8 *)0x4E00)               /* a sector */
#define MAP        ((u8 *)0x3D00)               /* sectors 0 and 1 */
#define CSD        WORD(0x1F90)
#define RAISED     WORD(0x1A08)                 /* how many errors there were */
#define LIBRARY    WORD(0x1FB0)
#define OLD_SIZE   1280u
#define NEW_SIZE   2048u
enum { ENTRY = 26, FIRST = 5, NAME = 10, DIRECTORY = 3, NAMES = 0x100 };
/* Reasons: the errors E_NODISC, E_UNKNOWN and E_ABSENT of ../oscalls.h */
enum { NO_DISC = 1, NOT_KNOWN, NOT_PRESENT };

/* About the directory at DIR; the assembly code reads it, too. */
typedef struct {
    u32 valid, sector, parent, limit, reason, is_new;
    char name[12];
    u32 mapped;                                 /* the disc is in E format */
} dir_info;

/* The directory & stands for, or 0: $; and the one before the current, for
 * *Back.  no_dir: *NoDir, until another one is selected; CSD is then $. */
static struct { u32 urd, previous, no_dir; } H __attribute__((section(".kernel_bss")));

typedef struct { u32 checked; char name[12]; } known;
static known discs[8] __attribute__((section(".kernel_bss")));

/* The names of the last eight discs that were in a drive, in turn */
#define SEEN       ((struct { u32 next; char name[8][11]; } *)0x5D00)
static u8 missing __attribute__((section(".kernel_bss")));      /* the reason for ":?" */

static u32 get3(const u8 *p) { return p[0] | p[1] << 8 | (u32)p[2] << 16; }
static void put3(u8 *p, u32 v) { p[0] = v; p[1] = v >> 8; p[2] = v >> 16; }
static u32 get4(const u8 *p) { return get3(p) | (u32)p[3] << 24; }
static void put4(u8 *p, u32 v) { put3(p, v); p[3] = v >> 24; }
static u32 fold(u32 c) { return c - 'a' < 26 ? c - 32 : c; }
static u32 sectors(u32 bytes) { return (bytes >> 8) + !!(bytes & 0xFF); }

void disc_reset(void)
{
    mem_set(INFO, 0, 0x60);
    mem_set(discs, 0, sizeof discs);
    mem_set(SEEN, 0, sizeof *SEEN);
    mem_set(&H, 0, sizeof H);
    new_map_reset();
}

/* ---- the current directory, 0, the library, 1, and the user's root, 2 ---- */

/* Drive 6 becomes the one of a directory that was kept, if that is on it. */
static u32 back_to(u32 sector, u32 which)
{
    if (sector >> 29 == 6) created_choose(UNIT_OF(which));
    return sector;
}
/* The current directory, chosen */
u32 k_csd(void) { return back_to(CSD ? CSD : 2, UNIT_OF_CSD); }
u32 csd_group(void) { return fs_group(back_to(CSD, UNIT_OF_CSD)); }

void k_set_dir(u32 sector, u32 which)
{
    if (!which) {
        H.previous = CSD;
        UNIT_OF(UNIT_OF_BACK) = UNIT_OF(UNIT_OF_CSD);
        H.no_dir = 0;
    }
    UNIT_OF(which) = CREATED_UNIT;
    if (which == 2) H.urd = sector;
    else if (which) LIBRARY = sector;
    else CSD = sector;
}
u32 k_get_dir(u32 which)
{
    return back_to(which == 2 ? H.urd : which ? LIBRARY : H.no_dir ? 0 : CSD, which);
}
/* For *Cat -> its sector, or "Unset" is printed */
u32 k_shown(u32 which)
{
    if (!which && !CSD) return 2;
    which = k_get_dir(which);
    if (!which) os(OS_Write0, (u32)"\"Unset\"", 0, 0, 0);
    return which;
}
/* The root of the same disc is current, but not selected. */
void no_directory(void)
{
    u32 root = DRIVE(k_csd()) | 2;
    if (!H.no_dir) k_set_dir(root, 0);
    H.no_dir = 1;
}
/* *Back -> 0 if there is nothing to go back to */
int directory_back(void)
{
    if (!H.previous) return 0;
    k_set_dir(back_to(H.previous, UNIT_OF_BACK), 0);
    return 1;
}
void k_mounted(u32 drive)
{
    u32 r[3];
    k_set_dir(drive | 2, 0);
    H.urd = 0;
    /* It is $ after a reset, which counts as none. */
    if ((!LIBRARY || (LIBRARY & 0x1FFFFFFF) == 2) && k_resolve("$.Library", r) && r[2] && ((u8 *)r[2])[DIRECTORY] & 0x80)
        k_set_dir(r[0], 1);
}
/* Is a directory that was kept in that drive? */
static int kept_on(u32 sector, u32 which, u32 drive)
{
    return sector && sector >> 29 == drive && (drive != 6 || UNIT_OF(which) == CREATED_UNIT);
}
void k_dismounted(u32 drive)
{
    if (kept_on(H.urd, UNIT_OF_URD, drive)) H.urd = 0;
    if (kept_on(H.previous, UNIT_OF_BACK, drive)) H.previous = 0;
}
/* The unit was one of a filing system that is gone. */
void directories_forget(u32 group)
{
    static volatile u32 *const place[] = { &LIBRARY, &H.urd, &H.previous };
    u32 i;
    for (i = 0; i < 3; i++)
        if (group == 1 ? *place[i] >> 29 == 7 : *place[i] >> 29 == 6 && UNIT_OF(i + 1) >> 3 == group - 2) *place[i] = 0;
}
/* *Dismount, but for the files */
static int on_drive(u32 i, u32 d);
void k_dismount(u32 drive)
{
    u32 i, r[11];
    for (i = 0; i < 16; i++) if (on_drive(i, drive)) {
        r[0] = 0;
        r[1] = i + 1;
        swi(OS_Find, r);
    }
    if (kept_on(CSD, UNIT_OF_CSD, drive)) CSD = 0;
    if (kept_on(LIBRARY, UNIT_OF_LIB, drive)) LIBRARY = 0;
    k_dismounted(drive);
}
/* Is the directory at sector the current one, or the library? */
u32 k_kept(u32 sector)
{
    u32 d = sector >> 29;
    return (sector == CSD && kept_on(CSD, UNIT_OF_CSD, d)) || (sector == LIBRARY && kept_on(LIBRARY, UNIT_OF_LIB, d));
}

/* ---- directories ---- */

static int named(const u8 *p)                   /* at the sequence number */
{
    return !mem_cmp(p + 1, "Hugo", 4) || !mem_cmp(p + 1, "Nick", 4);
}
/* The first and last bytes tell whether a directory was written completely. */
static int whole(u32 size)
{
    return named(DIR) && !mem_cmp(DIR, DIR + size - 6, 5);
}
static u32 root_of(u32 s) { return s < 5 && s != 3 ? 2 : s; }

/* Where a directory on the same disc as that at DIR really is, */
static u32 on_disc(u32 s)
{
    if (NUMBER(s) != 2 || !INFO->is_new) return s;
    return INFO->mapped ? new_number(s, new_root()) : s + 2;
}
/* and how directories say it */
static u32 address(u32 s)
{
    s = on_disc(s);
    return s & NEW_OBJECT ? new_address(s) : NUMBER(s);
}
/* From such an address -> its sector */
static u32 located(u32 v)
{
    u32 drive = DRIVE(INFO->sector);
    if (!INFO->mapped) return drive | root_of(v);
    return v == new_root() ? drive | 2 : new_number(drive, v);
}

/* Reads it -> 1, 0 if there is none, or -1 if the disc cannot be read. */
static int fetch(u32 real)
{
    if (!cached(1, 0, real, DIR, 5)) return -1;
    if (whole(OLD_SIZE)) return 1;
    if (!named(DIR) || !cached(1, 0, real + 5, DIR + OLD_SIZE, 3)) return 0;
    INFO->is_new = whole(NEW_SIZE);
    return INFO->is_new;
}
/* Attributes: to the names, or from them to the bytes of a new directory. */
static void attributes(int to_names)
{
    u8 *e;
    u32 i, k;
    for (i = 0, e = DIR + FIRST; i < INFO->limit && e[0] & 0x7F; i++, e += ENTRY) {
        u32 a = 0;
        for (k = 0; k < NAME; k++) {
            if (to_names) e[k] = (e[k] & 0x7F) | (k < 7 && e[25] >> k & 1) << 7;
            else {
                a |= (u32)(e[k] >> 7) << k;
                e[k] &= 0x7F;
            }
        }
        if (!to_names) e[25] = a & 0x7F;
    }
}
/* Of the floppy discs, only those of 800K can be in E format; the first look
 * tells the size. */
static int maybe_new(u32 d) { return d < 4 ? floppy_sectors(d) == 3200 : d < 7; }
/* Reads the directory at sector s -> 1, or 0 if there is none. */
static int read_dir(u32 s)
{
    const u8 *tail;
    u32 drive = DRIVE(s), i, root, mapped;
    int found;
    s = drive | root_of(NUMBER(s));
    if (INFO->valid && INFO->sector == s) return 1;
    INFO->valid = INFO->reason = INFO->is_new = 0;
    root = NUMBER(s) == 2;
    mapped = maybe_new(drive >> 29) && new_map(drive >> 29);
    if (!root || !mapped) {
        found = fetch(s);
        /* Without a disc each try takes seconds. */
        if (found < 0 || (!found && !root)) return 0;
        if (!found) {
            mapped = new_map(drive >> 29);
            if (!mapped && fetch(drive | 4) <= 0) return 0;
        }
    }
    if (root && mapped && fetch(new_number(drive, new_root())) <= 0) return 0;
    INFO->mapped = mapped;
    INFO->sector = s;
    INFO->limit = INFO->is_new ? 77 : 47;
    tail = DIR + FIRST + INFO->limit * ENTRY;
    INFO->parent = located(get3(tail + (INFO->is_new ? 3 : 11)));
    tail += INFO->is_new ? 25 : 1;
    for (i = 0; i < NAME && (tail[i] & 0x7F) > ' '; i++) INFO->name[i] = tail[i] & 0x7F;
    INFO->name[i] = 0;
    if (root) mem_copy(INFO->name, "$", 2);
    if (INFO->is_new) attributes(1);
    INFO->sector = s;
    INFO->valid = 1;
    return 1;
}
/* The check byte of a new directory, from the words, then the bytes, of what
 * is in use of it. */
static u32 check_byte(void)
{
    u32 sum = 0, i = 0, end = FIRST;
    while (DIR[end]) end += ENTRY;
#define ADD(v) sum = (v) ^ (sum >> 13 | sum << 19)
    for (; i + 4 <= end; i += 4) ADD(get4(DIR + i));
    for (; i < end; i++) ADD(DIR[i]);
    /* Not the byte that ends a full directory, though it is in use: real
     * discs leave it out. */
    for (i = 2008; i < NEW_SIZE - 4; i += 4) ADD(get4(DIR + i));
#undef ADD
    sum ^= sum >> 16;
    return (sum ^ sum >> 8) & 0xFF;
}
/* Writes DIR to sector s, with the next sequence number. */
static int write_dir(u32 s)
{
    u32 size = INFO->is_new ? NEW_SIZE : OLD_SIZE, seq = DIR[0] + 1, ok;
    if ((seq & 15) > 9) seq += 6;               /* decimal */
    if (seq > 0x99) seq = 0;
    DIR[0] = DIR[size - 6] = seq;
    s = DRIVE(s) | root_of(NUMBER(s));
    if (INFO->is_new) attributes(0);
    DIR[size - 1] = INFO->is_new ? check_byte() : 0;
    ok = k_hard(1, on_disc(s), DIR, size / 256);
    if (INFO->is_new) attributes(1);
    INFO->sector = s;
    INFO->valid = ok;
    return ok;
}

/* The order of two names of entries. */
static int compare(const u8 *a, const u8 *b)
{
    u32 i, x, y;
    for (i = 0; i < NAME; i++) {
        x = fold(a[i] & 0x7F), y = fold(b[i] & 0x7F);
        if (x <= ' ') x = 0;
        if (y <= ' ') y = 0;
        if (x != y) return x < y ? -1 : 1;
        if (!x) break;
    }
    return 0;
}
/* Name s, up to a full stop -> the name of an entry, keeping its attributes. */
static void set_name(u8 *e, const char *s)
{
    u32 i, end = 0;
    for (i = 0; i < NAME; i++) {
        u32 c = end ? 0 : (u8)s[i];
        if (!end && (c <= ' ' || c == '.')) c = 13, end = 1;
        e[i] = (e[i] & 0x80) | c;
    }
}
/* Puts an entry in its place in the directory at DIR and writes that. */
static int insert(const u8 *entry)
{
    u8 *e = DIR + FIRST, *end = e;
    u8 *last = e + (INFO->limit - 1) * ENTRY;
    while (end <= last && *end) end += ENTRY;
    if (end > last) return 0;
    while (e < end && compare(e, entry) < 0) e += ENTRY;
    mem_copy(e + ENTRY, e, end - e);
    if (end < last) end[ENTRY] = 0;
    mem_copy(e, entry, ENTRY);
    return write_dir(INFO->sector);
}
static int drop(u8 *e)
{
    u8 *end = DIR + FIRST + INFO->limit * ENTRY;
    mem_copy(e, e + ENTRY, end - e - ENTRY);
    mem_set(end - ENTRY, 0, ENTRY);
    return write_dir(INFO->sector);
}
static u32 start(const u8 *e)
{
    u32 v = get3(e + 22);
    return INFO->mapped ? new_start(INFO->sector, v, get4(e + 18)) : DRIVE(INFO->sector) | v;
}

/* ---- the free space map ---- */

static u32 map_check(const u8 *p)
{
    u32 sum = 255, i;
    for (i = 255; i--; ) {
        if (sum > 255) sum = (sum + 1) & 0xFF;
        sum += p[i];
    }
    return sum & 0xFF;
}
static int read_map(u32 drive)
{
    if (!k_hard(0, drive, MAP, 2)) return 0;
    if (maybe_new(drive >> 29) && new_map(drive >> 29)) {
        new_map_as_old(MAP);
        MAP[0xFF] = map_check(MAP);
        MAP[0x1FF] = map_check(MAP + 0x100);
    }
    return 1;
}
static int map_good(void)
{
    return map_check(MAP) == MAP[0xFF] && map_check(MAP + 0x100) == MAP[0x1FF]
        && MAP[0x1FE] <= 246;
}
static int write_map(u32 drive)
{
    MAP[0xFF] = map_check(MAP);
    MAP[0x1FF] = map_check(MAP + 0x100);
    return k_hard(1, drive, MAP, 2);
}
/* Entries from i on move by n entries, 1 or -1. */
static void move_free(u32 i, int n)
{
    u32 end = MAP[0x1FE], k;
    for (k = 0; k < 2; k++) {
        u8 *p = MAP + k * 0x100;
        if (n > 0) mem_copy(p + i + 3, p + i, end - i);
        else mem_copy(p + i, p + i + 3, end - i - 3);
    }
    MAP[0x1FE] = end + n * 3;
}
#define START(i)  (MAP + (i))
#define LENGTH(i) (MAP + 0x100 + (i))

/* On an 800K floppy disc everything starts at a block of 1024 bytes, and on
 * others with larger sectors at one of those: the end of
 * n sectors is the end of a block. */
static u32 whole_blocks(u32 drive, u32 n)
{
    u32 step = drive >> 29 < 4 && get3(MAP + 0xFC) == 3200 ? 4 : drive >> 29 == 6 ? created_step() : 1;
    return (n + step - 1) & -step;
}
/* n sectors on the disc in that drive, the first that fit, or those at sector
 * at -> the first of them, or 0. */
static u32 allocate(u32 drive, u32 n, u32 at)
{
    u32 i, s, len;
    if (n && new_map(drive >> 29))
        return at ? new_extend(drive | at, n) : new_allocate(drive >> 29, n);
    if (!n || !read_map(drive) || !map_good()) return 0;
    n = whole_blocks(drive, at + n);
    s = whole_blocks(drive, at);
    if (n == s) return drive | at;              /* the block has room */
    n -= s;
    at = s;
    for (i = 0; i < MAP[0x1FE]; i += 3) {
        s = get3(START(i)), len = get3(LENGTH(i));
        if (len < n || (at && s != at)) continue;
        put3(START(i), s + n);
        put3(LENGTH(i), len - n);
        if (len == n) move_free(i, -1);
        return write_map(drive) ? drive | s : 0;
    }
    return 0;
}
/* Files of the directory at DIR, or it itself, can share an object. */
static int in_use(u32 sector)
{
    const u32 id = new_address(sector) >> 8;
    u32 i;
    const u8 *e = DIR + FIRST;
    if (!INFO->valid || new_address(on_disc(INFO->sector)) >> 8 == id) return 1;
    for (i = 0; i < INFO->limit && e[0] & 0x7F; i++, e += ENTRY)
        if (get3(e + 22) >> 8 == id) return 1;
    return 0;
}
static int release(u32 sector, u32 n)
{
    u32 drive = DRIVE(sector), s = NUMBER(sector), i;
    int before, after;
    if (!n) return 1;
    if (sector & NEW_OBJECT) {
        if (!new_map(drive >> 29)) return 0;
        return (sector & NEW_SHARED && in_use(sector)) || new_release(sector);
    }
    if (!read_map(drive) || !map_good()) return 0;
    n = whole_blocks(drive, s + n);
    s = whole_blocks(drive, s);
    if (n == s) return 1;
    n -= s;
    for (i = 0; i < MAP[0x1FE] && get3(START(i)) < s; i += 3) ;
    before = i && get3(START(i - 3)) + get3(LENGTH(i - 3)) == s;
    after = i < MAP[0x1FE] && s + n == get3(START(i));
    if (before) {
        n += get3(LENGTH(i - 3));
        if (after) {
            n += get3(LENGTH(i));
            move_free(i, -1);
        }
        put3(LENGTH(i - 3), n);
    } else {
        if (after) n += get3(LENGTH(i));
        else if (MAP[0x1FE] >= 246) return 0;
        else move_free(i, 1);
        put3(START(i), s);
        put3(LENGTH(i), n);
    }
    return write_map(drive);
}

/* A map and an empty root directory on a disc that has none -> 1, or 0.
 * is_new: 0 = an old directory, 1 = a new one, 2 = that and a new map. */
int new_disc(u32 d, u32 total, u32 is_new, const char *name)
{
    u32 drive = ON(d, 0), i, used = is_new ? 12 : 7, size = is_new ? NEW_SIZE : OLD_SIZE;
    u8 *tail;
    INFO->valid = 0;
    new_map_forget(d);
    INFO->mapped = is_new == 2;
    if (is_new == 2) {
        if (!new_map_create(d, name)) return 0;
        is_new = 1;
        goto root;
    }
    mem_set(MAP, 0, 512);
    for (i = 0; name[i] && i < 10; i++) MAP[(i & 1 ? 0x1F6 : 0xF7) + i / 2] = name[i];
    put3(START(0), used);                       /* after the map and $ */
    put3(LENGTH(0), total - used);
    MAP[0x1FE] = 3;
    put3(MAP + 0xFC, total);
    MAP[0x1FB] = TICKS;                         /* tells it from others */
    MAP[0x1FC] = TICKS >> 8;
    if (!write_map(drive)) return 0;
root:
    mem_set(DIR, 0, size);
    mem_copy(DIR + 1, is_new ? "Nick" : "Hugo", 4);
    mem_copy(DIR + size - 5, DIR + 1, 4);
    INFO->is_new = is_new;
    INFO->limit = is_new ? 77 : 47;
    tail = DIR + FIRST + INFO->limit * ENTRY;
    put3(tail + (is_new ? 3 : 11), address(drive | 2)); /* its parent, */
    set_name(tail + (is_new ? 6 : 14), "$");    /* title */
    set_name(tail + (is_new ? 25 : 1), "$");    /* and name */
    i = write_dir(drive | 2);
    INFO->valid = 0;
    return i;
}
/* The disc in a floppy drive is another one from now on. */
void disc_changed(u32 d)
{
    INFO->valid = 0;
    new_map_forget(d);
    discs[d].checked = 0;
    if (CSD >> 29 == d) CSD = ON(d, 2);
    if (LIBRARY && LIBRARY >> 29 == d) LIBRARY = ON(d, 2);
    k_dismounted(d);
}
/* Sectors of it were, without those who keep some in memory. */
void disc_written(u32 d)
{
    if (INFO->sector >> 29 == d) INFO->valid = 0;
    new_map_forget(d);
}
/* The sector its root directory is at, with an old map */
u32 disc_root(u32 d) { return read_dir(ON(d, 2)) && INFO->is_new ? 4 : 2; }
/* Is a file on it open?  The slots are OC_SLOTS and OC_FILES of ../oscalls.h. */
static int on_drive(u32 i, u32 d)
{
    return WORD(0x5100 + 16 * i) && WORD(0x5104 + 16 * i) == 0x3700
        && WORD(0x5304 + 32 * i) >> 29 == d && (d != 6 || FILE_UNIT(i) == CREATED_UNIT);
}
int disc_in_use(u32 d)
{
    u32 i;
    for (i = 0; i < 16; i++) if (on_drive(i, d)) return 1;
    return 0;
}
/* *NameDisc */
int rename_disc(u32 drive, const char *name)
{
    char to[10];
    u32 i;
    mem_set(to, 0, sizeof to);
    mem_copy(to, name, str_len(name));
    if (!read_map(ON(drive, 0)) || !map_good()) return 0;
    discs[drive].checked = 0;
    if (new_map(drive)) return new_name(to);
    for (i = 0; i < 10; i++) MAP[(i & 1 ? 0x1F6 : 0xF7) + i / 2] = to[i];
    return write_map(ON(drive, 0));
}
/* *Title: that of the directory at DIR, which is in use then */
int set_title(u32 dir, const char *title, u32 n)
{
    u8 *to;
    if (!read_dir(dir)) return 0;
    to = DIR + FIRST + INFO->limit * ENTRY + (INFO->is_new ? 6 : 14);
    mem_set(to, 0, 19);
    mem_copy(to, title, n);
    if (n < 19) to[n] = 13;
    return write_dir(dir);
}

/* ---- *CheckMap and *Defect ---- */

/* Goes through everything in directory dir, which is called path up to end, and
 * calls f with the sector, the length and the path of each -> 0 if a directory
 * cannot be read, or once f gives 0. */
int disc_walk(u32 dir, char *path, char *end, int (*f)(u32, u32, const char *, int, void *), void *data)
{
    u32 i, k, s, length;
    int is_dir;
    char *to;
    for (i = 0; ; i++) {
        u8 *e = DIR + FIRST + i * ENTRY;
        if (!read_dir(dir)) return 0;
        if (i == INFO->limit || !(*e & 0x7F)) return 1;
        s = start(e);
        length = get4(e + 18);
        is_dir = e[DIRECTORY] >> 7;
        to = end;
        *to++ = '.';
        for (k = 0; k < NAME && (e[k] & 0x7F) > ' '; k++) *to++ = e[k] & 0x7F;
        *to = 0;
        if (!f(s, sectors(length), path, is_dir, data)) return 0;
        if (is_dir && to - path < 230 && !disc_walk(s, path, to, f, data)) return 0;
    }
}
/* n sectors of an old map from s on: are some of them free? */
int old_overlap(u32 s, u32 n)
{
    u32 i;
    if (!read_map(DRIVE(s)) || !map_good()) return 1;
    s = NUMBER(s);
    if (s + n > get3(MAP + 0xFC)) return 1;
    for (i = 0; i < MAP[0x1FE]; i += 3)
        if (get3(START(i)) < s + n && s < get3(START(i)) + get3(LENGTH(i))) return 1;
    return 0;
}
/* Sectors, or 0 if there is no disc */
u32 disc_size(u32 d) { return read_map(ON(d, 0)) && map_good() ? get3(MAP + 0xFC) : 0; }

/* The RAM disc has that many sectors now; make: it is a new disc.  A map that
 * is damaged makes it one, too. */
void disc_in_memory(u32 sectors, int make)
{
    const u32 drive = ON(7, 0);
    u32 old, last, i;
    INFO->valid = 0;
    if (!make) {
        read_map(drive);
        old = get3(MAP + 0xFC);
        make = !map_good() || old < 12;
    }
    if (make) { new_disc(7, sectors, 1, "RamDisc0"); return; }
    if (sectors == old) return;
    put3(MAP + 0xFC, sectors);
    last = MAP[0x1FE] - 3;
    if (MAP[0x1FE] && get3(START(last)) + get3(LENGTH(last)) == old) {
        i = sectors - get3(START(last));
        put3(LENGTH(last), i);
        if (!i) MAP[0x1FE] -= 3;
    } else if (MAP[0x1FE] < 246) {
        put3(START(last + 3), old);
        put3(LENGTH(last + 3), sectors - old);
        MAP[0x1FE] += 3;
    }
    write_map(drive);
}
/* How many sectors a disc needs if all after the last file is left out, 0 if
 * it has no files. */
u32 disc_least(u32 drive)
{
    u32 total, last;
    if (!read_map(ON(drive, 0)) || !map_good()) return ~0u >> 8;
    total = get3(MAP + 0xFC);
    last = MAP[0x1FE] - 3;
    if (!MAP[0x1FE] || get3(START(last)) + get3(LENGTH(last)) != total) return total;
    return get3(START(last)) == 12 ? 0 : get3(START(last));
}

/* ---- names of discs ---- */

/* Where that name, of n characters, is in SEEN, or -1 */
static int seen(const char *s, u32 n)
{
    u32 i, k;
    for (i = 0; i < 8; i++) {
        const char *name = SEEN->name[i];
        for (k = 0; k < n && fold((u8)name[k]) == fold((u8)s[k]); k++) ;
        if (k == n && !name[n]) return i;
    }
    return -1;
}
/* Looks at the disc in a drive -> 1, or 0 if there is none. */
static int identify(u32 d)
{
    known *k = &discs[d];
    u32 i, c;
    k->name[0] = 0;
    if (!read_map(ON(d, 0)) || !map_good()) return 0;
    for (i = 0; i < 10; i++) {
        c = MAP[(i & 1 ? 0x1F6 : 0xF7) + i / 2] & 0x7F;
        if (c <= ' ') break;
        k->name[i] = c;
    }
    k->name[i] = 0;
    k->checked = TICKS | 1;
    if (*k->name && seen(k->name, i) < 0) {
        mem_copy(SEEN->name[SEEN->next], k->name, i + 1);
        SEEN->next = (SEEN->next + 1) & 7;
    }
    return 1;
}
const char *disc_called(u32 d)
{
    if (!discs[d].checked) identify(d);
    return discs[d].name;
}
static int is_called(u32 d, const char *s, u32 n, int trust)
{
    known *k = &discs[d];
    u32 i;
    /* Floppy discs may have been changed since they were last looked at. */
    if (!trust || !k->checked || (d < 4 && TICKS - k->checked > 200)) {
        if (trust) return 0;
        if (!identify(d)) return 0;
    }
    if (str_len(k->name) != n) return 0;
    for (i = 0; i < n; i++) if (fold((u8)k->name[i]) != fold((u8)s[i])) return 0;
    return 1;
}
/* The drive called s, of n characters: a number or the name of its disc.  ram:
 * the group; the RAM disc is drive 0 of its own. */
static int find_drive(const char *s, u32 n, u32 ram)
{
    static const u8 order[] = { 4, 5, 0, 1, 2, 3 };
    u32 i, here = CSD >> 29;
    if (ram == 1) return hard_ready(7) && ((n == 1 && *s == '0') || is_called(7, s, n, 0)) ? 7 : -1;
    i = *s - '0';
    if (ram) {
        if (n == 1 && i < 8) return created_choose_drive(ram, i) && (i < 4 || created_ready()) ? 6 : -1;
        if (!n || n > NAME) return -1;
        for (i = 8; i--; )
            if (created_choose_drive(ram, i) && created_ready() && is_called(6, s, n, 0)) return 6;
        return -1;
    }
    /* 7 is in names that k_name has made. */
    if (n == 1 && i < 8) return i < 4 || (i != 6 && hard_ready(i)) ? (int)i : -1;
    if (!n || n > NAME) return -1;
    for (i = 0; i < 6; i++) if (is_called(i, s, n, 1)) return i;
    if (here < 6 && is_called(here, s, n, 0)) return here;
    for (i = 0; i < sizeof order; i++)
        if (order[i] != here && ((u32)order[i] - 2 > 1 || order[i] < config_floppies()) && is_called(order[i], s, n, 0)) return order[i];
    return -1;
}
/* The same, but asks for a disc that is in no drive: programs with OS_UpCall 1
 * or 2, and then, in the desktop, the user -> -1 if it does not come */
static int wanted(const char *s, u32 n, u32 ram)
{
    char name[NAME + 1];
    u32 r[11], i, count, why, errors = RAISED, irqs;
    int d = find_drive(s, n, ram), more = 1;
    missing = NO_DISC;
    if (d >= 0 || n > NAME || !n || (n == 1 && (u32)(*s - '0') < 10)) return d;
    mem_copy(name, s, n);
    name[n] = 0;
    why = seen(name, n) < 0 ? NOT_KNOWN : NOT_PRESENT;
    irqs = irqs_off();
    irqs_back(irqs & ~0x08000000);              /* it can take long */
    for (count = 0; d < 0 && more; count++) {
        r[0] = why == NOT_PRESENT ? 1 : 2;
        r[1] = ram > 1 ? created_number(ram) : ram ? 23 : 8;     /* the filing system */
        r[2] = (u32)name;
        r[3] = ~0u;
        r[4] = count;
        r[5] = 0x7FFFFFFF;                      /* nothing tells of another disc */
        r[6] = (u32)"disc";
        swi(OS_UpCall, r);
        if (r[0] - 1 < 2) r[0] = ram ? ~0u : ask_for_disc(name);
        more = !r[0];
        if (!more) break;
        for (i = 0; i < 4; i++) {
            discs[i].checked = 0;
            disc_written(i);
            floppy_error(i);
        }
        d = find_drive(s, n, ram);
    }
    r[0] = 4;                                   /* the search ends */
    swi(OS_UpCall, r);
    irqs_back(irqs);
    RAISED = errors;                            /* not those on the way */
    missing = why;
    return d;
}
enum { NO_SYSTEM = 0x100 };
/* The filing system, as fs_group gives it, of a name which has a colon after it.
 * Without one it is the current one. */
static u32 on_ram(const char *s)
{
    u32 i;
    for (i = 0; i < 4; i++) if (fold((u8)s[i]) != (u8)"RAM:"[i]) break;
    if (i == 4) return 1;
    for (i = 0; i < 5; i++) if (fold((u8)s[i]) != (u8)"ADFS:"[i]) break;
    if (i == 5) return 0;
    for (i = 0; fold((u8)s[i]) - 'A' < 26; i++) ;
    if (!i || s[i] != ':') return csd_group();
    i = created_called(s, i);
    return i ? i : NO_SYSTEM;
}

/* Copies the name of an object at s to to, without that of the filing system
 * and with the number of a drive for a disc: ":4.$.Dir.File".  ":<" and ":="
 * stand for the current directories of the filing systems.  The drives of those
 * of created.c are 0x80 + their unit, and their current directories 0xBE + their
 * group. */
void k_name(const char *s, char *to)
{
    const char *p, *colon = 0, *end = to + 0x7F;
    u32 ram;
    int d;
    for (p = s; (u8)*p > ' '; p++) if (*p == ':') colon = p;
    if (colon) {
        p = colon + 1;
        ram = on_ram(s);
        if (colon == s || colon[-1] == ':') {
            for (s = p; (u8)*p > ' ' && *p != '.'; p++) ;
            if (p - s == 1 && ((u32)(*s - '<') < 4 || (u32)((u8)*s - 0x80) < 0x48)) {   /* one of these, or ":?" */
                *to++ = ':';
                while ((u8)*s > ' ' && to < end) *to++ = *s++;
                *to = 0;
                return;
            }
            missing = NO_DISC;
            d = ram == NO_SYSTEM ? -1 : wanted(s, p - s, ram);
            *to++ = ':';
            *to++ = d < 0 ? '?' : d == 6 ? 0x80 + CREATED_UNIT : '0' + d;
            if (*p != '.') {
                mem_copy(to, ".$", 3);
                return;
            }
        } else if (ram != csd_group()) {
            /* A file of a filing system that is not there does not exist: programs
             * ask for some, to see if there are any. */
            missing = ram == NO_SYSTEM ? 0 : NO_DISC;
            mem_copy(to, ":?.", 4);
            if (!ram || (ram == 1 && hard_ready(7))) to[1] = '<' + ram;
            else if (created_there(ram)) to[1] = 0xBE + ram;
            to += 2;
            if ((u8)*p > ' ') *to++ = '.';
        } else if ((u8)*p <= ' ')
            *to++ = '@';
        s = p;
    }
    else if (fs_is_none()) {
        missing = NO_DISC;
        mem_copy(to, ":?.", 3);
        to += 3;
    }
    while ((u8)*s > ' ' && to < end) *to++ = *s++;
    *to = 0;
}
/* The error after k_drive or disc_find did not find one */
const oserror *disc_missing(void)
{
    static const struct { u32 number; char text[17]; } e[3] = {
        { 0x108D4, "Disc not found" }, { 0x108D4, "Disc not known" }, { 0x108D5, "Disc not present" } };
    u32 why = INFO->reason;
    return (const oserror *)&e[why ? why - 1 : 0];
}
/* The argument of *Free and others -> sector 0 of that drive, or 1. */
u32 k_drive(const char *s)
{
    const char *p, *from = s;
    int d;
    for (p = s; (u8)*p > ' '; p++) if (*p == ':') from = p + 1;
    if (p == from) {
        u32 ram = from == s ? csd_group() : on_ram(s);
        if (ram == csd_group()) return DRIVE(CSD);
        if (ram == NO_SYSTEM) return 1;
        return ram == 1 && !hard_ready(7) ? 1 : DRIVE(other_directory(ram));
    }
    missing = NO_DISC;
    d = on_ram(s) == NO_SYSTEM ? -1 : wanted(from, p - from, on_ram(s));
    INFO->reason = d < 0 ? missing : 0;
    return d < 0 ? 1 : ON(d, 0);
}
/* The drive that s, with or without a filing system and a colon, names; if there
 * is nothing after the colon, the one in use -> -1 if there is none */
int disc_find(const char *s, u32 ram)
{
    int d;
    const char *p, *from = s;
    for (p = s; (u8)*p > ' '; p++) if (*p == ':') from = p + 1;
    if (p == from) return ram == 1 && !hard_ready(7) ? -1 : (int)((csd_group() == ram ? CSD : other_directory(ram)) >> 29);
    d = wanted(from, p - from, ram);
    INFO->reason = d < 0 ? missing : 0;
    return d;
}
/* What the disc in a drive says to do with !Boot: 0 = nothing, also if there
 * is no disc, 1 = load it, 2 = run it, 3 = take commands from it. */
u32 disc_option(u32 drive)
{
    return identify(drive) && read_map(ON(drive, 0)) ? MAP[0x1FD] & 3 : 0;
}
/* Sets that. */
u32 k_set_option(u32 sector, u32 option)
{
    if (!read_map(DRIVE(sector)) || !map_good()) return 0;
    if (new_map(sector >> 29)) return new_option(option);
    MAP[0x1FD] = option;
    return write_map(DRIVE(sector));
}
/* The map of the disc that sector is on -> MAP */
u32 k_disc_map(u32 sector) { return read_map(DRIVE(sector)); }
/* The name of the disc that sector is on. */
u32 k_disc_name(u32 sector, char *to)
{
    u32 d = sector >> 29;
    if (!identify(d)) return 0;
    if (discs[d].name[0]) mem_copy(to, discs[d].name, str_len(discs[d].name) + 1);
    else to[0] = '0' + d, to[1] = 0;
    return 1;
}

/* ---- objects ---- */

static int matches(const char *s, const char *end, const u8 *e, u32 i)
{
    for (; s < end; s++, i++) {
        u32 c = i < NAME ? e[i] & 0x7F : 0;
        if (*s == '*') {
            for (; ; i++) {
                if (matches(s + 1, end, e, i)) return 1;
                if (i >= NAME || (e[i] & 0x7F) <= ' ') return 0;
            }
        }
        if (c <= ' ' || (*s != '#' && fold((u8)*s) != fold(c))) return 0;
    }
    return i >= NAME || (e[i] & 0x7F) <= ' ';
}
/* Finds the object s.  r[0] = its sector, r[1] = its length, r[2] = its entry
 * in the directory at DIR, or 0 if it has none: $ and others.  Returns 1, or
 * 0 if there is none: INFO->valid is then 0 if a disc could not be read. */
u32 k_resolve(const char *s, u32 *r)
{
    const char *p;
    u32 at = *s == ':' ? 2 : k_csd(), i;
    u8 *e = 0;
    if (*s == ':') {
        if (s[1] == '?') {
            if (!missing && read_dir(k_csd())) return 0;
            INFO->valid = 0;
            INFO->reason = missing ? missing : NO_DISC;
            return 0;
        }
        i = (u8)s[1];
        if (i >= 0x80 && i < 0xC0) created_choose(i & 0x3F), at = ON_CREATED | 2;
        else at = i >= 0xC0 ? other_directory(i - 0xBE) : i >= '<' ? other_directory(i - '<') : ON(i - '0', 2);
        s += 2;
        if (*s == '.') s++;
        if (!*s) {                              /* the directory itself */
            r[0] = at;
            r[1] = OLD_SIZE;
            r[2] = 0;
            return 1;
        }
    }
    for (;; s = p + 1) {
        for (p = s; *p && *p != '.'; p++) ;
        if (p == s) return 0;
        if (e) {                                /* the last one: a directory? */
            if (!(e[DIRECTORY] & 0x80)) return 0;
            at = start(e);
        }
        e = 0;
        if (p == s + 1 && *s == '$') at = DRIVE(at) | 2;
        else if (p == s + 1 && *s == '&') at = H.urd ? back_to(H.urd, UNIT_OF_URD) : DRIVE(at) | 2;
        else if (*s == '@') at = k_csd();
        else if (*s == '%') at = LIBRARY ? back_to(LIBRARY, UNIT_OF_LIB) : 2;
        else {
            if (!read_dir(at)) return 0;
            if (p == s + 1 && *s == '^') at = INFO->parent;
            else {
                e = DIR + FIRST;
                for (i = 0; ; i++, e += ENTRY) {
                    if (i == INFO->limit || !(*e & 0x7F)) return 0;
                    if (matches(s, p, e, 0)) break;
                }
            }
        }
        if (!*p) break;
    }
    r[0] = e ? start(e) : at;
    r[1] = e ? get4(e + 18) : OLD_SIZE;
    r[2] = (u32)e;
    return 1;
}
u32 k_read_dir(u32 sector) { return read_dir(sector ? sector : k_csd()); }
u32 k_write_dir(u32 sector) { return write_dir(sector); }
u32 k_address(u32 sector) { return sector ? address(sector) : 0; }  /* as in the directory at DIR */
u32 k_allocate(u32 n, u32 dir) { return allocate(DRIVE(dir), n, 0); }
/* For OS_GBPB: whole sectors between p and the pointer of the file of a slot, up
 * to n bytes, in one go -> how many, or 0: then the way for a few bytes finds
 * what is wrong.  slot is at OC_SLOTS of ../oscalls.h; also used are OC_STARTS,
 * OC_FILES and the number of the buffered sector, which is on the disc. */
u32 k_run(u32 write, u32 *slot, u8 *p, u32 n)
{
    const u32 i = ((u32)slot - 0x5100) >> 4, at = slot[3];
    u32 *record = (u32 *)(0x5300 + 32 * i), s = WORD(0x5200 + 8 * i) + (at >> 8);
    const u32 end = write ? record[2] << 8 : slot[2];
    if (slot[1] != 0x3700 || at >= end) return 0;
    if (n > end - at) n = end - at;
    n >>= 8;
    if (n < 2 || !k_hard(write, s, p, n)) return 0;
    slot[3] = at + (n << 8);
    if (write) {
        if (WORD(0x7E40) - 1 - s < n) WORD(0x7E40) = 0;
        slot[0] = 1;
        record[0] = 3;                          /* changed */
        if (slot[3] > slot[2]) slot[2] = slot[3];
    }
    return n << 8;
}
u32 k_extend(u32 n, u32 at) { return allocate(DRIVE(at), n, NUMBER(at)); }
u32 k_release(u32 sector, u32 n) { return release(sector, n); }

static int add(u32 dir, const char *name, u32 load, u32 exec, u32 len, u32 sector,
               int is_dir)
{
    u8 e[ENTRY];
    mem_set(e, 0, ENTRY);
    e[0] = e[1] = 0x80;                         /* may be read and written */
    if (is_dir) e[DIRECTORY] = 0x80;
    set_name(e, name);
    put4(e + 10, load);
    put4(e + 14, exec);
    put4(e + 18, len);
    if (!read_dir(dir)) return 0;
    put3(e + 22, address(sector));
    return insert(e);
}
/* Saves range[0] to range[1] as name in the current directory. */
u32 k_save(const char *name, u32 load, u32 exec, const u32 *range)
{
    u32 dir = k_csd(), len = range[1] - range[0], n = sectors(len), at = 0;
    const u8 *from = (const u8 *)range[0];
    u32 ok = 1;
    if (n) {
        at = allocate(DRIVE(dir), n, 0);
        if (!at) return 0;
        ok = k_hard(1, at, (u8 *)from, len >> 8);
        if (ok && len & 0xFF) {
            mem_set(SCRATCH, 0, 256);
            mem_copy(SCRATCH, from + (len & ~0xFFu), len & 0xFF);
            ok = k_hard(1, at + n - 1, SCRATCH, 1);
        }
    }
    if (ok && add(dir, name, load, exec, len, at, 0)) return 1;
    release(at, n);
    return 0;
}
u32 k_delete(const char *name)
{
    u32 r[3];
    if (!k_resolve(name, r) || !r[2]) return 0;
    if (((u8 *)r[2])[DIRECTORY] & 0x80) {       /* only if it is empty */
        if (!k_hard(0, r[0], SCRATCH, 1) || SCRATCH[FIRST]) return 0;
    }
    return drop((u8 *)r[2]) && release(r[0], sectors(r[1]));
}
u32 k_mkdir(const char *name)
{
    u32 dir = k_csd(), size, at;
    u8 *tail, *title;
    if (!read_dir(dir)) return 0;
    size = INFO->is_new ? NEW_SIZE : OLD_SIZE;
    at = allocate(DRIVE(dir), size / 256, 0);
    if (!at) return 0;
    INFO->valid = 0;
    mem_set(DIR, 0, size);
    mem_copy(DIR + 1, INFO->is_new ? "Nick" : "Hugo", 4);
    mem_copy(DIR + size - 5, DIR + 1, 4);
    tail = DIR + FIRST + INFO->limit * ENTRY;
    set_name(tail + (INFO->is_new ? 25 : 1), name);
    title = tail + (INFO->is_new ? 6 : 14);
    set_name(title, name);
    put3(tail + (INFO->is_new ? 3 : 11), address(dir));
    if (write_dir(at)) {
        INFO->valid = 0;
        if (add(dir, name, 0, 0, size, at, 1)) return 1;
    }
    INFO->valid = 0;
    release(at, size / 256);
    return 0;
}
/* Gives the directory at sector s its name and parent. */
static int set_place(u32 s, const char *name, u32 parent)
{
    u8 *tail;
    if (!read_dir(s)) return 0;
    INFO->valid = 0;                            /* until it is read again */
    tail = DIR + FIRST + INFO->limit * ENTRY;
    set_name(tail + (INFO->is_new ? 25 : 1), name);
    put3(tail + (INFO->is_new ? 3 : 11), address(parent));
    return write_dir(s) && !(INFO->valid = 0);
}
/* Is directory s the directory top or in it? */
static int inside(u32 s, u32 top)
{
    u32 depth = 0;
    for (; s != top; s = INFO->parent)
        if (NUMBER(s) == 2) return 0;
        else if (depth++ == 100 || !read_dir(s)) break;
    return 1;
}
/* Are a and b names of the same object?  into: or is the directory b in a? */
int disc_same(const char *a, const char *b, int into)
{
    u32 p[3], q[3], in, unit;
    char name[0x84];
    k_name(a, name);
    if (!k_resolve(name, p)) return 0;
    in = INFO->sector;
    unit = CREATED_UNIT;
    k_name(b, name);
    if (!k_resolve(name, q) || (q[0] >> 29 == 6 && CREATED_UNIT != unit)) return 0;
    return into ? inside(q[0], p[0]) : in == INFO->sector && p[2] == q[2];
}
/* For *Copy: would b be in the directory a? -> 0, 1 if there is no such place, or
 * 2: it would */
u32 k_goes_inside(const char *a, const char *b)
{
    u32 r[3], top, unit;
    char name[0x84], *p, *leaf = 0;
    k_name(a, name);
    if (!k_resolve(name, r)) return 1;
    top = r[0];
    unit = CREATED_UNIT;
    k_name(b, name);
    for (p = name; *p; p++) if (*p == '.') leaf = p;
    if (leaf) *leaf = 0;
    if (!k_resolve(leaf ? name : "@", r)) return 1;
    return (r[0] >> 29 != 6 || CREATED_UNIT == unit) && inside(r[0], top) ? 2 : 0;
}
/* Gives an object a new name, which can be in another directory of the same
 * disc. */
u32 k_rename(const char *old, const char *new)
{
    u32 r[3], dir, from, at, unit;
    const char *p, *leaf = new;
    char path[0x80];
    u8 e[ENTRY];
    for (p = new; *p; p++) if (*p == '.') leaf = p + 1;
    if (leaf == p || p - leaf > NAME) return 0;
    if (!k_resolve(old, r) || !r[2]) return 0;
    mem_copy(e, (u8 *)r[2], ENTRY);
    from = INFO->sector;
    at = r[0];
    unit = CREATED_UNIT;
    dir = k_csd();
    if (leaf != new) {
        mem_copy(path, new, leaf - new - 1);
        path[leaf - new - 1] = 0;
        if (!k_resolve(path, r)) return 0;
        if (r[2] && !(((u8 *)r[2])[DIRECTORY] & 0x80)) return 0;
        dir = r[0];
    }
    dir = DRIVE(dir) | root_of(NUMBER(dir));
    if (DRIVE(dir) != DRIVE(from) || (dir >> 29 == 6 && CREATED_UNIT != unit)) return 0;
    if (k_resolve(new, r) && r[2] &&            /* in use by another one? */
        (INFO->sector != from || compare((u8 *)r[2], e))) return 0;
    if (dir != from && e[DIRECTORY] & 0x80 && inside(dir, at)) return 0;
    if (dir == from) {
        u8 *end;
        if (!k_resolve(old, r)) return 0;
        end = DIR + FIRST + (INFO->limit - 1) * ENTRY;
        mem_copy((u8 *)r[2], (u8 *)r[2] + ENTRY, end - (u8 *)r[2]);
        mem_set(end, 0, ENTRY);
        INFO->valid = 0;                        /* unless it is written */
        set_name(e, leaf);
        if (!insert(e)) return 0;
    } else {
        set_name(e, leaf);
        if (!read_dir(dir) || !insert(e)) return 0;
        if (!k_resolve(old, r) || !drop((u8 *)r[2])) return 0;
    }
    return !(e[DIRECTORY] & 0x80) || set_place(at, leaf, dir);
}

/* ---- *Compact ---- */

void *get_room(u32 n);                          /* wimp.c */
void  give_back(void *p);

/* Copies n sectors.  0 if that fails. */
u32 k_move(u32 from, u32 to, u32 n)
{
    u8 *room = get_room(0x4000), *p = room ? room : SCRATCH;
    u32 step = room ? 64 : 1;
    for (; n; n -= step, from += step, to += step) {
        if (step > n) step = n;
        if (!k_hard(0, from, p, step) || !k_hard(1, to, p, step)) break;
    }
    if (room) give_back(room);
    return !n;
}

/* Moves the files of a directory, and of those in it, to free space nearer to
 * the start of the disc.  Returns how many were moved, or -1. */
static int compact(u32 dir, u32 depth)
{
    u32 i, k, n, s, to, moved = 0;
    int below;
    for (i = 0; ; i++) {
        u8 *e = DIR + FIRST + i * ENTRY;
        if (!read_dir(dir)) return -1;
        if (i == INFO->limit || !(*e & 0x7F)) return moved;
        s = start(e);
        if (e[DIRECTORY] & 0x80) {
            if (depth == 20) continue;
            below = compact(s, depth + 1);
            if (below < 0) return -1;
            moved += below;
            continue;
        }
        n = sectors(get4(e + 18));
        if (!n || !read_map(DRIVE(s)) || !map_good()) continue;
        for (k = 0; k < MAP[0x1FE] && get3(LENGTH(k)) < n; k += 3) ;
        if (k >= MAP[0x1FE] || get3(START(k)) >= NUMBER(s)) continue;
        to = allocate(DRIVE(s), n, 0);
        if (!to) return -1;
        if (!k_move(s, to, n)) {
            release(to, n);
            return -1;
        }
        put3(e + 22, to);
        if (!write_dir(dir) || !release(s, n)) return -1;
        moved++;
    }
}
u32 k_compact(u32 drive)
{
    int n;
    if (new_map(drive >> 29)) return new_compact(drive >> 29);
    do n = compact(drive | 2, 0); while (n > 0);
    return n == 0;
}
