/* SPDX-License-Identifier: Apache-2.0
 * kernel.h - what the C parts of the kernel share.
 */
#ifndef KERNEL_H
#define KERNEL_H
#include "sys.h"

typedef signed char s8;

/* The registers of a SWI, as the dispatcher in mksynthrom.c stacks them. */
typedef struct { u32 r4, r5, r6, r7, r8, r9, r10, lr, r11, number, r0, r1, r2, r3; } swi_frame;

#define WORD(a) (*(volatile u32 *)(a))
#define BYTE(a) (*(volatile u8 *)(a))

/* The screen driver's workspace: vdu.h */
#define VD(off)     WORD(0x01800400 + (off))
#define VD_FLAGS    VD(0x01C)
#define VD_BPP      VD(0x020)
#define VD_BPC      VD(0x024)
#define VD_XEIG     VD(0x028)
#define VD_YEIG     VD(0x02C)
#define VD_ORGX     VD(0x048)
#define VD_ORGY     VD(0x04C)
#define VD_XMAX     VD(0x0B4)
#define VD_YMAX     VD(0x0B8)
#define VD_CELLH    VD(0x0BC)
#define VD_SPRITE   VD(0x0F4)
#define VD_CURSOR   VD(0x0F8)
#define VD_POINTX   ((int)VD(0x100))
#define VD_POINTY   VD(0x104)
#define VD_MONO     VD(0x108)
#define APP_END     VD(0x0FC)
#define BLOCK(off)  WORD(0x780 + (off))
#define COLS   BLOCK(0)
#define ROWS   BLOCK(4)
#define CUR_X  BLOCK(24)
#define CUR_Y  BLOCK(28)
#define SCREEN BLOCK(32)
#define BPR    BLOCK(40)

#define TICKS   WORD(0x3A0)
#define RAM     WORD(0x20)
#define VIDC    0x03400000u

void wimp_reset(void);                          /* wimp.c: no desktop */
void path_reset(void);
const oserror *k_expanded(swi_frame *f);                          /* path.c */
void disc_reset(void);                          /* disc.c */
u32 k_hard(u32 write, u32 sector, u8 *p, u32 n);  /* hard.c: any drive, n sectors */
void hard_reset(void);
void hourglass_reset(void);                     /* hourglass.c */
int hourglass_tick(u32 *images);
void font_reset(void);                          /* font.c */
void k_hide_cursor(void);                       /* kernel.c: the text cursor */
void sound_reset(void);                         /* sound.c */
void k_sound(u32 busy);
void hdc_in(u8 *p, u32 port);                   /* calls.S: a sector */
void hdc_out(const u8 *p, u32 port);
u32  irqs_off(void);                            /* gives what they were */
void irqs_back(u32 were);
extern u32 disc_retries;
int hard_divide(u32 drive, const u8 *record, int more, u32 *keep);
int hard_specify(u32 drive, const u8 *record);
void hard_as_before(u32 drive, const u32 *keep);
int hard_shape(u32 drive, u32 *heads, u32 *sectors);
int hard_track(u32 op, u32 sector, u8 *p);
u32 hard_error(void);
void hard_controller(u32 base, u32 poll, u32 bits);
int hard_ready(u32 drive);                      /* asks the controller */
int hard_present(u32 drive);                    /* is there such a drive? */
void areas_reset(u32 soft, u32 heap, u32 screen, u32 disc);     /* areas.c: pages */
void k_heap_back(void);
u32 screen_size(void);                          /* bytes */
void ram_disc_forget(void);                     /* ramdisc.c */
void ram_disc_gone(void);
u32 ram_disc_size(void);                        /* bytes */
u32 ram_disc_sectors(u32 write, u32 sector, u8 *p, u32 n);
/* The filing systems of discs here, called groups: 0 ADFS, 1 the RAM disc, drive
 * 7, and from 2 on those of created.c, drive 6: 8 for each, its units.  Which
 * unit is drive 6 now, and which was it for the current directory and others:
 * OC_CREATED of ../oscalls.h */
#define CREATED_UNIT BYTE(0x5D7D)
#define ON_CREATED (6u << 29)
enum { UNIT_OF_CSD, UNIT_OF_LIB, UNIT_OF_URD, UNIT_OF_BACK };
#define UNIT_OF(w)   BYTE(0x5D5C + (w))
#define FILE_UNIT(i) WORD(0x5300 + 32 * (i) + 24)       /* OF_UNIT: of an open file */
static inline u32 fs_group(u32 sector)
{
    return sector >> 29 == 7 ? 1 : sector >> 29 == 6 ? 2 + (CREATED_UNIT >> 3) : 0;
}
u32 k_csd(void);                                /* disc.c: chooses its unit */
u32 k_get_dir(u32 which);
u32 csd_group(void);
u32 other_directory(u32 group);
void fs_forget(u32 group);
void directories_forget(u32 group);
int created_there(u32 group);
u32 created_number(u32 group);
const char *created_name(u32 group);
u32 created_drive(void);
u32 created_error(void);
u32 created_step(void);
const u8 *created_record(void);
u32 created_group(u32 word);
void created_drives(u32 *r, u32 group);
u32 created_called(const char *s, u32 n);
void created_choose(u32 unit);
int created_choose_drive(u32 group, u32 d);
u32 created_directory(u32 group);
void created_leave(u32 dir, u32 unit);
int created_ready(void);
int created_transfer(u32 write, u32 sector, u8 *p, u32 n);
void created_begin(u32 word);
void created_end(u32 word);
void created_reset(u32 soft);
u32 k_filing_system(u32 group);
void fs_none(void);
int fs_is_none(void);
void fs_reset(u32 soft);                        /* fscontrol.c */
void fs_selected(void);                         /* by a command */
void fs_restore(void);                          /* no temporary one */
const oserror *k_fs_call(swi_frame *f);         /* fsmodule.c */
u32 k_fs_base(void);
extern const struct file_type { u32 type; char name[9]; } file_types[];     /* ends with 0 */
void disc_in_memory(u32 sectors, int make);     /* disc.c */
u32 disc_least(u32 drive);
u32 k_page_shift(void);                         /* kernel.c */
u32 k_pages(void);
u32 k_address_of(u32 page);                     /* ~0: not mapped */
void filer_discs(void);                         /* filer.c */
const char *disc_called(u32 drive);             /* the name last read there */
u32 disc_option(u32 drive);                     /* disc.c: *Opt 4 of its disc */
u32 config_wimp_mode(void);                     /* config.c: *Configure WimpMode */
unsigned long long k_mode_check(u32 mode);      /* kernel.c */
void screen_reset(int up, u32 interlace_off, u32 sync);
void screen_byte(swi_frame *f);
void mouse_step(u32 n);
void no_scroll(u32 on);
void boot_done(void);                           /* config.c */
u32 k_floppy(u32 write, u32 sector, u8 *p, u32 n);     /* floppy.c */
typedef struct { u32 drive, track, side, sector, single; } floppy_place;
int floppy_do(const floppy_place *a, u32 op, u8 *p, u32 size);
u32 floppy_error(u32 d);
void floppy_look(u32 sector);
void floppy_image(u8 *p);                      /* drive 6 is there; 0: no more */
int new_disc(u32 d, u32 total, u32 is_new, const char *name);   /* disc.c */
void disc_changed(u32 d);
u32  disc_sectors(u32 write, u32 sector, u8 *p, u32 n);         /* hard.c */
u32  cache_sectors(u32 write, u32 s, u8 *p, u32 n);     /* cache.c */
u32  cached(u32 kind, u32 write, u32 s, u8 *p, u32 n);
void cache_start(void);
void sectors_forget(u32 d);
void disc_written(u32 d);                       /* by something else */
int disc_find(const char *s, u32 ram);
u32 disc_root(u32 d);
const oserror *disc_missing(void);
u32 ask_for_disc(const char *name);              /* wimpin.c: 0 = it is there now */
int disc_in_use(u32 d);
u32 disc_size(u32 d);
u32 k_disc_name(u32 sector, char *to);
u32 k_drive(const char *s);
void k_name(const char *s, char *to);
#define MODES   ((const u32 (*)[12])0x03879220) /* VD_MODES of ../vdu.h */
u32 config_mode(void);
u32 config_hard_discs(void);
u32 config_step(u32 d);
u32 config_drive(void);
u32 config_floppies(void);
void sound_default(u32 v);
void sprite_reset(u32 pages);                    /* sprite.c */
void *sprite_area(u32 *size);
u32 sprite_change(int bytes);
u32 font_cache(int more);                       /* bytes more or fewer -> how large it is */
void name_sprite(u32 get, u32 n);
const oserror *sprite_file(const u32 *r);
void no_directory(void);                        /* *NoDir */
void k_dismounted(u32 drive);
u32 k_resolve(const char *s, u32 *r);
int disc_same(const char *a, const char *b, int into);
void *get_room(u32 n);                          /* wimp.c: in the module area */
void give_back(void *p);
int copy_cursor(u32 *x, u32 *y);                /* keys.c: 1 if there is an input cursor */
void k_copy_end(void);
void keys_reset(void);
void desktop_keys(int on);
void redirect_program_end(void);                /* redirect.c */
void redirect_keep(u32 *to);                    /* 3 words */
void redirect_set(const u32 *from);
void redirect_off(void);
int redirected(void);                           /* the output */
void k_redirect_none(void);
void k_closed(u32 handle);
u32 k_print_next(u32 take);                     /* printer.c */
int k_print_pause(void);
void k_print_flush(void);
void serial_reset(u32 baud, u32 data);          /* serial.c */
int serial_there(void);
void k_serial_go(void);
u32 k_serial_next(void);
u32 k_serial_buffer(u32 n, u32 why, u32 c);
void k_serial_out(u32 c);
const oserror *serial_none(void);
void k_flush(u32 n);
void os_event(u32 n, u32 a, u32 b);                /* hooks.c: if it is enabled */
#endif
