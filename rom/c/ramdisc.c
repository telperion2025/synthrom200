/* SPDX-License-Identifier: Apache-2.0
 * ramdisc.c - the RAM disc, drive 7 of disc.c: a disc like the others, with its
 * sectors in memory from RAM_DISC on.
 *
 * Written from the public RISC OS 2 descriptions only: *Configure RamFsSize says
 * how large it is from the next hard reset on, and OS_ChangeDynamicArea, area
 * 5, changes the size at once.  areas.c gives it its pages.
 */
#include "kernel.h"

#define RAM_DISC   0x1000000u
#define DISC_SIZE  WORD(0x01807F24)             /* RS_DISC: bytes */
#define CSD        WORD(0x1F90)
#define LIBRARY    WORD(0x1FB0)

/* The current directory of the filing system that is not the current one. */
static u32 others[2] __attribute__((section(".kernel_bss")));
/* No filing system is selected while CSD is 0 and this is not: 1 + CSD then. */
static u32 none __attribute__((section(".kernel_bss")));

u32 ram_disc_size(void) { return DISC_SIZE; }

/* n sectors from or to p -> 1, or 0 if there are none. */
u32 ram_disc_sectors(u32 write, u32 sector, u8 *p, u32 n)
{
    u8 *at = (u8 *)(RAM_DISC + (sector << 8));
    if (sector + n > DISC_SIZE >> 8) return 0;
    if (write) mem_copy(at, p, n << 8);
    else mem_copy(p, at, n << 8);
    return 1;
}

/* At a reset: the current directory is on another disc. */
void ram_disc_forget(void)
{
    mem_set(others, 0, sizeof others);
    none = 0;
}
/* It has no memory any more. */
void ram_disc_gone(void)
{
    disc_reset();
    fs_forget(1);
}

/* *RAM and *ADFS: the current directory is on a disc of that group -> 0 if
 * there is none. */
u32 k_filing_system(u32 ram)
{
    u32 was, group;
    if (ram == 1 ? !hard_ready(7) : ram && !created_there(ram)) return 0;
    if (fs_is_none()) CSD = none - 1;
    none = 0;
    was = CSD;
    fs_selected();
    group = csd_group();
    if (group == ram) return 1;
    if (group > 1) created_leave(was, UNIT_OF(UNIT_OF_CSD));
    else others[group] = was;
    CSD = other_directory(ram);
    UNIT_OF(UNIT_OF_CSD) = CREATED_UNIT;
    return 1;
}
/* OS_FSControl 14 with 0: names without a filing system are errors until one
 * is selected, or a directory. */
void fs_none(void)
{
    if (!fs_is_none()) none = 1 + CSD;
    CSD = 0;
}
int fs_is_none(void) { return none && !CSD; }
/* Where names of that filing system start if it is not the current one. */
u32 other_directory(u32 ram)
{
    if (ram > 1) return created_directory(ram);
    return others[ram] ? others[ram] : ram ? 7u << 29 | 2 : 2;
}
/* That filing system is not there any more. */
void fs_forget(u32 ram)
{
    if (csd_group() == ram) CSD = other_directory(0);
    directories_forget(ram);
    if (ram == 1) others[1] = 0;
}
