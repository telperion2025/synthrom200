/* SPDX-License-Identifier: Apache-2.0
 * sprite.c - the system sprite area, the commands for the sprites in it, and
 * the sprite that VDU 23,27 selects and PLOT 232 to 239 draw.
 *
 * Written from the public RISC OS 2 descriptions only.  The area is a block of
 * the module area, of the size that *Configure SpriteSize says; ../sprites.h
 * looks for it at SYSTEM.
 */
#include "kernel.h"
#include "command.h"

#define SYSTEM  VD(0x118)                       /* VD_SYSTEM of ../vdu.h */
#define CHOSEN  (&VD(0x11C))                    /* VD_CHOSEN */
#define POINT_X VD(0x078)                       /* VD_EX, VD_EY */
#define POINT_Y VD(0x07C)
#define ACTION(back) VD(0x040 + 4 * (back))     /* VD_GFA, VD_GBA */

/* At a reset, or for another size.  The sprites in it go. */
void sprite_reset(u32 pages)
{
    u32 size = pages << k_page_shift(), *area = pages ? get_room(size) : 0;
    SYSTEM = (u32)area;
    if (!area) return;
    area[0] = size;
    area[1] = 0;
    area[2] = area[3] = 16;
}
void *sprite_area(u32 *size)
{
    *size = SYSTEM ? *(u32 *)SYSTEM : 0;
    return (void *)SYSTEM;
}

/* bytes more, or fewer if less than 0, for OS_ChangeDynamicArea -> how many it
 * was.  The sprites stay, and move to another block. */
u32 sprite_change(int bytes)
{
    u32 *area = (u32 *)SYSTEM, *to, size = area ? area[0] : 0, used = area ? area[3] : 16, now;
    now = bytes < 0 && (u32)-bytes > size ? 0 : size + bytes;
    if (bytes < 0 && now < used) now = used > 16 ? (used + 3) & ~3u : 0;
    if (now == size) return 0;
    if (!(to = now ? get_room(now) : 0) && now) return 0;
    if (to) {
        if (area) mem_copy(to, area, used);
        else { to[1] = 0; to[2] = to[3] = 16; }
        to[0] = now;
    }
    SYSTEM = (u32)to;
    if (area) give_back(area);
    return now > size ? now - size : size - now;
}

static err op(u32 *r, u32 reason, const void *r2, const void *r3)
{
    r[0] = reason;
    r[2] = (u32)r2;
    r[3] = (u32)r3;
    return swi(OS_SpriteOp, r);
}
static err do_op(u32 reason, const char *s)
{
    u32 r[11];
    return op(r, reason, skip(s), 0);
}
/* VDU 23,27: the names of those are numbers. */
void name_sprite(u32 get, u32 n)
{
    char name[12];
    u32 r[11] = { n, (u32)name, 12 };
    swi(0xD8, r);                               /* OS_ConvertCardinal4 */
    if (get < 2) do_op(get ? 14 : 24, name);
}
/* PLOT 232 to 239, after the point has moved */
void k_plot_sprite(u32 code)
{
    u32 r[11], user = CHOSEN[0], how = code & 3;
    if (!user && !(CHOSEN[1] & 0xFF)) return;
    r[1] = user;
    r[4] = POINT_Y;
    r[5] = how == 2 ? 4 : ACTION(how == 3);
    op(r, 34 + (user ? 512 : 0), user ? (void *)CHOSEN[1] : (void *)&CHOSEN[1], (void *)POINT_X);
}

/* The size of that sprite in pixels, or 0 */
void chosen_size(u32 *to)
{
    u32 r[11], user = CHOSEN[0];
    r[1] = user;
    r[3] = r[4] = 0;
    if (user || CHOSEN[1] & 0xFF)
        op(r, 40 + (user ? 512 : 0), user ? (void *)CHOSEN[1] : (void *)&CHOSEN[1], 0);
    to[0] = r[3];
    to[1] = r[4];
}

err schoose_command(const char *s) { return do_op(24, s); }
err sflipx_command(const char *s) { return do_op(33, s); }
err sflipy_command(const char *s) { return do_op(47, s); }
err sget_command(const char *s) { return do_op(14, s); }
err snew_command(const char *s) { return do_op(9, s); }
err sdelete_command(const char *s)
{
    err e = 0;
    for (s = skip(s); length_of(s) && !e; s = skip(s + length_of(s))) e = do_op(25, s);
    return e;
}
static err two(u32 reason, const char *s)
{
    u32 r[11];
    s = skip(s);
    return op(r, reason, s, skip(s + length_of(s)));
}
err scopy_command(const char *s) { return two(27, s); }
err srename_command(const char *s) { return two(26, s); }

/* What is in the file is taken as it is, so it has to be of sprites: r2 = its
 * load address */
err sprite_file(const u32 *r)
{
    if (r[0] == 1 && r[2] >> 20 == 0xFFF && (r[2] >> 8 & 0xFFF) != 0xFF9)
        return problem(0x8A, "Not a sprite file");
    return 0;
}
static err with_file(u32 reason, const char *s)
{
    char name[256];
    u32 n = length_of(s = skip(s));
    if (n > 255) return problem(0xCC, "Bad name");
    mem_copy(name, s, n);
    name[n] = 0;
    if (reason < 12) {
        u32 r[11] = { 5, (u32)name };
        err e = swi(OS_File, r);
        if (!e && (e = sprite_file(r))) return e;
    }
    return do_op(reason, name);
}
err sload_command(const char *s) { return with_file(10, s); }
err smerge_command(const char *s) { return with_file(11, s); }
err ssave_command(const char *s) { return with_file(12, s); }

err sinfo_command(void)
{
    u32 r[11], size = 0, n = 0, free = 0;
    if (!op(r, 8, 0, 0)) size = r[2], n = r[3], free = r[2] - r[5];
    say_line("Sprite status");
    say_number(size >> 10, 0);
    say_line(" Kbytes sprite workspace");
    say_number(free, 0);
    say_line(" byte(s) free");
    say_number(n, 0);
    say_line(" sprite(s) defined");
    return 0;
}
err slist_command(void)
{
    char name[14];
    u32 r[11], i;
    for (i = 1; ; i++) {
        r[5] = i;
        r[4] = 13;
        if (op(r, 13, 0, name)) break;          /* that was the last */
        say_line(name);
    }
    return 0;
}
