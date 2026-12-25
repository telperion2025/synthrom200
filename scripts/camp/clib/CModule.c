/* SPDX-License-Identifier: Apache-2.0
 * CModule.c - a module in C: it is called in SVC mode, and runs as a program. */
#pragma GCC visibility push(hidden)
#include "check.h"

static char *kept;
int module_start(void)
{
    kept = malloc(100);
    if (kept) strcpy(kept, "kept in the module area");
    return !kept;
}
static void ended(void) { puts("the end of CModRun"); }
os_error *module_command(const char *tail, int count)
{
    static os_error e = { 0x123456, "An error from CModule" };
    volatile double x = 2;
    char s[40];
    good = wrong = 0;
    TEXT(kept, "kept in the module area");
    CHECK((u32)kept >= 0x1800000);
    sprintf(s, "%d %.3f", 42, D(sqrt(x)));
    TEXT(s, "42 1.414");
    CHECK(x * 1.5 == 3.0);
    CHECK(deep(4) == 10 && _kernel_getenv("CMod$None", s, 40));
    kept = realloc(kept, 200);
    TEXT(kept, "kept in the module area");
    if (count && !strncmp(tail, "error", 5)) return &e;
    passed("C module calls");
    return 0;
}
int module_main(int argc, char **argv)
{
    char *p = malloc(1000);
    good = wrong = 0;
    CHECK(argc == 2 && !strcmp(argv[1], "one"));
    CHECK((u32)p >= 0x1800000 && deep(100) == 5050);
    free(p);
    TEXT(kept, "kept in the module area");
    atexit(ended);
    return passed("C module program");
}
