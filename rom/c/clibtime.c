/* SPDX-License-Identifier: Apache-2.0
 * clibtime.c - the Shared C Library: time.h.
 *
 * time_t counts seconds from the start of 1970 in universal time, which is
 * also the time of the clock of the computer.
 */
#include "clib.h"

static const char days[] = "SundayMondayTuesdayWednesdayThursdayFridaySaturday";
static const char months[] = "JanuaryFebruaryMarchAprilMayJuneJulyAugustSeptemberOctoberNovemberDecember";
static const u8 day_at[] = { 0, 6, 12, 19, 28, 36, 42, 50 };
static const u8 month_at[] = { 0, 7, 15, 20, 25, 28, 32, 36, 42, 51, 58, 66, 74 };
static const short before[] = { 0, 31, 59, 90, 120, 151, 181, 212, 243, 273, 304, 334, 365 };

u32 c_clock(void)
{
    u32 r[10] = { 0 };
    kn_os(OS_ReadMonotonicTime, r);
    return r[0] - LIB->start;
}
u32 c_time(u32 *to)
{
    u8 block[8];
    u32 t, lo, hi;
    block[0] = 3;
    if (k_osword(14, (int *)block) == -2) t = ~0u;
    else {                      /* centiseconds since 1900: 40 bits */
        u64 c;
        lo = block[0] | (u32)block[1] << 8 | (u32)block[2] << 16 | (u32)block[3] << 24;
        hi = block[4];
        c = ((u64)hi << 32 | lo) / 100;
        t = (u32)c - 2208988800u;
    }
    if (to) *to = t;
    return t;
}
static int leap(int y) { return y % 4 == 0 && (y % 100 || y % 400 == 0); }
static struct tm *split(u32 t)
{
    struct tm *m = &LIB->tm;
    u32 day = t / 86400, rest = t % 86400;
    int y = 1970, i;
    m->hour = rest / 3600;
    m->min = rest / 60 % 60;
    m->sec = rest % 60;
    m->wday = (day + 4) % 7;
    for (;; y++) {
        u32 n = 365 + leap(y);
        if (day < n) break;
        day -= n;
    }
    m->year = y - 1900;
    m->yday = day;
    for (i = 11; (u32)(before[i] + (i > 1 && leap(y))) > day; i--) ;
    m->mon = i;
    m->mday = day - before[i] - (i > 1 && leap(y)) + 1;
    m->isdst = 0;
    return m;
}
struct tm *c_localtime(const u32 *t) { return split(*t); }
struct tm *c_gmtime(const u32 *t) { return split(*t); }
u32 c_mktime(struct tm *m)
{
    int y = m->year + 1900, mon = m->mon, i;
    int day;
    u32 t;
    y += mon / 12;
    mon %= 12;
    if (mon < 0) { mon += 12; y--; }
    if (y < 1901 || y > 2107) return ~0u;
    day = before[mon] + (mon > 1 && leap(y)) + m->mday - 1;
    for (i = 1970; i < y; i++) day += 365 + leap(i);
    for (i = y; i < 1970; i++) day -= 365 + leap(i);
    t = (u32)(day * 86400 + m->hour * 3600 + m->min * 60 + m->sec);
    if (day < 0) return ~0u;
    *m = *split(t);
    return t;
}

static char *number(char *to, int n, int width, int blank)
{
    int i;
    for (i = width - 1; i >= 0; i--) {
        to[i] = (char)(n || i == width - 1 || !blank ? '0' + n % 10 : ' ');
        n /= 10;
    }
    return to + width;
}
static char *copy(char *to, const char *from, int n)
{
    mem_copy(to, from, n);
    return to + n;
}
char *c_asctime(const struct tm *m)
{
    char *to = LIB->time_text, *t = to;
    t = copy(t, days + day_at[(u32)m->wday % 7], 3);
    *t++ = ' ';
    t = copy(t, months + month_at[(u32)m->mon % 12], 3);
    *t++ = ' ';
    t = number(t, m->mday, 2, 1);
    *t++ = ' ';
    t = number(t, m->hour, 2, 0);
    *t++ = ':';
    t = number(t, m->min, 2, 0);
    *t++ = ':';
    t = number(t, m->sec, 2, 0);
    *t++ = ' ';
    t = number(t, m->year + 1900, 4, 0);
    *t++ = '\n';
    *t = 0;
    return to;
}
char *c_ctime(const u32 *t) { return c_asctime(split(*t)); }

struct text { char *to; u32 left; };
static void put(struct text *o, const char *s, int n)
{
    while (n--) { if (o->left) { *o->to++ = *s; o->left--; } s++; }
}
static void digits(struct text *o, int n, int width)
{
    char t[8];
    put(o, t, number(t, n, width, 0) - t);
}
static void times(struct text *o, const char *s, const struct tm *m)
{
    int c, hour = m->hour % 12 ? m->hour % 12 : 12;
    for (; (c = *s); s++) {
        if (c != '%') { put(o, s, 1); continue; }
        c = *++s;
        switch (c) {
        case 'a': put(o, days + day_at[m->wday], 3); break;
        case 'A': put(o, days + day_at[m->wday], day_at[m->wday + 1] - day_at[m->wday]); break;
        case 'b': put(o, months + month_at[m->mon], 3); break;
        case 'B': put(o, months + month_at[m->mon], month_at[m->mon + 1] - month_at[m->mon]); break;
        case 'c': times(o, "%d %b %Y %H:%M:%S", m); break;
        case 'd': digits(o, m->mday, 2); break;
        case 'H': digits(o, m->hour, 2); break;
        case 'I': digits(o, hour, 2); break;
        case 'j': digits(o, m->yday + 1, 3); break;
        case 'm': digits(o, m->mon + 1, 2); break;
        case 'M': digits(o, m->min, 2); break;
        case 'p': put(o, m->hour < 12 ? "AM" : "PM", 2); break;
        case 'S': digits(o, m->sec, 2); break;
        case 'U': digits(o, (m->yday + 7 - m->wday) / 7, 2); break;
        case 'w': digits(o, m->wday, 1); break;
        case 'W': digits(o, (m->yday + 7 - (m->wday + 6) % 7) / 7, 2); break;
        case 'x': times(o, "%d %b %Y", m); break;
        case 'X': times(o, "%H:%M:%S", m); break;
        case 'y': digits(o, m->year % 100, 2); break;
        case 'Y': digits(o, m->year + 1900, 4); break;
        case 'Z': put(o, "GMT", 3); break;
        case 0: return;
        default: put(o, s, 1);
        }
    }
}
u32 c_strftime(char *to, u32 n, const char *s, const struct tm *m)
{
    struct text o = { to, n };
    if (!n) return 0;
    times(&o, s, m);
    if (!o.left) { to[n - 1] = 0; return 0; }
    *o.to = 0;
    return o.to - to;
}
