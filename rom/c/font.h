/* SPDX-License-Identifier: Apache-2.0
 * font.h - what the parts of the font manager share.
 *
 * Lengths are in millipoints, 1/72000 inch, unless the name says otherwise.
 */
#ifndef FONT_H
#define FONT_H
#include "kernel.h"

void *get_room(u32 n);                          /* wimp.c */

typedef const oserror *err;

typedef struct face {                           /* a font at any size */
    struct face *next;
    int outlines;                               /* 0: it has bitmaps only */
    u8 *metrics;                                /* its file IntMetrics */
    const u8 *map, *box, *dx, *dy;              /* in it; 0: not there */
    int count;                                  /* characters in the tables */
    int design, version, chunks;                /* of the file Outlines */
    int bounds[4];                              /* x0, y0, width, height */
    u32 chunk[10];                              /* where they are in the file */
    char name[40];
    char place[1];                              /* its directory, with a dot */
} face;

typedef struct {                                /* what a handle stands for */
    face *face;
    int size_x, size_y;                         /* 1/16 point */
    int res_x, res_y;                           /* pixels per inch */
    int from_mode;                              /* that of the screen mode */
    int file;                                   /* 'f' or 'b': its characters are in such a file */
    int bitmap;                                 /* or they are made from x90y45 */
    int sub_x, sub_y;                           /* there are 4 of each, a quarter of a pixel apart */
    int plain, direct;                          /* pixels are black or white; they are not kept */
    int users;
    u32 used;
} font;

typedef struct entry {                          /* a piece of the cache */
    struct entry *next;
    const void *owner;
    u32 key, size, used, locked;
    u32 data[1];
} entry;

typedef struct {                                /* a character as pixels */
    int x, y, w, h;                             /* its bottom left corner, from the origin */
    u8 pixel[1];                                /* two in a byte, rows upwards */
} glyph;

typedef struct { int handle, back, fore, offset; } style;

enum { FONTS = 256, HASH = 64, PATH = 256, NAME = 40 };
typedef struct {
    face *faces;
    font *fonts[FONTS];
    entry *cache[HASH];
    u32 cache_size, cache_used, clock;
    style now, later;                           /* Font_CurrentFont, Font_FutureFont */
    int scale_x, scale_y;                       /* for an OS unit */
    u8 threshold[16];                           /* the level where each shade starts */
    int shades;                                 /* the offset that those are for */
    u8 pseudo[16];                              /* the palette in 256 colours */
    u32 most[8];                                /* Font_SetFontMax */
    struct listed { struct listed *next; char name[40]; } *list;
    u32 list_place;
} font_state;
extern font_state *F;

/* What a pixel of each of the 16 levels becomes; -1: it stays. */
typedef struct { int value[16]; } shades;

/* font.c */
err   font_problem(u32 number, const char *text);
void *font_room(u32 n);
void  font_give_back(void *p);
entry *cache_find(const void *owner, u32 key);
entry *cache_new(const void *owner, u32 key, u32 size);
err   load_part(const face *a, const char *file, u32 at, void *to, u32 n);
u32   file_size(const face *a, const char *file);
void  file_name(const face *a, const char *file, char *to);
err   find_font(u32 *r);
font *font_of(u32 handle);
void  settle(void);

/* fontdraw.c */
err  open_outlines(face *a);
int  open_bitmaps(face *a);
int  scaled(int a, int b, int c);               /* a * b / c, rounded */
int  divided(int a, int b);                     /* rounded down */
err  draw_glyph(font *f, int c, int x, int y, const shades *s);     /* c: + 256 and 1024 for a quarter */
void choose(font *f);                           /* sets file to direct */
err  make_bitmap(const u32 *r);
int  glyph_box(font *f, int c, int *b);         /* pixels; 0: there is none */
void font_box(const font *f, int *b);           /* pixels */
void block(int x0, int y0, int x1, int y1, u32 value, int invert);
#endif
