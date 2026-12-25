/* SPDX-License-Identifier: Apache-2.0
 * CMath.c - floating point: the instructions, math.h, and numbers as text. */
#include "check.h"

typedef union { double d; u32 w[2]; } bits;
static char t[500];
#define F(want, ...) (sprintf(t, __VA_ARGS__), TEXT(t, want))

/* in units of the last place */
static int apart(double a, double b)
{
    bits x, y;
    x.d = a; y.d = b;
    if (x.w[1] != y.w[1]) return x.w[0] - y.w[0] + (x.w[1] - y.w[1] == 1 ? 0 : 1000);
    return (int)(x.w[0] - y.w[0]);
}
static void near(double got, double want, int line)
{
    int n = apart(got, want);
    if (n >= -1 && n <= 1) good++;
    else { failed("near", line); printf("  got %.17g not %.17g\n", D(got), D(want)); }
}
#define NEAR(a, b) near(a, b, __LINE__)
#define SAME(a, b) CHECK(apart(a, b) == 0)

/* Instructions with f0 = a and f1 = b and r4 = the address of memory; gives f0 */
static u32 memory[12];
static double run(const u32 *code, double a, double b)
{
    register u32 r0 __asm__("r0") = ((bits)a).w[1];
    register u32 r1 __asm__("r1") = ((bits)a).w[0];
    register u32 r2 __asm__("r2") = ((bits)b).w[1];
    register u32 r3 __asm__("r3") = ((bits)b).w[0];
    register u32 *r4 __asm__("r4") = memory;
    bits r;
    __asm__ volatile("stmfd sp!, {r0-r3}\n\t.word 0xECBD8102\n\t.word 0xECBD9102\n\t"
                     "mov lr, pc\n\tmov pc, %5\n\t.word 0xED2D8102\n\tldmfd sp!, {r0, r1}"
                     : "+r"(r0), "+r"(r1), "+r"(r2), "+r"(r3), "+r"(r4) : "r"(code)
                     : "lr", "ip", "memory", "cc");
    r.w[1] = r0;
    r.w[0] = r1;
    return r.d;
}
static double fp(u32 instruction, double a, double b)
{
    u32 code[2] = { instruction, 0xE1A0F00E };          /* mov pc, lr */
    return run(code, a, b);
}
#define DYADIC(op)  (0xEE000181 | (op) << 20)           /* ...d f0, f0, f1 */
#define MONADIC(op) (0xEE008180 | (op) << 20)           /* ...d f0, f0 */

static void instructions(void)
{
    volatile double a = 7.0, b = 2.0;
    u32 i;
    SAME(a + b, 9.0); SAME(a - b, 5.0); SAME(a * b, 14.0); SAME(a / b, 3.5);
    SAME(fp(DYADIC(3), a, b), -5.0);                    /* RSF */
    SAME(fp(DYADIC(5), a, b), 2.0 / 7.0);               /* RDF */
    SAME(fp(DYADIC(6), a, b), 49.0);                    /* POW */
    SAME(fp(DYADIC(7), a, b), 128.0);                   /* RPW */
    SAME(fp(DYADIC(8), a, b), -1.0);                    /* RMF */
    NEAR(fp(DYADIC(12), 1.0, 1.0), 0.78539816339744831);        /* POL */
    SAME(fp(MONADIC(1), a, b), -7.0); SAME(fp(MONADIC(2), -a, b), 7.0);
    SAME(fp(MONADIC(3), 2.5, b), 2.0); SAME(fp(MONADIC(3) | 0x20, 2.5, b), 3.0);
    SAME(fp(MONADIC(3) | 0x40, -2.5, b), -3.0); SAME(fp(MONADIC(3) | 0x60, -2.5, b), -2.0);
    NEAR(fp(MONADIC(4), 2.0, b), 1.4142135623730951);
    NEAR(fp(MONADIC(5), 1000.0, b), 3.0); NEAR(fp(MONADIC(6), 10.0, b), 2.3025850929940457);
    NEAR(fp(MONADIC(7), 1.0, b), 2.7182818284590452); NEAR(fp(MONADIC(8), 1.0, b), 0.84147098480789651);
    NEAR(fp(MONADIC(9), 1.0, b), 0.54030230586813972); NEAR(fp(MONADIC(10), 1.0, b), 1.5574077246549023);
    NEAR(fp(MONADIC(11), 0.5, b), 0.52359877559829887); NEAR(fp(MONADIC(12), 0.5, b), 1.0471975511965979);
    NEAR(fp(MONADIC(13), 1.0, b), 0.78539816339744831);
    for (i = 0; i < 8; i++) {                           /* constants */
        static const double value[] = { 0, 1, 2, 3, 4, 5, 0.5, 10 };
        SAME(fp(0xEE008188 | i, a, b), value[i]);
    }
    SAME(fp(0xEE400101, 1.0, 3.0), 0.3333333432674408);         /* dvfs */
    SAME(fp(0xEE4001E1, 1.0, 3.0), 0.33333333333333331);        /* dvfdz */
    SAME(fp(0xEE4001A1, 1.0, 3.0), 0.33333333333333337);        /* dvfdp */
    CHECK((int)-2.9 == -2 && (int)(b * 1.5) == 3);
    CHECK(a > b && !(a < b) && a != b && b <= a && a >= 7.0 && -a < b);
    for (i = 0; i < 3; i++) {   /* f0 to memory and back: extended, packed, 4 registers */
        static const u32 to[] = { 0xEDC40100, 0xEDC48100, 0xED840200 },
                         back[] = { 0xEDD42100, 0xEDD4A100, 0xED942200 };
        u32 code[4] = { to[i], back[i], 0xEE008182, 0xE1A0F00E };       /* mvfd f0, f2 */
        SAME(run(code, 0.7, b), 0.7);
        if (i == 0) CHECK(memory[0] == 0x3FFE && memory[1] == 0xB3333333 && memory[2] == 0x33333000);
        if (i == 1) CHECK(memory[0] == 0x40001699);
    }
    {   /* wfs without errors, dvfd f0, f0, f1: infinite or not a number; cmf */
        u32 code[] = { 0xE3A00000, 0xEE200110, 0xEE400181, 0xEE90F111, 0xE1A0F00E };
        SAME(run(code, 1.0, 0.0) * 0.5, run(code, 2.0, 0.0));
        CHECK(run(code, 0.0, 0.0) != 1.0);
        code[0] = 0xE3A00807;                           /* the usual ones again */
        SAME(run(code, 6.0, 3.0), 2.0);
    }
}
static void limits(void)
{
    volatile double tiny = 2.2250738585072014e-308, big = 1.7976931348623157e308, x;
    x = tiny / 4;                                       /* without all digits */
    SAME(x * 4, tiny);
    x = 4.9406564584124654e-324;
    SAME(x / 2 + 0.0, 0.0); SAME(x * 1.5, x * 2);
    x = big / 2;
    SAME(x + x, big);
    x = 0.1;
    SAME(x + 0.2, 0.30000000000000004);
    SAME(x * 3, 0.30000000000000004);
    SAME(1.0 / (x * 30), 0.33333333333333331);
    SAME((double)(float)x, 0.10000000149011612);
    x = 16777217.0;
    SAME((double)(float)x, 16777216.0);
}
static void functions(void)
{
    int e;
    bits whole;
    NEAR(sin(0.5), 0.47942553860420301); NEAR(cos(0.5), 0.87758256189037276);
    NEAR(tan(0.5), 0.54630248984379048); NEAR(sin(100000.0), 0.035748797972016508);
    NEAR(asin(0.25), 0.25268025514207865); NEAR(acos(-0.25), 1.8234765819369754);
    NEAR(atan(-3.0), -1.2490457723982544); NEAR(atan2(-1.0, -1.0), -2.3561944901923448);
    NEAR(sinh(1.0), 1.1752011936438014); NEAR(cosh(1.0), 1.5430806348152437);
    NEAR(tanh(0.5), 0.46211715726000973); NEAR(exp(-20.0), 2.0611536224385579e-9);
    NEAR(log(0.001), -6.9077552789821368); NEAR(log10(2.0), 0.3010299956639812);
    NEAR(pow(1.1, 10.0), 2.5937424601000023); NEAR(pow(10.0, -300.0), 1e-300);
    NEAR(pow(2.0, 0.5), 1.4142135623730951); SAME(pow(-2.0, 3.0), -8.0);
    SAME(sqrt(144.0), 12.0); SAME(ceil(-1.5), -1.0); SAME(floor(-1.5), -2.0);
    SAME(fabs(-0.5), 0.5); SAME(fmod(-7.5, 2.0), -1.5);
    SAME(frexp(-10.0, &e), -0.625); CHECK(e == 4);
    SAME(ldexp(0.75, 5), 24.0); SAME(modf(-3.25, &whole), -0.25);
    CHECK(whole.w[0] == 0xC0080000 && whole.w[1] == 0);
    errno = 0;
    CHECK(sqrt(-1.0) < 0 && errno == EDOM);
    errno = 0;
    CHECK(exp(1000.0) > 1e308 && errno == ERANGE);
    errno = 0;
    CHECK(exp(-1000.0) == 0 && errno == 0);
    SAME(difftime(100, 160), -60.0);
}
static void numbers(void)
{
    char *end;
    u32 packed[3];
    float f;
    bits d;
    SAME(atof("3.14159265358979323846"), 3.1415926535897931); SAME(atof("1e23"), 1e23);
    SAME(atof(" -.5e-3"), -0.0005); SAME(atof("179769313486231570000e288"), 1.7976931348623157e308);
    SAME(strtod("12.5ex", &end), 12.5); TEXT(end, "ex");
    SAME(strtod("+", &end), 0.0); TEXT(end, "+");
    F("3.141593|3.14|3|3.", "%f|%.2f|%.0f|%#.0f", D(3.14159265), D(3.14159265), D(3.14159265), D(3.14159265));
    F("1.500000e+00|1.5E-10|2e+100", "%e|%.1E|%.0e", D(1.5), D(1.5e-10), D(2e100));
    F("0.1|1e-05|123456|1.23457e+06|0.0001", "%g|%g|%g|%g|%g", D(0.1), D(0.00001), D(123456.0), D(1234567.0), D(0.0001));
    F("0.10000000000000001|100|1.00000", "%.17g|%g|%#g", D(0.1), D(100.0), D(1.0));
    F("   1.50|1.50   |0001.50|+1.5", "%7.2f|%-7.2f|%07.2f|%+.1f", D(1.5), D(1.5), D(1.5), D(1.5));
    F("0.5|1|2|2|0.0|-0.0", "%g|%.0f|%.0f|%.0f|%.1f|%.1f", D(0.5), D(0.51), D(1.5), D(2.5), D(0.04), D(-0.04));
    F("99.9950|100.00|1e+03", "%.4f|%.2f|%.1g", D(99.995), D(99.996), D(999.0));
    F("100000000000000000000.0", "%.1f", D(1e20));
    CHECK(sscanf("2.5 -1e3,x", "%f %lf,%s", &f, (u32 *)&d, t) == 3); SAME((double)f, 2.5);
    CHECK(d.w[0] == 0xC08F4000 && d.w[1] == 0);
    _stfp(-1234.5, packed);
    CHECK(packed[0] == 0x80003123 && packed[1] == 0x45000000 && packed[2] == 0);
    SAME(_ldfp(packed), -1234.5);
}
static jmp_buf after;
static int caught;
static void trap(int n) { caught = n; longjmp(after, 5); }
static void traps(void)
{
    volatile double zero = 0, big = 1e300, x;
    int n;
    signal(SIGFPE, trap);
    if (!(n = setjmp(after))) { x = 1.0 / zero; (void)x; }
    CHECK(n == 5 && caught == SIGFPE);
    TEXT(_kernel_last_oserror()->errmess, "Floating point exception: divide by zero");
    caught = 0;
    signal(SIGFPE, trap);
    if (!setjmp(after)) { x = big * big; (void)x; }
    CHECK(caught == SIGFPE);
    caught = 0;
    signal(SIGFPE, trap);
    if (!setjmp(after)) { n = 5; x = n / (int)zero; (void)x; }
    CHECK(caught == SIGFPE);
}
int main(void)
{
    instructions();
    limits();
    functions();
    numbers();
    traps();
    return passed("C maths");
}
