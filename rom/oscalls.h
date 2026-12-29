/* SPDX-License-Identifier: Apache-2.0
 * oscalls.h - filing, variable, line-input and environment SWIs.
 *
 * Written from the public RISC OS 2 register descriptions only.  Included by
 * mksynthrom.c, which provides the encoders and the primitives named "x_*".
 *
 * Conventions.  The dispatcher enters a handler with r0-r3 as the caller set
 * them and this frame at the stack pointer:
 *   F_R4.. r4-r10, F_LR return address + flags, F_R0.. r0-r3
 * r4-r12 are free.  A handler writes its results into the frame and leaves
 * through "oc_ret", so every register it does not write is preserved.  To
 * fail, branch through oc_fail() with the caller's stack level restored.
 *
 * File handles are 1-16.  Slot h is at OC_SLOTS + 16 * (h - 1): state (1 open,
 * 3 open and read past the end), data address, extent, pointer.  ADFS files
 * have the data address OC_ADFS, their start sector at OC_STARTS + 8 * (h - 1)
 * and a record at OC_FILES + 32 * (h - 1), OF_* below.
 *
 * Writing.  A file on an old-map disc is one run of sectors.  One that
 * outgrows its run gets the free sectors after it, or is copied to a run at
 * least twice as long; what is left over is freed when it is closed.  The new run is written and entered in the
 * directory before the old one is freed, so a crash can lose sectors but
 * never gives two files the same ones.  The buffered sector is written back
 * when another one is needed and when any file is closed.
 */
#ifndef ROM_OSCALLS_H
#define ROM_OSCALLS_H

enum { F_R4 = 0, F_R5 = 4, F_R6 = 8, F_LR = 28, F_NUM = 36,
       F_R0 = 40, F_R1 = 44, F_R2 = 48, F_R3 = 52 };

#define C_FLAG     0x20000000u
#define OC_ADFS    0x3700u      /* data address that marks an ADFS file */
#define OC_MODULE  0x3600u      /* and one of a filing system in a module */
#define OC_BUF     0x7D00u      /* one buffered sector */
#define OC_TEXT    0x7E00u      /* number as text, variable name to expand */
#define OC_TAG     0x40u        /* +: number of the sector in OC_BUF + 1, or 0;
                                 * then the saved directory and return address */
#define OC_POWERS  0x7BD80u     /* ROM offset: powers of ten */
#define OC_NAME    0x7F00u      /* file name in use, ended by 0 */
#define OC_HANDLES 16u
#define OC_SLOTS   0x5100u
#define OC_STARTS  0x5200u
#define OC_FILES   0x5300u      /* records of 32 bytes */
#define OF_FLAGS   0u           /* 1: may be written, 2: was changed */
#define OF_DIR     4u           /* sector of its directory */
#define OF_SPACE   8u           /* sectors allocated */
#define OF_NAME    12u          /* name in the directory, 10 bytes */
#define OC_STATE   (RMA_BASE + 0x3880u)  /* +0 frame address for oc_abort,
                                          * +4 not 0: OC_BUF not yet on disc,
                                          * +8 not 0: in OS_ReadLine */
#define OC_DIR     0x4400u      /* directory buffer: entries from +5 */
#define OC_DINFO   0x4D00u      /* about it, words: c/disc.c */
#define DI_VALID   0x00u        /* 0: the last one could not be read, */
#define DI_SECTOR  0x04u
#define DI_PARENT  0x08u        /* sector of its parent */
#define DI_LIMIT   0x0Cu        /* most entries it can have */
#define DI_REASON  0x10u        /* because no disc has that name */
#define DI_NAME    0x18u        /* 12 bytes, ends with 0 */
#define DINFO(rd, off) do { I(A_MOV_IMM(rd, OC_DINFO)); \
                            I(A_LDR(rd, rd, off)); } while (0)
#define OC_VARS    (RMA_BASE + 0x1000u)  /* system variables */
#define OC_NVARS   32
#define OC_VARSIZE 0x140u       /* +0 type + 1, +4 length, +8 see clock.h, +16 name, +64 value */
#define OC_ERRORS  0x75000u     /* ROM offset: {number, text[32]} */
#define OC_DEFAULT 0x759F0u     /* ROM offset: default handler, MOV pc, r14 */

#define OC_ERROR_LIST(X) \
    X(E_CHANNEL,   0x0DE, "Bad file handle") \
    X(E_EOF,       0x0DF, "End of file") \
    X(E_UPDATE,    0x0C1, "Not open for update") \
    X(E_OUTSIDE,   0x0B7, "Outside file") \
    X(E_NOTFOUND,  0x0D6, "File not found") \
    X(E_ISDIR,     0x0A8, "Is a directory") \
    X(E_LOCKED,    0x0C3, "Locked") \
    X(E_NOTEMPTY,  0x0B4, "Directory not empty") \
    X(E_HANDLES,   0x0C0, "Too many open files") \
    X(E_FULL,      0x0C6, "Disc full") \
    X(E_DISC,      9,     "Disc read error") \
    X(E_REASON,    2,     "Bad reason code") \
    X(E_OPEN,      0x0C2, "File open") \
    X(E_ACCESS,    0x0BD, "Access violation") \
    X(E_CHANGED,   0x0C8, "Disc changed") \
    X(E_WRITE,     0x0C7, "Disc error") \
    X(E_BADNAME,   0x0CC, "Bad name") \
    X(E_NODISC,    0x0D4, "Disc not found") \
    X(E_NOTDIR,    0x0AF, "Not a directory") \
    X(E_RENAME,    0x0B0, "Bad rename") \
    X(E_EXISTS,    0x0C4, "Already exists") \
    X(E_INUSE,     0x096, "Can't delete current directory") \
    X(E_SELFCOPY,  0x1C1, "Can't copy into itself") \
    X(E_NOADDR,    0x1C0, "Bad address") \
    X(E_NOVAR,     0x124, "System variable not found") \
    X(E_VARTYPE,   0x122, "Bad variable type") \
    X(E_VARROOM,   0x123, "No room for variable") \
    X(E_OVERFLOW,  0x1E4, "Buffer overflow") \
    X(E_VECTOR,    0x1A0, "Bad vector number") \
    X(E_NOVECTOR,  0x1A1, "Bad vector release") \
    X(E_TIME,      0x1A2, "Bad time interval") \
    X(E_EXPR,      0x1A3, "Mistake in expression") \
    X(E_OPERAND,   0x1A4, "Unknown operand") \
    X(E_DIVZERO,   0x012, "Division by zero") \
    X(E_RMA,       0x101, "No room in module area") \
    X(E_CLOCK,     0x1A5, "Bad date or time") \
    X(E_DEPTH,     0x1A6, "Too many aliases") \
    X(E_NOMODULE,  0x102, "Module not found") \
    X(E_BADMODULE, 0x104, "Not a relocatable module") \
    X(E_TOOOLD,    0x105, "Module is missing or too old") \
    X(E_NOINSTANCE, 0x103, "Module instance not found") \
    X(E_INSTANCE,  0x106, "Module instance already exists") \
    X(E_NOMORE,    0x107, "No more modules") \
    X(E_NOBLOCK,   0x108, "Not a module area block") \
    X(E_PARAMETERS, 0x0DC, "Wrong number of parameters") \
    X(E_NOSWI,     0x1E7, "Unknown SWI name") \
    X(E_NOMOVE,    0x1C0, "Unable to move memory") \
    X(E_HEAPREASON, 0x180, "Bad reason for OS_Heap") \
    X(E_HEAPINIT,  0x181, "Heap too small") \
    X(E_NOHEAP,    0x182, "Not a heap") \
    X(E_VERSION,   0x0F7, "ROM200 2.00") \
    X(E_AREA,      0x1C3, "Unknown dynamic area") \
    X(E_NORAM,     0x1C4, "There is no RAM disc") \
    X(E_MODE,      0x019, "Bad mode") \
    X(E_NOSPRITES, 0x082, "No sprite memory") \
    X(E_SPRITEROOM, 0x083, "Not enough room for sprites") \
    X(E_NOSPRITE,  0x086, "Sprite doesn't exist") \
    X(E_NOMASK,    0x087, "Sprite has no mask") \
    X(E_SPRITEFILE, 0x08A, "Not a sprite file") \
    X(E_SPRITESIZE, 0x08B, "Bad size or place of a sprite") \
    X(E_SPRITETHERE, 0x08C, "Sprite already exists") \
    X(E_HEAPFULL,  0x184, "Not enough room in heap") \
    X(E_HEAPBLOCK, 0x185, "Not a heap block") \
    X(E_HEAPSHRINK, 0x187, "Heap can't shrink so far")
#define X(id, num, text) id,
enum oc_error { OC_ERROR_LIST(X) E_COUNT };
#undef X

/* Branch or call to a label, defined before or after this point. */
static void oc_to(rom_asm *ra, uint32_t cond, const char *to, uint32_t *rom,
                  uint32_t **cp, uint32_t *pcp)
{
    static char site[4096][8];
    static unsigned n;
    if (n >= sizeof site / sizeof site[0]) {
        fprintf(stderr, "oscalls: too many branches\n");
        exit(1);
    }
    snprintf(site[n], sizeof site[n], "oc%u", n);
    ra_branch(ra, site[n], cond, rom, cp, pcp);
    ra_patch_sym(ra, site[n], to);
    n++;
}

static void oc_when_started(rom_asm *ra, const char *to, uint32_t *rom,
                            uint32_t **cp, uint32_t *pcp);

static void oc_error_table(uint32_t *rom)
{
#define X(id, num, text) { num, text },
    static const struct { uint32_t num; char text[32]; } e[] = { OC_ERROR_LIST(X) };
#undef X
    _Static_assert(OC_ERRORS + sizeof e <= OC_DEFAULT, "error table size");
    memcpy((uint8_t *)rom + OC_ERRORS, e, sizeof e);
    rom[OC_DEFAULT / 4] = A_MOV_REG(15, 14);
}

#define I(x)     do { uint32_t w_ = (x); *c++ = w_; pc += 4; } while (0)
#define L(name)  (void)ra_label(ra, name, ROM_BASE_ADDR + (uint32_t)(c - rom) * 4)
#define TO(cond, to) oc_to(ra, cond, to, rom, &c, &pc)
#define B(to)    TO(0xEA000000u, to)
#define BEQ(to)  TO(0x0A000000u, to)
#define BNE(to)  TO(0x1A000000u, to)
#define BHS(to)  TO(0x2A000000u, to)
#define BLO(to)  TO(0x3A000000u, to)
#define BMI(to)  TO(0x4A000000u, to)
#define BVS(to)  TO(0x6A000000u, to)
#define BHI(to)  TO(0x8A000000u, to)
#define BLS(to)  TO(0x9A000000u, to)
#define CALL(to) TO(0xEB000000u, to)
#define RET()    I(A_MOV_REG(15, 14))
#define PUSH(l)  I(A_STMDB(13, l))
#define POP(l)   I(A_LDMIA(13, l))
#define FAIL_IF(cond, err) do { I(A_MOV_IMM(12, err)); TO(cond, "oc_fail"); } while (0)
#define FAIL(err)  FAIL_IF(0xEA000000u, err)
#define IF_EQ 0x0A000000u
#define IF_NE 0x1A000000u
#define IF_HS 0x2A000000u
#define IF_LO 0x3A000000u
#define IF_HI 0x8A000000u
#define IF_LS 0x9A000000u
/* Fail from any depth, once oc_frame has been called. */
#define ABORT_IF(cond, err) do { I(A_MOV_IMM(12, err)); TO(cond, "oc_abort"); } while (0)
#define ABORT(err) ABORT_IF(0xEA000000u, err)
/* For files of filing systems in modules, c/fsmodule.c does the rest. */
#define IF_MODULE(rs) do { I(A_LDR(rs, 4, 4)); I(A_CMP_IMM(rs, OC_MODULE)); \
                           BEQ("oc_module"); } while (0)
/* rd = file record of slot r4 */
#define RECORD(rd) do { I(A_SUB_IMM(rd, 4, OC_SLOTS)); I(A_MOV_LSL(rd, rd, 1)); \
                        I(A_ADD_IMM(rd, rd, OC_FILES)); } while (0)
#define STATE(rd) do { I(A_MOV_IMM(rd, RMA_BASE)); \
                       I(A_ADD_IMM(rd, rd, OC_STATE - RMA_BASE)); } while (0)
#define A_AND_REG(rd, rn, rm) (0xE0000000u | (uint32_t)(rn) << 16 | (uint32_t)(rd) << 12 | (uint32_t)(rm))
#define CARRY_SET() do { I(A_LDR(12, 13, F_LR)); I(A_ORR_IMM(12, 12, C_FLAG)); \
                         I(A_STR(12, 13, F_LR)); } while (0)
#define CARRY_CLEAR() do { I(A_LDR(12, 13, F_LR)); I(A_BIC_IMM(12, 12, C_FLAG)); \
                           I(A_STR(12, 13, F_LR)); } while (0)

/* Workspace of the commands and SWIs that are not about files. */
#define OW_BASE    (RMA_BASE + 0x7500u)
#define OW_EXEC    0x000u       /* handle of the *Exec file, or 0 */
#define OW_SPOOL   0x004u       /* and of the *Spool file */
#define OW_KEYPOS  0x008u       /* what was typed of OW_KEY, */
#define OW_KEYLEN  0x00Cu       /* of this many characters */
#define OW_OPT1    0x010u       /* *Opt 1 */
#define OW_VAL     0x014u       /* a number */
#define OW_TIME    0x018u       /* OS_Word 1: time at tick 0, 2 words */
#define OW_INTERVAL 0x020u      /* OS_Word 3: 2 words */
#define OW_OBEY    0x028u       /* files being obeyed: see start.h */
#define OW_DEPTH   0x02Cu       /* aliases of aliases */
#define OW_EXPLICIT 0x030u      /* it was *Run */
#define OW_MODULES 0x034u       /* loaded modules: see modules.h */
#define OW_PRINTER 0x038u       /* handle of the file for the printer: c/printer.c */
#define OW_NAME    0x040u       /* name of a variable, 64 bytes */
#define OW_TIMEBUF 0x080u
#define OW_DISC    0x0F0u       /* name of the disc */
#define OW_KEY     0x100u       /* text of the function key being typed */
#define OW_VALUE   0x200u       /* new value of a variable */
#define OW_EXPR    0x300u       /* expression, after OS_GSTrans */
#define OW_ARENA   0x400u       /* texts made while evaluating it */
#define OW_ARENA_END 0x600u
#define OW_RESULT  0x600u       /* text of a command */
#define OW_COMMAND 0x700u       /* command inside *If */
#define OW_SIZE    0x800u
#define OW(rd, off) do { I(A_MOV_IMM(rd, RMA_BASE)); \
        I(A_ADD_IMM(rd, rd, OW_BASE - RMA_BASE)); \
        if ((off) != 0) I(A_ADD_IMM(rd, rd, off)); } while (0)

/* rd = the end of application space, which the window manager moves.  At boot
 * it is what the RAM leaves; rs is used. */
#define MEMORY_LIMIT(rd) do { \
        I(A_MOV_IMM(rd, RMA_BASE)); \
        I(A_LDR(rd, rd, VD_BASE - RMA_BASE + VD_APPEND)); } while (0)
#define VD_APPEND  0x0FCu
#define BOOT_LIMIT(rd, rs) do { \
        I(A_MOV_IMM(rd, 0x20)); \
        I(A_LDR(rd, rd, 0)); \
        I(A_MOV_REG(rs, rd)); \
        I(A_CMP_IMM(rs, 0x100000)); \
        I(COND_HI(A_SUB_IMM(rd, rd, VIDEO_MORE))); \
        I(COND_LO(A_MOV_IMM(rs, 0x100000))); \
        I(A_CMP_IMM(rs, 0x400000)); \
        I(COND_HI(A_MOV_IMM(rs, 0x400000))); \
        I(A_LSR_IMM(rs, rs, 3));                /* module area heap */ \
        I(A_SUB_REG(rd, rd, rs)); \
        I(A_SUB_IMM(rd, rd, SYSTEM_RAM)); } while (0)

/* rd = the size of the screen memory. */
#define VIDEO_LIMIT(rd) do { \
        I(A_MOV_IMM(rd, 0x20)); \
        I(A_LDR(rd, rd, 0)); \
        I(A_CMP_IMM(rd, 0x100000)); \
        I(A_MOV_IMM(rd, VIDEO_SIZE)); \
        I(COND_HI(A_ADD_IMM(rd, rd, VIDEO_MORE))); } while (0)

/* Of the screen driver, vdu.h, and OS_Byte, bytes.h */
#define VD_BASE    (RMA_BASE + 0x400u)
#define VD_FRAMES  0x0C4u       /* vertical syncs so far */
#define VD_OSB     0x390u       /* OS_Byte variables 166 to 255, a byte each */
#define BY(n)      (VD_OSB + (n) - 166u)
#define BY_LOAD(rd, n) do { I(A_MOV_IMM(rd, RMA_BASE)); \
                            I(A_ADD_IMM(rd, rd, (VD_BASE - RMA_BASE))); \
                            I(A_LDRB(rd, rd, BY(n))); } while (0)

#include "irq.h"

static void emit_os_calls(rom_asm *ra, uint32_t *rom, uint32_t **cp, uint32_t *pcp)
{
    uint32_t *c = *cp, pc = *pcp;

    /* Leave with the frame's r0-r3; or fail with error number r12. */
    L("oc_ret");
    I(A_ADD_IMM(12, 13, F_R0));
    I(A_LDM_NOWB(12, 0x000Fu));
    B("x_done");
    L("oc_abort");
    STATE(1);
    I(A_LDR(13, 1, 0));
    L("oc_fail");
    I(A_MOV_LSL(1, 12, 5));
    I(A_ADD_REG_LSL(1, 1, 12, 2));             /* index * 36 */
    I(A_ADD_IMM(1, 1, ROM_BASE_ADDR));
    I(A_ADD_IMM(1, 1, OC_ERRORS & 0xFF0000u));
    I(A_ADD_IMM(1, 1, OC_ERRORS & 0xFF00u));
    I(A_LDR_POST(0, 1, 4));
    CALL("x_raise");
    I(A_ADD_IMM(12, 13, F_R0));
    I(A_LDM_NOWB(12, 0x000Fu));
    I(A_MOV_IMM(0, 0));
    B("x_done");

    /* ---- open files ---- */

    /* r1 = handle -> r4 = slot, r5 = ADFS slot.  Fails if it is not open. */
    L("oc_slot");
    I(A_SUB_IMM(4, 1, 1));
    I(A_CMP_IMM(4, OC_HANDLES));
    FAIL_IF(IF_HS, E_CHANNEL);
    I(A_MOV_LSL(5, 4, 3));
    I(A_ADD_IMM(5, 5, OC_STARTS));
    I(A_MOV_LSL(4, 4, 4));
    I(A_ADD_IMM(4, 4, OC_SLOTS));
    I(A_LDR(6, 4, 0));
    I(A_CMP_IMM(6, 0));
    FAIL_IF(IF_EQ, E_CHANNEL);
    L("oc_frame");                              /* uses r7 */
    STATE(7);
    I(A_STR(13, 7, 0));
    RET();

    /* r4/r5 = slot, r2 = position -> r7 = address of that byte, good to the
     * end of its 256-byte block.  Keeps r1-r6, r8, r10, r11. */
    L("oc_byte");
    I(A_LDR(7, 4, 4));
    I(A_CMP_IMM(7, OC_ADFS));
    I(COND_NE(A_ADD_REG(7, 7, 2)));
    I(COND_NE(A_MOV_REG(15, 14)));
    PUSH(0x4D7Eu);
    I(A_LDR(5, 5, 0));
    I(A_LSR_IMM(6, 2, 8));
    I(A_ADD_REG(5, 5, 6));
    I(A_MOV_IMM(3, 0));
    CALL("oc_buffer");
    POP(0x4D7Eu);
    I(A_AND_IMM(7, 2, 0xFF));
    I(A_ADD_IMM(7, 7, OC_BUF));
    RET();

    /* Brings sector r5 into OC_BUF; if r3 is not 0 it is a new sector and
     * the buffer is cleared.  Uses r0, r1, r3, r5-r10. */
    L("oc_buffer");
    I(A_ADD_IMM(6, 5, 1));
    I(A_MOV_IMM(8, OC_TEXT));
    I(A_LDR(9, 8, OC_TAG));
    I(A_CMP_R(6, 9));
    I(COND_EQ(A_MOV_REG(15, 14)));
    PUSH(0x4000u);
    CALL("oc_flush");
    I(A_MOV_IMM(9, 0));
    I(A_STR(9, 8, OC_TAG));
    I(A_MOV_IMM(7, OC_BUF));
    I(A_CMP_IMM(3, 0));
    BEQ("oc_buffer_read");
    I(A_MOV_IMM(3, 0x100));
    L("oc_buffer_clear");
    I(A_SUBS_IMM(3, 3, 1));
    I(A_STRB_REG(9, 7, 3));
    BNE("oc_buffer_clear");
    B("oc_buffer_tag");
    L("oc_buffer_read");
    PUSH(0x183Eu);
    CALL("x_read");
    POP(0x183Eu);
    I(A_CMP_IMM(0, 0));
    ABORT_IF(IF_EQ, E_DISC);
    L("oc_buffer_tag");
    I(A_ADD_IMM(6, 5, 1));
    I(A_MOV_IMM(8, OC_TEXT));
    I(A_STR(6, 8, OC_TAG));
    POP(0x4000u);
    RET();

    /* Writes the buffered sector if it was changed.  Keeps all registers. */
    L("oc_flush");
    PUSH(0x5FFFu);
    STATE(8);
    I(A_LDR(0, 8, 4));
    I(A_CMP_IMM(0, 0));
    BEQ("oc_flush_end");
    I(A_MOV_IMM(0, 0));
    I(A_STR(0, 8, 4));
    I(A_MOV_IMM(9, OC_TEXT));
    I(A_LDR(5, 9, OC_TAG));
    I(A_SUBS_IMM(5, 5, 1));
    BLO("oc_flush_end");                        /* drives 4 to 7 have bit 31 */
    I(A_MOV_IMM(7, OC_BUF));
    CALL("x_write_on");
    I(A_CMP_IMM(0, 0));
    BNE("oc_flush_end");
    I(A_MOV_IMM(9, OC_TEXT));
    I(A_STR(0, 9, OC_TAG));
    ABORT(E_WRITE);
    L("oc_flush_end");
    POP(0x5FFFu);
    RET();

    /* r4/r5 = ADFS slot that may be written, r0 = byte: writes it at the
     * pointer and moves that on.  Keeps all registers. */
    L("oc_put");
    PUSH(0x5FFFu);
    I(A_LDR(2, 4, 12));
    RECORD(11);
    I(A_LDR(3, 11, OF_SPACE));
    I(A_MOV_LSL(3, 3, 8));
    I(A_CMP_R(2, 3));
    BLO("oc_put_room");
    CALL("oc_grow");
    L("oc_put_room");
    I(A_LDR(5, 5, 0));
    I(A_LSR_IMM(6, 2, 8));
    I(A_ADD_REG(5, 5, 6));
    I(A_MOV_IMM(3, 0));
    I(A_TST_IMM(2, 0xFF));
    I(A_LDR(6, 4, 8));
    BNE("oc_put_old");
    I(A_CMP_R(2, 6));
    I(COND_CS(A_MOV_IMM(3, 1)));                /* at the end: a new sector */
    L("oc_put_old");
    CALL("oc_buffer");
    I(A_LDR(0, 13, 0));
    I(A_AND_IMM(7, 2, 0xFF));
    I(A_ADD_IMM(7, 7, OC_BUF));
    I(A_STRB(0, 7, 0));
    STATE(8);
    I(A_MOV_IMM(0, 1));
    I(A_STR(0, 8, 4));
    I(A_STR(0, 4, 0));
    I(A_MOV_IMM(0, 3));
    I(A_STR(0, 11, OF_FLAGS));
    I(A_ADD_IMM(2, 2, 1));
    I(A_STR(2, 4, 12));
    I(A_LDR(6, 4, 8));
    I(A_CMP_R(2, 6));
    I(COND_CS(A_STR(2, 4, 8)));
    POP(0x5FFFu);
    RET();

    /* Gives slot r4/r5 more sectors, so that position r2 is inside them.
     * Keeps all registers.  Frame: +0 new sector, +4 sectors, +8 old sector,
     * +12 sectors still to copy, +16 r0-r12. */
    L("oc_grow");
    PUSH(0x5FFFu);
    I(A_SUB_IMM(13, 13, 16));
    CALL("oc_flush");
    I(A_MOV_IMM(8, OC_TEXT));
    I(A_MOV_IMM(0, 0));
    I(A_STR(0, 8, OC_TAG));
    I(A_LDR(0, 5, 0));
    I(A_STR(0, 13, 8));
    I(A_LDR(0, 4, 8));
    I(A_ADD_IMM(0, 0, 0xFF));
    I(A_LSR_IMM(0, 0, 8));
    I(A_STR(0, 13, 12));
    RECORD(9);
    I(A_LDR(0, 9, OF_SPACE));
    I(A_MOV_LSL(0, 0, 1));
    I(A_CMP_IMM(0, 16));
    I(COND_LO(A_MOV_IMM(0, 16)));
    I(A_LSR_IMM(10, 2, 8));
    I(A_ADD_IMM(10, 10, 1));                    /* sectors needed */
    I(A_CMP_R(0, 10));
    I(COND_LO(A_MOV_REG(0, 10)));
    I(A_STR(0, 13, 4));
    /* The sectors after the file: as many as wanted, 15 to spare, or none. */
    I(A_LDR(11, 9, OF_SPACE));
    I(A_CMP_IMM(11, 0));
    BEQ("oc_grow_move");
    for (unsigned i = 0; i < 3; i++) {
        if (i == 1) I(A_ADD_IMM(0, 10, 15));
        if (i == 2) I(A_MOV_REG(0, 10));
        I(A_SUB_REG(0, 0, 11));
        I(A_MOV_REG(8, 0));
        I(A_LDR(1, 13, 8));
        I(A_ADD_REG(1, 1, 11));
        CALL("x_extend");
        I(A_CMP_IMM(0, 0));
        BNE("oc_grow_here");
    }
    L("oc_grow_move");
    I(A_LDR(0, 13, 4));
    I(A_LDR(1, 9, OF_DIR));                     /* on the same disc */
    CALL("x_alloc");
    I(A_CMP_IMM(0, 0));
    BNE("oc_grow_got");
    I(A_STR(10, 13, 4));                        /* no room for spare ones */
    I(A_MOV_REG(0, 10));
    I(A_LDR(1, 9, OF_DIR));
    CALL("x_alloc");
    I(A_CMP_IMM(0, 0));
    ABORT_IF(IF_EQ, E_FULL);
    L("oc_grow_got");
    I(A_STR(0, 13, 0));
    I(A_MOV_IMM(10, 0));
    L("oc_grow_copy");
    I(A_LDR(0, 13, 12));
    I(A_CMP_R(10, 0));
    BHS("oc_grow_copied");
    static const char *const io[] = { "x_read", "x_write" };
    for (unsigned i = 0; i < 2; i++) {
        I(A_LDR(5, 13, i ? 0 : 8));
        I(A_ADD_REG(5, 5, 10));
        I(A_MOV_IMM(7, OC_BUF));
        PUSH(0x0400u);
        CALL(io[i]);
        POP(0x0400u);
        I(A_CMP_IMM(0, 0));
        BEQ("oc_grow_bad");
    }
    I(A_ADD_IMM(10, 10, 1));
    B("oc_grow_copy");
    L("oc_grow_bad");
    I(A_LDR(0, 13, 0));
    I(A_LDR(1, 13, 4));
    CALL("x_free");
    ABORT(E_DISC);
    L("oc_grow_copied");
    I(A_LDR(4, 13, 16 + 16));
    I(A_LDR(5, 13, 16 + 20));
    I(A_LDR(0, 13, 0));
    I(A_STR(0, 5, 0));
    RECORD(9);
    I(A_LDR(1, 9, OF_SPACE));
    I(A_LDR(0, 13, 4));
    I(A_STR(0, 9, OF_SPACE));
    I(A_MOV_IMM(0, 3));
    I(A_STR(0, 9, OF_FLAGS));
    CALL("oc_entry");
    I(A_LDR(0, 13, 8));
    I(A_CMP_IMM(1, 0));
    BEQ("oc_grow_end");
    CALL("x_free");
    B("oc_grow_end");
    L("oc_grow_here");
    I(A_ADD_REG(11, 11, 8));
    I(A_STR(11, 9, OF_SPACE));
    L("oc_grow_end");
    I(A_ADD_IMM(13, 13, 16));
    POP(0x5FFFu);
    RET();

    /* Writes the extent, start sector and time of slot r4 to its directory
     * entry, which must still be there.  Keeps all registers. */
    L("oc_entry");
    PUSH(0x5FFFu);
    RECORD(9);
    I(A_MOV_IMM(0, 0));
    I(A_MOV_IMM(1, OC_DINFO));
    I(A_STR(0, 1, DI_VALID));                   /* really read the directory */
    I(A_LDR(5, 9, OF_DIR));
    CALL("x_read_dir");
    I(A_CMP_IMM(0, 0));
    ABORT_IF(IF_EQ, E_DISC);
    I(A_MOV_IMM(8, OC_DIR));
    I(A_ADD_IMM(8, 8, 5));
    DINFO(3, DI_LIMIT);
    L("oc_entry_next");
    I(A_MOV_REG(0, 9));
    CALL("oc_same_name");
    BEQ("oc_entry_found");
    I(A_ADD_IMM(8, 8, 26));
    I(A_SUBS_IMM(3, 3, 1));
    BNE("oc_entry_next");
    ABORT(E_CHANGED);
    L("oc_entry_found");
    I(A_LDR(0, 4, 8));
    I(A_ADD_IMM(7, 8, 18));
    CALL("oc_put_word");
    I(A_SUB_IMM(5, 4, OC_SLOTS));
    I(A_LSR_IMM(5, 5, 1));
    I(A_ADD_IMM(5, 5, OC_STARTS));
    I(A_LDR(0, 5, 0));
    CALL("x_address");
    for (uint32_t i = 0; i < 3; i++) {
        I(A_STRB(0, 8, 22 + i));
        I(A_LSR_IMM(0, 0, 8));
    }
    I(A_ADD_IMM(7, 8, 10));
    CALL("oc_word");
    I(A_LSR_IMM(2, 0, 20));
    I(A_ADD_IMM(2, 2, 1));
    I(A_CMP_IMM(2, 0x1000));                    /* has it a type? */
    BNE("oc_entry_write");
    I(A_MOV_LSL(2, 0, 12));
    I(A_LSR_IMM(2, 2, 20));
    CALL("oc_stamp");
    I(A_MOV_REG(0, 2));
    CALL("oc_put_word");
    I(A_ADD_IMM(7, 8, 14));
    I(A_MOV_REG(0, 3));
    CALL("oc_put_word");
    L("oc_entry_write");
    I(A_LDR(5, 9, OF_DIR));
    CALL("oc_write_dir");
    POP(0x5FFFu);
    RET();
    /* Writes OC_DIR to sector r5. */
    L("oc_write_dir");
    PUSH(0x4000u);
    CALL("x_write_dir");
    I(A_CMP_IMM(0, 0));
    ABORT_IF(IF_EQ, E_WRITE);
    POP(0x4000u);
    RET();
    /* Z set if directory entry r8 has the name in file record r0.
     * Uses r0-r2, r7. */
    L("oc_same_name");
    I(A_ADD_IMM(7, 0, OF_NAME));
    I(A_MOV_IMM(1, 0));
    L("oc_same_char");
    I(A_LDRB_REG(0, 8, 1));
    I(A_AND_IMM(0, 0, 0x7F));
    I(A_LDRB_REG(2, 7, 1));
    I(A_CMP_R(0, 2));
    I(COND_NE(A_MOV_REG(15, 14)));
    I(A_ADD_IMM(1, 1, 1));
    I(A_CMP_IMM(1, 10));
    BNE("oc_same_char");
    RET();
    /* r8 = directory entry in directory r11 -> r0 = 0 if the file is not
     * open, 1 if it is, 2 or more if it may be written.  Keeps the rest. */
    L("oc_is_open");
    PUSH(0x43FEu);
    I(A_MOV_IMM(4, OC_SLOTS));
    I(A_MOV_IMM(3, 0));
    I(A_CMP_IMM(8, 0));
    BEQ("oc_is_open_end");
    L("oc_is_open_slot");
    I(A_LDR(0, 4, 0));
    I(A_CMP_IMM(0, 0));
    BEQ("oc_is_open_next");
    I(A_LDR(0, 4, 4));
    I(A_CMP_IMM(0, OC_ADFS));
    BNE("oc_is_open_next");
    RECORD(9);
    I(A_LDR(0, 9, OF_DIR));
    I(A_CMP_R(0, 11));
    BNE("oc_is_open_next");
    I(A_MOV_REG(0, 9));
    CALL("oc_same_name");
    BNE("oc_is_open_next");
    I(A_LDR(0, 9, OF_FLAGS));
    I(A_TST_IMM(0, 1));
    I(A_ORR_IMM(3, 3, 1));
    I(COND_NE(A_ORR_IMM(3, 3, 2)));
    L("oc_is_open_next");
    I(A_ADD_IMM(4, 4, 16));
    I(A_CMP_IMM(4, OC_STARTS));
    BNE("oc_is_open_slot");
    L("oc_is_open_end");
    I(A_MOV_REG(0, 3));
    POP(0x43FEu);
    RET();

    /* OS_BGet: r1 = handle -> r0 = byte, C clear; C set at the end. */
    L("oc_bget");
    CALL("oc_slot");
    IF_MODULE(2);
    I(A_LDR(2, 4, 12));
    I(A_LDR(3, 4, 8));
    I(A_CMP_R(2, 3));
    BHS("oc_bget_end");
    CALL("oc_byte");
    I(A_LDRB(0, 7, 0));
    I(A_STR(0, 13, F_R0));
    I(A_ADD_IMM(2, 2, 1));
    I(A_STR(2, 4, 12));
    CARRY_CLEAR();
    B("oc_ret");
    L("oc_bget_end");
    I(A_CMP_IMM(6, 3));                         /* second read past the end */
    FAIL_IF(IF_EQ, E_EOF);
    I(A_MOV_IMM(6, 3));
    I(A_STR(6, 4, 0));
    I(A_MOV_IMM(0, 0));
    I(A_STR(0, 13, F_R0));
    CARRY_SET();
    B("oc_ret");

    /* Fails unless slot r4 can be written.  Z set: it is an ADFS file. */
    L("oc_writable");
    I(A_LDR(7, 4, 4));
    I(A_CMP_IMM(7, OC_ADFS));
    BEQ("oc_writable_adfs");
    I(A_CMP_IMM(7, ROM_BASE_ADDR));
    FAIL_IF(IF_HS, E_UPDATE);
    RET();                                      /* C clear: not equal */
    L("oc_writable_adfs");
    RECORD(7);
    I(A_LDR(7, 7, OF_FLAGS));
    I(A_TST_IMM(7, 1));
    FAIL_IF(IF_EQ, E_UPDATE);
    I(A_CMP_R(0, 0));
    RET();

    /* OS_BPut: r0 = byte, r1 = handle. */
    L("oc_bput");
    CALL("oc_slot");
    IF_MODULE(12);
    I(A_LDR(12, 13, F_NUM));
    I(A_ORR_IMM(12, 12, SWI_KEEP));
    I(A_STR(12, 13, F_NUM));                    /* r0-r3 come back unchanged */
    CALL("oc_writable");
    BNE("oc_bput_ram");
    CALL("oc_put");
    B("oc_ret");
    L("oc_bput_ram");
    I(A_LDR(2, 4, 12));
    I(A_CMP_IMM(2, 0x100));                     /* RAM files hold 256 bytes */
    FAIL_IF(IF_HS, E_FULL);
    I(A_MOV_REG(2, 0));
    I(A_MOV_REG(0, 1));
    I(A_MOV_REG(1, 2));
    B("x_bput");                                /* r0 = handle, r1 = byte */

    /* OS_Args: r0 = reason, r1 = handle, r2 = value. */
    L("oc_args");
    CALL("oc_try_module");
    I(A_CMP_IMM(1, 0));
    BNE("oc_args_file");
    I(A_CMP_IMM(0, 0xFF));
    BEQ("oc_args_ensure_all");
    I(A_CMP_IMM(0, 0));
    FAIL_IF(IF_NE, E_CHANNEL);
    I(A_MOV_IMM(4, 0x324));                     /* current filing system */
    I(A_LDR(0, 4, 0));
    I(A_CMP_IMM(0, 3));
    BNE("oc_args_system");
    I(A_MOV_IMM(0, 8));                         /* ADFS is 8 to programs, */
    I(A_MOV_IMM(4, 0x1F00));
    I(A_LDR(4, 4, 0x90));
    I(A_LSR_IMM(4, 4, 29));
    I(A_CMP_IMM(4, 7));
    I(COND_EQ(A_MOV_IMM(0, 23)));               /* the RAM disc is 23 */
    L("oc_args_system");
    I(A_STR(0, 13, F_R0));
    B("oc_ret");
    L("oc_args_file");
    CALL("oc_slot");
    I(A_LDR(8, 4, 12));                         /* pointer */
    I(A_LDR(9, 4, 8));                          /* extent */
    I(A_CMP_IMM(0, 0));
    I(COND_EQ(A_MOV_REG(2, 8)));
    BEQ("oc_args_r2");
    I(A_CMP_IMM(0, 2));
    I(COND_EQ(A_MOV_REG(2, 9)));
    BEQ("oc_args_r2");
    I(A_CMP_IMM(0, 1));
    BEQ("oc_args_set");
    I(A_CMP_IMM(0, 3));
    BEQ("oc_args_extent");
    I(A_CMP_IMM(0, 5));
    BEQ("oc_args_eof");
    I(A_CMP_IMM(0, 0xFF));
    BEQ("oc_args_ensure");
    I(A_CMP_IMM(0, 4));
    FAIL_IF(IF_NE, E_REASON);
    I(A_LDR(7, 4, 4));                          /* space allocated */
    I(A_CMP_IMM(7, OC_ADFS));
    RECORD(7);
    I(COND_EQ(A_LDR(2, 7, OF_SPACE)));
    I(COND_EQ(A_MOV_LSL(2, 2, 8)));
    BEQ("oc_args_r2");
    I(A_ADD_IMM(2, 9, 0xFF));
    I(A_BIC_IMM(2, 2, 0xFF));
    B("oc_args_r2");
    L("oc_args_eof");
    I(A_MOV_IMM(2, 0));
    I(A_CMP_R(8, 9));
    I(COND_CS(A_SUB_IMM(2, 2, 1)));             /* -1 at the end, else 0 */
    L("oc_args_r2");
    I(A_STR(2, 13, F_R2));
    B("oc_ret");
    L("oc_args_set");
    I(A_CMP_R(2, 9));
    BLS("oc_args_ptr");
    I(A_LDR(7, 4, 4));
    I(A_CMP_IMM(7, OC_ADFS));
    FAIL_IF(IF_NE, E_OUTSIDE);
    RECORD(7);
    I(A_LDR(7, 7, OF_FLAGS));
    I(A_TST_IMM(7, 1));
    FAIL_IF(IF_EQ, E_OUTSIDE);
    CALL("oc_extend");
    L("oc_args_ptr");
    I(A_STR(2, 4, 12));
    I(A_MOV_IMM(6, 1));
    I(A_STR(6, 4, 0));
    B("oc_ret");
    L("oc_args_extent");
    CALL("oc_writable");
    FAIL_IF(IF_NE, E_REASON);
    CALL("oc_extend");
    I(A_STR(2, 4, 8));
    I(A_CMP_R(8, 2));
    I(COND_CS(A_MOV_REG(8, 2)));
    I(A_STR(8, 4, 12));
    RECORD(7);
    I(A_MOV_IMM(6, 3));
    I(A_STR(6, 7, OF_FLAGS));
    B("oc_ret");
    L("oc_args_ensure_all");
    CALL("oc_frame");
    I(A_MOV_IMM(4, OC_SLOTS));
    L("oc_args_ensure_slot");
    I(A_LDR(6, 4, 0));
    I(A_CMP_IMM(6, 0));
    BEQ("oc_args_ensure_next");
    CALL("oc_ensure");
    L("oc_args_ensure_next");
    I(A_ADD_IMM(4, 4, 16));
    I(A_CMP_IMM(4, OC_STARTS));
    BNE("oc_args_ensure_slot");
    B("oc_ret");
    L("oc_args_ensure");
    CALL("oc_ensure");
    B("oc_ret");

    /* Puts what was written to slot r4 on the disc.  Uses r6, r7. */
    L("oc_ensure");
    I(A_LDR(6, 4, 4));
    I(A_CMP_IMM(6, OC_ADFS));
    I(COND_NE(A_MOV_REG(15, 14)));
    RECORD(7);
    I(A_LDR(6, 7, OF_FLAGS));
    I(A_TST_IMM(6, 2));
    I(COND_EQ(A_MOV_REG(15, 14)));
    PUSH(0x4000u);
    CALL("oc_flush");
    CALL("oc_entry");
    I(A_MOV_IMM(6, 1));
    I(A_STR(6, 7, OF_FLAGS));
    POP(0x4000u);
    RET();

    /* Writes zeros at the end of writable ADFS slot r4/r5 until its extent
     * is at least r2.  Uses r0, r6. */
    L("oc_extend");
    PUSH(0x4000u);
    I(A_MOV_IMM(0, 0));
    L("oc_extend_byte");
    I(A_LDR(6, 4, 8));
    I(A_CMP_R(6, 2));
    BHS("oc_extend_end");
    I(A_STR(6, 4, 12));
    CALL("oc_put");
    B("oc_extend_byte");
    L("oc_extend_end");
    POP(0x4000u);
    RET();

    /* OS_Find: r0 = 0 closes r1 (0 = all); &4x or &Cx opens r1 -> r0 =
     * handle, or 0 if there is no such file. */
    L("oc_find");
    I(A_CMP_IMM(0, 0));
    BNE("oc_find_open");
    CALL("oc_try_module");
    I(A_CMP_IMM(1, 0));
    BEQ("oc_find_all");
    CALL("oc_slot");
    CALL("oc_close");
    B("oc_ret");
    L("oc_find_all");
    CALL("oc_frame");
    I(A_MOV_IMM(4, OC_SLOTS));
    L("oc_find_each");
    I(A_LDR(6, 4, 0));
    I(A_CMP_IMM(6, 0));
    BEQ("oc_find_skip");
    CALL("oc_close");
    L("oc_find_skip");
    I(A_ADD_IMM(4, 4, 16));
    I(A_CMP_IMM(4, OC_STARTS));
    BNE("oc_find_each");
    B("oc_ret");
    /* Closes slot r4, even if writing what is left of it fails.  Uses r6. */
    L("oc_close");
    PUSH(0x4FBFu);
    I(A_SUB_IMM(6, 4, OC_SLOTS));
    I(A_LSR_IMM(6, 6, 4));
    I(A_ADD_IMM(6, 6, 1));
    CALL("in_closed");
    I(A_MOV_IMM(6, 0));
    I(A_STR(6, 4, 0));
    I(A_MOV_IMM(7, 0x314));                     /* open-file count */
    I(A_LDR(6, 7, 0));
    I(A_SUB_IMM(6, 6, 1));
    I(A_STR(6, 7, 0));
    I(A_LDR(6, 4, 4));
    I(A_CMP_IMM(6, OC_ADFS));
    BNE("oc_close_end");
    RECORD(9);
    I(A_LDR(6, 9, OF_FLAGS));
    I(A_TST_IMM(6, 2));
    BEQ("oc_close_end");
    CALL("oc_flush");
    I(A_SUB_IMM(5, 4, OC_SLOTS));
    I(A_LSR_IMM(5, 5, 1));
    I(A_ADD_IMM(5, 5, OC_STARTS));
    I(A_LDR(8, 5, 0));                          /* sector */
    I(A_LDR(2, 4, 8));
    I(A_ADD_IMM(2, 2, 0xFF));
    I(A_LSR_IMM(2, 2, 8));                      /* sectors used */
    I(A_LDR(1, 9, OF_SPACE));
    I(A_SUB_REG(1, 1, 2));                      /* sectors to spare */
    I(A_CMP_IMM(2, 0));
    I(COND_EQ(A_STR(2, 5, 0)));                 /* an empty file has none */
    CALL("oc_entry");
    I(A_ADD_REG(0, 8, 2));
    I(A_CMP_IMM(1, 0));
    BEQ("oc_close_end");
    CALL("x_free");
    L("oc_close_end");
    POP(0x4FBFu);
    RET();

    L("oc_find_open");
    CALL("oc_path");
    I(A_MOV_IMM(10, 2));
    CALL("oc_adfs_only");
    CALL("oc_frame");
    CALL("oc_flush");
    I(A_AND_IMM(4, 0, 0xC0));
    I(A_CMP_IMM(4, 0));
    FAIL_IF(IF_EQ, E_REASON);
    I(A_CMP_IMM(4, 0x80));
    BNE("oc_find_existing");
    /* Output: always a new, empty file. */
    CALL("oc_lookup");
    BEQ("oc_find_create");
    CALL("oc_replace");
    L("oc_find_create");
    CALL("oc_new_name");
    I(A_MOV_IMM(2, 0xFF0));
    I(A_ORR_IMM(2, 2, 0x0D));                   /* type &FFD data */
    CALL("oc_stamp");
    I(A_MOV_IMM(4, 0));
    I(A_MOV_IMM(5, 0));
    PUSH(0x0030u);                              /* nothing to save */
    CALL("oc_save");
    I(A_ADD_IMM(13, 13, 8));
    I(A_CMP_IMM(1, 0));
    FAIL_IF(IF_EQ, E_NOTFOUND);
    I(A_CMP_IMM(0, 1));
    FAIL_IF(IF_NE, E_FULL);
    I(A_LDR(1, 13, F_R1));
    L("oc_find_existing");
    CALL("oc_lookup");
    BEQ("oc_find_none");
    I(A_CMP_IMM(9, 2));
    FAIL_IF(IF_EQ, E_ISDIR);
    CALL("oc_attr");
    I(A_LDR(1, 13, F_R0));
    I(A_TST_IMM(1, 0x80));
    BNE("oc_find_write");
    I(A_TST_IMM(0, 1));
    FAIL_IF(IF_EQ, E_ACCESS);
    CALL("oc_is_open");
    I(A_CMP_IMM(0, 2));
    FAIL_IF(IF_HS, E_OPEN);
    B("oc_find_ready");
    L("oc_find_write");
    I(A_TST_IMM(0, 8));
    FAIL_IF(IF_NE, E_LOCKED);
    I(A_TST_IMM(0, 2));
    FAIL_IF(IF_EQ, E_ACCESS);
    CALL("oc_is_open");
    I(A_CMP_IMM(0, 0));
    FAIL_IF(IF_NE, E_OPEN);
    L("oc_find_ready");
    I(A_MOV_IMM(4, OC_SLOTS));
    I(A_MOV_IMM(0, 1));
    L("oc_find_slot");
    I(A_LDR(7, 4, 0));
    I(A_CMP_IMM(7, 0));
    BEQ("oc_find_use");
    I(A_ADD_IMM(4, 4, 16));
    I(A_ADD_IMM(0, 0, 1));
    I(A_CMP_IMM(0, OC_HANDLES + 1));
    BNE("oc_find_slot");
    FAIL(E_HANDLES);
    L("oc_find_use");
    I(A_MOV_IMM(7, 1));
    I(A_STR(7, 4, 0));
    I(A_MOV_IMM(7, OC_ADFS));
    I(A_STR(7, 4, 4));
    I(A_STR(6, 4, 8));                          /* extent */
    I(A_MOV_IMM(7, 0));
    I(A_STR(7, 4, 12));
    I(A_MOV_IMM(2, OC_TEXT));                   /* the disc may be another one */
    I(A_STR(7, 2, OC_TAG));
    I(A_MOV_LSL(7, 0, 3));
    I(A_ADD_IMM(7, 7, OC_STARTS));
    I(A_SUB_IMM(7, 7, 8));
    I(A_STR(5, 7, 0));
    I(A_STR(6, 7, 4));
    RECORD(7);
    I(A_LDR(1, 13, F_R0));
    I(A_AND_IMM(1, 1, 0x80));
    I(A_LSR_IMM(1, 1, 7));
    I(A_STR(1, 7, OF_FLAGS));
    I(A_STR(11, 7, OF_DIR));
    I(A_ADD_IMM(1, 6, 0xFF));
    I(A_LSR_IMM(1, 1, 8));
    I(A_STR(1, 7, OF_SPACE));
    I(A_ADD_IMM(7, 7, OF_NAME));
    I(A_MOV_IMM(2, 0));
    L("oc_find_name");
    I(A_LDRB_REG(1, 8, 2));
    I(A_AND_IMM(1, 1, 0x7F));
    I(A_STRB_REG(1, 7, 2));
    I(A_ADD_IMM(2, 2, 1));
    I(A_CMP_IMM(2, 10));
    BNE("oc_find_name");
    I(A_MOV_IMM(7, 0x314));
    I(A_LDR(6, 7, 0));
    I(A_ADD_IMM(6, 6, 1));
    I(A_STR(6, 7, 0));
    I(A_STR(0, 13, F_R0));
    B("oc_ret");
    L("oc_find_none");
    I(A_LDR(0, 13, F_R0));
    I(A_TST_IMM(0, 8));                         /* caller wants an error */
    FAIL_IF(IF_NE, E_NOTFOUND);
    I(A_MOV_IMM(0, 0));
    I(A_STR(0, 13, F_R0));
    B("oc_ret");

    /* Goes to the older ResourceFS/RAMFS handler (operation r10) unless ADFS
     * is the current filing system. */
    L("oc_adfs_only");
    I(A_MOV_IMM(4, 0x324));
    I(A_LDR(4, 4, 0));
    I(A_CMP_IMM(4, 3));
    I(COND_EQ(A_MOV_REG(15, 14)));
    B("x_fs_dispatch");

    /* r1 = name -> OC_NAME = the name, Z set if there is no such object, else r9 = type (1 file,
     * 2 directory), r8 = catalogue entry (0 for a root or parent
     * directory), r5 = first sector, r6 = length, r11 = parent sector. */
    L("oc_resolve");
    PUSH(0x4000u);
    CALL("oc_copy_name");
    I(A_MOV_IMM(1, OC_NAME));
    I(A_MOV_IMM(8, 0));
    CALL("x_resolve");
    POP(0x4000u);
    I(A_CMP_IMM(0, 0));
    I(COND_EQ(A_MOV_REG(15, 14)));
    I(A_MOV_IMM(9, 2));
    I(A_CMP_IMM(8, OC_DIR));
    I(COND_LO(A_MOV_IMM(8, 0)));
    I(COND_LO(A_MOV_IMM(6, 0x500)));
    BLO("oc_resolve_dir");
    I(A_LDRB(0, 8, 3));
    I(A_TST_IMM(0, 0x80));                      /* D attribute */
    I(COND_EQ(A_MOV_IMM(9, 1)));
    L("oc_resolve_dir");
    DINFO(11, DI_SECTOR);                       /* of the buffered dir */
    I(A_CMP_IMM(9, 0));                         /* never: clears Z */
    RET();

    /* The same, but a disc that cannot be read is an error.  Needs
     * oc_frame. */
    L("oc_lookup");
    PUSH(0x4000u);
    CALL("oc_resolve");
    POP(0x4000u);
    I(COND_NE(A_MOV_REG(15, 14)));
    I(A_MOV_IMM(1, OC_DINFO));
    I(A_LDR(0, 1, DI_REASON));
    I(A_CMP_IMM(0, 0));
    ABORT_IF(IF_NE, E_NODISC);
    I(A_LDR(1, 1, DI_VALID));                   /* a directory was read? */
    I(A_CMP_IMM(1, 0));
    ABORT_IF(IF_EQ, E_DISC);
    I(A_CMP_R(0, 0));
    RET();

    /* Copies the name at r1 to OC_NAME, ended by 0, without a filing system
     * and with a drive for a disc.  Uses r0. */
    L("oc_copy_name");
    PUSH(0x4000u);
    I(A_MOV_IMM(0, OC_NAME));
    CALL("x_copy_name");
    POP(0x8000u);

    /* Fails unless the last part of OC_NAME can be the name of a new object.
     * oc_check_name returns r0 = 0 if it can.  Uses r0-r3. */
    L("oc_new_name");
    PUSH(0x4000u);
    CALL("oc_check_name");
    POP(0x4000u);
    I(A_CMP_IMM(0, 0));
    I(COND_EQ(A_MOV_REG(15, 14)));
    ABORT(E_BADNAME);
    L("oc_check_name");
    I(A_MOV_IMM(1, OC_NAME));
    I(A_MOV_IMM(2, 0));                         /* length */
    I(A_MOV_IMM(3, 0));                         /* bad characters */
    L("oc_check_char");
    I(A_LDRB_POST(0, 1, 1));
    I(A_CMP_IMM(0, 0));
    BEQ("oc_check_end");
    I(A_ADD_IMM(2, 2, 1));
    I(A_CMP_IMM(0, '.'));
    I(COND_EQ(A_MOV_IMM(2, 0)));
    I(COND_EQ(A_MOV_IMM(3, 0)));
    static const char bad[] = "*#$&@^%:\"\\|";
    for (unsigned i = 0; bad[i]; i++) {
        I(A_CMP_IMM(0, (uint32_t)bad[i]));
        I(COND_EQ(A_MOV_IMM(3, 1)));
    }
    B("oc_check_char");
    L("oc_check_end");
    I(A_MOV_REG(0, 3));
    I(A_SUB_IMM(2, 2, 1));
    I(A_CMP_IMM(2, 10));
    I(COND_CS(A_MOV_IMM(0, 1)));
    RET();

    /* The next three run x_delete, x_mkdir or x_save, which work on a name
     * in the current directory, on the object OC_NAME.  Its parent is made
     * current meanwhile.  r0 = result; r1 = 0 if there is no such parent. */
    static const char *const in_parent[][2] = {
        { "oc_delete", "x_delete" },
        { "oc_mkdir", "x_mkdir" },
        { "oc_save", "x_save" } };
    for (unsigned i = 0; i < 3; i++) {
        L(in_parent[i][0]);
        PUSH(0x400Cu);
        CALL("oc_enter_parent");
        POP(0x400Cu);
        I(A_CMP_IMM(1, 0));
        I(COND_EQ(A_MOV_IMM(0, 0)));
        I(COND_EQ(A_MOV_REG(15, 14)));
        I(A_MOV_IMM(4, OC_TEXT));
        I(A_STR(14, 4, OC_TAG + 8));
        CALL(in_parent[i][1]);                  /* frame at sp, for x_save */
        I(A_MOV_IMM(4, OC_TEXT));
        I(A_LDR(14, 4, OC_TAG + 8));
        I(A_LDR(5, 4, OC_TAG + 4));
        I(A_MOV_IMM(4, 0x1F00));
        I(A_STR(5, 4, 0x90));
        I(A_MOV_IMM(1, 1));
        RET();
    }
    /* Makes the directory part of OC_NAME current and saves the old one.
     * r1 = the last part of the name, or 0 if there is no such directory. */
    L("oc_enter_parent");
    PUSH(0x4000u);
    I(A_MOV_IMM(5, 0x1F00));
    I(A_LDR(6, 5, 0x90));
    I(A_MOV_IMM(4, OC_TEXT));
    I(A_STR(6, 4, OC_TAG + 4));
    I(A_MOV_IMM(4, OC_NAME));
    I(A_MOV_IMM(1, OC_NAME));
    I(A_MOV_IMM(6, 0));                         /* the last '.' */
    L("oc_parent_scan");
    I(A_LDRB_POST(0, 4, 1));
    I(A_CMP_IMM(0, '.'));
    I(COND_EQ(A_SUB_IMM(6, 4, 1)));
    I(A_CMP_IMM(0, 0));
    BNE("oc_parent_scan");
    I(A_CMP_IMM(6, 0));
    BEQ("oc_parent_done");
    I(A_STRB(0, 6, 0));
    I(A_ADD_IMM(6, 6, 1));
    PUSH(0x0040u);
    I(A_MOV_IMM(8, 0));
    CALL("x_resolve");
    POP(0x0002u);
    I(A_SUB_IMM(6, 1, 1));
    I(A_MOV_IMM(4, '.'));                       /* OC_NAME as it was */
    I(A_STRB(4, 6, 0));
    I(A_CMP_IMM(0, 0));
    I(COND_EQ(A_MOV_IMM(1, 0)));
    BEQ("oc_parent_done");
    I(A_CMP_IMM(8, OC_DIR));
    BLO("oc_parent_dir");
    I(A_LDRB(0, 8, 3));
    I(A_TST_IMM(0, 0x80));
    I(COND_EQ(A_MOV_IMM(1, 0)));                /* a file, not a directory */
    BEQ("oc_parent_done");
    L("oc_parent_dir");
    I(A_MOV_IMM(4, 0x1F00));
    I(A_STR(5, 4, 0x90));
    L("oc_parent_done");
    POP(0x4000u);
    RET();

    /* r8 = catalogue entry -> r0 = RISC OS attribute bits.  Uses r12. */
    L("oc_attr");
    I(A_MOV_IMM(0, 0));
    static const uint8_t attr[][2] = { {0,0x01}, {1,0x02}, {2,0x08}, {5,0x10}, {6,0x20} };
    for (unsigned i = 0; i < 5; i++) {
        I(A_LDRB(12, 8, attr[i][0]));
        I(A_TST_IMM(12, 0x80));
        I(COND_NE(A_ORR_IMM(0, 0, attr[i][1])));
    }
    RET();
    /* r7 = address of an unaligned word -> r0.  Uses r12. */
    L("oc_word");
    I(A_LDRB(0, 7, 0));
    for (int i = 1; i < 4; i++) {
        I(A_LDRB(12, 7, (uint32_t)i));
        I(A_ORR_REG_LSL(0, 0, 12, 8 * i));
    }
    RET();
    /* Stores r0 at the unaligned address r7.  Uses r0. */
    L("oc_put_word");
    for (int i = 0; i < 4; i++) {
        I(A_STRB(0, 7, (uint32_t)i));
        if (i < 3) I(A_LSR_IMM(0, 0, 8));
    }
    RET();

    /* ---- OS_GBPB ---- */
    L("oc_gbpb");
    CALL("oc_try_module");
    I(A_CMP_IMM(0, 6));
    BEQ("oc_csd");
    I(A_CMP_IMM(0, 9));
    BEQ("oc_names");
    I(A_CMP_IMM(0, 10));
    BEQ("oc_names");
    I(A_SUB_IMM(4, 0, 1));
    I(A_CMP_IMM(4, 4));
    FAIL_IF(IF_HS, E_REASON);
    /* 1/2 write, 3/4 read; 1 and 3 start at the caller's r4. */
    CALL("oc_slot");
    I(A_MOV_REG(8, 2));                         /* memory */
    I(A_MOV_REG(10, 3));                        /* bytes to go */
    I(A_LDR(2, 4, 12));
    I(A_TST_IMM(0, 1));
    I(COND_NE(A_LDR(2, 13, F_R4)));
    I(A_LDR(3, 4, 8));
    I(A_CMP_IMM(0, 3));
    BLO("oc_gbpb_write");
    I(A_CMP_R(2, 3));
    FAIL_IF(IF_HI, E_OUTSIDE);
    I(A_STR(2, 4, 12));
    I(A_MOV_IMM(6, 1));
    I(A_STR(6, 4, 0));
    L("oc_gbpb_block");
    I(A_CMP_IMM(10, 0));
    BEQ("oc_gbpb_end");
    I(A_LDR(3, 4, 8));
    I(A_CMP_R(2, 3));
    BHS("oc_gbpb_end");
    CALL("oc_byte");
    I(A_SUB_REG(3, 3, 2));                      /* left in the file */
    I(A_AND_IMM(0, 2, 0xFF));
    I(A_MOV_IMM(9, 0x100));
    I(A_SUB_REG(9, 9, 0));                      /* left in the block */
    I(A_CMP_R(9, 3));
    I(COND_CS(A_MOV_REG(9, 3)));
    I(A_CMP_R(9, 10));
    I(COND_CS(A_MOV_REG(9, 10)));
    I(A_ADD_REG(2, 2, 9));
    I(A_SUB_REG(10, 10, 9));
    L("oc_gbpb_copy");
    I(A_LDRB_POST(0, 7, 1));
    I(A_STRB_POST(0, 8, 1));
    I(A_SUBS_IMM(9, 9, 1));
    BNE("oc_gbpb_copy");
    B("oc_gbpb_block");
    L("oc_gbpb_write");
    CALL("oc_writable");
    BNE("oc_gbpb_ram");
    CALL("oc_extend");
    I(A_STR(2, 4, 12));
    L("oc_gbpb_byte");
    I(A_CMP_IMM(10, 0));
    BEQ("oc_gbpb_put_end");
    I(A_LDRB_POST(0, 8, 1));
    CALL("oc_put");
    I(A_SUB_IMM(10, 10, 1));
    B("oc_gbpb_byte");
    L("oc_gbpb_ram");
    I(A_CMP_R(2, 3));
    FAIL_IF(IF_HI, E_OUTSIDE);
    I(A_STR(2, 4, 12));
    I(A_LDR(1, 13, F_R1));
    L("oc_gbpb_put");
    I(A_CMP_IMM(10, 0));
    BEQ("oc_gbpb_put_end");
    I(A_LDRB_POST(0, 8, 1));
    I(A_SWI(OS_BPut | OS_X));
    BVS("x_done");
    I(A_SUB_IMM(10, 10, 1));
    B("oc_gbpb_put");
    L("oc_gbpb_put_end");
    I(A_LDR(2, 4, 12));
    L("oc_gbpb_end");
    I(A_STR(2, 4, 12));
    I(A_STR(8, 13, F_R2));
    I(A_STR(10, 13, F_R3));
    I(A_STR(2, 13, F_R4));
    CARRY_CLEAR();
    I(A_CMP_IMM(10, 0));                        /* C set: some not transferred */
    BEQ("oc_ret");
    CARRY_SET();
    B("oc_ret");

    /* Reads directory sector r5, or the current directory if r5 is 0. */
    L("oc_read_dir");
    PUSH(0x4000u);
    I(A_CMP_IMM(5, 0));
    BNE("oc_read_dir_go");
    I(A_MOV_IMM(5, 0x1F00));
    I(A_LDR(5, 5, 0x90));                       /* current directory */
    I(A_CMP_IMM(5, 0));
    I(COND_EQ(A_MOV_IMM(5, 2)));                /* root */
    L("oc_read_dir_go");
    CALL("x_read_dir");
    POP(0x4000u);
    I(A_CMP_IMM(0, 0));
    I(COND_NE(A_MOV_REG(15, 14)));
    FAIL(E_DISC);

    /* 6: name of the current directory at r2: 0, length, name, 0. */
    L("oc_csd");
    I(A_MOV_IMM(5, 0));
    CALL("oc_read_dir");
    I(A_LDR(2, 13, F_R2));
    I(A_MOV_IMM(7, OC_DINFO));
    I(A_ADD_IMM(7, 7, DI_NAME));
    I(A_ADD_IMM(3, 2, 2));
    I(A_MOV_IMM(4, 0));
    L("oc_csd_char");
    I(A_LDRB_POST(0, 7, 1));
    I(A_AND_IMM(0, 0, 0x7F));
    I(A_CMP_IMM(0, 0x21));
    BLO("oc_csd_end");
    I(A_STRB_POST(0, 3, 1));
    I(A_ADD_IMM(4, 4, 1));
    I(A_CMP_IMM(4, 10));
    BNE("oc_csd_char");
    L("oc_csd_end");
    I(A_MOV_IMM(0, 0));
    I(A_STRB(0, 3, 0));
    I(A_STRB(0, 2, 0));
    I(A_STRB(4, 2, 1));
    CARRY_CLEAR();
    B("oc_ret");

    /* 9/10: directory entries.  r1 = directory, r2 = buffer, r3 = most to
     * read, r4 = start, r5 = buffer length, r6 = wildcard or 0
     * -> r3 = number read, r4 = where to continue or -1. */
    L("oc_names");
    I(A_MOV_IMM(4, 0x324));
    I(A_LDR(4, 4, 0));
    I(A_CMP_IMM(4, 3));
    FAIL_IF(IF_NE, E_REASON);
    I(A_LDRB(0, 1, 0));
    I(A_CMP_IMM(0, 0x21));
    I(COND_LO(A_MOV_IMM(5, 0)));                /* empty: current directory */
    BLO("oc_names_read");
    CALL("oc_frame");
    CALL("oc_lookup");
    FAIL_IF(IF_EQ, E_NOTFOUND);
    I(A_CMP_IMM(9, 2));
    FAIL_IF(IF_NE, E_NOTFOUND);
    L("oc_names_read");
    CALL("oc_read_dir");
    I(A_LDR(4, 13, F_R4));                      /* index */
    I(A_LDR(5, 13, F_R2));                      /* next free byte */
    I(A_LDR(6, 13, F_R5));                      /* space left */
    I(A_LDR(10, 13, F_R3));                     /* entries wanted */
    I(A_MOV_IMM(9, 0));                         /* entries read */
    L("oc_names_next");
    DINFO(0, DI_LIMIT);
    I(A_CMP_R(4, 0));
    BHS("oc_names_last");
    I(A_MOV_LSL(8, 4, 5));
    I(A_SUB_REG(8, 8, 4));
    I(A_SUB_REG(8, 8, 4));
    I(A_MOV_LSL(0, 4, 2));
    I(A_SUB_REG(8, 8, 0));                      /* index * 26 */
    I(A_ADD_IMM(8, 8, OC_DIR));
    I(A_ADD_IMM(8, 8, 5));
    I(A_LDRB(0, 8, 0));
    I(A_TST_IMM(0, 0x7F));
    BEQ("oc_names_last");
    I(A_CMP_IMM(10, 0));
    BEQ("oc_names_end");
    /* Name to OC_TEXT, r11 = its length. */
    I(A_MOV_IMM(7, OC_TEXT));
    I(A_MOV_IMM(11, 0));
    L("oc_names_char");
    I(A_LDRB_REG(0, 8, 11));
    I(A_AND_IMM(0, 0, 0x7F));
    I(A_CMP_IMM(0, 0x21));
    BLO("oc_names_done");
    I(A_STRB_REG(0, 7, 11));
    I(A_ADD_IMM(11, 11, 1));
    I(A_CMP_IMM(11, 10));
    BNE("oc_names_char");
    L("oc_names_done");
    I(A_MOV_IMM(0, 0));
    I(A_STRB_REG(0, 7, 11));
    I(A_LDR(0, 13, F_R6));
    I(A_CMP_IMM(0, 0));
    BEQ("oc_names_match");
    I(A_MOV_REG(1, 7));
    CALL("oc_wild");
    BNE("oc_names_skip");
    L("oc_names_match");
    I(A_LDR(0, 13, F_R0));
    I(A_CMP_IMM(0, 10));
    I(A_ADD_IMM(3, 11, 1));                     /* r3 = record size */
    I(COND_EQ(A_ADD_IMM(3, 11, 20 + 1 + 3)));
    I(COND_EQ(A_BIC_IMM(3, 3, 3)));
    I(A_CMP_R(6, 3));
    BLO("oc_names_end");
    I(A_SUB_REG(6, 6, 3));
    I(A_CMP_IMM(0, 10));
    I(A_ADD_REG(3, 5, 3));                      /* r3 = next record */
    BNE("oc_names_text");
    /* load, exec, length, attributes, type */
    static const uint8_t field[] = { 10, 14, 18 };
    for (unsigned i = 0; i < 3; i++) {
        I(A_ADD_IMM(7, 8, field[i]));
        CALL("oc_word");
        I(A_MOV_REG(7, 5));
        CALL("oc_put_word");
        I(A_ADD_IMM(5, 5, 4));
    }
    CALL("oc_attr");
    I(A_MOV_REG(7, 5));
    CALL("oc_put_word");
    I(A_LDRB(0, 8, 3));
    I(A_LSR_IMM(0, 0, 7));                      /* D attribute */
    I(A_ADD_IMM(0, 0, 1));
    I(A_ADD_IMM(7, 5, 4));
    CALL("oc_put_word");
    I(A_ADD_IMM(5, 5, 8));
    L("oc_names_text");
    I(A_MOV_IMM(7, OC_TEXT));
    L("oc_names_copy");
    I(A_LDRB_POST(0, 7, 1));
    I(A_STRB_POST(0, 5, 1));
    I(A_CMP_IMM(0, 0));
    BNE("oc_names_copy");
    I(A_MOV_REG(5, 3));
    I(A_ADD_IMM(9, 9, 1));
    I(A_SUB_IMM(10, 10, 1));
    L("oc_names_skip");
    I(A_ADD_IMM(4, 4, 1));
    B("oc_names_next");
    L("oc_names_last");
    I(A_MOV_IMM(4, 0));
    I(A_SUB_IMM(4, 4, 1));
    L("oc_names_end");
    I(A_STR(9, 13, F_R3));
    I(A_STR(4, 13, F_R4));
    CARRY_CLEAR();
    I(A_CMP_IMM(9, 0));                         /* C set: names were read */
    BEQ("oc_ret");
    CARRY_SET();
    B("oc_ret");

    /* r0 = pattern (* and #), r1 = name -> Z set if they match, in either
     * case.  Both end at a control character.  Uses r2, r3, r7, r12. */
    L("oc_wild");
    PUSH(0x0800u);
    I(A_MOV_IMM(7, 0));                         /* pattern after the last * */
    L("oc_wild_next");
    I(A_LDRB_POST(2, 0, 1));
    I(A_CMP_IMM(2, '*'));
    BNE("oc_wild_char");
    I(A_MOV_REG(7, 0));
    I(A_MOV_REG(12, 1));                        /* name where it may resume */
    B("oc_wild_next");
    L("oc_wild_char");
    I(A_LDRB_POST(3, 1, 1));
    I(A_CMP_IMM(3, 0x20));
    BHI("oc_wild_more");
    I(A_CMP_IMM(2, 0x20));                      /* name ended: so must r0 */
    BHI("oc_wild_no");
    POP(0x0800u);
    I(A_CMP_R(0, 0));
    RET();
    L("oc_wild_more");
    I(A_CMP_IMM(2, '#'));
    BEQ("oc_wild_next");
    for (int r = 2; r < 4; r++) {               /* fold a-z to A-Z */
        I(A_SUB_IMM(11, r, 'a'));
        I(A_CMP_IMM(11, 26));
        I(COND_LO(A_SUB_IMM(r, r, 32)));
    }
    I(A_CMP_R(2, 3));
    BEQ("oc_wild_next");
    I(A_CMP_IMM(7, 0));                         /* let the last * take more */
    BEQ("oc_wild_no");
    I(A_ADD_IMM(12, 12, 1));
    I(A_MOV_REG(0, 7));
    I(A_MOV_REG(1, 12));
    B("oc_wild_next");
    L("oc_wild_no");
    POP(0x0800u);
    I(A_CMN_IMM(14, 0));                        /* Z clear */
    RET();

    /* ---- OS_File ---- */
    /* Looks along a path for the file of OS_File or OS_Find: c/path.c.  Does
     * not return if that has done all. */
    L("oc_path");
    PUSH(0x400Fu);
    I(A_ADD_IMM(0, 13, 20));
    CALL("kc_path");
    I(A_CMP_IMM(0, 0));
    BNE("oc_path_done");
    POP(0x800Fu);
    L("oc_path_done");
    I(A_ADD_IMM(13, 13, 20));
    I(A_CMP_IMM(0, 1));
    BEQ("oc_ret");
    B("ks_end");
    /* The same if the call is about a filing system in a module. */
    L("oc_try_module");
    PUSH(0x400Fu);
    I(A_ADD_IMM(0, 13, 20));
    CALL("kc_fs_call");
    I(A_CMP_IMM(0, 0));
    BNE("oc_path_done");
    POP(0x800Fu);
    L("oc_module");
    I(A_MOV_REG(0, 13));
    CALL("kc_fs_call");
    I(A_CMP_IMM(0, 1));
    BEQ("oc_ret");
    B("ks_end");
    L("oc_file");
    CALL("oc_path");
    I(A_MOV_IMM(4, 0x324));
    I(A_LDR(4, 4, 0));
    I(A_CMP_IMM(4, 3));
    BEQ("oc_file_adfs");
    I(A_MOV_IMM(10, 0));                        /* ResourceFS/RAMFS: 1 saves */
    I(A_CMP_IMM(0, 1));
    FAIL_IF(IF_EQ, E_REASON);
    I(A_CMP_IMM(0, 0));
    I(COND_EQ(A_MOV_IMM(0, 1)));
    B("x_fs_dispatch");
    L("oc_file_adfs");
    I(A_CMP_IMM(0, 0xFF));
    BEQ("oc_file_known");
    I(A_CMP_IMM(0, 18));
    BEQ("oc_file_known");
    I(A_CMP_IMM(0, 16));                        /* 16 and 17: 255 and 5 */
    I(COND_EQ(A_MOV_IMM(0, 0xFF)));             /* without a path */
    I(A_CMP_IMM(0, 17));
    I(COND_EQ(A_MOV_IMM(0, 5)));
    I(A_STR(0, 13, F_R0));
    I(A_CMP_IMM(0, 0xFF));
    BEQ("oc_file_known");
    I(A_CMP_IMM(0, 12));
    FAIL_IF(IF_HS, E_REASON);
    L("oc_file_known");
    CALL("oc_frame");
    CALL("oc_flush");
    CALL("oc_lookup");
    I(COND_EQ(A_MOV_IMM(9, 0)));                /* r9 = 0: no such object */
    I(A_LDR(0, 13, F_R0));
    I(A_CMP_IMM(0, 5));
    BEQ("oc_file_info");
    I(A_CMP_IMM(9, 1));                         /* an open file is left alone */
    BNE("oc_file_reason");
    CALL("oc_is_open");
    I(A_LDR(1, 13, F_R0));
    I(A_CMP_IMM(1, 0xFF));
    I(COND_EQ(A_BIC_IMM(0, 0, 1)));             /* but may be loaded too */
    I(A_CMP_IMM(0, 0));
    FAIL_IF(IF_NE, E_OPEN);
    I(A_MOV_REG(0, 1));
    L("oc_file_reason");
    I(A_CMP_IMM(0, 6));
    BEQ("oc_file_delete");
    I(A_CMP_IMM(0, 8));
    BEQ("oc_file_cdir");
    I(A_CMP_IMM(0, 0xFF));
    BEQ("oc_file_load");
    I(A_CMP_IMM(0, 9));
    BEQ("oc_file_change");
    I(A_CMP_IMM(0, 18));
    BEQ("oc_file_change");
    I(A_CMP_IMM(0, 0));
    BEQ("oc_file_save");
    I(A_CMP_IMM(0, 5));
    BHI("oc_file_save");                        /* 7, 10, 11 */

    /* 1-4 write catalogue information, 9 stamps with the time, 18 sets the
     * type, with the time if the file has none. */
    L("oc_file_change");
    I(A_CMP_IMM(9, 0));
    FAIL_IF(IF_EQ, E_NOTFOUND);
    I(A_CMP_IMM(8, 0));
    FAIL_IF(IF_EQ, E_ISDIR);                    /* a root has no entry */
    I(A_LDR(2, 13, F_R2));
    I(A_LDR(3, 13, F_R3));
    I(A_CMP_IMM(0, 18));
    BEQ("oc_change_type");
    I(A_CMP_IMM(0, 9));
    BNE("oc_change_load");
    I(A_ADD_IMM(7, 8, 10));
    CALL("oc_word");
    I(A_LSR_IMM(2, 0, 20));
    I(A_ADD_IMM(2, 2, 1));
    I(A_CMP_IMM(2, 0x1000));                    /* already has a type? */
    I(A_MOV_LSL(2, 0, 12));
    I(A_LSR_IMM(2, 2, 20));
    I(COND_NE(A_MOV_IMM(2, 0xFF0)));
    I(COND_NE(A_ORR_IMM(2, 2, 0x0D)));          /* &FFD data */
    L("oc_change_stamp");
    CALL("oc_stamp");
    I(A_MOV_IMM(0, 9));
    B("oc_change_load");
    L("oc_change_type");
    I(A_MOV_LSL(2, 2, 20));
    I(A_LSR_IMM(2, 2, 20));
    I(A_ADD_IMM(7, 8, 10));
    CALL("oc_word");
    I(A_LSR_IMM(3, 0, 20));
    I(A_ADD_IMM(3, 3, 1));
    I(A_CMP_IMM(3, 0x1000));
    BNE("oc_change_stamp");
    I(A_AND_IMM(0, 0, 0xFF));
    I(A_ORR_REG_LSL(0, 0, 2, 8));
    I(A_ORR_IMM(0, 0, 0xFF000000u));
    I(A_ORR_IMM(0, 0, 0x00F00000u));
    CALL("oc_put_word");
    B("oc_change_write");
    L("oc_change_load");
    I(A_CMP_IMM(0, 3));
    BEQ("oc_change_exec");
    I(A_CMP_IMM(0, 4));
    BEQ("oc_change_attr");
    I(A_ADD_IMM(7, 8, 10));
    I(A_MOV_REG(0, 2));
    CALL("oc_put_word");
    L("oc_change_exec");
    I(A_LDR(0, 13, F_R0));
    I(A_CMP_IMM(0, 2));
    BEQ("oc_change_write");
    I(A_ADD_IMM(7, 8, 14));
    I(A_MOV_REG(0, 3));
    CALL("oc_put_word");
    I(A_LDR(0, 13, F_R0));
    I(A_CMP_IMM(0, 1));
    BNE("oc_change_write");
    L("oc_change_attr");
    I(A_LDR(2, 13, F_R5));
    for (unsigned i = 0; i < 5; i++) {
        I(A_LDRB(0, 8, attr[i][0]));
        I(A_BIC_IMM(0, 0, 0x80));
        I(A_TST_IMM(2, attr[i][1]));
        I(COND_NE(A_ORR_IMM(0, 0, 0x80)));
        I(A_STRB(0, 8, attr[i][0]));
    }
    L("oc_change_write");
    I(A_MOV_REG(5, 11));
    CALL("oc_write_dir");
    B("oc_ret");

    /* r2 = file type -> r2/r3 = load/exec with the type and the time. */
    L("oc_stamp");
    PUSH(0x4004u);
    CALL("ck_now");
    I(A_MOV_REG(12, 3));
    I(A_MOV_REG(3, 2));
    POP(0x4004u);
    I(A_ORR_REG_LSL(12, 12, 2, 8));
    I(A_ORR_IMM(2, 12, 0xFF000000u));
    I(A_ORR_IMM(2, 2, 0x00F00000u));
    RET();

    /* 5: catalogue information.  Also fills the frame for 6 and 255. */
    L("oc_file_info");
    CALL("oc_info");
    B("oc_ret");
    L("oc_info");
    PUSH(0x4000u);                              /* frame is now 4 higher */
    I(A_STR(9, 13, F_R0 + 4));
    I(A_CMP_IMM(9, 0));
    BEQ("oc_info_end");                         /* nothing else changes */
    I(A_STR(6, 13, F_R4 + 4));
    I(A_MOV_IMM(0, 0));
    I(A_CMP_IMM(8, 0));
    BEQ("oc_info_root");
    I(A_ADD_IMM(7, 8, 14));
    CALL("oc_word");
    I(A_STR(0, 13, F_R3 + 4));
    CALL("oc_attr");
    I(A_STR(0, 13, F_R5 + 4));
    I(A_ADD_IMM(7, 8, 10));
    CALL("oc_word");
    I(A_STR(0, 13, F_R2 + 4));
    B("oc_info_end");
    L("oc_info_root");
    I(A_STR(0, 13, F_R2 + 4));
    I(A_STR(0, 13, F_R3 + 4));
    I(A_STR(0, 13, F_R5 + 4));
    L("oc_info_end");
    POP(0x4000u);
    RET();

    /* 255: load at r2, or at the file's own address if r3's low byte is
     * not 0.  Exactly the file's length is written. */
    L("oc_file_load");
    I(A_CMP_IMM(9, 0));
    FAIL_IF(IF_EQ, E_NOTFOUND);
    I(A_CMP_IMM(9, 2));
    FAIL_IF(IF_EQ, E_ISDIR);
    I(A_LDR(10, 13, F_R2));
    I(A_LDR(4, 13, F_R3));
    CALL("oc_info");
    I(A_TST_IMM(4, 0xFF));
    I(COND_NE(A_LDR(10, 13, F_R2)));
    I(A_MOV_REG(1, 5));                         /* sector */
    I(A_MOV_REG(2, 6));                         /* bytes left */
    I(A_MOV_REG(3, 10));                        /* address */
    L("oc_load_sector");
    I(A_CMP_IMM(2, 0));
    BEQ("oc_ret");
    I(A_MOV_IMM(8, OC_TEXT));
    I(A_MOV_IMM(0, 0));
    I(A_STR(0, 8, OC_TAG));
    I(A_MOV_REG(5, 1));
    I(A_CMP_IMM(2, 0x100));
    I(COND_CS(A_MOV_REG(7, 3)));
    I(COND_LO(A_MOV_IMM(7, OC_BUF)));
    PUSH(0x000Eu);
    CALL("x_read");
    POP(0x000Eu);
    I(A_CMP_IMM(0, 0));
    FAIL_IF(IF_EQ, E_DISC);
    I(A_ADD_IMM(1, 1, 1));
    I(A_CMP_IMM(2, 0x100));
    BLO("oc_load_tail");
    I(A_ADD_IMM(3, 3, 0x100));
    I(A_SUB_IMM(2, 2, 0x100));
    B("oc_load_sector");
    L("oc_load_tail");
    I(A_MOV_IMM(7, OC_BUF));
    L("oc_load_byte");
    I(A_LDRB_POST(0, 7, 1));
    I(A_STRB_POST(0, 3, 1));
    I(A_SUBS_IMM(2, 2, 1));
    BNE("oc_load_byte");
    B("oc_ret");

    /* 6: delete; returns what was deleted, r0 = 0 if nothing. */
    L("oc_file_delete");
    I(A_CMP_IMM(9, 0));
    BNE("oc_delete_found");
    I(A_STR(9, 13, F_R0));
    B("oc_ret");
    L("oc_delete_found");
    I(A_CMP_IMM(8, 0));
    FAIL_IF(IF_EQ, E_ISDIR);
    I(A_LDRB(0, 8, 2));
    I(A_TST_IMM(0, 0x80));
    FAIL_IF(IF_NE, E_LOCKED);
    CALL("oc_new_name");                        /* no wildcards */
    I(A_CMP_IMM(9, 2));
    BNE("oc_delete_file");
    I(A_MOV_IMM(4, 0x1F00));
    for (unsigned i = 0; i < 2; i++) {          /* *Dir and *Lib directories */
        I(A_LDR(0, 4, i ? 0xB0 : 0x90));
        I(A_CMP_R(0, 5));
        FAIL_IF(IF_EQ, E_INUSE);
    }
    L("oc_delete_file");
    CALL("oc_info");
    CALL("oc_delete");
    I(A_CMP_IMM(0, 0));
    BNE("oc_ret");
    I(A_CMP_IMM(9, 2));
    FAIL_IF(IF_EQ, E_NOTEMPTY);
    FAIL(E_DISC);

    /* 8: create a directory; one that exists already is not an error. */
    L("oc_file_cdir");
    I(A_CMP_IMM(9, 2));
    BEQ("oc_ret");
    I(A_CMP_IMM(9, 1));
    FAIL_IF(IF_EQ, E_EXISTS);
    CALL("oc_new_name");
    CALL("oc_mkdir");
    I(A_CMP_IMM(1, 0));
    FAIL_IF(IF_EQ, E_NOTFOUND);
    I(A_CMP_IMM(0, 0));
    FAIL_IF(IF_EQ, E_FULL);
    B("oc_ret");

    /* 0/10 save r4 to r5 with load/exec or a type; 7/11 create a file of
     * that size.  A file of the same name is replaced. */
    L("oc_file_save");
    I(A_CMP_IMM(9, 0));
    BEQ("oc_save_new");
    CALL("oc_replace");
    L("oc_save_new");
    CALL("oc_new_name");
    I(A_LDR(0, 13, F_R0));
    I(A_LDR(2, 13, F_R2));
    I(A_LDR(3, 13, F_R3));
    I(A_CMP_IMM(0, 10));
    BLO("oc_save_go");
    CALL("oc_stamp");
    L("oc_save_go");
    CALL("oc_save");
    I(A_CMP_IMM(1, 0));
    FAIL_IF(IF_EQ, E_NOTFOUND);
    I(A_CMP_IMM(0, 1));
    FAIL_IF(IF_NE, E_FULL);
    B("oc_ret");

    /* Deletes the file oc_resolve found, to make way for a new one. */
    L("oc_replace");
    PUSH(0x4000u);
    I(A_CMP_IMM(9, 2));
    ABORT_IF(IF_EQ, E_ISDIR);
    CALL("oc_is_open");
    I(A_CMP_IMM(0, 0));
    ABORT_IF(IF_NE, E_OPEN);
    I(A_LDRB(0, 8, 2));
    I(A_TST_IMM(0, 0x80));
    ABORT_IF(IF_NE, E_LOCKED);
    CALL("oc_delete");
    I(A_CMP_IMM(0, 0));
    ABORT_IF(IF_EQ, E_WRITE);
    POP(0x4000u);
    RET();

    /* ---- system variables ---- */

    /* Looks for the variable r0 (wildcards allowed) from entry r8 on.
     * Z set: r8 = entry.  Z clear: not found.  Uses r1-r3, r7, r11, r12. */
    L("oc_var_find");
    PUSH(0x4001u);
    L("oc_var_try");
    I(A_MOV_IMM(1, RMA_BASE));
    I(A_ADD_IMM(1, 1, (OC_VARS - RMA_BASE) + OC_NVARS * OC_VARSIZE));
    I(A_CMP_R(8, 1));
    BHS("oc_var_none");
    I(A_LDR(1, 8, 0));
    I(A_CMP_IMM(1, 0));
    BEQ("oc_var_skip");
    I(A_LDR(0, 13, 0));
    I(A_ADD_IMM(1, 8, 16));
    CALL("oc_wild");
    BEQ("oc_var_found");
    L("oc_var_skip");
    I(A_ADD_IMM(8, 8, OC_VARSIZE));
    B("oc_var_try");
    L("oc_var_found");
    I(A_LDR(1, 8, 8));
    I(A_CMP_IMM(1, 0));
    TO(0x1B000000u, "ck_var_read");             /* BLNE */
    POP(0x4001u);
    I(A_CMP_R(0, 0));
    RET();
    L("oc_var_none");
    POP(0x4001u);
    I(A_CMN_IMM(14, 0));
    RET();
    /* r3 = context -> r8 = entry to start from.  Uses r1. */
    L("oc_var_start");
    I(A_CMP_IMM(3, 0));
    I(A_ADD_IMM(8, 3, OC_VARSIZE - 16));        /* the one after r3's */
    I(COND_EQ(A_MOV_IMM(8, RMA_BASE)));
    I(COND_EQ(A_ADD_IMM(8, 8, OC_VARS - RMA_BASE)));
    RET();

    /* OS_ReadVarVal: r0 = name, r1 = buffer, r2 = size (negative: does it
     * exist?), r3 = context, r4 = 3 for text. */
    L("oc_readvar");
    CALL("oc_var_start");
    CALL("oc_var_find");
    FAIL_IF(IF_NE, E_NOVAR);
    I(A_ADD_IMM(0, 8, 16));
    I(A_STR(0, 13, F_R3));
    I(A_LDR(10, 13, F_R4));                     /* conversion asked for */
    I(A_LDR(9, 8, 0));
    I(A_SUB_IMM(9, 9, 1));
    I(A_STR(9, 13, F_R4));                      /* type */
    I(A_LDR(6, 8, 4));                          /* length */
    I(A_ADD_IMM(7, 8, 64));                     /* value */
    I(A_LDR(5, 13, F_R2));
    I(A_CMP_IMM(5, 0));
    BMI("oc_readvar_len");
    I(A_CMP_IMM(9, 2));
    I(COND_EQ(A_CMP_IMM(10, 3)));
    BEQ("oc_readvar_macro");
    I(A_CMP_IMM(9, 1));
    I(COND_EQ(A_CMP_IMM(10, 3)));
    BNE("oc_readvar_copy");
    I(A_MOV_IMM(0, 0));
    I(A_STR(0, 13, F_R4));                      /* returned as a string */
    CALL("oc_decimal");
    I(A_LDR(5, 13, F_R2));
    L("oc_readvar_copy");                       /* r7, r6 = text; r5 = room */
    I(A_MOV_REG(9, 6));
    I(A_CMP_R(6, 5));
    I(COND_CS(A_MOV_REG(6, 5)));
    I(A_STR(6, 13, F_R2));
    I(A_LDR(1, 13, F_R1));
    I(A_MOV_REG(2, 6));
    L("oc_readvar_byte");
    I(A_SUBS_IMM(2, 2, 1));
    BMI("oc_readvar_end");
    I(A_LDRB_POST(0, 7, 1));
    I(A_STRB_POST(0, 1, 1));
    B("oc_readvar_byte");
    L("oc_readvar_end");
    I(A_CMP_R(9, 6));
    BEQ("oc_ret");
    FAIL(E_OVERFLOW);
    L("oc_readvar_macro");
    I(A_MOV_IMM(0, 0));
    I(A_STR(0, 13, F_R4));                      /* also returned as a string */
    I(A_LDR(0, 13, F_R1));
    I(A_ADD_REG(6, 0, 5));
    I(A_MOV_REG(5, 0));
    CALL("gs_value");
    I(A_LDR(1, 13, F_R1));
    I(A_SUB_REG(1, 5, 1));
    I(A_STR(1, 13, F_R2));
    I(A_CMP_IMM(9, 0));
    BEQ("oc_ret");
    FAIL(E_OVERFLOW);
    L("oc_readvar_len");
    I(A_MOV_IMM(0, 0));
    I(A_SUB_IMM(0, 0, 1));
    I(A_SUB_REG(0, 0, 6));                      /* NOT length */
    I(A_STR(0, 13, F_R2));
    B("oc_ret");

    /* Number at r7 -> r7, r6 = signed decimal text.  Uses r0-r5. */
    L("oc_decimal");
    I(A_LDR(0, 7, 0));
    I(A_MOV_IMM(7, OC_TEXT));
    I(A_MOV_REG(3, 7));
    I(A_CMP_IMM(0, 0));
    I(COND_MI(A_MOV_IMM(1, '-')));
    I(COND_MI(A_STRB_POST(1, 3, 1)));
    I(COND_MI(A_MOV_IMM(1, 0)));
    I(COND_MI(A_SUB_REG(0, 1, 0)));
    I(A_MOV_IMM(1, ROM_BASE_ADDR));
    I(A_ADD_IMM(1, 1, OC_POWERS & 0xFF000));
    I(A_ADD_IMM(1, 1, OC_POWERS & 0xFFF));      /* powers of ten, 1e9 to 1 */
    I(A_MOV_IMM(2, 9));                         /* digits after this one */
    I(A_MOV_IMM(6, 0));                         /* 1 once a digit is written */
    L("oc_decimal_digit");
    I(A_LDR_POST(4, 1, 4));
    I(A_MOV_IMM(5, '0'));
    L("oc_decimal_sub");
    I(A_CMP_R(0, 4));
    I(COND_CS(A_SUB_REG(0, 0, 4)));
    I(COND_CS(A_ADD_IMM(5, 5, 1)));
    BHS("oc_decimal_sub");
    I(A_CMP_IMM(5, '0'));
    I(COND_NE(A_MOV_IMM(6, 1)));
    I(A_CMP_IMM(2, 0));                         /* a lone 0 is written */
    I(COND_EQ(A_MOV_IMM(6, 1)));
    I(A_CMP_IMM(6, 0));
    I(COND_NE(A_STRB_POST(5, 3, 1)));
    I(A_SUBS_IMM(2, 2, 1));
    TO(0x5A000000u, "oc_decimal_digit");        /* BPL */
    I(A_SUB_REG(6, 3, 7));
    RET();

    /* <Name> in a command: r6 = name, ended by '>'; r5 = output.  Z set: the
     * value was written and r5 moved on, no further than r3.  Z clear: no
     * such variable.  Keeps r3, r4, r6-r11. */
    L("oc_expand");
    PUSH(0x4FD8u);
    I(A_MOV_IMM(1, OC_TEXT));
    I(A_MOV_IMM(2, 48));
    L("oc_expand_name");
    I(A_LDRB_POST(0, 6, 1));
    I(A_CMP_IMM(0, '>'));
    I(COND_EQ(A_MOV_IMM(0, 0)));
    I(A_STRB_POST(0, 1, 1));
    BEQ("oc_expand_find");
    I(A_SUBS_IMM(2, 2, 1));
    BNE("oc_expand_name");
    B("oc_expand_none");
    L("oc_expand_find");
    I(A_MOV_REG(10, 3));
    I(A_MOV_REG(9, 5));
    I(A_MOV_IMM(0, OC_TEXT));
    I(A_MOV_IMM(3, 0));
    CALL("oc_var_start");
    CALL("oc_var_find");
    BNE("oc_expand_none");
    I(A_ADD_IMM(7, 8, 64));
    I(A_LDR(6, 8, 4));
    I(A_LDR(0, 8, 0));
    I(A_CMP_IMM(0, 2));                         /* a number */
    BLO("oc_expand_copy");
    BHI("oc_expand_macro");
    CALL("oc_decimal");
    L("oc_expand_copy");
    I(A_CMP_IMM(6, 0));
    I(COND_NE(A_CMP_R(9, 10)));
    BEQ("oc_expand_done");
    I(A_LDRB_POST(0, 7, 1));
    I(A_STRB_POST(0, 9, 1));
    I(A_SUB_IMM(6, 6, 1));
    B("oc_expand_copy");
    L("oc_expand_done");
    I(A_MOV_REG(5, 9));
    POP(0x4FD8u);
    I(A_CMP_R(0, 0));
    RET();
    L("oc_expand_macro");
    I(A_MOV_REG(5, 9));
    I(A_MOV_REG(6, 10));
    CALL("gs_value");
    I(A_MOV_REG(9, 5));
    B("oc_expand_done");
    L("oc_expand_none");
    POP(0x4FD8u);
    I(A_CMN_IMM(14, 0));
    RET();

    /* OS_SetVarVal: r0 = name, r1 = value, r2 = length (negative: delete),
     * r3 = context, r4 = type: 0 string, 1 number, 2 macro, 4 literal.  A
     * string goes through OS_GSTrans first. */
    L("oc_setvar");
    I(A_CMP_IMM(2, 0));
    BMI("oc_setvar_delete");
    I(A_LDR(10, 13, F_R4));
    I(A_CMP_IMM(10, 3));
    FAIL_IF(IF_EQ, E_VARTYPE);
    I(A_CMP_IMM(10, 5));
    FAIL_IF(IF_HS, E_VARTYPE);
    I(A_CMP_IMM(10, 0));
    BNE("oc_setvar_ready");
    I(A_MOV_REG(4, 1));
    OW(5, OW_VALUE);
    I(A_ADD_IMM(6, 5, 255));
    I(A_MOV_IMM(8, 0));
    CALL("gs_trans");
    I(A_CMP_IMM(9, 0));
    FAIL_IF(IF_NE, E_OVERFLOW);
    OW(0, OW_VALUE);
    I(A_SUB_REG(5, 5, 0));
    I(A_STR(5, 13, F_R2));
    L("oc_setvar_ready");
    I(A_LDR(0, 13, F_R0));
    I(A_LDR(3, 13, F_R3));
    CALL("oc_var_start");
    CALL("oc_var_find");
    BEQ("oc_setvar_value");
    /* A new one: take a free entry. */
    I(A_MOV_IMM(8, RMA_BASE));
    I(A_ADD_IMM(8, 8, OC_VARS - RMA_BASE));
    I(A_MOV_IMM(2, OC_NVARS));
    L("oc_setvar_free");
    I(A_LDR(1, 8, 0));
    I(A_CMP_IMM(1, 0));
    BEQ("oc_setvar_name");
    I(A_ADD_IMM(8, 8, OC_VARSIZE));
    I(A_SUBS_IMM(2, 2, 1));
    BNE("oc_setvar_free");
    FAIL(E_VARROOM);
    L("oc_setvar_name");
    I(A_LDR(0, 13, F_R0));
    I(A_ADD_IMM(1, 8, 16));
    I(A_MOV_IMM(2, 48));                        /* room, with the NUL */
    L("oc_setvar_char");
    I(A_LDRB_POST(3, 0, 1));
    I(A_CMP_IMM(3, 0x21));
    I(COND_LO(A_MOV_IMM(3, 0)));
    I(A_STRB_POST(3, 1, 1));
    BLO("oc_setvar_value");
    I(A_SUBS_IMM(2, 2, 1));
    BNE("oc_setvar_char");
    FAIL(E_VARROOM);
    L("oc_setvar_value");
    I(A_LDR(1, 8, 8));
    I(A_CMP_IMM(1, 0));
    BNE("ck_var_set");
    I(A_LDR(10, 13, F_R4));
    I(A_LDR(1, 13, F_R1));
    I(A_LDR(2, 13, F_R2));
    OW(3, OW_VALUE);
    I(A_CMP_IMM(10, 0));
    I(COND_EQ(A_MOV_REG(1, 3)));
    I(A_CMP_IMM(10, 1));
    I(COND_EQ(A_MOV_IMM(2, 4)));
    I(A_CMP_IMM(2, 0x100));                     /* values hold 255 bytes */
    FAIL_IF(IF_HS, E_VARROOM);
    I(A_ADD_IMM(3, 8, 64));
    I(A_MOV_IMM(6, 0));
    I(A_CMP_IMM(10, 2));
    BNE("oc_setvar_exact");
    L("oc_setvar_text");                        /* up to a control character */
    I(A_LDRB_REG(0, 1, 6));
    I(A_CMP_IMM(0, 0x20));
    BLO("oc_setvar_done");
    I(A_CMP_IMM(6, 0xFF));
    BHS("oc_setvar_done");
    I(A_STRB_REG(0, 3, 6));
    I(A_ADD_IMM(6, 6, 1));
    B("oc_setvar_text");
    L("oc_setvar_exact");
    I(A_CMP_R(6, 2));
    BHS("oc_setvar_done");
    I(A_LDRB_REG(0, 1, 6));
    I(A_STRB_REG(0, 3, 6));
    I(A_ADD_IMM(6, 6, 1));
    B("oc_setvar_exact");
    L("oc_setvar_done");
    I(A_MOV_IMM(0, 0));
    I(A_STRB_REG(0, 3, 6));
    I(A_STR(6, 8, 4));
    I(A_AND_IMM(10, 10, 3));                    /* literal is a string */
    I(A_STR(10, 13, F_R4));
    I(A_ADD_IMM(10, 10, 1));
    I(A_STR(10, 8, 0));
    I(A_ADD_IMM(0, 8, 16));
    I(A_STR(0, 13, F_R3));
    B("oc_ret");
    L("oc_setvar_delete");
    CALL("oc_var_start");
    CALL("oc_var_find");
    FAIL_IF(IF_NE, E_NOVAR);
    I(A_LDR(0, 8, 8));                          /* those of the clock stay */
    I(A_CMP_IMM(0, 0));
    I(COND_EQ(A_STR(0, 8, 0)));
    B("oc_ret");

    /* ---- input ---- */

    /* Ends of OS_ReadC: r0 = character, or C set and 27 while there is an
     * escape condition. */
    L("oc_readc_end");
    CARRY_CLEAR();
    B("x_done");
    L("oc_readc_escape");
    CARRY_SET();
    I(A_MOV_IMM(0, 27));
    B("x_done");
    /* End of OS_ReadEscapeState: r0 = 1 if there is an escape condition,
     * which is returned in C. */
    L("oc_readesc_end");
    CARRY_CLEAR();
    I(A_CMP_IMM(0, 0));
    BEQ("oc_ret");
    CARRY_SET();
    B("oc_ret");

    /* OS_ReadLine: r0 = buffer (bit 31: echo only what is stored, bit 30:
     * echo r4 instead), r1 = most characters, r2/r3 = lowest/highest
     * -> r1 = length, C set if Escape ended it.  The buffer ends in CR. */
    /* The cursor keys move in the line, and typing and deleting work where the
     * cursor is; Ctrl-U deletes the line.
     * r4 = buffer, r5 = length, r6 = flags, r7 = most, r8/r9 = limits,
     * r10 = cursor. */
    L("oc_readline");
    I(A_BIC_IMM(4, 0, 0xC0000000u));
    I(A_MOV_REG(6, 0));
    I(A_MOV_REG(7, 1));
    I(A_AND_IMM(8, 2, 0xFF));
    I(A_AND_IMM(9, 3, 0xFF));
    I(A_MOV_IMM(5, 0));
    I(A_MOV_IMM(10, 0));
    L("oc_line_key");
    I(A_MOV_IMM(1, 1));                         /* let cursor keys through */
    STATE(0);
    I(A_STR(1, 0, 8));
    I(A_SWI(OS_ReadC));
    I(A_MOV_IMM(1, 0));
    STATE(2);
    I(A_STR(1, 2, 8));
    BHS("oc_line_escape");
    static const struct { uint8_t key; const char *to; } key[] = {
        { 13, "oc_line_end" }, { 10, "oc_line_end" }, { 127, "oc_line_delete" },
        { 8, "oc_line_delete" }, { 21, "oc_line_clear" },
        { KEY_LEFT, "oc_line_left" }, { KEY_RIGHT, "oc_line_right" } };
    for (unsigned i = 0; i < sizeof key / sizeof key[0]; i++) {
        if (key[i].key == KEY_LEFT) {
            I(A_MOV_IMM(1, 0x1680));
            I(A_LDRB(1, 1, KA_LAST));
            I(A_CMP_IMM(1, 0));
            BNE("oc_line_plain");
        }
        I(A_CMP_IMM(0, key[i].key));
        BEQ(key[i].to);
    }
    L("oc_line_plain");
    I(A_CMP_R(0, 8));
    BLO("oc_line_reject");
    I(A_CMP_R(0, 9));
    BHI("oc_line_reject");
    I(A_CMP_R(5, 7));
    I(COND_CS(A_MOV_IMM(0, 7)));                /* full: beep */
    BHS("oc_line_echo");
    I(A_MOV_REG(1, 5));
    L("oc_line_open");                          /* make room at the cursor */
    I(A_CMP_R(1, 10));
    BEQ("oc_line_store_char");
    I(A_SUB_IMM(1, 1, 1));
    I(A_LDRB_REG(2, 4, 1));
    I(A_ADD_IMM(3, 1, 1));
    I(A_STRB_REG(2, 4, 3));
    B("oc_line_open");
    L("oc_line_store_char");
    I(A_STRB_REG(0, 4, 10));
    I(A_ADD_IMM(5, 5, 1));
    CALL("oc_line_draw");                       /* from the cursor to the end */
    I(A_ADD_IMM(10, 10, 1));
    I(A_SUB_REG(1, 5, 10));
    CALL("oc_line_back");
    B("oc_line_key");
    L("oc_line_echo");
    I(A_SWI(OS_WriteC));
    B("oc_line_key");
    L("oc_line_reject");
    I(A_TST_IMM(6, 0x80000000u));
    BNE("oc_line_key");
    B("oc_line_echo");
    L("oc_line_delete");
    I(A_CMP_IMM(10, 0));
    BEQ("oc_line_key");
    I(A_SUB_IMM(10, 10, 1));
    I(A_SUB_IMM(5, 5, 1));
    I(A_SWI(OS_WriteI + 127));
    I(A_CMP_R(10, 5));
    BEQ("oc_line_key");
    I(A_MOV_REG(1, 10));
    L("oc_line_shut");                          /* close the gap */
    I(A_ADD_IMM(3, 1, 1));
    I(A_LDRB_REG(2, 4, 3));
    I(A_STRB_REG(2, 4, 1));
    I(A_MOV_REG(1, 3));
    I(A_CMP_R(1, 5));
    BNE("oc_line_shut");
    CALL("oc_line_draw");
    I(A_SWI(OS_WriteI + ' '));
    I(A_SUB_REG(1, 5, 10));
    I(A_ADD_IMM(1, 1, 1));
    CALL("oc_line_back");
    B("oc_line_key");
    L("oc_line_left");
    I(A_CMP_IMM(10, 0));
    BEQ("oc_line_key");
    I(A_SUB_IMM(10, 10, 1));
    I(A_SWI(OS_WriteI + 8));
    B("oc_line_key");
    L("oc_line_right");
    I(A_CMP_R(10, 5));
    BEQ("oc_line_key");
    I(A_SWI(OS_WriteI + 9));
    I(A_ADD_IMM(10, 10, 1));
    B("oc_line_key");
    L("oc_line_clear");
    CALL("oc_line_draw");
    I(A_MOV_IMM(10, 0));
    L("oc_line_clear_char");
    I(A_CMP_IMM(5, 0));
    BEQ("oc_line_key");
    I(A_SWI(OS_WriteI + 127));
    I(A_SUB_IMM(5, 5, 1));
    B("oc_line_clear_char");
    /* Prints the line from the cursor on.  Uses r0-r3. */
    L("oc_line_draw");
    PUSH(0x4400u);
    L("oc_line_draw_char");
    I(A_CMP_R(10, 5));
    BEQ("oc_line_drawn");
    I(A_LDRB_REG(0, 4, 10));
    I(A_TST_IMM(6, 0x40000000u));
    I(COND_NE(A_LDRB(0, 13, F_R4 + 8)));        /* the character to echo */
    I(A_SWI(OS_WriteC));
    I(A_ADD_IMM(10, 10, 1));
    B("oc_line_draw_char");
    L("oc_line_drawn");
    POP(0x4400u);
    RET();
    /* Moves the cursor back r1 characters. */
    L("oc_line_back");
    PUSH(0x4100u);
    I(A_MOV_REG(8, 1));
    L("oc_line_back_char");
    I(A_CMP_IMM(8, 0));
    I(COND_EQ(A_LDMIA(13, 0x8100u)));
    I(A_SWI(OS_WriteI + 8));
    I(A_SUB_IMM(8, 8, 1));
    B("oc_line_back_char");
    L("oc_line_escape");
    CARRY_SET();
    B("oc_line_store");
    L("oc_line_end");
    CALL("oc_line_draw");
    I(A_SWI(OS_NewLine));
    CARRY_CLEAR();
    L("oc_line_store");
    I(A_MOV_IMM(0, 13));
    I(A_STRB_REG(0, 4, 5));
    I(A_STR(4, 13, F_R0));
    I(A_STR(5, 13, F_R1));
    B("oc_ret");

    /* ---- environment ---- */

    /* OS_Control: r0/r1 = error handler and buffer, r2 = escape handler,
     * r3 = event handler; 0 leaves one alone.  Returns the old ones. */
    L("oc_control");
    static const struct { uint32_t slot; int reg; } env[] = {
        { 0x17E8, 0 }, { 0x17F0, 1 }, { 0x180C, 2 }, { 0x1818, 3 } };
    I(A_MOV_IMM(4, 0x1700));
    for (unsigned i = 0; i < 4; i++) {
        I(A_LDR(5, 4, env[i].slot - 0x1700));
        I(A_CMP_IMM(env[i].reg, 0));
        I(COND_NE(A_STR(env[i].reg, 4, env[i].slot - 0x1700)));
        I(A_STR(5, 13, F_R0 + 4 * (uint32_t)env[i].reg));
    }
    B("oc_ret");

    /* A running program raised an error (block at R2_ERRBLK) at address r8.
     * Enter its error handler in USR mode with the workspace value in r0
     * and {address, number, text} in its buffer.  Returns if it has none. */
    L("oc_error_handler");
    I(A_MOV_IMM(3, 0x1700));
    I(A_LDR(4, 3, 0xE8));
    I(A_CMP_IMM(4, ROM_BASE_ADDR));             /* the default handler */
    I(COND_CS(A_MOV_REG(15, 14)));
    I(A_LDR(1, 3, 0xF0));                       /* buffer */
    I(A_CMP_IMM(1, 0));
    BEQ("oc_error_go");
    I(A_STR(8, 1, 0));
    I(A_MOV_IMM(2, R2_ERRBLK));
    I(A_LDR_POST(0, 2, 4));
    I(A_STR(0, 1, 4));
    I(A_ADD_IMM(1, 1, 8));
    I(A_MOV_IMM(5, 251));                       /* at most 252 bytes of text */
    L("oc_error_text");
    I(A_LDRB_POST(0, 2, 1));
    I(A_STRB_POST(0, 1, 1));
    I(A_CMP_IMM(0, 0));
    BEQ("oc_error_go");
    I(A_SUBS_IMM(5, 5, 1));
    BNE("oc_error_text");
    I(A_MOV_IMM(0, 0));
    I(A_STRB(0, 1, 0));
    L("oc_error_go");
    I(A_LDR(0, 3, 0xEC));                       /* the value for r0 */
    SVC_SP(c, pc);
    TEQP(USR_ON);
    I(A_MOV_REG(15, 4));

    /* Environment for a new program: the default handlers.  A program may
     * read these and put them back.  Those for errors and exit are only
     * recognised by their address (in ROM) and never called.  Also forgets
     * an old escape condition.  Uses r0, r3. */
    L("oc_env_start");
    I(A_MOV_IMM(3, 0x16C0));
    I(A_MOV_IMM(0, 2));                         /* enabled, none */
    I(A_STRB(0, 3, 0));
    static const uint32_t slot[] = { 6, 7, 9, 10, 11 };
    PUSH(0x4006u);
    I(A_MOV_IMM(3, 0x1700));
    I(A_LDR(1, 3, 0xA0));                       /* its memory limit */
    MEMORY_LIMIT(2);
    for (unsigned i = 0; i < 5; i++) {          /* not those above it: md_limit */
        I(A_LDR(0, 3, 0xA0 + slot[i] * 12));
        I(A_CMP_R(0, 1));
        I(COND_CS(A_CMP_R(2, 0)));
        BHI(i == 0 ? "oc_env_keep0" : i == 1 ? "oc_env_keep1" : i == 2 ? "oc_env_keep2"
            : i == 3 ? "oc_env_keep3" : "oc_env_keep4");
        I(A_MOV_IMM(0, 0));
        I(A_STR(0, 3, 0xA0 + slot[i] * 12 + 4));
        I(A_STR(0, 3, 0xA0 + slot[i] * 12 + 8));
        if (slot[i] != 7) {
            I(A_MOV_IMM(0, ROM_BASE_ADDR));
            I(A_ADD_IMM(0, 0, OC_DEFAULT & 0xFF000u));
            I(A_ADD_IMM(0, 0, OC_DEFAULT & 0xFFFu));
        }
        I(A_STR(0, 3, 0xA0 + slot[i] * 12));
        L(i == 0 ? "oc_env_keep0" : i == 1 ? "oc_env_keep1" : i == 2 ? "oc_env_keep2"
          : i == 3 ? "oc_env_keep3" : "oc_env_keep4");
    }
    POP(0x8006u);
    /* No program: no handlers.  Uses r0, r3. */
    L("oc_env_clear");
    I(A_MOV_IMM(3, 0x1700));
    I(A_MOV_IMM(0, 0));
    for (unsigned i = 0; i < 5; i++)
        for (uint32_t f = 0; f < 3; f++)
            I(A_STR(0, 3, 0xA0 + slot[i] * 12 + f * 4));
    RET();

    /* OS_Exit from a program, r0-r2 = its return values.  Returns unless the
     * program has an exit handler, which is entered in USR mode with r12 =
     * its workspace value.  The handler is used once: its own OS_Exit goes
     * back to the prompt. */
    L("oc_exit_handler");
    I(A_MOV_IMM(3, 0x1A00));
    I(A_LDR(4, 3, 28));                         /* program running? */
    I(A_CMP_IMM(4, 0));
    I(COND_EQ(A_MOV_REG(15, 14)));
    I(A_MOV_IMM(3, 0x1800));
    I(A_LDR(4, 3, 0x24));
    I(A_CMP_IMM(4, ROM_BASE_ADDR));
    I(COND_CS(A_MOV_REG(15, 14)));
    I(A_LDR(12, 3, 0x28));
    I(A_MOV_IMM(5, ROM_BASE_ADDR));
    I(A_STR(5, 3, 0x24));
    SVC_SP(c, pc);
    TEQP(USR_ON);
    I(A_MOV_REG(15, 4));

    *cp = c;
    *pcp = pc;
}

#include "commands.h"
#include "oscommands.h"
#include "start.h"
#include "reset.h"
#include "modules.h"
#include "kernel.h"
#include "gstrans.h"
#include "clock.h"
#include "calls.h"
#include "vdu.h"
#include "input.h"
#include "bytes.h"
#include "sprites.h"

/* Branch once the prompt has started.  Uses r12. */
static void oc_when_started(rom_asm *ra, const char *to, uint32_t *rom,
                            uint32_t **cp, uint32_t *pcp)
{
    uint32_t *c = *cp, pc = *pcp;
    IQ(12);
    I(A_LDR(12, 12, IQ_ON));
    I(A_CMP_IMM(12, 0));
    BNE(to);
    *cp = c;
    *pcp = pc;
}

#undef I
#undef L
#undef B
#undef TO
#undef PUSH
#undef POP
#undef RET
#undef CALL
#endif
