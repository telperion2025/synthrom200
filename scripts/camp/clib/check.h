/* SPDX-License-Identifier: Apache-2.0
 * check.h - counts what is right, and shows what is not. */
#include "clib.h"
static int good, wrong;
static void failed(const char *what, int line)
{
    if (wrong++ < 12) printf("%d: %s\n", line, what);
}
static void text(const char *got, const char *want, int line)
{
    if (got && !strcmp(got, want)) good++;
    else { failed(want, line); printf("  got %s\n", got ? got : "nothing"); }
}
#define CHECK(x) ((x) ? (void)good++ : failed(#x, __LINE__))
#define TEXT(got, want) text(got, want, __LINE__)
static int passed(const char *name)
{
    if (wrong) printf("%s: %d wrong\n", name, wrong);
    else printf("%s passed %d\n", name, good);
    return wrong != 0;
}
