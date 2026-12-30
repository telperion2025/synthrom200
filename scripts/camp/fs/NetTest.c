/* SPDX-License-Identifier: Apache-2.0
 * NetTest.c - the SWIs, events and immediate operations of the virtual Econet,
 * as a program sees them: ../../../econet.
 *
 *   NetTest wait        answers another machine and tells what came
 *   NetTest <station>   does everything, with the machine that waits there; the
 *                       current directory is on a file server
 */
#include "../../../econet/net.h"

static u32 r[11], good, bad, lines[20];

static void number(u32 n) { char t[12]; put_number(t, n); say(t); }
static void check(int is, int line)
{
    if (is) { good++; return; }
    if (bad < 20) lines[bad] = line;
    bad++;
}
#define CHECK(x) check((x), __LINE__)
static u32 call(u32 n, u32 r0, u32 r1, u32 r2, u32 r3, u32 r4, u32 r5, u32 r6, u32 r7)
{
    const oserror *e;
    r[0] = r0; r[1] = r1; r[2] = r2; r[3] = r3; r[4] = r4; r[5] = r5; r[6] = r6; r[7] = r7; r[8] = 0;
    e = swi(n, r);
    return e ? e->number & 0xFFFFFF : 0;
}
#define CALL_(n, a, b, c, d, e, f, g, h, ...) call(n, a, b, c, d, e, f, g, h)
#define CALL(...) CALL_(__VA_ARGS__, 0, 0, 0, 0, 0, 0, 0, 0, 0)
#define OK(...) CHECK(!CALL(__VA_ARGS__))
#define FAILS(n, ...) CHECK(CALL(__VA_ARGS__) == (n))
#define S(s) ((u32)(s))
enum { ASK = 0x70, BACK, STOP, ONE, TWO, NOBODY };
enum { NetFS = 0x40040, NetPrint = 0x40200, OS_ReadEscapeState_ = 0x2C, EVENT_V_ = 0x10 };

static int same(const void *a, const void *b, u32 n)
{
    const u8 *p = a, *q = b;
    while (n && *p == *q) p++, q++, n--;
    return !n;
}
static int text_is(const char *a, const char *b) { return str_len(a) == str_len(b) && same(a, b, str_len(a)); }
static u32 time_now(void) { return os(OS_ReadMonotonicTime, 0, 0, 0, 0); }

/* ---- what comes to EventV and EconetV ---- */

u32 events[200 * 5 + 1], seen[256];
extern u32 on_event[], on_econet[], jumped[];
u32 arrived[3];
__asm__("on_event: stmfd sp!, {r5-r7, lr}\n ldr r5, =events\n ldr r6, [r5]\n cmp r6, #200\n"
        " addlo r7, r6, #1\n strlo r7, [r5], #4\n addlo r6, r6, r6, lsl #2\n addlo r5, r5, r6, lsl #2\n"
        " stmloia r5, {r0-r4}\n teq r0, #16\n teqeq r2, #0x1000\n ldmnefd sp!, {r5-r7, pc}^\n"
        " ldmfd sp!, {r5-r7, lr}\n ldmfd sp!, {pc}^\n"
        "on_econet: stmfd sp!, {r5, r6}\n ldr r5, =seen\n and r6, r0, #255\n ldr r12, [r5, r6, lsl #2]\n"
        " add r12, r12, #1\n str r12, [r5, r6, lsl #2]\n ldmfd sp!, {r5, r6}\n mov pc, lr\n"
        "jumped: ldr r12, [r1, #4]\n stmfd sp!, {r2}\n ldr r2, =arrived\n stmia r2, {r3, r4, r12}\n"
        " ldmfd sp!, {r2}\n mov pc, lr\n"
        " .ltorg\n");
static void enable(int on)
{
    static const u8 which[4] = { 8, 14, 15, 16 };
    u32 i;
    for (i = 0; i < 4; i++) os(OS_Byte, on ? 14 : 13, which[i], 0, 0);
    os(on ? OS_Claim : OS_Release, EVENT_V_, S(on_event), 0, 0);
}
/* The event, with r1 and r2 if they are not 0 */
static u32 *event(u32 n, u32 r1, u32 r2)
{
    u32 i, *e = events + 1;
    for (i = 0; i < events[0]; i++, e += 5)
        if (e[0] == n && (!r1 || e[1] == r1) && (!r2 || e[2] == r2)) return e;
    return 0;
}

static u32 listen(u32 port, u32 station, void *to, u32 n)
{
    CALL(Econet_CreateReceive, port, station, 0, S(to), n);
    return r[0];
}
static u32 heard(u32 h, u32 delay) { return CALL(Econet_WaitForReception, h, delay, 0) ? ~0u : r[0]; }
static u32 send(u32 flag, u32 port, u32 station, const void *p, u32 n)
{
    return CALL(Econet_DoTransmit, flag, port, station, 0, S(p), n, 10, 10) ? ~0u : r[0];
}

/* ---- the one that waits ---- */

static u8 out[9000], in[9000];
struct { u32 magic, word, jump, events, arrived; } shared = { 0x5345544E, 0, S(jumped), S(events), S(arrived) };

static void waiting(void)
{
    u32 from = time_now(), stop = listen(STOP, 0, in, 4), h, *e;
    static const char *const names[4] = { "user call", "packet", "sent", "system call" };
    static const u8 which[4] = { 8, 14, 15, 16 };
    u32 i;
    enable(1);
    say_line("Waiting");
    h = listen(ASK, 0, out, sizeof out);
    while (time_now() - from < 6000) {
        CALL(Econet_ExamineReceive, stop);
        if (r[0] == RECEIVED) break;
        CALL(Econet_ExamineReceive, h);
        if (r[0] != RECEIVED) continue;
        CALL(Econet_ReadReceive, h);
        u32 station = r[3], flag = r[1], n = r[6];
        os(Econet_AbandonReceive, h, 0, 0, 0);
        send(flag ^ 1, BACK, station, out, n);  /* the card keeps the next one */
        h = listen(ASK, 0, out, sizeof out);
    }
    for (i = 0; i < 4; i++) {
        e = event(which[i], 0, 0);
        say(names[i]);
        say(e ? ": yes" : ": no");
        say(i < 3 ? ", " : "");
    }
    new_line();
    say("Written by the other: ");
    say_line((char *)&shared.word);
    enable(0);
}

/* ---- the one that asks ---- */

static u32 me;
static void ports_and_text(void)
{
    static char t[80];
    static const u32 pair[2] = { 7, 1 }, near[2] = { 7, 0 };
    u32 p, q, was;
    OK(Econet_ReadLocalStationAndNet);
    me = r[0];
    CHECK(me && me < 255 && !r[1]);
    OK(Econet_AllocatePort);
    p = r[0];
    OK(Econet_AllocatePort);
    q = r[0];
    CHECK(p != q && p && q && p < 0x90 && q < 0x90);
    CHECK(CALL(Econet_ClaimPort, p));
    OK(Econet_DeAllocatePort, p);
    OK(Econet_ClaimPort, p);
    CHECK(CALL(Econet_DeAllocatePort, p));
    OK(Econet_ReleasePort, p);
    CHECK(CALL(Econet_ReleasePort, p));
    OK(Econet_DeAllocatePort, q);

    OK(Econet_ConvertStatusToString, NOT_LISTENING, S(t), 80, 12, 3);
    CHECK(text_is(t, "Station 3.12 not listening") && r[0] == S(t) && r[1] == S(t) + 26 && r[2] == 54);
    CHECK(CALL(Econet_ConvertStatusToString, NOT_LISTENING, S(t), 10, 12, 3));
    CHECK(CALL(Econet_ConvertStatusToError, NO_REPLY, 0, 0, 0, 0) == 0xA5);
    CHECK(CALL(Econet_ConvertStatusToError, NOT_LISTENING, S(t), 80, 12, 0) == 0xA2);
    CHECK(text_is(t + 4, "Station 12 not listening"));
    OK(Econet_ReadStationNumber, 0, S("1.254 x"));
    CHECK(r[2] == 254 && r[3] == 1 && *(char *)r[1] == ' ');
    OK(Econet_ReadStationNumber, 0, S("12"));
    CHECK(r[2] == 12 && r[3] == ~0u);
    OK(Econet_ReadStationNumber, 0, S("2."));
    CHECK(r[2] == ~0u && r[3] == 2);
    CHECK(CALL(Econet_ReadStationNumber, 0, S("256")));
    CHECK(CALL(Econet_ReadStationNumber, 0, S("1.2.3")));

    OK(Econet_ReadProtection);
    was = r[0];
    OK(Econet_SetProtection, 3, ~0u);
    CHECK(r[0] == was);
    OK(Econet_SetProtection, was, 0);
    CHECK(r[0] == (was ^ 3));
    OK(Econet_ReadProtection);
    CHECK(r[0] == was);

    OK(0xE9, S(pair), S(t), 8);                 /* OS_ConvertFixedNetStation */
    CHECK(text_is(t, "  1.007") && r[0] == S(t) && r[1] == S(t) + 7 && r[2] == 1);
    OK(0xEA, S(pair), S(t), 8);
    CHECK(text_is(t, "1.7"));
    OK(0xEA, S(near), S(t), 8);
    CHECK(text_is(t, "7"));
    CHECK(CALL(Econet_ReadReceive, 0x12345601));
    CHECK(CALL(Econet_PollTransmit, 0x12345601));
    CHECK(CALL(Econet_AbandonReceive, 0));
    CHECK(CALL(0x40030));
}
static void packets(u32 other)
{
    u32 a, b, c = 0, i, from, *e;
    static u8 one[8], two[8];
    for (i = 0; i < sizeof out; i++) out[i] = i * 7 ^ i >> 8;

    /* the exact one takes a packet before a wild one that is older */
    a = listen(0, 0, one, 8);
    b = listen(BACK, other, two, 8);
    OK(Econet_ExamineReceive, a);
    CHECK(r[0] == RX_READY);
    OK(Econet_EnumerateReceive, 1);
    CHECK(r[0] && r[0] != a);
    for (i = 1; !CALL(Econet_EnumerateReceive, i) && r[0]; i++) c = r[0];
    CHECK(i > 2 && c == a);
    CHECK(send(0x81, ASK, other, "abc", 3) == TRANSMITTED);
    CHECK(heard(b, 500) == RECEIVED);
    CHECK(r[1] == 0x80 && r[2] == BACK && r[3] == other && !r[4] && r[5] == S(two) && r[6] == 3 && same(two, "abc", 3));
    CHECK(CALL(Econet_ExamineReceive, b));      /* it has gone */
    OK(Econet_ExamineReceive, a);
    CHECK(r[0] == RX_READY);
    CHECK(send(0x80, ASK, other, "de", 2) == TRANSMITTED);
    CHECK(heard(a, 500) == RECEIVED && r[1] == 0x81 && r[2] == BACK && r[3] == other && r[6] == 2);

    /* many, of many lengths */
    for (i = 0; i < 30; i++) {
        u32 n = i < 29 ? i * i * 4 + i : 4400;
        mem_set(in, 0, n + 1);
        b = listen(BACK, other, in, n);
        if (send(0x80, ASK, other, out, n) != TRANSMITTED || heard(b, 500) != RECEIVED || r[6] != n
            || !same(in, out, n) || in[n]) break;
    }
    CHECK(i == 30);
    /* one that is too long for it stays away */
    b = listen(BACK, other, in, 10);
    CHECK(send(0x80, ASK, other, out, 11) == TRANSMITTED);
    CHECK(heard(b, 90) == NO_REPLY);

    /* in the background, with its event */
    enable(1);
    b = listen(BACK, other, in, 100);
    OK(Econet_StartTransmit, 0x80, ASK, other, 0, S(out), 100, 10, 10);
    c = r[0];
    CHECK(c);
    from = time_now();
    while (time_now() - from < 300 && !(event(15, c, 0) && event(14, b, 0))) ;
    CHECK((e = event(15, c, 0)) && e[2] == TRANSMITTED);
    CHECK((e = event(14, b, 0)) && e[2] == RECEIVED);
    OK(Econet_PollTransmit, c);
    CHECK(r[0] == TRANSMITTED);
    OK(Econet_AbandonTransmit, c);
    CHECK(r[0] == TRANSMITTED && CALL(Econet_PollTransmit, c));
    OK(Econet_AbandonReceive, b);
    CHECK(r[0] == RECEIVED && same(in, out, 100));
    enable(0);

    /* nobody listens */
    from = time_now();
    CHECK(CALL(Econet_DoTransmit, 0x80, NOBODY, other, 0, S(out), 4, 3, 10) == 0 && r[0] == NOT_LISTENING);
    CHECK(CALL(Econet_DoTransmit, 0x80, ASK, 200, 0, S(out), 4, 3, 10) == 0 && r[0] == NOT_LISTENING);
    CHECK(time_now() - from < 600);
    CHECK(CALL(Econet_DoTransmit, 0x80, ASK, other, 0, S(out), 100000, 3, 10));
}
static u32 immediate(u32 op, u32 value, u32 other, void *p, u32 n)
{
    return CALL(Econet_DoImmediate, op, value, other, 0, S(p), n, 5, 10) ? ~0u : r[0];
}
static void operations(u32 other)
{
    u32 v[20], w[2], i, now_[2] = { me, 0 };
    CHECK(immediate(8, 0, other, v, 4) == TRANSMITTED && (v[0] & 0xFFFF) == 7);
    CHECK(immediate(8, 0, 200, v, 4) != TRANSMITTED);
    /* the same program is there: it has the same addresses */
    CHECK(immediate(1, S(&shared), other, v, 20) == TRANSMITTED && v[0] == shared.magic && v[2] == S(jumped));
    CHECK(immediate(2, S(&shared.word), other, "hey", 4) == TRANSMITTED);
    CHECK(immediate(1, S(&shared.word), other, w, 4) == TRANSMITTED && same(w, "hey", 4));
    CHECK(immediate(1, 0x01000000, other, w, 4) != TRANSMITTED);    /* no memory */
    CHECK(immediate(9, 0, other, v, 80) == TRANSMITTED);
    w[0] = 0x12345678;
    CHECK(immediate(3, S(jumped), other, w, 4) == TRANSMITTED);
    os(OS_Byte, 19, 0, 0, 0);
    CHECK(immediate(1, S(arrived), other, v, 12) == TRANSMITTED && v[0] == now_[0] && !v[1] && v[2] == w[0]);
    CHECK(immediate(4, 0x77, other, w, 4) == TRANSMITTED);
    os(OS_Byte, 19, 0, 0, 0);
    CHECK(immediate(5, 0x1000, other, w, 4) == TRANSMITTED);
    os(OS_Byte, 19, 0, 0, 0);
    CHECK(immediate(1, S(events), other, in, sizeof events) == TRANSMITTED);
    mem_copy(events, in, sizeof events);
    {
        u32 *e = event(8, 0, 0x77);
        CHECK(e && e[3] == me && !e[4]);
        e = event(16, 0, 0x1000);
        CHECK(e && e[3] == me && !e[4]);
    }
    for (i = 0; i < 2; i++) CHECK(immediate(12 + i, 0, other, w, 4) != TRANSMITTED);
}

/* ---- files ---- */

static void files(void)
{
    static u8 t[700];
    u32 h, i, n, at, s;
    os(OS_File, 6, S("TestFile"), 0, 0);
    OK(OS_Find, 0x83, S("TestFile"));
    h = r[0];
    CHECK(h);
    OK(0x0C, 2, h, S(out), 9000);               /* OS_GBPB */
    CHECK(!r[3]);
    for (s = 1, i = 0; i < 40; i++) {           /* anywhere, and a model of it */
        s = s * 69069 + 1;
        n = s >> 16 & 511;
        at = (s >> 8) % 8400;
        if (i & 1) {
            mem_set(t, 0, n);
            if (CALL(0x0C, 3, h, S(t), n, at) || r[3] || !same(t, out + at, n)) break;
        } else {
            u32 k;
            for (k = 0; k < n; k++) t[k] = out[at + k] = s >> (k & 7);
            if (CALL(0x0C, 1, h, S(t), n, at)) break;
        }
    }
    CHECK(i == 40);
    OK(0x09, 2, h);                             /* OS_Args */
    CHECK(r[2] == 9000);
    OK(0x09, 1, h, 4000);
    OK(OS_BGet, 0, h);
    CHECK(r[0] == out[4000] && !(r[10] & CARRY));
    OK(0x09, 3, h, 5000);
    OK(0x09, 1, h, 5000);
    OK(OS_BGet, 0, h);
    CHECK(r[10] & CARRY);
    OK(0x09, 3, h, 70000);
    OK(0x09, 1, h, 69990);
    OK(OS_BGet, 0, h);
    CHECK(!r[0] && !(r[10] & CARRY));
    OK(OS_Find, 0, h);
    OK(OS_File, 5, S("TestFile"));
    CHECK(r[0] == 1 && r[4] == 70000 && r[2] >> 20 == 0xFFF);
    OK(OS_File, 1, S("TestFile"), 0x12345678, 0x9ABCDEF0, 0, 0x13);
    OK(OS_File, 5, S("TestFile"));
    CHECK(r[2] == 0x12345678 && r[3] == 0x9ABCDEF0 && r[5] == 0x13);
    OK(OS_File, 18, S("TestFile"), 0xFFF);
    OK(OS_File, 5, S("TestFile"));
    CHECK((r[2] >> 8 & 0xFFF) == 0xFFF);
    OK(OS_File, 10, S("TestFile"), 0xABC, 0, S(out), S(out) + 9000);
    mem_set(in, 0, 9000);
    OK(OS_File, 255, S("TestFile"), S(in), 0);
    CHECK(r[4] == 9000 && same(in, out, 9000) && (r[2] >> 8 & 0xFFF) == 0xABC);
    OK(OS_File, 8, S("TestDir"));
    OK(OS_File, 8, S("TestDir"));               /* that is no error */
    OK(OS_File, 5, S("TestDir"));
    CHECK(r[0] == 2);
    OK(OS_File, 7, S("TestDir.A"), 0, 0, 0, 300);
    CHECK(CALL(OS_File, 6, S("TestDir")));      /* not empty */
    OK(0x0C, 10, S("TestDir"), S(t), 10, 0, 700, 0);
    CHECK(r[3] == 1 && r[4] == ~0u && ((u32 *)t)[2] == 300 && ((u32 *)t)[4] == 1 && text_is((char *)t + 20, "A"));
    OK(OS_File, 6, S("TestDir.A"));
    OK(OS_File, 6, S("TestDir"));
    OK(OS_File, 6, S("TestFile"));
    CHECK(r[0] == 1);
    OK(OS_File, 5, S("TestFile"));
    CHECK(!r[0]);
    /* two readers, but not a reader and a writer */
    OK(OS_File, 10, S("TestFile"), 0xFFF, 0, S(out), S(out) + 100);
    OK(OS_Find, 0x43, S("TestFile"));
    h = r[0];
    OK(OS_Find, 0x43, S("TestFile"));
    i = r[0];
    CHECK(CALL(OS_Find, 0xC3, S("TestFile")) && CALL(OS_File, 6, S("TestFile")));
    OK(OS_Find, 0, h);
    OK(OS_Find, 0, i);
    OK(OS_File, 6, S("TestFile"));
}
static void servers(void)
{
    static u8 t[100];
    static char name[24];
    u32 station, v[6];
    OK(NetFS);
    station = r[0];
    CHECK(station == 254 && !r[1]);
    OK(NetFS + 2, 0, S(name), 24);              /* ReadFSName */
    CHECK(str_len(name) == r[1] - S(name) && name[0]);
    OK(NetFS + 6);                              /* ReadFSTimeouts */
    mem_copy(v, r, 24);
    CHECK(v[0] && v[1] && v[4]);
    OK(NetFS + 7, 3, 4, 5, 6, 7, 8);
    OK(NetFS + 6);
    CHECK(r[0] == 3 && r[1] == 4 && r[4] == 7 && r[5] == 8);
    call(NetFS + 7, v[0], v[1], v[2], v[3], v[4], v[5], 0, 0);
    OK(NetFS + 8, 16, S(t), 0, 100);            /* DoFSOp: the time */
    CHECK(r[3] == 5);
    OK(NetFS + 11, S(t), S(t) + 8);             /* ConvertDate */
    CHECK(t[12] == 0x5C || t[12] == 0x5D);      /* 2026 to 2039 */
    OK(NetFS + 9, 0, S(t), 100, 5);             /* EnumerateFSList */
    CHECK(r[0] == ~0u && r[3] == 1 && t[0] == 254 && !t[1] && text_is((char *)t + 3, name));
    OK(NetFS + 3, S(name));                     /* SetFSName */
    OK(NetFS);
    CHECK(r[0] == 254);
    OK(NetFS + 10, 0, S(t), 100, 5);            /* EnumerateFS */
    CHECK(r[3] >= 1 && text_is((char *)t + 3, name));
    OK(NetFS + 1, 200, 0);
    CHECK(CALL(OS_File, 5, S("Net:x")));        /* not logged on there */
    OK(NetFS + 1, 254, 0);
    CHECK(CALL(NetFS + 12, 16, S(t), 0, 100, 200, 0));
    OK(NetFS + 12, 16, S(t), 0, 100, 254, 0);
    CHECK(r[3] == 5);
}
static void printers(void)
{
    static u8 t[24];
    u32 h, i;
    OK(NetPrint + 1, 235, 0);
    OK(NetPrint);
    CHECK(r[0] == 235 && !r[1]);
    OK(NetPrint + 3, S("SPOOL"));
    OK(NetPrint + 2, 0, S(t), 24);
    CHECK(text_is((char *)t, "SPOOL"));
    OK(NetPrint);                               /* it looks for one */
    CHECK(r[0] == 235);
    OK(OS_File, 10, S("NetPrint:"), 0xFFF, 0, S(out), S(out) + 3000);
    OK(NetPrint + 1, 235, 0);
    OK(OS_Find, 0x83, S("NetPrint:"));
    h = r[0];
    for (i = 0; i < 300; i++) if (CALL(OS_BPut, "Net\n"[i & 3], h)) break;
    CHECK(i == 300);
    OK(0x0C, 2, h, S("The end"), 7);
    OK(OS_Find, 0, h);
    CHECK(CALL(OS_Find, 0x43, S("NetPrint:")));
    CHECK(CALL(OS_Find, 0x83, S("NetPrint#200:")));
    OK(NetPrint + 4);
    CHECK(r[0] && r[4]);
}

int main(void)
{
    char *p;
    u32 v, i;
    CALL(OS_GetEnv);
    p = (char *)r[0];
    p = (char *)after(p);
    if ((u32)(*p - '0') >= 10) { waiting(); return 0; }
    OK(Econet_ReadStationNumber, 0, S(p));
    v = r[2];
    os(OS_Claim, ECONETV, S(on_econet), 0, 0);
    ports_and_text();
    packets(v);
    operations(v);
    files();
    servers();
    printers();
    os(OS_Release, ECONETV, S(on_econet), 0, 0);
    CHECK(seen[0x10] && seen[0x10] == seen[0x12] && seen[0x20] && seen[0x20] == seen[0x22]);
    CHECK(seen[0x40] && seen[0x40] == seen[0x42] && seen[0x50] && seen[0x50] == seen[0x52]);
    CHECK(seen[0x60] && seen[0x60] == seen[0x62] && seen[0xC0] && seen[0xC0] == seen[0xC2]);
    CHECK(seen[0xD0] && seen[0xD0] == seen[0xD2] && seen[0x11] && seen[0x21]);
    CHECK(send(0x80, STOP, v, "stop", 4) == TRANSMITTED);
    for (i = 0; i < bad && i < 20; i++) {
        say("Wrong at line ");
        number(lines[i]);
        new_line();
    }
    say("Network: ");
    number(good);
    say(" right, ");
    number(bad);
    say_line(" wrong");
    return 0;
}
