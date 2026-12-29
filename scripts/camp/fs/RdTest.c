/* SPDX-License-Identifier: Apache-2.0
 * RdTest.c - the redirection of commands, the devices for the screen and the
 * keyboard, the codes of the function keys, and cursor editing. */
#include "../../../rom/c/sys.h"

static u32 r[11], good, bad;
#define WORDS_OPEN (*(volatile u32 *)0x314)      /* open files */
static char back[1000];

static void number(u32 n)
{
    char text[12];
    u32 v[11] = { n, (u32)text, 12 };
    swi(0xDC, v);                               /* OS_ConvertInteger4 */
    os(OS_Write0, (u32)text, 0, 0, 0);
}
static int wrong[10];                           /* lines: the screen is cleared later */
static void check(int is, int line)
{
    if (is) good++;
    else if (bad++ < 10) wrong[bad - 1] = line;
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
static u32 byte(u32 a, u32 b, u32 c) { OK(OS_Byte, a, b, c, 0, 0, 0); return r[1]; }
static u32 write(u32 c) { return call(OS_WriteC, c, 0, 0, 0, 0, 0); }
static u32 cli(const char *s) { return call(OS_CLI, S(s), 0, 0, 0, 0, 0); }
static u32 open(u32 how, const char *name)
{
    return call(OS_Find, how, S(name), 0, 0, 0, 0) ? 0xEEEE : r[0];
}
static void close(u32 h) { OK(OS_Find, 0, h, 0, 0, 0, 0); }
static void make(const char *name, const char *s)
{
    OK(OS_File, 10, S(name), 0xFFF, 0, S(s), S(s) + str_len(s));
}
/* Is that all there is in the file? */
static int has(const char *name, const char *s, u32 n)
{
    if (call(OS_File, 5, S(name), 0, 0, 0, 0) || r[0] != 1 || r[4] != n || n > sizeof back) return 0;
    if (n) OK(OS_File, 255, S(name), S(back), 0, 0, 0);
    return !mem_cmp(back, s, n);
}
#define HAS(name, s) CHECK(has(name, s, sizeof s - 1))

static void files(void)
{
    u32 files = WORDS_OPEN;
    CHECK(!cli("echo a { > $.a }")); HAS("$.a", "a\n\r");
    CHECK(!cli("{ >> $.a } echo b")); HAS("$.a", "a\n\rb\n\r");
    CHECK(!cli("echo{ >> $.c } c")); HAS("$.c", "c\n\r");       /* a new one */
    CHECK(!cli("echo d { > $.a }{ > $.b }")); HAS("$.a", ""); HAS("$.b", "d\n\r");
    CHECK(!cli("echo e { > $.a > $.b }")); HAS("$.a", ""); HAS("$.b", "e\n\r");
    CHECK(!cli("if 1 = 2 then echo f { > $.b }")); HAS("$.b", "");
    /* These are not redirections. */
    CHECK(!cli("echo {> $.b } {  > $.b } { > $.b} { >$.b } {} { } { > } { >> x y { > $.a }"));
    HAS("$.a", "{> $.b } {  > $.b } { > $.b} { >$.b } {} { } { > } { >> x y\n\r");
    /* A name of a variable, spaces */
    OK(OS_SetVarVal, S("Rd$Name"), S("$.v"), 3, 0, 0, 0);
    CHECK(!cli("  * echo g  { > <Rd$Name> }  h")); HAS("$.v", "g   h\n\r");
    /* one inside another, and errors */
    OK(OS_SetVarVal, S("Alias$Rd"), S("echo in %0"), 10, 0, 0, 0);
    CHECK(!cli("Rd x { > $.a }")); HAS("$.a", "in x\n\r");
    CHECK(cli("nosuchcommand { > $.a }") == 214 || r[0]); HAS("$.a", "");
    CHECK(cli("echo h { > $.a }{ < $.nofile }"));
    CHECK(cli("echo i { < $.nofile }{ > $.b }"));
    CHECK(cli("echo j { > $ }"));
    CHECK(WORDS_OPEN == files);
    /* OS_Plot is the VDU codes. */
    {
        u32 h = open(0x80, "$.p"), was = byte(199, h, 0);
        CHECK(!was);
        OK(OS_Plot, 4, 0x102, 0xFFFE, 0, 0, 0);
        byte(199, 0, 0);
        close(h);
        HAS("$.p", "\031\004\002\001\376\377");
    }
}
static void devices(void)
{
    static const char *const names[] = { "null:", "vdu:", "rawvdu:", "kbd:", "rawkbd:" };
    static const u8 numbers[] = { 13, 17, 18, 19, 20 };
    u32 h, i, j;
    for (i = 0; i < 5; i++) {
        OK(OS_File, 5, S(names[i]), 0, 0, 0, 0); CHECK(!r[0]);
        h = open(i < 3 ? 0x80 : 0x40, names[i]);
        CHECK(h && h <= 16);
        OK(OS_Args, 254, h, 0, 0, 0, 0); CHECK((r[2] & 0xFF) == numbers[i]);
        OK(OS_Args, 2, h, 0, 0, 0, 0); CHECK(!r[2]);
        OK(OS_Args, 5, h, 0, 0, 0, 0); CHECK((r[2] != 0) == (i == 0));
        if (i < 3) {
            j = open(0x80, names[i]); CHECK(j && j <= 16 && j != h); close(j);
            if (i) CHECK(!open(0x40, names[i]));
        } else CHECK(!open(0x80, names[i]));
        close(h);
    }
    h = open(0x40, "kbd:");
    CHECK(!open(0x40, "kbd:"));
    FAILS(0xD6, OS_Find, 0x48, S("kbd:"), 0, 0, 0, 0);
    close(h);
    h = open(0x40, "null:"); OK(OS_BGet, 0, h, 0, 0, 0, 0); CHECK(r[10] & CARRY); close(h);
    OK(OS_File, 10, S("null:"), 0xFFF, 0, S("saved"), S("saved") + 5);
    CHECK(call(OS_File, 10, S("kbd:"), 0xFFF, 0, S("saved"), S("saved") + 5));
    OK(OS_FSControl, 13, S("rawvdu"), 0, 0, 0, 0); CHECK(r[1] == 18);
    /* What vdu: does with the characters: on the screen, for the test to see */
    OK(OS_File, 10, S("vdu:"), 0xFFF, 0, S("v\001w\177x"), S("v\001w\177x") + 5);
    OK(OS_File, 10, S("rawvdu:"), 0xFFF, 0, S("yz\r\n"), S("yz\r\n") + 4);
}
/* The keyboard buffer -> OS_Byte 129; 256 = nothing */
static u32 key(void)
{
    byte(129, 0, 0);
    return r[2] & 0xFF ? 256 : r[1];
}
static void put(u32 c) { byte(138, 0, c); }
static u32 code(u32 c) { put(c); return key(); }
static void keys(void)
{
    static const u8 first[8] = { 1, 0xD0, 0xE0, 0xF0, 1, 0x80, 0x90, 0 };
    u32 i;
    byte(15, 1, 0);
    for (i = 0; i < 8; i++) CHECK(byte(221 + i, 0, 255) == first[i]);
    CHECK(byte(219, 0, 255) == 9 && byte(237, 0, 255) == 0);
    CHECK(code('a') == 'a' && code(0x91) == 0x81 && code(0xA2) == 0x92 && code(0xB3) == 256);
    CHECK(code(0xD4) == 0xD4 && code(0xE5) == 0xE5 && code(0xFF) == 0xFF);
    OK(OS_SetVarVal, S("Key$10"), S("ten"), 3, 0, 0, 0);
    OK(OS_SetVarVal, S("Key$13"), S("insert"), 6, 0, 0, 0);
    CHECK(code(0xCA) == 't');
    CHECK(byte(216, 0, 255) == 2);
    CHECK(byte(216, 1, 0) == 2);
    CHECK(key() == 'e' && key() == 256);
    CHECK(code(0xCD) == 'i'); byte(216, 0, 0); CHECK(key() == 256);
    byte(226, 2, 0);
    CHECK(code(0x95) == 0 && key() == 0x95 && key() == 256);
    CHECK(code(0) == 0 && key() == 0 && key() == 256);
    byte(226, 0x20, 0); CHECK(code(0x95) == 0x25);
    byte(226, 0x80, 0); CHECK(code(0) == 0 && key() == 256);
    CHECK(byte(4, 1, 0) == 0);
    for (i = 0; i < 5; i++) CHECK(code(0x8B + i) == 135 + i);
    CHECK(byte(4, 2, 0) == 1);
    byte(225, 0x40, 0); CHECK(code(0x8C) == 0x4C); byte(225, 1, 0);
    CHECK(byte(4, 0, 0) == 2);
}
static u32 place(u32 a) { byte(a, 0, 0); return r[1] | r[2] << 8; }
static void copying(void)
{
    write(12);
    os(OS_Write0, S("copy \xE9.\n\rnext"), 0, 0, 0);
    CHECK(place(134) == 0x104 && !(byte(117, 0, 0) & 0x40));
    CHECK(code(0x8B) == 256);                   /* there is nothing to copy yet */
    CHECK(code(0x8F) == 256);
    CHECK(byte(117, 0, 0) & 0x40);
    CHECK(place(134) == 0x004 && place(165) == 0x104);
    CHECK(code(0x8D) == 256 && place(134) == 0x005);
    CHECK((byte(135, 0, 0) & 0xFF) == 0xE9);
    CHECK(code(0x8B) == 0xE9 && code(0x8B) == '.' && code(0x8B) == ' ');
    CHECK(code(0x8C) == 256 && place(134) == 0x007 && place(165) == 0x104);
    write(10); CHECK(place(134) == 0x007);
    write(13);
    CHECK(!(byte(117, 0, 0) & 0x40) && place(134) == 0x200);
    CHECK(code(0x8C) == 256 && place(134) == 0x14F);    /* round the edge */
    write(31); write(0); write(31); write(10);          /* a scroll takes it along */
    CHECK(place(134) == 0x04F);
    write(22); write(0);
    CHECK(!(byte(117, 0, 0) & 0x40));
    write(5); CHECK(code(0x8C) == 256 && !(byte(117, 0, 0) & 0x40)); write(4);
}
static void input(void)
{
    u32 h;
    make("$.in", "one\rtwo\r");
    /* An error in a command, or its end, ends its input. */
    CHECK(!cli("echo { < $.in } x { > null: }"));
    CHECK(key() == 256);
    h = open(0x40, "$.in");
    byte(198, h, 0);
    CHECK(key() == 'o');
    CHECK(byte(198, 0, 0) == h);
    close(h);
}
int main(void)
{
    files();
    devices();
    keys();
    copying();
    input();
    os(OS_NewLine, 0, 0, 0, 0);
    for (u32 i = 0; i < bad && i < 10; i++) {
        os(OS_Write0, (u32)"Wrong at line ", 0, 0, 0);
        number(wrong[i]);
        os(OS_NewLine, 0, 0, 0, 0);
    }
    os(OS_Write0, (u32)"Redirection: ", 0, 0, 0);
    number(good);
    os(OS_Write0, (u32)" right, ", 0, 0, 0);
    number(bad);
    os(OS_Write0, (u32)" wrong", 0, 0, 0);
    os(OS_NewLine, 0, 0, 0, 0);
    return 0;
}
