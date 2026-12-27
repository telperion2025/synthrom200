/* SPDX-License-Identifier: Apache-2.0
 * FsTest.c - the file calls on the filing system of the module MemFS. */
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
    return e ? e->number & 0xFFFFFF : 0;
}
#define OK(...) CHECK(!call(__VA_ARGS__))
#define FAILS(n, ...) CHECK(call(__VA_ARGS__) == (n))
#define S(s) ((u32)(s))
static int same(const void *a, const char *b) { return !mem_cmp(a, b, str_len(b)); }
static u32 open(u32 how, const char *name)
{
    return call(OS_Find, how, S(name), 0, 0, 0, 0) ? 0xEEEE : r[0];
}
#define CLOSE(h) OK(OS_Find, 0, h, 0, 0, 0, 0)
static void fill(u8 *p, u32 n, u32 seed)
{
    while (n--) *p++ = seed = seed * 109 + 57;
}

/* All that can be done with an open file; name says which kind */
static void file(const char *name)
{
    u32 h, i;
    h = open(0x80, name);
    CHECK(h && h <= 16);
    OK(OS_Args, 254, h, 0, 0, 0, 0);
    CHECK((r[2] & 0xFF) == 77 && r[0] >> 6 & 1 && r[0] >> 7 & 1 && !(r[0] >> 11 & 1));
    OK(OS_FSControl, 21, h, 0, 0, 0, 0);
    CHECK(r[1] >= 0x1000 && r[1] < 0x1010 && (r[2] & 0xFFFF) == (77 | 9 << 8));
    /* bytes, and then a block that begins and ends inside a buffer */
    fill(data, sizeof data, 1);
    for (i = 0; i < 150; i++) {
        call(OS_BPut, data[i], h, 0, 0, 0, 0);
        if (r[0] != data[i] || r[1] != h) bad++;
    }
    OK(OS_GBPB, 2, h, S(data + 150), 1000, 0, 0);
    CHECK(r[2] == S(data + 1150) && !r[3] && r[4] == 1150 && !(r[10] & CARRY));
    OK(OS_Args, 0, h, 0, 0, 0, 0); CHECK(r[2] == 1150);
    OK(OS_Args, 2, h, 0, 0, 0, 0); CHECK(r[2] == 1150);
    OK(OS_Args, 4, h, 0, 0, 0, 0); CHECK(r[2] >= 1150);
    OK(OS_Args, 5, h, 0, 0, 0, 0); CHECK(r[2]);
    /* back again, all and in parts */
    OK(OS_GBPB, 3, h, S(back), 1150, 0, 0);
    CHECK(!r[3] && r[4] == 1150 && !mem_cmp(back, data, 1150));
    OK(OS_GBPB, 3, h, S(back), 300, 1000, 0);
    CHECK(r[3] == 150 && r[2] == S(back + 150) && r[4] == 1150 && r[10] & CARRY);
    CHECK(!mem_cmp(back, data + 1000, 150));
    OK(OS_GBPB, 3, h, S(back), 10, 5000, 0);
    CHECK(r[3] == 10 && r[10] & CARRY);
    /* the end of the file, twice */
    OK(OS_BGet, 0, h, 0, 0, 0, 0); CHECK(r[10] & CARRY);
    FAILS(0xDF, OS_BGet, 0, h, 0, 0, 0, 0);
    OK(OS_Args, 1, h, 1149, 0, 0, 0);
    OK(OS_Args, 5, h, 0, 0, 0, 0); CHECK(!r[2]);
    OK(OS_BGet, 0, h, 0, 0, 0, 0); CHECK(r[0] == data[1149] && !(r[10] & CARRY));
    /* a byte in the middle, and one after some zeros */
    OK(OS_Args, 1, h, 200, 0, 0, 0);
    OK(OS_BPut, 'x', h, 0, 0, 0, 0);
    OK(OS_BGet, 0, h, 0, 0, 0, 0); CHECK(r[0] == data[201]);
    OK(OS_Args, 1, h, 2000, 0, 0, 0);
    OK(OS_Args, 2, h, 0, 0, 0, 0); CHECK(r[2] == 2000);
    OK(OS_BPut, 'y', h, 0, 0, 0, 0);
    OK(OS_Args, 6, h, 3000, 0, 0, 0); CHECK(r[2] >= 3000);
    OK(OS_Args, 2, h, 0, 0, 0, 0); CHECK(r[2] == 2001);
    /* shorter, and longer again: only zeros there */
    OK(OS_Args, 3, h, 1900, 0, 0, 0);
    OK(OS_Args, 0, h, 0, 0, 0, 0); CHECK(r[2] == 1900);
    OK(OS_Args, 3, h, 2100, 0, 0, 0);
    OK(OS_GBPB, 1, h, S("end"), 3, 2200, 0); CHECK(r[4] == 2203);
    OK(OS_Args, 255, h, 0, 0, 0, 0);
    OK(OS_Args, 255, 0, 0, 0, 0, 0);
    CLOSE(h);
    FAILS(0xDE, OS_BGet, 0, h, 0, 0, 0, 0);
    data[200] = 'x';
    mem_set(data + 1150, 0, 1050);
    mem_copy(data + 2200, "end", 3);
    OK(OS_File, 5, S(name), 0, 0, 0, 0);
    CHECK(r[0] == 1 && r[4] == 2203 && r[5] == 3 && r[2] >> 8 == 0xFFFFFD && r[3] != 1);
    OK(OS_File, 255, S(name), S(back), 0, 0, 0);
    CHECK(r[0] == 1 && r[4] == 2203 && !mem_cmp(back, data, 2203));
    /* for reading only */
    h = open(0x40, name);
    FAILS(0xC1, OS_BPut, 1, h, 0, 0, 0, 0);
    FAILS(0xC1, OS_Args, 3, h, 1, 0, 0, 0);
    FAILS(0xB7, OS_Args, 1, h, 9999, 0, 0, 0);
    for (i = 0; i < 2203; i++) {
        call(OS_BGet, 0, h, 0, 0, 0, 0);
        if (r[0] != data[i] || r[10] & CARRY) break;
    }
    CHECK(i == 2203);
    CLOSE(h);
    /* for both, without a change */
    OK(OS_File, 1, S(name), 0xFFFFFD00, 5, 0, 3);
    h = open(0xC0, name);
    OK(OS_BGet, 0, h, 0, 0, 0, 0); CHECK(r[0] == data[0]);
    CLOSE(h);
    OK(OS_File, 5, S(name), 0, 0, 0, 0); CHECK(r[3] == 5);
}
static void whole_files(void)
{
    u32 h;
    OK(OS_File, 10, S("Mem:Saved"), 0xABC, 0, S(data), S(data + 77));
    OK(OS_File, 17, S("Mem:sav*"), 0, 0, 0, 0);
    CHECK(r[0] == 1 && r[2] >> 8 == 0xFFFABC && r[4] == 77);
    OK(OS_File, 0, S("Mem:Saved"), 0x9000, 0x9004, S(data), S(data + 50));
    mem_set(back, 0, 100);
    FAILS(0xA8, OS_File, 255, S("Mem:$"), S(back), 0, 0, 0);
    OK(OS_File, 255, S("Mem:Saved"), S(back), 0, 0, 0);
    CHECK(r[2] == 0x9000 && r[3] == 0x9004 && r[4] == 50 && !mem_cmp(back, data, 50) && !back[50]);
    OK(OS_File, 2, S("Mem:Saved"), 0x1111, 0x2222, 0, 0);
    OK(OS_File, 3, S("Mem:Saved"), 0x1111, 0x2222, 0, 0);
    OK(OS_File, 4, S("Mem:Saved"), 0, 0, 0, 0x33);
    OK(OS_File, 5, S("Mem:Saved"), 0, 0, 0, 0);
    CHECK(r[2] == 0x1111 && r[3] == 0x2222 && r[5] == 0x33);
    OK(OS_File, 18, S("Mem:Saved"), 0xFFF, 0, 0, 0);
    OK(OS_File, 5, S("Mem:Saved"), 0, 0, 0, 0); CHECK(r[2] >> 8 == 0xFFFFFF);
    OK(OS_File, 9, S("Mem:Saved"), 0, 0, 0, 0);
    OK(OS_File, 4, S("Mem:Saved"), 0, 0, 0, 8 | 3);
    FAILS(0xC3, OS_File, 6, S("Mem:Saved"), 0, 0, 0, 0);
    FAILS(0xC3, OS_File, 0, S("Mem:Saved"), 0, 0, S(data), S(data + 9));
    FAILS(0xC3, OS_Find, 0xC0, S("Mem:Saved"), 0, 0, 0, 0);
    OK(OS_File, 4, S("Mem:Saved"), 0, 0, 0, 0);
    FAILS(0xBD, OS_File, 255, S("Mem:Saved"), S(back), 0, 0, 0);
    FAILS(0xBD, OS_Find, 0x40, S("Mem:Saved"), 0, 0, 0, 0);
    OK(OS_File, 6, S("Mem:Saved"), 0, 0, 0, 0); CHECK(r[0] == 1 && r[4] == 50);
    OK(OS_File, 6, S("Mem:Saved"), 0, 0, 0, 0); CHECK(!r[0]);
    OK(OS_File, 5, S("Mem:Saved"), 0, 0, 0, 0); CHECK(!r[0]);
    FAILS(0xD6, OS_File, 255, S("Mem:Saved"), S(back), 0, 0, 0);
    CHECK(open(0x40, "Mem:Saved") == 0);
    FAILS(0xD6, OS_Find, 0x48, S("Mem:Saved"), 0, 0, 0, 0);
    OK(OS_File, 11, S("Mem:Empty"), 0xFFD, 0, 0, 500);
    OK(OS_File, 5, S("Mem:Empty"), 0, 0, 0, 0); CHECK(r[0] == 1 && r[4] == 500);
    FAILS(0xCC, OS_File, 0, S("Mem:Wild*"), 0, 0, S(data), S(data));
    FAILS(0xCC, OS_File, 5, S("Mem:A..B"), 0, 0, 0, 0);
    FAILS(0xCC, OS_File, 5, S("Mem:"), 0, 0, 0, 0);
    /* special fields, both ways to write one */
    h = open(0x40, "Mem#Field one:Empty");
    CHECK(h == 0xEEEE || !h);
    if (h && h != 0xEEEE) CLOSE(h);
    h = open(0x40, "-Mem#Field-Empty"); CHECK(h && h != 0xEEEE);
    if (h && h != 0xEEEE) CLOSE(h);
    /* the disc is still there */
    OK(OS_File, 5, S("FsTest"), 0, 0, 0, 0); CHECK(r[0] == 1);
    OK(OS_File, 5, S("adfs:FsTest"), 0, 0, 0, 0); CHECK(r[0] == 1);
}
static void directories(void)
{
    static const char *const names[] = { "Zebra", "apple", "Middle", "TwelveLetter" };
    u32 i, h;
    OK(OS_File, 8, S("Mem:Tree"), 0, 0, 0, 0);
    OK(OS_File, 8, S("Mem:Tree.Under"), 0, 0, 0, 0);
    OK(OS_FSControl, 14, S("Mem"), 0, 0, 0, 0);
    OK(OS_Args, 0, 0, 0, 0, 0, 0); CHECK(r[0] == 77);
    OK(OS_FSControl, 0, S("Tree"), 0, 0, 0, 0);
    for (i = 0; i < 4; i++) OK(OS_File, 11, S(names[i]), 0xFFF, 0, 0, i);
    OK(OS_GBPB, 9, S("@"), S(back), 9, 0, 400);
    CHECK(r[3] == 5 && r[4] == ~0u && r[10] & CARRY);
    CHECK(!mem_cmp(back, "Under\0Zebra\0apple\0Middle\0TwelveLetter", 38));
    r[0] = 9; r[1] = S(""); r[2] = S(back); r[3] = 9; r[4] = 0; r[5] = 400; r[6] = S("*e*e*");
    CHECK(!swi(OS_GBPB, r) && r[3] == 1 && same(back, "TwelveLetter"));
    r[0] = 10; r[1] = S("Mem:$.Tree"); r[2] = S(back); r[3] = 9; r[4] = 0; r[5] = 400; r[6] = S("#ppl#");
    CHECK(!swi(OS_GBPB, r) && r[3] == 1 && same(back + 20, "apple") && ((u32 *)back)[2] == 1);
    FAILS(0x1E4, OS_GBPB, 10, S("@"), S(back), 1, 4, 32);
    OK(OS_GBPB, 11, S("@"), S(back), 2, 1, 400);
    CHECK(r[3] == 2 && r[4] == 3 && same(back + 29, "Zebra") && same(back + 36 + 29, "apple"));
    OK(OS_GBPB, 8, 0, S(back), 2, 0, 0);
    CHECK(!r[3] && r[4] == 2 && same(back, "\5Under\5Zebra"));
    OK(OS_GBPB, 5, 0, S(back), 0, 0, 0); CHECK(!mem_cmp(back, "\7MemDisc\0", 9));
    OK(OS_GBPB, 6, 0, S(back), 0, 0, 0); CHECK(!mem_cmp(back, "\0\4Tree\0", 7));
    OK(OS_GBPB, 7, 0, S(back), 0, 0, 0); CHECK(!mem_cmp(back, "\0\1$\0", 4));
    FAILS(0xB4, OS_File, 6, S("Mem:$.Tree"), 0, 0, 0, 0);
    /* another filing system for a while, and back */
    OK(OS_FSControl, 11, S("adfs:FsTest"), 0, 0, 0, 0); CHECK(r[2] == 77);
    OK(OS_File, 5, S("FsTest"), 0, 0, 0, 0); CHECK(r[0] == 1);
    OK(OS_FSControl, 19, 0, 0, 0, 0, 0);
    OK(OS_File, 5, S("Zebra"), 0, 0, 0, 0); CHECK(r[0] == 1);
    OK(OS_File, 5, S("adfs:FsTest"), 0, 0, 0, 0); CHECK(r[0] == 1);
    FAILS(0xF8, OS_File, 5, S("nofs:FsTest"), 0, 0, 0, 0);
    /* which one it is; its commands */
    OK(OS_FSControl, 20, 0, 0, 0, 0, 0); CHECK(r[1] > 0x01800000 && r[1] < 0x02000000);
    OK(OS_FSControl, 13, S("mem"), 0, 0, 0, 0); CHECK(r[1] == 77 && r[2]);
    /* copy: with names in no order, one file and all */
    OK(OS_FSControl, 26, S("adfs:FsTest"), S("Copied"), 0, 0, 0);
    OK(OS_File, 5, S("adfs:FsTest"), 0, 0, 0, 0); i = r[4];
    OK(OS_File, 5, S("Copied"), 0, 0, 0, 0); CHECK(r[4] == i);
    OK(OS_FSControl, 26, S("$.Tree"), S("$.Twin"), 1, 0, 0);
    OK(OS_FSControl, 28, S("$.Twin.*"), 0, 1, 0, 0); CHECK(r[3] == 5 && r[2] == i + 6);
    FAILS(0x1C1, OS_FSControl, 26, S("$.Tree"), S("$.Tree.In"), 1, 0, 0);
    FAILS(0x1C1, OS_FSControl, 26, S("Copied"), S("mem:copied"), 2, 0, 0);
    OK(OS_FSControl, 27, S("$.Twin"), 0, 1, 0, 0);
    OK(OS_File, 5, S("$.Twin"), 0, 0, 0, 0); CHECK(!r[0]);
    OK(OS_FSControl, 25, S("Copied"), S("$.Moved"), 0, 0, 0);
    OK(OS_File, 5, S("$.Moved"), 0, 0, 0, 0); CHECK(r[4] == i);
    FAILS(0xB0, OS_FSControl, 25, S("$.Moved"), S("adfs:Moved"), 0, 0, 0);
    FAILS(0xC4, OS_FSControl, 25, S("$.Moved"), S("Zebra"), 0, 0, 0);
    /* several files open at once, and all closed */
    h = open(0x40, "Zebra"); i = open(0x40, "adfs:FsTest"); CHECK(h && i && h != i);
    OK(OS_Find, 0, 0, 0, 0, 0, 0);
    FAILS(0xDE, OS_BGet, 0, h, 0, 0, 0, 0); FAILS(0xDE, OS_BGet, 0, i, 0, 0, 0, 0);
    OK(OS_FSControl, 14, S("adfs"), 0, 0, 0, 0);
    OK(OS_Args, 0, 0, 0, 0, 0, 0); CHECK(r[0] == 8);
    OK(OS_File, 5, S("Mem:Zebra"), 0, 0, 0, 0); CHECK(r[0] == 1);
}
int main(void)
{
    file("Mem:Block");
    file("Mem:Unit");
    file("Mem:Gets");
    whole_files();
    directories();
    os(OS_Write0, (u32)"Files of modules: ", 0, 0, 0);
    number(good);
    os(OS_Write0, (u32)" right, ", 0, 0, 0);
    number(bad);
    os(OS_Write0, (u32)" wrong", 0, 0, 0);
    os(OS_NewLine, 0, 0, 0, 0);
    return 0;
}
