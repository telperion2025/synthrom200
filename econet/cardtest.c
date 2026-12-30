/* SPDX-License-Identifier: Apache-2.0
 * cardtest.c - tests card.c without an emulator: two cards talk to each other
 * over the loopback of this computer.
 *
 *   cardtest <the compiled card> [server]
 *
 * server: also ask the station 0.254, a file server that runs already.
 */
#include <dlfcn.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include "podule_api.h"

enum { BROADCAST = 1, DATA, IMMEDIATE = 5 };
enum { SENT, NOT_LISTENING = 3, NO_CLOCK, READY, SENDING };
enum { STATION = 1, CLOCK, SEND, STATE, FORGET, READ_REPLY, READ_PACKET, ACCEPT, ANSWER };

static const podule_header_t *h;
static podule_t cards[3];
static const char *numbers[3] = { "201", "202", "0" };
static int asks[3], good, wrong;

static void set_irq(podule_t *p, int on) { asks[p - cards] = on; }
static void set_delay(podule_t *p, int us) { (void)p; (void)us; }
static const char *get_string(podule_t *p, const char *name, const char *def)
{
    return !strcmp(name, "station") ? numbers[p - cards] : def;
}
static void check(int ok, const char *what)
{
    if (ok) good++;
    else { wrong++; printf("FAIL  %s\n", what); }
}
static double seconds(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec + t.tv_nsec / 1e9;
}
static void run(void)
{
    int i;
    for (i = 0; i < 3; i++) h->functions.run(&cards[i], 1000);
    usleep(200);
}
static void run_for(double s) { double end = seconds() + s; while (seconds() < end) run(); }
static void out(int c, uint32_t at, unsigned v) { h->functions.write_w(&cards[c], PODULE_IO_TYPE_IOC, at, v); }
static unsigned in(int c, uint32_t at) { return h->functions.read_w(&cards[c], PODULE_IO_TYPE_IOC, at); }
static int command(int c, int which, int argument)
{
    out(c, 0x2008, argument);
    out(c, 0x2004, which);
    return in(c, 0x2004);
}
static void put(int c, const uint8_t *p, int n)
{
    int i;
    out(c, 0x200C, 0);
    for (i = 0; i < n; i += 2) out(c, 0x2010, p[i] | (i + 1 < n ? p[i + 1] << 8 : 0));
}
static void get(int c, uint8_t *p, int n)
{
    int i;
    for (i = 0; i < n; i += 2) {
        unsigned v = in(c, 0x2010);
        p[i] = v;
        if (i + 1 < n) p[i + 1] = v >> 8;
    }
}
static int send(int c, int type, int port, int control, int to, int net, int tries, int delay, const void *p, int n)
{
    uint8_t b[8300] = { type, port, control, to, net, 0, tries, tries >> 8, delay, delay >> 8, 0, 0, n, n >> 8 };
    memcpy(b + 14, p, n);
    put(c, b, 14 + n);
    return command(c, SEND, 0);
}
static int finish(int c, int which)
{
    int s;
    while ((s = command(c, STATE, which)) >= READY) run();
    return s;
}
static uint8_t got[8300];
static int packet(int c, int n)         /* -> its length, or -1 */
{
    if (!command(c, READ_PACKET, n)) return -1;
    get(c, got, 8);
    n = got[6] | got[7] << 8;
    get(c, got + 8, n);
    return n;
}

int main(int argc, char **argv)
{
    static uint8_t large[8192];
    podule_callbacks_t calls = { .set_irq = set_irq, .set_timer_delay_us = set_delay, .config_get_string = get_string };
    const podule_header_t *(*probe)(const podule_callbacks_t *, char *);
    void *lib = argc > 1 ? dlopen(argv[1], RTLD_NOW) : 0;
    double t;
    int i, s;
    if (!lib || !(probe = (const podule_header_t *(*)(const podule_callbacks_t *, char *))dlsym(lib, "podule_probe"))) {
        printf("cannot load the card: %s\n", dlerror());
        return 2;
    }
    h = probe(&calls, "/nowhere/");
    for (i = 0; i < 3; i++) {
        cards[i].header = h;
        if (h->functions.init(&cards[i])) return 2;
    }
    for (i = 0; i < (int)sizeof large; i++) large[i] = i * 7 + (i >> 8);

    check(command(0, STATION, 5) == 201 && command(0, CLOCK, 0) == 1, "a station number of the settings");
    check(command(2, STATION, 0) == 0 && !command(2, CLOCK, 0), "no station number");
    check(send(2, DATA, 1, 0x80, 201, 0, 1, 0, "x", 1) == 1 && command(2, STATE, 1) == NO_CLOCK, "sending without one");
    command(2, FORGET, 1);
    check(command(2, STATION, 201) == 201 && !command(2, CLOCK, 0), "the number of another station");
    check(command(2, STATION, 203) == 203 && command(2, CLOCK, 0) == 1, "the machine's own number");

    s = send(0, DATA, 0x99, 0x85, 202, 0, 3, 100, "hello", 5);
    run_for(0.05);
    check(command(0, STATE, s) == SENDING, "nobody has taken it yet");
    check(asks[1] && in(1, 0x2000) == 1, "an interrupt for a packet");
    out(1, 0x2000, 0);
    check(!asks[1] && !in(1, 0x2000), "the end of the interrupt");
    check(packet(1, 0) == 5 && !memcmp(got, "\x02\x99\x85\xC9", 4) && !got[4] && !memcmp(got + 8, "hello", 5), "the packet");
    check(packet(1, 1) == -1, "only one packet");
    check(command(1, ACCEPT, got[5]) == 1 && packet(1, 0) == -1, "taking it");
    check(finish(0, s) == SENT && asks[0], "it was taken");
    command(0, FORGET, s);

    s = send(0, DATA, 1, 0x80, 202, 0, 1, 0, large, 8192);
    run_for(0.05);
    check(packet(1, 0) == 8192 && !memcmp(got + 8, large, 8192), "a packet of 8K");
    command(1, ACCEPT, got[5]);
    check(finish(0, s) == SENT, "a packet of 8K was taken");
    command(0, FORGET, s);
    s = send(0, DATA, 1, 0x80, 202, 0, 1, 0, "", 0);
    run_for(0.05);
    check(packet(1, 0) == 0, "an empty packet");
    command(1, ACCEPT, got[5]);
    check(finish(0, s) == SENT, "an empty packet was taken");
    command(0, FORGET, s);

    /* Tries that come while it waits, and after the answer, are one packet. */
    s = send(0, DATA, 2, 0x80, 202, 0, 20, 1, "again", 5);
    run_for(0.1);
    check(packet(1, 0) == 5 && packet(1, 1) == -1, "tries are the same packet");
    command(1, ACCEPT, got[5]);
    check(finish(0, s) == SENT, "the tries end");
    run_for(0.05);
    check(packet(1, 0) == -1, "nothing more after the tries");
    command(0, FORGET, s);

    t = seconds();
    s = send(0, DATA, 3, 0x80, 202, 0, 3, 20, "lost", 4);
    check(finish(0, s) == NOT_LISTENING, "nobody takes it");
    t = seconds() - t;
    check(t > 1.3 && t < 1.7, "how long that takes");
    command(0, FORGET, s);
    run_for(0.8);
    check(packet(1, 0) == -1, "a packet that nobody takes is dropped");
    check((s = send(0, DATA, 3, 0x80, 7, 9, 3, 20, "", 0)) && command(0, STATE, s) == NOT_LISTENING, "a net that is not there");
    command(0, FORGET, s);
    check((s = send(0, DATA, 3, 0x80, 201, 0, 3, 20, "", 0)) && command(0, STATE, s) == NOT_LISTENING, "to itself");
    command(0, FORGET, s);

    s = send(0, BROADCAST, 0x9F, 0x80, 255, 255, 1, 0, "PRINT \1", 8);
    check(command(0, STATE, s) == SENT, "a broadcast");
    command(0, FORGET, s);
    run_for(0.05);
    check(packet(1, 0) == 8 && got[0] == BROADCAST && got[3] == 201 && packet(2, 0) == 8, "both others get it");
    check(command(1, ACCEPT, got[5]) == 1 && packet(1, 0) == -1, "taking a broadcast");

    s = send(0, IMMEDIATE, 0, 8, 202, 0, 5, 10, "", 0);
    run_for(0.05);
    check(packet(1, 0) == 0 && got[0] == IMMEDIATE && got[2] == 8, "a question");
    put(1, (const uint8_t *)"\4\0\7\0\0\2", 6);
    command(1, ANSWER, got[5]);
    check(finish(0, s) == SENT, "the answer comes");
    command(0, READ_REPLY, s);
    get(0, got, 6);
    check(!memcmp(got, "\4\0\7\0\0\2", 6), "the answer");
    command(0, FORGET, s);

    for (i = 0; i < 16; i++) check(send(0, DATA, 10 + i, 0x80, 202, 0, 1, 0, &i, 1) == i + 1, "16 at a time");
    check(!send(0, DATA, 1, 0x80, 202, 0, 1, 0, "", 0), "no more than 16");
    run_for(0.05);
    for (i = 0; i < 16; i++) check(packet(1, i) == 1 && got[1] == 10 + i, "their order");
    h->functions.reset(&cards[0]);
    check(send(0, DATA, 1, 0x80, 202, 0, 1, 0, "", 0) == 1, "all are free after a reset");

    if (argc > 2) {
        s = send(0, IMMEDIATE, 0, 8, 254, 0, 5, 20, "", 0);
        check(finish(0, s) == SENT, "the file server is there");
        command(0, READ_REPLY, s);
        get(0, got, 6);
        printf("the file server says %02x %02x %02x %02x\n", got[2], got[3], got[4], got[5]);
        command(0, FORGET, s);
        s = send(0, DATA, 0x99, 0x80, 254, 0, 5, 50, "\x90\0\0\0\0I AM NOBODY\r", 17);
        check(finish(0, s) == SENT, "the file server takes a command");
        run_for(0.5);
        while ((i = packet(0, 0)) >= 0 && got[1] != 0x90) command(0, ACCEPT, got[5]);   /* to the broadcast */
        printf("its reply, port %02x:", got[1]);
        for (s = 0; s < i; s++) printf(" %02x", got[8 + s]);
        printf("\n");
        check(i > 2 && got[9] == 0xBB, "the file server replies");
    }
    for (i = 0; i < 3; i++) h->functions.close(&cards[i]);
    printf("Card: %d right, %d wrong\n", good, wrong);
    return wrong != 0;
}
