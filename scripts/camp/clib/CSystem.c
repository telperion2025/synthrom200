/* SPDX-License-Identifier: Apache-2.0
 * CSystem.c - signals, jumps, the stack, the end of a program, commands, and
 * the calls that are independent of the language.
 *
 * It calls itself: "CSystem child" and so on. */
#include "check.h"

static jmp_buf place;
static int caught, times_;
static void note(int n) { caught = n; times_++; }
static void jump(int n) { caught = n; longjmp(place, n); }

static void signals(void)
{
    volatile int n;
    CHECK(signal(SIGUSR1, note) == SIG_DFL && raise(SIGUSR1) == 0 && caught == SIGUSR1);
    CHECK(signal(SIGUSR1, SIG_IGN) == SIG_DFL && raise(SIGUSR1) == 0 && times_ == 1);
    CHECK(signal(SIGUSR1, SIG_DFL) == SIG_IGN && signal(99, note) == SIG_ERR);
    signal(SIGSEGV, jump);
    n = setjmp(place);
    if (!n) *(volatile int *)0x3000000 = 1;
    CHECK(n == SIGSEGV);
    signal(SIGILL, jump);
    n = setjmp(place);
    if (!n) __asm__(".word 0xE7F000F0");
    CHECK(n == SIGILL);
    signal(SIGOSERROR, jump);
    n = setjmp(place);
    if (!n) __asm__("swi 0x2B" : : : "r0");     /* whatever r0 is */
    CHECK(n == SIGOSERROR || n == SIGSEGV);
    signal(SIGSEGV, SIG_DFL);
}
static int recurse(int n) { return n ? deep(20) + recurse(n - 1) : (longjmp(place, 7), 0); }
static void stack(void)
{
    int n;
    CHECK(deep(300) == 45150);                  /* more than 16K, twice */
    CHECK(deep(300) == 45150 && large(3) == 3);
    n = setjmp(place);
    if (!n) recurse(100);
    CHECK(n == 7 && deep(100) == 5050);
}
static void calls(void)
{
    regs r;
    int carry = 0;
    char s[60];
    static os_error e = { 0x123456, "my error" };
    r.r[0] = 0x32;
    CHECK(_kernel_swi(0xFF, &r, &r) != 0);      /* OS_...: there is none */
    CHECK(_kernel_last_oserror() != 0);
    r.r[0] = 1; r.r[1] = (int)"99 ";
    CHECK(!_kernel_swi(0x21, &r, &r) && r.r[2] == 99);          /* OS_ReadUnsigned */
    CHECK((_kernel_osbyte(0x81, 0, 255) & 255) < 255);
    r.r[0] = 0x81; r.r[1] = 0; r.r[2] = 0;
    CHECK(!_kernel_swi_c(6, &r, &r, &carry));
    CHECK(!_kernel_setenv("CTest$Name", "a value") && !strcmp(getenv("CTest$Name"), "a value"));
    CHECK(!_kernel_getenv("CTest$Name", s, 60) && !strcmp(s, "a value"));
    _kernel_setenv("CTest$Name", 0);
    CHECK(!getenv("CTest$Name"));
    CHECK(_kernel_oscli("Set CTest$Name x") == 1 && _kernel_oscli("NoSuchCommand") == -2);
    TEXT(_kernel_last_oserror()->errmess, "Unknown command");
    CHECK(!strncmp(_kernel_command_string(), "CSystem", 7));
    CHECK(!_kernel_irqs_disabled() && !_kernel_escape_seen());
    signal(SIGOSERROR, jump);
    if (!setjmp(place)) _kernel_raise_error(&e);
    TEXT(_kernel_last_oserror()->errmess, "my error");
    errno = 0;
    CHECK(caught == SIGOSERROR);
}
static void commands(void)
{
    static int keep = 1234;
    char *p = malloc(3000);
    memset(p, 77, 3000);
    CHECK(system(NULL) == 1);
    CHECK(system("Set CTest$Name y") == 0 && !strcmp(getenv("CTest$Name"), "y"));
    CHECK(system("CSystem child one") == 0);
    TEXT(getenv("CTest$Child"), "one");
    CHECK(system("CSystem fail") != 0);
    CHECK(keep == 1234 && p[0] == 77 && p[2999] == 77);
    signal(SIGUSR2, note);
    CHECK(raise(SIGUSR2) == 0 && caught == SIGUSR2);
    _kernel_setenv("CTest$Child", 0);
    _kernel_setenv("CTest$Name", 0);
    free(p);
}
static void last(void) { puts("last"); }
static void first(void) { puts("first at the end"); }
int main(int argc, char **argv)
{
    if (argc > 1 && !strcmp(argv[1], "child")) {
        char *p = malloc(200000);               /* where its parent was */
        if (p) memset(p, 0, 200000);
        _kernel_setenv("CTest$Child", p ? argv[2] : "no memory");
        return 0;
    }
    if (argc > 1 && !strcmp(argv[1], "fail")) *(volatile int *)0x3000000 = 1;
    if (argc > 1 && !strcmp(argv[1], "abort")) abort();
    if (argc > 1 && !strcmp(argv[1], "error")) { __asm__("swi 0x2FF"); return 0; }
    if (argc > 1 && !strcmp(argv[1], "keys")) {
        char s[40];
        int n = 0;
        printf("Name? ");
        TEXT(fgets(s, 40, stdin), "some text\n");
        CHECK(scanf("%d", &n) == 1 && n == 17);
        return passed("C keys");
    }
    signals();
    stack();
    calls();
    commands();
    atexit(last);
    atexit(first);
    passed("C system");
    exit(0);
}
