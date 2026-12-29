/* SPDX-License-Identifier: Apache-2.0
 * DiscTest.c - the SWIs of ADFS, FileCore and RamFS.  Drive 0 has a disc in E
 * format, 1 one of 640K, 2 one of 800K with an old map, 4 a hard disc with
 * damaged sectors, 5 one without, and there is a RAM disc.
 */
#include "../../../rom/c/sys.h"

typedef struct { u8 log, sectors, heads, density, bits[8]; u32 root, size; u8 id[2]; char name[10]; u8 rest[32]; } record;

static u32 r[11], good, bad;
static u8 a[0x2000], b[0x2000];
static int wrong[12];
static void check(int is, int line)
{
    if (is) good++;
    else if (bad++ < 12) wrong[bad - 1] = line;
}
#define CHECK(x) check((x), __LINE__)
enum { ADFS = 0x40240, FILECORE = 0x40540, RAMFS = 0x40780 };
enum { DISCOP, HDC, DRIVES, FREESPACE, RETRIES, DESCRIBE, STRUCTURE = 4 };
#define DRIVE(d) ((u32)(d) << 29)
#define S(s) ((u32)(s))

static u32 call(u32 n, u32 r0, u32 r1, u32 r2, u32 r3, u32 r4)
{
    const oserror *e;
    r[0] = r0; r[1] = r1; r[2] = r2; r[3] = r3; r[4] = r4; r[8] = 0;
    e = swi(n, r);
    return e ? e->number : 0;
}
/* DiscOp, and are r1 to r4 right after it? */
static int op(u32 op, u32 at, void *p, u32 n)
{
    return !call(ADFS + DISCOP, 0, op, at, S(p), n) && r[1] == op && !r[4]
        && r[2] == at + n && r[3] == (op & 15 ? S(p) + n : S(p));
}
static void print(const char *s) { os(OS_Write0, S(s), 0, 0, 0); }
static void number(u32 n)
{
    char text[12];
    u32 v[11] = { n, S(text), 12 };
    swi(0xDC, v);
    print(text);
}
static void fill(u8 *p, u32 n, u32 seed)
{
    u32 i;
    for (i = 0; i < n; i++) p[i] = seed + i + (i >> 8) * 3;
}

/* Reading, writing and verifying n bytes at an address that nothing uses */
static void data(u32 at, u32 n)
{
    u32 k;
    for (k = 0; k < 2; k++) {
        fill(a, n, at >> 8 ^ k);
        CHECK(op(2, at, a, n));
        mem_set(b, 0xAA, sizeof b);
        CHECK(op(1, at, b, n));
        CHECK(!mem_cmp(a, b, n) && b[n] == 0xAA);
        CHECK(op(0, at, 0, n));
    }
    /* A part of the last sector: the rest of it stays. */
    mem_set(b, 0x55, 700);
    CHECK(op(2, at, b, 700));
    mem_copy(a, b, 700);
    mem_set(b, 0xAA, sizeof b);
    CHECK(op(1, at, b, n));
    CHECK(!mem_cmp(a, b, n));
    mem_set(b, 0xAA, sizeof b);
    CHECK(op(1, at + 1024, b + 1, 100) && b[0] == 0xAA && !mem_cmp(b + 1, a + 1024, 100) && b[101] == 0xAA);
}
static void end(u32 drive, u32 size, u32 swi, u32 error)
{
    u32 at = DRIVE(drive) + size - 0x800;
    CHECK(call(swi, 0, 1, at, S(b), 0x1000) == error && r[2] == at + 0x800 && r[3] == S(b) + 0x800 && r[4] == 0x800);
    CHECK(call(swi, 0, 0, at, 0, 0x1000) == error && r[2] == at + 0x800 && r[4] == 0x800);
}
static void scatter(u32 at)
{
    u32 list[8] = { S(b), 256, S(b) + 0x800, 512, S(b) + 0x1000, 1000, 0, 0 };
    CHECK(op(1, at, a, 1024));
    mem_set(b, 0, sizeof b);
    CHECK(!call(ADFS + DISCOP, 0, 0x21, at, S(list), 1024) && !r[4] && r[2] == at + 1024 && r[3] == S(list + 4));
    CHECK(!mem_cmp(b, a, 256) && !mem_cmp(b + 0x800, a + 256, 512) && !mem_cmp(b + 0x1000, a + 768, 256));
    CHECK(list[4] == S(b) + 0x1100 && list[5] == 744 && !list[3] && !b[0x1100] && !b[256]);
    CHECK(!call(ADFS + DISCOP, 0, 0x21, at + 1024, r[3], 744) && list[5] == 0 && r[3] == S(list + 6));
    CHECK(op(1, at + 1024, a, 744) && !mem_cmp(b + 0x1100, a, 744));
}

static int same(const char *s, const char *t) { return !mem_cmp(s, t, str_len(t)); }
static void describe(u32 swi, const char *name, u32 shape, u32 root, u32 size, const char *disc)
{
    record d;
    mem_set(&d, 0xFF, sizeof d);
    CHECK(!call(swi, S(name), S(&d), 0, 0, 0));
    CHECK((*(u32 *)&d ^ shape) << 8 == 0 || *(u32 *)&d == shape);
    CHECK(d.root == root && d.size == size);
    CHECK(same(d.name, disc) && !d.rest[31]);
}
static void about(void)
{
    CHECK(!call(ADFS + DRIVES, 9, 9, 9, 0, 0) && r[0] == 0 && r[1] == 3 && r[2] == 2);
    CHECK(!call(FILECORE + DRIVES, 9, 9, 9, 0, 0) && r[0] == 0 && r[1] == 3 && r[2] == 2);
    CHECK(!call(RAMFS + DRIVES, 9, 9, 9, 0, 0) && r[0] == 0 && r[1] == 1 && r[2] == 0);
    describe(ADFS + DESCRIBE, "0", 0x0202050A, 0x203, 0xC8000, "LowLevel");
    describe(ADFS + DESCRIBE, ":Other", 0x02011008, 0x200, 0xA0000, "Other");
    describe(FILECORE + DESCRIBE, "2", 0x0202050A, 0x400, 0xC8000, "Big");
    describe(ADFS + DESCRIBE, "adfs::4", 0x00042008, 0x400, 40 * 0x8000, "Damaged");
    describe(ADFS + DESCRIBE, "Second", 0x00042008, 0x400, 60 * 0x8000, "Second");
    describe(RAMFS + DESCRIBE, "0", 0x00011008, 0x400, 0x10000, "RamDisc0");
    CHECK(call(ADFS + DESCRIBE, S("6"), S(b), 0, 0, 0) == 0x108D4);
    CHECK(call(RAMFS + DESCRIBE, S("1"), S(b), 0, 0, 0) == 0x108D4);
    /* What the test knows from the discs themselves */
    static const char *const names[] = { "0", ":1", "2", "4", "5" };
    u32 i;
    print("Free:");
    for (i = 0; i < 5; i++) {
        CHECK(!call(ADFS + FREESPACE, S(names[i]), 0, 0, 0, 0) && r[1] <= r[0] && r[1]);
        print(" "); number(r[0]);
    }
    print("\n\r");
    CHECK(!call(RAMFS + FREESPACE, S("0"), 0, 0, 0, 0) && r[0] == 0x10000 - 0xC00 && r[1] == r[0]);
    CHECK(call(ADFS + 6, 0, 0, 0, 0, 0) == 0x1E6);
    CHECK(call(RAMFS + 1, 0, 0, 0, 0, 0) == 0x1E6);
}
static void retries(void)
{
    u32 was;
    CHECK(!call(ADFS + RETRIES, 0, 0xFFFFFFFF, 9, 9, 0) && !r[1] && r[2] == r[3]);
    was = r[2];
    CHECK(!call(ADFS + RETRIES, 0xFF00, 0x1234, 0, 0, 0) && r[0] == 0xFF00 && r[1] == 0x1200
          && r[2] == was && r[3] == ((was & ~0xFF00) | 0x1200));
    CHECK(!call(ADFS + RETRIES, ~0u, was, 0, 0, 0) && r[3] == was);
}
static void errors(void)
{
    CHECK(call(ADFS + DISCOP, 0, 1, DRIVE(5) + 0x123, S(b), 256) == 0x108AA && r[4] == 256);
    CHECK(call(ADFS + DISCOP, 0, 1, DRIVE(6), S(b), 256) == 0x108AC);
    CHECK(call(ADFS + DISCOP, 0, 1, DRIVE(7), S(b), 256) == 0x108AC);
    CHECK(call(RAMFS + DISCOP, 0, 1, DRIVE(1), S(b), 256) == 0x108AC);
    CHECK(call(ADFS + DISCOP, 0, 9, DRIVE(5), S(b), 256) == 0x108A0);
    CHECK(call(ADFS + DISCOP, 0, 15, DRIVE(5), 0, 0) == 0x108AA);
    CHECK(call(ADFS + DISCOP, 0, 1, DRIVE(3), S(b), 256) == 0x108D5 && r[4] == 256);
    os(OS_Byte, 125, 0, 0, 0);                  /* as if Escape were pressed */
    CHECK(!call(ADFS + DISCOP, 0, 0x41, DRIVE(5), S(b), 256));
    CHECK(call(ADFS + DISCOP, 0, 1, DRIVE(5), S(b), 256) == 17 && r[4] == 256);
    CHECK(!call(ADFS + DISCOP, 0, 1, DRIVE(5), S(b), 256));
}

static union { record d; u8 all[64 + 0x1C0]; } R __attribute__((aligned(4)));
/* The bits of r1 for DiscOp with that record */
static u32 with(u32 how) { return S(&R) << 6 | how; }
static void shape(u32 v, u32 size)
{
    mem_set(&R, 0, sizeof R);
    *(u32 *)&R = v;
    R.d.size = size;
}
static void others(void)
{
    u32 i, all;
    /* The 640K disc in the usual way, and as if its sides took turns */
    data(DRIVE(1) + 0x9E000, 0x1800);
    CHECK(op(1, DRIVE(1) + 0x50000, a, 0x1000));
    fill(a, 0x1000, 77);
    CHECK(op(2, DRIVE(1) + 0x51000, a, 0x1000));    /* track 1, side 1 */
    shape(0x02011008, 0xA0000);
    CHECK(op(with(1), DRIVE(1) + 0x51000, b, 0x1000) && !mem_cmp(a, b, 0x1000));
    shape(0x02021008, 0xA0000);
    mem_set(b, 0, sizeof b);
    CHECK(op(with(1), DRIVE(1) + 0x3000, b, 0x1000) && !mem_cmp(a, b, 0x1000));
    CHECK(op(with(1), DRIVE(1) + 0x3100, b, 300) && !mem_cmp(a + 256, b, 300));
    fill(b, 0x1000, 5);
    CHECK(op(with(2), DRIVE(1) + 0x3000, b, 0x1000));
    CHECK(op(1, DRIVE(1) + 0x51000, a, 0x1000) && !mem_cmp(a, b, 0x1000));
    CHECK(call(ADFS + DISCOP, 0, with(0), DRIVE(1) + 0xA0000, 0, 256) == 0x108C7);
    shape(0x0202050A, 0xC8000);
    CHECK(call(ADFS + DISCOP, 0, with(1), DRIVE(2) + 0x100, S(b), 256) == 0x108AA);
    /* A hard disc with no list of what is damaged: that shows. */
    shape(0x00042008, 41 * 0x8000);
    *(u32 *)(R.all + 64) = 0x20000000;
    CHECK(op(with(0x11), DRIVE(4) + 0x10000, b, 0x300));
    for (all = i = 0; i < 512; i++) all += b[i] == 0xEE;
    CHECK(all == 512);
    CHECK(op(1, DRIVE(4) + 0x10000, a, 0x100) && !mem_cmp(a, b + 512, 256));
    CHECK(op(with(1), DRIVE(4) + 0x10000, b, 0x100) && !mem_cmp(a, b, 256));
    /* From now on, and back */
    shape(0x00042008, 60 * 0x8000);
    *(u32 *)(R.all + 64) = 0x10000;
    *(u32 *)(R.all + 68) = 0x20000000;
    R.d.size -= 0x100;
    CHECK(op(1, DRIVE(5) + 0x10100, a, 0x400));
    CHECK(!call(ADFS + DISCOP, 0, with(15), DRIVE(5), 0, 0));
    CHECK(op(1, DRIVE(5) + 0x10000, b, 0x400) && !mem_cmp(a, b, 0x400));
    *(u32 *)(R.all + 64) = 0x20000000;
    R.d.size += 0x100;
    CHECK(!call(ADFS + DISCOP, 0, with(15), DRIVE(5), 0, 0));
    CHECK(op(1, DRIVE(5) + 0x10100, b, 0x400) && !mem_cmp(a, b, 0x400));
}
static u8 track[7000];
static void tracks(void)
{
    u32 i;
    for (i = 0; i < 3; i++) {
        CHECK(!call(ADFS + DISCOP, 0, 6, DRIVE(i), 0, 0) && r[2] == DRIVE(i));
        CHECK(!call(ADFS + DISCOP, 0, 5, DRIVE(i) + 0x28000, 0, 0));
        CHECK(!call(ADFS + DISCOP, 0, 7, DRIVE(i), 0, 0) && !call(ADFS + DISCOP, 0, 8, DRIVE(i), 0, 0));
        CHECK(op(0, DRIVE(i) + 0x1000, 0, 0x2000));
    }
    /* The bytes of a track with five sectors: Arculator only clears it. */
    data(DRIVE(2) + 0xC6C00, 0x1400);
    mem_set(track, 0x4E, sizeof track);
    CHECK(!call(ADFS + DISCOP, 0, 4, DRIVE(2) + 0xC6C00, S(track), 0));
    /* It cannot read a track, but it says so. */
    i = call(ADFS + DISCOP, 0, 3, DRIVE(1) + 0x28000, S(track), 0);
    CHECK(!i || i == 0x108C7);
    CHECK(!call(ADFS + DISCOP, 0, 6, DRIVE(5), 0, 0));
    CHECK(!call(ADFS + DISCOP, 0, 5, DRIVE(5) + 59 * 0x8000, 0, 0));
    for (i = 0; i < 32; i++) track[4 * i] = 0, track[4 * i + 1] = 59, track[4 * i + 2] = 3, track[4 * i + 3] = i;
    CHECK(!call(ADFS + DISCOP, 0, 4, DRIVE(5) + 60 * 0x8000 - 0x2000, S(track), 0));
    CHECK(op(0, DRIVE(5) + 60 * 0x8000 - 0x2000, 0, 0x2000));
    CHECK(call(ADFS + DISCOP, 0, 7, DRIVE(5), 0, 0) == 0x108AA);
}
/* New discs, made in memory */
static void structures(void)
{
    static const u32 damaged[] = { 0x8000, 0x8400, 0xC7C00, 0x20000000 };
    shape(0x02011008, 0xA0000);
    mem_copy(R.d.name, "MadeL", 5);
    mem_set(a, 0xAA, sizeof a);
    CHECK(!call(FILECORE + STRUCTURE, S(a), S(&R), 0xC0, 0, 0) && r[3] == 0x700 && a[0x700] == 0xAA);
    CHECK(op(2, DRIVE(1), a, r[3]));
    describe(ADFS + DESCRIBE, "1", 0x02011008, 0x200, 0xA0000, "MadeL");
    shape(0x0202050A, 0xC8000);
    mem_copy(R.d.name, "MadeD", 5);
    CHECK(!call(FILECORE + STRUCTURE, S(a), S(&R), 0x40, 0, 0) && r[3] == 0xC00);
    CHECK(op(2, DRIVE(2), a, r[3]));
    describe(ADFS + DESCRIBE, "2", 0x0202050A, 0x400, 0xC8000, "MadeD");
    CHECK(!call(ADFS + FREESPACE, S("2"), 0, 0, 0, 0) && r[0] == 0xC8000 - 0xC00 && r[1] == r[0]);
    mem_copy(R.d.name, "MadeE", 5);
    CHECK(!call(FILECORE + STRUCTURE, S(a), S(&R), 0, S(damaged), 0) && r[3] == 0x1000);
    CHECK(op(2, DRIVE(2), a, r[3]));
    describe(ADFS + DESCRIBE, "2", 0x0202050A, 0x203, 0xC8000, "MadeE");
    CHECK(!call(ADFS + FREESPACE, S("2"), 0, 0, 0, 0) && r[0] < 0xC8000 - 0x1000 - 0xC00 && r[0] > 0xC8000 - 0x4000);
}

/* A disc that is in no drive: OS_UpCall 1 or 2, again after r0 = 0, and 4 */
static u32 calls[4][7] __attribute__((used));
static u32 n_calls __attribute__((used));
void upcall(void);
__asm__(".text\n.align 2\nupcall:\n"
        "cmp r0, #4\n cmpne r0, #1\n cmpne r0, #2\n movne pc, lr\n"
        "stmfd sp!, {r7, r8, r9}\n ldr r7, =n_calls\n ldr r8, [r7]\n add r9, r8, #1\n str r9, [r7]\n"
        "ldr r7, =calls\n rsb r9, r8, r8, lsl #3\n add r7, r7, r9, lsl #2\n cmp r8, #4\n stmccia r7, {r0-r6}\n"
        "cmp r0, #4\n mvn r0, #0\n moveq r0, #4\n cmp r8, #0\n moveq r0, #0\n"
        "ldmfd sp!, {r7, r8, r9, pc}\n .ltorg\n");
static void absent(const char *file, const char *disc, u32 why, u32 error)
{
    CHECK(call(OS_File, 5, S(file), 0, 0, 0) == error);     /* nobody asks for it */
    CHECK(!call(OS_Claim, 0x1D, S(upcall), 0, 0, 0));
    n_calls = 0;
    CHECK(call(OS_File, 5, S(file), 0, 0, 0) == error);
    CHECK(n_calls == 3 && calls[0][0] == why && calls[1][0] == why && calls[2][0] == 4);
    CHECK(calls[0][1] == 8 && calls[0][3] == ~0u && !calls[0][4] && calls[1][4] == 1);
    CHECK(same((char *)calls[0][6], "disc"));
    (void)disc;
    CHECK(!call(OS_Release, 0x1D, S(upcall), 0, 0, 0));
}

int main(void);
int main(void)
{
    u32 i;
    about();
    retries();
    CHECK(op(1, DRIVE(5) + 0x400, a, 0x800) && same((char *)a + 1, "Nick") && same((char *)a + 0x7FB, "Nick"));
    CHECK(!call(FILECORE + DISCOP, 0, 1, DRIVE(5) + 0x400, S(b), 0x800) && !mem_cmp(a, b, 0x800));
    data(DRIVE(0) + 0xC4000, 0x1C00);
    data(DRIVE(4) + 40 * 0x8000 - 0x3000, 0x1F00);
    data(DRIVE(5) + 59 * 0x8000 - 0x1000, 0x1F00);
    CHECK(!call(RAMFS + DISCOP, 0, 2, 0xE000, S(a), 0x1000) && r[2] == 0xF000 && !r[4]);
    CHECK(!call(RAMFS + DISCOP, 0, 1, 0xE000, S(b), 0x1000) && !mem_cmp(a, b, 0x1000));
    end(0, 0xC8000, ADFS + DISCOP, 0x108C7);
    end(1, 0xA0000, ADFS + DISCOP, 0x108C7);
    end(5, 60 * 0x8000, ADFS + DISCOP, 0x108C7);
    end(0, 0x10000, RAMFS + DISCOP, 0x117C7);
    scatter(DRIVE(0) + 0xC4000);
    scatter(DRIVE(5) + 59 * 0x8000 - 0x1000);
    errors();
    others();
    tracks();
    /* The controller is where it was. */
    r[5] = 0x03200028; r[6] = 8;
    CHECK(!call(ADFS + HDC, 0, 0, 0x032D0000, 0x03200020, 8));
    CHECK(op(1, DRIVE(5) + 0x400, a, 0x800) && same((char *)a + 1, "Nick"));
    structures();
    absent("adfs::Nowhere.$.File", "Nowhere", 2, 0x108D4);
    absent("adfs::Other.$.File", "Other", 1, 0x108D5);
    print("Discs: "); number(good); print(" right, "); number(bad); print(" wrong");
    for (i = 0; i < bad && i < 12; i++) print(i ? " " : ": "), number(wrong[i]);
    print("\n\r");
    return 0;
}
