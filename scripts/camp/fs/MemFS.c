/* SPDX-License-Identifier: Apache-2.0
 * MemFS.c - a filing system in memory, to test how the ROM calls those that
 * modules add.  Written from the public RISC OS 2 descriptions only.
 *
 * It has directories, files with a buffer, files without one (names with U)
 * and files without one that take many bytes at a time (names with G).  The
 * names in a directory are in the order in which they came.  It counts the
 * calls that are not as the manual says.
 */
#include "../../../rom/c/sys.h"

typedef const oserror *err;
enum { OBJECTS = 40, OPENS = 9, LEAF = 14, BUFFER = 128 };
enum { ROOT = 0, NONE = -1 };

typedef struct { int type, in; u32 load, exec, length, access, size; u8 *data; char name[LEAF + 1]; } object;
typedef struct { int object; u32 pointer, write, flags, handle; } stream;
typedef struct {
    object o[OBJECTS];
    stream s[OPENS];
    int csd, library, option;
    u32 mistakes, why, shut;
    char special[16];
} work;
#define ERROR(name, number, text) \
    static const struct { u32 n; char t[sizeof text]; } name = { number, text }
ERROR(no_room, 0x101, "Memory full"); ERROR(not_found, 0xD6, "Not found in memory");
ERROR(outside, 0xB7, "Outside memory file"); ERROR(is_locked, 0xC3, "Locked in memory");
ERROR(bad, 2, "MemFS cannot do that"); ERROR(not_empty, 0xB4, "Memory directory not empty");
#undef E
#define E(name) ((err)&name)

static void say(const char *s) { os(OS_Write0, (u32)s, 0, 0, 0); }
static void say_line(const char *s) { say(s); os(OS_NewLine, 0, 0, 0, 0); }
static void say_hex(u32 v)
{
    int i;
    for (i = 28; i >= 0; i -= 4) os(OS_WriteC, "0123456789ABCDEF"[v >> i & 15], 0, 0, 0);
}
static void wrong(work *w, u32 why) { if (!w->mistakes++) w->why = why; }
static void *room(u32 n)
{
    u32 r[11] = { 6, 0, 0, n };
    return swi(OS_Module, r) ? 0 : (void *)r[2];
}
static void give(void *p)
{
    u32 r[11] = { 7, 0, (u32)p };
    if (p) swi(OS_Module, r);
}
static u32 up(u32 c) { return c - 'a' < 26 ? c - 32 : c; }

/* Is the part of a path at p, up to a dot, like the name s? */
static int like(const char *p, const char *s)
{
    for (;; p++, s++) {
        if (*p == '*') {
            for (;; s++) {
                if (like(p + 1, s)) return 1;
                if (!*s) return 0;
            }
        }
        if (!*p || *p == '.') return !*s;
        if (!*s || (*p != '#' && up(*p) != up(*s))) return 0;
    }
}
/* The object path stands for, or NONE; *in = its directory, or NONE, *leaf =
 * the last part */
static int find(work *w, const char *path, int *in, const char **leaf)
{
    int at = w->csd, i;
    *in = NONE;
    *leaf = path;
    while (*path) {
        if (at == NONE || w->o[at].type != 2) return *in = NONE;
        *leaf = path;
        if (*path == '$' || *path == '&') at = ROOT;
        else if (*path == '%') at = w->library;
        else if (*path == '^') at = w->o[at].in;
        else if (*path != '@') {
            *in = at;
            for (i = 1; i < OBJECTS; i++)
                if (w->o[i].type && w->o[i].in == at && like(path, w->o[i].name)) break;
            at = i < OBJECTS ? i : NONE;
        }
        while (*path && *path != '.') path++;
        if (*path) path++;
    }
    return at;
}
static err grow(object *o, u32 n)
{
    u8 *p;
    if (n <= o->size) return 0;
    n = (n + 1023) & ~1023u;
    if (!(p = room(n))) return E(no_room);
    mem_set(p, 0xEE, n);                        /* no zeros by chance */
    mem_copy(p, o->data, o->size);
    give(o->data);
    o->data = p;
    o->size = n;
    return 0;
}
static err make(work *w, const char *path, int type, int *which)
{
    const char *leaf;
    int in, i = find(w, path, &in, &leaf);
    object *o;
    u32 n;
    if (i != NONE) {
        if (w->o[i].type != type) wrong(w, 0x100);
        if (w->o[i].access & 8) return E(is_locked);
        *which = i;
        return 0;
    }
    if (in == NONE) return E(not_found);
    for (i = 1; i < OBJECTS && w->o[i].type; i++) ;
    if (i == OBJECTS) return E(no_room);
    o = &w->o[i];
    mem_set(o, 0, sizeof *o);
    for (n = 0; leaf[n] && n < LEAF; n++) {
        if (leaf[n] == '*' || leaf[n] == '#') wrong(w, 0x101);
        o->name[n] = leaf[n];
    }
    o->type = type;
    o->in = in;
    o->access = type == 1 ? 3 : 0;
    *which = i;
    return 0;
}
static void has(const char *name, u32 letter, int *is)
{
    for (; *name; name++) if (up(*name) == letter) *is = 1;
}

/* ---- the ways in ---- */

static err open(work *w, u32 *r)
{
    const char *path = (const char *)r[1], *leaf;
    int in, i = find(w, path, &in, &leaf), n, u = 0, g = 0;
    stream *s;
    err e;
    if (r[6]) mem_copy(w->special, (char *)r[6], 15);
    if (r[0] > 2 || (r[0] != 1 && i == NONE)) wrong(w, 0x200);
    if (r[0] == 1) {
        if ((e = make(w, path, 1, &i))) return e;
        w->o[i].length = 0;
        w->o[i].load = 0xFFFFFD00;
        w->o[i].exec = 1;
    }
    for (n = 0; n < OPENS && w->s[n].handle; n++) ;
    if (n == OPENS || i == NONE) { r[1] = 0; return 0; }
    s = &w->s[n];
    s->object = i;
    s->pointer = 0;
    s->handle = r[3];
    has(w->o[i].name, 'U', &u);
    has(w->o[i].name, 'G', &g);
    r[4] = w->o[i].size;
    r[3] = w->o[i].length;
    r[2] = u || g ? 0 : BUFFER;
    r[1] = 0x1000 + n;
    r[0] = (r[0] ? 3u : 1u) << 30 | (g ? 1u << 28 : 0) | (w->o[i].type == 2 ? 1u << 29 : 0);
    s->flags = r[0];
    return 0;
}
static stream *stream_of(work *w, u32 handle)
{
    if (handle - 0x1000 < OPENS && w->s[handle - 0x1000].handle) return &w->s[handle - 0x1000];
    wrong(w, 0x300);
    return &w->s[0];
}
static int buffered(work *w, stream *s)
{
    int is = 0;
    has(w->o[s->object].name, 'U', &is);
    has(w->o[s->object].name, 'G', &is);
    return !is;
}
static err get(work *w, u32 *r)
{
    stream *s = stream_of(w, r[1]);
    object *o = &w->o[s->object];
    if (o->type != 1) wrong(w, 0x401);
    if (!buffered(w, s)) {
        if (s->pointer >= o->length) return (err)1;
        r[0] = o->data[s->pointer++];
        return 0;
    }
    if (!r[3] || (r[3] | r[4]) % BUFFER || r[4] + r[3] > o->size) { wrong(w, 0x400); return E(outside); }
    mem_copy((u8 *)r[2], o->data + r[4], r[3]);
    return 0;
}
static err extend(object *o, u32 to)
{
    err e = grow(o, to);
    if (e) return e;
    if (to > o->length) {
        mem_set(o->data + o->length, 0, to - o->length);
        o->length = to;
    }
    return 0;
}
static err put(work *w, u32 *r)
{
    stream *s = stream_of(w, r[1]);
    object *o = &w->o[s->object];
    err e;
    if (!(s->flags >> 31)) wrong(w, 0x501);
    if (!buffered(w, s)) {
        if (r[0] > 255) wrong(w, 0x502);
        if ((e = extend(o, s->pointer + 1))) return e;
        o->data[s->pointer++] = r[0];
        return 0;
    }
    if (!r[3] || (r[3] | r[4]) % BUFFER || r[4] + r[3] > o->size) { wrong(w, 0x500); return E(outside); }
    mem_copy(o->data + r[4], (u8 *)r[2], r[3]);
    return 0;
}
static err arguments(work *w, u32 *r)
{
    stream *s = stream_of(w, r[1]);
    object *o = &w->o[s->object];
    err e;
    if (r[0] < 6 && r[0] != 3 && r[0] != 4 && buffered(w, s)) wrong(w, 0x600);
    switch (r[0]) {
    case 0: r[2] = s->pointer; return 0;
    case 1:
        if (r[2] > o->length) {
            if (!(s->flags >> 31)) return E(outside);
            if ((e = extend(o, r[2]))) return e;
        }
        s->pointer = r[2];
        return 0;
    case 2: r[2] = o->length; return 0;
    case 3:
        if (!(s->flags >> 31)) wrong(w, 0x601);
        if (!buffered(w, s)) {
            if ((e = extend(o, r[2]))) return e;
            if (s->pointer > r[2]) s->pointer = r[2];
        } else if (r[2] > o->size) wrong(w, 0x602);
        o->length = r[2];
        return 0;
    case 4: r[2] = o->size; return 0;
    case 5: return s->pointer >= o->length ? (err)1 : 0;
    case 6: if (!buffered(w, s)) wrong(w, 0x603); r[2] = o->load; r[3] = o->exec; return 0;
    case 7: e = grow(o, r[2]); r[2] = o->size; return e;
    case 8:
        if (!r[3] || (r[2] | r[3]) % BUFFER || r[2] + r[3] > o->size) { wrong(w, 0x604); return E(outside); }
        mem_set(o->data + r[2], 0, r[3]);
        return 0;
    case 9: r[2] = o->load; r[3] = o->exec; return 0;
    }
    wrong(w, 0x605);
    return E(bad);
}
static err shut(work *w, u32 *r)
{
    stream *s = stream_of(w, r[1]);
    object *o = &w->o[s->object];
    if (r[2] || r[3]) {
        if (!(s->flags >> 31) && (r[2] != o->load || r[3] != o->exec)) wrong(w, 0x700);
        o->load = r[2];
        o->exec = r[3];
    }
    s->handle = 0;
    return 0;
}
static void info(object *o, u32 *r)
{
    r[0] = o->type;
    r[2] = o->load;
    r[3] = o->exec;
    r[4] = o->length;
    r[5] = o->access;
}
static err whole(work *w, u32 *r)
{
    const char *path = (const char *)r[1], *leaf;
    int in, i = find(w, path, &in, &leaf), j;
    object *o = i == NONE ? 0 : &w->o[i];
    err e;
    if (r[6]) mem_copy(w->special, (char *)r[6], 15);
    switch (r[0]) {
    case 0: case 7:
        if (r[5] < r[4]) wrong(w, 0x800);
        if ((e = make(w, path, 1, &i)) || (e = grow(&w->o[i], r[5] - r[4]))) return e;
        o = &w->o[i];
        if (!r[0]) mem_copy(o->data, (u8 *)r[4], r[5] - r[4]);
        o->length = r[5] - r[4];
        o->load = r[2];
        o->exec = r[3];
        r[6] = (u32)o->name;
        return 0;
    case 1: case 2: case 3: case 4:
        if (!o) return 0;
        if (r[0] < 3) o->load = r[2];
        if (r[0] & 1) o->exec = r[3];
        if (r[0] == 1 || r[0] == 4) o->access = r[5];
        return 0;
    case 5:
        if (o) info(o, r);
        else r[0] = 0;
        return 0;
    case 6:
        if (!o) { r[0] = 0; return 0; }
        if (o->access & 8) return E(is_locked);
        for (j = 1; j < OBJECTS; j++) if (w->o[j].type && w->o[j].in == i) return E(not_empty);
        info(o, r);
        give(o->data);
        o->type = 0;
        o->data = 0;
        return 0;
    case 8: return o ? 0 : make(w, path, 2, &i);
    case 255:
        if (!o || o->type != 1) { wrong(w, 0x801); return E(not_found); }
        mem_copy((u8 *)r[2], o->data, o->length);
        info(o, r);
        r[6] = (u32)o->name;
        return 0;
    }
    wrong(w, 0x802);
    return E(bad);
}

static void say_object(object *o)
{
    say(o->name);
    say(o->type == 2 ? " D " : " ");
    say_hex(o->load);
    say(" ");
    say_hex(o->length);
    say_line(o->access & 8 ? " L" : "");
}
/* Names in the directory at, which is of kind 14, 15 or 19 */
static err names(work *w, int at, u32 *r)
{
    u32 n, size, head = r[0] == 14 ? 0 : r[0] == 15 ? 20 : 29, left = r[5], got = 0, skip = r[4];
    char *to = (char *)r[2];
    int i;
    for (i = 1; i < OBJECTS; i++) {
        object *o = &w->o[i];
        if (!o->type || o->in != at) continue;
        if (skip) { skip--; continue; }
        if (got == r[3]) break;
        n = str_len(o->name) + 1;
        size = head ? (head + n + 3) & ~3u : n;
        if (size > left) break;
        if (head) {
            u32 *v = (u32 *)to;
            v[0] = o->load; v[1] = o->exec; v[2] = o->length; v[3] = o->access; v[4] = o->type;
            if (head == 29) {
                v[5] = 0;
                v[6] = o->exec;
                to[28] = o->load;
            }
        }
        mem_copy(to + head, o->name, n);
        to += size;
        left -= size;
        got++;
    }
    r[3] = got;
    r[4] = i == OBJECTS ? ~0u : r[4] + got;
    return 0;
}
/* A name with the lengths before it, as &00 <n> <name> &00 */
static void name_at(u8 *p, const char *s, int zero, u32 end)
{
    u32 n = str_len(s);
    if (zero) *p++ = 0;
    *p++ = n;
    mem_copy(p, s, n);
    p[n] = end;
}
static err function(work *w, u32 *r)
{
    const char *path = (const char *)r[1], *leaf, *other;
    int in, i = 0, j, k;
    if (r[0] < 7 || r[0] == 14 || r[0] == 15 || r[0] >= 19) {
        if (r[6]) mem_copy(w->special, (char *)r[6], 15);
        i = find(w, path, &in, &leaf);
        if (!*path && r[0] == 0) i = ROOT;
        if (!*path && r[0] == 1) i = NONE;
        if ((r[0] == 4 || r[0] == 5) && !*path) i = w->library;
        if (i == NONE && r[0] != 1 && r[0] != 6 && r[0] != 20) return E(not_found);
        if (i != NONE && r[0] != 6 && r[0] != 20 && w->o[i].type != 2) return E(not_found);
    }
    switch (r[0]) {
    case 0: w->csd = i; return 0;
    case 1:
        if (i == NONE && *path) return E(not_found);
        w->library = i == NONE ? ROOT : i;
        return 0;
    case 2: case 3: case 4: case 5:
        say("Dir. Mem:"); say_line(w->o[i].name);
        for (j = 1; j < OBJECTS; j++)
            if (w->o[j].type && w->o[j].in == i) {
                if (r[0] & 1) say_object(&w->o[j]);
                else { say(w->o[j].name); say(" "); }
            }
        if (!(r[0] & 1)) say_line("");
        return 0;
    case 6: case 20:
        if (i == NONE) return E(not_found);
        if (r[0] == 20) say("Full: ");
        say_object(&w->o[i]);
        return 0;
    case 7:
        if (r[1] == 1) wrong(w, 0x900);
        w->option = r[1] == 4 ? r[2] : 0;
        return r[1] && r[1] != 4 ? E(bad) : 0;
    case 8:
        i = find(w, path, &in, &leaf);
        j = find(w, (char *)r[2], &k, &other);
        if (i <= 0) { wrong(w, 0x901); return E(not_found); }
        r[1] = k == NONE || (j != NONE && j != i);
        if (r[1]) return 0;
        w->o[i].in = k;
        mem_set(w->o[i].name, 0, LEAF);
        for (j = 0; other[j] && j < LEAF; j++) w->o[i].name[j] = other[j];
        return 0;
    case 9:
        if ((i = find(w, path, &in, &leaf)) == NONE) return E(not_found);
        w->o[i].access = 0;
        for (other = (char *)r[2]; (u8)*other > ' '; other++)
            w->o[i].access |= up(*other) == 'L' ? 8 : up(*other) == 'W' ? 2 : up(*other) == 'R' ? 1 : 0;
        return 0;
    case 10: say_line("MemFS boots"); return 0;
    case 11: name_at((u8 *)r[2], "MemDisc", 0, w->option); return 0;
    case 12: name_at((u8 *)r[2], w->csd == ROOT ? "$" : w->o[w->csd].name, 1, 0); return 0;
    case 13: name_at((u8 *)r[2], w->library == ROOT ? "$" : w->o[w->library].name, 1, 0); return 0;
    case 14: case 15: case 19: return names(w, i, r);
    case 16: w->shut++; return 0;
    }
    wrong(w, 0x902);
    return E(bad);
}
static err many(work *w, u32 *r)
{
    stream *s = stream_of(w, r[1]);
    object *o = &w->o[s->object];
    u32 n = r[3], at = r[0] & 1 ? r[4] : s->pointer;
    err e;
    if (!(s->flags >> 28 & 1) || r[0] - 1 > 3) wrong(w, 0xA00);
    if (r[0] < 3) {
        if ((e = extend(o, at + n))) return e;
        mem_copy(o->data + at, (u8 *)r[2], n);
    } else {
        if (at >= o->length) { r[4] = at; return 0; }
        if (n > o->length - at) n = o->length - at;
        mem_copy((u8 *)r[2], o->data + at, n);
    }
    r[2] += n;
    r[3] -= n;
    r[4] = s->pointer = at + n;
    return 0;
}
err entry(u32 which, u32 *r, work *w)
{
    u32 flags = 0;
    __asm__ volatile ("mov %0, pc" : "=r" (flags));
    if ((flags & 0x0C000003) != 3) wrong(w, 0xB00);     /* SVC mode, interrupts on */
    switch (which) {
    case 0: return open(w, r);
    case 1: return get(w, r);
    case 2: return put(w, r);
    case 3: return arguments(w, r);
    case 4: return shut(w, r);
    case 5: return whole(w, r);
    case 6: return function(w, r);
    }
    return many(w, r);
}

err mem_start(u8 *base, work **private)
{
    extern const u32 block[] __attribute__((visibility("hidden")));
    u32 r[11] = { 12, (u32)base, (u8 *)block - base, (u32)private };
    work *w = room(sizeof *w);
    if (!w) return E(no_room);
    *private = w;
    mem_set(w, 0, sizeof *w);
    w->o[ROOT].type = 2;
    w->o[ROOT].name[0] = '$';
    return swi(OS_FSControl, r);
}
err mem_finish(work *w)
{
    u32 r[11] = { 16, (u32)"Mem" };
    int i;
    swi(OS_FSControl, r);
    for (i = 0; i < OBJECTS; i++) give(w->o[i].data);
    return 0;
}
err mem_command(u32 which, u32 ignored, work *w)
{
    u32 r[11] = { 14, (u32)"Mem" }, n = 0, i;
    (void)ignored;
    if (!which) return swi(OS_FSControl, r);
    if (which == 1) {
        for (i = 0; i < OPENS; i++) if (w->s[i].handle) n++;
        say_hex(w->mistakes); say(" mistakes, the first "); say_hex(w->why);
        say(", open "); say_hex(n); say_line("");
        say("Shut down "); say_hex(w->shut); say(", special "); say_line(w->special);
    } else {
        for (i = 1; i < OBJECTS; i++) if (w->o[i].type) n++;
        say_hex(n); say_line(" objects in memory");
    }
    return 0;
}
