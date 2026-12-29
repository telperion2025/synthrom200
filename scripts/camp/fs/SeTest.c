/* SPDX-License-Identifier: Apache-2.0
 * SeTest.c - the serial port.  What is at its other end, and the &FE codes that
 * tell it what to do, are in ../../serial6551.c.  SENT in ../programs.py is what
 * must arrive there, but for those codes. */
#include "../../../rom/c/sys.h"

static u32 r[11], good, bad;

static void number(u32 n)
{
    char text[12];
    u32 v[11] = { n, (u32)text, 12 };
    swi(0xDC, v);                               /* OS_ConvertInteger4 */
    os(OS_Write0, (u32)text, 0, 0, 0);
}
static void check(int is, int line)
{
    if (is) { good++; return; }
    if (bad++ > 9) return;
    os(OS_Write0, (u32)"Wrong at line ", 0, 0, 0);
    number(line);
    os(OS_NewLine, 0, 0, 0, 0);
}
#define CHECK(x) check((x), __LINE__)
static u32 call(u32 n, u32 r0, u32 r1, u32 r2, u32 r3, u32 r4, u32 r5)
{
    const oserror *e;
    r[0] = r0; r[1] = r1; r[2] = r2; r[3] = r3; r[4] = r4; r[5] = r5; r[6] = 0;
    e = swi(n, r);
    return e ? e->number & 0xFFFFFF : 0;
}
#define OK(...) CHECK(!call(__VA_ARGS__))
#define FAILS(n, ...) CHECK(call(__VA_ARGS__) == (n))
#define S(s) ((u32)(s))
#define SET (r[10] & CARRY)
static u32 byte(u32 a, u32 b, u32 c) { OK(OS_Byte, a, b, c, 0, 0, 0); return r[1]; }
static u32 op(u32 n, u32 a, u32 b) { OK(0x57, n, a, b, 0, 0, 0); return r[1]; }
/* Not counted, as they are done until something comes */
static u32 room(void) { return call(OS_Byte, 128, 253, 255, 0, 0, 0) ? 0 : r[1] + 256 * r[2]; }
static u32 there(void) { return call(OS_Byte, 128, 254, 255, 0, 0, 0) ? 0 : r[1] + 256 * r[2]; }
static u32 now(void) { return os(OS_ReadMonotonicTime, 0, 0, 0, 0); }
static void pause(u32 cs) { u32 t = now(); while (now() - t < cs) ; }
static void idle(void)                          /* all has been sent */
{
    u32 t = now();
    while (room() != 191 && now() - t < 500) ;
    CHECK(room() == 191);
    pause(5);
}
static void tell(char letter, u32 n)
{
    u32 i, c;
    for (i = 0; i < 3; i++) {
        c = i == 0 ? 0xFE : i == 1 ? (u32)letter : n;
        while (call(0x57, 3, c, 0, 0, 0, 0) || SET) ;
    }
}
/* The next character, or ~0 after half a second */
static u32 get(void)
{
    u32 t = now();
    do {
        if (!call(0x57, 4, 0x1234, 0, 0, 0, 0) && !SET) return r[1];
    } while (now() - t < 50);
    return ~0u;
}
static void send(const char *s) { while (*s) if (!call(0x57, 3, *s, 0, 0, 0, 0) && !SET) s++; }

/* EventV: how often each came, and the last arguments of 7 and 2 */
extern u32 event[];
u32 seen[12], args[4];
__asm__("event: cmp r0, #8\n movcs pc, lr\n stmfd sp!, {r3, r4}\n"
        " ldr r3, =seen\n ldr r4, [r3, r0, lsl #2]\n add r4, r4, #1\n str r4, [r3, r0, lsl #2]\n"
        " ldr r3, =args\n teq r0, #7\n stmeqia r3, {r1, r2}\n teq r0, #2\n"
        " addeq r3, r3, #8\n stmeqia r3, {r1, r2}\n"
        " ldmfd sp!, {r3, r4}\n mov pc, lr\n .ltorg\n");

/* What the 6551 has been told -> how many breaks there were */
static u32 report(u32 control, u32 command, u32 latch)
{
    u32 low;
    tell('R', 0);
    CHECK(get() == control);
    CHECK((get() & ~12u) == command);           /* without RTS, which changes */
    low = get();
    low += get() << 8;
    CHECK(!latch || low == latch);
    return get();
}
static void settings(void)
{
    static const u8 formats[8] = { 0x1D, 0x0D, 0x19, 0x09, 0x04, 0x00, 0x18, 0x08 };
    static const char hello[] = "Hello";
    u32 i;
    /* what Arculator's battery-backed memory says: 1200, 8 bits, 2 stop bits */
    CHECK(op(5, ~0u, 0) == 4);
    CHECK(op(6, ~0u, 0) == 4);
    CHECK(op(1, ~0u, 0) == 4);
    CHECK(byte(242, 0, 255) == 9);
    CHECK(byte(203, 0, 255) == 9 && !r[2]);
    CHECK(byte(181, 0, 255) == 1);
    CHECK(byte(192, 0, 255) == 0x10);
    CHECK(!(op(0, 0, ~0u) & 0xFFFFF) && r[2] == r[1]);
    CHECK(op(4, 0x77, 0) == 0x77 && SET);
    CHECK(byte(2, 2, 0) == 0);
    CHECK(byte(192, 0, 255) == 0x90);
    tell('M', 1);
    send(hello);
    for (i = 0; hello[i]; i++) CHECK(get() == (u32)hello[i]);
    tell('M', 0);
    CHECK(report(0x98, 1, 0) == 0);
    CHECK(op(6, 7, 0) == 4);                    /* sends at 9600, receives at 1200 */
    CHECK(op(6, ~0u, 0) == 7 && op(5, ~0u, 0) == 4);
    CHECK(byte(242, 0, 255) == 12);
    report(0x8E, 1, 51);
    byte(7, 8, 0);
    byte(8, 8, 0);
    CHECK(byte(242, 0, 255) == 0);
    report(0x9F, 1, 0);
    CHECK(op(1, 0x18, 0) == 4);                 /* 8 bits, even */
    report(0x1F, 0x61, 0);
    CHECK(byte(192, 0, 255) == 0x98);
    for (i = 0; i < 8; i++) {
        byte(156, i << 2, 0xE3);
        CHECK(op(1, ~0u, 0) == formats[i]);
    }
    CHECK(byte(156, 4 << 2, 0xE3) == 0x9C);
    CHECK(op(1, ~0u, 0) == 4);
    FAILS(2, 0x57, 7, 0, 0, 0, 0, 0);
}
/* 400 characters, faster than they are read */
static void flood(u32 most)
{
    u32 i, c, wrong = 0;
    tell('F', 100);
    pause(50);
    i = there();
    CHECK(i >= 247 && i <= most);
    if (most > 248) CHECK(op(0, 0, ~0u) >> 17 & 1);
    for (i = 0; i < 400; i++) {
        c = get();
        if (c == ~0u) break;
        if (c != 64 + i % 64) wrong++;
    }
    CHECK(i == 400 && !wrong);
    CHECK(!(op(0, 0, ~0u) >> 17 & 1));
}
static void handshake(void)
{
    flood(248);                                 /* with RTS */
    CHECK((op(0, 1, ~1u) & 15) == 0 && (r[2] & 15) == 1);
    tell('X', 1);
    flood(251);                                 /* with XOFF */
    tell('X', 0);
    tell('H', 25);
    idle();
    CHECK(op(0, 0, ~0u) >> 16 & 1);
    send("abc");
    CHECK(room() == 188);
    pause(35);
    CHECK(room() == 191 && !(op(0, 0, ~0u) >> 16 & 1));
    CHECK(!there());                            /* they are not for the program */
    tell('N', 0);
    CHECK(get() == 0);
    op(0, 0, ~1u);

    tell('C', 25);
    idle();
    send("cts");
    CHECK(room() < 191);
    idle();
    tell('S', 25);
    idle();
    CHECK(op(0, 0, ~0u) >> 19 & 1);
    send("dsr");
    pause(2);
    CHECK(room() == 188);
    idle();
    CHECK(!(op(0, 0, ~0u) >> 19 & 1));
    tell('S', 25);
    idle();
    op(0, 4, ~4u);
    send("x");
    pause(2);
    CHECK(room() == 191);
    op(0, 0, ~4u);
    pause(25);
}
static void error(u32 is, u32 bits)
{
    seen[7] = 0;
    tell('E', is);
    tell('T', 'f');
    idle();
    CHECK(seen[7] == 1 && args[0] == bits && args[1] == 'f');
}
static void events(void)
{
    OK(OS_Claim, 0x10, S(event), 0, 0, 0, 0);
    byte(14, 7, 0);
    tell('D', 25);
    idle();
    CHECK(op(0, 0, ~0u) >> 18 & 1);
    CHECK(seen[7] == 1 && args[0] == 2);
    tell('T', 'q');
    idle();
    CHECK(seen[7] == 2 && args[0] == 2 && args[1] == 'q' && !there());
    op(0, 2, ~2u);
    tell('T', 'r');
    CHECK(get() == 'r' && seen[7] == 2);
    op(0, 0, ~2u);
    pause(25);
    error(2, 8);
    error(1, 32);
    CHECK(!there());
    error(4, 16);
    CHECK(get() == 'f');

    /* as from the keyboard */
    CHECK(byte(181, 0, 0) == 1);
    byte(14, 2, 0);
    byte(14, 6, 0);
    tell('T', 'k');
    idle();
    CHECK(seen[2] == 1 && args[2] == 1 && args[3] == 'k');
    tell('T', 27);
    idle();
    CHECK(seen[6] == 1);
    OK(OS_ReadEscapeState, 0, 0, 0, 0, 0, 0); CHECK(SET);
    byte(124, 0, 0);
    OK(OS_Byte, 153, 1, 27, 0, 0, 0); CHECK(!SET && seen[6] == 2);
    byte(124, 0, 0);
    byte(229, 1, 0);
    tell('T', 27);
    CHECK(get() == 'k');
    CHECK(get() == 27);
    byte(229, 0, 0);
    byte(13, 2, 0);
    byte(13, 6, 0);
    byte(13, 7, 0);
    OK(OS_Release, 0x10, S(event), 0, 0, 0, 0);
    OK(OS_SetVarVal, S("Key$1"), S("z"), 1, 0, 0, 0);
    CHECK(byte(2, 1, 0) == 0);
    CHECK(byte(177, 0, 255) == 1);
    tell('T', 0x81);
    tell('T', 'e');
    OK(OS_ReadC, 0, 0, 0, 0, 0, 0); CHECK(r[0] == 'z');
    OK(OS_ReadC, 0, 0, 0, 0, 0, 0); CHECK(r[0] == 'e');
    byte(181, 1, 0);
    tell('T', 0x81);
    OK(OS_ReadC, 0, 0, 0, 0, 0, 0); CHECK(r[0] == 0x81);
    CHECK(byte(2, 2, 0) == 1);
    CHECK(byte(177, 0, 255) == 0);
    byte(204, 1, 0);
    tell('T', 'n');
    CHECK(get() == ~0u);
    byte(204, 0, 0);
}
static void buffers(void)
{
    u32 n = 0, t;
    OK(OS_Byte, 138, 1, 'p', 0, 0, 0); CHECK(!SET && there() == 1);
    OK(OS_Byte, 152, 1, 0, 0, 0, 0); CHECK(!SET && r[2] == 'p');
    OK(OS_Byte, 145, 1, 0, 0, 0, 0); CHECK(!SET && r[2] == 'p');
    OK(OS_Byte, 145, 1, 0, 0, 0, 0); CHECK(SET);
    OK(OS_Byte, 153, 1, 'p', 0, 0, 0); CHECK(!SET && there() == 1);
    byte(21, 1, 0);
    CHECK(!there());
    OK(OS_Byte, 138, 2, 'o', 0, 0, 0); CHECK(!SET);
    idle();
    tell('C', 25);
    idle();
    send("zz");                                 /* the 6551 has the first one */
    CHECK(room() == 190);
    byte(21, 2, 0);
    CHECK(room() == 191);
    pause(25);
    tell('C', 25);
    idle();
    for (;;) {
        op(3, '0' + n % 10, 0);
        if (SET) break;
        n++;
    }
    CHECK(n == 192);
    idle();
    CHECK(byte(3, 3, 0) == 0);                  /* not to the screen */
    os(OS_Write0, S("[stream"), 0, 0, 0);
    CHECK(byte(3, 1, 0) == 3);
    os(OS_WriteC, ']', 0, 0, 0);
    os(OS_WriteC, 13, 0, 0, 0);
    byte(3, 0, 0);
    idle();
    t = now();
    op(2, 20, 0);
    CHECK(now() - t >= 20);
    CHECK(report(0x9F, 1, 0) == 1);
}
static u32 open(u32 how, const char *name)
{
    return call(OS_Find, how, S(name), 0, 0, 0, 0) ? 0xEEEE : r[0];
}
static void device(void)
{
    u32 h, i;
    byte(2, 0, 0);
    h = open(0x80, "serial:");
    i = open(0x40, "Serial:");
    CHECK(h && i && h <= 16 && i <= 16 && h != i);
    OK(OS_BPut, 'd', h, 0, 0, 0, 0);
    OK(OS_GBPB, 2, h, S("evice"), 5, 0, 0); CHECK(!r[3]);
    tell('T', 'i');
    tell('T', 0);
    OK(OS_BGet, 0, i, 0, 0, 0, 0); CHECK(r[0] == 'i' && !SET);
    OK(OS_BGet, 0, i, 0, 0, 0, 0); CHECK(r[0] == 0 && !SET);
    OK(OS_Args, 254, i, 0, 0, 0, 0); CHECK((r[2] & 0xFF) == 15);
    OK(OS_Find, 0, h, 0, 0, 0, 0);
    OK(OS_Find, 0, i, 0, 0, 0, 0);
    tell('T', 'j');
    idle();
    CHECK(!there());
    OK(OS_File, 10, S("serial:"), 0xFFF, 0, S("saved"), S("saved") + 5);
    OK(OS_File, 5, S("serial:"), 0, 0, 0, 0); CHECK(!r[0]);

    tell('C', 50);
    idle();
    CHECK(byte(5, 2, 0) == 1);
    for (i = 0; i < 1000; i++) if (call(0x5D, 'a' + i % 26, 0, 0, 0, 0, 0) || SET) break;
    CHECK(i == 1000);
    OK(OS_Byte, 128, 252, 255, 0, 0, 0); CHECK(r[1] + 256 * r[2] < 1023);
    CHECK(byte(5, 0, 0) == 2);                  /* waits for them all */
    h = open(0x80, "printer#serial:");
    OK(OS_GBPB, 2, h, S("[end]"), 5, 0, 0);
    OK(OS_Find, 0, h, 0, 0, 0, 0);
    byte(5, 1, 0);
    idle();
}
int main(void)
{
    settings();
    handshake();
    events();
    buffers();
    device();
    os(OS_NewLine, 0, 0, 0, 0);
    os(OS_Write0, (u32)"Serial: ", 0, 0, 0);
    number(good);
    os(OS_Write0, (u32)" right, ", 0, 0, 0);
    number(bad);
    os(OS_Write0, (u32)" wrong", 0, 0, 0);
    os(OS_NewLine, 0, 0, 0, 0);
    return 0;
}
