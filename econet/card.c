/* SPDX-License-Identifier: Apache-2.0
 * card.c - a virtual Econet card for Arculator.  It carries the packets of an
 * emulated machine over UDP, in the form of Acorn's AUN, to file servers and
 * other emulated machines.  The network modules are in the ROM of synthrom200.
 *
 * scripts/econet-card.sh compiles it against Arculator's podule_api.h.
 * README.md here tells how to use it, and which station is where.
 *
 * In each word of the card's space there is a byte, or 16 bits at DATA:
 *   &0000-&1FFF  what the card is
 *   &2000 IRQ      reads 1 while it asks for an interrupt; a write stops that
 *   &2004 COMMAND  a write does something; it reads what came of that
 *   &2008 ARGUMENT for the next command
 *   &200C START    a write: DATA goes on from the start
 *   &2010 DATA     reads what the last command left, writes for the next one
 */
#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
typedef int socklen_t;
typedef SOCKET sock;
#define NO_SOCKET INVALID_SOCKET
#define close_socket closesocket
#else
#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
typedef int sock;
#define NO_SOCKET (-1)
#define close_socket close
#endif
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "podule_api.h"

/* What expansion cards have at their start: who made it, where its interrupt
 * shows, and a list of what is in it, here only its name.  The ROM of
 * synthrom200 knows it by this and starts the modules for it: rom/c/podule.c. */
static const uint8_t rom[] = {
    0, 3, 0, 0x45, 0x4E, 0x59, 0x53, 0,  0, 0, 0, 0, 1, 0x00, 0x20, 0x18,
    0xF5, 15, 0, 0, 28, 0, 0, 0,  0, 0, 0, 0,
    'V', 'i', 'r', 't', 'u', 'a', 'l', ' ', 'E', 'c', 'o', 'n', 'e', 't', 0
};

enum { HEADER = 8, LARGEST = 8192, PACKET = HEADER + LARGEST };
enum { SENDS = 16, ARRIVED = 16, ANSWERS = 32, PLACES = 128 };
enum { AUN_PORT = 32768, FIRST_PORT = 10000, SERVER = 254 };
/* A sender hears nothing for this long at the end: the other side may be busy */
enum { LAST_WAIT = 1000, KEEP = 700, REBIND = 1000, POLL_US = 1000 };
enum { BROADCAST = 1, DATA, ACK, REJECT, IMMEDIATE, REPLY };        /* of AUN */
enum { SENT, JAMMED, NET_ERROR, NOT_LISTENING, NO_CLOCK, READY, SENDING };
enum command { STATION = 1, CLOCK, SEND, STATE, FORGET, READ_REPLY, READ_PACKET, ACCEPT, ANSWER, RING };

typedef struct { uint32_t ip; uint16_t port; } address;             /* as numbers of the host */
typedef struct { int net, station, whole; address at; } place;      /* whole: a net, .0-.255 */
typedef struct {
    int used, state, immediate, tries;
    uint32_t seq;
    uint64_t next, delay;
    address to;
    int length, reply_length;
    uint8_t packet[PACKET], reply[LARGEST];
} sending;
typedef struct {
    int used, net, station, length;
    uint32_t order, seq;
    uint64_t until;
    address from;
    uint8_t packet[PACKET];
} arrival;
typedef struct { address to; uint32_t seq; int length; uint8_t packet[PACKET]; } answer;

typedef struct {
    uint8_t asks, argument, result, ring;
    int station, configured;                    /* 0: the machine tells its number */
    sock socket;
    uint64_t rebind;
    uint32_t seq, order;
    int places, answers, outside;
    place place[PLACES];
    sending sends[SENDS];
    arrival arrived[ARRIVED];
    answer answered[ANSWERS];                   /* the latest, to say again */
    unsigned at, filled;
    uint8_t in[32 + LARGEST], out[32 + LARGEST];
} card;

static const podule_callbacks_t *calls;
static char folder[512];

static uint64_t now(void)
{
#ifdef _WIN32
    return GetTickCount64();
#else
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000 + t.tv_nsec / 1000000;
#endif
}
static unsigned get16(const uint8_t *p) { return p[0] | p[1] << 8; }
static uint32_t get32(const uint8_t *p) { return get16(p) | (uint32_t)get16(p + 2) << 16; }
static void put16(uint8_t *p, unsigned v) { p[0] = v; p[1] = v >> 8; }
static void put32(uint8_t *p, uint32_t v) { put16(p, v); put16(p + 2, v >> 16); }

/* ---- which station is where ---- */

static int same(address a, address b) { return a.ip == b.ip && a.port == b.port; }

/* Without a line for it, a station of net 0 is on this computer. */
static int find_station(card *c, int net, int station, address *to)
{
    int i;
    for (i = 0; i < c->places; i++) {
        place *p = &c->place[i];
        if (p->net != net || (!p->whole && p->station != station)) continue;
        *to = p->at;
        if (p->whole) to->ip |= station;
        return 1;
    }
    if (net || station < 1 || station > SERVER) return 0;
    to->ip = INADDR_LOOPBACK;
    to->port = station == SERVER ? AUN_PORT : FIRST_PORT + station;
    return 1;
}
static int find_address(card *c, address from, int *net, int *station)
{
    int i;
    for (i = 0; i < c->places; i++) {
        place *p = &c->place[i];
        address a = from;
        if (p->whole) a.ip &= 0xFFFFFF00;
        if (!same(a, p->at)) continue;
        *net = p->net;
        *station = p->whole ? (int)(from.ip & 255) : p->station;
        return 1;
    }
    if (from.ip != INADDR_LOOPBACK) return 0;
    *net = 0;
    *station = from.port == AUN_PORT ? SERVER : from.port - FIRST_PORT;
    return *station > 0 && *station <= SERVER;
}
/* Lines such as "0.7 192.168.1.20:32768" or, for a whole net, "1 192.168.1.0" */
static void read_places(card *c, const char *name)
{
    FILE *f = fopen(name, "r");
    char line[256];
    if (!f) return;
    while (fgets(line, sizeof line, f) && c->places < PLACES) {
        place *p = &c->place[c->places];
        unsigned net, station, a, b, d, e, port = AUN_PORT;
        if (sscanf(line, " %u.%u %u.%u.%u.%u:%u", &net, &station, &a, &b, &d, &e, &port) >= 6) p->whole = 0;
        else if (sscanf(line, " %u %u.%u.%u.%u:%u", &net, &a, &b, &d, &e, &port) >= 5) {
            p->whole = 1;
            station = e = 0;
        } else continue;
        if (net > 254 || station > SERVER || (a | b | d | e) > 255 || port > 65535 || !port) continue;
        p->net = net;
        p->station = station;
        p->at.ip = a << 24 | b << 16 | d << 8 | e;
        p->at.port = port;
        if (a != 127) c->outside = 1;
        c->places++;
    }
    fclose(f);
}

/* ---- the socket ---- */

static void open_socket(card *c)
{
    struct sockaddr_in a = { 0 };
    address own;
    if (c->socket != NO_SOCKET) close_socket(c->socket);
    c->socket = NO_SOCKET;
    c->rebind = now() + REBIND;
    if (!c->station || !find_station(c, 0, c->station, &own)) return;
    if ((c->socket = socket(AF_INET, SOCK_DGRAM, 0)) == NO_SOCKET) return;
    /* Other computers reach it only if the list of places names some. */
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(c->outside ? INADDR_ANY : INADDR_LOOPBACK);
    a.sin_port = htons(own.port);
    if (bind(c->socket, (struct sockaddr *)&a, sizeof a)) {
        close_socket(c->socket);
        c->socket = NO_SOCKET;
        return;
    }
#ifdef _WIN32
    {
        u_long on = 1;
        DWORD off = 0, n;
        ioctlsocket(c->socket, FIONBIO, &on);
        /* or a packet to a station that is not there would end reception */
        WSAIoctl(c->socket, _WSAIOW(IOC_VENDOR, 12), &off, sizeof off, 0, 0, &n, 0, 0);
    }
#else
    fcntl(c->socket, F_SETFL, fcntl(c->socket, F_GETFL) | O_NONBLOCK);
#endif
}
static void transmit(card *c, address to, const uint8_t *p, int n)
{
    struct sockaddr_in a = { 0 };
    if (c->socket == NO_SOCKET) return;
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(to.ip);
    a.sin_port = htons(to.port);
    sendto(c->socket, (const char *)p, n, 0, (struct sockaddr *)&a, sizeof a);
}
static void header(uint8_t *p, int type, int port, int control, uint32_t seq)
{
    p[0] = type;
    p[1] = port;
    p[2] = control;
    p[3] = 0;
    put32(p + 4, seq);
}
static void ask(podule_t *p, int on)
{
    card *c = p->p;
    c->asks = on;
    calls->set_irq(p, on);
}

/* ---- sending ---- */

static void to_all(card *c, const uint8_t *packet, int n)
{
    address own, to;
    int i;
    find_station(c, 0, c->station, &own);
    for (i = 1; i <= SERVER; i++)
        if (find_station(c, 0, i, &to) && !same(to, own)) transmit(c, to, packet, n);
    for (i = 0; i < c->places; i++)
        if (!c->place[i].whole && c->place[i].net) transmit(c, c->place[i].at, packet, n);
}
/* DATA: type, port, control, station, net, 0, tries (2 bytes), delay in cs (4),
 * length (2), and the bytes -> 1 + which one it is, or 0 */
static int send_packet(card *c)
{
    const uint8_t *h = c->in;
    sending *s;
    int i, n = get16(h + 12);
    for (i = 0; i < SENDS && c->sends[i].used; i++) ;
    if (i == SENDS || n > LARGEST) return 0;
    s = &c->sends[i];
    s->used = 1;
    s->length = HEADER + n;
    s->reply_length = 0;
    s->immediate = h[0] == IMMEDIATE;
    s->tries = get16(h + 6) ? get16(h + 6) : 1;
    s->delay = (uint64_t)get32(h + 8) * 10;
    s->next = now();
    s->state = READY;
    c->seq += 4;
    s->seq = c->seq;
    header(s->packet, h[0], h[1], h[2], s->seq);
    memcpy(s->packet + HEADER, h + 14, n);
    if (c->socket == NO_SOCKET) s->state = NO_CLOCK;
    else if (h[0] == BROADCAST) {
        to_all(c, s->packet, s->length);
        s->state = SENT;
    } else if ((!h[4] && h[3] == c->station) || !find_station(c, h[4], h[3], &s->to)) s->state = NOT_LISTENING;
    return i + 1;
}
static void send_again(podule_t *p)
{
    card *c = p->p;
    uint64_t t = now();
    int i;
    for (i = 0; i < SENDS; i++) {
        sending *s = &c->sends[i];
        if (!s->used || s->state < READY || t < s->next) continue;
        if (!s->tries) {
            s->state = NOT_LISTENING;
            ask(p, 1);
            continue;
        }
        transmit(c, s->to, s->packet, s->length);
        s->state = SENDING;
        s->next = t + (--s->tries || s->delay > LAST_WAIT ? s->delay : LAST_WAIT);
    }
}

/* ---- receiving ---- */

static void receive(podule_t *p)
{
    static uint8_t b[PACKET + 1];
    card *c = p->p;
    struct sockaddr_in a;
    uint64_t t = now();
    int i, n, free;
    for (i = 0; i < ARRIVED; i++)
        if (c->arrived[i].used && t > c->arrived[i].until) c->arrived[i].used = 0;
    while (c->socket != NO_SOCKET) {
        socklen_t size = sizeof a;
        address from;
        uint32_t seq;
        int net, station;
        n = recvfrom(c->socket, (char *)b, sizeof b, 0, (struct sockaddr *)&a, &size);
        if (n < 0) return;
        if (n < HEADER || n > PACKET) continue;
        from.ip = ntohl(a.sin_addr.s_addr);
        from.port = ntohs(a.sin_port);
        if (!find_address(c, from, &net, &station)) continue;
        seq = get32(b + 4);
        if (b[0] == ACK || b[0] == REJECT || b[0] == REPLY) {
            for (i = 0; i < SENDS; i++) {
                sending *s = &c->sends[i];
                if (!s->used || s->state < READY || s->seq != seq || !same(s->to, from)
                    || (b[0] != REJECT && s->immediate != (b[0] == REPLY))) continue;
                if (b[0] == REJECT) {           /* the next try is due at its time */
                    if (s->tries) continue;
                    s->state = NOT_LISTENING;
                } else {
                    s->reply_length = n - HEADER;
                    memcpy(s->reply, b + HEADER, n - HEADER);
                    s->state = SENT;
                }
                ask(p, 1);
            }
            continue;
        }
        if (b[0] != BROADCAST && b[0] != DATA && b[0] != IMMEDIATE) continue;
        /* Reading, writing and calling memory is not for other computers. */
        if (b[0] == IMMEDIATE && (b[2] & 127) < 4 && from.ip >> 24 != 127) continue;
        for (i = 0; b[0] != BROADCAST && i < ANSWERS; i++)      /* did it miss the answer? */
            if (c->answered[i].length && c->answered[i].seq == seq && same(c->answered[i].to, from)) break;
        if (b[0] != BROADCAST && i < ANSWERS) {
            transmit(c, from, c->answered[i].packet, c->answered[i].length);
            continue;
        }
        for (i = 0, free = -1; i < ARRIVED; i++) {
            arrival *r = &c->arrived[i];
            if (!r->used) free = i;
            else if (r->seq == seq && same(r->from, from) && r->packet[0] == b[0]) break;
        }
        if (i < ARRIVED || free < 0) continue;
        c->arrived[free].used = 1;
        c->arrived[free].net = net;
        c->arrived[free].station = station;
        c->arrived[free].length = n - HEADER;
        c->arrived[free].order = ++c->order;
        c->arrived[free].seq = seq;
        c->arrived[free].until = t + KEEP;
        c->arrived[free].from = from;
        memcpy(c->arrived[free].packet, b, n);
        ask(p, 1);
    }
}
/* The packet that has n older ones -> 1, and in DATA: type, port, control,
 * station, net, its number for ACCEPT and ANSWER, length (2), the bytes */
static int read_packet(card *c, int n)
{
    int i, j, older;
    for (i = 0; i < ARRIVED; i++) {
        arrival *r = &c->arrived[i];
        if (!r->used) continue;
        for (j = older = 0; j < ARRIVED; j++)
            older += c->arrived[j].used && (int32_t)(c->arrived[j].order - r->order) < 0;
        if (older != n) continue;
        memcpy(c->out, r->packet, 3);
        c->out[3] = r->station;
        c->out[4] = r->net;
        c->out[5] = i;
        put16(c->out + 6, r->length);
        memcpy(c->out + 8, r->packet + HEADER, r->length);
        c->filled = 8 + r->length;
        return 1;
    }
    return 0;
}
/* An acknowledgement, or an answer to an immediate operation from DATA: its
 * length (2) and the bytes.  A broadcast gets none. */
static int respond(card *c, int which, int reply)
{
    arrival *r = &c->arrived[which % ARRIVED];
    int n = reply ? (int)get16(c->in) : 0;
    answer *a;
    if (!r->used || n > LARGEST) return 0;
    r->used = 0;
    if (r->packet[0] == BROADCAST) return 1;
    a = &c->answered[c->answers++ % ANSWERS];
    a->to = r->from;
    a->seq = r->seq;
    a->length = HEADER + n;
    header(a->packet, reply ? REPLY : ACK, 0, reply ? r->packet[2] | 0x80 : 0, r->seq);
    memcpy(a->packet + HEADER, c->in + 2, n);
    transmit(c, a->to, a->packet, a->length);
    return 1;
}

/* ---- what the machine sees ---- */

static int command(card *c, int which)
{
    sending *s = &c->sends[(c->argument - 1) & (SENDS - 1)];
    c->at = 0;
    c->filled = 0;
    switch (which) {
    case STATION:                               /* its number, or that in the argument */
        if (!c->configured && c->argument && c->argument <= SERVER && c->argument != c->station) {
            c->station = c->argument;
            open_socket(c);
        }
        if (!c->station) {                      /* the first that is free */
            for (c->station = 1; c->station < SERVER; c->station++) {
                open_socket(c);
                if (c->socket != NO_SOCKET) break;
            }
            if (c->station == SERVER) c->station = 1;
        }
        return c->station;
    case CLOCK: return c->socket != NO_SOCKET;
    case SEND: return send_packet(c);
    case STATE: return s->used ? s->state : NET_ERROR;
    case FORGET: s->used = 0; return 0;
    case READ_REPLY:                            /* length (2) and the bytes */
        put16(c->out, s->reply_length);
        memcpy(c->out + 2, s->reply, s->reply_length);
        c->filled = 2 + s->reply_length;
        return 1;
    case READ_PACKET: return read_packet(c, c->argument);
    case ACCEPT: return respond(c, c->argument, 0);
    case ANSWER: return respond(c, c->argument, 1);
    case RING: c->ring = 1; return 1;           /* an interrupt soon */
    }
    return 0;
}
static uint16_t read_w(podule_t *p, podule_io_type type, uint32_t addr)
{
    card *c = p->p;
    uint16_t v;
    if (type != PODULE_IO_TYPE_IOC) return 0xFFFF;
    addr &= 0x3FFC;
    if (addr < 0x2000) return addr / 4 < sizeof rom ? rom[addr / 4] : 0xFF;
    switch (addr) {
    case 0x2000: return c->asks;
    case 0x2004: return c->result;
    case 0x2008: return c->argument;
    case 0x2010:
        v = c->at < c->filled ? get16(c->out + c->at) : 0;
        c->at += 2;
        return v;
    }
    return 0xFFFF;
}
static uint8_t read_b(podule_t *p, podule_io_type type, uint32_t addr) { return read_w(p, type, addr); }
static void write_w(podule_t *p, podule_io_type type, uint32_t addr, uint16_t v)
{
    card *c = p->p;
    if (type != PODULE_IO_TYPE_IOC) return;
    addr &= 0x3FFC;
    switch (addr) {
    case 0x2000: ask(p, 0); break;
    case 0x2004:
        c->result = command(c, v & 0xFF);
        send_again(p);
        break;
    case 0x2008: c->argument = v; break;
    case 0x200C: c->at = 0; break;
    case 0x2010:
        if (c->at + 2 <= sizeof c->in) put16(c->in + c->at, v);
        c->at += 2;
        break;
    }
}
static void write_b(podule_t *p, podule_io_type type, uint32_t addr, uint8_t v) { write_w(p, type, addr, v); }
static int run(podule_t *p, int us)
{
    card *c = p->p;
    (void)us;
    if (c->socket == NO_SOCKET && c->station && now() > c->rebind) open_socket(c);
    receive(p);
    send_again(p);
    if (c->ring) ask(p, 1);
    c->ring = 0;
    return POLL_US;
}
static void reset(podule_t *p)
{
    card *c = p->p;
    int i;
    c->result = c->argument = c->ring = 0;
    for (i = 0; i < SENDS; i++) c->sends[i].used = 0;
    for (i = 0; i < ARRIVED; i++) c->arrived[i].used = 0;
    ask(p, 0);
}
static int start(podule_t *p)
{
    card *c = calloc(1, sizeof *c);
    char name[600];
#ifdef _WIN32
    WSADATA w;
    WSAStartup(MAKEWORD(2, 2), &w);
#endif
    if (!c) return 1;
    p->p = c;
    c->socket = NO_SOCKET;
    /* A server takes a packet with the number of an earlier one for the same. */
    c->seq = (uint32_t)time(0) << 10 | 1;
    c->station = c->configured = atoi(calls->config_get_string(p, "station", "0"));
    if (c->station < 0 || c->station > SERVER) c->station = c->configured = 0;
    snprintf(name, sizeof name, "%seconet.txt", folder);
    read_places(c, calls->config_get_string(p, "places", name));
    open_socket(c);
    return 0;                                   /* Arculator calls run() from now on */
}
static void end(podule_t *p)
{
    card *c = p->p;
    if (c->socket != NO_SOCKET) close_socket(c->socket);
    free(c);
}

static podule_config_t config = {
    .title = "Virtual Econet",
    .items = {
        { .name = "station", .description = "Station number (1-254, 0: the machine's own):",
          .type = CONFIG_STRING, .flags = 0, .default_string = "0", .id = 1 },
        { .type = -1 }
    }
};
static const podule_header_t header_of_card = {
    .version = PODULE_API_VERSION, .flags = PODULE_FLAGS_UNIQUE,
    .short_name = "econet", .name = "Virtual Econet",
    .functions = { .init = start, .close = end, .read_b = read_b, .read_w = read_w,
                   .write_b = write_b, .write_w = write_w, .reset = reset, .run = run },
    .config = &config
};
#ifdef _WIN32
__declspec(dllexport)
#endif
const podule_header_t *podule_probe(const podule_callbacks_t *callbacks, char *path)
{
    calls = callbacks;
    snprintf(folder, sizeof folder, "%s", path);
    return &header_of_card;
}
