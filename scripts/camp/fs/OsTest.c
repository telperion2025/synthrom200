/* SPDX-License-Identifier: Apache-2.0
 * OsTest.c - the SWIs of the kernel that no other test calls: the handlers of a
 * program, vectors, events, service calls and more. */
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
static u32 call(u32 n, u32 r0, u32 r1, u32 r2, u32 r3, u32 r4, u32 r5)
{
    const oserror *e;
    r[0] = r0; r[1] = r1; r[2] = r2; r[3] = r3; r[4] = r4; r[5] = r5; r[6] = r[7] = r[8] = 0;
    e = swi(n, r);
    return e ? e->number & 0xFFFFFF : 0;
}
#define OK(...) CHECK(!call(__VA_ARGS__))
#define FAILS(n, ...) CHECK(call(__VA_ARGS__) == (n))
#define S(s) ((u32)(s))
#define SET (r[10] & CARRY)
#define PC_BITS 0x03FFFFFC

/* ---- handlers ---- */

/* They keep their registers, then go back to where jump_set was. */
u32 kept[17];
jump back;
extern u32 broken[], unused[], upcall[], fault[], called[];
__asm__("fault: ldr r12, =kept\n stmia r12, {r0-r14}\n mov r0, pc\n str r0, [r12, #64]\n"
        " b leave\n"
        "broken: str r12, kept12\n ldr r12, =kept\n stmia r12, {r0-r14}\n ldr r0, kept12\n"
        " str r0, [r12, #48]\n mov r0, pc\n str r0, [r12, #64]\n"
        "leave: teqp pc, #0\n mov r0, r0\n ldr r0, =back\n mov r1, #1\n b jump_to\n"
        "kept12: .word 0\n"
        "called: teqp pc, #0\n mov r0, r0\n ldr r0, =kept\n str r12, [r0]\n b leave\n"
        "unused: stmfd sp!, {lr}\n ldr lr, =kept\n stmia lr, {r0-r12}\n mov r0, #77\n mov r3, r11\n"
        " ldmfd sp!, {lr}\n bic lr, lr, #0x10000000\n orr lr, lr, #0x20000000\n movs pc, lr\n"
        "upcall: teq r0, #99\n movne pc, lr\n ldr r12, =kept\n str r1, [r12]\n mov r0, #0\n mov pc, lr\n"
        " .ltorg\n");
u32 do_break(u32, u32, u32, u32), do_fault(u32, u32, u32, u32), do_undefined(void);
extern u32 at_break[], at_fault[], at_undefined[];
__asm__("do_break: stmfd sp!, {r4-r11, lr}\n mov r7, #7\n mov r11, #11\nat_break: swi 0x17\n"
        " ldmfd sp!, {r4-r11, pc}\n"
        "do_fault: stmfd sp!, {r4-r11, lr}\n mov r7, #7\n mov r12, #12\n mov r1, #0x01000000\n"
        "at_fault: ldr r0, [r1]\n ldmfd sp!, {r4-r11, pc}\n"
        "do_undefined: mov r2, #2\nat_undefined: .word 0xE6000010\n mov pc, lr\n");

static u32 handler(u32 n) { OK(OS_ChangeEnvironment, n, 0, 0, 0, 0, 0); return r[1]; }
static void handlers(void)
{
    static u32 regs[17], buffer[17];
    u32 i, none = handler(6);
    CHECK(none >= 0x03800000 && none < 0x04000000);
    for (i = 1; i < 13; i++) CHECK(handler(i) == none && !r[2]);
    CHECK(handler(16) == none);
    CHECK(handler(15) == 0x8000);
    CHECK(handler(14) == handler(0) && r[1] > 0x10000);
    CHECK((handler(13) & 3) == 0 && r[1]);
    for (i = 1; i < 17; i++) {
        OK(0x55, i, 9, 9, 9, 0, 0);             /* OS_ReadDefaultHandler */
        CHECK(!r[2] && !r[3]);
        if (i < 13 || i == 16) CHECK(r[1] == none);
    }

    OK(0x18, S(buffer), S(broken), 0, 0, 0, 0); /* OS_BreakCtrl */
    CHECK(r[1] == none && !r[0]);
    OK(OS_ChangeEnvironment, 8, 0, 0x1234, 0, 0, 0);
    CHECK(r[1] == S(broken) && !r[2] && r[3] == S(buffer));
    if (!jump_set(back)) do_break(1, 2, 3, 4);
    CHECK(kept[12] == 0x1234 && (kept[16] & 0x08000003) == 0x08000003);
    CHECK(buffer[0] == 1 && buffer[1] == 2 && buffer[3] == 4 && buffer[7] == 7 && buffer[11] == 11);
    CHECK((buffer[15] & PC_BITS) == S(at_break) + 4 && !(buffer[15] & 3));
    CHECK(buffer[13] >= 0x6000 && buffer[13] <= 0x7000);
    OK(0x18, 0, none, 0, 0, 0, 0);
    CHECK(r[0] == S(buffer) && r[1] == S(broken) && handler(8) == none);

    OK(OS_ChangeEnvironment, 3, S(fault), 0, 0, 0, 0);
    if (!jump_set(back)) do_fault(1, 2, 3, 4);
    CHECK(kept[0] == 1 && kept[1] == 0x01000000 && kept[7] == 7);
    CHECK((kept[14] & PC_BITS) == S(at_fault) + 8 && !(kept[14] & 3));
    OK(OS_ChangeEnvironment, 1, S(fault), 0, 0, 0, 0);
    if (!jump_set(back)) do_undefined();
    CHECK(kept[2] == 2 && (kept[14] & PC_BITS) == S(at_undefined) + 4);
    OK(OS_ChangeEnvironment, 1, none, 0, 0, 0, 0);
    OK(OS_ChangeEnvironment, 3, none, 0, 0, 0, 0);
    CHECK(r[1] == S(fault));

    FAILS(0x1E6, 0x7FFC5, 0, 0, 0, 0, 0, 0);
    OK(0x19, S(unused), 0, 0, 0, 0, 0);
    CHECK(r[0] == none);
    OK(0x7FFC5, 1, 2, 3, 4, 5, 6);
    CHECK(kept[1] == 2 && kept[5] == 6 && kept[11] == 0x5FFC5);
    CHECK(r[0] == 77 && r[1] == 2 && SET);
    OK(0x19, none, 0, 0, 0, 0, 0);
    FAILS(0x1E6, 0x7FFC5, 0, 0, 0, 0, 0, 0);

    OK(0x33, 99, 5, 0, 0, 0, 0);                /* OS_UpCall */
    CHECK(r[0] == 99);
    OK(OS_ChangeEnvironment, 16, S(upcall), 0, 0, 0, 0);
    kept[0] = 0;
    OK(0x33, 99, 5, 0, 0, 0, 0);
    CHECK(!r[0] && kept[0] == 5);
    OK(0x33, 98, 5, 0, 0, 0, 0);
    CHECK(r[0] == 98);
    OK(OS_ChangeEnvironment, 16, none, 0, 0, 0, 0);

    OK(0x15, S(regs), S(called), 0, 0, 0, 0);   /* OS_CallBack */
    CHECK(r[1] == none && !r[0]);
    OK(OS_ChangeEnvironment, 7, 0, 0x4321, 0, 0, 0);
    if (!jump_set(back)) {
        os(0x1B, 0, 0, 0, 0);                   /* OS_SetCallBack */
        os(OS_ReadMonotonicTime, 0, 0, 0, 0);
        CHECK(0);
    }
    CHECK(kept[0] == 0x4321 && (regs[15] & PC_BITS) >= 0x6000);
    OK(0x15, 0, none, 0, 0, 0, 0);
    CHECK(r[0] == S(regs) && r[1] == S(called));

    /* An event is on until it was switched off as often as on. */
    static const struct { u8 call, before; } event[] = { { 14, 0 }, { 14, 1 }, { 13, 2 }, { 13, 1 }, { 13, 0 } };
    for (i = 0; i < 5; i++) {
        OK(OS_Byte, event[i].call, 9, 0, 0, 0, 0);
        CHECK(r[1] == event[i].before);
    }
}

/* ---- modules, files and variables ---- */

static int same(const char *a, const char *b, u32 n)
{
    while (n && *a == *b) a++, b++, n--;
    return !n;
}
static void modules(void)
{
    u32 i, n = 0;
    r[2] = ~0u;
    for (i = 0; !call(OS_Module, 20, i, ~0u, 0, 0, 0); i++) {
        CHECK(r[1] == i + 1 && r[2] == ~0u);
        if (same((char *)r[3], "WindowManager", 13)) n++, CHECK(r[4] == 1 && r[6] >> 16 && r[6] >> 16 < 10);
    }
    CHECK(i > 10 && n == 1);
    FAILS(0x107, OS_Module, 19, i, ~0u, 0, 0, 0);
    FAILS(0x107, OS_Module, 19, 0, 0, 0, 0, 0);
}
static void files(void)
{
    static char buffer[600];
    static u32 words[100];
    u32 h, n, i, old;
    OK(OS_GBPB, 5, 0, S(buffer), 0, 0, 0);
    CHECK(buffer[0] == 8 && same(buffer + 1, "BootCamp", 8) && !buffer[9]);
    OK(OS_GBPB, 7, 0, S(buffer), 0, 0, 0);
    CHECK(!buffer[0] && buffer[1] == 1 && buffer[2] == '$' && !buffer[3]);
    OK(OS_GBPB, 8, 0, S(buffer), 3, 0, 0);
    CHECK(!r[3] && r[4] == 3 && !SET && buffer[0] == 4 && same(buffer + 1, "Data\4Docs\5Fault", 15));
    OK(OS_GBPB, 8, 0, S(buffer), 60, 0, 0);
    CHECK(r[3] && r[4] == ~0u && SET);
    r[6] = 0;
    OK(OS_GBPB, 11, S("$"), S(words), 2, 0, sizeof words);
    CHECK(r[3] == 2 && r[4] == 2 && SET);
    CHECK(words[4] == 1 && words[5] > 2 && same((char *)words + 29, "Data", 5));
    n = (29 + 5 + 3) / 4;
    CHECK(words[0] >> 20 == 0xFFF && words[6] == words[1] && (words[7] & 0xFF) == (words[0] & 0xFF));
    CHECK(words[n + 4] == 2 && words[n + 5] > 2 && same((char *)(words + n) + 29, "Docs", 5));
    h = os(OS_Find, 0x80, S("Scrap"), 0, 0);
    CHECK(h && h < 256);
    OK(OS_Args, 1, h, 100, 0, 0, 0);
    OK(OS_Args, 6, h, 5000, 0, 0, 0);
    CHECK(r[2] >= 5000);
    OK(OS_Args, 2, h, 0, 0, 0, 0);
    CHECK(r[2] == 100);
    OK(OS_Args, 254, h, 0, 0, 0, 0);
    CHECK((r[0] & 0x8C0) == 0xC0 && (r[2] & 0xFF) == 8);
    OK(OS_Args, 254, 77, 0, 0, 0, 0);
    CHECK(r[0] & 1 << 11);
    OK(OS_Find, 0, h, 0, 0, 0, 0);
    OK(OS_File, 6, S("Scrap"), 0, 0, 0, 0);
    /* more variables than there once was room for */
    old = 0;
    for (i = 0; i < 60; i++) {
        char name[4] = { 'T', 'a' + i % 26, 'a' + i / 26, 0 };
        if (call(OS_SetVarVal, S(name), S("some text"), 9, 0, 4, 0)) old++;
    }
    CHECK(!old);
    OK(OS_SetVarVal, S("Taa"), S(buffer), 250, 0, 4, 0);        /* gets longer */
    OK(OS_ReadVarVal, S("Taa"), S(words), 400, 0, 0, 0);
    CHECK(r[2] == 250 && same((char *)words, buffer, 250));
    OK(OS_ReadVarVal, S("Tba"), S(words), 400, 0, 0, 0);
    CHECK(r[2] == 9 && same((char *)words, "some text", 9));
    for (n = i = 0; n < 99 && !call(OS_ReadVarVal, S("T##"), S(words), 400, i, 0, 0); i = r[3]) n++;
    CHECK(n == 60);
    for (n = 0; n < 99 && !call(OS_SetVarVal, S("T##"), 0, ~0u, 0, 0, 0); ) n++;
    CHECK(n == 60);
    FAILS(0x124, OS_ReadVarVal, S("T*"), S(words), 400, 0, 0, 0);
    FAILS(0x122, OS_SetVarVal, S("Bad"), S("1"), 1, 0, 3, 0);
}
/* A variable that is code: it gives twice what it was set to */
extern u32 code_start[], code_end[];
__asm__("code_start: b 1f\n b 2f\n1: stmfd sp!, {lr}\n ldr r3, 3f\n ldrb r0, [r1]\n str r0, [r3]\n"
        " strb r2, [r3, #1]\n ldmfd sp!, {pc}\n"
        "2: ldr r0, 3f\n mov r2, #2\n mov pc, lr\n3: .word kept\ncode_end:\n");
static void code(void)
{
    char text[8];
    OK(OS_SetVarVal, S("Code$Test"), S(code_start), S(code_end) - S(code_start), 0, 16, 0);
    kept[0] = 0;
    OK(OS_SetVarVal, S("Code$Test"), S("Xy"), 2, 0, 4, 0);
    CHECK(kept[0] == ('X' | 2 << 8));
    kept[0] = 'o' | 'k' << 8;
    OK(OS_ReadVarVal, S("Code$Test"), S(text), 8, 0, 0, 0);
    CHECK(r[2] == 2 && text[0] == 'o' && text[1] == 'k' && !r[4]);
    OK(OS_SetVarVal, S("Code$Test"), 0, ~0u, 0, 0, 0);
    CHECK(!call(OS_ReadVarVal, S("Code$Test"), 0, ~0u, 0, 0, 0) || r[2]);
    OK(OS_SetVarVal, S("Code$Test"), 0, ~0u, 0, 16, 0);
    FAILS(0x124, OS_ReadVarVal, S("Code$Test"), S(text), 8, 0, 0, 0);
}

/* ---- vectors ---- */

/* A claimant: how it was called, and what it does if it keeps the call */
static struct { u32 r[10], flags, count, keep, to[3], carry; } spy;
extern u32 watch[];
__asm__("watch: stmfd sp!, {r10, r11, lr}\n mov r10, pc\n str r10, [r12, #40]\n stmia r12, {r0-r9}\n"
        " ldr r10, [r12, #44]\n add r10, r10, #1\n str r10, [r12, #44]\n"
        " ldr r10, [r12, #48]\n cmp r10, #0\n ldmeqfd sp!, {r10, r11, pc}\n"
        " ldr r0, [r12, #52]\n ldr r1, [r12, #56]\n ldr r2, [r12, #60]\n"
        " ldr r10, [r12, #64]\n cmp r10, #1\n ldmfd sp!, {r10, r11, lr}\n ldmfd sp!, {pc}\n");
static void claim(u32 v)
{
    mem_set(&spy, 0, sizeof spy);
    OK(OS_Claim, v, S(watch), S(&spy), 0, 0, 0);
}
static void leave_it(u32 v) { OK(OS_Release, v, S(watch), S(&spy), 0, 0, 0); }
static void keeps(u32 r0, u32 r1, u32 r2, u32 carry)
{
    spy.keep = 1; spy.to[0] = r0; spy.to[1] = r1; spy.to[2] = r2; spy.carry = carry; spy.count = 0;
}
#define V_SET (spy.flags & 0x10000000)
#define C_SET (spy.flags & CARRY)
static void by_vector(u32 v, u32 r0, u32 r1, u32 v_set)
{
    register u32 a __asm__("r0") = r0;
    register u32 b __asm__("r1") = r1;
    register u32 c __asm__("r2") = 0;
    register u32 s __asm__("r3") = v_set;
    register u32 n __asm__("r9") = v;
    __asm__ volatile("mov r4, #1\n cmp r3, #1\n mvneq r4, #0x80000000\n cmneq r4, #1\n"    /* V */
                     " swi 0x20034\n mov r3, pc\n" : "+r"(a), "+r"(b), "+r"(c), "+r"(s), "+r"(n)
                     :: "r4", "lr", "cc");
    r[0] = a; r[1] = b; r[2] = c; r[10] = s;
}
static void vectors(void)
{
    static const u8 unknown[] = { 23, 20, 1, 2, 3, 4, 5, 6, 7, 8 };
    static u32 path[] = { 2, 0, 0, 8, 2560, 0, 8, 2560, 2560, 5, 0 };
    OK(OS_Byte, 21, 0, 0, 0, 0, 0);
    by_vector(0x14, 'Q', 0, 0);                 /* InsV without a claimant */
    CHECK(!SET);
    by_vector(0x15, 0, 0, 1);                   /* RemV: look at it */
    CHECK(!SET && r[0] == 'Q');
    by_vector(0x16, 0, 0, 0);                   /* CnpV: count */
    CHECK(r[1] == 1 && !r[2]);
    by_vector(0x15, 0, 0, 0);
    CHECK(!SET && r[2] == 'Q');
    by_vector(0x15, 0, 0, 0);
    CHECK(SET);
    by_vector(0x14, 'R', 0, 0);
    by_vector(0x16, 0, 0, 1);                   /* empty it */
    by_vector(0x15, 0, 0, 0);
    CHECK(SET);

    claim(0x14);
    OK(OS_Byte, 138, 0, 'A', 0, 0, 0);
    CHECK(!SET && spy.count == 1 && spy.r[0] == 'A' && !spy.r[1]);
    keeps('A', 0, 0, 1);
    OK(OS_Byte, 138, 0, 'B', 0, 0, 0);
    CHECK(SET && spy.count == 1 && spy.r[0] == 'B');
    leave_it(0x14);
    claim(0x15);
    OK(OS_Byte, 152, 0, 0, 0, 0, 0);
    CHECK(!SET && r[2] == 'A' && spy.count == 1 && V_SET);
    OK(OS_Byte, 145, 0, 0, 0, 0, 0);
    CHECK(!SET && r[2] == 'A' && spy.count == 2 && !V_SET);
    OK(OS_Byte, 145, 0, 0, 0, 0, 0);
    CHECK(SET);
    keeps('x', 0, 'Z', 0);
    OK(OS_Byte, 145, 0, 0, 0, 0, 0);
    CHECK(!SET && r[2] == 'Z');
    OK(OS_Byte, 152, 0, 0, 0, 0, 0);
    CHECK(!SET && r[2] == 'x');
    os(OS_ReadC, 0, 0, 0, 0);
    CHECK(os(OS_ReadC, 0, 0, 0, 0) == 'Z');
    leave_it(0x15);
    claim(0x16);
    OK(OS_Byte, 128, 255, 0xFF, 0, 0, 0);
    CHECK(spy.count == 1 && !spy.r[1] && !V_SET && !C_SET && !r[1]);
    keeps(0, 5, 1, 0);
    OK(OS_Byte, 128, 252, 0xFF, 0, 0, 0);
    CHECK(spy.r[1] == 3 && !V_SET && C_SET && r[1] == 5 && r[2] == 1);
    OK(OS_Byte, 21, 9, 0, 0, 0, 0);
    CHECK(spy.r[1] == 9 && V_SET);
    leave_it(0x16);

    claim(0x17);
    os(OS_WriteN, S(unknown), 10, 0, 0);
    CHECK(spy.count == 1 && spy.r[0] == 20 && ((u8 *)spy.r[1])[8] == 8);
    leave_it(0x17);
    claim(0x19);
    os(OS_Plot, 217, 0, 0, 0);
    CHECK(spy.count == 1 && spy.r[0] == 217);
    leave_it(0x19);
    claim(0x20);
    OK(0x40702, S(path), 0, 0, 0, 0, 0);        /* Draw_Fill */
    CHECK(spy.count == 1 && spy.r[0] == S(path) && spy.r[8] == 2);
    keeps(123, 0, 0, 0);
    OK(0x40702, S(path), 0, 0, 0, 0, 0);
    CHECK(r[0] == 123);
    leave_it(0x20);
}

/* ---- strings, a character at a time ---- */

/* The rest of the string, which OS_GSRead gives -> its length */
static u32 rest(char *to, u32 room)
{
    u32 n = 0;
    while (!call(0x26, r[0], 0, r[2], 0, 0, 0) && !SET && n < room) to[n++] = r[1];
    return n;
}
static void strings(void)
{
    static char text[1300], out[1300];
    static const u32 station[4][2] = { { 5, 0 }, { 5, 1 }, { 254, 128 }, { 0, 0 } };
    static const char *const as[8] = { "      5", "  1.005", "128.254", "      0", "5", "1.5", "128.254", "0" };
    u32 i, n = 0;
    for (i = 0; i < 1100; i++) text[n++] = 'a' + i % 26;
    mem_copy(text + n, "|!|A||<65>\r", 12);
    OK(0x25, S(text), 0, 0, 0, 0, 0);
    CHECK(r[1] == 'a');
    CHECK(rest(out, 1300) == 1103 && !mem_cmp(out, text, 1100));
    CHECK(out[1100] == (char)0x81 && out[1101] == '|' && out[1102] == 'A');
    CHECK(r[0] == S(text) + 1100 + 10);
    for (i = 0; i < 250; i++) text[i] = 'b';
    OK(OS_SetVarVal, S("Long$Value"), S(text), 250, 0, 4, 0);
    mem_copy(text, "<Long$Value>-<Long$Value><Long$Not>x y", 39);
    OK(0x25, S(text), 0, 1u << 29, 0, 0, 0);
    CHECK((n = rest(out, 1300)) == 502 && out[249] == 'b' && out[250] == '-' && out[501] == 'x');
    OK(OS_SetVarVal, S("Long$Value"), 0, ~0u, 0, 0, 0);
    OK(0x25, S("  \"a \"\"b\" c"), 0, 0, 0, 0, 0);
    CHECK((n = rest(out, 99)) == 4 && !mem_cmp(out, "a \"b", 4));
    OK(0x25, S("|A<65>"), 0, 1u << 30, 0, 0, 0);
    CHECK(rest(out, 99) == 3 && out[0] == '|' && out[2] == 'A');
    OK(0x25, S("a||b c"), 0, 3u << 30, 0, 0, 0);
    CHECK(rest(out, 99) == 6);
    for (i = 0; i < 8; i++) {
        u32 length = str_len(as[i]);
        OK(0xE9 + i / 4, S(station[i & 3]), S(out), 20, 0, 0, 0);
        CHECK(r[0] == S(out) && r[1] == S(out) + length && !mem_cmp(out, as[i], length + 1));
        CHECK(r[2] == 20 - length);
    }
    FAILS(0x1E4, 0xE9, S(station), S(out), 7, 0, 0, 0);
    OK(0xDC, 12345, S(out), 20, 0, 0, 0);       /* the free room is as this has it */
    CHECK(r[2] == 15);
}

/* ---- IIC_Control: the clock chip is device &A0 ---- */

static void iic(void)
{
    u8 b[4];
    char name[24];
    b[0] = 0x20;                                /* its RAM */
    OK(0x240, 0xA0, S(b), 1, 0, 0, 0);
    OK(0x240, 0xA1, S(b), 4, 0, 0, 0);
    for (u32 i = 0; i < 4; i++) {
        call(OS_Byte, 161, 0xD0 + i, 0, 0, 0, 0);       /* CMOS RAM &D0-&D3 are there */
        if (i) CHECK((r[2] & 0xFF) == b[i]);
    }
    /* Arculator acknowledges every address, so there is no error to see */
    OK(0x39, S("XIIC_Control"), S("XIIC_Control"), 0, 0, 0, 0);
    CHECK(r[0] == 0x20240);
    OK(0x38, 0x240, S(name), 24, 0, 0, 0);
    CHECK(!mem_cmp(name, "IIC_Control", 12));
}

/* ---- what a program that draws for itself reads ---- */

extern void line_at(u32 code, int x0, int y, int x1, u32 how, u32 *vars);
__asm__("line_at: stmfd sp!, {r4-r11, lr}\n mov r4, r0\n mov r0, r1\n mov r1, r2\n mov r2, r3\n"
        " ldr r3, [sp, #36]\n ldr r12, [sp, #40]\n swi 0x20016\n adr lr, 1f\n mov pc, r4\n"
        "1: teqp pc, #0\n mov r0, r0\n ldmfd sp!, {r4-r11, pc}\n");
static void vdu(const char *s, u32 n) { os(OS_WriteN, S(s), n, 0, 0); }
#define PIXEL(x, y) (OK(0x32, (x) * scale, (y) * 4, 0, 0, 0, 0), r[2])
static void drawing(void)
{
    static u32 wanted[] = { 166, 171, 148, 150, 153, 154, ~0u }, got[8];
    u32 scale, mask, *b, start, old, i;
    vdu("\26\14\22\0\1\22\0\202", 8);
    OK(OS_ReadModeVariable, ~0u, 3, 0, 0, 0, 0); mask = r[2];
    OK(OS_ReadModeVariable, ~0u, 4, 0, 0, 0, 0); scale = 1u << r[2];
    OK(0x31, S(wanted), S(got), 0, 0, 0, 0);
    CHECK(got[0] >= 0x03800000 && got[1] && !(got[1] & 63));
    b = (u32 *)got[1];
    /* two colours that fill words, whatever the mode; pixel = (old OR or) EOR eor */
    for (i = 0; i < 16; i += 2) CHECK((((0 | b[i]) ^ b[i + 1]) & mask) == (((mask | b[i]) ^ b[i + 1]) & mask));
    start = (b[0] ^ b[1]) & mask;
    CHECK((((b[16] ^ b[17])) & mask) != start);
    line_at(got[0], 10, 20, 30, 1, got);
    CHECK(PIXEL(10, 20) == start && PIXEL(30, 20) == start);
    CHECK(PIXEL(9, 20) != start && PIXEL(31, 20) != start && PIXEL(20, 21) != start);
    old = PIXEL(20, 21);
    line_at(got[0], 5, 21, 25, 2, got);         /* inverted */
    CHECK(PIXEL(20, 21) == (old ^ mask) && PIXEL(26, 21) == old);
    vdu("\22\3\1", 3);                        /* GCOL 3,1: EOR; the block follows */
    CHECK(!(b[0] & mask) && (b[1] & mask) == start);
    line_at(got[0], 10, 20, 12, 1, got);
    CHECK(PIXEL(11, 20) == 0 && PIXEL(13, 20) == start);
    line_at(got[0], 10, 20, 12, 3, got);
    CHECK(PIXEL(11, 20) == ((b[16] ^ b[17]) & mask));
    line_at(got[0], 10, 20, 12, 0, got);
    vdu("\22\0\7\22\0\200\14", 7);
}

/* ---- service calls ---- */

static u32 seen[2 + 5 + 5 * 100];               /* how many, one to claim and with what, and they */
extern u32 module[], module_end[], module_log[];
__asm__("module: .word 0, 0, 0, m_call - module, m_title - module, 0, 0, 0, 0, 0, 0\n"
        "m_title: .asciz \"OsTestSpy\"\n .align 2\n"
        "m_call: stmfd sp!, {r5, r6, lr}\n ldr r5, module_log\n ldr r6, [r5]\n cmp r6, #100\n"
        " addlt r6, r6, #1\n strlt r6, [r5]\n add r6, r6, r6, lsl #2\n add r6, r5, r6, lsl #2\n"
        " add r6, r6, #8\n stmia r6, {r0-r4}\n ldr r6, [r5, #4]\n teq r6, r1\n"
        " addeq r5, r5, #8\n ldmeqia r5, {r0-r4}\n ldmfd sp!, {r5, r6, pc}\n"
        "module_log: .word 0\nmodule_end:\n");
/* A module that names its calls itself */
extern u32 namer[], namer_end[];
__asm__("namer: .word 0, 0, 0, 0, n_title - namer, 0, 0, 0x5C200, n_swi - namer, 0, n_code - namer\n"
        "n_title: .asciz \"OsTestNamer\"\n .align 2\nn_swi: mov r0, r11\n mov pc, lr\n"
        "n_code: cmp r0, #0\n blt 2f\n mov r12, #'N'\n strb r12, [r1, r2]\n add r2, r2, #1\n"
        " mov r12, #'_'\n strb r12, [r1, r2]\n add r2, r2, #1\n add r12, r0, #'a'\n strb r12, [r1, r2]\n"
        " add r2, r2, #1\n mov pc, lr\n"
        "2: ldrb r12, [r1]\n teq r12, #'N'\n ldreqb r12, [r1, #1]\n teqeq r12, #'_'\n"
        " ldreqb r0, [r1, #2]\n subeq r0, r0, #'a'\n mov pc, lr\nnamer_end:\n");
static void names(void)
{
    char name[24];
    OK(OS_Module, 11, S(namer), S(namer_end) - S(namer), 0, 0, 0);
    OK(0x5C203, 0, 0, 0, 0, 0, 0);
    CHECK(r[0] == 3);
    OK(0x38, 0x5C203, S(name), 24, 0, 0, 0);
    CHECK(r[2] == 4 && !mem_cmp(name, "N_d", 4));
    OK(0x38, 0x7C203, S(name), 24, 0, 0, 0);
    CHECK(!mem_cmp(name, "XN_d", 5));
    OK(0x39, 0, S("N_e"), 0, 0, 0, 0);
    CHECK(r[0] == 0x5C204);
    OK(0x39, 0, S("XN_a"), 0, 0, 0, 0);
    CHECK(r[0] == 0x7C200);
    CHECK(call(0x39, 0, S("M_e"), 0, 0, 0, 0));
    OK(OS_Module, 4, S("OsTestNamer"), 0, 0, 0, 0);
}
/* The last call of service n, or 0 */
static u32 *saw(u32 n)
{
    for (u32 i = seen[0]; i; i--) if (seen[2 + 5 * i + 1] == n) return seen + 2 + 5 * i;
    return 0;
}
static void forget(u32 to_claim, u32 r0, u32 r2, u32 r3, u32 r4)
{
    seen[0] = 0; seen[1] = to_claim; seen[2] = r0; seen[3] = 0; seen[4] = r2; seen[5] = r3; seen[6] = r4;
}
static u32 line(const char *s) { return call(OS_CLI, S(s), 0, 0, 0, 0, 0); }
static u32 mode_now(void) { OK(OS_Byte, 135, 0, 0, 0, 0, 0); return r[2]; }
static u32 variable(u32 mode, u32 n) { OK(OS_ReadModeVariable, mode, n, 0, 0, 0, 0); return r[2]; }
static void services(void)
{
    static u32 vidc[] = { 0, 12, ~0u }, space[] = { 0, 12, 2, 24, 7, 128000, 12, 199, ~0u };
    u32 *s, was = mode_now(), error[2];
    module_log[0] = S(seen);
    OK(OS_Module, 11, S(module), S(module_end) - S(module), 0, 0, 0);
    forget(0, 0, 0, 0, 0);
    OK(OS_Byte, 99, 5, 6, 0, 0, 0);
    CHECK((s = saw(7)) && s[2] == 99 && s[3] == 5 && s[4] == 6);
    forget(7, 0, 99, 0x12, 0x34);
    OK(OS_Byte, 99, 5, 6, 0, 0, 0);
    CHECK(r[1] == 0x12 && r[2] == 0x34);
    forget(0, 0, 0, 0, 0);
    OK(OS_Word, 99, S(error), 0, 0, 0, 0);
    CHECK((s = saw(8)) && s[2] == 99 && s[3] == S(error));
    CHECK(line("Configure NoSuchThing 1") == 0xDC);
    CHECK((s = saw(0x28)) && !mem_cmp((void *)s[0], "NoSuchThing 1", 13));
    forget(0x28, ~0u, 0, 0, 0);
    CHECK(!line("Configure NoSuchThing 1"));
    forget(0x28, 2, 0, 0, 0);
    CHECK(line("Configure NoSuchThing 1") == 0xDC);
    forget(0x29, 0, 0, 0, 0);
    CHECK(!line("Status NoSuchThing"));
    forget(0, 0, 0, 0, 0);
    CHECK(call(OS_FSControl, 14, 99, 0, 0, 0, 0) == 0xF8);
    CHECK((s = saw(0x12)) && s[2] == 99);
    OK(0x3E, 0, 0, 0, 0, 0, 0);
    call(0x3E, r[0], 0, 0, 0, 0, 0);
    CHECK((s = saw(0x44)) && s[2] == 1);
    OK(0x3E, 1, 0, 0, 0, 0, 0);
    CHECK(r[0] == 1);
    call(OS_File, 5, S("adfs::0.$.Data"), 0, 0, 0, 0);
    CHECK(!saw(0x0C) == !saw(0x0B));

    OK(OS_Module, 3, S("SoundScheduler"), 0, 0, 0, 0);
    CHECK((s = saw(0x54)) && s[0] == 4);
    for (u32 i = 0; i < 2; i++) {               /* first that it ends */
        forget(0, 0, 0, 0, 0);
        OK(OS_Module, 3, S(i ? "SoundDMA" : "SoundChannels"), 0, 0, 0, 0);
        CHECK(seen[0] == 2 && seen[8] == 0x54 && seen[7] == (i ? 1 : 3) && seen[13] == 0x54 && seen[12] == (i ? 0 : 2));
    }
    OK(OS_Module, 3, S("FileSwitch"), 0, 0, 0, 0);
    CHECK(saw(0x40) != 0);
    forget(0x4D, 0, 0, 0, 0);
    os(0x100 + 22, 0, 0, 0, 0); os(OS_WriteC, 0, 0, 0, 0);
    CHECK(mode_now() == was);
    forget(0, 0, 0, 0, 0);
    os(0x100 + 22, 0, 0, 0, 0); os(OS_WriteC, 0, 0, 0, 0);
    CHECK(mode_now() == 0 && saw(0x4D) && (s = saw(0x46)) && !s[2]);
    call(0x3F, 40, 0, 0, 0, 0, 0);              /* OS_CheckModeValid */
    CHECK(SET && r[0] == ~0u && (s = saw(0x50)) && s[2] == 40 && saw(0x51));
    forget(0x50, 0, 40, S(vidc), S(space));
    OK(0x3F, 40, 0, 0, 0, 0, 0);
    CHECK(!SET && r[0] == 40);
    CHECK(variable(40, 2) == 24 && variable(40, 12) == 199 && variable(40, 11) == 639 && variable(40, 9) == 2);
    os(0x100 + 22, 0, 0, 0, 0); os(OS_WriteC, 40, 0, 0, 0);
    CHECK(mode_now() == 40 && variable(~0u, 12) == 199 && variable(~0u, 7) == 128000);
    os(0x100 + 30, 0, 0, 0, 0);
    os(0x100 + '*', 0, 0, 0, 0);
    os(0x100 + 30, 0, 0, 0, 0);
    OK(OS_Byte, 135, 0, 0, 0, 0, 0);
    CHECK(r[1] == '*');
    forget(0x51, 0, 3, 0, 0);
    call(0x3F, 41, 0, 0, 0, 0, 0);
    CHECK(SET && r[1] == 3);
    forget(0, 0, 0, 0, 0);
    os(0x100 + 22, 0, 0, 0, 0); os(OS_WriteC, was, 0, 0, 0);
    CHECK(mode_now() == was);

    OK(OS_ChangeEnvironment, 6, S(called), 0x2468, S(files) + 0, 0, 0);     /* an error */
    claim(1);
    error[0] = 0x1234; error[1] = 0x41;
    static char room[260];
    OK(OS_ChangeEnvironment, 6, S(called), 0x2468, S(room), 0, 0);
    if (!jump_set(back)) __asm__ volatile("mov r0, %0\n swi 0x2B\n" :: "r"(error) : "r0", "lr");
    CHECK(spy.count == 1 && *(u32 *)spy.r[0] == 0x1234 && (s = saw(6)) && *(u32 *)s[0] == 0x1234);
    leave_it(1);
    OK(OS_ChangeEnvironment, 6, handler(5), 0, 0, 0, 0);
    call(0x400C0, 200, 0x4B534154, S("OsTest"), 0, 0, 0);       /* Wimp_Initialise, CloseDown */
    error[0] = r[1];
    forget(0, 0, 0, 0, 0);
    call(0x400DD, error[0], 0x4B534154, 0, 0, 0, 0);
    CHECK((s = saw(0x53)) && !s[0] && s[2] == error[0]);
    OK(OS_Module, 4, S("OsTestSpy"), 0, 0, 0, 0);
}

/* ---- OS_Byte and OS_Word ---- */

static u32 byte_at(int line, u32 n, u32 x, u32 y)
{
    check(!call(OS_Byte, n, x, y, 0, 0, 0), line);
    return r[1];
}
#define byte(...) byte_at(__LINE__, __VA_ARGS__)
static void bytes(void)
{
    static const u8 flashing[] = { 19, 1, 17, 0xF0, 0, 0, 19, 1, 18, 0, 0xF0, 0 }, steady[] = { 19, 1, 16, 0, 0, 0xF0 };
    static u8 block[12], text[20];
    static u32 area[4];
    u32 was;
    byte(1, 77, 0);
    CHECK(byte(241, 0, 255) == 77);
    OK(OS_SetVarVal, S("Key$12"), S("old"), 3, 0, 0, 0);
    byte(18, 0, 0);
    CHECK(call(OS_ReadVarVal, S("Key$12"), S(text), 20, 0, 0, 0) == 0x124);
    byte(120, 0, 0);
    byte(118, 0, 0);
    os(OS_WriteN, S("\x1d\x34\x12\x78\x56"), 5, 0, 0);     /* the graphics origin */
    CHECK(byte(160, 12, 0) == 0x34 && r[2] == 0x12);
    CHECK(byte(160, 14, 0) == 0x78 && r[2] == 0x56);
    os(OS_WriteN, S("\x1d\0\0\0\0"), 5, 0, 0);
    byte(163, 242, 10);
    CHECK((byte(163, 242, 65) & 63) == 10);
    byte(163, 242, 0);
    CHECK((byte(163, 242, 65) & 63) == 8);
    was = byte(202, 0, 255);                    /* Caps Lock, then as it was */
    CHECK(r[2] == byte(203, 0, 255));
    byte(202, 0x10, 0xEF);
    CHECK((byte(202, 0, 0xFF) & 0x10) == 0x10);
    byte(202, 0, 0xEF);
    CHECK(!(byte(202, 0, 0xFF) & 0x10));
    byte(202, was, 0);
    CHECK(byte(202, 0, 0xFF) == was);
    os(0x100 + 23, 0, 0, 0, 0);
    os(0x100 + 1, 0, 0, 0, 0);
    CHECK(byte(218, 0, 0) == 0xF8 && !byte(218, 0, 0));
    CHECK(byte(243, 0, 255) == 5 || r[1] == 10);
    was = byte(9, 3, 0);
    CHECK(byte(195, 0, 255) == 3);
    byte(9, was, 0);
    was = byte(176, 0, 255);
    byte(19, 0, 0);
    CHECK(((was - byte(176, 0, 255)) & 0xFF) - 1 < 3);
    CHECK(byte(238, 0, 255) == 48 && byte(254, 0, 255) == 1);
    os(0x100 + 14, 0, 0, 0, 0);
    CHECK(byte(117, 0, 0) & 4);
    os(0x100 + 15, 0, 0, 0, 0);
    CHECK(!(byte(117, 0, 0) & 4));

    os(OS_WriteN, S(flashing), 12, 0, 0);
    OK(0x2F, 1, 16, 0, 0, 0, 0);                /* OS_ReadPalette */
    CHECK((r[2] & 0xF0F0F000) == 0xF000 && (r[3] & 0xF0F0F000) == 0xF00000);
    os(OS_WriteN, S(steady), 6, 0, 0);
    OK(0x2F, 1, 16, 0, 0, 0, 0);
    CHECK((r[2] & 0xF0F0F000) == 0xF0000000 && r[2] == r[3]);
    os(0x100 + 20, 0, 0, 0, 0);

    for (was = 0; was < 4; was++) byte(138, 0, "ok!\r"[was]);
    *(u32 *)area = S(text);
    block[0] = S(text); block[1] = S(text) >> 8; block[2] = 10; block[3] = ' '; block[4] = 126;
    OK(OS_Word, 0, S(block), 0, 0, 0, 0);
    CHECK(!SET && r[2] == 3 && !mem_cmp(text, "ok!\r", 4));
    os(OS_Plot, 69, 200, 300, 0);
    os(OS_Plot, 69, 40, 80, 0);
    OK(OS_Word, 13, S(block), 0, 0, 0, 0);
    CHECK(block[0] == 200 && block[2] == 44 && block[3] == 1 && block[4] == 40 && block[6] == 80);
    OK(OS_Word, 9, S(block + 4), 0, 0, 0, 0);
    CHECK(block[8] && block[8] != 255);
    block[4] = 255; block[5] = 255;
    OK(OS_Word, 9, S(block + 4), 0, 0, 0, 0);
    CHECK(block[8] == 255);
    OK(0x41, 1, 0, 0, 0, 0, 0);                 /* OS_ClaimScreenMemory */
    call(0x41, 0, 1024, 0, 0, 0, 0);
    if (!SET) {
        CHECK(r[2] > 0x01F00000 && r[2] < 0x02000000 && r[1] >= 1024);
        call(0x41, 0, 1024, 0, 0, 0, 0);
        CHECK(SET);
        OK(0x41, 1, 0, 0, 0, 0, 0);
    }
}

/* What the keys do: "OsTest keys", then a, Escape and b are pressed. */
/* ---- sprites, and the box round what has changed ---- */

typedef struct { u32 next; char name[12]; u32 words, rows, left, right, image, mask, mode; } sprite;
static u32 sprites[1000], before[1000];
static u32 op(u32 n, u32 name, u32 r3, u32 r4, u32 r5) { return call(OS_SpriteOp, 256 + n, S(sprites), name, r3, r4, r5); }
static sprite *find(const char *name) { CHECK(!op(24, S(name), 0, 0, 0)); return (sprite *)r[2]; }
static u8 *at(sprite *s, u32 plane, u32 x, u32 y) { return (u8 *)s + plane + y * (s->words + 1) * 4 + s->left / 8 + x; }
static sprite *make(const char *name, u32 w, u32 h)     /* 256 colours */
{
    sprite *s;
    u32 q[11] = { 256 + 15, S(sprites), S(name), 0, w, h, 15 };
    CHECK(!swi(OS_SpriteOp, q));
    s = find(name);
    for (u32 y = 0; y < h; y++) for (u32 x = 0; x < w; x++) *at(s, s->image, x, y) = 1 + x + 16 * y;
    return s;
}
static void operations(void)
{
    static const u32 scale[4] = { 2, 2, 1, 1 };
    static const u8 full[] = { 23, 224, 255, 255, 255, 255, 255, 255, 255, 255 };
    sprite *s, *t;
    u32 i, planes;
    const int *box;
    sprites[0] = sizeof sprites; sprites[2] = 16;
    CHECK(!op(9, 0, 0, 0, 0));
    s = make("one", 10, 4);
    make("other", 3, 2);
    for (planes = 0; planes < 2; planes++) {
        if (planes) { CHECK(!op(29, S("one"), 0, 0, 0)); *at(s, s->mask, 9, 3) = 0; }
        mem_copy(before, sprites, sizeof before);
        CHECK(!op(31, S("one"), 1, 0, 0));
        CHECK(s->rows == 4 && *at(s, s->image, 2, 2) == 35 && !*at(s, s->image, 2, 3) && *at(s, s->image, 2, 4) == 51);
        CHECK(!planes || (*at(s, s->mask, 2, 2) == 255 && !*at(s, s->mask, 2, 3) && !*at(s, s->mask, 9, 4)));
        CHECK(!op(32, S("one"), 1, 0, 0) && !mem_cmp(before, sprites, sprites[3]));
        CHECK(!op(45, S("one"), 10, 0, 0) && !op(45, S("one"), 0, 0, 0) && !op(45, S("one"), 4, 0, 0));
        CHECK(s->words == 3 && s->right == 7 && !*at(s, s->image, 0, 3) && *at(s, s->image, 3, 3) == 51);
        CHECK(!*at(s, s->image, 4, 3) && *at(s, s->image, 5, 3) == 52 && *at(s, s->image, 11, 3) == 58 && !*at(s, s->image, 12, 3));
        CHECK(!planes || (*at(s, s->mask, 1, 0) == 255 && !*at(s, s->mask, 4, 0) && !*at(s, s->mask, 11, 3)));
        CHECK(!op(46, S("one"), 4, 0, 0) && !op(46, S("one"), 0, 0, 0) && !op(46, S("one"), 10, 0, 0));
        CHECK(planes || !mem_cmp(before, sprites, sprites[3]));      /* the end of a mask row may differ */
    }
    CHECK(op(31, S("one"), 5, 0, 0) && op(32, S("one"), 4, 0, 0) && op(45, S("one"), 11, 0, 0) && op(46, S("one"), 10, 0, 0));
    s->left = 8;
    CHECK(!op(54, S("one"), 0, 0, 0));
    CHECK(!s->left && s->words == 2 && s->right == 7 && *at(s, s->image, 0, 1) == 18 && *at(s, s->image, 8, 3) == 58);
    CHECK(op(35, S("other"), S("one"), 0, 0) == 0x8B);
    make("wide", 4, 2);
    CHECK(!op(35, S("other"), S("wide"), 0, 0) && sprites[1] == 2);
    t = find("other");
    CHECK(t->words == 1 && t->right == 23 && *at(t, t->image, 2, 1) == 19 && *at(t, t->image, 3, 1) == 17 && *at(t, t->image, 6, 0) == 4);
    s = make("under", 7, 3);
    CHECK(!op(29, S("under"), 0, 0, 0) && !op(35, S("other"), S("under"), 1, 0) && sprites[1] == 2);
    t = find("other");
    CHECK(t->rows == 4 && t->mask != t->image && *at(t, t->image, 6, 1) == 20 && *at(t, t->image, 6, 2) == 7 && *at(t, t->image, 0, 4) == 33);
    for (i = 0; i < 5 && *at(t, t->mask, 6, i) == 255; i++) ;
    CHECK(i == 5);
    CHECK(op(25, S("gone"), 0, 0, 0) == 0x86 && op(35, S("one"), S("gone"), 0, 0) == 0x86);
    /* the pointer: of 4 colours, with a palette */
    {
        u32 q[11] = { 256 + 15, S(sprites), S("arrow"), 1, 8, 8, 1 };
        CHECK(!swi(OS_SpriteOp, q));
        t = find("arrow");
        ((u32 *)t)[11 + 2] = ((u32 *)t)[11 + 3] = 0x4080C000;
        CHECK(!op(36, S("arrow"), 2, 1, 1));
        OK(OS_Byte, 106, 127, 0, 0, 0, 0);
        CHECK((r[1] & 0x7F) == 2);
        OK(0x2F, 1, 25, 0, 0, 0, 0);                /* OS_ReadPalette */
        CHECK((r[2] & 0xF0F0F000) == 0x4080C000);
        os(OS_Byte, 106, 0, 0, 0);
    }
    for (i = 0; i < sizeof full; i++) os(OS_WriteC, full[i], 0, 0, 0);
    os(0x5A, 1, 0, 0, 0);                       /* OS_ChangedBox */
    OK(0x5A, 2, 0, 0, 0, 0, 0);
    CHECK(r[0] == 1);
    {
        u32 q[11] = { 256 + 51, 224, 0, 400, 400, 0, S(scale) };
        CHECK(!swi(OS_SpriteOp, q));
    }
    OK(0x5A, ~0u, 0, 0, 0, 0, 0);
    box = (const int *)r[1];
    CHECK(box[0] == 1 && box[1] == 200 && box[2] == 100 && box[3] == 215 && box[4] == 115);
    OK(OS_ReadPoint, 430, 460, 0, 0, 0, 0);
    CHECK(r[2]);
    OK(OS_ReadPoint, 432, 460, 0, 0, 0, 0);
    CHECK(!r[2]);
    os(0x5A, 2, 0, 0, 0);
    CHECK(box[1] > box[3]);
    os(OS_Plot, 4, 200, 200, 0);
    os(OS_Plot, 101, 299, 299, 0);
    CHECK(box[1] == 100 && box[2] == 50 && box[3] == 149 && box[4] == 74);
    os(0x100 + 31, 0, 0, 0, 0);
    os(0x100 + 3, 0, 0, 0, 0);
    os(0x100 + 1, 0, 0, 0, 0);
    os(OS_WriteC, 'X', 0, 0, 0);
    CHECK(box[1] == 24 && box[2] == 50 && box[3] == 149 && box[4] == 247);
    os(0x5A, 2, 0, 0, 0);
    call(OS_SpriteOp, 256 + 34, S(sprites), S("arrow"), 640, 512, 0);
    CHECK(box[1] == 320 && box[2] == 128 && box[3] >= 327 && box[3] <= 335 && box[4] >= 135);
    os(0x5A, 0, 0, 0, 0);
    os(0x5A, 2, 0, 0, 0);
    os(OS_WriteC, 'Y', 0, 0, 0);
    CHECK(box[1] > box[3]);
    /* OS_PrettyPrint with the words of the ROM */
    os(0x100 + 31, 0, 0, 0, 0);
    os(0x100 + 0, 0, 0, 0, 0);
    os(0x100 + 1, 0, 0, 0, 0);
    OK(0x44, S("a\033\001\033\047"), 0, S("Me"), 0, 0, 0);       /* aSyntax: *Medisc */
    for (i = 0; i < 16; i++) {
        os(0x100 + 31, 0, 0, 0, 0);
        os(0x100 + i, 0, 0, 0, 0);
        os(0x100 + 1, 0, 0, 0, 0);
        OK(OS_Byte, 135, 0, 0, 0, 0, 0);
        CHECK((char)r[1] == "aSyntax: *Medisc"[i]);
    }
}

static int key_test(void)
{
    static u32 c;
    claim(0x10);
    byte(14, 2, 0);
    c = os(OS_ReadC, 0, 0, 0, 0);
    CHECK(c == 'a' && spy.count == 1 && spy.r[0] == 2 && !spy.r[1] && spy.r[2] == 'a');
    byte(13, 2, 0);
    byte(14, 6, 0);
    spy.count = 0;
    while (!spy.count) os(OS_Byte, 19, 0, 0, 0);
    CHECK(spy.r[0] == 6);
    OK(OS_ReadEscapeState, 0, 0, 0, 0, 0, 0);
    CHECK(SET);
    byte(126, 0, 0);
    byte(13, 6, 0);
    leave_it(0x10);
    byte(201, 1, 0);
    OK(OS_Byte, 129, 200, 0, 0, 0, 0);           /* the keyboard is off for two seconds */
    CHECK((r[2] & 0xFF) == 255);
    byte(201, 0, 0);
    return 0;
}

int main(void)
{
    char *line_, *p;
    OK(OS_GetEnv, 0, 0, 0, 0, 0, 0);
    for (p = line_ = (char *)r[0]; *p; p++) if (*p == ' ') { key_test(); goto done; }
    handlers();
    modules();
    files();
    code();
    vectors();
    services();
    names();
    strings();
    iic();
    drawing();
    bytes();
    operations();
done:
    os(OS_WriteC, 12, 0, 0, 0);                  /* what it drew */
    for (u32 i = 0; i < bad && i < 20; i++) {
        os(OS_Write0, (u32)"Wrong at line ", 0, 0, 0);
        number(lines[i]);
        os(OS_NewLine, 0, 0, 0, 0);
    }
        os(OS_Write0, (u32)"System: ", 0, 0, 0);
    number(good);
    os(OS_Write0, (u32)" right, ", 0, 0, 0);
    number(bad);
    os(OS_Write0, (u32)" wrong", 0, 0, 0);
    os(OS_NewLine, 0, 0, 0, 0);
    return 0;
}
