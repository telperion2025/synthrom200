/* SPDX-License-Identifier: Apache-2.0
 * vdu.h - the screen: VDU codes, text windows and colours, modes and
 * plotting.
 *
 * Written from the public RISC OS 2 descriptions and the VIDC and MEMC data
 * sheets only.  Included by oscalls.h after calls.h, whose macros it uses with
 * those of the headers before it.
 *
 * OS_WriteC comes here once the prompt has started; the self-tests at boot use
 * the older driver in mksynthrom.c.  Both keep the text window and the cursor
 * in the block at &780.
 *
 * Inside, coordinates are pixels, y counted from the bottom.  A colour is a
 * word full of pixels.  "bits" is the size of a pixel in memory; in modes 2,
 * 4, 5, 6 and 10 the hardware pixels are half that and drawn in pairs.
 *
 * r11 = VD_BASE throughout; routines keep r4-r11 unless they say otherwise.
 */
#include <stddef.h>
#ifndef ROM_VDU_H
#define ROM_VDU_H

#define VD_NEED    0x000u       /* bytes still to come for a code */
#define VD_COUNT   0x004u       /* and those that came, */
#define VD_CODE    0x008u
#define VD_BYTES   0x00Cu       /* 12 bytes */
#define VD_FLAGS   0x01Cu       /* 1: VDU 5, 2: VDU 21, 4: VDU 2 */
#define VD_BPP     0x020u       /* log2 of the bits in a hardware pixel, */
#define VD_BPC     0x024u       /* and in a pixel */
#define VD_XEIG    0x028u
#define VD_YEIG    0x02Cu
#define VD_TFW     0x030u       /* text colours, as words */
#define VD_TBW     0x034u
#define VD_GFW     0x038u       /* graphics colours */
#define VD_GBW     0x03Cu
#define VD_GFA     0x040u       /* and their actions */
#define VD_GBA     0x044u
#define VD_ORGX    0x048u       /* graphics origin, OS units */
#define VD_ORGY    0x04Cu
#define VD_WL      0x050u       /* graphics window */
#define VD_WB      0x054u
#define VD_WR      0x058u
#define VD_WT      0x05Cu
#define VD_P0      0x060u       /* the last three points: x, y */
#define VD_P1      0x068u
#define VD_P2      0x070u
#define VD_EX      0x078u       /* the last one in OS units from the origin */
#define VD_EY      0x07Cu
#define VD_AND     0x080u       /* new pixels = (old AND this) EOR that */
#define VD_EOR     0x084u
#define VD_TFC     0x088u       /* colour numbers: text, */
#define VD_TBC     0x08Cu
#define VD_GFC     0x090u       /* graphics */
#define VD_GBC     0x094u
#define VD_TFT     0x098u       /* tints, 0-3 */
#define VD_TBT     0x09Cu
#define VD_GFT     0x0A0u
#define VD_GBT     0x0A4u
#define VD_DOTS    0x0A8u       /* pattern of dotted lines, 8 bytes */
#define VD_DOT     0x0B0u       /* place in it */
#define VD_XMAX    0x0B4u
#define VD_YMAX    0x0B8u
#define VD_CELLH   0x0BCu       /* height of a character */
#define VD_BPR     0x0C0u       /* bytes in a row */
#define VD_MODE    0x0C8u
#define VD_DOTLEN  0x0CCu       /* length of the pattern */
#define VD_ELL     0x0D0u       /* ellipse: cx, cy, a, b, shear, filled, ... */
#define VD_ACTION  0x0F0u       /* gp_blit: as in GCOL */
#define VD_SPRITE  0x0F4u       /* not 0: drawing into a sprite, see sprites.h */
#define VD_POINTX  0x100u       /* where the pointer is for pixel 0, 0 of the */
#define VD_POINTY  0x104u       /* screen, for the VIDC; see c/kernel.c */
#define VD_MONO    0x108u       /* not 0: mode 23, 4 pixels in one of the VIDC */
#define VD_SHADOW  0x110u       /* not 0: the second bank for this mode, 128 + it */
#define VD_HOLD    0x114u       /* bit 0: NoScroll, VDU 23,16; bit 1: a new line is due */
#define VD_SYSTEM  0x118u       /* the system sprite area, or 0 */
#define VD_CHOSEN  0x11Cu       /* the sprite that PLOT 232 to 239 draw: its area,
                                 * and where it is; or 0 and its name.  See
                                 * c/sprite.c */
#define VD_EDGEY   0x10Cu       /* the first row of those at VD_EDGE */
#define VD_CURSOR  0x0F8u       /* not 0: the text cursor is on the screen; see
                                 * c/kernel.c, and VD_APPEND in oscalls.h */
#define VD_ECF     0x3F8u       /* 0, or drawing with this pattern of ECF_TABLE;
                                 * bits 0-2: the action */
#define ROW_BUF    0x2200u      /* part of a pixel row, for copies, and as much */
#define ROW_SIZE   0x440u       /* for the mask of sprites: a row of mode 24 and */
#define ROW_BYTES  1056u        /* what there is before it in its first word */
#define VD_ARC     0x400u       /* the part of an ellipse to draw, see el_span */
#define VD_EDGE    0x400u       /* leftmost and rightmost x of 256 rows; or the
                                 * points of a flood fill */
#define VD_SIZE    0xC00u
#define VD_STACK   512u

#define ECF_TABLE  0x7200u      /* from RMA_BASE: 5 patterns of 8 words, for the
                                 * rows of pixels upwards; see c/kernel.c */

#define VD_ROM     0x79200u     /* ROM offsets: bytes after each code */
#define VD_MODES   (VD_ROM + 0x20u)     /* struct vdu_mode */
#define VD_COLOURS (VD_MODES + 0x570u)  /* default palettes, 4 x 16 words */
#define VD_VARS    (VD_COLOURS + 0x100u)        /* where OS_ReadVduVariables 128 to
                                 * 170 are, IN_* below */
#define VD_TIMES   (VD_VARS + 0x30u)    /* struct vdu_times */
#define VD_MASKS   0x79A00u     /* 8 pixels, a bit each -> all bits of each pixel:
                                 * 256 entries of 1 byte, then of 2, 4 and 8 */
#define VD_DOUBLE  0x7BA00u     /* 8 pixels -> 16, 2 bytes */
#define VD_ROMEND  0x7BC00u

/* times: which of vdu_times.  c/kernel.c knows which monitors show a mode, and
 * reads bpp and size here. */
struct vdu_mode { uint32_t cols, rows, x, y, bpr, bpp, bpc, size, xeig, yeig, cellh, times; };
static const struct vdu_mode vdu_modes[29] = {
    { 80, 32, 640, 256,  80, 0, 0,  20480, 1, 2,  8, 1 },
    { 40, 32, 320, 256,  80, 1, 1,  20480, 2, 2,  8, 0 },
    { 20, 32, 160, 256, 160, 2, 3,  40960, 3, 2,  8, 0 },
    { 80, 25, 640, 250,  80, 0, 0,  20000, 1, 2, 10, 1 },
    { 40, 32, 320, 256,  80, 0, 1,  20480, 2, 2,  8, 1 },
    { 20, 32, 160, 256,  80, 1, 2,  20480, 3, 2,  8, 0 },
    { 40, 25, 320, 250,  80, 0, 1,  20000, 2, 2, 10, 1 },
    { 40, 25, 320, 250, 160, 2, 2,  40000, 2, 2, 10, 0 },
    { 80, 32, 640, 256, 160, 1, 1,  40960, 1, 2,  8, 1 },
    { 40, 32, 320, 256, 160, 2, 2,  40960, 2, 2,  8, 0 },
    { 20, 32, 160, 256, 320, 3, 4,  81920, 3, 2,  8, 0 },
    { 80, 25, 640, 250, 160, 1, 1,  40000, 1, 2, 10, 1 },
    { 80, 32, 640, 256, 320, 2, 2,  81920, 1, 2,  8, 1 },
    { 40, 32, 320, 256, 320, 3, 3,  81920, 2, 2,  8, 0 },
    { 80, 25, 640, 250, 320, 2, 2,  80000, 1, 2, 10, 1 },
    { 80, 32, 640, 256, 640, 3, 3, 163840, 1, 2,  8, 1 },
    { 132, 32, 1056, 256,  528, 2, 2, 135168, 1, 2,  8, 2 },
    { 132, 25, 1056, 250,  528, 2, 2, 132000, 1, 2, 10, 2 },
    {  80, 64,  640, 512,   80, 0, 0,  40960, 1, 1,  8, 3 },
    {  80, 64,  640, 512,  160, 1, 1,  81920, 1, 1,  8, 3 },
    {  80, 64,  640, 512,  320, 2, 2, 163840, 1, 1,  8, 3 },
    {  80, 64,  640, 512,  640, 3, 3, 327680, 1, 1,  8, 3 },
    {  96, 36,  768, 288,  384, 2, 2, 110592, 0, 1,  8, 0 },     /* not shown: later than RISC OS 2 */
    { 144, 56, 1152, 896,  144, 0, 0, 129024, 1, 1, 16, 5 },
    { 132, 32, 1056, 256, 1056, 3, 3, 270336, 1, 2,  8, 2 },
    {  80, 60,  640, 480,   80, 0, 0,  38400, 1, 1,  8, 4 },
    {  80, 60,  640, 480,  160, 1, 1,  76800, 1, 1,  8, 4 },
    {  80, 60,  640, 480,  320, 2, 2, 153600, 1, 1,  8, 4 },
    {  80, 60,  640, 480,  640, 3, 3, 307200, 1, 1,  8, 4 } };
/* What the VIDC gets.  Horizontal times are in pairs of its pixels, but start,
 * the first pixel shown, in pixels; vertical ones are in rows.  All less one,
 * as its data sheet says.  rate: 0 8, 2 16, 3 24 MHz.
 *
 * Those for 24 MHz are the frequencies, pulses and porches that Acorn published
 * for its monitor types (Application Note 226): 15.625 kHz and 50.08 Hz; 26.79
 * kHz and 50.16 Hz; 31.5 kHz and 60 Hz, which need shorter porches here, as
 * they were meant for 25.175 MHz; and 61.2 kHz and 64.4 Hz for mode 23, where
 * four pixels are one of the VIDC, with 4 bits. */
struct vdu_times { uint16_t cycle, sync, border, end, half, start,
                   rows, vsync, vborder, vstart, vend, rate; };
static const struct vdu_times vdu_times[6] = {
    { 255, 17,  54, 238, 128, 139, 312, 9, 20, 38, 312, 0 },
    { 511, 35, 108, 476, 256, 279, 312, 9, 20, 38, 312, 2 },
    { 767, 53,  90, 724, 384, 287, 312, 9, 20, 38, 312, 3 },
    { 447, 27,  83, 405, 224, 169, 533, 2, 17, 17, 529, 3 },
    { 380, 35,  53, 373, 190, 107, 524, 1, 34, 34, 514, 3 },
    { 195, 25,  49, 195,  98, 101, 949, 2, 46, 46, 942, 3 } };

#define VD(rd) do { I(A_MOV_IMM(rd, RMA_BASE)); \
                    I(A_ADD_IMM(rd, rd, VD_BASE - RMA_BASE)); } while (0)
#define V(rd, off)  I(A_LDR(rd, 11, off))
#define SV(rs, off) I(A_STR(rs, 11, off))
/* The block at &780 */
/* Calls that if OS_ChangedBox is on: CS_CHANGED of calls.h, below VD_BASE */
#define CHANGED(rt, to) do { I(A_LDR(rt, 11, 0x268) & ~(1u << 23)); I(A_CMP_IMM(rt, 0)); \
                             TO(0x1B000000u, to); } while (0)
#define SCREEN(rd) do { I(A_MOV_IMM(rd, 0x780)); I(A_LDR(rd, rd, B_SCREEN)); } while (0)
#define B_COLS   0u
#define B_ROWS   4u
#define B_LEFT   8u
#define B_BOTTOM 12u
#define B_RIGHT  16u
#define B_TOP    20u
#define B_X      24u
#define B_Y      28u
#define B_SCREEN 32u
#define B_MODE   36u

#define A_AND_LSR(rd, rn, rm, n) (0xE0000020u | (uint32_t)(rn) << 16 | (uint32_t)(rd) << 12 | (uint32_t)(n) << 7 | (uint32_t)(rm))
#define A_RSB_REG(rd, rn, rm) (0xE0600000u | (uint32_t)(rn) << 16 | (uint32_t)(rd) << 12 | (uint32_t)(rm))
#define A_LSL_BY(rd, rm, rs)  A_MOV_LSL_REG(rd, rm, rs)
#define COND_GT(i) COND(12, i)
#define COND_LE(i) COND(13, i)

#define A_ADD_REG_LSR1(rd, rn, rm) (0xE08000A0u | (uint32_t)(rn) << 16 | (uint32_t)(rd) << 12 | (uint32_t)(rm))
#define A_ADD_REG_LSLR(rd, rn, rm, rs) (0xE0800010u | (uint32_t)(rn) << 16 | (uint32_t)(rd) << 12 | (uint32_t)(rs) << 8 | (uint32_t)(rm))
#define A_ORR_REG_LSLR(rd, rn, rm, rs) (0xE1800010u | (uint32_t)(rn) << 16 | (uint32_t)(rd) << 12 | (uint32_t)(rs) << 8 | (uint32_t)(rm))
#define A_ORR_REG_ASR(rd, rn, rm, n) (0xE1800040u | (uint32_t)(rn) << 16 | (uint32_t)(rd) << 12 | (uint32_t)(n) << 7 | (uint32_t)(rm))
#define A_TEQ_REG(rn, rm) (0xE1300000u | (uint32_t)(rn) << 16 | (uint32_t)(rm))
#define A_CMN_REG(rn, rm) (0xE1700000u | (uint32_t)(rn) << 16 | (uint32_t)(rm))
#define A_ANDS_IMM(rd, rn, v) (A_AND_IMM(rd, rn, v) | 0x00100000u)

enum { OS_ReadModeVariable = 0x35 };

static void vdu_tables(uint8_t *data)
{
#define IN_VD(off)    ((off) / 4)       /* at r11 */
#define IN_BLOCK(off) (0x40 | (off) / 4)        /* at &780 */
#define IS(value)     (0x80 | (value))
#define IS_SCREEN     0xFE
#define IS_SIZE       0xFF
    static const uint8_t vars[43] = {
        IN_VD(VD_WL), IN_VD(VD_WB), IN_VD(VD_WR), IN_VD(VD_WT),
        IN_BLOCK(B_LEFT), IN_BLOCK(B_BOTTOM), IN_BLOCK(B_RIGHT), IN_BLOCK(B_TOP),
        IN_VD(VD_ORGX), IN_VD(VD_ORGY), IN_VD(VD_EX), IN_VD(VD_EY),
        IN_VD(VD_P2), IN_VD(VD_P2 + 4), IN_VD(VD_P1), IN_VD(VD_P1 + 4),
        IN_VD(VD_P0), IN_VD(VD_P0 + 4), IN_VD(VD_P0), IN_VD(VD_P0 + 4),
        IS_SCREEN, IS_SCREEN, IS_SIZE, IN_VD(VD_GFA), IN_VD(VD_GBA),
        IN_VD(VD_GFC), IN_VD(VD_GBC), IN_VD(VD_TFC), IN_VD(VD_TBC),
        IN_VD(VD_GFT), IN_VD(VD_GBT), IN_VD(VD_TFT), IN_VD(VD_TBT),
        IS(15), IS(8), IS(8), IS(8), IS(8), IS(0), IS(8), IS(8), IS(8), IN_VD(VD_CELLH) };
    memcpy(data + VD_VARS, vars, sizeof vars);
    static const uint8_t extra[32] = { 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
        0, 1, 2, 5, 0, 0, 1, 9, 8, 5, 0, 0, 4, 4, 0, 2 };
    memcpy(data + VD_ROM, extra, sizeof extra);
    memcpy(data + VD_MODES, vdu_modes, sizeof vdu_modes);
    _Static_assert(VD_VARS + sizeof vars <= VD_TIMES && VD_TIMES + sizeof vdu_times <= VD_MASKS, "tables overlap");
    memcpy(data + VD_TIMES, vdu_times, sizeof vdu_times);
    /* &BGR, 4 bits each */
    static const uint16_t bbc[8] = { 0x000, 0x00F, 0x0F0, 0x0FF, 0xF00, 0xF0F, 0xFF0, 0xFFF };
    for (unsigned i = 0; i < 64; i++) {
        unsigned depth = i >> 4, n = i & 15, v;
        if (depth == 0) v = n & 1 ? 0xFFF : 0;
        else if (depth == 1) v = bbc[(n & 3) == 3 ? 7 : (n & 3) == 2 ? 3 : n & 3];
        else if (depth == 2) v = bbc[n & 7];
        else v = ((n & 3) | (n & 4)) | (n & 3) << 4 | ((n & 3) | (n & 8) >> 1) << 8;
        uint32_t w = v;
        memcpy(data + VD_COLOURS + 4 * i, &w, 4);
    }
    for (unsigned depth = 0; depth < 4; depth++)
        for (unsigned g = 0; g < 256; g++)
            for (unsigned i = 0; i < 8; i++)
                if (g >> (7 - i) & 1) {
                    unsigned bits = 1u << depth, at = i * bits;
                    data[VD_MASKS + 256 * (bits - 1) + g * bits + at / 8] |=
                        (uint8_t)(((1u << bits) - 1) << at % 8);
                }
    for (unsigned g = 0; g < 256; g++)
        for (unsigned i = 0; i < 8; i++)
            if (g >> i & 1)
                data[VD_DOUBLE + g * 2 + (i < 4)] |= (uint8_t)(3u << 2 * (i & 3));
}

static void emit_vdu(rom_asm *ra, uint32_t *rom, uint32_t **cp, uint32_t *pcp)
{
    uint32_t *c = *cp, pc = *pcp;
    _Static_assert(sizeof vdu_modes == VD_COLOURS - VD_MODES, "mode table size");
    vdu_tables((uint8_t *)rom);

    /* ---- codes ---- */

    /* Character r0 -> the screen.  From OS_WriteC, which keeps r0-r3. */
    L("vd_write");
    I(A_AND_IMM(0, 0, 0xFF));
    VD(11);
    V(1, VD_FLAGS);
    I(A_LDRB(2, 11, BY(236)));                  /* OS_Byte 3 */
    I(A_TST_IMM(1, 4));
    I(COND_EQ(A_CMP_IMM(2, 0)));
    BNE("vd_streams");
    L("vd_screen");
    HIDE_CURSOR(1);
    V(1, VD_NEED);
    I(A_CMP_IMM(1, 0));
    BEQ("vd_new");
    V(2, VD_COUNT);
    I(A_ADD_IMM(3, 11, VD_BYTES));
    I(A_STRB_REG(0, 3, 2));
    I(A_ADD_IMM(2, 2, 1));
    SV(2, VD_COUNT);
    I(A_SUBS_IMM(1, 1, 1));
    SV(1, VD_NEED);
    BNE("x_done");
    V(0, VD_CODE);
    B("vd_do");
    L("vd_new");
    I(A_CMP_IMM(0, 32));
    BHS("vd_char");
    ROMADDR(1, VD_ROM);
    I(A_LDRB_REG(1, 1, 0));
    I(A_CMP_IMM(1, 0));
    BEQ("vd_do");
    SV(1, VD_NEED);
    SV(0, VD_CODE);
    I(A_MOV_IMM(1, 0));
    SV(1, VD_COUNT);
    B("x_done");
    L("vd_do_held");                            /* a new line is due: VDU 8 to 13 and */
    I(A_CMP_IMM(0, 25));                        /* those from 26 on take its place */
    BHI("vd_do_clear");
    I(A_SUB_IMM(3, 0, 8));
    I(A_CMP_IMM(3, 5));
    BHI("vd_do_go");
    L("vd_do_clear");
    I(A_BIC_IMM(2, 2, 2));
    SV(2, VD_HOLD);
    I(A_CMP_IMM(0, 8));                         /* VDU 8 only takes it back */
    I(COND_EQ(A_MOV_IMM(0, 0)));
    B("vd_do_go");
    L("vd_do");
    V(2, VD_HOLD);
    I(A_TST_IMM(2, 2));
    BNE("vd_do_held");
    L("vd_do_go");
    V(1, VD_FLAGS);
    I(A_TST_IMM(1, 2));                         /* 1 to 3 are not about the screen */
    I(COND_NE(A_CMP_IMM(0, 6)));
    I(COND_NE(A_CMP_IMM(0, 3)));
    I(COND_HI(A_MOV_IMM(0, 0)));
    I(A_MOV_IMM(10, 0x780));
    I(A_ADD_IMM(9, 11, VD_BYTES));
    I(A_MOV_REG(14, 15));                       /* they return to the B */
    I(A_ADD_IMM(14, 14, 4));
    I(A_ADD_REG_LSL(15, 15, 0, 2));
    B("vd_left_code");
    static const char *const codes[32] = {
        "vd_ret", "vd_1", "vd_2", "vd_3", "vd_4", "vd_5", "vd_6", "vd_7",
        "vd_8", "vd_9", "vd_10", "vd_11", "vd_12", "vd_13", "vd_14", "vd_15",
        "vd_16", "vd_17", "vd_18", "vd_19", "vd_20", "vd_21", "vd_22", "vd_23",
        "vd_24", "vd_25", "vd_26", "vd_ret", "vd_28", "vd_29", "vd_30", "vd_31" };
    for (unsigned i = 0; i < 32; i++) B(codes[i]);
    L("vd_ret");
    RET();
    L("vd_left_code");
    B("x_done");
    L("vd_char");
    V(1, VD_FLAGS);
    I(A_TST_IMM(1, 2));
    BNE("x_done");
    I(A_MOV_IMM(10, 0x780));
    I(A_CMP_IMM(0, 127));
    BNE("vd_char_show");
    V(2, VD_HOLD);
    I(A_TST_IMM(2, 2));
    I(A_BIC_IMM(2, 2, 2));
    SV(2, VD_HOLD);
    TO(0x0B000000u, "vd_8");                    /* BLEQ */
    V(1, VD_FLAGS);
    I(A_TST_IMM(1, 1));
    BNE("vd_char_wipe");
    I(A_MOV_IMM(0, ' '));
    CALL("vd_draw");
    B("x_done");
    L("vd_char_wipe");
    CALL("vd_wipe");
    B("x_done");
    L("vd_char_show");
    I(A_TST_IMM(1, 1));
    BNE("vd_char_graphic");
    V(2, VD_HOLD);
    I(A_CMP_IMM(2, 0));
    BNE("vd_char_hold");
    CALL("vd_draw");
    CALL("vd_forward");
    B("x_done");
    /* NoScroll: the new line after the last column waits for a character. */
    L("vd_char_hold");
    PUSH(0x0001u);
    I(A_TST_IMM(2, 2));
    I(A_BIC_IMM(2, 2, 2));
    SV(2, VD_HOLD);
    TO(0x1B000000u, "vd_forward");
    POP(0x0001u);
    CALL("vd_draw");
    I(A_LDR(1, 10, B_X));
    I(A_LDR(2, 10, B_RIGHT));
    I(A_CMP_R(1, 2));
    I(COND_EQ(A_MOV_IMM(1, 3)));
    I(COND_EQ(A_STR(1, 11, VD_HOLD)));
    TO(0x1B000000u, "vd_forward");
    B("x_done");
    L("vd_char_graphic");
    CALL("vd_draw_graphic");
    CALL("vd_9");
    B("x_done");

    /* To the serial port, the printer, the screen, or more of them: r0 =
     * character, r1 = VD_FLAGS, r2 = OS_Byte 3: 1 to the serial port, 2 not to the screen, 4 and &40 not to the printer, 8 all to the
     * printer, &20 to VDUXV and not to the screen.  VDU 2 sends 8 to 13 and
     * characters to the printer, but nothing that belongs to another code. */
    L("vd_streams");
    I(A_MOV_REG(4, 0));
    I(A_MOV_REG(5, 2));
    I(A_TST_IMM(5, 1));
    TO(0x1B000000u, "kc_serial_out");
    I(A_TST_IMM(5, 0x20));
    BNE("vd_other");
    I(A_TST_IMM(5, 0x44));
    BNE("vd_not_printed");
    I(A_TST_IMM(5, 8));
    BNE("vd_print");
    I(A_TST_IMM(5, 2));
    BNE("x_done");
    V(3, VD_FLAGS);
    I(A_TST_IMM(3, 4));
    BEQ("vd_not_printed");
    V(3, VD_NEED);                              /* VDU 2 it is */
    I(A_CMP_IMM(3, 0));
    BNE("vd_not_printed");
    I(A_CMP_IMM(4, 127));
    BEQ("vd_not_printed");
    I(A_CMP_IMM(4, 32));
    BHS("vd_print");
    I(A_SUB_IMM(3, 4, 8));
    I(A_CMP_IMM(3, 5));
    BHI("vd_not_printed");
    L("vd_print");
    I(A_MOV_IMM(1, 1));
    CALL("kc_print");
    I(A_CMP_IMM(0, 0));
    BNE("ks_end");
    L("vd_not_printed");
    I(A_TST_IMM(5, 0x22));
    BNE("x_done");
    I(A_MOV_REG(0, 4));
    B("vd_screen");
    L("vd_other");                              /* it returns C set to print it */
    I(A_MOV_IMM(12, 0x1B));
    CALL("iq_vector");
    I(COND_LO(A_MOV_IMM(12, 0)));
    I(A_CMP_IMM(12, 0));
    BEQ("x_done");
    I(A_TST_IMM(5, 0x44));
    BNE("x_done");
    I(A_MOV_REG(0, 4));
    B("vd_print");
    /* 1: the next character is for the printer only, if VDU 2 is on. */
    L("vd_1");
    V(1, VD_FLAGS);
    I(A_TST_IMM(1, 4));
    I(COND_EQ(A_MOV_REG(15, 14)));
    I(A_LDRB(2, 11, BY(236)));
    I(A_TST_IMM(2, 0x0C));                      /* not at all, or it has it */
    BNE("vd_ret");
    I(A_LDRB(0, 9, 0));
    I(A_MOV_IMM(1, 0));
    CALL("kc_print");
    I(A_CMP_IMM(0, 0));
    BNE("ks_end");
    B("x_done");
    L("vd_2");
    V(0, VD_FLAGS);
    I(A_ORR_IMM(0, 0, 4));
    SV(0, VD_FLAGS);
    RET();
    L("vd_3");
    V(0, VD_FLAGS);
    I(A_BIC_IMM(0, 0, 4));
    SV(0, VD_FLAGS);
    RET();

    /* OS_NewLine. */
    L("vd_7");
    PUSH(0x4000u);
    CALL("kc_bell");
    POP(0x4000u);
    B("vd_ret");
    L("vd_newline");
    I(A_MOV_IMM(0, 10));
    SWI_(OS_WriteC);
    I(A_MOV_IMM(0, 13));
    SWI_(OS_WriteC);
    B("x_done");

    L("vd_14");                                 /* paged mode, and not */
    I(A_MOV_IMM(0, 0));
    I(A_STRB(0, 11, BY(217)));
    V(0, VD_FLAGS);
    I(A_ORR_IMM(0, 0, 16));
    SV(0, VD_FLAGS);
    RET();
    L("vd_15");
    V(0, VD_FLAGS);
    I(A_BIC_IMM(0, 0, 16));
    SV(0, VD_FLAGS);
    RET();
    L("vd_4");
    V(0, VD_FLAGS);
    I(A_BIC_IMM(0, 0, 1));
    SV(0, VD_FLAGS);
    RET();
    L("vd_5");
    V(0, VD_FLAGS);
    I(A_ORR_IMM(0, 0, 1));
    SV(0, VD_FLAGS);
    RET();
    L("vd_6");
    V(0, VD_FLAGS);
    I(A_BIC_IMM(0, 0, 2));
    SV(0, VD_FLAGS);
    RET();
    L("vd_21");
    V(0, VD_FLAGS);
    I(A_ORR_IMM(0, 0, 2));
    SV(0, VD_FLAGS);
    RET();

    /* ---- the text cursor ----
     * r10 = the block at &780. */

    /* Z clear in VDU 5 mode.  Uses r0. */
    L("vd_is_graphic");
    V(0, VD_FLAGS);
    I(A_TST_IMM(0, 1));
    RET();
    /* Moves the graphics cursor by r0, r1 characters.  Uses r0-r3. */
    L("vd_step");
    I(A_MOV_LSL(0, 0, 3));
    I(A_MOV_LSL(1, 1, 3));
    V(2, VD_P0);
    I(A_ADD_REG(2, 2, 0));
    SV(2, VD_P0);
    V(2, VD_P0 + 4);
    I(A_ADD_REG(2, 2, 1));
    SV(2, VD_P0 + 4);
    L("vd_external");                           /* P0 -> OS units */
    V(2, VD_P0);
    V(3, VD_XEIG);
    I(A_LSL_BY(2, 2, 3));
    V(3, VD_ORGX);
    I(A_SUB_REG(2, 2, 3));
    SV(2, VD_EX);
    V(2, VD_P0 + 4);
    V(3, VD_YEIG);
    I(A_LSL_BY(2, 2, 3));
    V(3, VD_ORGY);
    I(A_SUB_REG(2, 2, 3));
    SV(2, VD_EY);
    RET();
    /* The cursor is at r0, r1.  Uses r2, r3. */
    L("vd_put_cursor");
    I(A_STR(0, 10, B_X));
    I(A_STR(1, 10, B_Y));
    I(A_MOV_IMM(2, 0x70));
    I(A_STRB(0, 2, 0));
    V(3, VD_CELLH);
    I(A_MUL(2, 3, 1));
    I(A_MOV_IMM(3, 0x74));
    I(A_STRB(2, 3, 0));
    RET();
    /* 8: back */
    L("vd_8");
    PUSH(0x4000u);
    CALL("vd_is_graphic");
    I(COND_NE(A_MOV_IMM(0, 0)));
    I(COND_NE(A_SUB_IMM(0, 0, 1)));
    I(COND_NE(A_MOV_IMM(1, 0)));
    BNE("vd_step_ret");
    I(A_LDR(0, 10, B_X));
    I(A_LDR(1, 10, B_Y));
    I(A_LDR(2, 10, B_LEFT));
    I(A_SUB_IMM(0, 0, 1));
    I(A_CMP_R(0, 2));
    BGE("vd_cursor_ret");
    I(A_LDR(0, 10, B_RIGHT));
    I(A_LDR(2, 10, B_TOP));
    I(A_SUB_IMM(1, 1, 1));
    I(A_CMP_R(1, 2));
    BGE("vd_cursor_ret");
    I(A_LDR(0, 10, B_LEFT));                    /* at the top: stay there */
    I(A_MOV_REG(1, 2));
    L("vd_cursor_ret");
    CALL("vd_put_cursor");
    POP(0x8000u);
    L("vd_step_ret");
    CALL("vd_step");
    POP(0x8000u);
    /* 9: forward */
    L("vd_9");
    PUSH(0x4000u);
    CALL("vd_is_graphic");
    POP(0x4000u);
    BEQ("vd_forward");
    PUSH(0x4000u);
    I(A_MOV_IMM(0, 1));
    I(A_MOV_IMM(1, 0));
    CALL("vd_step");
    V(0, VD_P0);                                /* past the window: next row */
    V(1, VD_WR);
    I(A_CMP_R(0, 1));
    I(COND_LE(A_LDMIA(13, 0x8000u)));
    V(0, VD_WL);
    SV(0, VD_P0);
    I(A_MOV_IMM(0, 0));
    I(A_SUB_IMM(1, 0, 1));
    B("vd_step_ret");
    L("vd_forward");
    I(A_LDR(0, 10, B_X));
    I(A_LDR(1, 10, B_Y));
    I(A_LDR(2, 10, B_RIGHT));
    I(A_ADD_IMM(0, 0, 1));
    I(A_CMP_R(0, 2));
    BLE("vd_put_cursor");
    I(A_LDR(0, 10, B_LEFT));
    B("vd_down");
    /* 10: down */
    L("vd_10");
    PUSH(0x4000u);
    CALL("vd_is_graphic");
    POP(0x4000u);
    I(COND_NE(A_MOV_IMM(0, 0)));
    I(COND_NE(A_SUB_IMM(1, 0, 1)));
    BNE("vd_step");
    I(A_LDR(0, 10, B_X));
    L("vd_down");                               /* and to column r0 */
    I(A_LDR(1, 10, B_Y));
    I(A_LDR(2, 10, B_BOTTOM));
    I(A_ADD_IMM(1, 1, 1));
    I(A_CMP_R(1, 2));
    BLE("vd_put_cursor");
    I(A_MOV_REG(1, 2));
    PUSH(0x4000u);
    CALL("vd_put_cursor");
    V(0, VD_FLAGS);
    I(A_TST_IMM(0, 16));
    TO(0x1B000000u, "kc_paged");
    I(A_MOV_IMM(0, 0));
    CALL("vd_scroll");
    POP(0x8000u);
    /* 11: up */
    L("vd_11");
    PUSH(0x4000u);
    CALL("vd_is_graphic");
    POP(0x4000u);
    I(COND_NE(A_MOV_IMM(0, 0)));
    I(COND_NE(A_MOV_IMM(1, 1)));
    BNE("vd_step");
    I(A_LDR(0, 10, B_X));
    I(A_LDR(1, 10, B_Y));
    I(A_LDR(2, 10, B_TOP));
    I(A_SUB_IMM(1, 1, 1));
    I(A_CMP_R(1, 2));
    BGE("vd_put_cursor");
    I(A_MOV_IMM(0, 1));
    B("vd_scroll");
    /* 13: to the start of the line */
    L("vd_13");
    PUSH(0x4000u);
    CALL("kc_copy_end");
    CALL("vd_is_graphic");
    BNE("vd_13_graphic");
    I(A_LDR(0, 10, B_LEFT));
    I(A_LDR(1, 10, B_Y));
    B("vd_cursor_ret");
    L("vd_13_graphic");
    V(0, VD_WL);
    SV(0, VD_P0);
    I(A_MOV_IMM(0, 0));
    I(A_MOV_IMM(1, 0));
    B("vd_step_ret");
    /* 30: home */
    L("vd_30");
    PUSH(0x4000u);
    CALL("vd_is_graphic");
    BNE("vd_30_graphic");
    I(A_LDR(0, 10, B_LEFT));
    I(A_LDR(1, 10, B_TOP));
    B("vd_cursor_ret");
    L("vd_30_graphic");
    V(0, VD_WL);
    SV(0, VD_P0);
    V(0, VD_WT);
    SV(0, VD_P0 + 4);
    I(A_MOV_IMM(0, 0));
    I(A_MOV_IMM(1, 0));
    B("vd_step_ret");
    /* 31: to column and row, if they are in the window */
    L("vd_31");
    PUSH(0x4000u);
    CALL("vd_is_graphic");
    I(A_LDRB(0, 9, 0));
    I(A_LDRB(1, 9, 1));
    BNE("vd_31_graphic");
    I(A_LDR(2, 10, B_LEFT));
    I(A_LDR(3, 10, B_RIGHT));
    I(A_ADD_REG(0, 0, 2));
    I(A_CMP_R(0, 3));
    I(COND_HI(A_LDMIA(13, 0x8000u)));
    I(A_LDR(2, 10, B_TOP));
    I(A_LDR(3, 10, B_BOTTOM));
    I(A_ADD_REG(1, 1, 2));
    I(A_CMP_R(1, 3));
    I(COND_HI(A_LDMIA(13, 0x8000u)));
    B("vd_cursor_ret");
    L("vd_31_graphic");
    V(2, VD_WL);
    SV(2, VD_P0);
    V(2, VD_WT);
    SV(2, VD_P0 + 4);
    I(A_RSB_IMM(1, 1, 0));
    B("vd_step_ret");

    /* For OS_ChangedBox: r0-r2 for k_changed of c/hooks.c.  Keep r0-r3 and r12.
     * _row is for gp_blit. */
    L("vd_changed_row");
    PUSH(0x500Fu);
    I(A_MOV_REG(0, 2));
    I(A_ADD_REG(1, 2, 6));
    I(A_SUB_IMM(1, 1, 1));
    I(A_MOV_REG(2, 3));
    B("vd_changed_call");
    L("vd_changed_cell");
    PUSH(0x500Fu);
    I(A_MOV_IMM(2, 0));
    I(A_SUB_IMM(2, 2, 1));
    B("vd_changed_call");
    L("vd_changed");
    PUSH(0x500Fu);
    L("vd_changed_call");
    CALL("kc_changed");
    POP(0x900Fu);

    /* ---- text ---- */

    /* Column r0, row r1 -> r0 = address of the top left byte.  Uses r1-r3. */
    L("vd_cell");
    V(2, VD_BPC);
    SCREEN(3);
    I(A_LSL_BY(0, 0, 2));
    I(A_ADD_REG(0, 0, 3));
    V(2, VD_CELLH);
    I(A_MUL(3, 1, 2));
    V(2, VD_BPR);
    I(A_MUL(1, 3, 2));
    I(A_ADD_REG(0, 0, 1));
    RET();
    /* Draws character r0 at the text cursor. */
    L("vd_draw");
    PUSH(0x4FF0u);
    I(A_MOV_IMM(4, 0x7400));
    CHANGED(3, "vd_changed_cell");
    I(A_SUB_IMM(0, 0, 32));
    I(A_ADD_REG_LSL(4, 4, 0, 3));
    I(A_LDR(0, 10, B_X));
    I(A_LDR(1, 10, B_Y));
    CALL("vd_cell");
    I(A_MOV_REG(5, 0));
    V(6, VD_TBW);
    V(7, VD_TFW);
    I(A_EOR_REG(7, 7, 6));
    V(8, VD_CELLH);
    I(A_CMP_IMM(8, 16));                        /* mode 23: each row twice */
    I(COND_EQ(A_ORR_IMM(8, 8, 0x10000)));
    BEQ("vd_draw_rows");
    I(A_SUB_IMM(8, 8, 8));                      /* rows below it */
    I(A_MOV_LSL(8, 8, 8));
    I(A_ADD_IMM(8, 8, 8));
    L("vd_draw_rows");
    V(1, VD_BPP);
    ROMADDR(9, VD_MASKS - 256);
    I(A_MOV_IMM(10, 1));
    I(A_LSL_BY(10, 10, 1));                     /* bytes for 8 pixels */
    I(A_ADD_REG_LSL(9, 9, 10, 8));
    V(12, VD_BPC);
    I(A_SUB_REG(12, 12, 1));                    /* 1: draw them double */
    V(11, VD_BPR);
    L("vd_draw_row");
    I(A_LDRB(0, 4, 0));
    I(A_MOV_REG(3, 5));
    I(A_CMP_IMM(12, 0));
    BEQ("vd_draw_single");
    ROMADDR(1, VD_DOUBLE);
    I(A_ADD_REG_LSL(1, 1, 0, 1));
    I(A_LDRB(0, 1, 0));
    I(A_LDRB(1, 1, 1));
    PUSH(0x0002u);
    CALL("vd_draw_byte");
    POP(0x0001u);
    L("vd_draw_single");
    CALL("vd_draw_byte");
    I(A_ADD_REG(5, 5, 11));
    I(A_SUB_IMM(8, 8, 1));
    I(A_TST_IMM(8, 0x10000));
    I(COND_NE(A_TST_IMM(8, 1)));
    I(COND_EQ(A_ADD_IMM(4, 4, 1)));
    I(A_TST_IMM(8, 0xFF));
    BNE("vd_draw_row");
    I(A_BIC_IMM(8, 8, 0x10000));
    ROMADDR(4, VD_DOUBLE);                      /* 0, 0 */
    I(A_LSR_IMM(8, 8, 8));
    I(A_CMP_IMM(8, 0));
    BNE("vd_draw_row");
    POP(0x8FF0u);
    /* Pixels r0 -> r3, which moves on.  Uses r0-r2. */
    L("vd_draw_byte");
    I(A_MUL(2, 0, 10));
    I(A_ADD_REG(0, 9, 2));
    I(A_MOV_REG(2, 10));
    L("vd_draw_next");
    I(A_LDRB_POST(1, 0, 1));
    I(0xE0011007u);                             /* AND r1, r1, r7 */
    I(A_EOR_REG(1, 1, 6));
    I(A_STRB_POST(1, 3, 1));
    I(A_SUBS_IMM(2, 2, 1));
    BNE("vd_draw_next");
    RET();

    /* Fills r1 bytes at r0 with the text background; both are multiples of 4
     * if r2 is 0.  Uses r0-r3. */
    L("vd_blank");
    V(3, VD_TBW);
    I(A_CMP_IMM(2, 0));
    BNE("vd_blank_byte");
    L("vd_blank_word");
    I(A_STR_POST(3, 0, 4));
    I(A_SUBS_IMM(1, 1, 4));
    BNE("vd_blank_word");
    RET();
    L("vd_blank_byte");
    I(A_STRB_POST(3, 0, 1));
    I(A_SUBS_IMM(1, 1, 1));
    BNE("vd_blank_byte");
    RET();
    /* Blanks the text rows r0 to r1 of the window. */
    L("vd_blank_rows");
    PUSH(0x43F0u);
    I(A_MOV_IMM(2, 0));
    I(A_SUB_IMM(2, 2, 2));
    CHANGED(3, "vd_changed");
    I(A_SUB_REG(4, 1, 0));
    I(A_ADD_IMM(4, 4, 1));
    V(5, VD_CELLH);
    I(A_MUL(6, 4, 5));                          /* pixel rows */
    I(A_MOV_REG(1, 0));
    I(A_LDR(0, 10, B_LEFT));
    CALL("vd_cell");
    I(A_MOV_REG(7, 0));
    CALL("vd_width");
    V(5, VD_BPR);
    L("vd_blank_row");
    I(A_MOV_REG(0, 7));
    I(A_MOV_REG(1, 8));
    I(A_MOV_REG(2, 9));
    CALL("vd_blank");
    I(A_ADD_REG(7, 7, 5));
    I(A_SUBS_IMM(6, 6, 1));
    BNE("vd_blank_row");
    POP(0x83F0u);
    /* -> r8 = bytes across the window, r9 = 0 if it is all of the width.
     * Uses r0, r1. */
    L("vd_width");
    I(A_LDR(0, 10, B_LEFT));
    I(A_LDR(1, 10, B_RIGHT));
    I(A_SUB_REG(1, 1, 0));
    I(A_ADD_IMM(1, 1, 1));
    V(0, VD_BPC);
    I(A_LSL_BY(8, 1, 0));
    V(0, VD_BPR);
    I(A_SUB_REG(9, 0, 8));
    RET();
    /* Moves the window's text up a row, or down if r0 is not 0. */
    L("vd_scroll");
    PUSH(0x4FF0u);
    I(A_MOV_REG(4, 0));
    CALL("kc_scrolled");
    CALL("vd_width");
    I(A_LDR(5, 10, B_TOP));
    I(A_LDR(6, 10, B_BOTTOM));
    I(A_SUBS_REG(6, 6, 5));                     /* rows that stay */
    BEQ("vd_scroll_last");
    V(7, VD_CELLH);
    I(A_MUL(0, 6, 7));
    I(A_MOV_REG(6, 0));                         /* in pixel rows */
    I(A_LDR(0, 10, B_LEFT));
    I(A_CMP_IMM(4, 0));
    I(COND_EQ(A_LDR(1, 10, B_TOP)));
    I(COND_NE(A_LDR(1, 10, B_BOTTOM)));
    CALL("vd_cell");
    V(1, VD_BPR);
    I(A_MUL(2, 7, 1));                          /* bytes in a text row */
    I(A_CMP_IMM(4, 0));
    BNE("vd_scroll_down");
    I(A_ADD_REG(3, 0, 2));                      /* from r3 to r0 */
    I(A_MOV_REG(7, 1));
    B("vd_scroll_row");
    L("vd_scroll_down");
    I(A_ADD_REG(0, 0, 2));                      /* the last pixel row */
    I(A_SUB_REG(0, 0, 1));
    I(A_SUB_REG(3, 0, 2));
    I(A_RSB_IMM(7, 1, 0));
    L("vd_scroll_row");
    CALL("iq_serial");
    I(A_MOV_REG(1, 8));
    I(A_CMP_IMM(9, 0));
    PUSH(0x0009u);
    BNE("vd_scroll_byte");
    L("vd_scroll_words");                       /* rows are multiples of 16 */
    I(A_LDMIA(3, 0x5024u));
    I(A_STMIA(0, 0x5024u));
    I(A_SUBS_IMM(1, 1, 16));
    BNE("vd_scroll_words");
    B("vd_scroll_next");
    L("vd_scroll_byte");
    I(A_LDRB_POST(2, 3, 1));
    I(A_STRB_POST(2, 0, 1));
    I(A_SUBS_IMM(1, 1, 1));
    BNE("vd_scroll_byte");
    L("vd_scroll_next");
    POP(0x0009u);
    I(A_ADD_REG(0, 0, 7));
    I(A_ADD_REG(3, 3, 7));
    I(A_SUBS_IMM(6, 6, 1));
    BNE("vd_scroll_row");
    L("vd_scroll_last");
    I(A_CMP_IMM(4, 0));
    I(COND_EQ(A_LDR(0, 10, B_BOTTOM)));
    I(COND_NE(A_LDR(0, 10, B_TOP)));
    I(A_MOV_REG(1, 0));
    CALL("vd_blank_rows");
    POP(0x8FF0u);

    /* 12: clear the text window */
    L("vd_12");
    PUSH(0x4000u);
    CALL("vd_is_graphic");
    BNE("vd_12_graphic");
    I(A_LDR(0, 10, B_TOP));
    I(A_LDR(1, 10, B_BOTTOM));
    CALL("vd_blank_rows");
    POP(0x4000u);
    B("vd_30");
    L("vd_12_graphic");
    CALL("vd_16");
    POP(0x4000u);
    B("vd_30");
    /* 28: text window: left, bottom, right, top */
    L("vd_28");
    I(A_LDRB(0, 9, 0));
    I(A_LDRB(1, 9, 1));
    I(A_LDRB(2, 9, 2));
    I(A_LDRB(3, 9, 3));
    I(A_LDR(4, 10, B_COLS));
    I(A_LDR(5, 10, B_ROWS));
    I(A_CMP_R(0, 2));
    I(COND(9, A_CMP_R(3, 1)));                  /* CMPLS */
    I(COND_HI(A_MOV_REG(15, 14)));
    I(A_CMP_R(2, 4));
    I(COND_LO(A_CMP_R(1, 5)));
    I(COND_CS(A_MOV_REG(15, 14)));
    I(A_STR(0, 10, B_LEFT));
    I(A_STR(1, 10, B_BOTTOM));
    I(A_STR(2, 10, B_RIGHT));
    I(A_STR(3, 10, B_TOP));
    I(A_LDR(4, 10, B_X));                       /* home, if it is outside */
    I(A_LDR(5, 10, B_Y));
    I(A_CMP_R(4, 0));
    BLO("vd_home_text");
    I(A_CMP_R(5, 3));
    BLO("vd_home_text");
    I(A_CMP_R(4, 2));
    I(COND(9, A_CMP_R(5, 1)));
    I(COND(9, A_MOV_REG(15, 14)));
    L("vd_home_text");
    I(A_MOV_REG(1, 3));
    B("vd_put_cursor");
    /* 26: all windows as large as the screen */
    L("vd_26");
    PUSH(0x4000u);
    I(A_LDR(0, 10, B_COLS));
    I(A_SUB_IMM(0, 0, 1));
    I(A_STR(0, 10, B_RIGHT));
    I(A_LDR(0, 10, B_ROWS));
    I(A_SUB_IMM(0, 0, 1));
    I(A_STR(0, 10, B_BOTTOM));
    I(A_MOV_IMM(0, 0));
    I(A_STR(0, 10, B_LEFT));
    I(A_STR(0, 10, B_TOP));
    static const uint32_t zeros[] = { VD_ORGX, VD_ORGY, VD_WL, VD_WB, VD_P0, VD_P0 + 4,
        VD_P1, VD_P1 + 4, VD_P2, VD_P2 + 4, VD_EX, VD_EY };
    for (unsigned i = 0; i < sizeof zeros / sizeof zeros[0]; i++) SV(0, zeros[i]);
    V(0, VD_XMAX);
    SV(0, VD_WR);
    V(0, VD_YMAX);
    SV(0, VD_WT);
    I(A_MOV_IMM(0, 0));
    I(A_MOV_IMM(1, 0));
    B("vd_cursor_ret");

    /* ---- colours ---- */

    /* Colour r0 with tint r1 -> r0 = word.  Uses r1, r2. */
    L("vd_colour");
    V(2, VD_BPP);
    I(A_CMP_IMM(2, 3));
    BNE("vd_colour_few");
    /* 256 colours: BBGGRR and the tint -> bits 7 3, 6 5, 4 2 and 1 0. */
    PUSH(0x4000u);
    CALL("vd_join");
    POP(0x4000u);
    B("vd_colour_bytes");
    L("vd_colour_few");
    I(A_CMP_IMM(2, 1));
    I(COND_LO(A_AND_IMM(0, 0, 1)));
    I(COND_LO(A_ORR_REG_LSL(0, 0, 0, 1)));
    I(COND_EQ(A_AND_IMM(0, 0, 3)));
    I(COND_LE(A_ORR_REG_LSL(0, 0, 0, 2)));
    I(COND_GT(A_AND_IMM(0, 0, 15)));
    I(A_ORR_REG_LSL(0, 0, 0, 4));
    L("vd_colour_bytes");
    I(A_ORR_REG_LSL(0, 0, 0, 8));
    I(A_ORR_REG_LSL(0, 0, 0, 16));
    RET();
    /* Colour r0 of 64 with tint r1, 0-3 -> r0 = byte.  Uses r1. */
    static const uint8_t place[6] = { 2, 4, 5, 6, 3, 7 };
    L("vd_join");
    I(A_AND_IMM(1, 1, 3));
    for (unsigned i = 0; i < 6; i++) {
        I(A_TST_IMM(0, 1u << i));
        I(COND_NE(A_ORR_IMM(1, 1, 1u << place[i])));
    }
    I(A_MOV_REG(0, 1));
    RET();
    /* And back, but r1 = tint in bits 6 and 7.  Uses r3. */
    L("vd_split");
    I(A_MOV_IMM(3, 0));
    for (unsigned i = 0; i < 6; i++) {
        I(A_TST_IMM(0, 1u << place[i]));
        I(COND_NE(A_ORR_IMM(3, 3, 1u << i)));
    }
    I(A_AND_IMM(1, 0, 3));
    I(A_MOV_LSL(1, 1, 6));
    I(A_MOV_REG(0, 3));
    RET();
    /* Works out all four colour words. */
    L("vd_colour_words");
    PUSH(0x4000u);
    for (unsigned i = 0; i < 4; i++) {
        V(0, VD_TFC + 4 * i);
        V(1, VD_TFT + 4 * i);
        CALL("vd_colour");
        SV(0, VD_TFW + 4 * i);
    }
    POP(0x8000u);
    /* 17: text colour */
    L("vd_17");
    I(A_LDRB(0, 9, 0));
    I(A_ADD_IMM(1, 11, VD_TFC));
    I(A_TST_IMM(0, 0x80));
    I(COND_NE(A_ADD_IMM(1, 1, 4)));
    I(A_AND_IMM(0, 0, 0x7F));
    I(A_STR(0, 1, 0));
    B("vd_colour_words");
    /* 18: action and graphics colour */
    L("vd_18");
    I(A_LDRB(2, 9, 0));
    I(A_LDRB(0, 9, 1));
    I(A_AND_IMM(2, 2, 0x7F));
    I(A_TST_IMM(0, 0x80));
    I(A_ADD_IMM(1, 11, VD_GFC));
    I(COND_NE(A_ADD_IMM(1, 1, 4)));
    I(A_AND_IMM(0, 0, 0x7F));
    I(A_STR(0, 1, 0));
    I(COND_EQ(A_STR(2, 11, VD_GFA)));
    I(COND_NE(A_STR(2, 11, VD_GBA)));
    B("vd_colour_words");
    /* 20: default colours and palette */
    L("vd_20");
    PUSH(0x43F0u);
    V(4, VD_BPP);
    I(A_MOV_IMM(0, 0));
    static const uint32_t none[] = { VD_TBC, VD_GBC, VD_GFA, VD_GBA, VD_TBT, VD_GBT };
    for (unsigned i = 0; i < sizeof none / sizeof none[0]; i++) SV(0, none[i]);
    I(A_MOV_IMM(0, 3));
    SV(0, VD_TFT);
    SV(0, VD_GFT);
    I(A_CMP_IMM(4, 1));
    I(COND_LO(A_MOV_IMM(0, 1)));
    I(COND_HI(A_MOV_IMM(0, 7)));
    I(A_CMP_IMM(4, 3));
    I(COND_EQ(A_MOV_IMM(0, 63)));
    SV(0, VD_TFC);
    SV(0, VD_GFC);
    CALL("vd_colour_words");
    ROMADDR(5, VD_COLOURS);
    I(A_ADD_REG_LSL(5, 5, 4, 6));
    I(A_MOV_IMM(6, 0));
    L("vd_20_colour");
    I(A_LDR_POST(1, 5, 4));
    I(A_MOV_REG(0, 6));
    CALL("vd_palette");
    I(A_ADD_IMM(6, 6, 1));
    I(A_CMP_IMM(6, 16));
    BNE("vd_20_colour");
    I(A_MOV_IMM(1, 0));
    I(A_MOV_IMM(0, 16));                        /* the border */
    CALL("vd_vidc");
    POP(0x83F0u);
    /* Colour r0 = &BGR r1, in the hardware and in the table at &1B00.  Uses
     * r1-r3.  Not while drawing into a sprite. */
    L("vd_palette");
    V(2, VD_SPRITE);
    I(A_CMP_IMM(2, 0));
    I(COND_NE(A_MOV_REG(15, 14)));
    I(A_MOV_IMM(2, 0x1B80));
    I(A_STRB_REG(0, 2, 0));
    L("vd_vidc");
    V(2, VD_SPRITE);
    I(A_CMP_IMM(2, 0));
    I(COND_NE(A_MOV_REG(15, 14)));
    I(A_MOV_IMM(2, 0x1B00));                    /* 16: the border */
    I(A_STR_INDEX(1, 2, 0));
    V(3, VD_MONO);
    I(A_CMP_IMM(3, 0));
    I(COND_NE(A_CMP_IMM(0, 17)));
    BLO("vd_vidc_mono");
    L("vd_vidc_put");
    I(A_ORR_REG_LSL(1, 1, 0, 26));
    I(A_MOV_IMM(2, R2_VIDC_BASE));
    I(A_STR(1, 2, 0));
    RET();
    /* Mode 23: colours 0 and 1 are black or white, and the VIDC has a colour
     * for each four pixels, one in each bit of red, green and blue.  The border
     * stays black. */
    L("vd_vidc_mono");
    I(A_CMP_IMM(0, 16));
    I(COND_EQ(A_MOV_IMM(1, 0)));
    BEQ("vd_vidc_put");
    PUSH(0x0011u);
    I(A_LDR(3, 2, 4));
    I(A_LDR(4, 2, 0));
    I(A_MOV_IMM(2, 15));
    L("vd_vidc_four");
    I(A_MOV_IMM(1, 0));
    I(A_TST_IMM(3, 0x80));                      /* half of green: white */
    I(COND_NE(A_MOV_REG(1, 2)));
    I(A_TST_IMM(4, 0x80));
    I(COND_NE(A_EOR_IMM(0, 2, 15)));
    I(COND_NE(A_ORR_REG(1, 1, 0)));
    I(A_ORR_REG_LSL(1, 1, 1, 4));
    I(A_ORR_REG_LSL(1, 1, 1, 4));
    I(A_ORR_REG_LSL(1, 1, 2, 26));
    PUSH(0x0004u);
    I(A_MOV_IMM(2, R2_VIDC_BASE));
    I(A_STR(1, 2, 0));
    POP(0x0004u);
    I(A_SUBS_IMM(2, 2, 1));
    BGE("vd_vidc_four");
    POP(0x0011u);
    RET();
    /* 19: logical colour, 0-15 = a standard colour or 16 = red, green, blue;
     * 24: the border; 25: colour 1 to 3 of the pointer */
    L("vd_19");
    I(A_LDRB(0, 9, 0));
    I(A_LDRB(3, 9, 1));
    I(A_AND_IMM(0, 0, 15));
    I(A_CMP_IMM(3, 24));
    I(COND_EQ(A_MOV_IMM(0, 16)));
    BEQ("vd_19_rgb");
    I(A_CMP_IMM(3, 25));
    BEQ("vd_19_pointer");
    I(A_CMP_IMM(3, 16));
    BEQ("vd_19_rgb");
    I(A_SUB_IMM(1, 3, 8));                      /* they flash */
    I(A_CMP_IMM(1, 11));
    I(COND_LO(A_MOV_REG(0, 9)));
    BLO("kc_flash_colour");
    I(A_CMP_IMM(3, 16));
    I(COND_CS(A_MOV_REG(15, 14)));
    ROMADDR(1, VD_COLOURS + 0x80);
    I(A_LDR_INDEX(1, 1, 3));
    B("vd_palette");
    L("vd_19_pointer");
    I(A_AND_IMM(0, 0, 3));
    I(A_CMP_IMM(0, 0));
    I(COND_EQ(A_MOV_REG(15, 14)));
    I(A_ADD_IMM(0, 0, 16));
    L("vd_19_rgb");
    I(A_LDRB(1, 9, 2));
    I(A_LSR_IMM(1, 1, 4));
    I(A_LDRB(2, 9, 3));
    I(A_AND_IMM(2, 2, 0xF0));
    I(A_ORR_REG(1, 1, 2));
    I(A_LDRB(2, 9, 4));
    I(A_AND_IMM(2, 2, 0xF0));
    I(A_ORR_REG_LSL(1, 1, 2, 4));
    I(A_CMP_IMM(0, 16));
    BHS("vd_vidc");
    B("vd_palette");

    /* 23: many things */
    L("vd_23");
    I(A_LDRB(0, 9, 0));
    I(A_CMP_IMM(0, 32));
    BHS("vd_23_character");
    I(A_CMP_IMM(0, 6));                         /* 0-5, 11-15: in C */
    I(COND_LO(A_MOV_REG(0, 9)));
    BLO("kc_vdu23");
    I(A_SUB_IMM(1, 0, 11));
    I(A_CMP_IMM(1, 5));
    I(COND_LO(A_MOV_REG(0, 9)));
    BLO("kc_vdu23");
    I(A_CMP_IMM(0, 16));
    I(COND_NE(A_CMP_IMM(0, 27)));               /* or a sprite */
    I(COND_EQ(A_MOV_REG(0, 9)));
    BEQ("kc_vdu23");
    I(A_CMP_IMM(0, 17));
    BEQ("vd_23_tint");
    I(A_CMP_IMM(0, 6));
    BEQ("vd_23_dots");
    I(A_CMP_IMM(0, 7));
    BEQ("vd_23_scroll");
    I(A_SUB_IMM(1, 0, 9));
    I(A_CMP_IMM(1, 2));
    I(A_MOV_REG(0, 9));
    BLO("kc_vdu23");
    I(A_CMP_IMM(1, 9));
    BHS("kc_unknown_vdu");                      /* 18 on */
    RET();
    L("vd_23_character");
    I(A_MOV_IMM(1, 0x7400));
    I(A_SUB_IMM(0, 0, 32));
    I(A_ADD_REG_LSL(1, 1, 0, 3));
    B("vd_23_copy");
    L("vd_23_dots");
    I(A_ADD_IMM(1, 11, VD_DOTS));
    L("vd_23_copy");
    for (unsigned i = 1; i < 9; i++) {
        I(A_LDRB(0, 9, i));
        I(A_STRB_POST(0, 1, 1));
    }
    RET();
    L("vd_23_tint");                            /* 0-3 text, graphics; tint */
    I(A_LDRB(0, 9, 1));
    I(A_LDRB(1, 9, 2));
    I(A_CMP_IMM(0, 5));
    BEQ("vd_23_swap");
    I(A_CMP_IMM(0, 4));
    I(COND_CS(A_MOV_REG(0, 9)));
    BHS("kc_vdu23");
    I(A_LSR_IMM(1, 1, 6));
    I(A_ADD_IMM(2, 11, VD_TFT));
    I(A_STR_INDEX(1, 2, 0));
    B("vd_colour_words");
    L("vd_23_swap");                            /* the text colours */
    V(0, VD_TFC);
    V(1, VD_TBC);
    SV(1, VD_TFC);
    SV(0, VD_TBC);
    V(0, VD_TFT);
    V(1, VD_TBT);
    SV(1, VD_TFT);
    SV(0, VD_TBT);
    B("vd_colour_words");
    L("vd_23_scroll");                          /* extent, direction */
    I(A_LDRB(0, 9, 2));
    I(A_CMP_IMM(0, 2));
    I(COND_EQ(A_MOV_IMM(0, 1)));                /* down */
    BEQ("vd_scroll");
    I(A_CMP_IMM(0, 3));
    I(COND_EQ(A_MOV_IMM(0, 0)));
    BEQ("vd_scroll");
    RET();

    /* ---- modes ---- */

    /* Mode r0 -> r4 = its entry; C set if there is none.  Uses nothing else. */
    L("vd_mode_entry");
    ROMADDR(4, VD_MODES);
    I(A_ADD_REG_LSL(4, 4, 0, 5));
    I(A_ADD_REG_LSL(4, 4, 0, 4));
    I(A_CMP_IMM(0, sizeof vdu_modes / sizeof vdu_modes[0]));
    I(COND_LO(A_MOV_REG(15, 14)));
    I(A_MOV_IMM(4, RMA_BASE));                  /* one of a module: c/hooks.h */
    I(A_ADD_IMM(4, 4, 0x1AC));
    I(A_LDR(4, 4, 0));
    I(A_TEQ_REG(0, 4));
    I(COND_NE(A_MOV_REG(15, 14)));
    I(A_MOV_IMM(4, RMA_BASE));
    I(A_ADD_IMM(4, 4, 0x1B0));
    I(A_CMN_IMM(4, 0));                         /* C clear */
    RET();
    /* 22: mode, or another if this monitor does not show it; none if there is
     * not enough memory */
    L("vd_22");
    PUSH(0x4000u);
    I(A_LDRB(0, 9, 0));
    I(A_AND_IMM(1, 0, 0x80));
    SV(1, VD_SHADOW);
    I(A_BIC_IMM(0, 0, 0x80));
    PUSH(0x0001u);
    CALL("sp_screen");
    I(A_LDR(0, 13, 0));
    CALL("kc_new_mode");
    I(A_CMP_IMM(0, 0));
    I(COND_NE(A_MOV_REG(2, 1)));
    POP(0x0001u);
    I(COND_NE(A_MOV_REG(0, 2)));
    I(A_CMP_IMM(0, 0));
    I(COND_LT(A_LDMIA(13, 0x8000u)));
    CALL("vd_set");
    SCREEN(0);
    I(A_LDR(1, 10, 48));
    I(A_MOV_IMM(2, 0));
    CALL("vd_blank");
    CALL("kc_mode_set");
    POP(0x8000u);
    /* Sets mode r0, if there is one, without clearing the screen. */
    L("vd_set");
    PUSH(0x4FF0u);
    CALL("vd_mode_entry");
    I(COND_CS(A_LDMIA(13, 0x8FF0u)));
    I(A_STR(0, 10, B_MODE));
    SV(0, VD_MODE);
    I(A_LDR(5, 4, 0));
    I(A_STR(5, 10, B_COLS));
    I(A_LDR(5, 4, 4));
    I(A_STR(5, 10, B_ROWS));
    I(A_LDR(5, 4, 8));
    I(A_STR(5, 10, 52));
    I(A_SUB_IMM(5, 5, 1));
    SV(5, VD_XMAX);
    I(A_LDR(5, 4, 12));
    I(A_STR(5, 10, 56));
    I(A_SUB_IMM(5, 5, 1));
    SV(5, VD_YMAX);
    I(A_LDR(5, 4, 16));
    I(A_STR(5, 10, 40));
    SV(5, VD_BPR);
    I(A_LDR(5, 4, 20));
    SV(5, VD_BPP);
    I(A_LDR(5, 4, 24));
    I(A_STR(5, 10, 44));
    SV(5, VD_BPC);
    I(A_LDR(5, 4, 28));
    I(A_STR(5, 10, 48));
    I(A_LDR(5, 4, 32));
    SV(5, VD_XEIG);
    I(A_LDR(5, 4, 36));
    SV(5, VD_YEIG);
    I(A_LDR(5, 4, 40));
    SV(5, VD_CELLH);
    I(A_MOV_IMM(5, 0x2000000));
    I(A_STR(5, 10, B_SCREEN));
    VIDEO_LIMIT(5);                             /* some programs look here */
    I(A_RSB_IMM(5, 5, 0x2000000));
    I(A_STR(5, 10, 0x780 - 0x164) & ~(1u << 23));    /* &164 */
    I(A_MOV_IMM(5, 1));
    I(A_STR(5, 10, 0x44));
    I(A_MOV_IMM(5, 0));
    I(A_STR(5, 10, 0x60));                      /* banks */
    I(A_STR(5, 10, 0x64));
    I(A_LDR(5, 11, VD_FLAGS));
    I(A_AND_IMM(5, 5, 4));
    SV(5, VD_FLAGS);
    I(A_MOV_IMM(5, 0));
    I(A_STRB(5, 11, VD_OSB + 250 - 166));
    I(A_STRB(5, 11, VD_OSB + 251 - 166));
    CALL("vd_dots");
    /* The VIDC */
    I(A_LDR(5, 4, 44));
    ROMADDR(6, VD_TIMES);
    I(A_ADD_REG_LSL(6, 6, 5, 4));               /* 24 bytes each */
    I(A_ADD_REG_LSL(6, 6, 5, 3));
    I(A_SUB_IMM(5, 5, 5));
    I(A_CMP_IMM(5, 0));
    I(A_MOV_IMM(5, 0));
    I(COND_EQ(A_MOV_IMM(5, 1)));
    SV(5, VD_MONO);
    I(A_MOV_IMM(7, R2_VIDC_BASE));
#define VIDC(reg, rs) do { I(A_MOV_LSL(5, rs, 14)); \
                           I(A_ORR_IMM(5, 5, (uint32_t)(reg) << 24)); \
                           I(A_STR(5, 7, 0)); } while (0)
#define TIME(rd, field) do { \
        I(A_LDRB(rd, 6, offsetof(struct vdu_times, field))); \
        I(A_LDRB(5, 6, offsetof(struct vdu_times, field) + 1)); \
        I(A_ORR_REG_LSL(rd, rd, 5, 8)); } while (0)
    TIME(8, cycle); VIDC(0x80, 8);
    TIME(8, sync); VIDC(0x84, 8);
    TIME(8, border); VIDC(0x88, 8);
    TIME(8, end); VIDC(0x94, 8);
    TIME(8, half); VIDC(0x9C, 8);
    TIME(8, rows); VIDC(0xA0, 8);
    TIME(8, vsync); VIDC(0xA4, 8);
    TIME(8, vborder); VIDC(0xA8, 8);
    TIME(8, vend); VIDC(0xB4, 8);
    TIME(1, vstart);
    SV(1, VD_POINTY);
    VIDC(0xAC, 1);
    I(A_LDR(2, 4, 12));
    I(A_ADD_REG(1, 1, 2));
    VIDC(0xB0, 1);
    /* The display starts 19, 11, 7 or 5 pixels after its register says: 1, 2,
     * 4 or 8 bits. */
    TIME(1, start);
    I(A_SUB_IMM(2, 1, 6));
    SV(2, VD_POINTX);
    I(A_LDR(0, 4, 20));
    V(3, VD_MONO);
    I(A_CMP_IMM(3, 0));
    I(COND_NE(A_MOV_IMM(0, 2)));
    I(A_SUB_IMM(1, 1, 5));
    I(A_CMP_IMM(0, 2));
    I(COND_LE(A_SUB_IMM(1, 1, 2)));
    I(COND_LO(A_SUB_IMM(1, 1, 4)));
    I(A_CMP_IMM(0, 0));
    I(COND_EQ(A_SUB_IMM(1, 1, 8)));
    I(A_LSR_IMM(1, 1, 1));
    VIDC(0x8C, 1);
    I(A_LDR(2, 4, 16));                         /* pairs of pixels in a row */
    I(A_MOV_LSL(2, 2, 2));
    I(A_LSR_REG(2, 2, 0));
    I(A_ADD_REG(1, 1, 2));
    VIDC(0x90, 1);
    TIME(1, rate);
    I(A_ORR_IMM(1, 1, 0xB0));
    I(A_ORR_REG_LSL(1, 1, 0, 2));
    I(A_ORR_IMM(1, 1, 0xE0000000u));
    I(A_STR(1, 7, 0));
    I(A_MOV_IMM(8, 0));
    CALL("vd_show");
    CALL("vd_20");
    CALL("vd_26");
    CALL("kc_mode");
    POP(0x8FF0u);
    /* Shows the screen from r8 bytes after its start.  Uses r0, r6. */
    L("vd_show");                               /* MEMC: addresses / 4 */
    I(A_MOV_IMM(6, 0x3600000));
    I(A_LSR_IMM(0, 8, 2));
    I(A_ADD_REG(6, 6, 0));
    I(A_STR(6, 6, 0));                          /* what comes next, */
    I(A_ADD_IMM(6, 6, 0x20000));
    I(A_STR(6, 6, 0));                          /* the start, */
    I(A_ADD_IMM(6, 6, 0x20000));
    I(A_LDR(0, 10, 48));
    I(A_SUB_IMM(0, 0, 16));
    I(A_LSR_IMM(0, 0, 2));
    I(A_ADD_REG(6, 6, 0));
    I(A_STR(6, 6, 0));                          /* and the last 16 bytes */
    RET();
    /* The usual dotted lines.  Uses r5. */
    L("vd_dots");
    I(A_MOV_IMM(5, 0));
    SV(5, VD_DOT);
    I(A_MOV_IMM(5, 8));
    SV(5, VD_DOTLEN);
    I(A_MOV_IMM(5, 0xAA));
    for (unsigned i = 0; i < 8; i++) I(A_STRB(5, 11, VD_DOTS + i));
    RET();
    /* When the prompt starts: as the screen is, without clearing it.  Uses
     * r0-r3. */
    L("vd_start");
    PUSH(0x4FF0u);
    VD(11);
    I(A_MOV_IMM(10, 0x780));
    I(A_MOV_IMM(0, 0));
    SV(0, VD_NEED);
    static const uint8_t first[][2] = { { 194, 25 }, { 195, 25 }, { 196, 32 }, { 197, 8 },
        { 211, 1 }, { 212, 144 }, { 213, 100 }, { 214, 6 },
        { 220, 27 }, { 238, 48 }, { 254, 1 }, { 245, 1 }, { 246, 10 },
        { 247, 0xAA } };                        /* k_boot sets it to 1 */
    for (unsigned i = 0; i < sizeof first / sizeof first[0]; i++) {
        I(A_MOV_IMM(0, first[i][1]));
        I(A_STRB(0, 11, VD_OSB + first[i][0] - 166u));
    }
    I(A_LDR(4, 10, B_X));
    I(A_LDR(5, 10, B_Y));
    I(A_LDR(0, 10, B_MODE));
    CALL("vd_set");
    I(A_MOV_REG(0, 4));
    I(A_MOV_REG(1, 5));
    CALL("vd_put_cursor");
    POP(0x8FF0u);
    /* When the battery-backed memory has been read: the mode that is configured,
     * or one that the monitor shows.  Uses r0-r3, r12. */
    L("vd_monitor");
    PUSH(0x4000u);
    CALL("kc_first_mode");
    I(A_CMN_IMM(0, 1));
    BEQ("vd_monitor_end");
    I(A_SWI(OS_WriteI + 22));
    SWI_(OS_WriteC);
    ROMADDR(0, R2_BANNER_OFF);
    SWI_(OS_Write0);
    SWI_(OS_NewLine);
    L("vd_monitor_end");
    POP(0x8000u);

    /* ---- pixels ---- */

    /* Action r0 (GCOL) and colour word r1 -> VD_AND, VD_EOR.  Uses r0-r3. */
    L("gp_set");
    I(A_LSR_IMM(2, 0, 4));
    I(A_SUB_IMM(2, 2, 1));
    I(A_CMP_IMM(2, 5));                         /* 16-95: patterns */
    I(COND_CS(A_MOV_IMM(2, 0)));
    I(COND_LO(A_MOV_IMM(3, RMA_BASE)));
    I(COND_LO(A_ADD_IMM(3, 3, ECF_TABLE)));
    I(COND_LO(A_ADD_REG_LSL(2, 3, 2, 5)));
    I(A_AND_IMM(0, 0, 7));
    I(COND_LO(A_ORR_REG(2, 2, 0)));
    SV(2, VD_ECF);
    L("gp_set_action");
    I(A_MOV_IMM(2, 0));
    I(A_MVN(3, 2));                             /* old AND r2 EOR r3 */
    I(A_ADD_REG_LSL(15, 15, 0, 3));
    I(A_MOV_REG(0, 0));
    I(A_MOV_REG(3, 1)); B("gp_set_end");                    /* the colour */
    I(A_MVN(2, 1)); B("gp_set_same");                       /* OR */
    I(A_MOV_REG(2, 1)); B("gp_set_none");                   /* AND */
    I(A_MOV_REG(3, 1)); B("gp_set_all");                    /* EOR */
    I(A_MOV_REG(2, 3)); B("gp_set_end");                    /* invert */
    I(A_MOV_REG(2, 3)); B("gp_set_none");                   /* no change */
    I(A_MVN(2, 1)); B("gp_set_none");                       /* AND NOT */
    I(A_MOV_REG(2, 1)); I(A_MVN(3, 1)); B("gp_set_end");    /* OR NOT */
    L("gp_set_same");
    I(A_MOV_REG(3, 1));
    B("gp_set_end");
    L("gp_set_all");
    I(A_MOV_IMM(2, 0));
    I(A_MVN(2, 2));
    B("gp_set_end");
    L("gp_set_none");
    I(A_MOV_IMM(3, 0));
    L("gp_set_end");
    SV(2, VD_AND);
    SV(3, VD_EOR);
    RET();

    /* Pixel r0, r1 -> r0 = word that holds it, r1 = its shift.  Uses r2. */
    L("gp_address");
    V(2, VD_YMAX);
    I(A_SUB_REG(1, 2, 1));
    V(2, VD_BPR);
    I(A_MUL(3, 1, 2));
    V(1, VD_BPC);
    I(A_LSL_BY(0, 0, 1));                       /* bits from the left */
    I(A_AND_IMM(1, 0, 31));
    I(A_ASR_IMM(0, 0, 5));                      /* it can be left of the screen */
    I(A_ADD_REG_LSL(0, 3, 0, 2));
    SCREEN(3);
    I(A_ADD_REG(0, 0, 3));
    RET();
    /* r0, r1 -> r0 = the pixel, or Z clear and r0 = -1 if it is outside the
     * window.  Uses r1-r3. */
    L("gp_get");
    V(2, VD_WL);
    V(3, VD_WR);
    I(A_CMP_R(0, 2));
    I(COND_GE(A_CMP_R(3, 0)));
    V(2, VD_WB);
    V(3, VD_WT);
    I(COND_GE(A_CMP_R(1, 2)));
    I(COND_GE(A_CMP_R(3, 1)));
    BLT("gp_get_none");
    PUSH(0x4000u);
    CALL("gp_address");
    I(A_LDR(0, 0, 0));
    I(A_LSR_REG(0, 0, 1));
    CALL("gp_mask");
    I(0xE0000001u);                             /* AND r0, r0, r1 */
    I(A_CMP_R(0, 0));
    POP(0x8000u);
    L("gp_get_none");
    I(A_MOV_IMM(0, 0));
    I(A_SUBS_IMM(0, 0, 1));
    RET();
    /* -> r1 = all bits of the pixel at shift 0.  Uses r2. */
    L("gp_mask");
    V(2, VD_BPC);
    I(A_MOV_IMM(1, 1));
    I(A_LSL_BY(2, 1, 2));
    I(A_LSL_BY(1, 1, 2));
    I(A_SUB_IMM(1, 1, 1));
    RET();

    /* Pixel r0, r1.  Keeps all registers but r12. */
    L("gp_point");
    PUSH(0x400Fu);
    I(A_MOV_REG(2, 1));
    I(A_MOV_REG(1, 0));
    CALL("gp_span");
    POP(0x800Fu);
    /* Pixels r0 to r1 in row r2, as gp_set says, inside the window.  Uses
     * r0-r3, r12. */
    L("gp_span");
    I(A_CMP_R(0, 1));
    I(COND_GT(A_MOV_REG(12, 0)));
    I(COND_GT(A_MOV_REG(0, 1)));
    I(COND_GT(A_MOV_REG(1, 12)));
    V(3, VD_WB);
    I(A_CMP_R(2, 3));
    I(COND_LT(A_MOV_REG(15, 14)));
    V(3, VD_WT);
    I(A_CMP_R(2, 3));
    I(COND_GT(A_MOV_REG(15, 14)));
    V(3, VD_WL);
    I(A_CMP_R(0, 3));
    I(COND_LT(A_MOV_REG(0, 3)));
    V(3, VD_WR);
    I(A_CMP_R(1, 3));
    I(COND_GT(A_MOV_REG(1, 3)));
    I(A_CMP_R(0, 1));
    I(COND_GT(A_MOV_REG(15, 14)));
    PUSH(0x47F0u);
    CHANGED(3, "vd_changed");
    I(A_AND_IMM(8, 2, 7));
    V(3, VD_YMAX);
    I(A_SUB_REG(2, 3, 2));
    V(3, VD_BPR);
    I(A_MUL(12, 2, 3));
    SCREEN(3);
    I(A_ADD_REG(12, 12, 3));                    /* the row */
    V(3, VD_BPC);
    I(A_LSL_BY(4, 0, 3));                       /* first bit */
    I(A_ADD_IMM(1, 1, 1));
    I(A_LSL_BY(5, 1, 3));
    I(A_SUB_IMM(5, 5, 1));                      /* last bit */
    I(A_LSR_IMM(6, 4, 5));
    I(A_LSR_IMM(7, 5, 5));
    I(A_SUB_REG(7, 7, 6));                      /* words after the first */
    I(A_ADD_REG_LSL(12, 12, 6, 2));
    I(A_AND_IMM(4, 4, 31));
    I(A_AND_IMM(5, 5, 31));
    I(A_MOV_IMM(0, 0));
    I(A_MVN(0, 0));
    I(A_LSL_BY(4, 0, 4));                       /* mask of the first word */
    I(A_RSB_IMM(5, 5, 31));
    I(A_LSR_REG(5, 0, 5));                      /* and of the last */
    V(1, VD_ECF);
    I(A_CMP_IMM(1, 0));
    BEQ("gp_span_plain");
    I(A_AND_IMM(0, 1, 7));
    I(A_BIC_IMM(1, 1, 7));
    I(A_ADD_REG_LSL(1, 1, 8, 2));
    I(A_LDR(1, 1, 0));
    CALL("gp_set_action");
    L("gp_span_plain");
    V(2, VD_AND);
    V(3, VD_EOR);
    I(A_CMP_IMM(7, 0));
    I(COND_EQ(A_AND_REG(4, 4, 5)));
    CALL("gp_masked");
    I(A_CMP_IMM(7, 0));
    BEQ("gp_span_end");
    I(A_CMP_IMM(2, 0));
    BNE("gp_span_word");
    L("gp_span_store");
    I(A_SUBS_IMM(7, 7, 1));
    I(COND_NE(A_STR_POST(3, 12, 4)));
    BNE("gp_span_store");
    B("gp_span_last");
    L("gp_span_word");
    I(A_SUBS_IMM(7, 7, 1));
    BEQ("gp_span_last");
    I(A_LDR(0, 12, 0));
    I(A_AND_REG(0, 0, 2));
    I(A_EOR_REG(0, 0, 3));
    I(A_STR_POST(0, 12, 4));
    B("gp_span_word");
    L("gp_span_last");
    I(A_MOV_REG(4, 5));
    CALL("gp_masked");
    L("gp_span_end");
    POP(0x87F0u);
    /* The bits r4 of the word at r12, which moves on.  Uses r0, r1, r6. */
    L("gp_masked");
    I(A_LDR(0, 12, 0));
    I(A_BIC_REG(1, 4, 2));                      /* to be cleared */
    I(A_BIC_REG(0, 0, 1));
    I(A_AND_REG(1, 3, 4));
    I(A_EOR_REG(0, 0, 1));
    I(A_STR_POST(0, 12, 4));
    RET();

    /* ---- lines ---- */

    /* From r0, r1 to r2, r3: r4 = what to do with each pixel.  r5 bit 0: not
     * the first one, bit 1: not the last one.  Uses r0-r3, r12. */
    enum { WALK_POINT, WALK_DOT, WALK_EDGE, WALK_ARC };
    L("gp_walk");
    PUSH(0x4FF0u);
    I(A_MOV_REG(12, 4));
    PUSH(0x102Cu);                              /* +0 x1, y1, flags, routine */
    I(A_MOV_REG(4, 0));
    I(A_MOV_REG(5, 1));
    I(A_MOV_IMM(8, 1));
    I(A_SUBS_REG(6, 2, 4));                     /* r6 = |dx|, r8 = its sign */
    I(COND_LT(A_RSB_IMM(6, 6, 0)));
    I(COND_LT(A_SUB_IMM(8, 8, 2)));
    I(A_MOV_IMM(9, 1));
    I(A_SUBS_REG(7, 3, 5));                     /* r7 = -|dy| */
    I(COND_GE(A_RSB_IMM(7, 7, 0)));
    I(COND_LT(A_SUB_IMM(9, 9, 2)));
    I(A_ADD_REG(10, 6, 7));                     /* the error */
    I(A_LDR(0, 13, 8));
    I(A_TST_IMM(0, 1));
    BNE("gp_walk_on");
    L("gp_walk_next");
    I(A_LDR(2, 13, 0));
    I(A_LDR(3, 13, 4));
    I(A_CMP_R(4, 2));
    I(COND_EQ(A_CMP_R(5, 3)));
    BNE("gp_walk_do");
    I(A_LDR(0, 13, 8));
    I(A_TST_IMM(0, 2));
    BNE("gp_walk_end");
    L("gp_walk_do");
    I(A_LDR(2, 13, 12));
    I(A_MOV_REG(0, 4));
    I(A_MOV_REG(1, 5));
    I(A_CMP_IMM(2, WALK_EDGE));
    BLO("gp_walk_plot");
    BEQ("gp_walk_edge");
    CALL("el_point");
    B("gp_walk_on");
    L("gp_walk_plot");
    I(A_CMP_IMM(2, WALK_DOT));
    BEQ("gp_walk_dot");
    CALL("gp_point");
    B("gp_walk_on");
    L("gp_walk_dot");
    CALL("gp_dot");
    B("gp_walk_on");
    L("gp_walk_edge");
    CALL("ed_add");
    L("gp_walk_on");
    I(A_LDR(2, 13, 0));
    I(A_LDR(3, 13, 4));
    I(A_CMP_R(4, 2));
    I(COND_EQ(A_CMP_R(5, 3)));
    BEQ("gp_walk_end");
    I(A_MOV_LSL(0, 10, 1));
    I(A_CMP_R(0, 7));
    I(COND_GE(A_ADD_REG(10, 10, 7)));
    I(COND_GE(A_ADD_REG(4, 4, 8)));
    I(A_CMP_R(0, 6));
    I(COND_LE(A_ADD_REG(10, 10, 6)));
    I(COND_LE(A_ADD_REG(5, 5, 9)));
    B("gp_walk_next");
    L("gp_walk_end");
    I(A_ADD_IMM(13, 13, 16));
    POP(0x8FF0u);
    /* A pixel of a dotted line. */
    L("gp_dot");
    V(2, VD_DOT);
    V(12, VD_DOTLEN);
    I(A_ADD_IMM(3, 2, 1));
    I(A_CMP_R(3, 12));
    I(COND_CS(A_MOV_IMM(3, 0)));
    SV(3, VD_DOT);
    I(A_LSR_IMM(3, 2, 3));
    I(A_ADD_REG(3, 11, 3));
    I(A_LDRB(3, 3, VD_DOTS));
    I(A_AND_IMM(2, 2, 7));
    I(A_LSL_BY(3, 3, 2));
    I(A_TST_IMM(3, 0x80));
    BNE("gp_point");
    RET();
    /* ---- filled shapes ----
     * Their outline is walked and the leftmost and rightmost pixel of each row
     * kept; then the rows are drawn.  This does for any shape without dents. */

    L("ed_clear");
    I(A_ADD_IMM(0, 11, VD_EDGE));
    I(A_MOV_IMM(1, 0x40000000u));
    I(A_MVN(2, 1));
    I(A_MOV_IMM(3, 0x100));
    L("ed_clear_row");
    I(A_STR_POST(1, 0, 4));
    I(A_STR_POST(2, 0, 4));
    I(A_SUBS_IMM(3, 3, 1));
    BNE("ed_clear_row");
    RET();
    /* Pixel r0, r1 is part of the shape.  Uses r2, r3, r12. */
    L("ed_add");
    V(2, VD_EDGEY);
    I(A_SUB_REG(12, 1, 2));
    I(A_CMP_IMM(12, 0x100));
    I(COND_CS(A_MOV_REG(15, 14)));
    I(A_ADD_IMM(2, 11, VD_EDGE));
    I(A_ADD_REG_LSL(2, 2, 12, 3));
    I(A_LDR(3, 2, 0));
    I(A_CMP_R(0, 3));
    I(COND_LT(A_STR(0, 2, 0)));
    I(A_LDR(3, 2, 4));
    I(A_CMP_R(0, 3));
    I(COND_GT(A_STR(0, 2, 4)));
    RET();
    L("ed_fill");
    PUSH(0x4030u);
    I(A_ADD_IMM(4, 11, VD_EDGE));
    I(A_MOV_IMM(5, 0));
    L("ed_fill_row");
    I(A_LDR_POST(0, 4, 4));
    I(A_LDR_POST(1, 4, 4));
    I(A_CMP_IMM(0, 0x40000000u));
    V(2, VD_EDGEY);
    I(A_ADD_REG(2, 2, 5));
    TO(0x1B000000u, "gp_span");                 /* BLNE */
    I(A_ADD_IMM(5, 5, 1));
    I(A_CMP_IMM(5, 0x100));
    BNE("ed_fill_row");
    POP(0x8030u);

    /* ---- circles and ellipses ----
     * At VD_ELL: +0 centre x, y, +8 half width a and half height b, +16 how
     * far the top is to the right of the centre, +20 not 0: filled, +24 left
     * and right end of the row before. */
    L("el_draw");
    PUSH(0x4FF0u);
    I(A_ADD_IMM(10, 11, VD_ELL));
    I(A_LDR(9, 10, 12));
    I(A_CMP_IMM(9, 0));
    I(COND_LT(A_RSB_IMM(9, 9, 0)));
    I(A_LDR(0, 10, 16));
    I(COND_LT(A_RSB_IMM(0, 0, 0)));
    I(A_STR(0, 10, 16));
    I(A_LDR(0, 10, 8));
    I(A_CMP_IMM(0, 0));
    I(COND_LT(A_RSB_IMM(0, 0, 0)));
    I(A_CMP_IMM(0, 0x400));
    I(COND_CS(A_MOV_IMM(0, 0x400)));
    I(A_STR(0, 10, 8));
    I(A_CMP_IMM(9, 0x400));
    I(COND_CS(A_MOV_IMM(9, 0x400)));
    I(A_STR(9, 10, 12));                        /* r9 = b */
    I(A_RSB_IMM(8, 9, 0));                      /* r8 = row, from the centre */
    L("el_row");
    /* Half its width: a * sqrt((b * b + b / 2 - row * row) << 10) / (b << 5),
     * but not more than a.  The b / 2 makes the ends round. */
    I(A_MUL(0, 9, 9));
    I(A_ADD_REG_LSR1(0, 0, 9));
    I(A_MOV_REG(1, 8));
    I(A_MUL(2, 1, 8));
    I(A_SUB_REG(0, 0, 2));
    I(A_MOV_LSL(0, 0, 10));
    CALL("el_root");
    I(A_LDR(1, 10, 8));
    I(A_MUL(2, 0, 1));
    I(A_MOV_LSL(1, 9, 5));
    I(A_ADD_REG_LSR1(0, 2, 1));                 /* round */
    I(A_CMP_IMM(9, 0));
    I(COND_EQ(A_LDR(0, 10, 8)));
    I(COND_EQ(A_MOV_IMM(1, 1)));
    CALL("cm_div");
    I(A_LDR(6, 10, 8));
    I(A_CMP_R(6, 0));
    I(COND_CS(A_MOV_REG(6, 0)));
    /* How far it is moved sideways: shear * row / b. */
    I(A_LDR(0, 10, 16));
    I(A_MUL(7, 0, 8));
    I(A_CMP_IMM(7, 0));
    I(A_MOV_REG(0, 7));
    I(COND_LT(A_RSB_IMM(0, 0, 0)));
    I(A_ADD_REG_LSR1(0, 0, 9));
    I(A_MOV_REG(1, 9));
    I(A_CMP_IMM(1, 0));
    I(COND_EQ(A_MOV_IMM(1, 1)));
    CALL("cm_div");
    I(A_CMP_IMM(7, 0));
    I(COND_LT(A_RSB_IMM(0, 0, 0)));
    I(A_LDR(1, 10, 0));
    I(A_ADD_REG(0, 0, 1));
    I(A_ADD_REG(7, 0, 6));                      /* right end */
    I(A_SUB_REG(6, 0, 6));                      /* left end */
    I(A_LDR(5, 10, 4));
    I(A_ADD_REG(5, 5, 8));                      /* the row on the screen */
    I(A_LDR(0, 10, 20));
    I(A_CMP_IMM(0, 0));
    BEQ("el_outline");
    I(A_MOV_REG(0, 6));
    I(A_MOV_REG(1, 7));
    I(A_MOV_REG(2, 5));
    CALL("el_span");
    B("el_next");
    L("el_outline");
    I(A_CMN_REG(8, 9));
    BEQ("el_first");
    for (unsigned side = 0; side < 2; side++) {
        I(A_LDR(0, 10, 24 + 4 * side));
        I(A_SUB_IMM(1, 5, 1));
        I(A_MOV_REG(2, side ? 7 : 6));
        I(A_MOV_REG(3, 5));
        PUSH(0x0020u);
        V(4, VD_ARC);
        I(A_MOV_IMM(5, 1));
        CALL("gp_walk");
        POP(0x0020u);
    }
    I(A_CMP_R(8, 9));
    BNE("el_next");
    I(A_ADD_IMM(0, 6, 1));                      /* the top row, between them */
    I(A_SUB_IMM(1, 7, 1));
    I(A_CMP_R(0, 1));
    I(A_MOV_REG(2, 5));
    TO(0xDB000000u, "el_span");                 /* BLLE */
    B("el_next");
    L("el_first");
    I(A_MOV_REG(0, 6));
    I(A_MOV_REG(1, 7));
    I(A_MOV_REG(2, 5));
    CALL("el_span");
    L("el_next");
    I(A_STR(6, 10, 24));
    I(A_STR(7, 10, 28));
    I(A_ADD_IMM(8, 8, 1));
    I(A_CMP_R(8, 9));
    BLE("el_row");
    POP(0x8FF0u);
    /* Arcs, segments and sectors are the parts of an ellipse where two sums
     * x * a + y * b + c, x and y counted from the centre, are not negative, or
     * for more than half of it one of them.  At VD_ARC: +0 0 or WALK_ARC, +4 0:
     * both, -1: one, +8 a, b, c, a, b, c.
     *
     * Pixels r0 to r1 of row r2 that are in the part.  Uses r0-r3, r12. */
    L("el_span");
    V(3, VD_ARC);
    I(A_CMP_IMM(3, 0));
    BEQ("gp_span");
    V(3, VD_WB);
    I(A_CMP_R(2, 3));
    I(COND_LT(A_MOV_REG(15, 14)));
    V(3, VD_WT);
    I(A_CMP_R(2, 3));
    I(COND_GT(A_MOV_REG(15, 14)));
    V(3, VD_WL);
    I(A_CMP_R(0, 3));
    I(COND_LT(A_MOV_REG(0, 3)));
    V(3, VD_WR);
    I(A_CMP_R(1, 3));
    I(COND_GT(A_MOV_REG(1, 3)));
    I(A_CMP_R(0, 1));
    I(COND_GT(A_MOV_REG(15, 14)));
    PUSH(0x47F0u);
    I(A_MOV_REG(8, 0));                         /* r8 = x, r9 = the last */
    I(A_MOV_REG(9, 1));
    PUSH(0x0004u);
    I(A_MOV_REG(1, 2));
    CALL("el_sums");                            /* -> r4, r5, r12 */
    V(6, VD_ARC + 8);
    V(7, VD_ARC + 20);
    I(A_CMP_IMM(12, 0));
    I(COND_NE(A_RSB_IMM(6, 6, 0)));
    I(COND_NE(A_RSB_IMM(7, 7, 0)));
    I(A_MOV_IMM(10, 0x40000000u));              /* r10 = start of a run */
    L("el_span_pixel");
    I(A_ORR_REG(3, 4, 5));
    I(A_EOR_REG(3, 3, 12));
    I(A_CMP_IMM(3, 0));
    BMI("el_span_out");
    I(A_CMP_IMM(10, 0x40000000u));
    I(COND_EQ(A_MOV_REG(10, 8)));
    B("el_span_next");
    L("el_span_out");
    I(A_CMP_IMM(10, 0x40000000u));
    TO(0x1B000000u, "el_span_run");             /* BLNE */
    L("el_span_next");
    I(A_ADD_REG(4, 4, 6));
    I(A_ADD_REG(5, 5, 7));
    I(A_ADD_IMM(8, 8, 1));
    I(A_CMP_R(8, 9));
    BLE("el_span_pixel");
    I(A_CMP_IMM(10, 0x40000000u));
    TO(0x1B000000u, "el_span_run");
    I(A_ADD_IMM(13, 13, 4));
    POP(0x87F0u);
    L("el_span_run");                           /* r10 to r8 - 1 */
    PUSH(0x5000u);
    I(A_MOV_REG(0, 10));
    I(A_SUB_IMM(1, 8, 1));
    I(A_LDR(2, 13, 8));
    CALL("gp_span");
    I(A_MOV_IMM(10, 0x40000000u));
    POP(0x9000u);
    /* The two sums for pixel r0, r1 -> r4, r5, and r12 = VD_ARC + 4; if that is
     * not 0 all their bits are changed.  Uses r0-r3. */
    L("el_sums");
    V(2, VD_ELL);
    I(A_SUB_REG(0, 0, 2));
    V(2, VD_ELL + 4);
    I(A_SUB_REG(1, 1, 2));
    V(12, VD_ARC + 4);
    for (unsigned i = 0; i < 2; i++) {
        V(2, VD_ARC + 8 + 12 * i);
        I(A_MUL(3, 2, 0));
        V(2, VD_ARC + 12 + 12 * i);
        I(A_MUL(4 + i, 2, 1));
        I(A_ADD_REG(4 + i, 4 + i, 3));
        V(2, VD_ARC + 16 + 12 * i);
        I(A_ADD_REG(4 + i, 4 + i, 2));
        I(A_EOR_REG(4 + i, 4 + i, 12));
    }
    RET();
    /* Pixel r0, r1 if it is in the part.  Uses r2, r3, r12. */
    L("el_point");
    PUSH(0x4033u);
    CALL("el_sums");
    I(A_ORR_REG(3, 4, 5));
    I(A_EOR_REG(3, 3, 12));
    I(A_CMP_IMM(3, 0));
    POP(0x4033u);
    TO(0x5A000000u, "gp_point");                /* BPL */
    RET();
    /* Square root of r0 -> r0.  Uses r1-r3. */
    L("el_root");
    I(A_MOV_IMM(1, 0));
    I(A_MOV_IMM(2, 0x40000000u));
    L("el_root_bit");
    I(A_ADD_REG(3, 1, 2));
    I(A_CMP_R(0, 3));
    I(COND_CS(A_SUB_REG(0, 0, 3)));
    I(A_LSR_IMM(1, 1, 1));
    I(COND_CS(A_ADD_REG(1, 1, 2)));
    I(A_LSR_IMM(2, 2, 2));
    I(A_CMP_IMM(2, 0));
    BNE("el_root_bit");
    I(A_MOV_REG(0, 1));
    RET();

    /* ---- fills up to a colour ---- */

    /* Z set if pixel r0, r1 is one to be filled: in the window and, if r9 is
     * 0, the same as r8, or not the same if it is 1.  Keeps r0, r1. */
    L("fl_test");
    PUSH(0x4003u);
    CALL("gp_get");
    BNE("fl_test_end");
    I(A_CMP_R(0, 8));
    I(A_MOV_IMM(0, 0));
    I(COND_NE(A_MOV_IMM(0, 1)));
    I(A_CMP_R(0, 9));
    L("fl_test_end");
    POP(0x8003u);
    /* r8 = pixel of colour word r0.  Uses r1, r2. */
    L("fl_pixel");
    PUSH(0x4000u);
    CALL("gp_mask");
    I(A_AND_REG(8, 0, 1));
    POP(0x8000u);
    /* From pixel r0, r1 to the left and right -> r2, r3 = its ends.  r10 bit
     * 0: not to the left.  Uses r12. */
    L("fl_ends");
    PUSH(0x4033u);
    I(A_MOV_REG(5, 0));
    I(A_TST_IMM(10, 1));
    BNE("fl_ends_right");
    L("fl_ends_left");
    I(A_SUB_IMM(0, 0, 1));
    CALL("fl_test");
    BEQ("fl_ends_left");
    I(A_ADD_IMM(5, 0, 1));
    I(A_LDR(0, 13, 0));
    L("fl_ends_right");
    I(A_ADD_IMM(0, 0, 1));
    CALL("fl_test");
    BEQ("fl_ends_right");
    I(A_SUB_IMM(3, 0, 1));
    I(A_MOV_REG(2, 5));
    POP(0x8033u);
    /* Fills round pixel r0, r1.  The points still to be looked at are at
     * VD_EDGE; if there are too many the rest is left out. */
    L("fl_flood");
    PUSH(0x4FF0u);
    I(A_MOV_IMM(10, 0));
    I(A_ADD_IMM(7, 11, VD_EDGE));
    I(A_MOV_REG(6, 7));
    CALL("fl_test");
    BNE("fl_flood_end");
    CALL("fl_push");
    L("fl_flood_next");
    I(A_CMP_R(6, 7));
    BEQ("fl_flood_end");
    I(A_SUB_IMM(6, 6, 4));
    I(A_LDR(0, 6, 0));
    I(A_LSR_IMM(1, 0, 16));
    I(A_BIC_IMM(0, 0, 0xFF000000u));
    I(A_BIC_IMM(0, 0, 0x00FF0000u));
    CALL("fl_test");
    BNE("fl_flood_next");
    CALL("fl_ends");
    I(A_MOV_REG(4, 2));
    I(A_MOV_REG(5, 3));
    PUSH(0x0003u);
    I(A_MOV_REG(2, 1));
    I(A_MOV_REG(0, 4));
    I(A_MOV_REG(1, 5));
    CALL("gp_span");
    POP(0x0003u);
    CALL("fl_test");                            /* it must have changed */
    BEQ("fl_flood_end");
    I(A_ADD_IMM(1, 1, 1));
    CALL("fl_row");
    I(A_SUB_IMM(1, 1, 2));
    CALL("fl_row");
    B("fl_flood_next");
    L("fl_flood_end");
    POP(0x8FF0u);
    /* The starts of the runs to fill from r4 to r5 in row r1.  Keeps r1. */
    L("fl_row");
    PUSH(0x4010u);
    I(A_MOV_REG(0, 4));
    I(A_MOV_IMM(3, 0));                         /* 1: inside a run */
    L("fl_row_pixel");
    I(A_CMP_R(0, 5));
    I(COND_GT(A_LDMIA(13, 0x8010u)));
    PUSH(0x0008u);
    CALL("fl_test");
    POP(0x0008u);
    I(COND_NE(A_MOV_IMM(3, 0)));
    BNE("fl_row_next");
    I(A_CMP_IMM(3, 0));
    I(A_MOV_IMM(3, 1));
    TO(0x0B000000u, "fl_push");                 /* BLEQ */
    L("fl_row_next");
    I(A_ADD_IMM(0, 0, 1));
    B("fl_row_pixel");
    L("fl_push");                               /* uses r2, r12 */
    I(A_ADD_IMM(2, 11, VD_EDGE));
    I(A_ADD_IMM(2, 2, 4 * VD_STACK));
    I(A_CMP_R(6, 2));
    I(COND_LO(A_ORR_REG_LSL(12, 0, 1, 16)));
    I(COND_LO(A_STR_POST(12, 6, 4)));
    RET();

    /* ---- PLOT ---- */

    /* 25: k, x; y; */
    L("vd_25");
    I(A_LDRB(0, 9, 0));
    I(A_LDRB(1, 9, 1));
    I(A_LDRB(2, 9, 2));
    I(A_MOV_LSL(2, 2, 24));
    I(A_ORR_REG_ASR(1, 1, 2, 16));
    I(A_LDRB(2, 9, 3));
    I(A_LDRB(3, 9, 4));
    I(A_MOV_LSL(3, 3, 24));
    I(A_ORR_REG_ASR(2, 2, 3, 16));
    /* PLOT r0, r1, r2.  Uses r0-r3, r12. */
    L("vd_plot");
    PUSH(0x4FF0u);
    I(A_AND_IMM(10, 0, 0xFF));
    I(A_TST_IMM(10, 4));
    BNE("pl_absolute");
    V(3, VD_EX);
    I(A_ADD_REG(1, 1, 3));
    V(3, VD_EY);
    I(A_ADD_REG(2, 2, 3));
    L("pl_absolute");
    SV(1, VD_EX);
    SV(2, VD_EY);
    I(A_ADD_IMM(3, 11, VD_P0));
    I(A_LDM_NOWB(3, 0x00F0u));                  /* the points move up */
    I(A_ADD_IMM(3, 3, 8));
    I(A_STMIA(3, 0x00F0u));
    V(3, VD_ORGX);
    I(A_ADD_REG(4, 1, 3));
    V(3, VD_XEIG);
    I(A_ASR_REG(4, 4, 3));
    V(3, VD_ORGY);
    I(A_ADD_REG(5, 2, 3));
    V(3, VD_YEIG);
    I(A_ASR_REG(5, 5, 3));
    SV(4, VD_P0);
    SV(5, VD_P0 + 4);
    I(A_LSR_IMM(9, 10, 3));
    I(A_CMP_IMM(9, 23));                        /* 184: copies have no colour */
    BEQ("pl_do");
    I(A_AND_IMM(0, 10, 3));
    I(A_CMP_IMM(0, 0));
    BEQ("pl_end");                              /* only move */
    I(A_CMP_IMM(0, 2));
    V(1, VD_GFW);
    I(COND_HI(A_LDR(1, 11, VD_GBW)));
    I(COND_LO(A_LDR(0, 11, VD_GFA)));
    I(COND_EQ(A_MOV_IMM(0, 4)));
    I(COND_HI(A_LDR(0, 11, VD_GBA)));
    CALL("gp_set");
    L("pl_do");
    V(0, VD_P0);
    V(1, VD_P0 + 4);
    V(2, VD_P1);
    V(3, VD_P1 + 4);
    I(A_ADD_REG_LSL(15, 15, 9, 2));
    I(A_MOV_REG(0, 0));
    static const char *const plots[32] = {
        "pl_line", "pl_line", "pl_line", "pl_line", "pl_line", "pl_line", "pl_line",
        "pl_line", "pl_point", "pl_across", "pl_triangle", "pl_across", "pl_rectangle",
        "pl_across", "pl_parallel", "pl_across", "pl_flood", "pl_flood", "pl_circle",
        "pl_circle", "pl_arc", "pl_arc", "pl_arc", "pl_copy", "pl_ellipse", "pl_ellipse",
        "pl_unknown", "pl_unknown", "pl_unknown", "pl_sprite", "pl_unknown", "pl_unknown" };
    for (unsigned i = 0; i < 32; i++) B(plots[i]);
    L("pl_end");
    POP(0x8FF0u);
    L("pl_sprite");
    I(A_MOV_REG(0, 10));
    CALL("kc_plot_sprite");
    B("pl_end");
    L("pl_unknown");
    I(A_MOV_REG(0, 10));
    CALL("kc_unknown_plot");
    B("pl_end");
    L("pl_point");
    CALL("gp_point");
    B("pl_end");
    /* 0-63: 8: without the last pixel, 16: dotted, 32: without the first */
    L("pl_line");
    I(A_MOV_IMM(5, 0));
    I(A_TST_IMM(10, 32));
    I(COND_NE(A_ORR_IMM(5, 5, 1)));
    I(A_TST_IMM(10, 8));
    I(COND_NE(A_ORR_IMM(5, 5, 2)));
    I(A_TST_IMM(10, 16));
    BNE("pl_dotted");
    I(A_CMP_R(1, 3));
    I(COND_EQ(A_CMP_IMM(5, 0)));
    BEQ("pl_level");
    I(A_MOV_IMM(4, WALK_POINT));
    B("pl_walk");
    L("pl_dotted");
    I(A_MOV_IMM(6, 0));
    I(A_TST_IMM(10, 32));                       /* it goes on from the last */
    I(COND_EQ(A_STR(6, 11, VD_DOT)));
    I(A_MOV_IMM(4, WALK_DOT));
    L("pl_walk");                               /* from P1 to P0 */
    I(A_MOV_REG(6, 0));
    I(A_MOV_REG(7, 1));
    I(A_MOV_REG(0, 2));
    I(A_MOV_REG(1, 3));
    I(A_MOV_REG(2, 6));
    I(A_MOV_REG(3, 7));
    CALL("gp_walk");
    B("pl_end");
    L("pl_level");
    I(A_MOV_REG(1, 2));
    I(A_MOV_REG(2, 3));
    CALL("gp_span");
    B("pl_end");
    /* 96: rectangle */
    L("pl_rectangle");
    I(A_MOV_REG(4, 0));
    I(A_MOV_REG(5, 2));
    I(A_CMP_R(1, 3));
    I(A_MOV_REG(6, 1));
    I(A_MOV_REG(7, 3));
    I(COND_GT(A_MOV_REG(6, 3)));
    I(COND_GT(A_MOV_REG(7, 1)));                /* rows r6 to r7 */
    V(0, VD_WB);
    I(A_CMP_R(6, 0));
    I(COND_LT(A_MOV_REG(6, 0)));
    V(0, VD_WT);
    I(A_CMP_R(7, 0));
    I(COND_GT(A_MOV_REG(7, 0)));
    L("pl_rectangle_row");
    I(A_CMP_R(6, 7));
    BGT("pl_end");
    I(A_MOV_REG(0, 4));
    I(A_MOV_REG(1, 5));
    I(A_MOV_REG(2, 6));
    CALL("gp_span");
    I(A_ADD_IMM(6, 6, 1));
    B("pl_rectangle_row");
    /* 80: triangle; 112: parallelogram, whose fourth corner is P0 - P1 + P2 */
    L("pl_triangle");
    I(A_MOV_REG(6, 0));
    I(A_MOV_REG(7, 1));
    B("pl_corners");
    L("pl_parallel");
    V(4, VD_P2);
    V(5, VD_P2 + 4);
    I(A_SUB_REG(6, 0, 2));
    I(A_ADD_REG(6, 6, 4));
    I(A_SUB_REG(7, 1, 3));
    I(A_ADD_REG(7, 7, 5));
    L("pl_corners");                            /* P0, P1, P2, r6 r7 */
    I(A_MOV_REG(8, 7));                         /* rows r8 to r9, */
    I(A_MOV_REG(9, 7));
    static const uint32_t rows[] = { VD_P0 + 4, VD_P1 + 4, VD_P2 + 4 };
    for (unsigned i = 0; i < 3; i++) {
        V(0, rows[i]);
        I(A_CMP_R(0, 8));
        I(COND_LT(A_MOV_REG(8, 0)));
        I(A_CMP_R(0, 9));
        I(COND_GT(A_MOV_REG(9, 0)));
    }
    V(0, VD_WB);                                /* in the window, */
    I(A_CMP_R(8, 0));
    I(COND_LT(A_MOV_REG(8, 0)));
    V(0, VD_WT);
    I(A_CMP_R(9, 0));
    I(COND_GT(A_MOV_REG(9, 0)));
    L("pl_corners_rows");                       /* 256 at a time */
    I(A_CMP_R(8, 9));
    BGT("pl_end");
    SV(8, VD_EDGEY);
    CALL("ed_clear");
    I(A_MOV_IMM(4, WALK_EDGE));
    I(A_MOV_IMM(5, 0));
    static const uint32_t from[] = { VD_P0, VD_P1, VD_P2 };
    for (unsigned i = 0; i < 3; i++) {
        V(0, from[i]);
        V(1, from[i] + 4);
        if (i < 2) {
            V(2, from[i + 1]);
            V(3, from[i + 1] + 4);
        } else {
            I(A_MOV_REG(2, 6));
            I(A_MOV_REG(3, 7));
        }
        CALL("gp_walk");
    }
    I(A_MOV_REG(0, 6));
    I(A_MOV_REG(1, 7));
    V(2, VD_P0);
    V(3, VD_P0 + 4);
    CALL("gp_walk");
    CALL("ed_fill");
    I(A_ADD_IMM(8, 8, 0x100));
    B("pl_corners_rows");
    /* 72: left and right while there is background, 88: right until there is,
     * 104: left and right until there is foreground, 120: right while there
     * is */
    L("pl_across");
    I(A_CMP_IMM(9, 11));
    V(0, VD_GBW);
    I(COND_HI(A_LDR(0, 11, VD_GFW)));
    CALL("fl_pixel");
    I(A_MOV_IMM(10, 0));
    I(A_CMP_IMM(9, 11));
    I(COND_NE(A_CMP_IMM(9, 15)));
    I(COND_EQ(A_MOV_IMM(10, 1)));
    I(A_CMP_IMM(9, 11));
    I(COND_NE(A_CMP_IMM(9, 13)));
    I(A_MOV_IMM(9, 0));
    I(COND_EQ(A_MOV_IMM(9, 1)));
    V(0, VD_P0);
    V(1, VD_P0 + 4);
    CALL("fl_test");
    BNE("pl_end");
    CALL("fl_ends");
    SV(2, VD_P1);                               /* the points are its ends */
    SV(1, VD_P1 + 4);
    SV(3, VD_P0);
    I(A_MOV_REG(0, 2));
    I(A_MOV_REG(2, 1));
    I(A_MOV_REG(1, 3));
    CALL("gp_span");
    CALL("vd_external");
    B("pl_end");
    /* 128: fill the background round it, 136: fill up to foreground */
    L("pl_flood");
    I(A_SUB_IMM(9, 9, 16));
    I(A_CMP_IMM(9, 0));
    V(0, VD_GBW);
    I(COND_NE(A_LDR(0, 11, VD_GFW)));
    CALL("fl_pixel");
    V(0, VD_P0);
    V(1, VD_P0 + 4);
    CALL("fl_flood");
    B("pl_end");
    /* 144, 152: circle round P1 through P0 */
    L("pl_circle");
    I(A_ADD_IMM(4, 11, VD_ELL));
    I(A_STR(2, 4, 0));
    I(A_STR(3, 4, 4));
    I(A_SUB_REG(0, 0, 2));
    I(A_SUB_REG(1, 1, 3));
    V(6, VD_XEIG);
    V(7, VD_YEIG);
    I(A_LSL_BY(0, 0, 6));
    I(A_LSL_BY(1, 1, 7));
    CALL("pl_radius");
    I(A_AND_IMM(1, 9, 1));
    L("pl_ellipse_draw");
    I(A_MOV_IMM(0, 0));                         /* all of it */
    SV(0, VD_ARC);
    L("pl_arc_draw");
    I(A_STR(1, 4, 20));
    CALL("el_draw");
    B("pl_end");
    /* A circle whose edge is r0, r1 OS units from its centre -> r0 = radius,
     * and at r4 as el_draw needs it.  r6, r7 = eigen factors.  Uses r1-r3. */
    L("pl_radius");
    PUSH(0x4000u);
    I(A_MUL(2, 0, 0));
    I(A_MUL(3, 1, 1));
    I(A_ADD_REG(0, 2, 3));
    CALL("el_root");
    I(A_ASR_REG(1, 0, 6));
    I(A_STR(1, 4, 8));
    I(A_ASR_REG(1, 0, 7));
    I(A_STR(1, 4, 12));
    I(A_MOV_IMM(1, 0));
    I(A_STR(1, 4, 16));
    POP(0x8000u);
    /* 160, 168, 176: arc, segment, sector round P2, from P1 anticlockwise to
     * the direction of P0.  In OS units from the centre, S = r2, r3 is P1 and
     * E = r5, r8 is P0; both are halved until they are not large. */
    L("pl_arc");
    I(A_ADD_IMM(4, 11, VD_ELL));
    V(6, VD_P2);
    V(7, VD_P2 + 4);
    I(A_STR(6, 4, 0));
    I(A_STR(7, 4, 4));
    I(A_SUB_REG(5, 0, 6));
    I(A_SUB_REG(8, 1, 7));
    I(A_SUB_REG(0, 2, 6));
    I(A_SUB_REG(1, 3, 7));
    V(6, VD_XEIG);
    V(7, VD_YEIG);
    I(A_LSL_BY(5, 5, 6));
    I(A_LSL_BY(8, 8, 7));
    I(A_LSL_BY(0, 0, 6));
    I(A_LSL_BY(1, 1, 7));
    PUSH(0x0003u);
    CALL("pl_radius");
    POP(0x000Cu);
    static const uint8_t ends[2][2] = { { 2, 3 }, { 5, 8 } };
    static const char *const again[2] = { "pl_arc_start", "pl_arc_end" };
    static const char *const small[2] = { "pl_arc_start_small", "pl_arc_end_small" };
    for (unsigned i = 0; i < 2; i++) {
        unsigned x = ends[i][0], y = ends[i][1];
        L(again[i]);
        I(A_ADD_IMM(0, x, 0x2000));
        I(A_ADD_IMM(1, y, 0x2000));
        I(A_CMP_IMM(0, 0x4000));
        I(COND_LO(A_CMP_IMM(1, 0x4000)));
        BLO(small[i]);
        I(A_ASR_IMM(x, x, 1));
        I(A_ASR_IMM(y, y, 1));
        B(again[i]);
        L(small[i]);
    }
    I(A_CMP_IMM(9, 21));
    BEQ("pl_segment");
    /* Left of S: S.x * y - S.y * x, and right of E: E.y * x - E.x * y */
    I(A_MUL(0, 2, 8));                          /* less than half a circle? */
    I(A_MUL(1, 3, 5));
    I(A_CMP_R(0, 1));
    I(A_MOV_IMM(0, 0));
    I(COND_LE(A_SUB_IMM(0, 0, 1)));
    SV(0, VD_ARC + 4);
    I(A_RSB_IMM(0, 3, 0));
    I(A_MOV_REG(1, 2));
    I(A_MOV_REG(2, 8));
    I(A_RSB_IMM(3, 5, 0));
    I(A_MOV_IMM(5, 0));
    B("pl_arc_sums");
    /* Right of the line D from S to E, once E is on the circle:
     * D.y * (x - S.x) - D.x * (y - S.y).  D is in quarters of OS units, as S
     * and E may be close. */
    L("pl_segment");
    PUSH(0x000Cu);
    I(A_MUL(0, 2, 2));
    I(A_MUL(1, 3, 3));
    I(A_ADD_REG(0, 0, 1));
    I(A_MOV_LSL(0, 0, 4));
    CALL("el_root");
    I(A_MOV_LSL(10, 0, 2));                     /* 16 * radius */
    I(A_MUL(0, 5, 5));
    I(A_MUL(1, 8, 8));
    I(A_ADD_REG(0, 0, 1));
    I(A_MOV_LSL(0, 0, 4));
    CALL("el_root");
    I(A_CMP_IMM(0, 0));
    I(COND_EQ(A_MOV_IMM(0, 1)));
    PUSH(0x0001u);                              /* 4 * the length of E */
    for (unsigned i = 0; i < 2; i++) {
        unsigned r = ends[1][i];
        I(A_MUL(0, r, 10));
        I(A_CMP_IMM(0, 0));
        I(COND_LT(A_RSB_IMM(0, 0, 0)));
        I(A_LDR(1, 13, 0));
        I(A_ADD_REG_LSR1(0, 0, 1));
        CALL("cm_div");
        I(A_CMP_IMM(r, 0));
        I(COND_LT(A_RSB_IMM(0, 0, 0)));
        I(A_MOV_REG(r, 0));
    }
    POP(0x000Du);
    I(0xE0400000u | 8u << 16 | 3u | 2u << 7);   /* D.y = r8 - r3 * 4 */
    I(0xE0600000u | 5u << 16 | 1u << 12 | 2u | 2u << 7);        /* -D.x */
    I(A_MUL(5, 0, 2));
    I(A_MUL(8, 1, 3));
    I(A_ADD_REG(5, 5, 8));
    I(A_RSB_IMM(5, 5, 0));
    I(A_MOV_IMM(2, 0));
    SV(2, VD_ARC + 4);
    I(A_MOV_REG(2, 0));
    I(A_MOV_REG(3, 1));
    /* r0 * x + r1 * y + r5 and r2 * x + r3 * y + r5, in OS units -> VD_ARC, in
     * pixels.  Those that touch the lines count. */
    L("pl_arc_sums");
    for (unsigned i = 0; i < 2; i++) {
        unsigned a = 2 * i, b = 2 * i + 1;
        I(A_LSL_BY(a, a, 6));
        I(A_LSL_BY(b, b, 7));
        SV(a, VD_ARC + 8 + 12 * i);
        SV(b, VD_ARC + 12 + 12 * i);
        I(A_CMP_IMM(a, 0));
        I(COND_LT(A_RSB_IMM(a, a, 0)));
        I(A_CMP_IMM(b, 0));
        I(COND_LT(A_RSB_IMM(b, b, 0)));
        I(A_ADD_REG(a, a, b));
        I(A_ADD_REG_LSR1(a, 5, a));
        SV(a, VD_ARC + 16 + 12 * i);
    }
    I(A_MOV_IMM(0, WALK_ARC));
    SV(0, VD_ARC);
    I(A_SUB_IMM(1, 9, 20));
    B("pl_arc_draw");
    /* 192, 200: ellipse round P2, as wide as P1, its top as far to the side
     * and as high as P0 */
    L("pl_ellipse");
    I(A_ADD_IMM(4, 11, VD_ELL));
    V(5, VD_P2);
    V(6, VD_P2 + 4);
    I(A_STR(5, 4, 0));
    I(A_STR(6, 4, 4));
    I(A_SUB_REG(2, 2, 5));
    I(A_STR(2, 4, 8));
    I(A_SUB_REG(1, 1, 6));
    I(A_STR(1, 4, 12));
    I(A_SUB_REG(0, 0, 5));
    I(A_STR(0, 4, 16));
    I(A_AND_IMM(1, 9, 1));
    B("pl_ellipse_draw");
    /* 184: the rectangle from P2 to P1 goes to P0, its bottom left corner.
     * k AND 3 = 1: move it, the old place gets the background; 2, 3: copy. */
    L("pl_copy");
    I(A_ANDS_IMM(8, 10, 3));
    BEQ("pl_end");
    V(4, VD_P2);
    V(5, VD_P2 + 4);
    I(A_CMP_R(2, 4));                           /* r2 r3 = its bottom left, */
    I(A_MOV_REG(6, 2));
    I(COND_GT(A_MOV_REG(2, 4)));
    I(COND_LE(A_MOV_REG(6, 4)));
    I(A_CMP_R(3, 5));                           /* r6 r7 = its top right */
    I(A_MOV_REG(7, 3));
    I(COND_GT(A_MOV_REG(3, 5)));
    I(COND_LE(A_MOV_REG(7, 5)));
    I(A_MOV_REG(4, 2));
    I(A_MOV_REG(5, 3));
    V(12, VD_WL);                               /* only what can be seen */
    I(A_CMP_R(4, 12));
    I(COND_LT(A_MOV_REG(4, 12)));
    V(12, VD_WR);
    I(A_CMP_R(6, 12));
    I(COND_GT(A_MOV_REG(6, 12)));
    V(12, VD_WB);
    I(A_CMP_R(5, 12));
    I(COND_LT(A_MOV_REG(5, 12)));
    V(12, VD_WT);
    I(A_CMP_R(7, 12));
    I(COND_GT(A_MOV_REG(7, 12)));
    I(A_SUB_REG(9, 4, 2));                      /* and its place there */
    I(A_ADD_REG(9, 9, 0));
    I(A_SUB_REG(10, 5, 3));
    I(A_ADD_REG(10, 10, 1));
    I(A_SUBS_REG(6, 6, 4));
    BLT("pl_end");
    I(A_ADD_IMM(6, 6, 1));                      /* width */
    I(A_SUBS_REG(7, 7, 5));                     /* rows after the first */
    BLT("pl_end");
    /* Rows go from r5 to r10, up or down so that none is lost. */
    I(A_MOV_IMM(3, 1));
    I(A_CMP_R(10, 5));
    I(COND_GT(A_ADD_REG(5, 5, 7)));
    I(COND_GT(A_ADD_REG(10, 10, 7)));
    I(COND_GT(A_SUB_IMM(3, 3, 2)));
    PUSH(0x0008u);
    L("pl_copy_row");
    I(A_MOV_REG(0, 4));
    I(A_MOV_REG(1, 5));
    CALL("gp_address");
    PUSH(0x0042u);                              /* shift, width */
    I(A_MOV_IMM(2, ROW_BUF));
    V(3, VD_BPC);
    I(A_LSL_BY(3, 6, 3));
    I(A_ADD_REG(3, 3, 1));                      /* bits */
    L("pl_copy_word");
    I(A_LDR_POST(1, 0, 4));
    I(A_STR_POST(1, 2, 4));
    I(A_SUBS_IMM(3, 3, 32));
    BGT("pl_copy_word");
    I(A_CMP_IMM(8, 1));
    BNE("pl_copy_kept");
    I(A_MOV_IMM(0, 0));
    V(1, VD_GBW);
    CALL("gp_set");
    I(A_MOV_REG(0, 4));
    I(A_ADD_REG(1, 4, 6));
    I(A_SUB_IMM(1, 1, 1));
    I(A_MOV_REG(2, 5));
    CALL("gp_span");
    L("pl_copy_kept");
    POP(0x0042u);
    I(A_MOV_IMM(0, ROW_BUF));
    I(A_MOV_REG(2, 9));
    I(A_MOV_REG(3, 10));
    PUSH(0x0100u);
    I(A_MOV_IMM(8, 0));
    CALL("gp_blit");
    POP(0x0100u);
    I(A_LDR(3, 13, 0));
    I(A_ADD_REG(5, 5, 3));
    I(A_ADD_REG(10, 10, 3));
    I(A_SUBS_IMM(7, 7, 1));
    BGE("pl_copy_row");
    POP(0x0008u);
    B("pl_end");

    /* r6 pixels at bit r1 of the words at r0 -> the row r3 from r2 on, inside
     * the window.  r8 is 0, or words of the same layout where the bits of the
     * pixels to be drawn are set.  Uses r0-r3, r12. */
    L("gp_blit");
    PUSH(0x4FF0u);
    V(4, VD_WB);
    I(A_CMP_R(3, 4));
    BLT("gp_blit_end");
    V(4, VD_WT);
    I(A_CMP_R(3, 4));
    BGT("gp_blit_end");
    V(5, VD_BPC);
    V(4, VD_WL);
    I(A_SUBS_REG(4, 4, 2));                     /* pixels cut off the left */
    I(COND_GT(A_ADD_REG(2, 2, 4)));
    I(COND_GT(A_SUB_REG(6, 6, 4)));
    I(COND_GT(A_ADD_REG_LSLR(1, 1, 4, 5)));
    V(4, VD_WR);
    I(A_SUB_REG(4, 4, 2));
    I(A_ADD_IMM(4, 4, 1));
    I(A_CMP_R(6, 4));
    I(COND_GT(A_MOV_REG(6, 4)));
    I(A_CMP_IMM(6, 0));
    BLE("gp_blit_end");
    CHANGED(4, "vd_changed_row");
    I(A_LSL_BY(6, 6, 5));                       /* bits to go */
    I(A_MOV_REG(4, 0));                         /* r4 = words, r9 = next bit */
    I(A_MOV_REG(9, 1));
    I(A_MOV_REG(0, 2));
    I(A_MOV_REG(1, 3));
    CALL("gp_address");
    I(A_MOV_REG(7, 0));                         /* r7 = the word on the screen */
    I(A_MOV_REG(5, 1));                         /* r5 = its first bit */
    L("gp_blit_word");
    I(A_RSB_IMM(10, 5, 32));                    /* bits in this one */
    I(A_CMP_R(10, 6));
    I(COND_GT(A_MOV_REG(10, 6)));
    I(A_MOV_IMM(3, 0));                         /* r3 = mask of them */
    I(A_MVN(3, 3));
    I(A_RSB_IMM(12, 10, 32));
    I(A_LSR_REG(3, 3, 12));
    I(A_MOV_REG(0, 4));
    CALL("gp_fetch");
    I(A_MOV_REG(2, 0));
    I(A_CMP_IMM(8, 0));
    BEQ("gp_blit_all");
    I(A_MOV_REG(0, 8));
    CALL("gp_fetch");
    I(A_AND_REG(3, 3, 0));
    L("gp_blit_all");
    I(A_AND_REG(2, 2, 3));
    I(A_LSL_BY(2, 2, 5));
    I(A_LSL_BY(3, 3, 5));
    I(A_LDR(0, 7, 0));
    V(1, VD_ACTION);
    I(A_CMP_IMM(1, 0));
    TO(0x1B000000u, "gp_blit_action");          /* BLNE */
    I(A_BIC_REG(0, 0, 3));
    I(A_ORR_REG(0, 0, 2));
    I(A_STR_POST(0, 7, 4));
    I(A_MOV_IMM(5, 0));
    I(A_ADD_REG(9, 9, 10));
    I(A_SUBS_REG(6, 6, 10));
    BGT("gp_blit_word");
    L("gp_blit_end");
    POP(0x8FF0u);
    /* Pixels r2, those there r0, action r1, 1-7 -> r2, only bits r3.  Uses r1,
     * r12. */
    L("gp_blit_action");
    I(A_MOV_REG(12, 2));
    I(A_CMP_IMM(1, 1));
    I(COND_EQ(A_ORR_REG(2, 0, 12)));
    I(A_CMP_IMM(1, 2));
    I(COND_EQ(A_AND_REG(2, 0, 12)));
    I(A_CMP_IMM(1, 3));
    I(COND_EQ(A_EOR_REG(2, 0, 12)));
    I(A_CMP_IMM(1, 4));
    I(COND_EQ(A_MVN(2, 0)));
    I(A_CMP_IMM(1, 5));
    I(COND_EQ(A_MOV_REG(2, 0)));
    I(A_CMP_IMM(1, 6));
    I(COND_EQ(A_BIC_REG(2, 0, 12)));
    I(COND_HI(A_MVN(12, 12)));
    I(COND_HI(A_ORR_REG(2, 0, 12)));
    I(A_AND_REG(2, 2, 3));
    RET();
    /* The 32 bits from bit r9 of the words at r0 -> r0.  Uses r1, r12. */
    L("gp_fetch");
    I(A_LSR_IMM(1, 9, 5));
    I(A_ADD_REG_LSL(1, 0, 1, 2));
    I(A_AND_IMM(12, 9, 31));
    I(A_LDR(0, 1, 0));
    I(A_CMP_IMM(12, 0));
    I(COND_EQ(A_MOV_REG(15, 14)));
    I(A_LDR(1, 1, 4));
    I(A_LSR_REG(0, 0, 12));
    I(A_RSB_IMM(12, 12, 32));
    I(A_ORR_REG_LSLR(0, 0, 1, 12));
    RET();

    /* 16: clear the graphics window; and one character at the cursor */
    L("vd_16");
    PUSH(0x4FF0u);
    V(0, VD_GBA);
    V(1, VD_GBW);
    CALL("gp_set");
    V(4, VD_WL);
    V(5, VD_WR);
    V(6, VD_WB);
    V(7, VD_WT);
    B("vd_wipe_rows");
    L("vd_wipe");
    PUSH(0x4FF0u);
    I(A_MOV_IMM(0, 0));
    V(1, VD_GBW);
    CALL("gp_set");
    V(4, VD_P0);
    I(A_ADD_IMM(5, 4, 7));
    V(7, VD_P0 + 4);
    I(A_SUB_IMM(6, 7, 7));
    L("vd_wipe_rows");
    I(A_MOV_REG(0, 4));
    I(A_MOV_REG(1, 5));
    I(A_MOV_REG(2, 6));
    CALL("gp_span");
    I(A_ADD_IMM(6, 6, 1));
    I(A_CMP_R(6, 7));
    BLE("vd_wipe_rows");
    POP(0x8FF0u);
    /* Character r0 with its top left corner at the graphics cursor. */
    L("vd_draw_graphic");
    PUSH(0x4FF0u);
    I(A_MOV_IMM(4, 0x7400));
    I(A_SUB_IMM(0, 0, 32));
    I(A_ADD_REG_LSL(4, 4, 0, 3));
    V(0, VD_GFA);
    V(1, VD_GFW);
    CALL("gp_set");
    V(5, VD_P0);
    V(6, VD_P0 + 4);
    I(A_MOV_IMM(7, 8));
    L("vd_draw_graphic_row");
    I(A_LDRB_POST(8, 4, 1));
    I(A_MOV_REG(0, 5));
    I(A_MOV_REG(1, 6));
    L("vd_draw_graphic_pixel");
    I(A_TST_IMM(8, 0x80));
    TO(0x1B000000u, "gp_point");
    I(A_ADD_IMM(0, 0, 1));
    I(A_MOV_LSL(8, 8, 1));
    I(A_ANDS_IMM(8, 8, 0xFF));
    BNE("vd_draw_graphic_pixel");
    I(A_SUB_IMM(6, 6, 1));
    I(A_SUBS_IMM(7, 7, 1));
    BNE("vd_draw_graphic_row");
    POP(0x8FF0u);

    /* Two bytes at r9, which moves on, with a sign -> r0.  Uses r1. */
    L("vd_word");
    I(A_LDRB_POST(0, 9, 1));
    I(A_LDRB_POST(1, 9, 1));
    I(A_MOV_LSL(1, 1, 24));
    I(A_ORR_REG_ASR(0, 0, 1, 16));
    RET();
    /* 24: graphics window: left; bottom; right; top; */
    L("vd_24");
    PUSH(0x41F0u);
    for (unsigned i = 0; i < 4; i++) {
        CALL("vd_word");
        V(1, i & 1 ? VD_ORGY : VD_ORGX);
        I(A_ADD_REG(0, 0, 1));
        V(1, i & 1 ? VD_YEIG : VD_XEIG);
        I(A_ASR_REG(4 + i, 0, 1));
    }
    I(A_CMP_IMM(4, 0));
    I(COND_GE(A_CMP_IMM(5, 0)));
    I(COND_GE(A_CMP_R(6, 4)));
    I(COND_GE(A_CMP_R(7, 5)));
    V(0, VD_XMAX);
    I(COND_GE(A_CMP_R(0, 6)));
    V(0, VD_YMAX);
    I(COND_GE(A_CMP_R(0, 7)));
    BLT("vd_24_end");
    I(A_ADD_IMM(0, 11, VD_WL));
    I(A_STMIA(0, 0x00F0u));
    L("vd_24_end");
    POP(0x81F0u);
    /* 29: graphics origin: x; y; */
    L("vd_29");
    PUSH(0x4000u);
    CALL("vd_word");
    SV(0, VD_ORGX);
    CALL("vd_word");
    SV(0, VD_ORGY);
    CALL("vd_external");
    POP(0x8000u);

    /* ---- SWIs ---- */

    /* OS_Plot: r0 = code, r1, r2 = point. */
    L("vd_swi_plot");
    CALL("kc_plot");
    I(A_CMP_IMM(0, 0));
    BNE("oc_ret");
    I(A_ADD_IMM(12, 13, F_R0));
    I(A_LDM_NOWB(12, 0x0007u));
    VD(11);
    HIDE_CURSOR(12);
    CALL("vd_plot");
    B("oc_ret");
    /* OS_ReadPoint: r0, r1 -> r2 = colour, r3 = tint, r4 = 0; or r4 = -1 if it
     * is outside the window. */
    L("vd_swi_read");
    VD(11);
    HIDE_CURSOR(12);
    V(2, VD_ORGX);
    I(A_ADD_REG(0, 0, 2));
    V(2, VD_XEIG);
    I(A_ASR_REG(0, 0, 2));
    V(2, VD_ORGY);
    I(A_ADD_REG(1, 1, 2));
    V(2, VD_YEIG);
    I(A_ASR_REG(1, 1, 2));
    CALL("gp_get");
    I(COND_NE(A_STR(0, 13, F_R2)));
    I(COND_NE(A_STR(0, 13, F_R3)));
    I(COND_NE(A_STR(0, 13, F_R4)));
    BNE("oc_ret");
    I(A_MOV_IMM(1, 0));
    I(A_STR(1, 13, F_R4));
    V(2, VD_BPP);
    I(A_CMP_IMM(2, 3));
    BNE("vd_read_few");
    CALL("vd_split");
    B("vd_read_end");
    L("vd_read_few");
    I(A_CMP_IMM(2, 1));
    I(COND_LO(A_AND_IMM(0, 0, 1)));
    I(COND_EQ(A_AND_IMM(0, 0, 3)));
    I(COND_HI(A_AND_IMM(0, 0, 15)));
    L("vd_read_end");
    I(A_STR(0, 13, F_R2));
    I(A_STR(1, 13, F_R3));
    B("oc_ret");
    /* OS_ReadVduVariables: r0 -> numbers, up to -1, r1 -> their values. */
    L("vd_vars");
    VD(11);
    I(A_MOV_IMM(10, 0x780));
    I(A_MOV_REG(8, 0));
    I(A_MOV_REG(9, 1));
    ROMADDR(7, VD_VARS);
    L("vd_vars_next");
    I(A_LDR_POST(1, 8, 4));
    I(A_CMN_IMM(1, 1));
    BEQ("oc_ret");
    I(A_MOV_IMM(2, 0));
    I(A_CMP_IMM(1, 0x100));
    I(COND_EQ(A_LDR(2, 10, B_COLS)));
    BEQ("vd_vars_got");
    I(A_SUB_IMM(3, 1, 0x100));
    I(A_CMP_IMM(3, 1));
    I(COND_EQ(A_LDR(2, 10, B_ROWS)));
    BEQ("vd_vars_got");
    I(A_CMP_IMM(1, 13));
    BHS("vd_vars_table");
    I(A_LDR(0, 10, B_MODE));
    SWI_(OS_ReadModeVariable);
    B("vd_vars_got");
    L("vd_vars_table");
    I(A_SUB_IMM(1, 1, 128));
    I(A_CMP_IMM(1, 43));
    BHS("vd_vars_got");
    I(A_LDRB_REG(3, 7, 1));
    I(A_CMP_IMM(3, IS_SCREEN));
    BLO("vd_vars_simple");
    VIDEO_LIMIT(2);
    I(A_CMP_IMM(3, IS_SCREEN));
    BHI("vd_vars_got");
    I(A_RSB_IMM(3, 2, 0x2000000));              /* where it is for programs */
    I(A_LDR(2, 10, B_SCREEN));
    I(A_SUB_IMM(2, 2, 0x2000000));
    I(A_ADD_REG(2, 2, 3));
    B("vd_vars_got");
    L("vd_vars_simple");
    I(A_ANDS_IMM(2, 3, 0x80));
    I(COND_NE(A_AND_IMM(2, 3, 0x7F)));
    BNE("vd_vars_got");
    I(A_TST_IMM(3, 0x40));
    I(A_AND_IMM(3, 3, 0x3F));
    I(COND_NE(A_LDR_INDEX(2, 10, 3)));
    I(COND_EQ(A_LDR_INDEX(2, 11, 3)));
    L("vd_vars_got");
    I(A_STR_POST(2, 9, 4));
    B("vd_vars_next");

    *cp = c;
    *pcp = pc;
}
#endif
