/* SPDX-License-Identifier: Apache-2.0
 * PrTest.c - what goes to the printer and what does not.  PRINTED in
 * ../programs.py is all that it prints, which the emulated printer has kept. */
#include "../../../rom/c/sys.h"

static u32 r[11], good, bad;
static u8 back[4000];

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
/* OS_Byte -> r1 */
static u32 byte(u32 a, u32 b, u32 c) { OK(OS_Byte, a, b, c, 0, 0, 0); return r[1]; }
/* The room in the printer buffer.  Not counted: idle() asks as often as it takes */
static u32 room(void) { return call(OS_Byte, 128, 252, 255, 0, 0, 0) ? 0 : r[1] + 256 * r[2]; }
static u32 write(u32 c) { return call(OS_WriteC, c, 0, 0, 0, 0, 0); }
static void say(const char *s) { OK(OS_Write0, S(s), 0, 0, 0, 0, 0); }
static u32 print(u32 c) { return call(0x5D, c, 0, 0, 0, 0, 0); }
static void label(const char *s)                /* to the printer: "[s]" */
{
    print('[');
    while (*s) print(*s++);
    print(']');
}
static void idle(void)                          /* until all is printed */
{
    u32 n = 0;
    while (room() != 1023 && ++n < 100000) ;
    CHECK(n < 100000);
}

/* VDUXV: keeps the character, C set from x on.  EventV: counts event 0 */
extern u32 vdux[], event[];
u32 seen[3];
__asm__("vdux: stmfd sp!, {r1, r2}\n"
        " ldr r1, =seen\n str r0, [r1]\n"
        " cmp r0, #'x'\n ldmfd sp!, {r1, r2}\n ldmfd sp!, {pc}\n"
        "event: teq r0, #0\n movne pc, lr\n stmfd sp!, {r2, r3}\n"
        " ldr r2, =seen\n ldr r3, [r2, #4]\n add r3, r3, #1\n str r3, [r2, #4]\n str r1, [r2, #8]\n"
        " ldmfd sp!, {r2, r3}\n mov pc, lr\n .ltorg\n");

static void codes(void)
{
    CHECK(byte(245, 0, 255) == 1 && r[2] == 10);
    CHECK(byte(246, 0, 255) == 10);
    CHECK(!(byte(182, 0, 255) & 0x80));
    CHECK(!(byte(117, 0, 0) & 1));
    idle();
    write(1); write('!');                       /* VDU 2 is not on */
    write(2);
    CHECK(byte(117, 0, 0) & 1);
    say("Hello\n\r");                           /* without the 10 */
    write(17); write('A'); write(17); write(7);
    write(127); write(0); write(31); write('B'); write('C');
    write(1); write(10); write(1); write(27);
    write(21); say("off"); write(6);
    write(22); write(0);                        /* a mode does not end it */
    say("on");
    write(3);
    CHECK(!(byte(117, 0, 0) & 1));
    say("not this\n\r");
    write(2); write(21); write(3); write(6); write('?');
    label("char");
    r[10] = CARRY;
    CHECK(!print(10) && !(r[10] & CARRY) && r[0] == 10);
}
static void streams(void)
{
    label("streams");
    CHECK(byte(3, 8, 0) == 0);                  /* all */
    write('a'); write(7); write(17); write(7); write(10);
    byte(3, 10, 0); write('b');                 /* and not to the screen */
    byte(3, 12, 0); write('?');                 /* 4 is stronger */
    byte(3, 0, 0);
    write(2);
    byte(3, 0x40, 0); write('?'); write(1); write('c');
    byte(3, 4, 0); write('?'); write(1); write('?');
    byte(3, 2, 0); write('?');
    CHECK(byte(3, 0, 0) == 2);
    write('d');
    write(3);
    OK(OS_Claim, 0x1B, S(vdux), 0, 0, 0, 0);
    byte(3, 0x20, 0); write('w');
    CHECK(seen[0] == 'w');
    write('y');
    byte(3, 0, 0);
    write('z');
    CHECK(seen[0] == 'y');
    OK(OS_Release, 0x1B, S(vdux), 0, 0, 0, 0);
    label("ignore");
    CHECK(byte(6, 'l', 0) == 10);
    write(2); say("hello"); write(1); write('l'); print('l');
    byte(182, 0x80, 0x7F); say("hello\n");
    byte(182, 0, 0x7F); write(3);
    CHECK(byte(6, 10, 0) == 'l');
}
static void buffer(void)
{
    u32 i;
    label("buffer");
    idle();
    OK(OS_Byte, 138, 3, 'P', 0, 0, 0); CHECK(!(r[10] & CARRY) && r[1] == 3);
    idle();
    OK(OS_Byte, 145, 3, 0, 0, 0, 0); CHECK(r[10] & CARRY);
    OK(OS_Byte, 152, 3, 0, 0, 0, 0); CHECK(r[10] & CARRY);
    OK(OS_Claim, 0x10, S(event), 0, 0, 0, 0);
    byte(14, 0, 0);
    print('E'); print('F');
    idle();
    byte(13, 0, 0);
    CHECK(seen[1] && seen[2] == 3);
    OK(OS_Release, 0x10, S(event), 0, 0, 0, 0);
    /* with interrupts off it fills up; more than that waits for the printer */
    OK(0x14, 0, 0, 0, 0, 0, 0);
    for (i = 0; i < 40; i++) print('0' + i);
    CHECK(room() < 1023);
    OK(OS_Byte, 152, 3, 0, 0, 0, 0); CHECK(!(r[10] & CARRY) && r[2] > '0');
    OK(0x13, 0, 0, 0, 0, 0, 0);
    for (i = 0; i < 3000; i++) print('a' + i % 26);
    CHECK(room() < 1000);
    CHECK(byte(5, 0, 0) == 1);                  /* waits for it all */
    CHECK(room() == 1023);
}
static void others(void)
{
    static const char text[] = "to a file and on";
    CHECK(byte(245, 0, 255) == 0);
    print('?');                                 /* 0: nowhere */
    byte(5, 6, 0);
    FAILS(0x1C7, 0x5D, '?', 0, 0, 0, 0, 0);     /* no PrinterType$6 */
    byte(5, 2, 0);
    write(2);
    CHECK(write('s') == 0x1C6);                 /* serial: it says so once */
    CHECK(!write('s'));
    OK(OS_SetVarVal, S("PrinterType$5"), S("$.Printed"), 9, 0, 0, 0);
    byte(5, 5, 0);
    write(2); say("to a file"); write(3);
    write(2); say(" and on"); write(3);
    CHECK(byte(5, 1, 0) == 5);
    OK(OS_File, 255, S("$.Printed"), S(back), 0, 0, 0);
    CHECK(r[4] == sizeof text - 1 && !mem_cmp(back, text, sizeof text - 1));
    /* one that is closed for it is opened again */
    byte(5, 5, 0);
    print('1');
    OK(OS_Find, 0, 0, 0, 0, 0, 0);
    print('2');
    byte(5, 1, 0);
    OK(OS_File, 5, S("$.Printed"), 0, 0, 0, 0); CHECK(r[4] == 1);
    OK(OS_File, 6, S("$.Printed"), 0, 0, 0, 0);
    /* a loop, and a device */
    OK(OS_SetVarVal, S("PrinterType$5"), S("printer#5:"), 10, 0, 0, 0);
    byte(5, 5, 0);
    CHECK(print('?'));
    OK(OS_SetVarVal, S("PrinterType$5"), S("printer#parallel:"), 17, 0, 0, 0);
    byte(5, 5, 0);
    label("by 5");
    byte(5, 1, 0);
    OK(OS_SetVarVal, S("PrinterType$5"), 0, ~0u, 0, 0, 0);
}
static u32 open(u32 how, const char *name)
{
    return call(OS_Find, how, S(name), 0, 0, 0, 0) ? 0xEEEE : r[0];
}
static void device(void)
{
    u32 h, i;
    label("device");
    h = open(0x80, "printer:");
    i = open(0x80, "Printer#sink:");
    CHECK(h && i && h <= 16 && i <= 16 && h != i);
    OK(OS_BPut, 10, h, 0, 0, 0, 0);
    OK(OS_BPut, '?', i, 0, 0, 0, 0);
    OK(OS_GBPB, 2, h, S("block"), 5, 0, 0); CHECK(!r[3]);
    FAILS(0xBD, OS_BGet, 0, h, 0, 0, 0, 0);
    OK(OS_Args, 254, h, 0, 0, 0, 0); CHECK((r[2] & 0xFF) == 14);
    OK(OS_Find, 0, h, 0, 0, 0, 0);
    OK(OS_Find, 0, i, 0, 0, 0, 0);
    h = open(0xC0, "printer#1:"); CHECK(h && h <= 16);
    OK(OS_BPut, '1', h, 0, 0, 0, 0);
    OK(OS_Find, 0, h, 0, 0, 0, 0);
    h = open(0x80, "printer#centronics:"); CHECK(h && h <= 16);
    OK(OS_BPut, 'c', h, 0, 0, 0, 0);
    OK(OS_Find, 0, h, 0, 0, 0, 0);
    CHECK(!open(0x40, "printer:"));
    FAILS(0x1C7, OS_Find, 0x80, S("printer#paper:"), 0, 0, 0, 0);
    FAILS(0x1C7, OS_Find, 0x80, S("printer#256:"), 0, 0, 0, 0);
    OK(OS_File, 10, S("printer:"), 0xFFF, 0, S("saved"), S("saved") + 5);
    OK(OS_File, 5, S("printer:"), 0, 0, 0, 0); CHECK(!r[0]);
    OK(OS_FSControl, 13, S("printer"), 0, 0, 0, 0); CHECK(r[1] == 14);
    label("end");
    byte(5, 1, 0);
}
int main(void)
{
    codes();
    streams();
    buffer();
    others();
    device();
    os(OS_NewLine, 0, 0, 0, 0);
    os(OS_Write0, (u32)"Printing: ", 0, 0, 0);
    number(good);
    os(OS_Write0, (u32)" right, ", 0, 0, 0);
    number(bad);
    os(OS_Write0, (u32)" wrong", 0, 0, 0);
    os(OS_NewLine, 0, 0, 0, 0);
    return 0;
}
