/* SPDX-License-Identifier: Apache-2.0
 * hooks.h - vectors, service calls and events for the C code: hooks.c.
 */
#ifndef HOOKS_H
#define HOOKS_H

typedef const oserror *err;
#ifndef OVERFLOW
#define OVERFLOW 0x10000000u
#endif

/* After the workspace of the prompt; a reset clears it.  ../vdu.h knows where
 * mode, entry and blocks are. */
struct hooks {
    u32 mode, entry[12];                        /* one more screen mode */
    u32 *vidc;
    u32 keys;                                   /* the keyboard handler, not used */
    u8 direct;                                  /* the vectors have been asked */
    u8 second;                                  /* what flashes shows its second colour */
    u8 lights;                                  /* 8 + what the keyboard was told */
    u8 claimed;                                 /* the rest of the screen's memory */
    u32 blocks;                                 /* a program knows the colour blocks of gs.c */
    char *value;                                /* of a variable, for OS_GSRead */
    u32 length;
    void *cache;                                /* cache.c */
};
#define X (*(struct hooks *)0x018001AC)
_Static_assert(sizeof(struct hooks) <= 0x54, "no room");

#define VD_LEFT   VD(0x100)                     /* VD_POINTX, VD_DOTLEN of ../vdu.h */
#define VD_DOTLEN VD(0x0CC)

u32  vector(u32 v, u32 *r);                     /* calls.S */
void k_flash_default(void);
u32  hook(u32 v, u32 *r);
int  service(u32 n, u32 *r);
/* OS_ChangedBox: is it on, and the box in pixels, empty at first: left, bottom, right, top */
#define CHANGED ((int *)0x01800198)
void k_unknown_vdu(const u8 *b);
void k_changed(int from, int to, int row);
void changed_box(swi_frame *f);

void tell(u32 n, u32 r0, u32 r2, u32 r3);
void os_event(u32 n, u32 a, u32 b);
u32  k_escape_char(u32 c);                      /* serial.c */
int  other_mode(u32 mode, u32 monitor);
void other_times(void);
void each_sync(void);
void chosen_size(u32 *to);                      /* sprite.c: width, height */
#endif
