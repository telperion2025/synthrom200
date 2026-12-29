/* SPDX-License-Identifier: Apache-2.0
 * PoTest.c - the SWIs for expansion cards and their interrupts, with the cards
 * of cards.py: one with a loader in slot 0, a simple one in 1, one without a
 * loader in 2 and none in 3. */
#include "../../../rom/c/sys.h"

static u32 r[11], good, bad, lines[20];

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
    if (bad < 20) lines[bad] = line;
    bad++;
}
#define CHECK(x) check((x), __LINE__)
static u32 call(u32 n, u32 r0, u32 r1, u32 r2, u32 r3, u32 r4)
{
    const oserror *e;
    r[0] = r0; r[1] = r1; r[2] = r2; r[3] = r3; r[4] = r4; r[5] = r[6] = r[7] = r[8] = 0;
    e = swi(n, r);
    return e ? e->number & 0xFFFFFF : 0;
}
#define OK(...) CHECK(!call(__VA_ARGS__))
#define FAILS(n, ...) CHECK(call(__VA_ARGS__) == (n))
#define S(s) ((u32)(s))
enum { ReadID = 0x40280, ReadHeader, EnumerateChunks, ReadChunk, ReadBytes, WriteBytes,
       CallLoader, RawRead, RawWrite, HardwareAddress };
enum { CLAIM = 0x4B, RELEASE, RAM = 0x20000 - 0x800, END = 0x28000 - 0x800 };
#define BASE(slot) (0x033C0000 + 0x4000 * (slot))

static int same(const void *a, const void *b, u32 n) { return !mem_cmp(a, b, n); }
static u8 b[4096];

static void identities(void)
{
    static const u8 header[16] = { 0, 3, 0, 0x34, 0x12, 0x78, 0x56, 0 };
    u32 slot;
    OK(ReadID, 9, 9, 9, 0, 9); CHECK(!r[0] && r[1] == 9 && r[2] == 9 && !r[3] && r[4] == 9);
    OK(ReadID, 9, 0, 0, 1, 0); CHECK(r[0] == 0x40);
    OK(ReadID, 9, 0, 0, 2, 0); CHECK(!r[0]);
    OK(ReadID, 9, 0, 0, 3, 0); CHECK(r[0] & 2);
    FAILS(0x500, ReadID, 0, 0, 0, 4, 0);
    FAILS(0x500, ReadID, 0, 0, 0, 0x01800000, 0);
    FAILS(0x1E6, 0x4028A, 0, 0, 0, 0, 0);
    mem_set(b, 0xEE, 20);
    OK(ReadHeader, 0, 0, S(b), 0, 0);
    CHECK(same(b, header, 8) && !b[8] && !b[11] && b[12] == 1 && !b[13] && b[14] == 0x20 && b[15] == 0x18 && b[16] == 0xEE);
    mem_set(b, 0xEE, 20);
    OK(ReadHeader, 0, 0, S(b), 2, 0);
    CHECK(b[1] == 3 && b[3] == 0x35);
    FAILS(0x503, ReadHeader, 0, 0, S(b), 1, 0);
    FAILS(0x502, ReadHeader, 0, 0, S(b), 3, 0);
    for (slot = 0; slot < 4; slot++) {
        u32 want = BASE(slot) | (112 + 4 * slot);
        OK(HardwareAddress, 1, 2, 3, slot, 4);
        CHECK(r[3] == want && r[0] == 1 && r[1] == 2 && r[2] == 3);
        OK(HardwareAddress, 0, 0, 0, 0x03240000 + 0x4000 * slot, 0);
        CHECK(r[3] == want);
        OK(HardwareAddress, 0, 0, 0, 0x03000000 + 0x4000 * slot, 0);
        CHECK(r[3] == want);
        OK(HardwareAddress, 0, 0, 0, want, 0);
        CHECK(r[3] == want);
    }
}

/* What cards.py has put there: types, and then the texts */
static u32 types(u32 slot, u8 *to)
{
    u32 n = 0, next = 0;
    do {
        if (call(EnumerateChunks, next, 77, 88, slot, 99)) return ~0u;
        if (!r[0]) break;
        CHECK(r[0] == next + 1 && r[3] == slot);
        CHECK(r[2] == 0x81 ? r[4] != 99 : r[4] == 99);
        next = r[0];
        to[n++] = r[2];
    } while (n < 20);
    CHECK(r[1] == 77 && r[2] == 88 && r[4] == 99);
    return n;
}
static void chunks(void)
{
    u32 n, size;
    CHECK(types(0, b) == 5 && same(b, "\x80\xF1\x81\xF5\x83", 5));
    CHECK(types(2, b) == 2 && same(b, "\x81\xF5", 2));
    FAILS(0x503, EnumerateChunks, 0, 0, 0, 1, 0);
    FAILS(0x502, EnumerateChunks, 0, 0, 0, 3, 0);
    OK(EnumerateChunks, 2, 0, 0, 0, 0);
    CHECK(r[2] == 0x81 && same((char *)r[4], "CardMod", 8));
    size = r[1];
    OK(ReadChunk, 2, 0, S(b), 0, 0);
    CHECK(!((u32 *)b)[0] && size > 200 && size < 1000 && same(b + ((u32 *)b)[4], "CardMod", 8));
    OK(EnumerateChunks, 0, 0, 0, 2, 0);
    CHECK(r[2] == 0x81 && same((char *)r[4], "CardTwo", 8));
    OK(ReadChunk, 1, 0, S(b), 0, 0);
    CHECK(same(b, "Serial 7", 9));
    OK(ReadChunk, 1, 0, S(b), 2, 0);
    CHECK(same(b, "Test card without one", 22));
    OK(EnumerateChunks, 4, 0, 0, 0, 0);
    CHECK(r[2] == 0x83 && r[1] == 3000);        /* over two pages */
    b[3000] = 0xEE;
    OK(ReadChunk, 4, 0, S(b), 0, 0);
    for (n = 0; n < 3000 && b[n] == (u8)(n * 7 + (n >> 8)); n++) ;
    CHECK(n == 3000 && b[3000] == 0xEE);
    FAILS(0x507, ReadChunk, 5, 0, S(b), 0, 0);
    FAILS(0x507, ReadChunk, 2, 0, S(b), 2, 0);
    FAILS(0x503, ReadChunk, 0, 0, S(b), 1, 0);
}

static void loader(void)
{
    static u8 text[] = "in the RAM of the card";
    u32 calls;
    OK(CallLoader, 30, 12, 0, 0, 5);
    CHECK(r[0] == 42 && !r[2]);                 /* the first call was to read address 0 */
    calls = r[1];
    OK(CallLoader, 1, 2, 0, 0, 5);
    CHECK(r[0] == 3 && r[1] == calls + 1);
    OK(ReadBytes, 0, 8, S(b), 0, 0);
    CHECK(b[0] == 0x81 && r[0] == 0 && r[1] == 8 && r[2] == S(b));
    OK(ReadID, 0, 0, 0, 0, 0);                  /* page 0 again */
    CHECK(!r[0]);
    OK(WriteBytes, RAM + 2040, sizeof text, S(text), 0, 0);
    mem_set(b, 0xEE, 40);
    OK(ReadBytes, RAM + 2040, sizeof text, S(b), 0, 0);
    CHECK(same(b, text, sizeof text) && b[sizeof text] == 0xEE);
    FAILS(0x583, WriteBytes, 4, 1, S(b), 0, 0);
    FAILS(0x506, WriteBytes, END, 1, S(b), 0, 0);       /* a loader without a text */
    FAILS(0x584, ReadBytes, END - 1, 2, S(b), 0, 0);
    OK(ReadBytes, 0, 0, S(b), 0, 0);
    FAILS(0x505, ReadBytes, 0, 1, S(b), 2, 0);
    FAILS(0x505, WriteBytes, 0, 1, S(b), 1, 0);
    FAILS(0x505, CallLoader, 0, 1, 2, 3, 0);

    OK(ReadID, 0, 0, 0, 0, 0);
    mem_set(b, 0xEE, 20);
    OK(RawRead, 0, 13, S(b), 0, 0);
    CHECK(!b[0] && b[1] == 3 && b[3] == 0x34 && b[12] == 1 && b[13] == 0xEE);
    b[0] = 1;                                   /* the latch: what follows the first 2K */
    OK(RawWrite, 0xC00, 1, S(b), 0, 0);
    OK(RawRead, 0, 1, S(b), 0, 0);
    CHECK(b[0] == 0x81);
    OK(ReadID, 0, 0, 0, 0, 0);
    CHECK(!r[0]);
    OK(RawRead, 0xFFF, 1, S(b), 0, 0);
    FAILS(0x581, RawRead, 0xFFF, 2, S(b), 0, 0);
    FAILS(0x581, RawWrite, 0x1000, 1, S(b), 0, 0);
}

/* ---- interrupts ---- */

static void ask(u32 slot, u32 ms)               /* and wait until after it */
{
    u8 v = ms;
    u32 from = os(OS_ReadMonotonicTime, 0, 0, 0, 0);
    OK(RawWrite, 0x800, 1, S(&v), slot, 0);
    while (os(OS_ReadMonotonicTime, 0, 0, 0, 0) - from < ms / 10 + 3) ;
}
u32 seen[4];
extern u32 mine[];
__asm__("mine: ldr r0, =seen\n ldr r1, [r0]\n add r1, r1, #1\n stmia r0, {r1, r3, r12}\n"
        " ldr r0, =0x033C2000\n mov r1, #0\n strb r1, [r0]\n mov pc, lr\n .ltorg\n");
u32 ioc_mask(int set);                          /* bit 5 of the mask B of the IOC */
__asm__("ioc_mask: mov r3, lr\n mov r2, r0\n swi 0x16\n mov r1, #0x03200000\n ldrb r0, [r1, #0x28]\n"
        " cmp r2, #0\n orrne r0, r0, #0x20\n strneb r0, [r1, #0x28]\n teqp pc, #0\n mov r0, r0\n"
        " mov pc, r3\n");
static u32 *module(const char *name)
{
    OK(OS_Module, 18, S(name), 0, 0, 0);
    return (u32 *)r[3];
}
static void interrupts(void)
{
    u32 *m = module("CardMod"), *two = module("CardTwo"), count = m[13], other = two[13], p, i;
    CHECK(m[12] == BASE(0) && two[12] == BASE(2) && m[1]);
    CHECK(ioc_mask(0) & 0x20);
    for (i = 1; i <= 3; i++) {
        ask(0, 20);
        CHECK(m[13] == count + i);
    }
    CHECK(two[13] == other);
    CHECK(m[14] == 0x03200000 && (m[15] & 0x08000003) == 0x08000003);
    ask(2, 20);
    CHECK(m[13] == count + 3 && two[13] == other + 1);

    count = m[13];                              /* the latest claimant comes first */
    OK(CLAIM, 13, S(mine), 1234, BASE(0) + 0x2000, 1);
    OK(CLAIM, 13, S(mine), 1234, BASE(0) + 0x2000, 1);  /* it is there only once */
    ask(0, 20);
    CHECK(seen[0] == 1 && seen[1] == 0x03200000 && seen[2] == 1234 && m[13] == count);
    ask(2, 20);
    CHECK(seen[0] == 1 && two[13] == other + 2);
    FAILS(0x1A1, RELEASE, 13, S(mine), 1234, BASE(0) + 0x2000, 2);
    OK(RELEASE, 13, S(mine), 1234, BASE(0) + 0x2000, 1);
    FAILS(0x1A1, RELEASE, 13, S(mine), 1234, BASE(0) + 0x2000, 1);
    ask(0, 20);
    CHECK(seen[0] == 1 && m[13] == count + 1);
    OK(CLAIM, 8, S(mine), 1, BASE(0) + 0x2000, 1);
    OK(RELEASE, 8, S(mine), 1, BASE(0) + 0x2000, 1);

    OK(OS_Module, 18, S("CardMod"), 0, 0, 0);   /* nobody wants it: masked */
    p = S(m) + m[16];
    for (i = 0x01800000; i < 0x02000000 && call(RELEASE, 13, p, i, BASE(0) + 0x2000, 1); i += 4) ;
    CHECK(i < 0x02000000);
    CHECK(ioc_mask(0) & 0x20);
    count = m[13];
    ask(0, 20);
    CHECK(m[13] == count && !(ioc_mask(0) & 0x20));
    OK(CLAIM, 13, p, i, BASE(0) + 0x2000, 1);
    ioc_mask(1);
    ask(0, 20);
    CHECK(m[13] >= count + 1 && ioc_mask(0) & 0x20);
}

static void modules(void)
{
    u32 *m;
    OK(OS_Module, 19, 0, 0, 0, 0);
    CHECK(r[0] == 19 && r[1] == 1 && !r[2] && r[4] == 1 && r[5] == 2 && same((char *)r[3], "CardMod", 8));
    FAILS(0x107, OS_Module, 19, 1, 0, 0, 0);
    OK(OS_Module, 20, 0, 2, 0, 0);
    CHECK(r[1] == 1 && r[5] == 0 && r[6] == 0x12300 && same((char *)r[3], "CardTwo", 8));
    FAILS(0x107, OS_Module, 19, 0, 3, 0, 0);
    FAILS(0x107, OS_Module, 19, 0, 4, 0, 0);
    OK(OS_Module, 17, S("with words\r"), 0, 2, 0);
    CHECK(r[1] && r[2] == 0 && r[3] == 2);
    m = module("CardTwo");
    CHECK(same(m + 17, "with words", 11) && m[12] == BASE(2));
    FAILS(0x507, OS_Module, 17, S(""), 1, 2, 0);
    FAILS(0x507, OS_Module, 17, S(""), 9, 2, 0);
    FAILS(0x502, OS_Module, 17, S(""), 0, 3, 0);
    OK(OS_Module, 3, S("CardTwo"), S("again"), 0, 0);
    m = module("CardTwo");
    CHECK(same(m + 17, "again", 6) && m[12] == BASE(2));
}

int main(void)
{
    u32 i;
    identities();
    chunks();
    loader();
    interrupts();
    modules();
    for (i = 0; i < bad && i < 20; i++) {
        os(OS_Write0, (u32)"Wrong at line ", 0, 0, 0);
        number(lines[i]);
        os(OS_NewLine, 0, 0, 0, 0);
    }
    os(OS_Write0, (u32)"Cards: ", 0, 0, 0);
    number(good);
    os(OS_Write0, (u32)" right, ", 0, 0, 0);
    number(bad);
    os(OS_Write0, (u32)" wrong", 0, 0, 0);
    os(OS_NewLine, 0, 0, 0, 0);
    return 0;
}
