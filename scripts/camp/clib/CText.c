/* SPDX-License-Identifier: Apache-2.0
 * CText.c - text, characters, numbers, memory, sorting, and printf to text. */
#include "check.h"

static int order(const void *a, const void *b) { return *(const int *)a - *(const int *)b; }
static int order_text(const void *a, const void *b) { return strcmp(a, b); }
static char t[400];
#define F(want, ...) (sprintf(t, __VA_ARGS__), TEXT(t, want))

static void strings(void)
{
    char b[40];
    char *p;
    CHECK(strlen("") == 0 && strlen("abcdefg") == 7);
    TEXT(strcpy(b, "one"), "one");
    TEXT(strcat(b, " two"), "one two");
    TEXT(strncat(b, " three", 3), "one two th");
    memset(b, 'x', 20);
    strncpy(b, "ab", 5);
    CHECK(b[0] == 'a' && b[2] == 0 && b[4] == 0 && b[5] == 'x');
    CHECK(strcmp("a", "b") < 0 && strcmp("b", "a") > 0 && strcmp("ab", "ab") == 0);
    CHECK(strcmp("\xFF", "a") > 0 && strcmp("a", "") > 0);
    CHECK(strncmp("abcd", "abxx", 2) == 0 && strncmp("abc", "abx", 3) < 0);
    CHECK(memcmp("a\0b", "a\0c", 3) < 0 && memcmp("abc", "abd", 2) == 0);
    strcpy(b, "0123456789");
    memmove(b + 2, b, 6);
    TEXT(b, "0101234589");
    strcpy(b, "0123456789");
    memmove(b, b + 3, 6);
    TEXT(b, "3456786789");
    TEXT(strchr("hello", 'l'), "llo");
    TEXT(strrchr("hello", 'l'), "lo");
    CHECK(!strchr("hello", 'z') && *strchr("hello", 0) == 0);
    TEXT(memchr("hello", 'e', 5), "ello");
    CHECK(!memchr("hello", 'o', 4));
    TEXT(strstr("one two three", "two"), "two three");
    CHECK(!strstr("one", "ones"));
    CHECK(strspn("aabbc", "ab") == 4 && strcspn("aabbc", "c") == 4);
    TEXT(strpbrk("one, two", " ,"), ", two");
    strcpy(b, "  a, b ,,c ");
    TEXT(strtok(b, " ,"), "a");
    TEXT(strtok(NULL, " ,"), "b");
    TEXT(strtok(NULL, " ,"), "c");
    p = strtok(NULL, " ,");
    CHECK(!p);
    CHECK(strxfrm(b, "abc", 10) == 3 && strcoll("a", "b") < 0);
}
static void characters(void)
{
    int c, n[13] = { 0 };
    for (c = 0; c < 256; c++) {
        n[0] += !!isalnum(c); n[1] += !!isalpha(c); n[2] += !!iscntrl(c); n[3] += !!isdigit(c);
        n[4] += !!isgraph(c); n[5] += !!islower(c); n[6] += !!isprint(c); n[7] += !!ispunct(c);
        n[8] += !!isspace(c); n[9] += !!isupper(c); n[10] += !!isxdigit(c);
        n[11] += tolower(c) != c; n[12] += toupper(c) != c;
    }
    CHECK(n[0] == 62 && n[1] == 52 && n[2] == 33 && n[3] == 10 && n[4] == 94 && n[5] == 26);
    CHECK(n[6] == 95 && n[7] == 32 && n[8] == 6 && n[9] == 26 && n[10] == 22);
    CHECK(n[11] == 26 && n[12] == 26 && tolower('Q') == 'q' && toupper('q') == 'Q');
}
static void numbers(void)
{
    char *end;
    div_t d;
    CHECK(atoi(" -123x") == -123 && atoi("") == 0);
    CHECK(strtol("0x1Fg", &end, 0) == 31 && *end == 'g');
    CHECK(strtol("077", &end, 0) == 63 && !*end);
    CHECK(strtol("zz", &end, 36) == 35 * 36 + 35);
    CHECK(strtol("  q", &end, 10) == 0 && *end == ' ');
    errno = 0;
    CHECK(strtol("99999999999", 0, 10) == 0x7FFFFFFF && errno == ERANGE);
    errno = 0;
    CHECK(strtol("-2147483648", 0, 10) == (long)0x80000000 && errno == 0);
    CHECK(strtoul("4294967295", 0, 10) == 0xFFFFFFFF && errno == 0);
    CHECK(strtoul("4294967296", 0, 10) == 0xFFFFFFFF && errno == ERANGE);
    CHECK(abs(-5) == 5 && 100 / atoi("7") == 14 && -100 % atoi("7") == -2);
    CHECK(_kernel_udiv10(12345) == 1234 && _kernel_urem(7, 100) == 2);
    d = div(-17, 5);
    CHECK(d.quot == -3 && d.rem == -2);
    srand(1);
    {
        int a = rand(), b = rand();
        srand(1);
        CHECK(a != b && a >= 0 && b >= 0 && rand() == a);
    }
}
static void sorting(void)
{
    static int a[300];
    char names[5][8] = { "pear", "fig", "apple", "plum", "cherry" };
    int i, ok = 1, key;
    u32 sum = 0, after = 0;
    for (i = 0; i < 300; i++) sum += a[i] = rand() % 1000;
    qsort(a, 300, sizeof *a, order);
    for (i = 0; i < 300; i++) { after += a[i]; if (i && a[i - 1] > a[i]) ok = 0; }
    CHECK(ok && sum == after);
    key = a[123];
    {
        int *p = bsearch(&key, a, 300, sizeof *a, order);
        CHECK(p && *p == key);
        key = 5000;
        CHECK(!bsearch(&key, a, 300, sizeof *a, order));
    }
    qsort(names, 5, 8, order_text);
    CHECK(!strcmp(names[0], "apple") && !strcmp(names[1], "cherry") && !strcmp(names[4], "plum"));
}
static void memory(void)
{
    char *p[60];
    int i, j, ok = 1;
    for (j = 0; j < 4; j++) {
        for (i = 0; i < 60; i++) {
            p[i] = malloc(i * 37 % 500 + 1);
            if (!p[i] || (u32)p[i] & 7) { ok = 0; break; }
            memset(p[i], i, i * 37 % 500 + 1);
        }
        for (i = 0; i < 60; i++) if (p[i][0] != i || p[i][i * 37 % 500] != i) ok = 0;
        for (i = j & 1; i < 60; i += 2) free(p[i]);
        for (i = !(j & 1); i < 60; i += 2) free(p[i]);
    }
    CHECK(ok);
    p[0] = malloc(10);
    strcpy(p[0], "remember");
    p[0] = realloc(p[0], 5000);
    TEXT(p[0], "remember");
    p[1] = calloc(100, 4);
    for (i = 0, ok = 1; i < 400; i++) if (p[1][i]) ok = 0;
    CHECK(ok);
    p[0] = realloc(p[0], 20);
    TEXT(p[0], "remember");
    free(p[0]);
    free(p[1]);
    p[2] = malloc(100000);
    CHECK(p[2] != 0);
    free(p[2]);
    CHECK(malloc(0x10000000) == 0);
    p[3] = malloc(100000);
    CHECK(p[3] == p[2]);
}
static void format(void)
{
    int n;
    F("42|   42|42   |00042|+42| 42", "%d|%5d|%-5d|%05d|%+d|% d", 42, 42, 42, 42, 42, 42);
    F("-7|  -07|-0007|-007", "%d|%5.2d|%05d|%.3d", -7, -7, -7, -7);
    F("ff|FF|0xff|0XFF|377|0377", "%x|%X|%#x|%#X|%o|%#o", 255, 255, 255, 255, 255, 255);
    F("4294967295|-2147483648", "%u|%d", -1, 0x80000000);
    F("[]|[0]|[a]|[  b]|[c  ]", "[%.0d]|[%d]|[%c]|[%3c]|[%-3c]", 0, 0, 'a', 'b', 'c');
    F("abc|  abc|abc  |ab|   ab", "%s|%5s|%-5s|%.2s|%5.2s", "abc", "abc", "abc", "abc", "abc");
    F("    7|7    |00007", "%*d|%-*d|%.*d", 5, 7, 5, 7, 5, 7);
    F("100%|-1|65535", "%d%%|%hd|%hu", 100, 0xFFFF, 0xFFFF);
    F("00008000", "%p", (void *)0x8000);
    F("abcde", "abc%nde", &n);
    CHECK(n == 3);
    CHECK(sprintf(t, "%s", "12345") == 5);
}
static void scanning(void)
{
    int a = 0, b = 0, n = 0;
    char s[20], c;
    short h = 0;
    CHECK(sscanf("12 -34", "%d%d", &a, &b) == 2 && a == 12 && b == -34);
    CHECK(sscanf("0x1F 017 99", "%i %i %x", &a, &b, &n) == 3 && a == 31 && b == 15 && n == 0x99);
    CHECK(sscanf("12345", "%2d%3d", &a, &b) == 2 && a == 12 && b == 345);
    CHECK(sscanf("word next", "%s%c%n", s, &c, &n) == 2 && c == ' ' && n == 5);
    TEXT(s, "word");
    CHECK(sscanf("abc123", "%[a-z]%d", s, &a) == 2 && a == 123);
    TEXT(s, "abc");
    CHECK(sscanf("key = value", "%[^= ] = %3s", s, s + 10) == 2);
    TEXT(s + 10, "val");
    CHECK(sscanf("5,6", "%d,%*d%n", &a, &n) == 1 && a == 5 && n == 3);
    CHECK(sscanf("", "%d", &a) == EOF && sscanf("x", "%d", &a) == 0);
    CHECK(sscanf("-9", "%hd", &h) == 1 && h == -9);
    CHECK(sscanf("0", "%i", &a) == 1 && a == 0);
}
static void times(void)
{
    time_t at = 0x20000000, now;
    struct tm m = *gmtime(&at);
    TEXT(asctime(&m), "Mon Jan  5 18:48:32 1987\n");
    CHECK(mktime(&m) == at && m.yday == 4);
    strftime(t, 100, "%a %A %b %B %d %H %I %j %m %M %p %S %U %w %W %y %Y %%", &m);
    TEXT(t, "Mon Monday Jan January 05 18 06 005 01 48 PM 32 01 1 01 87 1987 %");
    m.mon = 13;                         /* February of the next year */
    m.mday = 30;
    CHECK(mktime(&m) != (time_t)-1 && m.year == 88 && m.mon == 2 && m.mday == 1 && m.wday == 2);
    now = time(&at);
    CHECK(now == at);
    CHECK(strftime(t, 3, "%Y", &m) == 0);
}
int main(void)
{
    strings();
    characters();
    numbers();
    sorting();
    memory();
    format();
    scanning();
    times();
    return passed("C text");
}
