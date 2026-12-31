/* SPDX-License-Identifier: Apache-2.0
 * HfTest.c - the file calls on HostFS, the filing system in the extension ROM
 * of Arculator.  programs.py makes the files on the host and looks at what this
 * leaves there. */
#include "../../../rom/c/sys.h"

static u32 r[11], good, bad;
static u8 data[4000], back[4000];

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
/* The number of the error, or 0 */
static u32 call(u32 n, u32 r0, u32 r1, u32 r2, u32 r3, u32 r4, u32 r5)
{
    const oserror *e;
    r[0] = r0; r[1] = r1; r[2] = r2; r[3] = r3; r[4] = r4; r[5] = r5; r[6] = 0;
    e = swi(n, r);
    return e ? e->number & 0xFF : 0;
}
#define OK(...) CHECK(!call(__VA_ARGS__))
#define FAILS(n, ...) CHECK(call(__VA_ARGS__) == (n))
#define S(s) ((u32)(s))
static int same(const void *a, const char *b) { return !mem_cmp(a, b, str_len(b) + 1); }
static u32 open(u32 how, const char *name)
{
    return call(OS_Find, how, S(name), 0, 0, 0, 0) ? 0xEEEE : r[0];
}
#define CLOSE(h) OK(OS_Find, 0, h, 0, 0, 0, 0)
/* Is there such an object, of that type? */
static int is(const char *name, u32 type) { return !call(OS_File, 5, S(name), 0, 0, 0, 0) && r[0] == type; }

static void open_files(void)
{
    u32 h, i, v = 1;
    for (i = 0; i < sizeof data; i++) data[i] = v = v * 109 + 57;
    CHECK(open(0x40, "HostFS:Nothing") == 0);
    h = open(0x80, "HostFS:Made");
    CHECK(h && h <= 16);
    for (i = 0; i < 150; i++) call(OS_BPut, data[i], h, 0, 0, 0, 0);
    OK(OS_GBPB, 2, h, S(data + 150), 2850, 0, 0);
    CHECK(!r[3] && r[4] == 3000);
    OK(OS_Args, 2, h, 0, 0, 0, 0); CHECK(r[2] == 3000);
    OK(OS_GBPB, 3, h, S(back), 3000, 0, 0);
    CHECK(!r[3] && !mem_cmp(back, data, 3000));
    OK(OS_BGet, 0, h, 0, 0, 0, 0); CHECK(r[10] & CARRY);
    CLOSE(h);
    CHECK(is("HostFS:Made", 1) && r[4] == 3000 && r[2] >> 8 == 0xFFFFFD);
    /* read, change and make it longer and shorter */
    CHECK((h = open(0x40, "HostFS:$.Made")) != 0);
    OK(OS_GBPB, 3, h, S(back), 100, 2000, 0);
    CHECK(!mem_cmp(back, data + 2000, 100));
    CHECK(call(OS_BPut, 1, h, 0, 0, 0, 0));
    CLOSE(h);
    CHECK((h = open(0xC0, "HostFS:made")) != 0);
    OK(OS_Args, 1, h, 1000, 0, 0, 0);
    OK(OS_BPut, 0x55, h, 0, 0, 0, 0);
    OK(OS_Args, 1, h, 5000, 0, 0, 0);
    OK(OS_BPut, 0x66, h, 0, 0, 0, 0);
    OK(OS_Args, 2, h, 0, 0, 0, 0); CHECK(r[2] == 5001);
    CLOSE(h);
    CHECK(is("HostFS:Made", 1) && r[4] == 5001);
    CHECK((h = open(0xC0, "HostFS:Made")) != 0);
    OK(OS_GBPB, 3, h, S(back), 1, 1000, 0); CHECK(back[0] == 0x55);
    OK(OS_GBPB, 3, h, S(back), 2, 4999, 0); CHECK(!back[0] && back[1] == 0x66);
    OK(OS_Args, 3, h, 2000, 0, 0, 0);
    CLOSE(h);
    CHECK(is("HostFS:Made", 1) && r[4] == 2000);
    CHECK((h = open(0x80, "HostFS:Made")) != 0);        /* a new one in its place */
    CLOSE(h);
    CHECK(is("HostFS:Made", 1) && !r[4]);
    OK(OS_File, 6, S("HostFS:Made"), 0, 0, 0, 0); CHECK(r[0] == 1);
    CHECK(is("HostFS:Made", 0));
}

static void whole_files(void)
{
    OK(OS_File, 10, S("HostFS:Saved"), 0xABC, 0, S(data), S(data + 77));
    CHECK(is("HostFS:sav*", 1) && r[2] >> 8 == 0xFFFABC && r[4] == 77);
    OK(OS_File, 0, S("HostFS:Saved"), 0x9000, 0x9004, S(data), S(data + 50));
    OK(OS_File, 2, S("HostFS:Saved"), 0x1111, 0x2222, 0, 0);
    CHECK(is("HostFS:Saved", 1) && r[2] == 0x1111 && r[3] == 0x9004);
    OK(OS_File, 3, S("HostFS:Saved"), 0x3333, 0x2222, 0, 0);
    CHECK(is("HostFS:Saved", 1) && r[2] == 0x1111 && r[3] == 0x2222);
    OK(OS_File, 4, S("HostFS:Saved"), 0, 0, 0, 3);
    OK(OS_File, 18, S("HostFS:Saved"), 0xFFF, 0, 0, 0);
    CHECK(is("HostFS:Saved", 1) && r[2] >> 8 == 0xFFFFFF);
    mem_set(back, 0, 60);
    OK(OS_File, 255, S("HostFS:Saved"), S(back), 0, 0, 0);
    CHECK(!mem_cmp(back, data, 50) && !back[50]);
    FAILS(0xD6, OS_File, 255, S("HostFS:Nothing"), S(back), 0, 0, 0);
    FAILS(0xA8, OS_File, 255, S("HostFS:Sub"), S(back), 0, 0, 0);
}

static void names(void)
{
    static const char *const ways[] = { "HostFS:$.Sub.Inner", "HostFS::HostFS.$.Sub.Inner",
        "-HostFS-$.Sub.Inner", "hostfs:Sub.Deep.^.Inner", "HostFS:^.^.Sub.inner", "HostFS:@.S#b.I*",
        "HostFS:&.Sub.Inner", "HostFS:Su*.Inner" };
    u32 i;
    for (i = 0; i < sizeof ways / sizeof *ways; i++) CHECK(is(ways[i], 1) && r[4] == 15);
    CHECK(is("HostFS:$", 2));
    CHECK(is("HostFS:$.Sub", 2));
    CHECK(is("HostFS:Nope.Inner", 0));
    FAILS(0xD4, OS_File, 5, S("HostFS::Other.$.Sub"), 0, 0, 0, 0);
    /* the directory goes with the names */
    OK(OS_FSControl, 0, S("HostFS:Sub"), 0, 0, 0, 0);
    CHECK(is("Inner", 1) && is("@.Inner", 1) && is("^.Sub.Inner", 1) && is("$.Sub.Inner", 1));
    CHECK(is("Sub", 0));
    OK(OS_GBPB, 6, 0, S(back), 0, 0, 0);
    CHECK(!back[0] && back[1] == 3 && !mem_cmp(back + 2, "Sub", 3));
    FAILS(0xD6, OS_FSControl, 0, S("Nope"), 0, 0, 0, 0);
    FAILS(0xD6, OS_FSControl, 0, S("Inner"), 0, 0, 0, 0);
    CHECK(is("Inner", 1));
    OK(OS_FSControl, 1, S("Deep"), 0, 0, 0, 0);
    CHECK(is("%", 2) && is("%.^.Inner", 1));
    OK(OS_FSControl, 0, S("^"), 0, 0, 0, 0);
    CHECK(is("Sub.Inner", 1));
    OK(OS_GBPB, 5, 0, S(back), 0, 0, 0);
    CHECK(back[0] == 6 && !mem_cmp(back + 1, "HostFS", 6) && back[7] == 2);
    /* lists */
    OK(OS_GBPB, 9, S("HostFS:$.Sub"), S(back), 10, 0, 400);
    CHECK(r[3] == 2 && same(back, "Deep") && same(back + 5, "Inner"));
    r[0] = 10; r[1] = S("Sub"); r[2] = S(back); r[3] = 9; r[4] = 0; r[5] = 400; r[6] = S("I*");
    CHECK(!swi(OS_GBPB, r) && r[3] == 1 && same(back + 20, "Inner") && ((u32 *)back)[2] == 15);
    FAILS(0xD6, OS_GBPB, 9, S("HostFS:Nope"), S(back), 10, 0, 400);
}

static void changes(void)
{
    OK(OS_File, 8, S("HostFS:Tree"), 0, 0, 0, 0);
    OK(OS_File, 8, S("HostFS:Tree.Under"), 0, 0, 0, 0);
    CHECK(is("HostFS:Tree.Under", 2));
    OK(OS_File, 11, S("HostFS:Tree.Apple"), 0xFFD, 0, 0, 500);
    CHECK(is("HostFS:Tree.Apple", 1) && r[4] == 500);
    OK(OS_FSControl, 25, S("HostFS:Tree.Apple"), S("HostFS:Tree.Under.Pear"), 0, 0, 0);
    CHECK(is("HostFS:Tree.Apple", 0) && is("HostFS:Tree.Under.Pear", 1) && r[4] == 500);
    FAILS(0xB4, OS_File, 6, S("HostFS:Tree"), 0, 0, 0, 0);
    r[0] = 26; r[1] = S("HostFS:Tree"); r[2] = S("HostFS:Tree.Under.Tree"); r[3] = 1;
    CHECK(swi(OS_FSControl, r) != 0);           /* not into itself */
    r[0] = 26; r[1] = S("HostFS:Tree"); r[2] = S("HostFS:Twin"); r[3] = 1;
    CHECK(!swi(OS_FSControl, r) && is("HostFS:Twin.Under.Pear", 1) && r[4] == 500);
    r[0] = 27; r[1] = S("HostFS:Tree"); r[2] = 0; r[3] = 1;
    CHECK(!swi(OS_FSControl, r) && is("HostFS:Tree", 0));
}

void main(void)
{
    OK(OS_FSControl, 14, S("HostFS"), 0, 0, 0, 0);
    open_files();
    whole_files();
    names();
    changes();
    os(OS_Write0, (u32)"Files of the host: ", 0, 0, 0);
    number(good);
    os(OS_Write0, (u32)" right, ", 0, 0, 0);
    number(bad);
    os(OS_Write0, (u32)" wrong", 0, 0, 0);
    os(OS_NewLine, 0, 0, 0, 0);
}
