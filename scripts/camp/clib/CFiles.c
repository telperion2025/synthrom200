/* SPDX-License-Identifier: Apache-2.0
 * CFiles.c - files: this one needs a disc it may write to. */
#include "check.h"

static char t[6000];
static void write_file(const char *name, const char *text_)
{
    FILE *f = fopen(name, "w");
    if (f) { fputs(text_, f); fclose(f); }
}
static const char *read_file(const char *name)
{
    FILE *f = fopen(name, "r");
    size_t n;
    if (!f) return 0;
    n = fread(t, 1, sizeof t - 1, f);
    t[n] = 0;
    fclose(f);
    return t;
}
static u32 type(const char *name)
{
    u32 b[4] = { 0 };
    return _kernel_osfile(17, name, b) == 1 ? b[0] >> 8 & 0xFFF : 0;
}

static void lines(void)
{
    FILE *f;
    char s[20];
    int c, n = 0;
    CHECK(!fopen("None", "r") && !fopen("None", "r+"));
    write_file("Lines", "one\ntwo\n\nlast");
    CHECK(type("Lines") == 0xFFF);
    f = fopen("Lines", "r");
    CHECK(f != 0);
    TEXT(fgets(s, 20, f), "one\n");
    TEXT(fgets(s, 3, f), "tw");
    CHECK(getc(f) == 'o' && ftell(f) == 7);
    CHECK(ungetc('x', f) == 'x' && fgetc(f) == 'x' && fgetc(f) == '\n');
    TEXT(fgets(s, 20, f), "\n");
    TEXT(fgets(s, 20, f), "last");
    CHECK(feof(f) && !fgets(s, 20, f) && !ferror(f));
    rewind(f);
    CHECK(!feof(f));
    while ((c = getc(f)) != EOF) n += c;
    CHECK(n == 1134 && feof(f) && ftell(f) == 13);
    CHECK(fputc('a', f) == EOF && ferror(f));
    clearerr(f);
    CHECK(!ferror(f) && fclose(f) == 0);
}
static void places(void)
{
    FILE *f = fopen("Places", "wb+");
    int i, ok = 1;
    long at;
    CHECK(f != 0);
    for (i = 0; i < 1500; i++) { int v = i * 7; fwrite(&v, 4, 1, f); }
    CHECK(ftell(f) == 6000 && fflush(f) == 0);
    for (i = 1499; i >= 0; i -= 400) {
        int v = 0;
        fseek(f, i * 4, 0);
        if (fread(&v, 4, 1, f) != 1 || v != i * 7) ok = 0;
    }
    CHECK(ok);
    fseek(f, 100, 0);
    fwrite("HERE", 1, 4, f);
    fseek(f, -2, 1);
    CHECK(getc(f) == 'R' && getc(f) == 'E');
    fgetpos(f, &at);
    CHECK(at == 104);
    fseek(f, -8, 2);
    fread(&i, 4, 1, f);
    CHECK(i == 1498 * 7);
    fseek(f, 0, 2);
    CHECK(ftell(f) == 6000 && getc(f) == EOF);
    fsetpos(f, &at);
    fread(&i, 4, 1, f);
    CHECK(i == 26 * 7);
    CHECK(fclose(f) == 0 && type("Places") == 0xFFD);
    f = fopen("Places", "rb");
    setvbuf(f, 0, 0x400, 0);                    /* no buffer */
    fseek(f, 100, 0);
    CHECK(getc(f) == 'H' && getc(f) == 'E' && fread(t, 1, 5000, f) == 5000 && t[0] == 'R');
    CHECK(fread(t, 100, 100, f) == 8);
    fclose(f);
}
static void changes(void)
{
    FILE *f;
    char name[60];
    int a;
    write_file("Add", "begin\n");
    f = fopen("Add", "a");
    fprintf(f, "%d%s", 42, " more\n");
    fclose(f);
    TEXT(read_file("Add"), "begin\n42 more\n");
    f = fopen("Add", "r+");
    putc('B', f);
    fseek(f, 0, 1);
    CHECK(fscanf(f, "egin %d", &a) == 1 && a == 42);
    fclose(f);
    CHECK(read_file("Add") && t[0] == 'B' && t[1] == 'e');
    f = freopen("Add", "w", fopen("Lines", "r"));
    setvbuf(f, 0, 0x200, 0);                    /* by lines */
    fputs("a line\nand", f);
    TEXT(read_file("Lines"), "one\ntwo\n\nlast");
    fclose(f);
    TEXT(read_file("Add"), "a line\nand");
    CHECK(rename("Add", "Added") == 0 && !read_file("Add") && read_file("Added"));
    CHECK(remove("Added") == 0 && remove("Added") != 0 && !read_file("Added"));
    f = tmpfile();
    CHECK(f && fputs("temporary", f) != EOF);
    rewind(f);
    CHECK(fgetc(f) == 't' && fclose(f) == 0);
    tmpnam(name);
    CHECK(name[0] && !read_file(name));
}
static void many(void)
{
    FILE *f[20];
    int i, n = 0;
    for (i = 0; i < 13; i++) if ((f[n] = fopen("Lines", "r"))) n++;
    CHECK(n == 13 && !fopen("Lines", "r"));
    for (i = 0; i < n; i++) if (getc(f[i]) != 'o') n = 0;
    CHECK(n == 13);
    for (i = 0; i < n; i++) fclose(f[i]);
}
static void kernel(void)
{
    u32 b[5] = { (u32)t, 5, 4, 0, 0 };
    int h = _kernel_osfind(0x40, "Lines");
    CHECK(h > 0 && _kernel_osbget(h) == 'o' && _kernel_osargs(0, h, 0) == 1);
    CHECK(_kernel_osargs(2, h, 0) == 13);
    CHECK(_kernel_osgbpb(3, h, b) == 0 && !memcmp(t, "two\n\n", 5) && b[1] == 0);
    b[0] = (u32)t; b[1] = 100; b[2] = 9;
    CHECK(_kernel_osgbpb(3, h, b) == -1 && b[1] == 96 && _kernel_osbget(h) == -1);
    CHECK(_kernel_osfind(0, (char *)h) >= 0 && _kernel_osbget(h) == -2);
    CHECK(_kernel_last_oserror() != 0 && _kernel_last_oserror() == 0);
    CHECK(remove("Lines") == 0 && remove("Places") == 0);
}
int main(void)
{
    lines();
    places();
    changes();
    many();
    kernel();
    return passed("C files");
}
