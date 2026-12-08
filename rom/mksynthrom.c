/*
 * mksynthrom.c - generate the synthetic (clean-room) RISC OS 2.00-compatible
 * boot ROM image for synthrom200.
 *
 * The image is a 512 KB (0x80000 byte) file built by build_rom200_boot():
 * hand-encoded ARM vectors, MEMC CAM program, VIDC/IOC setup, a boot banner
 * emitted through SWI 0 and a stable SVC-mode idle loop, written from public
 * documentation only (see NOTICE).  Ported from SOPHIE
 * (emu/tools/mksynthrom.c, branch vibe/sophie-emulator-wp1-wp3-010867).
 *
 * Usage:  rom/mksynthrom [path]   (default roms/synthrom200)
 * Licence: Apache-2.0 (see LICENSE).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

/* ---------- tiny hand-encoder (mirrors machine_test.c) ---------- */

static void enc_fail(const char *what, uint64_t a, uint64_t b)
{
    fprintf(stderr, "mksynthrom: %s out of range (0x%llx, 0x%llx)\n",
            what, (unsigned long long)a, (unsigned long long)b);
    exit(1);
}

static uint32_t enc_off12(uint32_t off, const char *op)
{
    if (off > 0xFFFu)
        enc_fail(op, off, 0xFFFu);
    return off & 0xFFFu;
}

static uint32_t enc_branch(uint32_t cond, uint32_t pc, uint32_t target)
{
    /* ARM branches are 26-bit PC-relative and wrap modulo 64 MiB, so a
     * target in the upper half of the space produces a "negative-looking"
     * 24-bit field that is still correct.  Check alignment and the 26-bit
     * address space, not the signed field range. */
    if (pc >= 0x04000000u || target >= 0x04000000u)
        enc_fail("branch address space", pc, target);
    int64_t d = (int64_t)target - (int64_t)(pc + 8);
    if ((d & 3) != 0)
        enc_fail("branch alignment", (uint64_t)d, pc);
    return cond | (((uint32_t)(d >> 2)) & 0xFFFFFFu);
}

static uint32_t A_IMM12(uint32_t v)
{
    for (int r = 0; r < 16; r++) {
        uint32_t rot = (uint32_t)r * 2;
        uint32_t imm8 = rot ? ((v << rot) | (v >> (32 - rot))) : v;
        imm8 &= 0xFFu;
        uint32_t check = rot ? ((imm8 >> rot) | (imm8 << (32 - rot))) : imm8;
        if (check == v)
            return ((uint32_t)r << 8) | imm8;
    }
    fprintf(stderr, "A_IMM12: 0x%08x not encodable\n", v);
    exit(1);
}

static uint32_t A_MOV_IMM(int rd, uint32_t imm)  { return 0xE3A00000u | ((uint32_t)rd << 12) | A_IMM12(imm); }
static uint32_t A_MOV_LSL(int rd, int rm, int n)  { return 0xE1A00000u | ((uint32_t)rd << 12) | ((uint32_t)(n & 31) << 7) | (uint32_t)rm; }
static uint32_t A_ORR_IMM(int rd, int rn, uint32_t imm) { return 0xE3800000u | ((uint32_t)rn << 16) | ((uint32_t)rd << 12) | A_IMM12(imm); }
static uint32_t A_AND_IMM(int rd, int rn, uint32_t imm) { return 0xE2000000u | ((uint32_t)rn << 16) | ((uint32_t)rd << 12) | A_IMM12(imm); }
static uint32_t A_ORR_REG(int rd, int rn, int rm) { return 0xE1800000u | ((uint32_t)rn << 16) | ((uint32_t)rd << 12) | (uint32_t)rm; }
static uint32_t A_EOR_IMM(int rd, int rn, uint32_t imm) { return 0xE2200000u | ((uint32_t)rn << 16) | ((uint32_t)rd << 12) | A_IMM12(imm); }
static uint32_t A_MOV_LSL_REG(int rd, int rm, int rs) { return 0xE1A00000u | ((uint32_t)rd << 12) | ((uint32_t)rs << 8) | 0x10u | (uint32_t)rm; }
static uint32_t A_BIC_REG(int rd, int rn, int rm) { return 0xE1C00000u | ((uint32_t)rn << 16) | ((uint32_t)rd << 12) | (uint32_t)rm; }
static uint32_t A_EOR_REG(int rd, int rn, int rm) { return 0xE0200000u | ((uint32_t)rn << 16) | ((uint32_t)rd << 12) | (uint32_t)rm; }
static uint32_t A_ADD_IMM(int rd, int rn, uint32_t imm) { return 0xE2800000u | ((uint32_t)rn << 16) | ((uint32_t)rd << 12) | A_IMM12(imm); }
static uint32_t A_CMP_R(int rn, int rm)           { return 0xE1500000u | ((uint32_t)rn << 16) | (uint32_t)rm; }
static uint32_t A_B(uint32_t pc, uint32_t target) { return enc_branch(0xEA000000u, pc, target); }
static uint32_t A_BNE(uint32_t pc, uint32_t target) { return enc_branch(0x1A000000u, pc, target); }
static uint32_t A_BGE(uint32_t pc, uint32_t target) { return enc_branch(0xAA000000u, pc, target); }
static uint32_t A_BLE(uint32_t pc, uint32_t target) { return enc_branch(0xDA000000u, pc, target); }
static uint32_t A_BLT(uint32_t pc, uint32_t target) { return enc_branch(0xBA000000u, pc, target); }
static uint32_t A_BGT(uint32_t pc, uint32_t target) { return enc_branch(0xCA000000u, pc, target); }
static uint32_t A_BEQ(uint32_t pc, uint32_t target) { return enc_branch(0x0A000000u, pc, target); }
static uint32_t A_STR(int rd, int rn, uint32_t off)  { return 0xE5800000u | ((uint32_t)rn << 16) | ((uint32_t)rd << 12) | enc_off12(off, "STR"); }
static uint32_t A_LDR(int rd, int rn, uint32_t off)  { return 0xE5900000u | ((uint32_t)rn << 16) | ((uint32_t)rd << 12) | enc_off12(off, "LDR"); }
static uint32_t A_STRB(int rd, int rn, uint32_t off) { return 0xE5C00000u | ((uint32_t)rn << 16) | ((uint32_t)rd << 12) | enc_off12(off, "STRB"); }
static uint32_t A_LDRB(int rd, int rn, uint32_t off) { return 0xE5D00000u | ((uint32_t)rn << 16) | ((uint32_t)rd << 12) | enc_off12(off, "LDRB"); }
static uint32_t A_LDRB_REG(int rd, int rn, int rm) { return 0xE7D00000u | ((uint32_t)rn << 16) | ((uint32_t)rd << 12) | (uint32_t)rm; }
static uint32_t A_LDR_REG(int rd, int rn, int rm)  { return 0xE7900000u | ((uint32_t)rn << 16) | ((uint32_t)rd << 12) | (uint32_t)rm; }
static uint32_t A_STRB_REG(int rd, int rn, int rm) { return 0xE7C00000u | ((uint32_t)rn << 16) | ((uint32_t)rd << 12) | (uint32_t)rm; }
static uint32_t A_TST_IMM(int rn, uint32_t imm)    { return 0xE3100000u | ((uint32_t)rn << 16) | A_IMM12(imm); }
static uint32_t A_TST_REG(int rn, int rm)          { return 0xE1100000u | ((uint32_t)rn << 16) | (uint32_t)rm; }
/* Load/store multiple with writeback (the base register advances). */
static uint32_t A_LDMIA(int rn, uint32_t list) { return 0xE8B00000u | ((uint32_t)rn << 16) | (list & 0xFFFFu); }
static uint32_t A_LDM_NOWB(int rn, uint32_t list) { return 0xE8900000u | ((uint32_t)rn << 16) | (list & 0xFFFFu); }
static uint32_t A_STMIA(int rn, uint32_t list) { return 0xE8A00000u | ((uint32_t)rn << 16) | (list & 0xFFFFu); }
static uint32_t A_STMDB(int rn, uint32_t list) { return 0xE9200000u | ((uint32_t)rn << 16) | (list & 0xFFFFu); }

/* Additional encoders used by the ROM200 clean-room boot. */
static uint32_t A_CMN_IMM(int rn, uint32_t imm)     { return 0xE3700000u | ((uint32_t)rn << 16) | A_IMM12(imm); }
static uint32_t A_LSR_IMM(int rd, int rm, int n)    { return 0xE1A00020u | ((uint32_t)rd << 12) | ((uint32_t)(n & 31) << 7) | (uint32_t)rm; }
static uint32_t A_SUB_IMM(int rd, int rn, uint32_t imm){return 0xE2400000u | ((uint32_t)rn << 16) | ((uint32_t)rd << 12) | A_IMM12(imm); }
static uint32_t A_SUBS_IMM(int rd, int rn, uint32_t imm){return 0xE2500000u | ((uint32_t)rn << 16) | ((uint32_t)rd << 12) | A_IMM12(imm); }
static uint32_t A_LDR_POST(int rd, int rn, int off) { if (off < 0) enc_fail("LDR_POST", (uint64_t)off, 0); return 0xE4900000u | ((uint32_t)rn << 16) | ((uint32_t)rd << 12) | enc_off12((uint32_t)off, "LDR_POST"); }
static uint32_t A_LDRB_POST(int rd, int rn, int off) { if (off < 0) enc_fail("LDRB_POST", (uint64_t)off, 0); return 0xE4D00000u | ((uint32_t)rn << 16) | ((uint32_t)rd << 12) | enc_off12((uint32_t)off, "LDRB_POST"); }
static uint32_t A_STR_POST(int rd, int rn, int off) { if (off < 0) enc_fail("STR_POST", (uint64_t)off, 0); return 0xE4800000u | ((uint32_t)rn << 16) | ((uint32_t)rd << 12) | enc_off12((uint32_t)off, "STR_POST"); }
static uint32_t A_STRB_POST(int rd, int rn, int off) { if (off < 0) enc_fail("STRB_POST", (uint64_t)off, 0); return 0xE4C00000u | ((uint32_t)rn << 16) | ((uint32_t)rd << 12) | enc_off12((uint32_t)off, "STRB_POST"); }
static uint32_t A_STRNE_POST(int rd, int rn, int off){return 0x14800000u | ((uint32_t)rn << 16) | ((uint32_t)rd << 12) | (off & 0xFFFu); }
static uint32_t A_MOV_REG(int rd, int rm)            { return 0xE1A00000u | ((uint32_t)rd << 12) | (uint32_t)rm; }
static uint32_t A_ADD_REG(int rd, int rn, int rm)    { return 0xE0800000u | ((uint32_t)rn << 16) | ((uint32_t)rd << 12) | (uint32_t)rm; }
static uint32_t A_MUL(int rd, int rm, int rs)       { return 0xE0000090u | ((uint32_t)rd << 16) | ((uint32_t)rs << 8) | (uint32_t)rm; }
static uint32_t A_SUB_REG(int rd, int rn, int rm)    { return 0xE0400000u | ((uint32_t)rn << 16) | ((uint32_t)rd << 12) | (uint32_t)rm; }
static uint32_t A_ADDS_REG(int rd, int rn, int rm)   { return 0xE0900000u | ((uint32_t)rn << 16) | ((uint32_t)rd << 12) | (uint32_t)rm; }
static uint32_t A_ADC_IMM0(int rd, int rn)           { return 0xE2A00000u | ((uint32_t)rn << 16) | ((uint32_t)rd << 12); }
static uint32_t A_CMP_IMM(int rn, uint32_t imm)      { return 0xE3500000u | ((uint32_t)rn << 16) | A_IMM12(imm); }
static uint32_t A_SWI(uint32_t number)               { return 0xEF000000u | (number & 0x00FFFFFFu); }
static uint32_t A_BL(uint32_t pc, uint32_t target)   { return 0xEB000000u | (((target - (pc + 8)) >> 2) & 0x00FFFFFFu); }
static uint32_t A_MOVS_PC(int rn)                    { return 0xE1B0F000u | ((uint32_t)rn & 0xFu); }

#define A_MOVS_PC_R14 0xE1B0F00Eu
#define A_SPIN        0xEAFFFFFEu

#define ROM_BASE_ADDR 0x03800000u
#define ROM_WORDS     0x400u   /* 4KB dummy ROM image */

#include "asm.h"

#define W_START  0x40u
#define W_IRQ    0x200u
#define W_FAIL   0x280u
#define W_POOL   0x2C0u
#define W_VIDEO_TABLE 0x300u
#define W_FILL_TABLE  0x380u

/* Control word: 32K pages, OS mode and video DMA enabled. */
#define MEMC_CTRL_WORD (0x03600000u | (7u << 17) | (3u << 2) | (1u << 12) | (1u << 10))

/* 640x256, 1bpp, 16 MHz mode.  Palette 0 is black and palette 1 is white;
 * the CRTC values follow the VIDC1 register layout described in
 * docs/reference-manual.md. */
static const uint32_t r300_vidc_table[] = {
    0x00000000u,                 /* reg 0x00: palette 0 = black */
    0x04000FFFu,                 /* reg 0x04: palette 1 = white */
    0x807FC000u,                 /* HCR */
    0x8408C000u,                 /* HSWR */
    0x881B0000u,                 /* HBSR */
    0x8C208000u,                 /* HDSR */
    0x90708000u,                 /* HDER */
    0x94770000u,                 /* HBER */
    0x98258000u,                 /* HCSR */
    0x9C400000u,                 /* HIR */
    0xA04E0000u,                 /* VCR */
    0xA4024000u,                 /* VSWR */
    0xA8050000u,                 /* VBSR */
    0xAC098000u,                 /* VDSR */
    0xB0498000u,                 /* VDER */
    0xB44E0000u,                 /* VBER */
    0xB8098000u,                 /* VCSR */
    0xBC498000u,                 /* VCER */
    0xC0000100u,                 /* sound frequency latch */
    0xE00000B2u,                 /* control: 16 MHz, 1bpp */
    0xFFFFFFFFu                  /* end marker */
};

/* ROM200 starts with a blank console background before drawing text. */
static const uint32_t r2_blank_table[8] = { 0, 0, 0, 0, 0, 0, 0, 0 };

/* Emit the shared VIDC setup and framebuffer fill.  table_off/fill_off are
 * byte offsets from 0x03800000 where the caller will place the two tables. */
static void emit_video_setup(uint32_t **cpp, uint32_t *pcp,
                             uint32_t table_off, uint32_t fill_off)
{
    uint32_t *c = *cpp;
    uint32_t pc = *pcp;

    *c++ = A_MOV_IMM(2, 0x34);      pc += 4;
    *c++ = A_MOV_LSL(2, 2, 20);     pc += 4;   /* r2 = VIDC base */
    *c++ = A_MOV_IMM(3, 0x38);      pc += 4;
    *c++ = A_MOV_LSL(3, 3, 20);     pc += 4;
    *c++ = A_ADD_IMM(3, 3, table_off & 0xFF0000u); pc += 4;
    *c++ = A_ADD_IMM(3, 3, table_off & 0xFF00u);   pc += 4;
    *c++ = A_ADD_IMM(3, 3, table_off & 0xFFu);     pc += 4;
    uint32_t vidc_loop = pc;
    *c++ = A_LDR_POST(0, 3, 4);     pc += 4;
    *c++ = A_CMN_IMM(0, 1);         pc += 4;
    *c++ = A_STRNE_POST(0, 2, 0);   pc += 4;
    *c++ = A_BNE(pc, vidc_loop);    pc += 4;

    *c++ = A_MOV_IMM(9, 0x36);      pc += 4;
    *c++ = A_MOV_LSL(9, 9, 20);     pc += 4;   /* r9 = MEMC base */
    *c++ = A_STR(9, 9, 0);          pc += 4;   /* vinit = 0 */
    *c++ = A_MOV_IMM(10, 1);        pc += 4;
    *c++ = A_MOV_LSL(10, 10, 17);   pc += 4;
    *c++ = A_ADD_REG(10, 9, 10);    pc += 4;
    *c++ = A_STR(10, 10, 0);        pc += 4;   /* vstart = 0 */
    *c++ = A_MOV_IMM(10, 2);        pc += 4;
    *c++ = A_MOV_LSL(10, 10, 17);   pc += 4;
    *c++ = A_ADD_REG(10, 9, 10);    pc += 4;
    *c++ = A_MOV_IMM(11, 0x40);     pc += 4;
    *c++ = A_MOV_LSL(11, 11, 8);    pc += 4;
    *c++ = A_ADD_REG(10, 10, 11);   pc += 4;
    *c++ = A_STR(10, 10, 0);        pc += 4;   /* vend = 0x00010000 */

    *c++ = A_MOV_IMM(4, 2);         pc += 4;
    *c++ = A_MOV_LSL(4, 4, 24);     pc += 4;   /* physical DRAM base */
    *c++ = A_MOV_IMM(10, 0x38);     pc += 4;
    *c++ = A_MOV_LSL(10, 10, 20);   pc += 4;
    *c++ = A_ADD_IMM(10, 10, fill_off & 0xFF0000u); pc += 4;
    *c++ = A_ADD_IMM(10, 10, fill_off & 0xFF00u);   pc += 4;
    *c++ = A_ADD_IMM(10, 10, fill_off & 0xFFu);     pc += 4;
    *c++ = A_LDMIA(10, 0x01EFu);    pc += 4;   /* pattern words, keep r4 base */
    *c++ = A_MOV_IMM(9, 0x80);      pc += 4;   /* 128 * 40 words = 5120 */
    uint32_t fill_loop = pc;
    for (int i = 0; i < 5; i++) {
        *c++ = A_STMIA(4, 0x01EFu); pc += 4;   /* r0-r3,r5-r8 */
    }
    *c++ = A_SUBS_IMM(9, 9, 1);     pc += 4;
    *c++ = A_BNE(pc, fill_loop);    pc += 4;

    *cpp = c;
    *pcp = pc;
}

/* Emit a module initialisation entry that prints msg_off through OS_WriteC
 * and then issues OS_NewLine.  r4 and lr are preserved. */
static uint32_t emit_module_init(uint32_t **cpp, uint32_t *pcp, uint32_t msg_off)
{
    uint32_t *c = *cpp;
    uint32_t pc = *pcp;
    uint32_t start = pc;

    *c++ = A_STMDB(13, 0x5010u);    pc += 4;   /* save r4, r12, lr */
    *c++ = A_MOV_IMM(4, 0x38);      pc += 4;
    *c++ = A_MOV_LSL(4, 4, 20);     pc += 4;
    *c++ = A_ADD_IMM(4, 4, msg_off & 0xFF0000u); pc += 4;
    *c++ = A_ADD_IMM(4, 4, msg_off & 0xFF00u);   pc += 4;
    *c++ = A_ADD_IMM(4, 4, msg_off & 0xFFu);     pc += 4;
    uint32_t loop = pc;
    *c++ = A_LDRB(0, 4, 0);         pc += 4;
    *c++ = A_CMP_IMM(0, 0);         pc += 4;
    int i_done = (int)(c - *cpp);   *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_MOV_IMM(12, 0);        pc += 4;   /* SWI number (synthetic ABI) */
    *c++ = A_SWI(0);                pc += 4;   /* OS_WriteC */
    *c++ = A_ADD_IMM(4, 4, 1);      pc += 4;
    *c++ = A_B(pc, loop);           pc += 4;
    uint32_t done = ROM_BASE_ADDR + (uint32_t)(c - *cpp) * 4;
    *c++ = A_MOV_IMM(12, 3);        pc += 4;   /* SWI number (synthetic ABI) */
    *c++ = A_SWI(3);                pc += 4;   /* OS_NewLine */
    *c++ = A_LDMIA(13, 0x5010u);    pc += 4;   /* restores r12 = private word */
    *c++ = A_MOV_REG(15, 14);       pc += 4;
    ((uint32_t *)*cpp)[i_done] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_done * 4, done);

    *cpp = c;
    *pcp = pc;
    return start;
}

#define R2_FONT_OFF        0x70200u       /* 64 x 8-byte console font */

/* Advance the text cursor one row, clamping at the window bottom.  Emitted
 * inline (no subroutine) so the SWI stack frame is untouched. */
static void emit_row_advance(uint32_t **cpp, uint32_t *pcp)
{
    uint32_t *c = *cpp;
    uint32_t pc = *pcp;
    *c++ = A_MOV_IMM(1, 0x74);       pc += 4;
    *c++ = A_LDRB(2, 1, 0);          pc += 4;
    *c++ = A_ADD_IMM(2, 2, 8);       pc += 4;
    *c++ = A_MOV_IMM(3, 0x78);       pc += 4;
    *c++ = A_MOV_LSL(3, 3, 4);       pc += 4;
    *c++ = A_LDR(12, 3, 12);         pc += 4;   /* bottom row */
    *c++ = A_MOV_LSL(12, 12, 3);     pc += 4;   /* bottom byte */
    *c++ = A_CMP_R(2, 12);           pc += 4;
    uint32_t br_addr = pc;
    uint32_t *br = c;
    *c++ = A_BLE(pc, 0);             pc += 4;
    *c++ = A_MOV_REG(2, 12);         pc += 4;   /* clamp row */
    *c++ = A_LDR(1, 3, 0x40);        pc += 4;
    *c++ = A_ADD_IMM(1, 1, 1);       pc += 4;
    *c++ = A_STR(1, 3, 0x40);        pc += 4;   /* scroll count */
    *c++ = A_LDR(9, 3, 20);          pc += 4;   /* top row */
    *c++ = A_MOV_LSL(0, 9, 9);       pc += 4;
    *c++ = A_MOV_LSL(1, 9, 7);       pc += 4;
    *c++ = A_ADD_REG(0, 0, 1);       pc += 4;   /* top*640 */
    *c++ = A_MOV_IMM(1, 2);          pc += 4;
    *c++ = A_MOV_LSL(1, 1, 24);      pc += 4;   /* 0x02000000 */
    *c++ = A_ADD_REG(0, 1, 0);       pc += 4;   /* destination */
    *c++ = A_ADD_IMM(1, 0, 640);     pc += 4;   /* source */
    *c++ = A_LDR(10, 3, 12);         pc += 4;   /* bottom */
    *c++ = A_SUB_REG(10, 10, 9);     pc += 4;
    *c++ = A_MOV_LSL(12, 10, 9);     pc += 4;
    *c++ = A_MOV_LSL(10, 10, 7);     pc += 4;
    *c++ = A_ADD_REG(12, 12, 10);    pc += 4;   /* bytes */
    *c++ = A_CMP_IMM(12, 0);         pc += 4;
    uint32_t clr_addr = pc;
    uint32_t *clr_br = c;
    *c++ = A_BEQ(pc, 0);             pc += 4;
    uint32_t ra_copy_pc = pc;
    *c++ = A_LDRB_POST(10, 1, 1);    pc += 4;
    *c++ = A_STRB_POST(10, 0, 1);    pc += 4;
    *c++ = A_SUBS_IMM(12, 12, 1);    pc += 4;
    *c++ = A_BNE(pc, ra_copy_pc);    pc += 4;
    uint32_t ra_clear_pc = pc;
    *clr_br = A_BEQ(clr_addr, ra_clear_pc);
    *c++ = A_MOV_IMM(10, 0);         pc += 4;
    *c++ = A_MOV_IMM(12, 640);       pc += 4;
    uint32_t ra_clr_loop = pc;
    *c++ = A_STRB_POST(10, 0, 1);    pc += 4;
    *c++ = A_SUBS_IMM(12, 12, 1);    pc += 4;
    *c++ = A_BNE(pc, ra_clr_loop);   pc += 4;
    *br = A_BLE(br_addr, pc);
    *c++ = A_MOV_IMM(1, 0x74);       pc += 4;
    *c++ = A_STRB(2, 1, 0);          pc += 4;
    *c++ = A_LSR_IMM(12, 2, 3);      pc += 4;
    *c++ = A_STR(12, 3, 28);         pc += 4;
    *cpp = c;
    *pcp = pc;
}

static void emit_draw_char(uint32_t **cpp, uint32_t *pcp)
{
    uint32_t *c = *cpp;
    uint32_t pc = *pcp;

    *c++ = A_SUB_IMM(1, 0, 0x20);   pc += 4;
    /* The console font covers 0x20-0x5F; fold lowercase to uppercase:
     * if 0x41 <= r1 <= 0x5A then r1 -= 0x20 (single conditional SUBLS). */
    *c++ = A_SUB_IMM(2, 1, 0x41);   pc += 4;
    *c++ = A_CMP_IMM(2, 0x19);      pc += 4;
    *c++ = 0x92400000u | (1u << 16) | (1u << 12) | A_IMM12(0x20); pc += 4; /* SUBLS r1,r1,#0x20 */
    *c++ = A_MOV_LSL(2, 1, 3);      pc += 4;
    *c++ = A_MOV_IMM(12, 0x94);     pc += 4;
    *c++ = A_MOV_LSL(12, 12, 8);    pc += 4;   /* 0x9400 RAM font */
    *c++ = A_ADD_REG(2, 12, 2);     pc += 4;
    *c++ = A_MOV_IMM(3, 0x70);      pc += 4;
    *c++ = A_LDRB(1, 3, 0);         pc += 4;
    *c++ = A_MOV_IMM(3, 0x74);      pc += 4;
    *c++ = A_LDRB(0, 3, 0);         pc += 4;
    *c++ = A_MOV_LSL(12, 0, 6);     pc += 4;
    *c++ = A_MOV_LSL(0, 0, 4);      pc += 4;
    *c++ = A_ADD_REG(12, 12, 0);    pc += 4;
    *c++ = A_MOV_IMM(0, 2);         pc += 4;
    *c++ = A_MOV_LSL(0, 0, 24);     pc += 4;
    *c++ = A_ADD_REG(12, 12, 0);    pc += 4;
    *c++ = A_ADD_REG(12, 12, 1);    pc += 4;
    *c++ = A_MOV_IMM(3, 0x78);      pc += 4;
    *c++ = A_MOV_LSL(3, 3, 4);      pc += 4;
    *c++ = A_LDR(1, 3, 0x44);       pc += 4;   /* foreground */
    *c++ = A_MOV_IMM(3, 0);         pc += 4;
    *c++ = A_CMP_IMM(1, 0);         pc += 4;
    uint32_t dc_mask_addr = pc;
    uint32_t *dc_mask_br = c;
    *c++ = A_BNE(pc, 0);            pc += 4;
    *c++ = A_MOV_IMM(3, 0xFF);      pc += 4;
    *dc_mask_br = A_BNE(dc_mask_addr, pc);
    *c++ = A_MOV_REG(1, 3);         pc += 4;   /* inversion mask */
    for (int row = 0; row < 8; row++) {
        *c++ = A_LDRB_POST(0, 2, 1); pc += 4;
        *c++ = A_EOR_REG(0, 0, 1);   pc += 4;
        *c++ = A_STRB(0, 12, (uint32_t)(row * 80)); pc += 4;
    }
    *c++ = A_MOV_IMM(3, 0x70);      pc += 4;
    *c++ = A_LDRB(0, 3, 0);         pc += 4;
    *c++ = A_ADD_IMM(0, 0, 1);      pc += 4;
    *c++ = A_STRB(0, 3, 0);         pc += 4;
    *c++ = A_MOV_IMM(3, 0x78);      pc += 4;
    *c++ = A_MOV_LSL(3, 3, 4);      pc += 4;
    *c++ = A_STR(0, 3, 24);         pc += 4;   /* VDU cursor x */

    /* Wrap at the right edge of the text window. */
    *c++ = A_MOV_IMM(3, 0x78);      pc += 4;
    *c++ = A_MOV_LSL(3, 3, 4);      pc += 4;
    *c++ = A_LDR(1, 3, 16);         pc += 4;   /* window right */
    *c++ = A_MOV_IMM(2, 0x70);      pc += 4;
    *c++ = A_LDRB(0, 2, 0);         pc += 4;
    *c++ = A_CMP_R(0, 1);           pc += 4;
    uint32_t dc_addr = pc;
    uint32_t *dc_br = c;
    *c++ = A_BLE(pc, 0);            pc += 4;
    *c++ = A_LDR(1, 3, 8);          pc += 4;   /* window left */
    *c++ = A_STRB(1, 2, 0);         pc += 4;
    *c++ = A_STR(1, 3, 24);         pc += 4;
    emit_row_advance(&c, &pc);
    *dc_br = A_BLE(dc_addr, pc);

    *cpp = c;
    *pcp = pc;
}

#define R2_WORDS        (0x80000u / 4u)   /* 512 KB */
#define R2_VIDC_OFF     0xd440u
#define R2_CODE_OFF     0xd4dcu
#define R2_VIDC_BASE    0x03400000u
#define R2_IOC_BASE     0x03200000u
#define R2_MEMC_CTRL    0x036e150cu       /* OS mode + video DMA enabled */
#define R2_TIMER_LATCH  0x4e20u           /* 20 ms (20000 decimal) */
#define R2_VIDEO_TABLE_OFF 0x70000u       /* 640x256 1bpp VIDC table */
#define R2_FILL_TABLE_OFF  0x70080u       /* repeating pixel pattern */
#define R2_BANNER_OFF      0x70400u       /* first SWI-driven console string */
#define R2_MODULE_OFF       0x70500u      /* module headers, 64 bytes each */
#define R2_MODULE2_OFF      0x70540u
#define R2_MODULE3_OFF      0x70580u
#define R2_MODULE4_OFF      0x705C0u
#define R2_MODULE_TITLE_OFF 0x70600u      /* module titles */
#define R2_MODULE2_TITLE_OFF 0x70620u
#define R2_MODULE3_TITLE_OFF 0x70640u
#define R2_MODULE4_TITLE_OFF 0x70660u
#define R2_MODULE_MSG_OFF   0x70680u      /* module init console strings */
#define R2_MODULE2_MSG_OFF  0x706A0u
#define R2_MODULE3_MSG_OFF  0x706C0u
#define R2_MODULE4_MSG_OFF  0x706E0u
#define R2_RESOURCE_TABLE_OFF 0x70700u  /* name/data pairs, zero-terminated */
#define R2_RESOURCE1_NAME_OFF 0x70720u
#define R2_RESOURCE1_DATA_OFF 0x70740u
#define R2_RESOURCE2_NAME_OFF 0x70760u
#define R2_RESOURCE2_DATA_OFF 0x70780u
#define R2_MODULE4_CMD_TABLE_OFF 0x70940u
#define R2_MODULE4_CMD_NAME_OFF  0x70980u
#define R2_MODULE4_CMD_MSG_OFF   0x709E0u
#define R2_MODULE4_CMD_RAM_TABLE_OFF 0x70940u
#define R2_MODULE4_CMD2_NAME_OFF 0x709A0u
#define R2_MODULE4_CMD2_MSG_OFF  0x70A00u
#define R2_MODULE4_CMD3_NAME_OFF 0x709C0u
#define R2_MISSING_NAME_OFF 0x70A20u
#define R2_UNKNOWN_CMD_OFF  0x70A40u
#define R2_SWI_TABLE_OFF    0x70B00u       /* {swi, fs reason or 0xFF, handler} */
#define R2_VAR1_NAME_OFF    0x71000u
#define R2_VAR2_NAME_OFF    0x70C30u
#define R2_CMD4_NAME_OFF    0x70C40u
#define R2_TESTFS_NAME_OFF  0x70C80u
#define R2_ADFS_NAME_OFF    0x70C90u
#define R2_NEWFILE_OFF      0x71100u       /* save/delete test leaf */
#define R2_FREE_CMD_OFF     0x71120u       /* *FREE */
#define R2_MAP_CMD_OFF      0x71128u       /* *MAP */
#define R2_EX_CMD_OFF       0x71190u       /* *Ex */
#define R2_WILD_NAME_OFF    0x71130u       /* "!*" wildcard */
#define R2_NEWDIR_OFF       0x71140u       /* directory create test */
#define R2_RENSRC_OFF       0x71150u
#define R2_RENDBG_OFF       0x71158u
#define R2_RENCMD_OFF       0x71240u
#define R2_RENBAD_OFF       0x712C0u
#define R2_CDIRCMD_OFF      0x71260u
#define R2_RMVCMD_OFF       0x71280u
#define R2_ROOTDIR_OFF      0x712B0u
#define R2_FXCMD_OFF        0x712E0u
#define R2_FXARG_OFF        0x712F0u
#define R2_ESCOFF_OFF       0x71300u
#define R2_ESCON_OFF        0x71310u
#define R2_DIRROOT_OFF      0x71330u
#define R2_DIRCMD_OFF       0x71320u
#define R2_LIBROOT_OFF      0x71350u
#define R2_COMPACTCMD_OFF   0x71358u
#define R2_CMPA_OFF         0x71340u
#define R2_CMPB_OFF         0x71348u
#define R2_CMPC_OFF         0x71350u
#define R2_DESKTOP_CMD_OFF  0x71360u       /* "DESKTOP" (*DESKTOP command) */
#define R2_DESKTOP_BANNER_OFF 0x71380u     /* desktop shell banner, CR-terminated */
#define R2_ERRSTR2_OFF      0x713A8u       /* *ERROR stub message */

/* RISC OS low-level key numbers -> unshifted/shifted ASCII.
 * Key numbers are the documented INKEY codes (0-127); see
 * docs/reference-manual.md and the ROOL keyboard scan-code table. */
static const struct { uint8_t key, lo, hi; } r2_keymap[] = {
    { 48,' ',' '},
    { 21,'1','!'},
    { 38,'2','@'},
    { 54,'3','#'},
    { 68,'4','$'},
    { 69,'5','%'},
    { 85,'6','^'},
    { 84,'7','&'},
    { 100,'8','*'},
    { 164,'9','('},
    { 195,'0',')'},
    { 180,'-','_'},
    { 149,'=','+'},
    { 97,',','<'},
    { 161,'.','>'},
    { 160,'/','?'},
    { 192,';',':'},
    { 162,'\'','"'},
    { 194,'[','{'},
    { 148,'\\','|'},
    { 167,']','}'},
    { 17,'`','~'},
    { 23,'a','A'},
    { 64,'b','B'},
    { 49,'c','C'},
    { 50,'d','D'},
    { 55,'e','E'},
    { 67,'f','F'},
    { 66,'g','G'},
    { 82,'h','H'},
    { 102,'i','I'},
    { 83,'j','J'},
    { 98,'k','K'},
    { 163,'l','L'},
    { 81,'m','M'},
    { 80,'n','N'},
    { 166,'o','O'},
    { 193,'p','P'},
    { 22,'q','Q'},
    { 70,'r','R'},
    { 34,'s','S'},
    { 71,'t','T'},
    { 86,'u','U'},
    { 65,'v','V'},
    { 39,'w','W'},
    { 33,'x','X'},
    { 87,'y','Y'},
    { 18,'z','Z'},
    { 103,13,13},
    { 16,27,27},
    { 150,127,127},
    { 132,127,127},
    { 19,9,9},
};
#define R2_KEYMAP_OFF       0x72000u
#define R2_ATDIR_OFF        0x71170u       /* @. name (fixture 1) */
#define R2_ATDIR2_OFF       0x71180u       /* @. name (fixture 2) */
#define R2_RAMFS_NAME_OFF   0x70CA0u
#define R2_RAMFILE_NAME_OFF 0x70CC0u
#define R2_RAMDATA_OFF      0x70CE0u
#define R2_SCRATCH_NAME_OFF 0x70D00u
#define R2_PERSIST_OFF      0x70D20u
#define R2_ERR_TEST_OFF     0x70D30u
#define R2_ERR_FILE_OFF     0x70D40u
#define R2_ERR_HANDLE_OFF   0x70D60u
#define R2_ERR_SWI_OFF      0x70D80u
#define R2_ERR_FS_OFF       0x70DA0u
#define R2_ERR_REASON_OFF   0x70DC0u
#define R2_ERR_CLI_OFF      0x70DE0u
#define R2_NUMSTR_OFF       0x70C60u
#define R2_HEXSTR_OFF       0x711A0u
#define R2_BASESTR_OFF      0x711B0u
#define R2_SYSINFO_TABLE_OFF 0x711C0u
#define R2_SYSINFO_STR_OFF   0x711E0u
#define R2_WRITEN_STR_OFF   0x70C70u
#define R2_WS_DESC_OFF      0x71010u       /* workspace descriptor table (addr,value,term) */
#define R2_FS_TABLE_OFF     0x70E00u       /* FileSwitch operation table (10 x 12-byte entries) */
#define R2_FS_NAME_OFF      0x708C0u       /* filing-system name string */
#define R2_FS_MOUNT_OFF     0x70900u       /* mounted filing-system table */
#define R2_RESOURCE1_PREFIX_OFF 0x70920u   /* prefixed resource path */

/* Minimal 8x8 console font.  Unspecific glyphs are blank; bit 0 is the
 * leftmost pixel, matching VIDC 1bpp packing. */
static const uint8_t r2_font[64][8] = {
    [' ' - 0x20] = { 0 },
    ['*' - 0x20] = { 0x00, 0x0A, 0x04, 0x1F, 0x04, 0x0A, 0x00, 0 },
    ['0' - 0x20] = { 0x0E, 0x11, 0x13, 0x15, 0x19, 0x11, 0x0E, 0 },
    ['2' - 0x20] = { 0x0E, 0x11, 0x01, 0x02, 0x04, 0x08, 0x1F, 0 },
    ['3' - 0x20] = { 0x0E, 0x11, 0x01, 0x06, 0x01, 0x11, 0x0E, 0 },
    ['A' - 0x20] = { 0x0E, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11, 0 },
    ['B' - 0x20] = { 0x1E, 0x11, 0x11, 0x1E, 0x11, 0x11, 0x1E, 0 },
    ['C' - 0x20] = { 0x0E, 0x11, 0x10, 0x10, 0x10, 0x11, 0x0E, 0 },
    ['D' - 0x20] = { 0x1E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x1E, 0 },
    ['E' - 0x20] = { 0x1F, 0x11, 0x10, 0x1E, 0x10, 0x11, 0x1F, 0 },
    ['F' - 0x20] = { 0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x10, 0 },
    ['G' - 0x20] = { 0x0E, 0x11, 0x10, 0x17, 0x11, 0x11, 0x0E, 0 },
    ['H' - 0x20] = { 0x11, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11, 0 },
    ['I' - 0x20] = { 0x1F, 0x04, 0x04, 0x04, 0x04, 0x04, 0x1F, 0 },
    ['K' - 0x20] = { 0x11, 0x12, 0x14, 0x18, 0x14, 0x12, 0x11, 0 },
    ['L' - 0x20] = { 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x1F, 0 },
    ['M' - 0x20] = { 0x11, 0x1B, 0x15, 0x15, 0x11, 0x11, 0x11, 0 },
    ['O' - 0x20] = { 0x0E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E, 0 },
    ['P' - 0x20] = { 0x1F, 0x11, 0x11, 0x1F, 0x10, 0x10, 0x10, 0 },
    ['R' - 0x20] = { 0x1F, 0x11, 0x11, 0x1F, 0x15, 0x19, 0x11, 0 },
    ['S' - 0x20] = { 0x0F, 0x10, 0x10, 0x0E, 0x01, 0x01, 0x1E, 0 },
    ['T' - 0x20] = { 0x1F, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04, 0 },
    ['U' - 0x20] = { 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E, 0 }
};

static const uint8_t r2_module_title[] = "CONSOLE";
static const uint8_t r2_module2_title[] = "HEAP";
static const uint8_t r2_module3_title[] = "UTILS";
static const uint8_t r2_module4_title[] = "RESOURCEFS";
static const uint8_t r2_module_msg[] = "CONSOLE OK";
static const uint8_t r2_module2_msg[] = "HEAP OK";
static const uint8_t r2_module3_msg[] = "UTILS OK";
static const uint8_t r2_module4_msg[] = "RESFS OK";
static const uint8_t r2_resource1_name[] = "MESSAGES";
static const uint8_t r2_resource1_data[] = "MESSAGES DATA";
static const uint8_t r2_resource2_name[] = "GLOBAL";
static const uint8_t r2_resource2_data[] = "GLOBAL DATA";
static const uint8_t r2_module4_cmd_name[] = "RESOURCES";
static const uint8_t r2_module4_cmd_msg[] = "RESOURCES OK";

/* VIDC register values observed in ROM200's boot pool.  These encode the
 * VIDC register number in the high bits and the value in the low bits of
 * each word, following the Archimedes VIDC programming convention. */
static const uint32_t r2_vidc_pool[] = {
    0x00000000u, 0x04000000u, 0x08000000u, 0x0c000000u,
    0x10000000u, 0x14000000u, 0x18000000u, 0x1c000000u,
    0x20000000u, 0x24000000u, 0x28000000u, 0x2c000000u,
    0x30000000u, 0x34000000u, 0x38000000u, 0x3c000000u,
    0x40000000u, 0x44000000u, 0x48000000u, 0x4c000000u,
    0x807fc000u, 0x8408c000u, 0x881b0000u, 0x94770000u,
    0xa04e0000u, 0xa4024000u, 0xa8050000u, 0xb44e0000u,
    0xc0000100u, 0xe00000b2u, 0x8c208000u, 0x90708000u,
    0x98258000u, 0x9c400000u, 0xac098000u, 0xb0498000u,
    0xb8098000u, 0xbc498000u,
    0xffffffffu  /* terminator */
};

/* Encode the low address bits for a 32K-page CAM write: logical page L ->
 * physical P.  On MEMC1A the CAM word is driven on the address bus as
 * 0x03800000 | encoded, with the data bus ignored (hardware fact); the
 * encoding below is written from scratch rather than copied from a ROM table. */
static uint32_t r2_cam_word(uint32_t L, uint32_t P)
{
    return (((L & 0xffu) << 15) | (((L >> 8) & 3u) << 10)
          | ((P & 0xfu) << 3) | (((P >> 4) & 1u) << 0)
          | (((P >> 5) & 1u) << 2) | (((P >> 6) & 1u) << 1)
          | (((P >> 7) & 1u) << 7) | (((P >> 8) & 1u) << 12)) & 0xffffffffu;
}

static void check_rom_handler(const char *name, uint32_t h)
{
    if (h < ROM_BASE_ADDR || h >= ROM_BASE_ADDR + 0x80000u)
        enc_fail(name, h, ROM_BASE_ADDR + 0x80000u);
}

static uint32_t module_code_off(const char *name, uint32_t h)
{
    check_rom_handler(name, h);
    if (h < 0x100C0u)
        enc_fail(name, h, 0x100C0u);
    uint32_t off = h - 0x100C0u;
    if (off > 0x03FFFFFCu)
        enc_fail(name, off, 0x03FFFFFCu);
    return off;
}

struct fixed_range { const char *name; uint32_t start, len; };

static void check_layout(void)
{
    static const struct fixed_range rom[] = {
        { "video table",     0x70000u, 0x80u },
        { "fill table",      0x70080u, 0x80u },
        { "font",            0x70200u, 0x200u },
        { "banner",          0x70400u, 0x20u },
        { "module headers",  0x70500u, 0x100u },
        { "module titles",   0x70600u, 0x80u },
        { "module messages", 0x70680u, 0x80u },
        { "resource table",  0x70700u, 0x20u },
        { "resource data",   0x70720u, 0x80u },
        { "FS name",         0x708C0u, 0x20u },
        { "mount table",     0x70900u, 0x20u },
        { "prefixed path",   0x70920u, 0x20u },
        { "command table",   0x70940u, 0x40u },
        { "cmd RESOURCES",   0x70980u, 0x0Cu },
        { "cmd MOUNTS",      0x709A0u, 0x08u },
        { "cmd CAT",         0x709C0u, 0x04u },
        { "msg RESOURCES",   0x709E0u, 0x10u },
        { "msg MOUNTS",      0x70A00u, 0x0Cu },
        { "msg missing",     0x70A20u, 0x08u },
        { "msg unknown",     0x70A40u, 0x0Cu },
        { "SWI table",       0x70B00u, 0x130u },
        { "var BootCount",   0x71000u, 0x0Cu },
        { "var HeapBase",    0x70C30u, 0x0Cu },
        { "cmd HELP",        0x70C40u, 0x08u },
        { "number string",   0x70C60u, 0x08u },
        { "WriteN string",   0x70C70u, 0x04u },
        { "TESTFS name",     0x70C80u, 0x08u },
        { "ADFS name",       0x70C90u, 0x08u },
        { "NEWFILE name",    0x71100u, 0x10u },
        { "FREE/MAP cmds",   0x71120u, 0x10u },
        { "wildcard name",   0x71130u, 0x08u },
        { "NEWDIR name",     0x71140u, 0x08u },
        { "rename names",    0x71150u, 0x18u },
        { "rename cmd",      0x71240u, 0x10u },
        { "rename bad cmd",  0x712C0u, 0x20u },
        { "cdir cmd",        0x71260u, 0x10u },
        { "rmv cmd",         0x71280u, 0x10u },
        { "root dir name",   0x712B0u, 0x08u },
        { "fx commands",     0x712E0u, 0x20u },
        { "esc commands",    0x71300u, 0x20u },
        { "dir commands",    0x71320u, 0x20u },
        { "lib root cmd",    0x71350u, 0x08u },
        { "compact cmd",     0x71358u, 0x08u },
        { "desktop cmd",     0x71360u, 0x08u },
        { "desktop banner",  0x71380u, 0x28u },
        { "error stub str",  0x713A8u, 0x10u },
        { "keymap",          0x72000u, 0x100u },
        { "rename buffers",  0x1D00u, 0xC0u },
        { "rename attrs",    0x1DE0u, 0x10u },
        { "RAMFS name",      0x70CA0u, 0x08u },
        { "RAMFILE name",    0x70CC0u, 0x08u },
        { "RAMDATA",         0x70CE0u, 0x08u },
        { "SCRATCH name",    0x70D00u, 0x08u },
        { "PERSIST data",    0x70D20u, 0x08u },
        { "err test",        0x70D30u, 0x10u },
        { "err file",        0x70D40u, 0x20u },
        { "err handle",      0x70D60u, 0x20u },
        { "err SWI",         0x70D80u, 0x20u },
        { "err FS",          0x70DA0u, 0x20u },
        { "err reason",      0x70DC0u, 0x20u },
        { "err CLI",         0x70DE0u, 0x20u },
        { "Billion name",    0x70F00u, 0x10u },
        { "Root dir name",   0x70F10u, 0x10u },
        { "ADFS path strings",0x70F20u, 0xE0u },
        { "VDU variables",   0x780u, 0x40u },
        { "RTC clock",       0xC00u, 0x08u },
        { "CMOS RAM",        0xD00u, 0x100u },
        { "palette colours", 0x1B00u, 0x40u },
        { "palette map",     0x1B80u, 0x10u },
        { "CLI free map",    0x1B90u, 0x160u },
        { "rename results",  0x1E20u, 0x80u },
        { "rename result2",  0x1EA0u, 0x60u },
        { "new dir block",   0x4200u, 0x500u },
        { "dir check block", 0x4800u, 0x500u },
        { "font cache",      0x9400u, 0x700u },
        { "FS op table",     0x70E00u, 0xC0u },
        { "workspace desc",  0x71010u, 0x60u },
        { "KERN workspace",  0x1F10u, 0x10u },
        { "service probe",   0xBF8u, 0x08u },
        { "service probe2",  0x10100u, 0x30u },
    };
    static const struct fixed_range ram[] = {
        { "handle slots",    0x1400u, 0x40u },
        { "mount RAM",       0x1600u, 0x80u },
        { "key state",       0x1680u, 0x40u },
        { "escape state",    0x16C0u, 0x04u },
        { "input probe",     0x1700u, 0x40u },
        { "variables",       0x1980u, 0x60u },
        { "error block",     0x1A00u, 0x40u },
        { "ADFS handle state",0x1440u, 0x40u },
        { "ADFS scratch",    0x5C0u, 0x40u },
        { "ADFS test bytes", 0x600u, 0x40u },
        { "ADFS GBPB args",  0x680u, 0x80u },
        { "ADFS bulk out",   0x700u, 0x80u },
        { "ADFS path test",  0x800u, 0x100u },
        { "ADFS dir buffer", 0x3800u, 0x500u },
        { "ADFS free map",   0x3D00u, 0x200u },
        { "file buffer",     0x2000u, 0x200u },
        { "RAMFS record",    0x3000u, 0x10u },
        { "RAMFS data",      0x3100u, 0x100u },
        { "overlay record",  0x3200u, 0x10u },
        { "overlay data",    0x3300u, 0x100u },
        { "FDC buffer",      0x3400u, 0x100u },
        { "ADFS names",      0x3500u, 0x100u },
        { "ADFS catalogue",  0x3600u, 0x100u },
        { "ADFS file sector",0x3700u, 0x100u },
        { "ADFS dir cache",  0x9FF0u, 0x10u },
        { "ADFS errno",      0xBE0u, 0x10u },
        { "compact probe",   0x1FC0u, 0x40u },
        { "CSD/library",     0x1FB0u, 0x10u },
        { "LOAD scratch",    0x1FA0u, 0x10u },
        { "CSD",             0x1F90u, 0x04u },
        { "stack guard",     0x8F00u, 0x100u },
        { "module area",     0x10000u, 0x100u },
        { "heap",            0x20000u, 0x10000u },
    };
    for (unsigned i = 0; i < sizeof rom / sizeof rom[0]; i++) {
        if (rom[i].start + rom[i].len > 0x80000u)
            enc_fail(rom[i].name, rom[i].start, rom[i].len);
        for (unsigned j = i + 1; j < sizeof rom / sizeof rom[0]; j++) {
            if (rom[i].start < rom[j].start + rom[j].len &&
                rom[j].start < rom[i].start + rom[i].len) {
                fprintf(stderr, "mksynthrom: ROM ranges overlap: %s and %s\n",
                        rom[i].name, rom[j].name);
                exit(1);
            }
        }
    }
    for (unsigned i = 0; i < sizeof ram / sizeof ram[0]; i++) {
        if (ram[i].start + ram[i].len > 0x1000000u)
            enc_fail(ram[i].name, ram[i].start, ram[i].len);
        for (unsigned j = i + 1; j < sizeof ram / sizeof ram[0]; j++) {
            if (ram[i].start < ram[j].start + ram[j].len &&
                ram[j].start < ram[i].start + ram[i].len) {
                fprintf(stderr, "mksynthrom: RAM ranges overlap: %s and %s\n",
                        ram[i].name, ram[j].name);
                exit(1);
            }
        }
    }
}

/* Emit an ADFS open/BGet/close probe for one path.  The handle, first byte
 * and object length are published at the given RAM markers. */
static void emit_adfs_open_try(uint32_t **cpp, uint32_t *pcp, uint32_t *rom,
                               uint32_t path, uint32_t hmark,
                               uint32_t bmark, uint32_t lmark)
{
    uint32_t *c = *cpp;
    uint32_t pc = *pcp;
    *c++ = A_MOV_IMM(0, 0x40);      pc += 4;
    *c++ = A_MOV_IMM(1, 0x38);      pc += 4;
    *c++ = A_MOV_LSL(1, 1, 20);     pc += 4;
    *c++ = A_ADD_IMM(1, 1, path & 0xFF0000u); pc += 4;
    *c++ = A_ADD_IMM(1, 1, path & 0xFF00u);   pc += 4;
    *c++ = A_ADD_IMM(1, 1, path & 0xFFu);     pc += 4;
    *c++ = A_MOV_IMM(12, 13);       pc += 4;
    *c++ = A_SWI(13);               pc += 4;
    *c++ = A_MOV_IMM(2, hmark);     pc += 4;
    *c++ = A_STR(0, 2, 0);          pc += 4;
    *c++ = A_CMP_IMM(0, 0);         pc += 4;
    int i_skip = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_MOV_IMM(12, 10);       pc += 4;
    *c++ = A_SWI(10);               pc += 4;
    *c++ = A_MOV_IMM(2, bmark);     pc += 4;
    *c++ = A_STR(0, 2, 0);          pc += 4;
    *c++ = A_MOV_IMM(2, 0x580);     pc += 4;
    *c++ = A_LDR(2, 2, 0);          pc += 4;
    *c++ = A_MOV_IMM(3, lmark);     pc += 4;
    *c++ = A_STR(2, 3, 0);          pc += 4;
    *c++ = A_MOV_IMM(0, 0);         pc += 4;
    *c++ = A_MOV_IMM(1, hmark);     pc += 4;
    *c++ = A_LDR(1, 1, 0);          pc += 4;
    *c++ = A_MOV_IMM(12, 13);       pc += 4;
    *c++ = A_SWI(13);               pc += 4;
    uint32_t skip_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    rom[i_skip] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_skip * 4, skip_pc);
    *cpp = c;
    *pcp = pc;
}

static void build_rom200_boot(uint32_t *rom, const char *banner)
{
    memset(rom, 0, R2_WORDS * 4);

    /* Symbolic assembler: named labels + a deferred fixup pass replace the
     * hand-captured word-index patches (see rom/asm.h). */
    rom_asm ra;
    ra_init(&ra);

    /* Reset vector: branch to Stage 0 code. */
    rom[0] = A_B(0x00000000u, ROM_BASE_ADDR + R2_CODE_OFF);

    /* VIDC value pool. */
    for (unsigned i = 0; i < sizeof(r2_vidc_pool)/sizeof(r2_vidc_pool[0]); i++)
        rom[R2_VIDC_OFF / 4 + i] = r2_vidc_pool[i];

    uint32_t *c = rom + R2_CODE_OFF / 4;
    uint32_t pc = ROM_BASE_ADDR + R2_CODE_OFF;

    /* -- MEMC control: load literal, write to MEMC register space -- */
    int i_memc = (int)(c - rom); *c++ = A_LDR(0, 15, 0); pc += 4;  /* patched below */
    *c++ = A_STR(0, 0, 0); pc += 4;                                 /* str r0,[r0] */

    /* -- VIDC: program registers from pool until terminator -- */
    *c++ = A_MOV_IMM(1, R2_VIDC_BASE); pc += 4;
    /* r2 = pool address, via PC-relative subtraction (address not encodable). */
    {
        uint32_t sub_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
        uint32_t pool   = ROM_BASE_ADDR + R2_VIDC_OFF;
        uint32_t delta  = (sub_pc + 8) - pool;   /* sub r2, pc, #delta */
        *c++ = A_SUB_IMM(2, 15, delta); pc += 4;
    }
    uint32_t vidc_loop = pc;
    *c++ = A_LDR_POST(0, 2, 4); pc += 4;                            /* ldr r0,[r2],#4 */
    *c++ = A_CMN_IMM(0, 1); pc += 4;                                /* cmn r0,#1 */
    *c++ = A_STRNE_POST(0, 1, 0); pc += 4;                          /* strne r0,[r1],#0 */
    *c++ = A_BNE(pc, vidc_loop); pc += 4;

    /* -- IOC: control, interrupt masks, timer -- */
    *c++ = A_MOV_IMM(1, R2_IOC_BASE); pc += 4;
    *c++ = A_MOV_IMM(0, 0xff); pc += 4;
    *c++ = A_STRB(0, 1, 0x00); pc += 4;                             /* CONTROL */
    *c++ = A_MOV_IMM(0, 0); pc += 4;
    *c++ = A_STRB(0, 1, 0x18); pc += 4;                             /* IRQ_REQ_A ack */
    *c++ = A_STRB(0, 1, 0x38); pc += 4;                             /* FIQ_REQ ack */
    *c++ = A_MOV_IMM(0, 0x80); pc += 4;
    *c++ = A_STRB(0, 1, 0x28); pc += 4;                             /* IRQ_MASK_B */
    int i_timer = (int)(c - rom); *c++ = A_LDR(0, 15, 0); pc += 4; /* timer latch */
    *c++ = A_STRB(0, 1, 0x40); pc += 4;                             /* T0 latch lo */
    *c++ = A_LSR_IMM(0, 0, 8); pc += 4;
    *c++ = A_STRB(0, 1, 0x44); pc += 4;                             /* T0 latch hi */
    *c++ = A_STRB(0, 1, 0x48); pc += 4;                             /* T0 GO */
    *c++ = A_MOV_IMM(0, 0x20); pc += 4;
    *c++ = A_STRB(0, 1, 0x14); pc += 4;                             /* ack IRQ */

    /* Stage 0 complete: continue to Stage 1. */
    uint32_t stage1_pc = ROM_BASE_ADDR + (uint32_t)(c - rom + 3) * 4; /* branch + 2 literals */
    *c++ = A_B(pc, stage1_pc); pc += 4;

    /* Literal pool for Stage 0. */
    uint32_t lit_memc  = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4; *c++ = R2_MEMC_CTRL; pc += 4;
    uint32_t lit_timer = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4; *c++ = R2_TIMER_LATCH; pc += 4;

    /* Patch PC-relative loads now that literal addresses are known. */
    rom[i_memc]  = A_LDR(0, 15, lit_memc  - (ROM_BASE_ADDR + (uint32_t)i_memc  * 4 + 8));
    rom[i_timer] = A_LDR(0, 15, lit_timer - (ROM_BASE_ADDR + (uint32_t)i_timer * 4 + 8));

    /* ---------------- Stage 1: RAM detection + CAM + clear (Stage 4) ----------------
     * Clean-room memory setup.  The real ROM200 probes RAM with IOC timers; we
     * use the same physical window but a simpler deterministic probe.  For each
     * candidate bank we write a guard at its halfway point and a marker at its
     * last word, then read both back.  Emulators that mirror out-of-range
     * physical addresses alias the marker onto the guard, so the guard check
     * rejects false positives from wrapped RAM accesses.  The largest
     * successful candidate drives both the CAM map and the RAM-clear loop.
     *
     * Physical page 0 is deliberately skipped: some emulators initialise their
     * CAM to all-zero, so mapping physical page 0 would invalidate the boot ROM
     * window before a replacement mapping is installed.  Logical page p maps
     * to physical page p+1.
     */
    *c++ = A_MOV_IMM(0, 0x02000000u); pc += 4;      /* r0 = physical DRAM base */
    int i_marker = (int)(c - rom); *c++ = A_LDR(2, 15, 0); pc += 4; /* patch: marker */
    int i_guard  = (int)(c - rom); *c++ = A_LDR(8, 15, 0); pc += 4; /* patch: guard */
    int i_sizes  = (int)(c - rom); *c++ = A_ADD_IMM(6, 15, 0); pc += 4; /* patch: sizes */
    *c++ = A_MOV_IMM(4, 0x00080000u); pc += 4;      /* r4 = detected size, min 512K */

    uint32_t probe_loop = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_LDR_POST(5, 6, 4); pc += 4;            /* r5 = candidate size */
    *c++ = A_CMN_IMM(5, 1); pc += 4;                /* terminator? */
    int i_probe_done = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_LSR_IMM(9, 5, 1); pc += 4;             /* r9 = candidate / 2 */
    *c++ = A_SUB_IMM(9, 9, 4); pc += 4;
    *c++ = A_ADD_REG(9, 9, 0); pc += 4;             /* guard = base + size/2 - 4 */
    *c++ = A_STR(8, 9, 0); pc += 4;                 /* write guard */
    *c++ = A_SUB_IMM(1, 0, 4); pc += 4;             /* addr = base + size - 4 */
    *c++ = A_ADD_REG(1, 1, 5); pc += 4;
    *c++ = A_STR(2, 1, 0); pc += 4;                 /* write marker */
    *c++ = A_LDR(3, 1, 0); pc += 4;                 /* read marker back */
    *c++ = A_CMP_R(3, 2); pc += 4;
    int i_probe_fail = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_LDR(3, 9, 0); pc += 4;                 /* read guard back */
    *c++ = A_CMP_R(3, 8); pc += 4;
    int i_guard_fail = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_MOV_REG(4, 5); pc += 4;                /* success: r4 = candidate size */
    uint32_t probe_fail = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4; /* the loop-back branch */
    int i_probe_next = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    rom[i_probe_fail] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_probe_fail * 4, probe_fail);
    rom[i_guard_fail] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_guard_fail * 4, probe_fail);
    rom[i_probe_next] = A_B(ROM_BASE_ADDR + (uint32_t)i_probe_next * 4, probe_loop);
    uint32_t probe_done = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    rom[i_probe_done] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_probe_done * 4, probe_done);

    /* Program CAM words for detected_size / 32K pages, minus the one physical
     * page we deliberately leave unused (physical page 0 keeps the ROM window
     * decoded in emulators that model it). */
    *c++ = A_MOV_REG(5, 4); pc += 4;                /* r5 = detected size */
    *c++ = A_LSR_IMM(5, 5, 15); pc += 4;            /* r5 = physical pages */
    *c++ = A_SUBS_IMM(5, 5, 1); pc += 4;            /* r5 = usable logical pages */
    int i_cam_ptr = (int)(c - rom); *c++ = A_ADD_IMM(6, 15, 0); pc += 4; /* patch: CAM table */
    *c++ = A_MOV_IMM(7, 0x38); pc += 4;
    *c++ = A_MOV_LSL(7, 7, 20); pc += 4;            /* r7 = ROM/CAM window */
    *c++ = A_CMP_IMM(5, 0); pc += 4;
    int i_cam_done = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    uint32_t cam_loop = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_LDR_POST(0, 6, 4); pc += 4;   /* r0 = encoded CAM word */
    *c++ = A_ORR_REG(0, 0, 7); pc += 4;    /* address = 0x03800000 | word */
    *c++ = A_STR(0, 0, 0); pc += 4;        /* CAM write (data bus ignored) */
    *c++ = A_SUBS_IMM(5, 5, 1); pc += 4;
    *c++ = A_BNE(pc, cam_loop); pc += 4;
    uint32_t cam_done = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    rom[i_cam_done] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_cam_done * 4, cam_done);

    /* Zero all CAM-mapped RAM through the new logical mapping. */
    *c++ = A_MOV_IMM(0, 0); pc += 4;
    *c++ = A_MOV_IMM(1, 0); pc += 4;
    *c++ = A_MOV_IMM(2, 0); pc += 4;
    *c++ = A_MOV_IMM(3, 0); pc += 4;
    *c++ = A_MOV_IMM(5, 0); pc += 4;                /* logical dest */
    *c++ = A_SUB_IMM(6, 4, 0x8000); pc += 4;        /* skip the unused last page */
    *c++ = A_LSR_IMM(6, 6, 4); pc += 4;             /* 16-byte blocks */
    uint32_t zero_loop = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_STMIA(5, 0x0f); pc += 4;
    *c++ = A_SUBS_IMM(6, 6, 1); pc += 4;
    *c++ = A_BNE(pc, zero_loop); pc += 4;

    /* Publish detected size in low RAM (zero-page word at 0x20). */
    *c++ = A_MOV_IMM(7, 0x20); pc += 4;
    *c++ = A_STR(4, 7, 0); pc += 4;

    /* Stage 1 complete: continue to Stage 2 (branch patched below). */
    int i_stage2_branch = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;

    /* Literal pools emitted after all Stage 1 code. */
    uint32_t marker_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = 0x5a5aa55au; pc += 4;
    uint32_t guard_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = 0xa55a5aa5u; pc += 4;
    uint32_t sizes_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    static const uint32_t r2_sizes[] = {
        0x00080000u, 0x00100000u, 0x00200000u, 0x00400000u, 0x00800000u, 0xffffffffu
    };
    for (unsigned i = 0; i < sizeof r2_sizes / sizeof r2_sizes[0]; i++) {
        *c++ = r2_sizes[i]; pc += 4;
    }
    uint32_t cam_table_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    for (uint32_t p = 0; p < 256; p++) {
        *c++ = r2_cam_word(p, p + 1); pc += 4;
    }
    *c++ = 0xffffffffu; pc += 4;

    rom[i_marker] = A_LDR(2, 15, marker_pc - (ROM_BASE_ADDR + (uint32_t)i_marker * 4 + 8));
    rom[i_guard]  = A_LDR(8, 15, guard_pc - (ROM_BASE_ADDR + (uint32_t)i_guard * 4 + 8));
    rom[i_sizes]  = A_ADD_IMM(6, 15, sizes_pc - (ROM_BASE_ADDR + (uint32_t)i_sizes * 4 + 8));
    rom[i_cam_ptr] = A_ADD_IMM(6, 15, cam_table_pc - (ROM_BASE_ADDR + (uint32_t)i_cam_ptr * 4 + 8));

    /* ---------------- Stage 2: kernel-init side effects ----------------
     * Clean-room reimplementation of the observable hardware effects from
     * ROM200's Stage 2.  The original performs IOC setup, a CMOS/keyboard
     * poll, low-RAM initialisation, vector-table setup and a large memory
     * zeroing pass.  We reproduce the side effects with safe logical
     * addresses that are guaranteed mapped by our Stage 1 CAM table.
     */
    uint32_t stage2_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    rom[i_stage2_branch] = A_B(ROM_BASE_ADDR + (uint32_t)i_stage2_branch * 4, stage2_pc);
    pc = stage2_pc;   /* CAM table words were emitted without advancing pc */

    /* IOC setup: monitor type / control registers. */
    *c++ = A_MOV_IMM(12, R2_IOC_BASE); pc += 4;       /* ip = IOC base */
    *c++ = A_MOV_IMM(0, 1); pc += 4;
    *c++ = A_STRB(0, 12, 0x70); pc += 4;              /* T3 latch low */
    *c++ = A_MOV_IMM(0, 0); pc += 4;
    *c++ = A_STRB(0, 12, 0x74); pc += 4;
    *c++ = A_STRB(0, 12, 0x78); pc += 4;
    *c++ = A_STRB(0, 12, 0x00); pc += 4;              /* IOC CONTROL = 0 */

    /* Wait for IOC IRQ status B bit 0x40 (KART transmit empty). */
    *c++ = A_LDRB(10, 12, 0x20); pc += 4;             /* r10 = IRQ status B */
    *c++ = A_TST_IMM(10, 0x40); pc += 4;
    int i_s2_poll = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    uint32_t s2_poll_done = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    rom[i_s2_poll] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_s2_poll * 4, s2_poll_done);

    /* Restore IOC CONTROL and clear low-RAM header words. */
    *c++ = A_MOV_IMM(0, 0xff); pc += 4;
    *c++ = A_STRB(0, 12, 0x00); pc += 4;
    *c++ = A_MOV_IMM(0, 0); pc += 4;                  /* r0 = logical 0 */
    *c++ = A_MOV_IMM(1, 0); pc += 4;                  /* r1 = 0 (zero value) */
    *c++ = A_STRB(1, 0, 1); pc += 4;
    *c++ = A_STRB(1, 0, 2); pc += 4;
    *c++ = A_STRB(1, 0, 3); pc += 4;
    *c++ = A_STR(1, 0, 4); pc += 4;
    *c++ = A_STR(1, 0, 8); pc += 4;

    /* Copy the first 8 ROM words into logical 0..0x1c (vector table). */
    *c++ = A_MOV_IMM(0, ROM_BASE_ADDR); pc += 4;      /* source = ROM base */
    *c++ = A_MOV_IMM(1, 0); pc += 4;                  /* dest = logical 0 */
    *c++ = A_MOV_IMM(3, 8); pc += 4;                  /* 8 words */
    uint32_t s2_vec_loop = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_LDR_POST(2, 0, 4); pc += 4;
    *c++ = A_STR_POST(2, 1, 4); pc += 4;
    *c++ = A_SUBS_IMM(3, 3, 1); pc += 4;
    *c++ = A_BNE(pc, s2_vec_loop); pc += 4;

    /* Write the MEMC control word to the zero-page system variable at 0x114. */
    int i_s2_memc_lit = (int)(c - rom); *c++ = A_LDR(2, 15, 0); pc += 4; /* patched */
    *c++ = A_STR(2, 1, 0x114); pc += 4;
    *c++ = A_MOV_IMM(2, 0); pc += 4;
    *c++ = A_STR(2, 1, 0x110); pc += 4;

    /* Set a stack pointer inside mapped logical RAM. */
    *c++ = A_MOV_IMM(13, 0x8000); pc += 4;           /* sp = 0x00008000 */

    /* Zero 4 KiB of logical RAM at 0x00001000 (workspace clear). */
    *c++ = A_MOV_IMM(0, 0); pc += 4;
    *c++ = A_MOV_IMM(1, 0); pc += 4;
    *c++ = A_MOV_IMM(2, 0); pc += 4;
    *c++ = A_MOV_IMM(3, 0); pc += 4;
    *c++ = A_MOV_IMM(4, 0x1000); pc += 4;            /* r4 = logical dest */
    *c++ = A_MOV_IMM(5, 0x100); pc += 4;             /* 256 iterations */
    uint32_t s2_zero_loop = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_STMIA(4, 0x0f); pc += 4;
    *c++ = A_SUBS_IMM(5, 5, 1); pc += 4;
    *c++ = A_BNE(pc, s2_zero_loop); pc += 4;

    /* Stage 2 complete: continue to Stage 3 (patched below). */
    int i_stage3_branch = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;

    /* Literal pool for Stage 2. */
    uint32_t s2_lit_memc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4; *c++ = R2_MEMC_CTRL; pc += 4;
    rom[i_s2_memc_lit] = A_LDR(2, 15, s2_lit_memc - (ROM_BASE_ADDR + (uint32_t)i_s2_memc_lit * 4 + 8));

    /* ---------------- Stage 3: real-mode/minimal kernel stub ----------------
     * Reproduces the next shape of ROM200 boot: switch to physical ROM
     * addressing, set up ROM/RAM physical pointers and a small IOC-driven
     * timer wait, then settle.  This is not the Acorn kernel; it only keeps
     * the synthetic boot sequence moving forward through a recognisable
     * hardware state.
     */
    uint32_t stage3_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    rom[i_stage3_branch] = A_B(ROM_BASE_ADDR + (uint32_t)i_stage3_branch * 4, stage3_pc);

    /* MEMC control: keep the boot ROM window mapped while we set up pointers.
     * We deliberately leave OS mode enabled here; disabling it would unmap
     * 0x03800000 and break instruction fetch in some emulators. */
    int i_s3_memc_lit = (int)(c - rom); *c++ = A_LDR(0, 15, 0); pc += 4;
    *c++ = A_STR(0, 0, 0); pc += 4;

    /* Zero the physical low-RAM header via physical address 0x02000000. */
    *c++ = A_MOV_IMM(0, 0x02000000u); pc += 4;
    *c++ = A_MOV_IMM(1, 0); pc += 4;
    *c++ = A_MOV_IMM(2, 0); pc += 4;
    *c++ = A_MOV_IMM(3, 0); pc += 4;
    *c++ = A_ADD_IMM(4, 0, 4); pc += 4;               /* r4 = 0x02000004 */
    *c++ = A_STMIA(4, 0x0f); pc += 4;

    /* Physical ROM pointers at logical zero-page offsets 0x8c4, 0x300, 0x304. */
    *c++ = A_MOV_IMM(0, 0x02000000u); pc += 4;
    *c++ = A_MOV_IMM(1, 0x02000000u); pc += 4;
    *c++ = A_STR(1, 0, 0x8c4); pc += 4;
    *c++ = A_STR(1, 0, 0x300); pc += 4;
    *c++ = A_STR(1, 0, 0x304); pc += 4;

    /* IOC timer wait: latch T1 = 0x4e20, start it, poll status until expired. */
    *c++ = A_MOV_IMM(12, R2_IOC_BASE); pc += 4;
    int i_s3_timer = (int)(c - rom); *c++ = A_LDR(2, 15, 0); pc += 4;
    *c++ = A_STRB(2, 12, 0x50); pc += 4;
    *c++ = A_LSR_IMM(2, 2, 8); pc += 4;
    *c++ = A_STRB(2, 12, 0x54); pc += 4;
    *c++ = A_MOV_IMM(2, 0); pc += 4;
    *c++ = A_STRB(2, 12, 0x58); pc += 4;
    *c++ = A_LDRB(2, 12, 0x20); pc += 4;
    *c++ = A_TST_IMM(2, 0x40); pc += 4;
    int i_s3_wait = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    uint32_t s3_wait_done = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    rom[i_s3_wait] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_s3_wait * 4, s3_wait_done);

    /* Stage 3 complete: continue to Stage 5. */
    int i_stage5_branch = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;

    /* Literal pool for Stage 3. */
    uint32_t s3_lit_memc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = R2_MEMC_CTRL; pc += 4;  /* keep ROM window mapped (OS mode set) */
    uint32_t s3_lit_timer = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = R2_TIMER_LATCH; pc += 4;
    rom[i_s3_memc_lit] = A_LDR(0, 15, s3_lit_memc - (ROM_BASE_ADDR + (uint32_t)i_s3_memc_lit * 4 + 8));
    rom[i_s3_timer] = A_LDR(2, 15, s3_lit_timer - (ROM_BASE_ADDR + (uint32_t)i_s3_timer * 4 + 8));

    /* ---------------- Stage 5: vectors, first SWI and first IRQ ----------------
     * Clean-room forward motion from the kernel-init stub: install minimal
     * SWI/IRQ vectors in the copied vector table, exercise the IRQ path once
     * from privileged mode, take one user-mode turn via SWI 0, then settle in
     * USR mode.  This follows the oracle's broad boot shape (vector
     * installation, exception dispatch, a user-mode switch) without
     * reproducing any ROM200 instruction sequence.  Hardware IRQs stay masked
     * so Arculator's level-sensitive timer IRQ cannot storm the boot.
     *
     * Zero-page state published for tests:
     *   0x50  stage magic (0x53475435)
     *   0x54  SWI count
     *   0x58  last SWI number
     *   0x5c  IRQ count
     *   0x60  user-mode marker (0x55)
     */
    uint32_t adfs_map_compact_pc; /* forward */
    uint32_t adfs_resolve_pc;     /* forward */
    uint32_t adfs_append_pc;      /* forward: OS_File 7 */
    uint32_t relocate_ws_pc;      /* forward: workspace descriptor pass */
    uint32_t servicecall_pc;      /* forward: service call dispatch */
    uint32_t adfs_read_dir_pc;    /* forward */
    /* BL fixups: CLI code emitted before the ADFS routine addresses are
     * known records the instruction index here; patched once assigned. */
    int bl_fix_idx[16];
    uint32_t *bl_fix_target[16];
    int n_bl_fix = 0;
#define BL_FWD(var) do { \
        bl_fix_idx[n_bl_fix] = (int)(c - rom); \
        bl_fix_target[n_bl_fix] = &(var); \
        n_bl_fix++; \
        *c++ = A_BL(pc, 0); pc += 4; \
    } while (0)
    uint32_t stage5_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    rom[i_stage5_branch] = A_B(ROM_BASE_ADDR + (uint32_t)i_stage5_branch * 4, stage5_pc);
    pc = stage5_pc;

    /* Program the visible VIDC mode before entering USR mode. */
    emit_video_setup(&c, &pc, R2_VIDEO_TABLE_OFF, R2_FILL_TABLE_OFF);

    /* Clear the Stage 5 state block.  Use the physical RAM base: logical
     * page 0 may still be ROM-latched, in which case logical writes drop. */
    *c++ = A_MOV_IMM(0, 0x02000000u); pc += 4;       /* physical RAM base */
    *c++ = A_MOV_IMM(1, 0); pc += 4;                 /* zero */
    *c++ = A_STR(1, 0, 0x50); pc += 4;
    *c++ = A_STR(1, 0, 0x54); pc += 4;
    *c++ = A_STR(1, 0, 0x58); pc += 4;
    *c++ = A_STR(1, 0, 0x5c); pc += 4;
    *c++ = A_STR(1, 0, 0x60); pc += 4;
    *c++ = A_STR(1, 0, 0x70); pc += 4;
    *c++ = A_MOV_IMM(1, 32); pc += 4;
    *c++ = A_STR(1, 0, 0x74); pc += 4;

    /* Publish the Stage 5 magic before entering USR mode. */
    *c++ = A_MOV_IMM(1, 0x53); pc += 4;
    *c++ = A_MOV_LSL(1, 1, 24); pc += 4;
    *c++ = A_MOV_IMM(2, 0x47); pc += 4;
    *c++ = A_MOV_LSL(2, 2, 16); pc += 4;
    *c++ = A_ORR_REG(1, 1, 2); pc += 4;
    *c++ = A_MOV_IMM(2, 0x54); pc += 4;
    *c++ = A_MOV_LSL(2, 2, 8); pc += 4;
    *c++ = A_ORR_REG(1, 1, 2); pc += 4;
    *c++ = A_ORR_IMM(1, 1, 0x35); pc += 4;
    *c++ = A_MOV_IMM(2, 0x02000000u); pc += 4;
    *c++ = A_STR(1, 2, 0x50); pc += 4;

    /* Install the exception vectors directly into logical low RAM.  Stage 2
     * attempts to copy them from logical 0x03800000, but Arculator's data
     * mapping of that window does not return the ROM image, so the copied
     * vectors are zero there.  Writing them here makes SWI/IRQ delivery work
     * in both emulators. */
    *c++ = A_MOV_IMM(2, 0x02000000u); pc += 4;       /* physical RAM base */
    *c++ = A_B(pc, pc + 8); pc += 4;
    int i_vec08_lit = (int)(c - rom); *c++ = 0; pc += 4;
    *c++ = 0xE51F100Cu; pc += 4;                     /* ldr r1,[pc,#-12] */
    *c++ = A_STR(1, 2, 0x08); pc += 4;
    *c++ = A_B(pc, pc + 8); pc += 4;
    int i_vec0c_lit = (int)(c - rom); *c++ = 0; pc += 4;
    *c++ = 0xE51F100Cu; pc += 4;
    *c++ = A_STR(1, 2, 0x0c); pc += 4;
    *c++ = A_B(pc, pc + 8); pc += 4;
    int i_vec18_lit = (int)(c - rom); *c++ = 0; pc += 4;
    *c++ = 0xE51F100Cu; pc += 4;
    *c++ = A_STR(1, 2, 0x18); pc += 4;
    *c++ = A_B(pc, pc + 8); pc += 4;
    int i_vec1c_lit = (int)(c - rom); *c++ = 0; pc += 4;
    *c++ = 0xE51F100Cu; pc += 4;
    *c++ = A_STR(1, 2, 0x1c); pc += 4;

    /* Ack any timer-0 interrupt left over from earlier setup and keep IRQ A
     * masked.  The IRQ handler is exercised once by a direct call below, so
     * the deterministic test does not depend on a level-sensitive IRQ line. */
    *c++ = A_MOV_IMM(12, R2_IOC_BASE); pc += 4;
    *c++ = A_MOV_IMM(1, 0x20); pc += 4;
    *c++ = A_STRB(1, 12, 0x14); pc += 4;             /* ack IRQ A timer 0 */
    *c++ = A_MOV_IMM(1, 0); pc += 4;
    *c++ = A_STRB(1, 12, 0x18); pc += 4;             /* IRQ mask A = none */

    /* Exercise the IRQ path once via a deterministic privileged call. */
    *c++ = A_MOV_IMM(12, R2_IOC_BASE); pc += 4;
    *c++ = A_MOV_IMM(1, 0x80); pc += 4;
    *c++ = A_MOV_IMM(1, 0x16); pc += 4;
    *c++ = A_MOV_LSL(1, 1, 8); pc += 4;
    *c++ = A_ADD_IMM(1, 1, 0xC0); pc += 4;
    *c++ = A_MOV_IMM(2, 2); pc += 4;
    *c++ = A_STRB(2, 1, 0); pc += 4;                 /* escape enabled, clear */
    *c++ = A_STRB(1, 12, 0x28); pc += 4;             /* enable KART IRQ B */
    int i_irq_call = (int)(c - rom); *c++ = A_BL(pc, 0); pc += 4;

    /* Enter USR mode with MOVS pc,rn and a full 26-bit PSR literal.  Unlike
     * TEQP, this form reloads the pipeline on both SOPHIE and Arculator.
     * Arculator adds 4 to the operand before refilling while SOPHIE branches
     * to the operand directly, so the operand encodes usr_pc-4 and a NOP sits
     * at that address: Arculator jumps past it, SOPHIE executes it and falls
     * through.  The CPSR literal lives in the pool after the handlers. */
    *c++ = A_B(pc, pc + 8); pc += 4;
    int i_s5_psr_lit = (int)(c - rom); *c++ = 0; pc += 4;
    *c++ = 0xE51F000Cu; pc += 4;                     /* ldr r0,[pc,#-12] */
    *c++ = 0xE1A0E000u; pc += 4;                     /* r14 = CPSR image */
    *c++ = A_MOVS_PC(14); pc += 4;                   /* CPSR := r14, branch */
    *c++ = 0xE1A00000u; pc += 4;                     /* NOP at operand target */
    uint32_t usr_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;

    /* Publish the initial VDU variable block at 0x780. */
    *c++ = A_MOV_IMM(4, 0x78);      pc += 4;
    *c++ = A_MOV_LSL(4, 4, 4);      pc += 4;   /* 0x780 */
    *c++ = A_MOV_IMM(0, 80);        pc += 4;
    *c++ = A_STR(0, 4, 0);          pc += 4;   /* columns */
    *c++ = A_MOV_IMM(0, 32);        pc += 4;
    *c++ = A_STR(0, 4, 4);          pc += 4;   /* rows */
    *c++ = A_MOV_IMM(0, 0);         pc += 4;
    *c++ = A_STR(0, 4, 8);          pc += 4;   /* window left */
    *c++ = A_MOV_IMM(0, 31);        pc += 4;
    *c++ = A_STR(0, 4, 12);         pc += 4;   /* window bottom */
    *c++ = A_MOV_IMM(0, 79);        pc += 4;
    *c++ = A_STR(0, 4, 16);         pc += 4;   /* window right */
    *c++ = A_MOV_IMM(0, 0);         pc += 4;
    *c++ = A_STR(0, 4, 20);         pc += 4;   /* window top */
    *c++ = A_STR(0, 4, 24);         pc += 4;   /* cursor x */
    *c++ = A_STR(0, 4, 28);         pc += 4;   /* cursor y */
    *c++ = A_MOV_IMM(0, 2);         pc += 4;
    *c++ = A_MOV_LSL(0, 0, 24);     pc += 4;
    *c++ = A_STR(0, 4, 32);         pc += 4;   /* screen base */
    *c++ = A_MOV_IMM(0, 0);         pc += 4;
    *c++ = A_STR(0, 4, 36);         pc += 4;   /* mode */
    *c++ = A_MOV_IMM(0, 80);        pc += 4;
    *c++ = A_STR(0, 4, 40);         pc += 4;   /* bytes per row */
    *c++ = A_MOV_IMM(0, 0);         pc += 4;
    *c++ = A_STR(0, 4, 44);         pc += 4;   /* bytes per pixel */
    *c++ = A_MOV_IMM(0, 20480);     pc += 4;
    *c++ = A_STR(0, 4, 48);         pc += 4;   /* screen size */
    *c++ = A_MOV_IMM(0, 640);       pc += 4;
    *c++ = A_STR(0, 4, 52);         pc += 4;   /* x pixels */
    *c++ = A_MOV_IMM(0, 256);       pc += 4;
    *c++ = A_STR(0, 4, 56);         pc += 4;   /* y pixels */
    *c++ = A_MOV_IMM(0, 1);         pc += 4;
    *c++ = A_STR(0, 4, 0x44);       pc += 4;   /* foreground */
    *c++ = A_MOV_IMM(0, 0);         pc += 4;
    *c++ = A_STR(0, 4, 0x50);       pc += 4;   /* VDU pending */

    /* Seed the software RTC: 2026-01-01 in centiseconds since 1900. */
    *c++ = A_MOV_IMM(4, 0xC0);      pc += 4;
    *c++ = A_MOV_LSL(4, 4, 4);      pc += 4;   /* 0xC00 */
    *c++ = A_MOV_IMM(0, 0);         pc += 4;
    *c++ = A_STRB(0, 4, 0);         pc += 4;
    *c++ = A_MOV_IMM(0, 0xAE);      pc += 4;
    *c++ = A_STRB(0, 4, 1);         pc += 4;
    *c++ = A_MOV_IMM(0, 0x15);      pc += 4;
    *c++ = A_STRB(0, 4, 2);         pc += 4;
    *c++ = A_MOV_IMM(0, 0x94);      pc += 4;
    *c++ = A_STRB(0, 4, 3);         pc += 4;
    *c++ = A_MOV_IMM(0, 0x5C);      pc += 4;
    *c++ = A_STRB(0, 4, 4);         pc += 4;

    /* Initialise the logical -> physical palette map to identity. */
    *c++ = A_MOV_IMM(4, 0x1B);       pc += 4;
    *c++ = A_MOV_LSL(4, 4, 8);       pc += 4;   /* 0x1B00 */
    *c++ = A_ADD_IMM(4, 4, 0x80);    pc += 4;   /* 0x1B80 */
    *c++ = A_MOV_IMM(0, 0);          pc += 4;
    *c++ = A_MOV_IMM(1, 16);         pc += 4;
    uint32_t pal_init_loop = pc;
    *c++ = A_STRB_POST(0, 4, 1);     pc += 4;
    *c++ = A_ADD_IMM(0, 0, 1);       pc += 4;
    *c++ = A_SUBS_IMM(1, 1, 1);      pc += 4;
    *c++ = A_BNE(pc, pal_init_loop); pc += 4;

    /* Seed a 256-byte CMOS RAM file with the *Configure defaults; the clock
     * registers mirror the seeded date so a raw read is self-consistent. */
    *c++ = A_MOV_IMM(4, 0xD0);      pc += 4;
    *c++ = A_MOV_LSL(4, 4, 4);      pc += 4;   /* 0xD00 */
    *c++ = A_MOV_IMM(0, 0x00);      pc += 4;
    *c++ = A_STRB(0, 4, 0x01);      pc += 4;   /* hundredths */
    *c++ = A_STRB(0, 4, 0x02);      pc += 4;   /* seconds */
    *c++ = A_STRB(0, 4, 0x03);      pc += 4;   /* minutes */
    *c++ = A_STRB(0, 4, 0x04);      pc += 4;   /* hours */
    *c++ = A_MOV_IMM(0, 0x81);      pc += 4;
    *c++ = A_STRB(0, 4, 0x05);      pc += 4;   /* year 2, day 1 */
    *c++ = A_MOV_IMM(0, 0x21);      pc += 4;
    *c++ = A_STRB(0, 4, 0x06);      pc += 4;   /* weekday 1, month 1 */
    *c++ = A_MOV_IMM(0, 0x20);      pc += 4;
    *c++ = A_STRB(0, 4, 0x30);      pc += 4;   /* Autoboot */
    *c++ = A_MOV_IMM(0, 0x01);      pc += 4;
    *c++ = A_STRB(0, 4, 0x36);      pc += 4;
    *c++ = A_MOV_IMM(0, 0x17);      pc += 4;
    *c++ = A_STRB(0, 4, 0x45);      pc += 4;
    *c++ = A_MOV_IMM(0, 0x90);      pc += 4;
    *c++ = A_STRB(0, 4, 0x50);      pc += 4;
    *c++ = A_MOV_IMM(0, 0x24);      pc += 4;
    *c++ = A_STRB(0, 4, 0xB4);      pc += 4;
    *c++ = A_MOV_IMM(0, 0x01);      pc += 4;
    *c++ = A_STRB(0, 4, 0xC7);      pc += 4;   /* one floppy */
    *c++ = A_MOV_IMM(0, 0x08);      pc += 4;
    *c++ = A_STRB(0, 4, 0xD0);      pc += 4;

    /* Copy the ROM console glyphs into a 224-cell RAM font at 0x9400 so
     * VDU 23 can redefine characters. The first 64 cells hold the ROM
     * glyphs; the rest are blank. */
    *c++ = A_MOV_IMM(5, 0x38);       pc += 4;
    *c++ = A_MOV_LSL(5, 5, 20);      pc += 4;
    *c++ = A_ADD_IMM(5, 5, 0x070000);pc += 4;
    *c++ = A_ADD_IMM(5, 5, 0x000200);pc += 4;   /* 0x03870200 */
    *c++ = A_MOV_IMM(4, 0x94);       pc += 4;
    *c++ = A_MOV_LSL(4, 4, 8);       pc += 4;   /* 0x9400 */
    *c++ = A_MOV_IMM(6, 224);        pc += 4;
    *c++ = A_MOV_IMM(0, 0);          pc += 4;
    *c++ = A_MOV_IMM(1, 0);          pc += 4;
    uint32_t font_zero_loop = pc;
    *c++ = A_STMIA(4, 0x0003);       pc += 4;
    *c++ = A_SUBS_IMM(6, 6, 1);      pc += 4;
    *c++ = A_BNE(pc, font_zero_loop);pc += 4;
    *c++ = A_MOV_IMM(4, 0x94);       pc += 4;
    *c++ = A_MOV_LSL(4, 4, 8);       pc += 4;   /* 0x9400 */
    *c++ = A_MOV_IMM(6, 64);         pc += 4;
    uint32_t font_copy_loop = pc;
    *c++ = A_LDMIA(5, 0x0003);       pc += 4;
    *c++ = A_STMIA(4, 0x0003);       pc += 4;
    *c++ = A_SUBS_IMM(6, 6, 1);      pc += 4;
    *c++ = A_BNE(pc, font_copy_loop);pc += 4;

    /* The first user-mode turn: set a user stack, write a marker through the
     * logical RAM mapping, then issue SWI 0 for each byte of the banner. */
    *c++ = A_MOV_IMM(13, 0x9000); pc += 4;
    *c++ = A_MOV_IMM(1, 0x55); pc += 4;
    *c++ = A_MOV_IMM(2, 0x02000000u); pc += 4;
    *c++ = A_STR(1, 2, 0x60); pc += 4;
    *c++ = A_MOV_IMM(4, 0x38); pc += 4;
    *c++ = A_MOV_LSL(4, 4, 20); pc += 4;
    *c++ = A_ADD_IMM(4, 4, R2_BANNER_OFF & 0xFF0000u); pc += 4;
    *c++ = A_ADD_IMM(4, 4, R2_BANNER_OFF & 0xFF00u); pc += 4;
    *c++ = A_ADD_IMM(4, 4, R2_BANNER_OFF & 0xFFu); pc += 4;
    uint32_t banner_loop = pc;
    *c++ = A_LDRB(0, 4, 0);         pc += 4;
    *c++ = A_CMP_IMM(0, 0);         pc += 4;
    int i_banner_done = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_MOV_IMM(12, 0);        pc += 4;
    *c++ = A_SWI(0);                pc += 4;
    *c++ = A_ADD_IMM(4, 4, 1);      pc += 4;
    *c++ = A_B(pc, banner_loop);    pc += 4;
    uint32_t banner_done = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    rom[i_banner_done] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_banner_done * 4, banner_done);
    *c++ = A_MOV_IMM(12, 3);        pc += 4;
    *c++ = A_SWI(3);                pc += 4;   /* OS_NewLine */

    /* Boot probes for backlog items B04/B05/C03; results stored at 0x100+.
     * r4 = 0x100 marker base and r5 = 0x5000 scratch survive SWI calls. */
    *c++ = A_MOV_IMM(4, 0x02);      pc += 4;
    *c++ = A_MOV_LSL(4, 4, 24);     pc += 4;   /* r4 = 0x02000000 physical RAM */
    *c++ = A_ADD_IMM(4, 4, 0x100);  pc += 4;   /* marker base phys 0x02000100 */
    *c++ = A_MOV_IMM(5, 0x02);      pc += 4;
    *c++ = A_MOV_LSL(5, 5, 24);     pc += 4;
    *c++ = A_ADD_IMM(5, 5, 0x50);   pc += 4;
    *c++ = A_MOV_LSL(5, 5, 8);      pc += 4;   /* r5 = phys 0x02005000 */

    /* B04: escape pending flag via OS_Byte 125/124/229 and SWI 44. */
    *c++ = A_MOV_IMM(0, 125);       pc += 4;
    *c++ = A_MOV_IMM(12, 6);        pc += 4;
    *c++ = A_SWI(6);                pc += 4;   /* OS_Byte 125: set escape */
    *c++ = A_MOV_IMM(12, 44);       pc += 4;
    *c++ = A_SWI(44);               pc += 4;   /* OS_ReadEscapeState -> r0 */
    *c++ = A_STRB(0, 4, 0);         pc += 4;   /* marker[0x100] */
    *c++ = A_MOV_IMM(0, 229);       pc += 4;
    *c++ = A_MOV_IMM(12, 6);        pc += 4;
    *c++ = A_SWI(6);                pc += 4;   /* OS_Byte 229: read escape */
    *c++ = A_STRB(1, 4, 1);         pc += 4;   /* marker[0x101] */
    *c++ = A_MOV_IMM(0, 124);       pc += 4;
    *c++ = A_MOV_IMM(12, 6);        pc += 4;
    *c++ = A_SWI(6);                pc += 4;   /* OS_Byte 124: clear escape */
    *c++ = A_MOV_IMM(0, 229);       pc += 4;
    *c++ = A_MOV_IMM(12, 6);        pc += 4;
    *c++ = A_SWI(6);                pc += 4;
    *c++ = A_STRB(1, 4, 2);         pc += 4;   /* marker[0x102] */
    /* B04 tail: ReadEscapeState carry mirror at 0x16C4, IntOff/IntOn mask
     * at 0x16C8 (SWI 43/45). */
    *c++ = A_MOV_IMM(0, 125);       pc += 4;
    *c++ = A_MOV_IMM(12, 6);        pc += 4;
    *c++ = A_SWI(6);                pc += 4;   /* set escape */
    *c++ = A_MOV_IMM(12, 44);       pc += 4;
    *c++ = A_SWI(44);               pc += 4;   /* OS_ReadEscapeState -> r0 */
    *c++ = A_STRB(0, 4, 0x20);      pc += 4;   /* marker[0x120] = pending */
    *c++ = A_MOV_IMM(6, 0x16);      pc += 4;
    *c++ = A_MOV_LSL(6, 6, 8);      pc += 4;
    *c++ = A_ADD_IMM(6, 6, 0xC4);   pc += 4;   /* r6 = 0x16C4 */
    *c++ = A_LDRB(0, 6, 0);         pc += 4;
    *c++ = A_STRB(0, 4, 0x24);      pc += 4;   /* marker[0x124] = carry mirror */
    *c++ = A_MOV_IMM(12, 43);       pc += 4;
    *c++ = A_SWI(43);               pc += 4;   /* OS_IntOff */
    *c++ = A_ADD_IMM(6, 6, 4);      pc += 4;   /* r6 = 0x16C8 */
    *c++ = A_LDRB(0, 6, 0);         pc += 4;
    *c++ = A_STRB(0, 4, 0x28);      pc += 4;   /* marker[0x128] = mask after IntOff */
    *c++ = A_MOV_IMM(12, 45);       pc += 4;
    *c++ = A_SWI(45);               pc += 4;   /* OS_IntOn */
    *c++ = A_LDRB(0, 6, 0);         pc += 4;
    *c++ = A_STRB(0, 4, 0x2C);      pc += 4;   /* marker[0x12C] = mask after IntOn */
    *c++ = A_MOV_IMM(0, 124);       pc += 4;
    *c++ = A_MOV_IMM(12, 6);        pc += 4;
    *c++ = A_SWI(6);                pc += 4;   /* clear escape */

    /* B05: OS_ReadUnsigned (SWI 21) on "1234" base 10, plus bad bases. */
    *c++ = A_MOV_IMM(0, '1');       pc += 4;
    *c++ = A_STRB(0, 5, 0);         pc += 4;
    *c++ = A_MOV_IMM(0, '2');       pc += 4;
    *c++ = A_STRB(0, 5, 1);         pc += 4;
    *c++ = A_MOV_IMM(0, '3');       pc += 4;
    *c++ = A_STRB(0, 5, 2);         pc += 4;
    *c++ = A_MOV_IMM(0, '4');       pc += 4;
    *c++ = A_STRB(0, 5, 3);         pc += 4;
    *c++ = A_MOV_IMM(0, 0);         pc += 4;
    *c++ = A_STRB(0, 5, 4);         pc += 4;
    *c++ = A_MOV_IMM(0, 10);        pc += 4;   /* base 10 */
    *c++ = A_MOV_REG(1, 5);         pc += 4;
    *c++ = A_MOV_IMM(12, 21);       pc += 4;
    *c++ = A_SWI(21);               pc += 4;   /* OS_ReadUnsigned */
    *c++ = A_STR(2, 4, 4);          pc += 4;   /* marker[0x104] = value */
    *c++ = A_LDRB(0, 1, 0);         pc += 4;   /* terminator char */
    *c++ = A_STRB(0, 4, 8);         pc += 4;   /* marker[0x108] */
    *c++ = A_MOV_IMM(0, 1);         pc += 4;   /* invalid base 1 */
    *c++ = A_MOV_REG(1, 5);         pc += 4;
    *c++ = A_MOV_IMM(12, 21);       pc += 4;
    *c++ = A_SWI(21);               pc += 4;
    *c++ = A_STR(2, 4, 12);         pc += 4;   /* marker[0x10C] */
    *c++ = A_MOV_IMM(0, 37);        pc += 4;   /* invalid base 37 */
    *c++ = A_MOV_REG(1, 5);         pc += 4;
    *c++ = A_MOV_IMM(12, 21);       pc += 4;
    *c++ = A_SWI(21);               pc += 4;
    *c++ = A_STR(2, 4, 16);         pc += 4;   /* marker[0x110] */
    /* B05 tail: R0 flag bits on exit - plain "1234" base 10 -> base only,
     * empty string -> bit 30 (terminator), "1A" base 10 -> bit 31 (range). */
    *c++ = A_MOV_IMM(0, 10);        pc += 4;
    *c++ = A_MOV_REG(1, 5);         pc += 4;
    *c++ = A_MOV_IMM(12, 21);       pc += 4;
    *c++ = A_SWI(21);               pc += 4;
    *c++ = A_STR(0, 4, 0x30);       pc += 4;   /* marker[0x130] */
    *c++ = A_MOV_IMM(0, 0);         pc += 4;
    *c++ = A_STRB(0, 5, 0x20);      pc += 4;   /* empty string at r5+0x20 */
    *c++ = A_MOV_IMM(0, 10);        pc += 4;
    *c++ = A_ADD_IMM(1, 5, 0x20);   pc += 4;
    *c++ = A_MOV_IMM(12, 21);       pc += 4;
    *c++ = A_SWI(21);               pc += 4;
    *c++ = A_STR(0, 4, 0x34);       pc += 4;   /* marker[0x134] */
    *c++ = A_MOV_IMM(0, '1');       pc += 4;
    *c++ = A_STRB(0, 5, 0x10);      pc += 4;
    *c++ = A_MOV_IMM(0, 'A');       pc += 4;
    *c++ = A_STRB(0, 5, 0x11);      pc += 4;
    *c++ = A_MOV_IMM(0, 0);         pc += 4;
    *c++ = A_STRB(0, 5, 0x12);      pc += 4;
    *c++ = A_MOV_IMM(0, 10);        pc += 4;
    *c++ = A_ADD_IMM(1, 5, 0x10);   pc += 4;
    *c++ = A_MOV_IMM(12, 21);       pc += 4;
    *c++ = A_SWI(21);               pc += 4;
    *c++ = A_STR(0, 4, 0x38);       pc += 4;   /* marker[0x138] */
    /* OS_ReadSysInfo (SWI 88): reason 9 -> string ptr, reason 0 -> 0.
     * r1 is the sub-reason and must be < 8 or the handler returns 0. */
    *c++ = A_MOV_IMM(0, 9);         pc += 4;
    *c++ = A_MOV_IMM(1, 0);         pc += 4;
    *c++ = A_MOV_IMM(12, 88);       pc += 4;
    *c++ = A_SWI(88);               pc += 4;
    *c++ = A_STR(0, 4, 20);         pc += 4;   /* marker[0x114] */
    *c++ = A_MOV_IMM(0, 0);         pc += 4;
    *c++ = A_MOV_IMM(1, 0);         pc += 4;
    *c++ = A_MOV_IMM(12, 88);       pc += 4;
    *c++ = A_SWI(88);               pc += 4;
    *c++ = A_STR(0, 4, 24);         pc += 4;   /* marker[0x118] */

    /* C03: OS_Byte 160 palette write/read roundtrip (logical 5 -> physical 9). */
    *c++ = A_MOV_IMM(0, 160);       pc += 4;
    *c++ = A_MOV_IMM(1, 5);         pc += 4;
    *c++ = A_MOV_IMM(2, 9);         pc += 4;
    *c++ = A_MOV_IMM(12, 6);        pc += 4;
    *c++ = A_SWI(6);                pc += 4;   /* write palette */
    *c++ = A_MOV_IMM(0, 160);       pc += 4;
    *c++ = A_MOV_IMM(1, 5);         pc += 4;
    *c++ = A_MOV_IMM(2, 0);         pc += 4;   /* r2=0: read, not write */
    *c++ = A_MOV_IMM(12, 6);        pc += 4;
    *c++ = A_SWI(6);                pc += 4;   /* read palette */
    *c++ = A_STR(2, 4, 28);         pc += 4;   /* marker[0x11C] */
    /* C03 tail: palette forms 161/162/163, CMOS moved to 164/165. */
    *c++ = A_MOV_IMM(0, 161);       pc += 4;
    *c++ = A_MOV_IMM(1, 9);         pc += 4;
    *c++ = A_MOV_IMM(2, 0xF00);     pc += 4;
    *c++ = A_MOV_IMM(12, 6);        pc += 4;
    *c++ = A_SWI(6);                pc += 4;   /* write palette entry 9 */
    *c++ = A_STR(2, 4, 0x3C);       pc += 4;   /* marker[0x13C] = old value */
    *c++ = A_MOV_IMM(0, 162);       pc += 4;
    *c++ = A_MOV_IMM(1, 9);         pc += 4;
    *c++ = A_MOV_IMM(12, 6);        pc += 4;
    *c++ = A_SWI(6);                pc += 4;   /* read palette entry 9 */
    *c++ = A_STR(2, 4, 0x40);       pc += 4;   /* marker[0x140] */
    *c++ = A_MOV_IMM(0, 163);       pc += 4;
    *c++ = A_MOV_IMM(1, 5);         pc += 4;   /* logical 5 -> physical 9 */
    *c++ = A_MOV_IMM(12, 6);        pc += 4;
    *c++ = A_SWI(6);                pc += 4;   /* read via logical map */
    *c++ = A_STR(2, 4, 0x44);       pc += 4;   /* marker[0x144] */
    *c++ = A_MOV_IMM(0, 165);       pc += 4;
    *c++ = A_MOV_IMM(1, 0x10);      pc += 4;
    *c++ = A_MOV_IMM(2, 0x55);      pc += 4;
    *c++ = A_MOV_IMM(12, 6);        pc += 4;
    *c++ = A_SWI(6);                pc += 4;   /* CMOS write at new code 165 */
    *c++ = A_MOV_IMM(0, 164);       pc += 4;
    *c++ = A_MOV_IMM(1, 0x10);      pc += 4;
    *c++ = A_MOV_IMM(12, 6);        pc += 4;
    *c++ = A_SWI(6);                pc += 4;   /* CMOS read at new code 164 */
    *c++ = A_STR(2, 4, 0x48);       pc += 4;   /* marker[0x148] */
    /* H07 stub: run the *DESKTOP command via OS_CLI; the handler sets the
     * desktop-mode flag at 0x16D0, which lands in marker[0x150]. */
    {
        static const char dk[] = "DESKTOP";
        for (unsigned k = 0; k < sizeof dk; k++) {
            *c++ = A_MOV_IMM(0, (uint8_t)dk[k]); pc += 4;
            *c++ = A_STRB(0, 5, (int)(0x30 + k)); pc += 4;
        }
    }
    *c++ = A_MOV_IMM(0, 0);         pc += 4;
    *c++ = A_STRB(0, 5, 0x37);      pc += 4;
    *c++ = A_ADD_IMM(0, 5, 0x30);   pc += 4;
    *c++ = A_MOV_IMM(12, 5);        pc += 4;
    *c++ = A_SWI(5);                pc += 4;   /* OS_CLI "DESKTOP" */
    *c++ = A_MOV_IMM(6, 0x16);      pc += 4;
    *c++ = A_MOV_LSL(6, 6, 8);      pc += 4;
    *c++ = A_ADD_IMM(6, 6, 0xD0);   pc += 4;
    *c++ = A_LDRB(0, 6, 0);         pc += 4;
    *c++ = A_STR(0, 4, 0x50);       pc += 4;   /* marker[0x150] = desktop flag */
    /* G03: *SET GTest 42, then read the variable back via OS_ReadVarVal. */
    {
        static const char sc[] = "SET GTest 42";
        for (unsigned k = 0; k < sizeof sc; k++) {
            *c++ = A_MOV_IMM(0, (uint8_t)sc[k]); pc += 4;
            *c++ = A_STRB(0, 5, (int)(0x40 + k)); pc += 4;
        }
        static const char gn[] = "GTest";
        for (unsigned k = 0; k < sizeof gn; k++) {
            *c++ = A_MOV_IMM(0, (uint8_t)gn[k]); pc += 4;
            *c++ = A_STRB(0, 5, (int)(0x60 + k)); pc += 4;
        }
        static const char er[] = "ERROR";
        for (unsigned k = 0; k < sizeof er; k++) {
            *c++ = A_MOV_IMM(0, (uint8_t)er[k]); pc += 4;
            *c++ = A_STRB(0, 5, (int)(0x58 + k)); pc += 4;
        }
    }
    *c++ = A_ADD_IMM(0, 5, 0x40);   pc += 4;
    *c++ = A_MOV_IMM(12, 5);        pc += 4;
    *c++ = A_SWI(5);                pc += 4;   /* OS_CLI "SET GTest 42" */
    *c++ = A_ADD_IMM(0, 5, 0x60);   pc += 4;   /* name "GTest" */
    *c++ = A_ADD_IMM(1, 5, 0x70);   pc += 4;   /* value buffer */
    *c++ = A_MOV_IMM(12, 22);       pc += 4;
    *c++ = A_SWI(22);               pc += 4;   /* OS_ReadVarVal */
    *c++ = A_ADD_IMM(6, 5, 0x70);   pc += 4;
    *c++ = A_LDR(0, 6, 0);          pc += 4;   /* value */
    *c++ = A_STR(0, 4, 0x54);       pc += 4;   /* marker[0x154] = 42 */
    /* G04: *ERROR must raise through the error path (count at 0x1A08). */
    *c++ = A_MOV_IMM(6, 0x1A);      pc += 4;
    *c++ = A_MOV_LSL(6, 6, 8);      pc += 4;
    *c++ = A_LDR(0, 6, 8);          pc += 4;
    *c++ = A_STR(0, 4, 0x5C);       pc += 4;   /* marker[0x15C] = before */
    *c++ = A_ADD_IMM(0, 5, 0x58);   pc += 4;
    *c++ = A_MOV_IMM(12, 5);        pc += 4;
    *c++ = A_SWI(5);                pc += 4;   /* OS_CLI "ERROR" */
    *c++ = A_MOV_IMM(6, 0x1A);      pc += 4;
    *c++ = A_MOV_LSL(6, 6, 8);      pc += 4;
    *c++ = A_LDR(0, 6, 8);          pc += 4;
    *c++ = A_STR(0, 4, 0x60);       pc += 4;   /* marker[0x160] = after */
    /* A05: OS_Claim/Release/AddToVector on a spare vector (0x10, DABT).
     * Vector 0x08 must not be claimed: this machine vectors SWIs through
     * low address 0x08, so claiming it would divert every later SWI. */
    *c++ = A_MOV_IMM(6, 0x10);       pc += 4;
    *c++ = A_LDR(0, 6, 0);          pc += 4;   /* old word at 0x10 */
    *c++ = A_STR(0, 4, 0x70);       pc += 4;   /* marker[0x170] = original */
    *c++ = A_MOV_IMM(0, 0x10);       pc += 4;   /* vector 0x10 */
    *c++ = A_MOV_IMM(1, 0x38);       pc += 4;
    *c++ = A_MOV_LSL(1, 1, 20);      pc += 4;
    *c++ = A_ADD_IMM(1, 1, 0x70000); pc += 4;   /* routine = 0x03870000 */
    *c++ = A_MOV_IMM(2, 0);          pc += 4;
    *c++ = A_MOV_IMM(12, 31);       pc += 4;
    *c++ = A_SWI(31);               pc += 4;   /* OS_Claim */
    *c++ = A_STR(0, 4, 0x74);       pc += 4;   /* marker[0x174] = claim result */
    *c++ = A_MOV_IMM(6, 0x10);       pc += 4;
    *c++ = A_LDR(0, 6, 0);          pc += 4;
    *c++ = A_STR(0, 4, 0x78);       pc += 4;   /* marker[0x178] = vec after claim */
    *c++ = A_MOV_IMM(0, 0x10);       pc += 4;
    *c++ = A_MOV_IMM(1, 0x38);       pc += 4;
    *c++ = A_MOV_LSL(1, 1, 20);      pc += 4;
    *c++ = A_ADD_IMM(1, 1, 0x70000); pc += 4;
    *c++ = A_MOV_IMM(2, 0);          pc += 4;
    *c++ = A_MOV_IMM(12, 32);       pc += 4;
    *c++ = A_SWI(32);               pc += 4;   /* OS_Release */
    *c++ = A_STR(0, 4, 0x7C);       pc += 4;   /* marker[0x17C] = release result */
    *c++ = A_MOV_IMM(6, 0x10);       pc += 4;
    *c++ = A_LDR(0, 6, 0);          pc += 4;
    *c++ = A_STR(0, 4, 0x80);       pc += 4;   /* marker[0x180] = vec after release */
    *c++ = A_MOV_IMM(0, 0x10);       pc += 4;
    *c++ = A_MOV_IMM(1, 0x38);       pc += 4;
    *c++ = A_MOV_LSL(1, 1, 20);      pc += 4;
    *c++ = A_ADD_IMM(1, 1, 0x71000); pc += 4;
    *c++ = A_MOV_IMM(2, 0);          pc += 4;
    *c++ = A_MOV_IMM(12, 71);       pc += 4;
    *c++ = A_SWI(71);               pc += 4;   /* OS_AddToVector */
    *c++ = A_MOV_IMM(6, 0x17);       pc += 4;
    *c++ = A_MOV_LSL(6, 6, 8);       pc += 4;
    *c++ = A_ADD_IMM(6, 6, 0x60);    pc += 4;   /* 0x1760 slot 2 */
    *c++ = A_LDRB(0, 6, 13);         pc += 4;
    *c++ = A_STR(0, 4, 0x84);       pc += 4;   /* marker[0x184] = chain count */

    /* B02: OS_Word 1 (write VDU var) + 11/12 (palette read/write).
     * Parameter block scratch at 0x1E00. */
    *c++ = A_MOV_IMM(6, 0x1E);       pc += 4;
    *c++ = A_MOV_LSL(6, 6, 8);       pc += 4;   /* 0x1E00 */
    *c++ = A_MOV_IMM(0, 2);          pc += 4;
    *c++ = A_STRB(0, 6, 0);          pc += 4;   /* logical = 2 */
    *c++ = A_MOV_IMM(0, 5);          pc += 4;
    *c++ = A_STRB(0, 6, 1);          pc += 4;   /* physical = 5 */
    *c++ = A_MOV_IMM(0, 0xA);        pc += 4;
    *c++ = A_STRB(0, 6, 2);          pc += 4;   /* red = 0xA */
    *c++ = A_MOV_IMM(0, 0xB);        pc += 4;
    *c++ = A_STRB(0, 6, 3);          pc += 4;   /* green = 0xB */
    *c++ = A_MOV_IMM(0, 0xC);        pc += 4;
    *c++ = A_STRB(0, 6, 4);          pc += 4;   /* blue = 0xC */
    *c++ = A_MOV_IMM(0, 12);         pc += 4;
    *c++ = A_MOV_REG(1, 6);          pc += 4;
    *c++ = A_MOV_IMM(12, 7);         pc += 4;
    *c++ = A_SWI(7);                pc += 4;   /* OS_Word 12 write palette */
    *c++ = A_MOV_IMM(0, 2);          pc += 4;
    *c++ = A_STRB(0, 6, 0);          pc += 4;   /* logical = 2 */
    *c++ = A_MOV_IMM(0, 11);         pc += 4;
    *c++ = A_MOV_REG(1, 6);          pc += 4;
    *c++ = A_MOV_IMM(12, 7);         pc += 4;
    *c++ = A_SWI(7);                pc += 4;   /* OS_Word 11 read palette */
    *c++ = A_LDRB(0, 6, 1);          pc += 4;   /* physical */
    *c++ = A_LDRB(2, 6, 2);          pc += 4;
    *c++ = A_MOV_LSL(2, 2, 8);       pc += 4;
    *c++ = A_ORR_REG(0, 0, 2);       pc += 4;   /* | red << 8 */
    *c++ = A_LDRB(2, 6, 3);          pc += 4;
    *c++ = A_MOV_LSL(2, 2, 16);      pc += 4;
    *c++ = A_ORR_REG(0, 0, 2);       pc += 4;   /* | green << 16 */
    *c++ = A_LDRB(2, 6, 4);          pc += 4;
    *c++ = A_MOV_LSL(2, 2, 24);      pc += 4;
    *c++ = A_ORR_REG(0, 0, 2);       pc += 4;   /* | blue << 24 */
    *c++ = A_STR(0, 4, 0x8C);       pc += 4;   /* marker[0x18C] = 0c0b0a05 */
    *c++ = A_MOV_IMM(6, 0x1B);       pc += 4;
    *c++ = A_MOV_LSL(6, 6, 8);       pc += 4;
    *c++ = A_ADD_IMM(6, 6, 0x14);    pc += 4;   /* 0x1B14 = palette[5] */
    *c++ = A_LDR(0, 6, 0);           pc += 4;
    *c++ = A_STR(0, 4, 0x90);       pc += 4;   /* marker[0x190] = 00000cba */
    /* OS_Word 1: write VDU variable 25 = 0x400, then read back with OS_Word 0. */
    *c++ = A_MOV_IMM(6, 0x1E);       pc += 4;
    *c++ = A_MOV_LSL(6, 6, 8);       pc += 4;   /* 0x1E00 */
    *c++ = A_MOV_IMM(0, 25);         pc += 4;
    *c++ = A_STR(0, 6, 0);          pc += 4;   /* var = 25 */
    *c++ = A_MOV_IMM(0, 1);          pc += 4;
    *c++ = A_MOV_LSL(0, 0, 10);      pc += 4;   /* 0x400 */
    *c++ = A_STR(0, 6, 4);          pc += 4;   /* value */
    *c++ = A_MOV_IMM(0, 1);          pc += 4;
    *c++ = A_MOV_REG(1, 6);          pc += 4;
    *c++ = A_MOV_IMM(12, 7);         pc += 4;
    *c++ = A_SWI(7);                pc += 4;   /* OS_Word 1 write VDU var */
    *c++ = A_MOV_IMM(0, 25);         pc += 4;
    *c++ = A_STR(0, 6, 0);          pc += 4;
    *c++ = A_MOV_IMM(0, 0);          pc += 4;
    *c++ = A_MOV_REG(1, 6);          pc += 4;
    *c++ = A_MOV_IMM(12, 7);         pc += 4;
    *c++ = A_SWI(7);                pc += 4;   /* OS_Word 0 read VDU var */
    *c++ = A_LDR(0, 6, 4);           pc += 4;
    *c++ = A_STR(0, 4, 0x88);       pc += 4;   /* marker[0x188] = 00000400 */

    /* A06: OS_ChangeEnvironment (SWI &40).  Init the memory-limit default
     * (env slot 0 at 0x17A0) to 0x400000, then set/read the error handler
     * (reason 6) and the memory limit (reason 0). */
    *c++ = A_MOV_IMM(3, 4);          pc += 4;
    *c++ = A_MOV_LSL(3, 3, 20);      pc += 4;   /* 0x00400000 */
    *c++ = A_MOV_IMM(6, 0x17);       pc += 4;
    *c++ = A_MOV_LSL(6, 6, 8);       pc += 4;
    *c++ = A_ADD_IMM(6, 6, 0xA0);    pc += 4;   /* 0x17A0 */
    *c++ = A_STR(3, 6, 0);           pc += 4;   /* default memory limit */
    *c++ = A_MOV_IMM(0, 6);          pc += 4;   /* reason 6: error handler */
    int i_a06_hdlr = (int)(c - rom); *c++ = 0; pc += 4;   /* DCD err_handler_pc */
    *c++ = A_MOV_IMM(1, 0x38);       pc += 4;
    *c++ = A_MOV_LSL(1, 1, 20);      pc += 4;   /* ROM base 0x03800000 */
    *c++ = A_ADD_IMM(1, 1, (uint32_t)(i_a06_hdlr * 4) & 0xFF0000u); pc += 4;
    *c++ = A_ADD_IMM(1, 1, (uint32_t)(i_a06_hdlr * 4) & 0xFF00u);   pc += 4;
    *c++ = A_ADD_IMM(1, 1, (uint32_t)(i_a06_hdlr * 4) & 0xFFu);     pc += 4;
    *c++ = A_LDR(1, 1, 0);           pc += 4;   /* r1 = err_handler_pc */
    *c++ = A_MOV_IMM(2, 0);          pc += 4;
    *c++ = A_MOV_IMM(3, 0x1A);       pc += 4;
    *c++ = A_MOV_LSL(3, 3, 8);       pc += 4;   /* 0x1A00 error buffer */
    *c++ = A_MOV_IMM(12, 40);        pc += 4;
    *c++ = A_SWI(40);               pc += 4;   /* set error handler */
    *c++ = A_STR(1, 4, 0x98);       pc += 4;   /* marker[0x198] = old handler */
    *c++ = A_MOV_IMM(0, 6);          pc += 4;   /* read back error handler slot */
    *c++ = A_MOV_IMM(1, 0);          pc += 4;
    *c++ = A_MOV_IMM(2, 0);          pc += 4;
    *c++ = A_MOV_IMM(3, 0);          pc += 4;
    *c++ = A_MOV_IMM(12, 40);        pc += 4;
    *c++ = A_SWI(40);               pc += 4;   /* read error handler */
    *c++ = A_STR(1, 4, 0x94);       pc += 4;   /* marker[0x194] = handler */
    *c++ = A_MOV_IMM(0, 0);          pc += 4;   /* reason 0: memory limit */
    *c++ = A_MOV_IMM(1, 2);          pc += 4;
    *c++ = A_MOV_LSL(1, 1, 20);      pc += 4;   /* 0x00200000 */
    *c++ = A_MOV_IMM(2, 0);          pc += 4;
    *c++ = A_MOV_IMM(3, 0);          pc += 4;
    *c++ = A_MOV_IMM(12, 40);        pc += 4;
    *c++ = A_SWI(40);               pc += 4;   /* set memory limit */
    *c++ = A_MOV_IMM(1, 0);          pc += 4;
    *c++ = A_MOV_IMM(12, 40);        pc += 4;
    *c++ = A_SWI(40);               pc += 4;   /* read memory limit */
    *c++ = A_STR(1, 4, 0x9C);       pc += 4;   /* marker[0x19C] = 00200000 */
    /* A06 tail: raise an error through the shared path; the installed
     * handler (stub) must be called - count at marker 0x158, error block
     * ptr at marker 0x16C. */
    *c++ = A_MOV_IMM(0, 1);          pc += 4;   /* errno 1 */
    *c++ = A_MOV_IMM(1, 0x38);       pc += 4;
    *c++ = A_MOV_LSL(1, 1, 20);      pc += 4;
    *c++ = A_ADD_IMM(1, 1, R2_ERRSTR2_OFF & 0xFF0000u); pc += 4;
    *c++ = A_ADD_IMM(1, 1, R2_ERRSTR2_OFF & 0xFF00u);   pc += 4;
    *c++ = A_ADD_IMM(1, 1, R2_ERRSTR2_OFF & 0xFFu);     pc += 4;
    int i_a06_raise = (int)(c - rom); *c++ = A_BL(pc, 0); pc += 4;   /* -> raise_err_pc */
    /* B07: OS_CallAfter (SWI &3B) - register an event due immediately with
     * a stub routine; the prompt-loop ReadC poll fires it via tick_check. */
    int i_b07_stub = (int)(c - rom); *c++ = 0; pc += 4;   /* DCD ca_stub_pc */
    *c++ = A_MOV_IMM(0, 0);          pc += 4;   /* interval 0: due now */
    *c++ = A_MOV_IMM(1, 0x38);       pc += 4;
    *c++ = A_MOV_LSL(1, 1, 20);      pc += 4;   /* ROM base */
    *c++ = A_ADD_IMM(1, 1, (uint32_t)(i_b07_stub * 4) & 0xFF0000u); pc += 4;
    *c++ = A_ADD_IMM(1, 1, (uint32_t)(i_b07_stub * 4) & 0xFF00u);   pc += 4;
    *c++ = A_ADD_IMM(1, 1, (uint32_t)(i_b07_stub * 4) & 0xFFu);     pc += 4;
    *c++ = A_LDR(1, 1, 0);           pc += 4;   /* r1 = ca_stub_pc */
    *c++ = A_MOV_IMM(2, 0x12);       pc += 4;
    *c++ = A_MOV_LSL(2, 2, 8);       pc += 4;
    *c++ = A_ADD_IMM(2, 2, 0x34);    pc += 4;   /* r2 = 0x1234 (R12 value) */
    *c++ = A_MOV_IMM(12, 59);        pc += 4;
    *c++ = A_SWI(59);               pc += 4;   /* OS_CallAfter */
    /* B07 tail: OS_CallEvery (interval 0 -> fires every poll) with its own
     * stub, plus a long-interval CallAfter that is then removed. */
    int i_b07_ce = (int)(c - rom); *c++ = 0; pc += 4;   /* DCD ce_stub_pc */
    *c++ = A_MOV_IMM(0, 0);          pc += 4;   /* interval 0: repeat */
    *c++ = A_MOV_IMM(1, 0x38);       pc += 4;
    *c++ = A_MOV_LSL(1, 1, 20);      pc += 4;
    *c++ = A_ADD_IMM(1, 1, (uint32_t)(i_b07_ce * 4) & 0xFF0000u); pc += 4;
    *c++ = A_ADD_IMM(1, 1, (uint32_t)(i_b07_ce * 4) & 0xFF00u);   pc += 4;
    *c++ = A_ADD_IMM(1, 1, (uint32_t)(i_b07_ce * 4) & 0xFFu);     pc += 4;
    *c++ = A_LDR(1, 1, 0);           pc += 4;   /* r1 = ce_stub_pc */
    *c++ = A_MOV_IMM(2, 0x9A);       pc += 4;
    *c++ = A_MOV_LSL(2, 2, 8);       pc += 4;
    *c++ = A_ADD_IMM(2, 2, 0xBC);    pc += 4;   /* r2 = 0x9ABC */
    *c++ = A_MOV_IMM(12, 60);        pc += 4;
    *c++ = A_SWI(60);               pc += 4;   /* OS_CallEvery */
    *c++ = A_MOV_IMM(0, 1);          pc += 4;
    *c++ = A_MOV_LSL(0, 0, 16);      pc += 4;   /* interval 0x10000: never due */
    *c++ = A_MOV_IMM(1, 0x38);       pc += 4;
    *c++ = A_MOV_LSL(1, 1, 20);      pc += 4;
    *c++ = A_ADD_IMM(1, 1, (uint32_t)(i_b07_stub * 4) & 0xFF0000u); pc += 4;
    *c++ = A_ADD_IMM(1, 1, (uint32_t)(i_b07_stub * 4) & 0xFF00u);   pc += 4;
    *c++ = A_ADD_IMM(1, 1, (uint32_t)(i_b07_stub * 4) & 0xFFu);     pc += 4;
    *c++ = A_LDR(1, 1, 0);           pc += 4;   /* r1 = ca_stub_pc */
    *c++ = A_MOV_IMM(2, 0x56);       pc += 4;
    *c++ = A_MOV_LSL(2, 2, 8);       pc += 4;
    *c++ = A_ADD_IMM(2, 2, 0x78);    pc += 4;   /* r2 = 0x5678 */
    *c++ = A_MOV_IMM(12, 59);        pc += 4;
    *c++ = A_SWI(59);               pc += 4;   /* OS_CallAfter (to be removed) */
    *c++ = A_MOV_IMM(1, 0x56);       pc += 4;
    *c++ = A_MOV_LSL(1, 1, 8);       pc += 4;
    *c++ = A_ADD_IMM(1, 1, 0x78);    pc += 4;   /* r1 = 0x5678 */
    *c++ = A_MOV_IMM(0, 0x38);       pc += 4;
    *c++ = A_MOV_LSL(0, 0, 20);      pc += 4;
    *c++ = A_ADD_IMM(0, 0, (uint32_t)(i_b07_stub * 4) & 0xFF0000u); pc += 4;
    *c++ = A_ADD_IMM(0, 0, (uint32_t)(i_b07_stub * 4) & 0xFF00u);   pc += 4;
    *c++ = A_ADD_IMM(0, 0, (uint32_t)(i_b07_stub * 4) & 0xFFu);     pc += 4;
    *c++ = A_LDR(0, 0, 0);           pc += 4;   /* r0 = ca_stub_pc */
    *c++ = A_MOV_IMM(12, 61);        pc += 4;
    *c++ = A_SWI(61);               pc += 4;   /* OS_RemoveTickerEvent */
    /* A06 tail: install the escape handler (reason 9, workspace 0x2A),
     * then dispatch it directly. */
    int i_a06_es = (int)(c - rom); *c++ = 0; pc += 4;   /* DCD esc_stub_pc */
    *c++ = A_MOV_IMM(0, 9);          pc += 4;   /* reason 9: escape */
    *c++ = A_MOV_IMM(1, 0x38);       pc += 4;
    *c++ = A_MOV_LSL(1, 1, 20);      pc += 4;
    *c++ = A_ADD_IMM(1, 1, (uint32_t)(i_a06_es * 4) & 0xFF0000u); pc += 4;
    *c++ = A_ADD_IMM(1, 1, (uint32_t)(i_a06_es * 4) & 0xFF00u);   pc += 4;
    *c++ = A_ADD_IMM(1, 1, (uint32_t)(i_a06_es * 4) & 0xFFu);     pc += 4;
    *c++ = A_LDR(1, 1, 0);           pc += 4;   /* r1 = esc_stub_pc */
    *c++ = A_MOV_IMM(2, 0x2A);       pc += 4;   /* workspace */
    *c++ = A_MOV_IMM(3, 0);          pc += 4;
    *c++ = A_MOV_IMM(12, 40);        pc += 4;
    *c++ = A_SWI(40);               pc += 4;   /* set escape handler */
    int i_a06_escd = (int)(c - rom); *c++ = A_BL(pc, 0); pc += 4;  /* -> esc_dispatch_pc */
    /* A02 stage 1: run the workspace relocation pass, then probe the
     * relocated ROM pointer (physical marker 0x1B8 -> 0x1BC). */
    int i_a02_rw = (int)(c - rom); *c++ = A_BL(pc, 0); pc += 4;   /* -> relocate_ws_pc */
    /* R200-A02 stage 2: set workspace descriptor marker 0x564 = {head=0x10000, count=0}
     * before the supervisor prompt loop takes over. */
    *c++ = A_MOV_IMM(4, 0x10);       pc += 4;
    *c++ = A_MOV_LSL(4, 4, 8);       pc += 4;   /* 0x10000 */
    *c++ = A_ADD_IMM(4, 4, 0x56);    pc += 4;   /* 0x564 */
    *c++ = A_LDR(0, 4, 0);           pc += 4;
    *c++ = A_MOV_IMM(5, 0);          pc += 4;
    *c++ = A_MOV_LSL(5, 5, 24);      pc += 4;   /* 0x00000000 */
    *c++ = A_ADD_IMM(5, 5, 4);       pc += 4;   /* 0x568 */
    *c++ = A_STR(0, 5, 0);           pc += 4;
    *c++ = A_STR(0, 5, 4);           pc += 4;
    /* A02 stage 1: run the workspace relocation pass, then probe the
     * relocated ROM pointer (physical marker 0x1B8 -> 0x1BC). */
    *c++ = A_MOV_IMM(6, 2);          pc += 4;
    *c++ = A_MOV_LSL(6, 6, 24);      pc += 4;   /* 0x02000000 physical DRAM */
    *c++ = A_ADD_IMM(6, 6, 0x1B8);   pc += 4;   /* 0x020001B8 */
    *c++ = A_LDR(0, 6, 0);           pc += 4;
    *c++ = A_MOV_IMM(6, 2);          pc += 4;
    *c++ = A_MOV_LSL(6, 6, 24);      pc += 4;
    *c++ = A_ADD_IMM(6, 6, 0x1BC);   pc += 4;   /* physical marker 0x1BC */
    *c++ = A_STR(0, 6, 0);           pc += 4;

    /* Supervisor prompt: emit "* " through OS_WriteC, then idle. */
    *c++ = A_MOV_IMM(0, '*');       pc += 4;
    *c++ = A_MOV_IMM(12, 0);        pc += 4;
    *c++ = A_SWI(0);                pc += 4;
    *c++ = A_MOV_IMM(0, ' ');       pc += 4;
    *c++ = A_MOV_IMM(12, 0);        pc += 4;
    *c++ = A_SWI(0);                pc += 4;

    /* Supervisor prompt loop: print "* ", read a line with echo via
     * OS_ReadC/OS_WriteC, run OS_CLI on RETURN, reprint the prompt.
     * Mask IRQ B so KART Rx is picked up by polling in key_scan, not by the
     * (boot-time-only) IRQ handler. */
    *c++ = A_MOV_IMM(12, R2_IOC_BASE); pc += 4;
    *c++ = A_MOV_IMM(1, 0);         pc += 4;
    *c++ = A_STRB(1, 12, 0x28);     pc += 4;   /* IRQ mask B = none */
    *c++ = A_MOV_IMM(0, '*');       pc += 4;
    *c++ = A_MOV_IMM(12, 0);        pc += 4;
    *c++ = A_SWI(0);                pc += 4;
    *c++ = A_MOV_IMM(0, ' ');       pc += 4;
    *c++ = A_MOV_IMM(12, 0);        pc += 4;
    *c++ = A_SWI(0);                pc += 4;
    /* r5 = line buffer 0x4000, r6 = length; r5/r6 survive SWI calls (the
     * dispatcher preserves r4-r10/lr but not r0-r3). */
    *c++ = A_MOV_IMM(5, 0x40);      pc += 4;
    *c++ = A_MOV_LSL(5, 5, 8);      pc += 4;   /* r5 = line buffer 0x4000 */
    *c++ = A_MOV_IMM(6, 0);         pc += 4;   /* r6 = length */
    uint32_t sup_loop = pc;
    *c++ = A_MOV_IMM(12, 4);        pc += 4;
    *c++ = A_SWI(4);                pc += 4;   /* OS_ReadC (blocking) -> r0 */
    *c++ = A_CMP_IMM(0, 27);        pc += 4;
    ra_branch(&ra, "sup_esc", 0x0A000000u, rom, &c, &pc);   /* ESC aborts the line */
    *c++ = A_STRB_REG(0, 5, 6);     pc += 4;   /* buf[r6] = char */
    *c++ = A_ADD_IMM(6, 6, 1);      pc += 4;
    *c++ = A_CMP_IMM(0, 13);        pc += 4;
    ra_branch(&ra, "sup_cr", 0x1A000000u, rom, &c, &pc);
    *c++ = A_MOV_IMM(0, 0);         pc += 4;
    *c++ = A_STRB_REG(0, 5, 6);     pc += 4;   /* NUL-terminate */
    *c++ = A_MOV_IMM(12, 3);        pc += 4;
    *c++ = A_SWI(3);                pc += 4;   /* OS_NewLine */
    *c++ = A_MOV_REG(0, 5);         pc += 4;
    *c++ = A_MOV_IMM(12, 5);        pc += 4;
    *c++ = A_SWI(5);                pc += 4;   /* OS_CLI */
    *c++ = A_MOV_IMM(6, 0);         pc += 4;
    /* Prompt is "Desk> " in desktop mode (flag 0x16D0), else "* ". */
    *c++ = A_MOV_IMM(3, 0x16);      pc += 4;
    *c++ = A_MOV_LSL(3, 3, 8);      pc += 4;
    *c++ = A_ADD_IMM(3, 3, 0xD0);   pc += 4;
    *c++ = A_LDRB(0, 3, 0);         pc += 4;
    *c++ = A_CMP_IMM(0, 0);         pc += 4;
    ra_branch(&ra, "sup_desk", 0x1A000000u, rom, &c, &pc);
    *c++ = A_MOV_IMM(0, '*');       pc += 4;
    *c++ = A_MOV_IMM(12, 0);        pc += 4;
    *c++ = A_SWI(0);                pc += 4;
    *c++ = A_MOV_IMM(0, ' ');       pc += 4;
    *c++ = A_MOV_IMM(12, 0);        pc += 4;
    *c++ = A_SWI(0);                pc += 4;
    *c++ = A_B(pc, sup_loop);       pc += 4;
    uint32_t sup_desk_pc = ra_label(&ra, "sup_desk_pc", ROM_BASE_ADDR + (uint32_t)(c - rom) * 4);
    *c++ = A_MOV_IMM(0, 'D');       pc += 4;
    *c++ = A_MOV_IMM(12, 0);        pc += 4;
    *c++ = A_SWI(0);                pc += 4;
    *c++ = A_MOV_IMM(0, 'e');       pc += 4;
    *c++ = A_MOV_IMM(12, 0);        pc += 4;
    *c++ = A_SWI(0);                pc += 4;
    *c++ = A_MOV_IMM(0, 's');       pc += 4;
    *c++ = A_MOV_IMM(12, 0);        pc += 4;
    *c++ = A_SWI(0);                pc += 4;
    *c++ = A_MOV_IMM(0, 'k');       pc += 4;
    *c++ = A_MOV_IMM(12, 0);        pc += 4;
    *c++ = A_SWI(0);                pc += 4;
    *c++ = A_MOV_IMM(0, '>');       pc += 4;
    *c++ = A_MOV_IMM(12, 0);        pc += 4;
    *c++ = A_SWI(0);                pc += 4;
    *c++ = A_MOV_IMM(0, ' ');       pc += 4;
    *c++ = A_MOV_IMM(12, 0);        pc += 4;
    *c++ = A_SWI(0);                pc += 4;
    *c++ = A_B(pc, sup_loop);       pc += 4;
    uint32_t sup_echo = ra_label(&ra, "sup_echo", ROM_BASE_ADDR + (uint32_t)(c - rom) * 4);
    *c++ = A_MOV_IMM(12, 0);        pc += 4;
    *c++ = A_SWI(0);                pc += 4;   /* echo char */
    *c++ = A_B(pc, sup_loop);       pc += 4;
    /* E04: ESC aborts the current line - set the escape-pending flag,
     * drop the buffered line, newline and reprint the prompt. */
    uint32_t sup_esc_pc = ra_label(&ra, "sup_esc_pc", ROM_BASE_ADDR + (uint32_t)(c - rom) * 4);
    *c++ = A_MOV_IMM(3, 0x16);      pc += 4;
    *c++ = A_MOV_LSL(3, 3, 8);      pc += 4;
    *c++ = A_ADD_IMM(3, 3, 0xC0);   pc += 4;   /* escape flag 0x16C0 */
    *c++ = A_MOV_IMM(0, 1);         pc += 4;
    *c++ = A_STRB(0, 3, 0);         pc += 4;   /* pending = 1 */
    int i_sup_escd = (int)(c - rom); *c++ = A_BL(pc, 0); pc += 4;   /* -> esc_dispatch_pc */
    *c++ = A_MOV_IMM(6, 0);         pc += 4;   /* drop line buffer */
    *c++ = A_MOV_IMM(12, 3);        pc += 4;
    *c++ = A_SWI(3);                pc += 4;   /* OS_NewLine */
    *c++ = A_MOV_IMM(0, '*');       pc += 4;
    *c++ = A_MOV_IMM(12, 0);        pc += 4;
    *c++ = A_SWI(0);                pc += 4;
    *c++ = A_MOV_IMM(0, ' ');       pc += 4;
    *c++ = A_MOV_IMM(12, 0);        pc += 4;
    *c++ = A_SWI(0);                pc += 4;
    *c++ = A_B(pc, sup_loop);       pc += 4;
    ra_patch_sym(&ra, "sup_cr", "sup_echo");
    ra_patch_sym(&ra, "sup_esc", "sup_esc_pc");
    ra_patch_sym(&ra, "sup_desk", "sup_desk_pc");
    ra_resolve(&ra, rom);

    /* R200-A02: the zero-page KERN marker/vectors (0x300/0x304/0x308)
     * and the KERN workspace block at 0x1F10 are published by the
     * descriptor pass, not by bespoke stores here.  r2 still needs the
     * 0x300 base for the FileSwitch control block below. */
    *c++ = A_MOV_IMM(2, 0x30);      pc += 4;
    *c++ = A_MOV_LSL(2, 2, 4);      pc += 4;   /* 0x300 */


    /* FileSwitch control block: magic "FSW1", operation-table pointer and
     * the counters used to validate routing. */
    *c++ = A_MOV_IMM(1, 0x46);      pc += 4;
    *c++ = A_MOV_LSL(1, 1, 24);     pc += 4;
    *c++ = A_MOV_IMM(3, 0x53);      pc += 4;
    *c++ = A_MOV_LSL(3, 3, 16);     pc += 4;
    *c++ = A_ORR_REG(1, 1, 3);      pc += 4;
    *c++ = A_MOV_IMM(3, 0x57);      pc += 4;
    *c++ = A_MOV_LSL(3, 3, 8);      pc += 4;
    *c++ = A_ORR_REG(1, 1, 3);      pc += 4;
    *c++ = A_ORR_IMM(1, 1, 0x31);   pc += 4;   /* "FSW1" */
    *c++ = A_STR(1, 2, 0x0C);       pc += 4;
    *c++ = A_MOV_IMM(1, 0x38);      pc += 4;
    *c++ = A_MOV_LSL(1, 1, 20);     pc += 4;
    *c++ = A_ADD_IMM(1, 1, R2_FS_TABLE_OFF & 0xFF0000u); pc += 4;
    *c++ = A_ADD_IMM(1, 1, R2_FS_TABLE_OFF & 0xFF00u);   pc += 4;
    *c++ = A_ADD_IMM(1, 1, R2_FS_TABLE_OFF & 0xFFu);     pc += 4;
    *c++ = A_STR(1, 2, 0x10);       pc += 4;   /* dispatch table */
    *c++ = A_MOV_IMM(1, 0);         pc += 4;
    *c++ = A_STR(1, 2, 0x14);       pc += 4;   /* open files */
    *c++ = A_STR(1, 2, 0x18);       pc += 4;   /* routed ops */
    *c++ = A_STR(1, 2, 0x1C);       pc += 4;   /* last op */
    *c++ = A_STR(1, 2, 0x20);       pc += 4;   /* bytes transferred */

    /* Filing-system identity: number 1, name ResourceFS, version 1.00. */
    *c++ = A_MOV_IMM(1, 1);         pc += 4;
    *c++ = A_STR(1, 2, 0x24);       pc += 4;   /* active FS number */
    *c++ = A_MOV_IMM(1, 0x38);      pc += 4;
    *c++ = A_MOV_LSL(1, 1, 20);     pc += 4;
    *c++ = A_ADD_IMM(1, 1, R2_FS_NAME_OFF & 0xFF0000u); pc += 4;
    *c++ = A_ADD_IMM(1, 1, R2_FS_NAME_OFF & 0xFF00u);   pc += 4;
    *c++ = A_ADD_IMM(1, 1, R2_FS_NAME_OFF & 0xFFu);     pc += 4;
    *c++ = A_STR(1, 2, 0x28);       pc += 4;   /* FS name pointer */
    *c++ = A_MOV_IMM(1, 1);         pc += 4;
    *c++ = A_MOV_LSL(1, 1, 16);     pc += 4;
    *c++ = A_STR(1, 2, 0x2C);       pc += 4;   /* FS version 1.00 */
    *c++ = A_MOV_IMM(1, 0);         pc += 4;
    *c++ = A_STR(1, 2, 0x30);       pc += 4;   /* FS match count */
    *c++ = A_STR(1, 2, 0x34);       pc += 4;   /* FS reject count */

    /* Copy the ROM mount template into a writable RAM table at 0x1600 and
     * publish it as the live mount table. */
    *c++ = A_MOV_IMM(4, 0x38);      pc += 4;
    *c++ = A_MOV_LSL(4, 4, 20);     pc += 4;
    *c++ = A_ADD_IMM(4, 4, R2_FS_MOUNT_OFF & 0xFF0000u); pc += 4;
    *c++ = A_ADD_IMM(4, 4, R2_FS_MOUNT_OFF & 0xFF00u);   pc += 4;
    *c++ = A_ADD_IMM(4, 4, R2_FS_MOUNT_OFF & 0xFFu);     pc += 4;
    *c++ = A_MOV_IMM(5, 0x16);      pc += 4;
    *c++ = A_MOV_LSL(5, 5, 8);      pc += 4;   /* 0x1600 */
    for (int i = 0; i < 8; i++) {
        *c++ = A_LDR(6, 4, (uint32_t)(i * 4)); pc += 4;
        *c++ = A_STR(6, 5, (uint32_t)(i * 4)); pc += 4;
    }
    *c++ = A_STR(5, 2, 0x38);       pc += 4;   /* RAM mount table */
    *c++ = A_MOV_IMM(1, 1);         pc += 4;
    *c++ = A_STR(1, 2, 0x3C);       pc += 4;   /* mount count */

    /* Published SWI dispatch table and matched-dispatch counter. */
    *c++ = A_MOV_IMM(1, 0x38);      pc += 4;
    *c++ = A_MOV_LSL(1, 1, 20);     pc += 4;
    *c++ = A_ADD_IMM(1, 1, R2_SWI_TABLE_OFF & 0xFF0000u); pc += 4;
    *c++ = A_ADD_IMM(1, 1, R2_SWI_TABLE_OFF & 0xFF00u);   pc += 4;
    *c++ = A_ADD_IMM(1, 1, R2_SWI_TABLE_OFF & 0xFFu);     pc += 4;
    *c++ = A_STR(1, 2, 0x78);       pc += 4;   /* table pointer */
    *c++ = A_MOV_IMM(1, 25);        pc += 4;
    *c++ = A_STR(1, 2, 0x7C);       pc += 4;   /* SWI table entries */
    *c++ = A_MOV_IMM(1, 15);        pc += 4;
    *c++ = A_STR(1, 2, 0xCC);       pc += 4;   /* FS operation entries */

    /* Initialise a single free heap block at 0x20000. */
    *c++ = A_MOV_IMM(1, 2);         pc += 4;
    *c++ = A_MOV_LSL(1, 1, 16);     pc += 4;   /* 0x20000 */
    *c++ = A_MOV_IMM(3, 0xFF);      pc += 4;
    *c++ = A_MOV_LSL(3, 3, 8);      pc += 4;
    *c++ = A_SUB_IMM(3, 3, 12);     pc += 4;   /* 0xFFF4 */
    *c++ = A_STR(3, 1, 0);          pc += 4;   /* block size */
    *c++ = A_MOV_IMM(3, 0);         pc += 4;
    *c++ = A_STR(3, 1, 4);          pc += 4;   /* free */
    *c++ = A_STR(3, 1, 8);          pc += 4;   /* next = 0 */

    /* Kernel module area: copy the four static headers into RAM at 0x10000
     * and relink them there as the kernel's module list. */
    uint32_t module_init_pc[4];
    *c++ = A_MOV_IMM(0, 0x38);      pc += 4;
    *c++ = A_MOV_LSL(0, 0, 20);     pc += 4;
    *c++ = A_ADD_IMM(0, 0, R2_MODULE_OFF & 0xFF0000u); pc += 4;
    *c++ = A_ADD_IMM(0, 0, R2_MODULE_OFF & 0xFF00u);   pc += 4;
    *c++ = A_ADD_IMM(0, 0, R2_MODULE_OFF & 0xFFu);     pc += 4;
    *c++ = A_MOV_IMM(1, 1);         pc += 4;
    *c++ = A_MOV_LSL(1, 1, 16);     pc += 4;
    *c++ = A_MOV_IMM(2, 8);         pc += 4;
    uint32_t modcopy_loop = pc;
    *c++ = A_LDMIA(0, 0x07F8u);     pc += 4;
    *c++ = A_STMIA(1, 0x07F8u);     pc += 4;
    *c++ = A_SUBS_IMM(2, 2, 1);     pc += 4;
    *c++ = A_BNE(pc, modcopy_loop);  pc += 4;
    *c++ = A_MOV_IMM(3, 1);         pc += 4;
    *c++ = A_MOV_LSL(3, 3, 16);     pc += 4;   /* 0x10000 */
    *c++ = A_ADD_IMM(4, 3, 0x40);   pc += 4;
    *c++ = A_STR(4, 3, 0);          pc += 4;
    *c++ = A_ADD_IMM(4, 3, 0x80);   pc += 4;
    *c++ = A_STR(4, 3, 0x40);       pc += 4;
    *c++ = A_ADD_IMM(4, 3, 0xC0);   pc += 4;
    *c++ = A_STR(4, 3, 0x80);       pc += 4;
    *c++ = A_MOV_IMM(4, 0);         pc += 4;
    *c++ = A_STR(4, 3, 0xC0);       pc += 4;
    /* Point the RAM copy of RESOURCEFS at a command table whose code offset
     * is relative to the RAM module header. */
    *c++ = A_MOV_IMM(4, 0x38);      pc += 4;
    *c++ = A_MOV_LSL(4, 4, 20);     pc += 4;
    *c++ = A_ADD_IMM(4, 4, R2_MODULE4_CMD_RAM_TABLE_OFF & 0xFF0000u); pc += 4;
    *c++ = A_ADD_IMM(4, 4, R2_MODULE4_CMD_RAM_TABLE_OFF & 0xFF00u);   pc += 4;
    *c++ = A_ADD_IMM(4, 4, R2_MODULE4_CMD_RAM_TABLE_OFF & 0xFFu);     pc += 4;
    *c++ = A_STR(4, 3, 0xD8);       pc += 4;   /* header4 + 24 (help/command keyword table) */
    *c++ = A_MOV_IMM(4, 1);         pc += 4;
    *c++ = A_MOV_LSL(4, 4, 16);     pc += 4;   /* RAM module head */
    /* R200-A02: apply workspace defaults through one descriptor pass
     * (0x564 module-list head = 0x10000; 0x68 module count = 0) instead of
     * bespoke per-field stores. */
    int i_reloc_ws = (int)(c - rom); *c++ = A_BL(pc, 0); pc += 4;   /* patched */
    /* R200-A04: two service dispatches.  &46 is claimed by module 0
     * (chain stops); &27 is not claimed, so module 1 also runs. */
    /* OS_Byte 143: R1=service, R2=value; returns R1=0 if claimed or 255
     * otherwise, with R2 passed through.  &46 is claimed, &27 is not. */
    *c++ = A_MOV_IMM(0, 143);       pc += 4;
    *c++ = A_MOV_IMM(1, 0x46);      pc += 4;
    *c++ = A_MOV_IMM(2, 0x55);      pc += 4;
    *c++ = A_MOV_IMM(12, 6);        pc += 4;
    *c++ = A_SWI(6);                pc += 4;
    *c++ = A_MOV_IMM(6, 1);         pc += 4;
    *c++ = A_MOV_LSL(6, 6, 16);     pc += 4;   /* 0x10000 */
    *c++ = A_ADD_IMM(6, 6, 0x100);  pc += 4;   /* 0x10100 */
    *c++ = A_STR(1, 6, 0x18);       pc += 4;   /* claimed flag @0x10118 */
    *c++ = A_STR(2, 6, 0x1C);       pc += 4;   /* returned value @0x1011C */
    *c++ = A_MOV_IMM(0, 143);       pc += 4;
    *c++ = A_MOV_IMM(1, 0x27);      pc += 4;
    *c++ = A_MOV_IMM(2, 0x66);      pc += 4;
    *c++ = A_MOV_IMM(12, 6);        pc += 4;
    *c++ = A_SWI(6);                pc += 4;
    *c++ = A_MOV_IMM(6, 1);         pc += 4;
    *c++ = A_MOV_LSL(6, 6, 16);     pc += 4;
    *c++ = A_ADD_IMM(6, 6, 0x100);  pc += 4;   /* 0x10100 */
    *c++ = A_STR(1, 6, 0x20);       pc += 4;   /* claimed flag @0x10120 */
    *c++ = A_STR(2, 6, 0x24);       pc += 4;   /* returned value @0x10124 */
    uint32_t chain_loop = pc;
    *c++ = A_CMP_IMM(4, 0);         pc += 4;
    int i_chain_done = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_LDR(5, 4, 4);          pc += 4;   /* module init entry (real +4) */
    *c++ = A_MOV_IMM(0, 0);         pc += 4;   /* R0 = module flags */
    *c++ = A_MOV_REG(12, 4);        pc += 4;   /* R12 = private word (header) */
    *c++ = A_MOV_REG(14, 15);       pc += 4;   /* lr = return address */
    *c++ = A_MOV_REG(15, 5);        pc += 4;   /* jump to init */
    *c++ = A_MOV_IMM(2, 0x68);      pc += 4;
    *c++ = A_LDR(1, 2, 0);          pc += 4;
    *c++ = A_ADD_IMM(1, 1, 1);      pc += 4;
    *c++ = A_STR(1, 2, 0);          pc += 4;   /* count++ */
    *c++ = A_LDR(4, 4, 0);          pc += 4;   /* next module */
    *c++ = A_B(pc, chain_loop);     pc += 4;
    uint32_t chain_done = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    rom[i_chain_done] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_chain_done * 4, chain_done);

    /* Workspace relocation pass: R0 = descriptor table; each entry is
     * { addr, value, flags }; 0xFFFFFFFF addr terminates.  flags bit 0:
     * relocate a ROM pointer (0x038xxxxx) to the physical DRAM copy
     * (0x020xxxxx).  A single pass builds the runtime workspace fields
     * from the ROM descriptor. */
    int i_skip_rw = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;  /* jump over routine */
    relocate_ws_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_STMDB(13, 0x4030u);    pc += 4;   /* save r4, r5, lr */
    *c++ = A_MOV_IMM(0, 0x38);      pc += 4;
    *c++ = A_MOV_LSL(0, 0, 20);     pc += 4;
    *c++ = A_ADD_IMM(0, 0, R2_WS_DESC_OFF & 0xFF0000u); pc += 4;
    *c++ = A_ADD_IMM(0, 0, R2_WS_DESC_OFF & 0xFF00u);   pc += 4;
    *c++ = A_ADD_IMM(0, 0, R2_WS_DESC_OFF & 0xFFu);     pc += 4;
    uint32_t rw_loop = pc;
    *c++ = A_LDR(1, 0, 0);          pc += 4;   /* addr */
    *c++ = A_CMN_IMM(1, 1);         pc += 4;   /* == 0xFFFFFFFF? */
    int i_rw_done = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_LDR(2, 0, 4);          pc += 4;   /* value */
    *c++ = A_LDR(3, 0, 8);          pc += 4;   /* flags */
    *c++ = A_TST_IMM(3, 1);         pc += 4;
    int i_rw_norel = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_LSR_IMM(4, 2, 24); pc += 4;   /* value >> 24 */
    *c++ = A_CMP_IMM(4, 0x03);      pc += 4;   /* ROM window? */
    int i_rw_norom = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_MOV_IMM(5, 0x38);      pc += 4;
    *c++ = A_MOV_LSL(5, 5, 20);     pc += 4;   /* 0x03800000 */
    *c++ = A_SUB_REG(2, 2, 5);      pc += 4;
    *c++ = A_MOV_IMM(5, 2);         pc += 4;
    *c++ = A_MOV_LSL(5, 5, 24);     pc += 4;   /* 0x02000000 physical DRAM */
    *c++ = A_ADD_REG(2, 2, 5);      pc += 4;
    uint32_t rw_store = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_STR(2, 1, 0);          pc += 4;
    *c++ = A_ADD_IMM(0, 0, 12);     pc += 4;
    *c++ = A_B(pc, rw_loop);        pc += 4;
    uint32_t rw_done = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_LDMIA(13, 0x4030u);    pc += 4;
    *c++ = A_MOV_REG(15, 14);       pc += 4;
    rom[i_rw_done] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_rw_done * 4, rw_done);
    rom[i_rw_norel] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_rw_norel * 4, rw_store);
    rom[i_rw_norom] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_rw_norom * 4, rw_store);
    rom[i_reloc_ws] = A_BL(ROM_BASE_ADDR + (uint32_t)i_reloc_ws * 4, relocate_ws_pc);
    rom[i_skip_rw] = A_B(ROM_BASE_ADDR + (uint32_t)i_skip_rw * 4, ROM_BASE_ADDR + (uint32_t)(c - rom) * 4);

    /* R200-A03: finalisation pass.  Walk the module chain in reverse order
     * (last initialised first) and call each non-zero +8 finaliser. */
    *c++ = A_MOV_IMM(7, 4);         pc += 4;   /* module count */
    uint32_t fin_outer = pc;
    *c++ = A_CMP_IMM(7, 0);         pc += 4;
    int i_fin_done = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_SUB_IMM(7, 7, 1);      pc += 4;
    *c++ = A_MOV_IMM(4, 0x56);      pc += 4;
    *c++ = A_MOV_LSL(4, 4, 4);      pc += 4;
    *c++ = A_ADD_IMM(4, 4, 4);      pc += 4;   /* 0x564 */
    *c++ = A_LDR(4, 4, 0);          pc += 4;   /* head */
    *c++ = A_MOV_REG(6, 7);         pc += 4;   /* steps = index */
    uint32_t fin_walk = pc;
    *c++ = A_CMP_IMM(6, 0);         pc += 4;
    int i_fin_this = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_LDR(4, 4, 0);          pc += 4;
    *c++ = A_SUB_IMM(6, 6, 1);      pc += 4;
    *c++ = A_B(pc, fin_walk);       pc += 4;
    uint32_t fin_this = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_LDR(5, 4, 8);          pc += 4;   /* +8 finalise */
    *c++ = A_CMP_IMM(5, 0);         pc += 4;
    int i_fin_next = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_MOV_REG(8, 5);         pc += 4;
    int i_fin_call = (int)(c - rom); *c++ = A_BL(pc, 0); pc += 4;   /* patched */
    uint32_t fin_next = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_B(pc, fin_outer);      pc += 4;
    uint32_t fin_done = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    rom[i_fin_done] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_fin_done * 4, fin_done);
    rom[i_fin_this] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_fin_this * 4, fin_this);
    rom[i_fin_next] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_fin_next * 4, fin_next);

    /* Select ResourceFS through OS_FSControl (SWI 29): deselect, select by
     * name, then read back the active FS identity. */
    *c++ = A_MOV_IMM(0, 1);         pc += 4;
    *c++ = A_MOV_IMM(12, 29);       pc += 4;
    *c++ = A_SWI(29);               pc += 4;   /* deselect */

    *c++ = A_MOV_IMM(0, 0);         pc += 4;
    *c++ = A_MOV_IMM(1, 0x38);      pc += 4;
    *c++ = A_MOV_LSL(1, 1, 20);     pc += 4;
    *c++ = A_ADD_IMM(1, 1, R2_FS_NAME_OFF & 0xFF0000u); pc += 4;
    *c++ = A_ADD_IMM(1, 1, R2_FS_NAME_OFF & 0xFF00u);   pc += 4;
    *c++ = A_ADD_IMM(1, 1, R2_FS_NAME_OFF & 0xFFu);     pc += 4;
    *c++ = A_MOV_IMM(12, 29);       pc += 4;
    *c++ = A_SWI(29);               pc += 4;   /* select ResourceFS */
    *c++ = A_MOV_IMM(0, 21);        pc += 4;
    *c++ = A_MOV_IMM(12, 29);       pc += 4;
    *c++ = A_SWI(29);               pc += 4;   /* read FS identity */

    *c++ = A_MOV_IMM(0, 2);         pc += 4;
    *c++ = A_MOV_IMM(1, 0x38);      pc += 4;
    *c++ = A_MOV_LSL(1, 1, 20);     pc += 4;
    *c++ = A_ADD_IMM(1, 1, R2_TESTFS_NAME_OFF & 0xFF0000u); pc += 4;
    *c++ = A_ADD_IMM(1, 1, R2_TESTFS_NAME_OFF & 0xFF00u);   pc += 4;
    *c++ = A_ADD_IMM(1, 1, R2_TESTFS_NAME_OFF & 0xFFu);     pc += 4;
    *c++ = A_MOV_IMM(2, 9);         pc += 4;
    *c++ = A_MOV_IMM(3, 1);         pc += 4;
    *c++ = A_MOV_LSL(3, 3, 16);     pc += 4;
    *c++ = A_MOV_IMM(12, 29);       pc += 4;
    *c++ = A_SWI(29);               pc += 4;   /* add TESTFS */
    *c++ = A_MOV_IMM(0, 3);         pc += 4;
    *c++ = A_MOV_IMM(2, 9);         pc += 4;
    *c++ = A_MOV_IMM(12, 29);       pc += 4;
    *c++ = A_SWI(29);               pc += 4;   /* remove TESTFS */

    /* Walk the resource descriptor table via OS_WriteS (SWI 1). */
    *c++ = A_MOV_IMM(4, 0x38);      pc += 4;
    *c++ = A_MOV_LSL(4, 4, 20);     pc += 4;
    *c++ = A_ADD_IMM(4, 4, R2_RESOURCE_TABLE_OFF & 0xFF0000u); pc += 4;
    *c++ = A_ADD_IMM(4, 4, R2_RESOURCE_TABLE_OFF & 0xFF00u);   pc += 4;
    *c++ = A_ADD_IMM(4, 4, R2_RESOURCE_TABLE_OFF & 0xFFu);     pc += 4;
    uint32_t res_loop = pc;
    *c++ = A_LDR_POST(0, 4, 4);     pc += 4;   /* name pointer */
    *c++ = A_CMP_IMM(0, 0);         pc += 4;
    int i_res_done = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_MOV_IMM(12, 1);        pc += 4;
    *c++ = A_SWI(1);                pc += 4;   /* OS_WriteS */
    *c++ = A_MOV_IMM(12, 3);        pc += 4;
    *c++ = A_SWI(3);                pc += 4;   /* OS_NewLine */
    *c++ = A_ADD_IMM(4, 4, 8);      pc += 4;   /* skip data pointer + size */
    *c++ = A_B(pc, res_loop);       pc += 4;
    uint32_t res_done = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    rom[i_res_done] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_res_done * 4, res_done);

    /* Initialise the RAMFS file record at 0x3000. */
    *c++ = A_MOV_IMM(1, 0x30);      pc += 4;
    *c++ = A_MOV_LSL(1, 1, 8);      pc += 4;   /* 0x3000 */
    *c++ = A_MOV_IMM(2, 0x38);      pc += 4;
    *c++ = A_MOV_LSL(2, 2, 20);     pc += 4;
    *c++ = A_ADD_IMM(2, 2, R2_RAMFILE_NAME_OFF & 0xFF0000u); pc += 4;
    *c++ = A_ADD_IMM(2, 2, R2_RAMFILE_NAME_OFF & 0xFF00u);   pc += 4;
    *c++ = A_ADD_IMM(2, 2, R2_RAMFILE_NAME_OFF & 0xFFu);     pc += 4;
    *c++ = A_STR(2, 1, 0);          pc += 4;   /* name */
    *c++ = A_MOV_IMM(2, 0x31);      pc += 4;
    *c++ = A_MOV_LSL(2, 2, 8);      pc += 4;   /* 0x3100 */
    *c++ = A_STR(2, 1, 4);          pc += 4;   /* data */
    *c++ = A_MOV_IMM(2, 0);         pc += 4;
    *c++ = A_STR(2, 1, 8);          pc += 4;   /* size */
    *c++ = A_STR(2, 1, 12);         pc += 4;   /* capacity */

    /* RAMFS exercise: register and select RAMFS, save a RAM file, read it
     * back through a handle, delete it, then return to ResourceFS. */
    *c++ = A_MOV_IMM(0, 2);         pc += 4;
    *c++ = A_MOV_IMM(1, 0x38);      pc += 4;
    *c++ = A_MOV_LSL(1, 1, 20);     pc += 4;
    *c++ = A_ADD_IMM(1, 1, R2_RAMFS_NAME_OFF & 0xFF0000u); pc += 4;
    *c++ = A_ADD_IMM(1, 1, R2_RAMFS_NAME_OFF & 0xFF00u);   pc += 4;
    *c++ = A_ADD_IMM(1, 1, R2_RAMFS_NAME_OFF & 0xFFu);     pc += 4;
    *c++ = A_MOV_IMM(2, 2);         pc += 4;
    *c++ = A_MOV_IMM(3, 1);         pc += 4;
    *c++ = A_MOV_LSL(3, 3, 16);     pc += 4;
    *c++ = A_MOV_IMM(12, 29);       pc += 4;
    *c++ = A_SWI(29);               pc += 4;   /* add RAMFS */
    *c++ = A_MOV_IMM(0, 0);         pc += 4;
    *c++ = A_MOV_IMM(1, 0x38);      pc += 4;
    *c++ = A_MOV_LSL(1, 1, 20);     pc += 4;
    *c++ = A_ADD_IMM(1, 1, R2_RAMFS_NAME_OFF & 0xFF0000u); pc += 4;
    *c++ = A_ADD_IMM(1, 1, R2_RAMFS_NAME_OFF & 0xFF00u);   pc += 4;
    *c++ = A_ADD_IMM(1, 1, R2_RAMFS_NAME_OFF & 0xFFu);     pc += 4;
    *c++ = A_MOV_IMM(12, 29);       pc += 4;
    *c++ = A_SWI(29);               pc += 4;   /* select RAMFS */
    *c++ = A_MOV_IMM(4, 0x3E8);     pc += 4;
    *c++ = A_MOV_IMM(5, 0x324);     pc += 4;
    *c++ = A_LDR(5, 5, 0);          pc += 4;
    *c++ = A_STR(5, 4, 0);          pc += 4;   /* active FS marker */

    *c++ = A_MOV_IMM(0, 1);         pc += 4;
    *c++ = A_MOV_IMM(1, 0x38);      pc += 4;
    *c++ = A_MOV_LSL(1, 1, 20);     pc += 4;
    *c++ = A_ADD_IMM(1, 1, R2_RAMFILE_NAME_OFF & 0xFF0000u); pc += 4;
    *c++ = A_ADD_IMM(1, 1, R2_RAMFILE_NAME_OFF & 0xFF00u);   pc += 4;
    *c++ = A_ADD_IMM(1, 1, R2_RAMFILE_NAME_OFF & 0xFFu);     pc += 4;
    *c++ = A_MOV_IMM(4, 0x38);      pc += 4;
    *c++ = A_MOV_LSL(4, 4, 20);     pc += 4;
    *c++ = A_ADD_IMM(4, 4, R2_RAMDATA_OFF & 0xFF0000u); pc += 4;
    *c++ = A_ADD_IMM(4, 4, R2_RAMDATA_OFF & 0xFF00u);   pc += 4;
    *c++ = A_ADD_IMM(4, 4, R2_RAMDATA_OFF & 0xFFu);     pc += 4;
    *c++ = A_ADD_IMM(5, 4, 8);      pc += 4;
    *c++ = A_MOV_IMM(12, 8);        pc += 4;
    *c++ = A_SWI(8);                pc += 4;   /* save RAMFILE */
    *c++ = A_MOV_IMM(0, 0);         pc += 4;
    *c++ = A_MOV_IMM(1, 0x38);      pc += 4;
    *c++ = A_MOV_LSL(1, 1, 20);     pc += 4;
    *c++ = A_ADD_IMM(1, 1, R2_RAMFILE_NAME_OFF & 0xFF0000u); pc += 4;
    *c++ = A_ADD_IMM(1, 1, R2_RAMFILE_NAME_OFF & 0xFF00u);   pc += 4;
    *c++ = A_ADD_IMM(1, 1, R2_RAMFILE_NAME_OFF & 0xFFu);     pc += 4;
    *c++ = A_MOV_IMM(12, 8);        pc += 4;
    *c++ = A_SWI(8);                pc += 4;   /* RAMFILE metadata */

    /* Append three bytes through OS_BPut: open for update, seek to the end,
     * write, close, then refresh the metadata length. */
    *c++ = A_MOV_IMM(0, 0xC0);      pc += 4;
    *c++ = A_MOV_IMM(1, 0x38);      pc += 4;
    *c++ = A_MOV_LSL(1, 1, 20);     pc += 4;
    *c++ = A_ADD_IMM(1, 1, R2_RAMFILE_NAME_OFF & 0xFF0000u); pc += 4;
    *c++ = A_ADD_IMM(1, 1, R2_RAMFILE_NAME_OFF & 0xFF00u);   pc += 4;
    *c++ = A_ADD_IMM(1, 1, R2_RAMFILE_NAME_OFF & 0xFFu);     pc += 4;
    *c++ = A_MOV_IMM(12, 13);       pc += 4;
    *c++ = A_SWI(13);               pc += 4;
    *c++ = A_MOV_IMM(4, 0x400);     pc += 4;
    *c++ = A_STR(0, 4, 0);          pc += 4;   /* handle */
    *c++ = A_MOV_IMM(1, 3);         pc += 4;
    *c++ = A_MOV_IMM(2, 8);         pc += 4;
    *c++ = A_MOV_IMM(0, 0x400);     pc += 4;
    *c++ = A_LDR(0, 0, 0);          pc += 4;
    *c++ = A_MOV_IMM(12, 9);        pc += 4;
    *c++ = A_SWI(9);                pc += 4;   /* seek to 8 */
    *c++ = A_MOV_IMM(0, 0x400);     pc += 4;
    *c++ = A_LDR(0, 0, 0);          pc += 4;
    *c++ = A_MOV_IMM(1, 0x58);      pc += 4;
    *c++ = A_MOV_IMM(12, 11);       pc += 4;
    *c++ = A_SWI(11);               pc += 4;   /* 'X' */
    *c++ = A_MOV_IMM(0, 0x400);     pc += 4;
    *c++ = A_LDR(0, 0, 0);          pc += 4;
    *c++ = A_MOV_IMM(1, 0x59);      pc += 4;
    *c++ = A_MOV_IMM(12, 11);       pc += 4;
    *c++ = A_SWI(11);               pc += 4;   /* 'Y' */
    *c++ = A_MOV_IMM(0, 0x400);     pc += 4;
    *c++ = A_LDR(0, 0, 0);          pc += 4;
    *c++ = A_MOV_IMM(1, 0x5A);      pc += 4;
    *c++ = A_MOV_IMM(12, 11);       pc += 4;
    *c++ = A_SWI(11);               pc += 4;   /* 'Z' */
    *c++ = A_MOV_IMM(0, 0);         pc += 4;
    *c++ = A_MOV_IMM(1, 0x400);     pc += 4;
    *c++ = A_LDR(1, 1, 0);          pc += 4;
    *c++ = A_MOV_IMM(12, 13);       pc += 4;
    *c++ = A_SWI(13);               pc += 4;   /* close */
    *c++ = A_MOV_IMM(0, 0);         pc += 4;
    *c++ = A_MOV_IMM(1, 0x38);      pc += 4;
    *c++ = A_MOV_LSL(1, 1, 20);     pc += 4;
    *c++ = A_ADD_IMM(1, 1, R2_RAMFILE_NAME_OFF & 0xFF0000u); pc += 4;
    *c++ = A_ADD_IMM(1, 1, R2_RAMFILE_NAME_OFF & 0xFF00u);   pc += 4;
    *c++ = A_ADD_IMM(1, 1, R2_RAMFILE_NAME_OFF & 0xFFu);     pc += 4;
    *c++ = A_MOV_IMM(12, 8);        pc += 4;
    *c++ = A_SWI(8);                pc += 4;   /* metadata after append */

    *c++ = A_MOV_IMM(0, 0x40);      pc += 4;
    *c++ = A_MOV_IMM(1, 0x38);      pc += 4;
    *c++ = A_MOV_LSL(1, 1, 20);     pc += 4;
    *c++ = A_ADD_IMM(1, 1, R2_RAMFILE_NAME_OFF & 0xFF0000u); pc += 4;
    *c++ = A_ADD_IMM(1, 1, R2_RAMFILE_NAME_OFF & 0xFF00u);   pc += 4;
    *c++ = A_ADD_IMM(1, 1, R2_RAMFILE_NAME_OFF & 0xFFu);     pc += 4;
    *c++ = A_MOV_IMM(12, 13);       pc += 4;
    *c++ = A_SWI(13);               pc += 4;   /* open RAMFILE */
    *c++ = A_MOV_IMM(4, 0x3E0);     pc += 4;
    *c++ = A_MOV_IMM(5, 0);         pc += 4;
    *c++ = A_STR(5, 4, 0);          pc += 4;   /* count */
    *c++ = A_MOV_IMM(4, 0x3E4);     pc += 4;
    *c++ = A_STR(5, 4, 0);          pc += 4;   /* checksum */
    uint32_t ram_read_loop = pc;
    *c++ = A_MOV_IMM(0, 0x1400u);   pc += 4;   /* handle 1 */
    *c++ = A_LDR(0, 0, 0);          pc += 4;   /* in-use == 0 means EOF */
    *c++ = A_CMP_IMM(0, 0);         pc += 4;
    int i_ram_read_end = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_MOV_IMM(5, 0x1400u);   pc += 4;
    *c++ = A_LDR(1, 5, 12);         pc += 4;   /* pos */
    *c++ = A_LDR(2, 5, 8);          pc += 4;   /* extent */
    *c++ = A_CMP_R(1, 2);           pc += 4;
    int i_ram_read_end2 = (int)(c - rom); *c++ = A_BGE(pc, 0); pc += 4;
    *c++ = A_LDR(3, 5, 4);          pc += 4;   /* data */
    *c++ = A_ADD_REG(3, 3, 1);      pc += 4;
    *c++ = A_LDRB(0, 3, 0);         pc += 4;
    *c++ = A_MOV_IMM(1, 0x3E4);     pc += 4;
    *c++ = A_LDR(2, 1, 0);          pc += 4;
    *c++ = A_ADD_REG(2, 2, 0);      pc += 4;
    *c++ = A_STR(2, 1, 0);          pc += 4;
    *c++ = A_MOV_IMM(1, 0x3E0);     pc += 4;
    *c++ = A_LDR(2, 1, 0);          pc += 4;
    *c++ = A_ADD_IMM(2, 2, 1);      pc += 4;
    *c++ = A_STR(2, 1, 0);          pc += 4;
    *c++ = A_MOV_IMM(1, 0x1400u);   pc += 4;
    *c++ = A_LDR(2, 1, 12);         pc += 4;
    *c++ = A_ADD_IMM(2, 2, 1);      pc += 4;
    *c++ = A_STR(2, 1, 12);         pc += 4;
    *c++ = A_B(pc, ram_read_loop);  pc += 4;
    uint32_t ram_read_end_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    rom[i_ram_read_end] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_ram_read_end * 4, ram_read_end_pc);
    rom[i_ram_read_end2] = A_BGE(ROM_BASE_ADDR + (uint32_t)i_ram_read_end2 * 4, ram_read_end_pc);
    *c++ = A_MOV_IMM(0, 0);         pc += 4;
    *c++ = A_MOV_IMM(1, 1);         pc += 4;
    *c++ = A_MOV_IMM(12, 13);       pc += 4;
    *c++ = A_SWI(13);               pc += 4;   /* close RAMFILE */
    *c++ = A_MOV_IMM(0, 6);         pc += 4;
    *c++ = A_MOV_IMM(1, 0x38);      pc += 4;
    *c++ = A_MOV_LSL(1, 1, 20);     pc += 4;
    *c++ = A_ADD_IMM(1, 1, R2_RAMFILE_NAME_OFF & 0xFF0000u); pc += 4;
    *c++ = A_ADD_IMM(1, 1, R2_RAMFILE_NAME_OFF & 0xFF00u);   pc += 4;
    *c++ = A_ADD_IMM(1, 1, R2_RAMFILE_NAME_OFF & 0xFFu);     pc += 4;
    *c++ = A_MOV_IMM(12, 8);        pc += 4;
    *c++ = A_SWI(8);                pc += 4;   /* delete RAMFILE */
    *c++ = A_MOV_IMM(0, 0);         pc += 4;
    *c++ = A_MOV_IMM(1, 0x38);      pc += 4;
    *c++ = A_MOV_LSL(1, 1, 20);     pc += 4;
    *c++ = A_ADD_IMM(1, 1, R2_FS_NAME_OFF & 0xFF0000u); pc += 4;
    *c++ = A_ADD_IMM(1, 1, R2_FS_NAME_OFF & 0xFF00u);   pc += 4;
    *c++ = A_ADD_IMM(1, 1, R2_FS_NAME_OFF & 0xFFu);     pc += 4;
    *c++ = A_MOV_IMM(12, 29);       pc += 4;
    *c++ = A_SWI(29);               pc += 4;   /* reselect ResourceFS */

    /* Register ADFS as a selectable filing system.  It has no operation
     * table entries yet, so file I/O is rejected rather than faked. */
    *c++ = A_MOV_IMM(0, 2);         pc += 4;
    *c++ = A_MOV_IMM(1, 0x38);      pc += 4;
    *c++ = A_MOV_LSL(1, 1, 20);     pc += 4;
    *c++ = A_ADD_IMM(1, 1, R2_ADFS_NAME_OFF & 0xFF0000u); pc += 4;
    *c++ = A_ADD_IMM(1, 1, R2_ADFS_NAME_OFF & 0xFF00u);   pc += 4;
    *c++ = A_ADD_IMM(1, 1, R2_ADFS_NAME_OFF & 0xFFu);     pc += 4;
    *c++ = A_MOV_IMM(2, 3);         pc += 4;   /* FS number 3 */
    *c++ = A_MOV_IMM(3, 1);         pc += 4;
    *c++ = A_MOV_LSL(3, 3, 16);     pc += 4;
    *c++ = A_MOV_IMM(12, 29);       pc += 4;
    *c++ = A_SWI(29);               pc += 4;   /* add ADFS */
    *c++ = A_MOV_IMM(0, 0);         pc += 4;
    *c++ = A_MOV_IMM(1, 0x38);      pc += 4;
    *c++ = A_MOV_LSL(1, 1, 20);     pc += 4;
    *c++ = A_ADD_IMM(1, 1, R2_ADFS_NAME_OFF & 0xFF0000u); pc += 4;
    *c++ = A_ADD_IMM(1, 1, R2_ADFS_NAME_OFF & 0xFF00u);   pc += 4;
    *c++ = A_ADD_IMM(1, 1, R2_ADFS_NAME_OFF & 0xFFu);     pc += 4;
    *c++ = A_MOV_IMM(12, 29);       pc += 4;
    *c++ = A_SWI(29);               pc += 4;   /* select ADFS */

    *c++ = A_MOV_IMM(4, 0x470);     pc += 4;
    *c++ = A_MOV_IMM(5, 0x324);     pc += 4;
    *c++ = A_LDR(5, 5, 0);          pc += 4;
    *c++ = A_STR(5, 4, 0);          pc += 4;   /* active FS after ADFS select */
    *c++ = A_MOV_IMM(0, 0);         pc += 4;
    *c++ = A_MOV_IMM(1, 0x38);      pc += 4;
    *c++ = A_MOV_LSL(1, 1, 20);     pc += 4;
    *c++ = A_ADD_IMM(1, 1, R2_FS_NAME_OFF & 0xFF0000u); pc += 4;
    *c++ = A_ADD_IMM(1, 1, R2_FS_NAME_OFF & 0xFF00u);   pc += 4;
    *c++ = A_ADD_IMM(1, 1, R2_FS_NAME_OFF & 0xFFu);     pc += 4;
    *c++ = A_MOV_IMM(12, 29);       pc += 4;
    *c++ = A_SWI(29);               pc += 4;   /* reselect ResourceFS */
    *c++ = A_MOV_IMM(4, 0x480);     pc += 4;
    *c++ = A_MOV_IMM(5, 0x324);     pc += 4;
    *c++ = A_LDR(5, 5, 0);          pc += 4;
    *c++ = A_STR(5, 4, 0);          pc += 4;   /* active FS after reselect */

    /* Writable ResourceFS overlay: initialise the SCRATCH record and save
     * the initial PERSIST! payload through OS_File reason 1. */
    *c++ = A_MOV_IMM(1, 0x32);      pc += 4;
    *c++ = A_MOV_LSL(1, 1, 8);      pc += 4;   /* 0x3200 */
    *c++ = A_MOV_IMM(2, 0x38);      pc += 4;
    *c++ = A_MOV_LSL(2, 2, 20);     pc += 4;
    *c++ = A_ADD_IMM(2, 2, R2_SCRATCH_NAME_OFF & 0xFF0000u); pc += 4;
    *c++ = A_ADD_IMM(2, 2, R2_SCRATCH_NAME_OFF & 0xFF00u);   pc += 4;
    *c++ = A_ADD_IMM(2, 2, R2_SCRATCH_NAME_OFF & 0xFFu);     pc += 4;
    *c++ = A_STR(2, 1, 0);          pc += 4;
    *c++ = A_MOV_IMM(2, 0x33);      pc += 4;
    *c++ = A_MOV_LSL(2, 2, 8);      pc += 4;
    *c++ = A_STR(2, 1, 4);          pc += 4;
    *c++ = A_MOV_IMM(2, 0);         pc += 4;
    *c++ = A_STR(2, 1, 8);          pc += 4;
    *c++ = A_STR(2, 1, 12);         pc += 4;

    *c++ = A_MOV_IMM(0, 1);         pc += 4;
    *c++ = A_MOV_IMM(1, 0x38);      pc += 4;
    *c++ = A_MOV_LSL(1, 1, 20);     pc += 4;
    *c++ = A_ADD_IMM(1, 1, R2_SCRATCH_NAME_OFF & 0xFF0000u); pc += 4;
    *c++ = A_ADD_IMM(1, 1, R2_SCRATCH_NAME_OFF & 0xFF00u);   pc += 4;
    *c++ = A_ADD_IMM(1, 1, R2_SCRATCH_NAME_OFF & 0xFFu);     pc += 4;
    *c++ = A_MOV_IMM(4, 0x38);      pc += 4;
    *c++ = A_MOV_LSL(4, 4, 20);     pc += 4;
    *c++ = A_ADD_IMM(4, 4, R2_PERSIST_OFF & 0xFF0000u); pc += 4;
    *c++ = A_ADD_IMM(4, 4, R2_PERSIST_OFF & 0xFF00u);   pc += 4;
    *c++ = A_ADD_IMM(4, 4, R2_PERSIST_OFF & 0xFFu);     pc += 4;
    *c++ = A_ADD_IMM(5, 4, 8);      pc += 4;
    *c++ = A_MOV_IMM(12, 8);        pc += 4;
    *c++ = A_SWI(8);                pc += 4;   /* save SCRATCH */
    *c++ = A_MOV_IMM(0, 0);         pc += 4;
    *c++ = A_MOV_IMM(1, 0x38);      pc += 4;
    *c++ = A_MOV_LSL(1, 1, 20);     pc += 4;
    *c++ = A_ADD_IMM(1, 1, R2_SCRATCH_NAME_OFF & 0xFF0000u); pc += 4;
    *c++ = A_ADD_IMM(1, 1, R2_SCRATCH_NAME_OFF & 0xFF00u);   pc += 4;
    *c++ = A_ADD_IMM(1, 1, R2_SCRATCH_NAME_OFF & 0xFFu);     pc += 4;
    *c++ = A_MOV_IMM(12, 8);        pc += 4;
    *c++ = A_SWI(8);                pc += 4;   /* SCRATCH metadata */

    /* Append XYZ through OS_BPut, close, then reopen and read it back. */
    *c++ = A_MOV_IMM(0, 0xC0);      pc += 4;
    *c++ = A_MOV_IMM(1, 0x38);      pc += 4;
    *c++ = A_MOV_LSL(1, 1, 20);     pc += 4;
    *c++ = A_ADD_IMM(1, 1, R2_SCRATCH_NAME_OFF & 0xFF0000u); pc += 4;
    *c++ = A_ADD_IMM(1, 1, R2_SCRATCH_NAME_OFF & 0xFF00u);   pc += 4;
    *c++ = A_ADD_IMM(1, 1, R2_SCRATCH_NAME_OFF & 0xFFu);     pc += 4;
    *c++ = A_MOV_IMM(12, 13);       pc += 4;
    *c++ = A_SWI(13);               pc += 4;
    *c++ = A_MOV_IMM(4, 0x400);     pc += 4;
    *c++ = A_STR(0, 4, 0);          pc += 4;   /* handle */
    *c++ = A_MOV_IMM(1, 3);         pc += 4;
    *c++ = A_MOV_IMM(2, 8);         pc += 4;
    *c++ = A_MOV_IMM(0, 0x400);     pc += 4;
    *c++ = A_LDR(0, 0, 0);          pc += 4;
    *c++ = A_MOV_IMM(12, 9);        pc += 4;
    *c++ = A_SWI(9);                pc += 4;   /* seek to 8 */
    *c++ = A_MOV_IMM(0, 0x400);     pc += 4;
    *c++ = A_LDR(0, 0, 0);          pc += 4;
    *c++ = A_MOV_IMM(1, 0x58);      pc += 4;
    *c++ = A_MOV_IMM(12, 11);       pc += 4;
    *c++ = A_SWI(11);               pc += 4;   /* 'X' */
    *c++ = A_MOV_IMM(0, 0x400);     pc += 4;
    *c++ = A_LDR(0, 0, 0);          pc += 4;
    *c++ = A_MOV_IMM(1, 0x59);      pc += 4;
    *c++ = A_MOV_IMM(12, 11);       pc += 4;
    *c++ = A_SWI(11);               pc += 4;   /* 'Y' */
    *c++ = A_MOV_IMM(0, 0x400);     pc += 4;
    *c++ = A_LDR(0, 0, 0);          pc += 4;
    *c++ = A_MOV_IMM(1, 0x5A);      pc += 4;
    *c++ = A_MOV_IMM(12, 11);       pc += 4;
    *c++ = A_SWI(11);               pc += 4;   /* 'Z' */
    *c++ = A_MOV_IMM(0, 0);         pc += 4;
    *c++ = A_MOV_IMM(1, 0x400);     pc += 4;
    *c++ = A_LDR(1, 1, 0);          pc += 4;
    *c++ = A_MOV_IMM(12, 13);       pc += 4;
    *c++ = A_SWI(13);               pc += 4;   /* close */
    *c++ = A_MOV_IMM(0, 0);         pc += 4;
    *c++ = A_MOV_IMM(1, 0x38);      pc += 4;
    *c++ = A_MOV_LSL(1, 1, 20);     pc += 4;
    *c++ = A_ADD_IMM(1, 1, R2_SCRATCH_NAME_OFF & 0xFF0000u); pc += 4;
    *c++ = A_ADD_IMM(1, 1, R2_SCRATCH_NAME_OFF & 0xFF00u);   pc += 4;
    *c++ = A_ADD_IMM(1, 1, R2_SCRATCH_NAME_OFF & 0xFFu);     pc += 4;
    *c++ = A_MOV_IMM(12, 8);        pc += 4;
    *c++ = A_SWI(8);                pc += 4;   /* metadata after append */
    *c++ = A_MOV_IMM(2, 0x420);     pc += 4;
    *c++ = A_MOV_IMM(1, 0x3F4);     pc += 4;
    *c++ = A_LDR(1, 1, 0);          pc += 4;
    *c++ = A_STR(1, 2, 0);          pc += 4;   /* append length probe */

    *c++ = A_MOV_IMM(0, 0x40);      pc += 4;
    *c++ = A_MOV_IMM(1, 0x38);      pc += 4;
    *c++ = A_MOV_LSL(1, 1, 20);     pc += 4;
    *c++ = A_ADD_IMM(1, 1, R2_SCRATCH_NAME_OFF & 0xFF0000u); pc += 4;
    *c++ = A_ADD_IMM(1, 1, R2_SCRATCH_NAME_OFF & 0xFF00u);   pc += 4;
    *c++ = A_ADD_IMM(1, 1, R2_SCRATCH_NAME_OFF & 0xFFu);     pc += 4;
    *c++ = A_MOV_IMM(12, 13);       pc += 4;
    *c++ = A_SWI(13);               pc += 4;
    *c++ = A_MOV_IMM(4, 0x400);     pc += 4;
    *c++ = A_STR(0, 4, 0);          pc += 4;   /* reopen handle */
    *c++ = A_MOV_IMM(2, 0x430);     pc += 4;
    *c++ = A_MOV_IMM(0, 0);         pc += 4;
    *c++ = A_STR(0, 2, 0);          pc += 4;   /* read count */
    *c++ = A_MOV_IMM(2, 0x440);     pc += 4;
    *c++ = A_STR(0, 2, 0);          pc += 4;   /* read checksum */
    uint32_t scratch_read_loop = pc;
    *c++ = A_MOV_IMM(0, 0x400);     pc += 4;
    *c++ = A_LDR(0, 0, 0);          pc += 4;
    *c++ = A_MOV_IMM(12, 10);       pc += 4;
    *c++ = A_SWI(10);               pc += 4;   /* OS_BGet */
    *c++ = A_CMP_IMM(0, 0);         pc += 4;
    int i_scratch_eof = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_MOV_IMM(2, 0x440);     pc += 4;
    *c++ = A_LDR(1, 2, 0);          pc += 4;
    *c++ = A_ADD_REG(1, 1, 0);      pc += 4;
    *c++ = A_STR(1, 2, 0);          pc += 4;
    *c++ = A_MOV_IMM(2, 0x430);     pc += 4;
    *c++ = A_LDR(1, 2, 0);          pc += 4;
    *c++ = A_ADD_IMM(1, 1, 1);      pc += 4;
    *c++ = A_STR(1, 2, 0);          pc += 4;
    *c++ = A_B(pc, scratch_read_loop); pc += 4;
    uint32_t scratch_eof_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    rom[i_scratch_eof] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_scratch_eof * 4, scratch_eof_pc);
    *c++ = A_MOV_IMM(0, 0);         pc += 4;
    *c++ = A_MOV_IMM(1, 0x400);     pc += 4;
    *c++ = A_LDR(1, 1, 0);          pc += 4;
    *c++ = A_MOV_IMM(12, 13);       pc += 4;
    *c++ = A_SWI(13);               pc += 4;   /* close */
    *c++ = A_MOV_IMM(0, 6);         pc += 4;
    *c++ = A_MOV_IMM(1, 0x38);      pc += 4;
    *c++ = A_MOV_LSL(1, 1, 20);     pc += 4;
    *c++ = A_ADD_IMM(1, 1, R2_SCRATCH_NAME_OFF & 0xFF0000u); pc += 4;
    *c++ = A_ADD_IMM(1, 1, R2_SCRATCH_NAME_OFF & 0xFF00u);   pc += 4;
    *c++ = A_ADD_IMM(1, 1, R2_SCRATCH_NAME_OFF & 0xFFu);     pc += 4;
    *c++ = A_MOV_IMM(12, 8);        pc += 4;
    *c++ = A_SWI(8);                pc += 4;   /* delete SCRATCH */
    *c++ = A_MOV_IMM(2, 0x450);     pc += 4;
    *c++ = A_MOV_IMM(1, 0x32);      pc += 4;
    *c++ = A_MOV_LSL(1, 1, 8);      pc += 4;
    *c++ = A_LDR(1, 1, 8);          pc += 4;
    *c++ = A_STR(1, 2, 0);          pc += 4;   /* final size */
    *c++ = A_MOV_IMM(0, 0x40);      pc += 4;
    *c++ = A_MOV_IMM(1, 0x38);      pc += 4;
    *c++ = A_MOV_LSL(1, 1, 20);     pc += 4;
    *c++ = A_ADD_IMM(1, 1, R2_SCRATCH_NAME_OFF & 0xFF0000u); pc += 4;
    *c++ = A_ADD_IMM(1, 1, R2_SCRATCH_NAME_OFF & 0xFF00u);   pc += 4;
    *c++ = A_ADD_IMM(1, 1, R2_SCRATCH_NAME_OFF & 0xFFu);     pc += 4;
    *c++ = A_MOV_IMM(12, 13);       pc += 4;
    *c++ = A_SWI(13);               pc += 4;   /* second open after delete */
    *c++ = A_MOV_IMM(2, 0x460);     pc += 4;
    *c++ = A_STR(0, 2, 0);          pc += 4;   /* expect 0 */

    /* Open and read the MESSAGES resource through OS_Find/OS_BGet.  The
     * bytes are validated by count and checksum markers rather than echoed,
     * because the console is already showing the resource-name walk. */
    *c++ = A_MOV_IMM(1, 0);         pc += 4;
    *c++ = A_MOV_IMM(2, 0x6c);      pc += 4;
    *c++ = A_STR(1, 2, 0);          pc += 4;   /* byte count = 0 */
    *c++ = A_MOV_IMM(2, 0x80);      pc += 4;
    *c++ = A_STR(1, 2, 0);          pc += 4;   /* checksum = 0 */
    *c++ = A_MOV_IMM(0, 0x40);      pc += 4;   /* open for read */
    *c++ = A_MOV_IMM(1, 0x38);      pc += 4;
    *c++ = A_MOV_LSL(1, 1, 20);     pc += 4;
    *c++ = A_ADD_IMM(1, 1, R2_RESOURCE1_PREFIX_OFF & 0xFF0000u); pc += 4;
    *c++ = A_ADD_IMM(1, 1, R2_RESOURCE1_PREFIX_OFF & 0xFF00u);   pc += 4;
    *c++ = A_ADD_IMM(1, 1, R2_RESOURCE1_PREFIX_OFF & 0xFFu);     pc += 4;
    *c++ = A_MOV_IMM(12, 13);       pc += 4;
    *c++ = A_SWI(13);               pc += 4;   /* OS_Find (prefixed path) */
    *c++ = A_MOV_IMM(2, 0x354);     pc += 4;
    *c++ = A_STR(0, 2, 0);          pc += 4;   /* handle */
    *c++ = A_CMP_IMM(0, 0);         pc += 4;
    int i_file_done = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    uint32_t file_loop = pc;
    *c++ = A_MOV_IMM(0, 0x354);     pc += 4;
    *c++ = A_LDR(0, 0, 0);          pc += 4;   /* handle */
    *c++ = A_MOV_IMM(12, 10);       pc += 4;
    *c++ = A_SWI(10);               pc += 4;   /* OS_BGet */
    *c++ = A_CMP_IMM(0, 0);         pc += 4;
    int i_file_eof = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_MOV_IMM(2, 0x80);      pc += 4;
    *c++ = A_LDR(1, 2, 0);          pc += 4;
    *c++ = A_ADD_REG(1, 1, 0);      pc += 4;
    *c++ = A_STR(1, 2, 0);          pc += 4;   /* checksum += byte */
    *c++ = A_MOV_IMM(2, 0x6c);      pc += 4;
    *c++ = A_LDR(1, 2, 0);          pc += 4;
    *c++ = A_ADD_IMM(1, 1, 1);      pc += 4;
    *c++ = A_STR(1, 2, 0);          pc += 4;   /* count++ */
    *c++ = A_B(pc, file_loop);      pc += 4;
    uint32_t file_eof_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(1, 1);         pc += 4;
    *c++ = A_MOV_IMM(2, 0x84);      pc += 4;
    *c++ = A_STR(1, 2, 0);          pc += 4;   /* file-read marker */
    uint32_t file_done_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    rom[i_file_eof] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_file_eof * 4, file_eof_pc);
    rom[i_file_done] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_file_done * 4, file_done_pc);

    /* Query MESSAGES through OS_File (object info). */
    *c++ = A_MOV_IMM(0, 0);         pc += 4;
    *c++ = A_MOV_IMM(1, 0x38);      pc += 4;
    *c++ = A_MOV_LSL(1, 1, 20);     pc += 4;
    *c++ = A_ADD_IMM(1, 1, R2_RESOURCE1_NAME_OFF & 0xFF0000u); pc += 4;
    *c++ = A_ADD_IMM(1, 1, R2_RESOURCE1_NAME_OFF & 0xFF00u);   pc += 4;
    *c++ = A_ADD_IMM(1, 1, R2_RESOURCE1_NAME_OFF & 0xFFu);     pc += 4;
    *c++ = A_MOV_IMM(12, 8);        pc += 4;
    *c++ = A_SWI(8);                pc += 4;   /* OS_File reason 0 */
    *c++ = A_MOV_IMM(0, 5);         pc += 4;   /* reason 5: catalogue info */
    *c++ = A_MOV_IMM(1, 0x38);      pc += 4;
    *c++ = A_MOV_LSL(1, 1, 20);     pc += 4;
    *c++ = A_ADD_IMM(1, 1, R2_RESOURCE1_NAME_OFF & 0xFF0000u); pc += 4;
    *c++ = A_ADD_IMM(1, 1, R2_RESOURCE1_NAME_OFF & 0xFF00u);   pc += 4;
    *c++ = A_ADD_IMM(1, 1, R2_RESOURCE1_NAME_OFF & 0xFFu);     pc += 4;
    *c++ = A_MOV_IMM(12, 8);        pc += 4;
    *c++ = A_SWI(8);                pc += 4;   /* OS_File reason 5 */

    /* Query the open file extent through OS_Args reason 0. */
    *c++ = A_MOV_IMM(0, 0x354);     pc += 4;
    *c++ = A_LDR(0, 0, 0);          pc += 4;   /* handle */
    *c++ = A_MOV_IMM(1, 0);         pc += 4;
    *c++ = A_MOV_IMM(12, 9);        pc += 4;
    *c++ = A_SWI(9);                pc += 4;   /* OS_Args */
    *c++ = A_MOV_IMM(3, 0x98);      pc += 4;
    *c++ = A_STR(2, 3, 0);          pc += 4;   /* extent marker */

    /* Bulk-read MESSAGES into a RAM buffer with OS_GBPB.  Request more than
     * the extent so the truncation behaviour is exercised. */
    *c++ = A_MOV_IMM(1, 0x354);     pc += 4;
    *c++ = A_LDR(1, 1, 0);          pc += 4;   /* handle */
    *c++ = A_MOV_IMM(2, 0x20);      pc += 4;
    *c++ = A_MOV_LSL(2, 2, 8);      pc += 4;   /* 0x2000 buffer */
    *c++ = A_MOV_IMM(3, 16);        pc += 4;   /* request 16 bytes */
    *c++ = A_MOV_IMM(4, 0);         pc += 4;   /* file offset 0 */
    *c++ = A_MOV_IMM(0, 3);         pc += 4;   /* reason 3: read at offset */
    *c++ = A_MOV_IMM(12, 12);       pc += 4;
    *c++ = A_SWI(12);               pc += 4;   /* OS_GBPB */
    *c++ = A_MOV_IMM(6, 0x9c);      pc += 4;
    *c++ = A_STR(3, 6, 0);          pc += 4;   /* bytes not transferred */
    *c++ = A_MOV_IMM(6, 0xA0);      pc += 4;
    *c++ = A_STR(4, 6, 0);          pc += 4;   /* updated file offset */
    *c++ = A_MOV_IMM(4, 0x20);      pc += 4;
    *c++ = A_MOV_LSL(4, 4, 8);      pc += 4;   /* 0x2000 */
    *c++ = A_MOV_IMM(5, 13);        pc += 4;
    *c++ = A_MOV_IMM(6, 0);         pc += 4;
    uint32_t gbpb_sum_loop = pc;
    *c++ = A_LDRB_POST(0, 4, 1);    pc += 4;
    *c++ = A_ADD_REG(6, 6, 0);      pc += 4;
    *c++ = A_SUBS_IMM(5, 5, 1);     pc += 4;
    *c++ = A_BNE(pc, gbpb_sum_loop); pc += 4;
    *c++ = A_MOV_IMM(4, 0xA4);      pc += 4;
    *c++ = A_STR(6, 4, 0);          pc += 4;   /* bulk-read checksum */

    /* Close the handle through OS_Find reason 0. */
    *c++ = A_MOV_IMM(0, 0);         pc += 4;
    *c++ = A_MOV_IMM(1, 0x354);     pc += 4;
    *c++ = A_LDR(1, 1, 0);          pc += 4;
    *c++ = A_MOV_IMM(12, 13);       pc += 4;
    *c++ = A_SWI(13);               pc += 4;   /* OS_Find close */

    /* Enumerate the ResourceFS catalogue through OS_GBPB reason 0. */
    *c++ = A_MOV_IMM(0, 0);         pc += 4;
    *c++ = A_MOV_IMM(1, 0x22);      pc += 4;
    *c++ = A_MOV_LSL(1, 1, 8);      pc += 4;   /* 0x2200 buffer */
    *c++ = A_MOV_IMM(2, 8);         pc += 4;
    *c++ = A_MOV_IMM(3, 0);         pc += 4;
    *c++ = A_MOV_IMM(12, 12);       pc += 4;
    *c++ = A_SWI(12);               pc += 4;   /* OS_GBPB reason 0 */

    /* System variable probes: set two integers, then read one back. */
    *c++ = A_MOV_IMM(0, 0x38);      pc += 4;
    *c++ = A_MOV_LSL(0, 0, 20);     pc += 4;
    *c++ = A_ADD_IMM(0, 0, R2_VAR1_NAME_OFF & 0xFF0000u); pc += 4;
    *c++ = A_ADD_IMM(0, 0, R2_VAR1_NAME_OFF & 0xFF00u);   pc += 4;
    *c++ = A_ADD_IMM(0, 0, R2_VAR1_NAME_OFF & 0xFFu);     pc += 4;
    *c++ = A_MOV_IMM(1, 1);         pc += 4;
    *c++ = A_MOV_IMM(12, 23);       pc += 4;
    *c++ = A_SWI(23);               pc += 4;   /* set BootCount */
    *c++ = A_MOV_IMM(0, 0x38);      pc += 4;
    *c++ = A_MOV_LSL(0, 0, 20);     pc += 4;
    *c++ = A_ADD_IMM(0, 0, R2_VAR2_NAME_OFF & 0xFF0000u); pc += 4;
    *c++ = A_ADD_IMM(0, 0, R2_VAR2_NAME_OFF & 0xFF00u);   pc += 4;
    *c++ = A_ADD_IMM(0, 0, R2_VAR2_NAME_OFF & 0xFFu);     pc += 4;
    *c++ = A_MOV_IMM(1, 2);         pc += 4;
    *c++ = A_MOV_LSL(1, 1, 16);     pc += 4;   /* 0x20000 */
    *c++ = A_MOV_IMM(12, 23);       pc += 4;
    *c++ = A_SWI(23);               pc += 4;   /* set HeapBase */
    *c++ = A_MOV_IMM(0, 0x38);      pc += 4;
    *c++ = A_MOV_LSL(0, 0, 20);     pc += 4;
    *c++ = A_ADD_IMM(0, 0, R2_VAR2_NAME_OFF & 0xFF0000u); pc += 4;
    *c++ = A_ADD_IMM(0, 0, R2_VAR2_NAME_OFF & 0xFF00u);   pc += 4;
    *c++ = A_ADD_IMM(0, 0, R2_VAR2_NAME_OFF & 0xFFu);     pc += 4;
    *c++ = A_MOV_IMM(1, 0x19);      pc += 4;
    *c++ = A_MOV_LSL(1, 1, 8);      pc += 4;
    *c++ = A_ADD_IMM(1, 1, 0xD0);   pc += 4;   /* 0x19D0 buffer */
    *c++ = A_MOV_IMM(12, 22);       pc += 4;
    *c++ = A_SWI(22);               pc += 4;   /* read HeapBase */

    /* VDU variable probes: OS_Byte 117/118, OS_Word 0 and
     * OS_ReadVduVariables. */
    *c++ = A_MOV_IMM(0, 118);       pc += 4;
    *c++ = A_MOV_IMM(1, 0);         pc += 4;
    *c++ = A_MOV_IMM(2, 40);        pc += 4;
    *c++ = A_MOV_IMM(12, 6);        pc += 4;
    *c++ = A_SWI(6);                pc += 4;   /* columns := 40 */
    *c++ = A_MOV_IMM(0, 117);       pc += 4;
    *c++ = A_MOV_IMM(1, 0);         pc += 4;
    *c++ = A_MOV_IMM(12, 6);        pc += 4;
    *c++ = A_SWI(6);                pc += 4;   /* read columns */
    *c++ = A_MOV_IMM(6, 0x9B0);     pc += 4;
    *c++ = A_STR(2, 6, 0);          pc += 4;
    *c++ = A_MOV_IMM(0, 118);       pc += 4;
    *c++ = A_MOV_IMM(1, 6);         pc += 4;
    *c++ = A_MOV_IMM(2, 5);         pc += 4;
    *c++ = A_MOV_IMM(12, 6);        pc += 4;
    *c++ = A_SWI(6);                pc += 4;   /* cursor x := 5 */
    *c++ = A_MOV_IMM(0, 117);       pc += 4;
    *c++ = A_MOV_IMM(1, 6);         pc += 4;
    *c++ = A_MOV_IMM(12, 6);        pc += 4;
    *c++ = A_SWI(6);                pc += 4;   /* read cursor x */
    *c++ = A_MOV_IMM(6, 0x9C0);     pc += 4;
    *c++ = A_STR(2, 6, 0);          pc += 4;
    *c++ = A_MOV_IMM(6, 0x70);      pc += 4;
    *c++ = A_LDRB(3, 6, 0);         pc += 4;
    *c++ = A_MOV_IMM(6, 0x9D0);     pc += 4;
    *c++ = A_STR(3, 6, 0);          pc += 4;   /* live console column */
    *c++ = A_MOV_IMM(1, 0x9E0);     pc += 4;
    *c++ = A_MOV_IMM(2, 1);         pc += 4;
    *c++ = A_STR(2, 1, 0);          pc += 4;   /* OS_Word 0: rows */
    *c++ = A_MOV_IMM(0, 0);         pc += 4;
    *c++ = A_MOV_IMM(12, 7);        pc += 4;
    *c++ = A_SWI(7);                pc += 4;
    *c++ = A_MOV_IMM(1, 0x7C0);     pc += 4;
    *c++ = A_MOV_IMM(2, 0);         pc += 4;
    *c++ = A_STR(2, 1, 0);          pc += 4;
    *c++ = A_MOV_IMM(2, 6);         pc += 4;
    *c++ = A_STR(2, 1, 4);          pc += 4;
    *c++ = A_MOV_IMM(2, 7);         pc += 4;
    *c++ = A_STR(2, 1, 8);          pc += 4;
    *c++ = A_MOV_IMM(2, 9);         pc += 4;
    *c++ = A_STR(2, 1, 12);         pc += 4;
    *c++ = A_MOV_IMM(2, 13);        pc += 4;
    *c++ = A_STR(2, 1, 16);         pc += 4;
    *c++ = A_MOV_IMM(2, 14);        pc += 4;
    *c++ = A_STR(2, 1, 20);         pc += 4;
    *c++ = A_MOV_IMM(2, 0);         pc += 4;
    *c++ = A_SUB_IMM(2, 2, 1);      pc += 4;
    *c++ = A_STR(2, 1, 24);         pc += 4;   /* -1 terminator */
    *c++ = A_MOV_IMM(0, 0x7C0);     pc += 4;
    *c++ = A_MOV_IMM(1, 0x11);      pc += 4;
    *c++ = A_MOV_LSL(1, 1, 8);      pc += 4;   /* 0x1100 */
    *c++ = A_MOV_IMM(12, 31);       pc += 4;
    *c++ = A_SWI(53);               pc += 4;   /* OS_ReadVduVariables (&35) */

    /* Wrap probe: a 10-column window, cursor at the right edge. */
    *c++ = A_MOV_IMM(6, 0x70);      pc += 4;
    *c++ = A_LDRB(3, 6, 0);         pc += 4;
    *c++ = A_MOV_IMM(6, 0xAA0);     pc += 4;
    *c++ = A_STR(3, 6, 0);          pc += 4;
    *c++ = A_MOV_IMM(6, 0x74);      pc += 4;
    *c++ = A_LDRB(3, 6, 0);         pc += 4;
    *c++ = A_MOV_IMM(6, 0xAB0);     pc += 4;
    *c++ = A_STR(3, 6, 0);          pc += 4;
    *c++ = A_MOV_IMM(0, 168);       pc += 4;
    *c++ = A_MOV_IMM(1, 9);         pc += 4;
    *c++ = A_MOV_IMM(12, 6);        pc += 4;
    *c++ = A_SWI(6);                pc += 4;
    *c++ = A_MOV_IMM(0, 118);       pc += 4;
    *c++ = A_MOV_IMM(1, 6);         pc += 4;
    *c++ = A_MOV_IMM(2, 9);         pc += 4;
    *c++ = A_MOV_IMM(12, 6);        pc += 4;
    *c++ = A_SWI(6);                pc += 4;
    *c++ = A_MOV_IMM(0, 118);       pc += 4;
    *c++ = A_MOV_IMM(1, 7);         pc += 4;
    *c++ = A_MOV_IMM(2, 0);         pc += 4;
    *c++ = A_MOV_IMM(12, 6);        pc += 4;
    *c++ = A_SWI(6);                pc += 4;
    *c++ = A_MOV_IMM(6, 0x7D0);     pc += 4;
    *c++ = A_MOV_IMM(3, 0);         pc += 4;
    *c++ = A_STR(3, 6, 0);          pc += 4;   /* clear pending */
    *c++ = A_MOV_IMM(0, 0x41);      pc += 4;
    *c++ = A_MOV_IMM(12, 0);        pc += 4;
    *c++ = A_SWI(0);                pc += 4;   /* write 'A' -> wrap */
    *c++ = A_MOV_IMM(6, 0x70);      pc += 4;
    *c++ = A_LDRB(3, 6, 0);         pc += 4;
    *c++ = A_MOV_IMM(6, 0xA60);     pc += 4;
    *c++ = A_STR(3, 6, 0);          pc += 4;
    *c++ = A_MOV_IMM(6, 0x74);      pc += 4;
    *c++ = A_LDRB(3, 6, 0);         pc += 4;
    *c++ = A_MOV_IMM(6, 0xA70);     pc += 4;
    *c++ = A_STR(3, 6, 0);          pc += 4;
    *c++ = A_MOV_IMM(0, 167);       pc += 4;
    *c++ = A_MOV_IMM(1, 2);         pc += 4;
    *c++ = A_MOV_IMM(12, 6);        pc += 4;
    *c++ = A_SWI(6);                pc += 4;   /* bottom = 2 */
    *c++ = A_MOV_IMM(0, 118);       pc += 4;
    *c++ = A_MOV_IMM(1, 6);         pc += 4;
    *c++ = A_MOV_IMM(2, 0);         pc += 4;
    *c++ = A_MOV_IMM(12, 6);        pc += 4;
    *c++ = A_SWI(6);                pc += 4;
    *c++ = A_MOV_IMM(0, 118);       pc += 4;
    *c++ = A_MOV_IMM(1, 7);         pc += 4;
    *c++ = A_MOV_IMM(2, 2);         pc += 4;
    *c++ = A_MOV_IMM(12, 6);        pc += 4;
    *c++ = A_SWI(6);                pc += 4;   /* cursor y = bottom */
    *c++ = A_MOV_IMM(12, 3);        pc += 4;
    *c++ = A_SWI(3);                pc += 4;   /* newline -> scroll */
    *c++ = A_MOV_IMM(6, 0x74);      pc += 4;
    *c++ = A_LDRB(3, 6, 0);         pc += 4;
    *c++ = A_MOV_IMM(6, 0xA80);     pc += 4;
    *c++ = A_STR(3, 6, 0);          pc += 4;
    *c++ = A_MOV_IMM(6, 0x7C0);     pc += 4;
    *c++ = A_LDR(3, 6, 0);          pc += 4;
    *c++ = A_MOV_IMM(6, 0xA90);     pc += 4;
    *c++ = A_STR(3, 6, 0);          pc += 4;
    *c++ = A_MOV_IMM(0, 167);       pc += 4;
    *c++ = A_MOV_IMM(1, 31);        pc += 4;
    *c++ = A_MOV_IMM(12, 6);        pc += 4;
    *c++ = A_SWI(6);                pc += 4;
    *c++ = A_MOV_IMM(0, 168);       pc += 4;
    *c++ = A_MOV_IMM(1, 79);        pc += 4;
    *c++ = A_MOV_IMM(12, 6);        pc += 4;
    *c++ = A_SWI(6);                pc += 4;
    *c++ = A_MOV_IMM(0, 118);       pc += 4;
    *c++ = A_MOV_IMM(1, 6);         pc += 4;
    *c++ = A_MOV_IMM(2, 0);         pc += 4;
    *c++ = A_MOV_IMM(12, 6);        pc += 4;
    *c++ = A_SWI(6);                pc += 4;
    *c++ = A_MOV_IMM(0, 118);       pc += 4;
    *c++ = A_MOV_IMM(1, 7);         pc += 4;
    *c++ = A_MOV_IMM(2, 0);         pc += 4;
    *c++ = A_MOV_IMM(12, 6);        pc += 4;
    *c++ = A_SWI(6);                pc += 4;
    *c++ = A_MOV_IMM(6, 0xAA0);     pc += 4;
    *c++ = A_LDR(3, 6, 0);          pc += 4;
    *c++ = A_MOV_IMM(6, 0x70);      pc += 4;
    *c++ = A_STRB(3, 6, 0);         pc += 4;
    *c++ = A_MOV_IMM(6, 0xAB0);     pc += 4;
    *c++ = A_LDR(3, 6, 0);          pc += 4;
    *c++ = A_MOV_IMM(6, 0x74);      pc += 4;
    *c++ = A_STRB(3, 6, 0);         pc += 4;

    /* Keyboard probe: read the injected key, flush, then confirm empty. */
    *c++ = A_MOV_IMM(0, 121);       pc += 4;
    *c++ = A_MOV_IMM(1, 0);         pc += 4;
    *c++ = A_MOV_IMM(12, 6);        pc += 4;
    *c++ = A_SWI(6);                pc += 4;
    *c++ = A_MOV_IMM(6, 0xA50);     pc += 4;
    *c++ = A_STR(1, 6, 0);          pc += 4;
    *c++ = A_MOV_IMM(0, 15);        pc += 4;
    *c++ = A_MOV_IMM(1, 0);         pc += 4;
    *c++ = A_MOV_IMM(12, 6);        pc += 4;
    *c++ = A_SWI(6);                pc += 4;
    *c++ = A_MOV_IMM(0, 121);       pc += 4;
    *c++ = A_MOV_IMM(1, 0);         pc += 4;
    *c++ = A_MOV_IMM(12, 6);        pc += 4;
    *c++ = A_SWI(6);                pc += 4;
    *c++ = A_MOV_IMM(6, 0xA40);     pc += 4;
    *c++ = A_STR(1, 6, 0);          pc += 4;

    /* VDU 30/31 probe: home, then position the cursor at 5,2. */
    *c++ = A_MOV_IMM(6, 0x70);      pc += 4;
    *c++ = A_LDRB(3, 6, 0);         pc += 4;
    *c++ = A_MOV_IMM(6, 0xAA0);     pc += 4;
    *c++ = A_STR(3, 6, 0);          pc += 4;
    *c++ = A_MOV_IMM(6, 0x74);      pc += 4;
    *c++ = A_LDRB(3, 6, 0);         pc += 4;
    *c++ = A_MOV_IMM(6, 0xAB0);     pc += 4;
    *c++ = A_STR(3, 6, 0);          pc += 4;
    *c++ = A_MOV_IMM(0, 30);        pc += 4;
    *c++ = A_MOV_IMM(12, 0);        pc += 4;
    *c++ = A_SWI(0);                pc += 4;   /* VDU 30 */
    *c++ = A_MOV_IMM(6, 0x70);      pc += 4;
    *c++ = A_LDRB(3, 6, 0);         pc += 4;
    *c++ = A_MOV_IMM(6, 0xAC0);     pc += 4;
    *c++ = A_STR(3, 6, 0);          pc += 4;
    *c++ = A_MOV_IMM(6, 0x74);      pc += 4;
    *c++ = A_LDRB(3, 6, 0);         pc += 4;
    *c++ = A_MOV_IMM(6, 0xAD0);     pc += 4;
    *c++ = A_STR(3, 6, 0);          pc += 4;
    *c++ = A_MOV_IMM(0, 31);        pc += 4;
    *c++ = A_MOV_IMM(12, 0);        pc += 4;
    *c++ = A_SWI(0);                pc += 4;   /* VDU 31 */
    *c++ = A_MOV_IMM(0, 5);         pc += 4;
    *c++ = A_SWI(0);                pc += 4;
    *c++ = A_MOV_IMM(0, 2);         pc += 4;
    *c++ = A_SWI(0);                pc += 4;
    *c++ = A_MOV_IMM(6, 0x70);      pc += 4;
    *c++ = A_LDRB(3, 6, 0);         pc += 4;
    *c++ = A_MOV_IMM(6, 0xAE0);     pc += 4;
    *c++ = A_STR(3, 6, 0);          pc += 4;
    *c++ = A_MOV_IMM(6, 0x74);      pc += 4;
    *c++ = A_LDRB(3, 6, 0);         pc += 4;
    *c++ = A_MOV_IMM(6, 0xAF0);     pc += 4;
    *c++ = A_STR(3, 6, 0);          pc += 4;

    /* OS_WriteI+"A" (SWI &141) writes one glyph and advances the cursor. */
    *c++ = A_MOV_IMM(6, 0x70);      pc += 4;
    *c++ = A_LDRB(3, 6, 0);         pc += 4;
    *c++ = A_MOV_IMM(6, 0x1BC0);    pc += 4;
    *c++ = A_STR(3, 6, 0);          pc += 4;
    *c++ = A_SWI(0x141);            pc += 4;
    *c++ = A_MOV_IMM(6, 0x70);      pc += 4;
    *c++ = A_LDRB(3, 6, 0);         pc += 4;
    *c++ = A_MOV_IMM(6, 0x1CC0);    pc += 4;
    *c++ = A_STR(3, 6, 0);          pc += 4;
    *c++ = A_MOV_IMM(6, 0xAA0);     pc += 4;
    *c++ = A_LDR(3, 6, 0);          pc += 4;
    *c++ = A_MOV_IMM(6, 0x70);      pc += 4;
    *c++ = A_STRB(3, 6, 0);         pc += 4;
    *c++ = A_MOV_IMM(6, 0xAB0);     pc += 4;
    *c++ = A_LDR(3, 6, 0);          pc += 4;
    *c++ = A_MOV_IMM(6, 0x74);      pc += 4;
    *c++ = A_STRB(3, 6, 0);         pc += 4;

    /* Window and cursor-control probes: VDU 28/26/8/9/10/11/12/13/127. */
    *c++ = A_MOV_IMM(0, 28);        pc += 4;
    *c++ = A_MOV_IMM(12, 0);        pc += 4;
    *c++ = A_SWI(0);                pc += 4;
    *c++ = A_MOV_IMM(0, 2);        pc += 4;
    *c++ = A_MOV_IMM(12, 0);        pc += 4;
    *c++ = A_SWI(0);                pc += 4;
    *c++ = A_MOV_IMM(0, 5);        pc += 4;
    *c++ = A_MOV_IMM(12, 0);        pc += 4;
    *c++ = A_SWI(0);                pc += 4;
    *c++ = A_MOV_IMM(0, 9);        pc += 4;
    *c++ = A_MOV_IMM(12, 0);        pc += 4;
    *c++ = A_SWI(0);                pc += 4;
    *c++ = A_MOV_IMM(0, 3);        pc += 4;
    *c++ = A_MOV_IMM(12, 0);        pc += 4;
    *c++ = A_SWI(0);                pc += 4;
    *c++ = A_MOV_IMM(3, 0x78);       pc += 4;
    *c++ = A_MOV_LSL(3, 3, 4);       pc += 4;
    *c++ = A_LDR(3, 3, 8);       pc += 4;
    *c++ = A_MOV_IMM(6, 0xB00);      pc += 4;
    *c++ = A_ADD_IMM(6, 6, 0); pc += 4;
    *c++ = A_STR(3, 6, 0);           pc += 4;
    *c++ = A_MOV_IMM(3, 0x78);       pc += 4;
    *c++ = A_MOV_LSL(3, 3, 4);       pc += 4;
    *c++ = A_LDR(3, 3, 12);       pc += 4;
    *c++ = A_MOV_IMM(6, 0xB00);      pc += 4;
    *c++ = A_ADD_IMM(6, 6, 4); pc += 4;
    *c++ = A_STR(3, 6, 0);           pc += 4;
    *c++ = A_MOV_IMM(3, 0x78);       pc += 4;
    *c++ = A_MOV_LSL(3, 3, 4);       pc += 4;
    *c++ = A_LDR(3, 3, 16);       pc += 4;
    *c++ = A_MOV_IMM(6, 0xB00);      pc += 4;
    *c++ = A_ADD_IMM(6, 6, 8); pc += 4;
    *c++ = A_STR(3, 6, 0);           pc += 4;
    *c++ = A_MOV_IMM(3, 0x78);       pc += 4;
    *c++ = A_MOV_LSL(3, 3, 4);       pc += 4;
    *c++ = A_LDR(3, 3, 20);       pc += 4;
    *c++ = A_MOV_IMM(6, 0xB00);      pc += 4;
    *c++ = A_ADD_IMM(6, 6, 12); pc += 4;
    *c++ = A_STR(3, 6, 0);           pc += 4;
    *c++ = A_MOV_IMM(6, 0x70);     pc += 4;
    *c++ = A_LDRB(3, 6, 0);          pc += 4;
    *c++ = A_MOV_IMM(6, 0xB00);      pc += 4;
    *c++ = A_ADD_IMM(6, 6, 16); pc += 4;
    *c++ = A_STR(3, 6, 0);           pc += 4;
    *c++ = A_MOV_IMM(6, 0x74);     pc += 4;
    *c++ = A_LDRB(3, 6, 0);          pc += 4;
    *c++ = A_MOV_IMM(6, 0xB00);      pc += 4;
    *c++ = A_ADD_IMM(6, 6, 20); pc += 4;
    *c++ = A_STR(3, 6, 0);           pc += 4;
    *c++ = A_MOV_IMM(0, 9);        pc += 4;
    *c++ = A_MOV_IMM(12, 0);        pc += 4;
    *c++ = A_SWI(0);                pc += 4;
    *c++ = A_MOV_IMM(6, 0x70);     pc += 4;
    *c++ = A_LDRB(3, 6, 0);          pc += 4;
    *c++ = A_MOV_IMM(6, 0xB00);      pc += 4;
    *c++ = A_ADD_IMM(6, 6, 24); pc += 4;
    *c++ = A_STR(3, 6, 0);           pc += 4;
    *c++ = A_MOV_IMM(0, 8);        pc += 4;
    *c++ = A_MOV_IMM(12, 0);        pc += 4;
    *c++ = A_SWI(0);                pc += 4;
    *c++ = A_MOV_IMM(6, 0x70);     pc += 4;
    *c++ = A_LDRB(3, 6, 0);          pc += 4;
    *c++ = A_MOV_IMM(6, 0xB00);      pc += 4;
    *c++ = A_ADD_IMM(6, 6, 28); pc += 4;
    *c++ = A_STR(3, 6, 0);           pc += 4;
    *c++ = A_MOV_IMM(0, 10);        pc += 4;
    *c++ = A_MOV_IMM(12, 0);        pc += 4;
    *c++ = A_SWI(0);                pc += 4;
    *c++ = A_MOV_IMM(6, 0x74);     pc += 4;
    *c++ = A_LDRB(3, 6, 0);          pc += 4;
    *c++ = A_MOV_IMM(6, 0xB00);      pc += 4;
    *c++ = A_ADD_IMM(6, 6, 32); pc += 4;
    *c++ = A_STR(3, 6, 0);           pc += 4;
    *c++ = A_MOV_IMM(0, 11);        pc += 4;
    *c++ = A_MOV_IMM(12, 0);        pc += 4;
    *c++ = A_SWI(0);                pc += 4;
    *c++ = A_MOV_IMM(6, 0x74);     pc += 4;
    *c++ = A_LDRB(3, 6, 0);          pc += 4;
    *c++ = A_MOV_IMM(6, 0xB00);      pc += 4;
    *c++ = A_ADD_IMM(6, 6, 36); pc += 4;
    *c++ = A_STR(3, 6, 0);           pc += 4;
    *c++ = A_MOV_IMM(0, 13);        pc += 4;
    *c++ = A_MOV_IMM(12, 0);        pc += 4;
    *c++ = A_SWI(0);                pc += 4;
    *c++ = A_MOV_IMM(6, 0x70);     pc += 4;
    *c++ = A_LDRB(3, 6, 0);          pc += 4;
    *c++ = A_MOV_IMM(6, 0xB00);      pc += 4;
    *c++ = A_ADD_IMM(6, 6, 40); pc += 4;
    *c++ = A_STR(3, 6, 0);           pc += 4;
    *c++ = A_MOV_IMM(6, 0x74);     pc += 4;
    *c++ = A_LDRB(3, 6, 0);          pc += 4;
    *c++ = A_MOV_IMM(6, 0xB00);      pc += 4;
    *c++ = A_ADD_IMM(6, 6, 44); pc += 4;
    *c++ = A_STR(3, 6, 0);           pc += 4;
    *c++ = A_MOV_IMM(0, 26);        pc += 4;
    *c++ = A_MOV_IMM(12, 0);        pc += 4;
    *c++ = A_SWI(0);                pc += 4;
    *c++ = A_MOV_IMM(3, 0x78);       pc += 4;
    *c++ = A_MOV_LSL(3, 3, 4);       pc += 4;
    *c++ = A_LDR(3, 3, 8);       pc += 4;
    *c++ = A_MOV_IMM(6, 0xB00);      pc += 4;
    *c++ = A_ADD_IMM(6, 6, 52); pc += 4;
    *c++ = A_STR(3, 6, 0);           pc += 4;
    *c++ = A_MOV_IMM(3, 0x78);       pc += 4;
    *c++ = A_MOV_LSL(3, 3, 4);       pc += 4;
    *c++ = A_LDR(3, 3, 12);       pc += 4;
    *c++ = A_MOV_IMM(6, 0xB00);      pc += 4;
    *c++ = A_ADD_IMM(6, 6, 56); pc += 4;
    *c++ = A_STR(3, 6, 0);           pc += 4;
    *c++ = A_MOV_IMM(3, 0x78);       pc += 4;
    *c++ = A_MOV_LSL(3, 3, 4);       pc += 4;
    *c++ = A_LDR(3, 3, 16);       pc += 4;
    *c++ = A_MOV_IMM(6, 0xB00);      pc += 4;
    *c++ = A_ADD_IMM(6, 6, 60); pc += 4;
    *c++ = A_STR(3, 6, 0);           pc += 4;
    *c++ = A_MOV_IMM(3, 0x78);       pc += 4;
    *c++ = A_MOV_LSL(3, 3, 4);       pc += 4;
    *c++ = A_LDR(3, 3, 20);       pc += 4;
    *c++ = A_MOV_IMM(6, 0xB00);      pc += 4;
    *c++ = A_ADD_IMM(6, 6, 64); pc += 4;
    *c++ = A_STR(3, 6, 0);           pc += 4;
    *c++ = A_MOV_IMM(6, 0x70);     pc += 4;
    *c++ = A_LDRB(3, 6, 0);          pc += 4;
    *c++ = A_MOV_IMM(6, 0xB00);      pc += 4;
    *c++ = A_ADD_IMM(6, 6, 68); pc += 4;
    *c++ = A_STR(3, 6, 0);           pc += 4;
    *c++ = A_MOV_IMM(6, 0x74);     pc += 4;
    *c++ = A_LDRB(3, 6, 0);          pc += 4;
    *c++ = A_MOV_IMM(6, 0xB00);      pc += 4;
    *c++ = A_ADD_IMM(6, 6, 72); pc += 4;
    *c++ = A_STR(3, 6, 0);           pc += 4;
    *c++ = A_MOV_IMM(0, 28);        pc += 4;
    *c++ = A_MOV_IMM(12, 0);        pc += 4;
    *c++ = A_SWI(0);                pc += 4;
    *c++ = A_MOV_IMM(0, 0);        pc += 4;
    *c++ = A_MOV_IMM(12, 0);        pc += 4;
    *c++ = A_SWI(0);                pc += 4;
    *c++ = A_MOV_IMM(0, 30);        pc += 4;
    *c++ = A_MOV_IMM(12, 0);        pc += 4;
    *c++ = A_SWI(0);                pc += 4;
    *c++ = A_MOV_IMM(0, 79);        pc += 4;
    *c++ = A_MOV_IMM(12, 0);        pc += 4;
    *c++ = A_SWI(0);                pc += 4;
    *c++ = A_MOV_IMM(0, 28);        pc += 4;
    *c++ = A_MOV_IMM(12, 0);        pc += 4;
    *c++ = A_SWI(0);                pc += 4;
    *c++ = A_MOV_IMM(0, 31);        pc += 4;
    *c++ = A_MOV_IMM(12, 0);        pc += 4;
    *c++ = A_SWI(0);                pc += 4;
    *c++ = A_MOV_IMM(0, 6);        pc += 4;
    *c++ = A_MOV_IMM(12, 0);        pc += 4;
    *c++ = A_SWI(0);                pc += 4;
    *c++ = A_MOV_IMM(0, 28);        pc += 4;
    *c++ = A_MOV_IMM(12, 0);        pc += 4;
    *c++ = A_SWI(0);                pc += 4;
    *c++ = A_MOV_IMM(0, 65);        pc += 4;
    *c++ = A_MOV_IMM(12, 0);        pc += 4;
    *c++ = A_SWI(0);                pc += 4;
    *c++ = A_MOV_IMM(0, 2);          pc += 4;
    *c++ = A_MOV_LSL(0, 0, 24);      pc += 4;
    *c++ = A_MOV_IMM(1, 0x4600);     pc += 4;
    *c++ = A_ADD_REG(0, 0, 1);       pc += 4;
    *c++ = A_ADD_IMM(0, 0, 6);   pc += 4;
    *c++ = A_LDRB(3, 0, 0);          pc += 4;
    *c++ = A_MOV_IMM(6, 0xB00);      pc += 4;
    *c++ = A_ADD_IMM(6, 6, 84); pc += 4;
    *c++ = A_STR(3, 6, 0);           pc += 4;
    *c++ = A_MOV_IMM(0, 12);        pc += 4;
    *c++ = A_MOV_IMM(12, 0);        pc += 4;
    *c++ = A_SWI(0);                pc += 4;
    *c++ = A_MOV_IMM(6, 0x70);     pc += 4;
    *c++ = A_LDRB(3, 6, 0);          pc += 4;
    *c++ = A_MOV_IMM(6, 0xB00);      pc += 4;
    *c++ = A_ADD_IMM(6, 6, 76); pc += 4;
    *c++ = A_STR(3, 6, 0);           pc += 4;
    *c++ = A_MOV_IMM(6, 0x74);     pc += 4;
    *c++ = A_LDRB(3, 6, 0);          pc += 4;
    *c++ = A_MOV_IMM(6, 0xB00);      pc += 4;
    *c++ = A_ADD_IMM(6, 6, 80); pc += 4;
    *c++ = A_STR(3, 6, 0);           pc += 4;
    *c++ = A_MOV_IMM(0, 2);          pc += 4;
    *c++ = A_MOV_LSL(0, 0, 24);      pc += 4;
    *c++ = A_MOV_IMM(1, 0x4600);     pc += 4;
    *c++ = A_ADD_REG(0, 0, 1);       pc += 4;
    *c++ = A_ADD_IMM(0, 0, 6);   pc += 4;
    *c++ = A_LDRB(3, 0, 0);          pc += 4;
    *c++ = A_MOV_IMM(6, 0xB00);      pc += 4;
    *c++ = A_ADD_IMM(6, 6, 88); pc += 4;
    *c++ = A_STR(3, 6, 0);           pc += 4;
    *c++ = A_MOV_IMM(0, 26);        pc += 4;
    *c++ = A_MOV_IMM(12, 0);        pc += 4;
    *c++ = A_SWI(0);                pc += 4;
    *c++ = A_MOV_IMM(0, 31);        pc += 4;
    *c++ = A_MOV_IMM(12, 0);        pc += 4;
    *c++ = A_SWI(0);                pc += 4;
    *c++ = A_MOV_IMM(0, 4);        pc += 4;
    *c++ = A_MOV_IMM(12, 0);        pc += 4;
    *c++ = A_SWI(0);                pc += 4;
    *c++ = A_MOV_IMM(0, 4);        pc += 4;
    *c++ = A_MOV_IMM(12, 0);        pc += 4;
    *c++ = A_SWI(0);                pc += 4;
    *c++ = A_MOV_IMM(0, 65);        pc += 4;
    *c++ = A_MOV_IMM(12, 0);        pc += 4;
    *c++ = A_SWI(0);                pc += 4;
    *c++ = A_MOV_IMM(0, 2);          pc += 4;
    *c++ = A_MOV_LSL(0, 0, 24);      pc += 4;
    *c++ = A_MOV_IMM(1, 0x0A00);     pc += 4;
    *c++ = A_ADD_REG(0, 0, 1);       pc += 4;
    *c++ = A_ADD_IMM(0, 0, 4);   pc += 4;
    *c++ = A_LDRB(3, 0, 0);          pc += 4;
    *c++ = A_MOV_IMM(6, 0xB00);      pc += 4;
    *c++ = A_ADD_IMM(6, 6, 92); pc += 4;
    *c++ = A_STR(3, 6, 0);           pc += 4;
    *c++ = A_MOV_IMM(0, 31);        pc += 4;
    *c++ = A_MOV_IMM(12, 0);        pc += 4;
    *c++ = A_SWI(0);                pc += 4;
    *c++ = A_MOV_IMM(0, 5);        pc += 4;
    *c++ = A_MOV_IMM(12, 0);        pc += 4;
    *c++ = A_SWI(0);                pc += 4;
    *c++ = A_MOV_IMM(0, 4);        pc += 4;
    *c++ = A_MOV_IMM(12, 0);        pc += 4;
    *c++ = A_SWI(0);                pc += 4;
    *c++ = A_MOV_IMM(0, 127);        pc += 4;
    *c++ = A_MOV_IMM(12, 0);        pc += 4;
    *c++ = A_SWI(0);                pc += 4;
    *c++ = A_MOV_IMM(6, 0x70);     pc += 4;
    *c++ = A_LDRB(3, 6, 0);          pc += 4;
    *c++ = A_MOV_IMM(6, 0xB00);      pc += 4;
    *c++ = A_ADD_IMM(6, 6, 48); pc += 4;
    *c++ = A_STR(3, 6, 0);           pc += 4;
    *c++ = A_MOV_IMM(0, 2);          pc += 4;
    *c++ = A_MOV_LSL(0, 0, 24);      pc += 4;
    *c++ = A_MOV_IMM(1, 0x0A00);     pc += 4;
    *c++ = A_ADD_REG(0, 0, 1);       pc += 4;
    *c++ = A_ADD_IMM(0, 0, 4);   pc += 4;
    *c++ = A_LDRB(3, 0, 0);          pc += 4;
    *c++ = A_MOV_IMM(6, 0xB00);      pc += 4;
    *c++ = A_ADD_IMM(6, 6, 96); pc += 4;
    *c++ = A_STR(3, 6, 0);           pc += 4;

    /* Restore the cursor saved before the VDU 30/31 probe so later boot
     * text keeps its original position. */
    *c++ = A_MOV_IMM(6, 0xAA0);     pc += 4;
    *c++ = A_LDR(3, 6, 0);          pc += 4;
    *c++ = A_MOV_IMM(6, 0x70);      pc += 4;
    *c++ = A_STRB(3, 6, 0);         pc += 4;
    *c++ = A_MOV_IMM(6, 0xAB0);     pc += 4;
    *c++ = A_LDR(3, 6, 0);          pc += 4;
    *c++ = A_MOV_IMM(6, 0x74);      pc += 4;
    *c++ = A_STRB(3, 6, 0);         pc += 4;

    /* Colour probe: inverted 'A' at (20,10), normal 'B' at (20,11). */
    *c++ = A_MOV_IMM(6, 0x70);      pc += 4;
    *c++ = A_LDRB(3, 6, 0);         pc += 4;
    *c++ = A_MOV_IMM(6, 0xAA0);     pc += 4;
    *c++ = A_STR(3, 6, 0);          pc += 4;
    *c++ = A_MOV_IMM(6, 0x74);      pc += 4;
    *c++ = A_LDRB(3, 6, 0);         pc += 4;
    *c++ = A_MOV_IMM(6, 0xAB0);     pc += 4;
    *c++ = A_STR(3, 6, 0);          pc += 4;
    *c++ = A_MOV_IMM(0, 31);        pc += 4;
    *c++ = A_MOV_IMM(12, 0);        pc += 4;
    *c++ = A_MOV_IMM(12, 0); pc += 4;
    *c++ = A_SWI(0);                pc += 4;
    *c++ = A_MOV_IMM(0, 20);        pc += 4;
    *c++ = A_MOV_IMM(12, 0); pc += 4;
    *c++ = A_SWI(0);                pc += 4;
    *c++ = A_MOV_IMM(0, 10);        pc += 4;
    *c++ = A_MOV_IMM(12, 0); pc += 4;
    *c++ = A_SWI(0);                pc += 4;
    *c++ = A_MOV_IMM(0, 17);        pc += 4;
    *c++ = A_MOV_IMM(12, 0); pc += 4;
    *c++ = A_SWI(0);                pc += 4;
    *c++ = A_MOV_IMM(0, 0);         pc += 4;
    *c++ = A_MOV_IMM(12, 0); pc += 4;
    *c++ = A_SWI(0);                pc += 4;
    *c++ = A_MOV_IMM(0, 0x41);      pc += 4;
    *c++ = A_MOV_IMM(12, 0); pc += 4;
    *c++ = A_SWI(0);                pc += 4;   /* inverted 'A' */
    *c++ = A_MOV_IMM(0, 17);        pc += 4;
    *c++ = A_MOV_IMM(12, 0); pc += 4;
    *c++ = A_SWI(0);                pc += 4;
    *c++ = A_MOV_IMM(0, 1);         pc += 4;
    *c++ = A_MOV_IMM(12, 0); pc += 4;
    *c++ = A_SWI(0);                pc += 4;
    *c++ = A_MOV_IMM(0, 31);        pc += 4;
    *c++ = A_MOV_IMM(12, 0); pc += 4;
    *c++ = A_SWI(0);                pc += 4;
    *c++ = A_MOV_IMM(0, 20);        pc += 4;
    *c++ = A_MOV_IMM(12, 0); pc += 4;
    *c++ = A_SWI(0);                pc += 4;
    *c++ = A_MOV_IMM(0, 11);        pc += 4;
    *c++ = A_MOV_IMM(12, 0); pc += 4;
    *c++ = A_SWI(0);                pc += 4;
    *c++ = A_MOV_IMM(0, 0x42);      pc += 4;
    *c++ = A_MOV_IMM(12, 0); pc += 4;
    *c++ = A_SWI(0);                pc += 4;   /* normal 'B' */
    *c++ = A_MOV_IMM(0, 20);        pc += 4;
    *c++ = A_MOV_IMM(12, 0); pc += 4;
    *c++ = A_SWI(0);                pc += 4;
    /* VDU 23 probe: redefine 'C' as a solid block and draw it at (12,28). */
    *c++ = A_MOV_IMM(0, 23);        pc += 4;
    *c++ = A_MOV_IMM(12, 0);        pc += 4;
    *c++ = A_SWI(0);                pc += 4;
    *c++ = A_MOV_IMM(0, 67);        pc += 4;
    *c++ = A_MOV_IMM(12, 0);        pc += 4;
    *c++ = A_SWI(0);                pc += 4;
    *c++ = A_MOV_IMM(0, 255);        pc += 4;
    *c++ = A_MOV_IMM(12, 0);        pc += 4;
    *c++ = A_SWI(0);                pc += 4;
    *c++ = A_MOV_IMM(0, 255);        pc += 4;
    *c++ = A_MOV_IMM(12, 0);        pc += 4;
    *c++ = A_SWI(0);                pc += 4;
    *c++ = A_MOV_IMM(0, 255);        pc += 4;
    *c++ = A_MOV_IMM(12, 0);        pc += 4;
    *c++ = A_SWI(0);                pc += 4;
    *c++ = A_MOV_IMM(0, 255);        pc += 4;
    *c++ = A_MOV_IMM(12, 0);        pc += 4;
    *c++ = A_SWI(0);                pc += 4;
    *c++ = A_MOV_IMM(0, 255);        pc += 4;
    *c++ = A_MOV_IMM(12, 0);        pc += 4;
    *c++ = A_SWI(0);                pc += 4;
    *c++ = A_MOV_IMM(0, 255);        pc += 4;
    *c++ = A_MOV_IMM(12, 0);        pc += 4;
    *c++ = A_SWI(0);                pc += 4;
    *c++ = A_MOV_IMM(0, 255);        pc += 4;
    *c++ = A_MOV_IMM(12, 0);        pc += 4;
    *c++ = A_SWI(0);                pc += 4;
    *c++ = A_MOV_IMM(0, 255);        pc += 4;
    *c++ = A_MOV_IMM(12, 0);        pc += 4;
    *c++ = A_SWI(0);                pc += 4;
    *c++ = A_MOV_IMM(0, 31);        pc += 4;
    *c++ = A_MOV_IMM(12, 0);        pc += 4;
    *c++ = A_SWI(0);                pc += 4;
    *c++ = A_MOV_IMM(0, 12);        pc += 4;
    *c++ = A_MOV_IMM(12, 0);        pc += 4;
    *c++ = A_SWI(0);                pc += 4;
    *c++ = A_MOV_IMM(0, 28);        pc += 4;
    *c++ = A_MOV_IMM(12, 0);        pc += 4;
    *c++ = A_SWI(0);                pc += 4;
    *c++ = A_MOV_IMM(0, 67);        pc += 4;
    *c++ = A_MOV_IMM(12, 0);        pc += 4;
    *c++ = A_SWI(0);                pc += 4;
    *c++ = A_MOV_IMM(0, 2);          pc += 4;
    *c++ = A_MOV_LSL(0, 0, 24);      pc += 4;
    *c++ = A_MOV_IMM(1, 0x4600);     pc += 4;
    *c++ = A_ADD_REG(0, 0, 1);       pc += 4;
    *c++ = A_ADD_IMM(0, 0, 12);      pc += 4;
    *c++ = A_LDRB(3, 0, 0);          pc += 4;
    *c++ = A_MOV_IMM(6, 0xB00);      pc += 4;
    *c++ = A_ADD_IMM(6, 6, 0x64);    pc += 4;
    *c++ = A_STR(3, 6, 0);           pc += 4;
    *c++ = A_MOV_IMM(6, 0xAA0);     pc += 4;
    *c++ = A_LDR(3, 6, 0);          pc += 4;
    *c++ = A_MOV_IMM(6, 0x70);      pc += 4;
    *c++ = A_STRB(3, 6, 0);         pc += 4;
    *c++ = A_MOV_IMM(6, 0xAB0);     pc += 4;
    *c++ = A_LDR(3, 6, 0);          pc += 4;
    *c++ = A_MOV_IMM(6, 0x74);      pc += 4;
    *c++ = A_STRB(3, 6, 0);         pc += 4;

    /* RTC probes: read the seeded time, write a known time, read it back. */
    *c++ = A_MOV_IMM(0, 14);        pc += 4;
    *c++ = A_MOV_IMM(1, 0xC1);      pc += 4;
    *c++ = A_MOV_LSL(1, 1, 4);      pc += 4;   /* 0xC10 */
    *c++ = A_MOV_IMM(12, 7);        pc += 4;
    *c++ = A_SWI(7);                pc += 4;
    *c++ = A_MOV_IMM(1, 0xC3);      pc += 4;
    *c++ = A_MOV_LSL(1, 1, 4);      pc += 4;   /* 0xC30 */
    *c++ = A_MOV_IMM(2, 0x78);      pc += 4;
    *c++ = A_STRB(2, 1, 0);         pc += 4;
    *c++ = A_MOV_IMM(2, 0x56);      pc += 4;
    *c++ = A_STRB(2, 1, 1);         pc += 4;
    *c++ = A_MOV_IMM(2, 0x34);      pc += 4;
    *c++ = A_STRB(2, 1, 2);         pc += 4;
    *c++ = A_MOV_IMM(2, 0x12);      pc += 4;
    *c++ = A_STRB(2, 1, 3);         pc += 4;
    *c++ = A_MOV_IMM(2, 0x02);      pc += 4;
    *c++ = A_STRB(2, 1, 4);         pc += 4;
    *c++ = A_MOV_IMM(0, 15);        pc += 4;
    *c++ = A_MOV_IMM(12, 7);        pc += 4;
    *c++ = A_SWI(7);                pc += 4;
    *c++ = A_MOV_IMM(0, 14);        pc += 4;
    *c++ = A_MOV_IMM(1, 0xC4);      pc += 4;
    *c++ = A_MOV_LSL(1, 1, 4);      pc += 4;   /* 0xC40 */
    *c++ = A_MOV_IMM(12, 7);        pc += 4;
    *c++ = A_SWI(7);                pc += 4;

    /* CMOS probes: read the one-floppy default, write, read it back. */
    *c++ = A_MOV_IMM(0, 161);       pc += 4;
    *c++ = A_MOV_IMM(1, 0xD0);      pc += 4;
    *c++ = A_MOV_IMM(12, 6);        pc += 4;
    *c++ = A_SWI(6);                pc += 4;
    *c++ = A_MOV_IMM(6, 0xC50);     pc += 4;
    *c++ = A_STR(2, 6, 0);          pc += 4;
    *c++ = A_MOV_IMM(0, 162);       pc += 4;
    *c++ = A_MOV_IMM(1, 0x20);      pc += 4;
    *c++ = A_MOV_IMM(2, 0x5A);      pc += 4;
    *c++ = A_MOV_IMM(12, 6);        pc += 4;
    *c++ = A_SWI(6);                pc += 4;
    *c++ = A_MOV_IMM(0, 161);       pc += 4;
    *c++ = A_MOV_IMM(1, 0x20);      pc += 4;
    *c++ = A_MOV_IMM(12, 6);        pc += 4;
    *c++ = A_SWI(6);                pc += 4;
    *c++ = A_MOV_IMM(6, 0xC60);     pc += 4;
    *c++ = A_STR(2, 6, 0);          pc += 4;

    /* Keyboard translation/buffer probe: seed with Shift+A, b, c, d. */
    *c++ = A_MOV_IMM(0, 3); pc += 4;
    int i_kb_feed_0 = (int)(c - rom); *c++ = A_BL(pc, 0); pc += 4;
    *c++ = A_MOV_IMM(0, 65); pc += 4;
    int i_kb_feed_1 = (int)(c - rom); *c++ = A_BL(pc, 0); pc += 4;
    *c++ = A_MOV_IMM(0, 193); pc += 4;
    int i_kb_feed_2 = (int)(c - rom); *c++ = A_BL(pc, 0); pc += 4;
    *c++ = A_MOV_IMM(0, 131); pc += 4;
    int i_kb_feed_3 = (int)(c - rom); *c++ = A_BL(pc, 0); pc += 4;
    *c++ = A_MOV_IMM(0, 100); pc += 4;
    int i_kb_feed_4 = (int)(c - rom); *c++ = A_BL(pc, 0); pc += 4;
    *c++ = A_MOV_IMM(0, 228); pc += 4;
    int i_kb_feed_5 = (int)(c - rom); *c++ = A_BL(pc, 0); pc += 4;
    *c++ = A_MOV_IMM(0, 4); pc += 4;
    int i_kb_feed_6 = (int)(c - rom); *c++ = A_BL(pc, 0); pc += 4;
    *c++ = A_MOV_IMM(0, 65); pc += 4;
    int i_kb_feed_7 = (int)(c - rom); *c++ = A_BL(pc, 0); pc += 4;
    *c++ = A_MOV_IMM(0, 193); pc += 4;
    int i_kb_feed_8 = (int)(c - rom); *c++ = A_BL(pc, 0); pc += 4;
    *c++ = A_MOV_IMM(0, 132); pc += 4;
    int i_kb_feed_9 = (int)(c - rom); *c++ = A_BL(pc, 0); pc += 4;
    *c++ = A_MOV_IMM(0, 82); pc += 4;
    int i_kb_feed_10 = (int)(c - rom); *c++ = A_BL(pc, 0); pc += 4;
    *c++ = A_MOV_IMM(0, 210); pc += 4;
    int i_kb_feed_11 = (int)(c - rom); *c++ = A_BL(pc, 0); pc += 4;
    *c++ = A_MOV_IMM(0, 50); pc += 4;
    int i_kb_feed_12 = (int)(c - rom); *c++ = A_BL(pc, 0); pc += 4;
    *c++ = A_MOV_IMM(0, 178); pc += 4;
    int i_kb_feed_13 = (int)(c - rom); *c++ = A_BL(pc, 0); pc += 4;
    *c++ = A_MOV_IMM(0, 128); pc += 4;
    *c++ = A_MOV_IMM(12, 6); pc += 4;
    *c++ = A_SWI(6); pc += 4;
    *c++ = A_MOV_IMM(6, 0x17); pc += 4;
    *c++ = A_MOV_LSL(6, 6, 8); pc += 4;
    *c++ = A_STR(1, 6, 0); pc += 4;
    *c++ = A_MOV_IMM(0, 129); pc += 4;
    *c++ = A_MOV_IMM(1, 0); pc += 4;
    *c++ = A_MOV_IMM(2, 0); pc += 4;
    *c++ = A_MOV_IMM(12, 6); pc += 4;
    *c++ = A_SWI(6); pc += 4;
    *c++ = A_MOV_IMM(6, 0x17); pc += 4;
    *c++ = A_MOV_LSL(6, 6, 8); pc += 4;
    *c++ = A_STR(1, 6, 4); pc += 4;
    *c++ = A_STR(2, 6, 8); pc += 4;
    *c++ = A_MOV_IMM(12, 4); pc += 4;
    *c++ = A_SWI(4); pc += 4;
    *c++ = A_MOV_IMM(6, 0x17); pc += 4;
    *c++ = A_MOV_LSL(6, 6, 8); pc += 4;
    *c++ = A_STR(0, 6, 12); pc += 4;
    *c++ = A_MOV_IMM(0, 129); pc += 4;
    *c++ = A_MOV_IMM(1, 0); pc += 4;
    *c++ = A_MOV_IMM(2, 0); pc += 4;
    *c++ = A_MOV_IMM(12, 6); pc += 4;
    *c++ = A_SWI(6); pc += 4;
    *c++ = A_MOV_IMM(6, 0x17); pc += 4;
    *c++ = A_MOV_LSL(6, 6, 8); pc += 4;
    *c++ = A_ADD_IMM(6, 6, 0x24); pc += 4;
    *c++ = A_STR(1, 6, 0); pc += 4;
    *c++ = A_MOV_IMM(0, 128); pc += 4;
    *c++ = A_MOV_IMM(12, 6); pc += 4;
    *c++ = A_SWI(6); pc += 4;
    *c++ = A_MOV_IMM(6, 0x17); pc += 4;
    *c++ = A_MOV_LSL(6, 6, 8); pc += 4;
    *c++ = A_STR(1, 6, 16); pc += 4;
    *c++ = A_MOV_IMM(0, 0x38); pc += 4;
    *c++ = A_MOV_LSL(0, 0, 20); pc += 4;
    *c++ = A_ADD_IMM(0, 0, 0x070000); pc += 4;
    *c++ = A_ADD_IMM(0, 0, 0x1100); pc += 4;
    *c++ = A_ADD_IMM(0, 0, 0x01E0); pc += 4;
    *c++ = A_MOV_IMM(12, 5); pc += 4;
    *c++ = A_SWI(5); pc += 4;
    *c++ = A_MOV_IMM(0, 128); pc += 4;
    *c++ = A_MOV_IMM(12, 6); pc += 4;
    *c++ = A_SWI(6); pc += 4;
    *c++ = A_MOV_IMM(6, 0x17); pc += 4;
    *c++ = A_MOV_LSL(6, 6, 8); pc += 4;
    *c++ = A_STR(1, 6, 20); pc += 4;
    *c++ = A_MOV_IMM(0, 129); pc += 4;
    *c++ = A_MOV_IMM(1, 0); pc += 4;
    *c++ = A_MOV_IMM(2, 0); pc += 4;
    *c++ = A_MOV_IMM(12, 6); pc += 4;
    *c++ = A_SWI(6); pc += 4;
    *c++ = A_MOV_IMM(6, 0x17); pc += 4;
    *c++ = A_MOV_LSL(6, 6, 8); pc += 4;
    *c++ = A_STR(1, 6, 24); pc += 4;
    *c++ = A_STR(2, 6, 28); pc += 4;
    *c++ = A_MOV_IMM(0, 0x38); pc += 4;
    *c++ = A_MOV_LSL(0, 0, 20); pc += 4;
    *c++ = A_ADD_IMM(0, 0, 0x070000); pc += 4;
    *c++ = A_ADD_IMM(0, 0, 0x1100); pc += 4;
    *c++ = A_ADD_IMM(0, 0, 0x01F0); pc += 4;
    *c++ = A_MOV_IMM(12, 5); pc += 4;
    *c++ = A_SWI(5); pc += 4;
    *c++ = A_MOV_IMM(6, 0x17); pc += 4;
    *c++ = A_MOV_LSL(6, 6, 8); pc += 4;
    *c++ = A_ADD_IMM(6, 6, 0x20); pc += 4;
    *c++ = A_STR(0, 6, 0); pc += 4;
    *c++ = A_MOV_IMM(0, 125); pc += 4;
    *c++ = A_MOV_IMM(12, 6); pc += 4;
    *c++ = A_SWI(6); pc += 4;
    *c++ = A_MOV_IMM(0, 229); pc += 4;
    *c++ = A_MOV_IMM(1, 0); pc += 4;
    *c++ = A_MOV_IMM(12, 6); pc += 4;
    *c++ = A_SWI(6); pc += 4;
    *c++ = A_MOV_IMM(6, 0x17); pc += 4;
    *c++ = A_MOV_LSL(6, 6, 8); pc += 4;
    *c++ = A_ADD_IMM(6, 6, 0x38); pc += 4;
    *c++ = A_STR(1, 6, 0); pc += 4;
    *c++ = A_MOV_IMM(12, 44); pc += 4;
    *c++ = A_SWI(44); pc += 4;
    *c++ = A_MOV_IMM(6, 0x17); pc += 4;
    *c++ = A_MOV_LSL(6, 6, 8); pc += 4;
    *c++ = A_ADD_IMM(6, 6, 0x28); pc += 4;
    *c++ = A_STR(0, 6, 0); pc += 4;
    *c++ = A_MOV_IMM(0, 124); pc += 4;
    *c++ = A_MOV_IMM(12, 6); pc += 4;
    *c++ = A_SWI(6); pc += 4;
    *c++ = A_MOV_IMM(12, 44); pc += 4;
    *c++ = A_SWI(44); pc += 4;
    *c++ = A_MOV_IMM(6, 0x17); pc += 4;
    *c++ = A_MOV_LSL(6, 6, 8); pc += 4;
    *c++ = A_ADD_IMM(6, 6, 0x2C); pc += 4;
    *c++ = A_STR(0, 6, 0); pc += 4;
    *c++ = A_MOV_IMM(0, 0x38); pc += 4;
    *c++ = A_MOV_LSL(0, 0, 20); pc += 4;
    *c++ = A_ADD_IMM(0, 0, 0x070000); pc += 4;
    *c++ = A_ADD_IMM(0, 0, 0x1100); pc += 4;
    *c++ = A_ADD_IMM(0, 0, 0x0200); pc += 4;
    *c++ = A_MOV_IMM(12, 5); pc += 4;
    *c++ = A_SWI(5); pc += 4;
    *c++ = A_MOV_IMM(6, 0x17); pc += 4;
    *c++ = A_MOV_LSL(6, 6, 8); pc += 4;
    *c++ = A_ADD_IMM(6, 6, 0x30); pc += 4;
    *c++ = A_STR(0, 6, 0); pc += 4;
    *c++ = A_MOV_IMM(0, 0x38); pc += 4;
    *c++ = A_MOV_LSL(0, 0, 20); pc += 4;
    *c++ = A_ADD_IMM(0, 0, 0x070000); pc += 4;
    *c++ = A_ADD_IMM(0, 0, 0x1100); pc += 4;
    *c++ = A_ADD_IMM(0, 0, 0x0200); pc += 4;
    *c++ = A_ADD_IMM(0, 0, 0x0010); pc += 4;
    *c++ = A_MOV_IMM(12, 5); pc += 4;
    *c++ = A_SWI(5); pc += 4;
    *c++ = A_MOV_IMM(6, 0x17); pc += 4;
    *c++ = A_MOV_LSL(6, 6, 8); pc += 4;
    *c++ = A_ADD_IMM(6, 6, 0x34); pc += 4;
    *c++ = A_STR(0, 6, 0); pc += 4;
    /* Free-space probe: OS_FSControl 5 reports the ADFS free-list total. */
    *c++ = A_MOV_IMM(0, 5);         pc += 4;
    *c++ = A_MOV_IMM(12, 29);       pc += 4;
    *c++ = A_SWI(29);               pc += 4;
    *c++ = A_MOV_IMM(6, 0xB00);     pc += 4;
    *c++ = A_ADD_IMM(6, 6, 0x70);   pc += 4;
    *c++ = A_STR(0, 6, 0);          pc += 4;

    /* OS_GBPB 6: read the current directory name ("$", owner). */
    *c++ = A_MOV_IMM(0, 6); pc += 4;
    *c++ = A_MOV_IMM(1, 0); pc += 4;
    *c++ = A_MOV_IMM(2, 0x1C); pc += 4;
    *c++ = A_MOV_LSL(2, 2, 8); pc += 4;
    *c++ = A_ADD_IMM(2, 2, 0x80); pc += 4;
    *c++ = A_MOV_IMM(12, 12); pc += 4;
    *c++ = A_SWI(12); pc += 4;


    /* Palette probe: OS_Byte 160 mapping and VDU 19 physical colour. */
    *c++ = A_MOV_IMM(0, 160);       pc += 4;
    *c++ = A_MOV_IMM(1, 1);         pc += 4;
    *c++ = A_MOV_IMM(2, 2);         pc += 4;
    *c++ = A_MOV_IMM(12, 6);        pc += 4;
    *c++ = A_SWI(6);                pc += 4;
    *c++ = A_MOV_IMM(0, 160);       pc += 4;
    *c++ = A_MOV_IMM(1, 1);         pc += 4;
    *c++ = A_MOV_IMM(2, 0);         pc += 4;
    *c++ = A_MOV_IMM(12, 6);        pc += 4;
    *c++ = A_SWI(6);                pc += 4;
    *c++ = A_MOV_IMM(6, 0xB00);     pc += 4;
    *c++ = A_ADD_IMM(6, 6, 0xC0);   pc += 4;
    *c++ = A_STR(2, 6, 0);          pc += 4;
    *c++ = A_MOV_IMM(0, 19);        pc += 4;
    *c++ = A_MOV_IMM(12, 0);        pc += 4;
    *c++ = A_SWI(0);                pc += 4;
    *c++ = A_MOV_IMM(0, 1);        pc += 4;
    *c++ = A_MOV_IMM(12, 0);        pc += 4;
    *c++ = A_SWI(0);                pc += 4;
    *c++ = A_MOV_IMM(0, 2);        pc += 4;
    *c++ = A_MOV_IMM(12, 0);        pc += 4;
    *c++ = A_SWI(0);                pc += 4;
    *c++ = A_MOV_IMM(0, 0);        pc += 4;
    *c++ = A_MOV_IMM(12, 0);        pc += 4;
    *c++ = A_SWI(0);                pc += 4;
    *c++ = A_MOV_IMM(0, 0);        pc += 4;
    *c++ = A_MOV_IMM(12, 0);        pc += 4;
    *c++ = A_SWI(0);                pc += 4;
    *c++ = A_MOV_IMM(0, 255);        pc += 4;
    *c++ = A_MOV_IMM(12, 0);        pc += 4;
    *c++ = A_SWI(0);                pc += 4;

    /* Heap claim/free probe: allocate two blocks, free the first, then claim
     * again and confirm the freed block is reused. */
    *c++ = A_MOV_IMM(0, 6);         pc += 4;
    *c++ = A_MOV_IMM(3, 0x100);     pc += 4;
    *c++ = A_MOV_IMM(12, 30);       pc += 4;
    *c++ = A_SWI(30);               pc += 4;
    *c++ = A_MOV_IMM(4, 0x390);     pc += 4;
    *c++ = A_STR(2, 4, 0);          pc += 4;   /* first block */
    *c++ = A_MOV_IMM(0, 6);         pc += 4;
    *c++ = A_MOV_IMM(3, 0x200);     pc += 4;
    *c++ = A_MOV_IMM(12, 30);       pc += 4;
    *c++ = A_SWI(30);               pc += 4;
    *c++ = A_MOV_IMM(4, 0x394);     pc += 4;
    *c++ = A_STR(2, 4, 0);          pc += 4;   /* second block */
    *c++ = A_MOV_IMM(0, 7);         pc += 4;
    *c++ = A_MOV_IMM(2, 0x390);     pc += 4;
    *c++ = A_LDR(2, 2, 0);          pc += 4;
    *c++ = A_MOV_IMM(12, 30);       pc += 4;
    *c++ = A_SWI(30);               pc += 4;   /* free first */
    *c++ = A_MOV_IMM(0, 6);         pc += 4;
    *c++ = A_MOV_IMM(3, 0x80);      pc += 4;
    *c++ = A_MOV_IMM(12, 30);       pc += 4;
    *c++ = A_SWI(30);               pc += 4;
    *c++ = A_MOV_IMM(4, 0x398);     pc += 4;
    *c++ = A_STR(2, 4, 0);          pc += 4;   /* reused block */

    /* Execute the RESOURCEFS module command through OS_CLI. */
    *c++ = A_MOV_IMM(0, 0x38);      pc += 4;
    *c++ = A_MOV_LSL(0, 0, 20);     pc += 4;
    *c++ = A_ADD_IMM(0, 0, R2_MODULE4_CMD_NAME_OFF & 0xFF0000u); pc += 4;
    *c++ = A_ADD_IMM(0, 0, R2_MODULE4_CMD_NAME_OFF & 0xFF00u);   pc += 4;
    *c++ = A_ADD_IMM(0, 0, R2_MODULE4_CMD_NAME_OFF & 0xFFu);     pc += 4;
    *c++ = A_MOV_IMM(12, 5);        pc += 4;
    *c++ = A_SWI(5);                pc += 4;   /* OS_CLI *RESOURCES */

    *c++ = A_MOV_IMM(0, 0x38);      pc += 4;
    *c++ = A_MOV_LSL(0, 0, 20);     pc += 4;
    *c++ = A_ADD_IMM(0, 0, R2_MODULE4_CMD2_NAME_OFF & 0xFF0000u); pc += 4;
    *c++ = A_ADD_IMM(0, 0, R2_MODULE4_CMD2_NAME_OFF & 0xFF00u);   pc += 4;
    *c++ = A_ADD_IMM(0, 0, R2_MODULE4_CMD2_NAME_OFF & 0xFFu);     pc += 4;
    *c++ = A_MOV_IMM(12, 5);        pc += 4;
    *c++ = A_SWI(5);                pc += 4;   /* OS_CLI *MOUNTS */

    *c++ = A_MOV_IMM(0, 0x38);      pc += 4;
    *c++ = A_MOV_LSL(0, 0, 20);     pc += 4;
    *c++ = A_ADD_IMM(0, 0, R2_MODULE4_CMD3_NAME_OFF & 0xFF0000u); pc += 4;
    *c++ = A_ADD_IMM(0, 0, R2_MODULE4_CMD3_NAME_OFF & 0xFF00u);   pc += 4;
    *c++ = A_ADD_IMM(0, 0, R2_MODULE4_CMD3_NAME_OFF & 0xFFu);     pc += 4;
    *c++ = A_MOV_IMM(12, 5);        pc += 4;
    *c++ = A_SWI(5);                pc += 4;   /* OS_CLI *CAT */

    *c++ = A_MOV_IMM(0, 0x38);      pc += 4;
    *c++ = A_MOV_LSL(0, 0, 20);     pc += 4;
    *c++ = A_ADD_IMM(0, 0, R2_CMD4_NAME_OFF & 0xFF0000u); pc += 4;
    *c++ = A_ADD_IMM(0, 0, R2_CMD4_NAME_OFF & 0xFF00u);   pc += 4;
    *c++ = A_ADD_IMM(0, 0, R2_CMD4_NAME_OFF & 0xFFu);     pc += 4;
    *c++ = A_MOV_IMM(12, 5);        pc += 4;
    *c++ = A_SWI(5);                pc += 4;   /* OS_CLI *HELP */

    *c++ = A_MOV_IMM(12, 24);       pc += 4;
    *c++ = A_SWI(24);               pc += 4;   /* OS_ReadMonotonicTime */
    *c++ = A_MOV_IMM(2, 0x3AC);     pc += 4;
    *c++ = A_STR(0, 2, 0);          pc += 4;

    *c++ = A_MOV_IMM(0, 10);        pc += 4;   /* base 10 */
    *c++ = A_MOV_IMM(1, 0x38);      pc += 4;
    *c++ = A_MOV_LSL(1, 1, 20);     pc += 4;
    *c++ = A_ADD_IMM(1, 1, R2_NUMSTR_OFF & 0xFF0000u); pc += 4;
    *c++ = A_ADD_IMM(1, 1, R2_NUMSTR_OFF & 0xFF00u);   pc += 4;
    *c++ = A_ADD_IMM(1, 1, R2_NUMSTR_OFF & 0xFFu);     pc += 4;
    *c++ = A_MOV_IMM(12, 21);       pc += 4;
    *c++ = A_SWI(21);               pc += 4;   /* OS_ReadUnsigned */
    *c++ = A_MOV_IMM(3, 0x3B4);     pc += 4;
    *c++ = A_STR(2, 3, 0);          pc += 4;   /* value */
    *c++ = A_MOV_IMM(3, 0x3B8);     pc += 4;
    *c++ = A_STR(1, 3, 0);          pc += 4;   /* terminator pointer */

    /* Hex-form OS_ReadUnsigned: "&1F" overrides the base. */
    *c++ = A_MOV_IMM(0, 10);        pc += 4;
    *c++ = A_MOV_IMM(1, 0x38);      pc += 4;
    *c++ = A_MOV_LSL(1, 1, 20);     pc += 4;
    *c++ = A_ADD_IMM(1, 1, 0x070000); pc += 4;
    *c++ = A_ADD_IMM(1, 1, 0x1100); pc += 4;
    *c++ = A_ADD_IMM(1, 1, 0x00A0); pc += 4;   /* 0x038711A0 "&1F" */
    *c++ = A_MOV_IMM(12, 21);       pc += 4;
    *c++ = A_SWI(21);               pc += 4;
    *c++ = A_MOV_IMM(3, 0x1D00);    pc += 4;
    *c++ = A_STR(2, 3, 0);          pc += 4;
    *c++ = A_MOV_IMM(3, 0x1E00);    pc += 4;
    *c++ = A_STR(1, 3, 0);          pc += 4;

    /* base_digits prefix: "2_1010" is ten. */
    *c++ = A_MOV_IMM(0, 10);        pc += 4;
    *c++ = A_MOV_IMM(1, 0x38);      pc += 4;
    *c++ = A_MOV_LSL(1, 1, 20);     pc += 4;
    *c++ = A_ADD_IMM(1, 1, 0x070000); pc += 4;
    *c++ = A_ADD_IMM(1, 1, 0x1100); pc += 4;
    *c++ = A_ADD_IMM(1, 1, 0x00B0); pc += 4;   /* 0x038711B0 "2_1010" */
    *c++ = A_MOV_IMM(12, 21);       pc += 4;
    *c++ = A_SWI(21);               pc += 4;
    *c++ = A_MOV_IMM(3, 0x1F00);    pc += 4;
    *c++ = A_STR(2, 3, 0);          pc += 4;
    *c++ = A_MOV_IMM(3, 0x1F40);    pc += 4;
    *c++ = A_STR(1, 3, 0);          pc += 4;

    /* OS_Byte 0 with R1=1 returns machine type 6 and preserves R0. */
    *c++ = A_MOV_IMM(0, 0);         pc += 4;
    *c++ = A_MOV_IMM(1, 1);         pc += 4;
    *c++ = A_MOV_IMM(2, 0xAA);      pc += 4;
    *c++ = A_MOV_IMM(12, 6);        pc += 4;
    *c++ = A_SWI(6);                pc += 4;
    *c++ = A_MOV_IMM(3, 0x1F80);    pc += 4;
    *c++ = A_STR(1, 3, 0);          pc += 4;
    *c++ = A_MOV_IMM(3, 0x1E80);    pc += 4;
    *c++ = A_STR(0, 3, 0);          pc += 4;

    /* OS_ReadSysInfo 9,0 returns the OS name string pointer. */
    *c++ = A_MOV_IMM(0, 9);         pc += 4;
    *c++ = A_MOV_IMM(1, 0);         pc += 4;
    *c++ = A_MOV_IMM(12, 88);       pc += 4;
    *c++ = A_SWI(88);               pc += 4;
    *c++ = A_MOV_IMM(3, 0x1FC0);    pc += 4;
    *c++ = A_STR(0, 3, 0);          pc += 4;

    *c++ = A_MOV_IMM(0, 0x38);      pc += 4;
    *c++ = A_MOV_LSL(0, 0, 20);     pc += 4;
    *c++ = A_ADD_IMM(0, 0, R2_WRITEN_STR_OFF & 0xFF0000u); pc += 4;
    *c++ = A_ADD_IMM(0, 0, R2_WRITEN_STR_OFF & 0xFF00u);   pc += 4;
    *c++ = A_ADD_IMM(0, 0, R2_WRITEN_STR_OFF & 0xFFu);     pc += 4;
    *c++ = A_MOV_IMM(1, 3);         pc += 4;
    *c++ = A_MOV_IMM(12, 0x46);     pc += 4;
    *c++ = A_SWI(0x46);             pc += 4;   /* OS_WriteN */

    /* FDC block probe: read sector 1 of an attached ADFS floppy into 0x3400.
     * Without a disc the controller reports RNF and the probe is skipped. */
    *c++ = A_MOV_IMM(4, 0x32);      pc += 4;
    *c++ = A_MOV_LSL(4, 4, 4);      pc += 4;
    *c++ = A_ADD_IMM(4, 4, 5);      pc += 4;
    *c++ = A_MOV_LSL(4, 4, 16);     pc += 4;   /* 0x03250000 IOC latches */
    *c++ = A_MOV_IMM(0, 0x1E);      pc += 4;   /* drive 0, side 0, motor on */
    *c++ = A_STRB(0, 4, 0x40);      pc += 4;
    *c++ = A_MOV_IMM(0, 0x08);      pc += 4;   /* MFM, controller running */
    *c++ = A_STRB(0, 4, 0x18);      pc += 4;
    *c++ = A_MOV_IMM(5, 0x33);      pc += 4;
    *c++ = A_MOV_LSL(5, 5, 4);      pc += 4;
    *c++ = A_ADD_IMM(5, 5, 1);      pc += 4;
    *c++ = A_MOV_LSL(5, 5, 16);     pc += 4;   /* 0x03310000 FDC */
    *c++ = A_MOV_IMM(0, 0);         pc += 4;
    *c++ = A_STRB(0, 5, 4);         pc += 4;   /* track 0 */
    *c++ = A_MOV_IMM(0, 2);         pc += 4;
    *c++ = A_STRB(0, 5, 8);         pc += 4;   /* root directory sector */
    *c++ = A_MOV_IMM(0, 0x80);      pc += 4;
    *c++ = A_STRB(0, 5, 0);         pc += 4;   /* read sector */
    *c++ = A_MOV_IMM(6, 0x20000);   pc += 4;   /* timeout */
    uint32_t fdc_wait = pc;
    *c++ = A_LDRB(0, 5, 0);         pc += 4;
    *c++ = A_TST_IMM(0, 0x02);      pc += 4;
    int i_fdc_drq = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_TST_IMM(0, 0x01);      pc += 4;
    int i_fdc_fail = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_SUBS_IMM(6, 6, 1);     pc += 4;
    *c++ = A_BNE(pc, fdc_wait);     pc += 4;
    uint32_t fdc_fail_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(2, 0x490);     pc += 4;
    *c++ = A_MOV_IMM(0, 0);         pc += 4;
    *c++ = A_STR(0, 2, 0);          pc += 4;   /* no disc */
    int i_fdc_fail_done = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t fdc_drq_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(7, 0x34);      pc += 4;
    *c++ = A_MOV_LSL(7, 7, 8);      pc += 4;   /* 0x3400 */
    *c++ = A_MOV_IMM(8, 256);       pc += 4;
    uint32_t fdc_read = pc;
    *c++ = A_LDRB(0, 5, 12);        pc += 4;
    *c++ = A_STRB_POST(0, 7, 1);    pc += 4;
    *c++ = A_SUBS_IMM(8, 8, 1);     pc += 4;
    int i_fdc_bytes_done = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    uint32_t fdc_next = pc;
    *c++ = A_LDRB(0, 5, 0);         pc += 4;
    *c++ = A_TST_IMM(0, 0x02);      pc += 4;
    *c++ = A_BNE(pc, fdc_read);     pc += 4;
    *c++ = A_TST_IMM(0, 0x01);      pc += 4;
    int i_fdc_short = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_B(pc, fdc_next);       pc += 4;
    uint32_t fdc_short_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    int i_fdc_short_done = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t fdc_ok_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(6, 0x40000);   pc += 4;
    uint32_t fdc_busy_wait = pc;
    *c++ = A_LDRB(0, 5, 0);         pc += 4;
    *c++ = A_TST_IMM(0, 0x01);      pc += 4;
    int i_fdc_busy_done = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_SUBS_IMM(6, 6, 1);     pc += 4;
    *c++ = A_BNE(pc, fdc_busy_wait);pc += 4;
    uint32_t fdc_busy_done_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    rom[i_fdc_busy_done] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_fdc_busy_done * 4, fdc_busy_done_pc);
    *c++ = A_MOV_IMM(2, 0x490);     pc += 4;
    *c++ = A_MOV_IMM(0, 1);         pc += 4;
    *c++ = A_STR(0, 2, 0);          pc += 4;   /* sector read ok */

    /* Old ADFS directory: 5-byte Hugo header, then 26-byte entries. */
    *c++ = A_MOV_IMM(7, 0x34);      pc += 4;
    *c++ = A_MOV_LSL(7, 7, 8);      pc += 4;
    *c++ = A_ADD_IMM(7, 7, 5);      pc += 4;   /* first entry */
    *c++ = A_MOV_REG(9, 7);         pc += 4;
    *c++ = A_MOV_IMM(11, 0x35);     pc += 4;
    *c++ = A_MOV_LSL(11, 11, 8);    pc += 4;   /* names buffer */
    *c++ = A_MOV_IMM(10, 0);        pc += 4;   /* entry count */
    uint32_t adfs_entry_loop = pc;
    *c++ = A_CMP_IMM(10, 9);        pc += 4;
    int i_adfs_done = (int)(c - rom); *c++ = A_BGE(pc, 0); pc += 4;
    *c++ = A_LDRB(0, 9, 0);         pc += 4;
    *c++ = A_AND_IMM(0, 0, 0x7F);   pc += 4;
    *c++ = A_CMP_IMM(0, 0);         pc += 4;
    int i_adfs_end0 = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_MOV_REG(6, 9);         pc += 4;   /* entry base */
    *c++ = A_MOV_IMM(8, 10);        pc += 4;
    uint32_t adfs_copy = pc;
    *c++ = A_LDRB_POST(0, 9, 1);    pc += 4;
    *c++ = A_AND_IMM(0, 0, 0x7F);   pc += 4;
    *c++ = A_CMP_IMM(0, 0x0D);      pc += 4;
    int i_adfs_name_end = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 0);         pc += 4;
    int i_adfs_name_end2 = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_STRB_POST(0, 11, 1);   pc += 4;
    *c++ = A_SUBS_IMM(8, 8, 1);     pc += 4;
    *c++ = A_BNE(pc, adfs_copy);    pc += 4;
    uint32_t adfs_name_end_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(0, 0);         pc += 4;
    *c++ = A_STRB_POST(0, 11, 1);   pc += 4;
    *c++ = A_ADD_IMM(10, 10, 1);    pc += 4;
    *c++ = A_ADD_IMM(9, 6, 26);     pc += 4;
    *c++ = A_B(pc, adfs_entry_loop); pc += 4;
    uint32_t adfs_done_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(2, 0x4B0);     pc += 4;
    *c++ = A_STR(10, 2, 0);         pc += 4;   /* entry count */
    *c++ = A_MOV_IMM(2, 0x4A0);     pc += 4;
    *c++ = A_MOV_IMM(3, 0x35);      pc += 4;
    *c++ = A_MOV_LSL(3, 3, 8);      pc += 4;
    *c++ = A_LDR(0, 3, 0);          pc += 4;
    *c++ = A_STR(0, 2, 0);          pc += 4;   /* first decoded name word */
    int i_fdc_done = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    rom[i_adfs_done] = A_BGE(ROM_BASE_ADDR + (uint32_t)i_adfs_done * 4, adfs_done_pc);
    rom[i_adfs_end0] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_adfs_end0 * 4, adfs_done_pc);
    rom[i_adfs_name_end] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_adfs_name_end * 4, adfs_name_end_pc);
    rom[i_adfs_name_end2] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_adfs_name_end2 * 4, adfs_name_end_pc);
    rom[i_fdc_drq] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_fdc_drq * 4, fdc_drq_pc);
    rom[i_fdc_fail] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_fdc_fail * 4, fdc_fail_pc);
    int i_fdc_fail_join = i_fdc_fail_done;
    rom[i_fdc_bytes_done] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_fdc_bytes_done * 4, fdc_ok_pc);
    rom[i_fdc_short] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_fdc_short * 4, fdc_short_pc);
    rom[i_fdc_short_done] = A_B(ROM_BASE_ADDR + (uint32_t)i_fdc_short_done * 4, fdc_ok_pc);
    int i_fdc_ok_join = i_fdc_done;

    uint32_t fdc_join_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    rom[i_fdc_fail_join] = A_B(ROM_BASE_ADDR + (uint32_t)i_fdc_fail_join * 4, fdc_join_pc);
    rom[i_fdc_ok_join] = A_B(ROM_BASE_ADDR + (uint32_t)i_fdc_ok_join * 4, fdc_join_pc);

    /* Now that the root directory is decoded, exercise the ADFS catalogue. */
    *c++ = A_MOV_IMM(0, 0);         pc += 4;
    *c++ = A_MOV_IMM(1, 0x38);      pc += 4;
    *c++ = A_MOV_LSL(1, 1, 20);     pc += 4;
    *c++ = A_ADD_IMM(1, 1, R2_ADFS_NAME_OFF & 0xFF0000u); pc += 4;
    *c++ = A_ADD_IMM(1, 1, R2_ADFS_NAME_OFF & 0xFF00u);   pc += 4;
    *c++ = A_ADD_IMM(1, 1, R2_ADFS_NAME_OFF & 0xFFu);     pc += 4;
    *c++ = A_MOV_IMM(12, 29);       pc += 4;
    *c++ = A_SWI(29);               pc += 4;   /* select ADFS */
    *c++ = A_MOV_IMM(0, 0);         pc += 4;
    *c++ = A_MOV_IMM(1, 0x36);      pc += 4;
    *c++ = A_MOV_LSL(1, 1, 8);      pc += 4;
    *c++ = A_MOV_IMM(2, 8);         pc += 4;
    *c++ = A_MOV_IMM(3, 0);         pc += 4;
    *c++ = A_MOV_IMM(12, 12);       pc += 4;
    *c++ = A_SWI(12);               pc += 4;   /* OS_GBPB ADFS catalogue */
    *c++ = A_MOV_IMM(6, 0x4D0);     pc += 4;
    *c++ = A_MOV_IMM(7, 0x36);      pc += 4;
    *c++ = A_MOV_LSL(7, 7, 8);      pc += 4;
    *c++ = A_LDR(7, 7, 0);          pc += 4;
    *c++ = A_STR(7, 6, 0);          pc += 4;   /* first catalogue word */
    *c++ = A_MOV_IMM(0, 1);         pc += 4;
    *c++ = A_MOV_IMM(1, 0x24);      pc += 4;
    *c++ = A_MOV_LSL(1, 1, 8);      pc += 4;   /* 0x2400 buffer */
    *c++ = A_MOV_IMM(2, 2);         pc += 4;   /* two records */
    *c++ = A_MOV_IMM(3, 0);         pc += 4;   /* index 0 */
    *c++ = A_MOV_IMM(12, 12);       pc += 4;
    *c++ = A_SWI(12);               pc += 4;   /* OS_GBPB reason 1 */
    *c++ = A_MOV_IMM(6, 0x9A0);     pc += 4;
    *c++ = A_STR(4, 6, 0);          pc += 4;   /* records read */

    /* Read the first data sector of root entry 0 (!Billion). */
    *c++ = A_MOV_IMM(6, 0x490);     pc += 4;
    *c++ = A_LDR(6, 6, 0);          pc += 4;
    *c++ = A_CMP_IMM(6, 0);         pc += 4;
    int i_fx_skip = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_MOV_IMM(7, 0x34);      pc += 4;
    *c++ = A_MOV_LSL(7, 7, 8);      pc += 4;
    *c++ = A_ADD_IMM(7, 7, 5);      pc += 4;
    *c++ = A_LDRB(4, 7, 18);        pc += 4;
    *c++ = A_LDRB(0, 7, 19);        pc += 4;
    *c++ = A_MOV_LSL(0, 0, 8);      pc += 4;
    *c++ = A_ORR_REG(4, 4, 0);      pc += 4;
    *c++ = A_LDRB(0, 7, 20);        pc += 4;
    *c++ = A_MOV_LSL(0, 0, 16);     pc += 4;
    *c++ = A_ORR_REG(4, 4, 0);      pc += 4;
    *c++ = A_LDRB(0, 7, 21);        pc += 4;
    *c++ = A_MOV_LSL(0, 0, 24);     pc += 4;
    *c++ = A_ORR_REG(4, 4, 0);      pc += 4;
    *c++ = A_MOV_IMM(6, 0x500);     pc += 4;
    *c++ = A_STR(4, 6, 0);          pc += 4;   /* length */
    *c++ = A_LDRB(5, 7, 22);        pc += 4;
    *c++ = A_LDRB(0, 7, 23);        pc += 4;
    *c++ = A_MOV_LSL(0, 0, 8);      pc += 4;
    *c++ = A_ORR_REG(5, 5, 0);      pc += 4;
    *c++ = A_LDRB(0, 7, 24);        pc += 4;
    *c++ = A_MOV_LSL(0, 0, 16);     pc += 4;
    *c++ = A_ORR_REG(5, 5, 0);      pc += 4;
    *c++ = A_MOV_IMM(6, 0x4F0);     pc += 4;
    *c++ = A_STR(5, 6, 0);          pc += 4;   /* sector */
    *c++ = A_LSR_IMM(8, 5, 5);      pc += 4;   /* track */
    *c++ = A_MOV_LSL(9, 5, 27);     pc += 4;
    *c++ = A_LSR_IMM(9, 9, 27);     pc += 4;   /* rem */
    *c++ = A_LSR_IMM(10, 9, 4);     pc += 4;   /* side */
    *c++ = A_MOV_LSL(9, 9, 28);     pc += 4;
    *c++ = A_LSR_IMM(9, 9, 28);     pc += 4;   /* sector-in-track (0-based) */

    *c++ = A_MOV_IMM(4, 0x32);      pc += 4;
    *c++ = A_MOV_LSL(4, 4, 4);      pc += 4;   /* 0x320 */
    *c++ = A_ADD_IMM(4, 4, 5);      pc += 4;   /* 0x325 */
    *c++ = A_MOV_LSL(4, 4, 16);     pc += 4;   /* 0x03250000 */
    *c++ = A_MOV_IMM(0, 0x0E);      pc += 4;
    *c++ = A_CMP_IMM(10, 0);        pc += 4;
    int i_fx_side = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_ADD_IMM(0, 0, 0x10);   pc += 4;
    uint32_t fx_side_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_STRB(0, 4, 0x40);      pc += 4;
    *c++ = A_MOV_IMM(0, 0x08);      pc += 4;
    *c++ = A_STRB(0, 4, 0x18);      pc += 4;

    *c++ = A_MOV_IMM(4, 0x33);      pc += 4;
    *c++ = A_MOV_LSL(4, 4, 4);      pc += 4;
    *c++ = A_ADD_IMM(4, 4, 1);      pc += 4;
    *c++ = A_MOV_LSL(4, 4, 16);     pc += 4;   /* FDC */
    *c++ = A_STRB(8, 4, 4);         pc += 4;   /* track register */
    *c++ = A_STRB(8, 4, 12);        pc += 4;   /* seek target */
    *c++ = A_MOV_IMM(0, 0x10);      pc += 4;
    *c++ = A_STRB(0, 4, 0);         pc += 4;   /* seek */
    *c++ = A_MOV_IMM(6, 0x40000);   pc += 4;
    uint32_t fx_seek = pc;
    *c++ = A_LDRB(0, 4, 0);         pc += 4;
    *c++ = A_TST_IMM(0, 0x01);      pc += 4;
    int i_fx_seek_done = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_SUBS_IMM(6, 6, 1);     pc += 4;
    *c++ = A_BNE(pc, fx_seek);      pc += 4;
    int i_fx_seek_fail = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t fx_seek_done_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_STRB(9, 4, 8);         pc += 4;   /* sector */
    *c++ = A_MOV_IMM(0, 0x80);      pc += 4;
    *c++ = A_STRB(0, 4, 0);         pc += 4;   /* read */
    *c++ = A_MOV_IMM(6, 0x40000);   pc += 4;
    uint32_t fx_wait = pc;
    *c++ = A_LDRB(0, 4, 0);         pc += 4;
    *c++ = A_TST_IMM(0, 0x02);      pc += 4;
    int i_fx_drq = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_TST_IMM(0, 0x01);      pc += 4;
    int i_fx_fail = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_SUBS_IMM(6, 6, 1);     pc += 4;
    *c++ = A_BNE(pc, fx_wait);      pc += 4;
    int i_fx_to = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t fx_drq_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(7, 0x37);      pc += 4;
    *c++ = A_MOV_LSL(7, 7, 8);      pc += 4;
    *c++ = A_MOV_IMM(8, 256);       pc += 4;
    uint32_t fx_read = pc;
    *c++ = A_LDRB(0, 4, 12);        pc += 4;
    *c++ = A_STRB_POST(0, 7, 1);    pc += 4;
    *c++ = A_SUBS_IMM(8, 8, 1);     pc += 4;
    int i_fx_bytes = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    uint32_t fx_next = pc;
    *c++ = A_LDRB(0, 4, 0);         pc += 4;
    *c++ = A_TST_IMM(0, 0x02);      pc += 4;
    *c++ = A_BNE(pc, fx_read);      pc += 4;
    *c++ = A_B(pc, fx_next);        pc += 4;
    uint32_t fx_ok_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(6, 0x520);     pc += 4;
    *c++ = A_MOV_IMM(0, 1);         pc += 4;
    *c++ = A_STR(0, 6, 0);          pc += 4;
    *c++ = A_MOV_IMM(6, 0x510);     pc += 4;
    *c++ = A_MOV_IMM(7, 0x37);      pc += 4;
    *c++ = A_MOV_LSL(7, 7, 8);      pc += 4;
    *c++ = A_LDR(7, 7, 0);          pc += 4;
    *c++ = A_STR(7, 6, 0);          pc += 4;
    int i_fx_ok_join = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t fx_fail_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(6, 0x530);     pc += 4;
    *c++ = A_LDRB(0, 4, 0);         pc += 4;
    *c++ = A_STR(0, 6, 0);          pc += 4;   /* status */
    *c++ = A_MOV_IMM(6, 0x520);     pc += 4;
    *c++ = A_MOV_IMM(0, 0);         pc += 4;
    *c++ = A_STR(0, 6, 0);          pc += 4;
    int i_fx_fail_join = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    rom[i_fx_side] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_fx_side * 4, fx_side_pc);
    rom[i_fx_seek_done] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_fx_seek_done * 4, fx_seek_done_pc);
    rom[i_fx_seek_fail] = A_B(ROM_BASE_ADDR + (uint32_t)i_fx_seek_fail * 4, fx_fail_pc);
    rom[i_fx_drq] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_fx_drq * 4, fx_drq_pc);
    rom[i_fx_fail] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_fx_fail * 4, fx_fail_pc);
    rom[i_fx_to] = A_B(ROM_BASE_ADDR + (uint32_t)i_fx_to * 4, fx_fail_pc);
    rom[i_fx_bytes] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_fx_bytes * 4, fx_ok_pc);
    rom[i_fx_ok_join] = A_B(ROM_BASE_ADDR + (uint32_t)i_fx_ok_join * 4, fx_fail_pc + 28u);
    rom[i_fx_fail_join] = A_B(ROM_BASE_ADDR + (uint32_t)i_fx_fail_join * 4, fx_fail_pc + 28u);
    rom[i_fx_skip] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_fx_skip * 4, fx_fail_pc + 28u);

    *c++ = A_MOV_IMM(0, 0x40);      pc += 4;
    *c++ = A_MOV_IMM(1, 0x38);      pc += 4;
    *c++ = A_MOV_LSL(1, 1, 20);     pc += 4;
    *c++ = A_ADD_IMM(1, 1, 0x70F00u & 0xFF0000u); pc += 4;
    *c++ = A_ADD_IMM(1, 1, 0x70F00u & 0xFF00u);   pc += 4;
    *c++ = A_ADD_IMM(1, 1, 0x70F00u & 0xFFu);     pc += 4;
    *c++ = A_MOV_IMM(12, 13);       pc += 4;
    *c++ = A_SWI(13);               pc += 4;   /* open !Billion */
    *c++ = A_CMP_IMM(0, 0);         pc += 4;
    int i_bo_skip = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_MOV_IMM(12, 10);       pc += 4;
    *c++ = A_SWI(10);               pc += 4;   /* first byte */
    *c++ = A_MOV_IMM(2, 0x590);     pc += 4;
    *c++ = A_STR(0, 2, 0);          pc += 4;
    *c++ = A_MOV_IMM(1, 3);         pc += 4;
    *c++ = A_MOV_IMM(2, 254);       pc += 4;
    *c++ = A_MOV_IMM(0, 0x570);     pc += 4;
    *c++ = A_LDR(0, 0, 0);          pc += 4;
    *c++ = A_MOV_IMM(12, 9);        pc += 4;
    *c++ = A_SWI(9);                pc += 4;
    *c++ = A_MOV_IMM(0, 0x570);     pc += 4;
    *c++ = A_LDR(0, 0, 0);          pc += 4;
    *c++ = A_MOV_IMM(12, 10);       pc += 4;
    *c++ = A_SWI(10);               pc += 4;
    *c++ = A_MOV_IMM(2, 0x600);    pc += 4;
    *c++ = A_STR(0, 2, 0);          pc += 4;
    *c++ = A_MOV_IMM(0, 0x570);     pc += 4;
    *c++ = A_LDR(0, 0, 0);          pc += 4;
    *c++ = A_MOV_IMM(12, 10);       pc += 4;
    *c++ = A_SWI(10);               pc += 4;
    *c++ = A_MOV_IMM(2, 0x610);    pc += 4;
    *c++ = A_STR(0, 2, 0);          pc += 4;
    *c++ = A_MOV_IMM(0, 0x570);     pc += 4;
    *c++ = A_LDR(0, 0, 0);          pc += 4;
    *c++ = A_MOV_IMM(12, 10);       pc += 4;
    *c++ = A_SWI(10);               pc += 4;
    *c++ = A_MOV_IMM(2, 0x620);    pc += 4;
    *c++ = A_STR(0, 2, 0);          pc += 4;
    *c++ = A_MOV_IMM(0, 0x570);     pc += 4;
    *c++ = A_LDR(0, 0, 0);          pc += 4;
    *c++ = A_MOV_IMM(12, 10);       pc += 4;
    *c++ = A_SWI(10);               pc += 4;
    *c++ = A_MOV_IMM(2, 0x630);    pc += 4;
    *c++ = A_STR(0, 2, 0);          pc += 4;

    *c++ = A_MOV_IMM(1, 0x570);     pc += 4;
    *c++ = A_LDR(1, 1, 0);          pc += 4;   /* handle */
    *c++ = A_MOV_IMM(2, 0x74);      pc += 4;
    *c++ = A_MOV_LSL(2, 2, 4);      pc += 4;   /* buffer */
    *c++ = A_MOV_IMM(3, 4);         pc += 4;   /* count */
    *c++ = A_MOV_IMM(4, 0);         pc += 4;   /* offset */
    *c++ = A_MOV_IMM(0, 3);         pc += 4;
    *c++ = A_MOV_IMM(12, 12);       pc += 4;
    *c++ = A_SWI(12);               pc += 4;
    *c++ = A_MOV_IMM(6, 0x720);     pc += 4;
    *c++ = A_STR(4, 6, 0);          pc += 4;   /* next offset */
    *c++ = A_MOV_IMM(6, 0x710);     pc += 4;
    *c++ = A_MOV_IMM(4, 0x74);      pc += 4;
    *c++ = A_MOV_LSL(4, 4, 4);      pc += 4;
    *c++ = A_LDR(4, 4, 0);          pc += 4;
    *c++ = A_STR(4, 6, 0);          pc += 4;
    *c++ = A_MOV_IMM(1, 0x570);     pc += 4;
    *c++ = A_LDR(1, 1, 0);          pc += 4;   /* handle */
    *c++ = A_MOV_IMM(2, 0x76);      pc += 4;
    *c++ = A_MOV_LSL(2, 2, 4);      pc += 4;   /* buffer */
    *c++ = A_MOV_IMM(3, 4);         pc += 4;   /* count */
    *c++ = A_MOV_IMM(4, 254);       pc += 4;   /* offset */
    *c++ = A_MOV_IMM(0, 3);         pc += 4;
    *c++ = A_MOV_IMM(12, 12);       pc += 4;
    *c++ = A_SWI(12);               pc += 4;
    *c++ = A_MOV_IMM(6, 0x750);     pc += 4;
    *c++ = A_STR(4, 6, 0);          pc += 4;   /* next offset */
    *c++ = A_MOV_IMM(6, 0x730);     pc += 4;
    *c++ = A_MOV_IMM(4, 0x76);      pc += 4;
    *c++ = A_MOV_LSL(4, 4, 4);      pc += 4;
    *c++ = A_LDR(4, 4, 0);          pc += 4;
    *c++ = A_STR(4, 6, 0);          pc += 4;
    *c++ = A_MOV_IMM(0, 0);         pc += 4;
    *c++ = A_MOV_IMM(1, 0x570);     pc += 4;
    *c++ = A_LDR(1, 1, 0);          pc += 4;
    *c++ = A_MOV_IMM(12, 13);       pc += 4;
    *c++ = A_SWI(13);               pc += 4;   /* close */
    *c++ = A_MOV_IMM(0, 0);         pc += 4;
    *c++ = A_MOV_IMM(1, 0x38);      pc += 4;
    *c++ = A_MOV_LSL(1, 1, 20);     pc += 4;
    *c++ = A_ADD_IMM(1, 1, 0x70F00u & 0xFF0000u); pc += 4;
    *c++ = A_ADD_IMM(1, 1, 0x70F00u & 0xFF00u);   pc += 4;
    *c++ = A_ADD_IMM(1, 1, 0x70F00u & 0xFFu);     pc += 4;
    *c++ = A_MOV_IMM(12, 8);        pc += 4;
    *c++ = A_SWI(8);                pc += 4;   /* OS_File metadata */
    uint32_t bo_skip_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    rom[i_bo_skip] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_bo_skip * 4, bo_skip_pc);

    /* mkdir probe: create NEWDIR, check type/length, delete, confirm gone. */
    *c++ = A_MOV_IMM(6, 0xB00); pc += 4;
    *c++ = A_ADD_IMM(6, 6, 0x70); pc += 4;
    *c++ = A_LDR(0, 6, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 0); pc += 4;
    int i_mk_skip = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_MOV_IMM(0, 8); pc += 4;
    *c++ = A_MOV_IMM(1, 0x38); pc += 4;
    *c++ = A_MOV_LSL(1, 1, 20); pc += 4;
    *c++ = A_ADD_IMM(1, 1, 0x070000); pc += 4;
    *c++ = A_ADD_IMM(1, 1, 0x1100); pc += 4;
    *c++ = A_ADD_IMM(1, 1, 0x0040); pc += 4;
    *c++ = A_MOV_IMM(12, 8); pc += 4;
    *c++ = A_SWI(8); pc += 4;
    *c++ = A_MOV_IMM(6, 0x1B); pc += 4;
    *c++ = A_MOV_LSL(6, 6, 8); pc += 4;
    *c++ = A_ADD_IMM(6, 6, 0xD0); pc += 4;
    *c++ = A_STR(0, 6, 0); pc += 4;
    *c++ = A_MOV_IMM(0, 0); pc += 4;
    *c++ = A_MOV_IMM(1, 0x38); pc += 4;
    *c++ = A_MOV_LSL(1, 1, 20); pc += 4;
    *c++ = A_ADD_IMM(1, 1, 0x070000); pc += 4;
    *c++ = A_ADD_IMM(1, 1, 0x1100); pc += 4;
    *c++ = A_ADD_IMM(1, 1, 0x0040); pc += 4;
    *c++ = A_MOV_IMM(12, 8); pc += 4;
    *c++ = A_SWI(8); pc += 4;
    *c++ = A_MOV_IMM(6, 0x1B); pc += 4;
    *c++ = A_MOV_LSL(6, 6, 8); pc += 4;
    *c++ = A_ADD_IMM(6, 6, 0xD4); pc += 4;
    *c++ = A_STR(0, 6, 0); pc += 4;
    *c++ = A_MOV_IMM(5, 0x5); pc += 4;
    *c++ = A_MOV_LSL(5, 5, 8); pc += 4;
    *c++ = A_ADD_IMM(5, 5, 0x80); pc += 4;
    *c++ = A_LDR(0, 5, 0); pc += 4;
    *c++ = A_MOV_IMM(6, 0x1B); pc += 4;
    *c++ = A_MOV_LSL(6, 6, 8); pc += 4;
    *c++ = A_ADD_IMM(6, 6, 0xD8); pc += 4;
    *c++ = A_STR(0, 6, 0); pc += 4;
    *c++ = A_MOV_IMM(5, 0x5); pc += 4;
    *c++ = A_MOV_LSL(5, 5, 8); pc += 4;
    *c++ = A_ADD_IMM(5, 5, 0xC0); pc += 4;
    *c++ = A_LDR(0, 5, 0); pc += 4;
    *c++ = A_MOV_IMM(6, 0x1B); pc += 4;
    *c++ = A_MOV_LSL(6, 6, 8); pc += 4;
    *c++ = A_ADD_IMM(6, 6, 0xDC); pc += 4;
    *c++ = A_STR(0, 6, 0); pc += 4;
    *c++ = A_MOV_IMM(0, 6); pc += 4;
    *c++ = A_MOV_IMM(1, 0x38); pc += 4;
    *c++ = A_MOV_LSL(1, 1, 20); pc += 4;
    *c++ = A_ADD_IMM(1, 1, 0x070000); pc += 4;
    *c++ = A_ADD_IMM(1, 1, 0x1100); pc += 4;
    *c++ = A_ADD_IMM(1, 1, 0x0040); pc += 4;
    *c++ = A_MOV_IMM(12, 8); pc += 4;
    *c++ = A_SWI(8); pc += 4;
    *c++ = A_MOV_IMM(6, 0x1B); pc += 4;
    *c++ = A_MOV_LSL(6, 6, 8); pc += 4;
    *c++ = A_ADD_IMM(6, 6, 0xE0); pc += 4;
    *c++ = A_STR(0, 6, 0); pc += 4;
    *c++ = A_MOV_IMM(0, 0); pc += 4;
    *c++ = A_MOV_IMM(1, 0x38); pc += 4;
    *c++ = A_MOV_LSL(1, 1, 20); pc += 4;
    *c++ = A_ADD_IMM(1, 1, 0x070000); pc += 4;
    *c++ = A_ADD_IMM(1, 1, 0x1100); pc += 4;
    *c++ = A_ADD_IMM(1, 1, 0x0040); pc += 4;
    *c++ = A_MOV_IMM(12, 8); pc += 4;
    *c++ = A_SWI(8); pc += 4;
    *c++ = A_MOV_IMM(6, 0x1B); pc += 4;
    *c++ = A_MOV_LSL(6, 6, 8); pc += 4;
    *c++ = A_ADD_IMM(6, 6, 0xE4); pc += 4;
    *c++ = A_STR(0, 6, 0); pc += 4;
    uint32_t mk_skip_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    rom[i_mk_skip] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_mk_skip * 4, mk_skip_pc);

    /* minimal save probe: save RENSRC and record the result. */
    *c++ = A_MOV_IMM(6, 0xB00); pc += 4;
    *c++ = A_ADD_IMM(6, 6, 0x70); pc += 4;
    *c++ = A_LDR(0, 6, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 0); pc += 4;
    int i_ren_skip = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_MOV_IMM(0, 1); pc += 4;
    *c++ = A_MOV_IMM(1, 0x38); pc += 4;
    *c++ = A_MOV_LSL(1, 1, 20); pc += 4;
    *c++ = A_ADD_IMM(1, 1, 0x070000); pc += 4;
    *c++ = A_ADD_IMM(1, 1, 0x1100); pc += 4;
    *c++ = A_ADD_IMM(1, 1, 0x0050); pc += 4;
    *c++ = A_MOV_IMM(2, 0x19); pc += 4;
    *c++ = A_MOV_LSL(2, 2, 8); pc += 4;
    *c++ = A_MOV_IMM(3, 0x19); pc += 4;
    *c++ = A_MOV_LSL(3, 3, 8); pc += 4;
    *c++ = A_ADD_IMM(3, 3, 1); pc += 4;
    *c++ = A_MOV_IMM(4, 0x3F); pc += 4;
    *c++ = A_MOV_LSL(4, 4, 8); pc += 4;
    *c++ = A_ADD_IMM(5, 4, 6); pc += 4;
    *c++ = A_MOV_IMM(12, 8); pc += 4;
    *c++ = A_SWI(8); pc += 4;
    *c++ = A_MOV_IMM(6, 0x1E); pc += 4;
    *c++ = A_MOV_LSL(6, 6, 8); pc += 4;
    *c++ = A_ADD_IMM(6, 6, 0x20); pc += 4;
    *c++ = A_STR(0, 6, 0); pc += 4;
    /* *RENAME onto an existing name ($ = root) must be refused. */
    *c++ = A_MOV_IMM(0, 0x38); pc += 4;
    *c++ = A_MOV_LSL(0, 0, 20); pc += 4;
    *c++ = A_ADD_IMM(0, 0, 0x070000); pc += 4;
    *c++ = A_ADD_IMM(0, 0, 0x1100); pc += 4;
    *c++ = A_ADD_IMM(0, 0, 0x02C0); pc += 4;
    *c++ = A_MOV_IMM(12, 5); pc += 4;
    *c++ = A_SWI(5); pc += 4;
    *c++ = A_MOV_IMM(0, 5); pc += 4;
    *c++ = A_MOV_IMM(1, 0x38); pc += 4;
    *c++ = A_MOV_LSL(1, 1, 20); pc += 4;
    *c++ = A_ADD_IMM(1, 1, 0x070000); pc += 4;
    *c++ = A_ADD_IMM(1, 1, 0x1100); pc += 4;
    *c++ = A_ADD_IMM(1, 1, 0x0050); pc += 4;
    *c++ = A_MOV_IMM(12, 8); pc += 4;
    *c++ = A_SWI(8); pc += 4;
    *c++ = A_MOV_IMM(6, 0x1E); pc += 4;
    *c++ = A_MOV_LSL(6, 6, 8); pc += 4;
    *c++ = A_ADD_IMM(6, 6, 0x48); pc += 4;
    *c++ = A_STR(0, 6, 0); pc += 4;
    *c++ = A_MOV_IMM(7, 0x5C0); pc += 4;
    *c++ = A_LDR(0, 7, 0); pc += 4;
    *c++ = A_ADD_IMM(6, 6, 4); pc += 4;
    *c++ = A_STR(0, 6, 0); pc += 4;
    /* *RENAME RENSRC RENDBG (the real rename). */
    *c++ = A_MOV_IMM(0, 0x38); pc += 4;
    *c++ = A_MOV_LSL(0, 0, 20); pc += 4;
    *c++ = A_ADD_IMM(0, 0, 0x070000); pc += 4;
    *c++ = A_ADD_IMM(0, 0, 0x1100); pc += 4;
    *c++ = A_ADD_IMM(0, 0, 0x0140); pc += 4;
    *c++ = A_MOV_IMM(12, 5); pc += 4;
    *c++ = A_SWI(5); pc += 4;
    *c++ = A_MOV_IMM(6, 0x1E); pc += 4;
    *c++ = A_MOV_LSL(6, 6, 8); pc += 4;
    *c++ = A_ADD_IMM(6, 6, 0x40); pc += 4;
    *c++ = A_STR(0, 6, 0); pc += 4;
    *c++ = A_MOV_IMM(0, 5); pc += 4;
    *c++ = A_MOV_IMM(1, 0x38); pc += 4;
    *c++ = A_MOV_LSL(1, 1, 20); pc += 4;
    *c++ = A_ADD_IMM(1, 1, 0x070000); pc += 4;
    *c++ = A_ADD_IMM(1, 1, 0x1100); pc += 4;
    *c++ = A_ADD_IMM(1, 1, 0x0058); pc += 4;
    *c++ = A_MOV_IMM(12, 8); pc += 4;
    *c++ = A_SWI(8); pc += 4;
    *c++ = A_MOV_IMM(6, 0x1E); pc += 4;
    *c++ = A_MOV_LSL(6, 6, 8); pc += 4;
    *c++ = A_ADD_IMM(6, 6, 0x90); pc += 4;
    *c++ = A_STR(0, 6, 0); pc += 4;
    *c++ = A_MOV_IMM(0, 6); pc += 4;
    *c++ = A_MOV_IMM(1, 0x38); pc += 4;
    *c++ = A_MOV_LSL(1, 1, 20); pc += 4;
    *c++ = A_ADD_IMM(1, 1, 0x070000); pc += 4;
    *c++ = A_ADD_IMM(1, 1, 0x1100); pc += 4;
    *c++ = A_ADD_IMM(1, 1, 0x0058); pc += 4;
    *c++ = A_MOV_IMM(12, 8); pc += 4;
    *c++ = A_SWI(8); pc += 4;
    *c++ = A_MOV_IMM(6, 0x1E); pc += 4;
    *c++ = A_MOV_LSL(6, 6, 8); pc += 4;
    *c++ = A_ADD_IMM(6, 6, 0x60); pc += 4;
    *c++ = A_STR(0, 6, 0); pc += 4;
    /* *CDIR TSTDIR */
    *c++ = A_MOV_IMM(0, 0x38); pc += 4;
    *c++ = A_MOV_LSL(0, 0, 20); pc += 4;
    *c++ = A_ADD_IMM(0, 0, 0x070000); pc += 4;
    *c++ = A_ADD_IMM(0, 0, 0x1100); pc += 4;
    *c++ = A_ADD_IMM(0, 0, 0x0160); pc += 4;
    *c++ = A_MOV_IMM(6, 0x1E); pc += 4;
    *c++ = A_MOV_LSL(6, 6, 8); pc += 4;
    *c++ = A_ADD_IMM(6, 6, 0x68); pc += 4;
    *c++ = A_STR(0, 6, 0); pc += 4;
    *c++ = A_MOV_IMM(12, 5); pc += 4;
    *c++ = A_SWI(5); pc += 4;
    *c++ = A_MOV_IMM(6, 0x1E); pc += 4;
    *c++ = A_MOV_LSL(6, 6, 8); pc += 4;
    *c++ = A_ADD_IMM(6, 6, 0xA0); pc += 4;
    *c++ = A_STR(0, 6, 0); pc += 4;
    /* *DIR TSTDIR -> CSD */
    *c++ = A_MOV_IMM(0, 0x38); pc += 4;
    *c++ = A_MOV_LSL(0, 0, 20); pc += 4;
    *c++ = A_ADD_IMM(0, 0, 0x070000); pc += 4;
    *c++ = A_ADD_IMM(0, 0, 0x1300); pc += 4;
    *c++ = A_ADD_IMM(0, 0, 0x0020); pc += 4;   /* "DIR TSTDIR" */
    *c++ = A_MOV_IMM(12, 5); pc += 4;
    *c++ = A_SWI(5); pc += 4;
    *c++ = A_MOV_IMM(6, 0x1F); pc += 4;
    *c++ = A_MOV_LSL(6, 6, 8); pc += 4;
    *c++ = A_ADD_IMM(6, 6, 0x90); pc += 4;
    *c++ = A_LDR(0, 6, 0); pc += 4;
    *c++ = A_MOV_IMM(6, 0x1E); pc += 4;
    *c++ = A_MOV_LSL(6, 6, 8); pc += 4;
    *c++ = A_ADD_IMM(6, 6, 0xF0); pc += 4;
    *c++ = A_STR(0, 6, 0); pc += 4;            /* 0x1EF0: CSD after DIR TSTDIR */
    /* *DIR $ -> root */
    *c++ = A_MOV_IMM(0, 0x38); pc += 4;
    *c++ = A_MOV_LSL(0, 0, 20); pc += 4;
    *c++ = A_ADD_IMM(0, 0, 0x070000); pc += 4;
    *c++ = A_ADD_IMM(0, 0, 0x1300); pc += 4;
    *c++ = A_ADD_IMM(0, 0, 0x0030); pc += 4;   /* "DIR $" */
    *c++ = A_MOV_IMM(12, 5); pc += 4;
    *c++ = A_SWI(5); pc += 4;
    *c++ = A_MOV_IMM(6, 0x1F); pc += 4;
    *c++ = A_MOV_LSL(6, 6, 8); pc += 4;
    *c++ = A_ADD_IMM(6, 6, 0x90); pc += 4;
    *c++ = A_LDR(0, 6, 0); pc += 4;
    *c++ = A_MOV_IMM(6, 0x1E); pc += 4;
    *c++ = A_MOV_LSL(6, 6, 8); pc += 4;
    *c++ = A_ADD_IMM(6, 6, 0xF4); pc += 4;
    *c++ = A_STR(0, 6, 0); pc += 4;
    /* *LIB $ -> library root sector 2 */
    *c++ = A_MOV_IMM(0, 0x38); pc += 4;
    *c++ = A_MOV_LSL(0, 0, 20); pc += 4;
    *c++ = A_ADD_IMM(0, 0, 0x070000); pc += 4;
    *c++ = A_ADD_IMM(0, 0, 0x1300); pc += 4;
    *c++ = A_ADD_IMM(0, 0, 0x0050); pc += 4;   /* "LIB $" */
    *c++ = A_MOV_IMM(12, 5); pc += 4;
    *c++ = A_SWI(5); pc += 4;
    /* metadata TSTDIR: type */
    *c++ = A_MOV_IMM(0, 5); pc += 4;
    *c++ = A_MOV_IMM(1, 0x38); pc += 4;
    *c++ = A_MOV_LSL(1, 1, 20); pc += 4;
    *c++ = A_ADD_IMM(1, 1, 0x070000); pc += 4;
    *c++ = A_ADD_IMM(1, 1, 0x1100); pc += 4;
    *c++ = A_ADD_IMM(1, 1, 0x0160); pc += 4;
    *c++ = A_ADD_IMM(1, 1, 0x0005); pc += 4;
    *c++ = A_MOV_IMM(12, 8); pc += 4;
    *c++ = A_SWI(8); pc += 4;
    *c++ = A_MOV_IMM(6, 0x1E); pc += 4;
    *c++ = A_MOV_LSL(6, 6, 8); pc += 4;
    *c++ = A_ADD_IMM(6, 6, 0xB4); pc += 4;
    *c++ = A_STR(0, 6, 0); pc += 4;
    *c++ = A_MOV_IMM(7, 0x5C0); pc += 4;
    *c++ = A_LDR(0, 7, 0); pc += 4;
    *c++ = A_MOV_IMM(6, 0x1E); pc += 4;
    *c++ = A_MOV_LSL(6, 6, 8); pc += 4;
    *c++ = A_ADD_IMM(6, 6, 0xB0); pc += 4;
    *c++ = A_STR(0, 6, 0); pc += 4;
    /* *REMOVE TSTDIR */
    *c++ = A_MOV_IMM(0, 0x38); pc += 4;
    *c++ = A_MOV_LSL(0, 0, 20); pc += 4;
    *c++ = A_ADD_IMM(0, 0, 0x070000); pc += 4;
    *c++ = A_ADD_IMM(0, 0, 0x1100); pc += 4;
    *c++ = A_ADD_IMM(0, 0, 0x0180); pc += 4;
    *c++ = A_MOV_IMM(12, 5); pc += 4;
    *c++ = A_SWI(5); pc += 4;
    *c++ = A_MOV_IMM(6, 0x1E); pc += 4;
    *c++ = A_MOV_LSL(6, 6, 8); pc += 4;
    *c++ = A_ADD_IMM(6, 6, 0xD0); pc += 4;
    *c++ = A_STR(0, 6, 0); pc += 4;
    /* metadata TSTDIR again: expect gone */
    *c++ = A_MOV_IMM(0, 5); pc += 4;
    *c++ = A_MOV_IMM(1, 0x38); pc += 4;
    *c++ = A_MOV_LSL(1, 1, 20); pc += 4;
    *c++ = A_ADD_IMM(1, 1, 0x070000); pc += 4;
    *c++ = A_ADD_IMM(1, 1, 0x1100); pc += 4;
    *c++ = A_ADD_IMM(1, 1, 0x0160); pc += 4;
    *c++ = A_ADD_IMM(1, 1, 0x0005); pc += 4;
    *c++ = A_MOV_IMM(12, 8); pc += 4;
    *c++ = A_SWI(8); pc += 4;
    *c++ = A_MOV_IMM(6, 0x1E); pc += 4;
    *c++ = A_MOV_LSL(6, 6, 8); pc += 4;
    *c++ = A_ADD_IMM(6, 6, 0xE0); pc += 4;
    *c++ = A_STR(0, 6, 0); pc += 4;
    /* Empty-directory guard: deleting the non-empty ARC-03 "!" directory
     * must fail and leave it in place.  On ARC-01 the name is absent and
     * the same calls simply return zero. */
    *c++ = A_MOV_IMM(0, 6); pc += 4;
    *c++ = A_MOV_IMM(1, 0x38); pc += 4;
    *c++ = A_MOV_LSL(1, 1, 20); pc += 4;
    *c++ = A_ADD_IMM(1, 1, 0x070000); pc += 4;
    *c++ = A_ADD_IMM(1, 1, 0x1100); pc += 4;
    *c++ = A_ADD_IMM(1, 1, 0x01B0); pc += 4;
    *c++ = A_MOV_IMM(12, 8); pc += 4;
    *c++ = A_SWI(8); pc += 4;
    *c++ = A_MOV_IMM(6, 0x1E); pc += 4;
    *c++ = A_MOV_LSL(6, 6, 8); pc += 4;
    *c++ = A_ADD_IMM(6, 6, 0x3C); pc += 4;
    *c++ = A_STR(0, 6, 0); pc += 4;
    *c++ = A_MOV_IMM(0, 5); pc += 4;
    *c++ = A_MOV_IMM(1, 0x38); pc += 4;
    *c++ = A_MOV_LSL(1, 1, 20); pc += 4;
    *c++ = A_ADD_IMM(1, 1, 0x070000); pc += 4;
    *c++ = A_ADD_IMM(1, 1, 0x1100); pc += 4;
    *c++ = A_ADD_IMM(1, 1, 0x01B0); pc += 4;
    *c++ = A_MOV_IMM(12, 8); pc += 4;
    *c++ = A_SWI(8); pc += 4;
    *c++ = A_MOV_IMM(6, 0x1E); pc += 4;
    *c++ = A_MOV_LSL(6, 6, 8); pc += 4;
    *c++ = A_ADD_IMM(6, 6, 0x98); pc += 4;
    *c++ = A_STR(0, 6, 0); pc += 4;
    *c++ = A_MOV_IMM(7, 0x5C0); pc += 4;
    *c++ = A_LDR(0, 7, 0); pc += 4;
    *c++ = A_ADD_IMM(6, 6, 4); pc += 4;
    *c++ = A_STR(0, 6, 0); pc += 4;
    uint32_t ren_skip_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    rom[i_ren_skip] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_ren_skip * 4, ren_skip_pc);

    /* @. probe: the CSD alias resolves against the root directory.  Try a
     * name present in either fixture; accept the first that resolves. */
    *c++ = A_MOV_IMM(6, 0xB00); pc += 4;
    *c++ = A_ADD_IMM(6, 6, 0x70); pc += 4;
    *c++ = A_LDR(0, 6, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 0); pc += 4;
    int i_at_skip = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_MOV_IMM(0, 5); pc += 4;
    *c++ = A_MOV_IMM(1, 0x38); pc += 4;
    *c++ = A_MOV_LSL(1, 1, 20); pc += 4;
    *c++ = A_ADD_IMM(1, 1, 0x070000); pc += 4;
    *c++ = A_ADD_IMM(1, 1, 0x1100); pc += 4;
    *c++ = A_ADD_IMM(1, 1, 0x0070); pc += 4;
    *c++ = A_MOV_IMM(12, 8); pc += 4;
    *c++ = A_SWI(8); pc += 4;
    *c++ = A_MOV_IMM(6, 0xBD0); pc += 4;
    *c++ = A_STR(0, 6, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 0); pc += 4;
    int i_at_have = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_MOV_IMM(0, 5); pc += 4;
    *c++ = A_MOV_IMM(1, 0x38); pc += 4;
    *c++ = A_MOV_LSL(1, 1, 20); pc += 4;
    *c++ = A_ADD_IMM(1, 1, 0x070000); pc += 4;
    *c++ = A_ADD_IMM(1, 1, 0x1100); pc += 4;
    *c++ = A_ADD_IMM(1, 1, 0x0080); pc += 4;
    *c++ = A_MOV_IMM(12, 8); pc += 4;
    *c++ = A_SWI(8); pc += 4;
    *c++ = A_MOV_IMM(6, 0xBD0); pc += 4;
    *c++ = A_STR(0, 6, 0); pc += 4;
    uint32_t at_have_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    rom[i_at_have] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_at_have * 4, at_have_pc);
    uint32_t at_skip_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    rom[i_at_skip] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_at_skip * 4, at_skip_pc);
    *c++ = A_MOV_IMM(0, 0);         pc += 4;
    *c++ = A_MOV_IMM(1, 0x38);      pc += 4;
    *c++ = A_MOV_LSL(1, 1, 20);     pc += 4;
    *c++ = A_ADD_IMM(1, 1, 0x70F10u & 0xFF0000u); pc += 4;
    *c++ = A_ADD_IMM(1, 1, 0x70F10u & 0xFF00u);   pc += 4;
    *c++ = A_ADD_IMM(1, 1, 0x70F10u & 0xFFu);     pc += 4;
    *c++ = A_MOV_IMM(12, 8);        pc += 4;
    *c++ = A_SWI(8);                pc += 4;   /* OS_File metadata for "!" */
    *c++ = A_MOV_IMM(2, 0x5A0);     pc += 4;
    *c++ = A_MOV_IMM(3, 0x580);     pc += 4;
    *c++ = A_LDR(3, 3, 0);          pc += 4;
    *c++ = A_STR(3, 2, 0);          pc += 4;   /* directory length */
    *c++ = A_MOV_IMM(2, 0x5B0);     pc += 4;
    *c++ = A_MOV_IMM(3, 0x5C0);     pc += 4;
    *c++ = A_LDR(3, 3, 0);          pc += 4;
    *c++ = A_STR(3, 2, 0);          pc += 4;   /* directory type */
    *c++ = A_MOV_IMM(0, 0);         pc += 4;
    *c++ = A_MOV_IMM(1, 0x38);      pc += 4;
    *c++ = A_MOV_LSL(1, 1, 20);     pc += 4;
    *c++ = A_ADD_IMM(1, 1, 0x70F60u & 0xFF0000u); pc += 4;
    *c++ = A_ADD_IMM(1, 1, 0x70F60u & 0xFF00u);   pc += 4;
    *c++ = A_ADD_IMM(1, 1, 0x70F60u & 0xFFu);     pc += 4;
    *c++ = A_MOV_IMM(12, 8);        pc += 4;
    *c++ = A_SWI(8);                pc += 4;   /* OS_File metadata for DH1990 */
    *c++ = A_MOV_IMM(2, 0x970);     pc += 4;
    *c++ = A_MOV_IMM(3, 0x580);     pc += 4;
    *c++ = A_LDR(3, 3, 0);          pc += 4;
    *c++ = A_STR(3, 2, 0);          pc += 4;   /* multi-sector length */
    *c++ = A_MOV_IMM(2, 0x980);     pc += 4;
    *c++ = A_MOV_IMM(3, 0x5C0);     pc += 4;
    *c++ = A_LDR(3, 3, 0);          pc += 4;
    *c++ = A_STR(3, 2, 0);          pc += 4;   /* multi-sector type */
    *c++ = A_MOV_IMM(2, 0x990);     pc += 4;
    *c++ = A_MOV_IMM(3, 0x540);     pc += 4;
    *c++ = A_LDR(3, 3, 0);          pc += 4;
    *c++ = A_STR(3, 2, 0);          pc += 4;   /* multi-sector load */
    *c++ = A_MOV_IMM(0, 0);         pc += 4;
    *c++ = A_MOV_IMM(1, 0x38);      pc += 4;
    *c++ = A_MOV_LSL(1, 1, 20);     pc += 4;
    *c++ = A_ADD_IMM(1, 1, 0x70F20u & 0xFF0000u); pc += 4;
    *c++ = A_ADD_IMM(1, 1, 0x70F20u & 0xFF00u);   pc += 4;
    *c++ = A_ADD_IMM(1, 1, 0x70F20u & 0xFFu);     pc += 4;
    *c++ = A_MOV_IMM(12, 8);        pc += 4;
    *c++ = A_SWI(8);                pc += 4;   /* OS_File metadata for nested file */
    *c++ = A_MOV_IMM(2, 0x5E0);     pc += 4;
    *c++ = A_MOV_IMM(3, 0x580);     pc += 4;
    *c++ = A_LDR(3, 3, 0);          pc += 4;
    *c++ = A_STR(3, 2, 0);          pc += 4;   /* nested length */
    *c++ = A_MOV_IMM(2, 0x5F0);     pc += 4;
    *c++ = A_MOV_IMM(3, 0x5C0);     pc += 4;
    *c++ = A_LDR(3, 3, 0);          pc += 4;
    *c++ = A_STR(3, 2, 0);          pc += 4;   /* nested type */
    *c++ = A_MOV_IMM(0, 0);         pc += 4;
    *c++ = A_MOV_IMM(1, 0x38);      pc += 4;
    *c++ = A_MOV_LSL(1, 1, 20);     pc += 4;
    *c++ = A_ADD_IMM(1, 1, R2_ADFS_NAME_OFF & 0xFF0000u); pc += 4;
    *c++ = A_ADD_IMM(1, 1, R2_ADFS_NAME_OFF & 0xFF00u);   pc += 4;
    *c++ = A_ADD_IMM(1, 1, R2_ADFS_NAME_OFF & 0xFFu);     pc += 4;
    *c++ = A_MOV_IMM(12, 29);       pc += 4;
    *c++ = A_SWI(29);               pc += 4;   /* re-select ADFS */
    /* Unrooted, rooted, multi-sector, caret, and a caret negative probe. */
    emit_adfs_open_try(&c, &pc, rom, 0x70F20u, 0x800u, 0x810u, 0x820u);
    emit_adfs_open_try(&c, &pc, rom, 0x70F40u, 0x830u, 0x840u, 0x850u);
    emit_adfs_open_try(&c, &pc, rom, 0x70F60u, 0x860u, 0x870u, 0x880u);
    emit_adfs_open_try(&c, &pc, rom, 0x70F80u, 0x890u, 0x8A0u, 0x8B0u);
    emit_adfs_open_try(&c, &pc, rom, 0x70FA0u, 0x8C0u, 0x8D0u, 0x8E0u);

    /* Keep a nested handle open and read past the first sector. */
    *c++ = A_MOV_IMM(0, 0x40);      pc += 4;
    *c++ = A_MOV_IMM(1, 0x38);      pc += 4;
    *c++ = A_MOV_LSL(1, 1, 20);     pc += 4;
    *c++ = A_ADD_IMM(1, 1, 0x70F20u & 0xFF0000u); pc += 4;
    *c++ = A_ADD_IMM(1, 1, 0x70F20u & 0xFF00u);   pc += 4;
    *c++ = A_ADD_IMM(1, 1, 0x70F20u & 0xFFu);     pc += 4;
    *c++ = A_MOV_IMM(12, 13);       pc += 4;
    *c++ = A_SWI(13);               pc += 4;
    *c++ = A_MOV_IMM(2, 0x900);     pc += 4;
    *c++ = A_STR(0, 2, 0);          pc += 4;   /* handle */
    *c++ = A_CMP_IMM(0, 0);         pc += 4;
    int i_ext_skip = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_MOV_IMM(0, 0x900);     pc += 4;
    *c++ = A_LDR(0, 0, 0);          pc += 4;
    *c++ = A_MOV_IMM(1, 0);         pc += 4;
    *c++ = A_MOV_IMM(12, 9);        pc += 4;
    *c++ = A_SWI(9);                pc += 4;   /* OS_Args extent */
    *c++ = A_MOV_IMM(3, 0x910);     pc += 4;
    *c++ = A_STR(2, 3, 0);          pc += 4;
    *c++ = A_MOV_IMM(0, 0x900);     pc += 4;
    *c++ = A_LDR(0, 0, 0);          pc += 4;
    *c++ = A_MOV_IMM(1, 3);         pc += 4;
    *c++ = A_MOV_IMM(2, 1000);      pc += 4;
    *c++ = A_MOV_IMM(12, 9);        pc += 4;
    *c++ = A_SWI(9);                pc += 4;   /* OS_Args set position */
    *c++ = A_MOV_IMM(0, 0x900);     pc += 4;
    *c++ = A_LDR(0, 0, 0);          pc += 4;
    *c++ = A_MOV_IMM(12, 10);       pc += 4;
    *c++ = A_SWI(10);               pc += 4;   /* OS_BGet at 1000 */
    *c++ = A_MOV_IMM(2, 0x920);     pc += 4;
    *c++ = A_STR(0, 2, 0);          pc += 4;
    *c++ = A_MOV_IMM(0, 0x900);     pc += 4;
    *c++ = A_LDR(0, 0, 0);          pc += 4;
    *c++ = A_MOV_IMM(1, 2);         pc += 4;
    *c++ = A_MOV_IMM(12, 9);        pc += 4;
    *c++ = A_SWI(9);                pc += 4;   /* OS_Args read pointer */
    *c++ = A_MOV_IMM(3, 0x940);     pc += 4;
    *c++ = A_STR(2, 3, 0);          pc += 4;
    *c++ = A_MOV_IMM(0, 0x900);     pc += 4;
    *c++ = A_LDR(0, 0, 0);          pc += 4;
    *c++ = A_MOV_IMM(1, 3);         pc += 4;
    *c++ = A_MOV_IMM(2, 0x460);     pc += 4;
    *c++ = A_ADD_IMM(2, 2, 6);      pc += 4;   /* 1126 */
    *c++ = A_MOV_IMM(12, 9);        pc += 4;
    *c++ = A_SWI(9);                pc += 4;
    *c++ = A_MOV_IMM(0, 0x900);     pc += 4;
    *c++ = A_LDR(0, 0, 0);          pc += 4;
    *c++ = A_MOV_IMM(12, 10);       pc += 4;
    *c++ = A_SWI(10);               pc += 4;   /* last byte */
    *c++ = A_MOV_IMM(2, 0x950);     pc += 4;
    *c++ = A_STR(0, 2, 0);          pc += 4;
    *c++ = A_MOV_IMM(0, 0x900);     pc += 4;
    *c++ = A_LDR(0, 0, 0);          pc += 4;
    *c++ = A_MOV_IMM(1, 3);         pc += 4;
    *c++ = A_MOV_IMM(2, 0x460);     pc += 4;
    *c++ = A_ADD_IMM(2, 2, 7);      pc += 4;   /* 1127 */
    *c++ = A_MOV_IMM(12, 9);        pc += 4;
    *c++ = A_SWI(9);                pc += 4;
    *c++ = A_MOV_IMM(0, 0x900);     pc += 4;
    *c++ = A_LDR(0, 0, 0);          pc += 4;
    *c++ = A_MOV_IMM(12, 10);       pc += 4;
    *c++ = A_SWI(10);               pc += 4;   /* EOF */
    *c++ = A_MOV_IMM(2, 0x960);     pc += 4;
    *c++ = A_STR(0, 2, 0);          pc += 4;
    *c++ = A_MOV_IMM(1, 0x900);     pc += 4;
    *c++ = A_LDR(1, 1, 0);          pc += 4;   /* handle */
    *c++ = A_MOV_IMM(2, 0x22);      pc += 4;
    *c++ = A_MOV_LSL(2, 2, 8);      pc += 4;   /* 0x2200 buffer */
    *c++ = A_MOV_IMM(3, 100);       pc += 4;   /* count */
    *c++ = A_MOV_IMM(4, 1000);      pc += 4;   /* offset */
    *c++ = A_MOV_IMM(0, 3);         pc += 4;
    *c++ = A_MOV_IMM(12, 12);       pc += 4;
    *c++ = A_SWI(12);               pc += 4;   /* OS_GBPB: 100 bytes at 1000 */
    *c++ = A_MOV_IMM(6, 0x930);     pc += 4;
    *c++ = A_STR(4, 6, 0);          pc += 4;   /* next offset */
    *c++ = A_MOV_IMM(0, 0);         pc += 4;
    *c++ = A_MOV_IMM(1, 0x900);     pc += 4;
    *c++ = A_LDR(1, 1, 0);          pc += 4;
    *c++ = A_MOV_IMM(12, 13);       pc += 4;
    *c++ = A_SWI(13);               pc += 4;   /* close */
    uint32_t ext_skip_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    rom[i_ext_skip] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_ext_skip * 4, ext_skip_pc);

    /* ADFS save -> read-back -> delete probe (only with a disc). */
    *c++ = A_MOV_IMM(7, 0xB00); pc += 4;
    *c++ = A_ADD_IMM(7, 7, 0x70); pc += 4;
    *c++ = A_LDR(0, 7, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 0); pc += 4;
    int i_save_skip = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_MOV_IMM(1, 0x3F); pc += 4;
    *c++ = A_MOV_LSL(1, 1, 8); pc += 4;
    *c++ = A_MOV_IMM(0, 0x53); pc += 4;
    *c++ = A_STRB_POST(0, 1, 1); pc += 4;
    *c++ = A_MOV_IMM(0, 0x41); pc += 4;
    *c++ = A_STRB_POST(0, 1, 1); pc += 4;
    *c++ = A_MOV_IMM(0, 0x56); pc += 4;
    *c++ = A_STRB_POST(0, 1, 1); pc += 4;
    *c++ = A_MOV_IMM(0, 0x45); pc += 4;
    *c++ = A_STRB_POST(0, 1, 1); pc += 4;
    *c++ = A_MOV_IMM(0, 0x44); pc += 4;
    *c++ = A_STRB_POST(0, 1, 1); pc += 4;
    *c++ = A_MOV_IMM(0, 0x21); pc += 4;
    *c++ = A_STRB_POST(0, 1, 1); pc += 4;
    *c++ = A_MOV_IMM(9, 0x38); pc += 4;
    *c++ = A_MOV_LSL(9, 9, 20); pc += 4;
    *c++ = A_ADD_IMM(9, 9, 0x070000); pc += 4;
    *c++ = A_ADD_IMM(9, 9, 0x1100); pc += 4;
    *c++ = A_MOV_IMM(8, 0x3F); pc += 4;
    *c++ = A_MOV_LSL(8, 8, 8); pc += 4;
    *c++ = A_MOV_IMM(0, 1); pc += 4;
    *c++ = A_MOV_REG(1, 9); pc += 4;
    *c++ = A_MOV_IMM(2, 0x190); pc += 4;
    *c++ = A_MOV_LSL(2, 2, 4); pc += 4;
    *c++ = A_MOV_IMM(3, 0x190); pc += 4;
    *c++ = A_MOV_LSL(3, 3, 4); pc += 4;
    *c++ = A_ADD_IMM(3, 3, 1); pc += 4;
    *c++ = A_MOV_REG(4, 8); pc += 4;
    *c++ = A_ADD_IMM(5, 8, 6); pc += 4;
    *c++ = A_MOV_IMM(12, 8); pc += 4;
    *c++ = A_SWI(8); pc += 4;
    *c++ = A_MOV_IMM(7, 0xB00); pc += 4;
    *c++ = A_ADD_IMM(7, 7, 0xA0); pc += 4;
    *c++ = A_STR(0, 7, 0); pc += 4;
    /* OS_File 9: rewrite load/exec, then read them back. */
    *c++ = A_MOV_IMM(0, 9); pc += 4;
    *c++ = A_MOV_REG(1, 9); pc += 4;
    *c++ = A_MOV_IMM(2, 0x33); pc += 4;
    *c++ = A_MOV_LSL(2, 2, 8); pc += 4;
    *c++ = A_MOV_IMM(3, 0x44); pc += 4;
    *c++ = A_MOV_LSL(3, 3, 8); pc += 4;
    *c++ = A_MOV_IMM(12, 8); pc += 4;
    *c++ = A_SWI(8); pc += 4;
    *c++ = A_MOV_IMM(6, 0x1B); pc += 4;
    *c++ = A_MOV_LSL(6, 6, 8); pc += 4;
    *c++ = A_ADD_IMM(6, 6, 0xF8); pc += 4;
    *c++ = A_STR(0, 6, 0); pc += 4;
    /* OS_File 10: write attributes (W + D bits), record first name bytes. */
    *c++ = A_MOV_IMM(0, 10); pc += 4;
    *c++ = A_MOV_REG(1, 9); pc += 4;
    *c++ = A_MOV_IMM(2, 0x0A); pc += 4;
    *c++ = A_MOV_IMM(12, 8); pc += 4;
    *c++ = A_SWI(8); pc += 4;
    *c++ = A_MOV_IMM(6, 0x1C); pc += 4;
    *c++ = A_MOV_LSL(6, 6, 8); pc += 4;
    *c++ = A_ADD_IMM(6, 6, 0x08); pc += 4;
    *c++ = A_STR(0, 6, 0); pc += 4;
    *c++ = A_MOV_IMM(6, 0x1C); pc += 4;
    *c++ = A_MOV_LSL(6, 6, 8); pc += 4;
    *c++ = A_ADD_IMM(6, 6, 0x10); pc += 4;
    *c++ = A_MOV_IMM(5, 0x54); pc += 4;
    *c++ = A_MOV_LSL(5, 5, 4); pc += 4;
    *c++ = A_LDR(0, 5, 0); pc += 4;
    *c++ = A_STR_POST(0, 6, 4); pc += 4;
    *c++ = A_MOV_IMM(5, 0x55); pc += 4;
    *c++ = A_MOV_LSL(5, 5, 4); pc += 4;
    *c++ = A_LDR(0, 5, 0); pc += 4;
    *c++ = A_STR_POST(0, 6, 4); pc += 4;
    *c++ = A_MOV_IMM(5, 0x56); pc += 4;
    *c++ = A_MOV_LSL(5, 5, 4); pc += 4;
    *c++ = A_LDR(0, 5, 0); pc += 4;
    *c++ = A_STR_POST(0, 6, 4); pc += 4;
    *c++ = A_MOV_IMM(5, 0x58); pc += 4;
    *c++ = A_MOV_LSL(5, 5, 4); pc += 4;
    *c++ = A_LDR(0, 5, 0); pc += 4;
    *c++ = A_STR_POST(0, 6, 4); pc += 4;
    *c++ = A_MOV_IMM(5, 0x5C); pc += 4;
    *c++ = A_MOV_LSL(5, 5, 4); pc += 4;
    *c++ = A_LDR(0, 5, 0); pc += 4;
    *c++ = A_STR_POST(0, 6, 4); pc += 4;
    *c++ = A_MOV_IMM(0, 0); pc += 4;
    *c++ = A_MOV_REG(1, 9); pc += 4;
    *c++ = A_MOV_IMM(12, 8); pc += 4;
    *c++ = A_SWI(8); pc += 4;
    *c++ = A_MOV_IMM(5, 0x54); pc += 4;
    *c++ = A_MOV_LSL(5, 5, 4); pc += 4;
    *c++ = A_LDR(0, 5, 0); pc += 4;
    *c++ = A_MOV_IMM(6, 0x1B); pc += 4;
    *c++ = A_MOV_LSL(6, 6, 8); pc += 4;
    *c++ = A_ADD_IMM(6, 6, 0xF0); pc += 4;
    *c++ = A_STR(0, 6, 0); pc += 4;
    *c++ = A_MOV_IMM(5, 0x55); pc += 4;
    *c++ = A_MOV_LSL(5, 5, 4); pc += 4;
    *c++ = A_LDR(0, 5, 0); pc += 4;
    *c++ = A_MOV_IMM(6, 0x1B); pc += 4;
    *c++ = A_MOV_LSL(6, 6, 8); pc += 4;
    *c++ = A_ADD_IMM(6, 6, 0xF4); pc += 4;
    *c++ = A_STR(0, 6, 0); pc += 4;
    *c++ = A_MOV_IMM(6, 0x1C); pc += 4;
    *c++ = A_MOV_LSL(6, 6, 8); pc += 4;
    *c++ = A_ADD_IMM(6, 6, 0x10); pc += 4;
    *c++ = A_LDR_POST(0, 6, 4); pc += 4;
    *c++ = A_MOV_IMM(5, 0x54); pc += 4;
    *c++ = A_MOV_LSL(5, 5, 4); pc += 4;
    *c++ = A_STR(0, 5, 0); pc += 4;
    *c++ = A_LDR_POST(0, 6, 4); pc += 4;
    *c++ = A_MOV_IMM(5, 0x55); pc += 4;
    *c++ = A_MOV_LSL(5, 5, 4); pc += 4;
    *c++ = A_STR(0, 5, 0); pc += 4;
    *c++ = A_LDR_POST(0, 6, 4); pc += 4;
    *c++ = A_MOV_IMM(5, 0x56); pc += 4;
    *c++ = A_MOV_LSL(5, 5, 4); pc += 4;
    *c++ = A_STR(0, 5, 0); pc += 4;
    *c++ = A_LDR_POST(0, 6, 4); pc += 4;
    *c++ = A_MOV_IMM(5, 0x58); pc += 4;
    *c++ = A_MOV_LSL(5, 5, 4); pc += 4;
    *c++ = A_STR(0, 5, 0); pc += 4;
    *c++ = A_LDR_POST(0, 6, 4); pc += 4;
    *c++ = A_MOV_IMM(5, 0x5C); pc += 4;
    *c++ = A_MOV_LSL(5, 5, 4); pc += 4;
    *c++ = A_STR(0, 5, 0); pc += 4;
    *c++ = A_MOV_IMM(0, 0x40); pc += 4;
    *c++ = A_MOV_REG(1, 9); pc += 4;
    *c++ = A_MOV_IMM(12, 13); pc += 4;
    *c++ = A_SWI(13); pc += 4;
    *c++ = A_MOV_IMM(7, 0xB00); pc += 4;
    *c++ = A_ADD_IMM(7, 7, 0xA4); pc += 4;
    *c++ = A_STR(0, 7, 0); pc += 4;
    *c++ = A_MOV_IMM(7, 0xB00); pc += 4;
    *c++ = A_ADD_IMM(7, 7, 0xA4); pc += 4;
    *c++ = A_LDR(0, 7, 0); pc += 4;
    *c++ = A_MOV_IMM(12, 10); pc += 4;
    *c++ = A_SWI(10); pc += 4;
    *c++ = A_MOV_IMM(7, 0xB00); pc += 4;
    *c++ = A_ADD_IMM(7, 7, 0xA8); pc += 4;
    *c++ = A_STR(0, 7, 0); pc += 4;
    *c++ = A_MOV_IMM(7, 0xB00); pc += 4;
    *c++ = A_ADD_IMM(7, 7, 0xA4); pc += 4;
    *c++ = A_LDR(0, 7, 0); pc += 4;
    *c++ = A_MOV_IMM(12, 10); pc += 4;
    *c++ = A_SWI(10); pc += 4;
    *c++ = A_MOV_IMM(7, 0xB00); pc += 4;
    *c++ = A_ADD_IMM(7, 7, 0xAC); pc += 4;
    *c++ = A_STR(0, 7, 0); pc += 4;
    *c++ = A_MOV_IMM(7, 0xB00); pc += 4;
    *c++ = A_ADD_IMM(7, 7, 0xA4); pc += 4;
    *c++ = A_LDR(1, 7, 0); pc += 4;
    *c++ = A_MOV_IMM(0, 0); pc += 4;
    *c++ = A_MOV_IMM(12, 13); pc += 4;
    *c++ = A_SWI(13); pc += 4;
    *c++ = A_MOV_IMM(0, 6); pc += 4;
    *c++ = A_MOV_REG(1, 9); pc += 4;
    *c++ = A_MOV_IMM(12, 8); pc += 4;
    *c++ = A_SWI(8); pc += 4;
    *c++ = A_MOV_IMM(7, 0xB00); pc += 4;
    *c++ = A_ADD_IMM(7, 7, 0xB0); pc += 4;
    *c++ = A_STR(0, 7, 0); pc += 4;
    *c++ = A_MOV_IMM(0, 0x40); pc += 4;
    *c++ = A_MOV_REG(1, 9); pc += 4;
    *c++ = A_MOV_IMM(12, 13); pc += 4;
    *c++ = A_SWI(13); pc += 4;
    *c++ = A_MOV_IMM(7, 0xB00); pc += 4;
    *c++ = A_ADD_IMM(7, 7, 0xB4); pc += 4;
    *c++ = A_STR(0, 7, 0); pc += 4;
    uint32_t save_skip_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    rom[i_save_skip] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_save_skip * 4, save_skip_pc);

    /* CLI free/map probe: *FREE and *MAP report the on-disc map. */
    *c++ = A_MOV_IMM(0, 0x38); pc += 4;
    *c++ = A_MOV_LSL(0, 0, 20); pc += 4;
    *c++ = A_ADD_IMM(0, 0, 0x070000); pc += 4;
    *c++ = A_ADD_IMM(0, 0, 0x1100); pc += 4;
    *c++ = A_ADD_IMM(0, 0, 0x0020); pc += 4;   /* 0x03871120 "FREE" */
    *c++ = A_MOV_IMM(12, 5); pc += 4;
    *c++ = A_SWI(5); pc += 4;
    *c++ = A_MOV_IMM(0, 0x38); pc += 4;
    *c++ = A_MOV_LSL(0, 0, 20); pc += 4;
    *c++ = A_ADD_IMM(0, 0, 0x070000); pc += 4;
    *c++ = A_ADD_IMM(0, 0, 0x1100); pc += 4;
    *c++ = A_ADD_IMM(0, 0, 0x0028); pc += 4;   /* 0x03871128 "MAP" */
    *c++ = A_MOV_IMM(12, 5); pc += 4;
    *c++ = A_SWI(5); pc += 4;

    /* *Ex alias probe: clear the map end slot, run *Ex, and record the
     * value it fills in (the map path writes the fragment count to 0x1B94). */
    *c++ = A_MOV_IMM(6, 0x1B); pc += 4;
    *c++ = A_MOV_LSL(6, 6, 8); pc += 4;
    *c++ = A_ADD_IMM(6, 6, 0x94); pc += 4;
    *c++ = A_MOV_IMM(7, 0); pc += 4;
    *c++ = A_STR(7, 6, 0); pc += 4;
    *c++ = A_MOV_IMM(0, 0x38); pc += 4;
    *c++ = A_MOV_LSL(0, 0, 20); pc += 4;
    *c++ = A_ADD_IMM(0, 0, 0x070000); pc += 4;
    *c++ = A_ADD_IMM(0, 0, 0x1100); pc += 4;
    *c++ = A_ADD_IMM(0, 0, 0x0090); pc += 4;
    *c++ = A_MOV_IMM(12, 5); pc += 4;
    *c++ = A_SWI(5); pc += 4;
    *c++ = A_MOV_IMM(6, 0x1B); pc += 4;
    *c++ = A_MOV_LSL(6, 6, 8); pc += 4;
    *c++ = A_ADD_IMM(6, 6, 0x94); pc += 4;
    *c++ = A_LDR(7, 6, 0); pc += 4;
    *c++ = A_MOV_IMM(6, 0xBD); pc += 4;
    *c++ = A_MOV_LSL(6, 6, 4); pc += 4;
    *c++ = A_ADD_IMM(6, 6, 8); pc += 4;
    *c++ = A_STR(7, 6, 0); pc += 4;

    /* Multi-sector save probe: save 300 patterned bytes, check bytes either
     * side of the 256-byte sector boundary, delete, then refresh the free
     * total.  Only runs when a writable disc is attached. */
    *c++ = A_MOV_IMM(7, 0xB00); pc += 4;
    *c++ = A_ADD_IMM(7, 7, 0x70); pc += 4;
    *c++ = A_LDR(0, 7, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 0); pc += 4;
    int i_ms_skip = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    /* Fill 0x3F00..0x3F12B with (offset & 0xFF). */
    *c++ = A_MOV_IMM(1, 0x3F); pc += 4;
    *c++ = A_MOV_LSL(1, 1, 8); pc += 4;
    *c++ = A_MOV_IMM(2, 0); pc += 4;
    uint32_t ms_fill = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_STRB(2, 1, 0); pc += 4;
    *c++ = A_ADD_IMM(1, 1, 1); pc += 4;
    *c++ = A_ADD_IMM(2, 2, 1); pc += 4;
    *c++ = A_CMP_IMM(2, 300); pc += 4;
    int i_ms_fill = (int)(c - rom); *c++ = A_BLT(pc, 0); pc += 4;
    /* OS_File 1: save 300 bytes as NEWFILE.  Reset CSD to root, ADFS active. */
    *c++ = A_MOV_IMM(6, 0x1F); pc += 4;
    *c++ = A_MOV_LSL(6, 6, 8); pc += 4;
    *c++ = A_ADD_IMM(6, 6, 0x90); pc += 4;
    *c++ = A_MOV_IMM(0, 2); pc += 4;
    *c++ = A_STR(0, 6, 0); pc += 4;
    *c++ = A_MOV_IMM(6, 0x32); pc += 4;
    *c++ = A_MOV_LSL(6, 6, 4); pc += 4;
    *c++ = A_ADD_IMM(6, 6, 4); pc += 4;
    *c++ = A_MOV_IMM(0, 3); pc += 4;
    *c++ = A_STR(0, 6, 0); pc += 4;
    *c++ = A_MOV_IMM(0, 1); pc += 4;
    *c++ = A_MOV_IMM(1, 0x38); pc += 4;
    *c++ = A_MOV_LSL(1, 1, 20); pc += 4;
    *c++ = A_ADD_IMM(1, 1, 0x070000); pc += 4;
    *c++ = A_ADD_IMM(1, 1, 0x1100); pc += 4;
    *c++ = A_MOV_IMM(2, 0x190); pc += 4;
    *c++ = A_MOV_LSL(2, 2, 4); pc += 4;
    *c++ = A_MOV_IMM(3, 0x190); pc += 4;
    *c++ = A_MOV_LSL(3, 3, 4); pc += 4;
    *c++ = A_ADD_IMM(3, 3, 1); pc += 4;
    *c++ = A_MOV_IMM(4, 0x3F); pc += 4;
    *c++ = A_MOV_LSL(4, 4, 8); pc += 4;
    *c++ = A_ADD_IMM(5, 4, 300); pc += 4;
    *c++ = A_MOV_IMM(12, 8); pc += 4;
    *c++ = A_SWI(8); pc += 4;
    *c++ = A_MOV_IMM(7, 0x5D0); pc += 4;
    *c++ = A_ADD_IMM(7, 7, 8); pc += 4;
    *c++ = A_STR(0, 7, 0); pc += 4;      /* save result */
    /* F04: OS_File 7 append 100 bytes to NEWFILE, then read the directory
     * entry length (expect 400) via adfs_resolve. */
    *c++ = A_MOV_IMM(0, 7); pc += 4;
    *c++ = A_MOV_IMM(1, 0x38); pc += 4;
    *c++ = A_MOV_LSL(1, 1, 20); pc += 4;
    *c++ = A_ADD_IMM(1, 1, 0x070000); pc += 4;
    *c++ = A_ADD_IMM(1, 1, 0x1100); pc += 4;
    *c++ = A_MOV_IMM(2, 0x190); pc += 4;
    *c++ = A_MOV_LSL(2, 2, 4); pc += 4;
    *c++ = A_MOV_REG(3, 2); pc += 4;
    *c++ = A_ADD_IMM(4, 4, 0x40); pc += 4;   /* append src 0x3F40 */
    *c++ = A_ADD_IMM(5, 4, 100); pc += 4;
    *c++ = A_MOV_IMM(12, 8); pc += 4;
    *c++ = A_SWI(8); pc += 4;               /* OS_File 7 */
    *c++ = A_MOV_IMM(7, 0x5E); pc += 4;
    *c++ = A_MOV_LSL(7, 7, 4); pc += 4;
    *c++ = A_STR(0, 7, 0); pc += 4;         /* append result */
    *c++ = A_MOV_IMM(1, 0x38); pc += 4;
    *c++ = A_MOV_LSL(1, 1, 20); pc += 4;
    *c++ = A_ADD_IMM(1, 1, 0x070000); pc += 4;
    *c++ = A_ADD_IMM(1, 1, 0x1100); pc += 4;
    BL_FWD(adfs_resolve_pc);
    *c++ = A_MOV_IMM(7, 0x5E); pc += 4;
    *c++ = A_MOV_LSL(7, 7, 4); pc += 4;
    *c++ = A_ADD_IMM(7, 7, 4); pc += 4;
    *c++ = A_STR(0, 7, 0); pc += 4;         /* resolve status */
    *c++ = A_LDR(0, 8, 18); pc += 4;        /* entry length */
    *c++ = A_MOV_IMM(7, 0x5E); pc += 4;
    *c++ = A_MOV_LSL(7, 7, 4); pc += 4;
    *c++ = A_ADD_IMM(7, 7, 8); pc += 4;
    *c++ = A_STR(0, 7, 0); pc += 4;         /* length after append */
    *c++ = A_MOV_IMM(8, 0); pc += 4;      /* handle */
    *c++ = A_MOV_IMM(7, 0); pc += 4;      /* checkpoints matched */
    *c++ = A_MOV_IMM(9, 0); pc += 4;      /* mismatch flag */
    *c++ = A_CMP_IMM(0, 1); pc += 4;
    int i_ms_fail = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    /* Open NEWFILE for read-back. */
    *c++ = A_MOV_IMM(0, 0x40); pc += 4;
    *c++ = A_MOV_IMM(1, 0x38); pc += 4;
    *c++ = A_MOV_LSL(1, 1, 20); pc += 4;
    *c++ = A_ADD_IMM(1, 1, 0x070000); pc += 4;
    *c++ = A_ADD_IMM(1, 1, 0x1100); pc += 4;
    *c++ = A_MOV_IMM(12, 13); pc += 4;
    *c++ = A_SWI(13); pc += 4;
    *c++ = A_MOV_REG(8, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 0); pc += 4;
    int i_ms_open_fail = (int)(c - rom); *c++ = A_BLE(pc, 0); pc += 4;
    {
        static const int ms_positions[] = { 0, 1, 127, 254, 255, 256, 299 };
        for (unsigned msi = 0; msi < sizeof ms_positions / sizeof ms_positions[0]; msi++) {
            int pos = ms_positions[msi];
            *c++ = A_MOV_REG(0, 8);            pc += 4;
            *c++ = A_MOV_IMM(1, 3);            pc += 4;
            if (pos == 299) {
                *c++ = A_MOV_IMM(2, 300);      pc += 4;
                *c++ = A_SUB_IMM(2, 2, 1);     pc += 4;
            } else {
                *c++ = A_MOV_IMM(2, (uint32_t)pos); pc += 4;
            }
            *c++ = A_MOV_IMM(12, 9);           pc += 4;
            *c++ = A_SWI(9);                   pc += 4;   /* OS_Args set position */
            *c++ = A_MOV_REG(0, 8);            pc += 4;
            *c++ = A_MOV_IMM(12, 10);          pc += 4;
            *c++ = A_SWI(10);                  pc += 4;   /* OS_BGet */
            *c++ = A_MOV_IMM(10, (uint32_t)(pos & 0xFF)); pc += 4;
            *c++ = A_CMP_R(0, 10);             pc += 4;
            int i_ms_bad = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
            *c++ = A_ADD_IMM(7, 7, 1);         pc += 4;
            int i_ms_next = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
            uint32_t ms_bad_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
            *c++ = A_MOV_IMM(9, 1);            pc += 4;
            uint32_t ms_next_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
            rom[i_ms_bad] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_ms_bad * 4, ms_bad_pc);
            rom[i_ms_next] = A_B(ROM_BASE_ADDR + (uint32_t)i_ms_next * 4, ms_next_pc);
        }
    }
    /* Close the handle. */
    *c++ = A_MOV_IMM(0, 0); pc += 4;
    *c++ = A_MOV_REG(1, 8); pc += 4;
    *c++ = A_MOV_IMM(12, 13); pc += 4;
    *c++ = A_SWI(13); pc += 4;
    int i_ms_closed = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t ms_fail_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(8, 0); pc += 4;
    *c++ = A_MOV_IMM(7, 0); pc += 4;
    *c++ = A_MOV_IMM(9, 1); pc += 4;
    uint32_t ms_closed_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(6, 0x5D0); pc += 4;
    *c++ = A_ADD_IMM(6, 6, 0x18); pc += 4;
    *c++ = A_STR(7, 6, 0); pc += 4;      /* matched count */
    *c++ = A_MOV_IMM(6, 0x5D0); pc += 4;
    *c++ = A_ADD_IMM(6, 6, 0xC); pc += 4;
    *c++ = A_STR(9, 6, 0); pc += 4;      /* mismatch flag */
    /* Delete NEWFILE. */
    *c++ = A_MOV_IMM(0, 6); pc += 4;
    *c++ = A_MOV_IMM(1, 0x38); pc += 4;
    *c++ = A_MOV_LSL(1, 1, 20); pc += 4;
    *c++ = A_ADD_IMM(1, 1, 0x070000); pc += 4;
    *c++ = A_ADD_IMM(1, 1, 0x1100); pc += 4;
    *c++ = A_MOV_IMM(12, 8); pc += 4;
    *c++ = A_SWI(8); pc += 4;
    *c++ = A_MOV_IMM(6, 0x5D0); pc += 4;
    *c++ = A_ADD_IMM(6, 6, 0x1C); pc += 4;
    *c++ = A_STR(0, 6, 0); pc += 4;      /* delete result */
    /* Confirm the name no longer resolves. */
    *c++ = A_MOV_IMM(0, 0x40); pc += 4;
    *c++ = A_MOV_IMM(1, 0x38); pc += 4;
    *c++ = A_MOV_LSL(1, 1, 20); pc += 4;
    *c++ = A_ADD_IMM(1, 1, 0x070000); pc += 4;
    *c++ = A_ADD_IMM(1, 1, 0x1100); pc += 4;
    *c++ = A_MOV_IMM(12, 13); pc += 4;
    *c++ = A_SWI(13); pc += 4;
    *c++ = A_MOV_IMM(6, 0x5D0); pc += 4;
    *c++ = A_ADD_IMM(6, 6, 0x14); pc += 4;
    *c++ = A_STR(0, 6, 0); pc += 4;      /* gone check */
    /* Refresh the free total after the save/delete round trip. */
    *c++ = A_MOV_IMM(0, 0x38); pc += 4;
    *c++ = A_MOV_LSL(0, 0, 20); pc += 4;
    *c++ = A_ADD_IMM(0, 0, 0x070000); pc += 4;
    *c++ = A_ADD_IMM(0, 0, 0x1100); pc += 4;
    *c++ = A_ADD_IMM(0, 0, 0x0020); pc += 4;
    *c++ = A_MOV_IMM(12, 5); pc += 4;
    *c++ = A_SWI(5); pc += 4;
    uint32_t ms_skip_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    rom[i_ms_skip] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_ms_skip * 4, ms_skip_pc);
    rom[i_ms_fill] = A_BLT(ROM_BASE_ADDR + (uint32_t)i_ms_fill * 4, ms_fill);
    rom[i_ms_fail] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_ms_fail * 4, ms_fail_pc);
    rom[i_ms_open_fail] = A_BLE(ROM_BASE_ADDR + (uint32_t)i_ms_open_fail * 4, ms_fail_pc);
    rom[i_ms_closed] = A_B(ROM_BASE_ADDR + (uint32_t)i_ms_closed * 4, ms_closed_pc);

    /* Wildcard probe: OS_File 0 on "!*" (save/restore metadata markers). */
    *c++ = A_MOV_IMM(5, 0x05); pc += 4;
    *c++ = A_MOV_LSL(5, 5, 8); pc += 4;
    *c++ = A_ADD_IMM(5, 5, 0x40); pc += 4;
    *c++ = A_LDR(0, 5, 0); pc += 4;
    *c++ = A_MOV_IMM(6, 0x1B); pc += 4;
    *c++ = A_MOV_LSL(6, 6, 8); pc += 4;
    *c++ = A_ADD_IMM(6, 6, 0xB0); pc += 4;
    *c++ = A_STR(0, 6, 0); pc += 4;
    *c++ = A_MOV_IMM(5, 0x05); pc += 4;
    *c++ = A_MOV_LSL(5, 5, 8); pc += 4;
    *c++ = A_ADD_IMM(5, 5, 0x50); pc += 4;
    *c++ = A_LDR(0, 5, 0); pc += 4;
    *c++ = A_MOV_IMM(6, 0x1B); pc += 4;
    *c++ = A_MOV_LSL(6, 6, 8); pc += 4;
    *c++ = A_ADD_IMM(6, 6, 0xB4); pc += 4;
    *c++ = A_STR(0, 6, 0); pc += 4;
    *c++ = A_MOV_IMM(5, 0x05); pc += 4;
    *c++ = A_MOV_LSL(5, 5, 8); pc += 4;
    *c++ = A_ADD_IMM(5, 5, 0x60); pc += 4;
    *c++ = A_LDR(0, 5, 0); pc += 4;
    *c++ = A_MOV_IMM(6, 0x1B); pc += 4;
    *c++ = A_MOV_LSL(6, 6, 8); pc += 4;
    *c++ = A_ADD_IMM(6, 6, 0xB8); pc += 4;
    *c++ = A_STR(0, 6, 0); pc += 4;
    *c++ = A_MOV_IMM(5, 0x05); pc += 4;
    *c++ = A_MOV_LSL(5, 5, 8); pc += 4;
    *c++ = A_ADD_IMM(5, 5, 0x80); pc += 4;
    *c++ = A_LDR(0, 5, 0); pc += 4;
    *c++ = A_MOV_IMM(6, 0x1B); pc += 4;
    *c++ = A_MOV_LSL(6, 6, 8); pc += 4;
    *c++ = A_ADD_IMM(6, 6, 0xBC); pc += 4;
    *c++ = A_STR(0, 6, 0); pc += 4;
    *c++ = A_MOV_IMM(5, 0x05); pc += 4;
    *c++ = A_MOV_LSL(5, 5, 8); pc += 4;
    *c++ = A_ADD_IMM(5, 5, 0xC0); pc += 4;
    *c++ = A_LDR(0, 5, 0); pc += 4;
    *c++ = A_MOV_IMM(6, 0x1B); pc += 4;
    *c++ = A_MOV_LSL(6, 6, 8); pc += 4;
    *c++ = A_ADD_IMM(6, 6, 0xC0); pc += 4;
    *c++ = A_STR(0, 6, 0); pc += 4;
    *c++ = A_MOV_IMM(0, 0); pc += 4;
    *c++ = A_MOV_IMM(1, 0x38); pc += 4;
    *c++ = A_MOV_LSL(1, 1, 20); pc += 4;
    *c++ = A_ADD_IMM(1, 1, 0x070000); pc += 4;
    *c++ = A_ADD_IMM(1, 1, 0x1100); pc += 4;
    *c++ = A_ADD_IMM(1, 1, 0x0030); pc += 4;
    *c++ = A_MOV_IMM(12, 8); pc += 4;
    *c++ = A_SWI(8); pc += 4;
    *c++ = A_MOV_IMM(6, 0x1B); pc += 4;
    *c++ = A_MOV_LSL(6, 6, 8); pc += 4;
    *c++ = A_ADD_IMM(6, 6, 0xA0); pc += 4;
    *c++ = A_STR(0, 6, 0); pc += 4;
    *c++ = A_MOV_IMM(5, 0x05); pc += 4;
    *c++ = A_MOV_LSL(5, 5, 8); pc += 4;
    *c++ = A_ADD_IMM(5, 5, 0x80); pc += 4;
    *c++ = A_LDR(0, 5, 0); pc += 4;
    *c++ = A_MOV_IMM(6, 0x1B); pc += 4;
    *c++ = A_MOV_LSL(6, 6, 8); pc += 4;
    *c++ = A_ADD_IMM(6, 6, 0xA4); pc += 4;
    *c++ = A_STR(0, 6, 0); pc += 4;
    *c++ = A_MOV_IMM(5, 0x05); pc += 4;
    *c++ = A_MOV_LSL(5, 5, 8); pc += 4;
    *c++ = A_ADD_IMM(5, 5, 0xC0); pc += 4;
    *c++ = A_LDR(0, 5, 0); pc += 4;
    *c++ = A_MOV_IMM(6, 0x1B); pc += 4;
    *c++ = A_MOV_LSL(6, 6, 8); pc += 4;
    *c++ = A_ADD_IMM(6, 6, 0xA8); pc += 4;
    *c++ = A_STR(0, 6, 0); pc += 4;
    *c++ = A_MOV_IMM(6, 0x1B); pc += 4;
    *c++ = A_MOV_LSL(6, 6, 8); pc += 4;
    *c++ = A_ADD_IMM(6, 6, 0xB0); pc += 4;
    *c++ = A_LDR(0, 6, 0); pc += 4;
    *c++ = A_MOV_IMM(5, 0x05); pc += 4;
    *c++ = A_MOV_LSL(5, 5, 8); pc += 4;
    *c++ = A_ADD_IMM(5, 5, 0x40); pc += 4;
    *c++ = A_STR(0, 5, 0); pc += 4;
    *c++ = A_MOV_IMM(6, 0x1B); pc += 4;
    *c++ = A_MOV_LSL(6, 6, 8); pc += 4;
    *c++ = A_ADD_IMM(6, 6, 0xB4); pc += 4;
    *c++ = A_LDR(0, 6, 0); pc += 4;
    *c++ = A_MOV_IMM(5, 0x05); pc += 4;
    *c++ = A_MOV_LSL(5, 5, 8); pc += 4;
    *c++ = A_ADD_IMM(5, 5, 0x50); pc += 4;
    *c++ = A_STR(0, 5, 0); pc += 4;
    *c++ = A_MOV_IMM(6, 0x1B); pc += 4;
    *c++ = A_MOV_LSL(6, 6, 8); pc += 4;
    *c++ = A_ADD_IMM(6, 6, 0xB8); pc += 4;
    *c++ = A_LDR(0, 6, 0); pc += 4;
    *c++ = A_MOV_IMM(5, 0x05); pc += 4;
    *c++ = A_MOV_LSL(5, 5, 8); pc += 4;
    *c++ = A_ADD_IMM(5, 5, 0x60); pc += 4;
    *c++ = A_STR(0, 5, 0); pc += 4;
    *c++ = A_MOV_IMM(6, 0x1B); pc += 4;
    *c++ = A_MOV_LSL(6, 6, 8); pc += 4;
    *c++ = A_ADD_IMM(6, 6, 0xBC); pc += 4;
    *c++ = A_LDR(0, 6, 0); pc += 4;
    *c++ = A_MOV_IMM(5, 0x05); pc += 4;
    *c++ = A_MOV_LSL(5, 5, 8); pc += 4;
    *c++ = A_ADD_IMM(5, 5, 0x80); pc += 4;
    *c++ = A_STR(0, 5, 0); pc += 4;
    *c++ = A_MOV_IMM(6, 0x1B); pc += 4;
    *c++ = A_MOV_LSL(6, 6, 8); pc += 4;
    *c++ = A_ADD_IMM(6, 6, 0xC0); pc += 4;
    *c++ = A_LDR(0, 6, 0); pc += 4;
    *c++ = A_MOV_IMM(5, 0x05); pc += 4;
    *c++ = A_MOV_LSL(5, 5, 8); pc += 4;
    *c++ = A_ADD_IMM(5, 5, 0xC0); pc += 4;
    *c++ = A_STR(0, 5, 0); pc += 4;


    *c++ = A_MOV_IMM(0, 0);         pc += 4;
    *c++ = A_MOV_IMM(1, 0x38);      pc += 4;
    *c++ = A_MOV_LSL(1, 1, 20);     pc += 4;
    *c++ = A_ADD_IMM(1, 1, R2_FS_NAME_OFF & 0xFF0000u); pc += 4;
    *c++ = A_ADD_IMM(1, 1, R2_FS_NAME_OFF & 0xFF00u);   pc += 4;
    *c++ = A_ADD_IMM(1, 1, R2_FS_NAME_OFF & 0xFFu);     pc += 4;
    *c++ = A_MOV_IMM(12, 29);       pc += 4;
    *c++ = A_SWI(29);               pc += 4;   /* reselect ResourceFS */


    /* Error probes: missing file metadata, failed open, unknown command. */
    *c++ = A_MOV_IMM(0, 0);         pc += 4;
    *c++ = A_MOV_IMM(1, 0x38);      pc += 4;
    *c++ = A_MOV_LSL(1, 1, 20);     pc += 4;
    *c++ = A_ADD_IMM(1, 1, R2_MISSING_NAME_OFF & 0xFF0000u); pc += 4;
    *c++ = A_ADD_IMM(1, 1, R2_MISSING_NAME_OFF & 0xFF00u);   pc += 4;
    *c++ = A_ADD_IMM(1, 1, R2_MISSING_NAME_OFF & 0xFFu);     pc += 4;
    *c++ = A_MOV_IMM(12, 8);        pc += 4;
    *c++ = A_SWI(8);                pc += 4;   /* OS_File missing */
    *c++ = A_MOV_IMM(4, 0x1A);      pc += 4;
    *c++ = A_MOV_LSL(4, 4, 8);      pc += 4;
    *c++ = A_LDR(5, 4, 0);          pc += 4;
    *c++ = A_STR(5, 4, 0x20);      pc += 4;
    *c++ = A_LDR(5, 4, 24);         pc += 4;
    *c++ = A_STR(5, 4, 0x30);     pc += 4;

    *c++ = A_MOV_IMM(0, 0x40);      pc += 4;
    *c++ = A_MOV_IMM(1, 0x38);      pc += 4;
    *c++ = A_MOV_LSL(1, 1, 20);     pc += 4;
    *c++ = A_ADD_IMM(1, 1, R2_MISSING_NAME_OFF & 0xFF0000u); pc += 4;
    *c++ = A_ADD_IMM(1, 1, R2_MISSING_NAME_OFF & 0xFF00u);   pc += 4;
    *c++ = A_ADD_IMM(1, 1, R2_MISSING_NAME_OFF & 0xFFu);     pc += 4;
    *c++ = A_MOV_IMM(12, 13);       pc += 4;
    *c++ = A_SWI(13);               pc += 4;   /* OS_Find missing */
    *c++ = A_MOV_IMM(4, 0x1A);      pc += 4;
    *c++ = A_MOV_LSL(4, 4, 8);      pc += 4;
    *c++ = A_LDR(5, 4, 0);          pc += 4;
    *c++ = A_STR(5, 4, 0x24);      pc += 4;
    *c++ = A_LDR(5, 4, 24);         pc += 4;
    *c++ = A_STR(5, 4, 0x34);     pc += 4;

    *c++ = A_MOV_IMM(0, 0x38);      pc += 4;
    *c++ = A_MOV_LSL(0, 0, 20);     pc += 4;
    *c++ = A_ADD_IMM(0, 0, R2_UNKNOWN_CMD_OFF & 0xFF0000u); pc += 4;
    *c++ = A_ADD_IMM(0, 0, R2_UNKNOWN_CMD_OFF & 0xFF00u);   pc += 4;
    *c++ = A_ADD_IMM(0, 0, R2_UNKNOWN_CMD_OFF & 0xFFu);     pc += 4;
    *c++ = A_MOV_IMM(12, 5);        pc += 4;
    *c++ = A_SWI(5);                pc += 4;   /* OS_CLI unknown */
    *c++ = A_MOV_IMM(4, 0x1A);      pc += 4;
    *c++ = A_MOV_LSL(4, 4, 8);      pc += 4;
    *c++ = A_LDR(5, 4, 0);          pc += 4;
    *c++ = A_STR(5, 4, 0x28);      pc += 4;
    *c++ = A_LDR(5, 4, 24);         pc += 4;
    *c++ = A_STR(5, 4, 0x38);     pc += 4;

    *c++ = A_MOV_IMM(12, 99);       pc += 4;
    *c++ = A_SWI(99);               pc += 4;   /* unknown SWI */
    *c++ = A_MOV_IMM(4, 0x1A);      pc += 4;
    *c++ = A_MOV_LSL(4, 4, 8);      pc += 4;
    *c++ = A_LDR(5, 4, 0);          pc += 4;
    *c++ = A_STR(5, 4, 0x2C);      pc += 4;
    *c++ = A_LDR(5, 4, 24);         pc += 4;
    *c++ = A_STR(5, 4, 0x3C);     pc += 4;

    *c++ = A_MOV_IMM(4, 0x1A);      pc += 4;
    *c++ = A_MOV_LSL(4, 4, 8);      pc += 4;   /* 0x1A00 */
    *c++ = A_ADD_IMM(4, 4, 0x30);   pc += 4;   /* test error block */
    *c++ = A_MOV_IMM(0, 42);        pc += 4;
    *c++ = A_STR(0, 4, 0);          pc += 4;
    *c++ = A_MOV_IMM(1, 0x38);      pc += 4;
    *c++ = A_MOV_LSL(1, 1, 20);     pc += 4;
    *c++ = A_ADD_IMM(1, 1, R2_ERR_TEST_OFF & 0xFF0000u); pc += 4;
    *c++ = A_ADD_IMM(1, 1, R2_ERR_TEST_OFF & 0xFF00u);   pc += 4;
    *c++ = A_ADD_IMM(1, 1, R2_ERR_TEST_OFF & 0xFFu);     pc += 4;
    *c++ = A_STR(1, 4, 4);          pc += 4;
    *c++ = A_MOV_REG(0, 4);         pc += 4;
    *c++ = A_MOV_IMM(12, 27);       pc += 4;
    *c++ = A_SWI(27);               pc += 4;   /* OS_GenerateError */

    *c++ = A_MOV_IMM(1, 0x4D);      pc += 4;
    *c++ = A_MOV_LSL(1, 1, 24);     pc += 4;
    *c++ = A_MOV_IMM(2, 0x4F);      pc += 4;
    *c++ = A_MOV_LSL(2, 2, 16);     pc += 4;
    *c++ = A_ORR_REG(1, 1, 2);      pc += 4;
    *c++ = A_MOV_IMM(2, 0x44);      pc += 4;
    *c++ = A_MOV_LSL(2, 2, 8);      pc += 4;
    *c++ = A_ORR_REG(1, 1, 2);      pc += 4;
    *c++ = A_ORR_IMM(1, 1, 0x34);   pc += 4;   /* "MOD4" */
    *c++ = A_MOV_IMM(2, 0x64);      pc += 4;
    *c++ = A_STR(1, 2, 0);          pc += 4;

    /* ---- Compaction probe (only with a writable disc) ---- */
    *c++ = A_MOV_IMM(7, 0xB00); pc += 4;
    *c++ = A_ADD_IMM(7, 7, 0x70); pc += 4; /* 0xB70 writable flag */
    *c++ = A_LDR(0, 7, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 0); pc += 4;
    int i_cprobe_skip = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    {
        *c++ = A_MOV_IMM(6, 0x324); pc += 4;   /* re-select ADFS(3) */
        *c++ = A_MOV_IMM(7, 3); pc += 4;
        *c++ = A_STR(7, 6, 0); pc += 4;
        /* snapshot */
        *c++ = A_MOV_IMM(5, 0x1F); pc += 4;
        *c++ = A_MOV_LSL(5, 5, 8); pc += 4;
        *c++ = A_ADD_IMM(5, 5, 0xC0); pc += 4;   /* 0x1FC0 */
        *c++ = A_MOV_IMM(0, 5); pc += 4;
        *c++ = A_MOV_IMM(12, 29); pc += 4;
        *c++ = A_SWI(29); pc += 4;
        *c++ = A_STR(0, 5, 0); pc += 4;
        *c++ = A_STR(1, 5, 4); pc += 4;
        /* own fragmentation: CMPA/CMPB/CMPC 1 sector, delete CMPB */
        *c++ = A_MOV_IMM(1, 0x3F); pc += 4;
        *c++ = A_MOV_LSL(1, 1, 8); pc += 4;
        *c++ = A_MOV_IMM(2, 'A'); pc += 4;
        *c++ = A_MOV_IMM(3, 256); pc += 4;
        uint32_t cprobe_fill = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
        *c++ = A_STRB(2, 1, 0); pc += 4;
        *c++ = A_ADD_IMM(1, 1, 1); pc += 4;
        *c++ = A_SUBS_IMM(3, 3, 1); pc += 4;
        int i_cprobe_fill = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
        /* CMPA */
        *c++ = A_MOV_IMM(0, 1); pc += 4;
        *c++ = A_MOV_IMM(1, 0x38); pc += 4;
        *c++ = A_MOV_LSL(1, 1, 20); pc += 4;
        *c++ = A_ADD_IMM(1, 1, R2_CMPA_OFF & 0xFF0000u); pc += 4;
        *c++ = A_ADD_IMM(1, 1, R2_CMPA_OFF & 0xFF00u); pc += 4;
        *c++ = A_ADD_IMM(1, 1, R2_CMPA_OFF & 0xFFu); pc += 4;
        *c++ = A_MOV_IMM(2, 0); pc += 4;
        *c++ = A_MOV_IMM(3, 0); pc += 4;
        *c++ = A_MOV_IMM(4, 0x3F); pc += 4;
        *c++ = A_MOV_LSL(4, 4, 8); pc += 4;
        *c++ = A_ADD_IMM(5, 4, 256); pc += 4;
        *c++ = A_MOV_IMM(12, 8); pc += 4;
        *c++ = A_SWI(8); pc += 4;
        /* CMPB */
        *c++ = A_MOV_IMM(0, 1); pc += 4;
        *c++ = A_MOV_IMM(1, 0x38); pc += 4;
        *c++ = A_MOV_LSL(1, 1, 20); pc += 4;
        *c++ = A_ADD_IMM(1, 1, R2_CMPB_OFF & 0xFF0000u); pc += 4;
        *c++ = A_ADD_IMM(1, 1, R2_CMPB_OFF & 0xFF00u); pc += 4;
        *c++ = A_ADD_IMM(1, 1, R2_CMPB_OFF & 0xFFu); pc += 4;
        *c++ = A_MOV_IMM(2, 0); pc += 4;
        *c++ = A_MOV_IMM(3, 0); pc += 4;
        *c++ = A_MOV_IMM(4, 0x3F); pc += 4;
        *c++ = A_MOV_LSL(4, 4, 8); pc += 4;
        *c++ = A_ADD_IMM(5, 4, 256); pc += 4;
        *c++ = A_MOV_IMM(12, 8); pc += 4;
        *c++ = A_SWI(8); pc += 4;
        /* CMPC */
        *c++ = A_MOV_IMM(0, 1); pc += 4;
        *c++ = A_MOV_IMM(1, 0x38); pc += 4;
        *c++ = A_MOV_LSL(1, 1, 20); pc += 4;
        *c++ = A_ADD_IMM(1, 1, R2_CMPC_OFF & 0xFF0000u); pc += 4;
        *c++ = A_ADD_IMM(1, 1, R2_CMPC_OFF & 0xFF00u); pc += 4;
        *c++ = A_ADD_IMM(1, 1, R2_CMPC_OFF & 0xFFu); pc += 4;
        *c++ = A_MOV_IMM(2, 0); pc += 4;
        *c++ = A_MOV_IMM(3, 0); pc += 4;
        *c++ = A_MOV_IMM(4, 0x3F); pc += 4;
        *c++ = A_MOV_LSL(4, 4, 8); pc += 4;
        *c++ = A_ADD_IMM(5, 4, 256); pc += 4;
        *c++ = A_MOV_IMM(12, 8); pc += 4;
        *c++ = A_SWI(8); pc += 4;
        /* delete CMPB (OS_File 6) -> 1-sector gap */
        *c++ = A_MOV_IMM(0, 6); pc += 4;
        *c++ = A_MOV_IMM(1, 0x38); pc += 4;
        *c++ = A_MOV_LSL(1, 1, 20); pc += 4;
        *c++ = A_ADD_IMM(1, 1, R2_CMPB_OFF & 0xFF0000u); pc += 4;
        *c++ = A_ADD_IMM(1, 1, R2_CMPB_OFF & 0xFF00u); pc += 4;
        *c++ = A_ADD_IMM(1, 1, R2_CMPB_OFF & 0xFFu); pc += 4;
        *c++ = A_MOV_IMM(12, 8); pc += 4;
        *c++ = A_SWI(8); pc += 4;
        /* largest-fragment distinction: save 173 sectors (total free >=
         * 173 but largest fragment < 173) -> OS_File 1 returns 98. */
        *c++ = A_MOV_IMM(0, 1); pc += 4;
        *c++ = A_MOV_IMM(1, 0x38); pc += 4;
        *c++ = A_MOV_LSL(1, 1, 20); pc += 4;
        *c++ = A_ADD_IMM(1, 1, R2_CMPA_OFF & 0xFF0000u); pc += 4;
        *c++ = A_ADD_IMM(1, 1, R2_CMPA_OFF & 0xFF00u); pc += 4;
        *c++ = A_ADD_IMM(1, 1, R2_CMPA_OFF & 0xFFu); pc += 4;
        *c++ = A_MOV_IMM(2, 0); pc += 4;
        *c++ = A_MOV_IMM(3, 0); pc += 4;
        *c++ = A_MOV_IMM(4, 0x3F); pc += 4;
        *c++ = A_MOV_LSL(4, 4, 8); pc += 4;
        *c++ = A_MOV_IMM(5, 0xAD); pc += 4;
        *c++ = A_MOV_LSL(5, 5, 8); pc += 4;   /* 44288 = 173*256 */
        *c++ = A_ADD_REG(5, 4, 5); pc += 4;
        *c++ = A_MOV_IMM(12, 8); pc += 4;
        *c++ = A_SWI(8); pc += 4;
        *c++ = A_MOV_IMM(6, 0x1F); pc += 4;
        *c++ = A_MOV_LSL(6, 6, 8); pc += 4;
        *c++ = A_ADD_IMM(6, 6, 0xDC); pc += 4;   /* 0x1FDC detection result */
        *c++ = A_STR(0, 6, 0); pc += 4;
        /* snapshot fragmented */
        *c++ = A_MOV_IMM(5, 0x1F); pc += 4;
        *c++ = A_MOV_LSL(5, 5, 8); pc += 4;
        *c++ = A_ADD_IMM(5, 5, 0xC0); pc += 4;
        *c++ = A_MOV_IMM(0, 5); pc += 4;
        *c++ = A_MOV_IMM(12, 29); pc += 4;
        *c++ = A_SWI(29); pc += 4;
        *c++ = A_STR(0, 5, 8); pc += 4;
        *c++ = A_STR(1, 5, 12); pc += 4;
        /* *Compact via OS_CLI (verifies the CLI handler is reachable). */
        *c++ = A_MOV_IMM(0, 0x38); pc += 4;
        *c++ = A_MOV_LSL(0, 0, 20); pc += 4;
        *c++ = A_ADD_IMM(0, 0, 0x070000); pc += 4;
        *c++ = A_ADD_IMM(0, 0, 0x1300); pc += 4;
        *c++ = A_ADD_IMM(0, 0, 0x0058); pc += 4;   /* "COMPACT" */
        *c++ = A_MOV_IMM(12, 5); pc += 4;
        *c++ = A_SWI(5); pc += 4;
        *c++ = A_MOV_IMM(6, 0x1F); pc += 4;
        *c++ = A_MOV_LSL(6, 6, 8); pc += 4;
        *c++ = A_ADD_IMM(6, 6, 0xD0); pc += 4;   /* 0x1FD0 */
        *c++ = A_STR(0, 6, 0); pc += 4;
        /* FSC5 after */
        *c++ = A_MOV_IMM(0, 5); pc += 4;
        *c++ = A_MOV_IMM(12, 29); pc += 4;
        *c++ = A_SWI(29); pc += 4;
        *c++ = A_MOV_IMM(6, 0x1F); pc += 4;
        *c++ = A_MOV_LSL(6, 6, 8); pc += 4;
        *c++ = A_ADD_IMM(6, 6, 0xD4); pc += 4;   /* 0x1FD4 */
        *c++ = A_STR(0, 6, 0); pc += 4;
        *c++ = A_STR(1, 6, 4); pc += 4;
        rom[i_cprobe_fill] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_cprobe_fill * 4, cprobe_fill);
    }
    uint32_t cprobe_skip_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    rom[i_cprobe_skip] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_cprobe_skip * 4, cprobe_skip_pc);

    *c++ = A_SPIN;                  pc += 4;

    module_init_pc[0] = emit_module_init(&c, &pc, R2_MODULE_MSG_OFF);
    module_init_pc[1] = emit_module_init(&c, &pc, R2_MODULE2_MSG_OFF);
    module_init_pc[2] = emit_module_init(&c, &pc, R2_MODULE3_MSG_OFF);
    module_init_pc[3] = emit_module_init(&c, &pc, R2_MODULE4_MSG_OFF);

    /* R200-A04: module service handlers.  PRM convention: R1 = service
     * number, R12 = private word, R13 = full-descending stack; returning
     * R1 = 0 claims the service and stops the chain. */
    uint32_t module_service_handler_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(11, 0xBF);     pc += 4;
    *c++ = A_MOV_LSL(11, 11, 4);    pc += 4;   /* 0xBF0 */
    *c++ = A_LDR(10, 11, 8);        pc += 4;   /* count @0xBF8 */
    *c++ = A_ADD_IMM(10, 10, 1);    pc += 4;
    *c++ = A_STR(10, 11, 8);        pc += 4;
    *c++ = A_STR(1, 11, 12);        pc += 4;   /* last service @0xBFC (pre-claim) */
    *c++ = A_CMP_IMM(1, 0x46);      pc += 4;   /* claim Service_ModeChange */
    int i_m0_noclaim = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_MOV_IMM(11, 1);        pc += 4;
    *c++ = A_MOV_LSL(11, 11, 16);   pc += 4;   /* 0x10000 */
    *c++ = A_ADD_IMM(11, 11, 0x100);pc += 4;   /* 0x10100 */
    *c++ = A_LDR(10, 11, 4);        pc += 4;   /* claim count @0x10104 */
    *c++ = A_ADD_IMM(10, 10, 1);    pc += 4;
    *c++ = A_STR(10, 11, 4);        pc += 4;
    *c++ = A_MOV_IMM(1, 0);         pc += 4;   /* claim: R1 = 0 */
    uint32_t m0_ret = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_REG(15, 14);       pc += 4;
    uint32_t m0_noclaim_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    /* Non-claimed &27: modify R2/R3 to prove later modules see them. */
    *c++ = A_CMP_IMM(1, 0x27);      pc += 4;
    int i_m0_not27 = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_ADD_IMM(2, 2, 1);      pc += 4;
    *c++ = A_MOV_IMM(3, 0xAA);      pc += 4;
    int i_m0_not27_done = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    rom[i_m0_noclaim] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_m0_noclaim * 4, m0_noclaim_pc);
    rom[i_m0_not27] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_m0_not27 * 4, m0_ret);
    rom[i_m0_not27_done] = A_B(ROM_BASE_ADDR + (uint32_t)i_m0_not27_done * 4, m0_ret);

    /* A second module service handler: proves chain order (only reached
     * when nothing earlier claimed the service). */
    uint32_t module1_service_handler_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(11, 1);        pc += 4;
    *c++ = A_MOV_LSL(11, 11, 16);   pc += 4;   /* 0x10000 */
    *c++ = A_ADD_IMM(11, 11, 0x100);pc += 4;   /* 0x10100 */
    *c++ = A_LDR(10, 11, 0);        pc += 4;   /* call count @0x10100 */
    *c++ = A_ADD_IMM(10, 10, 1);    pc += 4;
    *c++ = A_STR(10, 11, 0);        pc += 4;
    *c++ = A_STR(2, 11, 0x28);      pc += 4;   /* R2 received @0x10128 */
    *c++ = A_STR(3, 11, 0x2C);      pc += 4;   /* R3 received @0x1012C */
    *c++ = A_MOV_REG(15, 14);       pc += 4;

    /* R200-A03: real finalisation handlers (+8), recording calls and the
     * order in which the reverse-order finalisation pass reaches them. */
    uint32_t module_finalise0_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(6, 1);         pc += 4;
    *c++ = A_MOV_LSL(6, 6, 16);     pc += 4;   /* 0x10000 */
    *c++ = A_ADD_IMM(6, 6, 0x100);  pc += 4;   /* 0x10100 */
    *c++ = A_LDR(0, 6, 8);          pc += 4;   /* count @0x10108 */
    *c++ = A_ADD_IMM(0, 0, 1);      pc += 4;
    *c++ = A_STR(0, 6, 8);          pc += 4;
    *c++ = A_MOV_IMM(0, 0x10);      pc += 4;   /* module 0 id */
    *c++ = A_STR(0, 6, 16);         pc += 4;   /* last finaliser @0x10110 */
    *c++ = A_MOV_REG(15, 14);       pc += 4;

    uint32_t module_finalise1_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(6, 1);         pc += 4;
    *c++ = A_MOV_LSL(6, 6, 16);     pc += 4;
    *c++ = A_ADD_IMM(6, 6, 0x100);  pc += 4;   /* 0x10100 */
    *c++ = A_LDR(0, 6, 12);         pc += 4;   /* count @0x1010C */
    *c++ = A_ADD_IMM(0, 0, 1);      pc += 4;
    *c++ = A_STR(0, 6, 12);         pc += 4;
    *c++ = A_MOV_IMM(0, 0x11);      pc += 4;   /* module 1 id */
    *c++ = A_STR(0, 6, 16);         pc += 4;   /* last finaliser @0x10110 */
    *c++ = A_MOV_REG(15, 14);       pc += 4;

    servicecall_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    /* Keep r0-r9 live across the chain so a handler's register changes are
     * seen by later modules.  Only the caller's r10-r12/lr are saved, and
     * the dispatcher's own state lives in r10/r11 plus a stack frame. */
    *c++ = A_STMDB(13, 0x5C00u);    pc += 4;   /* caller r10,r11,r12,lr */
    *c++ = A_MOV_REG(10, 1);        pc += 4;   /* service number */
    *c++ = A_MOV_IMM(11, 0x56);     pc += 4;
    *c++ = A_MOV_LSL(11, 11, 4);    pc += 4;
    *c++ = A_ADD_IMM(11, 11, 4);    pc += 4;   /* 0x564 */
    *c++ = A_LDR(11, 11, 0);        pc += 4;   /* module-list head */
    uint32_t svc_loop = pc;
    *c++ = A_CMP_IMM(11, 0);        pc += 4;
    int i_svc_done = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_LDR(12, 11, 12);       pc += 4;   /* +0C service entry */
    *c++ = A_CMP_IMM(12, 0);        pc += 4;
    int i_svc_next = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_MOV_REG(1, 10);        pc += 4;   /* R1 = service number */
    *c++ = A_STMDB(13, 0x1C00u);    pc += 4;   /* save r10,r11,r12 (handler) */
    *c++ = A_MOV_REG(12, 11);       pc += 4;   /* R12 = private word */
    *c++ = A_MOV_REG(14, 15);       pc += 4;   /* lr = return address */
    *c++ = A_LDR(15, 13, 8);        pc += 4;   /* jump to stacked handler */
    *c++ = A_CMP_IMM(1, 0);         pc += 4;
    int i_svc_claimed = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_LDR(10, 13, 0);        pc += 4;   /* restore service number */
    *c++ = A_LDR(11, 13, 4);        pc += 4;   /* restore module pointer */
    *c++ = A_ADD_IMM(13, 13, 12);   pc += 4;   /* pop state */
    uint32_t svc_next = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_LDR(11, 11, 0);        pc += 4;   /* next module */
    *c++ = A_B(pc, svc_loop);       pc += 4;
    uint32_t svc_claimed = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_ADD_IMM(13, 13, 12);   pc += 4;   /* pop state */
    uint32_t svc_done = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_LDMIA(13, 0x5C00u);    pc += 4;
    *c++ = A_MOV_REG(15, 14);       pc += 4;
    /* Shared BL trampoline used by the finalisation pass: r8 = target. */
    uint32_t svc_trampoline_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_REG(15, 8);        pc += 4;
    /* SWI &30 entry: the SWI dispatcher jumps (MOV pc,r9) to a handler and
     * expects it to finish at done_pc, which restores r4-r10/lr and returns
     * from the exception.  Call the direct dispatcher, then exit via done_pc. */
    uint32_t servicecall_swi_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_BL(pc, servicecall_pc); pc += 4;
    int i_svc_swi_done = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;  /* patched -> done_pc */
    rom[i_svc_done] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_svc_done * 4, svc_done);
    rom[i_svc_next] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_svc_next * 4, svc_next);
    rom[i_svc_claimed] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_svc_claimed * 4, svc_claimed);
    rom[i_fin_call] = A_BL(ROM_BASE_ADDR + (uint32_t)i_fin_call * 4, svc_trampoline_pc);


    /* RESOURCEFS module command: *RESOURCES */
    uint32_t command_handler_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_STMDB(13, 0x4000u);    pc += 4;
    *c++ = A_MOV_IMM(4, 0x38);      pc += 4;
    *c++ = A_MOV_LSL(4, 4, 20);     pc += 4;
    *c++ = A_ADD_IMM(4, 4, R2_MODULE4_CMD_MSG_OFF & 0xFF0000u); pc += 4;
    *c++ = A_ADD_IMM(4, 4, R2_MODULE4_CMD_MSG_OFF & 0xFF00u);   pc += 4;
    *c++ = A_ADD_IMM(4, 4, R2_MODULE4_CMD_MSG_OFF & 0xFFu);     pc += 4;
    *c++ = A_MOV_REG(0, 4);         pc += 4;
    *c++ = A_MOV_IMM(12, 1);        pc += 4;
    *c++ = A_SWI(1);                pc += 4;
    *c++ = A_MOV_IMM(12, 3);        pc += 4;
    *c++ = A_SWI(3);                pc += 4;
    *c++ = A_MOV_IMM(1, 1);         pc += 4;
    *c++ = A_MOV_IMM(2, 0x88);      pc += 4;
    *c++ = A_STR(1, 2, 0);          pc += 4;
    *c++ = A_LDMIA(13, 0x4000u);    pc += 4;
    *c++ = A_MOV_REG(15, 14);       pc += 4;

    /* RESOURCEFS module command: *MOUNTS lists the mounted FS names. */
    uint32_t mounts_handler_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_STMDB(13, 0x4030u);    pc += 4;   /* r4, r5, lr */
    *c++ = A_MOV_IMM(4, 0x338);     pc += 4;
    *c++ = A_LDR(4, 4, 0);          pc += 4;   /* RAM mount table */
    *c++ = A_MOV_IMM(5, 0x33C);     pc += 4;
    *c++ = A_LDR(5, 5, 0);          pc += 4;   /* count */
    *c++ = A_MOV_REG(6, 5);         pc += 4;   /* remember count */
    uint32_t mounts_loop = pc;
    *c++ = A_CMP_IMM(5, 0);         pc += 4;
    int i_mounts_done = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_LDR(0, 4, 4);          pc += 4;   /* FS name */
    *c++ = A_MOV_IMM(12, 1);        pc += 4;
    *c++ = A_SWI(1);                pc += 4;
    *c++ = A_MOV_IMM(12, 3);        pc += 4;
    *c++ = A_SWI(3);                pc += 4;
    *c++ = A_ADD_IMM(4, 4, 16);     pc += 4;
    *c++ = A_SUB_IMM(5, 5, 1);      pc += 4;
    *c++ = A_B(pc, mounts_loop);    pc += 4;
    uint32_t mounts_done_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(1, 1);         pc += 4;
    *c++ = A_MOV_IMM(2, 0x364);     pc += 4;
    *c++ = A_STR(1, 2, 0);          pc += 4;
    *c++ = A_MOV_IMM(2, 0x3B0);     pc += 4;
    *c++ = A_STR(6, 2, 0);          pc += 4;   /* mounted-FS count */
    *c++ = A_LDMIA(13, 0x4030u);    pc += 4;
    *c++ = A_MOV_REG(15, 14);       pc += 4;
    rom[i_mounts_done] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_mounts_done * 4, mounts_done_pc);

    /* RESOURCEFS module command: *CAT (list resource names) */
    uint32_t cat_handler_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_STMDB(13, 0x4000u);    pc += 4;
    *c++ = A_MOV_IMM(4, 0x38);      pc += 4;
    *c++ = A_MOV_LSL(4, 4, 20);     pc += 4;
    *c++ = A_ADD_IMM(4, 4, R2_RESOURCE_TABLE_OFF & 0xFF0000u); pc += 4;
    *c++ = A_ADD_IMM(4, 4, R2_RESOURCE_TABLE_OFF & 0xFF00u);   pc += 4;
    *c++ = A_ADD_IMM(4, 4, R2_RESOURCE_TABLE_OFF & 0xFFu);     pc += 4;
    *c++ = A_MOV_IMM(5, 0);         pc += 4;   /* count */
    uint32_t cat_loop = pc;
    *c++ = A_LDR(0, 4, 0);          pc += 4;
    *c++ = A_CMP_IMM(0, 0);         pc += 4;
    int i_cat_done = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_MOV_IMM(12, 1);        pc += 4;
    *c++ = A_SWI(1);                pc += 4;   /* OS_WriteS */
    *c++ = A_MOV_IMM(12, 3);        pc += 4;
    *c++ = A_SWI(3);                pc += 4;   /* OS_NewLine */
    *c++ = A_ADD_IMM(5, 5, 1);      pc += 4;
    *c++ = A_ADD_IMM(4, 4, 12);     pc += 4;
    *c++ = A_B(pc, cat_loop);       pc += 4;
    uint32_t cat_done_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(2, 0x368);     pc += 4;
    *c++ = A_STR(5, 2, 0);          pc += 4;   /* listed count */
    *c++ = A_LDMIA(13, 0x4000u);    pc += 4;
    *c++ = A_MOV_REG(15, 14);       pc += 4;
    rom[i_cat_done] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_cat_done * 4, cat_done_pc);

    /* RESOURCEFS module command: *HELP (list command names) */
    uint32_t help_handler_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_STMDB(13, 0x4030u);    pc += 4;
    *c++ = A_MOV_IMM(4, 0x38);      pc += 4;
    *c++ = A_MOV_LSL(4, 4, 20);     pc += 4;
    *c++ = A_ADD_IMM(4, 4, R2_MODULE4_CMD_TABLE_OFF & 0xFF0000u); pc += 4;
    *c++ = A_ADD_IMM(4, 4, R2_MODULE4_CMD_TABLE_OFF & 0xFF00u);   pc += 4;
    *c++ = A_ADD_IMM(4, 4, R2_MODULE4_CMD_TABLE_OFF & 0xFFu);     pc += 4;
    *c++ = A_MOV_IMM(5, 0);         pc += 4;
    uint32_t help_loop = pc;
    *c++ = A_LDR(0, 4, 0);          pc += 4;
    *c++ = A_CMP_IMM(0, 0);         pc += 4;
    int i_help_done = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_MOV_IMM(12, 1);        pc += 4;
    *c++ = A_SWI(1);                pc += 4;
    *c++ = A_MOV_IMM(12, 3);        pc += 4;
    *c++ = A_SWI(3);                pc += 4;
    *c++ = A_ADD_IMM(5, 5, 1);      pc += 4;
    *c++ = A_ADD_IMM(4, 4, 12);     pc += 4;
    *c++ = A_B(pc, help_loop);      pc += 4;
    uint32_t help_done_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(2, 0x3A8);     pc += 4;
    *c++ = A_STR(5, 2, 0);          pc += 4;
    *c++ = A_LDMIA(13, 0x4030u);    pc += 4;
    *c++ = A_MOV_REG(15, 14);       pc += 4;
    rom[i_help_done] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_help_done * 4, help_done_pc);

    uint32_t cli_desktop_pc;          /* forward: *DESKTOP handler */
    int i_cli_dskip[8];               /* BNE/B fall-through to *FREE check */
    int i_cli_dend1, i_cli_dend2;     /* end-of-word branches to *DESKTOP */
    int i_cli_desk_done;              /* handler exit branch */
    uint32_t cli_free_start;
    uint32_t cli_matcher_start;
    uint32_t cli_g_start;            /* SET/ALIAS/KEY/ERROR chain start */
    uint32_t g_next[4];               /* fall-through after each G matcher */
    int i_g_skip[4][9] = {{0}};       /* per-char BNE + final B */
    int i_g_hit[4][2];                /* word-end BEQ branches to handlers */
    uint32_t cli_set_pc, cli_noop_pc, cli_error_pc;   /* forward handlers */
    int i_noop_done, i_err_done, i_set_jmp;           /* handler exit patches */
    /* *DESKTOP handler (R200-H07 stub): set the desktop-mode flag at 0x16D0,
     * clear the screen (VDU 12) and print the desktop shell banner.  The
     * supervisor prompt loop then reprints its prompt as "Desk> ". */
    cli_desktop_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(3, 0x16);       pc += 4;
    *c++ = A_MOV_LSL(3, 3, 8);       pc += 4;
    *c++ = A_ADD_IMM(3, 3, 0xD0);    pc += 4;   /* 0x16D0 desktop-mode flag */
    *c++ = A_MOV_IMM(0, 1);          pc += 4;
    *c++ = A_STRB(0, 3, 0);          pc += 4;
    *c++ = A_MOV_IMM(0, 0x38);       pc += 4;
    *c++ = A_MOV_LSL(0, 0, 20);      pc += 4;
    *c++ = A_ADD_IMM(0, 0, R2_DESKTOP_BANNER_OFF & 0xFF0000u); pc += 4;
    *c++ = A_ADD_IMM(0, 0, R2_DESKTOP_BANNER_OFF & 0xFF00u);   pc += 4;
    *c++ = A_ADD_IMM(0, 0, R2_DESKTOP_BANNER_OFF & 0xFFu);     pc += 4;
    *c++ = A_MOV_IMM(12, 1);         pc += 4;
    *c++ = A_SWI(1);                 pc += 4;   /* OS_WriteS banner */
    *c++ = A_MOV_IMM(12, 3);         pc += 4;
    *c++ = A_SWI(3);                 pc += 4;   /* OS_NewLine */
    i_cli_desk_done = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;

    /* SWI vector handler: decode the SWI instruction, record it, dispatch
     * OS_WriteC (0), OS_WriteS/Write0 (1/2) and OS_NewLine (3). */
    uint32_t canon_pc;
    uint32_t adfs_read_pc;
    uint32_t adfs_write_pc;
    uint32_t adfs_free_pc;
    uint32_t adfs_write_dir_pc;   /* forward */
    uint32_t raise_err_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(2, 0x1A);       pc += 4;
    *c++ = A_MOV_LSL(2, 2, 8);       pc += 4;   /* 0x1A00 error block */
    *c++ = A_STR(0, 2, 0);           pc += 4;   /* errno */
    *c++ = A_STR(1, 2, 4);           pc += 4;   /* message */
    *c++ = A_LDR(3, 2, 8);           pc += 4;
    *c++ = A_ADD_IMM(3, 3, 1);       pc += 4;
    *c++ = A_STR(3, 2, 8);           pc += 4;   /* raise count */
    *c++ = A_MOV_IMM(3, 0x58);       pc += 4;
    *c++ = A_LDR(3, 3, 0);           pc += 4;
    *c++ = A_STR(3, 2, 24);          pc += 4;   /* raising SWI (diagnostic) */
    /* R200-A06 tail: if an error handler is installed (env slot 6 at
     * 0x17E8), call it with R0 = error block.  (PRM enters it in user mode;
     * this 26-bit image keeps SVC mode - documented deviation.) */
    *c++ = A_MOV_IMM(3, 0x17);       pc += 4;
    *c++ = A_MOV_LSL(3, 3, 8);       pc += 4;
    *c++ = A_ADD_IMM(3, 3, 0xE8);    pc += 4;   /* 0x17E8 */
    *c++ = A_LDR(3, 3, 0);           pc += 4;   /* handler */
    *c++ = A_CMP_IMM(3, 0);          pc += 4;
    int i_re_noh = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_STMDB(13, 0x4000u);     pc += 4;   /* save lr */
    *c++ = A_MOV_REG(0, 2);          pc += 4;   /* r0 = error block */
    *c++ = A_MOV_REG(14, 15);        pc += 4;   /* lr = return address */
    *c++ = A_MOV_REG(15, 3);         pc += 4;   /* call handler */
    *c++ = A_LDMIA(13, 0x4000u);     pc += 4;   /* restore lr */
    uint32_t re_skip_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_REG(0, 2);          pc += 4;   /* return error pointer */
    *c++ = A_MOV_REG(15, 14);        pc += 4;
    /* Default error handler stub: count calls at physical marker 0x158,
     * record the error block pointer at physical marker 0x16C, return.
     * (Markers live at physical 0x02000000+0x100; logical low-RAM writes
     * would be MEMC-remapped to 0x8000+ and stay invisible to the dump.) */
    uint32_t err_handler_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(3, 2);          pc += 4;
    *c++ = A_MOV_LSL(3, 3, 24);      pc += 4;   /* 0x02000000 physical DRAM */
    *c++ = A_ADD_IMM(3, 3, 0x158);   pc += 4;   /* physical marker 0x158 */
    *c++ = A_LDR(5, 3, 0);           pc += 4;
    *c++ = A_ADD_IMM(5, 5, 1);       pc += 4;
    *c++ = A_STR(5, 3, 0);           pc += 4;   /* call count */
    *c++ = A_MOV_IMM(3, 2);          pc += 4;
    *c++ = A_MOV_LSL(3, 3, 24);      pc += 4;
    *c++ = A_ADD_IMM(3, 3, 0x16C);   pc += 4;   /* physical marker 0x16C */
    *c++ = A_STR(0, 3, 0);           pc += 4;   /* error block ptr */
    *c++ = A_MOV_REG(15, 14);        pc += 4;
    /* R200-A06 tail: escape dispatch - call the env slot 9 (escape)
     * handler at 0x180C if installed, R12 = workspace. */
    uint32_t esc_dispatch_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(6, 0x18);       pc += 4;
    *c++ = A_MOV_LSL(6, 6, 8);       pc += 4;   /* 0x1800 */
    *c++ = A_ADD_IMM(6, 6, 0xC);     pc += 4;   /* 0x180C */
    *c++ = A_LDR(7, 6, 0);           pc += 4;   /* handler */
    *c++ = A_CMP_IMM(7, 0);          pc += 4;
    int i_esc_none = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_LDR(12, 6, 4);          pc += 4;   /* R12 = workspace */
    *c++ = A_STMDB(13, 0x4000u);     pc += 4;
    *c++ = A_MOV_REG(14, 15);        pc += 4;
    *c++ = A_MOV_REG(15, 7);         pc += 4;   /* call handler */
    *c++ = A_LDMIA(13, 0x4000u);     pc += 4;
    uint32_t esc_done_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_REG(15, 14);        pc += 4;
    /* Escape handler stub: count at physical 0x1AC, R12 at 0x1B0. */
    uint32_t esc_stub_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(3, 2);          pc += 4;
    *c++ = A_MOV_LSL(3, 3, 24);      pc += 4;
    *c++ = A_ADD_IMM(3, 3, 0x1AC);   pc += 4;
    *c++ = A_LDR(5, 3, 0);           pc += 4;
    *c++ = A_ADD_IMM(5, 5, 1);       pc += 4;
    *c++ = A_STR(5, 3, 0);           pc += 4;
    *c++ = A_MOV_IMM(3, 2);          pc += 4;
    *c++ = A_MOV_LSL(3, 3, 24);      pc += 4;
    *c++ = A_ADD_IMM(3, 3, 0x1B0);   pc += 4;
    *c++ = A_STR(12, 3, 0);          pc += 4;
    *c++ = A_MOV_REG(15, 14);        pc += 4;
    /* *ALIAS / *KEY (R200-G03): accepted no-ops for now. */
    cli_noop_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    i_noop_done = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;

    /* *ERROR (R200-G04): raise a stub error through the shared path. */
    cli_error_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(0, 1);          pc += 4;   /* errno */
    *c++ = A_MOV_IMM(1, 0x38);       pc += 4;
    *c++ = A_MOV_LSL(1, 1, 20);      pc += 4;
    *c++ = A_ADD_IMM(1, 1, R2_ERRSTR2_OFF & 0xFF0000u); pc += 4;
    *c++ = A_ADD_IMM(1, 1, R2_ERRSTR2_OFF & 0xFF00u);   pc += 4;
    *c++ = A_ADD_IMM(1, 1, R2_ERRSTR2_OFF & 0xFFu);     pc += 4;
    *c++ = A_BL(pc, raise_err_pc);  pc += 4;
    i_err_done = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;

    /* *SET name value (R200-G03): parse the args, convert the value with
     * OS_ReadUnsigned, then tail-jump into the OS_SetVarVal handler. */
    cli_set_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_ADD_IMM(4, 4, 3);       pc += 4;   /* skip "set" */
    uint32_t cs_sps1 = pc;
    *c++ = A_LDRB(0, 4, 0);          pc += 4;
    *c++ = A_CMP_IMM(0, 0x20);       pc += 4;
    int i_cs_sp1 = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_B(pc, 0);               pc += 4;   /* not space: name starts here */
    uint32_t cs_name_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_ADD_IMM(4, 4, 1);       pc += 4;
    *c++ = A_B(pc, cs_sps1);         pc += 4;
    uint32_t cs_name_start = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_REG(8, 4);          pc += 4;   /* r8 = name */
    uint32_t cs_scan = pc;
    *c++ = A_LDRB(0, 4, 0);          pc += 4;
    *c++ = A_CMP_IMM(0, 0x20);       pc += 4;
    int i_cs_spc = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 0);          pc += 4;
    int i_cs_nend = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_ADD_IMM(4, 4, 1);       pc += 4;
    *c++ = A_B(pc, cs_scan);         pc += 4;
    uint32_t cs_term_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(0, 0);          pc += 4;
    *c++ = A_STRB(0, 4, 0);          pc += 4;   /* NUL-terminate name */
    *c++ = A_ADD_IMM(4, 4, 1);       pc += 4;
    uint32_t cs_sps2 = pc;
    *c++ = A_LDRB(0, 4, 0);          pc += 4;
    *c++ = A_CMP_IMM(0, 0x20);       pc += 4;
    int i_cs_sp2 = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_B(pc, 0);               pc += 4;
    uint32_t cs_val_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_ADD_IMM(4, 4, 1);       pc += 4;
    *c++ = A_B(pc, cs_sps2);         pc += 4;
    uint32_t cs_val_start = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_REG(9, 4);          pc += 4;   /* r9 = value string */
    *c++ = A_MOV_IMM(0, 10);         pc += 4;   /* base 10 */
    *c++ = A_MOV_REG(1, 9);          pc += 4;
    *c++ = A_MOV_IMM(12, 21);        pc += 4;
    *c++ = A_SWI(21);                pc += 4;   /* OS_ReadUnsigned -> r2 */
    *c++ = A_MOV_REG(0, 8);          pc += 4;   /* name */
    *c++ = A_MOV_REG(1, 2);          pc += 4;   /* value */
    i_set_jmp = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;   /* -> setvar_pc */
    rom[i_cs_sp1] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_cs_sp1 * 4, cs_name_pc);
    rom[i_cs_sp1 + 1] = A_B(ROM_BASE_ADDR + (uint32_t)(i_cs_sp1 + 1) * 4, cs_name_start);
    rom[i_cs_spc] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_cs_spc * 4, cs_term_pc);
    rom[i_cs_nend] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_cs_nend * 4, cs_term_pc);
    rom[i_cs_sp2] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_cs_sp2 * 4, cs_val_pc);
    rom[i_cs_sp2 + 1] = A_B(ROM_BASE_ADDR + (uint32_t)(i_cs_sp2 + 1) * 4, cs_val_start);

    uint32_t swi_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_STMDB(13, 0x47F0u);    pc += 4;   /* save r4-r10, lr */
    *c++ = A_MOV_IMM(4, 0x58);      pc += 4;
    *c++ = A_STR(12, 4, 0);         pc += 4;   /* last SWI */
    *c++ = A_MOV_IMM(4, 0x54);      pc += 4;
    *c++ = A_LDR(5, 4, 0);          pc += 4;
    *c++ = A_ADD_IMM(5, 5, 1);      pc += 4;
    *c++ = A_STR(5, 4, 0);          pc += 4;   /* SWI count (r4/r5 are saved) */
    *c++ = A_MOV_IMM(6, 0);          pc += 4;   /* table index */
    /* OS_WriteI+n: SWI &100+n writes the low byte through OS_WriteC. */
    *c++ = A_CMP_IMM(12, 0x100);     pc += 4;
    int i_swi_notwi = (int)(c - rom); *c++ = A_BLT(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(12, 0x200);     pc += 4;
    int i_swi_notwi2 = (int)(c - rom); *c++ = A_BGE(pc, 0); pc += 4;
    *c++ = A_AND_IMM(0, 12, 0xFF);   pc += 4;
    *c++ = A_MOV_IMM(12, 0);         pc += 4;
    *c++ = A_SWI(0);                 pc += 4;
    int i_swi_wid = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t swi_wi_ok_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_CMP_IMM(12, 4);         pc += 4;
    int i_swi_readc = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(12, 44);        pc += 4;
    int i_swi_readesc = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(12, 43);        pc += 4;
    int i_swi_intoff = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(12, 45);        pc += 4;
    int i_swi_inton = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(12, 31);        pc += 4;   /* OS_Claim &1F */
    int i_swi_claim = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(12, 32);        pc += 4;   /* OS_Release &20 */
    int i_swi_release = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(12, 71);        pc += 4;   /* OS_AddToVector &47 */
    int i_swi_addvec = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(12, 40);        pc += 4;   /* OS_ChangeEnvironment &40 */
    int i_swi_cenv = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(12, 59);        pc += 4;   /* OS_CallAfter &3B */
    int i_swi_ca = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(12, 60);        pc += 4;   /* OS_CallEvery &3C */
    int i_swi_ce = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(12, 61);        pc += 4;   /* OS_RemoveTickerEvent &3D */
    int i_swi_rt = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    /* Handle OS_UpCall (SWI &33, slot 16). */
    *c++ = A_CMP_IMM(12, 33);        pc += 4;
    int i_swi_upcall = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_MOV_IMM(7, 0x38);       pc += 4;
    *c++ = A_MOV_LSL(7, 7, 20);      pc += 4;
    *c++ = A_ADD_IMM(7, 7, R2_SWI_TABLE_OFF & 0xFF0000u); pc += 4;
    *c++ = A_ADD_IMM(7, 7, R2_SWI_TABLE_OFF & 0xFF00u);   pc += 4;
    *c++ = A_ADD_IMM(7, 7, R2_SWI_TABLE_OFF & 0xFFu);     pc += 4;
    uint32_t swi_loop = pc;
    *c++ = A_CMP_IMM(6, 25);         pc += 4;
    int i_swi_none = (int)(c - rom); *c++ = A_BGE(pc, 0); pc += 4;
    *c++ = A_MOV_LSL(8, 6, 1);       pc += 4;
    *c++ = A_ADD_REG(8, 8, 6);       pc += 4;
    *c++ = A_MOV_LSL(8, 8, 2);       pc += 4;   /* index * 12 */
    *c++ = A_ADD_REG(8, 8, 7);       pc += 4;
    *c++ = A_LDR(9, 8, 0);           pc += 4;   /* SWI number */
    *c++ = A_CMP_R(9, 12);           pc += 4;
    int i_swi_found = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_ADD_IMM(6, 6, 1);       pc += 4;
    *c++ = A_B(pc, swi_loop);        pc += 4;
    uint32_t swi_found_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(4, 0x384);      pc += 4;
    *c++ = A_LDR(5, 4, 0);           pc += 4;
    *c++ = A_ADD_IMM(5, 5, 1);       pc += 4;
    *c++ = A_STR(5, 4, 0);           pc += 4;   /* matched dispatches */
    *c++ = A_LDR(10, 8, 4);          pc += 4;   /* FS reason or 0xFF */
    *c++ = A_CMP_IMM(10, 0xFF);      pc += 4;
    int i_swi_direct = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    int i_swi_fs = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t swi_direct_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_LDR(9, 8, 8);           pc += 4;
    *c++ = A_MOV_REG(15, 9);         pc += 4;   /* jump to handler */
    uint32_t swi_unknown_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(0, 3);          pc += 4;   /* unknown SWI */
    *c++ = A_MOV_IMM(1, 0x38);       pc += 4;
    *c++ = A_MOV_LSL(1, 1, 20);      pc += 4;
    *c++ = A_ADD_IMM(1, 1, R2_ERR_SWI_OFF & 0xFF0000u); pc += 4;
    *c++ = A_ADD_IMM(1, 1, R2_ERR_SWI_OFF & 0xFF00u);   pc += 4;
    *c++ = A_ADD_IMM(1, 1, R2_ERR_SWI_OFF & 0xFFu);     pc += 4;
    *c++ = A_BL(pc, raise_err_pc);   pc += 4;
    int i_swi_unknown_done = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    rom[i_swi_none] = A_BGE(ROM_BASE_ADDR + (uint32_t)i_swi_none * 4, swi_unknown_pc);
    rom[i_swi_found] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_swi_found * 4, swi_found_pc);
    rom[i_swi_direct] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_swi_direct * 4, swi_direct_pc);

    /* OS_WriteC: draw the caller's r0. */
    uint32_t writec_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    /* VDU parser: 17 (fg), 20 (reset fg), 30 (home), 31 (x,y). */
    *c++ = A_MOV_IMM(3, 0x7D0);      pc += 4;
    *c++ = A_LDR(1, 3, 0);           pc += 4;   /* pending */
    *c++ = A_CMP_IMM(1, 0);          pc += 4;
    int i_wc_normal = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_LDR(2, 3, 8);           pc += 4;   /* parameter count */
    *c++ = A_SUB_REG(2, 2, 1);       pc += 4;   /* index */
    *c++ = A_MOV_LSL(2, 2, 2);       pc += 4;
    *c++ = A_ADD_IMM(2, 2, 0x7D0u);  pc += 4;
    *c++ = A_ADD_IMM(2, 2, 0x0C);    pc += 4;
    *c++ = A_STR(0, 2, 0);           pc += 4;
    *c++ = A_SUB_IMM(1, 1, 1);       pc += 4;
    *c++ = A_STR(1, 3, 0);           pc += 4;
    *c++ = A_CMP_IMM(1, 0);          pc += 4;
    int i_wc_ret1 = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_LDR(1, 3, 4);           pc += 4;   /* code */
    *c++ = A_CMP_IMM(1, 17);         pc += 4;
    int i_wc_ap17 = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(1, 31);         pc += 4;
    int i_wc_ap31 = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(1, 28);         pc += 4;
    int i_wc_ap28 = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(1, 24);         pc += 4;
    int i_wc_ap24 = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(1, 23);         pc += 4;
    int i_wc_ap23 = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(1, 19);         pc += 4;
    int i_wc_ap19 = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    int i_wc_ret2 = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t wc_ap17_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_ADD_IMM(2, 3, 0x0C);    pc += 4;
    *c++ = A_LDR(1, 2, 0);           pc += 4;   /* fg */
    *c++ = A_CMP_IMM(1, 1);          pc += 4;
    int i_wc_17ok = (int)(c - rom); *c++ = A_BLE(pc, 0); pc += 4;
    *c++ = A_MOV_IMM(1, 1);          pc += 4;
    uint32_t wc_17ok_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(2, 0x7C0);      pc += 4;
    *c++ = A_ADD_IMM(2, 2, 4);       pc += 4;
    *c++ = A_STR(1, 2, 0);           pc += 4;
    int i_wc_ret3 = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t wc_ap31_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_ADD_IMM(2, 3, 0x0C);    pc += 4;
    *c++ = A_LDR(4, 2, 0);           pc += 4;   /* x */
    *c++ = A_CMP_IMM(4, 79);         pc += 4;
    int i_wc_xok = (int)(c - rom); *c++ = A_BLE(pc, 0); pc += 4;
    *c++ = A_MOV_IMM(4, 79);         pc += 4;
    uint32_t wc_xok_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_LDR(5, 2, 4);           pc += 4;   /* y */
    *c++ = A_CMP_IMM(5, 31);         pc += 4;
    int i_wc_yok = (int)(c - rom); *c++ = A_BLE(pc, 0); pc += 4;
    *c++ = A_MOV_IMM(5, 31);         pc += 4;
    uint32_t wc_yok_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(2, 0x70);       pc += 4;
    *c++ = A_STRB(4, 2, 0);          pc += 4;
    *c++ = A_MOV_LSL(2, 5, 3);       pc += 4;
    *c++ = A_MOV_IMM(6, 0x74);       pc += 4;
    *c++ = A_STRB(2, 6, 0);          pc += 4;
    *c++ = A_MOV_IMM(3, 0x78);       pc += 4;
    *c++ = A_MOV_LSL(3, 3, 4);       pc += 4;
    *c++ = A_STR(4, 3, 24);          pc += 4;
    *c++ = A_STR(5, 3, 28);          pc += 4;
    int i_wc_ret4 = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t wc_normal_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_CMP_IMM(0, 17);         pc += 4;
    int i_wc_v17 = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 20);         pc += 4;
    int i_wc_v20 = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 30);         pc += 4;
    int i_wc_home = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 31);         pc += 4;
    int i_wc_v31 = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 28);         pc += 4;
    int i_wc_v28 = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 26);         pc += 4;
    int i_wc_v26 = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 8);          pc += 4;
    int i_wc_c8 = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 9);          pc += 4;
    int i_wc_c9 = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 10);         pc += 4;
    int i_wc_c10 = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 11);         pc += 4;
    int i_wc_c11 = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 12);         pc += 4;
    int i_wc_c12 = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 13);         pc += 4;
    int i_wc_c13 = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 127);        pc += 4;
    int i_wc_c127 = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 24);         pc += 4;
    int i_wc_v24 = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 23);         pc += 4;
    int i_wc_v23 = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 19);         pc += 4;
    int i_wc_v19 = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    int i_wc_draw = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t wc_v17_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(1, 1);          pc += 4;
    *c++ = A_STR(1, 3, 0);           pc += 4;
    *c++ = A_STR(1, 3, 8);           pc += 4;
    *c++ = A_MOV_IMM(1, 17);         pc += 4;
    *c++ = A_STR(1, 3, 4);           pc += 4;
    int i_wc_ret5 = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t wc_v31_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(1, 2);          pc += 4;
    *c++ = A_STR(1, 3, 0);           pc += 4;
    *c++ = A_STR(1, 3, 8);           pc += 4;
    *c++ = A_MOV_IMM(1, 31);         pc += 4;
    *c++ = A_STR(1, 3, 4);           pc += 4;
    int i_wc_ret6 = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t wc_v28_arm_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(1, 4);          pc += 4;
    *c++ = A_STR(1, 3, 0);           pc += 4;
    *c++ = A_STR(1, 3, 8);           pc += 4;
    *c++ = A_MOV_IMM(1, 28);         pc += 4;
    *c++ = A_STR(1, 3, 4);           pc += 4;
    int i_wc_ret28arm = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t wc_v24_arm_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(1, 4);          pc += 4;
    *c++ = A_STR(1, 3, 0);           pc += 4;
    *c++ = A_STR(1, 3, 8);           pc += 4;
    *c++ = A_MOV_IMM(1, 24);         pc += 4;
    *c++ = A_STR(1, 3, 4);           pc += 4;
    int i_wc_ret24arm = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t wc_v23_arm_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(1, 9);          pc += 4;
    *c++ = A_STR(1, 3, 0);           pc += 4;
    *c++ = A_STR(1, 3, 8);           pc += 4;
    *c++ = A_MOV_IMM(1, 23);         pc += 4;
    *c++ = A_STR(1, 3, 4);           pc += 4;
    int i_wc_ret23arm = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t wc_v19_arm_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(1, 5);          pc += 4;
    *c++ = A_STR(1, 3, 0);           pc += 4;
    *c++ = A_STR(1, 3, 8);           pc += 4;
    *c++ = A_MOV_IMM(1, 19);         pc += 4;
    *c++ = A_STR(1, 3, 4);           pc += 4;
    int i_wc_ret19arm = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t wc_v20_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(2, 0x7C0);      pc += 4;
    *c++ = A_ADD_IMM(2, 2, 4);       pc += 4;
    *c++ = A_MOV_IMM(1, 1);          pc += 4;
    *c++ = A_STR(1, 2, 0);           pc += 4;
    int i_wc_ret7 = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t wc_home_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(3, 0x78);       pc += 4;
    *c++ = A_MOV_LSL(3, 3, 4);       pc += 4;
    *c++ = A_LDR(1, 3, 8);           pc += 4;   /* left */
    *c++ = A_MOV_IMM(2, 0x70);       pc += 4;
    *c++ = A_STRB(1, 2, 0);          pc += 4;
    *c++ = A_LDR(1, 3, 20);          pc += 4;   /* top */
    *c++ = A_MOV_LSL(2, 1, 3);       pc += 4;
    *c++ = A_MOV_IMM(6, 0x74);       pc += 4;
    *c++ = A_STRB(2, 6, 0);          pc += 4;
    *c++ = A_LDR(4, 3, 8);           pc += 4;
    *c++ = A_STR(4, 3, 24);          pc += 4;
    *c++ = A_LDR(5, 3, 20);          pc += 4;
    *c++ = A_STR(5, 3, 28);          pc += 4;
    int i_wc_ret8 = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    /* VDU 28: define the text window (left, bottom, right, top). */
    uint32_t wc_ap28_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(3, 0x7D0);      pc += 4;
    *c++ = A_LDR(0, 3, 0x0C);        pc += 4;   /* left */
    *c++ = A_LDR(1, 3, 0x10);        pc += 4;   /* bottom */
    *c++ = A_LDR(2, 3, 0x14);        pc += 4;   /* right */
    *c++ = A_LDR(4, 3, 0x18);        pc += 4;   /* top */
    *c++ = A_CMP_IMM(0, 79);         pc += 4;
    int i_wc28_l = (int)(c - rom); *c++ = A_BLE(pc, 0); pc += 4;
    *c++ = A_MOV_IMM(0, 79);         pc += 4;
    uint32_t wc28_l_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_CMP_IMM(2, 79);         pc += 4;
    int i_wc28_r = (int)(c - rom); *c++ = A_BLE(pc, 0); pc += 4;
    *c++ = A_MOV_IMM(2, 79);         pc += 4;
    uint32_t wc28_r_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_CMP_IMM(1, 31);         pc += 4;
    int i_wc28_b = (int)(c - rom); *c++ = A_BLE(pc, 0); pc += 4;
    *c++ = A_MOV_IMM(1, 31);         pc += 4;
    uint32_t wc28_b_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_CMP_IMM(4, 31);         pc += 4;
    int i_wc28_t = (int)(c - rom); *c++ = A_BLE(pc, 0); pc += 4;
    *c++ = A_MOV_IMM(4, 31);         pc += 4;
    uint32_t wc28_t_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_CMP_R(0, 2);            pc += 4;
    int i_wc28_xok = (int)(c - rom); *c++ = A_BGT(pc, 0); pc += 4;
    *c++ = A_CMP_R(4, 1);            pc += 4;
    int i_wc28_yok = (int)(c - rom); *c++ = A_BGT(pc, 0); pc += 4;
    *c++ = A_MOV_IMM(3, 0x78);       pc += 4;
    *c++ = A_MOV_LSL(3, 3, 4);       pc += 4;
    *c++ = A_STR(0, 3, 8);           pc += 4;   /* left */
    *c++ = A_STR(1, 3, 12);          pc += 4;   /* bottom */
    *c++ = A_STR(2, 3, 16);          pc += 4;   /* right */
    *c++ = A_STR(4, 3, 20);          pc += 4;   /* top */
    *c++ = A_MOV_IMM(5, 0x70);       pc += 4;
    *c++ = A_STRB(0, 5, 0);          pc += 4;
    *c++ = A_STR(0, 3, 0x18);        pc += 4;   /* cursor x */
    *c++ = A_MOV_LSL(5, 4, 3);       pc += 4;
    *c++ = A_MOV_IMM(6, 0x74);       pc += 4;
    *c++ = A_STRB(5, 6, 0);          pc += 4;
    *c++ = A_STR(4, 3, 0x1C);        pc += 4;   /* cursor y */
    uint32_t wc28_done_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    int i_wc28_done = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    /* VDU 26: reset the windows to the full screen and home the cursor. */
    uint32_t wc_v26_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(3, 0x78);       pc += 4;
    *c++ = A_MOV_LSL(3, 3, 4);       pc += 4;
    *c++ = A_MOV_IMM(0, 0);          pc += 4;
    *c++ = A_STR(0, 3, 8);           pc += 4;   /* left */
    *c++ = A_MOV_IMM(0, 31);         pc += 4;
    *c++ = A_STR(0, 3, 12);          pc += 4;   /* bottom */
    *c++ = A_MOV_IMM(0, 79);         pc += 4;
    *c++ = A_STR(0, 3, 16);          pc += 4;   /* right */
    *c++ = A_MOV_IMM(0, 0);          pc += 4;
    *c++ = A_STR(0, 3, 20);          pc += 4;   /* top */
    *c++ = A_MOV_IMM(1, 0x70);       pc += 4;
    *c++ = A_STRB(0, 1, 0);          pc += 4;
    *c++ = A_STR(0, 3, 0x18);        pc += 4;
    *c++ = A_MOV_IMM(1, 0x74);       pc += 4;
    *c++ = A_STRB(0, 1, 0);          pc += 4;
    *c++ = A_STR(0, 3, 0x1C);        pc += 4;
    *c++ = A_MOV_IMM(1, 0x13);       pc += 4;
    *c++ = A_MOV_LSL(1, 1, 8);       pc += 4;   /* 0x1300 */
    *c++ = A_ADD_IMM(1, 1, 0x40);    pc += 4;   /* 0x1340 */
    *c++ = A_STR(0, 1, 0);           pc += 4;
    *c++ = A_STR(0, 1, 4);           pc += 4;
    *c++ = A_MOV_IMM(0, 0x280);      pc += 4;
    *c++ = A_SUB_IMM(0, 0, 1);       pc += 4;   /* 639 */
    *c++ = A_STR(0, 1, 8);           pc += 4;
    *c++ = A_MOV_IMM(0, 255);        pc += 4;
    *c++ = A_STR(0, 1, 12);          pc += 4;
    int i_wc26_done = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;

    /* VDU 24: define the graphics window (x0,y0,x1,y1) in pixels. */
    uint32_t wc_ap24_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(3, 0x7D0);      pc += 4;
    *c++ = A_MOV_IMM(1, 0x13);       pc += 4;
    *c++ = A_MOV_LSL(1, 1, 8);       pc += 4;
    *c++ = A_ADD_IMM(1, 1, 0x40);    pc += 4;   /* 0x1340 */
    *c++ = A_LDR(0, 3, 0x0C);        pc += 4;
    *c++ = A_STR(0, 1, 0);           pc += 4;
    *c++ = A_LDR(0, 3, 0x10);        pc += 4;
    *c++ = A_STR(0, 1, 4);           pc += 4;
    *c++ = A_LDR(0, 3, 0x14);        pc += 4;
    *c++ = A_STR(0, 1, 8);           pc += 4;
    *c++ = A_LDR(0, 3, 0x18);        pc += 4;
    *c++ = A_STR(0, 1, 12);          pc += 4;
    int i_wc24_done = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;

    /* VDU 23: define a character from eight bitmap rows in the RAM font. */
    uint32_t wc_ap23_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(3, 0x7D0);      pc += 4;
    *c++ = A_LDR(0, 3, 0x0C);        pc += 4;   /* character code */
    *c++ = A_CMP_IMM(0, 0x20);       pc += 4;
    int i_wc23_done = (int)(c - rom); *c++ = A_BLT(pc, 0); pc += 4;
    *c++ = A_SUB_IMM(0, 0, 0x20);    pc += 4;
    *c++ = A_MOV_LSL(0, 0, 3);       pc += 4;
    *c++ = A_MOV_IMM(1, 0x94);       pc += 4;
    *c++ = A_MOV_LSL(1, 1, 8);       pc += 4;   /* 0x9400 */
    *c++ = A_ADD_REG(1, 1, 0);       pc += 4;
    *c++ = A_LDR(2, 3, 0x10);        pc += 4;
    *c++ = A_STRB(2, 1, 0);          pc += 4;
    *c++ = A_LDR(2, 3, 0x14);        pc += 4;
    *c++ = A_STRB(2, 1, 1);          pc += 4;
    *c++ = A_LDR(2, 3, 0x18);        pc += 4;
    *c++ = A_STRB(2, 1, 2);          pc += 4;
    *c++ = A_LDR(2, 3, 0x1C);        pc += 4;
    *c++ = A_STRB(2, 1, 3);          pc += 4;
    *c++ = A_LDR(2, 3, 0x20);        pc += 4;
    *c++ = A_STRB(2, 1, 4);          pc += 4;
    *c++ = A_LDR(2, 3, 0x24);        pc += 4;
    *c++ = A_STRB(2, 1, 5);          pc += 4;
    *c++ = A_LDR(2, 3, 0x28);        pc += 4;
    *c++ = A_STRB(2, 1, 6);          pc += 4;
    *c++ = A_LDR(2, 3, 0x2C);        pc += 4;
    *c++ = A_STRB(2, 1, 7);          pc += 4;
    uint32_t wc23_done_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    int i_wc23_exit = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;

    /* VDU 19: set a physical palette entry (logical, physical, r, g, b). */
    uint32_t wc_ap19_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(3, 0x7D0);      pc += 4;
    *c++ = A_LDR(0, 3, 0x10);        pc += 4;   /* physical */
    *c++ = A_CMP_IMM(0, 15);         pc += 4;
    int i_wc19_ok = (int)(c - rom); *c++ = A_BLE(pc, 0); pc += 4;
    *c++ = A_MOV_IMM(0, 15);         pc += 4;
    uint32_t wc19_ok_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_LSL(1, 0, 2);       pc += 4;   /* reg = physical*4 */
    *c++ = A_LDR(2, 3, 0x14);        pc += 4;   /* r */
    *c++ = A_LSR_IMM(2, 2, 4);       pc += 4;
    *c++ = A_LDR(4, 3, 0x18);        pc += 4;   /* g */
    *c++ = A_LSR_IMM(4, 4, 4);       pc += 4;
    *c++ = A_MOV_LSL(4, 4, 4);       pc += 4;
    *c++ = A_ORR_REG(2, 2, 4);       pc += 4;
    *c++ = A_LDR(4, 3, 0x1C);        pc += 4;   /* b */
    *c++ = A_LSR_IMM(4, 4, 4);       pc += 4;
    *c++ = A_MOV_LSL(4, 4, 8);       pc += 4;
    *c++ = A_ORR_REG(2, 2, 4);       pc += 4;
    *c++ = A_MOV_LSL(1, 1, 24);      pc += 4;   /* reg << 24 */
    *c++ = A_ORR_REG(1, 1, 2);       pc += 4;
    *c++ = A_MOV_IMM(4, 0x34);       pc += 4;
    *c++ = A_MOV_LSL(4, 4, 20);      pc += 4;   /* 0x03400000 */
    *c++ = A_STR(1, 4, 0);           pc += 4;
    int i_wc19_exit = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    rom[i_wc19_ok] = A_BLE(ROM_BASE_ADDR + (uint32_t)i_wc19_ok * 4, wc19_ok_pc);

    /* VDU 8: cursor left, clamped to the window's left edge. */
    uint32_t wc_c8_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(3, 0x78);       pc += 4;
    *c++ = A_MOV_LSL(3, 3, 4);       pc += 4;
    *c++ = A_MOV_IMM(2, 0x70);       pc += 4;
    *c++ = A_LDRB(0, 2, 0);          pc += 4;
    *c++ = A_LDR(1, 3, 8);           pc += 4;
    *c++ = A_CMP_R(0, 1);            pc += 4;
    int i_wc8_done = (int)(c - rom); *c++ = A_BLE(pc, 0); pc += 4;
    *c++ = A_SUB_IMM(0, 0, 1);       pc += 4;
    *c++ = A_STRB(0, 2, 0);          pc += 4;
    *c++ = A_STR(0, 3, 0x18);        pc += 4;
    int i_wc8_exit = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t wc8_done_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    int i_wc8_done2 = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;

    /* VDU 9: cursor right, wrapping to the left edge and advancing a row. */
    uint32_t wc_c9_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(3, 0x78);       pc += 4;
    *c++ = A_MOV_LSL(3, 3, 4);       pc += 4;
    *c++ = A_MOV_IMM(2, 0x70);       pc += 4;
    *c++ = A_LDRB(0, 2, 0);          pc += 4;
    *c++ = A_LDR(1, 3, 16);          pc += 4;
    *c++ = A_CMP_R(0, 1);            pc += 4;
    int i_wc9_wrap = (int)(c - rom); *c++ = A_BGE(pc, 0); pc += 4;
    *c++ = A_ADD_IMM(0, 0, 1);       pc += 4;
    *c++ = A_STRB(0, 2, 0);          pc += 4;
    *c++ = A_STR(0, 3, 0x18);        pc += 4;
    int i_wc9_exit = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t wc9_wrap_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_LDR(0, 3, 8);           pc += 4;
    *c++ = A_STRB(0, 2, 0);          pc += 4;
    *c++ = A_STR(0, 3, 0x18);        pc += 4;
    emit_row_advance(&c, &pc);
    int i_wc9_done = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;

    /* VDU 10: cursor down. */
    uint32_t wc_c10_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    emit_row_advance(&c, &pc);
    int i_wc10_done = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;

    /* VDU 11: cursor up, clamped to the window's top edge. */
    uint32_t wc_c11_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(3, 0x78);       pc += 4;
    *c++ = A_MOV_LSL(3, 3, 4);       pc += 4;
    *c++ = A_MOV_IMM(2, 0x74);       pc += 4;
    *c++ = A_LDRB(0, 2, 0);          pc += 4;
    *c++ = A_LDR(1, 3, 20);          pc += 4;
    *c++ = A_MOV_LSL(1, 1, 3);       pc += 4;
    *c++ = A_CMP_R(0, 1);            pc += 4;
    int i_wc11_done = (int)(c - rom); *c++ = A_BLE(pc, 0); pc += 4;
    *c++ = A_SUB_IMM(0, 0, 8);       pc += 4;
    *c++ = A_STRB(0, 2, 0);          pc += 4;
    *c++ = A_LSR_IMM(0, 0, 3);       pc += 4;
    *c++ = A_STR(0, 3, 0x1C);        pc += 4;
    int i_wc11_exit = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t wc11_done_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    int i_wc11_done2 = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;

    /* VDU 12: clear the text window and home the cursor. */
    uint32_t wc_c12_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(3, 0x78);       pc += 4;
    *c++ = A_MOV_LSL(3, 3, 4);       pc += 4;
    *c++ = A_LDR(9, 3, 20);          pc += 4;   /* top */
    *c++ = A_MOV_LSL(0, 9, 9);       pc += 4;
    *c++ = A_MOV_LSL(1, 9, 7);       pc += 4;
    *c++ = A_ADD_REG(0, 0, 1);       pc += 4;   /* top*640 */
    *c++ = A_MOV_IMM(1, 2);          pc += 4;
    *c++ = A_MOV_LSL(1, 1, 24);      pc += 4;   /* 0x02000000 */
    *c++ = A_ADD_REG(0, 1, 0);       pc += 4;   /* destination */
    *c++ = A_LDR(10, 3, 12);         pc += 4;   /* bottom */
    *c++ = A_SUB_REG(10, 10, 9);     pc += 4;
    *c++ = A_ADD_IMM(10, 10, 1);     pc += 4;   /* rows */
    *c++ = A_MOV_LSL(12, 10, 9);     pc += 4;
    *c++ = A_MOV_LSL(1, 10, 7);      pc += 4;
    *c++ = A_ADD_REG(12, 12, 1);     pc += 4;   /* bytes */
    *c++ = A_MOV_IMM(2, 0);          pc += 4;
    uint32_t wc12_loop = pc;
    *c++ = A_STR_POST(2, 0, 4);      pc += 4;
    *c++ = A_SUBS_IMM(12, 12, 4);    pc += 4;
    *c++ = A_BNE(pc, wc12_loop);     pc += 4;
    *c++ = A_LDR(0, 3, 8);           pc += 4;   /* left */
    *c++ = A_MOV_IMM(1, 0x70);       pc += 4;
    *c++ = A_STRB(0, 1, 0);          pc += 4;
    *c++ = A_STR(0, 3, 0x18);        pc += 4;
    *c++ = A_MOV_LSL(0, 9, 3);       pc += 4;
    *c++ = A_MOV_IMM(1, 0x74);       pc += 4;
    *c++ = A_STRB(0, 1, 0);          pc += 4;
    *c++ = A_STR(9, 3, 0x1C);        pc += 4;
    int i_wc12_done = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;

    /* VDU 13: carriage return; on Acorn this is a full newline. */
    uint32_t wc_c13_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(3, 0x78);       pc += 4;
    *c++ = A_MOV_LSL(3, 3, 4);       pc += 4;
    *c++ = A_LDR(0, 3, 8);           pc += 4;
    *c++ = A_MOV_IMM(2, 0x70);       pc += 4;
    *c++ = A_STRB(0, 2, 0);          pc += 4;
    *c++ = A_STR(0, 3, 0x18);        pc += 4;
    emit_row_advance(&c, &pc);
    int i_wc13_done = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;

    /* VDU 127: destructive backspace. */
    uint32_t wc_c127_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(3, 0x78);       pc += 4;
    *c++ = A_MOV_LSL(3, 3, 4);       pc += 4;
    *c++ = A_MOV_IMM(2, 0x70);       pc += 4;
    *c++ = A_LDRB(0, 2, 0);          pc += 4;
    *c++ = A_LDR(1, 3, 8);           pc += 4;
    *c++ = A_CMP_R(0, 1);            pc += 4;
    int i_wc127_move = (int)(c - rom); *c++ = A_BLE(pc, 0); pc += 4;
    *c++ = A_SUB_IMM(0, 0, 1);       pc += 4;
    *c++ = A_STRB(0, 2, 0);          pc += 4;
    *c++ = A_STR(0, 3, 0x18);        pc += 4;
    uint32_t wc127_erase_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(2, 0x74);       pc += 4;
    *c++ = A_LDRB(1, 2, 0);          pc += 4;   /* pixel y */
    *c++ = A_MOV_LSL(12, 1, 6);      pc += 4;
    *c++ = A_MOV_LSL(5, 1, 4);       pc += 4;
    *c++ = A_ADD_REG(12, 12, 5);     pc += 4;   /* y*80 */
    *c++ = A_MOV_IMM(5, 2);          pc += 4;
    *c++ = A_MOV_LSL(5, 5, 24);      pc += 4;
    *c++ = A_ADD_REG(12, 5, 12);     pc += 4;
    *c++ = A_MOV_IMM(2, 0x70);       pc += 4;
    *c++ = A_LDRB(0, 2, 0);          pc += 4;
    *c++ = A_ADD_REG(12, 12, 0);     pc += 4;   /* cell address */
    *c++ = A_MOV_IMM(0, 0);          pc += 4;
    *c++ = A_MOV_IMM(1, 8);          pc += 4;
    uint32_t wc127_loop = pc;
    *c++ = A_STR(0, 12, 0);          pc += 4;
    *c++ = A_STR(0, 12, 4);          pc += 4;
    *c++ = A_ADD_IMM(12, 12, 80);    pc += 4;
    *c++ = A_SUBS_IMM(1, 1, 1);      pc += 4;
    *c++ = A_BNE(pc, wc127_loop);    pc += 4;
    int i_wc127_done = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t wc_draw_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    emit_draw_char(&c, &pc);
    uint32_t wc_ret_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    int i_b_done_writec = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    rom[i_wc_normal] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_wc_normal * 4, wc_normal_pc);
    rom[i_wc_ret1] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_wc_ret1 * 4, wc_ret_pc);
    rom[i_wc_ap17] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_wc_ap17 * 4, wc_ap17_pc);
    rom[i_wc_ap31] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_wc_ap31 * 4, wc_ap31_pc);
    rom[i_wc_ret2] = A_B(ROM_BASE_ADDR + (uint32_t)i_wc_ret2 * 4, wc_ret_pc);
    rom[i_wc_17ok] = A_BLE(ROM_BASE_ADDR + (uint32_t)i_wc_17ok * 4, wc_17ok_pc);
    rom[i_wc_ret3] = A_B(ROM_BASE_ADDR + (uint32_t)i_wc_ret3 * 4, wc_ret_pc);
    rom[i_wc_xok] = A_BLE(ROM_BASE_ADDR + (uint32_t)i_wc_xok * 4, wc_xok_pc);
    rom[i_wc_yok] = A_BLE(ROM_BASE_ADDR + (uint32_t)i_wc_yok * 4, wc_yok_pc);
    rom[i_wc_ret4] = A_B(ROM_BASE_ADDR + (uint32_t)i_wc_ret4 * 4, wc_ret_pc);
    rom[i_wc_v17] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_wc_v17 * 4, wc_v17_pc);
    rom[i_wc_v20] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_wc_v20 * 4, wc_v20_pc);
    rom[i_wc_home] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_wc_home * 4, wc_home_pc);
    rom[i_wc_v31] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_wc_v31 * 4, wc_v31_pc);
    rom[i_wc_v28] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_wc_v28 * 4, wc_v28_arm_pc);
    rom[i_wc_v26] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_wc_v26 * 4, wc_v26_pc);
    rom[i_wc_ap28] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_wc_ap28 * 4, wc_ap28_pc);
    rom[i_wc_ret28arm] = A_B(ROM_BASE_ADDR + (uint32_t)i_wc_ret28arm * 4, wc_ret_pc);
    rom[i_wc28_l] = A_BLE(ROM_BASE_ADDR + (uint32_t)i_wc28_l * 4, wc28_l_pc);
    rom[i_wc28_r] = A_BLE(ROM_BASE_ADDR + (uint32_t)i_wc28_r * 4, wc28_r_pc);
    rom[i_wc28_b] = A_BLE(ROM_BASE_ADDR + (uint32_t)i_wc28_b * 4, wc28_b_pc);
    rom[i_wc28_t] = A_BLE(ROM_BASE_ADDR + (uint32_t)i_wc28_t * 4, wc28_t_pc);
    rom[i_wc28_xok] = A_BGT(ROM_BASE_ADDR + (uint32_t)i_wc28_xok * 4, wc28_done_pc);
    rom[i_wc28_yok] = A_BGT(ROM_BASE_ADDR + (uint32_t)i_wc28_yok * 4, wc28_done_pc);
    rom[i_wc28_done] = A_B(ROM_BASE_ADDR + (uint32_t)i_wc28_done * 4, wc_ret_pc);
    rom[i_wc26_done] = A_B(ROM_BASE_ADDR + (uint32_t)i_wc26_done * 4, wc_ret_pc);
    rom[i_wc_c8] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_wc_c8 * 4, wc_c8_pc);
    rom[i_wc_c9] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_wc_c9 * 4, wc_c9_pc);
    rom[i_wc_c10] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_wc_c10 * 4, wc_c10_pc);
    rom[i_wc_c11] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_wc_c11 * 4, wc_c11_pc);
    rom[i_wc_c12] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_wc_c12 * 4, wc_c12_pc);
    rom[i_wc_c13] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_wc_c13 * 4, wc_c13_pc);
    rom[i_wc_c127] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_wc_c127 * 4, wc_c127_pc);
    rom[i_wc_v24] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_wc_v24 * 4, wc_v24_arm_pc);
    rom[i_wc_ap24] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_wc_ap24 * 4, wc_ap24_pc);
    rom[i_wc_ret24arm] = A_B(ROM_BASE_ADDR + (uint32_t)i_wc_ret24arm * 4, wc_ret_pc);
    rom[i_wc24_done] = A_B(ROM_BASE_ADDR + (uint32_t)i_wc24_done * 4, wc_ret_pc);
    rom[i_wc_v23] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_wc_v23 * 4, wc_v23_arm_pc);
    rom[i_wc_ap23] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_wc_ap23 * 4, wc_ap23_pc);
    rom[i_wc_ret23arm] = A_B(ROM_BASE_ADDR + (uint32_t)i_wc_ret23arm * 4, wc_ret_pc);
    rom[i_wc_v19] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_wc_v19 * 4, wc_v19_arm_pc);
    rom[i_wc_ap19] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_wc_ap19 * 4, wc_ap19_pc);
    rom[i_wc_ret19arm] = A_B(ROM_BASE_ADDR + (uint32_t)i_wc_ret19arm * 4, wc_ret_pc);
    rom[i_wc19_exit] = A_B(ROM_BASE_ADDR + (uint32_t)i_wc19_exit * 4, wc_ret_pc);
    rom[i_wc23_done] = A_BLT(ROM_BASE_ADDR + (uint32_t)i_wc23_done * 4, wc23_done_pc);
    rom[i_wc23_exit] = A_B(ROM_BASE_ADDR + (uint32_t)i_wc23_exit * 4, wc_ret_pc);
    rom[i_wc8_done] = A_BLE(ROM_BASE_ADDR + (uint32_t)i_wc8_done * 4, wc8_done_pc);
    rom[i_wc8_exit] = A_B(ROM_BASE_ADDR + (uint32_t)i_wc8_exit * 4, wc_ret_pc);
    rom[i_wc8_done2] = A_B(ROM_BASE_ADDR + (uint32_t)i_wc8_done2 * 4, wc_ret_pc);
    rom[i_wc9_wrap] = A_BGE(ROM_BASE_ADDR + (uint32_t)i_wc9_wrap * 4, wc9_wrap_pc);
    rom[i_wc9_exit] = A_B(ROM_BASE_ADDR + (uint32_t)i_wc9_exit * 4, wc_ret_pc);
    rom[i_wc9_done] = A_B(ROM_BASE_ADDR + (uint32_t)i_wc9_done * 4, wc_ret_pc);
    rom[i_wc10_done] = A_B(ROM_BASE_ADDR + (uint32_t)i_wc10_done * 4, wc_ret_pc);
    rom[i_wc11_done] = A_BLE(ROM_BASE_ADDR + (uint32_t)i_wc11_done * 4, wc11_done_pc);
    rom[i_wc11_exit] = A_B(ROM_BASE_ADDR + (uint32_t)i_wc11_exit * 4, wc_ret_pc);
    rom[i_wc11_done2] = A_B(ROM_BASE_ADDR + (uint32_t)i_wc11_done2 * 4, wc_ret_pc);
    rom[i_wc12_done] = A_B(ROM_BASE_ADDR + (uint32_t)i_wc12_done * 4, wc_ret_pc);
    rom[i_wc13_done] = A_B(ROM_BASE_ADDR + (uint32_t)i_wc13_done * 4, wc_ret_pc);
    rom[i_wc127_move] = A_BLE(ROM_BASE_ADDR + (uint32_t)i_wc127_move * 4, wc127_erase_pc);
    rom[i_wc127_done] = A_B(ROM_BASE_ADDR + (uint32_t)i_wc127_done * 4, wc_ret_pc);
    rom[i_wc_draw] = A_B(ROM_BASE_ADDR + (uint32_t)i_wc_draw * 4, wc_draw_pc);
    rom[i_wc_ret5] = A_B(ROM_BASE_ADDR + (uint32_t)i_wc_ret5 * 4, wc_ret_pc);
    rom[i_wc_ret6] = A_B(ROM_BASE_ADDR + (uint32_t)i_wc_ret6 * 4, wc_ret_pc);
    rom[i_wc_ret7] = A_B(ROM_BASE_ADDR + (uint32_t)i_wc_ret7 * 4, wc_ret_pc);
    rom[i_wc_ret8] = A_B(ROM_BASE_ADDR + (uint32_t)i_wc_ret8 * 4, wc_ret_pc);

    /* OS_WriteS / OS_Write0: r0 points at a NUL-terminated string. */
    uint32_t writes_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_REG(4, 0);         pc += 4;
    uint32_t writes_loop = pc;
    *c++ = A_LDRB_POST(0, 4, 1);    pc += 4;
    *c++ = A_CMP_IMM(0, 0);         pc += 4;
    int i_writes_done = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    emit_draw_char(&c, &pc);
    *c++ = A_B(pc, writes_loop);    pc += 4;
    uint32_t writes_done = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    int i_b_writes_done = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    rom[i_writes_done] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_writes_done * 4, writes_done);

    /* OS_Find: r0 = 0 closes the handle in r1; otherwise r1 is a path and
     * a free slot in the four-entry handle table at 0x1400 is allocated. */
    uint32_t find_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_CMP_IMM(0, 0);          pc += 4;
    int i_find_close = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_MOV_REG(4, 1);          pc += 4;   /* filename */
    *c++ = A_MOV_REG(0, 1);          pc += 4;
    int i_find_canon = (int)(c - rom); *c++ = A_BL(pc, 0); pc += 4;
    *c++ = A_MOV_REG(4, 0);          pc += 4;   /* canonical name */
    *c++ = A_MOV_IMM(7, 0x14);       pc += 4;
    *c++ = A_MOV_LSL(7, 7, 8);       pc += 4;   /* handle table 0x1400 */
    *c++ = A_MOV_IMM(8, 0);          pc += 4;   /* slot index */
    uint32_t find_slot_loop = pc;
    *c++ = A_LDR(9, 7, 0);           pc += 4;
    *c++ = A_CMP_IMM(9, 0);          pc += 4;
    int i_find_slot_free = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_ADD_IMM(7, 7, 16);      pc += 4;
    *c++ = A_ADD_IMM(8, 8, 1);       pc += 4;
    *c++ = A_CMP_IMM(8, 4);          pc += 4;
    *c++ = A_BLT(pc, find_slot_loop); pc += 4;
    *c++ = A_MOV_IMM(0, 0);          pc += 4;
    int i_find_noslot = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t find_slot_free_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(9, 1);          pc += 4;
    *c++ = A_STR(9, 7, 0);           pc += 4;   /* allocate slot */
    *c++ = A_MOV_IMM(5, 0x38);       pc += 4;
    *c++ = A_MOV_LSL(5, 5, 20);      pc += 4;
    *c++ = A_ADD_IMM(5, 5, R2_RESOURCE_TABLE_OFF & 0xFF0000u); pc += 4;
    *c++ = A_ADD_IMM(5, 5, R2_RESOURCE_TABLE_OFF & 0xFF00u);   pc += 4;
    *c++ = A_ADD_IMM(5, 5, R2_RESOURCE_TABLE_OFF & 0xFFu);     pc += 4;
    uint32_t find_loop = pc;
    *c++ = A_LDR(6, 5, 0);           pc += 4;   /* name pointer */
    *c++ = A_CMP_IMM(6, 0);          pc += 4;
    int i_find_end = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_MOV_REG(0, 4);          pc += 4;
    *c++ = A_MOV_REG(1, 6);          pc += 4;
    uint32_t find_cmp = pc;
    *c++ = A_LDRB_POST(2, 0, 1);     pc += 4;
    *c++ = A_LDRB_POST(3, 1, 1);     pc += 4;
    *c++ = A_CMP_IMM(2, 0);          pc += 4;
    int i_find_endcmp = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_ORR_IMM(2, 2, 0x20);    pc += 4;
    *c++ = A_ORR_IMM(3, 3, 0x20);    pc += 4;
    *c++ = A_CMP_R(2, 3);            pc += 4;
    int i_find_next = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_B(pc, find_cmp);        pc += 4;
    uint32_t find_endcmp_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_CMP_IMM(3, 0);          pc += 4;
    int i_find_next2 = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_MOV_IMM(9, 0x380);      pc += 4;
    *c++ = A_MOV_IMM(0, 1);          pc += 4;
    *c++ = A_STR(0, 9, 0);           pc += 4;   /* canonical match marker */
    *c++ = A_LDR(9, 5, 4);           pc += 4;   /* start pointer */
    *c++ = A_STR(9, 7, 4);           pc += 4;
    *c++ = A_LDR(9, 5, 8);           pc += 4;   /* extent */
    *c++ = A_STR(9, 7, 8);           pc += 4;
    *c++ = A_MOV_IMM(9, 0);          pc += 4;
    *c++ = A_STR(9, 7, 12);          pc += 4;   /* position = 0 */
    *c++ = A_MOV_IMM(9, 0x314);      pc += 4;
    *c++ = A_LDR(0, 9, 0);           pc += 4;
    *c++ = A_ADD_IMM(0, 0, 1);       pc += 4;
    *c++ = A_STR(0, 9, 0);           pc += 4;   /* open-file count */
    *c++ = A_ADD_IMM(0, 8, 1);       pc += 4;   /* handle = slot + 1 */
    int i_find_done = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t find_next_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_ADD_IMM(5, 5, 12);      pc += 4;
    *c++ = A_B(pc, find_loop);       pc += 4;
    uint32_t find_end_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(9, 0);          pc += 4;
    *c++ = A_STR(9, 7, 0);           pc += 4;   /* release transient slot */
    *c++ = A_MOV_REG(0, 4);          pc += 4;   /* canonical name */
    int i_find_ov_call = (int)(c - rom); *c++ = A_BL(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 0);          pc += 4;
    int i_find_ov_miss = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_MOV_IMM(9, 0x3F0);      pc += 4;
    *c++ = A_MOV_IMM(0, 1);          pc += 4;
    *c++ = A_STR(0, 9, 0);           pc += 4;   /* writable overlay found */
    int i_find_finish = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t find_ov_miss_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(0, 1);          pc += 4;
    *c++ = A_MOV_IMM(1, 0x38); pc += 4;
    *c++ = A_MOV_LSL(1, 1, 20); pc += 4;
    *c++ = A_ADD_IMM(1, 1, 462144 & 0xFF0000u); pc += 4;
    *c++ = A_ADD_IMM(1, 1, 462144 & 0xFF00u); pc += 4;
    *c++ = A_ADD_IMM(1, 1, 462144 & 0xFFu); pc += 4;
    *c++ = A_BL(pc, raise_err_pc);   pc += 4;
    *c++ = A_MOV_IMM(9, 0x370);      pc += 4;
    *c++ = A_MOV_IMM(0, 1);          pc += 4;
    *c++ = A_STR(0, 9, 0);           pc += 4;
    *c++ = A_MOV_IMM(0, 0);          pc += 4;
    int i_find_miss_finish = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    rom[i_find_ov_miss] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_find_ov_miss * 4, find_ov_miss_pc);
    uint32_t find_close_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_CMP_IMM(1, 1);          pc += 4;
    int i_close_low = (int)(c - rom); *c++ = A_BLT(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(1, 5);          pc += 4;
    int i_close_high = (int)(c - rom); *c++ = A_BGE(pc, 0); pc += 4;
    *c++ = A_SUB_IMM(4, 1, 1);       pc += 4;
    *c++ = A_MOV_LSL(4, 4, 4);       pc += 4;
    *c++ = A_ADD_IMM(4, 4, 0x1400u); pc += 4;
    *c++ = A_MOV_IMM(5, 0);          pc += 4;
    *c++ = A_STR(5, 4, 0);           pc += 4;   /* free slot */
    *c++ = A_MOV_IMM(5, 0x314);      pc += 4;
    *c++ = A_LDR(6, 5, 0);           pc += 4;
    *c++ = A_SUB_IMM(6, 6, 1);       pc += 4;
    *c++ = A_STR(6, 5, 0);           pc += 4;   /* open count-- */
    *c++ = A_MOV_IMM(5, 0x358);      pc += 4;
    *c++ = A_MOV_IMM(6, 1);          pc += 4;
    *c++ = A_STR(6, 5, 0);           pc += 4;   /* close marker */
    uint32_t find_close_bad_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(0, 0);          pc += 4;
    int i_close_finish = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t find_finish_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    int i_find_epilogue = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    rom[i_find_miss_finish] = A_B(ROM_BASE_ADDR + (uint32_t)i_find_miss_finish * 4, find_finish_pc);
    rom[i_find_end] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_find_end * 4, find_end_pc);
    rom[i_find_next] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_find_next * 4, find_next_pc);
    rom[i_find_next2] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_find_next2 * 4, find_next_pc);
    rom[i_find_endcmp] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_find_endcmp * 4, find_endcmp_pc);
    rom[i_find_done] = A_B(ROM_BASE_ADDR + (uint32_t)i_find_done * 4, find_finish_pc);
    rom[i_find_slot_free] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_find_slot_free * 4, find_slot_free_pc);
    rom[i_find_noslot] = A_B(ROM_BASE_ADDR + (uint32_t)i_find_noslot * 4, find_finish_pc);
    rom[i_find_close] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_find_close * 4, find_close_pc);
    rom[i_close_low] = A_BLT(ROM_BASE_ADDR + (uint32_t)i_close_low * 4, find_close_bad_pc);
    rom[i_close_high] = A_BGE(ROM_BASE_ADDR + (uint32_t)i_close_high * 4, find_close_bad_pc);
    rom[i_close_finish] = A_B(ROM_BASE_ADDR + (uint32_t)i_close_finish * 4, find_finish_pc);

    /* OS_BGet: read one byte from the handle in r0. */
    uint32_t bget_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_CMP_IMM(0, 1);          pc += 4;
    int i_bget_bad0 = (int)(c - rom); *c++ = A_BLT(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 5);          pc += 4;
    int i_bget_bad1 = (int)(c - rom); *c++ = A_BGE(pc, 0); pc += 4;
    *c++ = A_SUB_IMM(4, 0, 1);       pc += 4;
    *c++ = A_MOV_LSL(4, 4, 4);       pc += 4;
    *c++ = A_ADD_IMM(4, 4, 0x1400u); pc += 4;
    *c++ = A_LDR(1, 4, 4);           pc += 4;   /* start */
    *c++ = A_LDR(2, 4, 12);          pc += 4;   /* position */
    *c++ = A_LDR(3, 4, 8);           pc += 4;   /* extent */
    *c++ = A_CMP_R(2, 3);            pc += 4;
    int i_bget_eof = (int)(c - rom); *c++ = A_BGE(pc, 0); pc += 4;
    *c++ = A_ADD_REG(1, 1, 2);       pc += 4;
    *c++ = A_LDRB(0, 1, 0);          pc += 4;
    *c++ = A_ADD_IMM(2, 2, 1);       pc += 4;
    *c++ = A_STR(2, 4, 12);          pc += 4;   /* position++ */
    int i_bget_done = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t bget_eof_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(0, 0);          pc += 4;
    int i_bget_finish = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t bget_bad_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(0, 2);          pc += 4;
    *c++ = A_MOV_IMM(1, 0x38); pc += 4;
    *c++ = A_MOV_LSL(1, 1, 20); pc += 4;
    *c++ = A_ADD_IMM(1, 1, 0x70D60u & 0xFF0000u); pc += 4;
    *c++ = A_ADD_IMM(1, 1, 0x70D60u & 0xFF00u); pc += 4;
    *c++ = A_ADD_IMM(1, 1, 0x70D60u & 0xFFu); pc += 4;
    *c++ = A_BL(pc, raise_err_pc);   pc += 4;
    *c++ = A_MOV_IMM(0, 0);          pc += 4;
    int i_bget_bad_finish = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t bget_finish_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    rom[i_bget_bad_finish] = A_B(ROM_BASE_ADDR + (uint32_t)i_bget_bad_finish * 4, bget_finish_pc);
    rom[i_bget_bad0] = A_BLT(ROM_BASE_ADDR + (uint32_t)i_bget_bad0 * 4, bget_bad_pc);
    rom[i_bget_bad1] = A_BGE(ROM_BASE_ADDR + (uint32_t)i_bget_bad1 * 4, bget_bad_pc);
    rom[i_bget_eof] = A_BGE(ROM_BASE_ADDR + (uint32_t)i_bget_eof * 4, bget_eof_pc);
    rom[i_bget_done] = A_B(ROM_BASE_ADDR + (uint32_t)i_bget_done * 4, bget_finish_pc);

    /* OS_CLI: walk module command tables, match the first word of the
     * command string, and call the command handler. */
    uint32_t cli_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_REG(4, 0);         pc += 4;   /* command string */
    /* Skip a leading '*' so interactive "*cmd" reaches the matchers. */
    *c++ = A_LDRB(0, 4, 0);         pc += 4;
    *c++ = A_CMP_IMM(0, 0x2A);      pc += 4;
    int i_cli_star = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_B(pc, 0);              pc += 4;   /* no star: straight to matcher */
    uint32_t cli_after_star = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_ADD_IMM(4, 4, 1);      pc += 4;   /* skip the '*' */
    cli_matcher_start = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    /* *DESKTOP (R200-H07 stub): switch to the desktop shell. */
    {
        static const char kw[] = "desktop";
        for (unsigned k = 0; k < sizeof kw - 1; k++) {
            *c++ = A_LDRB(0, 4, (int)k); pc += 4;
            *c++ = A_ORR_IMM(0, 0, 0x20); pc += 4;
            *c++ = A_CMP_IMM(0, (uint8_t)kw[k] | 0x20); pc += 4;
            i_cli_dskip[(int)k] = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
        }
        *c++ = A_LDRB(0, 4, 7); pc += 4;
        *c++ = A_CMP_IMM(0, 0); pc += 4;
        i_cli_dend1 = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
        *c++ = A_CMP_IMM(0, 0x20); pc += 4;
        i_cli_dend2 = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
        i_cli_dskip[7] = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
        cli_g_start = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    }
    /* SET/ALIAS/KEY/ERROR (R200-G03/G04) matchers: two-char prefix +
     * word end, fall through to the *FREE matcher on mismatch. */
    {
        static const char *kws[4] = { "set", "alias", "key", "error" };
        for (int g = 0; g < 4; g++) {
            unsigned kl = 0;
            while (kws[g][kl]) kl++;
            for (unsigned k = 0; k < kl; k++) {
                *c++ = A_LDRB(0, 4, (int)k); pc += 4;
                *c++ = A_ORR_IMM(0, 0, 0x20); pc += 4;
                *c++ = A_CMP_IMM(0, (uint8_t)kws[g][k] | 0x20); pc += 4;
                i_g_skip[g][k] = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
            }
            *c++ = A_LDRB(0, 4, (int)kl); pc += 4;
            *c++ = A_CMP_IMM(0, 0); pc += 4;
            i_g_hit[g][0] = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
            *c++ = A_CMP_IMM(0, 0x20); pc += 4;
            i_g_hit[g][1] = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
            i_g_skip[g][8] = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
            g_next[g] = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
        }
        cli_free_start = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    }
    /* *FREE and *MAP: report the on-disc free map directly. */
    *c++ = A_LDRB(0, 4, 0); pc += 4;
    *c++ = A_ORR_IMM(0, 0, 0x20); pc += 4;
    *c++ = A_CMP_IMM(0, 0x66); pc += 4;
    int i_cli_t1 = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_LDRB(0, 4, 1); pc += 4;
    *c++ = A_ORR_IMM(0, 0, 0x20); pc += 4;
    *c++ = A_CMP_IMM(0, 0x72); pc += 4;
    int i_cli_t2 = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_LDRB(0, 4, 2); pc += 4;
    *c++ = A_ORR_IMM(0, 0, 0x20); pc += 4;
    *c++ = A_CMP_IMM(0, 0x65); pc += 4;
    int i_cli_t3 = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_LDRB(0, 4, 3); pc += 4;
    *c++ = A_ORR_IMM(0, 0, 0x20); pc += 4;
    *c++ = A_CMP_IMM(0, 0x65); pc += 4;
    int i_cli_t4 = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_LDRB(0, 4, 4); pc += 4;
    *c++ = A_CMP_IMM(0, 0); pc += 4;
    int i_cli_t5 = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 0x20); pc += 4;
    int i_cli_t6 = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    int i_cli_t7 = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t cli_free_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(0, 5); pc += 4;
    *c++ = A_MOV_IMM(12, 29); pc += 4;
    *c++ = A_SWI(29); pc += 4;
    *c++ = A_MOV_IMM(5, 0x1B); pc += 4;
    *c++ = A_MOV_LSL(5, 5, 8); pc += 4;
    *c++ = A_ADD_IMM(5, 5, 0x90); pc += 4;
    *c++ = A_STR(0, 5, 0); pc += 4;
    *c++ = A_MOV_REG(0, 4); pc += 4;
    *c++ = A_MOV_IMM(12, 1); pc += 4;
    *c++ = A_SWI(1); pc += 4;
    *c++ = A_MOV_IMM(12, 3); pc += 4;
    *c++ = A_SWI(3); pc += 4;
    *c++ = A_MOV_IMM(0, 1); pc += 4;
    int i_cli_t8 = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t cli_try_map_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_LDRB(0, 4, 0); pc += 4;
    *c++ = A_ORR_IMM(0, 0, 0x20); pc += 4;
    *c++ = A_CMP_IMM(0, 0x6D); pc += 4;
    int i_cli_t9 = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_LDRB(0, 4, 1); pc += 4;
    *c++ = A_ORR_IMM(0, 0, 0x20); pc += 4;
    *c++ = A_CMP_IMM(0, 0x61); pc += 4;
    int i_cli_t10 = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_LDRB(0, 4, 2); pc += 4;
    *c++ = A_ORR_IMM(0, 0, 0x20); pc += 4;
    *c++ = A_CMP_IMM(0, 0x70); pc += 4;
    int i_cli_t11 = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_LDRB(0, 4, 3); pc += 4;
    *c++ = A_CMP_IMM(0, 0); pc += 4;
    int i_cli_t12 = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 0x20); pc += 4;
    int i_cli_t13 = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    int i_cli_t14 = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t cli_map_hex8_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_STMDB(13, 0x4000u); pc += 4;   /* save lr only; r7 advances */
    /* emit 8 digits, shifts 28..0 */
    {
        const int shifts[8] = {28,24,20,16,12,8,4,0};
        for (int d = 0; d < 8; d++) {
            *c++ = A_LSR_IMM(2, 0, shifts[d]); pc += 4;
            *c++ = A_AND_IMM(2, 2, 0xF); pc += 4;
            *c++ = A_ADD_IMM(2, 2, '0'); pc += 4;
            *c++ = A_CMP_IMM(2, 0x3A); pc += 4;   /* '9'+1 */
            int i_h8 = (int)(c - rom); *c++ = A_BLT(pc, 0); pc += 4;
            *c++ = A_ADD_IMM(2, 2, 0x27); pc += 4; /* 'a'-'0'-10 = 0x27 */
            uint32_t h8_ok = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
            *c++ = A_STRB_POST(2, 7, 1); pc += 4;
            rom[i_h8] = A_BLT(ROM_BASE_ADDR + (uint32_t)i_h8 * 4, h8_ok);
        }
    }
    *c++ = A_LDMIA(13, 0x4000u); pc += 4;
    *c++ = A_MOV_REG(15, 14); pc += 4;

    uint32_t cli_map_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(0, 5); pc += 4;
    *c++ = A_MOV_IMM(12, 29); pc += 4;
    *c++ = A_SWI(29); pc += 4;
    *c++ = A_MOV_IMM(5, 0x3E); pc += 4;
    *c++ = A_MOV_LSL(5, 5, 8); pc += 4;
    *c++ = A_LDRB(6, 5, 254); pc += 4;
    *c++ = A_MOV_IMM(7, 0x1B); pc += 4;
    *c++ = A_MOV_LSL(7, 7, 8); pc += 4;
    *c++ = A_ADD_IMM(7, 7, 0x90); pc += 4;
    *c++ = A_STR(6, 7, 4); pc += 4;
    *c++ = A_MOV_IMM(5, 0x3D); pc += 4;
    *c++ = A_MOV_LSL(5, 5, 8); pc += 4;
    *c++ = A_LDRB(6, 5, 0); pc += 4;
    *c++ = A_LDRB(0, 5, 1); pc += 4;
    *c++ = A_MOV_LSL(0, 0, 8); pc += 4;
    *c++ = A_ORR_REG(6, 6, 0); pc += 4;
    *c++ = A_LDRB(0, 5, 2); pc += 4;
    *c++ = A_MOV_LSL(0, 0, 16); pc += 4;
    *c++ = A_ORR_REG(6, 6, 0); pc += 4;
    *c++ = A_STR(6, 7, 8); pc += 4;
    *c++ = A_MOV_IMM(5, 0x3E); pc += 4;
    *c++ = A_MOV_LSL(5, 5, 8); pc += 4;
    *c++ = A_LDRB(6, 5, 0); pc += 4;
    *c++ = A_LDRB(0, 5, 1); pc += 4;
    *c++ = A_MOV_LSL(0, 0, 8); pc += 4;
    *c++ = A_ORR_REG(6, 6, 0); pc += 4;
    *c++ = A_LDRB(0, 5, 2); pc += 4;
    *c++ = A_MOV_LSL(0, 0, 16); pc += 4;
    *c++ = A_ORR_REG(6, 6, 0); pc += 4;
    *c++ = A_STR(6, 7, 12); pc += 4;
    /* ---- textual fragment list (hex) appended to scratch 0x1CF0 ---- */
    *c++ = A_MOV_IMM(5, 0x1C); pc += 4;
    *c++ = A_MOV_LSL(5, 5, 8); pc += 4;
    *c++ = A_ADD_IMM(5, 5, 0xF0); pc += 4;   /* 0x1CF0 list base */
    *c++ = A_MOV_REG(7, 5); pc += 4;         /* write cursor */
    *c++ = A_MOV_IMM(5, 0x3E); pc += 4;
    *c++ = A_MOV_LSL(5, 5, 8); pc += 4;      /* 0x3E00 lengths */
    *c++ = A_LDRB(6, 5, 254); pc += 4;       /* FreeEnd */
    *c++ = A_MOV_IMM(8, 0); pc += 4;         /* offset */
    *c++ = A_MOV_IMM(9, 0x3D); pc += 4;
    *c++ = A_MOV_LSL(9, 9, 8); pc += 4;      /* 0x3D00 starts */
    uint32_t cli_map_frag = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_CMP_R(8, 6); pc += 4;
    int i_cli_mf_done = (int)(c - rom); *c++ = A_BGE(pc, 0); pc += 4;
    /* print "S" + 8 hex + " " + "L" + 8 hex + "\n" */
    *c++ = A_MOV_IMM(0, 'S'); pc += 4;
    *c++ = A_STRB_POST(0, 7, 1); pc += 4;
    /* start sector -> emit 8 hex digits */
    *c++ = A_ADD_REG(3, 9, 8); pc += 4;
    *c++ = A_LDRB(0, 3, 0); pc += 4;
    *c++ = A_LDRB(1, 3, 1); pc += 4;
    *c++ = A_MOV_LSL(1, 1, 8); pc += 4;
    *c++ = A_ORR_REG(0, 0, 1); pc += 4;
    *c++ = A_LDRB(1, 3, 2); pc += 4;
    *c++ = A_MOV_LSL(1, 1, 16); pc += 4;
    *c++ = A_ORR_REG(0, 0, 1); pc += 4;
    *c++ = A_BL(pc, cli_map_hex8_pc); pc += 4;
    *c++ = A_MOV_IMM(0, ' '); pc += 4;
    *c++ = A_STRB_POST(0, 7, 1); pc += 4;
    *c++ = A_MOV_IMM(0, 'L'); pc += 4;
    *c++ = A_STRB_POST(0, 7, 1); pc += 4;
    *c++ = A_ADD_REG(3, 5, 8); pc += 4;
    *c++ = A_LDRB(0, 3, 0); pc += 4;
    *c++ = A_LDRB(1, 3, 1); pc += 4;
    *c++ = A_MOV_LSL(1, 1, 8); pc += 4;
    *c++ = A_ORR_REG(0, 0, 1); pc += 4;
    *c++ = A_LDRB(1, 3, 2); pc += 4;
    *c++ = A_MOV_LSL(1, 1, 16); pc += 4;
    *c++ = A_ORR_REG(0, 0, 1); pc += 4;
    *c++ = A_BL(pc, cli_map_hex8_pc); pc += 4;
    *c++ = A_MOV_IMM(0, 0x0A); pc += 4;
    *c++ = A_STRB_POST(0, 7, 1); pc += 4;
    *c++ = A_ADD_IMM(8, 8, 3); pc += 4;
    *c++ = A_B(pc, cli_map_frag); pc += 4;
    uint32_t cli_map_list_done = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    rom[i_cli_mf_done] = A_BGE(ROM_BASE_ADDR + (uint32_t)i_cli_mf_done * 4, cli_map_list_done);
    /* save list length, NUL-terminate, print via OS_WriteN */
    *c++ = A_MOV_IMM(0, 0); pc += 4;
    *c++ = A_STRB_POST(0, 7, 1); pc += 4;
    *c++ = A_MOV_IMM(3, 0x1C); pc += 4;
    *c++ = A_MOV_LSL(3, 3, 8); pc += 4;
    *c++ = A_ADD_IMM(3, 3, 0xF0); pc += 4;
    *c++ = A_SUB_REG(1, 7, 3); pc += 4;
    *c++ = A_SUB_IMM(1, 1, 1); pc += 4;     /* exclude NUL */
    *c++ = A_MOV_REG(0, 3); pc += 4;
    *c++ = A_MOV_IMM(12, 0x46); pc += 4;
    *c++ = A_SWI(0x46); pc += 4;
    *c++ = A_MOV_REG(0, 4); pc += 4;
    *c++ = A_MOV_IMM(12, 1); pc += 4;
    *c++ = A_SWI(1); pc += 4;
    *c++ = A_MOV_IMM(12, 3); pc += 4;
    *c++ = A_SWI(3); pc += 4;
    *c++ = A_MOV_IMM(0, 1); pc += 4;
    int i_cli_t15 = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t cli_try_ex_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_LDRB(0, 4, 0);         pc += 4;
    *c++ = A_ORR_IMM(0, 0, 0x20);   pc += 4;
    *c++ = A_CMP_IMM(0, 0x65);      pc += 4;   /* 'e' */
    int i_cli_e1 = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_LDRB(0, 4, 1);         pc += 4;
    *c++ = A_ORR_IMM(0, 0, 0x20);   pc += 4;
    *c++ = A_CMP_IMM(0, 0x78);      pc += 4;   /* 'x' */
    int i_cli_e2 = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_LDRB(0, 4, 2);         pc += 4;
    *c++ = A_CMP_IMM(0, 0);         pc += 4;
    int i_cli_e3 = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 0x20);      pc += 4;
    int i_cli_e4 = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    int i_cli_e5 = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t cli_try_rename_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_LDRB(0, 4, 0); pc += 4;
    *c++ = A_ORR_IMM(0, 0, 0x20); pc += 4;
    *c++ = A_CMP_IMM(0, 0x72); pc += 4;
    int i_cli_rnm_0 = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_LDRB(0, 4, 1); pc += 4;
    *c++ = A_ORR_IMM(0, 0, 0x20); pc += 4;
    *c++ = A_CMP_IMM(0, 0x65); pc += 4;
    int i_cli_rnm_1 = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_LDRB(0, 4, 2); pc += 4;
    *c++ = A_ORR_IMM(0, 0, 0x20); pc += 4;
    *c++ = A_CMP_IMM(0, 0x6E); pc += 4;
    int i_cli_rnm_2 = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_LDRB(0, 4, 3); pc += 4;
    *c++ = A_ORR_IMM(0, 0, 0x20); pc += 4;
    *c++ = A_CMP_IMM(0, 0x61); pc += 4;
    int i_cli_rnm_3 = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_LDRB(0, 4, 4); pc += 4;
    *c++ = A_ORR_IMM(0, 0, 0x20); pc += 4;
    *c++ = A_CMP_IMM(0, 0x6D); pc += 4;
    int i_cli_rnm_4 = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_LDRB(0, 4, 5); pc += 4;
    *c++ = A_ORR_IMM(0, 0, 0x20); pc += 4;
    *c++ = A_CMP_IMM(0, 0x65); pc += 4;
    int i_cli_rnm_5 = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_LDRB(0, 4, 6); pc += 4;
    *c++ = A_CMP_IMM(0, 0x20); pc += 4;
    int i_cli_rnm_sp = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_MOV_REG(5, 4); pc += 4;
    *c++ = A_ADD_IMM(5, 5, 6); pc += 4;
    uint32_t cli_rnm_s1 = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_LDRB(0, 5, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 0x20); pc += 4;
    int i_cli_rnm_s1 = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_ADD_IMM(5, 5, 1); pc += 4;
    *c++ = A_B(pc, cli_rnm_s1); pc += 4;
    uint32_t cli_rnm_old = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(6, 0x1D); pc += 4;
    *c++ = A_MOV_LSL(6, 6, 8); pc += 4;
    *c++ = A_MOV_IMM(7, 0); pc += 4;
    uint32_t cli_rnm_c1 = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_LDRB_POST(0, 5, 1); pc += 4;
    *c++ = A_CMP_IMM(0, 0); pc += 4;
    int i_cli_rnm_c1n = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 0x20); pc += 4;
    int i_cli_rnm_c1s = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(7, 10); pc += 4;
    int i_cli_rnm_c1f = (int)(c - rom); *c++ = A_BGE(pc, 0); pc += 4;
    *c++ = A_STRB_POST(0, 6, 1); pc += 4;
    *c++ = A_ADD_IMM(7, 7, 1); pc += 4;
    *c++ = A_B(pc, cli_rnm_c1); pc += 4;
    uint32_t cli_rnm_c1e = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(8, 0); pc += 4;
    *c++ = A_STRB(8, 6, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 0); pc += 4;
    int i_cli_rnm_nonew = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    uint32_t cli_rnm_s2 = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_LDRB(0, 5, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 0); pc += 4;
    int i_cli_rnm_s2e = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 0x20); pc += 4;
    int i_cli_rnm_s2s = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_ADD_IMM(5, 5, 1); pc += 4;
    *c++ = A_B(pc, cli_rnm_s2); pc += 4;
    uint32_t cli_rnm_new = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(6, 0x1D); pc += 4;
    *c++ = A_MOV_LSL(6, 6, 8); pc += 4;
    *c++ = A_ADD_IMM(6, 6, 0x40); pc += 4;
    *c++ = A_MOV_IMM(7, 0); pc += 4;
    uint32_t cli_rnm_c2 = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_LDRB_POST(0, 5, 1); pc += 4;
    *c++ = A_CMP_IMM(0, 0); pc += 4;
    int i_cli_rnm_c2n = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 0x20); pc += 4;
    int i_cli_rnm_c2s = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(7, 10); pc += 4;
    int i_cli_rnm_c2f = (int)(c - rom); *c++ = A_BGE(pc, 0); pc += 4;
    *c++ = A_STRB_POST(0, 6, 1); pc += 4;
    *c++ = A_ADD_IMM(7, 7, 1); pc += 4;
    *c++ = A_B(pc, cli_rnm_c2); pc += 4;
    uint32_t cli_rnm_c2e = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(8, 0); pc += 4;
    *c++ = A_STRB(8, 6, 0); pc += 4;
    *c++ = A_MOV_IMM(1, 0x1D); pc += 4;
    *c++ = A_MOV_LSL(1, 1, 8); pc += 4;
    *c++ = A_MOV_IMM(2, 0x1D); pc += 4;
    *c++ = A_MOV_LSL(2, 2, 8); pc += 4;
    *c++ = A_ADD_IMM(2, 2, 0x40); pc += 4;
    int i_cli_rnm_call = (int)(c - rom); *c++ = A_BL(pc, 0); pc += 4;
    *c++ = A_MOV_IMM(0, 1); pc += 4;
    int i_cli_rnm_done = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t cli_try_compact_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_LDRB(0, 4, 0); pc += 4;
    *c++ = A_ORR_IMM(0, 0, 0x20); pc += 4;
    *c++ = A_CMP_IMM(0, 0x63); pc += 4;
    int i_cli_cmp_0 = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_LDRB(0, 4, 1); pc += 4;
    *c++ = A_ORR_IMM(0, 0, 0x20); pc += 4;
    *c++ = A_CMP_IMM(0, 0x6F); pc += 4;
    int i_cli_cmp_1 = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_LDRB(0, 4, 2); pc += 4;
    *c++ = A_ORR_IMM(0, 0, 0x20); pc += 4;
    *c++ = A_CMP_IMM(0, 0x6D); pc += 4;
    int i_cli_cmp_2 = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_LDRB(0, 4, 3); pc += 4;
    *c++ = A_ORR_IMM(0, 0, 0x20); pc += 4;
    *c++ = A_CMP_IMM(0, 0x70); pc += 4;
    int i_cli_cmp_3 = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_LDRB(0, 4, 4); pc += 4;
    *c++ = A_ORR_IMM(0, 0, 0x20); pc += 4;
    *c++ = A_CMP_IMM(0, 0x61); pc += 4;
    int i_cli_cmp_4 = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_LDRB(0, 4, 5); pc += 4;
    *c++ = A_ORR_IMM(0, 0, 0x20); pc += 4;
    *c++ = A_CMP_IMM(0, 0x63); pc += 4;
    int i_cli_cmp_5 = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_LDRB(0, 4, 6); pc += 4;
    *c++ = A_ORR_IMM(0, 0, 0x20); pc += 4;
    *c++ = A_CMP_IMM(0, 0x74); pc += 4;
    int i_cli_cmp_6 = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_LDRB(0, 4, 7); pc += 4;
    *c++ = A_CMP_IMM(0, 0); pc += 4;
    int i_cli_cmp_7 = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 0x20); pc += 4;
    int i_cli_cmp_8 = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    uint32_t cli_compact_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(5, 0xBE); pc += 4;
    *c++ = A_MOV_LSL(5, 5, 4); pc += 4;
    *c++ = A_MOV_IMM(6, 0); pc += 4;
    *c++ = A_STR(6, 5, 0); pc += 4;
    BL_FWD(adfs_map_compact_pc);
    *c++ = A_MOV_IMM(5, 0xBE); pc += 4;
    *c++ = A_MOV_LSL(5, 5, 4); pc += 4;
    *c++ = A_STR(0, 5, 4); pc += 4;       /* 0xBE4 moved */
    *c++ = A_MOV_IMM(0, 1); pc += 4;
    int i_cli_cmp_done = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    /* *DIR name: set current directory (scratch CSDSEC 0x1F90). */
    uint32_t cli_try_dir_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_LDRB(0, 4, 0); pc += 4;
    *c++ = A_ORR_IMM(0, 0, 0x20); pc += 4;
    *c++ = A_CMP_IMM(0, 0x64); pc += 4;   /* 'd' */
    int i_cli_dir_0 = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_LDRB(0, 4, 1); pc += 4;
    *c++ = A_ORR_IMM(0, 0, 0x20); pc += 4;
    *c++ = A_CMP_IMM(0, 0x69); pc += 4;   /* 'i' */
    int i_cli_dir_1 = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_LDRB(0, 4, 2); pc += 4;
    *c++ = A_ORR_IMM(0, 0, 0x20); pc += 4;
    *c++ = A_CMP_IMM(0, 0x72); pc += 4;   /* 'r' */
    int i_cli_dir_2 = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_LDRB(0, 4, 3); pc += 4;
    *c++ = A_CMP_IMM(0, 0x20); pc += 4;
    int i_cli_dir_3 = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_ADD_IMM(1, 4, 4); pc += 4;    /* name at r4+4 */
    /* *DIR $: bare root selects sector 2 directly. */
    *c++ = A_LDRB(0, 1, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 0x24); pc += 4;    /* '$' */
    int i_cli_dir_root0 = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_LDRB(0, 1, 1); pc += 4;
    *c++ = A_CMP_IMM(0, 0); pc += 4;
    int i_cli_dir_root1 = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_MOV_IMM(6, 0x1F); pc += 4;
    *c++ = A_MOV_LSL(6, 6, 8); pc += 4;
    *c++ = A_ADD_IMM(6, 6, 0x90); pc += 4;
    *c++ = A_MOV_IMM(0, 2); pc += 4;
    *c++ = A_STR(0, 6, 0); pc += 4;        /* CSDSEC = root */
    *c++ = A_MOV_IMM(0, 1); pc += 4;
    int i_cli_dir_root_done = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    /* named directory: resolve. */
    BL_FWD(adfs_resolve_pc);
    *c++ = A_CMP_IMM(0, 0); pc += 4;
    int i_cli_dir_fail = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    /* adfs_resolve returns the object sector in r5. */
    *c++ = A_MOV_IMM(6, 0x1F); pc += 4;
    *c++ = A_MOV_LSL(6, 6, 8); pc += 4;
    *c++ = A_ADD_IMM(6, 6, 0x90); pc += 4;
    *c++ = A_STR(5, 6, 0); pc += 4;        /* CSDSEC */
    *c++ = A_MOV_IMM(0, 1); pc += 4;
    int i_cli_dir_done = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    /* *LIB name: set library directory (scratch LIBSEC 0x1FB0). */
    uint32_t cli_try_lib_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_LDRB(0, 4, 0); pc += 4;
    *c++ = A_ORR_IMM(0, 0, 0x20); pc += 4;
    *c++ = A_CMP_IMM(0, 0x6C); pc += 4;   /* 'l' */
    int i_cli_lib_0 = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_LDRB(0, 4, 1); pc += 4;
    *c++ = A_ORR_IMM(0, 0, 0x20); pc += 4;
    *c++ = A_CMP_IMM(0, 0x69); pc += 4;   /* 'i' */
    int i_cli_lib_1 = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_LDRB(0, 4, 2); pc += 4;
    *c++ = A_ORR_IMM(0, 0, 0x20); pc += 4;
    *c++ = A_CMP_IMM(0, 0x62); pc += 4;   /* 'b' */
    int i_cli_lib_2 = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_LDRB(0, 4, 3); pc += 4;
    *c++ = A_CMP_IMM(0, 0x20); pc += 4;
    int i_cli_lib_sp = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    /* name starts at r4+4 */
    *c++ = A_MOV_IMM(1, 0); pc += 4;     /* placeholder */
    *c++ = A_ADD_IMM(1, 4, 4); pc += 4;  /* r1 = name */
    /* *LIB $: bare root selects sector 2 directly. */
    *c++ = A_LDRB(0, 1, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 0x24); pc += 4;    /* '$' */
    int i_cli_lib_root0 = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_LDRB(0, 1, 1); pc += 4;
    *c++ = A_CMP_IMM(0, 0); pc += 4;
    int i_cli_lib_root1 = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_MOV_IMM(6, 0x1F); pc += 4;
    *c++ = A_MOV_LSL(6, 6, 8); pc += 4;
    *c++ = A_ADD_IMM(6, 6, 0xB0); pc += 4;   /* 0x1FB0 LIBSEC */
    *c++ = A_MOV_IMM(0, 2); pc += 4;
    *c++ = A_STR(0, 6, 0); pc += 4;        /* LIBSEC = root */
    *c++ = A_MOV_IMM(0, 1); pc += 4;
    int i_cli_lib_root_done = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    /* named directory: resolve. */
    BL_FWD(adfs_resolve_pc);
    *c++ = A_CMP_IMM(0, 0); pc += 4;
    int i_cli_lib_fail = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    /* adfs_resolve returns the object sector in r5. */
    *c++ = A_MOV_IMM(6, 0x1F); pc += 4;
    *c++ = A_MOV_LSL(6, 6, 8); pc += 4;
    *c++ = A_ADD_IMM(6, 6, 0xB0); pc += 4;   /* 0x1FB0 LIBSEC */
    *c++ = A_STR(5, 6, 0); pc += 4;
    *c++ = A_MOV_IMM(0, 1); pc += 4;
    int i_cli_lib_done = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t cli_lib_fail = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(0, 0); pc += 4;
    int i_cli_lib_done2 = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t cli_try_cdir_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(6, 0x1E); pc += 4;
    *c++ = A_MOV_LSL(6, 6, 8); pc += 4;
    *c++ = A_ADD_IMM(6, 6, 0x70); pc += 4;
    *c++ = A_STR(4, 6, 0); pc += 4;
    *c++ = A_LDRB(0, 4, 0); pc += 4;
    *c++ = A_ORR_IMM(0, 0, 0x20); pc += 4;
    *c++ = A_CMP_IMM(0, 0x63); pc += 4;
    int i_cli_cdir_0 = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_LDRB(0, 4, 1); pc += 4;
    *c++ = A_ORR_IMM(0, 0, 0x20); pc += 4;
    *c++ = A_CMP_IMM(0, 0x64); pc += 4;
    int i_cli_cdir_1 = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_LDRB(0, 4, 2); pc += 4;
    *c++ = A_ORR_IMM(0, 0, 0x20); pc += 4;
    *c++ = A_CMP_IMM(0, 0x69); pc += 4;
    int i_cli_cdir_2 = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_LDRB(0, 4, 3); pc += 4;
    *c++ = A_ORR_IMM(0, 0, 0x20); pc += 4;
    *c++ = A_CMP_IMM(0, 0x72); pc += 4;
    int i_cli_cdir_3 = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_LDRB(0, 4, 4); pc += 4;
    *c++ = A_CMP_IMM(0, 0x20); pc += 4;
    int i_cli_cdir_sp = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_MOV_REG(5, 4); pc += 4;
    *c++ = A_ADD_IMM(5, 5, 4); pc += 4;
    uint32_t cli_cdir_s = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_LDRB(0, 5, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 0x20); pc += 4;
    int i_cli_cdir_s = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_ADD_IMM(5, 5, 1); pc += 4;
    *c++ = A_B(pc, cli_cdir_s); pc += 4;
    uint32_t cli_cdir_cp = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(6, 0x1D); pc += 4;
    *c++ = A_MOV_LSL(6, 6, 8); pc += 4;
    *c++ = A_ADD_IMM(6, 6, 0x80); pc += 4;
    *c++ = A_MOV_IMM(7, 0); pc += 4;
    *c++ = A_LDRB_POST(0, 5, 1); pc += 4;
    *c++ = A_CMP_IMM(0, 0); pc += 4;
    int i_cli_cdir_cpn = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 0x20); pc += 4;
    int i_cli_cdir_cps = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(7, 10); pc += 4;
    int i_cli_cdir_cpf = (int)(c - rom); *c++ = A_BGE(pc, 0); pc += 4;
    *c++ = A_STRB_POST(0, 6, 1); pc += 4;
    *c++ = A_ADD_IMM(7, 7, 1); pc += 4;
    *c++ = A_B(pc, cli_cdir_cp + 16u); pc += 4;
    uint32_t cli_cdir_cpe = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(8, 0); pc += 4;
    *c++ = A_STRB(8, 6, 0); pc += 4;
    *c++ = A_CMP_IMM(7, 0); pc += 4;
    int i_cli_cdir_empty = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_MOV_IMM(1, 0x1D); pc += 4;
    *c++ = A_MOV_LSL(1, 1, 8); pc += 4;
    *c++ = A_ADD_IMM(1, 1, 0x80); pc += 4;
    int i_cli_cdir_call = (int)(c - rom); *c++ = A_BL(pc, 0); pc += 4;
    *c++ = A_MOV_IMM(0, 1); pc += 4;
    int i_cli_cdir_done = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;

    uint32_t cli_try_rmv_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_LDRB(0, 4, 0); pc += 4;
    *c++ = A_ORR_IMM(0, 0, 0x20); pc += 4;
    *c++ = A_CMP_IMM(0, 0x72); pc += 4;
    int i_cli_rmv_0 = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_LDRB(0, 4, 1); pc += 4;
    *c++ = A_ORR_IMM(0, 0, 0x20); pc += 4;
    *c++ = A_CMP_IMM(0, 0x65); pc += 4;
    int i_cli_rmv_1 = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_LDRB(0, 4, 2); pc += 4;
    *c++ = A_ORR_IMM(0, 0, 0x20); pc += 4;
    *c++ = A_CMP_IMM(0, 0x6D); pc += 4;
    int i_cli_rmv_2 = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_LDRB(0, 4, 3); pc += 4;
    *c++ = A_ORR_IMM(0, 0, 0x20); pc += 4;
    *c++ = A_CMP_IMM(0, 0x6F); pc += 4;
    int i_cli_rmv_3 = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_LDRB(0, 4, 4); pc += 4;
    *c++ = A_ORR_IMM(0, 0, 0x20); pc += 4;
    *c++ = A_CMP_IMM(0, 0x76); pc += 4;
    int i_cli_rmv_4 = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_LDRB(0, 4, 5); pc += 4;
    *c++ = A_ORR_IMM(0, 0, 0x20); pc += 4;
    *c++ = A_CMP_IMM(0, 0x65); pc += 4;
    int i_cli_rmv_5 = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_LDRB(0, 4, 6); pc += 4;
    *c++ = A_CMP_IMM(0, 0x20); pc += 4;
    int i_cli_rmv_sp = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_MOV_REG(5, 4); pc += 4;
    *c++ = A_ADD_IMM(5, 5, 6); pc += 4;
    uint32_t cli_rmv_s = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_LDRB(0, 5, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 0x20); pc += 4;
    int i_cli_rmv_s = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_ADD_IMM(5, 5, 1); pc += 4;
    *c++ = A_B(pc, cli_rmv_s); pc += 4;
    uint32_t cli_rmv_cp = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(6, 0x1D); pc += 4;
    *c++ = A_MOV_LSL(6, 6, 8); pc += 4;
    *c++ = A_ADD_IMM(6, 6, 0xA0); pc += 4;
    *c++ = A_MOV_IMM(7, 0); pc += 4;
    *c++ = A_LDRB_POST(0, 5, 1); pc += 4;
    *c++ = A_CMP_IMM(0, 0); pc += 4;
    int i_cli_rmv_cpn = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 0x20); pc += 4;
    int i_cli_rmv_cps = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(7, 10); pc += 4;
    int i_cli_rmv_cpf = (int)(c - rom); *c++ = A_BGE(pc, 0); pc += 4;
    *c++ = A_STRB_POST(0, 6, 1); pc += 4;
    *c++ = A_ADD_IMM(7, 7, 1); pc += 4;
    *c++ = A_B(pc, cli_rmv_cp + 16u); pc += 4;
    uint32_t cli_rmv_cpe = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(8, 0); pc += 4;
    *c++ = A_STRB(8, 6, 0); pc += 4;
    *c++ = A_CMP_IMM(7, 0); pc += 4;
    int i_cli_rmv_empty = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_MOV_IMM(1, 0x1D); pc += 4;
    *c++ = A_MOV_LSL(1, 1, 8); pc += 4;
    *c++ = A_ADD_IMM(1, 1, 0xA0); pc += 4;
    int i_cli_rmv_call = (int)(c - rom); *c++ = A_BL(pc, 0); pc += 4;
    *c++ = A_MOV_IMM(0, 1); pc += 4;
    int i_cli_rmv_done = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;

    uint32_t cli_try_fx_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_LDRB(0, 4, 0); pc += 4;
    *c++ = A_ORR_IMM(0, 0, 0x20); pc += 4;
    *c++ = A_CMP_IMM(0, 0x66); pc += 4;
    int ifx_fx_fail_12 = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_LDRB(0, 4, 1); pc += 4;
    *c++ = A_ORR_IMM(0, 0, 0x20); pc += 4;
    *c++ = A_CMP_IMM(0, 0x78); pc += 4;
    int ifx_fx_fail_28 = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_LDRB(0, 4, 2); pc += 4;
    *c++ = A_CMP_IMM(0, 0x20); pc += 4;
    int ifx_fx_fail_40 = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_MOV_REG(5, 4); pc += 4;
    *c++ = A_ADD_IMM(5, 5, 2); pc += 4;
    uint32_t fx_skip = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_LDRB(0, 5, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 0x20); pc += 4;
    int ifx_fx_reason_60 = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_ADD_IMM(5, 5, 1); pc += 4;
    int ifx_fx_skip_68 = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t fx_reason = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_CMP_IMM(0, 0x30); pc += 4;
    int ifx_fx_amp_76 = (int)(c - rom); *c++ = A_BLT(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 0x39); pc += 4;
    int ifx_fx_rok_84 = (int)(c - rom); *c++ = A_BLE(pc, 0); pc += 4;
    int ifx_fx_fail_88 = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t fx_amp = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_CMP_IMM(0, 0x26); pc += 4;
    int ifx_fx_fail_96 = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    uint32_t fx_rok = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(0, 10); pc += 4;
    *c++ = A_MOV_REG(1, 5); pc += 4;
    *c++ = A_MOV_IMM(12, 21); pc += 4;
    *c++ = A_SWI(21); pc += 4;
    *c++ = A_MOV_REG(6, 2); pc += 4;
    *c++ = A_MOV_REG(5, 1); pc += 4;
    *c++ = A_MOV_IMM(7, 0); pc += 4;
    *c++ = A_LDRB(0, 5, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 0); pc += 4;
    int ifx_fx_call_136 = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 0x0D); pc += 4;
    int ifx_fx_call_144 = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    uint32_t fx_sep = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_LDRB(0, 5, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 0x20); pc += 4;
    int ifx_fx_sepa_156 = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 0x2C); pc += 4;
    int ifx_fx_sepa_164 = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    int ifx_fx_arg_168 = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t fx_sepa = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_ADD_IMM(5, 5, 1); pc += 4;
    int ifx_fx_sep_176 = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t fx_arg = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_CMP_IMM(0, 0); pc += 4;
    int ifx_fx_call_184 = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 0x0D); pc += 4;
    int ifx_fx_call_192 = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 0x30); pc += 4;
    int ifx_fx_amp1_200 = (int)(c - rom); *c++ = A_BLT(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 0x39); pc += 4;
    int ifx_fx_aok_208 = (int)(c - rom); *c++ = A_BLE(pc, 0); pc += 4;
    int ifx_fx_fail_212 = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t fx_amp1 = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_CMP_IMM(0, 0x26); pc += 4;
    int ifx_fx_fail_220 = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    uint32_t fx_aok = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(0, 10); pc += 4;
    *c++ = A_MOV_REG(1, 5); pc += 4;
    *c++ = A_MOV_IMM(12, 21); pc += 4;
    *c++ = A_SWI(21); pc += 4;
    *c++ = A_MOV_REG(7, 2); pc += 4;
    *c++ = A_LDRB(0, 5, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 0); pc += 4;
    int i_fx_a2n = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 0x0D); pc += 4;
    int i_fx_a2r = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    uint32_t fx_sep2 = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_LDRB(0, 5, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 0x20); pc += 4;
    int i_fx_s2a = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 0x2C); pc += 4;
    int i_fx_s2b = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    int i_fx_a2g = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t fx_sep2a = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_ADD_IMM(5, 5, 1); pc += 4;
    *c++ = A_B(pc, fx_sep2); pc += 4;
    uint32_t fx_arg2 = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_CMP_IMM(0, 0); pc += 4;
    int i_fx_a2z = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 0x0D); pc += 4;
    int i_fx_a2z2 = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 0x30); pc += 4;
    int i_fx_a2d = (int)(c - rom); *c++ = A_BLT(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 0x39); pc += 4;
    int i_fx_a2okb = (int)(c - rom); *c++ = A_BLE(pc, 0); pc += 4;
    int i_fx_a2f = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t fx_amp2 = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_CMP_IMM(0, 0x26); pc += 4;
    int i_fx_a2f2 = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    uint32_t fx_a2ok = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(0, 10); pc += 4;
    *c++ = A_MOV_REG(1, 5); pc += 4;
    *c++ = A_MOV_IMM(12, 21); pc += 4;
    *c++ = A_SWI(21); pc += 4;
    *c++ = A_MOV_REG(8, 2); pc += 4;
    uint32_t fx_call = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_REG(0, 6); pc += 4;
    *c++ = A_MOV_REG(1, 7); pc += 4;
    *c++ = A_MOV_IMM(2, 0); pc += 4;
    *c++ = A_MOV_IMM(12, 6); pc += 4;
    *c++ = A_SWI(6); pc += 4;
    *c++ = A_MOV_IMM(0, 1); pc += 4;
    int ifx_fx_done_268 = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t fx_fail = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    int ifx_fx_nospec_272 = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    rom[ifx_fx_fail_12] = A_BNE(ROM_BASE_ADDR + (uint32_t)ifx_fx_fail_12 * 4, fx_fail);
    rom[ifx_fx_fail_28] = A_BNE(ROM_BASE_ADDR + (uint32_t)ifx_fx_fail_28 * 4, fx_fail);
    rom[ifx_fx_fail_40] = A_BNE(ROM_BASE_ADDR + (uint32_t)ifx_fx_fail_40 * 4, fx_fail);
    rom[ifx_fx_reason_60] = A_BNE(ROM_BASE_ADDR + (uint32_t)ifx_fx_reason_60 * 4, fx_reason);
    rom[ifx_fx_skip_68] = A_B(ROM_BASE_ADDR + (uint32_t)ifx_fx_skip_68 * 4, fx_skip);
    rom[ifx_fx_amp_76] = A_BLT(ROM_BASE_ADDR + (uint32_t)ifx_fx_amp_76 * 4, fx_amp);
    rom[ifx_fx_rok_84] = A_BLE(ROM_BASE_ADDR + (uint32_t)ifx_fx_rok_84 * 4, fx_rok);
    rom[i_fx_a2n] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_fx_a2n * 4, fx_call);
    rom[i_fx_a2r] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_fx_a2r * 4, fx_call);
    rom[i_fx_s2a] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_fx_s2a * 4, fx_sep2a);
    rom[i_fx_s2b] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_fx_s2b * 4, fx_sep2a);
    rom[i_fx_a2g] = A_B(ROM_BASE_ADDR + (uint32_t)i_fx_a2g * 4, fx_arg2);
    rom[i_fx_a2z] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_fx_a2z * 4, fx_call);
    rom[i_fx_a2z2] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_fx_a2z2 * 4, fx_call);
    rom[i_fx_a2d] = A_BLT(ROM_BASE_ADDR + (uint32_t)i_fx_a2d * 4, fx_amp2);
    rom[i_fx_a2okb] = A_BLE(ROM_BASE_ADDR + (uint32_t)i_fx_a2okb * 4, fx_a2ok);
    rom[i_fx_a2f] = A_B(ROM_BASE_ADDR + (uint32_t)i_fx_a2f * 4, fx_fail);
    rom[i_fx_a2f2] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_fx_a2f2 * 4, fx_fail);
    rom[ifx_fx_fail_88] = A_B(ROM_BASE_ADDR + (uint32_t)ifx_fx_fail_88 * 4, fx_fail);
    rom[ifx_fx_fail_96] = A_BNE(ROM_BASE_ADDR + (uint32_t)ifx_fx_fail_96 * 4, fx_fail);
    rom[ifx_fx_call_136] = A_BEQ(ROM_BASE_ADDR + (uint32_t)ifx_fx_call_136 * 4, fx_call);
    rom[ifx_fx_call_144] = A_BEQ(ROM_BASE_ADDR + (uint32_t)ifx_fx_call_144 * 4, fx_call);
    rom[ifx_fx_sepa_156] = A_BEQ(ROM_BASE_ADDR + (uint32_t)ifx_fx_sepa_156 * 4, fx_sepa);
    rom[ifx_fx_sepa_164] = A_BEQ(ROM_BASE_ADDR + (uint32_t)ifx_fx_sepa_164 * 4, fx_sepa);
    rom[ifx_fx_arg_168] = A_B(ROM_BASE_ADDR + (uint32_t)ifx_fx_arg_168 * 4, fx_arg);
    rom[ifx_fx_sep_176] = A_B(ROM_BASE_ADDR + (uint32_t)ifx_fx_sep_176 * 4, fx_sep);
    rom[ifx_fx_call_184] = A_BEQ(ROM_BASE_ADDR + (uint32_t)ifx_fx_call_184 * 4, fx_call);
    rom[ifx_fx_call_192] = A_BEQ(ROM_BASE_ADDR + (uint32_t)ifx_fx_call_192 * 4, fx_call);
    rom[ifx_fx_amp1_200] = A_BLT(ROM_BASE_ADDR + (uint32_t)ifx_fx_amp1_200 * 4, fx_amp1);
    rom[ifx_fx_aok_208] = A_BLE(ROM_BASE_ADDR + (uint32_t)ifx_fx_aok_208 * 4, fx_aok);
    rom[ifx_fx_fail_212] = A_B(ROM_BASE_ADDR + (uint32_t)ifx_fx_fail_212 * 4, fx_fail);
    rom[ifx_fx_fail_220] = A_BNE(ROM_BASE_ADDR + (uint32_t)ifx_fx_fail_220 * 4, fx_fail);
    uint32_t cli_try_esc_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_LDRB(0, 4, 0); pc += 4;
    *c++ = A_ORR_IMM(0, 0, 0x20); pc += 4;
    *c++ = A_CMP_IMM(0, 0x65); pc += 4;
    int i_esc_0 = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_LDRB(0, 4, 1); pc += 4;
    *c++ = A_ORR_IMM(0, 0, 0x20); pc += 4;
    *c++ = A_CMP_IMM(0, 0x73); pc += 4;
    int i_esc_1 = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_LDRB(0, 4, 2); pc += 4;
    *c++ = A_ORR_IMM(0, 0, 0x20); pc += 4;
    *c++ = A_CMP_IMM(0, 0x63); pc += 4;
    int i_esc_2 = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_LDRB(0, 4, 3); pc += 4;
    *c++ = A_CMP_IMM(0, 0x20); pc += 4;
    int i_esc_sp = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_MOV_REG(5, 4); pc += 4;
    *c++ = A_ADD_IMM(5, 5, 3); pc += 4;
    uint32_t esc_skip = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_LDRB(0, 5, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 0x20); pc += 4;
    int i_esc_sk = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_ADD_IMM(5, 5, 1); pc += 4;
    *c++ = A_B(pc, esc_skip); pc += 4;
    uint32_t esc_word = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_LDRB(0, 5, 0); pc += 4;
    *c++ = A_ORR_IMM(0, 0, 0x20); pc += 4;
    *c++ = A_CMP_IMM(0, 0x6F); pc += 4;
    int i_esc_o = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_LDRB(0, 5, 1); pc += 4;
    *c++ = A_ORR_IMM(0, 0, 0x20); pc += 4;
    *c++ = A_CMP_IMM(0, 0x6E); pc += 4;
    int i_esc_on = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 0x66); pc += 4;
    int i_esc_of1 = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_LDRB(0, 5, 2); pc += 4;
    *c++ = A_ORR_IMM(0, 0, 0x20); pc += 4;
    *c++ = A_CMP_IMM(0, 0x66); pc += 4;
    int i_esc_of2 = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_MOV_IMM(1, 0x16); pc += 4;
    *c++ = A_MOV_LSL(1, 1, 8); pc += 4;
    *c++ = A_ADD_IMM(1, 1, 0xC0); pc += 4;
    *c++ = A_LDRB(2, 1, 0); pc += 4;
    *c++ = A_AND_IMM(2, 2, 0xFD); pc += 4;
    *c++ = A_STRB(2, 1, 0); pc += 4;
    *c++ = A_MOV_IMM(0, 1); pc += 4;
    int i_esc_done = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t esc_on_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(1, 0x16); pc += 4;
    *c++ = A_MOV_LSL(1, 1, 8); pc += 4;
    *c++ = A_ADD_IMM(1, 1, 0xC0); pc += 4;
    *c++ = A_LDRB(2, 1, 0); pc += 4;
    *c++ = A_ORR_IMM(2, 2, 2); pc += 4;
    *c++ = A_STRB(2, 1, 0); pc += 4;
    *c++ = A_MOV_IMM(0, 1); pc += 4;
    int i_esc_ok = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t esc_fail_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    int i_esc_fail = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    /* *SET name value: OS_SetVarVal (SWI 23).  (e.g. *SET File$Path ...) */
    uint32_t cli_try_set_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_LDRB(0, 4, 0); pc += 4;
    *c++ = A_ORR_IMM(0, 0, 0x20); pc += 4;
    *c++ = A_CMP_IMM(0, 0x73); pc += 4;   /* 's' */
    int i_cli_set_0 = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_LDRB(0, 4, 1); pc += 4;
    *c++ = A_ORR_IMM(0, 0, 0x20); pc += 4;
    *c++ = A_CMP_IMM(0, 0x65); pc += 4;   /* 'e' */
    int i_cli_set_1 = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_LDRB(0, 4, 2); pc += 4;
    *c++ = A_ORR_IMM(0, 0, 0x20); pc += 4;
    *c++ = A_CMP_IMM(0, 0x74); pc += 4;   /* 't' */
    int i_cli_set_2 = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_LDRB(0, 4, 3); pc += 4;
    *c++ = A_CMP_IMM(0, 0x20); pc += 4;
    int i_cli_set_3 = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    /* name at r4+4; scan to space; NUL-terminate name; value after space */
    *c++ = A_ADD_IMM(1, 4, 4); pc += 4;
    *c++ = A_MOV_REG(6, 1); pc += 4;
    uint32_t cli_set_name = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_LDRB(0, 6, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 0x20); pc += 4;
    int i_cli_set_nmsp = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 0); pc += 4;
    int i_cli_set_nmend = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_ADD_IMM(6, 6, 1); pc += 4;
    *c++ = A_B(pc, cli_set_name); pc += 4;
    uint32_t cli_set_nmsp = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(0, 0); pc += 4;
    *c++ = A_STRB(0, 6, 0); pc += 4;      /* NUL-terminate name */
    /* value: r6+1 (after space); name in r1; OS_SetVarVal */
    *c++ = A_ADD_IMM(7, 6, 1); pc += 4;   /* value ptr */
    *c++ = A_MOV_REG(0, 1); pc += 4;      /* name */
    *c++ = A_MOV_REG(1, 7); pc += 4;      /* value string */
    *c++ = A_MOV_IMM(12, 23); pc += 4;
    *c++ = A_SWI(23); pc += 4;
    *c++ = A_MOV_IMM(0, 1); pc += 4;
    int i_cli_set_done = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    /* *SAVE name start end: OS_File 1 (multi-sector contiguous save). */
    uint32_t cli_try_save_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_LDRB(0, 4, 0); pc += 4;
    *c++ = A_ORR_IMM(0, 0, 0x20); pc += 4;
    *c++ = A_CMP_IMM(0, 0x73); pc += 4;   /* 's' */
    int i_cli_sv_0 = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_LDRB(0, 4, 1); pc += 4;
    *c++ = A_ORR_IMM(0, 0, 0x20); pc += 4;
    *c++ = A_CMP_IMM(0, 0x61); pc += 4;   /* 'a' */
    int i_cli_sv_1 = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_LDRB(0, 4, 2); pc += 4;
    *c++ = A_ORR_IMM(0, 0, 0x20); pc += 4;
    *c++ = A_CMP_IMM(0, 0x76); pc += 4;   /* 'v' */
    int i_cli_sv_2 = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_LDRB(0, 4, 3); pc += 4;
    *c++ = A_ORR_IMM(0, 0, 0x20); pc += 4;
    *c++ = A_CMP_IMM(0, 0x65); pc += 4;   /* 'e' */
    int i_cli_sv_3 = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_LDRB(0, 4, 4); pc += 4;
    *c++ = A_CMP_IMM(0, 0x20); pc += 4;
    int i_cli_sv_4 = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    /* name at r4+5; scan to space; NUL-terminate */
    *c++ = A_ADD_IMM(1, 4, 5); pc += 4;
    *c++ = A_MOV_REG(6, 1); pc += 4;
    uint32_t cli_sv_name = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_LDRB(0, 6, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 0x20); pc += 4;
    int i_cli_sv_nmsp = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 0); pc += 4;
    int i_cli_sv_nmend = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_ADD_IMM(6, 6, 1); pc += 4;
    *c++ = A_B(pc, cli_sv_name); pc += 4;
    uint32_t cli_sv_nmsp = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(0, 0); pc += 4;
    *c++ = A_STRB(0, 6, 0); pc += 4;
    /* scratch 0x1FA0: [0]name [4]start [8]end [12]name reload */
    *c++ = A_MOV_IMM(3, 0x1F); pc += 4;
    *c++ = A_MOV_LSL(3, 3, 8); pc += 4;
    *c++ = A_ADD_IMM(3, 3, 0xA0); pc += 4;
    *c++ = A_STR(1, 3, 0); pc += 4;        /* name ptr */
    /* parse start (after space) */
    *c++ = A_MOV_IMM(0, 10); pc += 4;
    *c++ = A_ADD_IMM(1, 6, 1); pc += 4;
    *c++ = A_MOV_IMM(12, 21); pc += 4;
    *c++ = A_SWI(21); pc += 4;
    *c++ = A_STR(2, 3, 4); pc += 4;        /* start */
    /* parse end (R1=terminator from previous read; then read) */
    *c++ = A_MOV_IMM(0, 10); pc += 4;
    *c++ = A_MOV_IMM(12, 21); pc += 4;
    *c++ = A_SWI(21); pc += 4;
    *c++ = A_STR(2, 3, 8); pc += 4;        /* end */
    /* OS_File 1 */
    *c++ = A_LDR(1, 3, 0); pc += 4;        /* name */
    *c++ = A_MOV_IMM(0, 1); pc += 4;
    *c++ = A_MOV_IMM(2, 0); pc += 4;       /* load */
    *c++ = A_MOV_IMM(3, 0); pc += 4;       /* exec (r3 clobbered; reload name after) */
    *c++ = A_MOV_IMM(4, 0x1F); pc += 4;
    *c++ = A_MOV_LSL(4, 4, 8); pc += 4;
    *c++ = A_ADD_IMM(4, 4, 0xA0); pc += 4;
    *c++ = A_LDR(4, 4, 4); pc += 4;        /* R4 start */
    *c++ = A_MOV_IMM(5, 0x1F); pc += 4;
    *c++ = A_MOV_LSL(5, 5, 8); pc += 4;
    *c++ = A_ADD_IMM(5, 5, 0xA0); pc += 4;
    *c++ = A_LDR(5, 5, 8); pc += 4;        /* R5 end */
    /* name in r1 was set; but r3 reused; name still in scratch[0]; reload r1 */
    *c++ = A_MOV_IMM(1, 0x1F); pc += 4;
    *c++ = A_MOV_LSL(1, 1, 8); pc += 4;
    *c++ = A_ADD_IMM(1, 1, 0xA0); pc += 4;
    *c++ = A_LDR(1, 1, 0); pc += 4;
    *c++ = A_MOV_IMM(12, 8); pc += 4;
    *c++ = A_SWI(8); pc += 4;
    *c++ = A_MOV_IMM(0, 1); pc += 4;
    int i_cli_sv_done = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    /* *LOAD name addr: resolve; read ceil(len/256) sectors to addr. */
    uint32_t cli_try_load_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_LDRB(0, 4, 0); pc += 4;
    *c++ = A_ORR_IMM(0, 0, 0x20); pc += 4;
    *c++ = A_CMP_IMM(0, 0x6C); pc += 4;   /* 'l' */
    int i_cli_ld_0 = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_LDRB(0, 4, 1); pc += 4;
    *c++ = A_ORR_IMM(0, 0, 0x20); pc += 4;
    *c++ = A_CMP_IMM(0, 0x6F); pc += 4;   /* 'o' */
    int i_cli_ld_1 = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_LDRB(0, 4, 2); pc += 4;
    *c++ = A_ORR_IMM(0, 0, 0x20); pc += 4;
    *c++ = A_CMP_IMM(0, 0x61); pc += 4;   /* 'a' */
    int i_cli_ld_2 = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_LDRB(0, 4, 3); pc += 4;
    *c++ = A_ORR_IMM(0, 0, 0x20); pc += 4;
    *c++ = A_CMP_IMM(0, 0x64); pc += 4;   /* 'd' */
    int i_cli_ld_3 = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_LDRB(0, 4, 4); pc += 4;
    *c++ = A_CMP_IMM(0, 0x20); pc += 4;
    int i_cli_ld_4 = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    /* name at r4+5; scan to space; NUL-terminate */
    *c++ = A_ADD_IMM(1, 4, 5); pc += 4;
    *c++ = A_MOV_REG(6, 1); pc += 4;
    uint32_t cli_ld_name = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_LDRB(0, 6, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 0x20); pc += 4;
    int i_cli_ld_nmsp = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 0); pc += 4;
    int i_cli_ld_nmend = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_ADD_IMM(6, 6, 1); pc += 4;
    *c++ = A_B(pc, cli_ld_name); pc += 4;
    uint32_t cli_ld_nmsp = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(0, 0); pc += 4;
    *c++ = A_STRB(0, 6, 0); pc += 4;
    /* scratch base 0x1FA0: [0]name [4]dest [8]srcsec [12]sectors */
    *c++ = A_MOV_IMM(2, 0x1F); pc += 4;
    *c++ = A_MOV_LSL(2, 2, 8); pc += 4;
    *c++ = A_ADD_IMM(2, 2, 0xA0); pc += 4;
    *c++ = A_STR(1, 2, 0); pc += 4;
    /* parse addr after space (OS_ReadUnsigned base10 -> R2) */
    *c++ = A_MOV_IMM(0, 10); pc += 4;
    *c++ = A_ADD_IMM(1, 6, 1); pc += 4;
    *c++ = A_MOV_IMM(12, 21); pc += 4;
    *c++ = A_SWI(21); pc += 4;
    *c++ = A_MOV_IMM(3, 0x1F); pc += 4;
    *c++ = A_MOV_LSL(3, 3, 8); pc += 4;
    *c++ = A_ADD_IMM(3, 3, 0xA0); pc += 4;
    *c++ = A_STR(2, 3, 4); pc += 4;        /* dest */
    /* name ptr */
    *c++ = A_LDR(1, 3, 0); pc += 4;
    BL_FWD(adfs_resolve_pc);
    *c++ = A_CMP_IMM(0, 0); pc += 4;
    int i_cli_ld_fail = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    /* file start sector (entry r8+22,23,24) -> scratch [8] */
    *c++ = A_LDRB(5, 8, 22); pc += 4;
    *c++ = A_LDRB(0, 8, 23); pc += 4;
    *c++ = A_MOV_LSL(0, 0, 8); pc += 4;
    *c++ = A_ORR_REG(5, 5, 0); pc += 4;
    *c++ = A_LDRB(0, 8, 24); pc += 4;
    *c++ = A_MOV_LSL(0, 0, 16); pc += 4;
    *c++ = A_ORR_REG(5, 5, 0); pc += 4;
    *c++ = A_MOV_IMM(3, 0x1F); pc += 4;
    *c++ = A_MOV_LSL(3, 3, 8); pc += 4;
    *c++ = A_ADD_IMM(3, 3, 0xA0); pc += 4;
    *c++ = A_STR(5, 3, 8); pc += 4;
    /* file length -> sectors -> scratch [12] */
    *c++ = A_LDRB(0, 8, 18); pc += 4;
    *c++ = A_LDRB(1, 8, 19); pc += 4;
    *c++ = A_MOV_LSL(1, 1, 8); pc += 4;
    *c++ = A_ORR_REG(0, 0, 1); pc += 4;
    *c++ = A_LDRB(1, 8, 20); pc += 4;
    *c++ = A_MOV_LSL(1, 1, 16); pc += 4;
    *c++ = A_ORR_REG(0, 0, 1); pc += 4;
    *c++ = A_LDRB(1, 8, 21); pc += 4;
    *c++ = A_MOV_LSL(1, 1, 24); pc += 4;
    *c++ = A_ORR_REG(0, 0, 1); pc += 4;
    *c++ = A_ADD_IMM(0, 0, 255); pc += 4;
    *c++ = A_LSR_IMM(0, 0, 8); pc += 4;
    *c++ = A_STR(0, 3, 12); pc += 4;       /* sectors */
    uint32_t cli_ld_sec = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    /* reload scratch */
    *c++ = A_MOV_IMM(3, 0x1F); pc += 4;
    *c++ = A_MOV_LSL(3, 3, 8); pc += 4;
    *c++ = A_ADD_IMM(3, 3, 0xA0); pc += 4;
    *c++ = A_LDR(9, 3, 12); pc += 4;       /* sectors */
    *c++ = A_CMP_IMM(9, 0); pc += 4;
    int i_cli_ld_done = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    /* dest r7 = scratch[4]; srcsec r5 = scratch[8] */
    *c++ = A_LDR(7, 3, 4); pc += 4;
    *c++ = A_LDR(5, 3, 8); pc += 4;
    BL_FWD(adfs_read_pc);   /* reads to r7, advances r7 */
    *c++ = A_CMP_IMM(0, 0); pc += 4;
    int i_cli_ld_rdfail = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    /* advance srcsec; decrement sectors (saved scratch; r9 clobbered by read) */
    *c++ = A_MOV_IMM(3, 0x1F); pc += 4;
    *c++ = A_MOV_LSL(3, 3, 8); pc += 4;
    *c++ = A_ADD_IMM(3, 3, 0xA0); pc += 4;
    *c++ = A_LDR(5, 3, 8); pc += 4;
    *c++ = A_ADD_IMM(5, 5, 1); pc += 4;
    *c++ = A_STR(5, 3, 8); pc += 4;
    *c++ = A_LDR(9, 3, 12); pc += 4;
    *c++ = A_SUB_IMM(9, 9, 1); pc += 4;
    *c++ = A_STR(9, 3, 12); pc += 4;
    /* persist dest (r7 advanced by read; r7=dest+256). store back scratch[4] */
    *c++ = A_STR(7, 3, 4); pc += 4;
    int i_cli_ld_sec = (int)(c - rom); *c++ = A_B(pc, cli_ld_sec); pc += 4;
    uint32_t cli_ld_done = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(0, 1); pc += 4;
    int i_cli_ld_ret = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t cli_ld_fail = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(0, 0); pc += 4;
    int i_cli_ld_ret2 = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    /* *CAT: list the current directory (root) names, one per line. */
    uint32_t cli_try_cat_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_LDRB(0, 4, 0); pc += 4;
    *c++ = A_ORR_IMM(0, 0, 0x20); pc += 4;
    *c++ = A_CMP_IMM(0, 0x63); pc += 4;   /* 'c' */
    int i_cli_cat_0 = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_LDRB(0, 4, 1); pc += 4;
    *c++ = A_ORR_IMM(0, 0, 0x20); pc += 4;
    *c++ = A_CMP_IMM(0, 0x61); pc += 4;   /* 'a' */
    int i_cli_cat_1 = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_LDRB(0, 4, 2); pc += 4;
    *c++ = A_ORR_IMM(0, 0, 0x20); pc += 4;
    *c++ = A_CMP_IMM(0, 0x74); pc += 4;   /* 't' */
    int i_cli_cat_2 = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_LDRB(0, 4, 3); pc += 4;
    *c++ = A_CMP_IMM(0, 0); pc += 4;
    int i_cli_cat_3 = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 0x20); pc += 4;
    int i_cli_cat_4 = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    uint32_t cli_cat_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(5, 0x1F); pc += 4;
    *c++ = A_MOV_LSL(5, 5, 8); pc += 4;
    *c++ = A_ADD_IMM(5, 5, 0x90); pc += 4;   /* 0x1F90 CSDSEC */
    *c++ = A_LDR(5, 5, 0); pc += 4;          /* current directory sector */
    *c++ = A_CMP_IMM(5, 0); pc += 4;
    int i_cli_cat_csd = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_MOV_IMM(5, 2); pc += 4;         /* default root */
    uint32_t cli_cat_csd = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(7, 0x38); pc += 4;
    *c++ = A_MOV_LSL(7, 7, 8); pc += 4;
    BL_FWD(adfs_read_dir_pc);
    *c++ = A_CMP_IMM(0, 0); pc += 4;
    int i_cli_cat_fail = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_MOV_IMM(7, 0x38); pc += 4;
    *c++ = A_MOV_LSL(7, 7, 8); pc += 4;
    *c++ = A_ADD_IMM(7, 7, 5); pc += 4;    /* first entry */
    *c++ = A_MOV_IMM(9, 47); pc += 4;
    uint32_t cli_cat_scan = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_LDRB(0, 7, 0); pc += 4;
    *c++ = A_AND_IMM(0, 0, 0x7F); pc += 4;
    *c++ = A_CMP_IMM(0, 0); pc += 4;
    int i_cli_cat_end = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    /* print name: copy up to 10 bytes masked 0x7F, stop on 0/0x0D */
    *c++ = A_MOV_REG(6, 7); pc += 4;
    *c++ = A_MOV_IMM(8, 10); pc += 4;
    uint32_t cli_cat_nm = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_LDRB(0, 6, 0); pc += 4;
    *c++ = A_AND_IMM(0, 0, 0x7F); pc += 4;
    *c++ = A_CMP_IMM(0, 0); pc += 4;
    int i_cli_cat_nmz = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 0x0D); pc += 4;
    int i_cli_cat_nmd = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_MOV_IMM(12, 0); pc += 4;
    *c++ = A_SWI(0); pc += 4;
    *c++ = A_ADD_IMM(6, 6, 1); pc += 4;
    *c++ = A_SUBS_IMM(8, 8, 1); pc += 4;
    int i_cli_cat_nm = (int)(c - rom); *c++ = A_BNE(pc, cli_cat_nm); pc += 4;
    uint32_t cli_cat_nmd = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(12, 3); pc += 4;
    *c++ = A_SWI(3); pc += 4;
    *c++ = A_ADD_IMM(7, 7, 26); pc += 4;
    *c++ = A_SUBS_IMM(9, 9, 1); pc += 4;
    int i_cli_cat_scan = (int)(c - rom); *c++ = A_BNE(pc, cli_cat_scan); pc += 4;
    uint32_t cli_cat_done = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(0, 1); pc += 4;
    int i_cli_cat_done = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t cli_cat_fail = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(0, 0); pc += 4;
    int i_cli_cat_fail2 = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t cli_no_special_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(5, 0x56);      pc += 4;
    *c++ = A_MOV_LSL(5, 5, 4);      pc += 4;
    *c++ = A_ADD_IMM(5, 5, 4);      pc += 4;   /* 0x564 */
    *c++ = A_LDR(5, 5, 0);          pc += 4;   /* module-list head */
    uint32_t cli_module_loop = pc;
    *c++ = A_CMP_IMM(5, 0);         pc += 4;
    int i_cli_no_module = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_LDR(6, 5, 24);         pc += 4;   /* +24 help & command keyword table (PRM) */
    *c++ = A_CMP_IMM(6, 0);         pc += 4;
    int i_cli_no_table = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    uint32_t cli_cmd_loop = pc;
    *c++ = A_LDR(7, 6, 0);          pc += 4;   /* command name */
    *c++ = A_CMP_IMM(7, 0);         pc += 4;
    int i_cli_no_cmd = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_MOV_REG(8, 4);         pc += 4;
    *c++ = A_MOV_REG(9, 7);         pc += 4;
    uint32_t cli_cmp_loop = pc;
    *c++ = A_LDRB_POST(10, 8, 1);   pc += 4;
    *c++ = A_LDRB_POST(0, 9, 1);    pc += 4;
    /* G05: a word end in the typed command accepts any prefix (abbreviation). */
    *c++ = A_CMP_IMM(10, 0);        pc += 4;
    int i_cli_ab1 = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(10, 0x20);     pc += 4;
    int i_cli_ab2 = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 0);         pc += 4;
    int i_cli_name_end = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_R(10, 0);          pc += 4;
    int i_cli_cmp_fail = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_B(pc, cli_cmp_loop);   pc += 4;
    uint32_t cli_name_end_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_CMP_IMM(10, 0);        pc += 4;
    int i_cli_zero = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(10, 0x20);     pc += 4;
    int i_cli_space = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    uint32_t cli_match_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_LDR(7, 6, 4);          pc += 4;   /* code offset */
    *c++ = A_ADD_REG(7, 5, 7);      pc += 4;
    *c++ = A_MOV_REG(14, 15);       pc += 4;
    *c++ = A_MOV_REG(15, 7);        pc += 4;
    *c++ = A_MOV_IMM(0, 1);         pc += 4;
    int i_cli_finish = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t cli_cmd_next_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_ADD_IMM(6, 6, 12);     pc += 4;
    *c++ = A_B(pc, cli_cmd_loop);   pc += 4;
    uint32_t cli_next_module_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_LDR(5, 5, 0);          pc += 4;
    *c++ = A_B(pc, cli_module_loop); pc += 4;
    uint32_t cli_not_found_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(0, 6);         pc += 4;
    *c++ = A_MOV_IMM(1, 0x38); pc += 4;
    *c++ = A_MOV_LSL(1, 1, 20); pc += 4;
    *c++ = A_ADD_IMM(1, 1, 462304 & 0xFF0000u); pc += 4;
    *c++ = A_ADD_IMM(1, 1, 462304 & 0xFF00u); pc += 4;
    *c++ = A_ADD_IMM(1, 1, 462304 & 0xFFu); pc += 4;
    *c++ = A_BL(pc, raise_err_pc);  pc += 4;
    *c++ = A_MOV_IMM(2, 0x374);     pc += 4;
    *c++ = A_MOV_IMM(3, 1);         pc += 4;
    *c++ = A_STR(3, 2, 0);          pc += 4;   /* unknown-command marker */
    *c++ = A_MOV_IMM(0, 0);         pc += 4;
    int i_cli_not_done = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    rom[i_cli_no_module] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_cli_no_module * 4, cli_not_found_pc);
    rom[i_cli_no_table] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_cli_no_table * 4, cli_next_module_pc);
    rom[i_cli_no_cmd] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_cli_no_cmd * 4, cli_next_module_pc);
    rom[i_cli_ab1] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_cli_ab1 * 4, cli_match_pc);
    rom[i_cli_ab2] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_cli_ab2 * 4, cli_match_pc);
    rom[i_cli_name_end] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_cli_name_end * 4, cli_name_end_pc);
    rom[i_cli_cmp_fail] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_cli_cmp_fail * 4, cli_cmd_next_pc);
    rom[i_cli_zero] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_cli_zero * 4, cli_match_pc);
    rom[i_cli_space] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_cli_space * 4, cli_cmd_next_pc);

    /* OS_File (object info, R0=0): return type/length for a resource. */
    uint32_t fileinfo_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_REG(7, 0);         pc += 4;   /* reason (0 or 5) */
    *c++ = A_MOV_REG(4, 1);         pc += 4;   /* filename */
    *c++ = A_MOV_REG(0, 1);         pc += 4;
    int i_fileinfo_canon = (int)(c - rom); *c++ = A_BL(pc, 0); pc += 4;
    *c++ = A_MOV_REG(4, 0);         pc += 4;   /* canonical name */
    *c++ = A_MOV_IMM(5, 0x38);      pc += 4;
    *c++ = A_MOV_LSL(5, 5, 20);     pc += 4;
    *c++ = A_ADD_IMM(5, 5, R2_RESOURCE_TABLE_OFF & 0xFF0000u); pc += 4;
    *c++ = A_ADD_IMM(5, 5, R2_RESOURCE_TABLE_OFF & 0xFF00u);   pc += 4;
    *c++ = A_ADD_IMM(5, 5, R2_RESOURCE_TABLE_OFF & 0xFFu);     pc += 4;
    uint32_t fileinfo_loop = pc;
    *c++ = A_LDR(6, 5, 0);          pc += 4;
    *c++ = A_CMP_IMM(6, 0);         pc += 4;
    int i_fileinfo_no = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_MOV_REG(0, 4);         pc += 4;
    *c++ = A_MOV_REG(1, 6);         pc += 4;
    uint32_t fileinfo_cmp = pc;
    *c++ = A_LDRB_POST(2, 0, 1);    pc += 4;
    *c++ = A_LDRB_POST(3, 1, 1);    pc += 4;
    *c++ = A_CMP_IMM(2, 0);         pc += 4;
    int i_fileinfo_endcmp = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_ORR_IMM(2, 2, 0x20);   pc += 4;
    *c++ = A_ORR_IMM(3, 3, 0x20);   pc += 4;
    *c++ = A_CMP_R(2, 3);           pc += 4;
    int i_fileinfo_next = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_B(pc, fileinfo_cmp);   pc += 4;
    uint32_t fileinfo_endcmp_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_CMP_IMM(3, 0);         pc += 4;
    int i_fileinfo_next2 = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_LDR(4, 5, 8);          pc += 4;   /* length */
    *c++ = A_CMP_IMM(7, 5);         pc += 4;
    int i_fileinfo_r5 = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_MOV_IMM(2, 0x8C);      pc += 4;
    *c++ = A_STR(4, 2, 0);          pc += 4;   /* reason 0 length */
    int i_fileinfo_len_done = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t fileinfo_r5_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(2, 0x350);     pc += 4;
    *c++ = A_STR(4, 2, 0);          pc += 4;   /* reason 5 length */
    uint32_t fileinfo_len_done_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(0, 1);         pc += 4;   /* file type */
    *c++ = A_MOV_IMM(2, 0);         pc += 4;
    *c++ = A_MOV_IMM(3, 0);         pc += 4;
    *c++ = A_MOV_IMM(5, 0);         pc += 4;
    int i_fileinfo_done = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t fileinfo_next_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_ADD_IMM(5, 5, 12);     pc += 4;
    *c++ = A_B(pc, fileinfo_loop);  pc += 4;
    uint32_t fileinfo_no_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(5, 0x32);       pc += 4;
    *c++ = A_MOV_LSL(5, 5, 8);       pc += 4;
    *c++ = A_LDR(6, 5, 0);           pc += 4;
    *c++ = A_CMP_IMM(6, 0);          pc += 4;
    int i_info_ov_none = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_MOV_REG(0, 4);          pc += 4;
    *c++ = A_MOV_REG(1, 6);          pc += 4;
    uint32_t info_ov_cmp = pc;
    *c++ = A_LDRB_POST(2, 0, 1);     pc += 4;
    *c++ = A_LDRB_POST(3, 1, 1);     pc += 4;
    *c++ = A_CMP_IMM(2, 0);          pc += 4;
    int i_info_ov_end = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_ORR_IMM(2, 2, 0x20);    pc += 4;
    *c++ = A_ORR_IMM(3, 3, 0x20);    pc += 4;
    *c++ = A_CMP_R(2, 3);            pc += 4;
    int i_info_ov_next = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_B(pc, info_ov_cmp);     pc += 4;
    uint32_t info_ov_end_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_CMP_IMM(3, 0);          pc += 4;
    int i_info_ov_next2 = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    int i_info_ov_call = (int)(c - rom); *c++ = A_BL(pc, 0); pc += 4;
    int i_fileinfo_finish = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t info_ov_none_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(0, 1);          pc += 4;
    *c++ = A_MOV_IMM(1, 0x38); pc += 4;
    *c++ = A_MOV_LSL(1, 1, 20); pc += 4;
    *c++ = A_ADD_IMM(1, 1, 462144 & 0xFF0000u); pc += 4;
    *c++ = A_ADD_IMM(1, 1, 462144 & 0xFF00u); pc += 4;
    *c++ = A_ADD_IMM(1, 1, 462144 & 0xFFu); pc += 4;
    *c++ = A_BL(pc, raise_err_pc);   pc += 4;
    *c++ = A_MOV_IMM(2, 0x36C);      pc += 4;
    *c++ = A_MOV_IMM(3, 1);          pc += 4;
    *c++ = A_STR(3, 2, 0);           pc += 4;
    *c++ = A_MOV_IMM(0, 0);          pc += 4;
    int i_info_miss_finish = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    rom[i_info_ov_none] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_info_ov_none * 4, info_ov_none_pc);
    rom[i_info_ov_end] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_info_ov_end * 4, info_ov_end_pc);
    rom[i_info_ov_next] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_info_ov_next * 4, info_ov_none_pc);
    rom[i_info_ov_next2] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_info_ov_next2 * 4, info_ov_none_pc);
    uint32_t fileinfo_finish_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    int i_fileinfo_epilogue = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    rom[i_fileinfo_finish] = A_B(ROM_BASE_ADDR + (uint32_t)i_fileinfo_finish * 4, fileinfo_finish_pc);
    rom[i_info_miss_finish] = A_B(ROM_BASE_ADDR + (uint32_t)i_info_miss_finish * 4, fileinfo_finish_pc);
    rom[i_fileinfo_no] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_fileinfo_no * 4, fileinfo_no_pc);
    rom[i_fileinfo_next] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_fileinfo_next * 4, fileinfo_next_pc);
    rom[i_fileinfo_next2] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_fileinfo_next2 * 4, fileinfo_next_pc);
    rom[i_fileinfo_endcmp] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_fileinfo_endcmp * 4, fileinfo_endcmp_pc);
    rom[i_fileinfo_r5] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_fileinfo_r5 * 4, fileinfo_r5_pc);
    rom[i_fileinfo_len_done] = A_B(ROM_BASE_ADDR + (uint32_t)i_fileinfo_len_done * 4, fileinfo_len_done_pc);
    rom[i_fileinfo_done] = A_B(ROM_BASE_ADDR + (uint32_t)i_fileinfo_done * 4, fileinfo_finish_pc);

    /* OS_Args: reasons 0/2/3 operate on the handle in r0. */
    uint32_t args_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_CMP_IMM(0, 1);          pc += 4;
    int i_args_bad0 = (int)(c - rom); *c++ = A_BLT(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 5);          pc += 4;
    int i_args_bad1 = (int)(c - rom); *c++ = A_BGE(pc, 0); pc += 4;
    *c++ = A_SUB_IMM(4, 0, 1);       pc += 4;
    *c++ = A_MOV_LSL(4, 4, 4);       pc += 4;
    *c++ = A_ADD_IMM(4, 4, 0x1400u); pc += 4;
    *c++ = A_CMP_IMM(1, 0);          pc += 4;
    int i_args_extent = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(1, 2);          pc += 4;
    int i_args_ptr = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(1, 3);          pc += 4;
    int i_args_set = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    int i_args_bad = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t args_extent_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_LDR(2, 4, 8);           pc += 4;
    *c++ = A_MOV_IMM(3, 0);          pc += 4;
    int i_args_done2 = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t args_ptr_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_LDR(2, 4, 12);          pc += 4;
    *c++ = A_MOV_IMM(3, 0);          pc += 4;
    int i_args_done3 = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t args_set_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_STR(2, 4, 12);          pc += 4;
    *c++ = A_MOV_IMM(2, 0);          pc += 4;
    *c++ = A_MOV_IMM(3, 0);          pc += 4;
    int i_args_done4 = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t args_bad_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(0, 2);          pc += 4;
    *c++ = A_MOV_IMM(1, 0x38); pc += 4;
    *c++ = A_MOV_LSL(1, 1, 20); pc += 4;
    *c++ = A_ADD_IMM(1, 1, 462176 & 0xFF0000u); pc += 4;
    *c++ = A_ADD_IMM(1, 1, 462176 & 0xFF00u); pc += 4;
    *c++ = A_ADD_IMM(1, 1, 462176 & 0xFFu); pc += 4;
    *c++ = A_BL(pc, raise_err_pc);   pc += 4;
    *c++ = A_MOV_IMM(0, 0);          pc += 4;
    int i_args_bad_done = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;

    /* OS_GBPB read bytes: copy up to R2 bytes from the handle in R0 at file
     * offset R3 into the buffer at R1. */
    uint32_t gbpb_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    /* R0 = reason (0 catalogue, 3/4 read), R1 = handle, R2 = buffer,
     * R3 = count, R4 = start offset for reason 3. */
    *c++ = A_CMP_IMM(0, 0);          pc += 4;
    int i_gbpb_zero = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 3);          pc += 4;
    int i_gbpb_r3 = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 4);          pc += 4;
    int i_gbpb_r4 = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 6);          pc += 4;
    int i_gbpb_csdir = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    int i_gbpb_bad = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t gbpb_csdir_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(3, 0);          pc += 4;
    *c++ = A_STRB(3, 2, 0);          pc += 4;   /* zero byte */
    *c++ = A_MOV_IMM(3, 1);          pc += 4;
    *c++ = A_STRB(3, 2, 1);          pc += 4;   /* name length */
    *c++ = A_MOV_IMM(3, 0x24);       pc += 4;
    *c++ = A_STRB(3, 2, 2);          pc += 4;   /* '$' */
    *c++ = A_MOV_IMM(3, 0);          pc += 4;
    *c++ = A_STRB(3, 2, 3);          pc += 4;   /* privilege */
    int i_gbpb_csdone = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t gbpb_read_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_CMP_IMM(1, 1);          pc += 4;
    int i_gbpb_low = (int)(c - rom); *c++ = A_BLT(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(1, 5);          pc += 4;
    int i_gbpb_high = (int)(c - rom); *c++ = A_BGE(pc, 0); pc += 4;
    *c++ = A_SUB_IMM(6, 1, 1);       pc += 4;
    *c++ = A_MOV_LSL(6, 6, 4);       pc += 4;
    *c++ = A_ADD_IMM(6, 6, 0x1400u); pc += 4;
    *c++ = A_MOV_REG(10, 4);         pc += 4;   /* start offset */
    *c++ = A_CMP_IMM(0, 4);          pc += 4;
    int i_gbpb_cur = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    int i_gbpb_off = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t gbpb_cur_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_LDR(10, 6, 12);         pc += 4;   /* current position */
    uint32_t gbpb_off_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_REG(11, 1);         pc += 4;   /* preserve handle */
    *c++ = A_MOV_REG(0, 1);          pc += 4;   /* handle */
    *c++ = A_MOV_REG(1, 2);          pc += 4;   /* buffer */
    *c++ = A_MOV_REG(2, 3);          pc += 4;   /* count */
    *c++ = A_MOV_REG(3, 10);         pc += 4;   /* offset */
    *c++ = A_MOV_REG(4, 1);          pc += 4;   /* buffer */
    *c++ = A_MOV_REG(5, 2);          pc += 4;   /* count */
    *c++ = A_LDR(8, 6, 8);           pc += 4;   /* extent */
    *c++ = A_CMP_R(3, 8);            pc += 4;
    int i_gbpb_none = (int)(c - rom); *c++ = A_BGE(pc, 0); pc += 4;
    *c++ = A_SUB_REG(9, 8, 3);       pc += 4;   /* available */
    *c++ = A_CMP_R(5, 9);            pc += 4;
    int i_gbpb_noclamp = (int)(c - rom); *c++ = A_BLE(pc, 0); pc += 4;
    *c++ = A_MOV_REG(5, 9);          pc += 4;   /* clamp count */
    uint32_t gbpb_noclamp_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_LDR(7, 6, 4);           pc += 4;   /* start pointer */
    *c++ = A_ADD_REG(7, 7, 3);       pc += 4;   /* source */
    *c++ = A_MOV_REG(10, 5);         pc += 4;
    *c++ = A_CMP_IMM(10, 0);         pc += 4;
    int i_gbpb_nocopy = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    uint32_t gbpb_copy_loop = pc;
    *c++ = A_LDRB_POST(0, 7, 1);     pc += 4;
    *c++ = A_STRB_POST(0, 4, 1);     pc += 4;
    *c++ = A_SUBS_IMM(10, 10, 1);    pc += 4;
    *c++ = A_BNE(pc, gbpb_copy_loop); pc += 4;
    uint32_t gbpb_after_copy_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_REG(10, 4);         pc += 4;   /* buffer end */
    *c++ = A_ADD_REG(3, 3, 5);       pc += 4;   /* next offset */
    *c++ = A_SUB_REG(2, 2, 5);       pc += 4;   /* remaining */
    *c++ = A_MOV_REG(4, 3);          pc += 4;
    *c++ = A_MOV_REG(3, 2);          pc += 4;
    *c++ = A_MOV_REG(2, 10);         pc += 4;
    *c++ = A_MOV_REG(1, 11);         pc += 4;   /* handle */
    *c++ = A_STR(4, 6, 12);          pc += 4;   /* position */
    *c++ = A_MOV_IMM(7, 0x320);      pc += 4;
    *c++ = A_LDR(8, 7, 0);           pc += 4;
    *c++ = A_ADD_REG(8, 8, 5);       pc += 4;
    *c++ = A_STR(8, 7, 0);           pc += 4;   /* bytes transferred */
    int i_gbpb_done = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t gbpb_none_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_REG(2, 1);          pc += 4;   /* buffer unchanged */
    *c++ = A_MOV_REG(4, 3);          pc += 4;   /* next offset */
    *c++ = A_MOV_REG(3, 5);          pc += 4;   /* remaining = count */
    *c++ = A_MOV_REG(1, 11);         pc += 4;   /* handle */
    int i_gbpb_none_done = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t gbpb_bad_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(0, 2);          pc += 4;
    *c++ = A_MOV_IMM(1, 0x38); pc += 4;
    *c++ = A_MOV_LSL(1, 1, 20); pc += 4;
    *c++ = A_ADD_IMM(1, 1, 462176 & 0xFF0000u); pc += 4;
    *c++ = A_ADD_IMM(1, 1, 462176 & 0xFF00u); pc += 4;
    *c++ = A_ADD_IMM(1, 1, 462176 & 0xFFu); pc += 4;
    *c++ = A_BL(pc, raise_err_pc);   pc += 4;
    *c++ = A_MOV_IMM(0, 0);          pc += 4;
    int i_gbpb_bad_done = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t gbpb_return_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_ADD_IMM(13, 13, 4);     pc += 4;   /* drop saved r4 */
    *c++ = A_LDMIA(13, 0x47E0u);     pc += 4;   /* restore r5-r10, lr */
    *c++ = A_MOVS_PC_R14;            pc += 4;
    rom[i_gbpb_r3] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_gbpb_r3 * 4, gbpb_read_pc);
    rom[i_gbpb_r4] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_gbpb_r4 * 4, gbpb_read_pc);
    rom[i_gbpb_bad] = A_B(ROM_BASE_ADDR + (uint32_t)i_gbpb_bad * 4, gbpb_bad_pc);
    rom[i_gbpb_csdir] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_gbpb_csdir * 4, gbpb_csdir_pc);
    rom[i_gbpb_low] = A_BLT(ROM_BASE_ADDR + (uint32_t)i_gbpb_low * 4, gbpb_bad_pc);
    rom[i_gbpb_high] = A_BGE(ROM_BASE_ADDR + (uint32_t)i_gbpb_high * 4, gbpb_bad_pc);
    rom[i_gbpb_cur] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_gbpb_cur * 4, gbpb_cur_pc);
    rom[i_gbpb_off] = A_B(ROM_BASE_ADDR + (uint32_t)i_gbpb_off * 4, gbpb_off_pc);
    rom[i_gbpb_noclamp] = A_BLE(ROM_BASE_ADDR + (uint32_t)i_gbpb_noclamp * 4, gbpb_noclamp_pc);
    rom[i_gbpb_nocopy] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_gbpb_nocopy * 4, gbpb_after_copy_pc);
    rom[i_gbpb_none] = A_BGE(ROM_BASE_ADDR + (uint32_t)i_gbpb_none * 4, gbpb_none_pc);

    /* OS_GBPB reason 0: enumerate resource names at index R3 into the
     * caller's buffer, packed NUL-terminated.  Returns R2 = remaining count,
     * R3 = next index, R4 = entries read. */
    uint32_t gbpb_dir_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_REG(4, 1);          pc += 4;   /* buffer */
    *c++ = A_MOV_REG(5, 2);          pc += 4;   /* remaining count */
    *c++ = A_MOV_REG(6, 3);          pc += 4;   /* index */
    *c++ = A_MOV_IMM(9, 0);          pc += 4;   /* entries read */
    *c++ = A_MOV_LSL(7, 6, 1);       pc += 4;
    *c++ = A_ADD_REG(7, 7, 6);       pc += 4;
    *c++ = A_MOV_LSL(7, 7, 2);       pc += 4;   /* index * 12 */
    *c++ = A_MOV_IMM(8, 0x38);       pc += 4;
    *c++ = A_MOV_LSL(8, 8, 20);      pc += 4;
    *c++ = A_ADD_IMM(8, 8, R2_RESOURCE_TABLE_OFF & 0xFF0000u); pc += 4;
    *c++ = A_ADD_IMM(8, 8, R2_RESOURCE_TABLE_OFF & 0xFF00u);   pc += 4;
    *c++ = A_ADD_IMM(8, 8, R2_RESOURCE_TABLE_OFF & 0xFFu);     pc += 4;
    *c++ = A_ADD_REG(7, 7, 8);       pc += 4;
    uint32_t gbpb_dir_loop = pc;
    *c++ = A_CMP_IMM(5, 0);          pc += 4;
    int i_dir_done = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_LDR(8, 7, 0);           pc += 4;   /* name pointer */
    *c++ = A_CMP_IMM(8, 0);          pc += 4;
    int i_dir_end = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    uint32_t gbpb_dir_copy = pc;
    *c++ = A_LDRB_POST(10, 8, 1);    pc += 4;
    *c++ = A_STRB_POST(10, 4, 1);    pc += 4;
    *c++ = A_CMP_IMM(10, 0);         pc += 4;
    *c++ = A_BNE(pc, gbpb_dir_copy); pc += 4;
    *c++ = A_ADD_IMM(9, 9, 1);       pc += 4;
    *c++ = A_ADD_IMM(6, 6, 1);       pc += 4;
    *c++ = A_ADD_IMM(7, 7, 12);      pc += 4;
    *c++ = A_SUB_IMM(5, 5, 1);       pc += 4;
    *c++ = A_B(pc, gbpb_dir_loop);   pc += 4;
    uint32_t gbpb_dir_done_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_REG(2, 5);          pc += 4;   /* remaining */
    *c++ = A_MOV_REG(3, 6);          pc += 4;   /* next index */
    *c++ = A_MOV_REG(4, 9);          pc += 4;   /* entries read */
    *c++ = A_MOV_IMM(8, 0x35C);      pc += 4;
    *c++ = A_STR(9, 8, 0);           pc += 4;   /* entries marker */
    *c++ = A_MOV_IMM(8, 0x360);      pc += 4;
    *c++ = A_STR(6, 8, 0);           pc += 4;   /* next index marker */
    int i_dir_done_branch = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    rom[i_dir_done] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_dir_done * 4, gbpb_dir_done_pc);
    rom[i_dir_end] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_dir_end * 4, gbpb_dir_done_pc);
    rom[i_gbpb_zero] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_gbpb_zero * 4, gbpb_dir_pc);

    /* OS_FSControl: reason 0 selects a named FS from the mount table,
     * reason 1 deselects, reason 21 returns the active FS identity. */
    uint32_t fsc_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_REG(7, 0);          pc += 4;   /* reason */
    *c++ = A_CMP_IMM(7, 0);          pc += 4;
    int i_fsc_select = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(7, 1);          pc += 4;
    int i_fsc_deselect = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(7, 2);          pc += 4;
    int i_fsc_add = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(7, 3);          pc += 4;
    int i_fsc_remove = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(7, 5);          pc += 4;
    int i_fsc_free = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(7, 21);         pc += 4;
    int i_fsc_readname = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_MOV_IMM(0, 0);          pc += 4;
    int i_fsc_done = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;

    /* OS_FSControl 5: R0 = total free bytes, R1 = largest creatable
     * object in bytes (public FileCore_FreeSpace). */
    uint32_t fsc_free_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    int i_fsc_free_call = (int)(c - rom); *c++ = A_BL(pc, 0); pc += 4;
    int i_fsc_free_done = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;

    uint32_t fsc_select_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(4, 0x338);      pc += 4;
    *c++ = A_LDR(4, 4, 0);           pc += 4;   /* RAM mount table */
    *c++ = A_MOV_IMM(5, 0x33C);      pc += 4;
    *c++ = A_LDR(5, 5, 0);           pc += 4;   /* mount count */
    *c++ = A_MOV_IMM(6, 0);          pc += 4;
    uint32_t fsc_sel_loop = pc;
    *c++ = A_CMP_R(6, 5);            pc += 4;
    int i_fsc_sel_no = (int)(c - rom); *c++ = A_BGE(pc, 0); pc += 4;
    *c++ = A_LDR(8, 4, 4);           pc += 4;   /* entry name */
    *c++ = A_MOV_REG(9, 1);          pc += 4;   /* requested name */
    uint32_t fsc_sel_cmp = pc;
    *c++ = A_LDRB_POST(0, 9, 1);     pc += 4;
    *c++ = A_LDRB_POST(2, 8, 1);     pc += 4;
    *c++ = A_CMP_IMM(0, 0);          pc += 4;
    int i_fsc_sel_end = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_ORR_IMM(0, 0, 0x20);    pc += 4;
    *c++ = A_ORR_IMM(2, 2, 0x20);    pc += 4;
    *c++ = A_CMP_R(0, 2);            pc += 4;
    int i_fsc_sel_next = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_B(pc, fsc_sel_cmp);     pc += 4;
    uint32_t fsc_sel_end_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_CMP_IMM(2, 0);          pc += 4;
    int i_fsc_sel_end2 = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_LDR(8, 4, 0);           pc += 4;   /* FS number */
    *c++ = A_MOV_IMM(9, 0x324);      pc += 4;
    *c++ = A_STR(8, 9, 0);           pc += 4;   /* activate */
    *c++ = A_MOV_IMM(0, 1);          pc += 4;
    *c++ = A_MOV_IMM(9, 0x340);      pc += 4;
    *c++ = A_STR(0, 9, 0);           pc += 4;   /* select marker */
    int i_fsc_sel_ok = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t fsc_sel_next_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_ADD_IMM(4, 4, 16);      pc += 4;
    *c++ = A_ADD_IMM(6, 6, 1);       pc += 4;
    *c++ = A_B(pc, fsc_sel_loop);    pc += 4;
    uint32_t fsc_sel_none_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(0, 4);          pc += 4;
    *c++ = A_MOV_IMM(1, 0x38); pc += 4;
    *c++ = A_MOV_LSL(1, 1, 20); pc += 4;
    *c++ = A_ADD_IMM(1, 1, 462240 & 0xFF0000u); pc += 4;
    *c++ = A_ADD_IMM(1, 1, 462240 & 0xFF00u); pc += 4;
    *c++ = A_ADD_IMM(1, 1, 462240 & 0xFFu); pc += 4;
    *c++ = A_BL(pc, raise_err_pc);   pc += 4;
    *c++ = A_MOV_IMM(0, 0);          pc += 4;
    *c++ = A_MOV_IMM(9, 0x340);      pc += 4;
    *c++ = A_STR(0, 9, 0);           pc += 4;
    int i_fsc_sel_fail = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;

    uint32_t fsc_deselect_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(4, 0);          pc += 4;
    *c++ = A_MOV_IMM(5, 0x324);      pc += 4;
    *c++ = A_STR(4, 5, 0);           pc += 4;   /* active FS = none */
    *c++ = A_MOV_IMM(0, 1);          pc += 4;
    *c++ = A_MOV_IMM(5, 0x344);      pc += 4;
    *c++ = A_STR(0, 5, 0);           pc += 4;   /* deselect marker */
    int i_fsc_deselect_done = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;

    uint32_t fsc_add_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(4, 0x338);      pc += 4;
    *c++ = A_LDR(4, 4, 0);           pc += 4;
    *c++ = A_MOV_IMM(5, 0x33C);      pc += 4;
    *c++ = A_LDR(5, 5, 0);           pc += 4;
    *c++ = A_CMP_IMM(5, 4);          pc += 4;
    int i_fsc_add_full = (int)(c - rom); *c++ = A_BGE(pc, 0); pc += 4;
    *c++ = A_MOV_LSL(6, 5, 4);       pc += 4;
    *c++ = A_ADD_REG(6, 6, 4);       pc += 4;
    *c++ = A_STR(2, 6, 0);           pc += 4;
    *c++ = A_STR(1, 6, 4);           pc += 4;
    *c++ = A_STR(3, 6, 8);           pc += 4;
    *c++ = A_MOV_IMM(8, 1);          pc += 4;
    *c++ = A_STR(8, 6, 12);          pc += 4;
    *c++ = A_ADD_IMM(5, 5, 1);       pc += 4;
    *c++ = A_MOV_IMM(6, 0x33C);      pc += 4;
    *c++ = A_STR(5, 6, 0);           pc += 4;
    *c++ = A_MOV_IMM(6, 0x3C0);      pc += 4;
    *c++ = A_STR(5, 6, 0);           pc += 4;
    *c++ = A_MOV_IMM(0, 1);          pc += 4;
    int i_fsc_add_ok = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t fsc_add_fail_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(0, 0);          pc += 4;
    int i_fsc_add_fail = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;

    uint32_t fsc_remove_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(4, 0x338);      pc += 4;
    *c++ = A_LDR(4, 4, 0);           pc += 4;
    *c++ = A_MOV_IMM(5, 0x33C);      pc += 4;
    *c++ = A_LDR(5, 5, 0);           pc += 4;
    *c++ = A_MOV_IMM(6, 0);          pc += 4;
    uint32_t fsc_remove_loop = pc;
    *c++ = A_CMP_R(6, 5);            pc += 4;
    int i_fsc_rem_fail0 = (int)(c - rom); *c++ = A_BGE(pc, 0); pc += 4;
    *c++ = A_MOV_LSL(8, 6, 4);       pc += 4;
    *c++ = A_ADD_REG(8, 8, 4);       pc += 4;
    *c++ = A_LDR(9, 8, 0);           pc += 4;
    *c++ = A_CMP_R(9, 2);            pc += 4;
    int i_fsc_rem_found = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_ADD_IMM(6, 6, 1);       pc += 4;
    *c++ = A_B(pc, fsc_remove_loop); pc += 4;
    uint32_t fsc_rem_found_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_SUB_IMM(5, 5, 1);       pc += 4;
    *c++ = A_MOV_IMM(9, 0x33C);      pc += 4;
    *c++ = A_STR(5, 9, 0);           pc += 4;
    *c++ = A_CMP_R(6, 5);            pc += 4;
    int i_fsc_rem_last = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_MOV_LSL(9, 5, 4);       pc += 4;
    *c++ = A_ADD_REG(9, 9, 4);       pc += 4;
    *c++ = A_LDR(10, 9, 0);  *c++ = A_STR(10, 8, 0);  pc += 8;
    *c++ = A_LDR(10, 9, 4);  *c++ = A_STR(10, 8, 4);  pc += 8;
    *c++ = A_LDR(10, 9, 8);  *c++ = A_STR(10, 8, 8);  pc += 8;
    *c++ = A_LDR(10, 9, 12); *c++ = A_STR(10, 8, 12); pc += 8;
    uint32_t fsc_rem_done_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(9, 0x3C4);      pc += 4;
    *c++ = A_STR(5, 9, 0);           pc += 4;
    *c++ = A_MOV_IMM(9, 0x3C8);      pc += 4;
    *c++ = A_STR(2, 9, 0);           pc += 4;
    *c++ = A_MOV_IMM(0, 1);          pc += 4;
    int i_fsc_rem_ok = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t fsc_rem_fail_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(0, 0);          pc += 4;
    int i_fsc_rem_fail = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;

    uint32_t fsc_readname_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(4, 0x338);      pc += 4;
    *c++ = A_LDR(4, 4, 0);           pc += 4;   /* RAM mount table */
    *c++ = A_MOV_IMM(5, 0x33C);      pc += 4;
    *c++ = A_LDR(5, 5, 0);           pc += 4;
    *c++ = A_MOV_IMM(6, 0x324);      pc += 4;
    *c++ = A_LDR(6, 6, 0);           pc += 4;   /* active */
    *c++ = A_CMP_IMM(6, 0);          pc += 4;
    int i_fsc_rn_none0 = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    uint32_t fsc_rn_loop = pc;
    *c++ = A_CMP_IMM(5, 0);          pc += 4;
    int i_fsc_rn_none1 = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_LDR(7, 4, 0);           pc += 4;
    *c++ = A_CMP_R(7, 6);            pc += 4;
    int i_fsc_rn_found = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_ADD_IMM(4, 4, 16);      pc += 4;
    *c++ = A_SUB_IMM(5, 5, 1);       pc += 4;
    *c++ = A_B(pc, fsc_rn_loop);     pc += 4;
    uint32_t fsc_rn_found_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_LDR(1, 4, 4);           pc += 4;   /* name */
    *c++ = A_LDR(2, 4, 8);           pc += 4;   /* version */
    *c++ = A_MOV_REG(0, 7);          pc += 4;   /* number */
    *c++ = A_MOV_IMM(7, 0x348);      pc += 4;
    *c++ = A_STR(0, 7, 0);           pc += 4;   /* active marker */
    *c++ = A_MOV_IMM(6, 0x34C);      pc += 4;
    *c++ = A_LDR(7, 1, 0);           pc += 4;
    *c++ = A_STR(7, 6, 0);           pc += 4;   /* name-word marker */
    int i_fsc_rn_ok = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t fsc_rn_none_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(0, 0);          pc += 4;
    *c++ = A_MOV_IMM(1, 0);          pc += 4;
    *c++ = A_MOV_IMM(2, 0);          pc += 4;
    int i_fsc_rn_none_done = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;

    /* OS_Module: reason 6 claims a block, reason 7 frees it.  The heap is a
     * singly-linked list of blocks with {size, used, next} headers. */
    uint32_t module_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_CMP_IMM(0, 6);          pc += 4;
    int i_mod_claim = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 7);          pc += 4;
    int i_mod_free = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    int i_mod_done = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t module_claim_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_ADD_IMM(3, 3, 3);       pc += 4;
    *c++ = A_LSR_IMM(3, 3, 2);       pc += 4;
    *c++ = A_MOV_LSL(3, 3, 2);       pc += 4;   /* round up to 4 */
    *c++ = A_CMP_IMM(3, 0);          pc += 4;
    int i_mod_fail0 = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_MOV_IMM(4, 2);          pc += 4;
    *c++ = A_MOV_LSL(4, 4, 16);      pc += 4;   /* 0x20000 */
    uint32_t mod_loop = pc;
    *c++ = A_LDR(5, 4, 0);           pc += 4;   /* size */
    *c++ = A_CMP_R(5, 3);            pc += 4;
    int i_mod_small = (int)(c - rom); *c++ = A_BLT(pc, 0); pc += 4;
    *c++ = A_LDR(6, 4, 4);           pc += 4;   /* used */
    *c++ = A_CMP_IMM(6, 0);          pc += 4;
    int i_mod_used = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_SUB_REG(7, 5, 3);       pc += 4;   /* remainder */
    *c++ = A_CMP_IMM(7, 28);         pc += 4;
    int i_mod_whole = (int)(c - rom); *c++ = A_BLT(pc, 0); pc += 4;
    *c++ = A_STR(3, 4, 0);           pc += 4;   /* allocated size */
    *c++ = A_MOV_IMM(6, 1);          pc += 4;
    *c++ = A_STR(6, 4, 4);           pc += 4;
    *c++ = A_ADD_IMM(8, 4, 12);      pc += 4;
    *c++ = A_ADD_REG(8, 8, 3);       pc += 4;   /* new block */
    *c++ = A_SUB_IMM(7, 7, 12);      pc += 4;
    *c++ = A_STR(7, 8, 0);           pc += 4;
    *c++ = A_MOV_IMM(6, 0);          pc += 4;
    *c++ = A_STR(6, 8, 4);           pc += 4;
    *c++ = A_LDR(6, 4, 8);           pc += 4;
    *c++ = A_STR(6, 8, 8);           pc += 4;
    *c++ = A_STR(8, 4, 8);           pc += 4;
    int i_mod_alloc = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t mod_whole_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(6, 1);          pc += 4;
    *c++ = A_STR(6, 4, 4);           pc += 4;
    uint32_t mod_alloc_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_ADD_IMM(2, 4, 12);      pc += 4;   /* payload */
    *c++ = A_MOV_IMM(6, 0x39C);      pc += 4;
    *c++ = A_LDR(7, 6, 0);           pc += 4;
    *c++ = A_ADD_IMM(7, 7, 1);       pc += 4;
    *c++ = A_STR(7, 6, 0);           pc += 4;   /* claim count */
    int i_mod_ok = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t mod_next_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_LDR(4, 4, 8);           pc += 4;
    *c++ = A_CMP_IMM(4, 0);          pc += 4;
    int i_mod_end = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    uint32_t mod_fail_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(2, 0);          pc += 4;
    int i_mod_fail = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t mod_free_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_SUB_IMM(4, 2, 12);      pc += 4;
    *c++ = A_MOV_IMM(6, 0);          pc += 4;
    *c++ = A_STR(6, 4, 4);           pc += 4;   /* mark free */
    int i_mod_free_done = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    rom[i_mod_claim] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_mod_claim * 4, module_claim_pc);
    rom[i_mod_free] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_mod_free * 4, mod_free_pc);
    rom[i_mod_fail0] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_mod_fail0 * 4, mod_fail_pc);
    rom[i_mod_small] = A_BLT(ROM_BASE_ADDR + (uint32_t)i_mod_small * 4, mod_next_pc);
    rom[i_mod_used] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_mod_used * 4, mod_next_pc);
    rom[i_mod_whole] = A_BLT(ROM_BASE_ADDR + (uint32_t)i_mod_whole * 4, mod_whole_pc);
    rom[i_mod_alloc] = A_B(ROM_BASE_ADDR + (uint32_t)i_mod_alloc * 4, mod_alloc_pc);
    rom[i_mod_end] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_mod_end * 4, mod_loop);

    /* OS_ReadVarVal: r0 = name, r1 = buffer.  Integer variables live in an
     * eight-entry table of {name pointer, value}. */
    uint32_t readvar_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_REG(4, 0);          pc += 4;
    *c++ = A_MOV_REG(5, 1);          pc += 4;
    *c++ = A_MOV_IMM(6, 0x19);       pc += 4;
    *c++ = A_MOV_LSL(6, 6, 8);       pc += 4;   /* 0x1900 */
    *c++ = A_ADD_IMM(6, 6, 0x80);    pc += 4;   /* 0x1980 */
    *c++ = A_MOV_IMM(7, 0x19);       pc += 4;
    *c++ = A_MOV_LSL(7, 7, 8);       pc += 4;
    *c++ = A_ADD_IMM(7, 7, 0xC0);    pc += 4;   /* 0x19C0 */
    *c++ = A_LDR(7, 7, 0);           pc += 4;   /* count */
    *c++ = A_MOV_IMM(8, 0);          pc += 4;
    uint32_t vdu_rv_loop = pc;
    *c++ = A_CMP_R(8, 7);            pc += 4;
    int i_rv_next0 = (int)(c - rom); *c++ = A_BGE(pc, 0); pc += 4;
    *c++ = A_LDR(9, 6, 0);           pc += 4;   /* name */
    *c++ = A_MOV_REG(0, 4);          pc += 4;
    *c++ = A_MOV_REG(1, 9);          pc += 4;
    uint32_t rv_cmp = pc;
    *c++ = A_LDRB_POST(2, 0, 1);     pc += 4;
    *c++ = A_LDRB_POST(3, 1, 1);     pc += 4;
    *c++ = A_CMP_IMM(2, 0);          pc += 4;
    int i_rv_endcmp = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_ORR_IMM(2, 2, 0x20);    pc += 4;
    *c++ = A_ORR_IMM(3, 3, 0x20);    pc += 4;
    *c++ = A_CMP_R(2, 3);            pc += 4;
    int i_rv_next1 = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_B(pc, rv_cmp);          pc += 4;
    uint32_t rv_endcmp_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_CMP_IMM(3, 0);          pc += 4;
    int i_rv_next2 = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_LDR(10, 6, 4);          pc += 4;   /* value */
    *c++ = A_STR(10, 5, 0);          pc += 4;   /* to caller buffer */
    *c++ = A_MOV_IMM(9, 0x19);       pc += 4;
    *c++ = A_MOV_LSL(9, 9, 8);       pc += 4;
    *c++ = A_ADD_IMM(9, 9, 0xC8);    pc += 4;   /* 0x19C8 */
    *c++ = A_STR(10, 9, 0);          pc += 4;   /* read value marker */
    *c++ = A_MOV_IMM(9, 0x19);       pc += 4;
    *c++ = A_MOV_LSL(9, 9, 8);       pc += 4;
    *c++ = A_ADD_IMM(9, 9, 0xC4);    pc += 4;   /* 0x19C4 */
    *c++ = A_MOV_IMM(10, 1);         pc += 4;
    *c++ = A_STR(10, 9, 0);          pc += 4;   /* read marker */
    *c++ = A_MOV_IMM(2, 4);          pc += 4;
    int i_rv_ok = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t rv_next_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_ADD_IMM(6, 6, 8);       pc += 4;
    *c++ = A_ADD_IMM(8, 8, 1);       pc += 4;
    *c++ = A_B(pc, vdu_rv_loop);     pc += 4;
    uint32_t rv_none_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(2, 0);          pc += 4;
    *c++ = A_MOV_IMM(9, 0x19);       pc += 4;
    *c++ = A_MOV_LSL(9, 9, 8);       pc += 4;
    *c++ = A_ADD_IMM(9, 9, 0xC4);    pc += 4;
    *c++ = A_MOV_IMM(10, 0);         pc += 4;
    *c++ = A_STR(10, 9, 0);          pc += 4;
    int i_rv_none_done = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    rom[i_rv_next0] = A_BGE(ROM_BASE_ADDR + (uint32_t)i_rv_next0 * 4, rv_none_pc);
    rom[i_rv_next1] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_rv_next1 * 4, rv_next_pc);
    rom[i_rv_next2] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_rv_next2 * 4, rv_next_pc);
    rom[i_rv_endcmp] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_rv_endcmp * 4, rv_endcmp_pc);

    /* OS_SetVarVal: r0 = name, r1 = integer value. */
    uint32_t setvar_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_REG(4, 0);          pc += 4;
    *c++ = A_MOV_REG(5, 1);          pc += 4;
    *c++ = A_MOV_IMM(6, 0x19);       pc += 4;
    *c++ = A_MOV_LSL(6, 6, 8);       pc += 4;
    *c++ = A_ADD_IMM(6, 6, 0x80);    pc += 4;
    *c++ = A_MOV_IMM(7, 0x19);       pc += 4;
    *c++ = A_MOV_LSL(7, 7, 8);       pc += 4;
    *c++ = A_ADD_IMM(7, 7, 0xC0);    pc += 4;
    *c++ = A_LDR(8, 7, 0);           pc += 4;   /* count */
    *c++ = A_MOV_IMM(9, 0);          pc += 4;
    uint32_t sv_loop = pc;
    *c++ = A_CMP_R(9, 8);            pc += 4;
    int i_sv_new = (int)(c - rom); *c++ = A_BGE(pc, 0); pc += 4;
    *c++ = A_LDR(10, 6, 0);          pc += 4;
    *c++ = A_MOV_REG(0, 4);          pc += 4;
    *c++ = A_MOV_REG(1, 10);         pc += 4;
    uint32_t sv_cmp = pc;
    *c++ = A_LDRB_POST(2, 0, 1);     pc += 4;
    *c++ = A_LDRB_POST(3, 1, 1);     pc += 4;
    *c++ = A_CMP_IMM(2, 0);          pc += 4;
    int i_sv_endcmp = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_ORR_IMM(2, 2, 0x20);    pc += 4;
    *c++ = A_ORR_IMM(3, 3, 0x20);    pc += 4;
    *c++ = A_CMP_R(2, 3);            pc += 4;
    int i_sv_next1 = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_B(pc, sv_cmp);          pc += 4;
    uint32_t sv_endcmp_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_CMP_IMM(3, 0);          pc += 4;
    int i_sv_next2 = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_STR(5, 6, 4);           pc += 4;   /* update value */
    int i_sv_ok = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t sv_next_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_ADD_IMM(6, 6, 8);       pc += 4;
    *c++ = A_ADD_IMM(9, 9, 1);       pc += 4;
    *c++ = A_B(pc, sv_loop);         pc += 4;
    uint32_t sv_new_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_CMP_IMM(8, 8);          pc += 4;
    int i_sv_full = (int)(c - rom); *c++ = A_BGE(pc, 0); pc += 4;
    *c++ = A_MOV_LSL(6, 8, 3);       pc += 4;
    *c++ = A_ADD_IMM(6, 6, 0x1980u); pc += 4;
    *c++ = A_STR(4, 6, 0);           pc += 4;   /* name */
    *c++ = A_STR(5, 6, 4);           pc += 4;   /* value */
    *c++ = A_ADD_IMM(8, 8, 1);       pc += 4;
    *c++ = A_STR(8, 7, 0);           pc += 4;   /* count */
    int i_sv_full_done = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    rom[i_sv_new] = A_BGE(ROM_BASE_ADDR + (uint32_t)i_sv_new * 4, sv_new_pc);
    rom[i_sv_next1] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_sv_next1 * 4, sv_next_pc);
    rom[i_sv_next2] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_sv_next2 * 4, sv_next_pc);
    rom[i_sv_endcmp] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_sv_endcmp * 4, sv_endcmp_pc);
    rom[i_set_jmp] = A_B(ROM_BASE_ADDR + (uint32_t)i_set_jmp * 4, setvar_pc);

    /* OS_ReadMonotonicTime: return the IRQ-maintained tick count. */
    uint32_t tick_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(2, 0x3A0);     pc += 4;
    *c++ = A_LDR(0, 2, 0);          pc += 4;
    int i_tick_done = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;

    /* OS_ReadUnsigned (PRM Vol 1): R0 = base 2-36 with flags, R1 = string.
     * Supports a leading '&' for hexadecimal.  On exit R0 is preserved,
     * R1 points at the terminator and R2 holds the value. */
    uint32_t readnum_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_REG(7, 0); pc += 4;
    *c++ = A_AND_IMM(6, 0, 0x3F); pc += 4;
    *c++ = A_CMP_IMM(6, 2); pc += 4;
    int i_rn_blo = (int)(c - rom); *c++ = A_BGE(pc, 0); pc += 4;
    *c++ = A_MOV_IMM(6, 10); pc += 4;
    uint32_t rn_base_lo_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_CMP_IMM(6, 36); pc += 4;
    int i_rn_bhi = (int)(c - rom); *c++ = A_BLE(pc, 0); pc += 4;
    *c++ = A_MOV_IMM(6, 10); pc += 4;
    uint32_t rn_base_hi_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_REG(4, 1); pc += 4;
    *c++ = A_MOV_IMM(5, 0); pc += 4;
    *c++ = A_LDRB(0, 4, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 0x26); pc += 4;
    int i_rn_notamp = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_MOV_IMM(6, 16); pc += 4;
    *c++ = A_ADD_IMM(4, 4, 1); pc += 4;
    int i_rn_amp_done = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;

    /* Optional base_digits prefix (e.g. 2_1010). */
    uint32_t rn_prefix_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_REG(10, 4); pc += 4;
    *c++ = A_MOV_IMM(8, 0); pc += 4;
    uint32_t rn_prefix_loop = pc;
    *c++ = A_LDRB(0, 10, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 0x30); pc += 4;
    int i_rn_p1 = (int)(c - rom); *c++ = A_BLT(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 0x39); pc += 4;
    int i_rn_p2 = (int)(c - rom); *c++ = A_BGT(pc, 0); pc += 4;
    *c++ = A_SUB_IMM(9, 0, 0x30); pc += 4;
    *c++ = A_MOV_IMM(0, 10); pc += 4;
    *c++ = A_MUL(8, 8, 0); pc += 4;
    *c++ = A_ADD_REG(8, 8, 9); pc += 4;
    *c++ = A_ADD_IMM(10, 10, 1); pc += 4;
    *c++ = A_B(pc, rn_prefix_loop); pc += 4;
    uint32_t rn_prefix_done_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_LDRB(0, 10, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 0x5F); pc += 4;   /* '_' */
    int i_rn_p3 = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(8, 2); pc += 4;
    int i_rn_p4 = (int)(c - rom); *c++ = A_BLT(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(8, 36); pc += 4;
    int i_rn_p5 = (int)(c - rom); *c++ = A_BGT(pc, 0); pc += 4;
    *c++ = A_MOV_REG(6, 8); pc += 4;
    *c++ = A_ADD_IMM(4, 10, 1); pc += 4;
    uint32_t rn_prefix_none_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(8, 0); pc += 4;   /* digit counter */

    uint32_t rn_loop_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_LDRB(0, 4, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 0x30); pc += 4;
    int i_rn_d1 = (int)(c - rom); *c++ = A_BLT(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 0x39); pc += 4;
    int i_rn_dec = (int)(c - rom); *c++ = A_BLE(pc, 0); pc += 4;
    *c++ = A_ORR_IMM(0, 0, 0x20); pc += 4;
    *c++ = A_CMP_IMM(0, 0x61); pc += 4;
    int i_rn_d2 = (int)(c - rom); *c++ = A_BLT(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 0x7A); pc += 4;
    int i_rn_d3 = (int)(c - rom); *c++ = A_BGT(pc, 0); pc += 4;
    *c++ = A_SUB_IMM(9, 0, 0x57); pc += 4;
    int i_rn_have = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t rn_dec_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_SUB_IMM(9, 0, 0x30); pc += 4;
    uint32_t rn_have_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_CMP_R(9, 6); pc += 4;
    int i_rn_d4 = (int)(c - rom); *c++ = A_BGE(pc, 0); pc += 4;
    *c++ = A_MUL(5, 5, 6); pc += 4;
    *c++ = A_ADD_REG(5, 5, 9); pc += 4;
    *c++ = A_ADD_IMM(8, 8, 1); pc += 4;   /* digit count */
    *c++ = A_ADD_IMM(4, 4, 1); pc += 4;
    *c++ = A_B(pc, rn_loop_pc); pc += 4;
    /* Range error: digit >= base -> set bit 31 of the returned R0. */
    uint32_t rn_range_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(9, 1); pc += 4;
    *c++ = A_MOV_LSL(9, 9, 31); pc += 4;
    *c++ = A_ORR_REG(7, 7, 9); pc += 4;
    int i_rn_range_done = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t rn_done_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_CMP_IMM(8, 0); pc += 4;
    int i_rn_noterm = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_MOV_IMM(9, 1); pc += 4;
    *c++ = A_MOV_LSL(9, 9, 30); pc += 4;   /* no digits: terminator flag */
    *c++ = A_ORR_REG(7, 7, 9); pc += 4;
    uint32_t rn_term_ok_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_REG(0, 7); pc += 4;
    *c++ = A_MOV_REG(1, 4); pc += 4;
    *c++ = A_MOV_REG(2, 5); pc += 4;
    int i_rn_ret = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    rom[i_rn_blo] = A_BGE(ROM_BASE_ADDR + (uint32_t)i_rn_blo * 4, rn_base_lo_pc);
    rom[i_rn_bhi] = A_BLE(ROM_BASE_ADDR + (uint32_t)i_rn_bhi * 4, rn_base_hi_pc);
    rom[i_rn_notamp] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_rn_notamp * 4, rn_prefix_pc);
    rom[i_rn_d1] = A_BLT(ROM_BASE_ADDR + (uint32_t)i_rn_d1 * 4, rn_done_pc);
    rom[i_rn_dec] = A_BLE(ROM_BASE_ADDR + (uint32_t)i_rn_dec * 4, rn_dec_pc);
    rom[i_rn_d2] = A_BLT(ROM_BASE_ADDR + (uint32_t)i_rn_d2 * 4, rn_done_pc);
    rom[i_rn_d3] = A_BGT(ROM_BASE_ADDR + (uint32_t)i_rn_d3 * 4, rn_done_pc);
    rom[i_rn_have] = A_B(ROM_BASE_ADDR + (uint32_t)i_rn_have * 4, rn_have_pc);
    rom[i_rn_d4] = A_BGE(ROM_BASE_ADDR + (uint32_t)i_rn_d4 * 4, rn_range_pc);
    rom[i_rn_range_done] = A_B(ROM_BASE_ADDR + (uint32_t)i_rn_range_done * 4, rn_done_pc);
    rom[i_rn_noterm] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_rn_noterm * 4, rn_term_ok_pc);
    rom[i_rn_amp_done] = A_B(ROM_BASE_ADDR + (uint32_t)i_rn_amp_done * 4, rn_prefix_none_pc);
    rom[i_rn_p1] = A_BLT(ROM_BASE_ADDR + (uint32_t)i_rn_p1 * 4, rn_prefix_done_pc);
    rom[i_rn_p2] = A_BGT(ROM_BASE_ADDR + (uint32_t)i_rn_p2 * 4, rn_prefix_done_pc);
    rom[i_rn_p3] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_rn_p3 * 4, rn_prefix_none_pc);
    rom[i_rn_p4] = A_BLT(ROM_BASE_ADDR + (uint32_t)i_rn_p4 * 4, rn_prefix_none_pc);
    rom[i_rn_p5] = A_BGT(ROM_BASE_ADDR + (uint32_t)i_rn_p5 * 4, rn_prefix_none_pc);

    /* OS_ReadSysInfo (SWI &58): reason 9 returns version strings. */
    uint32_t readsysinfo_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_CMP_IMM(0, 9); pc += 4;
    int i_rsi_reason = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(1, 8); pc += 4;
    int i_rsi_bad = (int)(c - rom); *c++ = A_BGE(pc, 0); pc += 4;
    *c++ = A_MOV_IMM(2, 0x38); pc += 4;
    *c++ = A_MOV_LSL(2, 2, 20); pc += 4;
    *c++ = A_ADD_IMM(2, 2, R2_SYSINFO_TABLE_OFF & 0xFF0000u); pc += 4;
    *c++ = A_ADD_IMM(2, 2, R2_SYSINFO_TABLE_OFF & 0xFF00u); pc += 4;
    *c++ = A_ADD_IMM(2, 2, R2_SYSINFO_TABLE_OFF & 0xFFu); pc += 4;
    *c++ = A_MOV_LSL(3, 1, 2); pc += 4;
    *c++ = A_LDR_REG(0, 2, 3); pc += 4;
    int i_rsi_ret = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t rsi_zero_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(0, 0); pc += 4;
    int i_rsi_ret2 = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;

    /* Keyboard translation and ring buffer.
     * State at 0x1680: +0 head, +4 tail, +8 count, +12 modifiers
     * (bit0 shift, bit1 caps); ring at 0x1690 (32 bytes). */
    uint32_t key_feed_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_STMDB(13, 0x47FFu); pc += 4;   /* save r0-r10, lr */
    *c++ = A_MOV_IMM(4, 0x16); pc += 4;
    *c++ = A_MOV_LSL(4, 4, 8); pc += 4;
    *c++ = A_ADD_IMM(4, 4, 0x80); pc += 4;
    *c++ = A_MOV_REG(1, 0); pc += 4;
    *c++ = A_TST_IMM(1, 0x80); pc += 4;
    int i_kf_break_20 = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_MOV_REG(2, 1); pc += 4;
    *c++ = A_MOV_REG(6, 2); pc += 4;
    *c++ = A_LSR_IMM(6, 6, 3); pc += 4;
    *c++ = A_AND_IMM(7, 2, 7); pc += 4;
    *c++ = A_MOV_IMM(8, 1); pc += 4;
    *c++ = A_MOV_LSL_REG(8, 8, 7); pc += 4;
    *c++ = A_ADD_IMM(9, 4, 0x30); pc += 4;
    *c++ = A_ADD_REG(9, 9, 6); pc += 4;
    *c++ = A_LDRB(0, 9, 0); pc += 4;
    *c++ = A_ORR_REG(0, 0, 8); pc += 4;
    *c++ = A_STRB(0, 9, 0); pc += 4;
    *c++ = A_CMP_IMM(2, 3); pc += 4;
    int i_kf_shift_32 = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(2, 6); pc += 4;
    int i_kf_shift_40 = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(2, 4); pc += 4;
    int i_kf_ctrl_44 = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(2, 7); pc += 4;
    int i_kf_ctrl_48 = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(2, 5); pc += 4;
    int i_kf_alt_52 = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(2, 8); pc += 4;
    int i_kf_alt_56 = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(2, 112); pc += 4;
    int i_kf_esc = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_MOV_IMM(0, 0x16); pc += 4;
    *c++ = A_MOV_LSL(0, 0, 8); pc += 4;
    *c++ = A_ADD_IMM(0, 0, 0xC0); pc += 4;
    *c++ = A_LDRB(3, 0, 0); pc += 4;
    *c++ = A_TST_IMM(3, 2); pc += 4;
    uint32_t kf_esc_off_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    int i_kf_esc_off = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_ORR_IMM(3, 3, 1); pc += 4;
    *c++ = A_STRB(3, 0, 0); pc += 4;
    uint32_t kf_esc_ok_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_CMP_IMM(2, 64); pc += 4;
    int i_kf_caps_48 = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_LDRB(3, 4, 12); pc += 4;
    *c++ = A_TST_IMM(3, 1); pc += 4;
    int i_kf_hi_60 = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_TST_IMM(3, 2); pc += 4;
    int i_kf_lo_68 = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_MOV_IMM(5, 0x72); pc += 4;
    *c++ = A_MOV_LSL(5, 5, 12); pc += 4;
    *c++ = A_MOV_IMM(0, 0x38); pc += 4;
    *c++ = A_MOV_LSL(0, 0, 20); pc += 4;
    *c++ = A_ORR_REG(5, 5, 0); pc += 4;
    *c++ = A_LDRB_REG(1, 5, 2); pc += 4;
    *c++ = A_CMP_IMM(1, 0x61); pc += 4;
    int i_kf_lo_88 = (int)(c - rom); *c++ = A_BLT(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(1, 0x7A); pc += 4;
    int i_kf_lo_96 = (int)(c - rom); *c++ = A_BGT(pc, 0); pc += 4;
    int i_kf_hi_100 = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t kf_hi = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(5, 0x72); pc += 4;
    *c++ = A_MOV_LSL(5, 5, 12); pc += 4;
    *c++ = A_MOV_IMM(0, 0x38); pc += 4;
    *c++ = A_MOV_LSL(0, 0, 20); pc += 4;
    *c++ = A_ORR_REG(5, 5, 0); pc += 4;
    *c++ = A_ADD_IMM(5, 5, 0x80); pc += 4;
    int i_kf_load_116 = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t kf_lo = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(5, 0x72); pc += 4;
    *c++ = A_MOV_LSL(5, 5, 12); pc += 4;
    *c++ = A_MOV_IMM(0, 0x38); pc += 4;
    *c++ = A_MOV_LSL(0, 0, 20); pc += 4;
    *c++ = A_ORR_REG(5, 5, 0); pc += 4;
    uint32_t kf_load = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_LDRB_REG(1, 5, 2); pc += 4;
    *c++ = A_CMP_IMM(1, 0xFF); pc += 4;
    int i_kf_done_136 = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_LDRB(3, 4, 12); pc += 4;
    *c++ = A_TST_IMM(3, 4); pc += 4;
    int i_kf_noc = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(1, 0x61); pc += 4;
    int i_kf_c1 = (int)(c - rom); *c++ = A_BLT(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(1, 0x7A); pc += 4;
    int i_kf_c2 = (int)(c - rom); *c++ = A_BGT(pc, 0); pc += 4;
    *c++ = A_SUB_IMM(1, 1, 0x20); pc += 4;
    uint32_t kf_c1_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_CMP_IMM(1, 0x40); pc += 4;
    int i_kf_c3 = (int)(c - rom); *c++ = A_BLT(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(1, 0x5F); pc += 4;
    int i_kf_c4 = (int)(c - rom); *c++ = A_BGT(pc, 0); pc += 4;
    *c++ = A_AND_IMM(1, 1, 0x1F); pc += 4;
    uint32_t kf_noc_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_LDRB(2, 4, 8); pc += 4;
    *c++ = A_CMP_IMM(2, 32); pc += 4;
    int i_kf_done_148 = (int)(c - rom); *c++ = A_BGE(pc, 0); pc += 4;
    *c++ = A_LDRB(3, 4, 0); pc += 4;
    *c++ = A_ADD_REG(3, 3, 2); pc += 4;
    *c++ = A_AND_IMM(3, 3, 31); pc += 4;
    *c++ = A_ADD_IMM(5, 4, 0x10); pc += 4;
    *c++ = A_STRB_REG(1, 5, 3); pc += 4;
    *c++ = A_ADD_IMM(2, 2, 1); pc += 4;
    *c++ = A_STRB(2, 4, 8); pc += 4;
    int i_kf_done_184 = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t kf_ctrl_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_LDRB(3, 4, 12); pc += 4;
    *c++ = A_ORR_IMM(3, 3, 4); pc += 4;
    *c++ = A_STRB(3, 4, 12); pc += 4;
    int i_kf_ctrl_done = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t kf_alt_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_LDRB(3, 4, 12); pc += 4;
    *c++ = A_ORR_IMM(3, 3, 8); pc += 4;
    *c++ = A_STRB(3, 4, 12); pc += 4;
    int i_kf_alt_done = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t kf_shift = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_LDRB(3, 4, 12); pc += 4;
    *c++ = A_ORR_IMM(3, 3, 1); pc += 4;
    *c++ = A_STRB(3, 4, 12); pc += 4;
    int i_kf_done_200 = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t kf_caps = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_LDRB(3, 4, 12); pc += 4;
    *c++ = A_EOR_IMM(3, 3, 2); pc += 4;
    *c++ = A_STRB(3, 4, 12); pc += 4;
    int i_kf_done_216 = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t kf_break = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_AND_IMM(2, 1, 0x7F); pc += 4;
    *c++ = A_MOV_REG(6, 2); pc += 4;
    *c++ = A_LSR_IMM(6, 6, 3); pc += 4;
    *c++ = A_AND_IMM(7, 2, 7); pc += 4;
    *c++ = A_MOV_IMM(8, 1); pc += 4;
    *c++ = A_MOV_LSL_REG(8, 8, 7); pc += 4;
    *c++ = A_ADD_IMM(9, 4, 0x30); pc += 4;
    *c++ = A_ADD_REG(9, 9, 6); pc += 4;
    *c++ = A_LDRB(0, 9, 0); pc += 4;
    *c++ = A_BIC_REG(0, 0, 8); pc += 4;
    *c++ = A_STRB(0, 9, 0); pc += 4;
    *c++ = A_CMP_IMM(2, 3); pc += 4;
    int i_kf_clshift_228 = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(2, 6); pc += 4;
    int i_kf_clshift_236 = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(2, 4); pc += 4;
    int i_kf_clctrl_244 = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(2, 7); pc += 4;
    int i_kf_clctrl_248 = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(2, 5); pc += 4;
    int i_kf_clalt_252 = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(2, 8); pc += 4;
    int i_kf_clalt_256 = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    int i_kf_done_240 = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t kf_clctrl_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_LDRB(3, 4, 12); pc += 4;
    *c++ = A_AND_IMM(3, 3, 0xFB); pc += 4;
    *c++ = A_STRB(3, 4, 12); pc += 4;
    int i_kf_clctrl_done = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t kf_clalt_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_LDRB(3, 4, 12); pc += 4;
    *c++ = A_AND_IMM(3, 3, 0xF7); pc += 4;
    *c++ = A_STRB(3, 4, 12); pc += 4;
    int i_kf_clalt_done = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t kf_clshift = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_LDRB(3, 4, 12); pc += 4;
    *c++ = A_AND_IMM(3, 3, 0xFE); pc += 4;
    *c++ = A_STRB(3, 4, 12); pc += 4;
    uint32_t kf_done = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_LDMIA(13, 0x47FFu); pc += 4;
    *c++ = A_MOV_REG(15, 14); pc += 4;
    uint32_t key_scan_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_STMDB(13, 0x5000u); pc += 4;
    *c++ = A_MOV_IMM(12, 0x32); pc += 4;
    *c++ = A_MOV_LSL(12, 12, 20); pc += 4;
    uint32_t ks_loop = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_LDRB(0, 12, 0x20); pc += 4;
    *c++ = A_TST_IMM(0, 0x80); pc += 4;
    int i_ks_done_280 = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_LDRB(0, 12, 4); pc += 4;
    int i_kf_entry_312 = (int)(c - rom); *c++ = A_BL(pc, 0); pc += 4;
    int i_ks_loop_316 = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t ks_done = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_LDMIA(13, 0x5000u); pc += 4;
    *c++ = A_MOV_REG(15, 14); pc += 4;
    rom[i_kf_break_20] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_kf_break_20 * 4, kf_break);
    rom[i_kf_shift_32] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_kf_shift_32 * 4, kf_shift);
    rom[i_kf_shift_40] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_kf_shift_40 * 4, kf_shift);
    rom[i_kf_caps_48] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_kf_caps_48 * 4, kf_caps);
    rom[i_kf_hi_60] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_kf_hi_60 * 4, kf_hi);
    rom[i_kf_lo_68] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_kf_lo_68 * 4, kf_lo);
    rom[i_kf_lo_88] = A_BLT(ROM_BASE_ADDR + (uint32_t)i_kf_lo_88 * 4, kf_lo);
    rom[i_kf_lo_96] = A_BGT(ROM_BASE_ADDR + (uint32_t)i_kf_lo_96 * 4, kf_lo);
    rom[i_kf_hi_100] = A_B(ROM_BASE_ADDR + (uint32_t)i_kf_hi_100 * 4, kf_hi);
    rom[i_kf_load_116] = A_B(ROM_BASE_ADDR + (uint32_t)i_kf_load_116 * 4, kf_load);
    rom[i_kf_done_136] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_kf_done_136 * 4, kf_done);
    rom[i_kf_ctrl_44] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_kf_ctrl_44 * 4, kf_ctrl_pc);
    rom[i_kf_ctrl_48] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_kf_ctrl_48 * 4, kf_ctrl_pc);
    rom[i_kf_alt_52] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_kf_alt_52 * 4, kf_alt_pc);
    rom[i_kf_alt_56] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_kf_alt_56 * 4, kf_alt_pc);
    rom[i_kf_esc] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_kf_esc * 4, kf_esc_ok_pc);
    rom[i_kf_esc_off] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_kf_esc_off * 4, kf_esc_ok_pc);
    rom[i_kf_ctrl_done] = A_B(ROM_BASE_ADDR + (uint32_t)i_kf_ctrl_done * 4, kf_done);
    rom[i_kf_alt_done] = A_B(ROM_BASE_ADDR + (uint32_t)i_kf_alt_done * 4, kf_done);
    rom[i_kf_clctrl_244] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_kf_clctrl_244 * 4, kf_clctrl_pc);
    rom[i_kf_clctrl_248] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_kf_clctrl_248 * 4, kf_clctrl_pc);
    rom[i_kf_clalt_252] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_kf_clalt_252 * 4, kf_clalt_pc);
    rom[i_kf_clalt_256] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_kf_clalt_256 * 4, kf_clalt_pc);
    rom[i_kf_clctrl_done] = A_B(ROM_BASE_ADDR + (uint32_t)i_kf_clctrl_done * 4, kf_done);
    rom[i_kf_clalt_done] = A_B(ROM_BASE_ADDR + (uint32_t)i_kf_clalt_done * 4, kf_done);
    rom[i_kf_noc] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_kf_noc * 4, kf_noc_pc);
    rom[i_kf_c1] = A_BLT(ROM_BASE_ADDR + (uint32_t)i_kf_c1 * 4, kf_c1_pc);
    rom[i_kf_c2] = A_BGT(ROM_BASE_ADDR + (uint32_t)i_kf_c2 * 4, kf_c1_pc);
    rom[i_kf_c3] = A_BLT(ROM_BASE_ADDR + (uint32_t)i_kf_c3 * 4, kf_noc_pc);
    rom[i_kf_c4] = A_BGT(ROM_BASE_ADDR + (uint32_t)i_kf_c4 * 4, kf_noc_pc);
    rom[i_kf_done_148] = A_BGE(ROM_BASE_ADDR + (uint32_t)i_kf_done_148 * 4, kf_done);
    rom[i_kf_done_184] = A_B(ROM_BASE_ADDR + (uint32_t)i_kf_done_184 * 4, kf_done);
    rom[i_kf_done_200] = A_B(ROM_BASE_ADDR + (uint32_t)i_kf_done_200 * 4, kf_done);
    rom[i_kf_done_216] = A_B(ROM_BASE_ADDR + (uint32_t)i_kf_done_216 * 4, kf_done);
    rom[i_kf_clshift_228] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_kf_clshift_228 * 4, kf_clshift);
    rom[i_kf_clshift_236] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_kf_clshift_236 * 4, kf_clshift);
    rom[i_kf_done_240] = A_B(ROM_BASE_ADDR + (uint32_t)i_kf_done_240 * 4, kf_done);
    rom[i_ks_done_280] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_ks_done_280 * 4, ks_done);
    rom[i_kf_entry_312] = A_BL(ROM_BASE_ADDR + (uint32_t)i_kf_entry_312 * 4, key_feed_pc);
    rom[i_ks_loop_316] = A_B(ROM_BASE_ADDR + (uint32_t)i_ks_loop_316 * 4, ks_loop);

    /* OS_ReadEscapeState (SWI 44): R0 = pending escape (0/1).  The carry
     * mirror at 0x16C4 records the would-be carry (set when pending): the
     * dispatcher's MOVS pc,lr return restores the caller's SPSR, so a real
     * carry cannot survive the SWI return on ARM26. */
    uint32_t readesc_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(3, 0x16); pc += 4;
    *c++ = A_MOV_LSL(3, 3, 8); pc += 4;
    *c++ = A_ADD_IMM(3, 3, 0xC0); pc += 4;
    *c++ = A_LDRB(0, 3, 0); pc += 4;
    *c++ = A_AND_IMM(0, 0, 1); pc += 4;
    *c++ = A_STRB(0, 3, 4); pc += 4;   /* carry mirror at 0x16C4 */
    int i_readesc_done = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    /* OS_IntOff (SWI 43): set the IRQ-disable mask byte at 0x16C8. */
    uint32_t intoff_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(3, 0x16); pc += 4;
    *c++ = A_MOV_LSL(3, 3, 8); pc += 4;
    *c++ = A_ADD_IMM(3, 3, 0xC8); pc += 4;
    *c++ = A_MOV_IMM(0, 1); pc += 4;
    *c++ = A_STRB(0, 3, 0); pc += 4;
    int i_intoff_done = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    /* OS_IntOn (SWI 45): clear the IRQ-disable mask byte at 0x16C8. */
    uint32_t inton_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(3, 0x16); pc += 4;
    *c++ = A_MOV_LSL(3, 3, 8); pc += 4;
    *c++ = A_ADD_IMM(3, 3, 0xC8); pc += 4;
    *c++ = A_MOV_IMM(0, 0); pc += 4;
    *c++ = A_STRB(0, 3, 0); pc += 4;
    int i_inton_done = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    /* R200-A05: vector claim table at 0x1740, 5 slots (vectors 0x08-0x1C)
     * x 16 bytes: +0 old branch word, +4 routine, +8 workspace, +12 flag,
     * +13 add-count.  OS_Claim (&1F): install branch to R1, save old.
     * OS_Release (&20): restore old branch word if claimed by R1.
     * OS_AddToVector (&47): bump the chain count without claiming. */
    uint32_t claim_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_SUB_IMM(3, 0, 8);       pc += 4;
    *c++ = A_LSR_IMM(3, 3, 2);       pc += 4;   /* slot index */
    *c++ = A_CMP_IMM(3, 5);          pc += 4;
    int i_cl_bad = (int)(c - rom); *c++ = A_BGE(pc, 0); pc += 4;
    *c++ = A_MOV_LSL(3, 3, 4);       pc += 4;
    *c++ = A_MOV_IMM(4, 0x17);       pc += 4;
    *c++ = A_MOV_LSL(4, 4, 8);       pc += 4;
    *c++ = A_ADD_IMM(4, 4, 0x40);    pc += 4;   /* 0x1740 */
    *c++ = A_ADD_REG(4, 4, 3);       pc += 4;   /* slot base */
    *c++ = A_LDRB(5, 4, 12);         pc += 4;
    *c++ = A_CMP_IMM(5, 0);          pc += 4;
    int i_cl_taken = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_LDR(5, 0, 0);           pc += 4;   /* old branch word */
    *c++ = A_STR(5, 4, 0);           pc += 4;
    *c++ = A_STR(1, 4, 4);           pc += 4;   /* routine */
    *c++ = A_STR(2, 4, 8);           pc += 4;   /* workspace */
    *c++ = A_MOV_IMM(5, 1);          pc += 4;
    *c++ = A_STRB(5, 4, 12);         pc += 4;   /* claimed */
    *c++ = A_SUB_REG(5, 1, 0);       pc += 4;
    *c++ = A_SUB_IMM(5, 5, 8);       pc += 4;
    *c++ = A_LSR_IMM(5, 5, 2);       pc += 4;
    *c++ = A_ORR_IMM(5, 5, 0xEA000000u); pc += 4;
    *c++ = A_STR(5, 0, 0);           pc += 4;   /* install branch to R1 */
    *c++ = A_MOV_IMM(0, 1);          pc += 4;
    int i_cl_done = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t cl_fail_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(0, 0);          pc += 4;
    int i_cl_fail_done = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t release_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_SUB_IMM(3, 0, 8);       pc += 4;
    *c++ = A_LSR_IMM(3, 3, 2);       pc += 4;
    *c++ = A_CMP_IMM(3, 5);          pc += 4;
    int i_rl_bad = (int)(c - rom); *c++ = A_BGE(pc, 0); pc += 4;
    *c++ = A_MOV_LSL(3, 3, 4);       pc += 4;
    *c++ = A_MOV_IMM(4, 0x17);       pc += 4;
    *c++ = A_MOV_LSL(4, 4, 8);       pc += 4;
    *c++ = A_ADD_IMM(4, 4, 0x40);    pc += 4;
    *c++ = A_ADD_REG(4, 4, 3);       pc += 4;
    *c++ = A_LDRB(5, 4, 12);         pc += 4;
    *c++ = A_CMP_IMM(5, 0);          pc += 4;
    int i_rl_free = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_LDR(5, 4, 4);           pc += 4;
    *c++ = A_CMP_R(5, 1);            pc += 4;
    int i_rl_mismatch = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_LDR(5, 4, 0);           pc += 4;
    *c++ = A_STR(5, 0, 0);           pc += 4;   /* restore old branch */
    *c++ = A_MOV_IMM(5, 0);          pc += 4;
    *c++ = A_STRB(5, 4, 12);         pc += 4;
    *c++ = A_MOV_IMM(0, 1);          pc += 4;
    int i_rl_done = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t rl_fail_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(0, 0);          pc += 4;
    int i_rl_fail_done = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t addvec_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_SUB_IMM(3, 0, 8);       pc += 4;
    *c++ = A_LSR_IMM(3, 3, 2);       pc += 4;
    *c++ = A_CMP_IMM(3, 5);          pc += 4;
    int i_av_bad = (int)(c - rom); *c++ = A_BGE(pc, 0); pc += 4;
    *c++ = A_MOV_LSL(3, 3, 4);       pc += 4;
    *c++ = A_MOV_IMM(4, 0x17);       pc += 4;
    *c++ = A_MOV_LSL(4, 4, 8);       pc += 4;
    *c++ = A_ADD_IMM(4, 4, 0x40);    pc += 4;
    *c++ = A_ADD_REG(4, 4, 3);       pc += 4;
    *c++ = A_LDRB(5, 4, 13);         pc += 4;
    *c++ = A_ADD_IMM(5, 5, 1);       pc += 4;
    *c++ = A_STRB(5, 4, 13);         pc += 4;   /* chain count */
    *c++ = A_MOV_IMM(0, 1);          pc += 4;
    int i_av_done = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t av_fail_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(0, 0);          pc += 4;
    int i_av_fail_done = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    /* R200-A06: OS_ChangeEnvironment (SWI &40).  Environment table at
     * 0x17A0, 13 slots (reason 0 memory limit, 1-12 handlers) x 12 bytes:
     * +0 handler/limit, +4 workspace, +8 buffer/save block.  R1-R3 = 0
     * means read-only; non-zero replaces and the old value is returned
     * in the same register. */
    uint32_t changeenv_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_CMP_IMM(0, 13);         pc += 4;
    int i_ce_bad = (int)(c - rom); *c++ = A_BGE(pc, 0); pc += 4;
    *c++ = A_MOV_LSL(4, 0, 2);       pc += 4;   /* reason * 4 */
    *c++ = A_MOV_LSL(5, 0, 3);       pc += 4;   /* reason * 8 */
    *c++ = A_ADD_REG(5, 5, 4);       pc += 4;   /* reason * 12 */
    *c++ = A_MOV_IMM(6, 0x17);       pc += 4;
    *c++ = A_MOV_LSL(6, 6, 8);       pc += 4;
    *c++ = A_ADD_IMM(6, 6, 0xA0);    pc += 4;   /* 0x17A0 */
    *c++ = A_ADD_REG(6, 6, 5);       pc += 4;   /* slot base */
    *c++ = A_CMP_IMM(1, 0);          pc += 4;
    int i_ce_r1r = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_LDR(7, 6, 0);           pc += 4;
    *c++ = A_STR(1, 6, 0);           pc += 4;
    *c++ = A_MOV_REG(1, 7);          pc += 4;   /* old value -> R1 */
    int i_ce_r2 = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t ce_r1_read_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_LDR(1, 6, 0);           pc += 4;
    uint32_t ce_r2_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_CMP_IMM(2, 0);          pc += 4;
    int i_ce_r2r = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_LDR(7, 6, 4);           pc += 4;
    *c++ = A_STR(2, 6, 4);           pc += 4;
    *c++ = A_MOV_REG(2, 7);          pc += 4;
    int i_ce_r3 = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t ce_r2_read_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_LDR(2, 6, 4);           pc += 4;
    uint32_t ce_r3_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_CMP_IMM(3, 0);          pc += 4;
    int i_ce_r3r = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_LDR(7, 6, 8);           pc += 4;
    *c++ = A_STR(3, 6, 8);           pc += 4;
    *c++ = A_MOV_REG(3, 7);          pc += 4;
    int i_ce_done = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t ce_r3_read_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_LDR(3, 6, 8);           pc += 4;
    int i_ce_done2 = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t ce_bad_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    int i_ce_exit = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    /* R200-B07: OS_CallAfter (SWI &3B) / OS_CallEvery (SWI &3C).
     * Ticker-event list at logical 0x1840, 4 slots x 16 bytes: +0 due
     * (absolute centiseconds), +4 routine, +8 R12 value, +12 interval
     * (0 = single-shot).  R0 = interval in cs, R1 = routine, R2 = R12. */
    uint32_t ca_single_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(3, 0);          pc += 4;   /* single-shot */
    int i_ca_go = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t ca_every_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_REG(3, 0);          pc += 4;
    *c++ = A_ADD_IMM(3, 3, 1);       pc += 4;   /* repeat interval = R0+1 (PRM) */
    int i_ca_go2 = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t callafter_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(4, 0x18);       pc += 4;
    *c++ = A_MOV_LSL(4, 4, 8);       pc += 4;
    *c++ = A_ADD_IMM(4, 4, 0x40);    pc += 4;   /* 0x1840 list base */
    *c++ = A_MOV_IMM(5, 0);          pc += 4;   /* slot index */
    uint32_t ca_scan = pc;
    *c++ = A_MOV_LSL(6, 5, 4);       pc += 4;   /* index * 16 */
    *c++ = A_ADD_REG(6, 4, 6);       pc += 4;   /* slot base */
    *c++ = A_LDR(7, 6, 4);           pc += 4;   /* routine */
    *c++ = A_CMP_IMM(7, 0);          pc += 4;
    int i_ca_found = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_ADD_IMM(5, 5, 1);       pc += 4;
    *c++ = A_CMP_IMM(5, 4);          pc += 4;
    int i_ca_full = (int)(c - rom); *c++ = A_BLT(pc, 0); pc += 4;
    int i_ca_done = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t ca_found_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(7, 0x3A);       pc += 4;
    *c++ = A_MOV_LSL(7, 7, 4);       pc += 4;   /* 0x3A0 ticks */
    *c++ = A_LDR(7, 7, 0);           pc += 4;
    *c++ = A_ADD_REG(7, 7, 0);       pc += 4;   /* due = now + interval */
    *c++ = A_STR(7, 6, 0);           pc += 4;
    *c++ = A_STR(1, 6, 4);           pc += 4;   /* routine */
    *c++ = A_STR(2, 6, 8);           pc += 4;   /* R12 value */
    *c++ = A_STR(3, 6, 12);          pc += 4;   /* interval (0 = once) */
    *c++ = A_MOV_IMM(7, 2);          pc += 4;
    *c++ = A_MOV_LSL(7, 7, 24);      pc += 4;   /* physical DRAM */
    *c++ = A_ADD_IMM(7, 7, 0x164);   pc += 4;   /* physical marker 0x164 */
    *c++ = A_LDR(8, 7, 0);           pc += 4;
    *c++ = A_ADD_IMM(8, 8, 1);       pc += 4;
    *c++ = A_STR(8, 7, 0);           pc += 4;   /* registered count */
    int i_ca_done2 = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    /* Ticker dispatcher: fire any due event (called from the ReadC poll
     * loop).  Single-shot: slot cleared before the call. */
    uint32_t tick_check_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(9, 0x3A);       pc += 4;
    *c++ = A_MOV_LSL(9, 9, 4);       pc += 4;   /* 0x3A0 ticks */
    *c++ = A_LDR(8, 9, 0);           pc += 4;
    *c++ = A_ADD_IMM(8, 8, 1);       pc += 4;   /* poll-driven tick advance */
    *c++ = A_STR(8, 9, 0);           pc += 4;
    *c++ = A_MOV_IMM(4, 0x18);       pc += 4;
    *c++ = A_MOV_LSL(4, 4, 8);       pc += 4;
    *c++ = A_ADD_IMM(4, 4, 0x40);    pc += 4;   /* 0x1840 */
    *c++ = A_MOV_IMM(5, 0);          pc += 4;
    uint32_t tc_loop = pc;
    *c++ = A_CMP_IMM(5, 4);          pc += 4;
    int i_tc_done = (int)(c - rom); *c++ = A_BGE(pc, 0); pc += 4;
    *c++ = A_MOV_LSL(6, 5, 4);       pc += 4;   /* index * 16 */
    *c++ = A_ADD_REG(6, 4, 6);       pc += 4;   /* slot */
    *c++ = A_LDR(7, 6, 4);           pc += 4;   /* routine */
    *c++ = A_CMP_IMM(7, 0);          pc += 4;
    int i_tc_next0 = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_LDR(8, 6, 0);           pc += 4;   /* due */
    *c++ = A_MOV_IMM(9, 0x3A);       pc += 4;
    *c++ = A_MOV_LSL(9, 9, 4);       pc += 4;
    *c++ = A_LDR(9, 9, 0);           pc += 4;   /* now */
    *c++ = A_CMP_R(9, 8);            pc += 4;
    int i_tc_later = (int)(c - rom); *c++ = A_BLT(pc, 0); pc += 4;  /* now < due */
    *c++ = A_LDR(10, 6, 12);         pc += 4;   /* interval */
    *c++ = A_CMP_IMM(10, 0);         pc += 4;
    int i_tc_once = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_LDR(8, 6, 0);           pc += 4;   /* re-arm: due += interval */
    *c++ = A_ADD_REG(8, 8, 10);      pc += 4;
    *c++ = A_STR(8, 6, 0);           pc += 4;
    int i_tc_call = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t tc_once_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(10, 0);         pc += 4;
    *c++ = A_STR(10, 6, 4);          pc += 4;   /* clear slot */
    *c++ = A_STR(10, 6, 0);          pc += 4;
    uint32_t tc_call_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_LDR(12, 6, 8);          pc += 4;   /* R12 = value */
    *c++ = A_STMDB(13, 0x4000u);     pc += 4;
    *c++ = A_MOV_REG(14, 15);        pc += 4;
    *c++ = A_MOV_REG(15, 7);         pc += 4;   /* call routine */
    *c++ = A_LDMIA(13, 0x4000u);     pc += 4;
    uint32_t tc_next = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_ADD_IMM(5, 5, 1);       pc += 4;
    *c++ = A_B(pc, tc_loop);         pc += 4;
    uint32_t tc_done_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_REG(15, 14);        pc += 4;
    /* Default CallAfter stub: count fires at physical 0x168, record the
     * R12 value at physical 0x108. */
    uint32_t ca_stub_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(3, 2);          pc += 4;
    *c++ = A_MOV_LSL(3, 3, 24);      pc += 4;
    *c++ = A_ADD_IMM(3, 3, 0x168);   pc += 4;
    *c++ = A_LDR(5, 3, 0);           pc += 4;
    *c++ = A_ADD_IMM(5, 5, 1);       pc += 4;
    *c++ = A_STR(5, 3, 0);           pc += 4;
    *c++ = A_MOV_IMM(3, 2);          pc += 4;
    *c++ = A_MOV_LSL(3, 3, 24);      pc += 4;
    *c++ = A_ADD_IMM(3, 3, 0x108);   pc += 4;
    *c++ = A_STR(12, 3, 0);          pc += 4;   /* R12 value */
    *c++ = A_MOV_REG(15, 14);        pc += 4;
    /* CallEvery stub: count fires at physical 0x1A4, R12 at 0x1A8. */
    uint32_t ce_stub_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(3, 2);          pc += 4;
    *c++ = A_MOV_LSL(3, 3, 24);      pc += 4;
    *c++ = A_ADD_IMM(3, 3, 0x1A4);   pc += 4;
    *c++ = A_LDR(5, 3, 0);           pc += 4;
    *c++ = A_ADD_IMM(5, 5, 1);       pc += 4;
    *c++ = A_STR(5, 3, 0);           pc += 4;
    *c++ = A_MOV_IMM(3, 2);          pc += 4;
    *c++ = A_MOV_LSL(3, 3, 24);      pc += 4;
    *c++ = A_ADD_IMM(3, 3, 0x1A8);   pc += 4;
    *c++ = A_STR(12, 3, 0);          pc += 4;
    *c++ = A_MOV_REG(15, 14);        pc += 4;
    /* R200-B07 tail: OS_RemoveTickerEvent (SWI &3D).  R0 = routine,
     * R1 = R12 value; clears the matching slot, counts removals at
     * physical marker 0x1A0. */
    uint32_t removetick_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(4, 0x18);       pc += 4;
    *c++ = A_MOV_LSL(4, 4, 8);       pc += 4;
    *c++ = A_ADD_IMM(4, 4, 0x40);    pc += 4;   /* 0x1840 */
    *c++ = A_MOV_IMM(5, 0);          pc += 4;
    uint32_t rt_scan = pc;
    *c++ = A_MOV_LSL(6, 5, 4);       pc += 4;
    *c++ = A_ADD_REG(6, 4, 6);       pc += 4;   /* slot */
    *c++ = A_LDR(7, 6, 4);           pc += 4;
    *c++ = A_CMP_R(7, 0);            pc += 4;
    int i_rt_m0 = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_LDR(7, 6, 8);           pc += 4;
    *c++ = A_CMP_R(7, 1);            pc += 4;
    int i_rt_hit = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    uint32_t rt_next_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_ADD_IMM(5, 5, 1);       pc += 4;
    *c++ = A_CMP_IMM(5, 4);          pc += 4;
    int i_rt_full = (int)(c - rom); *c++ = A_BLT(pc, 0); pc += 4;
    int i_rt_done = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t rt_hit_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(7, 0);          pc += 4;
    *c++ = A_STR(7, 6, 4);           pc += 4;   /* clear slot */
    *c++ = A_STR(7, 6, 0);           pc += 4;
    *c++ = A_MOV_IMM(7, 2);          pc += 4;
    *c++ = A_MOV_LSL(7, 7, 24);      pc += 4;
    *c++ = A_ADD_IMM(7, 7, 0x1A0);   pc += 4;   /* physical marker 0x1A0 */
    *c++ = A_LDR(8, 7, 0);           pc += 4;
    *c++ = A_ADD_IMM(8, 8, 1);       pc += 4;
    *c++ = A_STR(8, 7, 0);           pc += 4;   /* removed count */
    int i_rt_done2 = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    /* OS_ReadC (SWI 4): non-blocking keyboard read; 0xFF when empty. */
    uint32_t readc_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_BL(pc, key_scan_pc); pc += 4;
    *c++ = A_MOV_IMM(3, 0x16); pc += 4;
    *c++ = A_MOV_LSL(3, 3, 8); pc += 4;
    *c++ = A_ADD_IMM(3, 3, 0x80); pc += 4;
    *c++ = A_LDRB(1, 3, 8); pc += 4;
    *c++ = A_CMP_IMM(1, 0); pc += 4;
    int i_rc_none = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_LDRB(2, 3, 4); pc += 4;
    *c++ = A_ADD_IMM(4, 3, 0x10); pc += 4;
    *c++ = A_LDRB_REG(0, 4, 2); pc += 4;
    *c++ = A_ADD_IMM(2, 2, 1); pc += 4;
    *c++ = A_AND_IMM(2, 2, 31); pc += 4;
    *c++ = A_STRB(2, 3, 4); pc += 4;
    *c++ = A_SUB_IMM(1, 1, 1); pc += 4;
    *c++ = A_STRB(1, 3, 8); pc += 4;
    int i_rc_done = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t rc_none_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    int i_rc_tick = (int)(c - rom); *c++ = A_BL(pc, 0); pc += 4;   /* -> tick_check_pc */
    *c++ = A_B(pc, readc_pc); pc += 4;   /* block until a key arrives */
    /* OS_WriteN: write R1 bytes from R0 through the console. */
    uint32_t writen_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_REG(4, 0);          pc += 4;
    *c++ = A_MOV_REG(5, 1);          pc += 4;
    uint32_t wn_loop = pc;
    *c++ = A_CMP_IMM(5, 0);          pc += 4;
    int i_wn_done = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_LDRB(0, 4, 0);          pc += 4;
    *c++ = A_MOV_IMM(12, 0);         pc += 4;
    *c++ = A_SWI(0);                 pc += 4;   /* nested OS_WriteC */
    *c++ = A_ADD_IMM(4, 4, 1);       pc += 4;
    *c++ = A_SUB_IMM(5, 5, 1);       pc += 4;
    *c++ = A_B(pc, wn_loop);         pc += 4;
    uint32_t wn_done_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(2, 0x3BC);      pc += 4;
    *c++ = A_MOV_IMM(3, 1);          pc += 4;
    *c++ = A_STR(3, 2, 0);           pc += 4;
    int i_wn_finish = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    rom[i_wn_done] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_wn_done * 4, wn_done_pc);

    /* RAMFS find: match "RAMFILE" and allocate a handle backed by RAM. */
    uint32_t ramfind_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_CMP_IMM(0, 0);          pc += 4;
    *c++ = A_BEQ(pc, find_pc);       pc += 4;   /* close uses the generic path */
    *c++ = A_MOV_REG(4, 1);          pc += 4;
    *c++ = A_MOV_REG(0, 1);          pc += 4;
    int i_ram_canon = (int)(c - rom); *c++ = A_BL(pc, 0); pc += 4;
    *c++ = A_MOV_REG(4, 0);          pc += 4;
    *c++ = A_MOV_IMM(5, 0x30);       pc += 4;
    *c++ = A_MOV_LSL(5, 5, 8);       pc += 4;   /* 0x3000 record */
    *c++ = A_LDR(5, 5, 0);           pc += 4;   /* name pointer */
    uint32_t ram_cmp = pc;
    *c++ = A_LDRB_POST(2, 4, 1);     pc += 4;
    *c++ = A_LDRB_POST(3, 5, 1);     pc += 4;
    *c++ = A_CMP_IMM(2, 0);          pc += 4;
    int i_ram_endcmp = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_ORR_IMM(2, 2, 0x20);    pc += 4;
    *c++ = A_ORR_IMM(3, 3, 0x20);    pc += 4;
    *c++ = A_CMP_R(2, 3);            pc += 4;
    int i_ram_mismatch = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_B(pc, ram_cmp);         pc += 4;
    uint32_t ram_endcmp_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_CMP_IMM(3, 0);          pc += 4;
    int i_ram_no0 = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_MOV_IMM(7, 0x14);       pc += 4;
    *c++ = A_MOV_LSL(7, 7, 8);       pc += 4;   /* 0x1400 */
    *c++ = A_MOV_IMM(8, 0);          pc += 4;
    uint32_t ram_slot_loop = pc;
    *c++ = A_LDR(9, 7, 0);           pc += 4;
    *c++ = A_CMP_IMM(9, 0);          pc += 4;
    int i_ram_slot_free = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_ADD_IMM(7, 7, 16);      pc += 4;
    *c++ = A_ADD_IMM(8, 8, 1);       pc += 4;
    *c++ = A_CMP_IMM(8, 4);          pc += 4;
    *c++ = A_BLT(pc, ram_slot_loop); pc += 4;
    *c++ = A_MOV_IMM(0, 0);          pc += 4;
    int i_ram_noslot = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t ram_slot_free_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(9, 1);          pc += 4;
    *c++ = A_STR(9, 7, 0);           pc += 4;
    *c++ = A_MOV_IMM(9, 0x3100);     pc += 4;
    *c++ = A_STR(9, 7, 4);           pc += 4;   /* data */
    *c++ = A_MOV_IMM(9, 0x30);       pc += 4;
    *c++ = A_MOV_LSL(9, 9, 8);       pc += 4;
    *c++ = A_LDR(9, 9, 8);           pc += 4;   /* extent */
    *c++ = A_STR(9, 7, 8);           pc += 4;
    *c++ = A_MOV_IMM(9, 0);          pc += 4;
    *c++ = A_STR(9, 7, 12);          pc += 4;
    *c++ = A_MOV_IMM(9, 0x314);      pc += 4;
    *c++ = A_LDR(0, 9, 0);           pc += 4;
    *c++ = A_ADD_IMM(0, 0, 1);       pc += 4;
    *c++ = A_STR(0, 9, 0);           pc += 4;
    *c++ = A_ADD_IMM(0, 8, 1);       pc += 4;   /* handle */
    *c++ = A_MOV_IMM(9, 0x3D0);      pc += 4;
    *c++ = A_MOV_IMM(1, 1);          pc += 4;
    *c++ = A_STR(1, 9, 0);           pc += 4;   /* RAMFS find marker */
    int i_ram_ok = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t ram_no_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(0, 0);          pc += 4;
    int i_ram_none_done = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    rom[i_ram_endcmp] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_ram_endcmp * 4, ram_endcmp_pc);
    rom[i_ram_mismatch] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_ram_mismatch * 4, ram_no_pc);
    rom[i_ram_no0] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_ram_no0 * 4, ram_no_pc);
    rom[i_ram_slot_free] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_ram_slot_free * 4, ram_slot_free_pc);
    rom[i_ram_noslot] = A_B(ROM_BASE_ADDR + (uint32_t)i_ram_noslot * 4, ram_no_pc);

    /* RAMFS file metadata and save/delete. */
    uint32_t ramfile_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_REG(7, 0);          pc += 4;   /* reason */
    *c++ = A_CMP_IMM(7, 1);          pc += 4;
    int i_ram_save = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(7, 6);          pc += 4;
    int i_ram_delete = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_MOV_IMM(4, 0x30);       pc += 4;
    *c++ = A_MOV_LSL(4, 4, 8);       pc += 4;
    *c++ = A_LDR(4, 4, 8);           pc += 4;   /* length */
    *c++ = A_MOV_IMM(2, 0x3D4);      pc += 4;
    *c++ = A_STR(4, 2, 0);           pc += 4;
    *c++ = A_MOV_IMM(0, 1);          pc += 4;
    int i_ram_meta_done = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t ram_save_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_LDR(4, 13, 0);          pc += 4;   /* saved caller r4 */
    *c++ = A_LDR(5, 13, 4);          pc += 4;   /* saved caller r5 */
    *c++ = A_SUB_REG(5, 5, 4);       pc += 4;   /* length */
    *c++ = A_MOV_IMM(6, 0x31);       pc += 4;
    *c++ = A_MOV_LSL(6, 6, 8);       pc += 4;   /* 0x3100 */
    *c++ = A_MOV_REG(8, 4);          pc += 4;
    *c++ = A_MOV_REG(9, 5);          pc += 4;
    *c++ = A_CMP_IMM(9, 0);          pc += 4;
    int i_ram_save_empty = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    uint32_t ram_save_loop = pc;
    *c++ = A_LDRB_POST(0, 8, 1);     pc += 4;
    *c++ = A_STRB_POST(0, 6, 1);     pc += 4;
    *c++ = A_SUBS_IMM(9, 9, 1);      pc += 4;
    *c++ = A_BNE(pc, ram_save_loop); pc += 4;
    uint32_t ram_save_done_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(0, 0x30);       pc += 4;
    *c++ = A_MOV_LSL(0, 0, 8);       pc += 4;
    *c++ = A_STR(5, 0, 8);           pc += 4;
    *c++ = A_MOV_IMM(0, 0x3D8);      pc += 4;
    *c++ = A_STR(5, 0, 0);           pc += 4;
    *c++ = A_MOV_IMM(0, 1);          pc += 4;
    int i_ram_save_done = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t ram_delete_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(0, 0);          pc += 4;
    *c++ = A_MOV_IMM(1, 0x30);       pc += 4;
    *c++ = A_MOV_LSL(1, 1, 8);       pc += 4;
    *c++ = A_STR(0, 1, 8);           pc += 4;
    *c++ = A_MOV_IMM(1, 0x3DC);      pc += 4;
    *c++ = A_MOV_IMM(0, 1);          pc += 4;
    *c++ = A_STR(0, 1, 0);           pc += 4;
    int i_ram_delete_done = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    rom[i_ram_save] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_ram_save * 4, ram_save_pc);
    rom[i_ram_delete] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_ram_delete * 4, ram_delete_pc);
    rom[i_ram_save_empty] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_ram_save_empty * 4, ram_save_done_pc);

    /* OS_BPut: write R1 at the handle's position, growing the extent. */
    uint32_t bput_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_CMP_IMM(0, 1);          pc += 4;
    int i_bput_bad0 = (int)(c - rom); *c++ = A_BLT(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 5);          pc += 4;
    int i_bput_bad1 = (int)(c - rom); *c++ = A_BGE(pc, 0); pc += 4;
    *c++ = A_SUB_IMM(4, 0, 1);       pc += 4;
    *c++ = A_MOV_LSL(4, 4, 4);       pc += 4;
    *c++ = A_ADD_IMM(4, 4, 0x1400u); pc += 4;
    *c++ = A_LDR(2, 4, 12);          pc += 4;
    *c++ = A_LDR(3, 4, 8);           pc += 4;
    *c++ = A_CMP_R(2, 3);            pc += 4;
    int i_bput_no_grow = (int)(c - rom); *c++ = A_BLT(pc, 0); pc += 4;
    *c++ = A_ADD_IMM(3, 2, 1);       pc += 4;
    *c++ = A_STR(3, 4, 8);           pc += 4;
    *c++ = A_LDR(5, 4, 4);           pc += 4;
    *c++ = A_MOV_IMM(6, 0x31);       pc += 4;
    *c++ = A_MOV_LSL(6, 6, 8);       pc += 4;   /* 0x3100 RAMFILE data */
    *c++ = A_CMP_R(5, 6);            pc += 4;
    int i_bput_not_ram = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_MOV_IMM(6, 0x30);       pc += 4;
    *c++ = A_MOV_LSL(6, 6, 8);       pc += 4;
    *c++ = A_STR(3, 6, 8);           pc += 4;   /* RAMFILE size */
    int i_bput_ram_done = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t bput_chk_scratch_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(6, 0x33);       pc += 4;
    *c++ = A_MOV_LSL(6, 6, 8);       pc += 4;   /* 0x3300 SCRATCH data */
    *c++ = A_CMP_R(5, 6);            pc += 4;
    int i_bput_not_scratch = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_MOV_IMM(6, 0x32);       pc += 4;
    *c++ = A_MOV_LSL(6, 6, 8);       pc += 4;
    *c++ = A_STR(3, 6, 8);           pc += 4;   /* SCRATCH size */
    uint32_t bput_no_grow_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_LDR(5, 4, 4);           pc += 4;
    *c++ = A_ADD_REG(5, 5, 2);       pc += 4;
    *c++ = A_STRB(1, 5, 0);          pc += 4;
    *c++ = A_ADD_IMM(2, 2, 1);       pc += 4;
    *c++ = A_STR(2, 4, 12);          pc += 4;
    int i_bput_done = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t bput_bad_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(0, 2);          pc += 4;
    *c++ = A_MOV_IMM(1, 0x38); pc += 4;
    *c++ = A_MOV_LSL(1, 1, 20); pc += 4;
    *c++ = A_ADD_IMM(1, 1, 462176 & 0xFF0000u); pc += 4;
    *c++ = A_ADD_IMM(1, 1, 462176 & 0xFF00u); pc += 4;
    *c++ = A_ADD_IMM(1, 1, 462176 & 0xFFu); pc += 4;
    *c++ = A_BL(pc, raise_err_pc);   pc += 4;
    int i_bput_bad_done = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    rom[i_bput_bad0] = A_BLT(ROM_BASE_ADDR + (uint32_t)i_bput_bad0 * 4, bput_bad_pc);
    rom[i_bput_bad1] = A_BGE(ROM_BASE_ADDR + (uint32_t)i_bput_bad1 * 4, bput_bad_pc);
    rom[i_bput_no_grow] = A_BLT(ROM_BASE_ADDR + (uint32_t)i_bput_no_grow * 4, bput_no_grow_pc);
    rom[i_bput_not_ram] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_bput_not_ram * 4, bput_chk_scratch_pc);
    rom[i_bput_ram_done] = A_B(ROM_BASE_ADDR + (uint32_t)i_bput_ram_done * 4, bput_no_grow_pc);
    rom[i_bput_not_scratch] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_bput_not_scratch * 4, bput_no_grow_pc);

    /* Shared writable-record find: R4 = canonical name.  Matches the
     * SCRATCH record and allocates a handle backed by its RAM data.  No
     * caller is wired yet; this commit only introduces the routine. */
    uint32_t ovfind_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(5, 0x32);       pc += 4;
    *c++ = A_MOV_LSL(5, 5, 8);       pc += 4;
    *c++ = A_LDR(6, 5, 0);           pc += 4;
    *c++ = A_CMP_IMM(6, 0);          pc += 4;
    int i_ovf_none = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_MOV_REG(0, 4);          pc += 4;
    *c++ = A_MOV_REG(1, 6);          pc += 4;
    uint32_t ovf_cmp = pc;
    *c++ = A_LDRB_POST(2, 0, 1);     pc += 4;
    *c++ = A_LDRB_POST(3, 1, 1);     pc += 4;
    *c++ = A_CMP_IMM(2, 0);          pc += 4;
    int i_ovf_end = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_ORR_IMM(2, 2, 0x20);    pc += 4;
    *c++ = A_ORR_IMM(3, 3, 0x20);    pc += 4;
    *c++ = A_CMP_R(2, 3);            pc += 4;
    int i_ovf_next = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_B(pc, ovf_cmp);         pc += 4;
    uint32_t ovf_end_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_CMP_IMM(3, 0);          pc += 4;
    int i_ovf_next2 = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_MOV_IMM(7, 0x14);       pc += 4;
    *c++ = A_MOV_LSL(7, 7, 8);       pc += 4;
    *c++ = A_MOV_IMM(8, 0);          pc += 4;
    uint32_t ovf_slot = pc;
    *c++ = A_LDR(9, 7, 0);           pc += 4;
    *c++ = A_CMP_IMM(9, 0);          pc += 4;
    int i_ovf_free = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_ADD_IMM(7, 7, 16);      pc += 4;
    *c++ = A_ADD_IMM(8, 8, 1);       pc += 4;
    *c++ = A_CMP_IMM(8, 4);          pc += 4;
    *c++ = A_BLT(pc, ovf_slot);      pc += 4;
    uint32_t ovf_fail_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(0, 0);          pc += 4;
    *c++ = A_MOV_REG(15, 14);        pc += 4;
    uint32_t ovf_free_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(9, 1);          pc += 4;
    *c++ = A_STR(9, 7, 0);           pc += 4;
    *c++ = A_MOV_IMM(9, 0x32);       pc += 4;
    *c++ = A_MOV_LSL(9, 9, 8);       pc += 4;
    *c++ = A_LDR(9, 9, 4);           pc += 4;   /* data base */
    *c++ = A_STR(9, 7, 4);           pc += 4;
    *c++ = A_MOV_IMM(9, 0x32);       pc += 4;
    *c++ = A_MOV_LSL(9, 9, 8);       pc += 4;
    *c++ = A_LDR(9, 9, 8);           pc += 4;   /* extent */
    *c++ = A_STR(9, 7, 8);           pc += 4;
    *c++ = A_MOV_IMM(9, 0);          pc += 4;
    *c++ = A_STR(9, 7, 12);          pc += 4;
    *c++ = A_MOV_IMM(9, 0x314);      pc += 4;
    *c++ = A_LDR(0, 9, 0);           pc += 4;
    *c++ = A_ADD_IMM(0, 0, 1);       pc += 4;
    *c++ = A_STR(0, 9, 0);           pc += 4;
    *c++ = A_ADD_IMM(0, 8, 1);       pc += 4;
    *c++ = A_MOV_REG(15, 14);        pc += 4;
    rom[i_ovf_none] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_ovf_none * 4, ovf_fail_pc);
    rom[i_ovf_end] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_ovf_end * 4, ovf_end_pc);
    rom[i_ovf_next] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_ovf_next * 4, ovf_fail_pc);
    rom[i_ovf_next2] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_ovf_next2 * 4, ovf_fail_pc);
    rom[i_ovf_free] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_ovf_free * 4, ovf_free_pc);
    (void)ovfind_pc;

    /* Shared writable-record file operation: R7 = reason, record 0x3200. */
    uint32_t ovfile_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_CMP_IMM(7, 1);          pc += 4;
    int i_ovfile_save = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(7, 6);          pc += 4;
    int i_ovfile_del = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_MOV_IMM(4, 0x32);       pc += 4;
    *c++ = A_MOV_LSL(4, 4, 8);       pc += 4;
    *c++ = A_LDR(4, 4, 8);           pc += 4;
    *c++ = A_MOV_IMM(2, 0x3F4);      pc += 4;
    *c++ = A_STR(4, 2, 0);           pc += 4;
    *c++ = A_MOV_IMM(0, 1);          pc += 4;
    *c++ = A_MOV_REG(15, 14);        pc += 4;
    uint32_t ovfile_save_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_LDR(4, 13, 0);          pc += 4;
    *c++ = A_MOV_IMM(5, 0x33);       pc += 4;
    *c++ = A_MOV_LSL(5, 5, 8);       pc += 4;
    *c++ = A_MOV_IMM(6, 0x3F8);      pc += 4;
    *c++ = A_LDR(8, 13, 4);          pc += 4;   /* caller end */
    *c++ = A_SUB_REG(8, 8, 4);       pc += 4;   /* length */
    *c++ = A_MOV_REG(9, 8);          pc += 4;
    *c++ = A_CMP_IMM(9, 0);          pc += 4;
    int i_ovfile_empty = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    uint32_t ovfile_copy = pc;
    *c++ = A_LDRB_POST(0, 4, 1);     pc += 4;
    *c++ = A_STRB_POST(0, 5, 1);     pc += 4;
    *c++ = A_SUBS_IMM(9, 9, 1);      pc += 4;
    *c++ = A_BNE(pc, ovfile_copy);   pc += 4;
    uint32_t ovfile_saved_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(4, 0x32);       pc += 4;
    *c++ = A_MOV_LSL(4, 4, 8);       pc += 4;
    *c++ = A_STR(8, 4, 8);           pc += 4;   /* record size */
    *c++ = A_STR(8, 6, 0);           pc += 4;   /* save marker */
    *c++ = A_MOV_IMM(0, 1);          pc += 4;
    *c++ = A_MOV_REG(15, 14);        pc += 4;
    uint32_t ovfile_del_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(4, 0x32);       pc += 4;
    *c++ = A_MOV_LSL(4, 4, 8);       pc += 4;
    *c++ = A_MOV_IMM(9, 0);          pc += 4;
    *c++ = A_STR(9, 4, 0);           pc += 4;   /* remove name */
    *c++ = A_STR(9, 4, 8);           pc += 4;
    *c++ = A_MOV_IMM(4, 0x3FC);      pc += 4;
    *c++ = A_MOV_IMM(9, 1);          pc += 4;
    *c++ = A_STR(9, 4, 0);           pc += 4;
    *c++ = A_MOV_IMM(0, 1);          pc += 4;
    *c++ = A_MOV_REG(15, 14);        pc += 4;
    rom[i_ovfile_save] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_ovfile_save * 4, ovfile_save_pc);
    rom[i_ovfile_del] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_ovfile_del * 4, ovfile_del_pc);
    rom[i_ovfile_empty] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_ovfile_empty * 4, ovfile_saved_pc);
    rom[i_find_ov_call] = A_BL(ROM_BASE_ADDR + (uint32_t)i_find_ov_call * 4, ovfind_pc);
    rom[i_info_ov_call] = A_BL(ROM_BASE_ADDR + (uint32_t)i_info_ov_call * 4, ovfile_pc);
    (void)ovfile_pc;

    /* OS_GenerateError: copy R0's {errno, message} into the kernel block. */
    uint32_t generr_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_LDR(2, 0, 0);           pc += 4;
    *c++ = A_LDR(3, 0, 4);           pc += 4;
    *c++ = A_MOV_IMM(4, 0x1A);       pc += 4;
    *c++ = A_MOV_LSL(4, 4, 8);       pc += 4;
    *c++ = A_STR(2, 4, 0);           pc += 4;
    *c++ = A_STR(3, 4, 4);           pc += 4;
    *c++ = A_LDR(2, 4, 8);           pc += 4;
    *c++ = A_ADD_IMM(2, 2, 1);       pc += 4;
    *c++ = A_STR(2, 4, 8);           pc += 4;
    *c++ = A_MOV_REG(0, 4);          pc += 4;
    int i_generr_done = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;

    /* OS_Exit: record the code and stop the kernel.
     * R200-A06/PRM: if an exit handler is installed in env slot 11 at
     * 0x1824, call it first with the original R0 exit code and R12 =
     * workspace; preserve R0/LR across the call. */
    uint32_t exit_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(6, 0x18);       pc += 4;
    *c++ = A_MOV_LSL(6, 6, 8);       pc += 4;   /* env base 0x17A0 + slot 11 -> 0x1824 */
    *c++ = A_ADD_IMM(6, 6, 0x24);    pc += 4;
    *c++ = A_LDR(7, 6, 0);           pc += 4;   /* handler */
    *c++ = A_CMP_IMM(7, 0);          pc += 4;
    int i_exit_none = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_LDR(12, 6, 4);          pc += 4;   /* R12 = workspace */
    *c++ = A_STMDB(13, 0x4001u);     pc += 4;   /* save r0 + lr */
    *c++ = A_MOV_REG(14, 15);        pc += 4;   /* lr = return address */
    *c++ = A_MOV_REG(15, 7);         pc += 4;   /* call handler */
    *c++ = A_LDMIA(13, 0x4001u);     pc += 4;   /* restore r0 + lr */
    uint32_t exit_none_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(2, 0x1A);       pc += 4;
    *c++ = A_MOV_LSL(2, 2, 8);       pc += 4;
    *c++ = A_STR(0, 2, 12);          pc += 4;   /* exit code */
    *c++ = A_MOV_IMM(3, 1);          pc += 4;
    *c++ = A_STR(3, 2, 16);          pc += 4;   /* exited marker */
    *c++ = A_SPIN;                   pc += 4;

    /* Read one ADFS sector: R5 = logical sector, R7 = destination. */
    adfs_read_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_LSR_IMM(8, 5, 5);      pc += 4;   /* track */
    *c++ = A_MOV_LSL(9, 5, 27);     pc += 4;
    *c++ = A_LSR_IMM(9, 9, 27);     pc += 4;   /* rem */
    *c++ = A_LSR_IMM(10, 9, 4);     pc += 4;   /* side */
    *c++ = A_MOV_LSL(9, 9, 28);     pc += 4;
    *c++ = A_LSR_IMM(9, 9, 28);     pc += 4;
    *c++ = A_MOV_IMM(4, 0x32);      pc += 4;
    *c++ = A_MOV_LSL(4, 4, 4);      pc += 4;
    *c++ = A_ADD_IMM(4, 4, 5);      pc += 4;
    *c++ = A_MOV_LSL(4, 4, 16);     pc += 4;
    *c++ = A_MOV_IMM(0, 0x0E);      pc += 4;
    *c++ = A_CMP_IMM(10, 0);        pc += 4;
    int i_ar_side = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_ADD_IMM(0, 0, 0x10);   pc += 4;
    uint32_t ar_side_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_STRB(0, 4, 0x40);      pc += 4;
    *c++ = A_MOV_IMM(0, 0x08);      pc += 4;
    *c++ = A_STRB(0, 4, 0x18);      pc += 4;
    *c++ = A_MOV_IMM(4, 0x33);      pc += 4;
    *c++ = A_MOV_LSL(4, 4, 4);      pc += 4;
    *c++ = A_ADD_IMM(4, 4, 1);      pc += 4;
    *c++ = A_MOV_LSL(4, 4, 16);     pc += 4;
    *c++ = A_STRB(8, 4, 4);         pc += 4;
    *c++ = A_STRB(8, 4, 12);        pc += 4;
    *c++ = A_MOV_IMM(0, 0x10);      pc += 4;
    *c++ = A_STRB(0, 4, 0);         pc += 4;
    *c++ = A_MOV_IMM(6, 0x40000);   pc += 4;
    uint32_t ar_seek = pc;
    *c++ = A_LDRB(0, 4, 0);         pc += 4;
    *c++ = A_TST_IMM(0, 0x01);      pc += 4;
    int i_ar_seek_done = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_SUBS_IMM(6, 6, 1);     pc += 4;
    *c++ = A_BNE(pc, ar_seek);      pc += 4;
    int i_ar_seek_fail = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t ar_seek_done_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_STRB(9, 4, 8);         pc += 4;
    *c++ = A_MOV_IMM(0, 0x80);      pc += 4;
    *c++ = A_STRB(0, 4, 0);         pc += 4;
    *c++ = A_MOV_IMM(6, 0x40000);   pc += 4;
    uint32_t ar_wait = pc;
    *c++ = A_LDRB(0, 4, 0);         pc += 4;
    *c++ = A_TST_IMM(0, 0x02);      pc += 4;
    int i_ar_drq = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_TST_IMM(0, 0x01);      pc += 4;
    int i_ar_fail = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_SUBS_IMM(6, 6, 1);     pc += 4;
    *c++ = A_BNE(pc, ar_wait);      pc += 4;
    int i_ar_to = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t ar_drq_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(8, 256);       pc += 4;
    uint32_t ar_read = pc;
    *c++ = A_LDRB(0, 4, 12);        pc += 4;
    *c++ = A_STRB_POST(0, 7, 1);    pc += 4;
    *c++ = A_SUBS_IMM(8, 8, 1);     pc += 4;
    int i_ar_bytes = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    uint32_t ar_next = pc;
    *c++ = A_LDRB(0, 4, 0);         pc += 4;
    *c++ = A_TST_IMM(0, 0x02);      pc += 4;
    *c++ = A_BNE(pc, ar_read);      pc += 4;
    *c++ = A_B(pc, ar_next);        pc += 4;
    uint32_t ar_ok_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(0, 1);         pc += 4;
    *c++ = A_MOV_REG(15, 14);       pc += 4;
    uint32_t ar_fail_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(0, 0);         pc += 4;
    *c++ = A_MOV_REG(15, 14);       pc += 4;
    rom[i_ar_side] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_ar_side * 4, ar_side_pc);
    rom[i_ar_seek_done] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_ar_seek_done * 4, ar_seek_done_pc);
    rom[i_ar_seek_fail] = A_B(ROM_BASE_ADDR + (uint32_t)i_ar_seek_fail * 4, ar_fail_pc);
    rom[i_ar_drq] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_ar_drq * 4, ar_drq_pc);
    rom[i_ar_fail] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_ar_fail * 4, ar_fail_pc);
    rom[i_ar_to] = A_B(ROM_BASE_ADDR + (uint32_t)i_ar_to * 4, ar_fail_pc);
    rom[i_ar_bytes] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_ar_bytes * 4, ar_ok_pc);
    (void)adfs_read_pc;

    /* Write one ADFS sector: R5 = logical sector, R7 = source. */
    adfs_write_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_LSR_IMM(8, 5, 5);      pc += 4;   /* track */
    *c++ = A_MOV_LSL(9, 5, 27);     pc += 4;
    *c++ = A_LSR_IMM(9, 9, 27);     pc += 4;   /* rem */
    *c++ = A_LSR_IMM(10, 9, 4);     pc += 4;   /* side */
    *c++ = A_MOV_LSL(9, 9, 28);     pc += 4;
    *c++ = A_LSR_IMM(9, 9, 28);     pc += 4;   /* sector */
    *c++ = A_MOV_IMM(4, 0x32);      pc += 4;
    *c++ = A_MOV_LSL(4, 4, 4);      pc += 4;
    *c++ = A_ADD_IMM(4, 4, 5);      pc += 4;
    *c++ = A_MOV_LSL(4, 4, 16);     pc += 4;   /* 0x03250000 */
    *c++ = A_MOV_IMM(0, 0x0E);      pc += 4;
    *c++ = A_CMP_IMM(10, 0);        pc += 4;
    int i_aw_side = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_ADD_IMM(0, 0, 0x10);   pc += 4;
    uint32_t aw_side_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_STRB(0, 4, 0x40);      pc += 4;
    *c++ = A_MOV_IMM(0, 0x08);      pc += 4;
    *c++ = A_STRB(0, 4, 0x18);      pc += 4;
    *c++ = A_MOV_IMM(4, 0x33);      pc += 4;
    *c++ = A_MOV_LSL(4, 4, 4);      pc += 4;
    *c++ = A_ADD_IMM(4, 4, 1);      pc += 4;
    *c++ = A_MOV_LSL(4, 4, 16);     pc += 4;   /* 0x03310000 */
    *c++ = A_STRB(8, 4, 4);         pc += 4;   /* track register */
    *c++ = A_STRB(8, 4, 12);        pc += 4;   /* seek target */
    *c++ = A_MOV_IMM(0, 0x10);      pc += 4;
    *c++ = A_STRB(0, 4, 0);         pc += 4;   /* seek */
    *c++ = A_MOV_IMM(6, 0x40000);   pc += 4;
    uint32_t aw_seek = pc;
    *c++ = A_LDRB(0, 4, 0);         pc += 4;
    *c++ = A_TST_IMM(0, 0x01);      pc += 4;
    int i_aw_seek_done = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_SUBS_IMM(6, 6, 1);     pc += 4;
    *c++ = A_BNE(pc, aw_seek);      pc += 4;
    int i_aw_seek_fail = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t aw_seek_done_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_STRB(9, 4, 8);         pc += 4;   /* sector */
    *c++ = A_MOV_IMM(0, 0xA0);      pc += 4;
    *c++ = A_STRB(0, 4, 0);         pc += 4;   /* write sector */
    *c++ = A_MOV_IMM(6, 0x40000);   pc += 4;
    *c++ = A_MOV_IMM(8, 256);       pc += 4;
    uint32_t aw_wait = pc;
    *c++ = A_LDRB(0, 4, 0);         pc += 4;
    *c++ = A_TST_IMM(0, 0x02);      pc += 4;
    int i_aw_drq = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_TST_IMM(0, 0x01);      pc += 4;
    int i_aw_fail = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_SUBS_IMM(6, 6, 1);     pc += 4;
    *c++ = A_BNE(pc, aw_wait);      pc += 4;
    int i_aw_to = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t aw_drq_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_LDRB_POST(0, 7, 1);    pc += 4;
    *c++ = A_STRB(0, 4, 12);        pc += 4;
    *c++ = A_SUBS_IMM(8, 8, 1);     pc += 4;
    *c++ = A_BNE(pc, aw_wait);      pc += 4;
    uint32_t aw_done_wait = pc;
    *c++ = A_LDRB(0, 4, 0);         pc += 4;
    *c++ = A_TST_IMM(0, 0x01);      pc += 4;
    int i_aw_ok = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_SUBS_IMM(6, 6, 1);     pc += 4;
    *c++ = A_BNE(pc, aw_done_wait); pc += 4;
    int i_aw_to2 = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t aw_ok_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(0, 1);         pc += 4;
    *c++ = A_MOV_REG(15, 14);       pc += 4;
    uint32_t aw_fail_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(0, 0xD0);       pc += 4;   /* force interrupt */
    *c++ = A_STRB(0, 4, 0);          pc += 4;
    *c++ = A_MOV_IMM(0, 0);          pc += 4;
    *c++ = A_MOV_REG(15, 14);        pc += 4;
    rom[i_aw_side] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_aw_side * 4, aw_side_pc);
    rom[i_aw_seek_done] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_aw_seek_done * 4, aw_seek_done_pc);
    rom[i_aw_seek_fail] = A_B(ROM_BASE_ADDR + (uint32_t)i_aw_seek_fail * 4, aw_fail_pc);
    rom[i_aw_drq] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_aw_drq * 4, aw_drq_pc);
    rom[i_aw_fail] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_aw_fail * 4, aw_fail_pc);
    rom[i_aw_to] = A_B(ROM_BASE_ADDR + (uint32_t)i_aw_to * 4, aw_fail_pc);
    rom[i_aw_ok] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_aw_ok * 4, aw_ok_pc);
    rom[i_aw_to2] = A_B(ROM_BASE_ADDR + (uint32_t)i_aw_to2 * 4, aw_fail_pc);

    /* Read a 1280-byte old-ADFS directory: five contiguous 256-byte sectors
     * into R7.  R5 = first sector.  Returns R0 = 1 on success.
     *
     * Single-entry write-through directory cache.  Only the canonical
     * 0x3800 directory buffer is cached (the 0x4800 buffer is used for
     * nested-directory and single-sector reads that bypass this routine).
     * Metadata lives at 0x9FF8 (valid) / 0x9FFC (base sector). */
    adfs_read_dir_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_STMDB(13, 0x4810u);     pc += 4;   /* save r4, r11, lr */
    *c++ = A_MOV_IMM(4, 0x9F);       pc += 4;
    *c++ = A_MOV_LSL(4, 4, 8);       pc += 4;
    *c++ = A_ADD_IMM(4, 4, 0xF8);    pc += 4;   /* 0x9FF8 cache valid */
    *c++ = A_LDR(0, 4, 0);           pc += 4;
    *c++ = A_CMP_IMM(0, 0);          pc += 4;
    int i_ard_hitv = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_LDR(0, 4, 4);           pc += 4;   /* cached base sector */
    *c++ = A_CMP_R(0, 5);            pc += 4;
    int i_ard_hitb = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_MOV_IMM(0, 0x38);       pc += 4;
    *c++ = A_MOV_LSL(0, 0, 8);       pc += 4;   /* 0x3800 */
    *c++ = A_CMP_R(7, 0);            pc += 4;
    int i_ard_hitp = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    /* Count cache hits for the deterministic probe at 0x9FF0. */
    *c++ = A_MOV_IMM(4, 0x9F);       pc += 4;
    *c++ = A_MOV_LSL(4, 4, 8);       pc += 4;
    *c++ = A_ADD_IMM(4, 4, 0xF0);    pc += 4;
    *c++ = A_LDR(0, 4, 0);           pc += 4;
    *c++ = A_ADD_IMM(0, 0, 1);       pc += 4;
    *c++ = A_STR(0, 4, 0);           pc += 4;
    *c++ = A_MOV_IMM(0, 1);          pc += 4;
    *c++ = A_LDMIA(13, 0x4810u);     pc += 4;
    *c++ = A_MOV_REG(15, 14);        pc += 4;
    uint32_t ard_miss_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    /* Invalidate before a read that may fail part-way through. */
    *c++ = A_MOV_IMM(0, 0);          pc += 4;
    *c++ = A_STR(0, 4, 0);           pc += 4;
    *c++ = A_MOV_IMM(11, 5);         pc += 4;   /* sectors remaining */
    uint32_t ard_loop = pc;
    *c++ = A_BL(pc, adfs_read_pc);   pc += 4;
    *c++ = A_CMP_IMM(0, 0);          pc += 4;
    int i_ard_fail = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_ADD_IMM(5, 5, 1);       pc += 4;
    *c++ = A_SUBS_IMM(11, 11, 1);    pc += 4;
    *c++ = A_BNE(pc, ard_loop);      pc += 4;
    /* If the destination was 0x3800 (R7 is now 0x3D00), cache it. */
    *c++ = A_MOV_IMM(4, 0x3D);       pc += 4;
    *c++ = A_MOV_LSL(4, 4, 8);       pc += 4;
    *c++ = A_CMP_R(7, 4);            pc += 4;
    int i_ard_nocache = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_MOV_IMM(4, 0x9F);       pc += 4;
    *c++ = A_MOV_LSL(4, 4, 8);       pc += 4;
    *c++ = A_ADD_IMM(4, 4, 0xF8);    pc += 4;
    *c++ = A_MOV_IMM(0, 1);          pc += 4;
    *c++ = A_STR(0, 4, 0);           pc += 4;   /* valid */
    *c++ = A_SUB_IMM(0, 5, 5);       pc += 4;   /* first sector */
    *c++ = A_STR(0, 4, 4);           pc += 4;
    uint32_t ard_nocache_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(0, 1);          pc += 4;
    *c++ = A_LDMIA(13, 0x4810u);     pc += 4;
    *c++ = A_MOV_REG(15, 14);        pc += 4;
    uint32_t ard_fail_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(0, 0);          pc += 4;
    *c++ = A_LDMIA(13, 0x4810u);     pc += 4;
    *c++ = A_MOV_REG(15, 14);        pc += 4;
    rom[i_ard_hitv] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_ard_hitv * 4, ard_miss_pc);
    rom[i_ard_hitb] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_ard_hitb * 4, ard_miss_pc);
    rom[i_ard_hitp] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_ard_hitp * 4, ard_miss_pc);
    rom[i_ard_fail] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_ard_fail * 4, ard_fail_pc);
    rom[i_ard_nocache] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_ard_nocache * 4, ard_nocache_pc);

    /* ADFS free-space total: read the old-map free list in sectors 0 and 1
     * and sum the fragment lengths. Returns R0 = free bytes (0 on failure). */
    adfs_free_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_STMDB(13, 0x4910u);     pc += 4;   /* save r4, r8, r11, lr */
    *c++ = A_MOV_IMM(5, 0);          pc += 4;   /* sector 0 */
    *c++ = A_MOV_IMM(7, 0x3D);       pc += 4;
    *c++ = A_MOV_LSL(7, 7, 8);       pc += 4;   /* 0x3D00 */
    *c++ = A_BL(pc, adfs_read_pc);   pc += 4;
    *c++ = A_CMP_IMM(0, 0);          pc += 4;
    int i_af_free_fail1 = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_MOV_IMM(5, 1);          pc += 4;   /* sector 1 */
    *c++ = A_MOV_IMM(7, 0x3E);       pc += 4;
    *c++ = A_MOV_LSL(7, 7, 8);       pc += 4;   /* 0x3E00 */
    *c++ = A_BL(pc, adfs_read_pc);   pc += 4;
    *c++ = A_CMP_IMM(0, 0);          pc += 4;
    int i_af_free_fail2 = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_MOV_IMM(2, 0x3E);       pc += 4;
    *c++ = A_MOV_LSL(2, 2, 8);       pc += 4;   /* lengths base */
    *c++ = A_LDRB(9, 2, 254);        pc += 4;   /* free-list end */
    *c++ = A_MOV_IMM(10, 0);         pc += 4;   /* byte offset */
    *c++ = A_MOV_IMM(8, 0);          pc += 4;   /* sector total */
    *c++ = A_MOV_IMM(11, 0x3D);      pc += 4;
    *c++ = A_MOV_LSL(11, 11, 8);     pc += 4;   /* starts base */
    *c++ = A_MOV_IMM(12, 0);         pc += 4;   /* largest fragment sectors */
    uint32_t af_free_loop = pc;
    *c++ = A_CMP_R(10, 9);           pc += 4;
    int i_af_free_end = (int)(c - rom); *c++ = A_BGE(pc, 0); pc += 4;
    *c++ = A_ADD_REG(3, 2, 10);      pc += 4;
    *c++ = A_LDRB(4, 3, 0);          pc += 4;
    *c++ = A_LDRB(5, 3, 1);          pc += 4;
    *c++ = A_MOV_LSL(5, 5, 8);       pc += 4;
    *c++ = A_ORR_REG(4, 4, 5);       pc += 4;
    *c++ = A_LDRB(5, 3, 2);          pc += 4;
    *c++ = A_MOV_LSL(5, 5, 16);      pc += 4;
    *c++ = A_ORR_REG(4, 4, 5);       pc += 4;   /* length */
    *c++ = A_ADD_REG(8, 8, 4);       pc += 4;
    *c++ = A_CMP_R(4, 12);           pc += 4;
    int i_af_free_max = (int)(c - rom); *c++ = A_BLE(pc, 0); pc += 4;
    *c++ = A_MOV_REG(12, 4);         pc += 4;   /* largest */
    uint32_t af_free_max = pc;
    *c++ = A_ADD_IMM(10, 10, 3);     pc += 4;
    *c++ = A_B(pc, af_free_loop);    pc += 4;
    uint32_t af_free_end_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_LSL(0, 8, 8);       pc += 4;   /* total bytes */
    *c++ = A_MOV_LSL(1, 12, 8);      pc += 4;   /* largest bytes */
    *c++ = A_LDMIA(13, 0x4910u);     pc += 4;
    *c++ = A_MOV_REG(15, 14);        pc += 4;
    uint32_t af_free_fail_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(0, 0);          pc += 4;
    *c++ = A_MOV_IMM(1, 0);          pc += 4;
    *c++ = A_LDMIA(13, 0x4910u);     pc += 4;
    *c++ = A_MOV_REG(15, 14);        pc += 4;
    rom[i_af_free_fail1] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_af_free_fail1 * 4, af_free_fail_pc);
    rom[i_af_free_fail2] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_af_free_fail2 * 4, af_free_fail_pc);
    rom[i_af_free_end] = A_BGE(ROM_BASE_ADDR + (uint32_t)i_af_free_end * 4, af_free_end_pc);
    rom[i_af_free_max] = A_BLE(ROM_BASE_ADDR + (uint32_t)i_af_free_max * 4, af_free_max);
    rom[i_fsc_free_call] = A_BL(ROM_BASE_ADDR + (uint32_t)i_fsc_free_call * 4, adfs_free_pc);

    uint32_t adfs_cks_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(1, 255); pc += 4;
    *c++ = A_MOV_IMM(2, 254); pc += 4;
    uint32_t cks_loop = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_CMP_IMM(1, 255); pc += 4;
    int i_cks_nofold = (int)(c - rom); *c++ = A_BLE(pc, 0); pc += 4;
    *c++ = A_ADD_IMM(1, 1, 1); pc += 4;
    *c++ = A_AND_IMM(1, 1, 0xFF); pc += 4;
    uint32_t cks_nofold = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_LDRB_REG(3, 0, 2); pc += 4;
    *c++ = A_ADD_REG(1, 1, 3); pc += 4;
    *c++ = A_SUBS_IMM(2, 2, 1); pc += 4;
    int i_cks_loop = (int)(c - rom); *c++ = A_BGE(pc, 0); pc += 4;
    *c++ = A_AND_IMM(0, 1, 0xFF); pc += 4;
    *c++ = A_MOV_REG(15, 14); pc += 4;
    rom[i_cks_nofold] = A_BLE(ROM_BASE_ADDR + (uint32_t)i_cks_nofold * 4, cks_nofold);
    rom[i_cks_loop] = A_BGE(ROM_BASE_ADDR + (uint32_t)i_cks_loop * 4, cks_loop);

    /* ADFS map statistics over in-memory old map at 0x3D00/0x3E00.
     * R0 = total free sectors, R1 = largest contiguous free fragment. */
    uint32_t adfs_map_stat_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;

    *c++ = A_STMDB(13, 0x4FF0u); pc += 4;
    *c++ = A_MOV_IMM(4, 0x3D); pc += 4;
    *c++ = A_MOV_LSL(4, 4, 8); pc += 4;
    *c++ = A_MOV_IMM(5, 0x3E); pc += 4;
    *c++ = A_MOV_LSL(5, 5, 8); pc += 4;
    *c++ = A_LDRB(6, 5, 254); pc += 4;
    *c++ = A_MOV_IMM(8, 0); pc += 4;
    *c++ = A_MOV_IMM(0, 0); pc += 4;
    *c++ = A_MOV_IMM(1, 0); pc += 4;
    uint32_t mstat_scan = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_CMP_R(8, 6); pc += 4;
    int i_mstat_end = (int)(c - rom); *c++ = A_BGE(pc, 0); pc += 4;
    *c++ = A_ADD_REG(3, 5, 8); pc += 4;
    *c++ = A_LDRB(2, 3, 0); pc += 4;
    *c++ = A_LDRB(1, 3, 1); pc += 4;
    *c++ = A_MOV_LSL(1, 1, 8); pc += 4;
    *c++ = A_ORR_REG(2, 2, 1); pc += 4;
    *c++ = A_LDRB(1, 3, 2); pc += 4;
    *c++ = A_MOV_LSL(1, 1, 16); pc += 4;
    *c++ = A_ORR_REG(2, 2, 1); pc += 4;
    *c++ = A_ADD_REG(0, 0, 2); pc += 4;
    *c++ = A_CMP_R(2, 1); pc += 4;
    int i_mstat_max = (int)(c - rom); *c++ = A_BLE(pc, 0); pc += 4;
    *c++ = A_MOV_REG(1, 2); pc += 4;
    uint32_t mstat_max = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_ADD_IMM(8, 8, 3); pc += 4;
    *c++ = A_B(pc, mstat_scan); pc += 4;
    uint32_t mstat_end = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_LDMIA(13, 0x4FF0u); pc += 4;
    *c++ = A_MOV_REG(15, 14); pc += 4;
    rom[i_mstat_end] = A_BGE(ROM_BASE_ADDR + (uint32_t)i_mstat_end * 4, mstat_end);
    rom[i_mstat_max] = A_BLE(ROM_BASE_ADDR + (uint32_t)i_mstat_max * 4, mstat_max);

    uint32_t adfs_map_alloc_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_STMDB(13, 0x4FF0u); pc += 4;
    *c++ = A_SUB_IMM(13, 13, 16); pc += 4;
    *c++ = A_STR(0, 13, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 0); pc += 4;
    int i_ma_zero = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_MOV_IMM(5, 0); pc += 4;
    *c++ = A_MOV_IMM(7, 0x3D); pc += 4;
    *c++ = A_MOV_LSL(7, 7, 8); pc += 4;
    *c++ = A_BL(pc, adfs_read_pc); pc += 4;
    *c++ = A_CMP_IMM(0, 0); pc += 4;
    int i_ma_rd1 = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_MOV_IMM(5, 1); pc += 4;
    *c++ = A_MOV_IMM(7, 0x3E); pc += 4;
    *c++ = A_MOV_LSL(7, 7, 8); pc += 4;
    *c++ = A_BL(pc, adfs_read_pc); pc += 4;
    *c++ = A_CMP_IMM(0, 0); pc += 4;
    int i_ma_rd2 = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_MOV_IMM(4, 0x3D); pc += 4;
    *c++ = A_MOV_LSL(4, 4, 8); pc += 4;
    *c++ = A_MOV_IMM(5, 0x3E); pc += 4;
    *c++ = A_MOV_LSL(5, 5, 8); pc += 4;
    *c++ = A_STR(4, 13, 8); pc += 4;
    *c++ = A_STR(5, 13, 12); pc += 4;
    *c++ = A_LDRB(6, 5, 254); pc += 4;
    *c++ = A_MOV_IMM(8, 0); pc += 4;
    uint32_t ma_scan = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_CMP_R(8, 6); pc += 4;
    int i_ma_end = (int)(c - rom); *c++ = A_BGE(pc, 0); pc += 4;
    *c++ = A_ADD_REG(3, 5, 8); pc += 4;
    *c++ = A_LDRB(0, 3, 0); pc += 4;
    *c++ = A_LDRB(1, 3, 1); pc += 4;
    *c++ = A_MOV_LSL(1, 1, 8); pc += 4;
    *c++ = A_ORR_REG(0, 0, 1); pc += 4;
    *c++ = A_LDRB(1, 3, 2); pc += 4;
    *c++ = A_MOV_LSL(1, 1, 16); pc += 4;
    *c++ = A_ORR_REG(0, 0, 1); pc += 4;
    *c++ = A_LDR(9, 13, 0); pc += 4;
    *c++ = A_CMP_R(0, 9); pc += 4;
    int i_ma_found = (int)(c - rom); *c++ = A_BGE(pc, 0); pc += 4;
    *c++ = A_ADD_IMM(8, 8, 3); pc += 4;
    int i_ma_scan_loop = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t ma_found = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_ADD_REG(3, 4, 8); pc += 4;
    *c++ = A_LDRB(10, 3, 0); pc += 4;
    *c++ = A_LDRB(1, 3, 1); pc += 4;
    *c++ = A_MOV_LSL(1, 1, 8); pc += 4;
    *c++ = A_ORR_REG(10, 10, 1); pc += 4;
    *c++ = A_LDRB(1, 3, 2); pc += 4;
    *c++ = A_MOV_LSL(1, 1, 16); pc += 4;
    *c++ = A_ORR_REG(10, 10, 1); pc += 4;
    *c++ = A_STR(10, 13, 4); pc += 4;
    *c++ = A_SUB_REG(11, 0, 9); pc += 4;
    *c++ = A_CMP_IMM(11, 0); pc += 4;
    int i_ma_remove = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_ADD_REG(1, 10, 9); pc += 4;
    *c++ = A_STRB(1, 3, 0); pc += 4;
    *c++ = A_LSR_IMM(2, 1, 8); pc += 4;
    *c++ = A_STRB(2, 3, 1); pc += 4;
    *c++ = A_LSR_IMM(2, 2, 8); pc += 4;
    *c++ = A_STRB(2, 3, 2); pc += 4;
    *c++ = A_ADD_REG(3, 5, 8); pc += 4;
    *c++ = A_STRB(11, 3, 0); pc += 4;
    *c++ = A_LSR_IMM(2, 11, 8); pc += 4;
    *c++ = A_STRB(2, 3, 1); pc += 4;
    *c++ = A_LSR_IMM(2, 2, 8); pc += 4;
    *c++ = A_STRB(2, 3, 2); pc += 4;
    int i_ma_update = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t ma_remove = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_REG(1, 8); pc += 4;
    uint32_t ma_shift = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_ADD_IMM(2, 1, 3); pc += 4;
    *c++ = A_CMP_R(2, 6); pc += 4;
    int i_ma_shift_done = (int)(c - rom); *c++ = A_BGE(pc, 0); pc += 4;
    *c++ = A_ADD_REG(3, 4, 2); pc += 4;
    *c++ = A_ADD_REG(7, 4, 1); pc += 4;
    *c++ = A_LDRB(0, 3, 0); pc += 4;
    *c++ = A_STRB(0, 7, 0); pc += 4;
    *c++ = A_LDRB(0, 3, 1); pc += 4;
    *c++ = A_STRB(0, 7, 1); pc += 4;
    *c++ = A_LDRB(0, 3, 2); pc += 4;
    *c++ = A_STRB(0, 7, 2); pc += 4;
    *c++ = A_ADD_REG(3, 5, 2); pc += 4;
    *c++ = A_ADD_REG(7, 5, 1); pc += 4;
    *c++ = A_LDRB(0, 3, 0); pc += 4;
    *c++ = A_STRB(0, 7, 0); pc += 4;
    *c++ = A_LDRB(0, 3, 1); pc += 4;
    *c++ = A_STRB(0, 7, 1); pc += 4;
    *c++ = A_LDRB(0, 3, 2); pc += 4;
    *c++ = A_STRB(0, 7, 2); pc += 4;
    *c++ = A_ADD_IMM(1, 1, 3); pc += 4;
    int i_ma_shift_loop = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t ma_shift_done = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_SUB_IMM(6, 6, 3); pc += 4;
    *c++ = A_STRB(6, 5, 254); pc += 4;
    uint32_t ma_update = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_REG(0, 4); pc += 4;
    *c++ = A_BL(pc, adfs_cks_pc); pc += 4;
    *c++ = A_STRB(0, 4, 255); pc += 4;
    *c++ = A_MOV_REG(0, 5); pc += 4;
    *c++ = A_BL(pc, adfs_cks_pc); pc += 4;
    *c++ = A_STRB(0, 5, 255); pc += 4;
    *c++ = A_STR(4, 13, 8); pc += 4;
    *c++ = A_STR(5, 13, 12); pc += 4;
    *c++ = A_MOV_IMM(5, 0); pc += 4;
    *c++ = A_MOV_REG(7, 4); pc += 4;
    *c++ = A_BL(pc, adfs_write_pc); pc += 4;
    *c++ = A_CMP_IMM(0, 0); pc += 4;
    int i_ma_wr1 = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_LDR(7, 13, 12); pc += 4;
    *c++ = A_MOV_IMM(5, 1); pc += 4;
    *c++ = A_BL(pc, adfs_write_pc); pc += 4;
    *c++ = A_CMP_IMM(0, 0); pc += 4;
    int i_ma_wr2 = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_MOV_IMM(3, 0xBE0); pc += 4;   /* clear ADFS errno */
    *c++ = A_MOV_IMM(2, 0); pc += 4;
    *c++ = A_STR(2, 3, 0); pc += 4;
    *c++ = A_LDR(0, 13, 4); pc += 4;
    int i_ma_ok = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    /* No contiguous fragment fits.  errno 98 "compaction required"
     * (total free >= requested but largest < requested) vs errno 1. */
    uint32_t ma_full = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_LDR(9, 13, 0); pc += 4;
    *c++ = A_BL(pc, adfs_map_stat_pc); pc += 4;
    *c++ = A_LDR(9, 13, 0); pc += 4;
    *c++ = A_MOV_IMM(2, 1); pc += 4;
    *c++ = A_CMP_R(0, 9); pc += 4;
    int i_ma_full_space = (int)(c - rom); *c++ = A_BLT(pc, 0); pc += 4;
    *c++ = A_CMP_R(1, 9); pc += 4;
    int i_ma_full_frag = (int)(c - rom); *c++ = A_BGE(pc, 0); pc += 4;
    *c++ = A_MOV_IMM(2, 98); pc += 4;
    uint32_t ma_full_set = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(3, 0xBE0); pc += 4;
    *c++ = A_STR(2, 3, 0); pc += 4;
    *c++ = A_MOV_IMM(0, 0); pc += 4;
    int i_ma_full_done = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t ma_fail = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(3, 0xBE0); pc += 4;
    *c++ = A_MOV_IMM(2, 1); pc += 4;
    *c++ = A_STR(2, 3, 0); pc += 4;
    *c++ = A_MOV_IMM(0, 0); pc += 4;
    uint32_t ma_done = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_ADD_IMM(13, 13, 16); pc += 4;
    *c++ = A_LDMIA(13, 0x4FF0u); pc += 4;
    *c++ = A_MOV_REG(15, 14); pc += 4;
    rom[i_ma_zero] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_ma_zero * 4, ma_fail);
    rom[i_ma_rd1] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_ma_rd1 * 4, ma_fail);
    rom[i_ma_rd2] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_ma_rd2 * 4, ma_fail);
    rom[i_ma_end] = A_BGE(ROM_BASE_ADDR + (uint32_t)i_ma_end * 4, ma_full);
    rom[i_ma_full_space] = A_BLT(ROM_BASE_ADDR + (uint32_t)i_ma_full_space * 4, ma_full_set);
    rom[i_ma_full_frag] = A_BGE(ROM_BASE_ADDR + (uint32_t)i_ma_full_frag * 4, ma_full_set);
    rom[i_ma_full_done] = A_B(ROM_BASE_ADDR + (uint32_t)i_ma_full_done * 4, ma_done);
    rom[i_ma_found] = A_BGE(ROM_BASE_ADDR + (uint32_t)i_ma_found * 4, ma_found);
    rom[i_ma_scan_loop] = A_B(ROM_BASE_ADDR + (uint32_t)i_ma_scan_loop * 4, ma_scan);
    rom[i_ma_remove] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_ma_remove * 4, ma_remove);
    rom[i_ma_update] = A_B(ROM_BASE_ADDR + (uint32_t)i_ma_update * 4, ma_update);
    rom[i_ma_shift_done] = A_BGE(ROM_BASE_ADDR + (uint32_t)i_ma_shift_done * 4, ma_shift_done);
    rom[i_ma_shift_loop] = A_B(ROM_BASE_ADDR + (uint32_t)i_ma_shift_loop * 4, ma_shift);
    rom[i_ma_wr1] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_ma_wr1 * 4, ma_fail);
    rom[i_ma_wr2] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_ma_wr2 * 4, ma_fail);
    rom[i_ma_ok] = A_B(ROM_BASE_ADDR + (uint32_t)i_ma_ok * 4, ma_done);

    uint32_t adfs_map_free_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_STMDB(13, 0x4FF0u); pc += 4;
    *c++ = A_SUB_IMM(13, 13, 16); pc += 4;
    *c++ = A_STR(0, 13, 0); pc += 4;
    *c++ = A_STR(1, 13, 4); pc += 4;
    *c++ = A_MOV_IMM(5, 0); pc += 4;
    *c++ = A_MOV_IMM(7, 0x3D); pc += 4;
    *c++ = A_MOV_LSL(7, 7, 8); pc += 4;
    *c++ = A_BL(pc, adfs_read_pc); pc += 4;
    *c++ = A_CMP_IMM(0, 0); pc += 4;
    int i_mf_rd1 = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_MOV_IMM(5, 1); pc += 4;
    *c++ = A_MOV_IMM(7, 0x3E); pc += 4;
    *c++ = A_MOV_LSL(7, 7, 8); pc += 4;
    *c++ = A_BL(pc, adfs_read_pc); pc += 4;
    *c++ = A_CMP_IMM(0, 0); pc += 4;
    int i_mf_rd2 = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_MOV_IMM(4, 0x3D); pc += 4;
    *c++ = A_MOV_LSL(4, 4, 8); pc += 4;
    *c++ = A_MOV_IMM(5, 0x3E); pc += 4;
    *c++ = A_MOV_LSL(5, 5, 8); pc += 4;
    *c++ = A_STR(4, 13, 8); pc += 4;
    *c++ = A_STR(5, 13, 12); pc += 4;
    *c++ = A_LDRB(6, 5, 254); pc += 4;
    *c++ = A_MOV_IMM(8, 0); pc += 4;
    uint32_t mf_scan = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_CMP_R(8, 6); pc += 4;
    int i_mf_scan_end = (int)(c - rom); *c++ = A_BGE(pc, 0); pc += 4;
    *c++ = A_ADD_REG(3, 4, 8); pc += 4;
    *c++ = A_LDRB(0, 3, 0); pc += 4;
    *c++ = A_LDRB(1, 3, 1); pc += 4;
    *c++ = A_MOV_LSL(1, 1, 8); pc += 4;
    *c++ = A_ORR_REG(0, 0, 1); pc += 4;
    *c++ = A_LDRB(1, 3, 2); pc += 4;
    *c++ = A_MOV_LSL(1, 1, 16); pc += 4;
    *c++ = A_ORR_REG(0, 0, 1); pc += 4;
    *c++ = A_LDR(9, 13, 0); pc += 4;
    *c++ = A_CMP_R(0, 9); pc += 4;
    int i_mf_at = (int)(c - rom); *c++ = A_BGE(pc, 0); pc += 4;
    *c++ = A_ADD_IMM(8, 8, 3); pc += 4;
    int i_mf_scan_loop = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t mf_at = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_CMP_R(8, 6); pc += 4;
    int i_mf_tryprev = (int)(c - rom); *c++ = A_BGE(pc, 0); pc += 4;
    *c++ = A_LDR(9, 13, 0); pc += 4;
    *c++ = A_LDR(10, 13, 4); pc += 4;
    *c++ = A_ADD_REG(10, 10, 9); pc += 4;
    *c++ = A_CMP_R(0, 10); pc += 4;
    int i_mf_tryprev2 = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_ADD_REG(3, 4, 8); pc += 4;
    *c++ = A_STRB(9, 3, 0); pc += 4;
    *c++ = A_LSR_IMM(1, 9, 8); pc += 4;
    *c++ = A_STRB(1, 3, 1); pc += 4;
    *c++ = A_LSR_IMM(1, 1, 8); pc += 4;
    *c++ = A_STRB(1, 3, 2); pc += 4;
    *c++ = A_ADD_REG(3, 5, 8); pc += 4;
    *c++ = A_LDRB(0, 3, 0); pc += 4;
    *c++ = A_LDRB(1, 3, 1); pc += 4;
    *c++ = A_MOV_LSL(1, 1, 8); pc += 4;
    *c++ = A_ORR_REG(0, 0, 1); pc += 4;
    *c++ = A_LDRB(1, 3, 2); pc += 4;
    *c++ = A_MOV_LSL(1, 1, 16); pc += 4;
    *c++ = A_ORR_REG(0, 0, 1); pc += 4;
    *c++ = A_LDR(10, 13, 4); pc += 4;
    *c++ = A_ADD_REG(0, 0, 10); pc += 4;
    *c++ = A_STRB(0, 3, 0); pc += 4;
    *c++ = A_LSR_IMM(1, 0, 8); pc += 4;
    *c++ = A_STRB(1, 3, 1); pc += 4;
    *c++ = A_LSR_IMM(1, 1, 8); pc += 4;
    *c++ = A_STRB(1, 3, 2); pc += 4;
    int i_mf_update = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t mf_tryprev = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_CMP_IMM(8, 0); pc += 4;
    int i_mf_insert = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_SUB_IMM(7, 8, 3); pc += 4;
    *c++ = A_ADD_REG(3, 4, 7); pc += 4;
    *c++ = A_LDRB(0, 3, 0); pc += 4;
    *c++ = A_LDRB(1, 3, 1); pc += 4;
    *c++ = A_MOV_LSL(1, 1, 8); pc += 4;
    *c++ = A_ORR_REG(0, 0, 1); pc += 4;
    *c++ = A_LDRB(1, 3, 2); pc += 4;
    *c++ = A_MOV_LSL(1, 1, 16); pc += 4;
    *c++ = A_ORR_REG(0, 0, 1); pc += 4;
    *c++ = A_ADD_REG(3, 5, 7); pc += 4;
    *c++ = A_LDRB(9, 3, 0); pc += 4;
    *c++ = A_LDRB(1, 3, 1); pc += 4;
    *c++ = A_MOV_LSL(1, 1, 8); pc += 4;
    *c++ = A_ORR_REG(9, 9, 1); pc += 4;
    *c++ = A_LDRB(1, 3, 2); pc += 4;
    *c++ = A_MOV_LSL(1, 1, 16); pc += 4;
    *c++ = A_ORR_REG(9, 9, 1); pc += 4;
    *c++ = A_ADD_REG(0, 0, 9); pc += 4;
    *c++ = A_LDR(10, 13, 0); pc += 4;
    *c++ = A_CMP_R(0, 10); pc += 4;
    int i_mf_insert2 = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_LDR(10, 13, 4); pc += 4;
    *c++ = A_ADD_REG(9, 9, 10); pc += 4;
    *c++ = A_ADD_REG(3, 5, 7); pc += 4;
    *c++ = A_STRB(9, 3, 0); pc += 4;
    *c++ = A_LSR_IMM(1, 9, 8); pc += 4;
    *c++ = A_STRB(1, 3, 1); pc += 4;
    *c++ = A_LSR_IMM(1, 1, 8); pc += 4;
    *c++ = A_STRB(1, 3, 2); pc += 4;
    int i_mf_update2 = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t mf_insert_end = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_REG(8, 6); pc += 4;
    uint32_t mf_insert = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_REG(1, 6); pc += 4;
    *c++ = A_SUB_IMM(1, 1, 3); pc += 4;
    uint32_t mf_shift = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_CMP_R(1, 8); pc += 4;
    int i_mf_shift_done = (int)(c - rom); *c++ = A_BLT(pc, 0); pc += 4;
    *c++ = A_ADD_IMM(2, 1, 3); pc += 4;
    *c++ = A_ADD_REG(3, 4, 1); pc += 4;
    *c++ = A_ADD_REG(7, 4, 2); pc += 4;
    *c++ = A_LDRB(0, 3, 0); pc += 4;
    *c++ = A_STRB(0, 7, 0); pc += 4;
    *c++ = A_LDRB(0, 3, 1); pc += 4;
    *c++ = A_STRB(0, 7, 1); pc += 4;
    *c++ = A_LDRB(0, 3, 2); pc += 4;
    *c++ = A_STRB(0, 7, 2); pc += 4;
    *c++ = A_ADD_REG(3, 5, 1); pc += 4;
    *c++ = A_ADD_REG(7, 5, 2); pc += 4;
    *c++ = A_LDRB(0, 3, 0); pc += 4;
    *c++ = A_STRB(0, 7, 0); pc += 4;
    *c++ = A_LDRB(0, 3, 1); pc += 4;
    *c++ = A_STRB(0, 7, 1); pc += 4;
    *c++ = A_LDRB(0, 3, 2); pc += 4;
    *c++ = A_STRB(0, 7, 2); pc += 4;
    *c++ = A_SUB_IMM(1, 1, 3); pc += 4;
    int i_mf_shift_loop = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t mf_shift_done = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_ADD_IMM(6, 6, 3); pc += 4;
    *c++ = A_STRB(6, 5, 254); pc += 4;
    *c++ = A_ADD_REG(3, 4, 8); pc += 4;
    *c++ = A_LDR(9, 13, 0); pc += 4;
    *c++ = A_STRB(9, 3, 0); pc += 4;
    *c++ = A_LSR_IMM(1, 9, 8); pc += 4;
    *c++ = A_STRB(1, 3, 1); pc += 4;
    *c++ = A_LSR_IMM(1, 1, 8); pc += 4;
    *c++ = A_STRB(1, 3, 2); pc += 4;
    *c++ = A_ADD_REG(3, 5, 8); pc += 4;
    *c++ = A_LDR(10, 13, 4); pc += 4;
    *c++ = A_STRB(10, 3, 0); pc += 4;
    *c++ = A_LSR_IMM(1, 10, 8); pc += 4;
    *c++ = A_STRB(1, 3, 1); pc += 4;
    *c++ = A_LSR_IMM(1, 1, 8); pc += 4;
    *c++ = A_STRB(1, 3, 2); pc += 4;
    uint32_t mf_update = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_REG(0, 4); pc += 4;
    *c++ = A_BL(pc, adfs_cks_pc); pc += 4;
    *c++ = A_STRB(0, 4, 255); pc += 4;
    *c++ = A_MOV_REG(0, 5); pc += 4;
    *c++ = A_BL(pc, adfs_cks_pc); pc += 4;
    *c++ = A_STRB(0, 5, 255); pc += 4;
    *c++ = A_STR(4, 13, 8); pc += 4;
    *c++ = A_STR(5, 13, 12); pc += 4;
    *c++ = A_MOV_IMM(5, 0); pc += 4;
    *c++ = A_MOV_REG(7, 4); pc += 4;
    *c++ = A_BL(pc, adfs_write_pc); pc += 4;
    *c++ = A_CMP_IMM(0, 0); pc += 4;
    int i_mf_wr1 = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_LDR(7, 13, 12); pc += 4;
    *c++ = A_MOV_IMM(5, 1); pc += 4;
    *c++ = A_BL(pc, adfs_write_pc); pc += 4;
    *c++ = A_CMP_IMM(0, 0); pc += 4;
    int i_mf_wr2 = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_MOV_IMM(0, 1); pc += 4;
    int i_mf_ok = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t mf_fail = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(0, 0); pc += 4;
    uint32_t mf_done = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_ADD_IMM(13, 13, 16); pc += 4;
    *c++ = A_LDMIA(13, 0x4FF0u); pc += 4;
    *c++ = A_MOV_REG(15, 14); pc += 4;
    rom[i_mf_rd1] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_mf_rd1 * 4, mf_fail);
    rom[i_mf_rd2] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_mf_rd2 * 4, mf_fail);
    rom[i_mf_scan_end] = A_BGE(ROM_BASE_ADDR + (uint32_t)i_mf_scan_end * 4, mf_insert_end);
    rom[i_mf_at] = A_BGE(ROM_BASE_ADDR + (uint32_t)i_mf_at * 4, mf_at);
    rom[i_mf_scan_loop] = A_B(ROM_BASE_ADDR + (uint32_t)i_mf_scan_loop * 4, mf_scan);
    rom[i_mf_tryprev] = A_BGE(ROM_BASE_ADDR + (uint32_t)i_mf_tryprev * 4, mf_tryprev);
    rom[i_mf_tryprev2] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_mf_tryprev2 * 4, mf_insert);
    rom[i_mf_update] = A_B(ROM_BASE_ADDR + (uint32_t)i_mf_update * 4, mf_update);
    rom[i_mf_insert] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_mf_insert * 4, mf_insert);
    rom[i_mf_insert2] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_mf_insert2 * 4, mf_insert);
    rom[i_mf_update2] = A_B(ROM_BASE_ADDR + (uint32_t)i_mf_update2 * 4, mf_update);
    rom[i_mf_shift_done] = A_BLT(ROM_BASE_ADDR + (uint32_t)i_mf_shift_done * 4, mf_shift_done);
    rom[i_mf_shift_loop] = A_B(ROM_BASE_ADDR + (uint32_t)i_mf_shift_loop * 4, mf_shift);
    rom[i_mf_wr1] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_mf_wr1 * 4, mf_fail);
    rom[i_mf_wr2] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_mf_wr2 * 4, mf_fail);
    rom[i_mf_ok] = A_B(ROM_BASE_ADDR + (uint32_t)i_mf_ok * 4, mf_done);

    /* ADFS map find: read-only scan of on-disc old map (sectors 0/1) for
     * the lowest-start contiguous free fragment of at least R0 sectors.
     * Returns R0 = first sector, or 0.  Does not modify the map. */
    uint32_t adfs_map_find_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_STMDB(13, 0x4FF0u); pc += 4;
    *c++ = A_SUB_IMM(13, 13, 16); pc += 4;
    *c++ = A_STR(0, 13, 0); pc += 4;
    *c++ = A_MOV_IMM(5, 0); pc += 4;
    *c++ = A_MOV_IMM(7, 0x3D); pc += 4;
    *c++ = A_MOV_LSL(7, 7, 8); pc += 4;
    *c++ = A_BL(pc, adfs_read_pc); pc += 4;
    *c++ = A_CMP_IMM(0, 0); pc += 4;
    int i_mfind_rd1 = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_MOV_IMM(5, 1); pc += 4;
    *c++ = A_MOV_IMM(7, 0x3E); pc += 4;
    *c++ = A_MOV_LSL(7, 7, 8); pc += 4;
    *c++ = A_BL(pc, adfs_read_pc); pc += 4;
    *c++ = A_CMP_IMM(0, 0); pc += 4;
    int i_mfind_rd2 = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_MOV_IMM(4, 0x3D); pc += 4;
    *c++ = A_MOV_LSL(4, 4, 8); pc += 4;
    *c++ = A_MOV_IMM(5, 0x3E); pc += 4;
    *c++ = A_MOV_LSL(5, 5, 8); pc += 4;
    *c++ = A_LDRB(6, 5, 254); pc += 4;
    *c++ = A_MOV_IMM(8, 0); pc += 4;
    uint32_t mfind_scan = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_CMP_R(8, 6); pc += 4;
    int i_mfind_end = (int)(c - rom); *c++ = A_BGE(pc, 0); pc += 4;
    *c++ = A_ADD_REG(3, 5, 8); pc += 4;
    *c++ = A_LDRB(0, 3, 0); pc += 4;
    *c++ = A_LDRB(1, 3, 1); pc += 4;
    *c++ = A_MOV_LSL(1, 1, 8); pc += 4;
    *c++ = A_ORR_REG(0, 0, 1); pc += 4;
    *c++ = A_LDRB(1, 3, 2); pc += 4;
    *c++ = A_MOV_LSL(1, 1, 16); pc += 4;
    *c++ = A_ORR_REG(0, 0, 1); pc += 4;
    *c++ = A_LDR(9, 13, 0); pc += 4;
    *c++ = A_CMP_R(0, 9); pc += 4;
    int i_mfind_found = (int)(c - rom); *c++ = A_BGE(pc, 0); pc += 4;
    *c++ = A_ADD_IMM(8, 8, 3); pc += 4;
    *c++ = A_B(pc, mfind_scan); pc += 4;
    uint32_t mfind_found = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_ADD_REG(3, 4, 8); pc += 4;
    *c++ = A_LDRB(0, 3, 0); pc += 4;
    *c++ = A_LDRB(1, 3, 1); pc += 4;
    *c++ = A_MOV_LSL(1, 1, 8); pc += 4;
    *c++ = A_ORR_REG(0, 0, 1); pc += 4;
    *c++ = A_LDRB(1, 3, 2); pc += 4;
    *c++ = A_MOV_LSL(1, 1, 16); pc += 4;
    *c++ = A_ORR_REG(0, 0, 1); pc += 4;
    int i_mfind_done = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t mfind_fail = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(0, 0); pc += 4;
    uint32_t mfind_done = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_ADD_IMM(13, 13, 16); pc += 4;
    *c++ = A_LDMIA(13, 0x4FF0u); pc += 4;
    *c++ = A_MOV_REG(15, 14); pc += 4;
    rom[i_mfind_rd1] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_mfind_rd1 * 4, mfind_fail);
    rom[i_mfind_rd2] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_mfind_rd2 * 4, mfind_fail);
    rom[i_mfind_end] = A_BGE(ROM_BASE_ADDR + (uint32_t)i_mfind_end * 4, mfind_fail);
    rom[i_mfind_found] = A_BGE(ROM_BASE_ADDR + (uint32_t)i_mfind_found * 4, mfind_found);
    rom[i_mfind_done] = A_B(ROM_BASE_ADDR + (uint32_t)i_mfind_done * 4, mfind_done);

    /* ADFS whole-disc old-map compaction (public *Compact semantics:
     * collect free space by moving files).  Scope: relocate root-level
     * regular files downward into lower free space; fixed sectors 0/1
     * (map), 2-6 (root directory) and subdirectories are not moved.
     * Free totals preserved; fragments stay sorted + merged.
     * Returns R0 = number of files moved. */
    adfs_map_compact_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_STMDB(13, 0x4FF0u); pc += 4;
    *c++ = A_SUB_IMM(13, 13, 32); pc += 4;
    *c++ = A_MOV_IMM(9, 0); pc += 4;
    *c++ = A_STR(9, 13, 24); pc += 4;      /* moved count */
    *c++ = A_MOV_IMM(3, 0xBE0); pc += 4;   /* scratch moved at 0xBE8 */
    *c++ = A_STR(9, 3, 8); pc += 4;
    uint32_t compact_restart = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(5, 2); pc += 4;
    *c++ = A_MOV_IMM(7, 0x38); pc += 4;
    *c++ = A_MOV_LSL(7, 7, 8); pc += 4;
    *c++ = A_BL(pc, adfs_read_dir_pc); pc += 4;
    *c++ = A_CMP_IMM(0, 0); pc += 4;
    int i_cmp_rd = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_MOV_IMM(4, 0x38); pc += 4;
    *c++ = A_MOV_LSL(4, 4, 8); pc += 4;
    *c++ = A_ADD_IMM(4, 4, 5); pc += 4;
    *c++ = A_MOV_IMM(11, 47); pc += 4;
    uint32_t compact_scan = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_CMP_IMM(11, 0); pc += 4;
    int i_cmp_done = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_LDRB(0, 4, 0); pc += 4;
    *c++ = A_AND_IMM(0, 0, 0x7F); pc += 4;
    *c++ = A_CMP_IMM(0, 0); pc += 4;
    int i_cmp_next0 = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    /* length 32-bit */
    *c++ = A_LDRB(0, 4, 18); pc += 4;
    *c++ = A_LDRB(1, 4, 19); pc += 4;
    *c++ = A_MOV_LSL(1, 1, 8); pc += 4;
    *c++ = A_ORR_REG(0, 0, 1); pc += 4;
    *c++ = A_LDRB(1, 4, 20); pc += 4;
    *c++ = A_MOV_LSL(1, 1, 16); pc += 4;
    *c++ = A_ORR_REG(0, 0, 1); pc += 4;
    *c++ = A_LDRB(1, 4, 21); pc += 4;
    *c++ = A_MOV_LSL(1, 1, 24); pc += 4;
    *c++ = A_ORR_REG(0, 0, 1); pc += 4;
    *c++ = A_CMP_IMM(0, 0); pc += 4;
    int i_cmp_next1 = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_ADD_IMM(0, 0, 255); pc += 4;
    *c++ = A_LSR_IMM(10, 0, 8); pc += 4;   /* Ls sectors */
    *c++ = A_STR(10, 13, 12); pc += 4;
    /* source start sector S */
    *c++ = A_LDRB(0, 4, 22); pc += 4;
    *c++ = A_LDRB(1, 4, 23); pc += 4;
    *c++ = A_MOV_LSL(1, 1, 8); pc += 4;
    *c++ = A_ORR_REG(0, 0, 1); pc += 4;
    *c++ = A_LDRB(1, 4, 24); pc += 4;
    *c++ = A_MOV_LSL(1, 1, 16); pc += 4;
    *c++ = A_ORR_REG(0, 0, 1); pc += 4;
    *c++ = A_STR(0, 13, 8); pc += 4;       /* save S */
    /* directory check: read first sector into 0x4800, look for Hugo */
    *c++ = A_MOV_REG(5, 0); pc += 4;
    *c++ = A_MOV_IMM(7, 0x48); pc += 4;
    *c++ = A_MOV_LSL(7, 7, 8); pc += 4;
    *c++ = A_STR(4, 13, 0); pc += 4;
    *c++ = A_BL(pc, adfs_read_pc); pc += 4;
    *c++ = A_LDR(4, 13, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 0); pc += 4;
    int i_cmp_next2 = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_MOV_IMM(1, 0x48); pc += 4;
    *c++ = A_MOV_LSL(1, 1, 8); pc += 4;
    *c++ = A_LDRB(0, 1, 1); pc += 4;
    *c++ = A_CMP_IMM(0, 0x48); pc += 4;
    int i_cmp_next3 = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;  /* not H -> regular */
    *c++ = A_LDRB(0, 1, 2); pc += 4;
    *c++ = A_CMP_IMM(0, 0x75); pc += 4;
    int i_cmp_next4 = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_LDRB(0, 1, 3); pc += 4;
    *c++ = A_CMP_IMM(0, 0x67); pc += 4;
    int i_cmp_next5 = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_LDRB(0, 1, 4); pc += 4;
    *c++ = A_CMP_IMM(0, 0x6F); pc += 4;
    int i_cmp_next6 = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    int i_cmp_isdir = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;    /* directory: skip */
    uint32_t compact_regular = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_LDR(0, 13, 12); pc += 4;      /* Ls */
    *c++ = A_STR(4, 13, 0); pc += 4;
    *c++ = A_BL(pc, adfs_map_find_pc); pc += 4;
    *c++ = A_LDR(4, 13, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 0); pc += 4;
    int i_cmp_next7 = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_MOV_REG(10, 0); pc += 4;      /* T */
    *c++ = A_LDR(9, 13, 8); pc += 4;       /* S */
    *c++ = A_CMP_R(10, 9); pc += 4;
    int i_cmp_next8 = (int)(c - rom); *c++ = A_BGE(pc, 0); pc += 4;  /* no downward move */
    *c++ = A_STR(10, 13, 16); pc += 4;     /* save T */
    *c++ = A_STR(4, 13, 0); pc += 4;
    /* copy Ls sectors S->T (disjoint, forward safe) */
    *c++ = A_MOV_IMM(8, 0); pc += 4;
    uint32_t compact_copy = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_LDR(9, 13, 12); pc += 4;
    *c++ = A_CMP_R(8, 9); pc += 4;
    int i_cmp_copied = (int)(c - rom); *c++ = A_BGE(pc, 0); pc += 4;
    *c++ = A_LDR(5, 13, 8); pc += 4;
    *c++ = A_ADD_REG(5, 5, 8); pc += 4;
    *c++ = A_MOV_IMM(7, 0x48); pc += 4;
    *c++ = A_MOV_LSL(7, 7, 8); pc += 4;
    *c++ = A_BL(pc, adfs_read_pc); pc += 4;
    *c++ = A_CMP_IMM(0, 0); pc += 4;
    int i_cmp_cfail = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_LDR(5, 13, 16); pc += 4;
    *c++ = A_ADD_REG(5, 5, 8); pc += 4;
    *c++ = A_MOV_IMM(7, 0x48); pc += 4;
    *c++ = A_MOV_LSL(7, 7, 8); pc += 4;
    *c++ = A_BL(pc, adfs_write_pc); pc += 4;
    *c++ = A_CMP_IMM(0, 0); pc += 4;
    int i_cmp_cfail2 = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_ADD_IMM(8, 8, 1); pc += 4;
    *c++ = A_B(pc, compact_copy); pc += 4;
    uint32_t compact_copied = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_LDR(4, 13, 0); pc += 4;
    /* alloc dest (removes T..T+Ls) */
    *c++ = A_LDR(0, 13, 12); pc += 4;
    *c++ = A_STR(4, 13, 0); pc += 4;
    *c++ = A_BL(pc, adfs_map_alloc_pc); pc += 4;
    *c++ = A_LDR(4, 13, 0); pc += 4;
    /* free source */
    *c++ = A_LDR(0, 13, 8); pc += 4;
    *c++ = A_LDR(1, 13, 12); pc += 4;
    *c++ = A_STR(4, 13, 0); pc += 4;
    *c++ = A_BL(pc, adfs_map_free_pc); pc += 4;
    *c++ = A_LDR(4, 13, 0); pc += 4;
    /* rewrite entry start sector bytes 22-24 */
    *c++ = A_LDR(9, 13, 16); pc += 4;
    *c++ = A_STRB(9, 4, 22); pc += 4;
    *c++ = A_LSR_IMM(0, 9, 8); pc += 4;
    *c++ = A_STRB(0, 4, 23); pc += 4;
    *c++ = A_LSR_IMM(0, 0, 8); pc += 4;
    *c++ = A_STRB(0, 4, 24); pc += 4;
    *c++ = A_MOV_IMM(1, 0x38); pc += 4;
    *c++ = A_MOV_LSL(1, 1, 8); pc += 4;
    *c++ = A_MOV_IMM(0, 0); pc += 4;
    *c++ = A_STRB(0, 1, 1279); pc += 4;
    *c++ = A_MOV_IMM(5, 2); pc += 4;
    *c++ = A_MOV_IMM(7, 0x38); pc += 4;
    *c++ = A_MOV_LSL(7, 7, 8); pc += 4;
    *c++ = A_STR(4, 13, 0); pc += 4;
    int i_cmp_wdir = (int)(c - rom); *c++ = A_BL(pc, 0); pc += 4;   /* patched to adfs_write_dir_pc */
    *c++ = A_LDR(4, 13, 0); pc += 4;
    /* bump moved, restart */
    *c++ = A_LDR(9, 13, 24); pc += 4;
    *c++ = A_ADD_IMM(9, 9, 1); pc += 4;
    *c++ = A_STR(9, 13, 24); pc += 4;
    *c++ = A_MOV_IMM(3, 0xBE0); pc += 4;
    *c++ = A_STR(9, 3, 8); pc += 4;        /* 0xBE8 moved */
    *c++ = A_B(pc, compact_restart); pc += 4;
    uint32_t compact_next = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_ADD_IMM(4, 4, 26); pc += 4;
    *c++ = A_SUB_IMM(11, 11, 1); pc += 4;
    *c++ = A_B(pc, compact_scan); pc += 4;
    uint32_t compact_done = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_LDR(0, 13, 24); pc += 4;
    *c++ = A_ADD_IMM(13, 13, 32); pc += 4;
    *c++ = A_LDMIA(13, 0x4FF0u); pc += 4;
    *c++ = A_MOV_REG(15, 14); pc += 4;
    uint32_t compact_fail = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(0, 0); pc += 4;
    *c++ = A_ADD_IMM(13, 13, 32); pc += 4;
    *c++ = A_LDMIA(13, 0x4FF0u); pc += 4;
    *c++ = A_MOV_REG(15, 14); pc += 4;
    rom[i_cmp_rd] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_cmp_rd * 4, compact_fail);
    rom[i_cmp_done] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_cmp_done * 4, compact_done);
    rom[i_cmp_next0] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_cmp_next0 * 4, compact_next);
    rom[i_cmp_next1] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_cmp_next1 * 4, compact_next);
    rom[i_cmp_next2] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_cmp_next2 * 4, compact_next);
    rom[i_cmp_next3] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_cmp_next3 * 4, compact_regular);
    rom[i_cmp_next4] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_cmp_next4 * 4, compact_regular);
    rom[i_cmp_next5] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_cmp_next5 * 4, compact_regular);
    rom[i_cmp_next6] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_cmp_next6 * 4, compact_regular);
    rom[i_cmp_isdir] = A_B(ROM_BASE_ADDR + (uint32_t)i_cmp_isdir * 4, compact_next);
    rom[i_cmp_next7] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_cmp_next7 * 4, compact_next);
    rom[i_cmp_next8] = A_BGE(ROM_BASE_ADDR + (uint32_t)i_cmp_next8 * 4, compact_next);
    rom[i_cmp_copied] = A_BGE(ROM_BASE_ADDR + (uint32_t)i_cmp_copied * 4, compact_copied);
    rom[i_cmp_cfail] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_cmp_cfail * 4, compact_fail);
    rom[i_cmp_cfail2] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_cmp_cfail2 * 4, compact_fail);

    adfs_write_dir_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_STMDB(13, 0x48A0u); pc += 4;
    *c++ = A_MOV_IMM(11, 5); pc += 4;
    uint32_t wd_loop = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_BL(pc, adfs_write_pc); pc += 4;
    *c++ = A_CMP_IMM(0, 0); pc += 4;
    int i_wd_fail = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_ADD_IMM(5, 5, 1); pc += 4;
    *c++ = A_SUBS_IMM(11, 11, 1); pc += 4;
    int i_wd_loop = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    /* Write-through: if the canonical 0x3800 buffer was written (R7 is now
     * 0x3D00), it still matches the disc, so refresh the cache entry. */
    *c++ = A_MOV_IMM(4, 0x3D); pc += 4;
    *c++ = A_MOV_LSL(4, 4, 8); pc += 4;
    *c++ = A_CMP_R(7, 4); pc += 4;
    int i_wd_nocache = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_MOV_IMM(4, 0x9F); pc += 4;
    *c++ = A_MOV_LSL(4, 4, 8); pc += 4;
    *c++ = A_ADD_IMM(4, 4, 0xF8); pc += 4;
    *c++ = A_MOV_IMM(0, 1); pc += 4;
    *c++ = A_STR(0, 4, 0); pc += 4;      /* valid */
    *c++ = A_SUB_IMM(0, 5, 5); pc += 4;  /* first sector */
    *c++ = A_STR(0, 4, 4); pc += 4;
    uint32_t wd_nocache = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(0, 1); pc += 4;
    int i_wd_ok = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t wd_fail = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    /* A failed write leaves the buffer and disc divergent: drop the entry. */
    *c++ = A_MOV_IMM(4, 0x9F); pc += 4;
    *c++ = A_MOV_LSL(4, 4, 8); pc += 4;
    *c++ = A_ADD_IMM(4, 4, 0xF8); pc += 4;
    *c++ = A_MOV_IMM(0, 0); pc += 4;
    *c++ = A_STR(0, 4, 0); pc += 4;
    *c++ = A_MOV_IMM(0, 0); pc += 4;
    uint32_t wd_done = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_LDMIA(13, 0x48A0u); pc += 4;
    *c++ = A_MOV_REG(15, 14); pc += 4;
    rom[i_wd_fail] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_wd_fail * 4, wd_fail);
    rom[i_wd_loop] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_wd_loop * 4, wd_loop);
    rom[i_wd_nocache] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_wd_nocache * 4, wd_nocache);
    rom[i_wd_ok] = A_B(ROM_BASE_ADDR + (uint32_t)i_wd_ok * 4, wd_done);

    rom[i_cmp_wdir] = A_BL(ROM_BASE_ADDR + (uint32_t)i_cmp_wdir * 4, adfs_write_dir_pc);

    uint32_t adfs_dir_add_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_STMDB(13, 0x4FF0u); pc += 4;
    *c++ = A_SUB_IMM(13, 13, 28); pc += 4;
    *c++ = A_STR(4, 13, 0); pc += 4;
    *c++ = A_STR(2, 13, 4); pc += 4;
    *c++ = A_STR(3, 13, 8); pc += 4;
    *c++ = A_STR(5, 13, 12); pc += 4;
    *c++ = A_STR(6, 13, 16); pc += 4;
    *c++ = A_STR(7, 13, 24); pc += 4;
    *c++ = A_MOV_IMM(5, 2); pc += 4;
    *c++ = A_MOV_IMM(7, 0x38); pc += 4;
    *c++ = A_MOV_LSL(7, 7, 8); pc += 4;
    *c++ = A_BL(pc, adfs_read_dir_pc); pc += 4;
    *c++ = A_CMP_IMM(0, 0); pc += 4;
    int i_da_rd = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_MOV_IMM(1, 0x38); pc += 4;
    *c++ = A_MOV_LSL(1, 1, 8); pc += 4;
    *c++ = A_ADD_IMM(1, 1, 5); pc += 4;
    *c++ = A_MOV_IMM(2, 47); pc += 4;
    uint32_t da_scan = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_LDRB(0, 1, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 0); pc += 4;
    int i_da_found = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_ADD_IMM(1, 1, 26); pc += 4;
    *c++ = A_SUBS_IMM(2, 2, 1); pc += 4;
    int i_da_scan_loop = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    int i_da_full = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t da_found = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_STR(1, 13, 20); pc += 4;
    *c++ = A_MOV_IMM(0, 0); pc += 4;
    *c++ = A_MOV_IMM(2, 26); pc += 4;
    *c++ = A_MOV_REG(3, 1); pc += 4;
    uint32_t da_zero = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_STRB(0, 3, 0); pc += 4;
    *c++ = A_ADD_IMM(3, 3, 1); pc += 4;
    *c++ = A_SUBS_IMM(2, 2, 1); pc += 4;
    int i_da_zero_loop = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_LDR(4, 13, 0); pc += 4;
    *c++ = A_LDR(0, 4, 0); pc += 4;
    *c++ = A_LDR(5, 13, 20); pc += 4;
    *c++ = A_MOV_IMM(3, 0); pc += 4;
    uint32_t da_copy = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_LDRB(0, 4, 0); pc += 4;
    *c++ = A_ADD_IMM(4, 4, 1); pc += 4;
    *c++ = A_CMP_IMM(0, 0); pc += 4;
    int i_da_copy_done = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(3, 10); pc += 4;
    int i_da_copy_done2 = (int)(c - rom); *c++ = A_BGE(pc, 0); pc += 4;
    *c++ = A_STRB(0, 5, 0); pc += 4;
    *c++ = A_ADD_IMM(5, 5, 1); pc += 4;
    *c++ = A_ADD_IMM(3, 3, 1); pc += 4;
    int i_da_copy_loop = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t da_copy_done = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_CMP_IMM(3, 10); pc += 4;
    int i_da_noterm = (int)(c - rom); *c++ = A_BGE(pc, 0); pc += 4;
    *c++ = A_MOV_IMM(0, 0x0D); pc += 4;
    *c++ = A_STRB(0, 5, 0); pc += 4;
    uint32_t da_noterm = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_LDR(5, 13, 20); pc += 4;
    *c++ = A_LDRB(0, 5, 0); pc += 4;
    *c++ = A_ORR_IMM(0, 0, 0x80); pc += 4;
    *c++ = A_STRB(0, 5, 0); pc += 4;
    *c++ = A_LDRB(0, 5, 1); pc += 4;
    *c++ = A_ORR_IMM(0, 0, 0x80); pc += 4;
    *c++ = A_STRB(0, 5, 1); pc += 4;
    *c++ = A_LDR(7, 13, 24); pc += 4;
    *c++ = A_CMP_IMM(7, 0); pc += 4;
    int i_da_nodflag = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_LDRB(0, 5, 3); pc += 4;
    *c++ = A_ORR_IMM(0, 0, 0x80); pc += 4;
    *c++ = A_STRB(0, 5, 3); pc += 4;
    uint32_t da_nodflag_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    rom[i_da_nodflag] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_da_nodflag * 4, da_nodflag_pc);
    *c++ = A_LDR(0, 13, 4); pc += 4;
    *c++ = A_STRB(0, 5, 10); pc += 4;
    *c++ = A_LSR_IMM(1, 0, 8); pc += 4;
    *c++ = A_STRB(1, 5, 11); pc += 4;
    *c++ = A_LSR_IMM(1, 1, 8); pc += 4;
    *c++ = A_STRB(1, 5, 12); pc += 4;
    *c++ = A_LSR_IMM(1, 1, 8); pc += 4;
    *c++ = A_STRB(1, 5, 13); pc += 4;
    *c++ = A_LDR(0, 13, 8); pc += 4;
    *c++ = A_STRB(0, 5, 14); pc += 4;
    *c++ = A_LSR_IMM(1, 0, 8); pc += 4;
    *c++ = A_STRB(1, 5, 15); pc += 4;
    *c++ = A_LSR_IMM(1, 1, 8); pc += 4;
    *c++ = A_STRB(1, 5, 16); pc += 4;
    *c++ = A_LSR_IMM(1, 1, 8); pc += 4;
    *c++ = A_STRB(1, 5, 17); pc += 4;
    *c++ = A_LDR(0, 13, 12); pc += 4;
    *c++ = A_STRB(0, 5, 18); pc += 4;
    *c++ = A_LSR_IMM(1, 0, 8); pc += 4;
    *c++ = A_STRB(1, 5, 19); pc += 4;
    *c++ = A_LSR_IMM(1, 1, 8); pc += 4;
    *c++ = A_STRB(1, 5, 20); pc += 4;
    *c++ = A_LSR_IMM(1, 1, 8); pc += 4;
    *c++ = A_STRB(1, 5, 21); pc += 4;
    *c++ = A_LDR(0, 13, 16); pc += 4;
    *c++ = A_STRB(0, 5, 22); pc += 4;
    *c++ = A_LSR_IMM(1, 0, 8); pc += 4;
    *c++ = A_STRB(1, 5, 23); pc += 4;
    *c++ = A_LSR_IMM(1, 1, 8); pc += 4;
    *c++ = A_STRB(1, 5, 24); pc += 4;
    *c++ = A_MOV_IMM(0, 0); pc += 4;
    *c++ = A_STRB(0, 5, 25); pc += 4;
    *c++ = A_LDR(0, 5, 0); pc += 4;
    *c++ = A_MOV_IMM(1, 0x38); pc += 4;
    *c++ = A_MOV_LSL(1, 1, 8); pc += 4;
    *c++ = A_STRB(0, 1, 1279); pc += 4;
    *c++ = A_MOV_IMM(5, 2); pc += 4;
    *c++ = A_MOV_IMM(7, 0x38); pc += 4;
    *c++ = A_MOV_LSL(7, 7, 8); pc += 4;
    *c++ = A_BL(pc, adfs_write_dir_pc); pc += 4;
    *c++ = A_CMP_IMM(0, 0); pc += 4;
    int i_da_wr = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_MOV_IMM(0, 1); pc += 4;
    int i_da_ok = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t da_fail = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(0, 0); pc += 4;
    uint32_t da_done = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_ADD_IMM(13, 13, 28); pc += 4;
    *c++ = A_LDMIA(13, 0x4FF0u); pc += 4;
    *c++ = A_MOV_REG(15, 14); pc += 4;
    rom[i_da_rd] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_da_rd * 4, da_fail);
    rom[i_da_found] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_da_found * 4, da_found);
    rom[i_da_scan_loop] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_da_scan_loop * 4, da_scan);
    rom[i_da_full] = A_B(ROM_BASE_ADDR + (uint32_t)i_da_full * 4, da_fail);
    rom[i_da_zero_loop] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_da_zero_loop * 4, da_zero);
    rom[i_da_copy_done] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_da_copy_done * 4, da_copy_done);
    rom[i_da_copy_done2] = A_BGE(ROM_BASE_ADDR + (uint32_t)i_da_copy_done2 * 4, da_copy_done);
    rom[i_da_copy_loop] = A_B(ROM_BASE_ADDR + (uint32_t)i_da_copy_loop * 4, da_copy);
    rom[i_da_noterm] = A_BGE(ROM_BASE_ADDR + (uint32_t)i_da_noterm * 4, da_noterm);
    rom[i_da_wr] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_da_wr * 4, da_fail);
    rom[i_da_ok] = A_B(ROM_BASE_ADDR + (uint32_t)i_da_ok * 4, da_done);


    /* ADFS Find (FS 3): recursive old-ADFS path traversal.
     *
     * Old-map directories occupy five contiguous sectors (1280 bytes):
     *   bytes 5..1226 : up to 47 26-byte entries
     *   byte 1228     : directory name (10 bytes)
     *   bytes 1238..40: parent directory start sector (24-bit)
     *   bytes 1275..78: "Hugo" directory identifier
     * Components are separated by '.', '$' selects the root, '^' selects the
     * parent directory.  A name is matched case-insensitively with the
     * per-entry top bits masked. */
    adfs_resolve_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_STMDB(13, 0x4810u);     pc += 4;   /* save r4, r11, lr */
    *c++ = A_MOV_REG(4, 1);          pc += 4;   /* r4 = path */
    *c++ = A_MOV_IMM(5, 2);          pc += 4;   /* r5 = root directory */

    uint32_t af_component = pc;
    *c++ = A_LDRB(0, 4, 0);          pc += 4;
    *c++ = A_CMP_IMM(0, 0);          pc += 4;
    int i_af_empty = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 0x24);       pc += 4;   /* '$' */
    int i_af_dollar = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 0x5E);       pc += 4;   /* '^' */
    int i_af_caret = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 0x40);       pc += 4;   /* '@' (CSD, root) */
    int i_af_at = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 0x25);       pc += 4;   /* '%' (library, root) */
    int i_af_pct = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;

    uint32_t af_scan = pc;
    *c++ = A_MOV_IMM(7, 0x38);       pc += 4;
    *c++ = A_MOV_LSL(7, 7, 8);       pc += 4;   /* r7 = 0x3800 */
    *c++ = A_BL(pc, adfs_read_dir_pc); pc += 4;
    *c++ = A_CMP_IMM(0, 0);          pc += 4;
    int i_af_rd_fail = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_MOV_IMM(2, 0x38);       pc += 4;
    *c++ = A_MOV_LSL(2, 2, 8);       pc += 4;   /* r2 = 0x3800 */
    *c++ = A_LDRB(0, 2, 1275);       pc += 4;   /* "Hugo" */
    *c++ = A_CMP_IMM(0, 0x48);       pc += 4;
    int i_af_dh = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_LDRB(0, 2, 1276);       pc += 4;
    *c++ = A_CMP_IMM(0, 0x75);       pc += 4;
    int i_af_du = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_LDRB(0, 2, 1277);       pc += 4;
    *c++ = A_CMP_IMM(0, 0x67);       pc += 4;
    int i_af_dg = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_LDRB(0, 2, 1278);       pc += 4;
    *c++ = A_CMP_IMM(0, 0x6F);       pc += 4;
    int i_af_do = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;

    *c++ = A_ADD_IMM(8, 2, 5);       pc += 4;   /* first entry */
    *c++ = A_MOV_IMM(9, 47);         pc += 4;   /* entry limit */
    uint32_t af_entry = pc;
    *c++ = A_LDRB(0, 8, 0);          pc += 4;
    *c++ = A_AND_IMM(0, 0, 0x7F);    pc += 4;
    *c++ = A_CMP_IMM(0, 0);          pc += 4;
    int i_af_end = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_MOV_REG(10, 4);         pc += 4;   /* component scan pointer */
    *c++ = A_MOV_REG(11, 8);         pc += 4;   /* entry name pointer */
    uint32_t af_cmp = pc;
    *c++ = A_LDRB_POST(0, 10, 1);    pc += 4;
    *c++ = A_LDRB_POST(1, 11, 1);    pc += 4;
    *c++ = A_AND_IMM(1, 1, 0x7F);    pc += 4;
    *c++ = A_CMP_IMM(0, 0x2A);       pc += 4;   /* '*' */
    int i_af_star = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(1, 0x0D);       pc += 4;
    int i_af_ee1 = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(1, 0);          pc += 4;
    int i_af_ee2 = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 0x23);       pc += 4;   /* '#' */
    int i_af_hash = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 0);          pc += 4;
    int i_af_ce1 = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 0x2E);       pc += 4;   /* '.' */
    int i_af_ce2 = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_ORR_IMM(0, 0, 0x20);    pc += 4;
    *c++ = A_ORR_IMM(1, 1, 0x20);    pc += 4;
    *c++ = A_CMP_R(0, 1);            pc += 4;
    int i_af_ne = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_B(pc, af_cmp);          pc += 4;
    uint32_t af_ee_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_CMP_IMM(0, 0);          pc += 4;
    int i_af_ok1 = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 0x2E);       pc += 4;
    int i_af_ok2 = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    int i_af_next0 = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t af_next = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_ADD_IMM(8, 8, 26);      pc += 4;
    *c++ = A_SUBS_IMM(9, 9, 1);      pc += 4;
    *c++ = A_BNE(pc, af_entry);      pc += 4;
    int i_af_none = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;

    /* '*' matches the rest of the entry name within this component. */
    uint32_t af_star_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_CMP_IMM(1, 0x0D);       pc += 4;
    int i_af_star_p1 = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(1, 0);          pc += 4;
    int i_af_star_p2 = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    uint32_t af_star_entry = pc;
    *c++ = A_LDRB_POST(1, 11, 1);    pc += 4;
    *c++ = A_AND_IMM(1, 1, 0x7F);    pc += 4;
    *c++ = A_CMP_IMM(1, 0x0D);       pc += 4;
    int i_af_star_e1 = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(1, 0);          pc += 4;
    int i_af_star_e2 = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_B(pc, af_star_entry);   pc += 4;
    uint32_t af_star_path_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    uint32_t af_star_ploop = pc;
    *c++ = A_LDRB_POST(0, 10, 1);    pc += 4;
    *c++ = A_CMP_IMM(0, 0);          pc += 4;
    int i_af_star_d1 = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 0x2E);       pc += 4;
    int i_af_star_d2 = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_B(pc, af_star_ploop);   pc += 4;
    uint32_t af_star_done_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_B(pc, af_ee_pc);        pc += 4;
    rom[i_af_star_p1] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_af_star_p1 * 4, af_star_path_pc);
    rom[i_af_star_p2] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_af_star_p2 * 4, af_star_path_pc);
    rom[i_af_star_e1] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_af_star_e1 * 4, af_star_path_pc);
    rom[i_af_star_e2] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_af_star_e2 * 4, af_star_path_pc);
    rom[i_af_star_d1] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_af_star_d1 * 4, af_star_done_pc);
    rom[i_af_star_d2] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_af_star_d2 * 4, af_star_done_pc);

    uint32_t af_match_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_CMP_IMM(0, 0);          pc += 4;   /* NUL ends the path */
    int i_af_last = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_LDRB(6, 8, 22);         pc += 4;   /* object sector */
    *c++ = A_LDRB(0, 8, 23);         pc += 4;
    *c++ = A_MOV_LSL(0, 0, 8);       pc += 4;
    *c++ = A_ORR_REG(6, 6, 0);       pc += 4;
    *c++ = A_LDRB(0, 8, 24);         pc += 4;
    *c++ = A_MOV_LSL(0, 0, 16);      pc += 4;
    *c++ = A_ORR_REG(6, 6, 0);       pc += 4;
    *c++ = A_MOV_REG(5, 6);          pc += 4;
    *c++ = A_MOV_REG(4, 10);         pc += 4;   /* past the '.' */
    *c++ = A_B(pc, af_component);    pc += 4;

    uint32_t af_open_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_LDRB(6, 8, 18);         pc += 4;   /* object length */
    *c++ = A_LDRB(0, 8, 19);         pc += 4;
    *c++ = A_MOV_LSL(0, 0, 8);       pc += 4;
    *c++ = A_ORR_REG(6, 6, 0);       pc += 4;
    *c++ = A_LDRB(0, 8, 20);         pc += 4;
    *c++ = A_MOV_LSL(0, 0, 16);      pc += 4;
    *c++ = A_ORR_REG(6, 6, 0);       pc += 4;
    *c++ = A_LDRB(0, 8, 21);         pc += 4;
    *c++ = A_MOV_LSL(0, 0, 24);      pc += 4;
    *c++ = A_ORR_REG(6, 6, 0);       pc += 4;
    *c++ = A_LDRB(5, 8, 22);         pc += 4;   /* object sector */
    *c++ = A_LDRB(0, 8, 23);         pc += 4;
    *c++ = A_MOV_LSL(0, 0, 8);       pc += 4;
    *c++ = A_ORR_REG(5, 5, 0);       pc += 4;
    *c++ = A_LDRB(0, 8, 24);         pc += 4;
    *c++ = A_MOV_LSL(0, 0, 16);      pc += 4;
    *c++ = A_ORR_REG(5, 5, 0);       pc += 4;
    *c++ = A_MOV_IMM(0, 1);          pc += 4;   /* success */
    *c++ = A_LDMIA(13, 0x4810u);     pc += 4;
    *c++ = A_MOV_REG(15, 14);        pc += 4;
    uint32_t af_resolve_fail_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(0, 0);          pc += 4;
    *c++ = A_LDMIA(13, 0x4810u);     pc += 4;
    *c++ = A_MOV_REG(15, 14);        pc += 4;
    uint32_t af_root_ok_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(0, 1);          pc += 4;
    *c++ = A_LDMIA(13, 0x4810u);     pc += 4;
    *c++ = A_MOV_REG(15, 14);        pc += 4;

    /* ADFS Find: resolve the path, then open the resolved object. */
    uint32_t adfs_find_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_CMP_IMM(0, 0);          pc += 4;
    *c++ = A_BEQ(pc, find_pc);       pc += 4;   /* close */
    *c++ = A_BL(pc, adfs_resolve_pc); pc += 4;
    *c++ = A_CMP_IMM(0, 0);          pc += 4;
    int i_af_res_fail = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_MOV_IMM(2, 0x580);      pc += 4;
    *c++ = A_STR(6, 2, 0);           pc += 4;
    *c++ = A_MOV_IMM(7, 0x37);       pc += 4;
    *c++ = A_MOV_LSL(7, 7, 8);       pc += 4;
    *c++ = A_BL(pc, adfs_read_pc);   pc += 4;
    *c++ = A_CMP_IMM(0, 0);          pc += 4;
    int i_af_read_fail = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    int i_af_to_alloc = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;

    /* '@' (CSD): directory sector from CSD scratch (0x1F90), default
     * root sector 2.  CSD name handling is minimal. */
    uint32_t af_csd_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(5, 0x1F); pc += 4;
    *c++ = A_MOV_LSL(5, 5, 8); pc += 4;
    *c++ = A_ADD_IMM(5, 5, 0x90); pc += 4;   /* 0x1F90 CSDSEC */
    *c++ = A_LDR(5, 5, 0); pc += 4;
    *c++ = A_CMP_IMM(5, 0); pc += 4;
    int i_af_csdroot = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    int i_af_csdgo = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t af_csd_root = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(5, 2); pc += 4;
    uint32_t af_csd_go = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_ADD_IMM(4, 4, 1); pc += 4;      /* skip '@' */
    *c++ = A_LDRB(0, 4, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 0); pc += 4;
    int i_af_csdend = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 0x2E); pc += 4;
    int i_af_csddot = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    int i_af_csdgo2 = (int)(c - rom); *c++ = A_B(pc, af_csd_go); pc += 4;
    uint32_t af_csd_next = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_ADD_IMM(4, 4, 1); pc += 4;
    *c++ = A_B(pc, af_component); pc += 4;
    uint32_t af_dollar_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_LDRB(1, 4, 1);          pc += 4;
    *c++ = A_CMP_IMM(1, 0);          pc += 4;
    int i_af_d1 = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(1, 0x2E);       pc += 4;
    int i_af_d2 = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    int i_af_dnot = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t af_dollar_ok_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(5, 2);          pc += 4;
    *c++ = A_ADD_IMM(4, 4, 1);       pc += 4;
    *c++ = A_LDRB(0, 4, 0);          pc += 4;
    *c++ = A_CMP_IMM(0, 0);          pc += 4;
    int i_af_dend = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_ADD_IMM(4, 4, 1);       pc += 4;
    *c++ = A_B(pc, af_component);    pc += 4;

    /* '%' (library): directory sector from LIBSEC scratch (0x1FB0),
     * default root sector 2. */
    uint32_t af_lib_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(5, 0x1F); pc += 4;
    *c++ = A_MOV_LSL(5, 5, 8); pc += 4;
    *c++ = A_ADD_IMM(5, 5, 0xB0); pc += 4;   /* 0x1FB0 LIBSEC */
    *c++ = A_LDR(5, 5, 0); pc += 4;          /* library sector */
    *c++ = A_CMP_IMM(5, 0); pc += 4;
    int i_af_libroot = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    int i_af_libgo = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t af_lib_root = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(5, 2); pc += 4;
    uint32_t af_lib_go = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_ADD_IMM(4, 4, 1); pc += 4;      /* skip '%' */
    *c++ = A_LDRB(0, 4, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 0); pc += 4;
    int i_af_libend = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 0x2E); pc += 4;
    int i_af_libdot = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    int i_af_libgo2 = (int)(c - rom); *c++ = A_B(pc, af_lib_go); pc += 4;
    uint32_t af_lib_next = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_ADD_IMM(4, 4, 1); pc += 4;
    *c++ = A_B(pc, af_component); pc += 4;
    uint32_t af_caret_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_LDRB(1, 4, 1);          pc += 4;
    *c++ = A_CMP_IMM(1, 0);          pc += 4;
    int i_af_c1 = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(1, 0x2E);       pc += 4;
    int i_af_c2 = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    int i_af_cnot = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t af_caret_ok_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(7, 0x38);       pc += 4;
    *c++ = A_MOV_LSL(7, 7, 8);       pc += 4;
    *c++ = A_BL(pc, adfs_read_dir_pc); pc += 4;
    *c++ = A_CMP_IMM(0, 0);          pc += 4;
    int i_af_crd = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_MOV_IMM(2, 0x38);       pc += 4;
    *c++ = A_MOV_LSL(2, 2, 8);       pc += 4;
    *c++ = A_LDRB(6, 2, 1238);       pc += 4;   /* parent sector */
    *c++ = A_LDRB(0, 2, 1239);       pc += 4;
    *c++ = A_MOV_LSL(0, 0, 8);       pc += 4;
    *c++ = A_ORR_REG(6, 6, 0);       pc += 4;
    *c++ = A_LDRB(0, 2, 1240);       pc += 4;
    *c++ = A_MOV_LSL(0, 0, 16);      pc += 4;
    *c++ = A_ORR_REG(6, 6, 0);       pc += 4;
    *c++ = A_MOV_REG(5, 6);          pc += 4;
    *c++ = A_ADD_IMM(4, 4, 1);       pc += 4;
    *c++ = A_LDRB(0, 4, 0);          pc += 4;
    *c++ = A_CMP_IMM(0, 0);          pc += 4;
    int i_af_cend = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_ADD_IMM(4, 4, 1);       pc += 4;
    *c++ = A_B(pc, af_component);    pc += 4;

    uint32_t af_alloc_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(7, 0x14);       pc += 4;
    *c++ = A_MOV_LSL(7, 7, 8);       pc += 4;
    *c++ = A_MOV_IMM(8, 0);          pc += 4;
    uint32_t af_slot = pc;
    *c++ = A_LDR(9, 7, 0);           pc += 4;
    *c++ = A_CMP_IMM(9, 0);          pc += 4;
    int i_af_slot_free = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_ADD_IMM(7, 7, 16);      pc += 4;
    *c++ = A_ADD_IMM(8, 8, 1);       pc += 4;
    *c++ = A_CMP_IMM(8, 4);          pc += 4;
    *c++ = A_BLT(pc, af_slot);       pc += 4;
    int i_af_noslot = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t af_slot_free_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(9, 1);          pc += 4;
    *c++ = A_STR(9, 7, 0);           pc += 4;
    *c++ = A_MOV_IMM(9, 0x37);       pc += 4;
    *c++ = A_MOV_LSL(9, 9, 8);       pc += 4;
    *c++ = A_STR(9, 7, 4);           pc += 4;
    *c++ = A_MOV_IMM(2, 0x580);      pc += 4;
    *c++ = A_LDR(6, 2, 0);           pc += 4;
    *c++ = A_STR(6, 7, 8);           pc += 4;   /* full object extent */
    *c++ = A_MOV_IMM(9, 0);          pc += 4;
    *c++ = A_STR(9, 7, 12);          pc += 4;
    *c++ = A_MOV_IMM(9, 0x314);      pc += 4;
    *c++ = A_LDR(0, 9, 0);           pc += 4;
    *c++ = A_ADD_IMM(0, 0, 1);       pc += 4;
    *c++ = A_STR(0, 9, 0);           pc += 4;
    *c++ = A_MOV_LSL(2, 8, 3);       pc += 4;
    *c++ = A_ADD_IMM(2, 2, 0x1440u); pc += 4;
    *c++ = A_STR(5, 2, 0);           pc += 4;
    *c++ = A_MOV_IMM(3, 0x580);      pc += 4;
    *c++ = A_LDR(3, 3, 0);           pc += 4;
    *c++ = A_STR(3, 2, 4);           pc += 4;
    *c++ = A_ADD_IMM(0, 8, 1);       pc += 4;
    *c++ = A_MOV_IMM(2, 0x570);      pc += 4;
    *c++ = A_STR(0, 2, 0);           pc += 4;
    int i_af_ok_done = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t af_nomatch_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(0, 1);          pc += 4;
    *c++ = A_MOV_IMM(1, 0x38);       pc += 4;
    *c++ = A_MOV_LSL(1, 1, 20);      pc += 4;
    *c++ = A_ADD_IMM(1, 1, R2_ERR_FILE_OFF & 0xFF0000u); pc += 4;
    *c++ = A_ADD_IMM(1, 1, R2_ERR_FILE_OFF & 0xFF00u);   pc += 4;
    *c++ = A_ADD_IMM(1, 1, R2_ERR_FILE_OFF & 0xFFu);     pc += 4;
    *c++ = A_BL(pc, raise_err_pc);   pc += 4;
    *c++ = A_MOV_IMM(0, 0);          pc += 4;
    int i_af_fail_done = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;

    rom[i_af_empty] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_af_empty * 4, af_resolve_fail_pc);
    rom[i_af_dollar] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_af_dollar * 4, af_dollar_pc);
    rom[i_af_caret] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_af_caret * 4, af_caret_pc);
    rom[i_af_at] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_af_at * 4, af_csd_pc);
    rom[i_af_pct] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_af_pct * 4, af_lib_pc);
    rom[i_af_rd_fail] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_af_rd_fail * 4, af_resolve_fail_pc);
    rom[i_af_dh] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_af_dh * 4, af_resolve_fail_pc);
    rom[i_af_du] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_af_du * 4, af_resolve_fail_pc);
    rom[i_af_dg] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_af_dg * 4, af_resolve_fail_pc);
    rom[i_af_do] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_af_do * 4, af_resolve_fail_pc);
    rom[i_af_end] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_af_end * 4, af_resolve_fail_pc);
    rom[i_af_ee1] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_af_ee1 * 4, af_ee_pc);
    rom[i_af_ee2] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_af_ee2 * 4, af_ee_pc);
    rom[i_af_ce1] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_af_ce1 * 4, af_next);
    rom[i_af_ce2] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_af_ce2 * 4, af_next);
    rom[i_af_ne] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_af_ne * 4, af_next);
    rom[i_af_star] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_af_star * 4, af_star_pc);
    rom[i_af_hash] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_af_hash * 4, af_cmp);
    rom[i_af_ok1] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_af_ok1 * 4, af_match_pc);
    rom[i_af_ok2] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_af_ok2 * 4, af_match_pc);
    rom[i_af_next0] = A_B(ROM_BASE_ADDR + (uint32_t)i_af_next0 * 4, af_next);
    rom[i_af_none] = A_B(ROM_BASE_ADDR + (uint32_t)i_af_none * 4, af_resolve_fail_pc);
    rom[i_af_last] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_af_last * 4, af_open_pc);
    rom[i_af_res_fail] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_af_res_fail * 4, af_nomatch_pc);
    rom[i_af_read_fail] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_af_read_fail * 4, af_nomatch_pc);
    rom[i_af_to_alloc] = A_B(ROM_BASE_ADDR + (uint32_t)i_af_to_alloc * 4, af_alloc_pc);
    rom[i_af_d1] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_af_d1 * 4, af_dollar_ok_pc);
    rom[i_af_d2] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_af_d2 * 4, af_dollar_ok_pc);
    rom[i_af_dnot] = A_B(ROM_BASE_ADDR + (uint32_t)i_af_dnot * 4, af_scan);
    rom[i_af_dend] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_af_dend * 4, af_root_ok_pc);
    rom[i_af_csdroot] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_af_csdroot * 4, af_csd_root);
    rom[i_af_csdgo] = A_B(ROM_BASE_ADDR + (uint32_t)i_af_csdgo * 4, af_csd_go);
    rom[i_af_csdend] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_af_csdend * 4, af_csd_next);
    rom[i_af_csddot] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_af_csddot * 4, af_csd_next);
    rom[i_af_libroot] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_af_libroot * 4, af_lib_root);
    rom[i_af_libgo] = A_B(ROM_BASE_ADDR + (uint32_t)i_af_libgo * 4, af_lib_go);
    rom[i_af_libend] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_af_libend * 4, af_lib_next);
    rom[i_af_libdot] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_af_libdot * 4, af_lib_next);
    rom[i_af_c1] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_af_c1 * 4, af_caret_ok_pc);
    rom[i_af_c2] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_af_c2 * 4, af_caret_ok_pc);
    rom[i_af_cnot] = A_B(ROM_BASE_ADDR + (uint32_t)i_af_cnot * 4, af_scan);
    rom[i_af_crd] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_af_crd * 4, af_resolve_fail_pc);
    rom[i_af_cend] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_af_cend * 4, af_resolve_fail_pc);
    rom[i_af_slot_free] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_af_slot_free * 4, af_slot_free_pc);
    rom[i_af_noslot] = A_B(ROM_BASE_ADDR + (uint32_t)i_af_noslot * 4, af_nomatch_pc);

    /* ADFS File (reason 0/5): resolve the path, report length and type. */
    uint32_t adfs_file_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_CMP_IMM(0, 1);          pc += 4;
    int i_afl_save = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 6);          pc += 4;
    int i_afl_del = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 7);          pc += 4;
    int i_afl_app = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 8);          pc += 4;
    int i_afl_mkdir = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 9);          pc += 4;
    int i_afl_wrlea = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 10);         pc += 4;
    int i_afl_wrattr = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 11);         pc += 4;
    int i_afl_wrdate = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_BL(pc, adfs_resolve_pc); pc += 4;
    *c++ = A_CMP_IMM(0, 0);          pc += 4;
    int i_afl_res_fail = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_LDRB(3, 8, 10);         pc += 4;   /* load address */
    *c++ = A_LDRB(0, 8, 11);         pc += 4;
    *c++ = A_MOV_LSL(0, 0, 8);       pc += 4;
    *c++ = A_ORR_REG(3, 3, 0);       pc += 4;
    *c++ = A_LDRB(0, 8, 12);         pc += 4;
    *c++ = A_MOV_LSL(0, 0, 16);      pc += 4;
    *c++ = A_ORR_REG(3, 3, 0);       pc += 4;
    *c++ = A_LDRB(0, 8, 13);         pc += 4;
    *c++ = A_MOV_LSL(0, 0, 24);      pc += 4;
    *c++ = A_ORR_REG(3, 3, 0);       pc += 4;
    *c++ = A_MOV_IMM(2, 0x540);      pc += 4;
    *c++ = A_STR(3, 2, 0);           pc += 4;
    *c++ = A_LDRB(3, 8, 14);         pc += 4;   /* execution address */
    *c++ = A_LDRB(0, 8, 15);         pc += 4;
    *c++ = A_MOV_LSL(0, 0, 8);       pc += 4;
    *c++ = A_ORR_REG(3, 3, 0);       pc += 4;
    *c++ = A_LDRB(0, 8, 16);         pc += 4;
    *c++ = A_MOV_LSL(0, 0, 16);      pc += 4;
    *c++ = A_ORR_REG(3, 3, 0);       pc += 4;
    *c++ = A_LDRB(0, 8, 17);         pc += 4;
    *c++ = A_MOV_LSL(0, 0, 24);      pc += 4;
    *c++ = A_ORR_REG(3, 3, 0);       pc += 4;
    *c++ = A_MOV_IMM(2, 0x550);      pc += 4;
    *c++ = A_STR(3, 2, 0);           pc += 4;
    *c++ = A_LDRB(3, 8, 25);         pc += 4;   /* attributes */
    *c++ = A_MOV_IMM(2, 0x560);      pc += 4;
    *c++ = A_STR(3, 2, 0);           pc += 4;
    *c++ = A_MOV_IMM(2, 0x580);      pc += 4;
    *c++ = A_STR(6, 2, 0);           pc += 4;
    *c++ = A_MOV_IMM(7, 0x37);       pc += 4;
    *c++ = A_MOV_LSL(7, 7, 8);       pc += 4;
    *c++ = A_BL(pc, adfs_read_pc);   pc += 4;
    *c++ = A_CMP_IMM(0, 0);          pc += 4;
    int i_afl_rd_fail = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_MOV_IMM(2, 0x37);       pc += 4;
    *c++ = A_MOV_LSL(2, 2, 8);       pc += 4;
    *c++ = A_LDRB(0, 2, 1);          pc += 4;
    *c++ = A_CMP_IMM(0, 0x48);       pc += 4;
    int i_afl_h = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_LDRB(0, 2, 2);          pc += 4;
    *c++ = A_CMP_IMM(0, 0x75);       pc += 4;
    int i_afl_u = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_LDRB(0, 2, 3);          pc += 4;
    *c++ = A_CMP_IMM(0, 0x67);       pc += 4;
    int i_afl_g = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_LDRB(0, 2, 4);          pc += 4;
    *c++ = A_CMP_IMM(0, 0x6F);       pc += 4;
    int i_afl_o = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_MOV_IMM(3, 2);          pc += 4;   /* directory */
    int i_afl_type_done = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t afl_file_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(3, 1);          pc += 4;   /* file */
    uint32_t afl_type_done_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(2, 0x5C0);      pc += 4;
    *c++ = A_STR(3, 2, 0);           pc += 4;
    *c++ = A_MOV_IMM(0, 1);          pc += 4;
    int i_afl_ok = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t afl_nomatch_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(0, 1);          pc += 4;
    *c++ = A_MOV_IMM(1, 0x38);       pc += 4;
    *c++ = A_MOV_LSL(1, 1, 20);      pc += 4;
    *c++ = A_ADD_IMM(1, 1, R2_ERR_FILE_OFF & 0xFF0000u); pc += 4;
    *c++ = A_ADD_IMM(1, 1, R2_ERR_FILE_OFF & 0xFF00u);   pc += 4;
    *c++ = A_ADD_IMM(1, 1, R2_ERR_FILE_OFF & 0xFFu);     pc += 4;
    *c++ = A_BL(pc, raise_err_pc);   pc += 4;
    *c++ = A_MOV_IMM(0, 0);          pc += 4;
    int i_afl_fail_done = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    rom[i_afl_res_fail] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_afl_res_fail * 4, afl_nomatch_pc);
    rom[i_afl_rd_fail] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_afl_rd_fail * 4, afl_file_pc);
    rom[i_afl_h] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_afl_h * 4, afl_file_pc);
    rom[i_afl_u] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_afl_u * 4, afl_file_pc);
    rom[i_afl_g] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_afl_g * 4, afl_file_pc);
    rom[i_afl_o] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_afl_o * 4, afl_file_pc);
    rom[i_afl_type_done] = A_B(ROM_BASE_ADDR + (uint32_t)i_afl_type_done * 4, afl_type_done_pc);

    uint32_t adfs_save_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_LDR(4, 13, 0); pc += 4;
    *c++ = A_LDR(5, 13, 4); pc += 4;
    *c++ = A_STMDB(13, 0x4FF0u); pc += 4;
    *c++ = A_SUB_IMM(13, 13, 32); pc += 4;
    *c++ = A_STR(1, 13, 0); pc += 4;      /* name */
    *c++ = A_STR(2, 13, 4); pc += 4;      /* load */
    *c++ = A_STR(3, 13, 8); pc += 4;      /* exec */
    *c++ = A_STR(4, 13, 20); pc += 4;     /* source */
    *c++ = A_MOV_REG(0, 5); pc += 4;
    *c++ = A_SUB_REG(0, 0, 4); pc += 4;
    *c++ = A_STR(0, 13, 12); pc += 4;     /* length */
    *c++ = A_CMP_IMM(0, 0); pc += 4;
    int i_as_zero = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    /* Allocate ceil(length/256) contiguous sectors. */
    *c++ = A_ADD_IMM(9, 0, 255); pc += 4;
    *c++ = A_LSR_IMM(9, 9, 8); pc += 4;
    *c++ = A_STR(9, 13, 24); pc += 4;     /* sector count */
    *c++ = A_MOV_REG(0, 9); pc += 4;
    *c++ = A_BL(pc, adfs_map_alloc_pc); pc += 4;
    *c++ = A_CMP_IMM(0, 0); pc += 4;
    int i_as_alloc_fail = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_STR(0, 13, 16); pc += 4;     /* first sector */
    *c++ = A_LDR(4, 13, 20); pc += 4;     /* source */
    *c++ = A_LDR(5, 13, 16); pc += 4;     /* current sector */
    *c++ = A_LDR(12, 13, 24); pc += 4;    /* sectors remaining */
    *c++ = A_LDR(11, 13, 12); pc += 4;    /* bytes remaining */
    uint32_t as_sector = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_LDR(4, 13, 20); pc += 4;     /* source (write clobbers r4) */
    /* Zero the 256-byte staging sector at 0x3600. */
    *c++ = A_MOV_IMM(1, 0x36); pc += 4;
    *c++ = A_MOV_LSL(1, 1, 8); pc += 4;
    *c++ = A_MOV_IMM(2, 0); pc += 4;
    *c++ = A_MOV_IMM(3, 256); pc += 4;
    uint32_t as_zero = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_STRB(2, 1, 0); pc += 4;
    *c++ = A_ADD_IMM(1, 1, 1); pc += 4;
    *c++ = A_SUBS_IMM(3, 3, 1); pc += 4;
    int i_as_zero_loop = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    /* Copy min(remaining, 256) bytes from the source. */
    *c++ = A_MOV_REG(1, 4); pc += 4;
    *c++ = A_MOV_IMM(2, 0x36); pc += 4;
    *c++ = A_MOV_LSL(2, 2, 8); pc += 4;
    *c++ = A_MOV_REG(3, 11); pc += 4;
    *c++ = A_CMP_IMM(3, 256); pc += 4;
    int i_as_copy_short = (int)(c - rom); *c++ = A_BLE(pc, 0); pc += 4;
    *c++ = A_MOV_IMM(3, 256); pc += 4;
    uint32_t as_copy_short_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_REG(10, 3); pc += 4;     /* bytes this sector */
    uint32_t as_copy = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_LDRB(0, 1, 0); pc += 4;
    *c++ = A_ADD_IMM(1, 1, 1); pc += 4;
    *c++ = A_STRB(0, 2, 0); pc += 4;
    *c++ = A_ADD_IMM(2, 2, 1); pc += 4;
    *c++ = A_SUBS_IMM(3, 3, 1); pc += 4;
    int i_as_copy_loop = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_ADD_REG(4, 4, 10); pc += 4;  /* advance source */
    *c++ = A_STR(4, 13, 20); pc += 4;     /* write clobbers r4 */
    *c++ = A_SUB_REG(11, 11, 10); pc += 4;/* bytes remaining */
    *c++ = A_MOV_IMM(7, 0x36); pc += 4;
    *c++ = A_MOV_LSL(7, 7, 8); pc += 4;
    *c++ = A_BL(pc, adfs_write_pc); pc += 4;
    *c++ = A_CMP_IMM(0, 0); pc += 4;
    int i_as_wr_fail = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_ADD_IMM(5, 5, 1); pc += 4;
    *c++ = A_SUBS_IMM(12, 12, 1); pc += 4;
    int i_as_sector_loop = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_LDR(4, 13, 0); pc += 4;
    *c++ = A_LDR(2, 13, 4); pc += 4;
    *c++ = A_LDR(3, 13, 8); pc += 4;
    *c++ = A_LDR(5, 13, 12); pc += 4;
    *c++ = A_LDR(6, 13, 16); pc += 4;
    *c++ = A_MOV_IMM(7, 0); pc += 4;
    *c++ = A_BL(pc, adfs_dir_add_pc); pc += 4;
    *c++ = A_CMP_IMM(0, 0); pc += 4;
    int i_as_dir_fail = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_MOV_IMM(0, 1); pc += 4;
    int i_as_ok = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t as_alloc_fail_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(1, 0xBE0); pc += 4;
    *c++ = A_LDR(0, 1, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 98); pc += 4;
    int i_as_alloc_compact = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_MOV_IMM(0, 98); pc += 4;
    int i_as_alloc_98 = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t as_free = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_LDR(0, 13, 16); pc += 4;
    *c++ = A_LDR(1, 13, 24); pc += 4;
    *c++ = A_BL(pc, adfs_map_free_pc); pc += 4;
    uint32_t as_fail = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(0, 0); pc += 4;
    uint32_t as_done = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_ADD_IMM(13, 13, 32); pc += 4;
    *c++ = A_LDMIA(13, 0x4FF0u); pc += 4;
    *c++ = A_MOV_REG(15, 14); pc += 4;
    rom[i_as_zero] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_as_zero * 4, as_fail);
    rom[i_as_alloc_fail] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_as_alloc_fail * 4, as_alloc_fail_pc);
    rom[i_as_zero_loop] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_as_zero_loop * 4, as_zero);
    rom[i_as_copy_short] = A_BLE(ROM_BASE_ADDR + (uint32_t)i_as_copy_short * 4, as_copy_short_pc);
    rom[i_as_copy_loop] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_as_copy_loop * 4, as_copy);
    rom[i_as_alloc_compact] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_as_alloc_compact * 4, as_fail);
    rom[i_as_alloc_98] = A_B(ROM_BASE_ADDR + (uint32_t)i_as_alloc_98 * 4, as_done);
    rom[i_as_wr_fail] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_as_wr_fail * 4, as_free);
    rom[i_as_sector_loop] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_as_sector_loop * 4, as_sector);
    rom[i_as_dir_fail] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_as_dir_fail * 4, as_free);
    rom[i_as_ok] = A_B(ROM_BASE_ADDR + (uint32_t)i_as_ok * 4, as_done);

    /* OS_File 7: append to an existing file.  Appends within the already
     * allocated contiguous sectors (no realloc yet - documented F04 limit);
     * writes at file offset oldlen, then updates the directory length. */
    adfs_append_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_STMDB(13, 0x4FF0u); pc += 4;
    *c++ = A_SUB_IMM(13, 13, 48); pc += 4;
    *c++ = A_STR(1, 13, 0);          pc += 4;   /* name */
    *c++ = A_STR(2, 13, 4);          pc += 4;   /* load */
    *c++ = A_STR(3, 13, 8);          pc += 4;   /* exec */
    *c++ = A_STR(4, 13, 12);         pc += 4;   /* data start */
    *c++ = A_STR(5, 13, 16);         pc += 4;   /* data end */
    *c++ = A_MOV_REG(0, 5);          pc += 4;
    *c++ = A_SUB_REG(0, 0, 4);      pc += 4;
    *c++ = A_STR(0, 13, 32);         pc += 4;   /* newlen */
    *c++ = A_BL(pc, adfs_resolve_pc); pc += 4;
    *c++ = A_CMP_IMM(0, 0);          pc += 4;
    int i_ap_res_fail = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_STR(8, 13, 20);         pc += 4;   /* entry ptr */
    *c++ = A_LDR(0, 8, 18);          pc += 4;   /* old length */
    *c++ = A_STR(0, 13, 24);         pc += 4;
    *c++ = A_LDRB(0, 8, 22);         pc += 4;
    *c++ = A_LDRB(1, 8, 23);         pc += 4;
    *c++ = A_MOV_LSL(1, 1, 8);       pc += 4;
    *c++ = A_ORR_REG(0, 0, 1);      pc += 4;
    *c++ = A_LDRB(1, 8, 24);         pc += 4;
    *c++ = A_MOV_LSL(1, 1, 16);      pc += 4;
    *c++ = A_ORR_REG(0, 0, 1);      pc += 4;
    *c++ = A_STR(0, 13, 28);         pc += 4;   /* start sector */
    /* capacity check: oldlen+newlen <= ceil(oldlen/256)*256 */
    *c++ = A_LDR(0, 13, 24);         pc += 4;
    *c++ = A_LDR(1, 13, 32);         pc += 4;
    *c++ = A_ADD_REG(0, 0, 1);      pc += 4;   /* newtotal */
    *c++ = A_LDR(2, 13, 24);         pc += 4;
    *c++ = A_ADD_IMM(2, 2, 255);    pc += 4;
    *c++ = A_LSR_IMM(2, 2, 8);      pc += 4;
    *c++ = A_MOV_LSL(2, 2, 8);      pc += 4;   /* capacity */
    *c++ = A_CMP_R(0, 2);            pc += 4;
    int i_ap_over = (int)(c - rom); *c++ = A_BGT(pc, 0); pc += 4;
    *c++ = A_LDR(0, 13, 24);         pc += 4;
    *c++ = A_STR(0, 13, 36);         pc += 4;   /* filepos = oldlen */
    *c++ = A_LDR(0, 13, 32);         pc += 4;
    *c++ = A_STR(0, 13, 40);         pc += 4;   /* remaining = newlen */
    uint32_t ap_loop = pc;
    *c++ = A_LDR(11, 13, 40);        pc += 4;   /* remaining */
    *c++ = A_CMP_IMM(11, 0);         pc += 4;
    int i_ap_done = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_LDR(10, 13, 36);        pc += 4;   /* filepos */
    *c++ = A_LDR(5, 13, 28);         pc += 4;
    *c++ = A_MOV_REG(0, 10);         pc += 4;
    *c++ = A_LSR_IMM(0, 0, 8);       pc += 4;
    *c++ = A_ADD_REG(5, 5, 0);      pc += 4;   /* sector */
    *c++ = A_STR(5, 13, 44);         pc += 4;
    *c++ = A_AND_IMM(9, 10, 255);   pc += 4;   /* offset in sector */
    *c++ = A_MOV_REG(6, 5);          pc += 4;
    *c++ = A_MOV_IMM(7, 0x36);       pc += 4;
    *c++ = A_MOV_LSL(7, 7, 8);       pc += 4;   /* 0x3600 */
    *c++ = A_BL(pc, adfs_read_pc);  pc += 4;
    *c++ = A_CMP_IMM(0, 0);          pc += 4;
    int i_ap_rd_fail = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    /* n = min(remaining, 256 - offset) */
    *c++ = A_MOV_IMM(3, 256);        pc += 4;
    *c++ = A_SUB_REG(3, 3, 9);      pc += 4;
    *c++ = A_LDR(11, 13, 40);        pc += 4;
    *c++ = A_CMP_R(3, 11);           pc += 4;
    int i_ap_n1 = (int)(c - rom); *c++ = A_BLE(pc, 0); pc += 4;
    *c++ = A_MOV_REG(3, 11);         pc += 4;
    uint32_t ap_n_ok = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_REG(1, 3);          pc += 4;   /* r1 = n */
    *c++ = A_LDR(4, 13, 12);         pc += 4;   /* src */
    *c++ = A_MOV_IMM(2, 0x36);       pc += 4;
    *c++ = A_MOV_LSL(2, 2, 8);       pc += 4;
    *c++ = A_ADD_REG(2, 2, 9);      pc += 4;   /* dest = 0x3600 + off */
    uint32_t ap_copy = pc;
    *c++ = A_LDRB(0, 4, 0);          pc += 4;
    *c++ = A_ADD_IMM(4, 4, 1);       pc += 4;
    *c++ = A_STRB(0, 2, 0);          pc += 4;
    *c++ = A_ADD_IMM(2, 2, 1);       pc += 4;
    *c++ = A_SUBS_IMM(3, 3, 1);      pc += 4;
    int i_ap_copy_loop = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_STR(4, 13, 12);         pc += 4;
    *c++ = A_LDR(5, 13, 44);         pc += 4;   /* sector */
    *c++ = A_MOV_IMM(7, 0x36);       pc += 4;
    *c++ = A_MOV_LSL(7, 7, 8);       pc += 4;
    *c++ = A_BL(pc, adfs_write_pc); pc += 4;
    *c++ = A_CMP_IMM(0, 0);          pc += 4;
    int i_ap_wr_fail = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_LDR(0, 13, 36);         pc += 4;
    *c++ = A_ADD_REG(0, 0, 1);      pc += 4;
    *c++ = A_STR(0, 13, 36);         pc += 4;   /* filepos += n */
    *c++ = A_LDR(0, 13, 40);         pc += 4;
    *c++ = A_SUB_REG(0, 0, 1);      pc += 4;
    *c++ = A_STR(0, 13, 40);         pc += 4;   /* remaining -= n */
    *c++ = A_B(pc, ap_loop);        pc += 4;
    /* Update the directory entry length to oldlen + newlen. */
    uint32_t ap_update = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_LDR(8, 13, 20);         pc += 4;   /* entry */
    *c++ = A_LDR(0, 13, 24);         pc += 4;   /* oldlen */
    *c++ = A_LDR(1, 13, 32);         pc += 4;   /* newlen */
    *c++ = A_ADD_REG(0, 0, 1);      pc += 4;
    *c++ = A_STRB(0, 8, 18);         pc += 4;
    *c++ = A_LSR_IMM(1, 0, 8);       pc += 4;
    *c++ = A_STRB(1, 8, 19);         pc += 4;
    *c++ = A_LSR_IMM(1, 0, 16);      pc += 4;
    *c++ = A_STRB(1, 8, 20);         pc += 4;
    *c++ = A_LSR_IMM(1, 0, 24);      pc += 4;
    *c++ = A_STRB(1, 8, 21);         pc += 4;
    *c++ = A_MOV_IMM(5, 2);          pc += 4;   /* root dir sector */
    *c++ = A_MOV_IMM(7, 0x38);       pc += 4;
    *c++ = A_MOV_LSL(7, 7, 8);       pc += 4;   /* 0x3800 */
    *c++ = A_BL(pc, adfs_write_dir_pc); pc += 4;
    *c++ = A_CMP_IMM(0, 0);          pc += 4;
    int i_ap_wd_fail = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_MOV_IMM(0, 1);          pc += 4;
    int i_ap_ok = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t ap_fail = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(0, 0);          pc += 4;
    uint32_t ap_done = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_ADD_IMM(13, 13, 48);   pc += 4;
    *c++ = A_LDMIA(13, 0x4FF0u);    pc += 4;
    *c++ = A_MOV_REG(15, 14);       pc += 4;
    rom[i_ap_res_fail] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_ap_res_fail * 4, ap_fail);
    rom[i_ap_over] = A_BGT(ROM_BASE_ADDR + (uint32_t)i_ap_over * 4, ap_fail);
    rom[i_ap_done] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_ap_done * 4, ap_update);
    rom[i_ap_n1] = A_BLE(ROM_BASE_ADDR + (uint32_t)i_ap_n1 * 4, ap_n_ok);
    rom[i_ap_copy_loop] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_ap_copy_loop * 4, ap_copy);
    rom[i_ap_rd_fail] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_ap_rd_fail * 4, ap_fail);
    rom[i_ap_wr_fail] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_ap_wr_fail * 4, ap_fail);
    rom[i_ap_wd_fail] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_ap_wd_fail * 4, ap_fail);
    rom[i_ap_ok] = A_B(ROM_BASE_ADDR + (uint32_t)i_ap_ok * 4, ap_done);

    uint32_t adfs_delete_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_STMDB(13, 0x4FF0u); pc += 4;
    *c++ = A_SUB_IMM(13, 13, 32); pc += 4;
    *c++ = A_STR(1, 13, 0); pc += 4;
    *c++ = A_BL(pc, adfs_resolve_pc); pc += 4;
    *c++ = A_CMP_IMM(0, 0); pc += 4;
    int i_ad_res_fail = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_STR(5, 13, 4); pc += 4;
    *c++ = A_STR(6, 13, 8); pc += 4;
    *c++ = A_STR(8, 13, 12); pc += 4;
    /* Compute the sector count first: the directory probe below clobbers
     * r6/r8 through adfs_read. */
    *c++ = A_MOV_REG(0, 6); pc += 4;
    *c++ = A_ADD_IMM(0, 0, 255); pc += 4;
    *c++ = A_LSR_IMM(0, 0, 8); pc += 4;
    *c++ = A_STR(0, 13, 16); pc += 4;
    /* Refuse to delete a non-empty directory.  Read the object's first
     * sector and look for the Hugo header (the D bit in the name is an
     * access bit and is not reliable). */
    *c++ = A_MOV_IMM(7, 0x48); pc += 4;
    *c++ = A_MOV_LSL(7, 7, 8); pc += 4;
    *c++ = A_BL(pc, adfs_read_pc); pc += 4;
    *c++ = A_CMP_IMM(0, 0); pc += 4;
    int i_ad_notdir = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_MOV_IMM(1, 0x48); pc += 4;
    *c++ = A_MOV_LSL(1, 1, 8); pc += 4;
    *c++ = A_LDRB(0, 1, 1); pc += 4;
    *c++ = A_CMP_IMM(0, 0x48); pc += 4;
    int i_ad_h = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_LDRB(0, 1, 2); pc += 4;
    *c++ = A_CMP_IMM(0, 0x75); pc += 4;
    int i_ad_u = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_LDRB(0, 1, 3); pc += 4;
    *c++ = A_CMP_IMM(0, 0x67); pc += 4;
    int i_ad_g = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_LDRB(0, 1, 4); pc += 4;
    *c++ = A_CMP_IMM(0, 0x6F); pc += 4;
    int i_ad_o = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_MOV_IMM(7, 0x48); pc += 4;
    *c++ = A_MOV_LSL(7, 7, 8); pc += 4;
    *c++ = A_BL(pc, adfs_read_dir_pc); pc += 4;
    *c++ = A_CMP_IMM(0, 0); pc += 4;
    int i_ad_dr_fail = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_MOV_IMM(1, 0x48); pc += 4;
    *c++ = A_MOV_LSL(1, 1, 8); pc += 4;
    *c++ = A_ADD_IMM(1, 1, 5); pc += 4;
    *c++ = A_MOV_IMM(2, 47); pc += 4;
    uint32_t ad_dscan = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_LDRB(0, 1, 0); pc += 4;
    *c++ = A_AND_IMM(0, 0, 0x7F); pc += 4;
    *c++ = A_CMP_IMM(0, 0); pc += 4;
    int i_ad_nonempty = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_ADD_IMM(1, 1, 26); pc += 4;
    *c++ = A_SUBS_IMM(2, 2, 1); pc += 4;
    int i_ad_dscan_loop = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    uint32_t ad_count_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_LDR(0, 13, 16); pc += 4;
    *c++ = A_CMP_IMM(0, 0); pc += 4;
    int i_ad_nofree = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_LDR(0, 13, 4); pc += 4;
    *c++ = A_LDR(1, 13, 16); pc += 4;
    *c++ = A_BL(pc, adfs_map_free_pc); pc += 4;
    uint32_t ad_nofree = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_LDR(1, 13, 12); pc += 4;
    *c++ = A_MOV_IMM(2, 26); pc += 4;
    *c++ = A_MOV_IMM(0, 0); pc += 4;
    uint32_t ad_zero = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_STRB(0, 1, 0); pc += 4;
    *c++ = A_ADD_IMM(1, 1, 1); pc += 4;
    *c++ = A_SUBS_IMM(2, 2, 1); pc += 4;
    int i_ad_zero_loop = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_MOV_IMM(1, 0x38); pc += 4;
    *c++ = A_MOV_LSL(1, 1, 8); pc += 4;
    *c++ = A_STRB(0, 1, 1279); pc += 4;
    *c++ = A_MOV_IMM(5, 2); pc += 4;
    *c++ = A_MOV_IMM(7, 0x38); pc += 4;
    *c++ = A_MOV_LSL(7, 7, 8); pc += 4;
    *c++ = A_BL(pc, adfs_write_dir_pc); pc += 4;
    *c++ = A_CMP_IMM(0, 0); pc += 4;
    int i_ad_wr_fail = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_MOV_IMM(0, 1); pc += 4;
    int i_ad_ok = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t ad_fail = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(0, 0); pc += 4;
    uint32_t ad_done = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_ADD_IMM(13, 13, 32); pc += 4;
    *c++ = A_LDMIA(13, 0x4FF0u); pc += 4;
    *c++ = A_MOV_REG(15, 14); pc += 4;
    rom[i_ad_res_fail] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_ad_res_fail * 4, ad_fail);
    rom[i_ad_notdir] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_ad_notdir * 4, ad_count_pc);
    rom[i_ad_h] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_ad_h * 4, ad_count_pc);
    rom[i_ad_u] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_ad_u * 4, ad_count_pc);
    rom[i_ad_g] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_ad_g * 4, ad_count_pc);
    rom[i_ad_o] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_ad_o * 4, ad_count_pc);
    rom[i_ad_dr_fail] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_ad_dr_fail * 4, ad_fail);
    rom[i_ad_nonempty] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_ad_nonempty * 4, ad_fail);
    rom[i_ad_dscan_loop] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_ad_dscan_loop * 4, ad_dscan);
    rom[i_ad_nofree] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_ad_nofree * 4, ad_nofree);
    rom[i_ad_zero_loop] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_ad_zero_loop * 4, ad_zero);
    rom[i_ad_wr_fail] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_ad_wr_fail * 4, ad_fail);
    rom[i_ad_ok] = A_B(ROM_BASE_ADDR + (uint32_t)i_ad_ok * 4, ad_done);
    rom[i_afl_save] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_afl_save * 4, adfs_save_pc);
    rom[i_afl_del] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_afl_del * 4, adfs_delete_pc);
    rom[i_afl_app] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_afl_app * 4, adfs_append_pc);
    /* ADFS rename: resolve the old name, rewrite the entry name in place,
     * preserve the access bits and write the directory back.  R1 = old,
     * R2 = new, returns R0 = 1 on success. */
    uint32_t adfs_rename_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_STMDB(13, 0x4FF0u); pc += 4;
    *c++ = A_SUB_IMM(13, 13, 16); pc += 4;
    *c++ = A_STR(2, 13, 4); pc += 4;
    *c++ = A_BL(pc, adfs_resolve_pc); pc += 4;
    *c++ = A_CMP_IMM(0, 0); pc += 4;
    int i_rn_res_fail = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    /* Refuse an existing destination name. */
    *c++ = A_STR(8, 13, 8); pc += 4;
    *c++ = A_LDR(1, 13, 4); pc += 4;
    *c++ = A_BL(pc, adfs_resolve_pc); pc += 4;
    *c++ = A_CMP_IMM(0, 0); pc += 4;
    int i_rn_exists = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_LDR(8, 13, 8); pc += 4;
    *c++ = A_MOV_IMM(10, 0x1D); pc += 4;
    *c++ = A_MOV_LSL(10, 10, 8); pc += 4;
    *c++ = A_ADD_IMM(10, 10, 0xE0); pc += 4;
    *c++ = A_MOV_IMM(3, 0); pc += 4;
    uint32_t rn_snap = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_CMP_IMM(3, 10); pc += 4;
    int i_rn_snap_done = (int)(c - rom); *c++ = A_BGE(pc, 0); pc += 4;
    *c++ = A_LDRB_REG(0, 8, 3); pc += 4;
    *c++ = A_STRB_REG(0, 10, 3); pc += 4;
    *c++ = A_ADD_IMM(3, 3, 1); pc += 4;
    *c++ = A_B(pc, rn_snap); pc += 4;
    uint32_t rn_snap_done = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(0, 0); pc += 4;
    *c++ = A_MOV_IMM(3, 0); pc += 4;
    uint32_t rn_zero = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_CMP_IMM(3, 10); pc += 4;
    int i_rn_zero_done = (int)(c - rom); *c++ = A_BGE(pc, 0); pc += 4;
    *c++ = A_STRB_REG(0, 8, 3); pc += 4;
    *c++ = A_ADD_IMM(3, 3, 1); pc += 4;
    *c++ = A_B(pc, rn_zero); pc += 4;
    uint32_t rn_zero_done = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_LDR(4, 13, 4); pc += 4;
    *c++ = A_MOV_REG(5, 8); pc += 4;
    *c++ = A_MOV_IMM(3, 0); pc += 4;
    uint32_t rn_copy = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_CMP_IMM(3, 10); pc += 4;
    int i_rn_copy_done = (int)(c - rom); *c++ = A_BGE(pc, 0); pc += 4;
    *c++ = A_LDRB_POST(0, 4, 1); pc += 4;
    *c++ = A_CMP_IMM(0, 0); pc += 4;
    int i_rn_copy_end = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_STRB_POST(0, 5, 1); pc += 4;
    *c++ = A_ADD_IMM(3, 3, 1); pc += 4;
    *c++ = A_B(pc, rn_copy); pc += 4;
    uint32_t rn_copy_done = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_CMP_IMM(3, 10); pc += 4;
    int i_rn_pad_skip = (int)(c - rom); *c++ = A_BGE(pc, 0); pc += 4;
    *c++ = A_MOV_IMM(0, 0x0D); pc += 4;
    *c++ = A_STRB(0, 5, 0); pc += 4;
    uint32_t rn_pad_skip = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(3, 0); pc += 4;
    uint32_t rn_merge = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_CMP_IMM(3, 10); pc += 4;
    int i_rn_merge_done = (int)(c - rom); *c++ = A_BGE(pc, 0); pc += 4;
    *c++ = A_LDRB_REG(1, 10, 3); pc += 4;
    *c++ = A_AND_IMM(1, 1, 0x80); pc += 4;
    *c++ = A_LDRB_REG(0, 8, 3); pc += 4;
    *c++ = A_ORR_REG(0, 0, 1); pc += 4;
    *c++ = A_STRB_REG(0, 8, 3); pc += 4;
    *c++ = A_ADD_IMM(3, 3, 1); pc += 4;
    *c++ = A_B(pc, rn_merge); pc += 4;
    uint32_t rn_merge_done = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(1, 0x38); pc += 4;
    *c++ = A_MOV_LSL(1, 1, 8); pc += 4;
    *c++ = A_MOV_IMM(0, 0); pc += 4;
    *c++ = A_STRB(0, 1, 1279); pc += 4;
    *c++ = A_MOV_IMM(5, 2); pc += 4;
    *c++ = A_MOV_IMM(7, 0x38); pc += 4;
    *c++ = A_MOV_LSL(7, 7, 8); pc += 4;
    *c++ = A_BL(pc, adfs_write_dir_pc); pc += 4;
    *c++ = A_CMP_IMM(0, 0); pc += 4;
    int i_rn_wr_fail = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_MOV_IMM(0, 1); pc += 4;
    int i_rn_ok = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t rn_fail = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(0, 0); pc += 4;
    uint32_t rn_done = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(6, 0x1E); pc += 4;
    *c++ = A_MOV_LSL(6, 6, 8); pc += 4;
    *c++ = A_ADD_IMM(6, 6, 0xC0); pc += 4;
    *c++ = A_STR(0, 6, 0); pc += 4;
    *c++ = A_ADD_IMM(13, 13, 16); pc += 4;
    *c++ = A_LDMIA(13, 0x4FF0u); pc += 4;
    *c++ = A_MOV_REG(15, 14); pc += 4;
    rom[i_rn_res_fail] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_rn_res_fail * 4, rn_fail);
    rom[i_rn_exists] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_rn_exists * 4, rn_fail);
    rom[i_rn_snap_done] = A_BGE(ROM_BASE_ADDR + (uint32_t)i_rn_snap_done * 4, rn_snap_done);
    rom[i_rn_zero_done] = A_BGE(ROM_BASE_ADDR + (uint32_t)i_rn_zero_done * 4, rn_zero_done);
    rom[i_rn_copy_done] = A_BGE(ROM_BASE_ADDR + (uint32_t)i_rn_copy_done * 4, rn_copy_done);
    rom[i_rn_copy_end] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_rn_copy_end * 4, rn_copy_done);
    rom[i_rn_pad_skip] = A_BGE(ROM_BASE_ADDR + (uint32_t)i_rn_pad_skip * 4, rn_pad_skip);
    rom[i_rn_merge_done] = A_BGE(ROM_BASE_ADDR + (uint32_t)i_rn_merge_done * 4, rn_merge_done);
    rom[i_rn_wr_fail] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_rn_wr_fail * 4, rn_fail);
    rom[i_rn_ok] = A_B(ROM_BASE_ADDR + (uint32_t)i_rn_ok * 4, rn_done);
    uint32_t adfs_mkdir_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_STMDB(13, 0x4FF0u); pc += 4;
    *c++ = A_SUB_IMM(13, 13, 16); pc += 4;
    *c++ = A_STR(1, 13, 0); pc += 4;
    *c++ = A_MOV_IMM(0, 5); pc += 4;
    *c++ = A_BL(pc, adfs_map_alloc_pc); pc += 4;
    *c++ = A_CMP_IMM(0, 0); pc += 4;
    int i_mk_alloc_fail = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_STR(0, 13, 4); pc += 4;
    *c++ = A_MOV_IMM(1, 0x42); pc += 4;
    *c++ = A_MOV_LSL(1, 1, 8); pc += 4;
    *c++ = A_MOV_IMM(2, 0); pc += 4;
    *c++ = A_MOV_IMM(3, 0x500); pc += 4;
    uint32_t mk_zero = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_STRB_POST(2, 1, 1); pc += 4;
    *c++ = A_SUBS_IMM(3, 3, 1); pc += 4;
    int i_mk_zero = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_MOV_IMM(1, 0x42); pc += 4;
    *c++ = A_MOV_LSL(1, 1, 8); pc += 4;
    *c++ = A_MOV_IMM(0, 0); pc += 4;
    *c++ = A_STRB(0, 1, 1227); pc += 4;
    *c++ = A_MOV_IMM(0, 0x48); pc += 4;
    *c++ = A_STRB(0, 1, 1); pc += 4;
    *c++ = A_MOV_IMM(0, 0x75); pc += 4;
    *c++ = A_STRB(0, 1, 2); pc += 4;
    *c++ = A_MOV_IMM(0, 0x67); pc += 4;
    *c++ = A_STRB(0, 1, 3); pc += 4;
    *c++ = A_MOV_IMM(0, 0x6F); pc += 4;
    *c++ = A_STRB(0, 1, 4); pc += 4;
    *c++ = A_LDR(4, 13, 0); pc += 4;
    *c++ = A_ADD_IMM(5, 1, 0x4C0); pc += 4;
    *c++ = A_ADD_IMM(5, 5, 0x0C); pc += 4;
    *c++ = A_MOV_IMM(3, 0); pc += 4;
    uint32_t mk_copy = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_CMP_IMM(3, 10); pc += 4;
    int i_mk_named = (int)(c - rom); *c++ = A_BGE(pc, 0); pc += 4;
    *c++ = A_LDRB_POST(0, 4, 1); pc += 4;
    *c++ = A_CMP_IMM(0, 0); pc += 4;
    int i_mk_pad = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_STRB_POST(0, 5, 1); pc += 4;
    *c++ = A_ADD_IMM(3, 3, 1); pc += 4;
    int i_mk_copy = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t mk_pad = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(0, 0x20); pc += 4;
    *c++ = A_STRB_POST(0, 5, 1); pc += 4;
    *c++ = A_ADD_IMM(3, 3, 1); pc += 4;
    *c++ = A_CMP_IMM(3, 10); pc += 4;
    int i_mk_pad_loop = (int)(c - rom); *c++ = A_BLT(pc, 0); pc += 4;
    uint32_t mk_named = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(0, 2); pc += 4;
    *c++ = A_STRB(0, 1, 1238); pc += 4;
    *c++ = A_MOV_IMM(0, 0x48); pc += 4;
    *c++ = A_STRB(0, 1, 1275); pc += 4;
    *c++ = A_MOV_IMM(0, 0x75); pc += 4;
    *c++ = A_STRB(0, 1, 1276); pc += 4;
    *c++ = A_MOV_IMM(0, 0x67); pc += 4;
    *c++ = A_STRB(0, 1, 1277); pc += 4;
    *c++ = A_MOV_IMM(0, 0x6F); pc += 4;
    *c++ = A_STRB(0, 1, 1278); pc += 4;
    *c++ = A_LDR(5, 13, 4); pc += 4;
    *c++ = A_MOV_IMM(7, 0x42); pc += 4;
    *c++ = A_MOV_LSL(7, 7, 8); pc += 4;
    *c++ = A_BL(pc, adfs_write_dir_pc); pc += 4;
    *c++ = A_CMP_IMM(0, 0); pc += 4;
    int i_mk_wr_fail = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_LDR(4, 13, 0); pc += 4;
    *c++ = A_MOV_IMM(2, 0); pc += 4;
    *c++ = A_MOV_IMM(3, 0); pc += 4;
    *c++ = A_MOV_IMM(5, 0x500); pc += 4;
    *c++ = A_LDR(6, 13, 4); pc += 4;
    *c++ = A_MOV_IMM(7, 1); pc += 4;
    *c++ = A_BL(pc, adfs_dir_add_pc); pc += 4;
    *c++ = A_CMP_IMM(0, 0); pc += 4;
    int i_mk_dir_fail = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_MOV_IMM(0, 1); pc += 4;
    int i_mk_ok = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t mk_free = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_LDR(0, 13, 4); pc += 4;
    *c++ = A_MOV_IMM(1, 5); pc += 4;
    *c++ = A_BL(pc, adfs_map_free_pc); pc += 4;
    uint32_t mk_fail = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(0, 0); pc += 4;
    uint32_t mk_done = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_ADD_IMM(13, 13, 16); pc += 4;
    *c++ = A_LDMIA(13, 0x4FF0u); pc += 4;
    *c++ = A_MOV_REG(15, 14); pc += 4;
    rom[i_mk_alloc_fail] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_mk_alloc_fail * 4, mk_fail);
    rom[i_mk_zero] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_mk_zero * 4, mk_zero);
    rom[i_mk_named] = A_BGE(ROM_BASE_ADDR + (uint32_t)i_mk_named * 4, mk_named);
    rom[i_mk_pad] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_mk_pad * 4, mk_pad);
    rom[i_mk_copy] = A_B(ROM_BASE_ADDR + (uint32_t)i_mk_copy * 4, mk_copy);
    rom[i_mk_pad_loop] = A_BLT(ROM_BASE_ADDR + (uint32_t)i_mk_pad_loop * 4, mk_pad);
    rom[i_mk_wr_fail] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_mk_wr_fail * 4, mk_free);
    rom[i_mk_dir_fail] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_mk_dir_fail * 4, mk_free);
    rom[i_mk_ok] = A_B(ROM_BASE_ADDR + (uint32_t)i_mk_ok * 4, mk_done);
    rom[i_afl_mkdir] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_afl_mkdir * 4, adfs_mkdir_pc);
    uint32_t adfs_wrlea_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_STMDB(13, 0x4FF0u); pc += 4;
    *c++ = A_SUB_IMM(13, 13, 16); pc += 4;
    *c++ = A_STR(2, 13, 4); pc += 4;
    *c++ = A_STR(3, 13, 8); pc += 4;
    *c++ = A_BL(pc, adfs_resolve_pc); pc += 4;
    *c++ = A_CMP_IMM(0, 0); pc += 4;
    int i_wl_res_fail = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_LDR(2, 13, 4); pc += 4;
    *c++ = A_LDR(3, 13, 8); pc += 4;
    *c++ = A_STRB(2, 8, 10); pc += 4;
    *c++ = A_LSR_IMM(0, 2, 8); pc += 4;
    *c++ = A_STRB(0, 8, 11); pc += 4;
    *c++ = A_LSR_IMM(0, 0, 8); pc += 4;
    *c++ = A_STRB(0, 8, 12); pc += 4;
    *c++ = A_LSR_IMM(0, 0, 8); pc += 4;
    *c++ = A_STRB(0, 8, 13); pc += 4;
    *c++ = A_STRB(3, 8, 14); pc += 4;
    *c++ = A_LSR_IMM(0, 3, 8); pc += 4;
    *c++ = A_STRB(0, 8, 15); pc += 4;
    *c++ = A_LSR_IMM(0, 0, 8); pc += 4;
    *c++ = A_STRB(0, 8, 16); pc += 4;
    *c++ = A_LSR_IMM(0, 0, 8); pc += 4;
    *c++ = A_STRB(0, 8, 17); pc += 4;
    *c++ = A_MOV_IMM(1, 0x38); pc += 4;
    *c++ = A_MOV_LSL(1, 1, 8); pc += 4;
    *c++ = A_MOV_IMM(0, 0); pc += 4;
    *c++ = A_STRB(0, 1, 1279); pc += 4;
    *c++ = A_MOV_IMM(5, 2); pc += 4;
    *c++ = A_MOV_IMM(7, 0x38); pc += 4;
    *c++ = A_MOV_LSL(7, 7, 8); pc += 4;
    *c++ = A_BL(pc, adfs_write_dir_pc); pc += 4;
    *c++ = A_CMP_IMM(0, 0); pc += 4;
    int i_wl_wr_fail = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_MOV_IMM(0, 1); pc += 4;
    int i_wl_ok = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t wl_fail = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(0, 0); pc += 4;
    uint32_t wl_done = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_ADD_IMM(13, 13, 16); pc += 4;
    *c++ = A_LDMIA(13, 0x4FF0u); pc += 4;
    *c++ = A_MOV_REG(15, 14); pc += 4;
    rom[i_wl_res_fail] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_wl_res_fail * 4, wl_fail);
    rom[i_wl_wr_fail] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_wl_wr_fail * 4, wl_fail);
    rom[i_wl_ok] = A_B(ROM_BASE_ADDR + (uint32_t)i_wl_ok * 4, wl_done);
    rom[i_afl_wrlea] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_afl_wrlea * 4, adfs_wrlea_pc);
    uint32_t adfs_wrattr_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_STMDB(13, 0x4FF0u); pc += 4;
    *c++ = A_SUB_IMM(13, 13, 8); pc += 4;
    *c++ = A_STR(2, 13, 4); pc += 4;
    *c++ = A_BL(pc, adfs_resolve_pc); pc += 4;
    *c++ = A_CMP_IMM(0, 0); pc += 4;
    int i_wa_res_fail = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_LDR(4, 13, 4); pc += 4;
    *c++ = A_MOV_IMM(3, 0); pc += 4;
    uint32_t wa_loop = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_CMP_IMM(3, 10); pc += 4;
    int i_wa_done = (int)(c - rom); *c++ = A_BGE(pc, 0); pc += 4;
    *c++ = A_LDRB_REG(0, 8, 3); pc += 4;
    *c++ = A_TST_IMM(4, 1); pc += 4;
    int i_wa_set = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_AND_IMM(0, 0, 0x7F); pc += 4;
    int i_wa_store = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t wa_set = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_ORR_IMM(0, 0, 0x80); pc += 4;
    uint32_t wa_store = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_STRB_REG(0, 8, 3); pc += 4;
    *c++ = A_LSR_IMM(4, 4, 1); pc += 4;
    *c++ = A_ADD_IMM(3, 3, 1); pc += 4;
    int i_wa_loop = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t wa_done = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_LDRB(0, 8, 0); pc += 4;
    *c++ = A_MOV_IMM(6, 0x1C); pc += 4;
    *c++ = A_MOV_LSL(6, 6, 8); pc += 4;
    *c++ = A_STR(0, 6, 0); pc += 4;
    *c++ = A_LDRB(0, 8, 1); pc += 4;
    *c++ = A_STR(0, 6, 4); pc += 4;
    *c++ = A_MOV_IMM(1, 0x38); pc += 4;
    *c++ = A_MOV_LSL(1, 1, 8); pc += 4;
    *c++ = A_MOV_IMM(0, 0); pc += 4;
    *c++ = A_STRB(0, 1, 1279); pc += 4;
    *c++ = A_MOV_IMM(5, 2); pc += 4;
    *c++ = A_MOV_IMM(7, 0x38); pc += 4;
    *c++ = A_MOV_LSL(7, 7, 8); pc += 4;
    *c++ = A_BL(pc, adfs_write_dir_pc); pc += 4;
    *c++ = A_CMP_IMM(0, 0); pc += 4;
    int i_wa_wr_fail = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_MOV_IMM(0, 1); pc += 4;
    int i_wa_ok = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t wa_fail = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(0, 0); pc += 4;
    uint32_t wa_done2 = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_ADD_IMM(13, 13, 8); pc += 4;
    *c++ = A_LDMIA(13, 0x4FF0u); pc += 4;
    *c++ = A_MOV_REG(15, 14); pc += 4;
    rom[i_wa_res_fail] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_wa_res_fail * 4, wa_fail);
    rom[i_wa_done] = A_BGE(ROM_BASE_ADDR + (uint32_t)i_wa_done * 4, wa_done);
    rom[i_wa_set] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_wa_set * 4, wa_set);
    rom[i_wa_store] = A_B(ROM_BASE_ADDR + (uint32_t)i_wa_store * 4, wa_store);
    rom[i_wa_loop] = A_B(ROM_BASE_ADDR + (uint32_t)i_wa_loop * 4, wa_loop);
    rom[i_wa_wr_fail] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_wa_wr_fail * 4, wa_fail);
    rom[i_wa_ok] = A_B(ROM_BASE_ADDR + (uint32_t)i_wa_ok * 4, wa_done2);
    rom[i_afl_wrattr] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_afl_wrattr * 4, adfs_wrattr_pc);
    rom[i_afl_wrdate] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_afl_wrdate * 4, adfs_wrlea_pc);

    /* ADFS BGet: reload the sector holding the current position. */
    uint32_t adfs_bget_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_CMP_IMM(0, 1);          pc += 4;
    int i_ab_low = (int)(c - rom); *c++ = A_BLT(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 5);          pc += 4;
    int i_ab_high = (int)(c - rom); *c++ = A_BGE(pc, 0); pc += 4;
    *c++ = A_SUB_IMM(4, 0, 1);       pc += 4;
    *c++ = A_MOV_LSL(4, 4, 4);       pc += 4;
    *c++ = A_ADD_IMM(4, 4, 0x1400u); pc += 4;
    *c++ = A_SUB_IMM(5, 0, 1);       pc += 4;
    *c++ = A_MOV_LSL(5, 5, 3);       pc += 4;
    *c++ = A_ADD_IMM(5, 5, 0x1440u); pc += 4;
    *c++ = A_LDR(2, 4, 12);          pc += 4;
    *c++ = A_LDR(3, 5, 4);           pc += 4;
    *c++ = A_CMP_R(2, 3);            pc += 4;
    int i_ab_eof0 = (int)(c - rom); *c++ = A_BGE(pc, 0); pc += 4;
    *c++ = A_LSR_IMM(6, 2, 8);       pc += 4;
    *c++ = A_MOV_IMM(9, 0x5D0);      pc += 4;
    *c++ = A_STR(0, 9, 0);           pc += 4;
    *c++ = A_LDR(5, 5, 0);           pc += 4;
    *c++ = A_ADD_REG(5, 5, 6);       pc += 4;
    *c++ = A_MOV_IMM(7, 0x37);       pc += 4;
    *c++ = A_MOV_LSL(7, 7, 8);       pc += 4;
    *c++ = A_BL(pc, adfs_read_pc);   pc += 4;
    *c++ = A_CMP_IMM(0, 0);          pc += 4;
    int i_ab_fail = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_MOV_IMM(0, 0x5D0);      pc += 4;
    *c++ = A_LDR(0, 0, 0);           pc += 4;
    *c++ = A_SUB_IMM(4, 0, 1);       pc += 4;
    *c++ = A_MOV_LSL(4, 4, 4);       pc += 4;
    *c++ = A_ADD_IMM(4, 4, 0x1400u); pc += 4;
    *c++ = A_LDR(2, 4, 12);          pc += 4;
    *c++ = A_MOV_IMM(7, 0x37);       pc += 4;
    *c++ = A_MOV_LSL(7, 7, 8);       pc += 4;
    *c++ = A_AND_IMM(2, 2, 0xFF);    pc += 4;
    *c++ = A_ADD_REG(7, 7, 2);       pc += 4;
    *c++ = A_LDRB(0, 7, 0);          pc += 4;
    *c++ = A_LDR(2, 4, 12);          pc += 4;
    *c++ = A_ADD_IMM(2, 2, 1);       pc += 4;
    *c++ = A_STR(2, 4, 12);          pc += 4;
    int i_ab_done = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t ab_eof_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(0, 0);          pc += 4;
    int i_ab_eof_done = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    rom[i_ab_low] = A_BLT(ROM_BASE_ADDR + (uint32_t)i_ab_low * 4, ab_eof_pc);
    rom[i_ab_high] = A_BGE(ROM_BASE_ADDR + (uint32_t)i_ab_high * 4, ab_eof_pc);
    rom[i_ab_eof0] = A_BGE(ROM_BASE_ADDR + (uint32_t)i_ab_eof0 * 4, ab_eof_pc);
    rom[i_ab_fail] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_ab_fail * 4, ab_eof_pc);

    /* ADFS catalogue (FS 3, OS_GBPB reason 0): copy decoded root names. */
    uint32_t adfs_dir_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_CMP_IMM(0, 0);          pc += 4;
    int i_adfsd_bad = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_MOV_REG(4, 1);          pc += 4;   /* buffer */
    *c++ = A_MOV_REG(5, 2);          pc += 4;   /* remaining */
    *c++ = A_MOV_REG(8, 3);          pc += 4;   /* index */
    *c++ = A_MOV_IMM(9, 0);          pc += 4;   /* read count */
    *c++ = A_MOV_IMM(6, 0x4B);       pc += 4;
    *c++ = A_MOV_LSL(6, 6, 4);       pc += 4;
    *c++ = A_LDR(6, 6, 0);           pc += 4;   /* total entries */
    *c++ = A_CMP_R(8, 6);            pc += 4;
    int i_adfsd_done0 = (int)(c - rom); *c++ = A_BGE(pc, 0); pc += 4;
    *c++ = A_MOV_IMM(7, 0x35);       pc += 4;
    *c++ = A_MOV_LSL(7, 7, 8);       pc += 4;   /* names buffer */
    *c++ = A_MOV_REG(0, 8);          pc += 4;
    uint32_t adfsd_walk = pc;
    *c++ = A_CMP_IMM(0, 0);          pc += 4;
    int i_adfsd_found = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    uint32_t adfsd_scan = pc;
    *c++ = A_LDRB_POST(1, 7, 1);     pc += 4;
    *c++ = A_CMP_IMM(1, 0);          pc += 4;
    *c++ = A_BNE(pc, adfsd_scan);    pc += 4;
    *c++ = A_SUB_IMM(0, 0, 1);       pc += 4;
    *c++ = A_B(pc, adfsd_walk);      pc += 4;
    uint32_t adfsd_found_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    uint32_t adfsd_loop = pc;
    *c++ = A_CMP_IMM(5, 0);          pc += 4;
    int i_adfsd_done1 = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_R(8, 6);            pc += 4;
    int i_adfsd_done2 = (int)(c - rom); *c++ = A_BGE(pc, 0); pc += 4;
    *c++ = A_LDRB(0, 7, 0);          pc += 4;
    *c++ = A_CMP_IMM(0, 0);          pc += 4;
    int i_adfsd_done3 = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    uint32_t adfsd_copy = pc;
    *c++ = A_LDRB_POST(0, 7, 1);     pc += 4;
    *c++ = A_STRB_POST(0, 4, 1);     pc += 4;
    *c++ = A_CMP_IMM(0, 0);          pc += 4;
    *c++ = A_BNE(pc, adfsd_copy);    pc += 4;
    *c++ = A_ADD_IMM(9, 9, 1);       pc += 4;
    *c++ = A_ADD_IMM(8, 8, 1);       pc += 4;
    *c++ = A_SUB_IMM(5, 5, 1);       pc += 4;
    *c++ = A_B(pc, adfsd_loop);      pc += 4;
    uint32_t adfsd_done_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_REG(2, 5);          pc += 4;
    *c++ = A_MOV_REG(3, 8);          pc += 4;
    *c++ = A_MOV_REG(4, 9);          pc += 4;
    *c++ = A_MOV_IMM(6, 0x4C);       pc += 4;
    *c++ = A_MOV_LSL(6, 6, 4);       pc += 4;
    *c++ = A_STR(9, 6, 0);           pc += 4;   /* entries returned */
    *c++ = A_MOV_IMM(6, 0x4E);       pc += 4;
    *c++ = A_MOV_LSL(6, 6, 4);       pc += 4;
    *c++ = A_STR(8, 6, 0);           pc += 4;   /* next index */
    int i_adfsd_done = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t adfsd_bad_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(0, 2);          pc += 4;
    *c++ = A_MOV_IMM(1, 0x38);       pc += 4;
    *c++ = A_MOV_LSL(1, 1, 20);      pc += 4;
    *c++ = A_ADD_IMM(1, 1, R2_ERR_HANDLE_OFF & 0xFF0000u); pc += 4;
    *c++ = A_ADD_IMM(1, 1, R2_ERR_HANDLE_OFF & 0xFF00u);   pc += 4;
    *c++ = A_ADD_IMM(1, 1, R2_ERR_HANDLE_OFF & 0xFFu);     pc += 4;
    *c++ = A_BL(pc, raise_err_pc);   pc += 4;
    *c++ = A_MOV_IMM(0, 0);          pc += 4;
    int i_adfsd_bad_done = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    rom[i_adfsd_bad] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_adfsd_bad * 4, adfsd_bad_pc);
    rom[i_adfsd_done0] = A_BGE(ROM_BASE_ADDR + (uint32_t)i_adfsd_done0 * 4, adfsd_done_pc);
    rom[i_adfsd_found] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_adfsd_found * 4, adfsd_found_pc);
    rom[i_adfsd_done1] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_adfsd_done1 * 4, adfsd_done_pc);
    rom[i_adfsd_done2] = A_BGE(ROM_BASE_ADDR + (uint32_t)i_adfsd_done2 * 4, adfsd_done_pc);
    rom[i_adfsd_done3] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_adfsd_done3 * 4, adfsd_done_pc);

    /* ADFS GBPB dispatch proof: catalogue or echo arguments. */
    /* ADFS catalogue with information (OS_GBPB reason 1).
     * R1 = buffer, R2 = count, R3 = index.  Each record is:
     *   +0 load, +4 exec, +8 length, +12 attributes, +16 type,
     *   +20 name (NUL-terminated), padded to a word boundary. */
    uint32_t adfs_dirinfo_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_CMP_IMM(0, 1);          pc += 4;
    int i_adi_bad = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_MOV_REG(4, 1);          pc += 4;   /* buffer */
    *c++ = A_MOV_REG(5, 2);          pc += 4;   /* remaining */
    *c++ = A_MOV_REG(6, 3);          pc += 4;   /* index */
    *c++ = A_MOV_IMM(7, 0x680);      pc += 4;
    *c++ = A_STR(4, 7, 0);           pc += 4;
    *c++ = A_MOV_IMM(7, 0x690);      pc += 4;
    *c++ = A_STR(5, 7, 0);           pc += 4;
    *c++ = A_MOV_IMM(7, 0x6A0);      pc += 4;
    *c++ = A_STR(6, 7, 0);           pc += 4;
    *c++ = A_MOV_IMM(7, 0x6B0);      pc += 4;
    *c++ = A_MOV_IMM(8, 0);          pc += 4;
    *c++ = A_STR(8, 7, 0);           pc += 4;   /* entries read */
    *c++ = A_MOV_IMM(5, 2);          pc += 4;   /* root directory */
    *c++ = A_MOV_IMM(7, 0x38);       pc += 4;
    *c++ = A_MOV_LSL(7, 7, 8);       pc += 4;
    *c++ = A_BL(pc, adfs_read_dir_pc); pc += 4;
    *c++ = A_CMP_IMM(0, 0);          pc += 4;
    int i_adi_rd = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;

    uint32_t adi_loop_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(7, 0x690);      pc += 4;
    *c++ = A_LDR(5, 7, 0);           pc += 4;   /* remaining */
    *c++ = A_CMP_IMM(5, 0);          pc += 4;
    int i_adi_done = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_MOV_IMM(7, 0x6A0);      pc += 4;
    *c++ = A_LDR(6, 7, 0);           pc += 4;   /* index */
    *c++ = A_MOV_LSL(8, 6, 5);       pc += 4;   /* i*32 */
    *c++ = A_MOV_LSL(9, 6, 2);       pc += 4;   /* i*4 */
    *c++ = A_SUB_REG(8, 8, 9);       pc += 4;
    *c++ = A_MOV_LSL(9, 6, 1);       pc += 4;   /* i*2 */
    *c++ = A_SUB_REG(8, 8, 9);       pc += 4;   /* i*26 */
    *c++ = A_ADD_IMM(8, 8, 0x3800u); pc += 4;
    *c++ = A_ADD_IMM(8, 8, 5);       pc += 4;
    *c++ = A_LDRB(0, 8, 0);          pc += 4;
    *c++ = A_AND_IMM(0, 0, 0x7F);    pc += 4;
    *c++ = A_CMP_IMM(0, 0);          pc += 4;
    int i_adi_empty = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_MOV_IMM(7, 0x6C0);      pc += 4;
    *c++ = A_STR(8, 7, 0);           pc += 4;   /* entry pointer */

    /* Type: read the object's first sector and require the Hugo header. */
    *c++ = A_LDRB(5, 8, 22);         pc += 4;
    *c++ = A_LDRB(0, 8, 23);         pc += 4;
    *c++ = A_MOV_LSL(0, 0, 8);       pc += 4;
    *c++ = A_ORR_REG(5, 5, 0);       pc += 4;
    *c++ = A_LDRB(0, 8, 24);         pc += 4;
    *c++ = A_MOV_LSL(0, 0, 16);      pc += 4;
    *c++ = A_ORR_REG(5, 5, 0);       pc += 4;
    *c++ = A_MOV_IMM(7, 0x37);       pc += 4;
    *c++ = A_MOV_LSL(7, 7, 8);       pc += 4;
    *c++ = A_BL(pc, adfs_read_pc);   pc += 4;
    *c++ = A_MOV_IMM(10, 1);         pc += 4;   /* file */
    *c++ = A_CMP_IMM(0, 0);          pc += 4;
    int i_adi_type_file = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_MOV_IMM(2, 0x37);       pc += 4;
    *c++ = A_MOV_LSL(2, 2, 8);       pc += 4;
    *c++ = A_LDRB(0, 2, 1);          pc += 4;
    *c++ = A_CMP_IMM(0, 0x48);       pc += 4;
    int i_adi_h = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_LDRB(0, 2, 2);          pc += 4;
    *c++ = A_CMP_IMM(0, 0x75);       pc += 4;
    int i_adi_u = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_LDRB(0, 2, 3);          pc += 4;
    *c++ = A_CMP_IMM(0, 0x67);       pc += 4;
    int i_adi_g = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_LDRB(0, 2, 4);          pc += 4;
    *c++ = A_CMP_IMM(0, 0x6F);       pc += 4;
    int i_adi_o = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_MOV_IMM(10, 2);         pc += 4;   /* directory */
    uint32_t adi_type_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(7, 0x6D0);      pc += 4;
    *c++ = A_STR(10, 7, 0);          pc += 4;
    *c++ = A_MOV_IMM(7, 0x680);      pc += 4;
    *c++ = A_LDR(4, 7, 0);           pc += 4;   /* buffer */
    *c++ = A_MOV_IMM(7, 0x6C0);      pc += 4;
    *c++ = A_LDR(8, 7, 0);           pc += 4;   /* entry */

    /* load */
    *c++ = A_LDRB(3, 8, 10);         pc += 4;
    *c++ = A_LDRB(0, 8, 11);         pc += 4;
    *c++ = A_MOV_LSL(0, 0, 8);       pc += 4;
    *c++ = A_ORR_REG(3, 3, 0);       pc += 4;
    *c++ = A_LDRB(0, 8, 12);         pc += 4;
    *c++ = A_MOV_LSL(0, 0, 16);      pc += 4;
    *c++ = A_ORR_REG(3, 3, 0);       pc += 4;
    *c++ = A_LDRB(0, 8, 13);         pc += 4;
    *c++ = A_MOV_LSL(0, 0, 24);      pc += 4;
    *c++ = A_ORR_REG(3, 3, 0);       pc += 4;
    *c++ = A_STR_POST(3, 4, 4);      pc += 4;
    /* exec */
    *c++ = A_LDRB(3, 8, 14);         pc += 4;
    *c++ = A_LDRB(0, 8, 15);         pc += 4;
    *c++ = A_MOV_LSL(0, 0, 8);       pc += 4;
    *c++ = A_ORR_REG(3, 3, 0);       pc += 4;
    *c++ = A_LDRB(0, 8, 16);         pc += 4;
    *c++ = A_MOV_LSL(0, 0, 16);      pc += 4;
    *c++ = A_ORR_REG(3, 3, 0);       pc += 4;
    *c++ = A_LDRB(0, 8, 17);         pc += 4;
    *c++ = A_MOV_LSL(0, 0, 24);      pc += 4;
    *c++ = A_ORR_REG(3, 3, 0);       pc += 4;
    *c++ = A_STR_POST(3, 4, 4);      pc += 4;
    /* length */
    *c++ = A_LDRB(3, 8, 18);         pc += 4;
    *c++ = A_LDRB(0, 8, 19);         pc += 4;
    *c++ = A_MOV_LSL(0, 0, 8);       pc += 4;
    *c++ = A_ORR_REG(3, 3, 0);       pc += 4;
    *c++ = A_LDRB(0, 8, 20);         pc += 4;
    *c++ = A_MOV_LSL(0, 0, 16);      pc += 4;
    *c++ = A_ORR_REG(3, 3, 0);       pc += 4;
    *c++ = A_LDRB(0, 8, 21);         pc += 4;
    *c++ = A_MOV_LSL(0, 0, 24);      pc += 4;
    *c++ = A_ORR_REG(3, 3, 0);       pc += 4;
    *c++ = A_STR_POST(3, 4, 4);      pc += 4;
    /* attributes */
    *c++ = A_LDRB(3, 8, 25);         pc += 4;
    *c++ = A_STR_POST(3, 4, 4);      pc += 4;
    /* type */
    *c++ = A_MOV_IMM(7, 0x6D0);      pc += 4;
    *c++ = A_LDR(3, 7, 0);           pc += 4;
    *c++ = A_STR_POST(3, 4, 4);      pc += 4;

    /* name, capped at 10 characters */
    *c++ = A_MOV_REG(9, 8);          pc += 4;
    *c++ = A_MOV_IMM(11, 0);         pc += 4;
    uint32_t adi_name_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_CMP_IMM(11, 10);        pc += 4;
    int i_adi_name_end = (int)(c - rom); *c++ = A_BGE(pc, 0); pc += 4;
    *c++ = A_LDRB_POST(0, 9, 1);     pc += 4;
    *c++ = A_AND_IMM(0, 0, 0x7F);    pc += 4;
    *c++ = A_CMP_IMM(0, 0x0D);       pc += 4;
    int i_adi_name_cr = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 0);          pc += 4;
    int i_adi_name_nul = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_STRB_POST(0, 4, 1);     pc += 4;
    *c++ = A_ADD_IMM(11, 11, 1);     pc += 4;
    *c++ = A_B(pc, adi_name_pc);     pc += 4;
    uint32_t adi_name_end_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(0, 0);          pc += 4;
    *c++ = A_STRB_POST(0, 4, 1);     pc += 4;   /* NUL */
    uint32_t adi_align_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_AND_IMM(0, 4, 3);       pc += 4;
    *c++ = A_CMP_IMM(0, 0);          pc += 4;
    int i_adi_aligned = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_MOV_IMM(0, 0);          pc += 4;
    *c++ = A_STRB_POST(0, 4, 1);     pc += 4;
    *c++ = A_B(pc, adi_align_pc);    pc += 4;
    uint32_t adi_aligned_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(7, 0x680);      pc += 4;
    *c++ = A_STR(4, 7, 0);           pc += 4;
    *c++ = A_MOV_IMM(7, 0x6A0);      pc += 4;
    *c++ = A_LDR(6, 7, 0);           pc += 4;
    *c++ = A_ADD_IMM(6, 6, 1);       pc += 4;
    *c++ = A_STR(6, 7, 0);           pc += 4;
    *c++ = A_MOV_IMM(7, 0x6B0);      pc += 4;
    *c++ = A_LDR(6, 7, 0);           pc += 4;
    *c++ = A_ADD_IMM(6, 6, 1);       pc += 4;
    *c++ = A_STR(6, 7, 0);           pc += 4;
    *c++ = A_MOV_IMM(7, 0x690);      pc += 4;
    *c++ = A_LDR(5, 7, 0);           pc += 4;
    *c++ = A_SUB_IMM(5, 5, 1);       pc += 4;
    *c++ = A_STR(5, 7, 0);           pc += 4;
    *c++ = A_B(pc, adi_loop_pc);     pc += 4;

    uint32_t adi_done_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(7, 0x690);      pc += 4;
    *c++ = A_LDR(2, 7, 0);           pc += 4;   /* remaining */
    *c++ = A_MOV_IMM(7, 0x6A0);      pc += 4;
    *c++ = A_LDR(3, 7, 0);           pc += 4;   /* next index */
    *c++ = A_MOV_IMM(7, 0x6B0);      pc += 4;
    *c++ = A_LDR(4, 7, 0);           pc += 4;   /* entries read */
    int i_adi_done_b = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t adi_zero_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(2, 0);          pc += 4;
    *c++ = A_MOV_IMM(3, 0);          pc += 4;
    *c++ = A_MOV_IMM(4, 0);          pc += 4;
    int i_adi_zero_b = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t adi_bad_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(0, 2);          pc += 4;
    *c++ = A_MOV_IMM(1, 0x38); pc += 4;
    *c++ = A_MOV_LSL(1, 1, 20); pc += 4;
    *c++ = A_ADD_IMM(1, 1, R2_ERR_REASON_OFF & 0xFF0000u); pc += 4;
    *c++ = A_ADD_IMM(1, 1, R2_ERR_REASON_OFF & 0xFF00u);   pc += 4;
    *c++ = A_ADD_IMM(1, 1, R2_ERR_REASON_OFF & 0xFFu);     pc += 4;
    *c++ = A_BL(pc, raise_err_pc);   pc += 4;
    *c++ = A_MOV_IMM(0, 0);          pc += 4;
    int i_adi_bad_b = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;

    rom[i_adi_bad] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_adi_bad * 4, adi_bad_pc);
    rom[i_adi_rd] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_adi_rd * 4, adi_zero_pc);
    rom[i_adi_done] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_adi_done * 4, adi_done_pc);
    rom[i_adi_empty] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_adi_empty * 4, adi_done_pc);
    rom[i_adi_type_file] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_adi_type_file * 4, adi_type_pc);
    rom[i_adi_h] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_adi_h * 4, adi_type_pc);
    rom[i_adi_u] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_adi_u * 4, adi_type_pc);
    rom[i_adi_g] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_adi_g * 4, adi_type_pc);
    rom[i_adi_o] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_adi_o * 4, adi_type_pc);
    rom[i_adi_name_end] = A_BGE(ROM_BASE_ADDR + (uint32_t)i_adi_name_end * 4, adi_name_end_pc);
    rom[i_adi_name_cr] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_adi_name_cr * 4, adi_name_end_pc);
    rom[i_adi_name_nul] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_adi_name_nul * 4, adi_name_end_pc);
    rom[i_adi_aligned] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_adi_aligned * 4, adi_aligned_pc);

    uint32_t adfs_gbpb_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_CMP_IMM(0, 0);          pc += 4;
    *c++ = A_BEQ(pc, adfs_dir_pc);   pc += 4;
    *c++ = A_CMP_IMM(0, 1);          pc += 4;
    int i_ag_info = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 3);          pc += 4;
    int i_ag_r3 = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 4);          pc += 4;
    int i_ag_r4 = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    int i_ag_bad = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t ag_read3_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_REG(10, 4);         pc += 4;   /* start offset */
    int i_ag_off = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t ag_read4_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_SUB_IMM(5, 1, 1);       pc += 4;
    *c++ = A_MOV_LSL(5, 5, 4);       pc += 4;
    *c++ = A_ADD_IMM(5, 5, 0x1400u); pc += 4;
    *c++ = A_LDR(10, 5, 12);         pc += 4;   /* current position */
    uint32_t ag_off_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_REG(11, 1);         pc += 4;   /* preserve handle */
    *c++ = A_MOV_REG(0, 1);          pc += 4;
    *c++ = A_MOV_REG(1, 2);          pc += 4;
    *c++ = A_MOV_REG(2, 3);          pc += 4;
    *c++ = A_MOV_REG(3, 10);         pc += 4;
    *c++ = A_CMP_IMM(0, 1);          pc += 4;
    int i_ag_low = (int)(c - rom); *c++ = A_BLT(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 5);          pc += 4;
    int i_ag_high = (int)(c - rom); *c++ = A_BGE(pc, 0); pc += 4;
    *c++ = A_MOV_REG(4, 2);          pc += 4;   /* preserve count */
    *c++ = A_MOV_IMM(2, 0x680);      pc += 4;
    *c++ = A_STR(0, 2, 0);           pc += 4;
    *c++ = A_MOV_IMM(2, 0x690);      pc += 4;
    *c++ = A_STR(1, 2, 0);           pc += 4;
    *c++ = A_MOV_IMM(2, 0x6A0);      pc += 4;
    *c++ = A_STR(4, 2, 0);           pc += 4;
    *c++ = A_MOV_IMM(2, 0x6B0);      pc += 4;
    *c++ = A_STR(3, 2, 0);           pc += 4;
    *c++ = A_MOV_IMM(2, 0x6C0);      pc += 4;
    *c++ = A_MOV_IMM(3, 0);          pc += 4;
    *c++ = A_STR(3, 2, 0);           pc += 4;
    *c++ = A_SUB_IMM(4, 0, 1);       pc += 4;
    *c++ = A_MOV_LSL(4, 4, 3);       pc += 4;
    *c++ = A_ADD_IMM(4, 4, 0x1440u); pc += 4;
    *c++ = A_LDR(3, 4, 0);           pc += 4;
    *c++ = A_MOV_IMM(2, 0x6D0);      pc += 4;
    *c++ = A_STR(3, 2, 0);           pc += 4;
    *c++ = A_LDR(3, 4, 4);           pc += 4;
    *c++ = A_MOV_IMM(2, 0x6E0);      pc += 4;
    *c++ = A_STR(3, 2, 0);           pc += 4;
    uint32_t ag_loop = pc;
    *c++ = A_MOV_IMM(2, 0x6B0);      pc += 4;
    *c++ = A_LDR(3, 2, 0);           pc += 4;
    *c++ = A_MOV_IMM(2, 0x6E0);      pc += 4;
    *c++ = A_LDR(2, 2, 0);           pc += 4;
    *c++ = A_CMP_R(3, 2);            pc += 4;
    int i_ag_done = (int)(c - rom); *c++ = A_BGE(pc, 0); pc += 4;
    *c++ = A_MOV_IMM(2, 0x6A0);      pc += 4;
    *c++ = A_LDR(1, 2, 0);           pc += 4;
    *c++ = A_CMP_IMM(1, 0);          pc += 4;
    int i_ag_done2 = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_MOV_IMM(2, 0x6B0);      pc += 4;
    *c++ = A_LDR(0, 2, 0);           pc += 4;
    *c++ = A_LSR_IMM(0, 0, 8);       pc += 4;
    *c++ = A_MOV_IMM(2, 0x6D0);      pc += 4;
    *c++ = A_LDR(5, 2, 0);           pc += 4;
    *c++ = A_ADD_REG(5, 5, 0);       pc += 4;
    *c++ = A_MOV_IMM(7, 0x37);       pc += 4;
    *c++ = A_MOV_LSL(7, 7, 8);       pc += 4;
    *c++ = A_BL(pc, adfs_read_pc);   pc += 4;
    *c++ = A_CMP_IMM(0, 0);          pc += 4;
    int i_ag_fail = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_MOV_IMM(2, 0x6E0);      pc += 4;
    *c++ = A_LDR(2, 2, 0);           pc += 4;
    *c++ = A_MOV_IMM(6, 0x6B0);      pc += 4;
    *c++ = A_LDR(3, 6, 0);           pc += 4;
    *c++ = A_SUB_REG(2, 2, 3);       pc += 4;
    *c++ = A_MOV_IMM(6, 0x6A0);      pc += 4;
    *c++ = A_LDR(1, 6, 0);           pc += 4;
    *c++ = A_CMP_R(1, 2);            pc += 4;
    int i_ag_c1 = (int)(c - rom); *c++ = A_BLE(pc, 0); pc += 4;
    *c++ = A_MOV_REG(1, 2);          pc += 4;
    uint32_t ag_c1_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_AND_IMM(3, 3, 0xFF);    pc += 4;
    *c++ = A_MOV_IMM(2, 256);        pc += 4;
    *c++ = A_SUB_REG(2, 2, 3);       pc += 4;
    *c++ = A_CMP_R(1, 2);            pc += 4;
    int i_ag_c2 = (int)(c - rom); *c++ = A_BLE(pc, 0); pc += 4;
    *c++ = A_MOV_REG(1, 2);          pc += 4;
    uint32_t ag_c2_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(2, 0x6F0);      pc += 4;
    *c++ = A_STR(1, 2, 0);           pc += 4;
    *c++ = A_MOV_IMM(2, 0x6B0);      pc += 4;
    *c++ = A_LDR(3, 2, 0);           pc += 4;
    *c++ = A_AND_IMM(3, 3, 0xFF);    pc += 4;
    *c++ = A_MOV_IMM(5, 0x37);       pc += 4;
    *c++ = A_MOV_LSL(5, 5, 8);       pc += 4;
    *c++ = A_ADD_REG(5, 5, 3);       pc += 4;
    *c++ = A_MOV_IMM(2, 0x690);      pc += 4;
    *c++ = A_LDR(4, 2, 0);           pc += 4;
    *c++ = A_MOV_IMM(2, 0x6F0);      pc += 4;
    *c++ = A_LDR(6, 2, 0);           pc += 4;
    uint32_t ag_copy = pc;
    *c++ = A_LDRB_POST(0, 5, 1);     pc += 4;
    *c++ = A_STRB_POST(0, 4, 1);     pc += 4;
    *c++ = A_SUBS_IMM(6, 6, 1);      pc += 4;
    *c++ = A_BNE(pc, ag_copy);       pc += 4;
    *c++ = A_MOV_IMM(2, 0x690);      pc += 4;
    *c++ = A_STR(4, 2, 0);           pc += 4;
    *c++ = A_MOV_IMM(2, 0x6F0);      pc += 4;
    *c++ = A_LDR(6, 2, 0);           pc += 4;
    *c++ = A_MOV_IMM(2, 0x6A0);      pc += 4;
    *c++ = A_LDR(1, 2, 0);           pc += 4;
    *c++ = A_SUB_REG(1, 1, 6);       pc += 4;
    *c++ = A_STR(1, 2, 0);           pc += 4;
    *c++ = A_MOV_IMM(2, 0x6B0);      pc += 4;
    *c++ = A_LDR(3, 2, 0);           pc += 4;
    *c++ = A_ADD_REG(3, 3, 6);       pc += 4;
    *c++ = A_STR(3, 2, 0);           pc += 4;
    *c++ = A_MOV_IMM(2, 0x6C0);      pc += 4;
    *c++ = A_LDR(1, 2, 0);           pc += 4;
    *c++ = A_ADD_REG(1, 1, 6);       pc += 4;
    *c++ = A_STR(1, 2, 0);           pc += 4;
    *c++ = A_B(pc, ag_loop);         pc += 4;
    uint32_t ag_done_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(2, 0x680);      pc += 4;
    *c++ = A_LDR(0, 2, 0);           pc += 4;
    *c++ = A_SUB_IMM(4, 0, 1);       pc += 4;
    *c++ = A_MOV_LSL(4, 4, 4);       pc += 4;
    *c++ = A_ADD_IMM(4, 4, 0x1400u); pc += 4;
    *c++ = A_MOV_IMM(2, 0x6B0);      pc += 4;
    *c++ = A_LDR(3, 2, 0);           pc += 4;
    *c++ = A_STR(3, 4, 12);          pc += 4;
    *c++ = A_MOV_IMM(2, 0x690);      pc += 4;
    *c++ = A_LDR(1, 2, 0);           pc += 4;
    *c++ = A_MOV_IMM(2, 0x6A0);      pc += 4;
    *c++ = A_LDR(2, 2, 0);           pc += 4;
    *c++ = A_MOV_IMM(4, 0x6B0);      pc += 4;
    *c++ = A_LDR(3, 4, 0);           pc += 4;
    *c++ = A_MOV_IMM(4, 0x700);      pc += 4;
    *c++ = A_MOV_IMM(5, 0x6C0);      pc += 4;
    *c++ = A_LDR(5, 5, 0);           pc += 4;
    *c++ = A_STR(5, 4, 0);           pc += 4;
    *c++ = A_MOV_REG(4, 3);          pc += 4;   /* next offset */
    *c++ = A_MOV_REG(3, 2);          pc += 4;   /* remaining */
    *c++ = A_MOV_REG(2, 1);          pc += 4;   /* buffer end */
    *c++ = A_MOV_REG(1, 11);         pc += 4;   /* handle */
    int i_ag_ok_done = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t ag_fail_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(0, 0);          pc += 4;
    int i_ag_fail_done = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    rom[i_ag_info] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_ag_info * 4, adfs_dirinfo_pc);
    rom[i_ag_r3] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_ag_r3 * 4, ag_read3_pc);
    rom[i_ag_r4] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_ag_r4 * 4, ag_read4_pc);
    rom[i_ag_bad] = A_B(ROM_BASE_ADDR + (uint32_t)i_ag_bad * 4, ag_fail_pc);
    rom[i_ag_off] = A_B(ROM_BASE_ADDR + (uint32_t)i_ag_off * 4, ag_off_pc);
    uint32_t ag_return_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_ADD_IMM(13, 13, 4);     pc += 4;   /* drop saved r4 */
    *c++ = A_LDMIA(13, 0x47E0u);     pc += 4;   /* restore r5-r10, lr */
    *c++ = A_MOVS_PC_R14;            pc += 4;
    rom[i_ag_low] = A_BLT(ROM_BASE_ADDR + (uint32_t)i_ag_low * 4, ag_fail_pc);
    rom[i_ag_high] = A_BGE(ROM_BASE_ADDR + (uint32_t)i_ag_high * 4, ag_fail_pc);
    rom[i_ag_done] = A_BGE(ROM_BASE_ADDR + (uint32_t)i_ag_done * 4, ag_done_pc);
    rom[i_ag_done2] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_ag_done2 * 4, ag_done_pc);
    rom[i_ag_fail] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_ag_fail * 4, ag_fail_pc);
    rom[i_ag_c1] = A_BLE(ROM_BASE_ADDR + (uint32_t)i_ag_c1 * 4, ag_c1_pc);
    rom[i_ag_c2] = A_BLE(ROM_BASE_ADDR + (uint32_t)i_ag_c2 * 4, ag_c2_pc);

    /* OS_NewLine: return the cursor to column 0 and advance one text row. */
    uint32_t newline_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(3, 0x78);      pc += 4;
    *c++ = A_MOV_LSL(3, 3, 4);      pc += 4;
    *c++ = A_LDR(0, 3, 8);          pc += 4;   /* window left */
    *c++ = A_MOV_IMM(4, 0x70);      pc += 4;
    *c++ = A_STRB(0, 4, 0);         pc += 4;
    *c++ = A_STR(0, 3, 24);         pc += 4;   /* cursor x */
    emit_row_advance(&c, &pc);
    int i_b_done_newline = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;

    /* Canonicalise: skip a filing-system prefix and '$.' before the leaf
     * name, so "Resources:$.messages" resolves to "messages". */
    canon_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_REG(1, 0);          pc += 4;
    uint32_t canon_scan = pc;
    *c++ = A_LDRB(2, 1, 0);          pc += 4;
    *c++ = A_CMP_IMM(2, 0);          pc += 4;
    int i_canon_none = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(2, 0x3A);       pc += 4;
    int i_canon_colon = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_ADD_IMM(1, 1, 1);       pc += 4;
    *c++ = A_B(pc, canon_scan);      pc += 4;
    uint32_t canon_colon_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_ADD_IMM(1, 1, 1);       pc += 4;
    *c++ = A_LDRB(2, 1, 0);          pc += 4;
    *c++ = A_CMP_IMM(2, 0x24);       pc += 4;
    int i_canon_dollar = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_ADD_IMM(1, 1, 1);       pc += 4;
    uint32_t canon_dollar_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_LDRB(2, 1, 0);          pc += 4;
    *c++ = A_CMP_IMM(2, 0x2E);       pc += 4;
    int i_canon_dot = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_ADD_IMM(1, 1, 1);       pc += 4;
    uint32_t canon_dot_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_REG(0, 1);          pc += 4;
    *c++ = A_MOV_REG(15, 14);        pc += 4;
    uint32_t canon_none_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_REG(15, 14);        pc += 4;

    /* FileSwitch dispatcher: scan the (FS number, reason) operation table. */
    uint32_t fs_dispatch_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(4, 0x31C);     pc += 4;
    *c++ = A_STR(10, 4, 0);         pc += 4;   /* last op */
    *c++ = A_MOV_IMM(4, 0x318);     pc += 4;
    *c++ = A_LDR(5, 4, 0);          pc += 4;
    *c++ = A_ADD_IMM(5, 5, 1);      pc += 4;
    *c++ = A_STR(5, 4, 0);          pc += 4;   /* routed ops */
    *c++ = A_MOV_IMM(4, 0x38);      pc += 4;
    *c++ = A_MOV_LSL(4, 4, 20);     pc += 4;
    *c++ = A_ADD_IMM(4, 4, R2_FS_TABLE_OFF & 0xFF0000u); pc += 4;
    *c++ = A_ADD_IMM(4, 4, R2_FS_TABLE_OFF & 0xFF00u);   pc += 4;
    *c++ = A_ADD_IMM(4, 4, R2_FS_TABLE_OFF & 0xFFu);     pc += 4;
    *c++ = A_MOV_IMM(5, 20);        pc += 4;   /* entries */
    *c++ = A_MOV_IMM(6, 0);         pc += 4;
    uint32_t fs_scan_loop = pc;
    *c++ = A_CMP_R(6, 5);           pc += 4;
    int i_fs_scan_none = (int)(c - rom); *c++ = A_BGE(pc, 0); pc += 4;
    *c++ = A_MOV_LSL(7, 6, 1);      pc += 4;
    *c++ = A_ADD_REG(7, 7, 6);      pc += 4;
    *c++ = A_MOV_LSL(7, 7, 2);      pc += 4;   /* index * 12 */
    *c++ = A_ADD_REG(7, 7, 4);      pc += 4;
    *c++ = A_LDR(8, 7, 0);          pc += 4;   /* entry FS */
    *c++ = A_MOV_IMM(9, 0x324);     pc += 4;
    *c++ = A_LDR(9, 9, 0);          pc += 4;   /* active FS */
    *c++ = A_MOV_IMM(7, 0x5E);      pc += 4;
    *c++ = A_MOV_LSL(7, 7, 4);      pc += 4;
    *c++ = A_ADD_IMM(7, 7, 8);      pc += 4;
    *c++ = A_CMP_R(8, 9);           pc += 4;
    int i_fs_fs_mismatch = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_LDR(8, 7, 4);          pc += 4;   /* entry reason */
    *c++ = A_CMP_R(8, 10);          pc += 4;
    int i_fs_reason_mismatch = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_MOV_IMM(8, 0x330);     pc += 4;
    *c++ = A_LDR(9, 8, 0);          pc += 4;
    *c++ = A_ADD_IMM(9, 9, 1);      pc += 4;
    *c++ = A_STR(9, 8, 0);          pc += 4;   /* FS match count */
    *c++ = A_LDR(8, 7, 8);          pc += 4;   /* handler */
    *c++ = A_MOV_REG(12, 8);        pc += 4;   /* ip = handler */
    *c++ = A_LDM_NOWB(13, 0x07F0u); pc += 4;   /* restore caller r4-r10 */
    *c++ = A_MOV_REG(15, 12);       pc += 4;
    uint32_t fs_scan_next_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_ADD_IMM(6, 6, 1);      pc += 4;
    *c++ = A_B(pc, fs_scan_loop);   pc += 4;
    uint32_t fs_scan_none_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(7, 0x334);     pc += 4;
    *c++ = A_LDR(8, 7, 0);          pc += 4;
    *c++ = A_ADD_IMM(8, 8, 1);      pc += 4;
    *c++ = A_STR(8, 7, 0);          pc += 4;   /* FS reject count */
    *c++ = A_MOV_IMM(0, 0);         pc += 4;
    int i_fs_none_done = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    rom[i_fs_scan_none] = A_BGE(ROM_BASE_ADDR + (uint32_t)i_fs_scan_none * 4, fs_scan_none_pc);
    rom[i_fs_fs_mismatch] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_fs_fs_mismatch * 4, fs_scan_next_pc);
    rom[i_fs_reason_mismatch] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_fs_reason_mismatch * 4, fs_scan_next_pc);

    /* OS_Byte 117/118: read/write VDU variables. */
    uint32_t osbyte_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_CMP_IMM(0, 0);          pc += 4;
    int i_osb_ver = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 128);        pc += 4;
    int i_osb_buf = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 129);        pc += 4;
    int i_osb_get = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 124);        pc += 4;
    int i_osb_eclr = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 125);        pc += 4;
    int i_osb_eset = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 126);        pc += 4;
    int i_osb_eclr2 = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 229);        pc += 4;
    int i_osb_estat = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 117);        pc += 4;
    int i_osb_read = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 118);        pc += 4;
    int i_osb_write = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 166);        pc += 4;
    int i_osb_wl = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 167);        pc += 4;
    int i_osb_wb = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 168);        pc += 4;
    int i_osb_wr = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 169);        pc += 4;
    int i_osb_wt = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 121);        pc += 4;
    int i_osb_key1 = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 122);        pc += 4;
    int i_osb_key2 = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 15);         pc += 4;
    int i_osb_fl1 = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 21);         pc += 4;
    int i_osb_fl2 = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 161);        pc += 4;
    int i_osb_pw = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 162);        pc += 4;
    int i_osb_pr = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 163);        pc += 4;
    int i_osb_pl = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 164);        pc += 4;
    int i_osb_cr = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 165);        pc += 4;
    int i_osb_cw = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 160);        pc += 4;
    int i_osb_pal = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_MOV_IMM(2, 0);          pc += 4;
    int i_osb_done0 = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t osb_read_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(3, 0x78);       pc += 4;
    *c++ = A_MOV_LSL(3, 3, 4);       pc += 4;
    *c++ = A_MOV_LSL(4, 1, 2);       pc += 4;
    *c++ = A_ADD_REG(3, 3, 4);       pc += 4;
    *c++ = A_LDR(2, 3, 0);           pc += 4;
    int i_osb_rdone = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t osb_write_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(3, 0x78);       pc += 4;
    *c++ = A_MOV_LSL(3, 3, 4);       pc += 4;
    *c++ = A_MOV_LSL(4, 1, 2);       pc += 4;
    *c++ = A_ADD_REG(3, 3, 4);       pc += 4;
    *c++ = A_STR(2, 3, 0);           pc += 4;
    *c++ = A_CMP_IMM(1, 6);          pc += 4;
    int i_osb_x = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(1, 7);          pc += 4;
    int i_osb_y = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    int i_osb_wdone = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t osb_x_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_CMP_IMM(2, 79);         pc += 4;
    int i_osb_x_ok = (int)(c - rom); *c++ = A_BLE(pc, 0); pc += 4;
    *c++ = A_MOV_IMM(2, 79);         pc += 4;
    uint32_t osb_x_ok_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(3, 0x70);       pc += 4;
    *c++ = A_STRB(2, 3, 0);          pc += 4;
    int i_osb_x_done = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t osb_y_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_CMP_IMM(2, 31);         pc += 4;
    int i_osb_y_ok = (int)(c - rom); *c++ = A_BLE(pc, 0); pc += 4;
    *c++ = A_MOV_IMM(2, 31);         pc += 4;
    uint32_t osb_y_ok_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_LSL(3, 2, 3);       pc += 4;
    *c++ = A_MOV_IMM(4, 0x74);       pc += 4;
    *c++ = A_STRB(3, 4, 0);          pc += 4;
    int i_osb_ydone = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t osb_wl_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(3, 0x78);       pc += 4;
    *c++ = A_MOV_LSL(3, 3, 4);       pc += 4;
    *c++ = A_LDR(2, 3, 8);           pc += 4;
    *c++ = A_STR(1, 3, 8);           pc += 4;
    int i_osb_wl_done = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t osb_wb_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(3, 0x78);       pc += 4;
    *c++ = A_MOV_LSL(3, 3, 4);       pc += 4;
    *c++ = A_LDR(2, 3, 12);          pc += 4;
    *c++ = A_STR(1, 3, 12);          pc += 4;
    int i_osb_wb_done = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t osb_wr_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(3, 0x78);       pc += 4;
    *c++ = A_MOV_LSL(3, 3, 4);       pc += 4;
    *c++ = A_LDR(2, 3, 16);          pc += 4;
    *c++ = A_STR(1, 3, 16);          pc += 4;
    int i_osb_wr_done = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t osb_wt_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(3, 0x78);       pc += 4;
    *c++ = A_MOV_LSL(3, 3, 4);       pc += 4;
    *c++ = A_LDR(2, 3, 20);          pc += 4;
    *c++ = A_STR(1, 3, 20);          pc += 4;
    int i_osb_wt_done = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t osb_key_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_BL(pc, key_scan_pc); pc += 4;
    *c++ = A_AND_IMM(1, 1, 0x7F); pc += 4;
    *c++ = A_MOV_IMM(4, 0x16); pc += 4;
    *c++ = A_MOV_LSL(4, 4, 8); pc += 4;
    *c++ = A_ADD_IMM(4, 4, 0xB0); pc += 4;
    uint32_t osb_key_loop_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_CMP_IMM(1, 128); pc += 4;
    int i_osb_nokey = (int)(c - rom); *c++ = A_BGE(pc, 0); pc += 4;
    *c++ = A_MOV_REG(5, 1); pc += 4;
    *c++ = A_LSR_IMM(5, 5, 3); pc += 4;
    *c++ = A_AND_IMM(6, 1, 7); pc += 4;
    *c++ = A_MOV_IMM(7, 1); pc += 4;
    *c++ = A_MOV_LSL_REG(7, 7, 6); pc += 4;
    *c++ = A_ADD_REG(5, 5, 4); pc += 4;
    *c++ = A_LDRB(0, 5, 0); pc += 4;
    *c++ = A_TST_REG(0, 7); pc += 4;
    int i_osb_key_bne = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_ADD_IMM(1, 1, 1); pc += 4;
    int i_osb_key_loop = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t osb_key_found_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(2, 0); pc += 4;
    int i_osb_key_done = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t osb_key_none_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(1, 0xFF); pc += 4;
    *c++ = A_MOV_IMM(2, 0); pc += 4;
    int i_osb_nokey_done = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 13);        pc += 4;
    int i_osb_ev_dis = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 14);        pc += 4;
    int i_osb_ev_en = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    uint32_t osb_flush_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(3, 0x32);       pc += 4;
    *c++ = A_MOV_LSL(3, 3, 20);      pc += 4;
    uint32_t osb_flush_loop = pc;
    *c++ = A_LDRB(0, 3, 0x20);       pc += 4;
    *c++ = A_TST_IMM(0, 0x80);       pc += 4;
    int i_osb_flush_done = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_LDRB(0, 3, 4);          pc += 4;
    *c++ = A_B(pc, osb_flush_loop);  pc += 4;
    uint32_t osb_flush_done_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(3, 0x16);       pc += 4;
    *c++ = A_MOV_LSL(3, 3, 8);       pc += 4;
    *c++ = A_ADD_IMM(3, 3, 0x80);    pc += 4;
    *c++ = A_MOV_IMM(0, 0);          pc += 4;
    *c++ = A_STRB(0, 3, 8);          pc += 4;   /* count */
    *c++ = A_STRB(0, 3, 0);          pc += 4;   /* head */
    *c++ = A_STRB(0, 3, 4);          pc += 4;   /* tail */
    *c++ = A_MOV_IMM(2, 0);          pc += 4;
    int i_osb_flush_done2 = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    /* OS_Byte 164/165: read/write the CMOS RAM file at 0xD00 (moved off
     * 161/162, which are now palette forms). */
    uint32_t osb_cr_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(3, 0xD0);       pc += 4;
    *c++ = A_MOV_LSL(3, 3, 4);       pc += 4;   /* 0xD00 */
    *c++ = A_ADD_REG(3, 3, 1);       pc += 4;   /* + address */
    *c++ = A_LDRB(2, 3, 0);          pc += 4;
    int i_osb_cr_done = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t osb_cw_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(3, 0xD0);       pc += 4;
    *c++ = A_MOV_LSL(3, 3, 4);       pc += 4;
    *c++ = A_ADD_REG(3, 3, 1);       pc += 4;
    *c++ = A_STRB(2, 3, 0);          pc += 4;
    int i_osb_cw_done = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    /* OS_Byte 160: read/write the logical -> physical palette map. */
    uint32_t osb_pal_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_CMP_IMM(1, 16);         pc += 4;
    int i_osb_pal_bad = (int)(c - rom); *c++ = A_BGE(pc, 0); pc += 4;
    *c++ = A_MOV_IMM(3, 0x1B);       pc += 4;
    *c++ = A_MOV_LSL(3, 3, 8);       pc += 4;   /* 0x1B00 */
    *c++ = A_ADD_IMM(3, 3, 0x80);    pc += 4;   /* 0x1B80 */
    *c++ = A_ADD_REG(3, 3, 1);       pc += 4;
    *c++ = A_LDRB(4, 3, 0);          pc += 4;   /* old physical */
    *c++ = A_CMP_IMM(2, 0);          pc += 4;
    int i_osb_pal_read = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_STRB(2, 3, 0);          pc += 4;
    uint32_t osb_pal_read_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_REG(2, 4);          pc += 4;
    int i_osb_pal_done = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    /* OS_Byte 161: write physical palette entry.  R1 = index 0-15,
     * R2 = 12-bit BGR colour; stored at 0x1B00+4*idx, programmed into the
     * VIDC palette register, old value returned in R2. */
    uint32_t osb_pw_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_CMP_IMM(1, 16);         pc += 4;
    int i_osb_pw_bad = (int)(c - rom); *c++ = A_BGE(pc, 0); pc += 4;
    *c++ = A_MOV_IMM(3, 0x1B);       pc += 4;
    *c++ = A_MOV_LSL(3, 3, 8);       pc += 4;   /* 0x1B00 */
    *c++ = A_MOV_LSL(4, 1, 2);       pc += 4;
    *c++ = A_ADD_REG(3, 3, 4);       pc += 4;
    *c++ = A_LDR(5, 3, 0);           pc += 4;   /* old */
    *c++ = A_STR(2, 3, 0);           pc += 4;   /* store new */
    /* Program the VIDC palette register: the register index travels in the
     * top byte of the written value, so write (4*idx)<<24 | colour. */
    *c++ = A_MOV_LSL(4, 1, 2);       pc += 4;   /* reg = 4*idx */
    *c++ = A_MOV_LSL(6, 4, 24);      pc += 4;   /* reg << 24 */
    *c++ = A_ORR_REG(6, 6, 2);       pc += 4;   /* | colour */
    *c++ = A_MOV_IMM(3, 0x34);       pc += 4;
    *c++ = A_MOV_LSL(3, 3, 20);      pc += 4;   /* 0x03400000 VIDC */
    *c++ = A_STR(6, 3, 0);           pc += 4;   /* program VIDC palette reg */
    *c++ = A_MOV_REG(2, 5);          pc += 4;   /* return old */
    int i_osb_pw_done = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    /* OS_Byte 162: read physical palette entry.  R1 = index -> R2 = colour. */
    uint32_t osb_pr_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_CMP_IMM(1, 16);         pc += 4;
    int i_osb_pr_bad = (int)(c - rom); *c++ = A_BGE(pc, 0); pc += 4;
    *c++ = A_MOV_IMM(3, 0x1B);       pc += 4;
    *c++ = A_MOV_LSL(3, 3, 8);       pc += 4;   /* 0x1B00 */
    *c++ = A_MOV_LSL(4, 1, 2);       pc += 4;
    *c++ = A_ADD_REG(3, 3, 4);       pc += 4;
    *c++ = A_LDR(2, 3, 0);           pc += 4;
    int i_osb_pr_done = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    /* OS_Byte 163: read palette entry via the logical map.  R1 = logical
     * index -> R2 = colour of the mapped physical entry. */
    uint32_t osb_pl_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_CMP_IMM(1, 16);         pc += 4;
    int i_osb_pl_bad = (int)(c - rom); *c++ = A_BGE(pc, 0); pc += 4;
    *c++ = A_MOV_IMM(3, 0x1B);       pc += 4;
    *c++ = A_MOV_LSL(3, 3, 8);       pc += 4;
    *c++ = A_ADD_IMM(3, 3, 0x80);    pc += 4;   /* 0x1B80 logical map */
    *c++ = A_ADD_REG(3, 3, 1);       pc += 4;
    *c++ = A_LDRB(4, 3, 0);          pc += 4;   /* physical */
    *c++ = A_MOV_IMM(3, 0x1B);       pc += 4;
    *c++ = A_MOV_LSL(3, 3, 8);       pc += 4;   /* 0x1B00 */
    *c++ = A_MOV_LSL(4, 4, 2);       pc += 4;
    *c++ = A_ADD_REG(3, 3, 4);       pc += 4;
    *c++ = A_LDR(2, 3, 0);           pc += 4;
    int i_osb_pl_done = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t osb_pal_bad_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(2, 0);          pc += 4;
    rom[i_osb_pal_bad] = A_BGE(ROM_BASE_ADDR + (uint32_t)i_osb_pal_bad * 4, osb_pal_bad_pc);
    rom[i_osb_pal_read] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_osb_pal_read * 4, osb_pal_read_pc);
    uint32_t osb_buf_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_BL(pc, key_scan_pc); pc += 4;
    *c++ = A_MOV_IMM(3, 0x16); pc += 4;
    *c++ = A_MOV_LSL(3, 3, 8); pc += 4;
    *c++ = A_ADD_IMM(3, 3, 0x80); pc += 4;
    *c++ = A_LDRB(1, 3, 8); pc += 4;
    *c++ = A_MOV_IMM(2, 0); pc += 4;
    int i_osb_buf_done = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t osb_get_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_BL(pc, key_scan_pc); pc += 4;
    *c++ = A_MOV_IMM(4, 0x16); pc += 4;
    *c++ = A_MOV_LSL(4, 4, 8); pc += 4;
    *c++ = A_ADD_IMM(4, 4, 0xC0); pc += 4;
    *c++ = A_LDRB(0, 4, 0); pc += 4;
    *c++ = A_TST_IMM(0, 1); pc += 4;
    int i_osb_get_esc = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_MOV_IMM(3, 0x16); pc += 4;
    *c++ = A_MOV_LSL(3, 3, 8); pc += 4;
    *c++ = A_ADD_IMM(3, 3, 0x80); pc += 4;
    *c++ = A_LDRB(0, 3, 8); pc += 4;
    *c++ = A_CMP_IMM(0, 0); pc += 4;
    int i_osb_get_none = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_LDRB(2, 3, 4); pc += 4;
    *c++ = A_ADD_IMM(4, 3, 0x10); pc += 4;
    *c++ = A_LDRB_REG(1, 4, 2); pc += 4;
    *c++ = A_ADD_IMM(2, 2, 1); pc += 4;
    *c++ = A_AND_IMM(2, 2, 31); pc += 4;
    *c++ = A_STRB(2, 3, 4); pc += 4;
    *c++ = A_SUB_IMM(0, 0, 1); pc += 4;
    *c++ = A_STRB(0, 3, 8); pc += 4;
    *c++ = A_MOV_IMM(2, 0); pc += 4;
    int i_osb_get_done = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t osb_get_none_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(1, 0xFF); pc += 4;
    *c++ = A_MOV_IMM(2, 0xFF); pc += 4;
    int i_osb_get_none_done = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t osb_eclr_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(1, 0x16); pc += 4;
    *c++ = A_MOV_LSL(1, 1, 8); pc += 4;
    *c++ = A_ADD_IMM(1, 1, 0xC0); pc += 4;
    *c++ = A_LDRB(2, 1, 0); pc += 4;
    *c++ = A_AND_IMM(2, 2, 0xFE); pc += 4;
    *c++ = A_STRB(2, 1, 0); pc += 4;
    *c++ = A_MOV_IMM(2, 0); pc += 4;
    int i_osb_eclr_done = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t osb_eset_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(1, 0x16); pc += 4;
    *c++ = A_MOV_LSL(1, 1, 8); pc += 4;
    *c++ = A_ADD_IMM(1, 1, 0xC0); pc += 4;
    *c++ = A_LDRB(2, 1, 0); pc += 4;
    *c++ = A_ORR_IMM(2, 2, 1); pc += 4;
    *c++ = A_STRB(2, 1, 0); pc += 4;
    *c++ = A_MOV_IMM(2, 0); pc += 4;
    int i_osb_eset_done = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t osb_estat_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(1, 0x16); pc += 4;
    *c++ = A_MOV_LSL(1, 1, 8); pc += 4;
    *c++ = A_ADD_IMM(1, 1, 0xC0); pc += 4;
    *c++ = A_LDRB(2, 1, 0); pc += 4;
    *c++ = A_AND_IMM(2, 2, 1); pc += 4;
    *c++ = A_MOV_REG(1, 2); pc += 4;
    *c++ = A_MOV_IMM(2, 0); pc += 4;
    int i_osb_estat_done = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t osb_get_escape_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(1, 0x1B); pc += 4;
    *c++ = A_MOV_IMM(2, 27); pc += 4;
    int i_osb_get_esc_done = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t osb_done_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    rom[i_osb_pal_done] = A_B(ROM_BASE_ADDR + (uint32_t)i_osb_pal_done * 4, osb_done_pc);
    int i_osb_exit = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;

    /* OS_Byte 0: R1=1 returns machine type 6; R2 is corrupted to zero. */
    uint32_t osb_version_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_CMP_IMM(1, 1);          pc += 4;
    int i_osb_v1 = (int)(c - rom); *c++ = A_BNE(pc, 0); pc += 4;
    *c++ = A_MOV_IMM(1, 6);          pc += 4;
    uint32_t osb_v_done_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(2, 0);          pc += 4;
    int i_osb_vret = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    rom[i_osb_read] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_osb_read * 4, osb_read_pc);
    rom[i_osb_write] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_osb_write * 4, osb_write_pc);
    rom[i_osb_buf] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_osb_buf * 4, osb_buf_pc);
    rom[i_osb_get] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_osb_get * 4, osb_get_pc);
    rom[i_osb_eclr] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_osb_eclr * 4, osb_eclr_pc);
    rom[i_osb_eset] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_osb_eset * 4, osb_eset_pc);
    rom[i_osb_eclr2] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_osb_eclr2 * 4, osb_eclr_pc);
    rom[i_osb_estat] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_osb_estat * 4, osb_estat_pc);
    rom[i_osb_eclr_done] = A_B(ROM_BASE_ADDR + (uint32_t)i_osb_eclr_done * 4, osb_done_pc);
    rom[i_osb_eset_done] = A_B(ROM_BASE_ADDR + (uint32_t)i_osb_eset_done * 4, osb_done_pc);
    rom[i_osb_estat_done] = A_B(ROM_BASE_ADDR + (uint32_t)i_osb_estat_done * 4, osb_done_pc);
    rom[i_osb_get_esc] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_osb_get_esc * 4, osb_get_escape_pc);
    rom[i_osb_get_esc_done] = A_B(ROM_BASE_ADDR + (uint32_t)i_osb_get_esc_done * 4, osb_done_pc);
    rom[i_osb_buf_done] = A_B(ROM_BASE_ADDR + (uint32_t)i_osb_buf_done * 4, osb_done_pc);
    rom[i_osb_get_none] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_osb_get_none * 4, osb_get_none_pc);
    rom[i_osb_get_done] = A_B(ROM_BASE_ADDR + (uint32_t)i_osb_get_done * 4, osb_done_pc);
    rom[i_osb_get_none_done] = A_B(ROM_BASE_ADDR + (uint32_t)i_osb_get_none_done * 4, osb_done_pc);
    rom[i_osb_ver] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_osb_ver * 4, osb_version_pc);
    rom[i_osb_v1] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_osb_v1 * 4, osb_v_done_pc);
    rom[i_osb_vret] = A_B(ROM_BASE_ADDR + (uint32_t)i_osb_vret * 4, ROM_BASE_ADDR + (uint32_t)i_osb_exit * 4);
    rom[i_osb_done0] = A_B(ROM_BASE_ADDR + (uint32_t)i_osb_done0 * 4, osb_done_pc);
    rom[i_osb_rdone] = A_B(ROM_BASE_ADDR + (uint32_t)i_osb_rdone * 4, osb_done_pc);
    rom[i_osb_wl] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_osb_wl * 4, osb_wl_pc);
    rom[i_osb_wb] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_osb_wb * 4, osb_wb_pc);
    rom[i_osb_wr] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_osb_wr * 4, osb_wr_pc);
    rom[i_osb_wt] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_osb_wt * 4, osb_wt_pc);
    rom[i_osb_wl_done] = A_B(ROM_BASE_ADDR + (uint32_t)i_osb_wl_done * 4, osb_done_pc);
    rom[i_osb_wb_done] = A_B(ROM_BASE_ADDR + (uint32_t)i_osb_wb_done * 4, osb_done_pc);
    rom[i_osb_wr_done] = A_B(ROM_BASE_ADDR + (uint32_t)i_osb_wr_done * 4, osb_done_pc);
    rom[i_osb_key1] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_osb_key1 * 4, osb_key_pc);
    rom[i_osb_key2] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_osb_key2 * 4, osb_key_pc);
    rom[i_osb_nokey] = A_BGE(ROM_BASE_ADDR + (uint32_t)i_osb_nokey * 4, osb_key_none_pc);
    rom[i_osb_key_bne] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_osb_key_bne * 4, osb_key_found_pc);
    rom[i_osb_key_loop] = A_B(ROM_BASE_ADDR + (uint32_t)i_osb_key_loop * 4, osb_key_loop_pc);
    rom[i_osb_fl1] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_osb_fl1 * 4, osb_flush_pc);
    rom[i_osb_fl2] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_osb_fl2 * 4, osb_flush_pc);
    rom[i_osb_cr] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_osb_cr * 4, osb_cr_pc);
    rom[i_osb_pal] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_osb_pal * 4, osb_pal_pc);
    rom[i_osb_cw] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_osb_cw * 4, osb_cw_pc);
    rom[i_osb_pw] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_osb_pw * 4, osb_pw_pc);
    rom[i_osb_pr] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_osb_pr * 4, osb_pr_pc);
    rom[i_osb_pl] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_osb_pl * 4, osb_pl_pc);
    rom[i_osb_pw_bad] = A_BGE(ROM_BASE_ADDR + (uint32_t)i_osb_pw_bad * 4, osb_done_pc);
    rom[i_osb_pr_bad] = A_BGE(ROM_BASE_ADDR + (uint32_t)i_osb_pr_bad * 4, osb_done_pc);
    rom[i_osb_pl_bad] = A_BGE(ROM_BASE_ADDR + (uint32_t)i_osb_pl_bad * 4, osb_done_pc);
    rom[i_osb_pw_done] = A_B(ROM_BASE_ADDR + (uint32_t)i_osb_pw_done * 4, osb_done_pc);
    rom[i_osb_pr_done] = A_B(ROM_BASE_ADDR + (uint32_t)i_osb_pr_done * 4, osb_done_pc);
    rom[i_osb_pl_done] = A_B(ROM_BASE_ADDR + (uint32_t)i_osb_pl_done * 4, osb_done_pc);
    rom[i_osb_cr_done] = A_B(ROM_BASE_ADDR + (uint32_t)i_osb_cr_done * 4, osb_done_pc);
    rom[i_osb_cw_done] = A_B(ROM_BASE_ADDR + (uint32_t)i_osb_cw_done * 4, osb_done_pc);
    rom[i_osb_key_done] = A_B(ROM_BASE_ADDR + (uint32_t)i_osb_key_done * 4, osb_done_pc);
    rom[i_osb_nokey_done] = A_B(ROM_BASE_ADDR + (uint32_t)i_osb_nokey_done * 4, osb_done_pc);
    rom[i_osb_flush_done] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_osb_flush_done * 4, osb_flush_done_pc);
    rom[i_osb_flush_done2] = A_B(ROM_BASE_ADDR + (uint32_t)i_osb_flush_done2 * 4, osb_done_pc);
    rom[i_osb_wt_done] = A_B(ROM_BASE_ADDR + (uint32_t)i_osb_wt_done * 4, osb_done_pc);
    rom[i_osb_wdone] = A_B(ROM_BASE_ADDR + (uint32_t)i_osb_wdone * 4, osb_done_pc);
    rom[i_osb_x] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_osb_x * 4, osb_x_pc);
    rom[i_osb_y] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_osb_y * 4, osb_y_pc);
    rom[i_osb_x_ok] = A_BLE(ROM_BASE_ADDR + (uint32_t)i_osb_x_ok * 4, osb_x_ok_pc);
    rom[i_osb_x_done] = A_B(ROM_BASE_ADDR + (uint32_t)i_osb_x_done * 4, osb_done_pc);
    rom[i_osb_y_ok] = A_BLE(ROM_BASE_ADDR + (uint32_t)i_osb_y_ok * 4, osb_y_ok_pc);
    rom[i_osb_ydone] = A_B(ROM_BASE_ADDR + (uint32_t)i_osb_ydone * 4, osb_done_pc);

    /* OS_Word 0: read a VDU variable into [R1+4]. */
    uint32_t osword_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_CMP_IMM(0, 0);          pc += 4;
    int i_osw_zero = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 1);          pc += 4;
    int i_osw_wv = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 11);         pc += 4;
    int i_osw_rp = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 12);         pc += 4;
    int i_osw_wp = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 14);         pc += 4;
    int i_osw_rt = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 15);         pc += 4;
    int i_osw_wt = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    int i_osw_done0 = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t osw_zero_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_LDR(2, 1, 0);           pc += 4;
    *c++ = A_MOV_IMM(3, 0x78);       pc += 4;
    *c++ = A_MOV_LSL(3, 3, 4);       pc += 4;
    *c++ = A_MOV_LSL(4, 2, 2);       pc += 4;
    *c++ = A_ADD_REG(3, 3, 4);       pc += 4;
    *c++ = A_LDR(2, 3, 0);           pc += 4;
    *c++ = A_STR(2, 1, 4);           pc += 4;
    int i_osw_zero_done = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t osw_rt_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(3, 0xC0);       pc += 4;
    *c++ = A_MOV_LSL(3, 3, 4);       pc += 4;   /* 0xC00 */
    *c++ = A_LDR(2, 3, 0);           pc += 4;   /* base low */
    *c++ = A_LDRB(5, 3, 4);          pc += 4;   /* base high */
    *c++ = A_MOV_IMM(4, 0x3a0);      pc += 4;
    *c++ = A_LDR(4, 4, 0);           pc += 4;   /* centisecond ticks */
    *c++ = A_ADDS_REG(2, 2, 4);      pc += 4;   /* low, set carry */
    *c++ = A_ADC_IMM0(5, 5);         pc += 4;   /* propagate into high */
    *c++ = A_STR(2, 1, 0);           pc += 4;
    *c++ = A_STRB(5, 1, 4);          pc += 4;
    int i_osw_rt_done = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t osw_wt_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(3, 0xC0);       pc += 4;
    *c++ = A_MOV_LSL(3, 3, 4);       pc += 4;
    *c++ = A_LDR(2, 1, 0);           pc += 4;
    *c++ = A_STR(2, 3, 0);           pc += 4;
    *c++ = A_LDRB(2, 1, 4);          pc += 4;
    *c++ = A_STRB(2, 3, 4);          pc += 4;
    int i_osw_wt_done = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    /* OS_Word 1: write VDU variable.  Block: +0 = variable, +4 = value. */
    uint32_t osw_wv_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_LDR(2, 1, 0);           pc += 4;   /* variable number */
    *c++ = A_MOV_IMM(3, 0x78);       pc += 4;
    *c++ = A_MOV_LSL(3, 3, 4);       pc += 4;   /* 0x780 VDU block */
    *c++ = A_MOV_LSL(4, 2, 2);       pc += 4;
    *c++ = A_ADD_REG(3, 3, 4);       pc += 4;
    *c++ = A_LDR(4, 1, 4);           pc += 4;   /* value */
    *c++ = A_STR(4, 3, 0);           pc += 4;
    int i_osw_wv_done = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    /* OS_Word 11: read palette.  Block: +0 = logical colour; out +1 =
     * physical colour, +2 = red, +3 = green, +4 = blue (nibbles). */
    uint32_t osw_rp_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_LDRB(2, 1, 0);          pc += 4;   /* logical */
    *c++ = A_MOV_IMM(3, 0x1B);       pc += 4;
    *c++ = A_MOV_LSL(3, 3, 8);       pc += 4;
    *c++ = A_ADD_IMM(3, 3, 0x80);    pc += 4;   /* 0x1B80 logical map */
    *c++ = A_ADD_REG(3, 3, 2);       pc += 4;
    *c++ = A_LDRB(4, 3, 0);          pc += 4;   /* physical */
    *c++ = A_STRB(4, 1, 1);          pc += 4;
    *c++ = A_MOV_LSL(3, 4, 2);       pc += 4;
    *c++ = A_MOV_IMM(5, 0x1B);       pc += 4;
    *c++ = A_MOV_LSL(5, 5, 8);       pc += 4;   /* 0x1B00 palette */
    *c++ = A_ADD_REG(3, 5, 3);       pc += 4;
    *c++ = A_LDR(3, 3, 0);           pc += 4;   /* colour word */
    *c++ = A_AND_IMM(4, 3, 0xF);     pc += 4;
    *c++ = A_STRB(4, 1, 2);          pc += 4;   /* red */
    *c++ = A_LSR_IMM(4, 3, 4);       pc += 4;
    *c++ = A_AND_IMM(4, 4, 0xF);     pc += 4;
    *c++ = A_STRB(4, 1, 3);          pc += 4;   /* green */
    *c++ = A_LSR_IMM(4, 3, 8);       pc += 4;
    *c++ = A_AND_IMM(4, 4, 0xF);     pc += 4;
    *c++ = A_STRB(4, 1, 4);          pc += 4;   /* blue */
    int i_osw_rp_done = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    /* OS_Word 12: write palette.  Block: +0 = logical colour, +1 = physical
     * colour, +2 = red, +3 = green, +4 = blue (nibbles).  Stores the 12-bit
     * colour word at 0x1B00+4*physical and map[logical] = physical. */
    uint32_t osw_wp_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_LDRB(2, 1, 0);          pc += 4;   /* logical */
    *c++ = A_LDRB(3, 1, 1);          pc += 4;   /* physical */
    *c++ = A_LDRB(4, 1, 2);          pc += 4;   /* red */
    *c++ = A_LDRB(5, 1, 3);          pc += 4;   /* green */
    *c++ = A_MOV_LSL(5, 5, 4);       pc += 4;
    *c++ = A_ORR_REG(4, 4, 5);       pc += 4;
    *c++ = A_LDRB(5, 1, 4);          pc += 4;   /* blue */
    *c++ = A_MOV_LSL(5, 5, 8);       pc += 4;
    *c++ = A_ORR_REG(4, 4, 5);       pc += 4;   /* colour word */
    *c++ = A_MOV_LSL(5, 3, 2);       pc += 4;
    *c++ = A_MOV_IMM(6, 0x1B);       pc += 4;
    *c++ = A_MOV_LSL(6, 6, 8);       pc += 4;   /* 0x1B00 palette */
    *c++ = A_ADD_REG(5, 6, 5);       pc += 4;
    *c++ = A_STR(4, 5, 0);           pc += 4;   /* palette[physical] = colour */
    *c++ = A_MOV_IMM(5, 0x1B);       pc += 4;
    *c++ = A_MOV_LSL(5, 5, 8);       pc += 4;
    *c++ = A_ADD_IMM(5, 5, 0x80);    pc += 4;   /* 0x1B80 logical map */
    *c++ = A_ADD_REG(5, 5, 2);       pc += 4;
    *c++ = A_STRB(3, 5, 0);          pc += 4;   /* map[logical] = physical */
    int i_osw_wp_done = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    uint32_t osw_done_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    int i_osw_exit = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    rom[i_osw_zero] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_osw_zero * 4, osw_zero_pc);
    rom[i_osw_wv] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_osw_wv * 4, osw_wv_pc);
    rom[i_osw_rp] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_osw_rp * 4, osw_rp_pc);
    rom[i_osw_wp] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_osw_wp * 4, osw_wp_pc);
    rom[i_osw_rt] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_osw_rt * 4, osw_rt_pc);
    rom[i_osw_wt] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_osw_wt * 4, osw_wt_pc);
    rom[i_osw_zero_done] = A_B(ROM_BASE_ADDR + (uint32_t)i_osw_zero_done * 4, osw_done_pc);
    rom[i_osw_wv_done] = A_B(ROM_BASE_ADDR + (uint32_t)i_osw_wv_done * 4, osw_done_pc);
    rom[i_osw_rp_done] = A_B(ROM_BASE_ADDR + (uint32_t)i_osw_rp_done * 4, osw_done_pc);
    rom[i_osw_wp_done] = A_B(ROM_BASE_ADDR + (uint32_t)i_osw_wp_done * 4, osw_done_pc);
    rom[i_osw_rt_done] = A_B(ROM_BASE_ADDR + (uint32_t)i_osw_rt_done * 4, osw_done_pc);
    rom[i_osw_wt_done] = A_B(ROM_BASE_ADDR + (uint32_t)i_osw_wt_done * 4, osw_done_pc);
    rom[i_osw_done0] = A_B(ROM_BASE_ADDR + (uint32_t)i_osw_done0 * 4, osw_done_pc);

    /* OS_ReadVduVariables: R0 = list of variables (-1 terminated), R1 = out. */
    uint32_t readvdu_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(3, 0x78);       pc += 4;
    *c++ = A_MOV_LSL(3, 3, 4);       pc += 4;
    uint32_t vdu_list_loop = pc;
    *c++ = A_LDR_POST(2, 0, 4);      pc += 4;
    *c++ = A_CMN_IMM(2, 1);          pc += 4;
    int i_rv_done = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_MOV_LSL(4, 2, 2);       pc += 4;
    *c++ = A_ADD_REG(4, 3, 4);       pc += 4;
    *c++ = A_LDR(4, 4, 0);           pc += 4;
    *c++ = A_STR_POST(4, 1, 4);      pc += 4;
    *c++ = A_B(pc, vdu_list_loop);   pc += 4;
    uint32_t rv_done_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    int i_rv_exit = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;
    rom[i_rv_done] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_rv_done * 4, rv_done_pc);

    uint32_t done_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_LDMIA(13, 0x47F0u);    pc += 4;
    *c++ = A_MOVS_PC_R14;           pc += 4;
    rom[i_osb_exit] = A_B(ROM_BASE_ADDR + (uint32_t)i_osb_exit * 4, done_pc);
    rom[i_osw_exit] = A_B(ROM_BASE_ADDR + (uint32_t)i_osw_exit * 4, done_pc);
    rom[i_rv_exit] = A_B(ROM_BASE_ADDR + (uint32_t)i_rv_exit * 4, done_pc);
    rom[i_find_canon] = A_BL(ROM_BASE_ADDR + (uint32_t)i_find_canon * 4, canon_pc);
    rom[i_fileinfo_canon] = A_BL(ROM_BASE_ADDR + (uint32_t)i_fileinfo_canon * 4, canon_pc);
    rom[i_canon_none] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_canon_none * 4, canon_none_pc);
    rom[i_canon_colon] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_canon_colon * 4, canon_colon_pc);
    rom[i_canon_dollar] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_canon_dollar * 4, canon_dollar_pc);
    rom[i_canon_dot] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_canon_dot * 4, canon_dot_pc);
    rom[i_fsc_select] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_fsc_select * 4, fsc_select_pc);
    rom[i_fsc_deselect] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_fsc_deselect * 4, fsc_deselect_pc);
    rom[i_fsc_readname] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_fsc_readname * 4, fsc_readname_pc);
    rom[i_fsc_done] = A_B(ROM_BASE_ADDR + (uint32_t)i_fsc_done * 4, done_pc);
    rom[i_fsc_free] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_fsc_free * 4, fsc_free_pc);
    rom[i_fsc_free_done] = A_B(ROM_BASE_ADDR + (uint32_t)i_fsc_free_done * 4, done_pc);
    rom[i_gbpb_csdone] = A_B(ROM_BASE_ADDR + (uint32_t)i_gbpb_csdone * 4, done_pc);
    rom[i_fsc_sel_no] = A_BGE(ROM_BASE_ADDR + (uint32_t)i_fsc_sel_no * 4, fsc_sel_none_pc);
    rom[i_fsc_sel_end] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_fsc_sel_end * 4, fsc_sel_end_pc);
    rom[i_fsc_sel_next] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_fsc_sel_next * 4, fsc_sel_next_pc);
    rom[i_fsc_sel_end2] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_fsc_sel_end2 * 4, fsc_sel_next_pc);
    rom[i_fsc_sel_ok] = A_B(ROM_BASE_ADDR + (uint32_t)i_fsc_sel_ok * 4, done_pc);
    rom[i_fsc_sel_fail] = A_B(ROM_BASE_ADDR + (uint32_t)i_fsc_sel_fail * 4, done_pc);
    rom[i_fsc_deselect_done] = A_B(ROM_BASE_ADDR + (uint32_t)i_fsc_deselect_done * 4, done_pc);
    rom[i_fsc_add] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_fsc_add * 4, fsc_add_pc);
    rom[i_fsc_remove] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_fsc_remove * 4, fsc_remove_pc);
    rom[i_fsc_add_full] = A_BGE(ROM_BASE_ADDR + (uint32_t)i_fsc_add_full * 4, fsc_add_fail_pc);
    rom[i_fsc_add_ok] = A_B(ROM_BASE_ADDR + (uint32_t)i_fsc_add_ok * 4, done_pc);
    rom[i_fsc_add_fail] = A_B(ROM_BASE_ADDR + (uint32_t)i_fsc_add_fail * 4, done_pc);
    rom[i_fsc_rem_fail0] = A_BGE(ROM_BASE_ADDR + (uint32_t)i_fsc_rem_fail0 * 4, fsc_rem_fail_pc);
    rom[i_fsc_rem_found] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_fsc_rem_found * 4, fsc_rem_found_pc);
    rom[i_fsc_rem_last] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_fsc_rem_last * 4, fsc_rem_done_pc);
    rom[i_fsc_rem_ok] = A_B(ROM_BASE_ADDR + (uint32_t)i_fsc_rem_ok * 4, done_pc);
    rom[i_fsc_rem_fail] = A_B(ROM_BASE_ADDR + (uint32_t)i_fsc_rem_fail * 4, done_pc);
    rom[i_fsc_rn_none0] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_fsc_rn_none0 * 4, fsc_rn_none_pc);
    rom[i_fsc_rn_none1] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_fsc_rn_none1 * 4, fsc_rn_none_pc);
    rom[i_fsc_rn_found] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_fsc_rn_found * 4, fsc_rn_found_pc);
    rom[i_fsc_rn_ok] = A_B(ROM_BASE_ADDR + (uint32_t)i_fsc_rn_ok * 4, done_pc);
    rom[i_fsc_rn_none_done] = A_B(ROM_BASE_ADDR + (uint32_t)i_fsc_rn_none_done * 4, done_pc);
    rom[i_gbpb_done] = A_B(ROM_BASE_ADDR + (uint32_t)i_gbpb_done * 4, gbpb_return_pc);
    rom[i_find_finish] = A_B(ROM_BASE_ADDR + (uint32_t)i_find_finish * 4, done_pc);
    rom[i_find_epilogue] = A_B(ROM_BASE_ADDR + (uint32_t)i_find_epilogue * 4, done_pc);
    rom[i_fileinfo_epilogue] = A_B(ROM_BASE_ADDR + (uint32_t)i_fileinfo_epilogue * 4, done_pc);
    rom[i_bget_finish] = A_B(ROM_BASE_ADDR + (uint32_t)i_bget_finish * 4, done_pc);
    rom[i_b_done_writec] = A_B(ROM_BASE_ADDR + (uint32_t)i_b_done_writec * 4, done_pc);
    rom[i_b_writes_done] = A_B(ROM_BASE_ADDR + (uint32_t)i_b_writes_done * 4, done_pc);
    rom[i_b_done_newline] = A_B(ROM_BASE_ADDR + (uint32_t)i_b_done_newline * 4, done_pc);
    rom[i_find_done] = A_B(ROM_BASE_ADDR + (uint32_t)i_find_done * 4, done_pc);
    rom[i_bget_done] = A_B(ROM_BASE_ADDR + (uint32_t)i_bget_done * 4, done_pc);
    rom[i_cli_finish] = A_B(ROM_BASE_ADDR + (uint32_t)i_cli_finish * 4, done_pc);
    rom[i_esc_0] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_esc_0 * 4, cli_no_special_pc);
    rom[i_esc_1] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_esc_1 * 4, cli_no_special_pc);
    rom[i_esc_2] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_esc_2 * 4, cli_no_special_pc);
    rom[i_esc_sp] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_esc_sp * 4, cli_no_special_pc);
    rom[i_esc_sk] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_esc_sk * 4, esc_word);
    rom[i_esc_o] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_esc_o * 4, cli_no_special_pc);
    rom[i_esc_on] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_esc_on * 4, esc_on_pc);
    rom[i_esc_of1] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_esc_of1 * 4, cli_no_special_pc);
    rom[i_esc_of2] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_esc_of2 * 4, cli_no_special_pc);
    rom[i_esc_done] = A_B(ROM_BASE_ADDR + (uint32_t)i_esc_done * 4, done_pc);
    rom[i_esc_ok] = A_B(ROM_BASE_ADDR + (uint32_t)i_esc_ok * 4, done_pc);
    rom[i_esc_fail] = A_B(ROM_BASE_ADDR + (uint32_t)i_esc_fail * 4, cli_no_special_pc);
    rom[ifx_fx_done_268] = A_B(ROM_BASE_ADDR + (uint32_t)ifx_fx_done_268 * 4, done_pc);
    rom[ifx_fx_nospec_272] = A_B(ROM_BASE_ADDR + (uint32_t)ifx_fx_nospec_272 * 4, cli_try_esc_pc);
    rom[i_cli_rnm_0] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_cli_rnm_0 * 4, cli_try_cdir_pc);
    rom[i_cli_rnm_1] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_cli_rnm_1 * 4, cli_try_cdir_pc);
    rom[i_cli_rnm_2] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_cli_rnm_2 * 4, cli_try_cdir_pc);
    rom[i_cli_rnm_3] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_cli_rnm_3 * 4, cli_try_cdir_pc);
    rom[i_cli_rnm_4] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_cli_rnm_4 * 4, cli_try_cdir_pc);
    rom[i_cli_rnm_5] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_cli_rnm_5 * 4, cli_try_cdir_pc);
    rom[i_cli_rnm_sp] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_cli_rnm_sp * 4, cli_try_cdir_pc);
    rom[i_cli_rnm_s1] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_cli_rnm_s1 * 4, cli_rnm_old);
    rom[i_cli_rnm_c1n] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_cli_rnm_c1n * 4, cli_rnm_c1e);
    rom[i_cli_rnm_c1s] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_cli_rnm_c1s * 4, cli_rnm_c1e);
    rom[i_cli_rnm_c1f] = A_BGE(ROM_BASE_ADDR + (uint32_t)i_cli_rnm_c1f * 4, cli_try_cdir_pc);
    rom[i_cli_rnm_nonew] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_cli_rnm_nonew * 4, cli_try_cdir_pc);
    rom[i_cli_rnm_s2e] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_cli_rnm_s2e * 4, cli_try_cdir_pc);
    rom[i_cli_rnm_s2s] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_cli_rnm_s2s * 4, cli_rnm_new);
    rom[i_cli_rnm_c2n] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_cli_rnm_c2n * 4, cli_rnm_c2e);
    rom[i_cli_rnm_c2s] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_cli_rnm_c2s * 4, cli_rnm_c2e);
    rom[i_cli_rnm_c2f] = A_BGE(ROM_BASE_ADDR + (uint32_t)i_cli_rnm_c2f * 4, cli_try_cdir_pc);
    rom[i_cli_rnm_call] = A_BL(ROM_BASE_ADDR + (uint32_t)i_cli_rnm_call * 4, adfs_rename_pc);
    rom[i_cli_rnm_done] = A_B(ROM_BASE_ADDR + (uint32_t)i_cli_rnm_done * 4, done_pc);
    rom[i_cli_cdir_0] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_cli_cdir_0 * 4, cli_try_rmv_pc);
    rom[i_cli_cdir_1] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_cli_cdir_1 * 4, cli_try_rmv_pc);
    rom[i_cli_cdir_2] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_cli_cdir_2 * 4, cli_try_rmv_pc);
    rom[i_cli_cdir_3] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_cli_cdir_3 * 4, cli_try_rmv_pc);
    rom[i_cli_cdir_sp] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_cli_cdir_sp * 4, cli_try_rmv_pc);
    rom[i_cli_cdir_s] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_cli_cdir_s * 4, cli_cdir_cp);
    rom[i_cli_cdir_cpn] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_cli_cdir_cpn * 4, cli_cdir_cpe);
    rom[i_cli_cdir_cps] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_cli_cdir_cps * 4, cli_cdir_cpe);
    rom[i_cli_cdir_cpf] = A_BGE(ROM_BASE_ADDR + (uint32_t)i_cli_cdir_cpf * 4, cli_try_rmv_pc);
    rom[i_cli_cdir_empty] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_cli_cdir_empty * 4, cli_try_rmv_pc);
    rom[i_cli_cdir_call] = A_BL(ROM_BASE_ADDR + (uint32_t)i_cli_cdir_call * 4, adfs_mkdir_pc);
    rom[i_cli_cdir_done] = A_B(ROM_BASE_ADDR + (uint32_t)i_cli_cdir_done * 4, done_pc);
    rom[i_cli_rmv_0] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_cli_rmv_0 * 4, cli_try_fx_pc);
    rom[i_cli_rmv_1] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_cli_rmv_1 * 4, cli_try_fx_pc);
    rom[i_cli_rmv_2] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_cli_rmv_2 * 4, cli_try_fx_pc);
    rom[i_cli_rmv_3] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_cli_rmv_3 * 4, cli_try_fx_pc);
    rom[i_cli_rmv_4] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_cli_rmv_4 * 4, cli_try_fx_pc);
    rom[i_cli_rmv_5] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_cli_rmv_5 * 4, cli_try_fx_pc);
    rom[i_cli_rmv_sp] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_cli_rmv_sp * 4, cli_try_fx_pc);
    rom[i_cli_rmv_s] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_cli_rmv_s * 4, cli_rmv_cp);
    rom[i_cli_rmv_cpn] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_cli_rmv_cpn * 4, cli_rmv_cpe);
    rom[i_cli_rmv_cps] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_cli_rmv_cps * 4, cli_rmv_cpe);
    rom[i_cli_rmv_cpf] = A_BGE(ROM_BASE_ADDR + (uint32_t)i_cli_rmv_cpf * 4, cli_try_fx_pc);
    rom[i_cli_rmv_empty] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_cli_rmv_empty * 4, cli_try_fx_pc);
    rom[i_cli_rmv_call] = A_BL(ROM_BASE_ADDR + (uint32_t)i_cli_rmv_call * 4, adfs_delete_pc);
    rom[i_cli_rmv_done] = A_B(ROM_BASE_ADDR + (uint32_t)i_cli_rmv_done * 4, done_pc);
    rom[i_rsi_reason] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_rsi_reason * 4, rsi_zero_pc);
    rom[i_rsi_bad] = A_BGE(ROM_BASE_ADDR + (uint32_t)i_rsi_bad * 4, rsi_zero_pc);
    rom[i_rsi_ret] = A_B(ROM_BASE_ADDR + (uint32_t)i_rsi_ret * 4, done_pc);
    rom[i_rsi_ret2] = A_B(ROM_BASE_ADDR + (uint32_t)i_rsi_ret2 * 4, done_pc);
    rom[i_swi_readc] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_swi_readc * 4, readc_pc);
    rom[i_swi_readesc] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_swi_readesc * 4, readesc_pc);
    rom[i_swi_intoff] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_swi_intoff * 4, intoff_pc);
    rom[i_swi_inton] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_swi_inton * 4, inton_pc);
    rom[i_swi_claim] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_swi_claim * 4, claim_pc);
    rom[i_swi_release] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_swi_release * 4, release_pc);
    rom[i_swi_addvec] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_swi_addvec * 4, addvec_pc);
    rom[i_swi_cenv] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_swi_cenv * 4, changeenv_pc);
    rom[i_swi_ca] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_swi_ca * 4, ca_single_pc);
    rom[i_swi_ce] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_swi_ce * 4, ca_every_pc);
    rom[i_swi_rt] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_swi_rt * 4, removetick_pc);
    rom[i_ca_go] = A_B(ROM_BASE_ADDR + (uint32_t)i_ca_go * 4, callafter_pc);
    rom[i_ca_go2] = A_B(ROM_BASE_ADDR + (uint32_t)i_ca_go2 * 4, callafter_pc);
    rom[i_tc_once] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_tc_once * 4, tc_once_pc);
    rom[i_tc_call] = A_B(ROM_BASE_ADDR + (uint32_t)i_tc_call * 4, tc_call_pc);
    rom[i_rt_m0] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_rt_m0 * 4, rt_next_pc);
    rom[i_rt_hit] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_rt_hit * 4, rt_hit_pc);
    rom[i_rt_full] = A_BLT(ROM_BASE_ADDR + (uint32_t)i_rt_full * 4, rt_scan);
    rom[i_rt_done] = A_B(ROM_BASE_ADDR + (uint32_t)i_rt_done * 4, done_pc);
    rom[i_rt_done2] = A_B(ROM_BASE_ADDR + (uint32_t)i_rt_done2 * 4, done_pc);
    rom[i_re_noh] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_re_noh * 4, re_skip_pc);
    rom[i_a06_hdlr] = err_handler_pc;
    rom[i_b07_stub] = ca_stub_pc;
    rom[i_b07_ce] = ce_stub_pc;
    rom[i_a06_es] = esc_stub_pc;
    rom[i_a06_escd] = A_BL(ROM_BASE_ADDR + (uint32_t)i_a06_escd * 4, esc_dispatch_pc);
    rom[i_sup_escd] = A_BL(ROM_BASE_ADDR + (uint32_t)i_sup_escd * 4, esc_dispatch_pc);
    rom[i_esc_none] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_esc_none * 4, esc_done_pc);
    rom[i_a02_rw] = A_BL(ROM_BASE_ADDR + (uint32_t)i_a02_rw * 4, relocate_ws_pc);
    rom[i_a06_raise] = A_BL(ROM_BASE_ADDR + (uint32_t)i_a06_raise * 4, raise_err_pc);
    rom[i_rc_tick] = A_BL(ROM_BASE_ADDR + (uint32_t)i_rc_tick * 4, tick_check_pc);
    rom[i_readesc_done] = A_B(ROM_BASE_ADDR + (uint32_t)i_readesc_done * 4, done_pc);
    rom[i_intoff_done] = A_B(ROM_BASE_ADDR + (uint32_t)i_intoff_done * 4, done_pc);
    rom[i_inton_done] = A_B(ROM_BASE_ADDR + (uint32_t)i_inton_done * 4, done_pc);
    rom[i_cl_bad] = A_BGE(ROM_BASE_ADDR + (uint32_t)i_cl_bad * 4, cl_fail_pc);
    rom[i_cl_taken] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_cl_taken * 4, cl_fail_pc);
    rom[i_cl_done] = A_B(ROM_BASE_ADDR + (uint32_t)i_cl_done * 4, done_pc);
    rom[i_cl_fail_done] = A_B(ROM_BASE_ADDR + (uint32_t)i_cl_fail_done * 4, done_pc);
    rom[i_rl_bad] = A_BGE(ROM_BASE_ADDR + (uint32_t)i_rl_bad * 4, rl_fail_pc);
    rom[i_rl_free] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_rl_free * 4, rl_fail_pc);
    rom[i_rl_mismatch] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_rl_mismatch * 4, rl_fail_pc);
    rom[i_rl_done] = A_B(ROM_BASE_ADDR + (uint32_t)i_rl_done * 4, done_pc);
    rom[i_rl_fail_done] = A_B(ROM_BASE_ADDR + (uint32_t)i_rl_fail_done * 4, done_pc);
    rom[i_av_bad] = A_BGE(ROM_BASE_ADDR + (uint32_t)i_av_bad * 4, av_fail_pc);
    rom[i_av_done] = A_B(ROM_BASE_ADDR + (uint32_t)i_av_done * 4, done_pc);
    rom[i_av_fail_done] = A_B(ROM_BASE_ADDR + (uint32_t)i_av_fail_done * 4, done_pc);
    rom[i_ce_bad] = A_BGE(ROM_BASE_ADDR + (uint32_t)i_ce_bad * 4, ce_bad_pc);
    rom[i_ce_r1r] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_ce_r1r * 4, ce_r1_read_pc);
    rom[i_ce_r2] = A_B(ROM_BASE_ADDR + (uint32_t)i_ce_r2 * 4, ce_r2_pc);
    rom[i_ce_r2r] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_ce_r2r * 4, ce_r2_read_pc);
    rom[i_ce_r3] = A_B(ROM_BASE_ADDR + (uint32_t)i_ce_r3 * 4, ce_r3_pc);
    rom[i_ce_r3r] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_ce_r3r * 4, ce_r3_read_pc);
    rom[i_ce_done] = A_B(ROM_BASE_ADDR + (uint32_t)i_ce_done * 4, done_pc);
    rom[i_ce_done2] = A_B(ROM_BASE_ADDR + (uint32_t)i_ce_done2 * 4, done_pc);
    rom[i_ce_exit] = A_B(ROM_BASE_ADDR + (uint32_t)i_ce_exit * 4, done_pc);
    rom[i_ca_found] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_ca_found * 4, ca_found_pc);
    rom[i_ca_full] = A_BLT(ROM_BASE_ADDR + (uint32_t)i_ca_full * 4, ca_scan);
    rom[i_ca_done] = A_B(ROM_BASE_ADDR + (uint32_t)i_ca_done * 4, done_pc);
    rom[i_ca_done2] = A_B(ROM_BASE_ADDR + (uint32_t)i_ca_done2 * 4, done_pc);
    rom[i_tc_done] = A_BGE(ROM_BASE_ADDR + (uint32_t)i_tc_done * 4, tc_done_pc);
    rom[i_tc_next0] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_tc_next0 * 4, tc_next);
    rom[i_tc_later] = A_BLT(ROM_BASE_ADDR + (uint32_t)i_tc_later * 4, tc_next);
    rom[i_kb_feed_0] = A_BL(ROM_BASE_ADDR + (uint32_t)i_kb_feed_0 * 4, key_feed_pc);
    rom[i_kb_feed_1] = A_BL(ROM_BASE_ADDR + (uint32_t)i_kb_feed_1 * 4, key_feed_pc);
    rom[i_kb_feed_2] = A_BL(ROM_BASE_ADDR + (uint32_t)i_kb_feed_2 * 4, key_feed_pc);
    rom[i_kb_feed_3] = A_BL(ROM_BASE_ADDR + (uint32_t)i_kb_feed_3 * 4, key_feed_pc);
    rom[i_kb_feed_4] = A_BL(ROM_BASE_ADDR + (uint32_t)i_kb_feed_4 * 4, key_feed_pc);
    rom[i_kb_feed_5] = A_BL(ROM_BASE_ADDR + (uint32_t)i_kb_feed_5 * 4, key_feed_pc);
    rom[i_kb_feed_6] = A_BL(ROM_BASE_ADDR + (uint32_t)i_kb_feed_6 * 4, key_feed_pc);
    rom[i_kb_feed_7] = A_BL(ROM_BASE_ADDR + (uint32_t)i_kb_feed_7 * 4, key_feed_pc);
    rom[i_kb_feed_8] = A_BL(ROM_BASE_ADDR + (uint32_t)i_kb_feed_8 * 4, key_feed_pc);
    rom[i_kb_feed_9] = A_BL(ROM_BASE_ADDR + (uint32_t)i_kb_feed_9 * 4, key_feed_pc);
    rom[i_kb_feed_10] = A_BL(ROM_BASE_ADDR + (uint32_t)i_kb_feed_10 * 4, key_feed_pc);
    rom[i_kb_feed_11] = A_BL(ROM_BASE_ADDR + (uint32_t)i_kb_feed_11 * 4, key_feed_pc);
    rom[i_kb_feed_12] = A_BL(ROM_BASE_ADDR + (uint32_t)i_kb_feed_12 * 4, key_feed_pc);
    rom[i_kb_feed_13] = A_BL(ROM_BASE_ADDR + (uint32_t)i_kb_feed_13 * 4, key_feed_pc);
    rom[i_rc_none] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_rc_none * 4, rc_none_pc);
    rom[i_rc_done] = A_B(ROM_BASE_ADDR + (uint32_t)i_rc_done * 4, done_pc);
    rom[i_swi_notwi] = A_BLT(ROM_BASE_ADDR + (uint32_t)i_swi_notwi * 4, swi_wi_ok_pc);
    rom[i_swi_notwi2] = A_BGE(ROM_BASE_ADDR + (uint32_t)i_swi_notwi2 * 4, swi_wi_ok_pc);
    rom[i_swi_wid] = A_B(ROM_BASE_ADDR + (uint32_t)i_swi_wid * 4, done_pc);
    rom[i_rn_ret] = A_B(ROM_BASE_ADDR + (uint32_t)i_rn_ret * 4, done_pc);
    rom[i_cli_t1] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_cli_t1 * 4, cli_try_map_pc);
    rom[i_cli_t2] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_cli_t2 * 4, cli_try_map_pc);
    rom[i_cli_t3] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_cli_t3 * 4, cli_try_map_pc);
    rom[i_cli_t4] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_cli_t4 * 4, cli_try_map_pc);
    rom[i_cli_t5] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_cli_t5 * 4, cli_free_pc);
    rom[i_cli_t6] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_cli_t6 * 4, cli_free_pc);
    rom[i_cli_t7] = A_B(ROM_BASE_ADDR + (uint32_t)i_cli_t7 * 4, cli_try_map_pc);
    rom[i_cli_t8] = A_B(ROM_BASE_ADDR + (uint32_t)i_cli_t8 * 4, done_pc);
    rom[i_cli_t9] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_cli_t9 * 4, cli_try_ex_pc);
    rom[i_cli_t10] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_cli_t10 * 4, cli_try_ex_pc);
    rom[i_cli_t11] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_cli_t11 * 4, cli_try_ex_pc);
    rom[i_cli_t12] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_cli_t12 * 4, cli_map_pc);
    rom[i_cli_t13] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_cli_t13 * 4, cli_map_pc);
    rom[i_cli_t14] = A_B(ROM_BASE_ADDR + (uint32_t)i_cli_t14 * 4, cli_no_special_pc);
    rom[i_cli_dend1] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_cli_dend1 * 4, cli_desktop_pc);
    rom[i_cli_dend2] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_cli_dend2 * 4, cli_desktop_pc);
    rom[i_cli_desk_done] = A_B(ROM_BASE_ADDR + (uint32_t)i_cli_desk_done * 4, done_pc);
    {
        uint32_t hits[4] = { cli_set_pc, cli_noop_pc, cli_noop_pc, cli_error_pc };
        for (int g = 0; g < 4; g++) {
            uint32_t nxt = (g == 3) ? cli_free_start : g_next[g];
            for (int k = 0; k < 9; k++)
                if (i_g_skip[g][k])
                    rom[i_g_skip[g][k]] = (k == 8 ? A_B : A_BNE)(ROM_BASE_ADDR + (uint32_t)i_g_skip[g][k] * 4, nxt);
            rom[i_g_hit[g][0]] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_g_hit[g][0] * 4, hits[g]);
            rom[i_g_hit[g][1]] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_g_hit[g][1] * 4, hits[g]);
        }
        for (int k = 0; k < 8; k++)
            rom[i_cli_dskip[k]] = (k == 7 ? A_B : A_BNE)(ROM_BASE_ADDR + (uint32_t)i_cli_dskip[k] * 4, cli_g_start);
    }
    rom[i_noop_done] = A_B(ROM_BASE_ADDR + (uint32_t)i_noop_done * 4, done_pc);
    rom[i_err_done] = A_B(ROM_BASE_ADDR + (uint32_t)i_err_done * 4, done_pc);
    rom[i_cli_star] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_cli_star * 4, cli_after_star);
    rom[i_cli_star + 1] = A_B(ROM_BASE_ADDR + (uint32_t)(i_cli_star + 1) * 4, cli_matcher_start);
    rom[i_cli_t15] = A_B(ROM_BASE_ADDR + (uint32_t)i_cli_t15 * 4, done_pc);
    rom[i_cli_e1] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_cli_e1 * 4, cli_try_rename_pc);
    rom[i_cli_e2] = A_BNE(ROM_BASE_ADDR + (uint32_t)i_cli_e2 * 4, cli_try_rename_pc);
    rom[i_cli_e3] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_cli_e3 * 4, cli_map_pc);
    rom[i_cli_e4] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_cli_e4 * 4, cli_map_pc);
    rom[i_cli_e5] = A_B(ROM_BASE_ADDR + (uint32_t)i_cli_e5 * 4, cli_try_rename_pc);
    rom[i_cli_not_done] = A_B(ROM_BASE_ADDR + (uint32_t)i_cli_not_done * 4, done_pc);
    rom[i_fileinfo_finish] = A_B(ROM_BASE_ADDR + (uint32_t)i_fileinfo_finish * 4, done_pc);
    rom[i_fileinfo_done] = A_B(ROM_BASE_ADDR + (uint32_t)i_fileinfo_done * 4, done_pc);
    rom[i_args_extent] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_args_extent * 4, args_extent_pc);
    rom[i_args_ptr] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_args_ptr * 4, args_ptr_pc);
    rom[i_args_set] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_args_set * 4, args_set_pc);
    rom[i_args_done2] = A_B(ROM_BASE_ADDR + (uint32_t)i_args_done2 * 4, done_pc);
    rom[i_args_done3] = A_B(ROM_BASE_ADDR + (uint32_t)i_args_done3 * 4, done_pc);
    rom[i_args_done4] = A_B(ROM_BASE_ADDR + (uint32_t)i_args_done4 * 4, done_pc);
    rom[i_args_bad0] = A_BLT(ROM_BASE_ADDR + (uint32_t)i_args_bad0 * 4, args_bad_pc);
    rom[i_args_bad1] = A_BGE(ROM_BASE_ADDR + (uint32_t)i_args_bad1 * 4, args_bad_pc);
    rom[i_args_bad] = A_B(ROM_BASE_ADDR + (uint32_t)i_args_bad * 4, args_bad_pc);
    rom[i_args_bad_done] = A_B(ROM_BASE_ADDR + (uint32_t)i_args_bad_done * 4, done_pc);
    rom[i_gbpb_none_done] = A_B(ROM_BASE_ADDR + (uint32_t)i_gbpb_none_done * 4, gbpb_return_pc);
    rom[i_gbpb_bad_done] = A_B(ROM_BASE_ADDR + (uint32_t)i_gbpb_bad_done * 4, done_pc);
    rom[i_dir_done_branch] = A_B(ROM_BASE_ADDR + (uint32_t)i_dir_done_branch * 4, done_pc);
    rom[i_swi_fs] = A_B(ROM_BASE_ADDR + (uint32_t)i_swi_fs * 4, fs_dispatch_pc);
    rom[i_swi_unknown_done] = A_B(ROM_BASE_ADDR + (uint32_t)i_swi_unknown_done * 4, done_pc);
    rom[i_mod_done] = A_B(ROM_BASE_ADDR + (uint32_t)i_mod_done * 4, done_pc);
    rom[i_mod_ok] = A_B(ROM_BASE_ADDR + (uint32_t)i_mod_ok * 4, done_pc);
    rom[i_mod_fail] = A_B(ROM_BASE_ADDR + (uint32_t)i_mod_fail * 4, done_pc);
    rom[i_mod_free_done] = A_B(ROM_BASE_ADDR + (uint32_t)i_mod_free_done * 4, done_pc);
    rom[i_tick_done] = A_B(ROM_BASE_ADDR + (uint32_t)i_tick_done * 4, done_pc);
    rom[i_generr_done] = A_B(ROM_BASE_ADDR + (uint32_t)i_generr_done * 4, done_pc);
    rom[i_exit_none] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_exit_none * 4, exit_none_pc);
    rom[i_af_ok_done] = A_B(ROM_BASE_ADDR + (uint32_t)i_af_ok_done * 4, done_pc);
    rom[i_af_fail_done] = A_B(ROM_BASE_ADDR + (uint32_t)i_af_fail_done * 4, done_pc);
    rom[i_ab_done] = A_B(ROM_BASE_ADDR + (uint32_t)i_ab_done * 4, done_pc);
    rom[i_ab_eof_done] = A_B(ROM_BASE_ADDR + (uint32_t)i_ab_eof_done * 4, done_pc);
    rom[i_afl_ok] = A_B(ROM_BASE_ADDR + (uint32_t)i_afl_ok * 4, done_pc);
    rom[i_afl_fail_done] = A_B(ROM_BASE_ADDR + (uint32_t)i_afl_fail_done * 4, done_pc);
    rom[i_ag_ok_done] = A_B(ROM_BASE_ADDR + (uint32_t)i_ag_ok_done * 4, ag_return_pc);
    rom[i_adi_done_b] = A_B(ROM_BASE_ADDR + (uint32_t)i_adi_done_b * 4, gbpb_return_pc);
    rom[i_adi_zero_b] = A_B(ROM_BASE_ADDR + (uint32_t)i_adi_zero_b * 4, done_pc);
    rom[i_adi_bad_b] = A_B(ROM_BASE_ADDR + (uint32_t)i_adi_bad_b * 4, done_pc);
    rom[i_ag_fail_done] = A_B(ROM_BASE_ADDR + (uint32_t)i_ag_fail_done * 4, done_pc);
    rom[i_adfsd_done] = A_B(ROM_BASE_ADDR + (uint32_t)i_adfsd_done * 4, done_pc);
    rom[i_adfsd_bad_done] = A_B(ROM_BASE_ADDR + (uint32_t)i_adfsd_bad_done * 4, done_pc);
    rom[i_bput_done] = A_B(ROM_BASE_ADDR + (uint32_t)i_bput_done * 4, done_pc);
    rom[i_bput_bad_done] = A_B(ROM_BASE_ADDR + (uint32_t)i_bput_bad_done * 4, done_pc);
    rom[i_fs_none_done] = A_B(ROM_BASE_ADDR + (uint32_t)i_fs_none_done * 4, done_pc);
    rom[i_ram_canon] = A_BL(ROM_BASE_ADDR + (uint32_t)i_ram_canon * 4, canon_pc);
    rom[i_ram_ok] = A_B(ROM_BASE_ADDR + (uint32_t)i_ram_ok * 4, done_pc);
    rom[i_ram_none_done] = A_B(ROM_BASE_ADDR + (uint32_t)i_ram_none_done * 4, done_pc);
    rom[i_ram_meta_done] = A_B(ROM_BASE_ADDR + (uint32_t)i_ram_meta_done * 4, done_pc);
    rom[i_ram_save_done] = A_B(ROM_BASE_ADDR + (uint32_t)i_ram_save_done * 4, done_pc);
    rom[i_ram_delete_done] = A_B(ROM_BASE_ADDR + (uint32_t)i_ram_delete_done * 4, done_pc);
    rom[i_wn_finish] = A_B(ROM_BASE_ADDR + (uint32_t)i_wn_finish * 4, done_pc);
    rom[i_rv_ok] = A_B(ROM_BASE_ADDR + (uint32_t)i_rv_ok * 4, done_pc);
    rom[i_rv_none_done] = A_B(ROM_BASE_ADDR + (uint32_t)i_rv_none_done * 4, done_pc);
    rom[i_sv_ok] = A_B(ROM_BASE_ADDR + (uint32_t)i_sv_ok * 4, done_pc);
    rom[i_sv_full] = A_BGE(ROM_BASE_ADDR + (uint32_t)i_sv_full * 4, done_pc);
    rom[i_sv_full_done] = A_B(ROM_BASE_ADDR + (uint32_t)i_sv_full_done * 4, done_pc);

    /* IRQ handler: count the interrupt, ack timer 0 and leave IRQ A masked.
     * It is called as a subroutine from Stage 5, so MOVS pc,r14 returns to
     * the caller; the copied IRQ vector still points here for completeness. */
    uint32_t irq_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(2, 0x3a0); pc += 4;
    *c++ = A_LDR(1, 2, 0); pc += 4;
    *c++ = A_ADD_IMM(1, 1, 1); pc += 4;
    *c++ = A_STR(1, 2, 0); pc += 4;   /* monotonic ticks */
    *c++ = A_MOV_IMM(2, 0x5c); pc += 4;
    *c++ = A_LDR(1, 2, 0); pc += 4;
    *c++ = A_ADD_IMM(1, 1, 1); pc += 4;
    *c++ = A_STR(1, 2, 0); pc += 4;
    *c++ = A_MOV_IMM(12, R2_IOC_BASE); pc += 4;
    *c++ = A_LDRB(1, 12, 0x24); pc += 4;             /* IRQ request B */
    *c++ = A_TST_IMM(1, 0x80); pc += 4;              /* KART Rx full */
    int i_irq_timer = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_LDRB(0, 12, 4); pc += 4;                /* KART data */
    *c++ = A_MOV_IMM(2, 0xB80); pc += 4;
    *c++ = A_STR(0, 2, 0); pc += 4;                  /* key byte */
    *c++ = A_MOV_IMM(2, 0xB90); pc += 4;
    *c++ = A_LDR(1, 2, 0); pc += 4;
    *c++ = A_ADD_IMM(1, 1, 1); pc += 4;
    *c++ = A_STR(1, 2, 0); pc += 4;                  /* KART IRQ count */
    *c++ = A_STMDB(13, 0x4000u); pc += 4;           /* preserve handler lr */
    *c++ = A_BL(pc, key_feed_pc); pc += 4;           /* translate and buffer */
    *c++ = A_LDMIA(13, 0x4000u); pc += 4;
    uint32_t irq_timer_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    rom[i_irq_timer] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_irq_timer * 4, irq_timer_pc);
    *c++ = A_MOV_IMM(1, 0x20); pc += 4;
    *c++ = A_STRB(1, 12, 0x14); pc += 4;             /* ack IRQ A timer 0 */
    *c++ = A_MOV_IMM(1, 0); pc += 4;
    *c++ = A_STRB(1, 12, 0x18); pc += 4;             /* disable IRQ A */
    *c++ = A_MOVS_PC_R14; pc += 4;

    rom[i_s5_psr_lit] = ((usr_pc - 4) & 0x03FFFFFCu) | (3u << 26); /* I/F set, USR */
    rom[i_vec08_lit] = A_B(0x08u, swi_pc);
    rom[i_vec0c_lit] = A_B(0x0cu, swi_pc);
    rom[i_vec18_lit] = A_B(0x18u, irq_pc);
    rom[i_vec1c_lit] = A_B(0x1cu, irq_pc);

    /* The vector table is copied to logical RAM by Stage 2.  Patch its SWI
     * and IRQ slots here so the copy installs the Stage 5 handlers. */
    /* SOPHIE's ARM26 model uses SWI=0x08 and IRQ=0x18; real ARM/Arculator
     * use SWI=0x0c and IRQ=0x1c.  Populate both pairs so the same ROM boots
     * in either emulator. */
    rom[2] = A_B(0x00000008u, swi_pc);
    rom[3] = A_B(0x0000000cu, swi_pc);
    rom[6] = A_B(0x00000018u, irq_pc);
    rom[7] = A_B(0x0000001cu, irq_pc);
    rom[i_irq_call] = A_BL(ROM_BASE_ADDR + (uint32_t)i_irq_call * 4, irq_pc);

    for (unsigned i = 0; i < sizeof r300_vidc_table / sizeof r300_vidc_table[0]; i++)
        rom[R2_VIDEO_TABLE_OFF / 4 + i] = r300_vidc_table[i];
    for (unsigned i = 0; i < sizeof r2_blank_table / sizeof r2_blank_table[0]; i++)
        rom[R2_FILL_TABLE_OFF / 4 + i] = r2_blank_table[i];

    uint8_t *rombytes = (uint8_t *)rom;
    for (unsigned i = 0; i < sizeof r2_font; i++)
        rombytes[R2_FONT_OFF + i] = ((const uint8_t *)r2_font)[i];
    for (unsigned i = 0; i <= strlen(banner); i++)
        rombytes[R2_BANNER_OFF + i] = (uint8_t)banner[i];
    for (unsigned i = 0; i < sizeof r2_module_title; i++)
        rombytes[R2_MODULE_TITLE_OFF + i] = r2_module_title[i];
    for (unsigned i = 0; i < sizeof r2_module2_title; i++)
        rombytes[R2_MODULE2_TITLE_OFF + i] = r2_module2_title[i];
    for (unsigned i = 0; i < sizeof r2_module3_title; i++)
        rombytes[R2_MODULE3_TITLE_OFF + i] = r2_module3_title[i];
    for (unsigned i = 0; i < sizeof r2_module4_title; i++)
        rombytes[R2_MODULE4_TITLE_OFF + i] = r2_module4_title[i];
    for (unsigned i = 0; i < sizeof r2_module_msg; i++)
        rombytes[R2_MODULE_MSG_OFF + i] = r2_module_msg[i];
    for (unsigned i = 0; i < sizeof r2_module2_msg; i++)
        rombytes[R2_MODULE2_MSG_OFF + i] = r2_module2_msg[i];
    for (unsigned i = 0; i < sizeof r2_module3_msg; i++)
        rombytes[R2_MODULE3_MSG_OFF + i] = r2_module3_msg[i];
    for (unsigned i = 0; i < sizeof r2_module4_msg; i++)
        rombytes[R2_MODULE4_MSG_OFF + i] = r2_module4_msg[i];
    for (unsigned i = 0; i < sizeof r2_module4_cmd_name; i++)
        rombytes[R2_MODULE4_CMD_NAME_OFF + i] = r2_module4_cmd_name[i];
    for (unsigned i = 0; i < sizeof r2_module4_cmd_msg; i++)
        rombytes[R2_MODULE4_CMD_MSG_OFF + i] = r2_module4_cmd_msg[i];
    for (unsigned i = 0; i < sizeof r2_resource1_name; i++)
        rombytes[R2_RESOURCE1_NAME_OFF + i] = r2_resource1_name[i];
    for (unsigned i = 0; i < sizeof r2_resource1_data; i++)
        rombytes[R2_RESOURCE1_DATA_OFF + i] = r2_resource1_data[i];
    for (unsigned i = 0; i < sizeof r2_resource2_name; i++)
        rombytes[R2_RESOURCE2_NAME_OFF + i] = r2_resource2_name[i];
    for (unsigned i = 0; i < sizeof r2_resource2_data; i++)
        rombytes[R2_RESOURCE2_DATA_OFF + i] = r2_resource2_data[i];

    /* R200-A02 stage 1: workspace descriptor table, 3-word entries
     * { addr, value, flags } (flags bit 0 = relocate ROM pointer to the
     * physical DRAM copy).  0x564 is deliberately NOT set here - the RMA
     * module chain (stage 2) owns it. */
    {
        unsigned wd = R2_WS_DESC_OFF / 4;
        rom[wd + 0] = 0x68;                          /* module count = 0 */
        rom[wd + 1] = 0;
        rom[wd + 2] = 0;
        rom[wd + 3] = 0x020001B8u;                   /* physical marker cell */
        rom[wd + 4] = ROM_BASE_ADDR + R2_BANNER_OFF; /* ROM pointer ... */
        rom[wd + 5] = 1;                             /* ... relocate flag */
        rom[wd + 6] = 0xFFFFFFFFu;                   /* terminator */
        rom[wd + 7] = 0;
        rom[wd + 8] = 0;
    }

    unsigned rt = R2_RESOURCE_TABLE_OFF / 4;
    rom[rt + 0] = ROM_BASE_ADDR + R2_RESOURCE1_NAME_OFF;
    rom[rt + 1] = ROM_BASE_ADDR + R2_RESOURCE1_DATA_OFF;
    rom[rt + 2] = (uint32_t)sizeof r2_resource1_data - 1;
    rom[rt + 3] = ROM_BASE_ADDR + R2_RESOURCE2_NAME_OFF;
    rom[rt + 4] = ROM_BASE_ADDR + R2_RESOURCE2_DATA_OFF;
    rom[rt + 5] = (uint32_t)sizeof r2_resource2_data - 1;
    rom[rt + 6] = 0;

    unsigned mh0 = R2_MODULE_OFF / 4;
    unsigned mh1 = R2_MODULE2_OFF / 4;
    unsigned mh2 = R2_MODULE3_OFF / 4;
    unsigned mh3 = R2_MODULE4_OFF / 4;
    rom[mh0 + 0] = ROM_BASE_ADDR + R2_MODULE2_OFF;       /* next */
    rom[mh0 + 2] = module_init_pc[0];                   /* init entry */
    rom[mh0 + 5] = ROM_BASE_ADDR + R2_MODULE_TITLE_OFF; /* title */
    rom[mh1 + 0] = ROM_BASE_ADDR + R2_MODULE3_OFF;
    rom[mh1 + 2] = module_init_pc[1];
    rom[mh1 + 5] = ROM_BASE_ADDR + R2_MODULE2_TITLE_OFF;
    rom[mh2 + 0] = ROM_BASE_ADDR + R2_MODULE4_OFF;
    rom[mh2 + 2] = module_init_pc[2];
    rom[mh2 + 5] = ROM_BASE_ADDR + R2_MODULE3_TITLE_OFF;
    rom[mh3 + 0] = 0;
    rom[mh3 + 2] = module_init_pc[3];
    rom[mh3 + 5] = ROM_BASE_ADDR + R2_MODULE4_TITLE_OFF;
    rom[mh3 + 7] = ROM_BASE_ADDR + R2_MODULE4_CMD_TABLE_OFF;

    unsigned ct = R2_MODULE4_CMD_TABLE_OFF / 4;
    rom[ct + 0] = ROM_BASE_ADDR + R2_MODULE4_CMD_NAME_OFF;
    rom[ct + 1] = module_code_off("resources handler", command_handler_pc);
    rom[ct + 2] = 0;
    rom[ct + 3] = ROM_BASE_ADDR + R2_MODULE4_CMD2_NAME_OFF;
    rom[ct + 4] = module_code_off("mounts handler", mounts_handler_pc);
    rom[ct + 5] = 0;
    rom[ct + 6] = ROM_BASE_ADDR + R2_MODULE4_CMD3_NAME_OFF;
    rom[ct + 7] = module_code_off("cat handler", cat_handler_pc);
    rom[ct + 8] = 0;
    rom[ct + 9] = ROM_BASE_ADDR + R2_CMD4_NAME_OFF;
    rom[ct + 10] = module_code_off("help handler", help_handler_pc);
    rom[ct + 11] = 0;
    rom[ct + 12] = 0;

    unsigned ctr = R2_MODULE4_CMD_RAM_TABLE_OFF / 4;
    rom[ctr + 0] = ROM_BASE_ADDR + R2_MODULE4_CMD_NAME_OFF;
    rom[ctr + 1] = module_code_off("resources handler", command_handler_pc);
    rom[ctr + 2] = 0;
    rom[ctr + 3] = ROM_BASE_ADDR + R2_MODULE4_CMD2_NAME_OFF;
    rom[ctr + 4] = module_code_off("mounts handler", mounts_handler_pc);
    rom[ctr + 5] = 0;
    rom[ctr + 6] = ROM_BASE_ADDR + R2_MODULE4_CMD3_NAME_OFF;
    rom[ctr + 7] = module_code_off("cat handler", cat_handler_pc);
    rom[ctr + 8] = 0;
    rom[ctr + 9] = ROM_BASE_ADDR + R2_CMD4_NAME_OFF;
    rom[ctr + 10] = module_code_off("help handler", help_handler_pc);
    rom[ctr + 11] = 0;
    rom[ctr + 12] = 0;

    check_rom_handler("writec", writec_pc);
    check_rom_handler("writes", writes_pc);
    check_rom_handler("newline", newline_pc);
    check_rom_handler("cli", cli_pc);
    check_rom_handler("fileinfo", fileinfo_pc);
    check_rom_handler("args", args_pc);
    check_rom_handler("bget", bget_pc);
    check_rom_handler("gbpb", gbpb_pc);
    check_rom_handler("find", find_pc);
    check_rom_handler("fsc", fsc_pc);
    check_rom_handler("module", module_pc);
    check_rom_handler("readvar", readvar_pc);
    check_rom_handler("setvar", setvar_pc);
    check_rom_handler("tick", tick_pc);
    check_rom_handler("readnum", readnum_pc);
    check_rom_handler("cli_desktop", cli_desktop_pc);
    check_rom_handler("cli_set", cli_set_pc);
    check_rom_handler("cli_noop", cli_noop_pc);
    check_rom_handler("cli_error", cli_error_pc);
    check_rom_handler("writen", writen_pc);
    check_rom_handler("bput", bput_pc);
    check_rom_handler("generr", generr_pc);
    check_rom_handler("exit", exit_pc);
    check_rom_handler("ramfind", ramfind_pc);
    check_rom_handler("ramfile", ramfile_pc);
    check_rom_handler("adfs_dir", adfs_dir_pc);
    check_rom_handler("adfs_find", adfs_find_pc);
    check_rom_handler("adfs_file", adfs_file_pc);
    check_rom_handler("adfs_gbpb", adfs_gbpb_pc);
    check_rom_handler("adfs_bget", adfs_bget_pc);
    check_rom_handler("readesc", readesc_pc);
    check_rom_handler("intoff", intoff_pc);
    check_rom_handler("inton", inton_pc);
    for (int i = 0; i < n_bl_fix; i++)
        rom[bl_fix_idx[i]] = A_BL(ROM_BASE_ADDR + (uint32_t)bl_fix_idx[i] * 4,
                                  *bl_fix_target[i]);

    check_rom_handler("adfs_read", adfs_read_pc);
    check_rom_handler("ovfind", ovfind_pc);
    check_rom_handler("ovfile", ovfile_pc);

    /* SWI dispatch table: {number, FS reason or 0xFF, handler}. */
    {
        struct { unsigned num, reason, handler; } swi_entries[] = {
            { 0,  0xFF, writec_pc }, { 1,  0xFF, writes_pc },
            { 2,  0xFF, writes_pc }, { 3,  0xFF, newline_pc },
            { 5,  0xFF, cli_pc },    { 8,  0,    fileinfo_pc },
            { 9,  1,    args_pc },   { 10, 3,    bget_pc },
            { 12, 4,    gbpb_pc },   { 13, 2,    find_pc },
            { 29, 0xFF, fsc_pc },    { 30, 0xFF, module_pc },
            { 22, 0xFF, readvar_pc },{ 23, 0xFF, setvar_pc },
            { 24, 0xFF, tick_pc },   { 21, 0xFF, readnum_pc },
            { 0x46, 0xFF, writen_pc }, { 11, 0xFF, bput_pc },
            { 17, 0xFF, exit_pc },   { 27, 0xFF, generr_pc },
            { 6,  0xFF, osbyte_pc }, { 7,  0xFF, osword_pc },
            { 53, 0xFF, readvdu_pc },{ 88, 0xFF, readsysinfo_pc },
        };
        unsigned swt = R2_SWI_TABLE_OFF / 4;
        for (unsigned i = 0; i < sizeof swi_entries / sizeof swi_entries[0]; i++) {
            rom[swt + i * 3 + 0] = swi_entries[i].num;
            rom[swt + i * 3 + 1] = swi_entries[i].reason;
            rom[swt + i * 3 + 2] = swi_entries[i].handler;
        }
    }

    /* FileSwitch operation table: {fs number, reason, handler}.  FS 2 is
     * provisionally bound to the same handlers until RAMFS is installed. */
    {
        struct { unsigned fs, reason; uint32_t handler; } op[] = {
            { 1, 0, fileinfo_pc }, { 1, 1, args_pc }, { 1, 2, find_pc },
            { 1, 3, bget_pc },     { 1, 4, gbpb_pc },
            { 2, 0, ramfile_pc },  { 2, 1, args_pc }, { 2, 2, ramfind_pc },
            { 2, 3, bget_pc },     { 2, 4, gbpb_pc },
            { 3, 0, adfs_file_pc },{ 3, 1, adfs_file_pc },
            { 3, 2, adfs_find_pc },
            { 3, 3, adfs_bget_pc },{ 3, 4, adfs_gbpb_pc },
            { 3, 6, adfs_file_pc },{ 3, 7, adfs_file_pc },
            { 3, 8, adfs_file_pc },{ 3, 9, adfs_file_pc },
            { 3, 10, adfs_file_pc },{ 3, 11, adfs_file_pc },
        };
        unsigned fst = R2_FS_TABLE_OFF / 4;
        for (unsigned i = 0; i < sizeof op / sizeof op[0]; i++) {
            rom[fst + i * 3 + 0] = op[i].fs;
            rom[fst + i * 3 + 1] = op[i].reason;
            rom[fst + i * 3 + 2] = op[i].handler;
        }
    }

    /* Module command names and messages. */
    {
        static const char n1[] = "RESOURCES";
        static const char n2[] = "MOUNTS";
        static const char n3[] = "CAT";
        static const char miss[] = "MISSING";
        static const char unk[] = "NONESUCH";
        static const char v1[] = "BootCount";
        static const char v2[] = "HeapBase";
        static const char n4[] = "HELP";
        static const char num[] = "1234";
        static const char testfs[] = "TESTFS";
        static const char adfs[] = "ADFS";
        static const char billion[] = "!Billion";
        static const char rootdir[] = "!";
        static const char runimage[] = "!.!RunImage";
        static const char runimage_root[] = "$.!.!RunImage";
        static const char dh1990[] = "DH1990";
        static const char runimage_caret[] = "!.^.!.!RunImage";
        static const char runimage_caret_miss[] = "!.^.!RunImage";
        static const char ramfs[] = "RAMFS";
        static const char ramfile[] = "RAMFILE";
        static const char scratch[] = "SCRATCH";
        static const char errtest[] = "Test error";
        static const char errfile[] = "File not found";
        static const char errhandle[] = "Bad handle";
        static const char errswi[] = "Unknown SWI";
        static const char errfs[] = "Filing system not found";
        static const char errreason[] = "Bad reason code";
        static const char errcli[] = "Unknown command";
        static const char m1[] = "RESOURCES OK";
        static const char m2[] = "MOUNTS OK";
        uint8_t *rb = (uint8_t *)rom;
        for (unsigned i = 0; i < sizeof n1; i++) rb[R2_MODULE4_CMD_NAME_OFF + i] = (uint8_t)n1[i];
        for (unsigned i = 0; i < sizeof n2; i++) rb[R2_MODULE4_CMD2_NAME_OFF + i] = (uint8_t)n2[i];
        for (unsigned i = 0; i < sizeof n3; i++) rb[R2_MODULE4_CMD3_NAME_OFF + i] = (uint8_t)n3[i];
        for (unsigned i = 0; i < sizeof miss; i++) rb[R2_MISSING_NAME_OFF + i] = (uint8_t)miss[i];
        for (unsigned i = 0; i < sizeof unk; i++) rb[R2_UNKNOWN_CMD_OFF + i] = (uint8_t)unk[i];
        for (unsigned i = 0; i < sizeof v1; i++) rb[R2_VAR1_NAME_OFF + i] = (uint8_t)v1[i];
        for (unsigned i = 0; i < sizeof v2; i++) rb[R2_VAR2_NAME_OFF + i] = (uint8_t)v2[i];
        for (unsigned i = 0; i < sizeof n4; i++) rb[R2_CMD4_NAME_OFF + i] = (uint8_t)n4[i];
        for (unsigned i = 0; i < sizeof num; i++) rb[R2_NUMSTR_OFF + i] = (uint8_t)num[i];
        static const char hexnum[] = "&1F";
        for (unsigned i = 0; i < sizeof hexnum; i++) rb[R2_HEXSTR_OFF + i] = (uint8_t)hexnum[i];
        static const char basenum[] = "2_1010";
        for (unsigned i = 0; i < sizeof basenum; i++) rb[R2_BASESTR_OFF + i] = (uint8_t)basenum[i];
        {
            static const char si0[] = "RISC OS 3.10";
            static const char si1[] = "3.10";
            static const char si2[] = "01 Dec 2026";
            static const char si6[] = "RISC OS 3.10 (synthetic)";
            static const char si7[] = "Acorn Archimedes A3000";
            unsigned o = R2_SYSINFO_STR_OFF;
            const char *ss[8] = { si0, si1, si2, 0, 0, 0, si6, si7 };
            uint32_t table[8];
            for (int k = 0; k < 8; k++) {
                if (!ss[k]) { table[k] = 0; continue; }
                unsigned n = (unsigned)strlen(ss[k]) + 1;
                for (unsigned j = 0; j < n; j++) rb[o + j] = (uint8_t)ss[k][j];
                table[k] = 0x03800000u + o;
                o += n;
            }
            unsigned t = R2_SYSINFO_TABLE_OFF;
            for (int k = 0; k < 8; k++) {
                rb[t + 0] = (uint8_t)(table[k] >> 0);
                rb[t + 1] = (uint8_t)(table[k] >> 8);
                rb[t + 2] = (uint8_t)(table[k] >> 16);
                rb[t + 3] = (uint8_t)(table[k] >> 24);
                t += 4;
            }
        }
        for (unsigned i = 0; i < 0x100; i++) rb[R2_KEYMAP_OFF + i] = 0xFF;
        for (unsigned i = 0; i < sizeof r2_keymap / sizeof r2_keymap[0]; i++) {
            rb[R2_KEYMAP_OFF + r2_keymap[i].key] = r2_keymap[i].lo;
            rb[R2_KEYMAP_OFF + 0x80 + r2_keymap[i].key] = r2_keymap[i].hi;
        }
        for (unsigned i = 0; i < sizeof testfs; i++) rb[R2_TESTFS_NAME_OFF + i] = (uint8_t)testfs[i];
        for (unsigned i = 0; i < sizeof adfs; i++) rb[R2_ADFS_NAME_OFF + i] = (uint8_t)adfs[i];
        { static const char nf[] = "NEWFILE"; for (unsigned i = 0; i < sizeof nf; i++) rb[R2_NEWFILE_OFF + i] = (uint8_t)nf[i]; }
        { static const char fc[] = "FREE"; for (unsigned i = 0; i < sizeof fc; i++) rb[R2_FREE_CMD_OFF + i] = (uint8_t)fc[i]; }
        { static const char mc[] = "MAP"; for (unsigned i = 0; i < sizeof mc; i++) rb[R2_MAP_CMD_OFF + i] = (uint8_t)mc[i]; }
        { static const char ec[] = "EX"; for (unsigned i = 0; i < sizeof ec; i++) rb[R2_EX_CMD_OFF + i] = (uint8_t)ec[i]; }
        { static const char wc[] = "!*"; for (unsigned i = 0; i < sizeof wc; i++) rb[R2_WILD_NAME_OFF + i] = (uint8_t)wc[i]; }
        { static const char nd[] = "NEWDIR"; for (unsigned i = 0; i < sizeof nd; i++) rb[R2_NEWDIR_OFF + i] = (uint8_t)nd[i]; }
        { static const char rs[] = "RENSRC"; for (unsigned i = 0; i < sizeof rs; i++) rb[R2_RENSRC_OFF + i] = (uint8_t)rs[i]; }
        { static const char rd[] = "RENDBG"; for (unsigned i = 0; i < sizeof rd; i++) rb[R2_RENDBG_OFF + i] = (uint8_t)rd[i]; }
        { static const char rc[] = "RENAME RENSRC RENDBG"; for (unsigned i = 0; i < sizeof rc; i++) rb[R2_RENCMD_OFF + i] = (uint8_t)rc[i]; }
        { static const char rbad[] = "RENAME RENSRC $"; for (unsigned i = 0; i < sizeof rbad; i++) rb[R2_RENBAD_OFF + i] = (uint8_t)rbad[i]; }
        { static const char dc[] = "CDIR TSTDIR"; for (unsigned i = 0; i < sizeof dc; i++) rb[R2_CDIRCMD_OFF + i] = (uint8_t)dc[i]; }
        { static const char dk[] = "DESKTOP"; for (unsigned i = 0; i < sizeof dk; i++) rb[R2_DESKTOP_CMD_OFF + i] = (uint8_t)dk[i]; }
        { static const char db[] = "synthrom200 desktop shell (RDF stub)\r"; for (unsigned i = 0; i < sizeof db; i++) rb[R2_DESKTOP_BANNER_OFF + i] = (uint8_t)db[i]; }
        { static const char es[] = "StubError"; for (unsigned i = 0; i < sizeof es; i++) rb[R2_ERRSTR2_OFF + i] = (uint8_t)es[i]; }
        { static const char mc[] = "REMOVE TSTDIR"; for (unsigned i = 0; i < sizeof mc; i++) rb[R2_RMVCMD_OFF + i] = (uint8_t)mc[i]; }
        { static const char ao[] = "!"; for (unsigned i = 0; i < sizeof ao; i++) rb[R2_ROOTDIR_OFF + i] = (uint8_t)ao[i]; }
        { static const char fx1[] = "FX 15"; for (unsigned i = 0; i < sizeof fx1; i++) rb[R2_FXCMD_OFF + i] = (uint8_t)fx1[i]; }
        { static const char fx2[] = "FX 4,1"; for (unsigned i = 0; i < sizeof fx2; i++) rb[R2_FXARG_OFF + i] = (uint8_t)fx2[i]; }
        { static const char ad[] = "@.GamesList"; for (unsigned i = 0; i < sizeof ad; i++) rb[R2_ATDIR_OFF + i] = (uint8_t)ad[i]; }
        { static const char ad2[] = "@.DH1990"; for (unsigned i = 0; i < sizeof ad2; i++) rb[R2_ATDIR2_OFF + i] = (uint8_t)ad2[i]; }
        for (unsigned i = 0; i < sizeof billion; i++) rb[0x70F00u + i] = (uint8_t)billion[i];
        for (unsigned i = 0; i < sizeof rootdir; i++) rb[0x70F10u + i] = (uint8_t)rootdir[i];
        for (unsigned i = 0; i < sizeof runimage; i++) rb[0x70F20u + i] = (uint8_t)runimage[i];
        for (unsigned i = 0; i < sizeof runimage_root; i++) rb[0x70F40u + i] = (uint8_t)runimage_root[i];
        for (unsigned i = 0; i < sizeof dh1990; i++) rb[0x70F60u + i] = (uint8_t)dh1990[i];
        for (unsigned i = 0; i < sizeof runimage_caret; i++) rb[0x70F80u + i] = (uint8_t)runimage_caret[i];
        for (unsigned i = 0; i < sizeof runimage_caret_miss; i++) rb[0x70FA0u + i] = (uint8_t)runimage_caret_miss[i];
        for (unsigned i = 0; i < sizeof ramfs; i++) rb[R2_RAMFS_NAME_OFF + i] = (uint8_t)ramfs[i];
        for (unsigned i = 0; i < sizeof ramfile; i++) rb[R2_RAMFILE_NAME_OFF + i] = (uint8_t)ramfile[i];
        for (unsigned i = 0; i < sizeof scratch; i++) rb[R2_SCRATCH_NAME_OFF + i] = (uint8_t)scratch[i];
        rb[R2_PERSIST_OFF + 0] = 'P'; rb[R2_PERSIST_OFF + 1] = 'E';
        rb[R2_PERSIST_OFF + 2] = 'R'; rb[R2_PERSIST_OFF + 3] = 'S';
        rb[R2_PERSIST_OFF + 4] = 'I'; rb[R2_PERSIST_OFF + 5] = 'S';
        rb[R2_PERSIST_OFF + 6] = 'T'; rb[R2_PERSIST_OFF + 7] = '!';
        for (unsigned i = 0; i < sizeof errtest; i++) rb[R2_ERR_TEST_OFF + i] = (uint8_t)errtest[i];
        for (unsigned i = 0; i < sizeof errfile; i++) rb[R2_ERR_FILE_OFF + i] = (uint8_t)errfile[i];
        for (unsigned i = 0; i < sizeof errhandle; i++) rb[R2_ERR_HANDLE_OFF + i] = (uint8_t)errhandle[i];
        for (unsigned i = 0; i < sizeof errswi; i++) rb[R2_ERR_SWI_OFF + i] = (uint8_t)errswi[i];
        for (unsigned i = 0; i < sizeof errfs; i++) rb[R2_ERR_FS_OFF + i] = (uint8_t)errfs[i];
        for (unsigned i = 0; i < sizeof errreason; i++) rb[R2_ERR_REASON_OFF + i] = (uint8_t)errreason[i];
        for (unsigned i = 0; i < sizeof errcli; i++) rb[R2_ERR_CLI_OFF + i] = (uint8_t)errcli[i];
        rb[R2_RAMDATA_OFF + 0] = 'R'; rb[R2_RAMDATA_OFF + 1] = 'A';
        rb[R2_RAMDATA_OFF + 2] = 'M'; rb[R2_RAMDATA_OFF + 3] = 'D';
        rb[R2_RAMDATA_OFF + 4] = 'A'; rb[R2_RAMDATA_OFF + 5] = 'T';
        rb[R2_RAMDATA_OFF + 6] = 'A'; rb[R2_RAMDATA_OFF + 7] = '!';
        rb[R2_WRITEN_STR_OFF + 0] = 'A';
        rb[R2_WRITEN_STR_OFF + 1] = 'B';
        rb[R2_WRITEN_STR_OFF + 2] = 'C';
        for (unsigned i = 0; i < sizeof m1; i++) rb[R2_MODULE4_CMD_MSG_OFF + i] = (uint8_t)m1[i];
        for (unsigned i = 0; i < sizeof m2; i++) rb[R2_MODULE4_CMD2_MSG_OFF + i] = (uint8_t)m2[i];
    }

    /* Filing-system name: "ResourceFS".  rom is word-indexed, so write
     * this string byte-wise through a byte view of the image. */
    static const char fs_name[] = "ResourceFS";
    uint8_t *rom_bytes = (uint8_t *)rom;
    for (unsigned i = 0; i < sizeof fs_name; i++)
        rom_bytes[R2_FS_NAME_OFF + i] = (uint8_t)fs_name[i];

    /* Prefixed resource path used to exercise canonicalisation. */
    static const char prefixed_path[] = "resources:$.messages";
    for (unsigned i = 0; i < sizeof prefixed_path; i++)
        rom_bytes[R2_RESOURCE1_PREFIX_OFF + i] = (uint8_t)prefixed_path[i];

    /* Mount table: one entry {number, name pointer, version, flags}, then a
     * zero-number terminator.  The FSCB points at this table. */
    unsigned fsm = R2_FS_MOUNT_OFF / 4;
    rom[fsm + 0] = 1;
    rom[fsm + 1] = ROM_BASE_ADDR + R2_FS_NAME_OFF;
    rom[fsm + 2] = 0x00010000u;
    rom[fsm + 3] = 1;
    rom[fsm + 4] = 0;
    rom[fsm + 5] = 0;
    rom[fsm + 6] = 0;
    rom[fsm + 7] = 0;
}

int main(int argc, char **argv)
{
    const char *path = argc > 1 ? argv[1] : "roms/synthrom200";
    size_t size = argc > 2 ? strtoull(argv[2], NULL, 0) : 0x80000;
    int rom200 = argc > 3 ? strcmp(argv[3], "rom200") == 0 : 1;
    if (rom200)
        size = 0x80000;  /* ROM200 is 512 KB */
    if (size == 0 || size % 4 != 0) {
        fprintf(stderr, "size must be a non-zero multiple of 4\n");
        return 1;
    }
    check_layout();
    size_t words = size / 4;
    uint32_t *rom = calloc(words, sizeof(uint32_t));
    if (!rom) { perror("calloc"); return 1; }
    build_rom200_boot(rom, rom200 ? "ROM200 M3" : "ROM300 M3");

    FILE *f = fopen(path, "wb");
    if (!f) { perror(path); free(rom); return 1; }
    size_t n = fwrite(rom, 1, size, f);
    fclose(f);
    free(rom);
    if (n != size) { fprintf(stderr, "short write: %zu/%zu\n", n, size); return 1; }
    fprintf(stderr, "wrote %zu bytes to %s\n", n, path);
    return 0;
}
