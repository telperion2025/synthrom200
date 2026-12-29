/* SPDX-License-Identifier: Apache-2.0
 * serial6551.c - a serial port for Arculator, which has none, and what is
 * connected to it.  arculator-test.sh adds this to its printer.c.  Written
 * from the data sheet of the 6551.
 *
 * It is there if ARC_SERIAL is set: the file that gets all that is sent.  The
 * other end obeys &FE, a letter and a number n:
 *   M send back (n = 1) all that comes, or not
 *   T send n         E the next character comes with the error bits n
 *   F send 4n characters, @ to DEL again and again, while RTS is low
 *   X stop at XOFF and go on at XON (n = 1), or not
 *   H send XOFF, and XON after 10n ms   N send how many came between them
 *   C, S, D: CTS, DSR, DCD is high for 10n ms
 *   R send the control and command registers, the latch of timer 2 and the
 *     number of breaks (5 bytes)
 *   L type LINES, 10n ms from now
 */
#include <string.h>
static const char serial_lines[] = "echo from the other end\rfx2\r";
static struct {
    int on, started, status, command, control, data, held, shifting, error, irq;
    int echo, obeys, stopped, breaks, got, code, letter, first, count, cts, held_off;
    uint8_t queue[4096];
    emu_timer_t out, in, line[4];
    FILE *f;
} ser;
enum { LINE_CTS, LINE_DSR, LINE_DCD, LINE_LATER };

static void serial_irq(int on)
{
    if (on) ioc_irqb(IOC_IRQB_SERIAL_CONTROL); else ioc_irqbc(IOC_IRQB_SERIAL_CONTROL);
    ser.status = on ? ser.status | 0x80 : ser.status & ~0x80;
}
static uint64_t serial_time(int in)             /* one character */
{
    static const double rates[16] = { 1200, 50, 75, 109.92, 134.58, 150, 300, 600, 1200, 1800,
                                      2400, 3600, 4800, 7200, 9600, 19200 };
    double rate = rates[ser.control & 15];
    int bits = 1 + 8 - (ser.control >> 5 & 3) + (ser.command >> 5 & 1) + 1 + (ser.control >> 7);
    if (in && !(ser.control & 0x10)) rate = 1e6 / 16 / (ioc.timerl[2] + 1);
    return (uint64_t)(bits * 1e6 / rate * TIMER_USEC);
}
static void serial_queue(int c)
{
    if (ser.count < 4096) ser.queue[(ser.first + ser.count++) % 4096] = c;
    if (!timer_is_enabled(&ser.in)) timer_set_delay_u64(&ser.in, serial_time(1));
}
static void serial_come(void *p)
{
    int rts = ser.command & 12;
    (void)p;
    if (ser.count && rts && !ser.stopped) {
        int c = ser.queue[ser.first];
        ser.first = (ser.first + 1) % 4096;
        ser.count--;
        if (ser.command & 1) {
            if (ser.status & 8) ser.status |= 4;
            else {
                ser.data = c;
                ser.status = (ser.status & ~7) | 8 | ser.error;
                ser.error = 0;
            }
            if (!(ser.command & 2)) serial_irq(1);
        }
    }
    if (ser.count) timer_set_delay_u64(&ser.in, serial_time(1));
}
static void serial_lift(int bit, int line, int n)
{
    if (bit == LINE_CTS) ser.cts = 1;
    else ser.status |= bit == LINE_DSR ? 0x40 : 0x20;
    if (bit != LINE_CTS && ser.command & 1) serial_irq(1);
    timer_set_delay_u64(&ser.line[line], (uint64_t)n * 10000 * TIMER_USEC);
}
static void serial_other_end(int c)
{
    if (ser.code == 1) { ser.letter = c; ser.code = 2; return; }
    if (ser.code == 2) {
        ser.code = 0;
        switch (ser.letter) {
        case 'M': ser.echo = c; break;
        case 'T': serial_queue(c); break;
        case 'E': ser.error = c; break;
        case 'F': for (int i = 0; i < 4 * c; i++) serial_queue(64 + i % 64); break;
        case 'X': ser.obeys = c; ser.stopped = 0; break;
        case 'H': ser.held_off = 1; ser.got = 0; serial_queue(19);
                  timer_set_delay_u64(&ser.line[LINE_LATER], (uint64_t)c * 10000 * TIMER_USEC); break;
        case 'N': serial_queue(ser.got); break;
        case 'C': serial_lift(LINE_CTS, LINE_CTS, c); break;
        case 'S': serial_lift(LINE_DSR, LINE_DSR, c); break;
        case 'D': serial_lift(LINE_DCD, LINE_DCD, c); break;
        case 'R': serial_queue(ser.control); serial_queue(ser.command); serial_queue(ioc.timerl[2] & 255);
                  serial_queue(ioc.timerl[2] >> 8); serial_queue(ser.breaks); break;
        case 'L': ser.held_off = 0;
                  timer_set_delay_u64(&ser.line[LINE_LATER], (uint64_t)c * 10000 * TIMER_USEC); break;
        }
        return;
    }
    if (c == 0xFE) { ser.code = 1; return; }
    if (ser.held_off) ser.got++;
    if (ser.obeys && (c == 17 || c == 19)) { ser.stopped = c == 19; return; }
    if (ser.echo) serial_queue(c);
}
static void serial_next(void);
static void serial_gone(void *p)
{
    int c = ser.shifting;
    (void)p;
    ser.shifting = -1;
    fputc(c, ser.f);
    fflush(ser.f);
    serial_other_end(c);
    serial_next();
}
static void serial_next(void)
{
    if (ser.held < 0 || ser.shifting >= 0 || ser.cts || !(ser.command & 12)) return;
    ser.shifting = ser.held;
    ser.held = -1;
    ser.status |= 0x10;
    if ((ser.command & 13) == 5) serial_irq(1);
    timer_set_delay_u64(&ser.out, serial_time(0));
}
static void serial_line(void *p)
{
    int n = (int)(intptr_t)p;
    if (n == LINE_CTS) { ser.cts = 0; serial_next(); return; }
    if (n == LINE_LATER) {
        if (ser.held_off) { ser.held_off = 0; serial_queue(17); }
        else for (const char *s = serial_lines; *s; s++) serial_queue(*s);
        return;
    }
    ser.status &= n == LINE_DSR ? ~0x40 : ~0x20;
    if (ser.command & 1) serial_irq(1);
}
static int serial_there(void)
{
    if (!ser.started) {
        const char *name = getenv("ARC_SERIAL");
        ser.started = 1;
        ser.on = name && (ser.f = fopen(name, "wb"));
        ser.held = ser.shifting = -1;
        ser.status = 0x10;
        if (ser.on) {
            timer_add(&ser.out, serial_gone, NULL, 0);
            timer_add(&ser.in, serial_come, NULL, 0);
            for (int i = 0; i < 4; i++) timer_add(&ser.line[i], serial_line, (void *)(intptr_t)i, 0);
        }
    }
    return ser.on;
}
int serial_read(uint32_t a)
{
    int v;
    if (!serial_there()) return 0xFF;
    switch (a >> 2 & 3) {
    case 0: ser.status &= ~15; return ser.data;
    case 1: v = ser.status; serial_irq(0); return v;
    case 2: return ser.command;
    default: return ser.control;
    }
}
void serial_write(uint32_t a, uint32_t v)
{
    v &= 0xFF;
    if (!serial_there()) return;
    switch (a >> 2 & 3) {
    case 0:
        ser.held = v;
        ser.status &= ~0x10;
        serial_next();
        break;
    case 1:
        ser.command &= 0xE0;
        ser.status &= ~4;
        serial_irq(0);
        break;
    case 2:
        if ((v & 12) == 12 && (ser.command & 12) != 12) ser.breaks++;
        ser.command = v;
        if ((v & 13) == 5 && ser.status & 0x10) serial_irq(1);
        serial_next();
        break;
    default:
        ser.control = v;
    }
}
