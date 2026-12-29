/* SPDX-License-Identifier: Apache-2.0
 * gs.c - OS_GSInit and OS_GSRead, OS_ConvertNetStation, IIC_Control, and what OS_ReadVduVariables 166
 * and 171 point to.
 *
 * Written from the public RISC OS 2 descriptions only.
 */
#include "kernel.h"
#include "hooks.h"
#include "screen.h"
#include "fs.h"

err problem(u32 number, const char *text);      /* wimp.c */

/* ---- strings, one character at a time ----
 * r0 is where the text goes on.  r2 has the caller's flags, as OS_GSTrans has
 * them, those below, and in PLACE the next character of the value of a
 * variable, from 1 on.  As in RISC OS 2 there is one such value at a time. */
enum { SPACE_ENDS = 1 << 29, NO_BAR = 1 << 30, QUOTED = 1 << 28, ENDED = 1 << 27, PLACE = ENDED - 1 };
#define NO_QUOTE 0x80000000u

/* The name or number at s, up to a '>' -> X.value and what follows it, or 0 */
static const u8 *angle(const u8 *s)
{
    char name[68];
    u32 r[11], n, size;
    name[0] = '<';
    for (n = 0; ; ) {
        if (s[n] <= ' ' || n == 63) return 0;
        name[n + 1] = s[n];
        if (s[n++] == '>') break;
    }
    if (n == 1) return 0;
    name[n + 1] = 0;
    for (size = 256; ; size *= 4) {
        if (X.value) give_back(X.value);
        X.length = 0;
        if (!(X.value = get_room(size))) return s + n;
        r[0] = (u32)name;
        r[1] = (u32)X.value;
        r[2] = size | NO_QUOTE;
        if (swi(OS_GSTrans, r)) return s + n;
        X.length = r[2];
        if (!(r[10] & CARRY)) return s + n;
    }
}
void k_gs(swi_frame *f, u32 start)
{
    const u8 *s = (const u8 *)f->r0, *next;
    u32 flags = f->r2, c, top = 0;
    f->lr &= ~CARRY;
    if (start) {
        while (*s == ' ') s++;
        flags &= SPACE_ENDS | NO_BAR | NO_QUOTE;
        c = *s;
        if (c == '"' && !(flags & NO_QUOTE)) s++, flags |= QUOTED;
        goto end;
    }
again:
    if (flags & PLACE) {
        if ((flags & PLACE) <= X.length) {
            c = (u8)X.value[(flags++ & PLACE) - 1];
            goto give;
        }
        flags &= ~PLACE;
    }
    c = *s;
    if (flags & ENDED || c < ' ' || (c == ' ' && (flags & (SPACE_ENDS | QUOTED)) == SPACE_ENDS)) goto last;
    s++;
    if (c == '"' && flags & QUOTED) {
        if (*s++ != '"') {
            c = *--s;
            flags |= ENDED;
            goto last;
        }
    } else if (c == '|' && !(flags & NO_BAR)) {
        c = *s;
        if (c < ' ') goto last;
        s++;
        if (c == '!') { top = 0x80; goto again; }
        if (c == '?') c = 127;
        else if (c >= '@' && c != '|') c &= 0x1F;
    } else if (c == '<' && (next = angle(s))) {
        s = next;
        flags++;
        goto again;
    }
give:
    c |= top;
    goto end;
last:
    f->lr |= CARRY;
end:
    f->r0 = (u32)s;
    f->r1 = c;
    f->r2 = flags;
}

/* OS_ConvertFixedNetStation and OS_ConvertNetStation: "nnn.sss"; without a
 * network only the station.  The first has spaces for what is not there. */
err k_station(swi_frame *f)
{
    const u32 *from = (const u32 *)f->r0;
    char text[8], *p = text;
    u32 i, fixed = f->number & 1, inside = 0;       /* a number: zeros count */
    for (i = 0; i < 7; i++) {
        u32 v = i < 3 ? from[1] : from[0], c = 0;
        if (i == 3) {
            if (from[1]) c = '.';
            inside = c && fixed;
        } else {
            v = (i % 4 == 0 ? v / 100 : i % 4 == 1 ? v / 10 : v) % 10;
            if (v || inside || i == 6) c = '0' + v, inside = 1;
        }
        if (c || fixed) *p++ = c ? c : ' ';
    }
    *p++ = 0;
    i = p - text;
    if ((int)f->r2 < (int)i) return fs_overflow;
    mem_copy((void *)f->r1, text, i);
    f->r0 = f->r1;
    f->r1 += i - 1;
    f->r2 -= i - 1;
    return 0;
}

/* ---- IIC_Control ----
 * Data and clock are bits 0 and 1 of the control register of the IOC. */
#define IOC BYTE(0x03200000)
#define SPEAKER 0x01807F00u                     /* IQ_SPEAKER of ../irq.h: bit 5 */

static void lines(u32 v)                        /* and 5 us or more */
{
    IOC = v | 0xDC | WORD(SPEAKER);
    for (volatile u32 i = 6; i; i--) ;
}
/* Eight bits and the acknowledgement: v = 0xFF << 1 | 0 to receive -> the 9 bits */
static u32 nine(u32 v)
{
    u32 i, got = 0;
    for (i = 9; i--; ) {
        u32 bit = v >> i & 1;
        lines(bit);
        lines(bit | 2);
        got = got << 1 | (IOC & 1);
        lines(bit);
    }
    return got;
}
err k_iic(swi_frame *f)
{
    u8 *p = (u8 *)f->r1;
    u32 i, n = f->r2, reading = f->r0 & 1, irqs = irqs_off(), lost;
    lines(3);
    lines(2);
    lines(0);
    lost = nine((f->r0 & 0xFF) << 1 | 1) & 1;
    for (i = 0; i < n && !lost; i++) {
        if (reading) p[i] = nine(0x1FE | (i == n - 1)) >> 1;
        else lost = nine(p[i] << 1 | 1) & 1;
    }
    lines(0);
    lines(2);
    lines(3);
    irqs_back(irqs);
    return lost ? problem(0x20300, "No acknowledge from IIC device") : 0;
}

/* ---- for programs that draw into the screen themselves ----
 * Three blocks of 8 pairs of masks, from the top line of a pattern down: the
 * graphics colour with its action, the background with its, and without.
 * Pixels become (old OR first) EOR second. */
typedef struct { u32 or, eor; } mask;
struct blocks { mask pair[24]; u32 known[4]; };
#define B ((struct blocks *)X.blocks)
#define ECF(n, y) WORD(0x01807200 + (n) * 32 + (y) * 4)

/* After each VDU code, once a program has asked */
void k_colour_blocks(void)
{
    const u32 *now = (const u32 *)&VD(0x038);   /* VD_GFW, GBW, GFA, GBA */
    u32 i;
    if (!mem_cmp(now, B->known, 16) && (now[2] | now[3]) < 16) return;
    mem_copy(B->known, now, 16);
    for (i = 0; i < 24; i++) {
        u32 action = i < 8 ? now[2] : i < 16 ? now[3] : now[3] & ~7u, pattern = (action >> 4) - 1;
        draw_colour_as(action & 7, pattern < 5 ? ECF(pattern, 7 - (i & 7)) : now[i > 7]);
        B->pair[i].or = ~VD(0x080);              /* VD_AND, VD_EOR */
        B->pair[i].eor = VD(0x084) ^ B->pair[i].or;
    }
}
/* The routine that draws a line from x0 to x1 */
void hline(int x0, int y, int x1, u32 how)
{
    static const mask invert = { 0, ~0u };
    const mask *m = &invert;
    if (!how) return;
    if (how != 2) {
        if (how < 4) k_colour_blocks();
        m = (how == 1 ? B->pair : how == 3 ? B->pair + 8 : (const mask *)how) + (~y & 7);
    }
    draw_colour_as(5, 0);                       /* not a pattern */
    VD(0x080) = ~m->or;
    VD(0x084) = m->eor ^ m->or;
    draw_span(x0, x1, y);
}
u32 k_vdu_address(u32 n)
{
    extern const u32 hline_entry[];             /* calls.S */
    if (n == 166) return (u32)hline_entry;
    if (!B && !(X.blocks = (u32)get_room(sizeof *B + 63))) return 0;
    X.blocks = (X.blocks + 63) & ~63u;
    k_colour_blocks();
    return (u32)B;
}
