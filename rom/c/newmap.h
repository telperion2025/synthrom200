/* SPDX-License-Identifier: Apache-2.0
 * newmap.h - discs in E format, for disc.c, hard.c and floppy.c
 */
#define NEW_OBJECT  (1u << 28)          /* in the number of a sector: of an object */
#define NEW_SHARED  (1u << 27)

void new_map_reset(void);
int  new_map(u32 d);                    /* call it before any of those below */
void new_map_forget(u32 d);
u32  new_free(void);                    /* bytes */
const u8 *new_record(void);
u32  new_number(u32 drive, u32 address);
u32  new_start(u32 drive, u32 address, u32 length);
u32  new_address(u32 s);
u32  new_root(void);
u32  k_mapped(u32 write, u32 s, u8 *p, u32 n);
u32  new_allocate(u32 d, u32 n);
u32  new_extend(u32 s, u32 n);
u32  new_release(u32 s);
void new_map_as_old(u8 *p);
u32  new_option(u32 option);
u32  new_map_create(u32 d, const char *name);
u32  new_name(const char *name);
u32  new_copies(u32 d);
u32  new_repair(void);
u32  new_holder(u32 d, u32 at, u32 *spare);
u32  new_defect(u32 at, u32 spare);
u32  new_compact(u32 d);                        /* *Compact */
u32  k_move(u32 from, u32 to, u32 n);           /* disc.c */
u32  new_mark(u32 s, u32 n, u32 *used);
u32  new_unknown(u32 d, const u32 *used);
u32  floppy_sectors(u32 d);             /* floppy.c */
