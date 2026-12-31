/* SPDX-License-Identifier: Apache-2.0
 * econet.c - the module Econet: receive and transmit blocks, immediate
 * operations and ports, over the virtual card of card.c.
 *
 * Written from the public RISC OS 2 descriptions only.  What the card has is
 * looked at when it interrupts and at each SWI, always with interrupts off.
 * Events are only raised from the interrupt; a SWI that leaves one to raise
 * has the card ask for another.
 */
#include "net.h"

enum { RECEIVES = 64, TRANSMITS = 48, ARGUMENTS = 1024, LARGEST = 8192 };
enum { ANY = 255 };
enum { FREE, CLAIMED, ALLOCATED, LAST_FREE_PORT = 0x8F };
enum { DEVICE = 13, EVENT_V = 0x10, PROTECTION = 190 };
enum { EVENT_USER_CALL = 8, EVENT_RECEIVED = 14, EVENT_SENT, EVENT_OS_CALL };
enum { PEEK = 1, POKE, JSR, USER_CALL, OS_CALL, REGISTERS = 9 };
/* of the card */
enum { STATION = 1, CLOCK, SEND, STATE, FORGET, READ_REPLY, READ_PACKET, ACCEPT, ANSWER, RING };
enum { BROADCAST = 1, DATA, IMMEDIATE = 5 };
#define IRQ     (*(volatile u8 *)(W.card + 0x2000))
#define COMMAND (*(volatile u8 *)(W.card + 0x2004))
#define WITH    (*(volatile u8 *)(W.card + 0x2008))
#define START   (*(volatile u8 *)(W.card + 0x200C))
#define WORDS   (*(volatile u32 *)(W.card + 0x2010))    /* 16 bits: written at the top */

typedef struct {
    u32 handle, order, state, event;            /* handle 0: not in use */
    u32 port, station, net, size, flag;
    u8 *buffer;
} receive;
typedef struct {
    u32 handle, state, event, slot;             /* slot: the card's number for it, or 0 */
    u32 type, flag, value, port, station, net, size, tries, delay;
    u8 *buffer;
} transmit;
static struct {
    u32 card, station, protection, count, raising, port;
    receive rx[RECEIVES];
    transmit tx[TRANSMITS];
    u8 ports[256];
    struct { u32 event, number, station, net; } call;   /* event 0: none waits */
    u32 arguments[1 + ARGUMENTS / 4];           /* their length first */
    struct { u32 number; char text[60]; } error;
} W;

ERROR(no_card, 0x600, "No Econet card"); ERROR(bad_swi, 0x1E6, "Unknown Econet operation");
ERROR(no_receive, 0xA6, "Too many Econet receive blocks"); ERROR(no_transmit, 0xA7, "Too many Econet transmit blocks");
ERROR(bad_receive, 0xA8, "Bad Econet receive handle"); ERROR(bad_transmit, 0xA9, "Bad Econet transmit handle");
ERROR(too_long, 0xAA, "Too much data for an Econet packet"); ERROR(bad_station, 0xAB, "Bad station number");
ERROR(port_used, 0xAC, "This Econet port is in use"); ERROR(port_free, 0xAD, "This Econet port is not in use");
ERROR(no_port, 0xAF, "No free Econet port"); ERROR(short_buffer, 0x1E4, "Buffer overflow");

u32 irqs_off(void), irqs_on(void);
void irqs_set(u32);
void econet_jump(u32 *arguments, u32 address, u32 station, u32 net);
void econet_registers(u32 *to);
void econet_fail(const u32 *error);
extern const u32 base[] __attribute__((visibility("hidden")));
extern const u32 econet_card_irq[] __attribute__((visibility("hidden")));
extern const u32 econet_event_v[] __attribute__((visibility("hidden")));

/* ---- the card ---- */

static u32 card(u32 command, u32 with)
{
    WITH = with;
    COMMAND = command;
    return COMMAND;
}
static u32 half(void) { return WORDS & 0xFFFF; }
static void put_half(u32 v) { WORDS = v << 16; }
static void copy_out(const u8 *p, u32 n)        /* to it */
{
    for (; n > 1; n -= 2, p += 2) put_half(p[0] | p[1] << 8);
    if (n) put_half(*p);
}
static void copy_in(u8 *p, u32 n)
{
    u32 v;
    for (; n > 1; n -= 2) {
        v = half();
        *p++ = v;
        *p++ = v >> 8;
    }
    if (n) *p = half();
}

/* ---- transmitting ---- */

static void start(transmit *t)
{
    u32 n = t->size, before = 0;
    if (t->type == IMMEDIATE) {
        if (t->flag != MACHINE_PEEK && t->flag != REGISTERS) before = t->flag == PEEK ? 8 : 4;
        if (t->flag == PEEK || !before) n = 0;
    }
    START = 0;
    put_half(t->type | t->port << 8);
    put_half(t->flag | t->station << 8);
    put_half(t->net);
    put_half(t->tries);
    put_half(t->delay);
    put_half(t->delay >> 16);
    put_half(n + before);
    if (before) {                               /* where, or which one */
        put_half(t->value);
        put_half(t->value >> 16);
    }
    if (before == 8) {
        put_half(t->size);
        put_half(t->size >> 16);
    }
    copy_out(t->buffer, n);
    t->slot = card(SEND, 0);
}
static void look_at_sent(transmit *t)
{
    u32 state, n;
    if (!t->slot) start(t);
    if (!t->slot) return;                       /* the card has no room yet */
    t->state = state = card(STATE, t->slot);
    if (state >= TX_READY) return;
    if (state == TRANSMITTED && t->type == IMMEDIATE
        && (t->flag == PEEK || t->flag == MACHINE_PEEK || t->flag == REGISTERS)) {
        card(READ_REPLY, t->slot);
        n = half();
        copy_in(t->buffer, n < t->size ? n : t->size);
    }
    card(FORGET, t->slot);
    t->slot = 0;
    t->event = 1;
}

/* ---- receiving ---- */

static int wild(u32 v) { return !v || v == ANY; }
/* Is a before b in the list?  Those with a wild part are at the end. */
static int before(const receive *a, const receive *b)
{
    int wa = wild(a->port) || wild(a->station), wb = wild(b->port) || wild(b->station);
    return wa != wb ? wb : (int)(a->order - b->order) < 0;
}
static int take(u32 port, u32 flag, u32 station, u32 net, u32 n)
{
    receive *r, *best = 0;
    for (r = W.rx; r < W.rx + RECEIVES; r++) {
        if (!r->handle || r->state != RX_READY || n > r->size) continue;
        if ((!wild(r->port) && r->port != port) || (!wild(r->station) && r->station != station)
            || (!wild(r->net) && r->net != net)) continue;
        if (!best || before(r, best)) best = r;
    }
    if (!best) return 0;
    copy_in(best->buffer, n);
    best->state = RECEIVED;
    best->event = 1;
    best->port = port;
    best->flag = flag | 0x80;
    best->station = station;
    best->net = net;
    best->size = n;
    return 1;
}
static int valid(u32 from, u32 n)
{
    u32 r[11] = { from, from + n };
    return from + n >= from && !swi(OS_ValidateAddress, r) && !(r[10] & CARRY);
}
/* An immediate operation from another station -> 1 if it was answered */
static int obey(u32 which, u32 op, u32 station, u32 net, u32 n)
{
    u32 value = 0, size = 0, registers[20], i;
    const u8 *reply = (const u8 *)registers;
    if (op - 1 > REGISTERS - 1 || W.protection >> (op - 1) & 1) return 0;
    if (op >= PEEK && op <= OS_CALL) {
        if (n < 4) return 0;
        value = half();
        value |= half() << 16;
        n -= 4;
    }
    switch (op) {
    case PEEK:
        if (n < 4) return 0;
        size = half();
        size |= half() << 16;
        if (size > LARGEST || !valid(value, size)) return 0;
        reply = (const u8 *)value;
        break;
    case POKE:
        if (!valid(value, n)) return 0;
        copy_in((u8 *)value, n);
        break;
    case JSR: case USER_CALL: case OS_CALL:
        if (W.call.event || n > ARGUMENTS) return 0;    /* one at a time */
        W.arguments[0] = n;
        copy_in((u8 *)(W.arguments + 1), n);
        W.call.event = op == JSR ? JSR : op == USER_CALL ? EVENT_USER_CALL : EVENT_OS_CALL;
        W.call.number = value;
        W.call.station = station;
        W.call.net = net;
        break;
    case MACHINE_PEEK:                          /* an Archimedes, 2.00 */
        registers[0] = 0x02000007;
        size = 4;
        break;
    case REGISTERS:
        econet_registers(registers);
        size = sizeof registers;
        break;
    default:
        return 0;
    }
    START = 0;
    put_half(size);
    for (i = 0; i < size; i += 2) put_half(reply[i] | (i + 1 < size ? reply[i + 1] << 8 : 0));
    card(ANSWER, which);
    return 1;
}

static void look(void)
{
    transmit *t;
    u32 n = 0;
    for (t = W.tx; t < W.tx + TRANSMITS; t++)
        if (t->handle && t->state >= TX_READY) look_at_sent(t);
    while (card(READ_PACKET, n)) {
        u32 a = half(), b = half(), c = half(), size = half();
        if ((a & 0xFF) == IMMEDIATE) {
            if (obey(c >> 8, b & 0x7F, b >> 8, c & 0xFF, size)) continue;
        } else if (take(a >> 8, b & 0xFF, b >> 8, c & 0xFF, size)) {
            card(ACCEPT, c >> 8);
            continue;
        }
        n++;                                    /* it can wait for a block a little */
    }
}
static int to_raise(u32 *r)
{
    u32 i;
    mem_set(r, 0, 11 * 4);
    if (W.call.event) {
        r[0] = W.call.event;
        r[1] = (u32)W.arguments;
        r[2] = W.call.number;
        r[3] = W.call.station;
        r[4] = W.call.net;
        return 1;
    }
    for (i = 0; i < RECEIVES; i++)
        if (W.rx[i].handle && W.rx[i].event) {
            W.rx[i].event = 0;
            r[0] = EVENT_RECEIVED;
            r[1] = W.rx[i].handle;
            r[2] = W.rx[i].state;
            return 1;
        }
    for (i = 0; i < TRANSMITS; i++)
        if (W.tx[i].handle && W.tx[i].event) {
            W.tx[i].event = 0;
            r[0] = EVENT_SENT;
            r[1] = W.tx[i].handle;
            r[2] = W.tx[i].state;
            return 1;
        }
    return 0;
}
void econet_interrupt(void)
{
    u32 r[11];
    IRQ = 0;
    look();
    if (W.raising) return;
    W.raising = 1;
    while (to_raise(r)) {
        if (r[0] == JSR) econet_jump(W.arguments, r[2] == ~0u ? (u32)(W.arguments + 1) : r[2], r[3], r[4]);
        else swi(OS_GenerateEvent, r);
        if (r[0] == JSR || W.call.event) W.call.event = 0;
        look();
    }
    W.raising = 0;
}
/* From a SWI, with interrupts off */
static void poll(void)
{
    u32 i, waits;
    look();
    if (W.raising) return;
    waits = W.call.event;
    for (i = 0; i < RECEIVES; i++) waits |= W.rx[i].handle && W.rx[i].event;
    for (i = 0; i < TRANSMITS; i++) waits |= W.tx[i].handle && W.tx[i].event;
    if (waits) card(RING, 0);
}
/* An OS procedure call that nobody else dealt with: a character for the
 * keyboard, or an error */
void econet_os_call(u32 number)
{
    if (number == 0 && W.arguments[0]) os(OS_Byte, 138, 0, ((u8 *)(W.arguments + 1))[0], 0);
    if (number == 3 && W.arguments[0] > 4) {
        ((u8 *)(W.arguments + 1))[W.arguments[0] < 255 ? W.arguments[0] : 255] = 0;
        W.call.event = W.raising = 0;           /* it does not come back */
        econet_fail(W.arguments + 1);
    }
}

/* ---- statuses and stations as text ---- */

static const char *status_text(u32 status)
{
    switch (status) {
    case TRANSMITTED: return "Transmitted OK";
    case JAMMED: return "Line jammed";
    case NET_ERROR: return "Net error";
    case NOT_LISTENING: return "Not listening";
    case NO_CLOCK: return "No clock";
    case TX_READY: return "Transmission ready";
    case SENDING: return "Transmitting";
    case RX_READY: return "Reception ready";
    case RECEIVING: return "Receiving";
    case RECEIVED: return "Received";
    case NO_REPLY: return "No reply";
    case ESCAPED: return "Escape";
    case NOT_PRESENT: return "Not present";
    }
    return "Bad Econet status";
}
static char *describe(char *p, u32 status, u32 station, u32 net)
{
    const char *s = status_text(status);
    if (station - 1 < 254 && net < 255 && status != ESCAPED) {
        p = put_station(put_text(p, "Station "), station, net);
        *p++ = ' ';
        *p++ = *s++ | 32;
    }
    return put_text(p, s);
}
static err as_string(u32 *r)
{
    char text[60];
    u32 n = describe(text, r[0], r[3], r[4]) - text;
    if ((int)r[2] <= (int)n) return E(short_buffer);
    mem_copy((void *)r[1], text, n + 1);
    r[0] = r[1];
    r[1] += n;
    r[2] -= n;
    return 0;
}
static err as_error(u32 *r)
{
    static const u8 numbers[] = { 0xA4, 0xA0, 0xA1, 0xA2, 0xA3, 0xB0, 0xB1, 0xB2, 0xB3, 0xB4, 0xA5, 0x11, 0xA5 };
    char *p = (char *)&W.error;
    u32 n;
    W.error.number = r[0] < sizeof numbers ? numbers[r[0]] : 0xA4;
    n = describe(W.error.text, r[0], r[1] ? r[3] : 0, r[4]) - (char *)&W.error + 1;
    if (r[1] && r[2] >= 8) {
        if (n > r[2]) n = r[2], p[n - 1] = 0;
        mem_copy((void *)r[1], p, n);
        return (err)r[1];
    }
    return (err)p;
}
/* "254", "1.254" or "1." -> r[1] = the end, r[2] = station, r[3] = net */
static err read_station(u32 *r)
{
    const char *s = skip((const char *)r[1]);
    u32 v, given;
    r[2] = r[3] = ~0u;
    for (;;) {
        for (v = given = 0; (u32)(*s - '0') < 10; s++, given = 1)
            if ((v = v * 10 + *s - '0') > 255) return E(bad_station);
        if (*s != '.') break;
        if (r[3] != ~0u) return E(bad_station);
        r[3] = given ? v : 0;
        s++;
    }
    if (given) {
        if (!v || v == ANY) return E(bad_station);
        r[2] = v;
    }
    if ((u8)*s > ' ') return E(bad_station);
    r[1] = (u32)s;
    return 0;
}

/* ---- SWIs ---- */

static u32 new_handle(u32 i) { return (++W.count & 0xFFFFFF) << 8 | (i + 1); }
static receive *receive_of(u32 h)
{
    u32 i = (h & 0xFF) - 1;
    return h && i < RECEIVES && W.rx[i].handle == h ? &W.rx[i] : 0;
}
static transmit *transmit_of(u32 h)
{
    u32 i = (h & 0xFF) - 1;
    return h && i < TRANSMITS && W.tx[i].handle == h ? &W.tx[i] : 0;
}
static err create_receive(u32 *r)
{
    receive *b;
    u32 i;
    for (i = 0; i < RECEIVES && W.rx[i].handle; i++) ;
    if (i == RECEIVES) return E(no_receive);
    b = &W.rx[i];
    b->state = RX_READY;
    b->event = 0;
    b->port = r[0];
    b->station = r[1];
    b->net = r[2];
    b->buffer = (u8 *)r[3];
    b->size = r[4];
    b->flag = 0;
    r[0] = b->handle = new_handle(i);
    b->order = W.count;
    poll();
    return 0;
}
static void read_receive(receive *b, u32 *r)
{
    r[0] = b->state;
    r[1] = b->flag;
    r[2] = b->port;
    r[3] = b->station;
    r[4] = b->net;
    r[5] = (u32)b->buffer;
    r[6] = b->size;
}
static err begin(u32 *r, int immediate)
{
    transmit *t;
    u32 i;
    if (r[5] > LARGEST) return E(too_long);
    for (i = 0; i < TRANSMITS && W.tx[i].handle; i++) ;
    if (i == TRANSMITS) return E(no_transmit);
    t = &W.tx[i];
    t->type = immediate ? IMMEDIATE : r[2] == ANY && r[3] == ANY ? BROADCAST : DATA;
    t->flag = immediate ? r[0] : r[0] | 0x80;
    t->port = immediate ? 0 : r[1] & 0xFF;
    t->value = r[1];
    t->station = r[2];
    t->net = r[3];
    t->buffer = (u8 *)r[4];
    t->size = r[5];
    t->tries = r[6] ? r[6] : 1;
    t->delay = r[7];
    t->state = TX_READY;
    t->event = t->slot = 0;
    r[0] = t->handle = new_handle(i);
    r[2] = r[4];
    i = r[3];
    r[3] = t->station;
    r[4] = i;
    poll();
    return 0;
}
static u32 ticks(void)
{
    u32 r[11] = { 0 };
    swi(OS_ReadMonotonicTime, r);
    return r[0];
}
/* Interrupts are on while it waits. */
static void pause(void)
{
    irqs_set(0);
    __asm__ volatile ("mov r0, r0");
    irqs_off();
    poll();
}
static err transmit_now(u32 *r, int immediate)
{
    transmit *t;
    u32 h;
    err e = begin(r, immediate);
    if (e) return e;
    h = r[0];
    activity(0xC0, 0);
    while ((t = transmit_of(h)) && t->state >= TX_READY) pause();
    if (t) t->handle = 0;
    activity(0xC2, 0);
    r[0] = t ? t->state : NET_ERROR;
    return 0;
}
static err wait_for(u32 *r)
{
    u32 h = r[0], from = ticks(), delay = r[1], escape = r[2], end = 0, q[11];
    receive *b;
    if (!receive_of(h)) return E(bad_receive);
    activity(0xD0, 0);
    while ((b = receive_of(h)) && b->state != RECEIVED) {
        if (ticks() - from >= delay) { end = NO_REPLY; break; }
        if (escape && !swi(OS_ReadEscapeState, q) && q[10] & CARRY) { end = ESCAPED; break; }
        pause();
    }
    activity(0xD2, 0);
    if (!b) return E(bad_receive);
    read_receive(b, r);
    if (end) r[0] = end;
    b->handle = 0;
    return 0;
}
static err protect(u32 *r)
{
    u32 was = W.protection, v = (was & r[1]) ^ r[0];
    W.protection = v & 0x19F;                   /* there is no halt or continue */
    /* a byte: what gets the registers, bit 8, is in the place of halt */
    if (v >> 31) set_cmos(PROTECTION, (v & 0x9F) | (v >> 8 & 1) << 5);
    r[0] = was;
    return 0;
}
static err ports(u32 n, u32 *r)
{
    u32 p = r[0] & 0xFF, i;
    switch (n) {
    case 0x12:
        if (W.ports[p] != CLAIMED) return E(port_free);
        W.ports[p] = FREE;
        return 0;
    case 0x13:
        for (i = 0; i < LAST_FREE_PORT; i++) {
            W.port = W.port % LAST_FREE_PORT + 1;       /* not one that was free just now */
            if (W.ports[W.port]) continue;
            W.ports[W.port] = ALLOCATED;
            r[0] = W.port;
            return 0;
        }
        return E(no_port);
    case 0x14:
        if (W.ports[p] != ALLOCATED) return E(port_free);
        W.ports[p] = FREE;
        return 0;
    }
    if (W.ports[p] || !p || p == ANY) return E(port_used);
    W.ports[p] = CLAIMED;
    return 0;
}
static err enumerate(u32 *r)
{
    receive *a, *b;
    u32 n;
    for (a = W.rx; a < W.rx + RECEIVES; a++) {
        if (!a->handle) continue;
        for (n = 1, b = W.rx; b < W.rx + RECEIVES; b++) n += b != a && b->handle && before(b, a);
        if (n != r[0]) continue;
        r[0] = a->handle;
        return 0;
    }
    r[0] = 0;
    return 0;
}
static err call(u32 n, u32 *r)
{
    receive *b = 0;
    transmit *t = 0;
    if (n >= 1 && n <= 3) {
        poll();
        if (!(b = receive_of(r[0]))) return E(bad_receive);
    }
    if (n == 7 || n == 8) {
        poll();
        if (!(t = transmit_of(r[0]))) return E(bad_transmit);
    }
    switch (n) {
    case 0x00: return create_receive(r);
    case 0x01: r[0] = b->state; return 0;
    case 0x02: read_receive(b, r); return 0;
    case 0x03: r[0] = b->state; b->handle = 0; return 0;
    case 0x04: return wait_for(r);
    case 0x05: return enumerate(r);
    case 0x06: return begin(r, 0);
    case 0x07: r[0] = t->state; return 0;
    case 0x08:
        r[0] = t->state;
        if (t->slot) card(FORGET, t->slot);
        t->handle = 0;
        return 0;
    case 0x09: return transmit_now(r, 0);
    case 0x0A: r[0] = W.station; r[1] = 0; return 0;
    case 0x0B: return as_string(r);
    case 0x0C: return as_error(r);
    case 0x0D: r[0] = W.protection; return 0;
    case 0x0E: return protect(r);
    case 0x0F: return read_station(r);
    case 0x10:
        say("Synthrom Econet");
        say_line(card(CLOCK, 0) ? "" : " no clock");
        return 0;
    case 0x12: case 0x13: case 0x14: case 0x15: return ports(n, r);
    case 0x16: return begin(r, 1);
    case 0x17: return transmit_now(r, 1);
    }
    return E(bad_swi);
}
err econet_swi(u32 n, u32 *r)
{
    u32 were = irqs_off();
    err e = call(n, r);
    irqs_set(were);
    return e;
}

err econet_command(const char *s, u32 n, u32 which)
{
    char text[8];
    u32 were = irqs_off(), clock = card(CLOCK, 0);
    irqs_set(were);
    (void)s; (void)n; (void)which;
    say("Station ");
    put_number(text, W.station);
    say(text);
    say_line(clock ? "" : ", no clock");
    return 0;
}

/* ---- coming and going ---- */

static void vectors(int there)
{
    u32 r[11] = { DEVICE, (u32)econet_card_irq, 0, W.card + 0x2000, 1 };
    u32 q[11] = { EVENT_V, (u32)econet_event_v, 0 }, were;
    swi(there ? OS_ClaimDeviceVector : OS_ReleaseDeviceVector, r);
    swi(there ? OS_Claim : OS_Release, q);
    os(OS_Byte, there ? 14 : 13, EVENT_OS_CALL, 0, 0);
    if (!there) return;
    were = irqs_off();
    *(volatile u8 *)0x03200028 |= 1 << (DEVICE - 8);
    irqs_set(were);
}
/* Later, when there are SWIs of Econet */
static void restarted(void)
{
    service(Service_ReAllocatePorts);
}
err econet_start(u32 *b, u32 at)
{
    u32 v;
    (void)b;
    W.card = at & 0x03FFF000;
    if (!W.card) return E(no_card);
    v = cmos(PROTECTION);
    W.protection = (v & 0x9F) | (v >> 5 & 1) << 8;
    W.port = ticks() % LAST_FREE_PORT;
    /* 0: the card chooses one that is free */
    W.station = card(STATION, cmos(0));
    IRQ = 0;
    vectors(1);
    os(OS_AddCallBack, (u32)restarted, 0, 0, 0);
    return 0;
}
err econet_finish(void)
{
    u32 i;
    if (!W.card) return 0;
    service(Service_EconetDying);
    vectors(0);
    for (i = 0; i < TRANSMITS; i++) if (W.tx[i].slot) card(FORGET, W.tx[i].slot);
    IRQ = 0;
    return 0;
}
void econet_service(u32 which, u32 *r)
{
    (void)r;
    if (!soft_reset(which) || !W.card) return;
    mem_set(W.rx, 0, sizeof W.rx);              /* what they were for has gone */
    W.raising = W.call.event = 0;
    vectors(1);
}
