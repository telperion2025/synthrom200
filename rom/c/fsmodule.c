/* SPDX-License-Identifier: Apache-2.0
 * fsmodule.c - files on the filing systems of modules: calls their routines
 * for OS_File, OS_Find, OS_Args, OS_BGet, OS_BPut, OS_GBPB and the commands,
 * and keeps the pointers, extents and buffers of the files that they open.
 *
 * Written from the public RISC OS 2 descriptions only.  Called through
 * ../kernel.h, before the code that does the same for ADFS and RAM.  A name
 * belongs to a module if it begins with its filing system, or with none while
 * that one is selected (fscontrol.c); a handle, if its slot says so.
 */
#include "fs.h"
#include "more.h"

enum { LONGEST = 255 };
ROM_ERROR(channel, 0xDE, "Bad file handle");
ROM_ERROR(at_end, 0xDF, "End of file");
ROM_ERROR(no_update, 0xC1, "Not open for update");
ROM_ERROR(no_reading, 0xBD, "Not open for reading");
ROM_ERROR(outside, 0xB7, "Outside file");
ROM_ERROR(not_found, 0xD6, "File not found");
ROM_ERROR(is_directory, 0xA8, "Is a directory");
ROM_ERROR(locked, 0xC3, "Locked");
ROM_ERROR(no_access, 0xBD, "Access violation");
ROM_ERROR(no_handles, 0xC0, "Too many open files");
ROM_ERROR(full, 0xC6, "Disc full");
ROM_ERROR(bad_address, 0x1C0, "Bad address");
ROM_ERROR(bad_rename, 0xB0, "Bad rename");
ROM_ERROR(in_use, 0xC2, "File in use");
ROM_ERROR(not_there, 0xFD, "This filing system can't do that");
ROM_ERROR(bad_buffer, 0xFE, "Bad buffer size from filing system");

/* ---- the routines of the module ---- */

/* r[0-7] as they are given and come back; r[8] = the flags */
static err call(fsystem *s, u32 which, u32 *r)
{
    u32 raised = RAISED;
    err e;
    if (is_device(s) ? which == FUNC : s != &desk_device && !s->entry[which]) return not_there;
    e = is_device(s) ? device_call(s, which, r) : s == &desk_device ? desk_call(which, r)
      : s->info & WHOLE_NAMES ? whole_call(s, which, r) : fs_enter(s->entry[which], s->private, r);
    RAISED = raised;                            /* those it has dealt with */
    return e;
}
err fs_func(fsystem *s, u32 why, u32 a, u32 b)
{
    u32 r[9] = { why, a, b, 0, 0, 0, 0, 0 };
    return call(s, FUNC, r);
}

/* ---- names ---- */

typedef struct { const char *special; char text[LONGEST + 1]; } path;

/* Which module the name is for, if any.  *s = what comes after it, *special =
 * its special field, or 0 */
static fsystem *owner(const char **s, const char **special, err *e)
{
    const char *name;
    u32 n, length;
    fsystem *f;
    *s = no_spaces(*s);
    length = fs_prefix(*s, &name, &n, special);
    if (!length) return fs_active();
    f = fs_called(name, n);
    if (f) *s += length;
    else if (fs_active() && !fs_number_of(name, n)) *e = fs_no_system;
    return f;
}
fsystem *fs_of(const char *name)
{
    const char *special;
    err e = 0;
    return owner(&name, &special, &e);
}
/* The same, with the name in p, ended by 0.  empty: it may be */
static fsystem *take_name(const char *s, path *p, int empty, err *e)
{
    const char *special;
    fsystem *f = owner(&s, &special, e);
    u32 n, m = 0, i;
    char *to = p->text;
    if (!f || *e) return 0;
    p->special = 0;
    n = word_length(s);
    if (special) while ((u8)special[m] > ' ' && special + m < s - 1) m++;
    if (n + m + 2 > sizeof p->text) { *e = fs_bad_name; return f; }
    mem_copy(to, s, n);
    to[n] = 0;
    if (special) {
        mem_copy(to + n + 1, special, m);
        to[n + 1 + m] = 0;
        p->special = to + n + 1;
    }
    if (!n && !empty && !(f->info & NULL_NAMES)) *e = fs_bad_name;
    for (i = 0; i < n; i++)
        if ((to[i] == '.' && (!i || i == n - 1 || to[i + 1] == '.')) || (u8)to[i] == 127)
            *e = fs_bad_name;
    return f;
}
int fs_wild(const char *s)            /* in the leaf */
{
    int is = 0;
    for (; *s; s++) {
        if (*s == '.') is = 0;
        if (*s == '*' || *s == '#') is = 1;
    }
    return is;
}
err fs_func_name(fsystem *s, u32 why, const char *name, const char *with)
{
    path p;
    err e = 0;
    u32 r[9] = { why, (u32)p.text, (u32)with, 0, 0, 0, 0, 0 };
    fsystem *f = take_name(name, &p, 1, &e);
    if (e) return e;
    if (f != s) return fs_bad_name;
    r[6] = (u32)p.special;
    return call(s, FUNC, r);
}
/* Are they the same, or is b in the directory a? */
int fs_same(const char *a, const char *b, int into)
{
    path p, q;
    err e = 0;
    u32 i;
    const char *x = p.text, *y = q.text;
    fsystem *s = take_name(a, &p, 1, &e);
    if (s != take_name(b, &q, 1, &e) || e) return 0;
    if (s && s->info & WHOLE_NAMES
        && (!(x = whole_name(s, x, 0)) || !(y = whole_name(s, y, 1)))) return 0;
    for (i = 0; x[i] && fold((u8)x[i]) == fold((u8)y[i]); i++) ;
    return !x[i] && (!y[i] || (into && (y[i] == '.' || !i)));
}

/* ---- whole files ---- */

/* The catalogue entry of p: r[0], r[2-5] */
static err look(fsystem *s, path *p, u32 *r)
{
    r[0] = 5;
    r[1] = (u32)p->text;
    r[2] = r[3] = r[4] = r[5] = r[7] = 0;
    r[6] = (u32)p->special;
    return call(s, WHOLE, r);
}
static int stamped(u32 load) { return load >> 20 == 0xFFF; }

static err whole_file(swi_frame *f, fsystem *s, path *p)
{
    u32 r[9], why = f->r0, load = f->r2, exec = f->r3, access = f->r5, at;
    err e;
    if (why == 16) why = 255;
    if (why == 17) why = 5;
    if (why > 11 && why != 18 && why != 255) return fs_bad_reason;
    if (why == 0 || (why >= 6 && why != 9 && why != 18 && why != 255))
        if (fs_wild(p->text)) return fs_bad_name;
    if (why < 1 || why > 4) {
        if ((e = look(s, p, r))) return e;
        switch (why) {
        case 5:
            f->r0 = r[0];
            if (r[0]) mem_copy(&f->r2, r + 2, 8), f->r4 = r[4], f->r5 = r[5];
            return 0;
        case 6:
            if (!r[0]) { f->r0 = 0; return 0; }
            if (r[5] & LOCKED) return locked;
            break;
        case 8:
            if (r[0] == FILE) return fs_exists;
            break;
        case 9: case 18:
            if (!r[0]) return not_found;
            at = why == 18 ? load & 0xFFF : stamped(r[2]) ? r[2] >> 8 & 0xFFF : 0xFFD;
            if (why == 9 || !stamped(r[2])) load = fs_time(&exec);
            else load = r[2], exec = r[3];
            load = (load & 0xFF) | at << 8 | 0xFFF00000;
            access = r[5];
            why = 1;
            break;
        case 255:
            if (!r[0]) return not_found;
            if (r[0] == DIRECTORY) return is_directory;
            if (!(r[5] & 0x11)) return no_access;
            if (exec & 0xFF) {
                load = r[2];
                if (stamped(load)) return bad_address;
            }
            break;
        default:                                /* 0, 7, 10 and 11: a new file */
            if (r[0] == DIRECTORY) return is_directory;
            if (r[0] && r[5] & LOCKED) return locked;
            if (why >= 10) {
                at = load & 0xFFF;
                load = fs_time(&exec) | at << 8;
                why = why == 10 ? 0 : 7;
            }
        }
    }
    r[0] = why;
    r[1] = (u32)p->text;
    r[2] = load;
    r[3] = exec;
    r[4] = f->r4;
    r[5] = access;
    r[6] = (u32)p->special;
    if ((e = call(s, WHOLE, r))) return e;
    if (why == 6 || why == 255) {
        f->r0 = why == 6 ? r[0] : FILE;
        mem_copy(&f->r2, r + 2, 8);
        f->r4 = r[4];
        f->r5 = r[5];
    }
    return 0;
}

/* ---- open files ---- */

/* The record of one.  With a buffer, size is its length, at the place in the
 * file of what it has, or ~0. */
typedef struct {
    u32 flags;
    fsystem *s;
    u32 inner;                                  /* the module's handle */
    u32 size;
    u8 *buffer;
    u32 at, allocated, unused;
} stream;
#define STREAM(i)  ((stream *)RECORD(i))
#define EXTENT(i)  SLOT(i, 2)
#define POINTER(i) SLOT(i, 3)
enum { DIRTY = 1, CHANGED = 2, BUSY = 4, OPENED = 1, PAST_END = 3 };
#define MAY_WRITE  (1u << 31)                   /* these are the module's */
#define MAY_READ   (1u << 30)
#define IS_DIR     (1u << 29)
#define HAS_GBPB   (1u << 28)
#define FILES      WORD(0x314)                  /* how many are open */
#define EXEC_FILE  WORD(0x01807500)             /* OW_EXEC, OW_SPOOL */
#define SPOOL_FILE WORD(0x01807504)
#define PRINTER_FILE WORD(0x01807538)           /* OW_PRINTER */

static err on(stream *o, u32 which, u32 *r)
{
    err e;
    r[1] = o->inner;
    if (o->flags & BUSY) return in_use;        /* it does not call itself */
    o->flags |= BUSY;
    e = call(o->s, which, r);
    o->flags &= ~BUSY;
    return e;
}
static err args(stream *o, u32 why, u32 a, u32 b, u32 *r)
{
    r[0] = why;
    r[2] = a;
    r[3] = b;
    return on(o, ARGS, r);
}
static err blocks(stream *o, u32 which, u32 at, u8 *p, u32 n)
{
    u32 r[9] = { 0, 0, (u32)p, n, at };
    return on(o, which, r);
}
static u32 up(stream *o, u32 n) { return (n + o->size - 1) & -o->size; }

static err flush(stream *o)
{
    err e = 0;
    if (o->flags & DIRTY) {
        o->flags &= ~DIRTY;
        e = blocks(o, PUT, o->at, o->buffer, o->size);
        if (e) o->at = ~0u;
    }
    return e;
}
static err load_block(u32 i, u32 at)
{
    stream *o = STREAM(i);
    err e;
    if (o->at == at) return 0;
    if ((e = flush(o))) return e;
    o->at = ~0u;
    if (!o->buffer && !(o->buffer = get_room(o->size))) return fs_no_memory;
    if (at >= EXTENT(i)) mem_set(o->buffer, 0, o->size);
    else if ((e = blocks(o, GET, at, o->buffer, o->size))) return e;
    o->at = at;
    return 0;
}
static err ensure(stream *o, u32 n)
{
    u32 r[9];
    err e;
    if (n <= o->allocated) return 0;
    if ((e = args(o, 7, up(o, n), 0, r))) return e;
    o->allocated = r[2];
    return r[2] < n ? full : 0;
}
/* Zeros up to there */
static err extend(u32 i, u32 to)
{
    stream *o = STREAM(i);
    u32 old = EXTENT(i), part = old & (o->size - 1), r[9];
    err e;
    if (to <= old) return 0;
    if ((e = ensure(o, to))) return e;
    if (part) {
        if ((e = load_block(i, old - part))) return e;
        mem_set(o->buffer + part, 0, o->size - part);
        o->flags |= DIRTY;
    }
    old = up(o, old);
    if (o->at != ~0u && o->at >= old) o->at = ~0u;
    if (up(o, to) > old && (e = args(o, 8, old, up(o, to) - old, r))) return e;
    EXTENT(i) = to;
    o->flags |= CHANGED;
    return 0;
}
/* n bytes at the pointer, which moves on; reading, they are there */
static err transfer(u32 i, int write, u8 *p, u32 n)
{
    stream *o = STREAM(i);
    err e = 0;
    if (write) {
        if ((e = extend(i, POINTER(i)))) return e;
        if (n && (e = ensure(o, POINTER(i) + n))) return e;
        if (n) o->flags |= CHANGED;
    }
    while (n && !e) {
        u32 at = POINTER(i), part = at & (o->size - 1), m = o->size - part;
        if (!part && n >= m) {
            m = n & -o->size;
            if (o->at >= at && o->at - at < m) {
                if (write) o->flags &= ~DIRTY;
                else if ((e = flush(o))) break;
                if (write) o->at = ~0u;
            }
            e = blocks(o, write ? PUT : GET, at, p, m);
        } else {
            if (m > n) m = n;
            if ((e = load_block(i, at - part))) break;
            if (write) {
                mem_copy(o->buffer + part, p, m);
                o->flags |= DIRTY;
            } else mem_copy(p, o->buffer + part, m);
        }
        if (e) break;
        p += m;
        n -= m;
        POINTER(i) = at += m;
        if (at > EXTENT(i)) EXTENT(i) = at;
    }
    return e;
}
static err may(stream *o, u32 what)
{
    if (o->flags & IS_DIR) return is_directory;
    return o->flags & what ? 0 : what == MAY_READ ? no_reading : no_update;
}

static err get_byte(swi_frame *f, u32 i)
{
    stream *o = STREAM(i);
    u32 r[9], end;
    u8 byte;
    err e = may(o, MAY_READ);
    if (e) return e;
    if (o->size) {
        end = POINTER(i) >= EXTENT(i);
        if (!end) {
            if ((e = transfer(i, 0, &byte, 1))) return e;
            r[0] = byte;
        }
    } else {
        if ((e = on(o, GET, r))) return e;
        end = r[8] & CARRY;
    }
    if (end) {
        if (SLOT(i, 0) == PAST_END) return at_end;
        SLOT(i, 0) = PAST_END;
        f->lr |= CARRY;
        return 0;
    }
    SLOT(i, 0) = OPENED;
    f->r0 = r[0] & 0xFF;
    f->lr &= ~CARRY;
    return 0;
}
static err put_byte(swi_frame *f, u32 i)
{
    stream *o = STREAM(i);
    u32 r[9];
    u8 byte = f->r0;
    err e = may(o, MAY_WRITE);
    if (e) return e;
    SLOT(i, 0) = OPENED;
    if (o->size) return transfer(i, 1, &byte, 1);
    r[0] = byte;
    o->flags |= CHANGED;
    return on(o, PUT, r);
}
/* OS_GBPB 1 to 4 */
static err get_or_put(swi_frame *f, u32 i)
{
    stream *o = STREAM(i);
    u32 write = f->r0 < 3, there = f->r0 & 1, r[9], n = f->r3;
    err e = may(o, write ? MAY_WRITE : MAY_READ);
    if (e) return e;
    if (o->size) {
        if (!write && there && f->r4 > EXTENT(i)) n = 0;
        else {
            if (there) POINTER(i) = f->r4;
            if (!write && n > EXTENT(i) - POINTER(i)) n = EXTENT(i) - POINTER(i);
            if ((e = transfer(i, write, (u8 *)f->r2, n))) return e;
            f->r4 = POINTER(i);
        }
        f->r2 += n;
        f->r3 -= n;
    } else if (o->flags & HAS_GBPB && o->s->entry[GBPB]) {
        r[0] = f->r0;
        r[2] = f->r2;
        r[3] = n;
        r[4] = f->r4;
        if (write) o->flags |= CHANGED;
        if ((e = on(o, GBPB, r))) return e;
        f->r2 = r[2];
        f->r3 = r[3];
        f->r4 = r[4];
    } else {
        if (there && !write) {                  /* not past the end */
            if ((e = args(o, 2, 0, 0, r))) return e;
            if (f->r4 > r[2]) {
                SLOT(i, 0) = OPENED;
                f->lr = n ? f->lr | CARRY : f->lr & ~CARRY;
                return 0;
            }
        }
        if (there && (e = args(o, 1, f->r4, 0, r))) return e;
        if (write && n) o->flags |= CHANGED;
        for (; n; n--) {
            if (write) r[0] = *(u8 *)f->r2;
            if ((e = on(o, write ? PUT : GET, r))) return e;
            if (r[8] & CARRY && !write) break;
            if (!write) *(u8 *)f->r2 = r[0];
            f->r2++;
        }
        f->r3 = n;
        if ((e = args(o, 0, 0, 0, r))) return e;
        f->r4 = r[2];
    }
    SLOT(i, 0) = OPENED;
    f->lr = f->r3 ? f->lr | CARRY : f->lr & ~CARRY;
    return 0;
}

static err flush_all(stream *o)
{
    u32 r[9];
    err e;
    if (!o->size) return 0;
    if ((e = flush(o)) || !(o->s->info & TELL_FLUSH)) return e;
    return args(o, 6, 0, 0, r);
}
static err file_args(swi_frame *f, u32 i)
{
    stream *o = STREAM(i);
    u32 r[9], to = f->r2;
    err e = 0;
    switch (f->r0) {
    case 0: case 2:
        if (o->size) f->r2 = f->r0 ? EXTENT(i) : POINTER(i);
        else if (!(e = args(o, f->r0, 0, 0, r))) f->r2 = r[2];
        return e;
    case 1:
        if (!o->size) {
            if ((e = args(o, 1, to, 0, r))) return e;
        } else {
            if (to > EXTENT(i) && !(o->flags & MAY_WRITE)) return outside;
            if ((e = extend(i, to))) return e;
            POINTER(i) = to;
        }
        SLOT(i, 0) = OPENED;
        return 0;
    case 3:
        if ((e = may(o, MAY_WRITE))) return e;
        o->flags |= CHANGED;
        SLOT(i, 0) = OPENED;
        if (!o->size) return args(o, 3, to, 0, r);
        if ((e = extend(i, to))) return e;
        EXTENT(i) = to;
        if (POINTER(i) > to) POINTER(i) = to;
        if (o->at != ~0u && o->at >= to) {
            o->at = ~0u;
            o->flags &= ~DIRTY;
        }
        return 0;
    case 4:
        if (!(e = args(o, 4, 0, 0, r))) f->r2 = r[2];
        return e;
    case 5:
        if (o->size) f->r2 = POINTER(i) >= EXTENT(i) ? ~0u : 0;
        else if (!(e = args(o, 5, 0, 0, r))) f->r2 = r[8] & CARRY ? ~0u : 0;
        return e;
    case 6:
        if ((e = may(o, MAY_WRITE))) return e;
        if (!(e = args(o, 7, to, 0, r))) f->r2 = o->allocated = r[2];
        return e;
    case 255: return flush_all(o);
    }
    return fs_bad_reason;
}
/* OS_Args 254: about any handle, r0 = its state, r2 = the information word */
static void status(swi_frame *f)
{
    u32 i = f->r1 - 1, state = 1 << 11, info = 0;
    if (i < SLOTS && SLOT(i, 0)) {
        state = SLOT(i, 0) == PAST_END ? 1 << 9 : 0;
        if (SLOT(i, 1) == IN_MODULE) {
            stream *o = STREAM(i);
            info = o->s->info;
            state |= (o->flags & BUSY ? 1 << 12 : 0) | (o->size ? 0 : 1 << 10)
                   | (o->flags & CHANGED ? 1 << 8 : 0) | (o->flags >> 31) << 7
                   | (o->flags >> 27 & 15) << 3;
        } else {
            info = SLOTS << 8 | file_system(i);
            state |= 1 << 6 | (WORD(RECORD(i)) & 1) << 7 | (WORD(RECORD(i)) & 2) << 7;
        }
    }
    f->r0 = state;
    f->r2 = info;
}

/* Everything is closed, and the first error is given. */
static err close_stream(u32 i)
{
    stream *o = STREAM(i);
    u32 r[9], load = 0, exec = 0, stamp;
    err e, first = 0;
    if (o->flags & BUSY) return in_use;
    if (EXEC_FILE == i + 1) EXEC_FILE = 0;
    if (SPOOL_FILE == i + 1) SPOOL_FILE = 0;
    if (PRINTER_FILE == i + 1) PRINTER_FILE = 0;
    k_closed(i + 1);
    if (o->size) {
        first = keep(ERROR, flush(o));
        if (o->flags & CHANGED && (e = args(o, 3, EXTENT(i), 0, r)) && !first)
            first = keep(ERROR, e);
    }
    if (!args(o, 9, 0, 0, r)) load = r[2], exec = r[3];
    if (o->flags & CHANGED && stamped(load)) {
        stamp = fs_time(&exec);
        load = (load & ~0xFFu) | (stamp & 0xFF);
    }
    r[2] = load;
    r[3] = exec;
    if ((e = on(o, CLOSE, r)) && !first) first = keep(ERROR, e);
    give_back(o->buffer);
    SLOT(i, 0) = 0;
    FILES--;
    return first;
}
void fs_close_files(fsystem *s)
{
    u32 i;
    for (i = 0; i < SLOTS; i++)
        if (SLOT(i, 0) && SLOT(i, 1) == IN_MODULE && STREAM(i)->s == s) close_stream(i);
}

static err open_stream(swi_frame *f, fsystem *s, path *p)
{
    u32 r[9], how = f->r0 & 0xC0, i;
    stream *o;
    err e;
    if (!how) return fs_bad_reason;
    how = how == 0x40 ? 0 : how == 0x80 ? 1 : 2;
    if (how == 1 && fs_wild(p->text)) return fs_bad_name;
    if (!(s->info & OPEN_ANY)) {
        if ((e = look(s, p, r))) return e;
        if (!r[0] && how != 1) goto none;
        if (r[0] == DIRECTORY && (how || f->r0 & 4)) return is_directory;
        if (r[0] == FILE) {
            if (how && r[5] & LOCKED) return locked;
            if (!(r[5] & (how ? 0x22 : 0x11))) return no_access;
        }
    }
    for (i = 0; i < SLOTS && SLOT(i, 0); i++) ;
    if (i == SLOTS) return no_handles;
    o = STREAM(i);
    mem_set(o, 0, sizeof *o);
    o->flags = BUSY;
    o->s = s;
    o->at = ~0u;
    SLOT(i, 1) = IN_MODULE;
    SLOT(i, 0) = OPENED;                        /* it may open others itself */
    mem_set(r, 0, sizeof r);
    r[0] = how;
    r[1] = (u32)p->text;
    r[3] = i + 1;
    r[6] = (u32)p->special;
    e = call(s, OPEN, r);
    if (e || !r[1]) {
        SLOT(i, 0) = 0;
        if (e) return e;
        goto none;
    }
    FILES++;
    o->flags = r[0] & ~7u;
    o->inner = r[1];
    o->size = r[2];
    EXTENT(i) = r[2] ? r[3] : 0;
    POINTER(i) = 0;
    o->allocated = r[2] ? r[4] : 0;
    if (r[2] && (r[2] & (r[2] - 1) || r[2] < 64 || r[2] > 1024)) {
        o->size = 0;
        close_stream(i);
        return bad_buffer;
    }
    if (how == 1) o->flags |= CHANGED;
    f->r0 = i + 1;
    return 0;
none:
    if (f->r0 & 8) return not_found;
    f->r0 = 0;
    return 0;
}

/* ---- directories ---- */

/* Is the name s like the pattern?  Both end with a control character. */
int fs_like(const char *pattern, const char *s)
{
    const char *again = 0, *from = s;
    for (;;) {
        u32 p = (u8)*pattern > ' ' ? fold((u8)*pattern) : 0;
        if (p == '*') {
            again = ++pattern;
            from = s;
        } else if (*s && (p == '#' || p == fold((u8)*s))) {
            pattern++;
            s++;
        } else if (!*s && !p) return 1;
        else if (!again || !*from) return 0;
        else {
            pattern = again;
            s = ++from;
        }
    }
}
/* OS_GBPB 8 to 11: the module gives all, and those that are not like r6 are
 * taken out. */
static err names(swi_frame *f, fsystem *s, path *p)
{
    u32 why = f->r0, r[9], wanted = f->r3, i, n, got = 0, skip;
    const char *pattern = (const char *)f->r6;
    char *from = (char *)f->r2, *to = from, *name;
    err e;
    r[0] = why == 11 ? 19 : why == 10 ? 15 : 14;
    r[1] = (u32)p->text;
    r[2] = f->r2;
    r[3] = wanted;
    r[4] = f->r4;
    r[5] = why == 8 ? wanted * 11 : f->r5;
    r[6] = (u32)p->special;
    if ((e = call(s, FUNC, r))) return e;
    if (!r[3] && wanted && r[4] == f->r4) return fs_overflow;  /* it would not end */
    skip = why == 11 ? 29 : why == 10 ? 20 : 0;
    for (i = 0; i < r[3]; i++) {
        name = from + skip;
        n = skip + str_len(name) + 1;
        if (why == 8) {
            mem_copy(name + 1, name, n - 1);
            *name = n - 1;
            got++;
        } else {
            if (skip) n = (n + 3) & ~3u;
            if (!pattern || (u8)*pattern <= ' ' || fs_like(pattern, name)) {
                mem_copy(to, from, n);
                to += n;
                got++;
            }
        }
        from += n;
    }
    f->r3 = why == 8 ? wanted - got : got;
    f->r4 = r[4];
    f->lr = f->r3 ? f->lr | CARRY : f->lr & ~CARRY;
    return 0;
}

/* ---- the calls ---- */

/* f = the registers of one of the file calls.  Returns 0 if it is not about
 * a module, 1 if it has been done, or an error. */
static err file_call(swi_frame *f)
{
    const err done = (err)1;
    u32 number = f->number & 0xFF, i, r[9];
    path p;
    fsystem *s;
    err e = 0;
    if (number == OS_File || (number == OS_Find && f->r0)) {
        if (!(s = take_name((const char *)f->r1, &p, 0, &e)) || e) return e;
        e = number == OS_File ? whole_file(f, s, &p) : open_stream(f, s, &p);
        return e ? e : done;
    }
    if (number == OS_GBPB && f->r0 > 4) {
        s = fs_active();
        if (f->r0 < 8) {
            if (!s) return f->r0 == 6 ? 0 : more_names(f);
            if ((e = fs_func(s, 6 + f->r0, 0, f->r2))) return e;
            f->lr &= ~CARRY;
            return done;
        }
        if (f->r0 > 11) return 0;
        if (f->r0 == 8) {
            p.text[0] = 0;
            p.special = 0;
        } else s = take_name((const char *)f->r1, &p, 1, &e);
        if (e) return e;
        if (!s) return f->r0 == 8 || f->r0 == 11 ? more_names(f) : 0;
        e = names(f, s, &p);
        return e ? e : done;
    }
    if (number == OS_Args && f->r0 == 254) {
        status(f);
        return done;
    }
    i = f->r1 - 1;
    if (!f->r1) {
        if (number == OS_Args && !f->r0) {
            if (!fs_active()) return 0;
            f->r0 = fs_number();
            return done;
        }
        if (number != OS_Find && (number != OS_Args || f->r0 != 255)) return 0;
        for (i = 0; i < SLOTS; i++) {
            err bad;
            if (!SLOT(i, 0) || SLOT(i, 1) != IN_MODULE) continue;
            if (number == OS_Find) bad = close_stream(i);
            else bad = flush_all(STREAM(i));
            if (bad && !e) e = keep(ERROR, bad);
        }
        if (e && number == OS_Find) {           /* the others are closed, too */
            oserror kept;
            keep(&kept, e);
            r[0] = r[1] = 0;
            swi(OS_Find, r);
            e = keep(ERROR, &kept);
        }
        return e;
    }
    if (i >= SLOTS || !SLOT(i, 0)) return channel;
    if (SLOT(i, 1) != IN_MODULE) return number == OS_Args && f->r0 == 6 ? more_size(f) : 0;
    if (number == OS_Find) e = close_stream(i);
    else if (number == OS_Args) e = file_args(f, i);
    else if (number == OS_BGet) e = get_byte(f, i);
    else if (number == OS_BPut) e = put_byte(f, i);
    else if (f->r0 - 1 < 4) e = get_or_put(f, i);
    else e = fs_bad_reason;
    return e ? e : done;
}
err k_fs_call(swi_frame *f)
{
    err e = 0;
    if ((f->number & 0xFF) == OS_GBPB && f->r0 >= 9) e = k_expanded(f);
    if (!e) e = file_call(f);
    RAISED = f->r11;                            /* the others do not matter */
    return e;
}

/* ---- commands ---- */

#define NOT_NOW ((err)3)

/* n words at s -> p, each ended by 0.  Returns how many there are. */
static u32 words(const char *s, char (*p)[PATH + 1], u32 most, err *e)
{
    u32 n, i;
    for (i = 0; ; i++, s += n) {
        s = no_spaces(s);
        n = word_length(s);
        if (i < most) p[i][0] = 0;
        if (!n) return i;
        if (i >= most) continue;
        if (n > PATH) { *e = fs_bad_name; return i; }
        mem_copy(p[i], s, n);
        p[i][n] = 0;
    }
}
/* The options of *Copy and the others from the word number skip on, such as
 * "~C R", which change mask.  ok: those that there are */
static int options(const char *s, u32 skip, const char *ok, u32 *mask)
{
    static const char letters[] = "RFCVD";
    static const u8 bits[] = { RECURSE, FORCE, CONFIRM, VERBOSE, MOVE };
    u32 off = 0, i;
    for (; skip--; s += word_length(s)) s = no_spaces(s);
    for (; (u8)*s >= ' '; s++) {
        u32 c = fold((u8)*s);
        if (c == ' ') continue;
        if (c == '~') { off = 1; continue; }
        for (i = 0; ok[i] && (u32)ok[i] != c; i++) ;
        if (!ok[i]) return 0;
        for (i = 0; (u32)letters[i] != c; i++) ;
        *mask = off ? *mask & ~bits[i] : *mask | bits[i];
        off = 0;
    }
    return 1;
}
static err rename(const char *from, const char *to)
{
    path p, q;
    err e = 0;
    fsystem *s = take_name(from, &p, 0, &e);
    u32 r[9];
    if (e) return e;
    if (take_name(to, &q, 0, &e) != s || !s) return e ? e : bad_rename;
    if (e) return e;
    if (fs_wild(p.text) || fs_wild(q.text)) return fs_bad_name;
    if ((e = look(s, &p, r))) return e;
    if (!r[0]) return not_found;
    if (r[5] & LOCKED) return locked;
    if ((e = look(s, &q, r))) return e;
    if (r[0] && !fs_same(from, to, 0)) return fs_exists;
    r[0] = 8;
    r[1] = (u32)p.text;
    r[2] = (u32)q.text;
    r[6] = (u32)p.special;
    r[7] = (u32)q.special;
    if ((e = call(s, FUNC, r))) return e;
    return r[1] ? bad_rename : 0;
}
/* name = a command, args = what follows it.  Returns 0 if it is not about a
 * module, 1 if it has been done, DONE, NOT_NOW if there is no such command, or
 * an error.  With a mistake in the words it is left to the others, too. */
static err command(const char *name, const char *args)
{
    enum { CAT, EX, INFO, FILEINFO, DIR, LIB, UP, ACCESS, RENAME, COPY_, WIPE_, COUNT_, OPT, DISC };
    static const char known[][10] = { "Cat", "Ex", "Info", "FileInfo", "Dir", "Lib", "Up",
        "Access", "Rename", "Copy", "Wipe", "Count", "Opt",
        "Free", "Map", "Compact", "Drive", "Mount", "Dismount" };
    const err done = (err)1;
    char w[2][PATH + 1];
    fsystem *active = fs_active(), *s;
    u32 i, n, mask;
    err e = 0;
    for (i = 0; ; i++) {
        if (i == sizeof known / sizeof known[0]) return 0;
        if (!mem_cmp(known[i], name, str_len(known[i]) + 1)) break;
    }
    if (i >= DISC) return active ? NOT_NOW : 0;
    n = words(args, w, 2, &e);
    if (e) return e;
    s = fs_of(w[0]);
    switch (i) {
    case CAT: case EX: case LIB:
        if (!s || n > 1) return 0;
        if (i == LIB) i = 1;
        else i += 2;
        e = fs_func_name(s, i, w[0], 0);
        break;
    case DIR:
        if ((!s && !active) || n > 1) return 0;
        e = fs_set_directory(w[0], 0);
        break;
    case UP:
        if (!active || n > 1) return 0;
        for (i = 0, mask = 0; w[0][i]; i++) {
            if ((u32)w[0][i] - '0' > 9 || mask > 100) return 0;
            mask = mask * 10 + w[0][i] - '0';
        }
        if (!n) mask = 1;
        while (mask-- && !(e = fs_func(active, 0, (u32)"^", 0))) ;
        break;
    case INFO: case FILEINFO:
        if (!s || n != 1) return 0;
        e = fs_func_name(s, i == FILEINFO && s->info & FULL_INFO ? 20 : 6, w[0], 0);
        break;
    case ACCESS:
        if (!s || !n || n > 2) return 0;
        e = fs_func_name(s, 9, w[0], w[1]);
        break;
    case RENAME:
        if (n != 2 || (!s && !fs_of(w[1]))) return 0;
        e = rename(w[0], w[1]);
        break;
    case COPY_: case WIPE_: case COUNT_:
        if (n < (i == COPY_ ? 2 : 1) || (!s && (i != COPY_ || !fs_of(w[1])))) return 0;
        mask = i == COUNT_ ? RECURSE | TOTAL : CONFIRM | VERBOSE;
        if (!options(args, i == COPY_ ? 2 : 1, i == COUNT_ ? "R" : i == WIPE_ ? "CVRF" : "CVRFD",
                     &mask)) return 0;
        e = fs_tree(COPY + i - COPY_, w[0], w[1], mask);
        break;
    case OPT: {
        u32 r[11], o[2] = { 0, 0 }, j;
        const char *at = no_spaces(args);
        if (!active) return 0;
        for (j = 0; j < 2 && (u8)*at >= ' '; j++) {
            r[0] = 10;
            r[1] = (u32)at;
            if (swi(OS_ReadUnsigned, r)) return 0;
            o[j] = r[2];
            for (at = (const char *)r[1]; *at == ' ' || *at == ','; at++) ;
        }
        if (o[0] == 1) return 0;
        e = fs_func(active, 7, o[0], o[1]);
        if (!e && !o[0]) return 0;              /* *Opt 1, too */
    }
    }
    return e ? e : done;
}
/* 0, 1 or an error as above, and 2 if there is no such command */
err k_fs_command(const char *name, const char *args)
{
    u32 raised = RAISED;
    err e = command(name, args);
    if (e == DONE) return (err)1;
    RAISED = raised;
    return e == NOT_NOW ? (err)2 : e;
}

/* ---- programs ---- */

/* For *Run: 0 if the name is not for a module; or 1 + the type of the object,
 * and at to its addresses where a directory entry has them, and its length */
u32 k_fs_look(const char *name, u8 *to)
{
    path p;
    u32 r[9], raised = RAISED;
    err e = 0;
    fsystem *s = take_name(name, &p, 0, &e);
    if (!s && !e) return 0;
    if (e || look(s, &p, r)) r[0] = 0;
    RAISED = raised;
    mem_copy(to + 10, r + 2, 8);
    mem_copy(to + 28, r + 4, 4);
    return r[0] ? 1 + (r[0] & 3) : 1;
}
/* Writes the name with its filing system, or that of the directory it is in,
 * to to, and gives where it ends; 0 if it is not for a module. */
char *k_fs_whole(const char *name, char *to, u32 directory)
{
    const char *special, *from, *leaf;
    err e = 0;
    fsystem *s;
    u32 n;
    path p;
    from = name = no_spaces(name);
    s = owner(&name, &special, &e);
    if (!s) return 0;
    if (s->info & WHOLE_NAMES && take_name(from, &p, 1, &e) && !e
        && (leaf = whole_name(s, p.text, 0))) from = name = leaf;
    if (from == name) {
        n = word_length(s->name);
        mem_copy(to, s->name, n);
        to += n;
        *to++ = ':';
    } else {
        mem_copy(to, from, name - from);
        to += name - from;
    }
    n = word_length(name);
    if (directory) {
        for (leaf = name + n; leaf > name && *leaf != '.'; leaf--) ;
        n = leaf - name;
        if (!n) name = "@", n = 1;
    }
    mem_copy(to, name, n);
    to[n] = 0;
    return to + n;
}
