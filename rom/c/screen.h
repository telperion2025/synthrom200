/* SPDX-License-Identifier: Apache-2.0
 * screen.h - what the C parts of the screen driver share: vducodes.c,
 * teletext.c and kernel.c.
 */
#ifndef SCREEN_H
#define SCREEN_H

#define HOLD     VD(0x114)                      /* VD_HOLD of ../vdu.h */
#define W_LEFT   ((int)BLOCK(8))                /* the text window */
#define W_BOTTOM ((int)BLOCK(12))
#define W_RIGHT  ((int)BLOCK(16))
#define W_TOP    ((int)BLOCK(20))
#define TELETEXT (VD(0x0C8) == 7 && !VD_SPRITE) /* VD_MODE */

void k_paged(void);
void scroll(u32 all, u32 how, u32 byte);        /* vducodes.c */
void scroll_code(const u8 *b);
void clear_block(const u8 *b);
void font_code(const u8 *b);
void vdu_fonts_reset(void);
void char_size(const u8 *b);
void vdu_scroll(u32 down);                      /* calls.S: the text window, a line */
void draw_colour_as(u32 action, u32 word);      /* graphmod.S: for draw_span */
void draw_span(int x0, int x1, int y);

void teletext_blank(u32 x, u32 y);              /* teletext.c */
void teletext_scroll(u32 down);
void teletext_sideways(u32 left);
u32  teletext_char(u32 x, u32 y);               /* as it was printed */
#endif
