/* SPDX-License-Identifier: Apache-2.0
 * netprint.c - the module NetPrint: files that go to printer servers.
 *
 * Written from the public descriptions of RISC OS 2 and of the protocol of
 * printer servers only.  A job is a packet with a 0, those with the text, and
 * one that ends with a 3.  Each goes to port &D1 and has an answer to &D0.
 */
#include "net.h"

enum { JOBS = 4, BLOCK = 128, NAME = 6, FS_ERROR = 0x10C00 };
enum { ENQUIRY_REPLY = 0x9E, ENQUIRY, ANSWERS = 0xD0, TEXT };
enum { CMOS_STATION = 3, CMOS_NET, CMOS_NAME = 153, CMOS_NAME_LENGTH = 5 };
enum { START = 0x82, MORE = 0x80, LAST = 0x86 };

typedef struct { u32 used, station, net, n, turn; u8 text[BLOCK]; } job;
static struct {
    u32 station, net;
    char name[NAME + 1];                        /* or no name */
    u32 tries, delay, peek_tries, peek_delay, wait, broadcast_wait;
    job jobs[JOBS];
    struct { u32 number; char text[84]; } error;
} W;

ERROR(not_present, FS_ERROR | 0xA7, "Station not present"); ERROR(none_free, FS_ERROR | 0xA6, "No free printer server of this type");
ERROR(busy, FS_ERROR | 0xA8, "The printer server is not ready"); ERROR(cannot, FS_ERROR | 0xFE, "A printer server cannot do that");
ERROR(too_many, FS_ERROR | 0xC0, "Too many print jobs"); ERROR(bad_handle, 0xDE, "Bad file handle");
ERROR(bad_swi, 0x1E6, "Unknown NetPrint operation"); ERROR(overflow, 0x1E4, "Buffer overflow");
ERROR(bad_name, FS_ERROR | 0xCC, "Bad printer server name");

static err failed(u32 status, u32 station, u32 net)
{
    u32 r[11] = { status, (u32)&W.error, sizeof W.error, station, net };
    return swi(Econet_ConvertStatusToError, r);
}
/* "253", "1.253" or a name, perhaps after a colon -> *station = 0: a name */
static err parse(const char *s, u32 *station, u32 *net, char *name)
{
    u32 r[11] = { 0, 0 }, i;
    err e;
    if (*s == ':') s++;
    *station = *net = 0;
    name[0] = 0;
    if ((u32)(*s - '0') < 10 || *s == '.') {
        r[1] = (u32)s;
        if ((e = swi(Econet_ReadStationNumber, r))) return e;
        if (r[2] == ~0u && !W.station) return E(bad_name);
        *station = r[2] == ~0u ? W.station : r[2];
        *net = r[3] == ~0u ? W.net : r[3];
        return 0;
    }
    for (i = 0; (u8)s[i] > ' '; i++) {
        if (i == NAME) return E(bad_name);
        name[i] = s[i];
    }
    name[i] = 0;
    return i ? 0 : E(bad_name);
}
/* Asks for a printer that is ready: all servers, for one with this name */
static err look_for(const char *name, u32 *station, u32 *net)
{
    u8 out[8], in[8];
    u32 r[11] = { 0 }, from, i, h[11], q[11];
    err e;
    for (i = 0; i < NAME; i++) {
        out[i] = *name ? up((u8)*name) : ' ';
        if (*name) name++;
    }
    out[6] = 1;                                 /* how is it? */
    out[7] = 0;
    activity(0x60, 0);
    swi(OS_ReadMonotonicTime, r);
    from = r[0];
    mem_set(q, 0, sizeof q);
    q[0] = 0x80; q[1] = ENQUIRY; q[2] = q[3] = 255; q[4] = (u32)out; q[5] = 8; q[6] = 1;
    e = swi(Econet_DoTransmit, q);
    while (!e) {
        swi(OS_ReadMonotonicTime, r);
        if (r[0] - from >= W.broadcast_wait) { e = E(none_free); break; }
        mem_set(h, 0, sizeof h);
        h[0] = ENQUIRY_REPLY; h[1] = h[2] = 255; h[3] = (u32)in; h[4] = sizeof in;
        if ((e = swi(Econet_CreateReceive, h))) break;
        h[1] = W.broadcast_wait - (r[0] - from);
        h[2] = 0;
        if ((e = swi(Econet_WaitForReception, h))) break;
        if (h[0] != RECEIVED || (h[6] && in[0] & 7)) continue;
        *station = h[3];
        *net = h[4];
        break;
    }
    activity(0x62, 0);
    return e;
}
/* Where to print: a special field, or what was chosen */
static err choose(const char *special, u32 *station, u32 *net)
{
    char name[NAME + 1];
    u32 id, r[11] = { MACHINE_PEEK };
    err e;
    *station = W.station;
    *net = W.net;
    put_text(name, W.name);
    if (special && *special && (e = parse(special, station, net, name))) return e;
    if (name[0]) return look_for(name, station, net);
    r[2] = *station; r[3] = *net; r[4] = (u32)&id; r[5] = 4; r[6] = W.peek_tries; r[7] = W.peek_delay;
    if ((e = swi(Econet_DoImmediate, r))) return e;
    return r[0] == TRANSMITTED ? 0 : r[0] == NO_CLOCK ? failed(NO_CLOCK, *station, *net) : E(not_present);
}

static err send(job *j, u32 flag, const u8 *p, u32 n)
{
    u8 in[8];
    u32 h[11] = { ANSWERS, j->station, j->net, (u32)in, sizeof in };
    u32 r[11] = { flag | j->turn, TEXT, j->station, j->net, (u32)p, n, W.tries, W.delay };
    err e = swi(Econet_CreateReceive, h);
    if (e) return e;
    if ((e = swi(Econet_DoTransmit, r)) || (r[0] != TRANSMITTED && (e = failed(r[0], j->station, j->net)))) {
        os(Econet_AbandonReceive, h[0], 0, 0, 0);
        return e;
    }
    h[1] = W.wait;
    h[2] = 0;
    if ((e = swi(Econet_WaitForReception, h))) return e;
    if (h[0] != RECEIVED) return failed(h[0], j->station, j->net);
    j->turn ^= 1;
    return h[6] && in[0] & 0x7F ? E(busy) : 0;
}
static err begin(const char *special, u32 *which)
{
    static const u8 nothing[1] = { 0 };
    job *j;
    err e;
    for (*which = 0; *which < JOBS && W.jobs[*which].used; ++*which) ;
    if (*which == JOBS) return E(too_many);
    j = &W.jobs[*which];
    mem_set(j, 0, sizeof *j);
    if ((e = choose(special, &j->station, &j->net)) || (e = send(j, START, nothing, 1))) return e;
    j->used = 1;
    return 0;
}
static err write(job *j, const u8 *p, u32 n)
{
    err e;
    while (n--) {
        /* a full packet waits for more, since the last one is another kind */
        if (j->n == BLOCK - 1) {
            if ((e = send(j, MORE, j->text, j->n))) return e;
            j->n = 0;
        }
        j->text[j->n++] = *p++;
    }
    return 0;
}
static err finish(job *j)
{
    j->used = 0;
    j->text[j->n++] = 3;
    return send(j, LAST, j->text, j->n);
}

err netprint_entry(u32 which, u32 *r)
{
    u32 i;
    err e, f;
    job *j;
    if (which == 0) {
        if (r[0] != 1 && r[0] != 2) return E(cannot);
        if ((e = begin((const char *)r[6], &i))) return e;
        r[0] = 1u << 31 | 1u << 28;             /* only for writing */
        r[1] = i + 1;
        r[2] = r[3] = r[4] = 0;                 /* no buffer */
        return 0;
    }
    if (which == 5) {
        if (r[0] == 5) { r[0] = 1; r[2] = r[3] = r[4] = 0; r[5] = 2; return 0; }
        if (r[0] == 7) return 0;
        if (r[0]) return E(cannot);
        if ((e = begin((const char *)r[6], &i))) return e;
        activity(0x20, r[5] - r[4]);
        e = write(&W.jobs[i], (const u8 *)r[4], r[5] - r[4]);
        f = finish(&W.jobs[i]);
        activity(0x22, 0);
        r[6] = (u32)"";
        return e ? e : f;
    }
    if (which == 6) return r[0] == 10 || r[0] == 16 ? 0 : E(cannot);
    if (r[1] - 1 >= JOBS || !W.jobs[r[1] - 1].used) return E(bad_handle);
    j = &W.jobs[r[1] - 1];
    if (which == 2) {
        u8 c = r[0];
        return write(j, &c, 1);
    }
    if (which == 3) {
        if (r[0] == 5) return (err)1;           /* always at the end */
        if (r[0] == 1 || r[0] == 3) return 0;
        r[2] = r[3] = 0;
        return 0;
    }
    if (which == 4) return finish(j);
    if (r[0] != 1 && r[0] != 2) return E(cannot);
    if ((e = write(j, (const u8 *)r[2], r[3]))) return e;
    r[2] += r[3];
    r[3] = r[4] = 0;
    return 0;
}

static err set(const char *s, int check)
{
    char name[NAME + 1];
    u32 station, net, a, b;
    err e = parse(s, &station, &net, name);
    if (e) return e;
    if (check && (e = choose(s, &a, &b))) return e;
    W.station = station;
    W.net = net;
    put_text(W.name, name);
    return 0;
}
err netprint_swi(u32 n, u32 *r)
{
    u32 length;
    switch (n) {
    case 0:
        if (W.name[0]) return look_for(W.name, &r[0], &r[1]);
        r[0] = W.station;
        r[1] = W.net;
        return 0;
    case 1: W.station = r[0]; W.net = r[1]; W.name[0] = 0; return 0;
    case 2:
        length = str_len(W.name);
        if ((int)r[2] <= (int)length) return E(overflow);
        put_text((char *)r[1], W.name);
        r[0] = r[1];
        r[1] += length;
        r[2] -= length;
        return 0;
    case 3: return set((const char *)r[0], 0);
    case 4: mem_copy(r, &W.tries, 24); return 0;
    case 5: mem_copy(&W.tries, r, 24); return 0;
    }
    return E(bad_swi);
}

static err configure(const char *s)
{
    char text[20];
    u32 i, station, net;
    err e;
    if ((u32)s == 0) { say_line("PS         [<net>.]<station>|<name>"); return 0; }
    if ((u32)s == 1) {
        say("PS         ");
        for (i = 0; i < CMOS_NAME_LENGTH && cmos(CMOS_NAME) > ' '; i++) text[i] = cmos(CMOS_NAME + i);
        text[i] = 0;
        if (!i) put_station(text, cmos(CMOS_STATION), cmos(CMOS_NET));
        say_line(text);
        return 0;
    }
    if ((e = parse(s, &station, &net, text))) return e;
    if (str_len(text) > CMOS_NAME_LENGTH) return E(bad_name);
    if (station) {
        set_cmos(CMOS_STATION, station);
        set_cmos(CMOS_NET, net);
    }
    for (i = 0; i < CMOS_NAME_LENGTH; i++) set_cmos(CMOS_NAME + i, i < str_len(text) ? text[i] : 0);
    return 0;
}
err netprint_command(const char *line, u32 n, u32 which)
{
    (void)n;
    return which == 2 ? configure(line) : set(skip(line), !which);
}

static err add(void)
{
    extern const u32 block[] __attribute__((visibility("hidden")));
    extern const u32 base[] __attribute__((visibility("hidden")));
    static const char variable[] = "PrinterType$4", value[] = "NetPrint:";
    u32 r[11] = { 12, (u32)base, (u32)block - (u32)base, 0 }, q[11] = { (u32)variable, 0, ~0u, 0, 0 };
    err e = swi(OS_FSControl, r);
    if (e) return e;
    swi(OS_ReadVarVal, q);
    if (q[2]) return 0;                         /* there is one */
    q[0] = (u32)variable; q[1] = (u32)value; q[2] = sizeof value - 1; q[3] = q[4] = 0;
    swi(OS_SetVarVal, q);
    return 0;
}
static void defaults(void)
{
    static const u32 usual[6] = { 10, 25, 5, 10, 500, 50 };
    u32 i;
    mem_set(&W, 0, sizeof W);
    mem_copy(&W.tries, usual, sizeof usual);
    W.station = cmos(CMOS_STATION);
    W.net = cmos(CMOS_NET);
    for (i = 0; i < CMOS_NAME_LENGTH && (W.name[i] = cmos(CMOS_NAME + i)) > ' '; i++) ;
    W.name[i] = 0;
}
err netprint_start(u32 *b, u32 card)
{
    (void)b; (void)card;
    defaults();
    return add();
}
err netprint_finish(void)
{
    u32 r[11] = { 16, (u32)"NetPrint" };
    swi(OS_FSControl, r);
    return 0;
}
void netprint_service(u32 which, u32 *r)
{
    (void)r;
    if (soft_reset(which)) {
        defaults();
        add();
    }
}
