/* SPDX-License-Identifier: Apache-2.0
 * serial.c - the serial port: its two buffers, handshaking, OS_SerialOp, the
 * OS_Byte calls about it and the device serial:.
 *
 * Written from the public RISC OS 2 descriptions and the data sheet of the
 * 6551 only.  ../irq.h calls k_serial_go when the 6551 interrupts, also while
 * a SWI is busy with something long; ../vdu.h sends characters here for
 * OS_Byte 3; printer.c has the buffer of a serial printer.
 *
 * Reading the status register ends the interrupt, so only k_serial_go reads
 * it, and then does all that it says.
 */
#include "fs.h"

#define ACIA(n)    BYTE(0x033B0000 + 4 * (n))
enum { DATA, STATUS, COMMAND, CONTROL };
enum { PARITY = 1, FRAMING = 2, OVERRUN = 4, RECEIVED = 8, EMPTY = 16, NO_CARRIER = 32,
       NOT_READY = 64 };                        /* of STATUS */
#define IRQ_A      BYTE(0x03200010)             /* bit 1: the ring indicator */
#define MASK_B     BYTE(0x03200028)
#define TIMER_2(n) BYTE(0x03200060 + 4 * (n))   /* 16 times the rate to receive */
#define BY(n)      BYTE(0x018006EA + (n))       /* a variable of OS_Byte */
#define ESCAPES    BYTE(0x16C0)                 /* 1: a condition, 2: allowed */
#define HANDLER    WORD(0x01807D18)             /* IQ_ESCAPE of ../irq.h */
#define EVENTS     WORD(0x1AA0)

enum { IN = 255, OUT = 191, XON = 17, XOFF = 19 };
/* The states of OS_SerialOp 0: these can be written, */
enum { SOFTWARE = 1, ANY_CARRIER = 2, ANY_READY = 4, DTR_OFF = 8, WRITE = 15 };
enum { HELD = 1 << 16, HOLDING = 1 << 17 };     /* the other end sent XOFF, or this one */

static struct {
    u8 *in, *out;                               /* 0: there is no 6551 */
    u32 first_in, count_in, first_out, count_out;
    u32 flags, format;
    u8 rx, tx;                                  /* codes of rates */
    u8 receive, opened;                         /* OS_Byte 2; files on serial: */
    u8 full, urgent, pause;                     /* urgent: XON or XOFF to send */
    u8 status, command;
} S __attribute__((section(".kernel_bss")));

static ERR(no_serial, 0x1C6, "There is no serial port");
static ERR(escape, 0x11, "Escape");

/* For each code of OS_Byte 7 and 8: the 6551's, 1 MHz / 16 / the rate, and what
 * OS_Byte 242 calls it */
static const struct { unsigned short divisor; u8 rate, old; } rates[16] = {
    { 7, 14, 4 }, { 833, 2, 7 }, { 417, 5, 3 }, { 208, 6, 5 }, { 52, 8, 1 }, { 26, 10, 6 },
    { 13, 12, 2 }, { 7, 14, 4 }, { 3, 15, 0 }, { 1250, 1, 11 }, { 568, 3, 13 },
    { 465, 4, 9 }, { 104, 7, 14 }, { 35, 9, 10 }, { 17, 11, 12 }, { 9, 13, 8 } };
/* *Configure Data -> the format of OS_SerialOp 1 */
static const u8 formats[8] = { 0x1D, 0x0D, 0x19, 0x09, 0x04, 0x00, 0x18, 0x08 };

static void event(u32 n, u32 a, u32 b) { os(0x22, n, a, b, 0); }
static int receiving(void) { return S.receive || S.opened; }

/* Hardware handshaking, and this end is to wait */
static int rts_high(void) { return S.full && receiving() && !(S.flags & SOFTWARE); }

/* Is there something that may be sent? */
static int to_send(void)
{
    if (S.pause || rts_high()) return 0;
    if (!(S.flags & ANY_READY) && S.status & NOT_READY) return 0;
    return S.urgent || (!(S.flags & HELD) && (S.count_out || k_print_next(0) != ~0u));
}
static u32 next_out(void)
{
    u32 c = S.urgent;
    S.urgent = 0;
    if (c) return c;
    if (!S.count_out) return k_print_next(1);
    c = S.out[S.first_out];
    S.first_out = (S.first_out + 1) % (OUT + 1);
    if (!--S.count_out) event(0, 2, 0);
    return c;
}
/* RTS is high while the 6551 has bits 2 and 3 clear, and then it cannot send. */
static void set_command(void)
{
    u32 c = (S.format & 0x38) << 2 | (S.flags & DTR_OFF ? 0 : 1) | (receiving() ? 0 : 2);
    c |= S.pause ? 12 : rts_high() ? 0 : to_send() ? 4 : 8;
    if (c != S.command) ACIA(COMMAND) = S.command = c;
}

/* c is the escape character, from the serial port or OS_Byte 153, and does what
 * the key does? */
u32 k_escape_char(u32 c)
{
    if (c != BY(220) || BY(229)) return 0;
    if (!(ESCAPES & 2)) return 1;               /* OS_Byte 200: it is ignored */
    ESCAPES |= 1;
    if (EVENTS & 1 << 6) event(6, 0, 0);
    else HANDLER = 1;
    return 1;
}
/* Is there too little room left?  Then the other end is told to wait. */
static void check_room(void)
{
    u32 room = IN - S.count_in;
    if (!S.full && room < BY(203)) S.full = 1;
    else if (S.full && room > BY(203)) S.full = 0;
    if (!(S.flags & SOFTWARE) || S.full == (S.flags >> 17 & 1)) return;
    S.flags ^= HOLDING;
    S.urgent = S.full ? XOFF : XON;
}
static int store(u32 c)
{
    if (S.count_in == IN) return 0;
    S.in[(S.first_in + S.count_in++) % (IN + 1)] = c;
    check_room();
    return 1;
}
static void received(u32 c, u32 status)
{
    u32 lost = status & NO_CARRIER && !(S.flags & ANY_CARRIER);
    if (!receiving()) return;
    if (lost || status & (PARITY | FRAMING | OVERRUN)) {
        /* the status as that of a 6850, moved down by a bit */
        event(7, (status & NO_CARRIER) >> 4 | (status & FRAMING) << 2 | (status & OVERRUN) << 2
                 | (status & PARITY) << 5, c);
        if (lost || status & (PARITY | FRAMING)) return;    /* it is not what was sent */
    }
    if (S.flags & SOFTWARE && (c == XON || c == XOFF)) {
        S.flags = c == XOFF ? S.flags | HELD : S.flags & ~HELD;
        return;
    }
    if (BY(204)) return;
    if (!BY(181)) {                             /* as from the keyboard */
        if (k_escape_char(c)) return;
        event(2, 1, c);
    }
    if (!store(c) && !BY(181)) event(1, 1, c);
}
/* Does what there is to do.  With IRQs off */
void k_serial_go(void)
{
    u32 status, was, n = 4;
    if (!S.in) return;
    do {
        was = S.status;
        S.status = status = ACIA(STATUS);
        if (status & RECEIVED) received(ACIA(DATA), status);
        else if (status & ~was & NO_CARRIER && !(S.flags & ANY_CARRIER) && receiving())
            event(7, 2, 0);
        if (status & EMPTY && to_send()) ACIA(DATA) = next_out();
        else if (!(status & RECEIVED)) break;
    } while (--n);
    set_command();
}

/* The next character that has come, or ~0 */
static u32 take(void)
{
    u32 c;
    if (!S.count_in) return ~0u;
    c = S.in[S.first_in];
    S.first_in = (S.first_in + 1) % (IN + 1);
    S.count_in--;
    check_room();
    k_serial_go();
    return c;
}
static int put(u32 c)
{
    if (!S.in || S.count_out == OUT) return 0;
    S.out[(S.first_out + S.count_out++) % (OUT + 1)] = c;
    k_serial_go();
    return 1;
}
static void flush(u32 input)
{
    if (!input) S.count_out = 0;
    else if (S.in) {
        S.count_in = 0;
        check_room();
        k_serial_go();
    }
}
/* OS_Byte 15: 0 = all buffers, 1 = that for input; OS_Byte 21 with 1 to 3: n + 1 */
void k_flush(u32 n)
{
    if (!n || n == 2 || (n == 1 && BY(177))) flush(1);
    if (!n || n == 3) flush(0);
    if (!n || n == 4) k_print_flush();
}
/* As k_print_buffer, for buffers 1 and 2 */
u32 k_serial_buffer(u32 n, u32 why, u32 c)
{
    if (!S.in) return why ? ~0u : 0;
    if (!why) return n == 1 ? S.count_in : OUT - S.count_out;
    if (why == 1) {
        if (!(n == 1 ? store(c & 0xFF) : put(c & 0xFF))) return ~0u;
        k_serial_go();
        return 0;
    }
    if (n == 1) return why == 3 ? take() : S.count_in ? S.in[S.first_in] : ~0u;
    if (!S.count_out) return ~0u;
    if (why == 2) return S.out[S.first_out];
    c = S.urgent;                               /* that is not from the buffer */
    S.urgent = 0;
    n = next_out();
    S.urgent = c;
    return n;
}
/* For OS_ReadC while OS_Byte 2 has chosen the serial port */
u32 k_serial_next(void) { return take(); }

/* The rates and the format -> the 6551.  It has one rate; if the one to receive
 * is another, that comes from the IOC, and is up to 9% wrong above 4800. */
static void program(void)
{
    u32 t = rates[S.tx].old, r = rates[S.rx].old, n = rates[S.rx].divisor - 1, i;
    u32 c = rates[S.tx].rate | (S.format & 7) << 5;
    if (t == r) c |= 0x10;
    else {
        TIMER_2(0) = n;
        TIMER_2(1) = n >> 8;
        TIMER_2(2) = 0;
    }
    BY(242) = (t & 7) | r << 3 | (t & 8) << 4;
    for (i = 0; i < 8; i++) if (formats[i] == S.format) BY(192) = i << 2;
    BY(192) = (BY(192) & 0x1C) | (S.receive ? 0x80 : 0);
    if (!S.in) return;
    ACIA(CONTROL) = c;
    set_command();
    k_serial_go();
}
int serial_there(void) { return S.in != 0; }

/* At each reset, with what is configured */
void serial_reset(u32 baud, u32 data)
{
    static const u8 first[][2] = { { 177, 0 }, { 181, 1 }, { 203, 9 }, { 204, 0 } };
    u32 i, there;
    for (i = 0; i < 4; i++) BY(first[i][0]) = first[i][1];
    S.rx = S.tx = baud;
    S.format = formats[data];
    ACIA(STATUS) = 0;                           /* a reset */
    ACIA(CONTROL) = 0x1E;
    there = ACIA(CONTROL) == 0x1E;
    ACIA(CONTROL) = 0x81;
    there &= ACIA(CONTROL) == 0x81;
    if (there && (S.in = get_room(IN + 1 + OUT + 1))) {
        S.out = S.in + IN + 1;
        MASK_B |= 4;
    }
    program();
}
/* Characters are received into the buffer, or not */
static void set_receive(u32 on)
{
    if (S.in && !receiving()) (void)ACIA(DATA); /* an old one */
    S.receive = on != 0;
    program();
}

/* ---- OS_Byte ---- */

/* r = r1 and r2 */
void k_serial_byte(u32 *r, u32 code)
{
    u32 a = r[0] & 0xFF, old, new;
    switch (code) {
    case 2:
        r[0] = BY(177);
        BY(177) = a == 1;
        set_receive(a);
        break;
    case 7: case 8:
        if (a > 15) break;
        if (code == 7) S.rx = a; else S.tx = a;
        program();
        break;
    case 156:                                   /* the control register of a 6850 */
        old = BY(192);
        new = (old & r[1]) ^ a;
        r[0] = old;
        r[1] = BY(201);
        if ((new & 3) == 3 && S.in) {           /* a reset */
            ACIA(STATUS) = 0;
            S.command = 0;
        }
        if ((new ^ old) & 0x1C) S.format = formats[new >> 2 & 7];
        if ((new ^ old) & 0x80) set_receive(new & 0x80);
        program();
    }
}

/* ---- characters that wait ---- */

/* 0 after Escape */
static int send(u32 c)
{
    while (!put(c)) if (!k_print_pause()) return 0;
    return 1;
}
/* A character for the screen goes there, too, if there is a port. */
void k_serial_out(u32 c)
{
    if (S.in) send(c & 0xFF);
}
err serial_none(void) { return E(no_serial); }
static err escaped(void)
{
    os(OS_Byte, 126, 0, 0, 0);
    return E(escape);
}
/* As a routine of a filing system in a module: from redirect.c.  Files that can
 * be read have the handle 2 there. */
err serial_call(u32 which, u32 *r)
{
    const u8 *p;
    u32 c;
    r[8] = 0;
    switch (which) {
    case OPEN:
        if (!S.in) return E(no_serial);
        c = r[0] != 1;
        r[1] = 1 + c;
        r[0] = (c ? 3u << 30 : 1u << 31) | 1u << 27;
        r[2] = 0;
        if (c) {
            set_receive(S.receive);
            S.opened++;
            k_serial_go();
        }
        break;
    case GET:
        while ((c = take()) == ~0u) if (!k_print_pause()) return escaped();
        r[0] = c;
        break;
    case PUT:
        return send(r[0] & 0xFF) ? 0 : escaped();
    case ARGS:
        if (r[0] != 7) r[2] = r[3] = 0;
        break;
    case CLOSE:
        if (r[1] != 2) break;
        S.opened--;
        k_serial_go();
        break;
    case WHOLE:
        if (r[0] == 5) r[0] = 0;                /* there never is a file */
        else if (!r[0]) {
            if (!S.in) return E(no_serial);
            for (p = (const u8 *)r[4]; p < (const u8 *)r[5]; p++)
                if (!send(*p)) return escaped();
        }
    }
    return 0;
}

/* ---- OS_SerialOp ---- */

static u32 states(void)
{
    return S.flags | (S.status & (NO_CARRIER | NOT_READY)) << 13 | (IRQ_A & 2) << 19;
}
err k_serial_op(swi_frame *f)
{
    u32 a = f->r1, end;
    u8 *rate = &S.rx;
    switch (f->r0) {
    case 0:
        k_serial_go();
        f->r1 = states();
        S.flags = (S.flags & ~WRITE) | (((f->r1 & f->r2) ^ a) & WRITE);
        if (!(S.flags & SOFTWARE)) {
            S.flags &= WRITE;
            S.urgent = 0;
        } else check_room();
        k_serial_go();
        f->r2 = states();
        break;
    case 1:
        f->r1 = S.format;
        if (a == ~0u) break;
        S.format = a & 0x3F;
        program();
        break;
    case 2:
        if (!S.in) break;
        S.pause = 1;
        set_command();
        for (end = TICKS + a; (int)(end - TICKS) > 0; ) k_print_pause();
        S.pause = 0;
        k_serial_go();
        break;
    case 3:
        f->lr &= ~CARRY;
        if (!put(a & 0xFF)) f->lr |= CARRY;
        break;
    case 4:
        f->lr &= ~CARRY;
        a = take();
        if (a == ~0u) f->lr |= CARRY; else f->r1 = a;
        break;
    case 6: rate = &S.tx;                       /* fall through */
    case 5:
        f->r1 = *rate;
        if (a > 15) break;
        *rate = a;
        program();
        break;
    default: return fs_bad_reason;
    }
    return 0;
}
