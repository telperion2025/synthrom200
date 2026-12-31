/* SPDX-License-Identifier: Apache-2.0
 * netfs.c - the module NetFS: files on the file servers of the network.
 *
 * Written from the public descriptions of RISC OS 2 and of the protocol of
 * file servers only.  A request goes to port &99: the port for the reply, a
 * function, the handles of the user's root, the current directory and the
 * library, and what the function needs.  A reply has a code, an error number
 * and, after an error, its text.  Data comes and goes in packets of its own.
 */
#include "net.h"
#include "icons.inc"

typedef unsigned long long u64;
enum { SERVERS = 8, CACHED = 32, STREAMS = 24, NAME = 256, PACKET = 1280, BLOCK = 1024 };
enum { FS_NUMBER = 5, FS_ERROR = 0x10500, EACH = 20, NAMES = 11 };
enum { CMOS_STATION = 1, CMOS_NET, CMOS_NAME = 158, CMOS_NAME_LENGTH = 15, CMOS_LIB = 190, LIB_BIT = 0x40 };
/* functions of file servers */
enum { F_CLI, F_SAVE, F_LOAD, F_EXAMINE, F_OPEN = 6, F_CLOSE, F_GET = 10, F_PUT, F_ARGS, F_SET_ARGS,
       F_DISCS, F_INFO = 18, F_SET_INFO, F_DELETE, F_ENVIRONMENT, F_OPTION, F_BYE, F_FREE = 26,
       F_CREATE_DIRECTORY, F_RENAME, F_USER_FREE = 30 };
enum { FILE = 1, DIRECTORY = 2 };

typedef struct {
    u32 used, station, net, urd, csd, lib, option;
    char disc[18], user[24];
} server;
typedef struct { u32 station, net, drive; char name[17]; } disc;
typedef struct {
    server *s;                                  /* 0: not in use */
    u32 inner, handle, writes, type, load, exec, dir;   /* inner: the server's */
    char *name;
} stream;
typedef struct { u32 type, load, exec, length, access; } object;
typedef struct { server *s; u32 dir, opened; char name[NAME]; } place;

static struct {
    server servers[SERVERS];
    disc cache[CACHED];
    u32 cached, station, net;
    char name[17];                              /* of the server, not yet looked for */
    u32 tries, delay, peek_tries, peek_delay, wait, broadcast_wait;
    u32 port, waiting, length;                  /* of the reply; the length that came */
    stream streams[STREAMS];
    struct { u32 number; char text[84]; } error;
    char leaf[12];
    u8 out[PACKET], in[PACKET];                 /* the last request and reply */
} W;
#define DATA_OUT (W.out + 5)
#define DATA_IN  (W.in + 2)

ERROR(no_room, 0x101, "Memory full"); ERROR(not_logged_on, FS_ERROR | 0xBF, "Not logged on");
ERROR(not_found, FS_ERROR | 0xD6, "Not found"); ERROR(no_name, FS_ERROR | 0xA6, "Station name not found");
ERROR(not_present, FS_ERROR | 0xA7, "Station not present"); ERROR(too_many, FS_ERROR | 0xC0, "Too many open files");
ERROR(too_many_servers, FS_ERROR | 0xA8, "Too many file servers"); ERROR(bad_swi, 0x1E6, "Unknown NetFS operation");
ERROR(bad_name, FS_ERROR | 0xCC, "Bad file name"); ERROR(bad_reply, FS_ERROR | 0xA9, "Bad reply from the file server");
ERROR(not_directory, FS_ERROR | 0xBE, "Not a directory"); ERROR(cannot, FS_ERROR | 0xFE, "File servers cannot do that");
ERROR(too_big, FS_ERROR | 0xC6, "The file is too big for a file server"); ERROR(syntax, 0xDC, "Syntax: *I am [<file server>] <user name> [:|<password>]");
ERROR(escape, 0x11, "Escape"); ERROR(bad_handle, 0xDE, "Bad file handle"); ERROR(bad_option, FS_ERROR | 0xCB, "Bad option");
ERROR(is_locked, FS_ERROR | 0xC3, "Locked"); ERROR(overflow, 0x1E4, "Buffer overflow");

static u32 get24(const u8 *p) { return p[0] | p[1] << 8 | p[2] << 16; }
static u32 get32(const u8 *p) { return get24(p) | (u32)p[3] << 24; }
static void put24(u8 *p, u32 v) { p[0] = v; p[1] = v >> 8; p[2] = v >> 16; }
static void put32(u8 *p, u32 v) { put24(p, v); p[3] = v >> 24; }
/* A name with a return at its end -> what is after that */
static u8 *put_name(u8 *p, const char *s)
{
    while ((u8)*s > ' ') *p++ = *s++;
    *p++ = 13;
    return p;
}
/* n bytes with spaces at the end, or an end before that */
static void take_name(char *to, const u8 *p, u32 n)
{
    u32 i;
    for (i = 0; i < n && p[i] >= ' '; i++) to[i] = p[i];
    while (i && to[i - 1] == ' ') i--;
    to[i] = 0;
}

/* ---- packets ---- */

static err failed(u32 status, const server *s)
{
    u32 r[11] = { status, (u32)&W.error, sizeof W.error, s->station, s->net };
    return swi(Econet_ConvertStatusToError, r);
}
static err new_port(u32 *port)
{
    u32 r[11] = { 0 };
    err e = swi(Econet_AllocatePort, r);
    *port = r[0] & 0xFF;
    return e;
}
static void free_port(u32 port) { os(Econet_DeAllocatePort, port, 0, 0, 0); }
static err listen(const server *s, u32 port, void *to, u32 n, u32 *h)
{
    u32 r[11] = { port, s->station, s->net, (u32)to, n };
    err e = swi(Econet_CreateReceive, r);
    *h = r[0];
    return e;
}
static err hear(const server *s, u32 *h, u32 *n)
{
    u32 r[11] = { *h, W.wait, 0 };
    err e = swi(Econet_WaitForReception, r);
    *h = 0;
    if (e) return e;
    *n = r[6];
    return r[0] == RECEIVED ? 0 : failed(r[0], s);
}
static err transmit(const server *s, u32 port, const void *p, u32 n)
{
    u32 r[11] = { 0x80, port, s->station, s->net, (u32)p, n, W.tries, W.delay };
    err e = swi(Econet_DoTransmit, r);
    if (e) return e;
    return r[0] == TRANSMITTED ? 0 : failed(r[0], s);
}

/* Waits for a reply -> its error, if it has one */
static err reply(server *s)
{
    u32 i, n;
    err e;
    if (!W.waiting && (e = listen(s, W.port, W.in, sizeof W.in, &W.waiting))) return e;
    if ((e = hear(s, &W.waiting, &W.length))) return e;
    if (W.length < 2) return W.length && W.in[0] == 0 ? 0 : E(bad_reply);       /* only 0: it has got something */
    if (!W.in[1]) return 0;
    if (W.in[1] == 0xBF && s->used) s->used = 0;        /* it has forgotten who this is */
    W.error.number = FS_ERROR | W.in[1];
    for (i = 2, n = 0; i < W.length && W.in[i] >= ' ' && n < sizeof W.error.text - 1; i++) W.error.text[n++] = W.in[i];
    W.error.text[n] = 0;
    return (err)&W.error;
}
static void end(void)
{
    if (W.waiting) os(Econet_AbandonReceive, W.waiting, 0, 0, 0);
    W.waiting = 0;
    if (W.port) free_port(W.port);
    W.port = 0;
}
/* A request with n bytes at DATA_OUT.  first = the place of the user's root,
 * where some functions have a port, or 0; dir = that of the current directory.
 * After this end() is needed. */
static err request(server *s, u32 function, u32 n, u32 first, u32 dir)
{
    err e;
    if ((e = new_port(&W.port))) { W.port = 0; return e; }
    if ((e = listen(s, W.port, W.in, sizeof W.in, &W.waiting))) { W.waiting = 0; return e; }
    W.out[0] = W.port;
    W.out[1] = function;
    W.out[2] = first ? first : s->urd;
    W.out[3] = dir;
    W.out[4] = s->lib;
    if ((e = transmit(s, FS_PORT, W.out, n + 5))) return e;
    return reply(s);
}
static err ask(server *s, u32 function, u32 n, u32 dir)
{
    err e = request(s, function, n, 0, dir);
    end();
    return e;
}
static err ask_name(server *s, u32 function, u32 before, const char *name, u32 dir)
{
    return ask(s, function, put_name(DATA_OUT + before, name) - DATA_OUT, dir);
}
/* A line for the server's own commands */
static err command_line(server *s, const char *a, const char *b, const char *c, u32 dir)
{
    char *p = put_text((char *)DATA_OUT, a);
    if (*b) *p++ = ' ', p = put_text(p, b);
    if (*c) *p++ = ' ', p = put_text(p, c);
    *p++ = 13;
    return ask(s, F_CLI, (u8 *)p - DATA_OUT, dir);
}
static void breathe(void)                       /* interrupts are on after it */
{
    __asm__ volatile ("mov r0, pc\n\tbic r0, r0, #0x08000000\n\t.word 0xE330F000 @ teqp r0, #0\n\tmov r0, r0" : : : "r0", "cc");
}
static u32 status_of(u32 h)
{
    u32 r[11] = { h };
    return swi(Econet_ExamineReceive, r) ? NOT_PRESENT : r[0];
}
/* n bytes that come to a port.  W.waiting is there for the reply after them: if
 * that comes first the server had no more, and the rest becomes 0. */
static err fetch(server *s, u32 port, u8 *to, u32 n, u32 kind)
{
    u32 got = 0, m, h, from, st;
    err e;
    while (got < n) {
        if ((e = listen(s, port, to + got, n - got, &h))) return e;
        from = os(OS_ReadMonotonicTime, 0, 0, 0, 0);
        while ((st = status_of(h)) == RX_READY || st == RECEIVING) {
            if (status_of(W.waiting) == RECEIVED && status_of(h) == RX_READY) {
                os(Econet_AbandonReceive, h, 0, 0, 0);
                mem_set(to + got, 0, n - got);
                return 0;
            }
            if (os(OS_ReadMonotonicTime, 0, 0, 0, 0) - from > W.wait) break;
            breathe();
        }
        if ((e = hear(s, &h, &m))) return e;
        got += m;
        activity(kind | 1, got);
    }
    return 0;
}
/* n bytes from p, or zeros if that is 0, to the port that the reply names */
static err pour(server *s, const u8 *p, u32 n, u32 kind)
{
    u32 port = W.in[2], most = W.in[3] | W.in[4] << 8, m, sent = 0;
    err e;
    if (W.length < 5 || !most) return E(bad_reply);
    if (!p) {
        if (most > BLOCK) most = BLOCK;
        mem_set(W.out, 0, BLOCK);
    }
    while (sent < n) {
        m = n - sent < most ? n - sent : most;
        if ((e = listen(s, W.port, W.in, sizeof W.in, &W.waiting))
            || (e = transmit(s, port, p ? p + sent : W.out, m)) || (e = reply(s))) return e;
        sent += m;
        activity(kind | 1, sent);
    }
    while (W.length <= 2) if ((e = reply(s))) return e; /* that was for the last packet */
    return 0;
}

/* ---- servers ---- */

static server *logged_on(u32 station, u32 net)
{
    server *s;
    for (s = W.servers; s < W.servers + SERVERS; s++)
        if (s->used && s->station == station && s->net == net) return s;
    return 0;
}
static err peek(u32 station, u32 net)
{
    u32 got, r[11] = { MACHINE_PEEK, 0, station, net, (u32)&got, 4, W.peek_tries, W.peek_delay };
    server to = { .station = station, .net = net };
    err e = swi(Econet_DoImmediate, r);
    if (e) return e;
    if (r[0] == NO_CLOCK) return failed(NO_CLOCK, &to);
    return r[0] == TRANSMITTED ? 0 : E(not_present);
}
static int compare(const char *a, const char *b)
{
    while (*a && up((u8)*a) == up((u8)*b)) a++, b++;
    return up((u8)*a) - up((u8)*b);
}
/* A disc that a server has; the list is in the order of the names. */
static void add_disc(u32 station, u32 net, u32 drive, const u8 *name)
{
    disc d = { station, net, drive, "" };
    u32 i;
    take_name(d.name, name, 16);
    if (!d.name[0]) return;
    for (i = 0; i < W.cached; i++)
        if (W.cache[i].station == station && W.cache[i].net == net && !compare(W.cache[i].name, d.name)) return;
    if (W.cached == CACHED) return;
    for (i = W.cached++; i && compare(W.cache[i - 1].name, d.name) > 0; i--) W.cache[i] = W.cache[i - 1];
    W.cache[i] = d;
}
static void add_discs(u32 station, u32 net, const u8 *p, u32 n)
{
    u32 i;
    if (n < 3 || p[1]) return;
    for (i = 0; i < p[2] && 3 + (i + 1) * 17 <= n; i++) add_disc(station, net, p[3 + i * 17], p + 4 + i * 17);
}
static void ask_discs(server *s)
{
    DATA_OUT[0] = 0;
    DATA_OUT[1] = 8;
    if (!ask(s, F_DISCS, 2, s->csd)) add_discs(s->station, s->net, W.in, W.length);
}
/* Asks all servers what they are called.  Those where the user is logged on
 * are asked one by one too: not all answer a broadcast. */
static err discover(void)
{
    u32 port, from, r[11] = { 0 }, q[11];
    server *s;
    err e = new_port(&port);
    if (e) return e;
    W.cached = 0;
    activity(0x60, 0);
    swi(OS_ReadMonotonicTime, r);
    from = r[0];
    mem_set(W.out, 0, 7);
    W.out[0] = port;
    W.out[1] = F_DISCS;
    W.out[6] = 8;
    mem_set(q, 0, sizeof q);
    q[0] = 0x80; q[1] = FS_PORT; q[2] = q[3] = 255; q[4] = (u32)W.out; q[5] = 7; q[6] = 1;
    e = swi(Econet_DoTransmit, q);
    while (!e) {
        u32 b[11] = { port, 255, 255, (u32)W.in, sizeof W.in };
        swi(OS_ReadMonotonicTime, r);
        if (r[0] - from >= W.broadcast_wait) break;
        if ((e = swi(Econet_CreateReceive, b))) break;
        b[1] = W.broadcast_wait - (r[0] - from);
        b[2] = 0;
        if ((e = swi(Econet_WaitForReception, b)) || b[0] != RECEIVED) break;
        add_discs(b[3], b[4], W.in, b[6]);
    }
    activity(0x62, 0);
    free_port(port);
    for (s = W.servers; s < W.servers + SERVERS; s++) if (s->used) ask_discs(s);
    return e;
}
static disc *disc_called(const char *name)
{
    u32 i;
    for (i = 0; i < W.cached; i++) if (same_word(W.cache[i].name, name)) return &W.cache[i];
    return 0;
}
/* The server that the user calls name, perhaps after a colon: a number, of
 * which a part may be left out, or the name of a disc */
static err find_server(const char *name, u32 *station, u32 *net)
{
    u32 r[11] = { 0, 0 };
    disc *d;
    err e;
    if (*name == ':') name++;
    if ((u32)(*name - '0') < 10 || *name == '.') {
        r[1] = (u32)name;
        if ((e = swi(Econet_ReadStationNumber, r))) return e;
        *station = r[2] == ~0u ? W.station : r[2];
        *net = r[3] == ~0u ? W.net : r[3];
        return 0;
    }
    if (!(d = disc_called(name))) {
        if ((e = discover())) return e;
        if (!(d = disc_called(name))) return E(no_name);
    }
    *station = d->station;
    *net = d->net;
    return 0;
}
/* The name in the CMOS memory is looked for when it is needed. */
static err settle(void)
{
    err e = 0;
    if (W.name[0] && !(e = find_server(W.name, &W.station, &W.net))) W.name[0] = 0;
    return e;
}
static err server_for(const char *special, server **s)
{
    u32 station, net;
    err e = settle();
    if (special && *special) {
        if ((e = find_server(special, &station, &net))) return e;
    } else {
        if (e) return e;
        station = W.station;
        net = W.net;
    }
    return (*s = logged_on(station, net)) ? 0 : E(not_logged_on);
}

/* ---- names ---- */

static err open_directory(server *s, u32 dir, const char *name, u32 *h)
{
    err e;
    DATA_OUT[0] = 1;                            /* it must be there; only to read */
    DATA_OUT[1] = 1;
    e = ask_name(s, F_OPEN, 2, name, dir);
    *h = W.in[2];
    return e;
}
static void close_handle(server *s, u32 h)
{
    DATA_OUT[0] = h;
    ask(s, F_CLOSE, 1, s->csd);
}
static void leave(place *p)
{
    if (p->opened) close_handle(p->s, p->dir);
    p->opened = 0;
}
/* The names of the disc and of the directory dir: W.in from 3 on, 16 and 10 */
static err environment(server *s, u32 dir)
{
    err e = ask(s, F_ENVIRONMENT, 0, dir);
    return e ? e : W.length < 29 ? E(bad_reply) : 0;
}
/* From the directory of p to the one it is in.  The server gives another handle
 * for that and closes the first; if it is one of ours it has to be opened again. */
static err go_up(place *p)
{
    server *s = p->s;
    char leaf[12];
    u32 was = p->dir, now;
    err e;
    if ((e = environment(s, was))) return e;
    take_name(leaf, W.in + 19, 10);
    if (!leaf[0] || leaf[0] == '$') return 0;   /* there is nothing above it */
    if ((e = command_line(s, "DIR", "^", "", was))) return e;
    p->dir = W.in[2];
    if (p->opened) return 0;
    p->opened = 1;
    if ((e = open_directory(s, p->dir, leaf, &now))) return e;
    if (s->csd == was) s->csd = now;
    if (s->urd == was) s->urd = now;
    if (s->lib == was) s->lib = now;
    return 0;
}
static int like(const char *p, const char *s)
{
    for (;; p++, s++) {
        if (*p == '*') for (;; s++) {
            if (like(p + 1, s)) return 1;
            if (!*s) return 0;
        }
        if (!*p) return !*s;
        if (!*s || (*p != '#' && up((u8)*p) != up((u8)*s))) return 0;
    }
}
static int is_wild(const char *s)
{
    for (; *s; s++) if (*s == '*' || *s == '#') return 1;
    return 0;
}
/* The names in the directory from start on: *n of them, at W.in + 4, each a 10
 * and 10 letters */
static err read_names(server *s, u32 dir, u32 start, u32 *n)
{
    err e;
    if (start > 255) { *n = 0; return 0; }
    DATA_OUT[0] = 2;
    DATA_OUT[1] = start;
    DATA_OUT[2] = EACH;
    DATA_OUT[3] = 13;
    if ((e = ask(s, F_EXAMINE, 4, dir))) return e;
    *n = W.length > 2 ? W.in[2] : 0;
    if (4 + *n * NAMES > W.length) *n = 0;
    return 0;
}
/* The first name in the directory that is like the pattern -> W.leaf */
static err first_like(server *s, u32 dir, const char *pattern)
{
    u32 start, n, i;
    err e;
    for (start = 0; ; start += n) {
        if ((e = read_names(s, dir, start, &n))) return e;
        if (!n) return E(not_found);
        for (i = 0; i < n; i++) {
            take_name(W.leaf, W.in + 5 + i * NAMES, 10);
            if (like(pattern, W.leaf)) return 0;
        }
    }
}
/* Where path begins, and the rest of it, without ^ and wildcards.  whole = 0:
 * those in the last part stay.  After this leave() is needed, also after an
 * error. */
static err locate(server *s, const char *path, int whole, place *p)
{
    char *to = p->name, *part;
    u32 n;
    err e;
    p->s = s;
    p->dir = s->csd;
    p->opened = 0;
    *to = 0;
    if (str_len(path) > NAME - 16) return E(bad_name);
    if (*path == ':') {                         /* the disc that is selected needs no name */
        for (n = 0; path[n + 1] && path[n + 1] != '.' && s->disc[n] && up((u8)path[n + 1]) == up((u8)s->disc[n]); n++) ;
        if (!s->disc[n] && (!path[n + 1] || path[n + 1] == '.')) {
            path += n + 1;
            path += *path == '.';
            if (!*path) path = "$";
        }
    } else if (*path && (!path[1] || path[1] == '.')) {
        if (*path == '&') p->dir = s->urd;
        if (*path == '%') p->dir = s->lib;
        if (*path == '&' || *path == '%' || *path == '@') path += path[1] ? 2 : 1;
    }
    while (*path) {
        for (n = 0; path[n] && path[n] != '.'; n++) ;
        if (n == 1 && *path == '^') {
            if (to == p->name) {
                if ((e = go_up(p))) return e;
            } else {                            /* without the part before it */
                while (to > p->name && *--to != '.') ;
                if (!*p->name || (to == p->name && p->name[0] == '$')) to = put_text(p->name, "$");
                *to = 0;
            }
        } else {
            if (to > p->name) *to++ = '.';
            part = to;
            mem_copy(to, path, n);
            to += n;
            *to = 0;
            if (is_wild(part) && (whole || path[n])) {
                char kept[NAME];
                u32 h = p->dir, in = part > p->name;
                put_text(kept, part);
                if (in) {
                    part[-1] = 0;
                    if ((e = open_directory(s, p->dir, p->name, &h))) return e;
                    part[-1] = '.';
                }
                e = first_like(s, h, kept);
                if (in) close_handle(s, h);
                if (e) return e;
                to = put_text(part, W.leaf);
            }
        }
        path += n;
        path += *path == '.';
    }
    return 0;
}
/* The same up to the last part, which is then at *leaf; the directory it is in
 * is open. */
static err locate_parent(server *s, const char *path, place *p, char **leaf)
{
    char *q, *last = 0;
    u32 h;
    err e = locate(s, path, 0, p);
    *leaf = p->name;
    if (e) return e;
    for (q = p->name; *q; q++) if (*q == '.') last = q;
    if (!last) return 0;
    *last = 0;
    e = open_directory(s, p->dir, p->name, &h);
    leave(p);
    if (e) return e;
    p->dir = h;
    p->opened = 1;
    *leaf = last + 1;
    return 0;
}
/* ---- objects ---- */

static u32 to_access(u32 v)                     /* of the server, to that of RISC OS */
{
    return (v >> 2 & 3) | (v >> 4 & 1) << 3 | (v & 3) << 4;
}
static u32 from_access(u32 v) { return (v & 3) << 2 | (v >> 3 & 1) << 4 | (v >> 4 & 3); }
static int top(const char *name) { return !*name || (*name == '$' && !name[1]); }
static err read_info(server *s, u32 dir, const char *name, object *o)
{
    err e;
    mem_set(o, 0, sizeof *o);
    if (top(name)) {
        o->type = DIRECTORY;
        o->access = 3;
        return 0;
    }
    DATA_OUT[0] = 5;
    if ((e = ask_name(s, F_INFO, 1, name, dir))) return (e->number & 0xFF) == 0xD6 ? 0 : e;
    o->type = DATA_IN[0];
    if (!o->type) return 0;
    if (W.length < 15) return E(bad_reply);
    o->load = get32(DATA_IN + 1);
    o->exec = get32(DATA_IN + 5);
    o->length = get24(DATA_IN + 9);
    o->access = to_access(DATA_IN[12]);
    if (o->type != FILE) o->type = DIRECTORY;
    return 0;
}
/* The directory that path is, open: its handle is p->dir */
static err locate_directory(server *s, const char *path, place *p)
{
    object o;
    u32 h;
    err e = locate(s, path, 1, p);
    if (e || !p->name[0]) return e;
    if ((e = read_info(s, p->dir, p->name, &o))) return e;
    if (o.type != DIRECTORY) return o.type ? E(not_directory) : E(not_found);
    e = open_directory(s, p->dir, p->name, &h);
    leave(p);
    if (e) return e;
    p->dir = h;
    p->opened = 1;
    return 0;
}

/* 1: all, 2: load address, 3: execution address, 4: access */
static err write_info(server *s, u32 dir, const char *name, u32 which, u32 load, u32 exec, u32 access)
{
    u8 *p = DATA_OUT;
    *p++ = which;
    if (which < 3) put32(p, load), p += 4;
    if (which == 1 || which == 3) put32(p, exec), p += 4;
    if (which == 1 || which == 4) *p++ = from_access(access);
    return ask_name(s, F_SET_INFO, p - DATA_OUT, name, dir);
}
static u32 now(u32 *exec)                       /* as the date of a file */
{
    u8 t[8];
    t[0] = 3;
    os(OS_Word, 14, (u32)t, 0, 0);
    *exec = get32(t);
    return t[4];
}
static err open_file(server *s, u32 dir, const char *name, int there, int reads, u32 *h)
{
    err e;
    DATA_OUT[0] = there;                        /* 0: it may be new */
    DATA_OUT[1] = reads;
    e = ask_name(s, F_OPEN, 2, name, dir);
    *h = W.in[2];
    return e;
}
static err set_extent(server *s, u32 h, u32 n)
{
    if (n >> 24) return E(too_big);
    DATA_OUT[0] = h;
    DATA_OUT[1] = 1;
    put24(DATA_OUT + 2, n);
    return ask(s, F_SET_ARGS, 5, s->csd);
}
/* By opening it: the call that creates a file (29) stops aun-filestore's server
 * if the file is new. */
static err create(server *s, u32 dir, const char *name, u32 load, u32 exec, u32 n)
{
    u32 h;
    err e;
    if (n >> 24) return E(too_big);
    if ((e = open_file(s, dir, name, 0, 0, &h))) return e;
    e = set_extent(s, h, n);
    close_handle(s, h);
    if (!e) e = write_info(s, dir, name, 2, load, exec, 0);
    if (!e) e = write_info(s, dir, name, 3, load, exec, 0);
    return e;
}
static err save(server *s, u32 dir, const char *name, u32 load, u32 exec, const u8 *from, u32 n)
{
    err e;
    if (n >> 24) return E(too_big);
    if (!n) return create(s, dir, name, load, exec, 0);
    if ((e = new_port(&W.port))) { W.port = 0; return e; }
    activity(0x20, n);
    put32(DATA_OUT, load);
    put32(DATA_OUT + 4, exec);
    put24(DATA_OUT + 8, n);
    W.out[0] = W.out[2] = W.port;               /* what is said about each packet comes there too */
    W.out[1] = F_SAVE;
    W.out[3] = dir;
    W.out[4] = s->lib;
    if (!(e = listen(s, W.port, W.in, sizeof W.in, &W.waiting))
        && !(e = transmit(s, FS_PORT, W.out, put_name(DATA_OUT + 11, name) - W.out)) && !(e = reply(s)))
        e = pour(s, from, n, 0x20);
    end();
    activity(0x22, 0);
    return e;
}
static err load(server *s, u32 dir, const char *name, u8 *to, object *o)
{
    u32 port;
    err e = new_port(&port);
    if (e) return e;
    if (!(e = request(s, F_LOAD, put_name(DATA_OUT, name) - DATA_OUT, port, dir))) {
        o->type = FILE;
        o->load = get32(DATA_IN);
        o->exec = get32(DATA_IN + 4);
        o->length = get24(DATA_IN + 8);
        o->access = to_access(DATA_IN[11]);
        activity(0x10, o->length);
        if (!(e = listen(s, W.port, W.in, sizeof W.in, &W.waiting))
            && !(e = fetch(s, port, to, o->length, 0x10))) e = reply(s);
        activity(0x12, 0);
    }
    end();
    free_port(port);
    return e;
}
static u32 block_request(u32 h, u32 n, u32 at)
{
    DATA_OUT[0] = h;
    DATA_OUT[1] = 1;                            /* not at the pointer */
    put24(DATA_OUT + 2, n);
    put24(DATA_OUT + 5, at);
    return 8;
}
static err get_bytes(server *s, u32 h, u8 *to, u32 n, u32 at)
{
    u32 port;
    err e = new_port(&port);
    if (e) return e;
    activity(0x40, n);
    if (!(e = request(s, F_GET, block_request(h, n, at), port, s->csd))
        && !(e = listen(s, W.port, W.in, sizeof W.in, &W.waiting))
        && !(e = fetch(s, port, to, n, 0x40))) e = reply(s);
    end();
    activity(0x42, 0);
    free_port(port);
    return e;
}
static err put_bytes(server *s, u32 h, const u8 *from, u32 n, u32 at)
{
    err e;
    if ((at + n) >> 24) return E(too_big);
    activity(0x50, n);
    if (!(e = request(s, F_PUT, block_request(h, n, at), 0, s->csd))) e = pour(s, from, n, 0x50);
    end();
    activity(0x52, 0);
    return e;
}

/* ---- logging on ---- */

static void close_streams(server *s)
{
    u32 i;
    for (i = 0; i < STREAMS; i++) if (W.streams[i].s == s) os(OS_Find, 0, W.streams[i].handle, 0, 0);
}
static err log_off(server *s)
{
    err e;
    close_streams(s);
    e = ask(s, F_BYE, 0, s->csd);
    s->used = 0;
    service(Service_NetFS);
    return e;
}
static err log_on(u32 station, u32 net, const char *user, const char *password)
{
    server *s = logged_on(station, net), *t;
    place p;
    err e;
    if ((e = peek(station, net))) return e;
    if (s) {
        close_streams(s);
        s->used = 0;
    }
    for (s = 0, t = W.servers; t < W.servers + SERVERS; t++) if (!t->used) s = t;
    if (!s) return E(too_many_servers);
    mem_set(s, 0, sizeof *s);
    s->station = station;
    s->net = net;
    if ((e = command_line(s, "I AM", user, password, 0))) return e;
    if (W.length < 6) return E(bad_reply);
    s->urd = W.in[2];
    s->csd = W.in[3];
    s->lib = W.in[4];
    s->option = W.in[5];
    s->used = 1;
    take_name(s->user, (const u8 *)user, sizeof s->user - 1);
    if ((e = environment(s, s->csd))) return e;
    take_name(s->disc, W.in + 3, 16);
    ask_discs(s);
    W.station = station;
    W.net = net;
    W.name[0] = 0;
    if (cmos(CMOS_LIB) & LIB_BIT && !locate_directory(s, "$.ArthurLib", &p)) s->lib = p.dir;
    service(Service_NetFS);
    return 0;
}
static err boot(server *s)
{
    static const char what[3][20] = { "Load &.!ArmBoot", "Run &.!ArmBoot", "Exec &.!ArmBoot" };
    u32 r[11] = { 0 };
    if (s->option - 1 > 2) return 0;
    r[0] = (u32)what[s->option - 1];
    return swi(OS_CLI, r);
}
/* A line that is not shown -> its length, or an error */
static err secret(const char *question, char *to, u32 most)
{
    u32 n = 0, r[11];
    say(question);
    for (;;) {
        err e = swi(OS_ReadC, r);
        if (e) return e;
        if (r[10] & CARRY) {
            os(OS_Byte, 126, 0, 0, 0);
            return E(escape);
        }
        if (r[0] == 13) break;
        if (r[0] == 21 || r[0] == 127) {
            u32 all = r[0] == 21;
            while (n && (n--, say_char(127), all)) ;
        } else if (r[0] > ' ' && n < most) {
            to[n++] = r[0];
            say_char('-');
        }
    }
    to[n] = 0;
    new_line();
    return 0;
}
/* The words of a line, each with its end */
static u32 words(const char *s, char (*to)[24], u32 most)
{
    u32 n = 0, i;
    for (s = skip(s); (u8)*s > ' ' && n < most; s = after(s), n++) {
        for (i = 0; (u8)s[i] > ' ' && i < 23; i++) to[n][i] = s[i];
        to[n][i] = 0;
    }
    return n;
}
static int server_word(const char *s) { return *s == ':' || (u32)(*s - '0') < 10; }
static err log_on_line(const char *line)
{
    char w[4][24], *user = w[0], *password;
    u32 n = words(line, w, 4), i = 0, station, net;
    server *s;
    err e = 0;
    if (n > 1 && server_word(w[0])) {
        if ((e = find_server(w[i++], &station, &net))) return e;
    } else {
        if ((e = settle())) return e;
        station = W.station;
        net = W.net;
    }
    if (i == n || i + 2 < n) return E(syntax);
    user = w[i++];
    password = w[i];
    if (i == n) w[i = 3][0] = 0, password = w[3];
    else if (*password == ':' && !password[1] && (e = secret("Password: ", password, 22))) return e;
    if ((e = log_on(station, net, user, password))) return e;
    return (s = logged_on(station, net)) ? boot(s) : 0;
}

/* ---- the filing system ---- */

static stream *stream_of(u32 h) { return h - 1 < STREAMS && W.streams[h - 1].s ? &W.streams[h - 1] : 0; }
static err open_stream(server *s, u32 *r)
{
    place p;
    object o;
    stream *f;
    u32 i, h, how = r[0];
    err e = locate(s, (const char *)r[1], 1, &p);
    if (!e) e = read_info(s, p.dir, p.name, &o);
    if (e && (e->number & 0xFF) == 0xD6 && how != 1) e = 0, o.type = 0;
    if (e) goto out;
    r[1] = 0;
    for (i = 0; i < STREAMS && W.streams[i].s; i++) ;
    if (i == STREAMS) { e = E(too_many); goto out; }
    f = &W.streams[i];
    if (how == 1) {
        o.type = FILE;
        o.load = 0xFFFFFD00 | now(&o.exec);
        if ((e = create(s, p.dir, p.name, o.load, o.exec, 0))) goto out;
        o.length = 0;
    }
    if (!o.type) goto out;
    h = 0;
    if (o.type == FILE && (e = open_file(s, p.dir, p.name, 1, !how, &h))) goto out;
    if (!(f->name = room(str_len(p.name) + 1))) {
        if (h) close_handle(s, h);
        e = E(no_room);
        goto out;
    }
    put_text(f->name, p.name);
    f->s = s;
    f->inner = h;
    f->handle = r[3];
    f->writes = !!how;
    f->type = o.type;
    f->load = o.load;
    f->exec = o.exec;
    f->dir = p.opened ? 0 : p.dir;              /* 0: it will not be there later */
    r[0] = (how ? 3u : 1u) << 30 | (o.type == DIRECTORY ? 1u << 29 : 0);
    r[1] = i + 1;
    r[2] = BLOCK;
    r[3] = o.length;
    r[4] = (o.length + BLOCK - 1) & -BLOCK;
out:
    leave(&p);
    return e;
}
static err stamp(stream *f, u32 load, u32 exec)
{
    if ((!load && !exec) || !f->writes || (f->name[0] != '$' && !f->dir)
        || (load == f->load && exec == f->exec)) return 0;
    f->load = load;
    f->exec = exec;
    write_info(f->s, f->dir ? f->dir : f->s->csd, f->name, 2, load, 0, 0);
    write_info(f->s, f->dir ? f->dir : f->s->csd, f->name, 3, 0, exec, 0);
    return 0;
}
static err arguments(stream *f, u32 *r)
{
    server *s = f->s;
    u32 at, end, n;
    err e;
    switch (r[0]) {
    case 3: return set_extent(s, f->inner, r[2]);
    case 4:
        DATA_OUT[0] = f->inner;
        DATA_OUT[1] = 1;
        if ((e = ask(s, F_ARGS, 2, s->csd))) return e;
        r[2] = (get24(DATA_IN) + BLOCK - 1) & -BLOCK;
        return 0;
    case 6: r[2] = f->load; r[3] = f->exec; return 0;
    case 7: return r[2] >> 24 ? E(too_big) : 0; /* a file grows when it is written */
    case 8:
        for (at = r[2], end = at + r[3]; at < end; at += n) {
            n = end - at < 0x4000 ? end - at : 0x4000;
            if ((e = put_bytes(s, f->inner, 0, n, at))) return e;
        }
        return 0;
    case 9: r[2] = f->load; r[3] = f->exec; return 0;
    }
    return E(cannot);
}
static err close_stream(stream *f, u32 *r)
{
    server *s = f->s;
    err e = 0;
    if (f->inner) {
        DATA_OUT[0] = f->inner;
        e = ask(s, F_CLOSE, 1, s->csd);
    }
    if (!e) stamp(f, r[2], r[3]);
    give(f->name);
    f->s = 0;
    return e;
}
static err whole_file(server *s, u32 *r)
{
    place p;
    object o;
    char *leaf;
    u32 why = r[0];
    err e;
    if (why == 8) {                             /* a directory */
        if (!(e = locate_parent(s, (const char *)r[1], &p, &leaf))
            && !(e = read_info(s, p.dir, leaf, &o)) && !o.type) {
            DATA_OUT[0] = 19;                   /* its size, for some servers */
            e = ask_name(s, F_CREATE_DIRECTORY, 1, leaf, p.dir);
        }
        leave(&p);
        return e;
    }
    e = locate(s, (const char *)r[1], 1, &p);
    if (e && (e->number & 0xFF) == 0xD6 && why && why < 7) {
        leave(&p);
        if (why >= 5) r[0] = 0;
        return 0;
    }
    if (!e) switch (why) {
    case 0: e = save(s, p.dir, p.name, r[2], r[3], (const u8 *)r[4], r[5] - r[4]); break;
    case 7:
        e = create(s, p.dir, p.name, r[2], r[3], r[5] - r[4]);
        break;
    case 1: case 2: case 3: case 4:
        e = write_info(s, p.dir, p.name, why, r[2], r[3], r[5]);
        if (e && (e->number & 0xFF) == 0xD6) e = 0;
        break;
    case 5: case 6:
        if ((e = read_info(s, p.dir, p.name, &o))) break;
        if (why == 6 && o.type) {
            if (o.access & 8) { e = E(is_locked); break; }
            if ((e = ask_name(s, F_DELETE, 0, p.name, p.dir))) break;
        }
        r[0] = o.type;
        r[2] = o.load;
        r[3] = o.exec;
        r[4] = o.length;
        r[5] = o.access;
        break;
    case 255:
        if ((e = load(s, p.dir, p.name, (u8 *)r[2], &o))) break;
        r[2] = o.load;
        r[3] = o.exec;
        r[4] = o.length;
        r[5] = o.access;
        break;
    default: e = E(cannot);
    }
    if (why == 0 || why == 7 || why == 255) {   /* the leaf, for *Opt 1 */
        for (leaf = p.name; *leaf; leaf++) if (*leaf == '.') mem_copy(p.name, leaf + 1, str_len(leaf)), leaf = p.name;
        take_name(W.leaf, (u8 *)p.name, 10);
        r[6] = (u32)W.leaf;
    }
    leave(&p);
    return e;
}

/* ---- listing ---- */

static void say_padded(const char *s, u32 n)
{
    for (; *s; s++) {
        say_char((u8)*s);
        if (n) n--;
    }
    while (n--) say_char(' ');
}
static void access_text(char *p, const object *o)
{
    if (o->type == DIRECTORY) *p++ = 'D';
    if (o->access & 8) *p++ = 'L';
    if (o->access & 2) *p++ = 'W';
    if (o->access & 1) *p++ = 'R';
    *p++ = '/';
    if (o->access & 0x20) *p++ = 'w';
    if (o->access & 0x10) *p++ = 'r';
    *p = 0;
}
static void say_hex(u32 v, u32 digits)
{
    while (digits--) say_char("0123456789ABCDEF"[v >> 4 * digits & 15]);
}
/* The columns of *Info, or with everything */
static void say_object(const char *name, const object *o, int everything)
{
    char text[40];
    say_padded(name, 12);
    access_text(text, o);
    say_padded(text, 8);
    if (o->load >> 20 == 0xFFF) {
        u32 r[11] = { 18, 0, o->load >> 8 & 0xFFF }, name4[3] = { 0, 0, 0 };
        u8 t[5];
        swi(OS_FSControl, r);
        name4[0] = r[2];
        name4[1] = r[3];
        say_padded((char *)name4, 9);
        put32(t, o->exec);
        t[4] = o->load;
        os(0x200C0, (u32)t, (u32)text, sizeof text, 0);        /* OS_ConvertStandardDateAndTime */
        say(text);
        say(" ");
    }
    if (o->load >> 20 != 0xFFF || everything) {
        say_hex(o->load, 8);
        say(" ");
        say_hex(o->exec, 8);
        say(" ");
    }
    if (o->type == FILE) {
        char *p = put_number(text, o->length);
        say_padded("", 8 - (p - text < 8 ? p - text : 8));
        say(text);
        say(" bytes");
    }
    new_line();
}
/* All objects in p->dir that are like the pattern.  what: 0 names in columns, 1
 * lines, 2 lines with everything, 3 changes the access */
static err each(place *p, const char *pattern, u32 what, u32 access, u32 *found)
{
    char some[EACH][12], text[8];
    u32 start, n, i, r[11] = { 256 }, column = 0, columns = 80;
    object o;
    err e;
    *found = 0;
    if (!what) {
        static const int mode[2] = { 0x100, -1 };
        int wide = 0;
        r[0] = (u32)mode; r[1] = (u32)&wide;
        if (!swi(OS_ReadVduVariables, r) && wide >= 20) columns = wide;
    }
    for (start = 0; ; start += n) {
        if ((e = read_names(p->s, p->dir, start, &n))) return e;
        if (!n) break;
        for (i = 0; i < n; i++) take_name(some[i], W.in + 5 + i * NAMES, 10);
        for (i = 0; i < n; i++) {
            if (!like(pattern, some[i])) continue;
            ++*found;
            if (what == 3) {
                if ((e = write_info(p->s, p->dir, some[i], 4, 0, 0, access))) return e;
                continue;
            }
            if ((e = read_info(p->s, p->dir, some[i], &o))) return e;
            if (what) { say_object(some[i], &o, what == 2); continue; }
            if (column + 20 > columns) { new_line(); column = 0; }
            say_padded(some[i], 12);
            access_text(text, &o);
            say_padded(text, column + 40 <= columns ? 8 : 0);
            column += 20;
        }
    }
    if (column) new_line();
    return 0;
}
static err say_directory(server *s, const char *label, u32 dir)
{
    char name[12], on[18];
    err e = environment(s, dir);
    if (e) return e;
    take_name(on, W.in + 3, 16);
    take_name(name, W.in + 19, 10);
    say(label);
    say("Net::");
    say(on);
    say(".");
    say(name[0] ? name : "$");
    return 0;
}
static err catalogue(server *s, const char *path, int lines, int library)
{
    static const char options[4][5] = { "Off", "Load", "Run", "Exec" };
    place p;
    u32 found;
    err e;
    if (library && !*path) path = "%";
    if (!(e = locate_directory(s, path, &p)) && !(e = say_directory(s, "Dir. ", p.dir))) {
        say("  Option 0");
        say_char('0' + (s->option & 3));
        say(" (");
        say(options[s->option & 3]);
        say_line(")");
        if (!(e = say_directory(s, "CSD  ", s->csd))) {
            new_line();
            if (!(e = say_directory(s, "Lib. ", s->lib))) {
                new_line();
                if (!(e = say_directory(s, "URD  ", s->urd))) {
                    new_line();
                    e = each(&p, "*", lines, 0, &found);
                }
            }
        }
    }
    leave(&p);
    return e;
}
static err matching(server *s, const char *path, u32 what, u32 access)
{
    place p;
    char *leaf, pattern[NAME];
    u32 found = 0;
    err e = locate_parent(s, path, &p, &leaf);
    if (!e) {
        if (top(leaf)) e = what == 3 ? E(cannot) : E(bad_name);
        else {
            put_text(pattern, leaf);
            e = each(&p, pattern, what, access, &found);
            if (!e && !found) e = E(not_found);
        }
    }
    leave(&p);
    return e;
}
/* 14: names, 15 and 19: what the catalogue has about each before them */
static err read_directory(server *s, u32 *r)
{
    char some[EACH][12], *to = (char *)r[2];
    u32 left = r[5], at = r[4], got = 0, n, i, size, head = r[0] == 14 ? 0 : r[0] == 15 ? 20 : 29, v[8];
    place p;
    object o;
    err e = locate_directory(s, (const char *)r[1], &p);
    while (!e && got < r[3]) {
        if ((e = read_names(s, p.dir, at, &n))) break;
        if (!n) { at = ~0u; break; }
        for (i = 0; i < n; i++) take_name(some[i], W.in + 5 + i * NAMES, 10);
        for (i = 0; i < n && got < r[3]; i++) {
            size = head + str_len(some[i]) + 1;
            if (head) size = (size + 3) & ~3u;
            if (size > left) goto full;
            if (head) {
                if ((e = read_info(s, p.dir, some[i], &o))) goto full;
                v[0] = o.load; v[1] = o.exec; v[2] = o.length; v[3] = o.access; v[4] = o.type;
                v[5] = 0;
                v[6] = o.exec;                  /* the date again */
                v[7] = o.load;
                if (o.load >> 20 != 0xFFF) v[6] = v[7] = 0;
                mem_copy(to, v, head);
            }
            put_text(to + head, some[i]);
            to += size;
            left -= size;
            got++;
            at++;
        }
    }
full:
    leave(&p);
    if (e) return e;
    r[3] = got;
    r[4] = at;
    return 0;
}

/* ---- other functions ---- */

static int in_use(server *s, u32 h)
{
    u32 i;
    if (h == s->urd || h == s->lib || h == s->csd) return 1;
    for (i = 0; i < STREAMS; i++) if (W.streams[i].s == s && W.streams[i].dir == h) return 1;
    return 0;
}
static err select_directory(server *s, const char *path, u32 *which)
{
    place p;
    u32 was = *which;
    err e;
    if (!*path) *which = s->urd;
    else {
        if ((e = locate_directory(s, path, &p))) { leave(&p); return e; }
        was = *which;                           /* ^ may have changed it */
        *which = p.dir;
    }
    if (!in_use(s, was)) close_handle(s, was);
    return 0;
}
static err rename(server *s, server *t, u32 *r)
{
    place p, q;
    char *a, *b;
    object o;
    u8 *to;
    err e;
    q.opened = 0;
    r[1] = 1;
    if (s != t) return 0;
    if (!(e = locate_parent(s, (const char *)r[0], &p, &a)) && !(e = locate_parent(s, (const char *)r[2], &q, &b))
        && !(e = read_info(s, q.dir, b, &o))) {
        if (!o.type || (p.dir == q.dir && !compare(a, b))) {
            to = DATA_OUT;
            *to++ = p.dir;
            to = put_name(to, a);
            *to++ = q.dir;
            to = put_name(to, b);
            if (!(e = ask(s, F_RENAME, to - DATA_OUT, s->csd))) r[1] = 0;
        }
    }
    leave(&p);
    leave(&q);
    return e;
}
/* <length> <name>, with a 0 before and a byte after it if they are wanted */
static void name_at(u8 *p, const char *name, int zero, u32 last)
{
    u32 n = str_len(name);
    if (zero) *p++ = 0;
    *p++ = n;
    mem_copy(p, name, n);
    p[n] = last;
}
static err selected_name(server *s, u32 dir, u8 *to)
{
    char name[12];
    err e = environment(s, dir);
    if (e) return e;
    take_name(name, W.in + 19, 10);
    name_at(to, name[0] ? name : "$", 1, 0);
    return 0;
}
static err function(u32 *r)
{
    const char *path = (const char *)r[1], *a;
    server *s, *t;
    u32 v, public;
    err e;
    if (r[0] == 16) {
        for (s = W.servers; s < W.servers + SERVERS; s++) if (s->used) log_off(s);
        return 0;
    }
    if (r[0] == 10) {
        if ((e = settle()) || (e = log_on(W.station, W.net, "BOOT", ""))) return e;
        return (s = logged_on(W.station, W.net)) ? boot(s) : 0;
    }
    if (r[0] == 17) { say_line("Synthrom Network Filing System"); return 0; }
    if ((e = server_for(r[0] == 7 || (r[0] > 10 && r[0] < 14) ? 0 : (const char *)r[6], &s))) {
        if (r[0] < 11 || r[0] > 13) return e;
        name_at((u8 *)r[2], "Unset", r[0] > 11, 0);
        return 0;
    }
    switch (r[0]) {
    case 0: return select_directory(s, path, &s->csd);
    case 1: return select_directory(s, *path ? path : "$.Library", &s->lib);
    case 2: case 3: case 4: case 5: return catalogue(s, path, r[0] & 1, r[0] > 3);
    case 6: return matching(s, path, 1, 0);
    case 20: return matching(s, path, 2, 0);
    case 7:
        if (r[1] && r[1] != 4) return E(bad_option);
        if (r[1] == 0) return 0;
        if (r[2] > 3) return E(bad_option);
        DATA_OUT[0] = r[2];
        if (!(e = ask(s, F_OPTION, 1, s->csd))) s->option = r[2];
        return e;
    case 8:
        if ((e = server_for((const char *)r[7], &t))) return e;
        {
            u32 q[3] = { r[1], 0, r[2] };
            e = rename(s, t, q);
            r[1] = q[1];
            return e;
        }
    case 9:
        for (v = public = 0, a = (const char *)r[2]; (u8)*a > ' '; a++) {
            if (*a == '/') public = 4;
            if (up((u8)*a) == 'L') v |= 8;
            if (up((u8)*a) == 'W') v |= 2 << public;
            if (up((u8)*a) == 'R') v |= 1 << public;
        }
        return matching(s, path, 3, v);
    case 11: name_at((u8 *)r[2], s->disc, 0, s->option); return 0;
    case 12: return selected_name(s, s->csd, (u8 *)r[2]);
    case 13: return selected_name(s, s->lib, (u8 *)r[2]);
    case 14: case 15: case 19: return read_directory(s, r);
    }
    return E(cannot);
}
/* Net#Icons:Sprites is the file with the icon for NetFiler: the window manager
 * takes sprites only from files. */
static int is_icons(u32 *r)
{
    if (!r[6] || !same_word((const char *)r[6], "Icons")) return 0;
    if (r[0] == 255) mem_copy((void *)r[2], icons, sizeof icons);
    r[0] = 1;
    r[2] = 0xFFFFF900;
    r[3] = 0;
    r[4] = sizeof icons;
    r[5] = 1;
    return 1;
}
err netfs_entry(u32 which, u32 *r)
{
    server *s;
    stream *f;
    err e;
    if (which == 6) return function(r);
    if (which == 0 || which == 5) {
        if (which && (r[0] == 5 || r[0] == 255) && is_icons(r)) return 0;
        if ((e = server_for((const char *)r[6], &s))) return e;
        return which ? whole_file(s, r) : open_stream(s, r);
    }
    if (!(f = stream_of(r[1]))) return E(bad_handle);
    if (which != 4 && f->type != FILE) return E(cannot);
    switch (which) {
    case 1: return get_bytes(f->s, f->inner, (u8 *)r[2], r[3], r[4]);
    case 2: return put_bytes(f->s, f->inner, (const u8 *)r[2], r[3], r[4]);
    case 3: return arguments(f, r);
    }
    return close_stream(f, r);
}

/* ---- SWIs ---- */

static err operation(server *s, u32 *r)
{
    u32 n;
    err e;
    if (r[2] > sizeof W.out - 5) return E(overflow);
    mem_copy(DATA_OUT, (void *)r[1], r[2]);
    if ((e = ask(s, r[0] & 0xFF, r[2], s->csd))) return e;
    n = W.length - 2;
    if (n > r[3]) return E(overflow);
    mem_copy((void *)r[1], DATA_IN, n);
    r[0] = W.in[0];
    r[3] = n;
    return 0;
}
static void put_entry(u8 *p, u32 station, u32 net, u32 drive, const char *name)
{
    mem_set(p, 0, 20);
    p[0] = station;
    p[1] = net;
    p[2] = drive;
    put_text((char *)p + 3, name);
}
static err enumerate(u32 *r, int cache)
{
    u32 i, k = 0, got = 0, pass;
    u8 *to = (u8 *)r[1];
    server *s;
    for (pass = 0; pass < (cache ? 1 : 2); pass++)
        for (i = 0; i < (cache ? W.cached : SERVERS); i++) {
            s = &W.servers[i];
            /* the current one is the last */
            if (!cache && (!s->used || (s == logged_on(W.station, W.net)) != (int)pass)) continue;
            if (k++ < r[0]) continue;
            if (got == r[3] || (got + 1) * 20 > r[2]) { r[0] = k - 1; r[3] = got; return 0; }
            if (cache) put_entry(to, W.cache[i].station, W.cache[i].net, W.cache[i].drive, W.cache[i].name);
            else put_entry(to, s->station, s->net, 0, s->disc);
            to += 20;
            got++;
        }
    r[0] = ~0u;
    r[3] = got;
    return 0;
}
/* 5 bytes of a file server to centiseconds since 1900 */
static void convert_date(const u8 *p, u8 *to)
{
    static const u8 length[12] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
    u32 day = p[0] & 31, month = p[1] & 15, year = 80 + (p[0] >> 5 << 4 | p[1] >> 4), y, m, days = 0;
    u64 t;
    for (y = 0; y < year; y++) days += y && !(y & 3) ? 366 : 365;
    for (m = 1; m < month && m < 13; m++) days += length[m - 1] + (m == 2 && !(year & 3));
    if (day) days += day - 1;
    t = (u64)((days * 24 + (p[2] & 31)) * 3600 + (p[3] & 63) * 60) + (p[4] & 63);
    t *= 100;
    for (m = 0; m < 5; m++, t >>= 8) to[m] = t;
}
err netfs_swi(u32 n, u32 *r)
{
    server *s;
    const char *name;
    u32 length;
    err e;
    switch (n) {
    case 0:
        if ((e = settle())) return e;
        r[0] = W.station;
        r[1] = W.net;
        return 0;
    case 1: W.station = r[0]; W.net = r[1]; W.name[0] = 0; return 0;
    case 2:
        if ((e = settle())) return e;
        s = logged_on(W.station, W.net);
        name = s ? s->disc : "";
        for (length = 0; !s && length < W.cached; length++)
            if (W.cache[length].station == W.station && W.cache[length].net == W.net) name = W.cache[length].name;
        length = str_len(name);
        if ((int)r[2] <= (int)length) return E(overflow);
        put_text((char *)r[1], name);
        r[0] = r[1];
        r[1] += length;
        r[2] -= length;
        return 0;
    case 3:
        if ((e = find_server((const char *)r[0], &W.station, &W.net))) return e;
        W.name[0] = 0;
        return 0;
    case 4: case 5: return 0;
    case 6: mem_copy(r, &W.tries, 24); return 0;
    case 7: mem_copy(&W.tries, r, 24); return 0;
    case 8: return (e = server_for(0, &s)) ? e : operation(s, r);
    case 9: return enumerate(r, 0);
    case 10: return enumerate(r, 1);
    case 11: convert_date((const u8 *)r[0], (u8 *)r[1]); return 0;
    case 12: return (s = logged_on(r[4], r[5])) ? operation(s, r) : E(not_logged_on);
    }
    return E(bad_swi);
}

/* ---- commands ---- */

static void say_station(u32 station, u32 net)
{
    char text[8];
    u32 r[11] = { 0 }, v[2] = { station, net };
    r[0] = (u32)v; r[1] = (u32)text; r[2] = sizeof text;
    swi(0x200E9 & ~0x20000, r);                 /* OS_ConvertFixedNetStation */
    say(text);
}
static void say_server(server *s)
{
    say_station(s->station, s->net);
    say(" \"");
    say(s->disc);
    say_line("\"");
}
static err list_selected(void)
{
    server *now, *s;
    err e = settle();
    if (e) return e;
    now = logged_on(W.station, W.net);
    if (now) say_server(now);
    else {
        say_station(W.station, W.net);
        new_line();
    }
    for (s = W.servers; s < W.servers + SERVERS; s++) if (s->used && s != now) say_server(s);
    return 0;
}
static err list_servers(void)
{
    u32 i, seen = 0;
    err e = discover();
    if (e) return e;
    for (i = 0; i < W.cached; i++) {
        disc *d = &W.cache[i];
        say_station(d->station, d->net);
        say(" :");
        say_char('0' + d->drive % 10);
        say(" ");
        say_line(d->name);
        seen |= d->station == W.station && d->net == W.net;
    }
    if (!seen && !W.name[0] && !peek(W.station, W.net)) {       /* it does not say its name yet */
        say_station(W.station, W.net);
        new_line();
    }
    return 0;
}
/* A number with spaces between each three digits, n places wide */
static void say_spaced(u32 v, u32 n)
{
    char d[12], text[16];
    u32 length = put_number(d, v) - d, i, k = 0;
    for (i = 0; i < length; i++) {
        if (i && (length - i) % 3 == 0) text[k++] = ' ';
        text[k++] = d[i];
    }
    text[k] = 0;
    say_padded("", n > k ? n - k : 0);
    say(text);
}
static err say_free(const char *line)
{
    char w[2][24], *user = 0;
    u32 n = words(line, w, 2), i = 0, station, net, k;
    server *s;
    err e;
    if (n && w[0][0] == ':') {
        if ((e = find_server(w[i++], &station, &net))) return e;
        if (!(s = logged_on(station, net))) return E(not_logged_on);
    } else if ((e = server_for(0, &s))) return e;
    if (i < n) user = w[i++];
    if (i < n) return E(bad_option);
    ask_discs(s);
    if (!user) say_line("Disc name       Drive    Bytes free    Bytes used");
    for (k = 0; !user && k < W.cached; k++) {
        disc *d = &W.cache[k];
        u32 all, spare;
        if (d->station != s->station || d->net != s->net) continue;
        if ((e = ask_name(s, F_FREE, 0, d->name, s->csd))) return e;
        spare = get24(DATA_IN);
        all = get24(DATA_IN + 3);
        say_padded(d->name, 16);
        say_spaced(d->drive, 5);
        say_spaced(spare << 8, 14);
        say_spaced(all > spare ? (all - spare) << 8 : 0, 14);
        new_line();
    }
    if ((e = ask_name(s, F_USER_FREE, 0, user ? user : s->user, s->csd))) return e;
    say("User free space  ");
    say_spaced(W.length > 5 ? get32(DATA_IN) : get24(DATA_IN), 18);
    new_line();
    return 0;
}
static err change_password(const char *line)
{
    char w[2][24];
    u32 n = words(line, w, 2);
    server *s;
    err e = server_for(0, &s);
    if (e) return e;
    if (!n && (e = secret("Old password: ", w[0], 22))) return e;
    if (n < 2 && (e = secret("New password: ", w[1], 22))) return e;
    if (!w[0][0]) put_text(w[0], "\"\"");
    if (!w[1][0]) put_text(w[1], "\"\"");
    return command_line(s, "PASS", w[0], w[1], s->csd);
}
static err select_disc(const char *line)
{
    char w[1][24];
    server *s;
    err e = server_for(0, &s);
    if (e) return e;
    words(*line == ':' ? line + 1 : line, w, 1);
    if ((e = command_line(s, "SDISC", w[0], "", s->csd))) return e;
    if (W.length < 5) return E(bad_reply);
    s->urd = W.in[2];
    s->csd = W.in[3];
    s->lib = W.in[4];
    if ((e = environment(s, s->csd))) return e;
    take_name(s->disc, W.in + 3, 16);
    return 0;
}
static err configure_server(const char *s)
{
    char text[20];
    u32 i, r[11] = { 0 };
    err e;
    if ((u32)s == 0) { say_line("FS         [<net>.]<station>|<name>"); return 0; }
    if ((u32)s == 1) {
        say("FS         ");
        for (i = 0; i < CMOS_NAME_LENGTH && cmos(CMOS_NAME) > ' '; i++) text[i] = cmos(CMOS_NAME + i);
        text[i] = 0;
        if (!i) put_station(text, cmos(CMOS_STATION), cmos(CMOS_NET));
        say_line(text);
        return 0;
    }
    if ((u8)*s <= ' ') return (err)0;
    if ((u32)(*s - '0') < 10) {
        r[1] = (u32)s;
        if ((e = swi(Econet_ReadStationNumber, r))) return e;
        if (r[2] == ~0u) return E(no_name);
        set_cmos(CMOS_STATION, r[2]);
        set_cmos(CMOS_NET, r[3] == ~0u ? 0 : r[3]);
        set_cmos(CMOS_NAME, 0);
        return 0;
    }
    if (*s == ':') s++;
    for (i = 0; i < CMOS_NAME_LENGTH; i++) {
        set_cmos(CMOS_NAME + i, (u8)*s > ' ' ? (u8)*s : 0);
        if ((u8)*s > ' ') s++;
    }
    return 0;
}
static err configure_library(const char *s)
{
    u32 v = cmos(CMOS_LIB);
    if ((u32)s == 0) { say_line("Lib        0|1"); return 0; }
    if ((u32)s == 1) { say_line(v & LIB_BIT ? "Lib        1" : "Lib        0"); return 0; }
    if ((*s != '0' && *s != '1') || (u8)s[1] > ' ') return E(bad_option);
    set_cmos(CMOS_LIB, *s == '1' ? v | LIB_BIT : v & ~LIB_BIT);
    return 0;
}
static err select_net(void)
{
    u32 r[11] = { 14, (u32)"Net" };
    return swi(OS_FSControl, r);
}
err netfs_command(const char *line, u32 n, u32 which)
{
    server *s;
    u32 station, net;
    err e;
    if (which < 10) line = skip(line);
    switch (which) {
    case 0: return select_net();
    case 1:
        if (!n) return list_selected();
        if ((e = find_server(line, &station, &net))) return e;
        W.station = station;
        W.net = net;
        W.name[0] = 0;
        return 0;
    case 2: return list_servers();
    case 3:
        if (!same_word(line, "am")) return E(syntax);
        if ((e = select_net())) return e;
        return log_on_line(after(line));
    case 4: return log_on_line(line);
    case 5:
        if ((e = server_for(n ? line : 0, &s))) return e;
        return log_off(s);
    case 6: return change_password(line);
    case 7: case 8: return select_disc(line);
    case 9: return say_free(line);
    case 10: return configure_server(line);
    case 11: return configure_library(line);
    }
    return 0;
}

/* ---- coming and going ---- */

static err add(void)
{
    extern const u32 block[] __attribute__((visibility("hidden")));
    extern const u32 base[] __attribute__((visibility("hidden")));
    u32 r[11] = { 12, (u32)base, (u32)block - (u32)base, 0 };
    return swi(OS_FSControl, r);
}
static void defaults(void)
{
    static const u32 usual[6] = { 10, 25, 5, 10, 500, 50 };
    u32 i;
    mem_set(&W, 0, sizeof W);
    mem_copy(&W.tries, usual, sizeof usual);
    W.station = cmos(CMOS_STATION);
    W.net = cmos(CMOS_NET);
    if (!W.station || W.station == 255) W.station = 254, W.net = 0;
    for (i = 0; i < CMOS_NAME_LENGTH && (W.name[i] = cmos(CMOS_NAME + i)) > ' '; i++) ;
    W.name[i] = 0;
}
err netfs_start(u32 *b, u32 card)
{
    (void)b; (void)card;
    defaults();
    return add();
}
err netfs_finish(void)
{
    u32 r[11] = { 16, (u32)"Net" };
    server *s;
    for (s = W.servers; s < W.servers + SERVERS; s++) if (s->used) log_off(s);
    swi(OS_FSControl, r);
    return 0;
}
void netfs_service(u32 which, u32 *r)
{
    (void)r;
    if (which == Service_ReAllocatePorts || which == Service_EconetDying) W.port = W.waiting = 0;
    if (soft_reset(which)) {
        defaults();
        add();
    }
}
