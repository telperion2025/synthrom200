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

/* RISC OS low-level key numbers -> unshifted/shifted ASCII.
 * Key numbers are the documented INKEY codes (0-127); see
 * docs/reference-manual.md and the ROOL keyboard scan-code table. */
static const struct { uint8_t key, lo, hi; } r2_keymap[] = {
    { 98,' ',' '},
    { 48,'1','!'},{ 49,'2','"'},{ 17,'3','#'},{ 18,'4','$'},{ 19,'5','%'},
    { 52,'6','^'},{ 36,'7','&'},{ 21,'8','*'},{ 38,'9','('},{ 39,'0',')'},
    { 23,'-','_'},{ 93,'=','+'},{102,',','<'},{103,'.','>'},{104,'/','?'},
    { 87,';',':'},{ 79,'\'','"'},{ 56,'[','{'},{120,'\\','|'},{ 88,']','}'},
    { 45,'`','~'},
    { 65,'a','A'},{100,'b','B'},{ 82,'c','C'},{ 50,'d','D'},{ 34,'e','E'},
    { 67,'f','F'},{ 83,'g','G'},{ 84,'h','H'},{ 37,'i','I'},{ 69,'j','J'},
    { 70,'k','K'},{ 86,'l','L'},{101,'m','M'},{ 85,'n','N'},{ 54,'o','O'},
    { 55,'p','P'},{ 16,'q','Q'},{ 51,'r','R'},{ 81,'s','S'},{ 35,'t','T'},
    { 53,'u','U'},{ 99,'v','V'},{ 33,'w','W'},{ 66,'x','X'},{ 68,'y','Y'},
    { 97,'z','Z'},
    { 73,13,13},{112,27,27},{ 47,127,127},{ 89,127,127},{ 96,9,9},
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

/* ---------- ROM builder: symbols and deferred branch/literal fixups ----------
 *
 * The boot image is emitted as one linear stream.  Instead of keeping hundreds
 * of raw word indices in scope and patching them with hand-written expressions,
 * emission records each patch site by name; the final pass resolves the site
 * against a symbol table.  This keeps the individual emitter stages decoupled
 * and makes every branch target range/alignment checked at generation time.
 */
#define ROM_SYM_MAX 1200
#define ROM_FIX_MAX 4096

enum {
    ROM_FIX_BRANCH,
    ROM_FIX_LDR,
    ROM_FIX_ADD,
    ROM_FIX_RAW
};

typedef struct {
    const char *name;
    uint32_t    value;
} rom_symbol;

typedef struct {
    const char *site;        /* stable name of the emitted word */
    const char *target;      /* symbolic target, when has_value == 0 */
    uint32_t    value;       /* numeric target, when has_value != 0 */
    uint32_t    base;        /* branch opcode base, or placeholder word */
    int         at;          /* word index in the image */
    int         rd, rn;      /* register operands for LDR/ADD fixups */
    int         kind;
    int         has_value;
} rom_fixup;

typedef struct {
    uint32_t      *rom;
    uint32_t      *c;
    uint32_t       pc;
    rom_symbol     syms[ROM_SYM_MAX];
    int            nsyms;
    rom_fixup      fixes[ROM_FIX_MAX];
    int            nfixes;
} rom_builder;

static rom_fixup *rom_fixup_add(rom_builder *b, const char *site, int kind)
{
    if (b->nfixes >= ROM_FIX_MAX) {
        fprintf(stderr, "mksynthrom: too many fixups (max %d)\n", ROM_FIX_MAX);
        exit(1);
    }
    rom_fixup *f = &b->fixes[b->nfixes++];
    memset(f, 0, sizeof *f);
    f->site = site;
    f->kind = kind;
    f->at = (int)(b->c - b->rom);
    return f;
}

static rom_fixup *rom_fixup_find(rom_builder *b, const char *site)
{
    /* Sites may be emitted more than once by the unrolled loops in the
     * image; a patch always refers to the most recent emission. */
    for (int i = b->nfixes - 1; i >= 0; i--) {
        if (strcmp(b->fixes[i].site, site) == 0)
            return &b->fixes[i];
    }
    fprintf(stderr, "mksynthrom: patch for unknown site '%s'\n", site);
    exit(1);
}

static uint32_t rom_site_addr(rom_builder *b, const char *site)
{
    rom_fixup *f = rom_fixup_find(b, site);
    return ROM_BASE_ADDR + (uint32_t)f->at * 4;
}

static void rom_emit_branch(rom_builder *b, const char *site, uint32_t base)
{
    rom_fixup *f = rom_fixup_add(b, site, ROM_FIX_BRANCH);
    f->base = base;
    /* Match the historical placeholder exactly: unpatched sites are part of
     * the image and must stay byte-for-byte identical. */
    uint32_t word = (base == 0xEB000000u) ? A_BL(b->pc, 0)
                                          : enc_branch(base, b->pc, 0);
    *b->c++ = word;
    b->pc += 4;
}

static void rom_emit_ldr(rom_builder *b, const char *site, int rd, int rn)
{
    rom_fixup *f = rom_fixup_add(b, site, ROM_FIX_LDR);
    f->rd = rd;
    f->rn = rn;
    *b->c++ = A_LDR(rd, rn, 0);
    b->pc += 4;
}

static void rom_emit_addimm(rom_builder *b, const char *site, int rd, int rn)
{
    rom_fixup *f = rom_fixup_add(b, site, ROM_FIX_ADD);
    f->rd = rd;
    f->rn = rn;
    *b->c++ = A_ADD_IMM(rd, rn, 0);
    b->pc += 4;
}

static void rom_emit_raw(rom_builder *b, const char *site)
{
    rom_fixup_add(b, site, ROM_FIX_RAW);
    *b->c++ = 0;
    b->pc += 4;
}

static void rom_patch_name(rom_builder *b, const char *site, const char *target)
{
    rom_fixup *f = rom_fixup_find(b, site);
    /* Bind immediately when the symbol is already known so that a label
     * defined once per loop iteration patches that iteration.  Otherwise
     * leave the name for the final resolution pass. */
    for (int i = b->nsyms - 1; i >= 0; i--) {
        if (strcmp(b->syms[i].name, target) == 0) {
            f->value = b->syms[i].value;
            f->has_value = 1;
            f->target = NULL;
            return;
        }
    }
    f->target = target;
    f->has_value = 0;
}

static void rom_patch_value(rom_builder *b, const char *site, uint32_t value)
{
    rom_fixup *f = rom_fixup_find(b, site);
    f->value = value;
    f->has_value = 1;
}

static void rom_patch_raw(rom_builder *b, const char *site, uint32_t word)
{
    rom_fixup *f = rom_fixup_find(b, site);
    b->rom[f->at] = word;
}
static void rom_patch_ldr_offset(rom_builder *b, const char *site, uint32_t off)
{
    rom_fixup *f = rom_fixup_find(b, site);
    b->rom[f->at] = A_LDR(f->rd, f->rn, off);
}

static void rom_patch_add_offset(rom_builder *b, const char *site, uint32_t off)
{
    rom_fixup *f = rom_fixup_find(b, site);
    b->rom[f->at] = A_ADD_IMM(f->rd, f->rn, off);
}

static void rom_sym_set(rom_builder *b, const char *name, uint32_t value)
{
    for (int i = 0; i < b->nsyms; i++) {
        if (strcmp(b->syms[i].name, name) == 0) {
            b->syms[i].value = value;
            return;
        }
    }
    if (b->nsyms >= ROM_SYM_MAX) {
        fprintf(stderr, "mksynthrom: too many symbols (max %d)\n", ROM_SYM_MAX);
        exit(1);
    }
    b->syms[b->nsyms].name = name;
    b->syms[b->nsyms].value = value;
    b->nsyms++;
}

static uint32_t rom_sym_get(rom_builder *b, const char *name)
{
    for (int i = 0; i < b->nsyms; i++) {
        if (strcmp(b->syms[i].name, name) == 0)
            return b->syms[i].value;
    }
    fprintf(stderr, "mksynthrom: undefined symbol '%s'\n", name);
    exit(1);
}

static void rom_resolve_fixups(rom_builder *b)
{
    for (int i = 0; i < b->nfixes; i++) {
        rom_fixup *f = &b->fixes[i];
        if (f->kind == ROM_FIX_RAW)
            continue;                       /* written by rom_patch_raw */
        if (!f->has_value && f->target == NULL)
            continue;                       /* deliberately unpatched */
        uint32_t target = f->has_value ? f->value : rom_sym_get(b, f->target);
        uint32_t site_pc = ROM_BASE_ADDR + (uint32_t)f->at * 4;
        switch (f->kind) {
        case ROM_FIX_BRANCH:
            b->rom[f->at] = enc_branch(f->base, site_pc, target);
            break;
        case ROM_FIX_LDR:
            b->rom[f->at] = A_LDR(f->rd, f->rn, target - (site_pc + 8));
            break;
        case ROM_FIX_ADD:
            b->rom[f->at] = A_ADD_IMM(f->rd, f->rn, target - (site_pc + 8));
            break;
        default:
            break;
        }
    }
}

static void build_rom200_boot(uint32_t *rom, const char *banner)
{
    rom_builder b;
    memset(&b, 0, sizeof b);
    b.rom = rom;
    b.c = rom + R2_CODE_OFF / 4;
    b.pc = ROM_BASE_ADDR + R2_CODE_OFF;
    memset(rom, 0, R2_WORDS * 4);

    /* Reset vector: branch to Stage 0 code. */
    rom[0] = A_B(0x00000000u, ROM_BASE_ADDR + R2_CODE_OFF);

    /* VIDC value pool. */
    for (unsigned i = 0; i < sizeof(r2_vidc_pool)/sizeof(r2_vidc_pool[0]); i++)
        rom[R2_VIDC_OFF / 4 + i] = r2_vidc_pool[i];


    /* -- MEMC control: load literal, write to MEMC register space -- */
    rom_emit_ldr(&b, "i_memc", 0, 15);
    *b.c++ = A_STR(0, 0, 0); b.pc += 4;                                 /* str r0,[r0] */

    /* -- VIDC: program registers from pool until terminator -- */
    *b.c++ = A_MOV_IMM(1, R2_VIDC_BASE); b.pc += 4;
    /* r2 = pool address, via PC-relative subtraction (address not encodable). */
    {
        uint32_t sub_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4;
        uint32_t pool   = ROM_BASE_ADDR + R2_VIDC_OFF;
        uint32_t delta  = (sub_pc + 8) - pool;   /* sub r2, pc, #delta */
        *b.c++ = A_SUB_IMM(2, 15, delta); b.pc += 4;
    }
    uint32_t vidc_loop = b.pc;
    *b.c++ = A_LDR_POST(0, 2, 4); b.pc += 4;                            /* ldr r0,[r2],#4 */
    *b.c++ = A_CMN_IMM(0, 1); b.pc += 4;                                /* cmn r0,#1 */
    *b.c++ = A_STRNE_POST(0, 1, 0); b.pc += 4;                          /* strne r0,[r1],#0 */
    *b.c++ = A_BNE(b.pc, vidc_loop); b.pc += 4;

    /* -- IOC: control, interrupt masks, timer -- */
    *b.c++ = A_MOV_IMM(1, R2_IOC_BASE); b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 0xff); b.pc += 4;
    *b.c++ = A_STRB(0, 1, 0x00); b.pc += 4;                             /* CONTROL */
    *b.c++ = A_MOV_IMM(0, 0); b.pc += 4;
    *b.c++ = A_STRB(0, 1, 0x18); b.pc += 4;                             /* IRQ_REQ_A ack */
    *b.c++ = A_STRB(0, 1, 0x38); b.pc += 4;                             /* FIQ_REQ ack */
    *b.c++ = A_MOV_IMM(0, 0x80); b.pc += 4;
    *b.c++ = A_STRB(0, 1, 0x28); b.pc += 4;                             /* IRQ_MASK_B */
    rom_emit_ldr(&b, "i_timer", 0, 15);
    *b.c++ = A_STRB(0, 1, 0x40); b.pc += 4;                             /* T0 latch lo */
    *b.c++ = A_LSR_IMM(0, 0, 8); b.pc += 4;
    *b.c++ = A_STRB(0, 1, 0x44); b.pc += 4;                             /* T0 latch hi */
    *b.c++ = A_STRB(0, 1, 0x48); b.pc += 4;                             /* T0 GO */
    *b.c++ = A_MOV_IMM(0, 0x20); b.pc += 4;
    *b.c++ = A_STRB(0, 1, 0x14); b.pc += 4;                             /* ack IRQ */

    /* Stage 0 complete: continue to Stage 1. */
    uint32_t stage1_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom + 3) * 4; /* branch + 2 literals */
    *b.c++ = A_B(b.pc, stage1_pc); b.pc += 4;

    /* Literal pool for Stage 0. */
    uint32_t lit_memc  = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; *b.c++ = R2_MEMC_CTRL; b.pc += 4;
    uint32_t lit_timer = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; *b.c++ = R2_TIMER_LATCH; b.pc += 4;

    /* Patch PC-relative loads now that literal addresses are known. */
    rom_patch_ldr_offset(&b, "i_memc", lit_memc  - (rom_site_addr(&b, "i_memc") + 8));
    rom_patch_ldr_offset(&b, "i_timer", lit_timer - (rom_site_addr(&b, "i_timer") + 8));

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
    *b.c++ = A_MOV_IMM(0, 0x02000000u); b.pc += 4;      /* r0 = physical DRAM base */
    rom_emit_ldr(&b, "i_marker", 2, 15);
    rom_emit_ldr(&b, "i_guard", 8, 15);
    rom_emit_addimm(&b, "i_sizes", 6, 15);
    *b.c++ = A_MOV_IMM(4, 0x00080000u); b.pc += 4;      /* r4 = detected size, min 512K */

    uint32_t probe_loop = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "probe_loop", probe_loop);
    *b.c++ = A_LDR_POST(5, 6, 4); b.pc += 4;            /* r5 = candidate size */
    *b.c++ = A_CMN_IMM(5, 1); b.pc += 4;                /* terminator? */
    rom_emit_branch(&b, "i_probe_done", 0x0A000000u);
    *b.c++ = A_LSR_IMM(9, 5, 1); b.pc += 4;             /* r9 = candidate / 2 */
    *b.c++ = A_SUB_IMM(9, 9, 4); b.pc += 4;
    *b.c++ = A_ADD_REG(9, 9, 0); b.pc += 4;             /* guard = base + size/2 - 4 */
    *b.c++ = A_STR(8, 9, 0); b.pc += 4;                 /* write guard */
    *b.c++ = A_SUB_IMM(1, 0, 4); b.pc += 4;             /* addr = base + size - 4 */
    *b.c++ = A_ADD_REG(1, 1, 5); b.pc += 4;
    *b.c++ = A_STR(2, 1, 0); b.pc += 4;                 /* write marker */
    *b.c++ = A_LDR(3, 1, 0); b.pc += 4;                 /* read marker back */
    *b.c++ = A_CMP_R(3, 2); b.pc += 4;
    rom_emit_branch(&b, "i_probe_fail", 0x1A000000u);
    *b.c++ = A_LDR(3, 9, 0); b.pc += 4;                 /* read guard back */
    *b.c++ = A_CMP_R(3, 8); b.pc += 4;
    rom_emit_branch(&b, "i_guard_fail", 0x1A000000u);
    *b.c++ = A_MOV_REG(4, 5); b.pc += 4;                /* success: r4 = candidate size */
    uint32_t probe_fail = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; /* the loop-back branch */ rom_sym_set(&b, "probe_fail", probe_fail);
    rom_emit_branch(&b, "i_probe_next", 0xEA000000u);
    rom_patch_name(&b, "i_probe_fail", "probe_fail");
    rom_patch_name(&b, "i_guard_fail", "probe_fail");
    rom_patch_name(&b, "i_probe_next", "probe_loop");
    uint32_t probe_done = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "probe_done", probe_done);
    rom_patch_name(&b, "i_probe_done", "probe_done");

    /* Program CAM words for detected_size / 32K pages, minus the one physical
     * page we deliberately leave unused (physical page 0 keeps the ROM window
     * decoded in emulators that model it). */
    *b.c++ = A_MOV_REG(5, 4); b.pc += 4;                /* r5 = detected size */
    *b.c++ = A_LSR_IMM(5, 5, 15); b.pc += 4;            /* r5 = physical pages */
    *b.c++ = A_SUBS_IMM(5, 5, 1); b.pc += 4;            /* r5 = usable logical pages */
    rom_emit_addimm(&b, "i_cam_ptr", 6, 15);
    *b.c++ = A_MOV_IMM(7, 0x38); b.pc += 4;
    *b.c++ = A_MOV_LSL(7, 7, 20); b.pc += 4;            /* r7 = ROM/CAM window */
    *b.c++ = A_CMP_IMM(5, 0); b.pc += 4;
    rom_emit_branch(&b, "i_cam_done", 0x0A000000u);
    uint32_t cam_loop = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4;
    *b.c++ = A_LDR_POST(0, 6, 4); b.pc += 4;   /* r0 = encoded CAM word */
    *b.c++ = A_ORR_REG(0, 0, 7); b.pc += 4;    /* address = 0x03800000 | word */
    *b.c++ = A_STR(0, 0, 0); b.pc += 4;        /* CAM write (data bus ignored) */
    *b.c++ = A_SUBS_IMM(5, 5, 1); b.pc += 4;
    *b.c++ = A_BNE(b.pc, cam_loop); b.pc += 4;
    uint32_t cam_done = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "cam_done", cam_done);
    rom_patch_name(&b, "i_cam_done", "cam_done");

    /* Zero all CAM-mapped RAM through the new logical mapping. */
    *b.c++ = A_MOV_IMM(0, 0); b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0); b.pc += 4;
    *b.c++ = A_MOV_IMM(2, 0); b.pc += 4;
    *b.c++ = A_MOV_IMM(3, 0); b.pc += 4;
    *b.c++ = A_MOV_IMM(5, 0); b.pc += 4;                /* logical dest */
    *b.c++ = A_SUB_IMM(6, 4, 0x8000); b.pc += 4;        /* skip the unused last page */
    *b.c++ = A_LSR_IMM(6, 6, 4); b.pc += 4;             /* 16-byte blocks */
    uint32_t zero_loop = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4;
    *b.c++ = A_STMIA(5, 0x0f); b.pc += 4;
    *b.c++ = A_SUBS_IMM(6, 6, 1); b.pc += 4;
    *b.c++ = A_BNE(b.pc, zero_loop); b.pc += 4;

    /* Publish detected size in low RAM (zero-page word at 0x20). */
    *b.c++ = A_MOV_IMM(7, 0x20); b.pc += 4;
    *b.c++ = A_STR(4, 7, 0); b.pc += 4;

    /* Stage 1 complete: continue to Stage 2 (branch patched below). */
    rom_emit_branch(&b, "i_stage2_branch", 0xEA000000u);

    /* Literal pools emitted after all Stage 1 code. */
    uint32_t marker_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4;
    *b.c++ = 0x5a5aa55au; b.pc += 4;
    uint32_t guard_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4;
    *b.c++ = 0xa55a5aa5u; b.pc += 4;
    uint32_t sizes_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4;
    static const uint32_t r2_sizes[] = {
        0x00080000u, 0x00100000u, 0x00200000u, 0x00400000u, 0x00800000u, 0xffffffffu
    };
    for (unsigned i = 0; i < sizeof r2_sizes / sizeof r2_sizes[0]; i++) {
        *b.c++ = r2_sizes[i]; b.pc += 4;
    }
    uint32_t cam_table_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4;
    for (uint32_t p = 0; p < 256; p++) {
        *b.c++ = r2_cam_word(p, p + 1); b.pc += 4;
    }
    *b.c++ = 0xffffffffu; b.pc += 4;

    rom_patch_ldr_offset(&b, "i_marker", marker_pc - (rom_site_addr(&b, "i_marker") + 8));
    rom_patch_ldr_offset(&b, "i_guard", guard_pc - (rom_site_addr(&b, "i_guard") + 8));
    rom_patch_add_offset(&b, "i_sizes", sizes_pc - (rom_site_addr(&b, "i_sizes") + 8));
    rom_patch_add_offset(&b, "i_cam_ptr", cam_table_pc - (rom_site_addr(&b, "i_cam_ptr") + 8));

    /* ---------------- Stage 2: kernel-init side effects ----------------
     * Clean-room reimplementation of the observable hardware effects from
     * ROM200's Stage 2.  The original performs IOC setup, a CMOS/keyboard
     * poll, low-RAM initialisation, vector-table setup and a large memory
     * zeroing pass.  We reproduce the side effects with safe logical
     * addresses that are guaranteed mapped by our Stage 1 CAM table.
     */
    uint32_t stage2_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "stage2_pc", stage2_pc);
    rom_patch_name(&b, "i_stage2_branch", "stage2_pc");
    b.pc = stage2_pc;   /* CAM table words were emitted without advancing pc */

    /* IOC setup: monitor type / control registers. */
    *b.c++ = A_MOV_IMM(12, R2_IOC_BASE); b.pc += 4;       /* ip = IOC base */
    *b.c++ = A_MOV_IMM(0, 1); b.pc += 4;
    *b.c++ = A_STRB(0, 12, 0x70); b.pc += 4;              /* T3 latch low */
    *b.c++ = A_MOV_IMM(0, 0); b.pc += 4;
    *b.c++ = A_STRB(0, 12, 0x74); b.pc += 4;
    *b.c++ = A_STRB(0, 12, 0x78); b.pc += 4;
    *b.c++ = A_STRB(0, 12, 0x00); b.pc += 4;              /* IOC CONTROL = 0 */

    /* Wait for IOC IRQ status B bit 0x40 (KART transmit empty). */
    *b.c++ = A_LDRB(10, 12, 0x20); b.pc += 4;             /* r10 = IRQ status B */
    *b.c++ = A_TST_IMM(10, 0x40); b.pc += 4;
    rom_emit_branch(&b, "i_s2_poll", 0x0A000000u);
    uint32_t s2_poll_done = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "s2_poll_done", s2_poll_done);
    rom_patch_name(&b, "i_s2_poll", "s2_poll_done");

    /* Restore IOC CONTROL and clear low-RAM header words. */
    *b.c++ = A_MOV_IMM(0, 0xff); b.pc += 4;
    *b.c++ = A_STRB(0, 12, 0x00); b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 0); b.pc += 4;                  /* r0 = logical 0 */
    *b.c++ = A_MOV_IMM(1, 0); b.pc += 4;                  /* r1 = 0 (zero value) */
    *b.c++ = A_STRB(1, 0, 1); b.pc += 4;
    *b.c++ = A_STRB(1, 0, 2); b.pc += 4;
    *b.c++ = A_STRB(1, 0, 3); b.pc += 4;
    *b.c++ = A_STR(1, 0, 4); b.pc += 4;
    *b.c++ = A_STR(1, 0, 8); b.pc += 4;

    /* Copy the first 8 ROM words into logical 0..0x1c (vector table). */
    *b.c++ = A_MOV_IMM(0, ROM_BASE_ADDR); b.pc += 4;      /* source = ROM base */
    *b.c++ = A_MOV_IMM(1, 0); b.pc += 4;                  /* dest = logical 0 */
    *b.c++ = A_MOV_IMM(3, 8); b.pc += 4;                  /* 8 words */
    uint32_t s2_vec_loop = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4;
    *b.c++ = A_LDR_POST(2, 0, 4); b.pc += 4;
    *b.c++ = A_STR_POST(2, 1, 4); b.pc += 4;
    *b.c++ = A_SUBS_IMM(3, 3, 1); b.pc += 4;
    *b.c++ = A_BNE(b.pc, s2_vec_loop); b.pc += 4;

    /* Write the MEMC control word to the zero-page system variable at 0x114. */
    rom_emit_ldr(&b, "i_s2_memc_lit", 2, 15);
    *b.c++ = A_STR(2, 1, 0x114); b.pc += 4;
    *b.c++ = A_MOV_IMM(2, 0); b.pc += 4;
    *b.c++ = A_STR(2, 1, 0x110); b.pc += 4;

    /* Set a stack pointer inside mapped logical RAM. */
    *b.c++ = A_MOV_IMM(13, 0x8000); b.pc += 4;           /* sp = 0x00008000 */

    /* Zero 4 KiB of logical RAM at 0x00001000 (workspace clear). */
    *b.c++ = A_MOV_IMM(0, 0); b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0); b.pc += 4;
    *b.c++ = A_MOV_IMM(2, 0); b.pc += 4;
    *b.c++ = A_MOV_IMM(3, 0); b.pc += 4;
    *b.c++ = A_MOV_IMM(4, 0x1000); b.pc += 4;            /* r4 = logical dest */
    *b.c++ = A_MOV_IMM(5, 0x100); b.pc += 4;             /* 256 iterations */
    uint32_t s2_zero_loop = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4;
    *b.c++ = A_STMIA(4, 0x0f); b.pc += 4;
    *b.c++ = A_SUBS_IMM(5, 5, 1); b.pc += 4;
    *b.c++ = A_BNE(b.pc, s2_zero_loop); b.pc += 4;

    /* Stage 2 complete: continue to Stage 3 (patched below). */
    rom_emit_branch(&b, "i_stage3_branch", 0xEA000000u);

    /* Literal pool for Stage 2. */
    uint32_t s2_lit_memc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; *b.c++ = R2_MEMC_CTRL; b.pc += 4;
    rom_patch_ldr_offset(&b, "i_s2_memc_lit", s2_lit_memc - (rom_site_addr(&b, "i_s2_memc_lit") + 8));

    /* ---------------- Stage 3: real-mode/minimal kernel stub ----------------
     * Reproduces the next shape of ROM200 boot: switch to physical ROM
     * addressing, set up ROM/RAM physical pointers and a small IOC-driven
     * timer wait, then settle.  This is not the Acorn kernel; it only keeps
     * the synthetic boot sequence moving forward through a recognisable
     * hardware state.
     */
    uint32_t stage3_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "stage3_pc", stage3_pc);
    rom_patch_name(&b, "i_stage3_branch", "stage3_pc");

    /* MEMC control: keep the boot ROM window mapped while we set up pointers.
     * We deliberately leave OS mode enabled here; disabling it would unmap
     * 0x03800000 and break instruction fetch in some emulators. */
    rom_emit_ldr(&b, "i_s3_memc_lit", 0, 15);
    *b.c++ = A_STR(0, 0, 0); b.pc += 4;

    /* Zero the physical low-RAM header via physical address 0x02000000. */
    *b.c++ = A_MOV_IMM(0, 0x02000000u); b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0); b.pc += 4;
    *b.c++ = A_MOV_IMM(2, 0); b.pc += 4;
    *b.c++ = A_MOV_IMM(3, 0); b.pc += 4;
    *b.c++ = A_ADD_IMM(4, 0, 4); b.pc += 4;               /* r4 = 0x02000004 */
    *b.c++ = A_STMIA(4, 0x0f); b.pc += 4;

    /* Physical ROM pointers at logical zero-page offsets 0x8c4, 0x300, 0x304. */
    *b.c++ = A_MOV_IMM(0, 0x02000000u); b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0x02000000u); b.pc += 4;
    *b.c++ = A_STR(1, 0, 0x8c4); b.pc += 4;
    *b.c++ = A_STR(1, 0, 0x300); b.pc += 4;
    *b.c++ = A_STR(1, 0, 0x304); b.pc += 4;

    /* IOC timer wait: latch T1 = 0x4e20, start it, poll status until expired. */
    *b.c++ = A_MOV_IMM(12, R2_IOC_BASE); b.pc += 4;
    rom_emit_ldr(&b, "i_s3_timer", 2, 15);
    *b.c++ = A_STRB(2, 12, 0x50); b.pc += 4;
    *b.c++ = A_LSR_IMM(2, 2, 8); b.pc += 4;
    *b.c++ = A_STRB(2, 12, 0x54); b.pc += 4;
    *b.c++ = A_MOV_IMM(2, 0); b.pc += 4;
    *b.c++ = A_STRB(2, 12, 0x58); b.pc += 4;
    *b.c++ = A_LDRB(2, 12, 0x20); b.pc += 4;
    *b.c++ = A_TST_IMM(2, 0x40); b.pc += 4;
    rom_emit_branch(&b, "i_s3_wait", 0x0A000000u);
    uint32_t s3_wait_done = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "s3_wait_done", s3_wait_done);
    rom_patch_name(&b, "i_s3_wait", "s3_wait_done");

    /* Stage 3 complete: continue to Stage 5. */
    rom_emit_branch(&b, "i_stage5_branch", 0xEA000000u);

    /* Literal pool for Stage 3. */
    uint32_t s3_lit_memc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4;
    *b.c++ = R2_MEMC_CTRL; b.pc += 4;  /* keep ROM window mapped (OS mode set) */
    uint32_t s3_lit_timer = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4;
    *b.c++ = R2_TIMER_LATCH; b.pc += 4;
    rom_patch_ldr_offset(&b, "i_s3_memc_lit", s3_lit_memc - (rom_site_addr(&b, "i_s3_memc_lit") + 8));
    rom_patch_ldr_offset(&b, "i_s3_timer", s3_lit_timer - (rom_site_addr(&b, "i_s3_timer") + 8));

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
    uint32_t relocate_ws_pc;      /* forward: workspace descriptor pass */
    uint32_t servicecall_pc;      /* forward: service call dispatch */
    uint32_t adfs_read_dir_pc;    /* forward */
    /* BL fixups: CLI code emitted before the ADFS routine addresses are
     * known records the instruction index here; patched once assigned. */
    int bl_fix_idx[16];
    uint32_t *bl_fix_target[16];
    int n_bl_fix = 0;
#define BL_FWD(var) do { \
        bl_fix_idx[n_bl_fix] = (int)(b.c - rom); \
        bl_fix_target[n_bl_fix] = &(var); \
        n_bl_fix++; \
        *b.c++ = A_BL(b.pc, 0); b.pc += 4; \
    } while (0)
    uint32_t stage5_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "stage5_pc", stage5_pc);
    rom_patch_name(&b, "i_stage5_branch", "stage5_pc");
    b.pc = stage5_pc;

    /* Program the visible VIDC mode before entering USR mode. */
    emit_video_setup(&b.c, &b.pc, R2_VIDEO_TABLE_OFF, R2_FILL_TABLE_OFF);

    /* Clear the Stage 5 state block (logical RAM is mapped by Stage 1). */
    *b.c++ = A_MOV_IMM(0, 0); b.pc += 4;                 /* logical RAM base */
    *b.c++ = A_MOV_IMM(1, 0); b.pc += 4;                 /* zero */
    *b.c++ = A_STR(1, 0, 0x50); b.pc += 4;
    *b.c++ = A_STR(1, 0, 0x54); b.pc += 4;
    *b.c++ = A_STR(1, 0, 0x58); b.pc += 4;
    *b.c++ = A_STR(1, 0, 0x5c); b.pc += 4;
    *b.c++ = A_STR(1, 0, 0x60); b.pc += 4;
    *b.c++ = A_STR(1, 0, 0x70); b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 32); b.pc += 4;
    *b.c++ = A_STR(1, 0, 0x74); b.pc += 4;

    /* Publish the Stage 5 magic before entering USR mode. */
    *b.c++ = A_MOV_IMM(1, 0x53); b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 24); b.pc += 4;
    *b.c++ = A_MOV_IMM(2, 0x47); b.pc += 4;
    *b.c++ = A_MOV_LSL(2, 2, 16); b.pc += 4;
    *b.c++ = A_ORR_REG(1, 1, 2); b.pc += 4;
    *b.c++ = A_MOV_IMM(2, 0x54); b.pc += 4;
    *b.c++ = A_MOV_LSL(2, 2, 8); b.pc += 4;
    *b.c++ = A_ORR_REG(1, 1, 2); b.pc += 4;
    *b.c++ = A_ORR_IMM(1, 1, 0x35); b.pc += 4;
    *b.c++ = A_MOV_IMM(2, 0x50); b.pc += 4;
    *b.c++ = A_STR(1, 2, 0); b.pc += 4;

    /* Install the exception vectors directly into logical low RAM.  Stage 2
     * attempts to copy them from logical 0x03800000, but Arculator's data
     * mapping of that window does not return the ROM image, so the copied
     * vectors are zero there.  Writing them here makes SWI/IRQ delivery work
     * in both emulators. */
    *b.c++ = A_MOV_IMM(2, 0); b.pc += 4;
    *b.c++ = A_B(b.pc, b.pc + 8); b.pc += 4;
    rom_emit_raw(&b, "i_vec08_lit");
    *b.c++ = 0xE51F100Cu; b.pc += 4;                     /* ldr r1,[pc,#-12] */
    *b.c++ = A_STR(1, 2, 0x08); b.pc += 4;
    *b.c++ = A_B(b.pc, b.pc + 8); b.pc += 4;
    rom_emit_raw(&b, "i_vec0c_lit");
    *b.c++ = 0xE51F100Cu; b.pc += 4;
    *b.c++ = A_STR(1, 2, 0x0c); b.pc += 4;
    *b.c++ = A_B(b.pc, b.pc + 8); b.pc += 4;
    rom_emit_raw(&b, "i_vec18_lit");
    *b.c++ = 0xE51F100Cu; b.pc += 4;
    *b.c++ = A_STR(1, 2, 0x18); b.pc += 4;
    *b.c++ = A_B(b.pc, b.pc + 8); b.pc += 4;
    rom_emit_raw(&b, "i_vec1c_lit");
    *b.c++ = 0xE51F100Cu; b.pc += 4;
    *b.c++ = A_STR(1, 2, 0x1c); b.pc += 4;

    /* Ack any timer-0 interrupt left over from earlier setup and keep IRQ A
     * masked.  The IRQ handler is exercised once by a direct call below, so
     * the deterministic test does not depend on a level-sensitive IRQ line. */
    *b.c++ = A_MOV_IMM(12, R2_IOC_BASE); b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0x20); b.pc += 4;
    *b.c++ = A_STRB(1, 12, 0x14); b.pc += 4;             /* ack IRQ A timer 0 */
    *b.c++ = A_MOV_IMM(1, 0); b.pc += 4;
    *b.c++ = A_STRB(1, 12, 0x18); b.pc += 4;             /* IRQ mask A = none */

    /* Exercise the IRQ path once via a deterministic privileged call. */
    *b.c++ = A_MOV_IMM(12, R2_IOC_BASE); b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0x80); b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0x16); b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 8); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, 0xC0); b.pc += 4;
    *b.c++ = A_MOV_IMM(2, 2); b.pc += 4;
    *b.c++ = A_STRB(2, 1, 0); b.pc += 4;                 /* escape enabled, clear */
    *b.c++ = A_STRB(1, 12, 0x28); b.pc += 4;             /* enable KART IRQ B */
    rom_emit_branch(&b, "i_irq_call", 0xEB000000u);

    /* Enter USR mode with MOVS pc,rn and a full 26-bit PSR literal.  Unlike
     * TEQP, this form reloads the pipeline on both SOPHIE and Arculator.
     * Arculator adds 4 to the operand before refilling while SOPHIE branches
     * to the operand directly, so the operand encodes usr_pc-4 and a NOP sits
     * at that address: Arculator jumps past it, SOPHIE executes it and falls
     * through.  The CPSR literal lives in the pool after the handlers. */
    *b.c++ = A_B(b.pc, b.pc + 8); b.pc += 4;
    rom_emit_raw(&b, "i_s5_psr_lit");
    *b.c++ = 0xE51F000Cu; b.pc += 4;                     /* ldr r0,[pc,#-12] */
    *b.c++ = 0xE1A0E000u; b.pc += 4;                     /* r14 = CPSR image */
    *b.c++ = A_MOVS_PC(14); b.pc += 4;                   /* CPSR := r14, branch */
    *b.c++ = 0xE1A00000u; b.pc += 4;                     /* NOP at operand target */
    uint32_t usr_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4;

    /* Publish the initial VDU variable block at 0x780. */
    *b.c++ = A_MOV_IMM(4, 0x78);      b.pc += 4;
    *b.c++ = A_MOV_LSL(4, 4, 4);      b.pc += 4;   /* 0x780 */
    *b.c++ = A_MOV_IMM(0, 80);        b.pc += 4;
    *b.c++ = A_STR(0, 4, 0);          b.pc += 4;   /* columns */
    *b.c++ = A_MOV_IMM(0, 32);        b.pc += 4;
    *b.c++ = A_STR(0, 4, 4);          b.pc += 4;   /* rows */
    *b.c++ = A_MOV_IMM(0, 0);         b.pc += 4;
    *b.c++ = A_STR(0, 4, 8);          b.pc += 4;   /* window left */
    *b.c++ = A_MOV_IMM(0, 31);        b.pc += 4;
    *b.c++ = A_STR(0, 4, 12);         b.pc += 4;   /* window bottom */
    *b.c++ = A_MOV_IMM(0, 79);        b.pc += 4;
    *b.c++ = A_STR(0, 4, 16);         b.pc += 4;   /* window right */
    *b.c++ = A_MOV_IMM(0, 0);         b.pc += 4;
    *b.c++ = A_STR(0, 4, 20);         b.pc += 4;   /* window top */
    *b.c++ = A_STR(0, 4, 24);         b.pc += 4;   /* cursor x */
    *b.c++ = A_STR(0, 4, 28);         b.pc += 4;   /* cursor y */
    *b.c++ = A_MOV_IMM(0, 2);         b.pc += 4;
    *b.c++ = A_MOV_LSL(0, 0, 24);     b.pc += 4;
    *b.c++ = A_STR(0, 4, 32);         b.pc += 4;   /* screen base */
    *b.c++ = A_MOV_IMM(0, 0);         b.pc += 4;
    *b.c++ = A_STR(0, 4, 36);         b.pc += 4;   /* mode */
    *b.c++ = A_MOV_IMM(0, 80);        b.pc += 4;
    *b.c++ = A_STR(0, 4, 40);         b.pc += 4;   /* bytes per row */
    *b.c++ = A_MOV_IMM(0, 0);         b.pc += 4;
    *b.c++ = A_STR(0, 4, 44);         b.pc += 4;   /* bytes per pixel */
    *b.c++ = A_MOV_IMM(0, 20480);     b.pc += 4;
    *b.c++ = A_STR(0, 4, 48);         b.pc += 4;   /* screen size */
    *b.c++ = A_MOV_IMM(0, 640);       b.pc += 4;
    *b.c++ = A_STR(0, 4, 52);         b.pc += 4;   /* x pixels */
    *b.c++ = A_MOV_IMM(0, 256);       b.pc += 4;
    *b.c++ = A_STR(0, 4, 56);         b.pc += 4;   /* y pixels */
    *b.c++ = A_MOV_IMM(0, 1);         b.pc += 4;
    *b.c++ = A_STR(0, 4, 0x44);       b.pc += 4;   /* foreground */
    *b.c++ = A_MOV_IMM(0, 0);         b.pc += 4;
    *b.c++ = A_STR(0, 4, 0x50);       b.pc += 4;   /* VDU pending */

    /* Seed the software RTC: 2026-01-01 in centiseconds since 1900. */
    *b.c++ = A_MOV_IMM(4, 0xC0);      b.pc += 4;
    *b.c++ = A_MOV_LSL(4, 4, 4);      b.pc += 4;   /* 0xC00 */
    *b.c++ = A_MOV_IMM(0, 0);         b.pc += 4;
    *b.c++ = A_STRB(0, 4, 0);         b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 0xAE);      b.pc += 4;
    *b.c++ = A_STRB(0, 4, 1);         b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 0x15);      b.pc += 4;
    *b.c++ = A_STRB(0, 4, 2);         b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 0x94);      b.pc += 4;
    *b.c++ = A_STRB(0, 4, 3);         b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 0x5C);      b.pc += 4;
    *b.c++ = A_STRB(0, 4, 4);         b.pc += 4;

    /* Initialise the logical -> physical palette map to identity. */
    *b.c++ = A_MOV_IMM(4, 0x1B);       b.pc += 4;
    *b.c++ = A_MOV_LSL(4, 4, 8);       b.pc += 4;   /* 0x1B00 */
    *b.c++ = A_ADD_IMM(4, 4, 0x80);    b.pc += 4;   /* 0x1B80 */
    *b.c++ = A_MOV_IMM(0, 0);          b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 16);         b.pc += 4;
    uint32_t pal_init_loop = b.pc;
    *b.c++ = A_STRB_POST(0, 4, 1);     b.pc += 4;
    *b.c++ = A_ADD_IMM(0, 0, 1);       b.pc += 4;
    *b.c++ = A_SUBS_IMM(1, 1, 1);      b.pc += 4;
    *b.c++ = A_BNE(b.pc, pal_init_loop); b.pc += 4;

    /* Seed a 256-byte CMOS RAM file with the *Configure defaults; the clock
     * registers mirror the seeded date so a raw read is self-consistent. */
    *b.c++ = A_MOV_IMM(4, 0xD0);      b.pc += 4;
    *b.c++ = A_MOV_LSL(4, 4, 4);      b.pc += 4;   /* 0xD00 */
    *b.c++ = A_MOV_IMM(0, 0x00);      b.pc += 4;
    *b.c++ = A_STRB(0, 4, 0x01);      b.pc += 4;   /* hundredths */
    *b.c++ = A_STRB(0, 4, 0x02);      b.pc += 4;   /* seconds */
    *b.c++ = A_STRB(0, 4, 0x03);      b.pc += 4;   /* minutes */
    *b.c++ = A_STRB(0, 4, 0x04);      b.pc += 4;   /* hours */
    *b.c++ = A_MOV_IMM(0, 0x81);      b.pc += 4;
    *b.c++ = A_STRB(0, 4, 0x05);      b.pc += 4;   /* year 2, day 1 */
    *b.c++ = A_MOV_IMM(0, 0x21);      b.pc += 4;
    *b.c++ = A_STRB(0, 4, 0x06);      b.pc += 4;   /* weekday 1, month 1 */
    *b.c++ = A_MOV_IMM(0, 0x20);      b.pc += 4;
    *b.c++ = A_STRB(0, 4, 0x30);      b.pc += 4;   /* Autoboot */
    *b.c++ = A_MOV_IMM(0, 0x01);      b.pc += 4;
    *b.c++ = A_STRB(0, 4, 0x36);      b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 0x17);      b.pc += 4;
    *b.c++ = A_STRB(0, 4, 0x45);      b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 0x90);      b.pc += 4;
    *b.c++ = A_STRB(0, 4, 0x50);      b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 0x24);      b.pc += 4;
    *b.c++ = A_STRB(0, 4, 0xB4);      b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 0x01);      b.pc += 4;
    *b.c++ = A_STRB(0, 4, 0xC7);      b.pc += 4;   /* one floppy */
    *b.c++ = A_MOV_IMM(0, 0x08);      b.pc += 4;
    *b.c++ = A_STRB(0, 4, 0xD0);      b.pc += 4;

    /* Copy the ROM console glyphs into a 224-cell RAM font at 0x9400 so
     * VDU 23 can redefine characters. The first 64 cells hold the ROM
     * glyphs; the rest are blank. */
    *b.c++ = A_MOV_IMM(5, 0x38);       b.pc += 4;
    *b.c++ = A_MOV_LSL(5, 5, 20);      b.pc += 4;
    *b.c++ = A_ADD_IMM(5, 5, 0x070000);b.pc += 4;
    *b.c++ = A_ADD_IMM(5, 5, 0x000200);b.pc += 4;   /* 0x03870200 */
    *b.c++ = A_MOV_IMM(4, 0x94);       b.pc += 4;
    *b.c++ = A_MOV_LSL(4, 4, 8);       b.pc += 4;   /* 0x9400 */
    *b.c++ = A_MOV_IMM(6, 224);        b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 0);          b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0);          b.pc += 4;
    uint32_t font_zero_loop = b.pc;
    *b.c++ = A_STMIA(4, 0x0003);       b.pc += 4;
    *b.c++ = A_SUBS_IMM(6, 6, 1);      b.pc += 4;
    *b.c++ = A_BNE(b.pc, font_zero_loop);b.pc += 4;
    *b.c++ = A_MOV_IMM(4, 0x94);       b.pc += 4;
    *b.c++ = A_MOV_LSL(4, 4, 8);       b.pc += 4;   /* 0x9400 */
    *b.c++ = A_MOV_IMM(6, 64);         b.pc += 4;
    uint32_t font_copy_loop = b.pc;
    *b.c++ = A_LDMIA(5, 0x0003);       b.pc += 4;
    *b.c++ = A_STMIA(4, 0x0003);       b.pc += 4;
    *b.c++ = A_SUBS_IMM(6, 6, 1);      b.pc += 4;
    *b.c++ = A_BNE(b.pc, font_copy_loop);b.pc += 4;

    /* The first user-mode turn: set a user stack, write a marker through the
     * logical RAM mapping, then issue SWI 0 for each byte of the banner. */
    *b.c++ = A_MOV_IMM(13, 0x9000); b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0x55); b.pc += 4;
    *b.c++ = A_MOV_IMM(2, 0x60); b.pc += 4;
    *b.c++ = A_STR(1, 2, 0); b.pc += 4;
    *b.c++ = A_MOV_IMM(4, 0x38); b.pc += 4;
    *b.c++ = A_MOV_LSL(4, 4, 20); b.pc += 4;
    *b.c++ = A_ADD_IMM(4, 4, R2_BANNER_OFF & 0xFF0000u); b.pc += 4;
    *b.c++ = A_ADD_IMM(4, 4, R2_BANNER_OFF & 0xFF00u); b.pc += 4;
    *b.c++ = A_ADD_IMM(4, 4, R2_BANNER_OFF & 0xFFu); b.pc += 4;
    uint32_t banner_loop = b.pc;
    *b.c++ = A_LDRB(0, 4, 0);         b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0);         b.pc += 4;
    rom_emit_branch(&b, "i_banner_done", 0x0A000000u);
    *b.c++ = A_MOV_IMM(12, 0);        b.pc += 4;
    *b.c++ = A_SWI(0);                b.pc += 4;
    *b.c++ = A_ADD_IMM(4, 4, 1);      b.pc += 4;
    *b.c++ = A_B(b.pc, banner_loop);    b.pc += 4;
    uint32_t banner_done = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "banner_done", banner_done);
    rom_patch_name(&b, "i_banner_done", "banner_done");
    *b.c++ = A_MOV_IMM(12, 3);        b.pc += 4;
    *b.c++ = A_SWI(3);                b.pc += 4;   /* OS_NewLine */

    /* Supervisor prompt: emit "* " through OS_WriteC, then idle. */
    *b.c++ = A_MOV_IMM(0, '*');       b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 0);        b.pc += 4;
    *b.c++ = A_SWI(0);                b.pc += 4;
    *b.c++ = A_MOV_IMM(0, ' ');       b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 0);        b.pc += 4;
    *b.c++ = A_SWI(0);                b.pc += 4;

    /* R200-A02: the zero-page KERN marker/vectors (0x300/0x304/0x308)
     * and the KERN workspace block at 0x1F10 are published by the
     * descriptor pass, not by bespoke stores here.  r2 still needs the
     * 0x300 base for the FileSwitch control block below. */
    *b.c++ = A_MOV_IMM(2, 0x30);      b.pc += 4;
    *b.c++ = A_MOV_LSL(2, 2, 4);      b.pc += 4;   /* 0x300 */


    /* FileSwitch control block: magic "FSW1", operation-table pointer and
     * the counters used to validate routing. */
    *b.c++ = A_MOV_IMM(1, 0x46);      b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 24);     b.pc += 4;
    *b.c++ = A_MOV_IMM(3, 0x53);      b.pc += 4;
    *b.c++ = A_MOV_LSL(3, 3, 16);     b.pc += 4;
    *b.c++ = A_ORR_REG(1, 1, 3);      b.pc += 4;
    *b.c++ = A_MOV_IMM(3, 0x57);      b.pc += 4;
    *b.c++ = A_MOV_LSL(3, 3, 8);      b.pc += 4;
    *b.c++ = A_ORR_REG(1, 1, 3);      b.pc += 4;
    *b.c++ = A_ORR_IMM(1, 1, 0x31);   b.pc += 4;   /* "FSW1" */
    *b.c++ = A_STR(1, 2, 0x0C);       b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0x38);      b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 20);     b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, R2_FS_TABLE_OFF & 0xFF0000u); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, R2_FS_TABLE_OFF & 0xFF00u);   b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, R2_FS_TABLE_OFF & 0xFFu);     b.pc += 4;
    *b.c++ = A_STR(1, 2, 0x10);       b.pc += 4;   /* dispatch table */
    *b.c++ = A_MOV_IMM(1, 0);         b.pc += 4;
    *b.c++ = A_STR(1, 2, 0x14);       b.pc += 4;   /* open files */
    *b.c++ = A_STR(1, 2, 0x18);       b.pc += 4;   /* routed ops */
    *b.c++ = A_STR(1, 2, 0x1C);       b.pc += 4;   /* last op */
    *b.c++ = A_STR(1, 2, 0x20);       b.pc += 4;   /* bytes transferred */

    /* Filing-system identity: number 1, name ResourceFS, version 1.00. */
    *b.c++ = A_MOV_IMM(1, 1);         b.pc += 4;
    *b.c++ = A_STR(1, 2, 0x24);       b.pc += 4;   /* active FS number */
    *b.c++ = A_MOV_IMM(1, 0x38);      b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 20);     b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, R2_FS_NAME_OFF & 0xFF0000u); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, R2_FS_NAME_OFF & 0xFF00u);   b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, R2_FS_NAME_OFF & 0xFFu);     b.pc += 4;
    *b.c++ = A_STR(1, 2, 0x28);       b.pc += 4;   /* FS name pointer */
    *b.c++ = A_MOV_IMM(1, 1);         b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 16);     b.pc += 4;
    *b.c++ = A_STR(1, 2, 0x2C);       b.pc += 4;   /* FS version 1.00 */
    *b.c++ = A_MOV_IMM(1, 0);         b.pc += 4;
    *b.c++ = A_STR(1, 2, 0x30);       b.pc += 4;   /* FS match count */
    *b.c++ = A_STR(1, 2, 0x34);       b.pc += 4;   /* FS reject count */

    /* Copy the ROM mount template into a writable RAM table at 0x1600 and
     * publish it as the live mount table. */
    *b.c++ = A_MOV_IMM(4, 0x38);      b.pc += 4;
    *b.c++ = A_MOV_LSL(4, 4, 20);     b.pc += 4;
    *b.c++ = A_ADD_IMM(4, 4, R2_FS_MOUNT_OFF & 0xFF0000u); b.pc += 4;
    *b.c++ = A_ADD_IMM(4, 4, R2_FS_MOUNT_OFF & 0xFF00u);   b.pc += 4;
    *b.c++ = A_ADD_IMM(4, 4, R2_FS_MOUNT_OFF & 0xFFu);     b.pc += 4;
    *b.c++ = A_MOV_IMM(5, 0x16);      b.pc += 4;
    *b.c++ = A_MOV_LSL(5, 5, 8);      b.pc += 4;   /* 0x1600 */
    for (int i = 0; i < 8; i++) {
        *b.c++ = A_LDR(6, 4, (uint32_t)(i * 4)); b.pc += 4;
        *b.c++ = A_STR(6, 5, (uint32_t)(i * 4)); b.pc += 4;
    }
    *b.c++ = A_STR(5, 2, 0x38);       b.pc += 4;   /* RAM mount table */
    *b.c++ = A_MOV_IMM(1, 1);         b.pc += 4;
    *b.c++ = A_STR(1, 2, 0x3C);       b.pc += 4;   /* mount count */

    /* Published SWI dispatch table and matched-dispatch counter. */
    *b.c++ = A_MOV_IMM(1, 0x38);      b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 20);     b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, R2_SWI_TABLE_OFF & 0xFF0000u); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, R2_SWI_TABLE_OFF & 0xFF00u);   b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, R2_SWI_TABLE_OFF & 0xFFu);     b.pc += 4;
    *b.c++ = A_STR(1, 2, 0x78);       b.pc += 4;   /* table pointer */
    *b.c++ = A_MOV_IMM(1, 25);        b.pc += 4;
    *b.c++ = A_STR(1, 2, 0x7C);       b.pc += 4;   /* SWI table entries */
    *b.c++ = A_MOV_IMM(1, 15);        b.pc += 4;
    *b.c++ = A_STR(1, 2, 0xCC);       b.pc += 4;   /* FS operation entries */

    /* Initialise a single free heap block at 0x20000. */
    *b.c++ = A_MOV_IMM(1, 2);         b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 16);     b.pc += 4;   /* 0x20000 */
    *b.c++ = A_MOV_IMM(3, 0xFF);      b.pc += 4;
    *b.c++ = A_MOV_LSL(3, 3, 8);      b.pc += 4;
    *b.c++ = A_SUB_IMM(3, 3, 12);     b.pc += 4;   /* 0xFFF4 */
    *b.c++ = A_STR(3, 1, 0);          b.pc += 4;   /* block size */
    *b.c++ = A_MOV_IMM(3, 0);         b.pc += 4;
    *b.c++ = A_STR(3, 1, 4);          b.pc += 4;   /* free */
    *b.c++ = A_STR(3, 1, 8);          b.pc += 4;   /* next = 0 */

    /* Kernel module area: copy the four static headers into RAM at 0x10000
     * and relink them there as the kernel's module list. */
    uint32_t module_init_pc[4];
    *b.c++ = A_MOV_IMM(0, 0x38);      b.pc += 4;
    *b.c++ = A_MOV_LSL(0, 0, 20);     b.pc += 4;
    *b.c++ = A_ADD_IMM(0, 0, R2_MODULE_OFF & 0xFF0000u); b.pc += 4;
    *b.c++ = A_ADD_IMM(0, 0, R2_MODULE_OFF & 0xFF00u);   b.pc += 4;
    *b.c++ = A_ADD_IMM(0, 0, R2_MODULE_OFF & 0xFFu);     b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 1);         b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 16);     b.pc += 4;
    *b.c++ = A_MOV_IMM(2, 8);         b.pc += 4;
    uint32_t modcopy_loop = b.pc;
    *b.c++ = A_LDMIA(0, 0x07F8u);     b.pc += 4;
    *b.c++ = A_STMIA(1, 0x07F8u);     b.pc += 4;
    *b.c++ = A_SUBS_IMM(2, 2, 1);     b.pc += 4;
    *b.c++ = A_BNE(b.pc, modcopy_loop);  b.pc += 4;
    *b.c++ = A_MOV_IMM(3, 1);         b.pc += 4;
    *b.c++ = A_MOV_LSL(3, 3, 16);     b.pc += 4;   /* 0x10000 */
    *b.c++ = A_ADD_IMM(4, 3, 0x40);   b.pc += 4;
    *b.c++ = A_STR(4, 3, 0);          b.pc += 4;
    *b.c++ = A_ADD_IMM(4, 3, 0x80);   b.pc += 4;
    *b.c++ = A_STR(4, 3, 0x40);       b.pc += 4;
    *b.c++ = A_ADD_IMM(4, 3, 0xC0);   b.pc += 4;
    *b.c++ = A_STR(4, 3, 0x80);       b.pc += 4;
    *b.c++ = A_MOV_IMM(4, 0);         b.pc += 4;
    *b.c++ = A_STR(4, 3, 0xC0);       b.pc += 4;
    /* Point the RAM copy of RESOURCEFS at a command table whose code offset
     * is relative to the RAM module header. */
    *b.c++ = A_MOV_IMM(4, 0x38);      b.pc += 4;
    *b.c++ = A_MOV_LSL(4, 4, 20);     b.pc += 4;
    *b.c++ = A_ADD_IMM(4, 4, R2_MODULE4_CMD_RAM_TABLE_OFF & 0xFF0000u); b.pc += 4;
    *b.c++ = A_ADD_IMM(4, 4, R2_MODULE4_CMD_RAM_TABLE_OFF & 0xFF00u);   b.pc += 4;
    *b.c++ = A_ADD_IMM(4, 4, R2_MODULE4_CMD_RAM_TABLE_OFF & 0xFFu);     b.pc += 4;
    *b.c++ = A_STR(4, 3, 0xD8);       b.pc += 4;   /* header4 + 24 (help/command keyword table) */
    *b.c++ = A_MOV_IMM(4, 1);         b.pc += 4;
    *b.c++ = A_MOV_LSL(4, 4, 16);     b.pc += 4;   /* RAM module head */
    /* R200-A02: apply workspace defaults through one descriptor pass
     * (0x564 module-list head = 0x10000; 0x68 module count = 0) instead of
     * bespoke per-field stores. */
    rom_emit_branch(&b, "i_reloc_ws", 0xEB000000u);
    /* R200-A04: two service dispatches.  &46 is claimed by module 0
     * (chain stops); &27 is not claimed, so module 1 also runs. */
    /* OS_Byte 143: R1=service, R2=value; returns R1=0 if claimed or 255
     * otherwise, with R2 passed through.  &46 is claimed, &27 is not. */
    *b.c++ = A_MOV_IMM(0, 143);       b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0x46);      b.pc += 4;
    *b.c++ = A_MOV_IMM(2, 0x55);      b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 6);        b.pc += 4;
    *b.c++ = A_SWI(6);                b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 1);         b.pc += 4;
    *b.c++ = A_MOV_LSL(6, 6, 16);     b.pc += 4;   /* 0x10000 */
    *b.c++ = A_ADD_IMM(6, 6, 0x100);  b.pc += 4;   /* 0x10100 */
    *b.c++ = A_STR(1, 6, 0x18);       b.pc += 4;   /* claimed flag @0x10118 */
    *b.c++ = A_STR(2, 6, 0x1C);       b.pc += 4;   /* returned value @0x1011C */
    *b.c++ = A_MOV_IMM(0, 143);       b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0x27);      b.pc += 4;
    *b.c++ = A_MOV_IMM(2, 0x66);      b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 6);        b.pc += 4;
    *b.c++ = A_SWI(6);                b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 1);         b.pc += 4;
    *b.c++ = A_MOV_LSL(6, 6, 16);     b.pc += 4;
    *b.c++ = A_ADD_IMM(6, 6, 0x100);  b.pc += 4;   /* 0x10100 */
    *b.c++ = A_STR(1, 6, 0x20);       b.pc += 4;   /* claimed flag @0x10120 */
    *b.c++ = A_STR(2, 6, 0x24);       b.pc += 4;   /* returned value @0x10124 */
    uint32_t chain_loop = b.pc;
    *b.c++ = A_CMP_IMM(4, 0);         b.pc += 4;
    rom_emit_branch(&b, "i_chain_done", 0x0A000000u);
    *b.c++ = A_LDR(5, 4, 4);          b.pc += 4;   /* module init entry (real +4) */
    *b.c++ = A_MOV_IMM(0, 0);         b.pc += 4;   /* R0 = module flags */
    *b.c++ = A_MOV_REG(12, 4);        b.pc += 4;   /* R12 = private word (header) */
    *b.c++ = A_MOV_REG(14, 15);       b.pc += 4;   /* lr = return address */
    *b.c++ = A_MOV_REG(15, 5);        b.pc += 4;   /* jump to init */
    *b.c++ = A_MOV_IMM(2, 0x68);      b.pc += 4;
    *b.c++ = A_LDR(1, 2, 0);          b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, 1);      b.pc += 4;
    *b.c++ = A_STR(1, 2, 0);          b.pc += 4;   /* count++ */
    *b.c++ = A_LDR(4, 4, 0);          b.pc += 4;   /* next module */
    *b.c++ = A_B(b.pc, chain_loop);     b.pc += 4;
    uint32_t chain_done = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "chain_done", chain_done);
    rom_patch_name(&b, "i_chain_done", "chain_done");

    /* Workspace relocation pass: R0 = descriptor table; each entry is
     * { addr, value }; 0xFFFFFFFF addr terminates.  A single pass builds
     * the runtime workspace fields from the ROM descriptor. */
    rom_emit_branch(&b, "i_skip_rw", 0xEA000000u);
    relocate_ws_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "relocate_ws_pc", relocate_ws_pc);
    *b.c++ = A_STMDB(13, 0x4010u);    b.pc += 4;   /* save r4, lr */
    *b.c++ = A_MOV_IMM(0, 0x38);      b.pc += 4;
    *b.c++ = A_MOV_LSL(0, 0, 20);     b.pc += 4;
    *b.c++ = A_ADD_IMM(0, 0, R2_WS_DESC_OFF & 0xFF0000u); b.pc += 4;
    *b.c++ = A_ADD_IMM(0, 0, R2_WS_DESC_OFF & 0xFF00u);   b.pc += 4;
    *b.c++ = A_ADD_IMM(0, 0, R2_WS_DESC_OFF & 0xFFu);     b.pc += 4;
    uint32_t rw_loop = b.pc;
    *b.c++ = A_LDR(1, 0, 0);          b.pc += 4;   /* addr */
    *b.c++ = A_CMN_IMM(1, 1);         b.pc += 4;   /* == 0xFFFFFFFF? */
    rom_emit_branch(&b, "i_rw_done", 0x0A000000u);
    *b.c++ = A_LDR(2, 0, 4);          b.pc += 4;   /* value */
    *b.c++ = A_STR(2, 1, 0);          b.pc += 4;
    *b.c++ = A_ADD_IMM(0, 0, 8);      b.pc += 4;
    *b.c++ = A_B(b.pc, rw_loop);        b.pc += 4;
    uint32_t rw_done = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "rw_done", rw_done);
    *b.c++ = A_LDMIA(13, 0x4010u);    b.pc += 4;
    *b.c++ = A_MOV_REG(15, 14);       b.pc += 4;
    rom_patch_name(&b, "i_rw_done", "rw_done");
    rom_patch_name(&b, "i_reloc_ws", "relocate_ws_pc");
    rom_patch_value(&b, "i_skip_rw", ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4);

    /* R200-A03: finalisation pass.  Walk the module chain in reverse order
     * (last initialised first) and call each non-zero +8 finaliser. */
    *b.c++ = A_MOV_IMM(7, 4);         b.pc += 4;   /* module count */
    uint32_t fin_outer = b.pc;
    *b.c++ = A_CMP_IMM(7, 0);         b.pc += 4;
    rom_emit_branch(&b, "i_fin_done", 0x0A000000u);
    *b.c++ = A_SUB_IMM(7, 7, 1);      b.pc += 4;
    *b.c++ = A_MOV_IMM(4, 0x56);      b.pc += 4;
    *b.c++ = A_MOV_LSL(4, 4, 4);      b.pc += 4;
    *b.c++ = A_ADD_IMM(4, 4, 4);      b.pc += 4;   /* 0x564 */
    *b.c++ = A_LDR(4, 4, 0);          b.pc += 4;   /* head */
    *b.c++ = A_MOV_REG(6, 7);         b.pc += 4;   /* steps = index */
    uint32_t fin_walk = b.pc;
    *b.c++ = A_CMP_IMM(6, 0);         b.pc += 4;
    rom_emit_branch(&b, "i_fin_this", 0x0A000000u);
    *b.c++ = A_LDR(4, 4, 0);          b.pc += 4;
    *b.c++ = A_SUB_IMM(6, 6, 1);      b.pc += 4;
    *b.c++ = A_B(b.pc, fin_walk);       b.pc += 4;
    uint32_t fin_this = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "fin_this", fin_this);
    *b.c++ = A_LDR(5, 4, 8);          b.pc += 4;   /* +8 finalise */
    *b.c++ = A_CMP_IMM(5, 0);         b.pc += 4;
    rom_emit_branch(&b, "i_fin_next", 0x0A000000u);
    *b.c++ = A_MOV_REG(8, 5);         b.pc += 4;
    rom_emit_branch(&b, "i_fin_call", 0xEB000000u);
    uint32_t fin_next = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "fin_next", fin_next);
    *b.c++ = A_B(b.pc, fin_outer);      b.pc += 4;
    uint32_t fin_done = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "fin_done", fin_done);
    rom_patch_name(&b, "i_fin_done", "fin_done");
    rom_patch_name(&b, "i_fin_this", "fin_this");
    rom_patch_name(&b, "i_fin_next", "fin_next");

    /* Select ResourceFS through OS_FSControl (SWI 29): deselect, select by
     * name, then read back the active FS identity. */
    *b.c++ = A_MOV_IMM(0, 1);         b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 29);       b.pc += 4;
    *b.c++ = A_SWI(29);               b.pc += 4;   /* deselect */

    *b.c++ = A_MOV_IMM(0, 0);         b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0x38);      b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 20);     b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, R2_FS_NAME_OFF & 0xFF0000u); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, R2_FS_NAME_OFF & 0xFF00u);   b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, R2_FS_NAME_OFF & 0xFFu);     b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 29);       b.pc += 4;
    *b.c++ = A_SWI(29);               b.pc += 4;   /* select ResourceFS */
    *b.c++ = A_MOV_IMM(0, 21);        b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 29);       b.pc += 4;
    *b.c++ = A_SWI(29);               b.pc += 4;   /* read FS identity */

    *b.c++ = A_MOV_IMM(0, 2);         b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0x38);      b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 20);     b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, R2_TESTFS_NAME_OFF & 0xFF0000u); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, R2_TESTFS_NAME_OFF & 0xFF00u);   b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, R2_TESTFS_NAME_OFF & 0xFFu);     b.pc += 4;
    *b.c++ = A_MOV_IMM(2, 9);         b.pc += 4;
    *b.c++ = A_MOV_IMM(3, 1);         b.pc += 4;
    *b.c++ = A_MOV_LSL(3, 3, 16);     b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 29);       b.pc += 4;
    *b.c++ = A_SWI(29);               b.pc += 4;   /* add TESTFS */
    *b.c++ = A_MOV_IMM(0, 3);         b.pc += 4;
    *b.c++ = A_MOV_IMM(2, 9);         b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 29);       b.pc += 4;
    *b.c++ = A_SWI(29);               b.pc += 4;   /* remove TESTFS */

    /* Walk the resource descriptor table via OS_WriteS (SWI 1). */
    *b.c++ = A_MOV_IMM(4, 0x38);      b.pc += 4;
    *b.c++ = A_MOV_LSL(4, 4, 20);     b.pc += 4;
    *b.c++ = A_ADD_IMM(4, 4, R2_RESOURCE_TABLE_OFF & 0xFF0000u); b.pc += 4;
    *b.c++ = A_ADD_IMM(4, 4, R2_RESOURCE_TABLE_OFF & 0xFF00u);   b.pc += 4;
    *b.c++ = A_ADD_IMM(4, 4, R2_RESOURCE_TABLE_OFF & 0xFFu);     b.pc += 4;
    uint32_t res_loop = b.pc;
    *b.c++ = A_LDR_POST(0, 4, 4);     b.pc += 4;   /* name pointer */
    *b.c++ = A_CMP_IMM(0, 0);         b.pc += 4;
    rom_emit_branch(&b, "i_res_done", 0x0A000000u);
    *b.c++ = A_MOV_IMM(12, 1);        b.pc += 4;
    *b.c++ = A_SWI(1);                b.pc += 4;   /* OS_WriteS */
    *b.c++ = A_MOV_IMM(12, 3);        b.pc += 4;
    *b.c++ = A_SWI(3);                b.pc += 4;   /* OS_NewLine */
    *b.c++ = A_ADD_IMM(4, 4, 8);      b.pc += 4;   /* skip data pointer + size */
    *b.c++ = A_B(b.pc, res_loop);       b.pc += 4;
    uint32_t res_done = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "res_done", res_done);
    rom_patch_name(&b, "i_res_done", "res_done");

    /* Initialise the RAMFS file record at 0x3000. */
    *b.c++ = A_MOV_IMM(1, 0x30);      b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 8);      b.pc += 4;   /* 0x3000 */
    *b.c++ = A_MOV_IMM(2, 0x38);      b.pc += 4;
    *b.c++ = A_MOV_LSL(2, 2, 20);     b.pc += 4;
    *b.c++ = A_ADD_IMM(2, 2, R2_RAMFILE_NAME_OFF & 0xFF0000u); b.pc += 4;
    *b.c++ = A_ADD_IMM(2, 2, R2_RAMFILE_NAME_OFF & 0xFF00u);   b.pc += 4;
    *b.c++ = A_ADD_IMM(2, 2, R2_RAMFILE_NAME_OFF & 0xFFu);     b.pc += 4;
    *b.c++ = A_STR(2, 1, 0);          b.pc += 4;   /* name */
    *b.c++ = A_MOV_IMM(2, 0x31);      b.pc += 4;
    *b.c++ = A_MOV_LSL(2, 2, 8);      b.pc += 4;   /* 0x3100 */
    *b.c++ = A_STR(2, 1, 4);          b.pc += 4;   /* data */
    *b.c++ = A_MOV_IMM(2, 0);         b.pc += 4;
    *b.c++ = A_STR(2, 1, 8);          b.pc += 4;   /* size */
    *b.c++ = A_STR(2, 1, 12);         b.pc += 4;   /* capacity */

    /* RAMFS exercise: register and select RAMFS, save a RAM file, read it
     * back through a handle, delete it, then return to ResourceFS. */
    *b.c++ = A_MOV_IMM(0, 2);         b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0x38);      b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 20);     b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, R2_RAMFS_NAME_OFF & 0xFF0000u); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, R2_RAMFS_NAME_OFF & 0xFF00u);   b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, R2_RAMFS_NAME_OFF & 0xFFu);     b.pc += 4;
    *b.c++ = A_MOV_IMM(2, 2);         b.pc += 4;
    *b.c++ = A_MOV_IMM(3, 1);         b.pc += 4;
    *b.c++ = A_MOV_LSL(3, 3, 16);     b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 29);       b.pc += 4;
    *b.c++ = A_SWI(29);               b.pc += 4;   /* add RAMFS */
    *b.c++ = A_MOV_IMM(0, 0);         b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0x38);      b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 20);     b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, R2_RAMFS_NAME_OFF & 0xFF0000u); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, R2_RAMFS_NAME_OFF & 0xFF00u);   b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, R2_RAMFS_NAME_OFF & 0xFFu);     b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 29);       b.pc += 4;
    *b.c++ = A_SWI(29);               b.pc += 4;   /* select RAMFS */
    *b.c++ = A_MOV_IMM(4, 0x3E8);     b.pc += 4;
    *b.c++ = A_MOV_IMM(5, 0x324);     b.pc += 4;
    *b.c++ = A_LDR(5, 5, 0);          b.pc += 4;
    *b.c++ = A_STR(5, 4, 0);          b.pc += 4;   /* active FS marker */

    *b.c++ = A_MOV_IMM(0, 1);         b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0x38);      b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 20);     b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, R2_RAMFILE_NAME_OFF & 0xFF0000u); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, R2_RAMFILE_NAME_OFF & 0xFF00u);   b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, R2_RAMFILE_NAME_OFF & 0xFFu);     b.pc += 4;
    *b.c++ = A_MOV_IMM(4, 0x38);      b.pc += 4;
    *b.c++ = A_MOV_LSL(4, 4, 20);     b.pc += 4;
    *b.c++ = A_ADD_IMM(4, 4, R2_RAMDATA_OFF & 0xFF0000u); b.pc += 4;
    *b.c++ = A_ADD_IMM(4, 4, R2_RAMDATA_OFF & 0xFF00u);   b.pc += 4;
    *b.c++ = A_ADD_IMM(4, 4, R2_RAMDATA_OFF & 0xFFu);     b.pc += 4;
    *b.c++ = A_ADD_IMM(5, 4, 8);      b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 8);        b.pc += 4;
    *b.c++ = A_SWI(8);                b.pc += 4;   /* save RAMFILE */
    *b.c++ = A_MOV_IMM(0, 0);         b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0x38);      b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 20);     b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, R2_RAMFILE_NAME_OFF & 0xFF0000u); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, R2_RAMFILE_NAME_OFF & 0xFF00u);   b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, R2_RAMFILE_NAME_OFF & 0xFFu);     b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 8);        b.pc += 4;
    *b.c++ = A_SWI(8);                b.pc += 4;   /* RAMFILE metadata */

    /* Append three bytes through OS_BPut: open for update, seek to the end,
     * write, close, then refresh the metadata length. */
    *b.c++ = A_MOV_IMM(0, 0xC0);      b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0x38);      b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 20);     b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, R2_RAMFILE_NAME_OFF & 0xFF0000u); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, R2_RAMFILE_NAME_OFF & 0xFF00u);   b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, R2_RAMFILE_NAME_OFF & 0xFFu);     b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 13);       b.pc += 4;
    *b.c++ = A_SWI(13);               b.pc += 4;
    *b.c++ = A_MOV_IMM(4, 0x400);     b.pc += 4;
    *b.c++ = A_STR(0, 4, 0);          b.pc += 4;   /* handle */
    *b.c++ = A_MOV_IMM(1, 3);         b.pc += 4;
    *b.c++ = A_MOV_IMM(2, 8);         b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 0x400);     b.pc += 4;
    *b.c++ = A_LDR(0, 0, 0);          b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 9);        b.pc += 4;
    *b.c++ = A_SWI(9);                b.pc += 4;   /* seek to 8 */
    *b.c++ = A_MOV_IMM(0, 0x400);     b.pc += 4;
    *b.c++ = A_LDR(0, 0, 0);          b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0x58);      b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 11);       b.pc += 4;
    *b.c++ = A_SWI(11);               b.pc += 4;   /* 'X' */
    *b.c++ = A_MOV_IMM(0, 0x400);     b.pc += 4;
    *b.c++ = A_LDR(0, 0, 0);          b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0x59);      b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 11);       b.pc += 4;
    *b.c++ = A_SWI(11);               b.pc += 4;   /* 'Y' */
    *b.c++ = A_MOV_IMM(0, 0x400);     b.pc += 4;
    *b.c++ = A_LDR(0, 0, 0);          b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0x5A);      b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 11);       b.pc += 4;
    *b.c++ = A_SWI(11);               b.pc += 4;   /* 'Z' */
    *b.c++ = A_MOV_IMM(0, 0);         b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0x400);     b.pc += 4;
    *b.c++ = A_LDR(1, 1, 0);          b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 13);       b.pc += 4;
    *b.c++ = A_SWI(13);               b.pc += 4;   /* close */
    *b.c++ = A_MOV_IMM(0, 0);         b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0x38);      b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 20);     b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, R2_RAMFILE_NAME_OFF & 0xFF0000u); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, R2_RAMFILE_NAME_OFF & 0xFF00u);   b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, R2_RAMFILE_NAME_OFF & 0xFFu);     b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 8);        b.pc += 4;
    *b.c++ = A_SWI(8);                b.pc += 4;   /* metadata after append */

    *b.c++ = A_MOV_IMM(0, 0x40);      b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0x38);      b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 20);     b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, R2_RAMFILE_NAME_OFF & 0xFF0000u); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, R2_RAMFILE_NAME_OFF & 0xFF00u);   b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, R2_RAMFILE_NAME_OFF & 0xFFu);     b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 13);       b.pc += 4;
    *b.c++ = A_SWI(13);               b.pc += 4;   /* open RAMFILE */
    *b.c++ = A_MOV_IMM(4, 0x3E0);     b.pc += 4;
    *b.c++ = A_MOV_IMM(5, 0);         b.pc += 4;
    *b.c++ = A_STR(5, 4, 0);          b.pc += 4;   /* count */
    *b.c++ = A_MOV_IMM(4, 0x3E4);     b.pc += 4;
    *b.c++ = A_STR(5, 4, 0);          b.pc += 4;   /* checksum */
    uint32_t ram_read_loop = b.pc;
    *b.c++ = A_MOV_IMM(0, 0x1400u);   b.pc += 4;   /* handle 1 */
    *b.c++ = A_LDR(0, 0, 0);          b.pc += 4;   /* in-use == 0 means EOF */
    *b.c++ = A_CMP_IMM(0, 0);         b.pc += 4;
    rom_emit_branch(&b, "i_ram_read_end", 0x0A000000u);
    *b.c++ = A_MOV_IMM(5, 0x1400u);   b.pc += 4;
    *b.c++ = A_LDR(1, 5, 12);         b.pc += 4;   /* pos */
    *b.c++ = A_LDR(2, 5, 8);          b.pc += 4;   /* extent */
    *b.c++ = A_CMP_R(1, 2);           b.pc += 4;
    rom_emit_branch(&b, "i_ram_read_end2", 0xAA000000u);
    *b.c++ = A_LDR(3, 5, 4);          b.pc += 4;   /* data */
    *b.c++ = A_ADD_REG(3, 3, 1);      b.pc += 4;
    *b.c++ = A_LDRB(0, 3, 0);         b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0x3E4);     b.pc += 4;
    *b.c++ = A_LDR(2, 1, 0);          b.pc += 4;
    *b.c++ = A_ADD_REG(2, 2, 0);      b.pc += 4;
    *b.c++ = A_STR(2, 1, 0);          b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0x3E0);     b.pc += 4;
    *b.c++ = A_LDR(2, 1, 0);          b.pc += 4;
    *b.c++ = A_ADD_IMM(2, 2, 1);      b.pc += 4;
    *b.c++ = A_STR(2, 1, 0);          b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0x1400u);   b.pc += 4;
    *b.c++ = A_LDR(2, 1, 12);         b.pc += 4;
    *b.c++ = A_ADD_IMM(2, 2, 1);      b.pc += 4;
    *b.c++ = A_STR(2, 1, 12);         b.pc += 4;
    *b.c++ = A_B(b.pc, ram_read_loop);  b.pc += 4;
    uint32_t ram_read_end_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "ram_read_end_pc", ram_read_end_pc);
    rom_patch_name(&b, "i_ram_read_end", "ram_read_end_pc");
    rom_patch_name(&b, "i_ram_read_end2", "ram_read_end_pc");
    *b.c++ = A_MOV_IMM(0, 0);         b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 1);         b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 13);       b.pc += 4;
    *b.c++ = A_SWI(13);               b.pc += 4;   /* close RAMFILE */
    *b.c++ = A_MOV_IMM(0, 6);         b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0x38);      b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 20);     b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, R2_RAMFILE_NAME_OFF & 0xFF0000u); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, R2_RAMFILE_NAME_OFF & 0xFF00u);   b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, R2_RAMFILE_NAME_OFF & 0xFFu);     b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 8);        b.pc += 4;
    *b.c++ = A_SWI(8);                b.pc += 4;   /* delete RAMFILE */
    *b.c++ = A_MOV_IMM(0, 0);         b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0x38);      b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 20);     b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, R2_FS_NAME_OFF & 0xFF0000u); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, R2_FS_NAME_OFF & 0xFF00u);   b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, R2_FS_NAME_OFF & 0xFFu);     b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 29);       b.pc += 4;
    *b.c++ = A_SWI(29);               b.pc += 4;   /* reselect ResourceFS */

    /* Register ADFS as a selectable filing system.  It has no operation
     * table entries yet, so file I/O is rejected rather than faked. */
    *b.c++ = A_MOV_IMM(0, 2);         b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0x38);      b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 20);     b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, R2_ADFS_NAME_OFF & 0xFF0000u); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, R2_ADFS_NAME_OFF & 0xFF00u);   b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, R2_ADFS_NAME_OFF & 0xFFu);     b.pc += 4;
    *b.c++ = A_MOV_IMM(2, 3);         b.pc += 4;   /* FS number 3 */
    *b.c++ = A_MOV_IMM(3, 1);         b.pc += 4;
    *b.c++ = A_MOV_LSL(3, 3, 16);     b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 29);       b.pc += 4;
    *b.c++ = A_SWI(29);               b.pc += 4;   /* add ADFS */
    *b.c++ = A_MOV_IMM(0, 0);         b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0x38);      b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 20);     b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, R2_ADFS_NAME_OFF & 0xFF0000u); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, R2_ADFS_NAME_OFF & 0xFF00u);   b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, R2_ADFS_NAME_OFF & 0xFFu);     b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 29);       b.pc += 4;
    *b.c++ = A_SWI(29);               b.pc += 4;   /* select ADFS */

    *b.c++ = A_MOV_IMM(4, 0x470);     b.pc += 4;
    *b.c++ = A_MOV_IMM(5, 0x324);     b.pc += 4;
    *b.c++ = A_LDR(5, 5, 0);          b.pc += 4;
    *b.c++ = A_STR(5, 4, 0);          b.pc += 4;   /* active FS after ADFS select */
    *b.c++ = A_MOV_IMM(0, 0);         b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0x38);      b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 20);     b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, R2_FS_NAME_OFF & 0xFF0000u); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, R2_FS_NAME_OFF & 0xFF00u);   b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, R2_FS_NAME_OFF & 0xFFu);     b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 29);       b.pc += 4;
    *b.c++ = A_SWI(29);               b.pc += 4;   /* reselect ResourceFS */
    *b.c++ = A_MOV_IMM(4, 0x480);     b.pc += 4;
    *b.c++ = A_MOV_IMM(5, 0x324);     b.pc += 4;
    *b.c++ = A_LDR(5, 5, 0);          b.pc += 4;
    *b.c++ = A_STR(5, 4, 0);          b.pc += 4;   /* active FS after reselect */

    /* Writable ResourceFS overlay: initialise the SCRATCH record and save
     * the initial PERSIST! payload through OS_File reason 1. */
    *b.c++ = A_MOV_IMM(1, 0x32);      b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 8);      b.pc += 4;   /* 0x3200 */
    *b.c++ = A_MOV_IMM(2, 0x38);      b.pc += 4;
    *b.c++ = A_MOV_LSL(2, 2, 20);     b.pc += 4;
    *b.c++ = A_ADD_IMM(2, 2, R2_SCRATCH_NAME_OFF & 0xFF0000u); b.pc += 4;
    *b.c++ = A_ADD_IMM(2, 2, R2_SCRATCH_NAME_OFF & 0xFF00u);   b.pc += 4;
    *b.c++ = A_ADD_IMM(2, 2, R2_SCRATCH_NAME_OFF & 0xFFu);     b.pc += 4;
    *b.c++ = A_STR(2, 1, 0);          b.pc += 4;
    *b.c++ = A_MOV_IMM(2, 0x33);      b.pc += 4;
    *b.c++ = A_MOV_LSL(2, 2, 8);      b.pc += 4;
    *b.c++ = A_STR(2, 1, 4);          b.pc += 4;
    *b.c++ = A_MOV_IMM(2, 0);         b.pc += 4;
    *b.c++ = A_STR(2, 1, 8);          b.pc += 4;
    *b.c++ = A_STR(2, 1, 12);         b.pc += 4;

    *b.c++ = A_MOV_IMM(0, 1);         b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0x38);      b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 20);     b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, R2_SCRATCH_NAME_OFF & 0xFF0000u); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, R2_SCRATCH_NAME_OFF & 0xFF00u);   b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, R2_SCRATCH_NAME_OFF & 0xFFu);     b.pc += 4;
    *b.c++ = A_MOV_IMM(4, 0x38);      b.pc += 4;
    *b.c++ = A_MOV_LSL(4, 4, 20);     b.pc += 4;
    *b.c++ = A_ADD_IMM(4, 4, R2_PERSIST_OFF & 0xFF0000u); b.pc += 4;
    *b.c++ = A_ADD_IMM(4, 4, R2_PERSIST_OFF & 0xFF00u);   b.pc += 4;
    *b.c++ = A_ADD_IMM(4, 4, R2_PERSIST_OFF & 0xFFu);     b.pc += 4;
    *b.c++ = A_ADD_IMM(5, 4, 8);      b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 8);        b.pc += 4;
    *b.c++ = A_SWI(8);                b.pc += 4;   /* save SCRATCH */
    *b.c++ = A_MOV_IMM(0, 0);         b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0x38);      b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 20);     b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, R2_SCRATCH_NAME_OFF & 0xFF0000u); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, R2_SCRATCH_NAME_OFF & 0xFF00u);   b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, R2_SCRATCH_NAME_OFF & 0xFFu);     b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 8);        b.pc += 4;
    *b.c++ = A_SWI(8);                b.pc += 4;   /* SCRATCH metadata */

    /* Append XYZ through OS_BPut, close, then reopen and read it back. */
    *b.c++ = A_MOV_IMM(0, 0xC0);      b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0x38);      b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 20);     b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, R2_SCRATCH_NAME_OFF & 0xFF0000u); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, R2_SCRATCH_NAME_OFF & 0xFF00u);   b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, R2_SCRATCH_NAME_OFF & 0xFFu);     b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 13);       b.pc += 4;
    *b.c++ = A_SWI(13);               b.pc += 4;
    *b.c++ = A_MOV_IMM(4, 0x400);     b.pc += 4;
    *b.c++ = A_STR(0, 4, 0);          b.pc += 4;   /* handle */
    *b.c++ = A_MOV_IMM(1, 3);         b.pc += 4;
    *b.c++ = A_MOV_IMM(2, 8);         b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 0x400);     b.pc += 4;
    *b.c++ = A_LDR(0, 0, 0);          b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 9);        b.pc += 4;
    *b.c++ = A_SWI(9);                b.pc += 4;   /* seek to 8 */
    *b.c++ = A_MOV_IMM(0, 0x400);     b.pc += 4;
    *b.c++ = A_LDR(0, 0, 0);          b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0x58);      b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 11);       b.pc += 4;
    *b.c++ = A_SWI(11);               b.pc += 4;   /* 'X' */
    *b.c++ = A_MOV_IMM(0, 0x400);     b.pc += 4;
    *b.c++ = A_LDR(0, 0, 0);          b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0x59);      b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 11);       b.pc += 4;
    *b.c++ = A_SWI(11);               b.pc += 4;   /* 'Y' */
    *b.c++ = A_MOV_IMM(0, 0x400);     b.pc += 4;
    *b.c++ = A_LDR(0, 0, 0);          b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0x5A);      b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 11);       b.pc += 4;
    *b.c++ = A_SWI(11);               b.pc += 4;   /* 'Z' */
    *b.c++ = A_MOV_IMM(0, 0);         b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0x400);     b.pc += 4;
    *b.c++ = A_LDR(1, 1, 0);          b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 13);       b.pc += 4;
    *b.c++ = A_SWI(13);               b.pc += 4;   /* close */
    *b.c++ = A_MOV_IMM(0, 0);         b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0x38);      b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 20);     b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, R2_SCRATCH_NAME_OFF & 0xFF0000u); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, R2_SCRATCH_NAME_OFF & 0xFF00u);   b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, R2_SCRATCH_NAME_OFF & 0xFFu);     b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 8);        b.pc += 4;
    *b.c++ = A_SWI(8);                b.pc += 4;   /* metadata after append */
    *b.c++ = A_MOV_IMM(2, 0x420);     b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0x3F4);     b.pc += 4;
    *b.c++ = A_LDR(1, 1, 0);          b.pc += 4;
    *b.c++ = A_STR(1, 2, 0);          b.pc += 4;   /* append length probe */

    *b.c++ = A_MOV_IMM(0, 0x40);      b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0x38);      b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 20);     b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, R2_SCRATCH_NAME_OFF & 0xFF0000u); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, R2_SCRATCH_NAME_OFF & 0xFF00u);   b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, R2_SCRATCH_NAME_OFF & 0xFFu);     b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 13);       b.pc += 4;
    *b.c++ = A_SWI(13);               b.pc += 4;
    *b.c++ = A_MOV_IMM(4, 0x400);     b.pc += 4;
    *b.c++ = A_STR(0, 4, 0);          b.pc += 4;   /* reopen handle */
    *b.c++ = A_MOV_IMM(2, 0x430);     b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 0);         b.pc += 4;
    *b.c++ = A_STR(0, 2, 0);          b.pc += 4;   /* read count */
    *b.c++ = A_MOV_IMM(2, 0x440);     b.pc += 4;
    *b.c++ = A_STR(0, 2, 0);          b.pc += 4;   /* read checksum */
    uint32_t scratch_read_loop = b.pc;
    *b.c++ = A_MOV_IMM(0, 0x400);     b.pc += 4;
    *b.c++ = A_LDR(0, 0, 0);          b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 10);       b.pc += 4;
    *b.c++ = A_SWI(10);               b.pc += 4;   /* OS_BGet */
    *b.c++ = A_CMP_IMM(0, 0);         b.pc += 4;
    rom_emit_branch(&b, "i_scratch_eof", 0x0A000000u);
    *b.c++ = A_MOV_IMM(2, 0x440);     b.pc += 4;
    *b.c++ = A_LDR(1, 2, 0);          b.pc += 4;
    *b.c++ = A_ADD_REG(1, 1, 0);      b.pc += 4;
    *b.c++ = A_STR(1, 2, 0);          b.pc += 4;
    *b.c++ = A_MOV_IMM(2, 0x430);     b.pc += 4;
    *b.c++ = A_LDR(1, 2, 0);          b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, 1);      b.pc += 4;
    *b.c++ = A_STR(1, 2, 0);          b.pc += 4;
    *b.c++ = A_B(b.pc, scratch_read_loop); b.pc += 4;
    uint32_t scratch_eof_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "scratch_eof_pc", scratch_eof_pc);
    rom_patch_name(&b, "i_scratch_eof", "scratch_eof_pc");
    *b.c++ = A_MOV_IMM(0, 0);         b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0x400);     b.pc += 4;
    *b.c++ = A_LDR(1, 1, 0);          b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 13);       b.pc += 4;
    *b.c++ = A_SWI(13);               b.pc += 4;   /* close */
    *b.c++ = A_MOV_IMM(0, 6);         b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0x38);      b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 20);     b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, R2_SCRATCH_NAME_OFF & 0xFF0000u); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, R2_SCRATCH_NAME_OFF & 0xFF00u);   b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, R2_SCRATCH_NAME_OFF & 0xFFu);     b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 8);        b.pc += 4;
    *b.c++ = A_SWI(8);                b.pc += 4;   /* delete SCRATCH */
    *b.c++ = A_MOV_IMM(2, 0x450);     b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0x32);      b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 8);      b.pc += 4;
    *b.c++ = A_LDR(1, 1, 8);          b.pc += 4;
    *b.c++ = A_STR(1, 2, 0);          b.pc += 4;   /* final size */
    *b.c++ = A_MOV_IMM(0, 0x40);      b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0x38);      b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 20);     b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, R2_SCRATCH_NAME_OFF & 0xFF0000u); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, R2_SCRATCH_NAME_OFF & 0xFF00u);   b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, R2_SCRATCH_NAME_OFF & 0xFFu);     b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 13);       b.pc += 4;
    *b.c++ = A_SWI(13);               b.pc += 4;   /* second open after delete */
    *b.c++ = A_MOV_IMM(2, 0x460);     b.pc += 4;
    *b.c++ = A_STR(0, 2, 0);          b.pc += 4;   /* expect 0 */

    /* Open and read the MESSAGES resource through OS_Find/OS_BGet.  The
     * bytes are validated by count and checksum markers rather than echoed,
     * because the console is already showing the resource-name walk. */
    *b.c++ = A_MOV_IMM(1, 0);         b.pc += 4;
    *b.c++ = A_MOV_IMM(2, 0x6c);      b.pc += 4;
    *b.c++ = A_STR(1, 2, 0);          b.pc += 4;   /* byte count = 0 */
    *b.c++ = A_MOV_IMM(2, 0x80);      b.pc += 4;
    *b.c++ = A_STR(1, 2, 0);          b.pc += 4;   /* checksum = 0 */
    *b.c++ = A_MOV_IMM(0, 0x40);      b.pc += 4;   /* open for read */
    *b.c++ = A_MOV_IMM(1, 0x38);      b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 20);     b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, R2_RESOURCE1_PREFIX_OFF & 0xFF0000u); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, R2_RESOURCE1_PREFIX_OFF & 0xFF00u);   b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, R2_RESOURCE1_PREFIX_OFF & 0xFFu);     b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 13);       b.pc += 4;
    *b.c++ = A_SWI(13);               b.pc += 4;   /* OS_Find (prefixed path) */
    *b.c++ = A_MOV_IMM(2, 0x354);     b.pc += 4;
    *b.c++ = A_STR(0, 2, 0);          b.pc += 4;   /* handle */
    *b.c++ = A_CMP_IMM(0, 0);         b.pc += 4;
    rom_emit_branch(&b, "i_file_done", 0x0A000000u);
    uint32_t file_loop = b.pc;
    *b.c++ = A_MOV_IMM(0, 0x354);     b.pc += 4;
    *b.c++ = A_LDR(0, 0, 0);          b.pc += 4;   /* handle */
    *b.c++ = A_MOV_IMM(12, 10);       b.pc += 4;
    *b.c++ = A_SWI(10);               b.pc += 4;   /* OS_BGet */
    *b.c++ = A_CMP_IMM(0, 0);         b.pc += 4;
    rom_emit_branch(&b, "i_file_eof", 0x0A000000u);
    *b.c++ = A_MOV_IMM(2, 0x80);      b.pc += 4;
    *b.c++ = A_LDR(1, 2, 0);          b.pc += 4;
    *b.c++ = A_ADD_REG(1, 1, 0);      b.pc += 4;
    *b.c++ = A_STR(1, 2, 0);          b.pc += 4;   /* checksum += byte */
    *b.c++ = A_MOV_IMM(2, 0x6c);      b.pc += 4;
    *b.c++ = A_LDR(1, 2, 0);          b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, 1);      b.pc += 4;
    *b.c++ = A_STR(1, 2, 0);          b.pc += 4;   /* count++ */
    *b.c++ = A_B(b.pc, file_loop);      b.pc += 4;
    uint32_t file_eof_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "file_eof_pc", file_eof_pc);
    *b.c++ = A_MOV_IMM(1, 1);         b.pc += 4;
    *b.c++ = A_MOV_IMM(2, 0x84);      b.pc += 4;
    *b.c++ = A_STR(1, 2, 0);          b.pc += 4;   /* file-read marker */
    uint32_t file_done_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "file_done_pc", file_done_pc);
    rom_patch_name(&b, "i_file_eof", "file_eof_pc");
    rom_patch_name(&b, "i_file_done", "file_done_pc");

    /* Query MESSAGES through OS_File (object info). */
    *b.c++ = A_MOV_IMM(0, 0);         b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0x38);      b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 20);     b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, R2_RESOURCE1_NAME_OFF & 0xFF0000u); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, R2_RESOURCE1_NAME_OFF & 0xFF00u);   b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, R2_RESOURCE1_NAME_OFF & 0xFFu);     b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 8);        b.pc += 4;
    *b.c++ = A_SWI(8);                b.pc += 4;   /* OS_File reason 0 */
    *b.c++ = A_MOV_IMM(0, 5);         b.pc += 4;   /* reason 5: catalogue info */
    *b.c++ = A_MOV_IMM(1, 0x38);      b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 20);     b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, R2_RESOURCE1_NAME_OFF & 0xFF0000u); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, R2_RESOURCE1_NAME_OFF & 0xFF00u);   b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, R2_RESOURCE1_NAME_OFF & 0xFFu);     b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 8);        b.pc += 4;
    *b.c++ = A_SWI(8);                b.pc += 4;   /* OS_File reason 5 */

    /* Query the open file extent through OS_Args reason 0. */
    *b.c++ = A_MOV_IMM(0, 0x354);     b.pc += 4;
    *b.c++ = A_LDR(0, 0, 0);          b.pc += 4;   /* handle */
    *b.c++ = A_MOV_IMM(1, 0);         b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 9);        b.pc += 4;
    *b.c++ = A_SWI(9);                b.pc += 4;   /* OS_Args */
    *b.c++ = A_MOV_IMM(3, 0x98);      b.pc += 4;
    *b.c++ = A_STR(2, 3, 0);          b.pc += 4;   /* extent marker */

    /* Bulk-read MESSAGES into a RAM buffer with OS_GBPB.  Request more than
     * the extent so the truncation behaviour is exercised. */
    *b.c++ = A_MOV_IMM(1, 0x354);     b.pc += 4;
    *b.c++ = A_LDR(1, 1, 0);          b.pc += 4;   /* handle */
    *b.c++ = A_MOV_IMM(2, 0x20);      b.pc += 4;
    *b.c++ = A_MOV_LSL(2, 2, 8);      b.pc += 4;   /* 0x2000 buffer */
    *b.c++ = A_MOV_IMM(3, 16);        b.pc += 4;   /* request 16 bytes */
    *b.c++ = A_MOV_IMM(4, 0);         b.pc += 4;   /* file offset 0 */
    *b.c++ = A_MOV_IMM(0, 3);         b.pc += 4;   /* reason 3: read at offset */
    *b.c++ = A_MOV_IMM(12, 12);       b.pc += 4;
    *b.c++ = A_SWI(12);               b.pc += 4;   /* OS_GBPB */
    *b.c++ = A_MOV_IMM(6, 0x9c);      b.pc += 4;
    *b.c++ = A_STR(3, 6, 0);          b.pc += 4;   /* bytes not transferred */
    *b.c++ = A_MOV_IMM(6, 0xA0);      b.pc += 4;
    *b.c++ = A_STR(4, 6, 0);          b.pc += 4;   /* updated file offset */
    *b.c++ = A_MOV_IMM(4, 0x20);      b.pc += 4;
    *b.c++ = A_MOV_LSL(4, 4, 8);      b.pc += 4;   /* 0x2000 */
    *b.c++ = A_MOV_IMM(5, 13);        b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0);         b.pc += 4;
    uint32_t gbpb_sum_loop = b.pc;
    *b.c++ = A_LDRB_POST(0, 4, 1);    b.pc += 4;
    *b.c++ = A_ADD_REG(6, 6, 0);      b.pc += 4;
    *b.c++ = A_SUBS_IMM(5, 5, 1);     b.pc += 4;
    *b.c++ = A_BNE(b.pc, gbpb_sum_loop); b.pc += 4;
    *b.c++ = A_MOV_IMM(4, 0xA4);      b.pc += 4;
    *b.c++ = A_STR(6, 4, 0);          b.pc += 4;   /* bulk-read checksum */

    /* Close the handle through OS_Find reason 0. */
    *b.c++ = A_MOV_IMM(0, 0);         b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0x354);     b.pc += 4;
    *b.c++ = A_LDR(1, 1, 0);          b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 13);       b.pc += 4;
    *b.c++ = A_SWI(13);               b.pc += 4;   /* OS_Find close */

    /* Enumerate the ResourceFS catalogue through OS_GBPB reason 0. */
    *b.c++ = A_MOV_IMM(0, 0);         b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0x22);      b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 8);      b.pc += 4;   /* 0x2200 buffer */
    *b.c++ = A_MOV_IMM(2, 8);         b.pc += 4;
    *b.c++ = A_MOV_IMM(3, 0);         b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 12);       b.pc += 4;
    *b.c++ = A_SWI(12);               b.pc += 4;   /* OS_GBPB reason 0 */

    /* System variable probes: set two integers, then read one back. */
    *b.c++ = A_MOV_IMM(0, 0x38);      b.pc += 4;
    *b.c++ = A_MOV_LSL(0, 0, 20);     b.pc += 4;
    *b.c++ = A_ADD_IMM(0, 0, R2_VAR1_NAME_OFF & 0xFF0000u); b.pc += 4;
    *b.c++ = A_ADD_IMM(0, 0, R2_VAR1_NAME_OFF & 0xFF00u);   b.pc += 4;
    *b.c++ = A_ADD_IMM(0, 0, R2_VAR1_NAME_OFF & 0xFFu);     b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 1);         b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 23);       b.pc += 4;
    *b.c++ = A_SWI(23);               b.pc += 4;   /* set BootCount */
    *b.c++ = A_MOV_IMM(0, 0x38);      b.pc += 4;
    *b.c++ = A_MOV_LSL(0, 0, 20);     b.pc += 4;
    *b.c++ = A_ADD_IMM(0, 0, R2_VAR2_NAME_OFF & 0xFF0000u); b.pc += 4;
    *b.c++ = A_ADD_IMM(0, 0, R2_VAR2_NAME_OFF & 0xFF00u);   b.pc += 4;
    *b.c++ = A_ADD_IMM(0, 0, R2_VAR2_NAME_OFF & 0xFFu);     b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 2);         b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 16);     b.pc += 4;   /* 0x20000 */
    *b.c++ = A_MOV_IMM(12, 23);       b.pc += 4;
    *b.c++ = A_SWI(23);               b.pc += 4;   /* set HeapBase */
    *b.c++ = A_MOV_IMM(0, 0x38);      b.pc += 4;
    *b.c++ = A_MOV_LSL(0, 0, 20);     b.pc += 4;
    *b.c++ = A_ADD_IMM(0, 0, R2_VAR2_NAME_OFF & 0xFF0000u); b.pc += 4;
    *b.c++ = A_ADD_IMM(0, 0, R2_VAR2_NAME_OFF & 0xFF00u);   b.pc += 4;
    *b.c++ = A_ADD_IMM(0, 0, R2_VAR2_NAME_OFF & 0xFFu);     b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0x19);      b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 8);      b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, 0xD0);   b.pc += 4;   /* 0x19D0 buffer */
    *b.c++ = A_MOV_IMM(12, 22);       b.pc += 4;
    *b.c++ = A_SWI(22);               b.pc += 4;   /* read HeapBase */

    /* VDU variable probes: OS_Byte 117/118, OS_Word 0 and
     * OS_ReadVduVariables. */
    *b.c++ = A_MOV_IMM(0, 118);       b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0);         b.pc += 4;
    *b.c++ = A_MOV_IMM(2, 40);        b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 6);        b.pc += 4;
    *b.c++ = A_SWI(6);                b.pc += 4;   /* columns := 40 */
    *b.c++ = A_MOV_IMM(0, 117);       b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0);         b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 6);        b.pc += 4;
    *b.c++ = A_SWI(6);                b.pc += 4;   /* read columns */
    *b.c++ = A_MOV_IMM(6, 0x9B0);     b.pc += 4;
    *b.c++ = A_STR(2, 6, 0);          b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 118);       b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 6);         b.pc += 4;
    *b.c++ = A_MOV_IMM(2, 5);         b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 6);        b.pc += 4;
    *b.c++ = A_SWI(6);                b.pc += 4;   /* cursor x := 5 */
    *b.c++ = A_MOV_IMM(0, 117);       b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 6);         b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 6);        b.pc += 4;
    *b.c++ = A_SWI(6);                b.pc += 4;   /* read cursor x */
    *b.c++ = A_MOV_IMM(6, 0x9C0);     b.pc += 4;
    *b.c++ = A_STR(2, 6, 0);          b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0x70);      b.pc += 4;
    *b.c++ = A_LDRB(3, 6, 0);         b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0x9D0);     b.pc += 4;
    *b.c++ = A_STR(3, 6, 0);          b.pc += 4;   /* live console column */
    *b.c++ = A_MOV_IMM(1, 0x9E0);     b.pc += 4;
    *b.c++ = A_MOV_IMM(2, 1);         b.pc += 4;
    *b.c++ = A_STR(2, 1, 0);          b.pc += 4;   /* OS_Word 0: rows */
    *b.c++ = A_MOV_IMM(0, 0);         b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 7);        b.pc += 4;
    *b.c++ = A_SWI(7);                b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0x7C0);     b.pc += 4;
    *b.c++ = A_MOV_IMM(2, 0);         b.pc += 4;
    *b.c++ = A_STR(2, 1, 0);          b.pc += 4;
    *b.c++ = A_MOV_IMM(2, 6);         b.pc += 4;
    *b.c++ = A_STR(2, 1, 4);          b.pc += 4;
    *b.c++ = A_MOV_IMM(2, 7);         b.pc += 4;
    *b.c++ = A_STR(2, 1, 8);          b.pc += 4;
    *b.c++ = A_MOV_IMM(2, 9);         b.pc += 4;
    *b.c++ = A_STR(2, 1, 12);         b.pc += 4;
    *b.c++ = A_MOV_IMM(2, 13);        b.pc += 4;
    *b.c++ = A_STR(2, 1, 16);         b.pc += 4;
    *b.c++ = A_MOV_IMM(2, 14);        b.pc += 4;
    *b.c++ = A_STR(2, 1, 20);         b.pc += 4;
    *b.c++ = A_MOV_IMM(2, 0);         b.pc += 4;
    *b.c++ = A_SUB_IMM(2, 2, 1);      b.pc += 4;
    *b.c++ = A_STR(2, 1, 24);         b.pc += 4;   /* -1 terminator */
    *b.c++ = A_MOV_IMM(0, 0x7C0);     b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0x11);      b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 8);      b.pc += 4;   /* 0x1100 */
    *b.c++ = A_MOV_IMM(12, 31);       b.pc += 4;
    *b.c++ = A_SWI(31);               b.pc += 4;   /* OS_ReadVduVariables */

    /* Wrap probe: a 10-column window, cursor at the right edge. */
    *b.c++ = A_MOV_IMM(6, 0x70);      b.pc += 4;
    *b.c++ = A_LDRB(3, 6, 0);         b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0xAA0);     b.pc += 4;
    *b.c++ = A_STR(3, 6, 0);          b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0x74);      b.pc += 4;
    *b.c++ = A_LDRB(3, 6, 0);         b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0xAB0);     b.pc += 4;
    *b.c++ = A_STR(3, 6, 0);          b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 168);       b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 9);         b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 6);        b.pc += 4;
    *b.c++ = A_SWI(6);                b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 118);       b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 6);         b.pc += 4;
    *b.c++ = A_MOV_IMM(2, 9);         b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 6);        b.pc += 4;
    *b.c++ = A_SWI(6);                b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 118);       b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 7);         b.pc += 4;
    *b.c++ = A_MOV_IMM(2, 0);         b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 6);        b.pc += 4;
    *b.c++ = A_SWI(6);                b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0x7D0);     b.pc += 4;
    *b.c++ = A_MOV_IMM(3, 0);         b.pc += 4;
    *b.c++ = A_STR(3, 6, 0);          b.pc += 4;   /* clear pending */
    *b.c++ = A_MOV_IMM(0, 0x41);      b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 0);        b.pc += 4;
    *b.c++ = A_SWI(0);                b.pc += 4;   /* write 'A' -> wrap */
    *b.c++ = A_MOV_IMM(6, 0x70);      b.pc += 4;
    *b.c++ = A_LDRB(3, 6, 0);         b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0xA60);     b.pc += 4;
    *b.c++ = A_STR(3, 6, 0);          b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0x74);      b.pc += 4;
    *b.c++ = A_LDRB(3, 6, 0);         b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0xA70);     b.pc += 4;
    *b.c++ = A_STR(3, 6, 0);          b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 167);       b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 2);         b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 6);        b.pc += 4;
    *b.c++ = A_SWI(6);                b.pc += 4;   /* bottom = 2 */
    *b.c++ = A_MOV_IMM(0, 118);       b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 6);         b.pc += 4;
    *b.c++ = A_MOV_IMM(2, 0);         b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 6);        b.pc += 4;
    *b.c++ = A_SWI(6);                b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 118);       b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 7);         b.pc += 4;
    *b.c++ = A_MOV_IMM(2, 2);         b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 6);        b.pc += 4;
    *b.c++ = A_SWI(6);                b.pc += 4;   /* cursor y = bottom */
    *b.c++ = A_MOV_IMM(12, 3);        b.pc += 4;
    *b.c++ = A_SWI(3);                b.pc += 4;   /* newline -> scroll */
    *b.c++ = A_MOV_IMM(6, 0x74);      b.pc += 4;
    *b.c++ = A_LDRB(3, 6, 0);         b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0xA80);     b.pc += 4;
    *b.c++ = A_STR(3, 6, 0);          b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0x7C0);     b.pc += 4;
    *b.c++ = A_LDR(3, 6, 0);          b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0xA90);     b.pc += 4;
    *b.c++ = A_STR(3, 6, 0);          b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 167);       b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 31);        b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 6);        b.pc += 4;
    *b.c++ = A_SWI(6);                b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 168);       b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 79);        b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 6);        b.pc += 4;
    *b.c++ = A_SWI(6);                b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 118);       b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 6);         b.pc += 4;
    *b.c++ = A_MOV_IMM(2, 0);         b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 6);        b.pc += 4;
    *b.c++ = A_SWI(6);                b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 118);       b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 7);         b.pc += 4;
    *b.c++ = A_MOV_IMM(2, 0);         b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 6);        b.pc += 4;
    *b.c++ = A_SWI(6);                b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0xAA0);     b.pc += 4;
    *b.c++ = A_LDR(3, 6, 0);          b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0x70);      b.pc += 4;
    *b.c++ = A_STRB(3, 6, 0);         b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0xAB0);     b.pc += 4;
    *b.c++ = A_LDR(3, 6, 0);          b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0x74);      b.pc += 4;
    *b.c++ = A_STRB(3, 6, 0);         b.pc += 4;

    /* Keyboard probe: read the injected key, flush, then confirm empty. */
    *b.c++ = A_MOV_IMM(0, 121);       b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0);         b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 6);        b.pc += 4;
    *b.c++ = A_SWI(6);                b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0xA50);     b.pc += 4;
    *b.c++ = A_STR(1, 6, 0);          b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 15);        b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0);         b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 6);        b.pc += 4;
    *b.c++ = A_SWI(6);                b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 121);       b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0);         b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 6);        b.pc += 4;
    *b.c++ = A_SWI(6);                b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0xA40);     b.pc += 4;
    *b.c++ = A_STR(1, 6, 0);          b.pc += 4;

    /* VDU 30/31 probe: home, then position the cursor at 5,2. */
    *b.c++ = A_MOV_IMM(6, 0x70);      b.pc += 4;
    *b.c++ = A_LDRB(3, 6, 0);         b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0xAA0);     b.pc += 4;
    *b.c++ = A_STR(3, 6, 0);          b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0x74);      b.pc += 4;
    *b.c++ = A_LDRB(3, 6, 0);         b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0xAB0);     b.pc += 4;
    *b.c++ = A_STR(3, 6, 0);          b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 30);        b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 0);        b.pc += 4;
    *b.c++ = A_SWI(0);                b.pc += 4;   /* VDU 30 */
    *b.c++ = A_MOV_IMM(6, 0x70);      b.pc += 4;
    *b.c++ = A_LDRB(3, 6, 0);         b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0xAC0);     b.pc += 4;
    *b.c++ = A_STR(3, 6, 0);          b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0x74);      b.pc += 4;
    *b.c++ = A_LDRB(3, 6, 0);         b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0xAD0);     b.pc += 4;
    *b.c++ = A_STR(3, 6, 0);          b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 31);        b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 0);        b.pc += 4;
    *b.c++ = A_SWI(0);                b.pc += 4;   /* VDU 31 */
    *b.c++ = A_MOV_IMM(0, 5);         b.pc += 4;
    *b.c++ = A_SWI(0);                b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 2);         b.pc += 4;
    *b.c++ = A_SWI(0);                b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0x70);      b.pc += 4;
    *b.c++ = A_LDRB(3, 6, 0);         b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0xAE0);     b.pc += 4;
    *b.c++ = A_STR(3, 6, 0);          b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0x74);      b.pc += 4;
    *b.c++ = A_LDRB(3, 6, 0);         b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0xAF0);     b.pc += 4;
    *b.c++ = A_STR(3, 6, 0);          b.pc += 4;

    /* OS_WriteI+"A" (SWI &141) writes one glyph and advances the cursor. */
    *b.c++ = A_MOV_IMM(6, 0x70);      b.pc += 4;
    *b.c++ = A_LDRB(3, 6, 0);         b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0x1BC0);    b.pc += 4;
    *b.c++ = A_STR(3, 6, 0);          b.pc += 4;
    *b.c++ = A_SWI(0x141);            b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0x70);      b.pc += 4;
    *b.c++ = A_LDRB(3, 6, 0);         b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0x1CC0);    b.pc += 4;
    *b.c++ = A_STR(3, 6, 0);          b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0xAA0);     b.pc += 4;
    *b.c++ = A_LDR(3, 6, 0);          b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0x70);      b.pc += 4;
    *b.c++ = A_STRB(3, 6, 0);         b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0xAB0);     b.pc += 4;
    *b.c++ = A_LDR(3, 6, 0);          b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0x74);      b.pc += 4;
    *b.c++ = A_STRB(3, 6, 0);         b.pc += 4;

    /* Window and cursor-control probes: VDU 28/26/8/9/10/11/12/13/127. */
    *b.c++ = A_MOV_IMM(0, 28);        b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 0);        b.pc += 4;
    *b.c++ = A_SWI(0);                b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 2);        b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 0);        b.pc += 4;
    *b.c++ = A_SWI(0);                b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 5);        b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 0);        b.pc += 4;
    *b.c++ = A_SWI(0);                b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 9);        b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 0);        b.pc += 4;
    *b.c++ = A_SWI(0);                b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 3);        b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 0);        b.pc += 4;
    *b.c++ = A_SWI(0);                b.pc += 4;
    *b.c++ = A_MOV_IMM(3, 0x78);       b.pc += 4;
    *b.c++ = A_MOV_LSL(3, 3, 4);       b.pc += 4;
    *b.c++ = A_LDR(3, 3, 8);       b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0xB00);      b.pc += 4;
    *b.c++ = A_ADD_IMM(6, 6, 0); b.pc += 4;
    *b.c++ = A_STR(3, 6, 0);           b.pc += 4;
    *b.c++ = A_MOV_IMM(3, 0x78);       b.pc += 4;
    *b.c++ = A_MOV_LSL(3, 3, 4);       b.pc += 4;
    *b.c++ = A_LDR(3, 3, 12);       b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0xB00);      b.pc += 4;
    *b.c++ = A_ADD_IMM(6, 6, 4); b.pc += 4;
    *b.c++ = A_STR(3, 6, 0);           b.pc += 4;
    *b.c++ = A_MOV_IMM(3, 0x78);       b.pc += 4;
    *b.c++ = A_MOV_LSL(3, 3, 4);       b.pc += 4;
    *b.c++ = A_LDR(3, 3, 16);       b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0xB00);      b.pc += 4;
    *b.c++ = A_ADD_IMM(6, 6, 8); b.pc += 4;
    *b.c++ = A_STR(3, 6, 0);           b.pc += 4;
    *b.c++ = A_MOV_IMM(3, 0x78);       b.pc += 4;
    *b.c++ = A_MOV_LSL(3, 3, 4);       b.pc += 4;
    *b.c++ = A_LDR(3, 3, 20);       b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0xB00);      b.pc += 4;
    *b.c++ = A_ADD_IMM(6, 6, 12); b.pc += 4;
    *b.c++ = A_STR(3, 6, 0);           b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0x70);     b.pc += 4;
    *b.c++ = A_LDRB(3, 6, 0);          b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0xB00);      b.pc += 4;
    *b.c++ = A_ADD_IMM(6, 6, 16); b.pc += 4;
    *b.c++ = A_STR(3, 6, 0);           b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0x74);     b.pc += 4;
    *b.c++ = A_LDRB(3, 6, 0);          b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0xB00);      b.pc += 4;
    *b.c++ = A_ADD_IMM(6, 6, 20); b.pc += 4;
    *b.c++ = A_STR(3, 6, 0);           b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 9);        b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 0);        b.pc += 4;
    *b.c++ = A_SWI(0);                b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0x70);     b.pc += 4;
    *b.c++ = A_LDRB(3, 6, 0);          b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0xB00);      b.pc += 4;
    *b.c++ = A_ADD_IMM(6, 6, 24); b.pc += 4;
    *b.c++ = A_STR(3, 6, 0);           b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 8);        b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 0);        b.pc += 4;
    *b.c++ = A_SWI(0);                b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0x70);     b.pc += 4;
    *b.c++ = A_LDRB(3, 6, 0);          b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0xB00);      b.pc += 4;
    *b.c++ = A_ADD_IMM(6, 6, 28); b.pc += 4;
    *b.c++ = A_STR(3, 6, 0);           b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 10);        b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 0);        b.pc += 4;
    *b.c++ = A_SWI(0);                b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0x74);     b.pc += 4;
    *b.c++ = A_LDRB(3, 6, 0);          b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0xB00);      b.pc += 4;
    *b.c++ = A_ADD_IMM(6, 6, 32); b.pc += 4;
    *b.c++ = A_STR(3, 6, 0);           b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 11);        b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 0);        b.pc += 4;
    *b.c++ = A_SWI(0);                b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0x74);     b.pc += 4;
    *b.c++ = A_LDRB(3, 6, 0);          b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0xB00);      b.pc += 4;
    *b.c++ = A_ADD_IMM(6, 6, 36); b.pc += 4;
    *b.c++ = A_STR(3, 6, 0);           b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 13);        b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 0);        b.pc += 4;
    *b.c++ = A_SWI(0);                b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0x70);     b.pc += 4;
    *b.c++ = A_LDRB(3, 6, 0);          b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0xB00);      b.pc += 4;
    *b.c++ = A_ADD_IMM(6, 6, 40); b.pc += 4;
    *b.c++ = A_STR(3, 6, 0);           b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0x74);     b.pc += 4;
    *b.c++ = A_LDRB(3, 6, 0);          b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0xB00);      b.pc += 4;
    *b.c++ = A_ADD_IMM(6, 6, 44); b.pc += 4;
    *b.c++ = A_STR(3, 6, 0);           b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 26);        b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 0);        b.pc += 4;
    *b.c++ = A_SWI(0);                b.pc += 4;
    *b.c++ = A_MOV_IMM(3, 0x78);       b.pc += 4;
    *b.c++ = A_MOV_LSL(3, 3, 4);       b.pc += 4;
    *b.c++ = A_LDR(3, 3, 8);       b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0xB00);      b.pc += 4;
    *b.c++ = A_ADD_IMM(6, 6, 52); b.pc += 4;
    *b.c++ = A_STR(3, 6, 0);           b.pc += 4;
    *b.c++ = A_MOV_IMM(3, 0x78);       b.pc += 4;
    *b.c++ = A_MOV_LSL(3, 3, 4);       b.pc += 4;
    *b.c++ = A_LDR(3, 3, 12);       b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0xB00);      b.pc += 4;
    *b.c++ = A_ADD_IMM(6, 6, 56); b.pc += 4;
    *b.c++ = A_STR(3, 6, 0);           b.pc += 4;
    *b.c++ = A_MOV_IMM(3, 0x78);       b.pc += 4;
    *b.c++ = A_MOV_LSL(3, 3, 4);       b.pc += 4;
    *b.c++ = A_LDR(3, 3, 16);       b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0xB00);      b.pc += 4;
    *b.c++ = A_ADD_IMM(6, 6, 60); b.pc += 4;
    *b.c++ = A_STR(3, 6, 0);           b.pc += 4;
    *b.c++ = A_MOV_IMM(3, 0x78);       b.pc += 4;
    *b.c++ = A_MOV_LSL(3, 3, 4);       b.pc += 4;
    *b.c++ = A_LDR(3, 3, 20);       b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0xB00);      b.pc += 4;
    *b.c++ = A_ADD_IMM(6, 6, 64); b.pc += 4;
    *b.c++ = A_STR(3, 6, 0);           b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0x70);     b.pc += 4;
    *b.c++ = A_LDRB(3, 6, 0);          b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0xB00);      b.pc += 4;
    *b.c++ = A_ADD_IMM(6, 6, 68); b.pc += 4;
    *b.c++ = A_STR(3, 6, 0);           b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0x74);     b.pc += 4;
    *b.c++ = A_LDRB(3, 6, 0);          b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0xB00);      b.pc += 4;
    *b.c++ = A_ADD_IMM(6, 6, 72); b.pc += 4;
    *b.c++ = A_STR(3, 6, 0);           b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 28);        b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 0);        b.pc += 4;
    *b.c++ = A_SWI(0);                b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 0);        b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 0);        b.pc += 4;
    *b.c++ = A_SWI(0);                b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 30);        b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 0);        b.pc += 4;
    *b.c++ = A_SWI(0);                b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 79);        b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 0);        b.pc += 4;
    *b.c++ = A_SWI(0);                b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 28);        b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 0);        b.pc += 4;
    *b.c++ = A_SWI(0);                b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 31);        b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 0);        b.pc += 4;
    *b.c++ = A_SWI(0);                b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 6);        b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 0);        b.pc += 4;
    *b.c++ = A_SWI(0);                b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 28);        b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 0);        b.pc += 4;
    *b.c++ = A_SWI(0);                b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 65);        b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 0);        b.pc += 4;
    *b.c++ = A_SWI(0);                b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 2);          b.pc += 4;
    *b.c++ = A_MOV_LSL(0, 0, 24);      b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0x4600);     b.pc += 4;
    *b.c++ = A_ADD_REG(0, 0, 1);       b.pc += 4;
    *b.c++ = A_ADD_IMM(0, 0, 6);   b.pc += 4;
    *b.c++ = A_LDRB(3, 0, 0);          b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0xB00);      b.pc += 4;
    *b.c++ = A_ADD_IMM(6, 6, 84); b.pc += 4;
    *b.c++ = A_STR(3, 6, 0);           b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 12);        b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 0);        b.pc += 4;
    *b.c++ = A_SWI(0);                b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0x70);     b.pc += 4;
    *b.c++ = A_LDRB(3, 6, 0);          b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0xB00);      b.pc += 4;
    *b.c++ = A_ADD_IMM(6, 6, 76); b.pc += 4;
    *b.c++ = A_STR(3, 6, 0);           b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0x74);     b.pc += 4;
    *b.c++ = A_LDRB(3, 6, 0);          b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0xB00);      b.pc += 4;
    *b.c++ = A_ADD_IMM(6, 6, 80); b.pc += 4;
    *b.c++ = A_STR(3, 6, 0);           b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 2);          b.pc += 4;
    *b.c++ = A_MOV_LSL(0, 0, 24);      b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0x4600);     b.pc += 4;
    *b.c++ = A_ADD_REG(0, 0, 1);       b.pc += 4;
    *b.c++ = A_ADD_IMM(0, 0, 6);   b.pc += 4;
    *b.c++ = A_LDRB(3, 0, 0);          b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0xB00);      b.pc += 4;
    *b.c++ = A_ADD_IMM(6, 6, 88); b.pc += 4;
    *b.c++ = A_STR(3, 6, 0);           b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 26);        b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 0);        b.pc += 4;
    *b.c++ = A_SWI(0);                b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 31);        b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 0);        b.pc += 4;
    *b.c++ = A_SWI(0);                b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 4);        b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 0);        b.pc += 4;
    *b.c++ = A_SWI(0);                b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 4);        b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 0);        b.pc += 4;
    *b.c++ = A_SWI(0);                b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 65);        b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 0);        b.pc += 4;
    *b.c++ = A_SWI(0);                b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 2);          b.pc += 4;
    *b.c++ = A_MOV_LSL(0, 0, 24);      b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0x0A00);     b.pc += 4;
    *b.c++ = A_ADD_REG(0, 0, 1);       b.pc += 4;
    *b.c++ = A_ADD_IMM(0, 0, 4);   b.pc += 4;
    *b.c++ = A_LDRB(3, 0, 0);          b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0xB00);      b.pc += 4;
    *b.c++ = A_ADD_IMM(6, 6, 92); b.pc += 4;
    *b.c++ = A_STR(3, 6, 0);           b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 31);        b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 0);        b.pc += 4;
    *b.c++ = A_SWI(0);                b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 5);        b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 0);        b.pc += 4;
    *b.c++ = A_SWI(0);                b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 4);        b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 0);        b.pc += 4;
    *b.c++ = A_SWI(0);                b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 127);        b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 0);        b.pc += 4;
    *b.c++ = A_SWI(0);                b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0x70);     b.pc += 4;
    *b.c++ = A_LDRB(3, 6, 0);          b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0xB00);      b.pc += 4;
    *b.c++ = A_ADD_IMM(6, 6, 48); b.pc += 4;
    *b.c++ = A_STR(3, 6, 0);           b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 2);          b.pc += 4;
    *b.c++ = A_MOV_LSL(0, 0, 24);      b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0x0A00);     b.pc += 4;
    *b.c++ = A_ADD_REG(0, 0, 1);       b.pc += 4;
    *b.c++ = A_ADD_IMM(0, 0, 4);   b.pc += 4;
    *b.c++ = A_LDRB(3, 0, 0);          b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0xB00);      b.pc += 4;
    *b.c++ = A_ADD_IMM(6, 6, 96); b.pc += 4;
    *b.c++ = A_STR(3, 6, 0);           b.pc += 4;

    /* Restore the cursor saved before the VDU 30/31 probe so later boot
     * text keeps its original position. */
    *b.c++ = A_MOV_IMM(6, 0xAA0);     b.pc += 4;
    *b.c++ = A_LDR(3, 6, 0);          b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0x70);      b.pc += 4;
    *b.c++ = A_STRB(3, 6, 0);         b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0xAB0);     b.pc += 4;
    *b.c++ = A_LDR(3, 6, 0);          b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0x74);      b.pc += 4;
    *b.c++ = A_STRB(3, 6, 0);         b.pc += 4;

    /* Colour probe: inverted 'A' at (20,10), normal 'B' at (20,11). */
    *b.c++ = A_MOV_IMM(6, 0x70);      b.pc += 4;
    *b.c++ = A_LDRB(3, 6, 0);         b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0xAA0);     b.pc += 4;
    *b.c++ = A_STR(3, 6, 0);          b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0x74);      b.pc += 4;
    *b.c++ = A_LDRB(3, 6, 0);         b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0xAB0);     b.pc += 4;
    *b.c++ = A_STR(3, 6, 0);          b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 31);        b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 0);        b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 0); b.pc += 4;
    *b.c++ = A_SWI(0);                b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 20);        b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 0); b.pc += 4;
    *b.c++ = A_SWI(0);                b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 10);        b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 0); b.pc += 4;
    *b.c++ = A_SWI(0);                b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 17);        b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 0); b.pc += 4;
    *b.c++ = A_SWI(0);                b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 0);         b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 0); b.pc += 4;
    *b.c++ = A_SWI(0);                b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 0x41);      b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 0); b.pc += 4;
    *b.c++ = A_SWI(0);                b.pc += 4;   /* inverted 'A' */
    *b.c++ = A_MOV_IMM(0, 17);        b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 0); b.pc += 4;
    *b.c++ = A_SWI(0);                b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 1);         b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 0); b.pc += 4;
    *b.c++ = A_SWI(0);                b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 31);        b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 0); b.pc += 4;
    *b.c++ = A_SWI(0);                b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 20);        b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 0); b.pc += 4;
    *b.c++ = A_SWI(0);                b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 11);        b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 0); b.pc += 4;
    *b.c++ = A_SWI(0);                b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 0x42);      b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 0); b.pc += 4;
    *b.c++ = A_SWI(0);                b.pc += 4;   /* normal 'B' */
    *b.c++ = A_MOV_IMM(0, 20);        b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 0); b.pc += 4;
    *b.c++ = A_SWI(0);                b.pc += 4;
    /* VDU 23 probe: redefine 'C' as a solid block and draw it at (12,28). */
    *b.c++ = A_MOV_IMM(0, 23);        b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 0);        b.pc += 4;
    *b.c++ = A_SWI(0);                b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 67);        b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 0);        b.pc += 4;
    *b.c++ = A_SWI(0);                b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 255);        b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 0);        b.pc += 4;
    *b.c++ = A_SWI(0);                b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 255);        b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 0);        b.pc += 4;
    *b.c++ = A_SWI(0);                b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 255);        b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 0);        b.pc += 4;
    *b.c++ = A_SWI(0);                b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 255);        b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 0);        b.pc += 4;
    *b.c++ = A_SWI(0);                b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 255);        b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 0);        b.pc += 4;
    *b.c++ = A_SWI(0);                b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 255);        b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 0);        b.pc += 4;
    *b.c++ = A_SWI(0);                b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 255);        b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 0);        b.pc += 4;
    *b.c++ = A_SWI(0);                b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 255);        b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 0);        b.pc += 4;
    *b.c++ = A_SWI(0);                b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 31);        b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 0);        b.pc += 4;
    *b.c++ = A_SWI(0);                b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 12);        b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 0);        b.pc += 4;
    *b.c++ = A_SWI(0);                b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 28);        b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 0);        b.pc += 4;
    *b.c++ = A_SWI(0);                b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 67);        b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 0);        b.pc += 4;
    *b.c++ = A_SWI(0);                b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 2);          b.pc += 4;
    *b.c++ = A_MOV_LSL(0, 0, 24);      b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0x4600);     b.pc += 4;
    *b.c++ = A_ADD_REG(0, 0, 1);       b.pc += 4;
    *b.c++ = A_ADD_IMM(0, 0, 12);      b.pc += 4;
    *b.c++ = A_LDRB(3, 0, 0);          b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0xB00);      b.pc += 4;
    *b.c++ = A_ADD_IMM(6, 6, 0x64);    b.pc += 4;
    *b.c++ = A_STR(3, 6, 0);           b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0xAA0);     b.pc += 4;
    *b.c++ = A_LDR(3, 6, 0);          b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0x70);      b.pc += 4;
    *b.c++ = A_STRB(3, 6, 0);         b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0xAB0);     b.pc += 4;
    *b.c++ = A_LDR(3, 6, 0);          b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0x74);      b.pc += 4;
    *b.c++ = A_STRB(3, 6, 0);         b.pc += 4;

    /* RTC probes: read the seeded time, write a known time, read it back. */
    *b.c++ = A_MOV_IMM(0, 14);        b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0xC1);      b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 4);      b.pc += 4;   /* 0xC10 */
    *b.c++ = A_MOV_IMM(12, 7);        b.pc += 4;
    *b.c++ = A_SWI(7);                b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0xC3);      b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 4);      b.pc += 4;   /* 0xC30 */
    *b.c++ = A_MOV_IMM(2, 0x78);      b.pc += 4;
    *b.c++ = A_STRB(2, 1, 0);         b.pc += 4;
    *b.c++ = A_MOV_IMM(2, 0x56);      b.pc += 4;
    *b.c++ = A_STRB(2, 1, 1);         b.pc += 4;
    *b.c++ = A_MOV_IMM(2, 0x34);      b.pc += 4;
    *b.c++ = A_STRB(2, 1, 2);         b.pc += 4;
    *b.c++ = A_MOV_IMM(2, 0x12);      b.pc += 4;
    *b.c++ = A_STRB(2, 1, 3);         b.pc += 4;
    *b.c++ = A_MOV_IMM(2, 0x02);      b.pc += 4;
    *b.c++ = A_STRB(2, 1, 4);         b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 15);        b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 7);        b.pc += 4;
    *b.c++ = A_SWI(7);                b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 14);        b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0xC4);      b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 4);      b.pc += 4;   /* 0xC40 */
    *b.c++ = A_MOV_IMM(12, 7);        b.pc += 4;
    *b.c++ = A_SWI(7);                b.pc += 4;

    /* CMOS probes: read the one-floppy default, write, read it back. */
    *b.c++ = A_MOV_IMM(0, 161);       b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0xD0);      b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 6);        b.pc += 4;
    *b.c++ = A_SWI(6);                b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0xC50);     b.pc += 4;
    *b.c++ = A_STR(2, 6, 0);          b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 162);       b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0x20);      b.pc += 4;
    *b.c++ = A_MOV_IMM(2, 0x5A);      b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 6);        b.pc += 4;
    *b.c++ = A_SWI(6);                b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 161);       b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0x20);      b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 6);        b.pc += 4;
    *b.c++ = A_SWI(6);                b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0xC60);     b.pc += 4;
    *b.c++ = A_STR(2, 6, 0);          b.pc += 4;

    /* Keyboard translation/buffer probe: seed with Shift+A, b, c, d. */
    *b.c++ = A_MOV_IMM(0, 3); b.pc += 4;
    rom_emit_branch(&b, "i_kb_feed_0", 0xEB000000u);
    *b.c++ = A_MOV_IMM(0, 65); b.pc += 4;
    rom_emit_branch(&b, "i_kb_feed_1", 0xEB000000u);
    *b.c++ = A_MOV_IMM(0, 193); b.pc += 4;
    rom_emit_branch(&b, "i_kb_feed_2", 0xEB000000u);
    *b.c++ = A_MOV_IMM(0, 131); b.pc += 4;
    rom_emit_branch(&b, "i_kb_feed_3", 0xEB000000u);
    *b.c++ = A_MOV_IMM(0, 100); b.pc += 4;
    rom_emit_branch(&b, "i_kb_feed_4", 0xEB000000u);
    *b.c++ = A_MOV_IMM(0, 228); b.pc += 4;
    rom_emit_branch(&b, "i_kb_feed_5", 0xEB000000u);
    *b.c++ = A_MOV_IMM(0, 4); b.pc += 4;
    rom_emit_branch(&b, "i_kb_feed_6", 0xEB000000u);
    *b.c++ = A_MOV_IMM(0, 65); b.pc += 4;
    rom_emit_branch(&b, "i_kb_feed_7", 0xEB000000u);
    *b.c++ = A_MOV_IMM(0, 193); b.pc += 4;
    rom_emit_branch(&b, "i_kb_feed_8", 0xEB000000u);
    *b.c++ = A_MOV_IMM(0, 132); b.pc += 4;
    rom_emit_branch(&b, "i_kb_feed_9", 0xEB000000u);
    *b.c++ = A_MOV_IMM(0, 82); b.pc += 4;
    rom_emit_branch(&b, "i_kb_feed_10", 0xEB000000u);
    *b.c++ = A_MOV_IMM(0, 210); b.pc += 4;
    rom_emit_branch(&b, "i_kb_feed_11", 0xEB000000u);
    *b.c++ = A_MOV_IMM(0, 50); b.pc += 4;
    rom_emit_branch(&b, "i_kb_feed_12", 0xEB000000u);
    *b.c++ = A_MOV_IMM(0, 178); b.pc += 4;
    rom_emit_branch(&b, "i_kb_feed_13", 0xEB000000u);
    *b.c++ = A_MOV_IMM(0, 128); b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 6); b.pc += 4;
    *b.c++ = A_SWI(6); b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0x17); b.pc += 4;
    *b.c++ = A_MOV_LSL(6, 6, 8); b.pc += 4;
    *b.c++ = A_STR(1, 6, 0); b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 129); b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0); b.pc += 4;
    *b.c++ = A_MOV_IMM(2, 0); b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 6); b.pc += 4;
    *b.c++ = A_SWI(6); b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0x17); b.pc += 4;
    *b.c++ = A_MOV_LSL(6, 6, 8); b.pc += 4;
    *b.c++ = A_STR(1, 6, 4); b.pc += 4;
    *b.c++ = A_STR(2, 6, 8); b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 4); b.pc += 4;
    *b.c++ = A_SWI(4); b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0x17); b.pc += 4;
    *b.c++ = A_MOV_LSL(6, 6, 8); b.pc += 4;
    *b.c++ = A_STR(0, 6, 12); b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 129); b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0); b.pc += 4;
    *b.c++ = A_MOV_IMM(2, 0); b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 6); b.pc += 4;
    *b.c++ = A_SWI(6); b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0x17); b.pc += 4;
    *b.c++ = A_MOV_LSL(6, 6, 8); b.pc += 4;
    *b.c++ = A_ADD_IMM(6, 6, 0x24); b.pc += 4;
    *b.c++ = A_STR(1, 6, 0); b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 128); b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 6); b.pc += 4;
    *b.c++ = A_SWI(6); b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0x17); b.pc += 4;
    *b.c++ = A_MOV_LSL(6, 6, 8); b.pc += 4;
    *b.c++ = A_STR(1, 6, 16); b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 0x38); b.pc += 4;
    *b.c++ = A_MOV_LSL(0, 0, 20); b.pc += 4;
    *b.c++ = A_ADD_IMM(0, 0, 0x070000); b.pc += 4;
    *b.c++ = A_ADD_IMM(0, 0, 0x1100); b.pc += 4;
    *b.c++ = A_ADD_IMM(0, 0, 0x01E0); b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 5); b.pc += 4;
    *b.c++ = A_SWI(5); b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 128); b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 6); b.pc += 4;
    *b.c++ = A_SWI(6); b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0x17); b.pc += 4;
    *b.c++ = A_MOV_LSL(6, 6, 8); b.pc += 4;
    *b.c++ = A_STR(1, 6, 20); b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 129); b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0); b.pc += 4;
    *b.c++ = A_MOV_IMM(2, 0); b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 6); b.pc += 4;
    *b.c++ = A_SWI(6); b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0x17); b.pc += 4;
    *b.c++ = A_MOV_LSL(6, 6, 8); b.pc += 4;
    *b.c++ = A_STR(1, 6, 24); b.pc += 4;
    *b.c++ = A_STR(2, 6, 28); b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 0x38); b.pc += 4;
    *b.c++ = A_MOV_LSL(0, 0, 20); b.pc += 4;
    *b.c++ = A_ADD_IMM(0, 0, 0x070000); b.pc += 4;
    *b.c++ = A_ADD_IMM(0, 0, 0x1100); b.pc += 4;
    *b.c++ = A_ADD_IMM(0, 0, 0x01F0); b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 5); b.pc += 4;
    *b.c++ = A_SWI(5); b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0x17); b.pc += 4;
    *b.c++ = A_MOV_LSL(6, 6, 8); b.pc += 4;
    *b.c++ = A_ADD_IMM(6, 6, 0x20); b.pc += 4;
    *b.c++ = A_STR(0, 6, 0); b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 125); b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 6); b.pc += 4;
    *b.c++ = A_SWI(6); b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 229); b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0); b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 6); b.pc += 4;
    *b.c++ = A_SWI(6); b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0x17); b.pc += 4;
    *b.c++ = A_MOV_LSL(6, 6, 8); b.pc += 4;
    *b.c++ = A_ADD_IMM(6, 6, 0x38); b.pc += 4;
    *b.c++ = A_STR(1, 6, 0); b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 44); b.pc += 4;
    *b.c++ = A_SWI(44); b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0x17); b.pc += 4;
    *b.c++ = A_MOV_LSL(6, 6, 8); b.pc += 4;
    *b.c++ = A_ADD_IMM(6, 6, 0x28); b.pc += 4;
    *b.c++ = A_STR(0, 6, 0); b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 124); b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 6); b.pc += 4;
    *b.c++ = A_SWI(6); b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 44); b.pc += 4;
    *b.c++ = A_SWI(44); b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0x17); b.pc += 4;
    *b.c++ = A_MOV_LSL(6, 6, 8); b.pc += 4;
    *b.c++ = A_ADD_IMM(6, 6, 0x2C); b.pc += 4;
    *b.c++ = A_STR(0, 6, 0); b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 0x38); b.pc += 4;
    *b.c++ = A_MOV_LSL(0, 0, 20); b.pc += 4;
    *b.c++ = A_ADD_IMM(0, 0, 0x070000); b.pc += 4;
    *b.c++ = A_ADD_IMM(0, 0, 0x1100); b.pc += 4;
    *b.c++ = A_ADD_IMM(0, 0, 0x0200); b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 5); b.pc += 4;
    *b.c++ = A_SWI(5); b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0x17); b.pc += 4;
    *b.c++ = A_MOV_LSL(6, 6, 8); b.pc += 4;
    *b.c++ = A_ADD_IMM(6, 6, 0x30); b.pc += 4;
    *b.c++ = A_STR(0, 6, 0); b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 0x38); b.pc += 4;
    *b.c++ = A_MOV_LSL(0, 0, 20); b.pc += 4;
    *b.c++ = A_ADD_IMM(0, 0, 0x070000); b.pc += 4;
    *b.c++ = A_ADD_IMM(0, 0, 0x1100); b.pc += 4;
    *b.c++ = A_ADD_IMM(0, 0, 0x0200); b.pc += 4;
    *b.c++ = A_ADD_IMM(0, 0, 0x0010); b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 5); b.pc += 4;
    *b.c++ = A_SWI(5); b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0x17); b.pc += 4;
    *b.c++ = A_MOV_LSL(6, 6, 8); b.pc += 4;
    *b.c++ = A_ADD_IMM(6, 6, 0x34); b.pc += 4;
    *b.c++ = A_STR(0, 6, 0); b.pc += 4;
    /* Free-space probe: OS_FSControl 5 reports the ADFS free-list total. */
    *b.c++ = A_MOV_IMM(0, 5);         b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 29);       b.pc += 4;
    *b.c++ = A_SWI(29);               b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0xB00);     b.pc += 4;
    *b.c++ = A_ADD_IMM(6, 6, 0x70);   b.pc += 4;
    *b.c++ = A_STR(0, 6, 0);          b.pc += 4;

    /* OS_GBPB 6: read the current directory name ("$", owner). */
    *b.c++ = A_MOV_IMM(0, 6); b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0); b.pc += 4;
    *b.c++ = A_MOV_IMM(2, 0x1C); b.pc += 4;
    *b.c++ = A_MOV_LSL(2, 2, 8); b.pc += 4;
    *b.c++ = A_ADD_IMM(2, 2, 0x80); b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 12); b.pc += 4;
    *b.c++ = A_SWI(12); b.pc += 4;


    /* Palette probe: OS_Byte 160 mapping and VDU 19 physical colour. */
    *b.c++ = A_MOV_IMM(0, 160);       b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 1);         b.pc += 4;
    *b.c++ = A_MOV_IMM(2, 2);         b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 6);        b.pc += 4;
    *b.c++ = A_SWI(6);                b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 160);       b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 1);         b.pc += 4;
    *b.c++ = A_MOV_IMM(2, 0);         b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 6);        b.pc += 4;
    *b.c++ = A_SWI(6);                b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0xB00);     b.pc += 4;
    *b.c++ = A_ADD_IMM(6, 6, 0xC0);   b.pc += 4;
    *b.c++ = A_STR(2, 6, 0);          b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 19);        b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 0);        b.pc += 4;
    *b.c++ = A_SWI(0);                b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 1);        b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 0);        b.pc += 4;
    *b.c++ = A_SWI(0);                b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 2);        b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 0);        b.pc += 4;
    *b.c++ = A_SWI(0);                b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 0);        b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 0);        b.pc += 4;
    *b.c++ = A_SWI(0);                b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 0);        b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 0);        b.pc += 4;
    *b.c++ = A_SWI(0);                b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 255);        b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 0);        b.pc += 4;
    *b.c++ = A_SWI(0);                b.pc += 4;

    /* Heap claim/free probe: allocate two blocks, free the first, then claim
     * again and confirm the freed block is reused. */
    *b.c++ = A_MOV_IMM(0, 6);         b.pc += 4;
    *b.c++ = A_MOV_IMM(3, 0x100);     b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 30);       b.pc += 4;
    *b.c++ = A_SWI(30);               b.pc += 4;
    *b.c++ = A_MOV_IMM(4, 0x390);     b.pc += 4;
    *b.c++ = A_STR(2, 4, 0);          b.pc += 4;   /* first block */
    *b.c++ = A_MOV_IMM(0, 6);         b.pc += 4;
    *b.c++ = A_MOV_IMM(3, 0x200);     b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 30);       b.pc += 4;
    *b.c++ = A_SWI(30);               b.pc += 4;
    *b.c++ = A_MOV_IMM(4, 0x394);     b.pc += 4;
    *b.c++ = A_STR(2, 4, 0);          b.pc += 4;   /* second block */
    *b.c++ = A_MOV_IMM(0, 7);         b.pc += 4;
    *b.c++ = A_MOV_IMM(2, 0x390);     b.pc += 4;
    *b.c++ = A_LDR(2, 2, 0);          b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 30);       b.pc += 4;
    *b.c++ = A_SWI(30);               b.pc += 4;   /* free first */
    *b.c++ = A_MOV_IMM(0, 6);         b.pc += 4;
    *b.c++ = A_MOV_IMM(3, 0x80);      b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 30);       b.pc += 4;
    *b.c++ = A_SWI(30);               b.pc += 4;
    *b.c++ = A_MOV_IMM(4, 0x398);     b.pc += 4;
    *b.c++ = A_STR(2, 4, 0);          b.pc += 4;   /* reused block */

    /* Execute the RESOURCEFS module command through OS_CLI. */
    *b.c++ = A_MOV_IMM(0, 0x38);      b.pc += 4;
    *b.c++ = A_MOV_LSL(0, 0, 20);     b.pc += 4;
    *b.c++ = A_ADD_IMM(0, 0, R2_MODULE4_CMD_NAME_OFF & 0xFF0000u); b.pc += 4;
    *b.c++ = A_ADD_IMM(0, 0, R2_MODULE4_CMD_NAME_OFF & 0xFF00u);   b.pc += 4;
    *b.c++ = A_ADD_IMM(0, 0, R2_MODULE4_CMD_NAME_OFF & 0xFFu);     b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 5);        b.pc += 4;
    *b.c++ = A_SWI(5);                b.pc += 4;   /* OS_CLI *RESOURCES */

    *b.c++ = A_MOV_IMM(0, 0x38);      b.pc += 4;
    *b.c++ = A_MOV_LSL(0, 0, 20);     b.pc += 4;
    *b.c++ = A_ADD_IMM(0, 0, R2_MODULE4_CMD2_NAME_OFF & 0xFF0000u); b.pc += 4;
    *b.c++ = A_ADD_IMM(0, 0, R2_MODULE4_CMD2_NAME_OFF & 0xFF00u);   b.pc += 4;
    *b.c++ = A_ADD_IMM(0, 0, R2_MODULE4_CMD2_NAME_OFF & 0xFFu);     b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 5);        b.pc += 4;
    *b.c++ = A_SWI(5);                b.pc += 4;   /* OS_CLI *MOUNTS */

    *b.c++ = A_MOV_IMM(0, 0x38);      b.pc += 4;
    *b.c++ = A_MOV_LSL(0, 0, 20);     b.pc += 4;
    *b.c++ = A_ADD_IMM(0, 0, R2_MODULE4_CMD3_NAME_OFF & 0xFF0000u); b.pc += 4;
    *b.c++ = A_ADD_IMM(0, 0, R2_MODULE4_CMD3_NAME_OFF & 0xFF00u);   b.pc += 4;
    *b.c++ = A_ADD_IMM(0, 0, R2_MODULE4_CMD3_NAME_OFF & 0xFFu);     b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 5);        b.pc += 4;
    *b.c++ = A_SWI(5);                b.pc += 4;   /* OS_CLI *CAT */

    *b.c++ = A_MOV_IMM(0, 0x38);      b.pc += 4;
    *b.c++ = A_MOV_LSL(0, 0, 20);     b.pc += 4;
    *b.c++ = A_ADD_IMM(0, 0, R2_CMD4_NAME_OFF & 0xFF0000u); b.pc += 4;
    *b.c++ = A_ADD_IMM(0, 0, R2_CMD4_NAME_OFF & 0xFF00u);   b.pc += 4;
    *b.c++ = A_ADD_IMM(0, 0, R2_CMD4_NAME_OFF & 0xFFu);     b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 5);        b.pc += 4;
    *b.c++ = A_SWI(5);                b.pc += 4;   /* OS_CLI *HELP */

    *b.c++ = A_MOV_IMM(12, 24);       b.pc += 4;
    *b.c++ = A_SWI(24);               b.pc += 4;   /* OS_ReadMonotonicTime */
    *b.c++ = A_MOV_IMM(2, 0x3AC);     b.pc += 4;
    *b.c++ = A_STR(0, 2, 0);          b.pc += 4;

    *b.c++ = A_MOV_IMM(0, 10);        b.pc += 4;   /* base 10 */
    *b.c++ = A_MOV_IMM(1, 0x38);      b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 20);     b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, R2_NUMSTR_OFF & 0xFF0000u); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, R2_NUMSTR_OFF & 0xFF00u);   b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, R2_NUMSTR_OFF & 0xFFu);     b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 21);       b.pc += 4;
    *b.c++ = A_SWI(21);               b.pc += 4;   /* OS_ReadUnsigned */
    *b.c++ = A_MOV_IMM(3, 0x3B4);     b.pc += 4;
    *b.c++ = A_STR(2, 3, 0);          b.pc += 4;   /* value */
    *b.c++ = A_MOV_IMM(3, 0x3B8);     b.pc += 4;
    *b.c++ = A_STR(1, 3, 0);          b.pc += 4;   /* terminator pointer */

    /* Hex-form OS_ReadUnsigned: "&1F" overrides the base. */
    *b.c++ = A_MOV_IMM(0, 10);        b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0x38);      b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 20);     b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, 0x070000); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, 0x1100); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, 0x00A0); b.pc += 4;   /* 0x038711A0 "&1F" */
    *b.c++ = A_MOV_IMM(12, 21);       b.pc += 4;
    *b.c++ = A_SWI(21);               b.pc += 4;
    *b.c++ = A_MOV_IMM(3, 0x1D00);    b.pc += 4;
    *b.c++ = A_STR(2, 3, 0);          b.pc += 4;
    *b.c++ = A_MOV_IMM(3, 0x1E00);    b.pc += 4;
    *b.c++ = A_STR(1, 3, 0);          b.pc += 4;

    /* base_digits prefix: "2_1010" is ten. */
    *b.c++ = A_MOV_IMM(0, 10);        b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0x38);      b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 20);     b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, 0x070000); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, 0x1100); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, 0x00B0); b.pc += 4;   /* 0x038711B0 "2_1010" */
    *b.c++ = A_MOV_IMM(12, 21);       b.pc += 4;
    *b.c++ = A_SWI(21);               b.pc += 4;
    *b.c++ = A_MOV_IMM(3, 0x1F00);    b.pc += 4;
    *b.c++ = A_STR(2, 3, 0);          b.pc += 4;
    *b.c++ = A_MOV_IMM(3, 0x1F40);    b.pc += 4;
    *b.c++ = A_STR(1, 3, 0);          b.pc += 4;

    /* OS_Byte 0 with R1=1 returns machine type 6 and preserves R0. */
    *b.c++ = A_MOV_IMM(0, 0);         b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 1);         b.pc += 4;
    *b.c++ = A_MOV_IMM(2, 0xAA);      b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 6);        b.pc += 4;
    *b.c++ = A_SWI(6);                b.pc += 4;
    *b.c++ = A_MOV_IMM(3, 0x1F80);    b.pc += 4;
    *b.c++ = A_STR(1, 3, 0);          b.pc += 4;
    *b.c++ = A_MOV_IMM(3, 0x1E80);    b.pc += 4;
    *b.c++ = A_STR(0, 3, 0);          b.pc += 4;

    /* OS_ReadSysInfo 9,0 returns the OS name string pointer. */
    *b.c++ = A_MOV_IMM(0, 9);         b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0);         b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 88);       b.pc += 4;
    *b.c++ = A_SWI(88);               b.pc += 4;
    *b.c++ = A_MOV_IMM(3, 0x1FC0);    b.pc += 4;
    *b.c++ = A_STR(0, 3, 0);          b.pc += 4;

    *b.c++ = A_MOV_IMM(0, 0x38);      b.pc += 4;
    *b.c++ = A_MOV_LSL(0, 0, 20);     b.pc += 4;
    *b.c++ = A_ADD_IMM(0, 0, R2_WRITEN_STR_OFF & 0xFF0000u); b.pc += 4;
    *b.c++ = A_ADD_IMM(0, 0, R2_WRITEN_STR_OFF & 0xFF00u);   b.pc += 4;
    *b.c++ = A_ADD_IMM(0, 0, R2_WRITEN_STR_OFF & 0xFFu);     b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 3);         b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 0x46);     b.pc += 4;
    *b.c++ = A_SWI(0x46);             b.pc += 4;   /* OS_WriteN */

    /* FDC block probe: read sector 1 of an attached ADFS floppy into 0x3400.
     * Without a disc the controller reports RNF and the probe is skipped. */
    *b.c++ = A_MOV_IMM(4, 0x32);      b.pc += 4;
    *b.c++ = A_MOV_LSL(4, 4, 4);      b.pc += 4;
    *b.c++ = A_ADD_IMM(4, 4, 5);      b.pc += 4;
    *b.c++ = A_MOV_LSL(4, 4, 16);     b.pc += 4;   /* 0x03250000 IOC latches */
    *b.c++ = A_MOV_IMM(0, 0x1E);      b.pc += 4;   /* drive 0, side 0, motor on */
    *b.c++ = A_STRB(0, 4, 0x40);      b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 0x08);      b.pc += 4;   /* MFM, controller running */
    *b.c++ = A_STRB(0, 4, 0x18);      b.pc += 4;
    *b.c++ = A_MOV_IMM(5, 0x33);      b.pc += 4;
    *b.c++ = A_MOV_LSL(5, 5, 4);      b.pc += 4;
    *b.c++ = A_ADD_IMM(5, 5, 1);      b.pc += 4;
    *b.c++ = A_MOV_LSL(5, 5, 16);     b.pc += 4;   /* 0x03310000 FDC */
    *b.c++ = A_MOV_IMM(0, 0);         b.pc += 4;
    *b.c++ = A_STRB(0, 5, 4);         b.pc += 4;   /* track 0 */
    *b.c++ = A_MOV_IMM(0, 2);         b.pc += 4;
    *b.c++ = A_STRB(0, 5, 8);         b.pc += 4;   /* root directory sector */
    *b.c++ = A_MOV_IMM(0, 0x80);      b.pc += 4;
    *b.c++ = A_STRB(0, 5, 0);         b.pc += 4;   /* read sector */
    *b.c++ = A_MOV_IMM(6, 0x20000);   b.pc += 4;   /* timeout */
    uint32_t fdc_wait = b.pc;
    *b.c++ = A_LDRB(0, 5, 0);         b.pc += 4;
    *b.c++ = A_TST_IMM(0, 0x02);      b.pc += 4;
    rom_emit_branch(&b, "i_fdc_drq", 0x1A000000u);
    *b.c++ = A_TST_IMM(0, 0x01);      b.pc += 4;
    rom_emit_branch(&b, "i_fdc_fail", 0x0A000000u);
    *b.c++ = A_SUBS_IMM(6, 6, 1);     b.pc += 4;
    *b.c++ = A_BNE(b.pc, fdc_wait);     b.pc += 4;
    uint32_t fdc_fail_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "fdc_fail_pc", fdc_fail_pc);
    *b.c++ = A_MOV_IMM(2, 0x490);     b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 0);         b.pc += 4;
    *b.c++ = A_STR(0, 2, 0);          b.pc += 4;   /* no disc */
    rom_emit_branch(&b, "i_fdc_fail_done", 0xEA000000u);
    uint32_t fdc_drq_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "fdc_drq_pc", fdc_drq_pc);
    *b.c++ = A_MOV_IMM(7, 0x34);      b.pc += 4;
    *b.c++ = A_MOV_LSL(7, 7, 8);      b.pc += 4;   /* 0x3400 */
    *b.c++ = A_MOV_IMM(8, 256);       b.pc += 4;
    uint32_t fdc_read = b.pc;
    *b.c++ = A_LDRB(0, 5, 12);        b.pc += 4;
    *b.c++ = A_STRB_POST(0, 7, 1);    b.pc += 4;
    *b.c++ = A_SUBS_IMM(8, 8, 1);     b.pc += 4;
    rom_emit_branch(&b, "i_fdc_bytes_done", 0x0A000000u);
    uint32_t fdc_next = b.pc;
    *b.c++ = A_LDRB(0, 5, 0);         b.pc += 4;
    *b.c++ = A_TST_IMM(0, 0x02);      b.pc += 4;
    *b.c++ = A_BNE(b.pc, fdc_read);     b.pc += 4;
    *b.c++ = A_TST_IMM(0, 0x01);      b.pc += 4;
    rom_emit_branch(&b, "i_fdc_short", 0x0A000000u);
    *b.c++ = A_B(b.pc, fdc_next);       b.pc += 4;
    uint32_t fdc_short_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "fdc_short_pc", fdc_short_pc);
    rom_emit_branch(&b, "i_fdc_short_done", 0xEA000000u);
    uint32_t fdc_ok_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "fdc_ok_pc", fdc_ok_pc);
    *b.c++ = A_MOV_IMM(6, 0x40000);   b.pc += 4;
    uint32_t fdc_busy_wait = b.pc;
    *b.c++ = A_LDRB(0, 5, 0);         b.pc += 4;
    *b.c++ = A_TST_IMM(0, 0x01);      b.pc += 4;
    rom_emit_branch(&b, "i_fdc_busy_done", 0x0A000000u);
    *b.c++ = A_SUBS_IMM(6, 6, 1);     b.pc += 4;
    *b.c++ = A_BNE(b.pc, fdc_busy_wait);b.pc += 4;
    uint32_t fdc_busy_done_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "fdc_busy_done_pc", fdc_busy_done_pc);
    rom_patch_name(&b, "i_fdc_busy_done", "fdc_busy_done_pc");
    *b.c++ = A_MOV_IMM(2, 0x490);     b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 1);         b.pc += 4;
    *b.c++ = A_STR(0, 2, 0);          b.pc += 4;   /* sector read ok */

    /* Old ADFS directory: 5-byte Hugo header, then 26-byte entries. */
    *b.c++ = A_MOV_IMM(7, 0x34);      b.pc += 4;
    *b.c++ = A_MOV_LSL(7, 7, 8);      b.pc += 4;
    *b.c++ = A_ADD_IMM(7, 7, 5);      b.pc += 4;   /* first entry */
    *b.c++ = A_MOV_REG(9, 7);         b.pc += 4;
    *b.c++ = A_MOV_IMM(11, 0x35);     b.pc += 4;
    *b.c++ = A_MOV_LSL(11, 11, 8);    b.pc += 4;   /* names buffer */
    *b.c++ = A_MOV_IMM(10, 0);        b.pc += 4;   /* entry count */
    uint32_t adfs_entry_loop = b.pc;
    *b.c++ = A_CMP_IMM(10, 9);        b.pc += 4;
    rom_emit_branch(&b, "i_adfs_done", 0xAA000000u);
    *b.c++ = A_LDRB(0, 9, 0);         b.pc += 4;
    *b.c++ = A_AND_IMM(0, 0, 0x7F);   b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0);         b.pc += 4;
    rom_emit_branch(&b, "i_adfs_end0", 0x0A000000u);
    *b.c++ = A_MOV_REG(6, 9);         b.pc += 4;   /* entry base */
    *b.c++ = A_MOV_IMM(8, 10);        b.pc += 4;
    uint32_t adfs_copy = b.pc;
    *b.c++ = A_LDRB_POST(0, 9, 1);    b.pc += 4;
    *b.c++ = A_AND_IMM(0, 0, 0x7F);   b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0x0D);      b.pc += 4;
    rom_emit_branch(&b, "i_adfs_name_end", 0x0A000000u);
    *b.c++ = A_CMP_IMM(0, 0);         b.pc += 4;
    rom_emit_branch(&b, "i_adfs_name_end2", 0x0A000000u);
    *b.c++ = A_STRB_POST(0, 11, 1);   b.pc += 4;
    *b.c++ = A_SUBS_IMM(8, 8, 1);     b.pc += 4;
    *b.c++ = A_BNE(b.pc, adfs_copy);    b.pc += 4;
    uint32_t adfs_name_end_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "adfs_name_end_pc", adfs_name_end_pc);
    *b.c++ = A_MOV_IMM(0, 0);         b.pc += 4;
    *b.c++ = A_STRB_POST(0, 11, 1);   b.pc += 4;
    *b.c++ = A_ADD_IMM(10, 10, 1);    b.pc += 4;
    *b.c++ = A_ADD_IMM(9, 6, 26);     b.pc += 4;
    *b.c++ = A_B(b.pc, adfs_entry_loop); b.pc += 4;
    uint32_t adfs_done_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "adfs_done_pc", adfs_done_pc);
    *b.c++ = A_MOV_IMM(2, 0x4B0);     b.pc += 4;
    *b.c++ = A_STR(10, 2, 0);         b.pc += 4;   /* entry count */
    *b.c++ = A_MOV_IMM(2, 0x4A0);     b.pc += 4;
    *b.c++ = A_MOV_IMM(3, 0x35);      b.pc += 4;
    *b.c++ = A_MOV_LSL(3, 3, 8);      b.pc += 4;
    *b.c++ = A_LDR(0, 3, 0);          b.pc += 4;
    *b.c++ = A_STR(0, 2, 0);          b.pc += 4;   /* first decoded name word */
    rom_emit_branch(&b, "i_fdc_done", 0xEA000000u);
    rom_patch_name(&b, "i_adfs_done", "adfs_done_pc");
    rom_patch_name(&b, "i_adfs_end0", "adfs_done_pc");
    rom_patch_name(&b, "i_adfs_name_end", "adfs_name_end_pc");
    rom_patch_name(&b, "i_adfs_name_end2", "adfs_name_end_pc");
    rom_patch_name(&b, "i_fdc_drq", "fdc_drq_pc");
    rom_patch_name(&b, "i_fdc_fail", "fdc_fail_pc");
    rom_patch_name(&b, "i_fdc_bytes_done", "fdc_ok_pc");
    rom_patch_name(&b, "i_fdc_short", "fdc_short_pc");
    rom_patch_name(&b, "i_fdc_short_done", "fdc_ok_pc");

    uint32_t fdc_join_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "fdc_join_pc", fdc_join_pc);
    rom_patch_name(&b, "i_fdc_fail_done", "fdc_join_pc");
    rom_patch_name(&b, "i_fdc_done", "fdc_join_pc");

    /* Now that the root directory is decoded, exercise the ADFS catalogue. */
    *b.c++ = A_MOV_IMM(0, 0);         b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0x38);      b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 20);     b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, R2_ADFS_NAME_OFF & 0xFF0000u); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, R2_ADFS_NAME_OFF & 0xFF00u);   b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, R2_ADFS_NAME_OFF & 0xFFu);     b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 29);       b.pc += 4;
    *b.c++ = A_SWI(29);               b.pc += 4;   /* select ADFS */
    *b.c++ = A_MOV_IMM(0, 0);         b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0x36);      b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 8);      b.pc += 4;
    *b.c++ = A_MOV_IMM(2, 8);         b.pc += 4;
    *b.c++ = A_MOV_IMM(3, 0);         b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 12);       b.pc += 4;
    *b.c++ = A_SWI(12);               b.pc += 4;   /* OS_GBPB ADFS catalogue */
    *b.c++ = A_MOV_IMM(6, 0x4D0);     b.pc += 4;
    *b.c++ = A_MOV_IMM(7, 0x36);      b.pc += 4;
    *b.c++ = A_MOV_LSL(7, 7, 8);      b.pc += 4;
    *b.c++ = A_LDR(7, 7, 0);          b.pc += 4;
    *b.c++ = A_STR(7, 6, 0);          b.pc += 4;   /* first catalogue word */
    *b.c++ = A_MOV_IMM(0, 1);         b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0x24);      b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 8);      b.pc += 4;   /* 0x2400 buffer */
    *b.c++ = A_MOV_IMM(2, 2);         b.pc += 4;   /* two records */
    *b.c++ = A_MOV_IMM(3, 0);         b.pc += 4;   /* index 0 */
    *b.c++ = A_MOV_IMM(12, 12);       b.pc += 4;
    *b.c++ = A_SWI(12);               b.pc += 4;   /* OS_GBPB reason 1 */
    *b.c++ = A_MOV_IMM(6, 0x9A0);     b.pc += 4;
    *b.c++ = A_STR(4, 6, 0);          b.pc += 4;   /* records read */

    /* Read the first data sector of root entry 0 (!Billion). */
    *b.c++ = A_MOV_IMM(6, 0x490);     b.pc += 4;
    *b.c++ = A_LDR(6, 6, 0);          b.pc += 4;
    *b.c++ = A_CMP_IMM(6, 0);         b.pc += 4;
    rom_emit_branch(&b, "i_fx_skip", 0x0A000000u);
    *b.c++ = A_MOV_IMM(7, 0x34);      b.pc += 4;
    *b.c++ = A_MOV_LSL(7, 7, 8);      b.pc += 4;
    *b.c++ = A_ADD_IMM(7, 7, 5);      b.pc += 4;
    *b.c++ = A_LDRB(4, 7, 18);        b.pc += 4;
    *b.c++ = A_LDRB(0, 7, 19);        b.pc += 4;
    *b.c++ = A_MOV_LSL(0, 0, 8);      b.pc += 4;
    *b.c++ = A_ORR_REG(4, 4, 0);      b.pc += 4;
    *b.c++ = A_LDRB(0, 7, 20);        b.pc += 4;
    *b.c++ = A_MOV_LSL(0, 0, 16);     b.pc += 4;
    *b.c++ = A_ORR_REG(4, 4, 0);      b.pc += 4;
    *b.c++ = A_LDRB(0, 7, 21);        b.pc += 4;
    *b.c++ = A_MOV_LSL(0, 0, 24);     b.pc += 4;
    *b.c++ = A_ORR_REG(4, 4, 0);      b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0x500);     b.pc += 4;
    *b.c++ = A_STR(4, 6, 0);          b.pc += 4;   /* length */
    *b.c++ = A_LDRB(5, 7, 22);        b.pc += 4;
    *b.c++ = A_LDRB(0, 7, 23);        b.pc += 4;
    *b.c++ = A_MOV_LSL(0, 0, 8);      b.pc += 4;
    *b.c++ = A_ORR_REG(5, 5, 0);      b.pc += 4;
    *b.c++ = A_LDRB(0, 7, 24);        b.pc += 4;
    *b.c++ = A_MOV_LSL(0, 0, 16);     b.pc += 4;
    *b.c++ = A_ORR_REG(5, 5, 0);      b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0x4F0);     b.pc += 4;
    *b.c++ = A_STR(5, 6, 0);          b.pc += 4;   /* sector */
    *b.c++ = A_LSR_IMM(8, 5, 5);      b.pc += 4;   /* track */
    *b.c++ = A_MOV_LSL(9, 5, 27);     b.pc += 4;
    *b.c++ = A_LSR_IMM(9, 9, 27);     b.pc += 4;   /* rem */
    *b.c++ = A_LSR_IMM(10, 9, 4);     b.pc += 4;   /* side */
    *b.c++ = A_MOV_LSL(9, 9, 28);     b.pc += 4;
    *b.c++ = A_LSR_IMM(9, 9, 28);     b.pc += 4;   /* sector-in-track (0-based) */

    *b.c++ = A_MOV_IMM(4, 0x32);      b.pc += 4;
    *b.c++ = A_MOV_LSL(4, 4, 4);      b.pc += 4;   /* 0x320 */
    *b.c++ = A_ADD_IMM(4, 4, 5);      b.pc += 4;   /* 0x325 */
    *b.c++ = A_MOV_LSL(4, 4, 16);     b.pc += 4;   /* 0x03250000 */
    *b.c++ = A_MOV_IMM(0, 0x0E);      b.pc += 4;
    *b.c++ = A_CMP_IMM(10, 0);        b.pc += 4;
    rom_emit_branch(&b, "i_fx_side", 0x1A000000u);
    *b.c++ = A_ADD_IMM(0, 0, 0x10);   b.pc += 4;
    uint32_t fx_side_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "fx_side_pc", fx_side_pc);
    *b.c++ = A_STRB(0, 4, 0x40);      b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 0x08);      b.pc += 4;
    *b.c++ = A_STRB(0, 4, 0x18);      b.pc += 4;

    *b.c++ = A_MOV_IMM(4, 0x33);      b.pc += 4;
    *b.c++ = A_MOV_LSL(4, 4, 4);      b.pc += 4;
    *b.c++ = A_ADD_IMM(4, 4, 1);      b.pc += 4;
    *b.c++ = A_MOV_LSL(4, 4, 16);     b.pc += 4;   /* FDC */
    *b.c++ = A_STRB(8, 4, 4);         b.pc += 4;   /* track register */
    *b.c++ = A_STRB(8, 4, 12);        b.pc += 4;   /* seek target */
    *b.c++ = A_MOV_IMM(0, 0x10);      b.pc += 4;
    *b.c++ = A_STRB(0, 4, 0);         b.pc += 4;   /* seek */
    *b.c++ = A_MOV_IMM(6, 0x40000);   b.pc += 4;
    uint32_t fx_seek = b.pc;
    *b.c++ = A_LDRB(0, 4, 0);         b.pc += 4;
    *b.c++ = A_TST_IMM(0, 0x01);      b.pc += 4;
    rom_emit_branch(&b, "i_fx_seek_done", 0x0A000000u);
    *b.c++ = A_SUBS_IMM(6, 6, 1);     b.pc += 4;
    *b.c++ = A_BNE(b.pc, fx_seek);      b.pc += 4;
    rom_emit_branch(&b, "i_fx_seek_fail", 0xEA000000u);
    uint32_t fx_seek_done_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "fx_seek_done_pc", fx_seek_done_pc);
    *b.c++ = A_STRB(9, 4, 8);         b.pc += 4;   /* sector */
    *b.c++ = A_MOV_IMM(0, 0x80);      b.pc += 4;
    *b.c++ = A_STRB(0, 4, 0);         b.pc += 4;   /* read */
    *b.c++ = A_MOV_IMM(6, 0x40000);   b.pc += 4;
    uint32_t fx_wait = b.pc;
    *b.c++ = A_LDRB(0, 4, 0);         b.pc += 4;
    *b.c++ = A_TST_IMM(0, 0x02);      b.pc += 4;
    rom_emit_branch(&b, "i_fx_drq", 0x1A000000u);
    *b.c++ = A_TST_IMM(0, 0x01);      b.pc += 4;
    rom_emit_branch(&b, "i_fx_fail", 0x0A000000u);
    *b.c++ = A_SUBS_IMM(6, 6, 1);     b.pc += 4;
    *b.c++ = A_BNE(b.pc, fx_wait);      b.pc += 4;
    rom_emit_branch(&b, "i_fx_to", 0xEA000000u);
    uint32_t fx_drq_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "fx_drq_pc", fx_drq_pc);
    *b.c++ = A_MOV_IMM(7, 0x37);      b.pc += 4;
    *b.c++ = A_MOV_LSL(7, 7, 8);      b.pc += 4;
    *b.c++ = A_MOV_IMM(8, 256);       b.pc += 4;
    uint32_t fx_read = b.pc;
    *b.c++ = A_LDRB(0, 4, 12);        b.pc += 4;
    *b.c++ = A_STRB_POST(0, 7, 1);    b.pc += 4;
    *b.c++ = A_SUBS_IMM(8, 8, 1);     b.pc += 4;
    rom_emit_branch(&b, "i_fx_bytes", 0x0A000000u);
    uint32_t fx_next = b.pc;
    *b.c++ = A_LDRB(0, 4, 0);         b.pc += 4;
    *b.c++ = A_TST_IMM(0, 0x02);      b.pc += 4;
    *b.c++ = A_BNE(b.pc, fx_read);      b.pc += 4;
    *b.c++ = A_B(b.pc, fx_next);        b.pc += 4;
    uint32_t fx_ok_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "fx_ok_pc", fx_ok_pc);
    *b.c++ = A_MOV_IMM(6, 0x520);     b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 1);         b.pc += 4;
    *b.c++ = A_STR(0, 6, 0);          b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0x510);     b.pc += 4;
    *b.c++ = A_MOV_IMM(7, 0x37);      b.pc += 4;
    *b.c++ = A_MOV_LSL(7, 7, 8);      b.pc += 4;
    *b.c++ = A_LDR(7, 7, 0);          b.pc += 4;
    *b.c++ = A_STR(7, 6, 0);          b.pc += 4;
    rom_emit_branch(&b, "i_fx_ok_join", 0xEA000000u);
    uint32_t fx_fail_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "fx_fail_pc", fx_fail_pc);
    *b.c++ = A_MOV_IMM(6, 0x530);     b.pc += 4;
    *b.c++ = A_LDRB(0, 4, 0);         b.pc += 4;
    *b.c++ = A_STR(0, 6, 0);          b.pc += 4;   /* status */
    *b.c++ = A_MOV_IMM(6, 0x520);     b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 0);         b.pc += 4;
    *b.c++ = A_STR(0, 6, 0);          b.pc += 4;
    rom_emit_branch(&b, "i_fx_fail_join", 0xEA000000u);
    rom_patch_name(&b, "i_fx_side", "fx_side_pc");
    rom_patch_name(&b, "i_fx_seek_done", "fx_seek_done_pc");
    rom_patch_name(&b, "i_fx_seek_fail", "fx_fail_pc");
    rom_patch_name(&b, "i_fx_drq", "fx_drq_pc");
    rom_patch_name(&b, "i_fx_fail", "fx_fail_pc");
    rom_patch_name(&b, "i_fx_to", "fx_fail_pc");
    rom_patch_name(&b, "i_fx_bytes", "fx_ok_pc");
    rom_patch_value(&b, "i_fx_ok_join", fx_fail_pc + 28u);
    rom_patch_value(&b, "i_fx_fail_join", fx_fail_pc + 28u);
    rom_patch_value(&b, "i_fx_skip", fx_fail_pc + 28u);

    *b.c++ = A_MOV_IMM(0, 0x40);      b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0x38);      b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 20);     b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, 0x70F00u & 0xFF0000u); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, 0x70F00u & 0xFF00u);   b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, 0x70F00u & 0xFFu);     b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 13);       b.pc += 4;
    *b.c++ = A_SWI(13);               b.pc += 4;   /* open !Billion */
    *b.c++ = A_CMP_IMM(0, 0);         b.pc += 4;
    rom_emit_branch(&b, "i_bo_skip", 0x0A000000u);
    *b.c++ = A_MOV_IMM(12, 10);       b.pc += 4;
    *b.c++ = A_SWI(10);               b.pc += 4;   /* first byte */
    *b.c++ = A_MOV_IMM(2, 0x590);     b.pc += 4;
    *b.c++ = A_STR(0, 2, 0);          b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 3);         b.pc += 4;
    *b.c++ = A_MOV_IMM(2, 254);       b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 0x570);     b.pc += 4;
    *b.c++ = A_LDR(0, 0, 0);          b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 9);        b.pc += 4;
    *b.c++ = A_SWI(9);                b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 0x570);     b.pc += 4;
    *b.c++ = A_LDR(0, 0, 0);          b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 10);       b.pc += 4;
    *b.c++ = A_SWI(10);               b.pc += 4;
    *b.c++ = A_MOV_IMM(2, 0x600);    b.pc += 4;
    *b.c++ = A_STR(0, 2, 0);          b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 0x570);     b.pc += 4;
    *b.c++ = A_LDR(0, 0, 0);          b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 10);       b.pc += 4;
    *b.c++ = A_SWI(10);               b.pc += 4;
    *b.c++ = A_MOV_IMM(2, 0x610);    b.pc += 4;
    *b.c++ = A_STR(0, 2, 0);          b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 0x570);     b.pc += 4;
    *b.c++ = A_LDR(0, 0, 0);          b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 10);       b.pc += 4;
    *b.c++ = A_SWI(10);               b.pc += 4;
    *b.c++ = A_MOV_IMM(2, 0x620);    b.pc += 4;
    *b.c++ = A_STR(0, 2, 0);          b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 0x570);     b.pc += 4;
    *b.c++ = A_LDR(0, 0, 0);          b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 10);       b.pc += 4;
    *b.c++ = A_SWI(10);               b.pc += 4;
    *b.c++ = A_MOV_IMM(2, 0x630);    b.pc += 4;
    *b.c++ = A_STR(0, 2, 0);          b.pc += 4;

    *b.c++ = A_MOV_IMM(1, 0x570);     b.pc += 4;
    *b.c++ = A_LDR(1, 1, 0);          b.pc += 4;   /* handle */
    *b.c++ = A_MOV_IMM(2, 0x74);      b.pc += 4;
    *b.c++ = A_MOV_LSL(2, 2, 4);      b.pc += 4;   /* buffer */
    *b.c++ = A_MOV_IMM(3, 4);         b.pc += 4;   /* count */
    *b.c++ = A_MOV_IMM(4, 0);         b.pc += 4;   /* offset */
    *b.c++ = A_MOV_IMM(0, 3);         b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 12);       b.pc += 4;
    *b.c++ = A_SWI(12);               b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0x720);     b.pc += 4;
    *b.c++ = A_STR(4, 6, 0);          b.pc += 4;   /* next offset */
    *b.c++ = A_MOV_IMM(6, 0x710);     b.pc += 4;
    *b.c++ = A_MOV_IMM(4, 0x74);      b.pc += 4;
    *b.c++ = A_MOV_LSL(4, 4, 4);      b.pc += 4;
    *b.c++ = A_LDR(4, 4, 0);          b.pc += 4;
    *b.c++ = A_STR(4, 6, 0);          b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0x570);     b.pc += 4;
    *b.c++ = A_LDR(1, 1, 0);          b.pc += 4;   /* handle */
    *b.c++ = A_MOV_IMM(2, 0x76);      b.pc += 4;
    *b.c++ = A_MOV_LSL(2, 2, 4);      b.pc += 4;   /* buffer */
    *b.c++ = A_MOV_IMM(3, 4);         b.pc += 4;   /* count */
    *b.c++ = A_MOV_IMM(4, 254);       b.pc += 4;   /* offset */
    *b.c++ = A_MOV_IMM(0, 3);         b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 12);       b.pc += 4;
    *b.c++ = A_SWI(12);               b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0x750);     b.pc += 4;
    *b.c++ = A_STR(4, 6, 0);          b.pc += 4;   /* next offset */
    *b.c++ = A_MOV_IMM(6, 0x730);     b.pc += 4;
    *b.c++ = A_MOV_IMM(4, 0x76);      b.pc += 4;
    *b.c++ = A_MOV_LSL(4, 4, 4);      b.pc += 4;
    *b.c++ = A_LDR(4, 4, 0);          b.pc += 4;
    *b.c++ = A_STR(4, 6, 0);          b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 0);         b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0x570);     b.pc += 4;
    *b.c++ = A_LDR(1, 1, 0);          b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 13);       b.pc += 4;
    *b.c++ = A_SWI(13);               b.pc += 4;   /* close */
    *b.c++ = A_MOV_IMM(0, 0);         b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0x38);      b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 20);     b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, 0x70F00u & 0xFF0000u); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, 0x70F00u & 0xFF00u);   b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, 0x70F00u & 0xFFu);     b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 8);        b.pc += 4;
    *b.c++ = A_SWI(8);                b.pc += 4;   /* OS_File metadata */
    uint32_t bo_skip_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "bo_skip_pc", bo_skip_pc);
    rom_patch_name(&b, "i_bo_skip", "bo_skip_pc");

    /* mkdir probe: create NEWDIR, check type/length, delete, confirm gone. */
    *b.c++ = A_MOV_IMM(6, 0xB00); b.pc += 4;
    *b.c++ = A_ADD_IMM(6, 6, 0x70); b.pc += 4;
    *b.c++ = A_LDR(0, 6, 0); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0); b.pc += 4;
    rom_emit_branch(&b, "i_mk_skip", 0x0A000000u);
    *b.c++ = A_MOV_IMM(0, 8); b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0x38); b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 20); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, 0x070000); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, 0x1100); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, 0x0040); b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 8); b.pc += 4;
    *b.c++ = A_SWI(8); b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0x1B); b.pc += 4;
    *b.c++ = A_MOV_LSL(6, 6, 8); b.pc += 4;
    *b.c++ = A_ADD_IMM(6, 6, 0xD0); b.pc += 4;
    *b.c++ = A_STR(0, 6, 0); b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 0); b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0x38); b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 20); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, 0x070000); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, 0x1100); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, 0x0040); b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 8); b.pc += 4;
    *b.c++ = A_SWI(8); b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0x1B); b.pc += 4;
    *b.c++ = A_MOV_LSL(6, 6, 8); b.pc += 4;
    *b.c++ = A_ADD_IMM(6, 6, 0xD4); b.pc += 4;
    *b.c++ = A_STR(0, 6, 0); b.pc += 4;
    *b.c++ = A_MOV_IMM(5, 0x5); b.pc += 4;
    *b.c++ = A_MOV_LSL(5, 5, 8); b.pc += 4;
    *b.c++ = A_ADD_IMM(5, 5, 0x80); b.pc += 4;
    *b.c++ = A_LDR(0, 5, 0); b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0x1B); b.pc += 4;
    *b.c++ = A_MOV_LSL(6, 6, 8); b.pc += 4;
    *b.c++ = A_ADD_IMM(6, 6, 0xD8); b.pc += 4;
    *b.c++ = A_STR(0, 6, 0); b.pc += 4;
    *b.c++ = A_MOV_IMM(5, 0x5); b.pc += 4;
    *b.c++ = A_MOV_LSL(5, 5, 8); b.pc += 4;
    *b.c++ = A_ADD_IMM(5, 5, 0xC0); b.pc += 4;
    *b.c++ = A_LDR(0, 5, 0); b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0x1B); b.pc += 4;
    *b.c++ = A_MOV_LSL(6, 6, 8); b.pc += 4;
    *b.c++ = A_ADD_IMM(6, 6, 0xDC); b.pc += 4;
    *b.c++ = A_STR(0, 6, 0); b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 6); b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0x38); b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 20); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, 0x070000); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, 0x1100); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, 0x0040); b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 8); b.pc += 4;
    *b.c++ = A_SWI(8); b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0x1B); b.pc += 4;
    *b.c++ = A_MOV_LSL(6, 6, 8); b.pc += 4;
    *b.c++ = A_ADD_IMM(6, 6, 0xE0); b.pc += 4;
    *b.c++ = A_STR(0, 6, 0); b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 0); b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0x38); b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 20); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, 0x070000); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, 0x1100); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, 0x0040); b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 8); b.pc += 4;
    *b.c++ = A_SWI(8); b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0x1B); b.pc += 4;
    *b.c++ = A_MOV_LSL(6, 6, 8); b.pc += 4;
    *b.c++ = A_ADD_IMM(6, 6, 0xE4); b.pc += 4;
    *b.c++ = A_STR(0, 6, 0); b.pc += 4;
    uint32_t mk_skip_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "mk_skip_pc", mk_skip_pc);
    rom_patch_name(&b, "i_mk_skip", "mk_skip_pc");

    /* minimal save probe: save RENSRC and record the result. */
    *b.c++ = A_MOV_IMM(6, 0xB00); b.pc += 4;
    *b.c++ = A_ADD_IMM(6, 6, 0x70); b.pc += 4;
    *b.c++ = A_LDR(0, 6, 0); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0); b.pc += 4;
    rom_emit_branch(&b, "i_ren_skip", 0x0A000000u);
    *b.c++ = A_MOV_IMM(0, 1); b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0x38); b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 20); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, 0x070000); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, 0x1100); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, 0x0050); b.pc += 4;
    *b.c++ = A_MOV_IMM(2, 0x19); b.pc += 4;
    *b.c++ = A_MOV_LSL(2, 2, 8); b.pc += 4;
    *b.c++ = A_MOV_IMM(3, 0x19); b.pc += 4;
    *b.c++ = A_MOV_LSL(3, 3, 8); b.pc += 4;
    *b.c++ = A_ADD_IMM(3, 3, 1); b.pc += 4;
    *b.c++ = A_MOV_IMM(4, 0x3F); b.pc += 4;
    *b.c++ = A_MOV_LSL(4, 4, 8); b.pc += 4;
    *b.c++ = A_ADD_IMM(5, 4, 6); b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 8); b.pc += 4;
    *b.c++ = A_SWI(8); b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0x1E); b.pc += 4;
    *b.c++ = A_MOV_LSL(6, 6, 8); b.pc += 4;
    *b.c++ = A_ADD_IMM(6, 6, 0x20); b.pc += 4;
    *b.c++ = A_STR(0, 6, 0); b.pc += 4;
    /* *RENAME onto an existing name ($ = root) must be refused. */
    *b.c++ = A_MOV_IMM(0, 0x38); b.pc += 4;
    *b.c++ = A_MOV_LSL(0, 0, 20); b.pc += 4;
    *b.c++ = A_ADD_IMM(0, 0, 0x070000); b.pc += 4;
    *b.c++ = A_ADD_IMM(0, 0, 0x1100); b.pc += 4;
    *b.c++ = A_ADD_IMM(0, 0, 0x02C0); b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 5); b.pc += 4;
    *b.c++ = A_SWI(5); b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 5); b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0x38); b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 20); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, 0x070000); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, 0x1100); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, 0x0050); b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 8); b.pc += 4;
    *b.c++ = A_SWI(8); b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0x1E); b.pc += 4;
    *b.c++ = A_MOV_LSL(6, 6, 8); b.pc += 4;
    *b.c++ = A_ADD_IMM(6, 6, 0x48); b.pc += 4;
    *b.c++ = A_STR(0, 6, 0); b.pc += 4;
    *b.c++ = A_MOV_IMM(7, 0x5C0); b.pc += 4;
    *b.c++ = A_LDR(0, 7, 0); b.pc += 4;
    *b.c++ = A_ADD_IMM(6, 6, 4); b.pc += 4;
    *b.c++ = A_STR(0, 6, 0); b.pc += 4;
    /* *RENAME RENSRC RENDBG (the real rename). */
    *b.c++ = A_MOV_IMM(0, 0x38); b.pc += 4;
    *b.c++ = A_MOV_LSL(0, 0, 20); b.pc += 4;
    *b.c++ = A_ADD_IMM(0, 0, 0x070000); b.pc += 4;
    *b.c++ = A_ADD_IMM(0, 0, 0x1100); b.pc += 4;
    *b.c++ = A_ADD_IMM(0, 0, 0x0140); b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 5); b.pc += 4;
    *b.c++ = A_SWI(5); b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0x1E); b.pc += 4;
    *b.c++ = A_MOV_LSL(6, 6, 8); b.pc += 4;
    *b.c++ = A_ADD_IMM(6, 6, 0x40); b.pc += 4;
    *b.c++ = A_STR(0, 6, 0); b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 5); b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0x38); b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 20); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, 0x070000); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, 0x1100); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, 0x0058); b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 8); b.pc += 4;
    *b.c++ = A_SWI(8); b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0x1E); b.pc += 4;
    *b.c++ = A_MOV_LSL(6, 6, 8); b.pc += 4;
    *b.c++ = A_ADD_IMM(6, 6, 0x90); b.pc += 4;
    *b.c++ = A_STR(0, 6, 0); b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 6); b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0x38); b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 20); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, 0x070000); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, 0x1100); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, 0x0058); b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 8); b.pc += 4;
    *b.c++ = A_SWI(8); b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0x1E); b.pc += 4;
    *b.c++ = A_MOV_LSL(6, 6, 8); b.pc += 4;
    *b.c++ = A_ADD_IMM(6, 6, 0x60); b.pc += 4;
    *b.c++ = A_STR(0, 6, 0); b.pc += 4;
    /* *CDIR TSTDIR */
    *b.c++ = A_MOV_IMM(0, 0x38); b.pc += 4;
    *b.c++ = A_MOV_LSL(0, 0, 20); b.pc += 4;
    *b.c++ = A_ADD_IMM(0, 0, 0x070000); b.pc += 4;
    *b.c++ = A_ADD_IMM(0, 0, 0x1100); b.pc += 4;
    *b.c++ = A_ADD_IMM(0, 0, 0x0160); b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0x1E); b.pc += 4;
    *b.c++ = A_MOV_LSL(6, 6, 8); b.pc += 4;
    *b.c++ = A_ADD_IMM(6, 6, 0x68); b.pc += 4;
    *b.c++ = A_STR(0, 6, 0); b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 5); b.pc += 4;
    *b.c++ = A_SWI(5); b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0x1E); b.pc += 4;
    *b.c++ = A_MOV_LSL(6, 6, 8); b.pc += 4;
    *b.c++ = A_ADD_IMM(6, 6, 0xA0); b.pc += 4;
    *b.c++ = A_STR(0, 6, 0); b.pc += 4;
    /* *DIR TSTDIR -> CSD */
    *b.c++ = A_MOV_IMM(0, 0x38); b.pc += 4;
    *b.c++ = A_MOV_LSL(0, 0, 20); b.pc += 4;
    *b.c++ = A_ADD_IMM(0, 0, 0x070000); b.pc += 4;
    *b.c++ = A_ADD_IMM(0, 0, 0x1300); b.pc += 4;
    *b.c++ = A_ADD_IMM(0, 0, 0x0020); b.pc += 4;   /* "DIR TSTDIR" */
    *b.c++ = A_MOV_IMM(12, 5); b.pc += 4;
    *b.c++ = A_SWI(5); b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0x1F); b.pc += 4;
    *b.c++ = A_MOV_LSL(6, 6, 8); b.pc += 4;
    *b.c++ = A_ADD_IMM(6, 6, 0x90); b.pc += 4;
    *b.c++ = A_LDR(0, 6, 0); b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0x1E); b.pc += 4;
    *b.c++ = A_MOV_LSL(6, 6, 8); b.pc += 4;
    *b.c++ = A_ADD_IMM(6, 6, 0xF0); b.pc += 4;
    *b.c++ = A_STR(0, 6, 0); b.pc += 4;            /* 0x1EF0: CSD after DIR TSTDIR */
    /* *DIR $ -> root */
    *b.c++ = A_MOV_IMM(0, 0x38); b.pc += 4;
    *b.c++ = A_MOV_LSL(0, 0, 20); b.pc += 4;
    *b.c++ = A_ADD_IMM(0, 0, 0x070000); b.pc += 4;
    *b.c++ = A_ADD_IMM(0, 0, 0x1300); b.pc += 4;
    *b.c++ = A_ADD_IMM(0, 0, 0x0030); b.pc += 4;   /* "DIR $" */
    *b.c++ = A_MOV_IMM(12, 5); b.pc += 4;
    *b.c++ = A_SWI(5); b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0x1F); b.pc += 4;
    *b.c++ = A_MOV_LSL(6, 6, 8); b.pc += 4;
    *b.c++ = A_ADD_IMM(6, 6, 0x90); b.pc += 4;
    *b.c++ = A_LDR(0, 6, 0); b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0x1E); b.pc += 4;
    *b.c++ = A_MOV_LSL(6, 6, 8); b.pc += 4;
    *b.c++ = A_ADD_IMM(6, 6, 0xF4); b.pc += 4;
    *b.c++ = A_STR(0, 6, 0); b.pc += 4;
    /* *LIB $ -> library root sector 2 */
    *b.c++ = A_MOV_IMM(0, 0x38); b.pc += 4;
    *b.c++ = A_MOV_LSL(0, 0, 20); b.pc += 4;
    *b.c++ = A_ADD_IMM(0, 0, 0x070000); b.pc += 4;
    *b.c++ = A_ADD_IMM(0, 0, 0x1300); b.pc += 4;
    *b.c++ = A_ADD_IMM(0, 0, 0x0050); b.pc += 4;   /* "LIB $" */
    *b.c++ = A_MOV_IMM(12, 5); b.pc += 4;
    *b.c++ = A_SWI(5); b.pc += 4;
    /* metadata TSTDIR: type */
    *b.c++ = A_MOV_IMM(0, 5); b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0x38); b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 20); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, 0x070000); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, 0x1100); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, 0x0160); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, 0x0005); b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 8); b.pc += 4;
    *b.c++ = A_SWI(8); b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0x1E); b.pc += 4;
    *b.c++ = A_MOV_LSL(6, 6, 8); b.pc += 4;
    *b.c++ = A_ADD_IMM(6, 6, 0xB4); b.pc += 4;
    *b.c++ = A_STR(0, 6, 0); b.pc += 4;
    *b.c++ = A_MOV_IMM(7, 0x5C0); b.pc += 4;
    *b.c++ = A_LDR(0, 7, 0); b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0x1E); b.pc += 4;
    *b.c++ = A_MOV_LSL(6, 6, 8); b.pc += 4;
    *b.c++ = A_ADD_IMM(6, 6, 0xB0); b.pc += 4;
    *b.c++ = A_STR(0, 6, 0); b.pc += 4;
    /* *REMOVE TSTDIR */
    *b.c++ = A_MOV_IMM(0, 0x38); b.pc += 4;
    *b.c++ = A_MOV_LSL(0, 0, 20); b.pc += 4;
    *b.c++ = A_ADD_IMM(0, 0, 0x070000); b.pc += 4;
    *b.c++ = A_ADD_IMM(0, 0, 0x1100); b.pc += 4;
    *b.c++ = A_ADD_IMM(0, 0, 0x0180); b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 5); b.pc += 4;
    *b.c++ = A_SWI(5); b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0x1E); b.pc += 4;
    *b.c++ = A_MOV_LSL(6, 6, 8); b.pc += 4;
    *b.c++ = A_ADD_IMM(6, 6, 0xD0); b.pc += 4;
    *b.c++ = A_STR(0, 6, 0); b.pc += 4;
    /* metadata TSTDIR again: expect gone */
    *b.c++ = A_MOV_IMM(0, 5); b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0x38); b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 20); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, 0x070000); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, 0x1100); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, 0x0160); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, 0x0005); b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 8); b.pc += 4;
    *b.c++ = A_SWI(8); b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0x1E); b.pc += 4;
    *b.c++ = A_MOV_LSL(6, 6, 8); b.pc += 4;
    *b.c++ = A_ADD_IMM(6, 6, 0xE0); b.pc += 4;
    *b.c++ = A_STR(0, 6, 0); b.pc += 4;
    /* Empty-directory guard: deleting the non-empty ARC-03 "!" directory
     * must fail and leave it in place.  On ARC-01 the name is absent and
     * the same calls simply return zero. */
    *b.c++ = A_MOV_IMM(0, 6); b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0x38); b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 20); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, 0x070000); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, 0x1100); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, 0x01B0); b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 8); b.pc += 4;
    *b.c++ = A_SWI(8); b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0x1E); b.pc += 4;
    *b.c++ = A_MOV_LSL(6, 6, 8); b.pc += 4;
    *b.c++ = A_ADD_IMM(6, 6, 0x3C); b.pc += 4;
    *b.c++ = A_STR(0, 6, 0); b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 5); b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0x38); b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 20); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, 0x070000); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, 0x1100); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, 0x01B0); b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 8); b.pc += 4;
    *b.c++ = A_SWI(8); b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0x1E); b.pc += 4;
    *b.c++ = A_MOV_LSL(6, 6, 8); b.pc += 4;
    *b.c++ = A_ADD_IMM(6, 6, 0x98); b.pc += 4;
    *b.c++ = A_STR(0, 6, 0); b.pc += 4;
    *b.c++ = A_MOV_IMM(7, 0x5C0); b.pc += 4;
    *b.c++ = A_LDR(0, 7, 0); b.pc += 4;
    *b.c++ = A_ADD_IMM(6, 6, 4); b.pc += 4;
    *b.c++ = A_STR(0, 6, 0); b.pc += 4;
    uint32_t ren_skip_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "ren_skip_pc", ren_skip_pc);
    rom_patch_name(&b, "i_ren_skip", "ren_skip_pc");

    /* @. probe: the CSD alias resolves against the root directory.  Try a
     * name present in either fixture; accept the first that resolves. */
    *b.c++ = A_MOV_IMM(6, 0xB00); b.pc += 4;
    *b.c++ = A_ADD_IMM(6, 6, 0x70); b.pc += 4;
    *b.c++ = A_LDR(0, 6, 0); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0); b.pc += 4;
    rom_emit_branch(&b, "i_at_skip", 0x0A000000u);
    *b.c++ = A_MOV_IMM(0, 5); b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0x38); b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 20); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, 0x070000); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, 0x1100); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, 0x0070); b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 8); b.pc += 4;
    *b.c++ = A_SWI(8); b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0xBD0); b.pc += 4;
    *b.c++ = A_STR(0, 6, 0); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0); b.pc += 4;
    rom_emit_branch(&b, "i_at_have", 0x1A000000u);
    *b.c++ = A_MOV_IMM(0, 5); b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0x38); b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 20); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, 0x070000); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, 0x1100); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, 0x0080); b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 8); b.pc += 4;
    *b.c++ = A_SWI(8); b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0xBD0); b.pc += 4;
    *b.c++ = A_STR(0, 6, 0); b.pc += 4;
    uint32_t at_have_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "at_have_pc", at_have_pc);
    rom_patch_name(&b, "i_at_have", "at_have_pc");
    uint32_t at_skip_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "at_skip_pc", at_skip_pc);
    rom_patch_name(&b, "i_at_skip", "at_skip_pc");
    *b.c++ = A_MOV_IMM(0, 0);         b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0x38);      b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 20);     b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, 0x70F10u & 0xFF0000u); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, 0x70F10u & 0xFF00u);   b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, 0x70F10u & 0xFFu);     b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 8);        b.pc += 4;
    *b.c++ = A_SWI(8);                b.pc += 4;   /* OS_File metadata for "!" */
    *b.c++ = A_MOV_IMM(2, 0x5A0);     b.pc += 4;
    *b.c++ = A_MOV_IMM(3, 0x580);     b.pc += 4;
    *b.c++ = A_LDR(3, 3, 0);          b.pc += 4;
    *b.c++ = A_STR(3, 2, 0);          b.pc += 4;   /* directory length */
    *b.c++ = A_MOV_IMM(2, 0x5B0);     b.pc += 4;
    *b.c++ = A_MOV_IMM(3, 0x5C0);     b.pc += 4;
    *b.c++ = A_LDR(3, 3, 0);          b.pc += 4;
    *b.c++ = A_STR(3, 2, 0);          b.pc += 4;   /* directory type */
    *b.c++ = A_MOV_IMM(0, 0);         b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0x38);      b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 20);     b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, 0x70F60u & 0xFF0000u); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, 0x70F60u & 0xFF00u);   b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, 0x70F60u & 0xFFu);     b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 8);        b.pc += 4;
    *b.c++ = A_SWI(8);                b.pc += 4;   /* OS_File metadata for DH1990 */
    *b.c++ = A_MOV_IMM(2, 0x970);     b.pc += 4;
    *b.c++ = A_MOV_IMM(3, 0x580);     b.pc += 4;
    *b.c++ = A_LDR(3, 3, 0);          b.pc += 4;
    *b.c++ = A_STR(3, 2, 0);          b.pc += 4;   /* multi-sector length */
    *b.c++ = A_MOV_IMM(2, 0x980);     b.pc += 4;
    *b.c++ = A_MOV_IMM(3, 0x5C0);     b.pc += 4;
    *b.c++ = A_LDR(3, 3, 0);          b.pc += 4;
    *b.c++ = A_STR(3, 2, 0);          b.pc += 4;   /* multi-sector type */
    *b.c++ = A_MOV_IMM(2, 0x990);     b.pc += 4;
    *b.c++ = A_MOV_IMM(3, 0x540);     b.pc += 4;
    *b.c++ = A_LDR(3, 3, 0);          b.pc += 4;
    *b.c++ = A_STR(3, 2, 0);          b.pc += 4;   /* multi-sector load */
    *b.c++ = A_MOV_IMM(0, 0);         b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0x38);      b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 20);     b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, 0x70F20u & 0xFF0000u); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, 0x70F20u & 0xFF00u);   b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, 0x70F20u & 0xFFu);     b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 8);        b.pc += 4;
    *b.c++ = A_SWI(8);                b.pc += 4;   /* OS_File metadata for nested file */
    *b.c++ = A_MOV_IMM(2, 0x5E0);     b.pc += 4;
    *b.c++ = A_MOV_IMM(3, 0x580);     b.pc += 4;
    *b.c++ = A_LDR(3, 3, 0);          b.pc += 4;
    *b.c++ = A_STR(3, 2, 0);          b.pc += 4;   /* nested length */
    *b.c++ = A_MOV_IMM(2, 0x5F0);     b.pc += 4;
    *b.c++ = A_MOV_IMM(3, 0x5C0);     b.pc += 4;
    *b.c++ = A_LDR(3, 3, 0);          b.pc += 4;
    *b.c++ = A_STR(3, 2, 0);          b.pc += 4;   /* nested type */
    *b.c++ = A_MOV_IMM(0, 0);         b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0x38);      b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 20);     b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, R2_ADFS_NAME_OFF & 0xFF0000u); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, R2_ADFS_NAME_OFF & 0xFF00u);   b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, R2_ADFS_NAME_OFF & 0xFFu);     b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 29);       b.pc += 4;
    *b.c++ = A_SWI(29);               b.pc += 4;   /* re-select ADFS */
    /* Unrooted, rooted, multi-sector, caret, and a caret negative probe. */
    emit_adfs_open_try(&b.c, &b.pc, rom, 0x70F20u, 0x800u, 0x810u, 0x820u);
    emit_adfs_open_try(&b.c, &b.pc, rom, 0x70F40u, 0x830u, 0x840u, 0x850u);
    emit_adfs_open_try(&b.c, &b.pc, rom, 0x70F60u, 0x860u, 0x870u, 0x880u);
    emit_adfs_open_try(&b.c, &b.pc, rom, 0x70F80u, 0x890u, 0x8A0u, 0x8B0u);
    emit_adfs_open_try(&b.c, &b.pc, rom, 0x70FA0u, 0x8C0u, 0x8D0u, 0x8E0u);

    /* Keep a nested handle open and read past the first sector. */
    *b.c++ = A_MOV_IMM(0, 0x40);      b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0x38);      b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 20);     b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, 0x70F20u & 0xFF0000u); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, 0x70F20u & 0xFF00u);   b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, 0x70F20u & 0xFFu);     b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 13);       b.pc += 4;
    *b.c++ = A_SWI(13);               b.pc += 4;
    *b.c++ = A_MOV_IMM(2, 0x900);     b.pc += 4;
    *b.c++ = A_STR(0, 2, 0);          b.pc += 4;   /* handle */
    *b.c++ = A_CMP_IMM(0, 0);         b.pc += 4;
    rom_emit_branch(&b, "i_ext_skip", 0x0A000000u);
    *b.c++ = A_MOV_IMM(0, 0x900);     b.pc += 4;
    *b.c++ = A_LDR(0, 0, 0);          b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0);         b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 9);        b.pc += 4;
    *b.c++ = A_SWI(9);                b.pc += 4;   /* OS_Args extent */
    *b.c++ = A_MOV_IMM(3, 0x910);     b.pc += 4;
    *b.c++ = A_STR(2, 3, 0);          b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 0x900);     b.pc += 4;
    *b.c++ = A_LDR(0, 0, 0);          b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 3);         b.pc += 4;
    *b.c++ = A_MOV_IMM(2, 1000);      b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 9);        b.pc += 4;
    *b.c++ = A_SWI(9);                b.pc += 4;   /* OS_Args set position */
    *b.c++ = A_MOV_IMM(0, 0x900);     b.pc += 4;
    *b.c++ = A_LDR(0, 0, 0);          b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 10);       b.pc += 4;
    *b.c++ = A_SWI(10);               b.pc += 4;   /* OS_BGet at 1000 */
    *b.c++ = A_MOV_IMM(2, 0x920);     b.pc += 4;
    *b.c++ = A_STR(0, 2, 0);          b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 0x900);     b.pc += 4;
    *b.c++ = A_LDR(0, 0, 0);          b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 2);         b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 9);        b.pc += 4;
    *b.c++ = A_SWI(9);                b.pc += 4;   /* OS_Args read pointer */
    *b.c++ = A_MOV_IMM(3, 0x940);     b.pc += 4;
    *b.c++ = A_STR(2, 3, 0);          b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 0x900);     b.pc += 4;
    *b.c++ = A_LDR(0, 0, 0);          b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 3);         b.pc += 4;
    *b.c++ = A_MOV_IMM(2, 0x460);     b.pc += 4;
    *b.c++ = A_ADD_IMM(2, 2, 6);      b.pc += 4;   /* 1126 */
    *b.c++ = A_MOV_IMM(12, 9);        b.pc += 4;
    *b.c++ = A_SWI(9);                b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 0x900);     b.pc += 4;
    *b.c++ = A_LDR(0, 0, 0);          b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 10);       b.pc += 4;
    *b.c++ = A_SWI(10);               b.pc += 4;   /* last byte */
    *b.c++ = A_MOV_IMM(2, 0x950);     b.pc += 4;
    *b.c++ = A_STR(0, 2, 0);          b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 0x900);     b.pc += 4;
    *b.c++ = A_LDR(0, 0, 0);          b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 3);         b.pc += 4;
    *b.c++ = A_MOV_IMM(2, 0x460);     b.pc += 4;
    *b.c++ = A_ADD_IMM(2, 2, 7);      b.pc += 4;   /* 1127 */
    *b.c++ = A_MOV_IMM(12, 9);        b.pc += 4;
    *b.c++ = A_SWI(9);                b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 0x900);     b.pc += 4;
    *b.c++ = A_LDR(0, 0, 0);          b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 10);       b.pc += 4;
    *b.c++ = A_SWI(10);               b.pc += 4;   /* EOF */
    *b.c++ = A_MOV_IMM(2, 0x960);     b.pc += 4;
    *b.c++ = A_STR(0, 2, 0);          b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0x900);     b.pc += 4;
    *b.c++ = A_LDR(1, 1, 0);          b.pc += 4;   /* handle */
    *b.c++ = A_MOV_IMM(2, 0x22);      b.pc += 4;
    *b.c++ = A_MOV_LSL(2, 2, 8);      b.pc += 4;   /* 0x2200 buffer */
    *b.c++ = A_MOV_IMM(3, 100);       b.pc += 4;   /* count */
    *b.c++ = A_MOV_IMM(4, 1000);      b.pc += 4;   /* offset */
    *b.c++ = A_MOV_IMM(0, 3);         b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 12);       b.pc += 4;
    *b.c++ = A_SWI(12);               b.pc += 4;   /* OS_GBPB: 100 bytes at 1000 */
    *b.c++ = A_MOV_IMM(6, 0x930);     b.pc += 4;
    *b.c++ = A_STR(4, 6, 0);          b.pc += 4;   /* next offset */
    *b.c++ = A_MOV_IMM(0, 0);         b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0x900);     b.pc += 4;
    *b.c++ = A_LDR(1, 1, 0);          b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 13);       b.pc += 4;
    *b.c++ = A_SWI(13);               b.pc += 4;   /* close */
    uint32_t ext_skip_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "ext_skip_pc", ext_skip_pc);
    rom_patch_name(&b, "i_ext_skip", "ext_skip_pc");

    /* ADFS save -> read-back -> delete probe (only with a disc). */
    *b.c++ = A_MOV_IMM(7, 0xB00); b.pc += 4;
    *b.c++ = A_ADD_IMM(7, 7, 0x70); b.pc += 4;
    *b.c++ = A_LDR(0, 7, 0); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0); b.pc += 4;
    rom_emit_branch(&b, "i_save_skip", 0x0A000000u);
    *b.c++ = A_MOV_IMM(1, 0x3F); b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 8); b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 0x53); b.pc += 4;
    *b.c++ = A_STRB_POST(0, 1, 1); b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 0x41); b.pc += 4;
    *b.c++ = A_STRB_POST(0, 1, 1); b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 0x56); b.pc += 4;
    *b.c++ = A_STRB_POST(0, 1, 1); b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 0x45); b.pc += 4;
    *b.c++ = A_STRB_POST(0, 1, 1); b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 0x44); b.pc += 4;
    *b.c++ = A_STRB_POST(0, 1, 1); b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 0x21); b.pc += 4;
    *b.c++ = A_STRB_POST(0, 1, 1); b.pc += 4;
    *b.c++ = A_MOV_IMM(9, 0x38); b.pc += 4;
    *b.c++ = A_MOV_LSL(9, 9, 20); b.pc += 4;
    *b.c++ = A_ADD_IMM(9, 9, 0x070000); b.pc += 4;
    *b.c++ = A_ADD_IMM(9, 9, 0x1100); b.pc += 4;
    *b.c++ = A_MOV_IMM(8, 0x3F); b.pc += 4;
    *b.c++ = A_MOV_LSL(8, 8, 8); b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 1); b.pc += 4;
    *b.c++ = A_MOV_REG(1, 9); b.pc += 4;
    *b.c++ = A_MOV_IMM(2, 0x190); b.pc += 4;
    *b.c++ = A_MOV_LSL(2, 2, 4); b.pc += 4;
    *b.c++ = A_MOV_IMM(3, 0x190); b.pc += 4;
    *b.c++ = A_MOV_LSL(3, 3, 4); b.pc += 4;
    *b.c++ = A_ADD_IMM(3, 3, 1); b.pc += 4;
    *b.c++ = A_MOV_REG(4, 8); b.pc += 4;
    *b.c++ = A_ADD_IMM(5, 8, 6); b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 8); b.pc += 4;
    *b.c++ = A_SWI(8); b.pc += 4;
    *b.c++ = A_MOV_IMM(7, 0xB00); b.pc += 4;
    *b.c++ = A_ADD_IMM(7, 7, 0xA0); b.pc += 4;
    *b.c++ = A_STR(0, 7, 0); b.pc += 4;
    /* OS_File 9: rewrite load/exec, then read them back. */
    *b.c++ = A_MOV_IMM(0, 9); b.pc += 4;
    *b.c++ = A_MOV_REG(1, 9); b.pc += 4;
    *b.c++ = A_MOV_IMM(2, 0x33); b.pc += 4;
    *b.c++ = A_MOV_LSL(2, 2, 8); b.pc += 4;
    *b.c++ = A_MOV_IMM(3, 0x44); b.pc += 4;
    *b.c++ = A_MOV_LSL(3, 3, 8); b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 8); b.pc += 4;
    *b.c++ = A_SWI(8); b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0x1B); b.pc += 4;
    *b.c++ = A_MOV_LSL(6, 6, 8); b.pc += 4;
    *b.c++ = A_ADD_IMM(6, 6, 0xF8); b.pc += 4;
    *b.c++ = A_STR(0, 6, 0); b.pc += 4;
    /* OS_File 10: write attributes (W + D bits), record first name bytes. */
    *b.c++ = A_MOV_IMM(0, 10); b.pc += 4;
    *b.c++ = A_MOV_REG(1, 9); b.pc += 4;
    *b.c++ = A_MOV_IMM(2, 0x0A); b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 8); b.pc += 4;
    *b.c++ = A_SWI(8); b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0x1C); b.pc += 4;
    *b.c++ = A_MOV_LSL(6, 6, 8); b.pc += 4;
    *b.c++ = A_ADD_IMM(6, 6, 0x08); b.pc += 4;
    *b.c++ = A_STR(0, 6, 0); b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0x1C); b.pc += 4;
    *b.c++ = A_MOV_LSL(6, 6, 8); b.pc += 4;
    *b.c++ = A_ADD_IMM(6, 6, 0x10); b.pc += 4;
    *b.c++ = A_MOV_IMM(5, 0x54); b.pc += 4;
    *b.c++ = A_MOV_LSL(5, 5, 4); b.pc += 4;
    *b.c++ = A_LDR(0, 5, 0); b.pc += 4;
    *b.c++ = A_STR_POST(0, 6, 4); b.pc += 4;
    *b.c++ = A_MOV_IMM(5, 0x55); b.pc += 4;
    *b.c++ = A_MOV_LSL(5, 5, 4); b.pc += 4;
    *b.c++ = A_LDR(0, 5, 0); b.pc += 4;
    *b.c++ = A_STR_POST(0, 6, 4); b.pc += 4;
    *b.c++ = A_MOV_IMM(5, 0x56); b.pc += 4;
    *b.c++ = A_MOV_LSL(5, 5, 4); b.pc += 4;
    *b.c++ = A_LDR(0, 5, 0); b.pc += 4;
    *b.c++ = A_STR_POST(0, 6, 4); b.pc += 4;
    *b.c++ = A_MOV_IMM(5, 0x58); b.pc += 4;
    *b.c++ = A_MOV_LSL(5, 5, 4); b.pc += 4;
    *b.c++ = A_LDR(0, 5, 0); b.pc += 4;
    *b.c++ = A_STR_POST(0, 6, 4); b.pc += 4;
    *b.c++ = A_MOV_IMM(5, 0x5C); b.pc += 4;
    *b.c++ = A_MOV_LSL(5, 5, 4); b.pc += 4;
    *b.c++ = A_LDR(0, 5, 0); b.pc += 4;
    *b.c++ = A_STR_POST(0, 6, 4); b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 0); b.pc += 4;
    *b.c++ = A_MOV_REG(1, 9); b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 8); b.pc += 4;
    *b.c++ = A_SWI(8); b.pc += 4;
    *b.c++ = A_MOV_IMM(5, 0x54); b.pc += 4;
    *b.c++ = A_MOV_LSL(5, 5, 4); b.pc += 4;
    *b.c++ = A_LDR(0, 5, 0); b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0x1B); b.pc += 4;
    *b.c++ = A_MOV_LSL(6, 6, 8); b.pc += 4;
    *b.c++ = A_ADD_IMM(6, 6, 0xF0); b.pc += 4;
    *b.c++ = A_STR(0, 6, 0); b.pc += 4;
    *b.c++ = A_MOV_IMM(5, 0x55); b.pc += 4;
    *b.c++ = A_MOV_LSL(5, 5, 4); b.pc += 4;
    *b.c++ = A_LDR(0, 5, 0); b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0x1B); b.pc += 4;
    *b.c++ = A_MOV_LSL(6, 6, 8); b.pc += 4;
    *b.c++ = A_ADD_IMM(6, 6, 0xF4); b.pc += 4;
    *b.c++ = A_STR(0, 6, 0); b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0x1C); b.pc += 4;
    *b.c++ = A_MOV_LSL(6, 6, 8); b.pc += 4;
    *b.c++ = A_ADD_IMM(6, 6, 0x10); b.pc += 4;
    *b.c++ = A_LDR_POST(0, 6, 4); b.pc += 4;
    *b.c++ = A_MOV_IMM(5, 0x54); b.pc += 4;
    *b.c++ = A_MOV_LSL(5, 5, 4); b.pc += 4;
    *b.c++ = A_STR(0, 5, 0); b.pc += 4;
    *b.c++ = A_LDR_POST(0, 6, 4); b.pc += 4;
    *b.c++ = A_MOV_IMM(5, 0x55); b.pc += 4;
    *b.c++ = A_MOV_LSL(5, 5, 4); b.pc += 4;
    *b.c++ = A_STR(0, 5, 0); b.pc += 4;
    *b.c++ = A_LDR_POST(0, 6, 4); b.pc += 4;
    *b.c++ = A_MOV_IMM(5, 0x56); b.pc += 4;
    *b.c++ = A_MOV_LSL(5, 5, 4); b.pc += 4;
    *b.c++ = A_STR(0, 5, 0); b.pc += 4;
    *b.c++ = A_LDR_POST(0, 6, 4); b.pc += 4;
    *b.c++ = A_MOV_IMM(5, 0x58); b.pc += 4;
    *b.c++ = A_MOV_LSL(5, 5, 4); b.pc += 4;
    *b.c++ = A_STR(0, 5, 0); b.pc += 4;
    *b.c++ = A_LDR_POST(0, 6, 4); b.pc += 4;
    *b.c++ = A_MOV_IMM(5, 0x5C); b.pc += 4;
    *b.c++ = A_MOV_LSL(5, 5, 4); b.pc += 4;
    *b.c++ = A_STR(0, 5, 0); b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 0x40); b.pc += 4;
    *b.c++ = A_MOV_REG(1, 9); b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 13); b.pc += 4;
    *b.c++ = A_SWI(13); b.pc += 4;
    *b.c++ = A_MOV_IMM(7, 0xB00); b.pc += 4;
    *b.c++ = A_ADD_IMM(7, 7, 0xA4); b.pc += 4;
    *b.c++ = A_STR(0, 7, 0); b.pc += 4;
    *b.c++ = A_MOV_IMM(7, 0xB00); b.pc += 4;
    *b.c++ = A_ADD_IMM(7, 7, 0xA4); b.pc += 4;
    *b.c++ = A_LDR(0, 7, 0); b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 10); b.pc += 4;
    *b.c++ = A_SWI(10); b.pc += 4;
    *b.c++ = A_MOV_IMM(7, 0xB00); b.pc += 4;
    *b.c++ = A_ADD_IMM(7, 7, 0xA8); b.pc += 4;
    *b.c++ = A_STR(0, 7, 0); b.pc += 4;
    *b.c++ = A_MOV_IMM(7, 0xB00); b.pc += 4;
    *b.c++ = A_ADD_IMM(7, 7, 0xA4); b.pc += 4;
    *b.c++ = A_LDR(0, 7, 0); b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 10); b.pc += 4;
    *b.c++ = A_SWI(10); b.pc += 4;
    *b.c++ = A_MOV_IMM(7, 0xB00); b.pc += 4;
    *b.c++ = A_ADD_IMM(7, 7, 0xAC); b.pc += 4;
    *b.c++ = A_STR(0, 7, 0); b.pc += 4;
    *b.c++ = A_MOV_IMM(7, 0xB00); b.pc += 4;
    *b.c++ = A_ADD_IMM(7, 7, 0xA4); b.pc += 4;
    *b.c++ = A_LDR(1, 7, 0); b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 0); b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 13); b.pc += 4;
    *b.c++ = A_SWI(13); b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 6); b.pc += 4;
    *b.c++ = A_MOV_REG(1, 9); b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 8); b.pc += 4;
    *b.c++ = A_SWI(8); b.pc += 4;
    *b.c++ = A_MOV_IMM(7, 0xB00); b.pc += 4;
    *b.c++ = A_ADD_IMM(7, 7, 0xB0); b.pc += 4;
    *b.c++ = A_STR(0, 7, 0); b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 0x40); b.pc += 4;
    *b.c++ = A_MOV_REG(1, 9); b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 13); b.pc += 4;
    *b.c++ = A_SWI(13); b.pc += 4;
    *b.c++ = A_MOV_IMM(7, 0xB00); b.pc += 4;
    *b.c++ = A_ADD_IMM(7, 7, 0xB4); b.pc += 4;
    *b.c++ = A_STR(0, 7, 0); b.pc += 4;
    uint32_t save_skip_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "save_skip_pc", save_skip_pc);
    rom_patch_name(&b, "i_save_skip", "save_skip_pc");

    /* CLI free/map probe: *FREE and *MAP report the on-disc map. */
    *b.c++ = A_MOV_IMM(0, 0x38); b.pc += 4;
    *b.c++ = A_MOV_LSL(0, 0, 20); b.pc += 4;
    *b.c++ = A_ADD_IMM(0, 0, 0x070000); b.pc += 4;
    *b.c++ = A_ADD_IMM(0, 0, 0x1100); b.pc += 4;
    *b.c++ = A_ADD_IMM(0, 0, 0x0020); b.pc += 4;   /* 0x03871120 "FREE" */
    *b.c++ = A_MOV_IMM(12, 5); b.pc += 4;
    *b.c++ = A_SWI(5); b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 0x38); b.pc += 4;
    *b.c++ = A_MOV_LSL(0, 0, 20); b.pc += 4;
    *b.c++ = A_ADD_IMM(0, 0, 0x070000); b.pc += 4;
    *b.c++ = A_ADD_IMM(0, 0, 0x1100); b.pc += 4;
    *b.c++ = A_ADD_IMM(0, 0, 0x0028); b.pc += 4;   /* 0x03871128 "MAP" */
    *b.c++ = A_MOV_IMM(12, 5); b.pc += 4;
    *b.c++ = A_SWI(5); b.pc += 4;

    /* *Ex alias probe: clear the map end slot, run *Ex, and record the
     * value it fills in (the map path writes the fragment count to 0x1B94). */
    *b.c++ = A_MOV_IMM(6, 0x1B); b.pc += 4;
    *b.c++ = A_MOV_LSL(6, 6, 8); b.pc += 4;
    *b.c++ = A_ADD_IMM(6, 6, 0x94); b.pc += 4;
    *b.c++ = A_MOV_IMM(7, 0); b.pc += 4;
    *b.c++ = A_STR(7, 6, 0); b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 0x38); b.pc += 4;
    *b.c++ = A_MOV_LSL(0, 0, 20); b.pc += 4;
    *b.c++ = A_ADD_IMM(0, 0, 0x070000); b.pc += 4;
    *b.c++ = A_ADD_IMM(0, 0, 0x1100); b.pc += 4;
    *b.c++ = A_ADD_IMM(0, 0, 0x0090); b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 5); b.pc += 4;
    *b.c++ = A_SWI(5); b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0x1B); b.pc += 4;
    *b.c++ = A_MOV_LSL(6, 6, 8); b.pc += 4;
    *b.c++ = A_ADD_IMM(6, 6, 0x94); b.pc += 4;
    *b.c++ = A_LDR(7, 6, 0); b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0xBD); b.pc += 4;
    *b.c++ = A_MOV_LSL(6, 6, 4); b.pc += 4;
    *b.c++ = A_ADD_IMM(6, 6, 8); b.pc += 4;
    *b.c++ = A_STR(7, 6, 0); b.pc += 4;

    /* Multi-sector save probe: save 300 patterned bytes, check bytes either
     * side of the 256-byte sector boundary, delete, then refresh the free
     * total.  Only runs when a writable disc is attached. */
    *b.c++ = A_MOV_IMM(7, 0xB00); b.pc += 4;
    *b.c++ = A_ADD_IMM(7, 7, 0x70); b.pc += 4;
    *b.c++ = A_LDR(0, 7, 0); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0); b.pc += 4;
    rom_emit_branch(&b, "i_ms_skip", 0x0A000000u);
    /* Fill 0x3F00..0x3F12B with (offset & 0xFF). */
    *b.c++ = A_MOV_IMM(1, 0x3F); b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 8); b.pc += 4;
    *b.c++ = A_MOV_IMM(2, 0); b.pc += 4;
    uint32_t ms_fill = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "ms_fill", ms_fill);
    *b.c++ = A_STRB(2, 1, 0); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, 1); b.pc += 4;
    *b.c++ = A_ADD_IMM(2, 2, 1); b.pc += 4;
    *b.c++ = A_CMP_IMM(2, 300); b.pc += 4;
    rom_emit_branch(&b, "i_ms_fill", 0xBA000000u);
    /* OS_File 1: save 300 bytes as NEWFILE. */
    *b.c++ = A_MOV_IMM(0, 1); b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0x38); b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 20); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, 0x070000); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, 0x1100); b.pc += 4;
    *b.c++ = A_MOV_IMM(2, 0x190); b.pc += 4;
    *b.c++ = A_MOV_LSL(2, 2, 4); b.pc += 4;
    *b.c++ = A_MOV_IMM(3, 0x190); b.pc += 4;
    *b.c++ = A_MOV_LSL(3, 3, 4); b.pc += 4;
    *b.c++ = A_ADD_IMM(3, 3, 1); b.pc += 4;
    *b.c++ = A_MOV_IMM(4, 0x3F); b.pc += 4;
    *b.c++ = A_MOV_LSL(4, 4, 8); b.pc += 4;
    *b.c++ = A_ADD_IMM(5, 4, 300); b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 8); b.pc += 4;
    *b.c++ = A_SWI(8); b.pc += 4;
    *b.c++ = A_MOV_IMM(7, 0x5D0); b.pc += 4;
    *b.c++ = A_ADD_IMM(7, 7, 8); b.pc += 4;
    *b.c++ = A_STR(0, 7, 0); b.pc += 4;      /* save result */
    *b.c++ = A_MOV_IMM(8, 0); b.pc += 4;      /* handle */
    *b.c++ = A_MOV_IMM(7, 0); b.pc += 4;      /* checkpoints matched */
    *b.c++ = A_MOV_IMM(9, 0); b.pc += 4;      /* mismatch flag */
    *b.c++ = A_CMP_IMM(0, 1); b.pc += 4;
    rom_emit_branch(&b, "i_ms_fail", 0x1A000000u);
    /* Open NEWFILE for read-back. */
    *b.c++ = A_MOV_IMM(0, 0x40); b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0x38); b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 20); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, 0x070000); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, 0x1100); b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 13); b.pc += 4;
    *b.c++ = A_SWI(13); b.pc += 4;
    *b.c++ = A_MOV_REG(8, 0); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0); b.pc += 4;
    rom_emit_branch(&b, "i_ms_open_fail", 0xDA000000u);
    {
        static const int ms_positions[] = { 0, 1, 127, 254, 255, 256, 299 };
        for (unsigned msi = 0; msi < sizeof ms_positions / sizeof ms_positions[0]; msi++) {
            int pos = ms_positions[msi];
            *b.c++ = A_MOV_REG(0, 8);            b.pc += 4;
            *b.c++ = A_MOV_IMM(1, 3);            b.pc += 4;
            if (pos == 299) {
                *b.c++ = A_MOV_IMM(2, 300);      b.pc += 4;
                *b.c++ = A_SUB_IMM(2, 2, 1);     b.pc += 4;
            } else {
                *b.c++ = A_MOV_IMM(2, (uint32_t)pos); b.pc += 4;
            }
            *b.c++ = A_MOV_IMM(12, 9);           b.pc += 4;
            *b.c++ = A_SWI(9);                   b.pc += 4;   /* OS_Args set position */
            *b.c++ = A_MOV_REG(0, 8);            b.pc += 4;
            *b.c++ = A_MOV_IMM(12, 10);          b.pc += 4;
            *b.c++ = A_SWI(10);                  b.pc += 4;   /* OS_BGet */
            *b.c++ = A_MOV_IMM(10, (uint32_t)(pos & 0xFF)); b.pc += 4;
            *b.c++ = A_CMP_R(0, 10);             b.pc += 4;
            rom_emit_branch(&b, "i_ms_bad", 0x1A000000u);
            *b.c++ = A_ADD_IMM(7, 7, 1);         b.pc += 4;
            rom_emit_branch(&b, "i_ms_next", 0xEA000000u);
            uint32_t ms_bad_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "ms_bad_pc", ms_bad_pc);
            *b.c++ = A_MOV_IMM(9, 1);            b.pc += 4;
            uint32_t ms_next_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "ms_next_pc", ms_next_pc);
            rom_patch_name(&b, "i_ms_bad", "ms_bad_pc");
            rom_patch_name(&b, "i_ms_next", "ms_next_pc");
        }
    }
    /* Close the handle. */
    *b.c++ = A_MOV_IMM(0, 0); b.pc += 4;
    *b.c++ = A_MOV_REG(1, 8); b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 13); b.pc += 4;
    *b.c++ = A_SWI(13); b.pc += 4;
    rom_emit_branch(&b, "i_ms_closed", 0xEA000000u);
    uint32_t ms_fail_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "ms_fail_pc", ms_fail_pc);
    *b.c++ = A_MOV_IMM(8, 0); b.pc += 4;
    *b.c++ = A_MOV_IMM(7, 0); b.pc += 4;
    *b.c++ = A_MOV_IMM(9, 1); b.pc += 4;
    uint32_t ms_closed_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "ms_closed_pc", ms_closed_pc);
    *b.c++ = A_MOV_IMM(6, 0x5D0); b.pc += 4;
    *b.c++ = A_ADD_IMM(6, 6, 0x18); b.pc += 4;
    *b.c++ = A_STR(7, 6, 0); b.pc += 4;      /* matched count */
    *b.c++ = A_MOV_IMM(6, 0x5D0); b.pc += 4;
    *b.c++ = A_ADD_IMM(6, 6, 0xC); b.pc += 4;
    *b.c++ = A_STR(9, 6, 0); b.pc += 4;      /* mismatch flag */
    /* Delete NEWFILE. */
    *b.c++ = A_MOV_IMM(0, 6); b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0x38); b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 20); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, 0x070000); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, 0x1100); b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 8); b.pc += 4;
    *b.c++ = A_SWI(8); b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0x5D0); b.pc += 4;
    *b.c++ = A_ADD_IMM(6, 6, 0x1C); b.pc += 4;
    *b.c++ = A_STR(0, 6, 0); b.pc += 4;      /* delete result */
    /* Confirm the name no longer resolves. */
    *b.c++ = A_MOV_IMM(0, 0x40); b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0x38); b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 20); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, 0x070000); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, 0x1100); b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 13); b.pc += 4;
    *b.c++ = A_SWI(13); b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0x5D0); b.pc += 4;
    *b.c++ = A_ADD_IMM(6, 6, 0x14); b.pc += 4;
    *b.c++ = A_STR(0, 6, 0); b.pc += 4;      /* gone check */
    /* Refresh the free total after the save/delete round trip. */
    *b.c++ = A_MOV_IMM(0, 0x38); b.pc += 4;
    *b.c++ = A_MOV_LSL(0, 0, 20); b.pc += 4;
    *b.c++ = A_ADD_IMM(0, 0, 0x070000); b.pc += 4;
    *b.c++ = A_ADD_IMM(0, 0, 0x1100); b.pc += 4;
    *b.c++ = A_ADD_IMM(0, 0, 0x0020); b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 5); b.pc += 4;
    *b.c++ = A_SWI(5); b.pc += 4;
    uint32_t ms_skip_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "ms_skip_pc", ms_skip_pc);
    rom_patch_name(&b, "i_ms_skip", "ms_skip_pc");
    rom_patch_name(&b, "i_ms_fill", "ms_fill");
    rom_patch_name(&b, "i_ms_fail", "ms_fail_pc");
    rom_patch_name(&b, "i_ms_open_fail", "ms_fail_pc");
    rom_patch_name(&b, "i_ms_closed", "ms_closed_pc");

    /* Wildcard probe: OS_File 0 on "!*" (save/restore metadata markers). */
    *b.c++ = A_MOV_IMM(5, 0x05); b.pc += 4;
    *b.c++ = A_MOV_LSL(5, 5, 8); b.pc += 4;
    *b.c++ = A_ADD_IMM(5, 5, 0x40); b.pc += 4;
    *b.c++ = A_LDR(0, 5, 0); b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0x1B); b.pc += 4;
    *b.c++ = A_MOV_LSL(6, 6, 8); b.pc += 4;
    *b.c++ = A_ADD_IMM(6, 6, 0xB0); b.pc += 4;
    *b.c++ = A_STR(0, 6, 0); b.pc += 4;
    *b.c++ = A_MOV_IMM(5, 0x05); b.pc += 4;
    *b.c++ = A_MOV_LSL(5, 5, 8); b.pc += 4;
    *b.c++ = A_ADD_IMM(5, 5, 0x50); b.pc += 4;
    *b.c++ = A_LDR(0, 5, 0); b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0x1B); b.pc += 4;
    *b.c++ = A_MOV_LSL(6, 6, 8); b.pc += 4;
    *b.c++ = A_ADD_IMM(6, 6, 0xB4); b.pc += 4;
    *b.c++ = A_STR(0, 6, 0); b.pc += 4;
    *b.c++ = A_MOV_IMM(5, 0x05); b.pc += 4;
    *b.c++ = A_MOV_LSL(5, 5, 8); b.pc += 4;
    *b.c++ = A_ADD_IMM(5, 5, 0x60); b.pc += 4;
    *b.c++ = A_LDR(0, 5, 0); b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0x1B); b.pc += 4;
    *b.c++ = A_MOV_LSL(6, 6, 8); b.pc += 4;
    *b.c++ = A_ADD_IMM(6, 6, 0xB8); b.pc += 4;
    *b.c++ = A_STR(0, 6, 0); b.pc += 4;
    *b.c++ = A_MOV_IMM(5, 0x05); b.pc += 4;
    *b.c++ = A_MOV_LSL(5, 5, 8); b.pc += 4;
    *b.c++ = A_ADD_IMM(5, 5, 0x80); b.pc += 4;
    *b.c++ = A_LDR(0, 5, 0); b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0x1B); b.pc += 4;
    *b.c++ = A_MOV_LSL(6, 6, 8); b.pc += 4;
    *b.c++ = A_ADD_IMM(6, 6, 0xBC); b.pc += 4;
    *b.c++ = A_STR(0, 6, 0); b.pc += 4;
    *b.c++ = A_MOV_IMM(5, 0x05); b.pc += 4;
    *b.c++ = A_MOV_LSL(5, 5, 8); b.pc += 4;
    *b.c++ = A_ADD_IMM(5, 5, 0xC0); b.pc += 4;
    *b.c++ = A_LDR(0, 5, 0); b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0x1B); b.pc += 4;
    *b.c++ = A_MOV_LSL(6, 6, 8); b.pc += 4;
    *b.c++ = A_ADD_IMM(6, 6, 0xC0); b.pc += 4;
    *b.c++ = A_STR(0, 6, 0); b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 0); b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0x38); b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 20); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, 0x070000); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, 0x1100); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, 0x0030); b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 8); b.pc += 4;
    *b.c++ = A_SWI(8); b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0x1B); b.pc += 4;
    *b.c++ = A_MOV_LSL(6, 6, 8); b.pc += 4;
    *b.c++ = A_ADD_IMM(6, 6, 0xA0); b.pc += 4;
    *b.c++ = A_STR(0, 6, 0); b.pc += 4;
    *b.c++ = A_MOV_IMM(5, 0x05); b.pc += 4;
    *b.c++ = A_MOV_LSL(5, 5, 8); b.pc += 4;
    *b.c++ = A_ADD_IMM(5, 5, 0x80); b.pc += 4;
    *b.c++ = A_LDR(0, 5, 0); b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0x1B); b.pc += 4;
    *b.c++ = A_MOV_LSL(6, 6, 8); b.pc += 4;
    *b.c++ = A_ADD_IMM(6, 6, 0xA4); b.pc += 4;
    *b.c++ = A_STR(0, 6, 0); b.pc += 4;
    *b.c++ = A_MOV_IMM(5, 0x05); b.pc += 4;
    *b.c++ = A_MOV_LSL(5, 5, 8); b.pc += 4;
    *b.c++ = A_ADD_IMM(5, 5, 0xC0); b.pc += 4;
    *b.c++ = A_LDR(0, 5, 0); b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0x1B); b.pc += 4;
    *b.c++ = A_MOV_LSL(6, 6, 8); b.pc += 4;
    *b.c++ = A_ADD_IMM(6, 6, 0xA8); b.pc += 4;
    *b.c++ = A_STR(0, 6, 0); b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0x1B); b.pc += 4;
    *b.c++ = A_MOV_LSL(6, 6, 8); b.pc += 4;
    *b.c++ = A_ADD_IMM(6, 6, 0xB0); b.pc += 4;
    *b.c++ = A_LDR(0, 6, 0); b.pc += 4;
    *b.c++ = A_MOV_IMM(5, 0x05); b.pc += 4;
    *b.c++ = A_MOV_LSL(5, 5, 8); b.pc += 4;
    *b.c++ = A_ADD_IMM(5, 5, 0x40); b.pc += 4;
    *b.c++ = A_STR(0, 5, 0); b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0x1B); b.pc += 4;
    *b.c++ = A_MOV_LSL(6, 6, 8); b.pc += 4;
    *b.c++ = A_ADD_IMM(6, 6, 0xB4); b.pc += 4;
    *b.c++ = A_LDR(0, 6, 0); b.pc += 4;
    *b.c++ = A_MOV_IMM(5, 0x05); b.pc += 4;
    *b.c++ = A_MOV_LSL(5, 5, 8); b.pc += 4;
    *b.c++ = A_ADD_IMM(5, 5, 0x50); b.pc += 4;
    *b.c++ = A_STR(0, 5, 0); b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0x1B); b.pc += 4;
    *b.c++ = A_MOV_LSL(6, 6, 8); b.pc += 4;
    *b.c++ = A_ADD_IMM(6, 6, 0xB8); b.pc += 4;
    *b.c++ = A_LDR(0, 6, 0); b.pc += 4;
    *b.c++ = A_MOV_IMM(5, 0x05); b.pc += 4;
    *b.c++ = A_MOV_LSL(5, 5, 8); b.pc += 4;
    *b.c++ = A_ADD_IMM(5, 5, 0x60); b.pc += 4;
    *b.c++ = A_STR(0, 5, 0); b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0x1B); b.pc += 4;
    *b.c++ = A_MOV_LSL(6, 6, 8); b.pc += 4;
    *b.c++ = A_ADD_IMM(6, 6, 0xBC); b.pc += 4;
    *b.c++ = A_LDR(0, 6, 0); b.pc += 4;
    *b.c++ = A_MOV_IMM(5, 0x05); b.pc += 4;
    *b.c++ = A_MOV_LSL(5, 5, 8); b.pc += 4;
    *b.c++ = A_ADD_IMM(5, 5, 0x80); b.pc += 4;
    *b.c++ = A_STR(0, 5, 0); b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0x1B); b.pc += 4;
    *b.c++ = A_MOV_LSL(6, 6, 8); b.pc += 4;
    *b.c++ = A_ADD_IMM(6, 6, 0xC0); b.pc += 4;
    *b.c++ = A_LDR(0, 6, 0); b.pc += 4;
    *b.c++ = A_MOV_IMM(5, 0x05); b.pc += 4;
    *b.c++ = A_MOV_LSL(5, 5, 8); b.pc += 4;
    *b.c++ = A_ADD_IMM(5, 5, 0xC0); b.pc += 4;
    *b.c++ = A_STR(0, 5, 0); b.pc += 4;


    *b.c++ = A_MOV_IMM(0, 0);         b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0x38);      b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 20);     b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, R2_FS_NAME_OFF & 0xFF0000u); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, R2_FS_NAME_OFF & 0xFF00u);   b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, R2_FS_NAME_OFF & 0xFFu);     b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 29);       b.pc += 4;
    *b.c++ = A_SWI(29);               b.pc += 4;   /* reselect ResourceFS */


    /* Error probes: missing file metadata, failed open, unknown command. */
    *b.c++ = A_MOV_IMM(0, 0);         b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0x38);      b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 20);     b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, R2_MISSING_NAME_OFF & 0xFF0000u); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, R2_MISSING_NAME_OFF & 0xFF00u);   b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, R2_MISSING_NAME_OFF & 0xFFu);     b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 8);        b.pc += 4;
    *b.c++ = A_SWI(8);                b.pc += 4;   /* OS_File missing */
    *b.c++ = A_MOV_IMM(4, 0x1A);      b.pc += 4;
    *b.c++ = A_MOV_LSL(4, 4, 8);      b.pc += 4;
    *b.c++ = A_LDR(5, 4, 0);          b.pc += 4;
    *b.c++ = A_STR(5, 4, 0x20);      b.pc += 4;
    *b.c++ = A_LDR(5, 4, 24);         b.pc += 4;
    *b.c++ = A_STR(5, 4, 0x30);     b.pc += 4;

    *b.c++ = A_MOV_IMM(0, 0x40);      b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0x38);      b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 20);     b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, R2_MISSING_NAME_OFF & 0xFF0000u); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, R2_MISSING_NAME_OFF & 0xFF00u);   b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, R2_MISSING_NAME_OFF & 0xFFu);     b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 13);       b.pc += 4;
    *b.c++ = A_SWI(13);               b.pc += 4;   /* OS_Find missing */
    *b.c++ = A_MOV_IMM(4, 0x1A);      b.pc += 4;
    *b.c++ = A_MOV_LSL(4, 4, 8);      b.pc += 4;
    *b.c++ = A_LDR(5, 4, 0);          b.pc += 4;
    *b.c++ = A_STR(5, 4, 0x24);      b.pc += 4;
    *b.c++ = A_LDR(5, 4, 24);         b.pc += 4;
    *b.c++ = A_STR(5, 4, 0x34);     b.pc += 4;

    *b.c++ = A_MOV_IMM(0, 0x38);      b.pc += 4;
    *b.c++ = A_MOV_LSL(0, 0, 20);     b.pc += 4;
    *b.c++ = A_ADD_IMM(0, 0, R2_UNKNOWN_CMD_OFF & 0xFF0000u); b.pc += 4;
    *b.c++ = A_ADD_IMM(0, 0, R2_UNKNOWN_CMD_OFF & 0xFF00u);   b.pc += 4;
    *b.c++ = A_ADD_IMM(0, 0, R2_UNKNOWN_CMD_OFF & 0xFFu);     b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 5);        b.pc += 4;
    *b.c++ = A_SWI(5);                b.pc += 4;   /* OS_CLI unknown */
    *b.c++ = A_MOV_IMM(4, 0x1A);      b.pc += 4;
    *b.c++ = A_MOV_LSL(4, 4, 8);      b.pc += 4;
    *b.c++ = A_LDR(5, 4, 0);          b.pc += 4;
    *b.c++ = A_STR(5, 4, 0x28);      b.pc += 4;
    *b.c++ = A_LDR(5, 4, 24);         b.pc += 4;
    *b.c++ = A_STR(5, 4, 0x38);     b.pc += 4;

    *b.c++ = A_MOV_IMM(12, 99);       b.pc += 4;
    *b.c++ = A_SWI(99);               b.pc += 4;   /* unknown SWI */
    *b.c++ = A_MOV_IMM(4, 0x1A);      b.pc += 4;
    *b.c++ = A_MOV_LSL(4, 4, 8);      b.pc += 4;
    *b.c++ = A_LDR(5, 4, 0);          b.pc += 4;
    *b.c++ = A_STR(5, 4, 0x2C);      b.pc += 4;
    *b.c++ = A_LDR(5, 4, 24);         b.pc += 4;
    *b.c++ = A_STR(5, 4, 0x3C);     b.pc += 4;

    *b.c++ = A_MOV_IMM(4, 0x1A);      b.pc += 4;
    *b.c++ = A_MOV_LSL(4, 4, 8);      b.pc += 4;   /* 0x1A00 */
    *b.c++ = A_ADD_IMM(4, 4, 0x30);   b.pc += 4;   /* test error block */
    *b.c++ = A_MOV_IMM(0, 42);        b.pc += 4;
    *b.c++ = A_STR(0, 4, 0);          b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0x38);      b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 20);     b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, R2_ERR_TEST_OFF & 0xFF0000u); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, R2_ERR_TEST_OFF & 0xFF00u);   b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, R2_ERR_TEST_OFF & 0xFFu);     b.pc += 4;
    *b.c++ = A_STR(1, 4, 4);          b.pc += 4;
    *b.c++ = A_MOV_REG(0, 4);         b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 27);       b.pc += 4;
    *b.c++ = A_SWI(27);               b.pc += 4;   /* OS_GenerateError */

    *b.c++ = A_MOV_IMM(1, 0x4D);      b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 24);     b.pc += 4;
    *b.c++ = A_MOV_IMM(2, 0x4F);      b.pc += 4;
    *b.c++ = A_MOV_LSL(2, 2, 16);     b.pc += 4;
    *b.c++ = A_ORR_REG(1, 1, 2);      b.pc += 4;
    *b.c++ = A_MOV_IMM(2, 0x44);      b.pc += 4;
    *b.c++ = A_MOV_LSL(2, 2, 8);      b.pc += 4;
    *b.c++ = A_ORR_REG(1, 1, 2);      b.pc += 4;
    *b.c++ = A_ORR_IMM(1, 1, 0x34);   b.pc += 4;   /* "MOD4" */
    *b.c++ = A_MOV_IMM(2, 0x64);      b.pc += 4;
    *b.c++ = A_STR(1, 2, 0);          b.pc += 4;

    /* ---- Compaction probe (only with a writable disc) ---- */
    *b.c++ = A_MOV_IMM(7, 0xB00); b.pc += 4;
    *b.c++ = A_ADD_IMM(7, 7, 0x70); b.pc += 4; /* 0xB70 writable flag */
    *b.c++ = A_LDR(0, 7, 0); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0); b.pc += 4;
    rom_emit_branch(&b, "i_cprobe_skip", 0x0A000000u);
    {
        *b.c++ = A_MOV_IMM(6, 0x324); b.pc += 4;   /* re-select ADFS(3) */
        *b.c++ = A_MOV_IMM(7, 3); b.pc += 4;
        *b.c++ = A_STR(7, 6, 0); b.pc += 4;
        /* snapshot */
        *b.c++ = A_MOV_IMM(5, 0x1F); b.pc += 4;
        *b.c++ = A_MOV_LSL(5, 5, 8); b.pc += 4;
        *b.c++ = A_ADD_IMM(5, 5, 0xC0); b.pc += 4;   /* 0x1FC0 */
        *b.c++ = A_MOV_IMM(0, 5); b.pc += 4;
        *b.c++ = A_MOV_IMM(12, 29); b.pc += 4;
        *b.c++ = A_SWI(29); b.pc += 4;
        *b.c++ = A_STR(0, 5, 0); b.pc += 4;
        *b.c++ = A_STR(1, 5, 4); b.pc += 4;
        /* own fragmentation: CMPA/CMPB/CMPC 1 sector, delete CMPB */
        *b.c++ = A_MOV_IMM(1, 0x3F); b.pc += 4;
        *b.c++ = A_MOV_LSL(1, 1, 8); b.pc += 4;
        *b.c++ = A_MOV_IMM(2, 'A'); b.pc += 4;
        *b.c++ = A_MOV_IMM(3, 256); b.pc += 4;
        uint32_t cprobe_fill = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "cprobe_fill", cprobe_fill);
        *b.c++ = A_STRB(2, 1, 0); b.pc += 4;
        *b.c++ = A_ADD_IMM(1, 1, 1); b.pc += 4;
        *b.c++ = A_SUBS_IMM(3, 3, 1); b.pc += 4;
        rom_emit_branch(&b, "i_cprobe_fill", 0x1A000000u);
        /* CMPA */
        *b.c++ = A_MOV_IMM(0, 1); b.pc += 4;
        *b.c++ = A_MOV_IMM(1, 0x38); b.pc += 4;
        *b.c++ = A_MOV_LSL(1, 1, 20); b.pc += 4;
        *b.c++ = A_ADD_IMM(1, 1, R2_CMPA_OFF & 0xFF0000u); b.pc += 4;
        *b.c++ = A_ADD_IMM(1, 1, R2_CMPA_OFF & 0xFF00u); b.pc += 4;
        *b.c++ = A_ADD_IMM(1, 1, R2_CMPA_OFF & 0xFFu); b.pc += 4;
        *b.c++ = A_MOV_IMM(2, 0); b.pc += 4;
        *b.c++ = A_MOV_IMM(3, 0); b.pc += 4;
        *b.c++ = A_MOV_IMM(4, 0x3F); b.pc += 4;
        *b.c++ = A_MOV_LSL(4, 4, 8); b.pc += 4;
        *b.c++ = A_ADD_IMM(5, 4, 256); b.pc += 4;
        *b.c++ = A_MOV_IMM(12, 8); b.pc += 4;
        *b.c++ = A_SWI(8); b.pc += 4;
        /* CMPB */
        *b.c++ = A_MOV_IMM(0, 1); b.pc += 4;
        *b.c++ = A_MOV_IMM(1, 0x38); b.pc += 4;
        *b.c++ = A_MOV_LSL(1, 1, 20); b.pc += 4;
        *b.c++ = A_ADD_IMM(1, 1, R2_CMPB_OFF & 0xFF0000u); b.pc += 4;
        *b.c++ = A_ADD_IMM(1, 1, R2_CMPB_OFF & 0xFF00u); b.pc += 4;
        *b.c++ = A_ADD_IMM(1, 1, R2_CMPB_OFF & 0xFFu); b.pc += 4;
        *b.c++ = A_MOV_IMM(2, 0); b.pc += 4;
        *b.c++ = A_MOV_IMM(3, 0); b.pc += 4;
        *b.c++ = A_MOV_IMM(4, 0x3F); b.pc += 4;
        *b.c++ = A_MOV_LSL(4, 4, 8); b.pc += 4;
        *b.c++ = A_ADD_IMM(5, 4, 256); b.pc += 4;
        *b.c++ = A_MOV_IMM(12, 8); b.pc += 4;
        *b.c++ = A_SWI(8); b.pc += 4;
        /* CMPC */
        *b.c++ = A_MOV_IMM(0, 1); b.pc += 4;
        *b.c++ = A_MOV_IMM(1, 0x38); b.pc += 4;
        *b.c++ = A_MOV_LSL(1, 1, 20); b.pc += 4;
        *b.c++ = A_ADD_IMM(1, 1, R2_CMPC_OFF & 0xFF0000u); b.pc += 4;
        *b.c++ = A_ADD_IMM(1, 1, R2_CMPC_OFF & 0xFF00u); b.pc += 4;
        *b.c++ = A_ADD_IMM(1, 1, R2_CMPC_OFF & 0xFFu); b.pc += 4;
        *b.c++ = A_MOV_IMM(2, 0); b.pc += 4;
        *b.c++ = A_MOV_IMM(3, 0); b.pc += 4;
        *b.c++ = A_MOV_IMM(4, 0x3F); b.pc += 4;
        *b.c++ = A_MOV_LSL(4, 4, 8); b.pc += 4;
        *b.c++ = A_ADD_IMM(5, 4, 256); b.pc += 4;
        *b.c++ = A_MOV_IMM(12, 8); b.pc += 4;
        *b.c++ = A_SWI(8); b.pc += 4;
        /* delete CMPB (OS_File 6) -> 1-sector gap */
        *b.c++ = A_MOV_IMM(0, 6); b.pc += 4;
        *b.c++ = A_MOV_IMM(1, 0x38); b.pc += 4;
        *b.c++ = A_MOV_LSL(1, 1, 20); b.pc += 4;
        *b.c++ = A_ADD_IMM(1, 1, R2_CMPB_OFF & 0xFF0000u); b.pc += 4;
        *b.c++ = A_ADD_IMM(1, 1, R2_CMPB_OFF & 0xFF00u); b.pc += 4;
        *b.c++ = A_ADD_IMM(1, 1, R2_CMPB_OFF & 0xFFu); b.pc += 4;
        *b.c++ = A_MOV_IMM(12, 8); b.pc += 4;
        *b.c++ = A_SWI(8); b.pc += 4;
        /* largest-fragment distinction: save 173 sectors (total free >=
         * 173 but largest fragment < 173) -> OS_File 1 returns 98. */
        *b.c++ = A_MOV_IMM(0, 1); b.pc += 4;
        *b.c++ = A_MOV_IMM(1, 0x38); b.pc += 4;
        *b.c++ = A_MOV_LSL(1, 1, 20); b.pc += 4;
        *b.c++ = A_ADD_IMM(1, 1, R2_CMPA_OFF & 0xFF0000u); b.pc += 4;
        *b.c++ = A_ADD_IMM(1, 1, R2_CMPA_OFF & 0xFF00u); b.pc += 4;
        *b.c++ = A_ADD_IMM(1, 1, R2_CMPA_OFF & 0xFFu); b.pc += 4;
        *b.c++ = A_MOV_IMM(2, 0); b.pc += 4;
        *b.c++ = A_MOV_IMM(3, 0); b.pc += 4;
        *b.c++ = A_MOV_IMM(4, 0x3F); b.pc += 4;
        *b.c++ = A_MOV_LSL(4, 4, 8); b.pc += 4;
        *b.c++ = A_MOV_IMM(5, 0xAD); b.pc += 4;
        *b.c++ = A_MOV_LSL(5, 5, 8); b.pc += 4;   /* 44288 = 173*256 */
        *b.c++ = A_ADD_REG(5, 4, 5); b.pc += 4;
        *b.c++ = A_MOV_IMM(12, 8); b.pc += 4;
        *b.c++ = A_SWI(8); b.pc += 4;
        *b.c++ = A_MOV_IMM(6, 0x1F); b.pc += 4;
        *b.c++ = A_MOV_LSL(6, 6, 8); b.pc += 4;
        *b.c++ = A_ADD_IMM(6, 6, 0xDC); b.pc += 4;   /* 0x1FDC detection result */
        *b.c++ = A_STR(0, 6, 0); b.pc += 4;
        /* snapshot fragmented */
        *b.c++ = A_MOV_IMM(5, 0x1F); b.pc += 4;
        *b.c++ = A_MOV_LSL(5, 5, 8); b.pc += 4;
        *b.c++ = A_ADD_IMM(5, 5, 0xC0); b.pc += 4;
        *b.c++ = A_MOV_IMM(0, 5); b.pc += 4;
        *b.c++ = A_MOV_IMM(12, 29); b.pc += 4;
        *b.c++ = A_SWI(29); b.pc += 4;
        *b.c++ = A_STR(0, 5, 8); b.pc += 4;
        *b.c++ = A_STR(1, 5, 12); b.pc += 4;
        /* *Compact via OS_CLI (verifies the CLI handler is reachable). */
        *b.c++ = A_MOV_IMM(0, 0x38); b.pc += 4;
        *b.c++ = A_MOV_LSL(0, 0, 20); b.pc += 4;
        *b.c++ = A_ADD_IMM(0, 0, 0x070000); b.pc += 4;
        *b.c++ = A_ADD_IMM(0, 0, 0x1300); b.pc += 4;
        *b.c++ = A_ADD_IMM(0, 0, 0x0058); b.pc += 4;   /* "COMPACT" */
        *b.c++ = A_MOV_IMM(12, 5); b.pc += 4;
        *b.c++ = A_SWI(5); b.pc += 4;
        *b.c++ = A_MOV_IMM(6, 0x1F); b.pc += 4;
        *b.c++ = A_MOV_LSL(6, 6, 8); b.pc += 4;
        *b.c++ = A_ADD_IMM(6, 6, 0xD0); b.pc += 4;   /* 0x1FD0 */
        *b.c++ = A_STR(0, 6, 0); b.pc += 4;
        /* FSC5 after */
        *b.c++ = A_MOV_IMM(0, 5); b.pc += 4;
        *b.c++ = A_MOV_IMM(12, 29); b.pc += 4;
        *b.c++ = A_SWI(29); b.pc += 4;
        *b.c++ = A_MOV_IMM(6, 0x1F); b.pc += 4;
        *b.c++ = A_MOV_LSL(6, 6, 8); b.pc += 4;
        *b.c++ = A_ADD_IMM(6, 6, 0xD4); b.pc += 4;   /* 0x1FD4 */
        *b.c++ = A_STR(0, 6, 0); b.pc += 4;
        *b.c++ = A_STR(1, 6, 4); b.pc += 4;
        rom_patch_name(&b, "i_cprobe_fill", "cprobe_fill");
    }
    uint32_t cprobe_skip_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "cprobe_skip_pc", cprobe_skip_pc);
    rom_patch_name(&b, "i_cprobe_skip", "cprobe_skip_pc");
    *b.c++ = A_SPIN;                  b.pc += 4;

    module_init_pc[0] = emit_module_init(&b.c, &b.pc, R2_MODULE_MSG_OFF);
    module_init_pc[1] = emit_module_init(&b.c, &b.pc, R2_MODULE2_MSG_OFF);
    module_init_pc[2] = emit_module_init(&b.c, &b.pc, R2_MODULE3_MSG_OFF);
    module_init_pc[3] = emit_module_init(&b.c, &b.pc, R2_MODULE4_MSG_OFF);

    /* R200-A04: module service handlers.  PRM convention: R1 = service
     * number, R12 = private word, R13 = full-descending stack; returning
     * R1 = 0 claims the service and stops the chain. */
    uint32_t module_service_handler_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4;
    *b.c++ = A_MOV_IMM(11, 0xBF);     b.pc += 4;
    *b.c++ = A_MOV_LSL(11, 11, 4);    b.pc += 4;   /* 0xBF0 */
    *b.c++ = A_LDR(10, 11, 8);        b.pc += 4;   /* count @0xBF8 */
    *b.c++ = A_ADD_IMM(10, 10, 1);    b.pc += 4;
    *b.c++ = A_STR(10, 11, 8);        b.pc += 4;
    *b.c++ = A_STR(1, 11, 12);        b.pc += 4;   /* last service @0xBFC (pre-claim) */
    *b.c++ = A_CMP_IMM(1, 0x46);      b.pc += 4;   /* claim Service_ModeChange */
    rom_emit_branch(&b, "i_m0_noclaim", 0x1A000000u);
    *b.c++ = A_MOV_IMM(11, 1);        b.pc += 4;
    *b.c++ = A_MOV_LSL(11, 11, 16);   b.pc += 4;   /* 0x10000 */
    *b.c++ = A_ADD_IMM(11, 11, 0x100);b.pc += 4;   /* 0x10100 */
    *b.c++ = A_LDR(10, 11, 4);        b.pc += 4;   /* claim count @0x10104 */
    *b.c++ = A_ADD_IMM(10, 10, 1);    b.pc += 4;
    *b.c++ = A_STR(10, 11, 4);        b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0);         b.pc += 4;   /* claim: R1 = 0 */
    uint32_t m0_ret = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "m0_ret", m0_ret);
    *b.c++ = A_MOV_REG(15, 14);       b.pc += 4;
    uint32_t m0_noclaim_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "m0_noclaim_pc", m0_noclaim_pc);
    /* Non-claimed &27: modify R2/R3 to prove later modules see them. */
    *b.c++ = A_CMP_IMM(1, 0x27);      b.pc += 4;
    rom_emit_branch(&b, "i_m0_not27", 0x1A000000u);
    *b.c++ = A_ADD_IMM(2, 2, 1);      b.pc += 4;
    *b.c++ = A_MOV_IMM(3, 0xAA);      b.pc += 4;
    rom_emit_branch(&b, "i_m0_not27_done", 0xEA000000u);
    rom_patch_name(&b, "i_m0_noclaim", "m0_noclaim_pc");
    rom_patch_name(&b, "i_m0_not27", "m0_ret");
    rom_patch_name(&b, "i_m0_not27_done", "m0_ret");

    /* A second module service handler: proves chain order (only reached
     * when nothing earlier claimed the service). */
    uint32_t module1_service_handler_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4;
    *b.c++ = A_MOV_IMM(11, 1);        b.pc += 4;
    *b.c++ = A_MOV_LSL(11, 11, 16);   b.pc += 4;   /* 0x10000 */
    *b.c++ = A_ADD_IMM(11, 11, 0x100);b.pc += 4;   /* 0x10100 */
    *b.c++ = A_LDR(10, 11, 0);        b.pc += 4;   /* call count @0x10100 */
    *b.c++ = A_ADD_IMM(10, 10, 1);    b.pc += 4;
    *b.c++ = A_STR(10, 11, 0);        b.pc += 4;
    *b.c++ = A_STR(2, 11, 0x28);      b.pc += 4;   /* R2 received @0x10128 */
    *b.c++ = A_STR(3, 11, 0x2C);      b.pc += 4;   /* R3 received @0x1012C */
    *b.c++ = A_MOV_REG(15, 14);       b.pc += 4;

    /* R200-A03: real finalisation handlers (+8), recording calls and the
     * order in which the reverse-order finalisation pass reaches them. */
    uint32_t module_finalise0_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4;
    *b.c++ = A_MOV_IMM(6, 1);         b.pc += 4;
    *b.c++ = A_MOV_LSL(6, 6, 16);     b.pc += 4;   /* 0x10000 */
    *b.c++ = A_ADD_IMM(6, 6, 0x100);  b.pc += 4;   /* 0x10100 */
    *b.c++ = A_LDR(0, 6, 8);          b.pc += 4;   /* count @0x10108 */
    *b.c++ = A_ADD_IMM(0, 0, 1);      b.pc += 4;
    *b.c++ = A_STR(0, 6, 8);          b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 0x10);      b.pc += 4;   /* module 0 id */
    *b.c++ = A_STR(0, 6, 16);         b.pc += 4;   /* last finaliser @0x10110 */
    *b.c++ = A_MOV_REG(15, 14);       b.pc += 4;

    uint32_t module_finalise1_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4;
    *b.c++ = A_MOV_IMM(6, 1);         b.pc += 4;
    *b.c++ = A_MOV_LSL(6, 6, 16);     b.pc += 4;
    *b.c++ = A_ADD_IMM(6, 6, 0x100);  b.pc += 4;   /* 0x10100 */
    *b.c++ = A_LDR(0, 6, 12);         b.pc += 4;   /* count @0x1010C */
    *b.c++ = A_ADD_IMM(0, 0, 1);      b.pc += 4;
    *b.c++ = A_STR(0, 6, 12);         b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 0x11);      b.pc += 4;   /* module 1 id */
    *b.c++ = A_STR(0, 6, 16);         b.pc += 4;   /* last finaliser @0x10110 */
    *b.c++ = A_MOV_REG(15, 14);       b.pc += 4;

    servicecall_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4;
    /* Keep r0-r9 live across the chain so a handler's register changes are
     * seen by later modules.  Only the caller's r10-r12/lr are saved, and
     * the dispatcher's own state lives in r10/r11 plus a stack frame. */
    *b.c++ = A_STMDB(13, 0x5C00u);    b.pc += 4;   /* caller r10,r11,r12,lr */
    *b.c++ = A_MOV_REG(10, 1);        b.pc += 4;   /* service number */
    *b.c++ = A_MOV_IMM(11, 0x56);     b.pc += 4;
    *b.c++ = A_MOV_LSL(11, 11, 4);    b.pc += 4;
    *b.c++ = A_ADD_IMM(11, 11, 4);    b.pc += 4;   /* 0x564 */
    *b.c++ = A_LDR(11, 11, 0);        b.pc += 4;   /* module-list head */
    uint32_t svc_loop = b.pc;
    *b.c++ = A_CMP_IMM(11, 0);        b.pc += 4;
    rom_emit_branch(&b, "i_svc_done", 0x0A000000u);
    *b.c++ = A_LDR(12, 11, 12);       b.pc += 4;   /* +0C service entry */
    *b.c++ = A_CMP_IMM(12, 0);        b.pc += 4;
    rom_emit_branch(&b, "i_svc_next", 0x0A000000u);
    *b.c++ = A_MOV_REG(1, 10);        b.pc += 4;   /* R1 = service number */
    *b.c++ = A_STMDB(13, 0x1C00u);    b.pc += 4;   /* save r10,r11,r12 (handler) */
    *b.c++ = A_MOV_REG(12, 11);       b.pc += 4;   /* R12 = private word */
    *b.c++ = A_MOV_REG(14, 15);       b.pc += 4;   /* lr = return address */
    *b.c++ = A_LDR(15, 13, 8);        b.pc += 4;   /* jump to stacked handler */
    *b.c++ = A_CMP_IMM(1, 0);         b.pc += 4;
    rom_emit_branch(&b, "i_svc_claimed", 0x0A000000u);
    *b.c++ = A_LDR(10, 13, 0);        b.pc += 4;   /* restore service number */
    *b.c++ = A_LDR(11, 13, 4);        b.pc += 4;   /* restore module pointer */
    *b.c++ = A_ADD_IMM(13, 13, 12);   b.pc += 4;   /* pop state */
    uint32_t svc_next = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "svc_next", svc_next);
    *b.c++ = A_LDR(11, 11, 0);        b.pc += 4;   /* next module */
    *b.c++ = A_B(b.pc, svc_loop);       b.pc += 4;
    uint32_t svc_claimed = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "svc_claimed", svc_claimed);
    *b.c++ = A_ADD_IMM(13, 13, 12);   b.pc += 4;   /* pop state */
    uint32_t svc_done = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "svc_done", svc_done);
    *b.c++ = A_LDMIA(13, 0x5C00u);    b.pc += 4;
    *b.c++ = A_MOV_REG(15, 14);       b.pc += 4;
    /* Shared BL trampoline used by the finalisation pass: r8 = target. */
    uint32_t svc_trampoline_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "svc_trampoline_pc", svc_trampoline_pc);
    *b.c++ = A_MOV_REG(15, 8);        b.pc += 4;
    /* SWI &30 entry: the SWI dispatcher jumps (MOV pc,r9) to a handler and
     * expects it to finish at done_pc, which restores r4-r10/lr and returns
     * from the exception.  Call the direct dispatcher, then exit via done_pc. */
    uint32_t servicecall_swi_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4;
    *b.c++ = A_BL(b.pc, servicecall_pc); b.pc += 4;
    rom_emit_branch(&b, "i_svc_swi_done", 0xEA000000u);
    rom_patch_name(&b, "i_svc_done", "svc_done");
    rom_patch_name(&b, "i_svc_next", "svc_next");
    rom_patch_name(&b, "i_svc_claimed", "svc_claimed");
    rom_patch_name(&b, "i_fin_call", "svc_trampoline_pc");


    /* RESOURCEFS module command: *RESOURCES */
    uint32_t command_handler_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4;
    *b.c++ = A_STMDB(13, 0x4000u);    b.pc += 4;
    *b.c++ = A_MOV_IMM(4, 0x38);      b.pc += 4;
    *b.c++ = A_MOV_LSL(4, 4, 20);     b.pc += 4;
    *b.c++ = A_ADD_IMM(4, 4, R2_MODULE4_CMD_MSG_OFF & 0xFF0000u); b.pc += 4;
    *b.c++ = A_ADD_IMM(4, 4, R2_MODULE4_CMD_MSG_OFF & 0xFF00u);   b.pc += 4;
    *b.c++ = A_ADD_IMM(4, 4, R2_MODULE4_CMD_MSG_OFF & 0xFFu);     b.pc += 4;
    *b.c++ = A_MOV_REG(0, 4);         b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 1);        b.pc += 4;
    *b.c++ = A_SWI(1);                b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 3);        b.pc += 4;
    *b.c++ = A_SWI(3);                b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 1);         b.pc += 4;
    *b.c++ = A_MOV_IMM(2, 0x88);      b.pc += 4;
    *b.c++ = A_STR(1, 2, 0);          b.pc += 4;
    *b.c++ = A_LDMIA(13, 0x4000u);    b.pc += 4;
    *b.c++ = A_MOV_REG(15, 14);       b.pc += 4;

    /* RESOURCEFS module command: *MOUNTS lists the mounted FS names. */
    uint32_t mounts_handler_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4;
    *b.c++ = A_STMDB(13, 0x4030u);    b.pc += 4;   /* r4, r5, lr */
    *b.c++ = A_MOV_IMM(4, 0x338);     b.pc += 4;
    *b.c++ = A_LDR(4, 4, 0);          b.pc += 4;   /* RAM mount table */
    *b.c++ = A_MOV_IMM(5, 0x33C);     b.pc += 4;
    *b.c++ = A_LDR(5, 5, 0);          b.pc += 4;   /* count */
    *b.c++ = A_MOV_REG(6, 5);         b.pc += 4;   /* remember count */
    uint32_t mounts_loop = b.pc;
    *b.c++ = A_CMP_IMM(5, 0);         b.pc += 4;
    rom_emit_branch(&b, "i_mounts_done", 0x0A000000u);
    *b.c++ = A_LDR(0, 4, 4);          b.pc += 4;   /* FS name */
    *b.c++ = A_MOV_IMM(12, 1);        b.pc += 4;
    *b.c++ = A_SWI(1);                b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 3);        b.pc += 4;
    *b.c++ = A_SWI(3);                b.pc += 4;
    *b.c++ = A_ADD_IMM(4, 4, 16);     b.pc += 4;
    *b.c++ = A_SUB_IMM(5, 5, 1);      b.pc += 4;
    *b.c++ = A_B(b.pc, mounts_loop);    b.pc += 4;
    uint32_t mounts_done_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "mounts_done_pc", mounts_done_pc);
    *b.c++ = A_MOV_IMM(1, 1);         b.pc += 4;
    *b.c++ = A_MOV_IMM(2, 0x364);     b.pc += 4;
    *b.c++ = A_STR(1, 2, 0);          b.pc += 4;
    *b.c++ = A_MOV_IMM(2, 0x3B0);     b.pc += 4;
    *b.c++ = A_STR(6, 2, 0);          b.pc += 4;   /* mounted-FS count */
    *b.c++ = A_LDMIA(13, 0x4030u);    b.pc += 4;
    *b.c++ = A_MOV_REG(15, 14);       b.pc += 4;
    rom_patch_name(&b, "i_mounts_done", "mounts_done_pc");

    /* RESOURCEFS module command: *CAT (list resource names) */
    uint32_t cat_handler_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4;
    *b.c++ = A_STMDB(13, 0x4000u);    b.pc += 4;
    *b.c++ = A_MOV_IMM(4, 0x38);      b.pc += 4;
    *b.c++ = A_MOV_LSL(4, 4, 20);     b.pc += 4;
    *b.c++ = A_ADD_IMM(4, 4, R2_RESOURCE_TABLE_OFF & 0xFF0000u); b.pc += 4;
    *b.c++ = A_ADD_IMM(4, 4, R2_RESOURCE_TABLE_OFF & 0xFF00u);   b.pc += 4;
    *b.c++ = A_ADD_IMM(4, 4, R2_RESOURCE_TABLE_OFF & 0xFFu);     b.pc += 4;
    *b.c++ = A_MOV_IMM(5, 0);         b.pc += 4;   /* count */
    uint32_t cat_loop = b.pc;
    *b.c++ = A_LDR(0, 4, 0);          b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0);         b.pc += 4;
    rom_emit_branch(&b, "i_cat_done", 0x0A000000u);
    *b.c++ = A_MOV_IMM(12, 1);        b.pc += 4;
    *b.c++ = A_SWI(1);                b.pc += 4;   /* OS_WriteS */
    *b.c++ = A_MOV_IMM(12, 3);        b.pc += 4;
    *b.c++ = A_SWI(3);                b.pc += 4;   /* OS_NewLine */
    *b.c++ = A_ADD_IMM(5, 5, 1);      b.pc += 4;
    *b.c++ = A_ADD_IMM(4, 4, 12);     b.pc += 4;
    *b.c++ = A_B(b.pc, cat_loop);       b.pc += 4;
    uint32_t cat_done_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "cat_done_pc", cat_done_pc);
    *b.c++ = A_MOV_IMM(2, 0x368);     b.pc += 4;
    *b.c++ = A_STR(5, 2, 0);          b.pc += 4;   /* listed count */
    *b.c++ = A_LDMIA(13, 0x4000u);    b.pc += 4;
    *b.c++ = A_MOV_REG(15, 14);       b.pc += 4;
    rom_patch_name(&b, "i_cat_done", "cat_done_pc");

    /* RESOURCEFS module command: *HELP (list command names) */
    uint32_t help_handler_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4;
    *b.c++ = A_STMDB(13, 0x4030u);    b.pc += 4;
    *b.c++ = A_MOV_IMM(4, 0x38);      b.pc += 4;
    *b.c++ = A_MOV_LSL(4, 4, 20);     b.pc += 4;
    *b.c++ = A_ADD_IMM(4, 4, R2_MODULE4_CMD_TABLE_OFF & 0xFF0000u); b.pc += 4;
    *b.c++ = A_ADD_IMM(4, 4, R2_MODULE4_CMD_TABLE_OFF & 0xFF00u);   b.pc += 4;
    *b.c++ = A_ADD_IMM(4, 4, R2_MODULE4_CMD_TABLE_OFF & 0xFFu);     b.pc += 4;
    *b.c++ = A_MOV_IMM(5, 0);         b.pc += 4;
    uint32_t help_loop = b.pc;
    *b.c++ = A_LDR(0, 4, 0);          b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0);         b.pc += 4;
    rom_emit_branch(&b, "i_help_done", 0x0A000000u);
    *b.c++ = A_MOV_IMM(12, 1);        b.pc += 4;
    *b.c++ = A_SWI(1);                b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 3);        b.pc += 4;
    *b.c++ = A_SWI(3);                b.pc += 4;
    *b.c++ = A_ADD_IMM(5, 5, 1);      b.pc += 4;
    *b.c++ = A_ADD_IMM(4, 4, 12);     b.pc += 4;
    *b.c++ = A_B(b.pc, help_loop);      b.pc += 4;
    uint32_t help_done_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "help_done_pc", help_done_pc);
    *b.c++ = A_MOV_IMM(2, 0x3A8);     b.pc += 4;
    *b.c++ = A_STR(5, 2, 0);          b.pc += 4;
    *b.c++ = A_LDMIA(13, 0x4030u);    b.pc += 4;
    *b.c++ = A_MOV_REG(15, 14);       b.pc += 4;
    rom_patch_name(&b, "i_help_done", "help_done_pc");

    /* SWI vector handler: decode the SWI instruction, record it, dispatch
     * OS_WriteC (0), OS_WriteS/Write0 (1/2) and OS_NewLine (3). */
    uint32_t canon_pc;
    uint32_t adfs_read_pc;
    uint32_t adfs_write_pc;
    uint32_t adfs_free_pc;
    uint32_t adfs_write_dir_pc;   /* forward */
    uint32_t raise_err_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4;
    *b.c++ = A_MOV_IMM(2, 0x1A);       b.pc += 4;
    *b.c++ = A_MOV_LSL(2, 2, 8);       b.pc += 4;   /* 0x1A00 error block */
    *b.c++ = A_STR(0, 2, 0);           b.pc += 4;   /* errno */
    *b.c++ = A_STR(1, 2, 4);           b.pc += 4;   /* message */
    *b.c++ = A_LDR(3, 2, 8);           b.pc += 4;
    *b.c++ = A_ADD_IMM(3, 3, 1);       b.pc += 4;
    *b.c++ = A_STR(3, 2, 8);           b.pc += 4;   /* raise count */
    *b.c++ = A_MOV_IMM(3, 0x58);       b.pc += 4;
    *b.c++ = A_LDR(3, 3, 0);           b.pc += 4;
    *b.c++ = A_STR(3, 2, 24);          b.pc += 4;   /* raising SWI (diagnostic) */
    *b.c++ = A_MOV_REG(0, 2);          b.pc += 4;   /* return error pointer */
    *b.c++ = A_MOV_REG(15, 14);        b.pc += 4;
    uint32_t swi_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4;
    *b.c++ = A_STMDB(13, 0x47F0u);    b.pc += 4;   /* save r4-r10, lr */
    *b.c++ = A_MOV_IMM(4, 0x58);      b.pc += 4;
    *b.c++ = A_STR(12, 4, 0);         b.pc += 4;   /* last SWI */
    *b.c++ = A_MOV_IMM(4, 0x54);      b.pc += 4;
    *b.c++ = A_LDR(5, 4, 0);          b.pc += 4;
    *b.c++ = A_ADD_IMM(5, 5, 1);      b.pc += 4;
    *b.c++ = A_STR(5, 4, 0);          b.pc += 4;   /* SWI count (r4/r5 are saved) */
    *b.c++ = A_MOV_IMM(6, 0);          b.pc += 4;   /* table index */
    /* OS_WriteI+n: SWI &100+n writes the low byte through OS_WriteC. */
    *b.c++ = A_CMP_IMM(12, 0x100);     b.pc += 4;
    rom_emit_branch(&b, "i_swi_notwi", 0xBA000000u);
    *b.c++ = A_CMP_IMM(12, 0x200);     b.pc += 4;
    rom_emit_branch(&b, "i_swi_notwi2", 0xAA000000u);
    *b.c++ = A_AND_IMM(0, 12, 0xFF);   b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 0);         b.pc += 4;
    *b.c++ = A_SWI(0);                 b.pc += 4;
    rom_emit_branch(&b, "i_swi_wid", 0xEA000000u);
    uint32_t swi_wi_ok_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "swi_wi_ok_pc", swi_wi_ok_pc);
    *b.c++ = A_CMP_IMM(12, 4);         b.pc += 4;
    rom_emit_branch(&b, "i_swi_readc", 0x0A000000u);
    *b.c++ = A_CMP_IMM(12, 44);        b.pc += 4;
    rom_emit_branch(&b, "i_swi_readesc", 0x0A000000u);
    *b.c++ = A_MOV_IMM(7, 0x38);       b.pc += 4;
    *b.c++ = A_MOV_LSL(7, 7, 20);      b.pc += 4;
    *b.c++ = A_ADD_IMM(7, 7, R2_SWI_TABLE_OFF & 0xFF0000u); b.pc += 4;
    *b.c++ = A_ADD_IMM(7, 7, R2_SWI_TABLE_OFF & 0xFF00u);   b.pc += 4;
    *b.c++ = A_ADD_IMM(7, 7, R2_SWI_TABLE_OFF & 0xFFu);     b.pc += 4;
    uint32_t swi_loop = b.pc;
    *b.c++ = A_CMP_IMM(6, 25);         b.pc += 4;
    rom_emit_branch(&b, "i_swi_none", 0xAA000000u);
    *b.c++ = A_MOV_LSL(8, 6, 1);       b.pc += 4;
    *b.c++ = A_ADD_REG(8, 8, 6);       b.pc += 4;
    *b.c++ = A_MOV_LSL(8, 8, 2);       b.pc += 4;   /* index * 12 */
    *b.c++ = A_ADD_REG(8, 8, 7);       b.pc += 4;
    *b.c++ = A_LDR(9, 8, 0);           b.pc += 4;   /* SWI number */
    *b.c++ = A_CMP_R(9, 12);           b.pc += 4;
    rom_emit_branch(&b, "i_swi_found", 0x0A000000u);
    *b.c++ = A_ADD_IMM(6, 6, 1);       b.pc += 4;
    *b.c++ = A_B(b.pc, swi_loop);        b.pc += 4;
    uint32_t swi_found_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "swi_found_pc", swi_found_pc);
    *b.c++ = A_MOV_IMM(4, 0x384);      b.pc += 4;
    *b.c++ = A_LDR(5, 4, 0);           b.pc += 4;
    *b.c++ = A_ADD_IMM(5, 5, 1);       b.pc += 4;
    *b.c++ = A_STR(5, 4, 0);           b.pc += 4;   /* matched dispatches */
    *b.c++ = A_LDR(10, 8, 4);          b.pc += 4;   /* FS reason or 0xFF */
    *b.c++ = A_CMP_IMM(10, 0xFF);      b.pc += 4;
    rom_emit_branch(&b, "i_swi_direct", 0x0A000000u);
    rom_emit_branch(&b, "i_swi_fs", 0xEA000000u);
    uint32_t swi_direct_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "swi_direct_pc", swi_direct_pc);
    *b.c++ = A_LDR(9, 8, 8);           b.pc += 4;
    *b.c++ = A_MOV_REG(15, 9);         b.pc += 4;   /* jump to handler */
    uint32_t swi_unknown_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "swi_unknown_pc", swi_unknown_pc);
    *b.c++ = A_MOV_IMM(0, 3);          b.pc += 4;   /* unknown SWI */
    *b.c++ = A_MOV_IMM(1, 0x38);       b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 20);      b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, R2_ERR_SWI_OFF & 0xFF0000u); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, R2_ERR_SWI_OFF & 0xFF00u);   b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, R2_ERR_SWI_OFF & 0xFFu);     b.pc += 4;
    *b.c++ = A_BL(b.pc, raise_err_pc);   b.pc += 4;
    rom_emit_branch(&b, "i_swi_unknown_done", 0xEA000000u);
    rom_patch_name(&b, "i_swi_none", "swi_unknown_pc");
    rom_patch_name(&b, "i_swi_found", "swi_found_pc");
    rom_patch_name(&b, "i_swi_direct", "swi_direct_pc");

    /* OS_WriteC: draw the caller's r0. */
    uint32_t writec_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4;
    /* VDU parser: 17 (fg), 20 (reset fg), 30 (home), 31 (x,y). */
    *b.c++ = A_MOV_IMM(3, 0x7D0);      b.pc += 4;
    *b.c++ = A_LDR(1, 3, 0);           b.pc += 4;   /* pending */
    *b.c++ = A_CMP_IMM(1, 0);          b.pc += 4;
    rom_emit_branch(&b, "i_wc_normal", 0x0A000000u);
    *b.c++ = A_LDR(2, 3, 8);           b.pc += 4;   /* parameter count */
    *b.c++ = A_SUB_REG(2, 2, 1);       b.pc += 4;   /* index */
    *b.c++ = A_MOV_LSL(2, 2, 2);       b.pc += 4;
    *b.c++ = A_ADD_IMM(2, 2, 0x7D0u);  b.pc += 4;
    *b.c++ = A_ADD_IMM(2, 2, 0x0C);    b.pc += 4;
    *b.c++ = A_STR(0, 2, 0);           b.pc += 4;
    *b.c++ = A_SUB_IMM(1, 1, 1);       b.pc += 4;
    *b.c++ = A_STR(1, 3, 0);           b.pc += 4;
    *b.c++ = A_CMP_IMM(1, 0);          b.pc += 4;
    rom_emit_branch(&b, "i_wc_ret1", 0x1A000000u);
    *b.c++ = A_LDR(1, 3, 4);           b.pc += 4;   /* code */
    *b.c++ = A_CMP_IMM(1, 17);         b.pc += 4;
    rom_emit_branch(&b, "i_wc_ap17", 0x0A000000u);
    *b.c++ = A_CMP_IMM(1, 31);         b.pc += 4;
    rom_emit_branch(&b, "i_wc_ap31", 0x0A000000u);
    *b.c++ = A_CMP_IMM(1, 28);         b.pc += 4;
    rom_emit_branch(&b, "i_wc_ap28", 0x0A000000u);
    *b.c++ = A_CMP_IMM(1, 24);         b.pc += 4;
    rom_emit_branch(&b, "i_wc_ap24", 0x0A000000u);
    *b.c++ = A_CMP_IMM(1, 23);         b.pc += 4;
    rom_emit_branch(&b, "i_wc_ap23", 0x0A000000u);
    *b.c++ = A_CMP_IMM(1, 19);         b.pc += 4;
    rom_emit_branch(&b, "i_wc_ap19", 0x0A000000u);
    rom_emit_branch(&b, "i_wc_ret2", 0xEA000000u);
    uint32_t wc_ap17_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "wc_ap17_pc", wc_ap17_pc);
    *b.c++ = A_ADD_IMM(2, 3, 0x0C);    b.pc += 4;
    *b.c++ = A_LDR(1, 2, 0);           b.pc += 4;   /* fg */
    *b.c++ = A_CMP_IMM(1, 1);          b.pc += 4;
    rom_emit_branch(&b, "i_wc_17ok", 0xDA000000u);
    *b.c++ = A_MOV_IMM(1, 1);          b.pc += 4;
    uint32_t wc_17ok_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "wc_17ok_pc", wc_17ok_pc);
    *b.c++ = A_MOV_IMM(2, 0x7C0);      b.pc += 4;
    *b.c++ = A_ADD_IMM(2, 2, 4);       b.pc += 4;
    *b.c++ = A_STR(1, 2, 0);           b.pc += 4;
    rom_emit_branch(&b, "i_wc_ret3", 0xEA000000u);
    uint32_t wc_ap31_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "wc_ap31_pc", wc_ap31_pc);
    *b.c++ = A_ADD_IMM(2, 3, 0x0C);    b.pc += 4;
    *b.c++ = A_LDR(4, 2, 0);           b.pc += 4;   /* x */
    *b.c++ = A_CMP_IMM(4, 79);         b.pc += 4;
    rom_emit_branch(&b, "i_wc_xok", 0xDA000000u);
    *b.c++ = A_MOV_IMM(4, 79);         b.pc += 4;
    uint32_t wc_xok_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "wc_xok_pc", wc_xok_pc);
    *b.c++ = A_LDR(5, 2, 4);           b.pc += 4;   /* y */
    *b.c++ = A_CMP_IMM(5, 31);         b.pc += 4;
    rom_emit_branch(&b, "i_wc_yok", 0xDA000000u);
    *b.c++ = A_MOV_IMM(5, 31);         b.pc += 4;
    uint32_t wc_yok_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "wc_yok_pc", wc_yok_pc);
    *b.c++ = A_MOV_IMM(2, 0x70);       b.pc += 4;
    *b.c++ = A_STRB(4, 2, 0);          b.pc += 4;
    *b.c++ = A_MOV_LSL(2, 5, 3);       b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0x74);       b.pc += 4;
    *b.c++ = A_STRB(2, 6, 0);          b.pc += 4;
    *b.c++ = A_MOV_IMM(3, 0x78);       b.pc += 4;
    *b.c++ = A_MOV_LSL(3, 3, 4);       b.pc += 4;
    *b.c++ = A_STR(4, 3, 24);          b.pc += 4;
    *b.c++ = A_STR(5, 3, 28);          b.pc += 4;
    rom_emit_branch(&b, "i_wc_ret4", 0xEA000000u);
    uint32_t wc_normal_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "wc_normal_pc", wc_normal_pc);
    *b.c++ = A_CMP_IMM(0, 17);         b.pc += 4;
    rom_emit_branch(&b, "i_wc_v17", 0x0A000000u);
    *b.c++ = A_CMP_IMM(0, 20);         b.pc += 4;
    rom_emit_branch(&b, "i_wc_v20", 0x0A000000u);
    *b.c++ = A_CMP_IMM(0, 30);         b.pc += 4;
    rom_emit_branch(&b, "i_wc_home", 0x0A000000u);
    *b.c++ = A_CMP_IMM(0, 31);         b.pc += 4;
    rom_emit_branch(&b, "i_wc_v31", 0x0A000000u);
    *b.c++ = A_CMP_IMM(0, 28);         b.pc += 4;
    rom_emit_branch(&b, "i_wc_v28", 0x0A000000u);
    *b.c++ = A_CMP_IMM(0, 26);         b.pc += 4;
    rom_emit_branch(&b, "i_wc_v26", 0x0A000000u);
    *b.c++ = A_CMP_IMM(0, 8);          b.pc += 4;
    rom_emit_branch(&b, "i_wc_c8", 0x0A000000u);
    *b.c++ = A_CMP_IMM(0, 9);          b.pc += 4;
    rom_emit_branch(&b, "i_wc_c9", 0x0A000000u);
    *b.c++ = A_CMP_IMM(0, 10);         b.pc += 4;
    rom_emit_branch(&b, "i_wc_c10", 0x0A000000u);
    *b.c++ = A_CMP_IMM(0, 11);         b.pc += 4;
    rom_emit_branch(&b, "i_wc_c11", 0x0A000000u);
    *b.c++ = A_CMP_IMM(0, 12);         b.pc += 4;
    rom_emit_branch(&b, "i_wc_c12", 0x0A000000u);
    *b.c++ = A_CMP_IMM(0, 13);         b.pc += 4;
    rom_emit_branch(&b, "i_wc_c13", 0x0A000000u);
    *b.c++ = A_CMP_IMM(0, 127);        b.pc += 4;
    rom_emit_branch(&b, "i_wc_c127", 0x0A000000u);
    *b.c++ = A_CMP_IMM(0, 24);         b.pc += 4;
    rom_emit_branch(&b, "i_wc_v24", 0x0A000000u);
    *b.c++ = A_CMP_IMM(0, 23);         b.pc += 4;
    rom_emit_branch(&b, "i_wc_v23", 0x0A000000u);
    *b.c++ = A_CMP_IMM(0, 19);         b.pc += 4;
    rom_emit_branch(&b, "i_wc_v19", 0x0A000000u);
    rom_emit_branch(&b, "i_wc_draw", 0xEA000000u);
    uint32_t wc_v17_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "wc_v17_pc", wc_v17_pc);
    *b.c++ = A_MOV_IMM(1, 1);          b.pc += 4;
    *b.c++ = A_STR(1, 3, 0);           b.pc += 4;
    *b.c++ = A_STR(1, 3, 8);           b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 17);         b.pc += 4;
    *b.c++ = A_STR(1, 3, 4);           b.pc += 4;
    rom_emit_branch(&b, "i_wc_ret5", 0xEA000000u);
    uint32_t wc_v31_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "wc_v31_pc", wc_v31_pc);
    *b.c++ = A_MOV_IMM(1, 2);          b.pc += 4;
    *b.c++ = A_STR(1, 3, 0);           b.pc += 4;
    *b.c++ = A_STR(1, 3, 8);           b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 31);         b.pc += 4;
    *b.c++ = A_STR(1, 3, 4);           b.pc += 4;
    rom_emit_branch(&b, "i_wc_ret6", 0xEA000000u);
    uint32_t wc_v28_arm_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "wc_v28_arm_pc", wc_v28_arm_pc);
    *b.c++ = A_MOV_IMM(1, 4);          b.pc += 4;
    *b.c++ = A_STR(1, 3, 0);           b.pc += 4;
    *b.c++ = A_STR(1, 3, 8);           b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 28);         b.pc += 4;
    *b.c++ = A_STR(1, 3, 4);           b.pc += 4;
    rom_emit_branch(&b, "i_wc_ret28arm", 0xEA000000u);
    uint32_t wc_v24_arm_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "wc_v24_arm_pc", wc_v24_arm_pc);
    *b.c++ = A_MOV_IMM(1, 4);          b.pc += 4;
    *b.c++ = A_STR(1, 3, 0);           b.pc += 4;
    *b.c++ = A_STR(1, 3, 8);           b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 24);         b.pc += 4;
    *b.c++ = A_STR(1, 3, 4);           b.pc += 4;
    rom_emit_branch(&b, "i_wc_ret24arm", 0xEA000000u);
    uint32_t wc_v23_arm_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "wc_v23_arm_pc", wc_v23_arm_pc);
    *b.c++ = A_MOV_IMM(1, 9);          b.pc += 4;
    *b.c++ = A_STR(1, 3, 0);           b.pc += 4;
    *b.c++ = A_STR(1, 3, 8);           b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 23);         b.pc += 4;
    *b.c++ = A_STR(1, 3, 4);           b.pc += 4;
    rom_emit_branch(&b, "i_wc_ret23arm", 0xEA000000u);
    uint32_t wc_v19_arm_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "wc_v19_arm_pc", wc_v19_arm_pc);
    *b.c++ = A_MOV_IMM(1, 5);          b.pc += 4;
    *b.c++ = A_STR(1, 3, 0);           b.pc += 4;
    *b.c++ = A_STR(1, 3, 8);           b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 19);         b.pc += 4;
    *b.c++ = A_STR(1, 3, 4);           b.pc += 4;
    rom_emit_branch(&b, "i_wc_ret19arm", 0xEA000000u);
    uint32_t wc_v20_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "wc_v20_pc", wc_v20_pc);
    *b.c++ = A_MOV_IMM(2, 0x7C0);      b.pc += 4;
    *b.c++ = A_ADD_IMM(2, 2, 4);       b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 1);          b.pc += 4;
    *b.c++ = A_STR(1, 2, 0);           b.pc += 4;
    rom_emit_branch(&b, "i_wc_ret7", 0xEA000000u);
    uint32_t wc_home_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "wc_home_pc", wc_home_pc);
    *b.c++ = A_MOV_IMM(3, 0x78);       b.pc += 4;
    *b.c++ = A_MOV_LSL(3, 3, 4);       b.pc += 4;
    *b.c++ = A_LDR(1, 3, 8);           b.pc += 4;   /* left */
    *b.c++ = A_MOV_IMM(2, 0x70);       b.pc += 4;
    *b.c++ = A_STRB(1, 2, 0);          b.pc += 4;
    *b.c++ = A_LDR(1, 3, 20);          b.pc += 4;   /* top */
    *b.c++ = A_MOV_LSL(2, 1, 3);       b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0x74);       b.pc += 4;
    *b.c++ = A_STRB(2, 6, 0);          b.pc += 4;
    *b.c++ = A_LDR(4, 3, 8);           b.pc += 4;
    *b.c++ = A_STR(4, 3, 24);          b.pc += 4;
    *b.c++ = A_LDR(5, 3, 20);          b.pc += 4;
    *b.c++ = A_STR(5, 3, 28);          b.pc += 4;
    rom_emit_branch(&b, "i_wc_ret8", 0xEA000000u);
    /* VDU 28: define the text window (left, bottom, right, top). */
    uint32_t wc_ap28_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "wc_ap28_pc", wc_ap28_pc);
    *b.c++ = A_MOV_IMM(3, 0x7D0);      b.pc += 4;
    *b.c++ = A_LDR(0, 3, 0x0C);        b.pc += 4;   /* left */
    *b.c++ = A_LDR(1, 3, 0x10);        b.pc += 4;   /* bottom */
    *b.c++ = A_LDR(2, 3, 0x14);        b.pc += 4;   /* right */
    *b.c++ = A_LDR(4, 3, 0x18);        b.pc += 4;   /* top */
    *b.c++ = A_CMP_IMM(0, 79);         b.pc += 4;
    rom_emit_branch(&b, "i_wc28_l", 0xDA000000u);
    *b.c++ = A_MOV_IMM(0, 79);         b.pc += 4;
    uint32_t wc28_l_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "wc28_l_pc", wc28_l_pc);
    *b.c++ = A_CMP_IMM(2, 79);         b.pc += 4;
    rom_emit_branch(&b, "i_wc28_r", 0xDA000000u);
    *b.c++ = A_MOV_IMM(2, 79);         b.pc += 4;
    uint32_t wc28_r_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "wc28_r_pc", wc28_r_pc);
    *b.c++ = A_CMP_IMM(1, 31);         b.pc += 4;
    rom_emit_branch(&b, "i_wc28_b", 0xDA000000u);
    *b.c++ = A_MOV_IMM(1, 31);         b.pc += 4;
    uint32_t wc28_b_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "wc28_b_pc", wc28_b_pc);
    *b.c++ = A_CMP_IMM(4, 31);         b.pc += 4;
    rom_emit_branch(&b, "i_wc28_t", 0xDA000000u);
    *b.c++ = A_MOV_IMM(4, 31);         b.pc += 4;
    uint32_t wc28_t_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "wc28_t_pc", wc28_t_pc);
    *b.c++ = A_CMP_R(0, 2);            b.pc += 4;
    rom_emit_branch(&b, "i_wc28_xok", 0xCA000000u);
    *b.c++ = A_CMP_R(4, 1);            b.pc += 4;
    rom_emit_branch(&b, "i_wc28_yok", 0xCA000000u);
    *b.c++ = A_MOV_IMM(3, 0x78);       b.pc += 4;
    *b.c++ = A_MOV_LSL(3, 3, 4);       b.pc += 4;
    *b.c++ = A_STR(0, 3, 8);           b.pc += 4;   /* left */
    *b.c++ = A_STR(1, 3, 12);          b.pc += 4;   /* bottom */
    *b.c++ = A_STR(2, 3, 16);          b.pc += 4;   /* right */
    *b.c++ = A_STR(4, 3, 20);          b.pc += 4;   /* top */
    *b.c++ = A_MOV_IMM(5, 0x70);       b.pc += 4;
    *b.c++ = A_STRB(0, 5, 0);          b.pc += 4;
    *b.c++ = A_STR(0, 3, 0x18);        b.pc += 4;   /* cursor x */
    *b.c++ = A_MOV_LSL(5, 4, 3);       b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0x74);       b.pc += 4;
    *b.c++ = A_STRB(5, 6, 0);          b.pc += 4;
    *b.c++ = A_STR(4, 3, 0x1C);        b.pc += 4;   /* cursor y */
    uint32_t wc28_done_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "wc28_done_pc", wc28_done_pc);
    rom_emit_branch(&b, "i_wc28_done", 0xEA000000u);
    /* VDU 26: reset the windows to the full screen and home the cursor. */
    uint32_t wc_v26_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "wc_v26_pc", wc_v26_pc);
    *b.c++ = A_MOV_IMM(3, 0x78);       b.pc += 4;
    *b.c++ = A_MOV_LSL(3, 3, 4);       b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 0);          b.pc += 4;
    *b.c++ = A_STR(0, 3, 8);           b.pc += 4;   /* left */
    *b.c++ = A_MOV_IMM(0, 31);         b.pc += 4;
    *b.c++ = A_STR(0, 3, 12);          b.pc += 4;   /* bottom */
    *b.c++ = A_MOV_IMM(0, 79);         b.pc += 4;
    *b.c++ = A_STR(0, 3, 16);          b.pc += 4;   /* right */
    *b.c++ = A_MOV_IMM(0, 0);          b.pc += 4;
    *b.c++ = A_STR(0, 3, 20);          b.pc += 4;   /* top */
    *b.c++ = A_MOV_IMM(1, 0x70);       b.pc += 4;
    *b.c++ = A_STRB(0, 1, 0);          b.pc += 4;
    *b.c++ = A_STR(0, 3, 0x18);        b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0x74);       b.pc += 4;
    *b.c++ = A_STRB(0, 1, 0);          b.pc += 4;
    *b.c++ = A_STR(0, 3, 0x1C);        b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0x13);       b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 8);       b.pc += 4;   /* 0x1300 */
    *b.c++ = A_ADD_IMM(1, 1, 0x40);    b.pc += 4;   /* 0x1340 */
    *b.c++ = A_STR(0, 1, 0);           b.pc += 4;
    *b.c++ = A_STR(0, 1, 4);           b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 0x280);      b.pc += 4;
    *b.c++ = A_SUB_IMM(0, 0, 1);       b.pc += 4;   /* 639 */
    *b.c++ = A_STR(0, 1, 8);           b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 255);        b.pc += 4;
    *b.c++ = A_STR(0, 1, 12);          b.pc += 4;
    rom_emit_branch(&b, "i_wc26_done", 0xEA000000u);

    /* VDU 24: define the graphics window (x0,y0,x1,y1) in pixels. */
    uint32_t wc_ap24_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "wc_ap24_pc", wc_ap24_pc);
    *b.c++ = A_MOV_IMM(3, 0x7D0);      b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0x13);       b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 8);       b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, 0x40);    b.pc += 4;   /* 0x1340 */
    *b.c++ = A_LDR(0, 3, 0x0C);        b.pc += 4;
    *b.c++ = A_STR(0, 1, 0);           b.pc += 4;
    *b.c++ = A_LDR(0, 3, 0x10);        b.pc += 4;
    *b.c++ = A_STR(0, 1, 4);           b.pc += 4;
    *b.c++ = A_LDR(0, 3, 0x14);        b.pc += 4;
    *b.c++ = A_STR(0, 1, 8);           b.pc += 4;
    *b.c++ = A_LDR(0, 3, 0x18);        b.pc += 4;
    *b.c++ = A_STR(0, 1, 12);          b.pc += 4;
    rom_emit_branch(&b, "i_wc24_done", 0xEA000000u);

    /* VDU 23: define a character from eight bitmap rows in the RAM font. */
    uint32_t wc_ap23_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "wc_ap23_pc", wc_ap23_pc);
    *b.c++ = A_MOV_IMM(3, 0x7D0);      b.pc += 4;
    *b.c++ = A_LDR(0, 3, 0x0C);        b.pc += 4;   /* character code */
    *b.c++ = A_CMP_IMM(0, 0x20);       b.pc += 4;
    rom_emit_branch(&b, "i_wc23_done", 0xBA000000u);
    *b.c++ = A_SUB_IMM(0, 0, 0x20);    b.pc += 4;
    *b.c++ = A_MOV_LSL(0, 0, 3);       b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0x94);       b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 8);       b.pc += 4;   /* 0x9400 */
    *b.c++ = A_ADD_REG(1, 1, 0);       b.pc += 4;
    *b.c++ = A_LDR(2, 3, 0x10);        b.pc += 4;
    *b.c++ = A_STRB(2, 1, 0);          b.pc += 4;
    *b.c++ = A_LDR(2, 3, 0x14);        b.pc += 4;
    *b.c++ = A_STRB(2, 1, 1);          b.pc += 4;
    *b.c++ = A_LDR(2, 3, 0x18);        b.pc += 4;
    *b.c++ = A_STRB(2, 1, 2);          b.pc += 4;
    *b.c++ = A_LDR(2, 3, 0x1C);        b.pc += 4;
    *b.c++ = A_STRB(2, 1, 3);          b.pc += 4;
    *b.c++ = A_LDR(2, 3, 0x20);        b.pc += 4;
    *b.c++ = A_STRB(2, 1, 4);          b.pc += 4;
    *b.c++ = A_LDR(2, 3, 0x24);        b.pc += 4;
    *b.c++ = A_STRB(2, 1, 5);          b.pc += 4;
    *b.c++ = A_LDR(2, 3, 0x28);        b.pc += 4;
    *b.c++ = A_STRB(2, 1, 6);          b.pc += 4;
    *b.c++ = A_LDR(2, 3, 0x2C);        b.pc += 4;
    *b.c++ = A_STRB(2, 1, 7);          b.pc += 4;
    uint32_t wc23_done_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "wc23_done_pc", wc23_done_pc);
    rom_emit_branch(&b, "i_wc23_exit", 0xEA000000u);

    /* VDU 19: set a physical palette entry (logical, physical, r, g, b). */
    uint32_t wc_ap19_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "wc_ap19_pc", wc_ap19_pc);
    *b.c++ = A_MOV_IMM(3, 0x7D0);      b.pc += 4;
    *b.c++ = A_LDR(0, 3, 0x10);        b.pc += 4;   /* physical */
    *b.c++ = A_CMP_IMM(0, 15);         b.pc += 4;
    rom_emit_branch(&b, "i_wc19_ok", 0xDA000000u);
    *b.c++ = A_MOV_IMM(0, 15);         b.pc += 4;
    uint32_t wc19_ok_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "wc19_ok_pc", wc19_ok_pc);
    *b.c++ = A_MOV_LSL(1, 0, 2);       b.pc += 4;   /* reg = physical*4 */
    *b.c++ = A_LDR(2, 3, 0x14);        b.pc += 4;   /* r */
    *b.c++ = A_LSR_IMM(2, 2, 4);       b.pc += 4;
    *b.c++ = A_LDR(4, 3, 0x18);        b.pc += 4;   /* g */
    *b.c++ = A_LSR_IMM(4, 4, 4);       b.pc += 4;
    *b.c++ = A_MOV_LSL(4, 4, 4);       b.pc += 4;
    *b.c++ = A_ORR_REG(2, 2, 4);       b.pc += 4;
    *b.c++ = A_LDR(4, 3, 0x1C);        b.pc += 4;   /* b */
    *b.c++ = A_LSR_IMM(4, 4, 4);       b.pc += 4;
    *b.c++ = A_MOV_LSL(4, 4, 8);       b.pc += 4;
    *b.c++ = A_ORR_REG(2, 2, 4);       b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 24);      b.pc += 4;   /* reg << 24 */
    *b.c++ = A_ORR_REG(1, 1, 2);       b.pc += 4;
    *b.c++ = A_MOV_IMM(4, 0x34);       b.pc += 4;
    *b.c++ = A_MOV_LSL(4, 4, 20);      b.pc += 4;   /* 0x03400000 */
    *b.c++ = A_STR(1, 4, 0);           b.pc += 4;
    rom_emit_branch(&b, "i_wc19_exit", 0xEA000000u);
    rom_patch_name(&b, "i_wc19_ok", "wc19_ok_pc");

    /* VDU 8: cursor left, clamped to the window's left edge. */
    uint32_t wc_c8_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "wc_c8_pc", wc_c8_pc);
    *b.c++ = A_MOV_IMM(3, 0x78);       b.pc += 4;
    *b.c++ = A_MOV_LSL(3, 3, 4);       b.pc += 4;
    *b.c++ = A_MOV_IMM(2, 0x70);       b.pc += 4;
    *b.c++ = A_LDRB(0, 2, 0);          b.pc += 4;
    *b.c++ = A_LDR(1, 3, 8);           b.pc += 4;
    *b.c++ = A_CMP_R(0, 1);            b.pc += 4;
    rom_emit_branch(&b, "i_wc8_done", 0xDA000000u);
    *b.c++ = A_SUB_IMM(0, 0, 1);       b.pc += 4;
    *b.c++ = A_STRB(0, 2, 0);          b.pc += 4;
    *b.c++ = A_STR(0, 3, 0x18);        b.pc += 4;
    rom_emit_branch(&b, "i_wc8_exit", 0xEA000000u);
    uint32_t wc8_done_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "wc8_done_pc", wc8_done_pc);
    rom_emit_branch(&b, "i_wc8_done2", 0xEA000000u);

    /* VDU 9: cursor right, wrapping to the left edge and advancing a row. */
    uint32_t wc_c9_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "wc_c9_pc", wc_c9_pc);
    *b.c++ = A_MOV_IMM(3, 0x78);       b.pc += 4;
    *b.c++ = A_MOV_LSL(3, 3, 4);       b.pc += 4;
    *b.c++ = A_MOV_IMM(2, 0x70);       b.pc += 4;
    *b.c++ = A_LDRB(0, 2, 0);          b.pc += 4;
    *b.c++ = A_LDR(1, 3, 16);          b.pc += 4;
    *b.c++ = A_CMP_R(0, 1);            b.pc += 4;
    rom_emit_branch(&b, "i_wc9_wrap", 0xAA000000u);
    *b.c++ = A_ADD_IMM(0, 0, 1);       b.pc += 4;
    *b.c++ = A_STRB(0, 2, 0);          b.pc += 4;
    *b.c++ = A_STR(0, 3, 0x18);        b.pc += 4;
    rom_emit_branch(&b, "i_wc9_exit", 0xEA000000u);
    uint32_t wc9_wrap_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "wc9_wrap_pc", wc9_wrap_pc);
    *b.c++ = A_LDR(0, 3, 8);           b.pc += 4;
    *b.c++ = A_STRB(0, 2, 0);          b.pc += 4;
    *b.c++ = A_STR(0, 3, 0x18);        b.pc += 4;
    emit_row_advance(&b.c, &b.pc);
    rom_emit_branch(&b, "i_wc9_done", 0xEA000000u);

    /* VDU 10: cursor down. */
    uint32_t wc_c10_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "wc_c10_pc", wc_c10_pc);
    emit_row_advance(&b.c, &b.pc);
    rom_emit_branch(&b, "i_wc10_done", 0xEA000000u);

    /* VDU 11: cursor up, clamped to the window's top edge. */
    uint32_t wc_c11_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "wc_c11_pc", wc_c11_pc);
    *b.c++ = A_MOV_IMM(3, 0x78);       b.pc += 4;
    *b.c++ = A_MOV_LSL(3, 3, 4);       b.pc += 4;
    *b.c++ = A_MOV_IMM(2, 0x74);       b.pc += 4;
    *b.c++ = A_LDRB(0, 2, 0);          b.pc += 4;
    *b.c++ = A_LDR(1, 3, 20);          b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 3);       b.pc += 4;
    *b.c++ = A_CMP_R(0, 1);            b.pc += 4;
    rom_emit_branch(&b, "i_wc11_done", 0xDA000000u);
    *b.c++ = A_SUB_IMM(0, 0, 8);       b.pc += 4;
    *b.c++ = A_STRB(0, 2, 0);          b.pc += 4;
    *b.c++ = A_LSR_IMM(0, 0, 3);       b.pc += 4;
    *b.c++ = A_STR(0, 3, 0x1C);        b.pc += 4;
    rom_emit_branch(&b, "i_wc11_exit", 0xEA000000u);
    uint32_t wc11_done_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "wc11_done_pc", wc11_done_pc);
    rom_emit_branch(&b, "i_wc11_done2", 0xEA000000u);

    /* VDU 12: clear the text window and home the cursor. */
    uint32_t wc_c12_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "wc_c12_pc", wc_c12_pc);
    *b.c++ = A_MOV_IMM(3, 0x78);       b.pc += 4;
    *b.c++ = A_MOV_LSL(3, 3, 4);       b.pc += 4;
    *b.c++ = A_LDR(9, 3, 20);          b.pc += 4;   /* top */
    *b.c++ = A_MOV_LSL(0, 9, 9);       b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 9, 7);       b.pc += 4;
    *b.c++ = A_ADD_REG(0, 0, 1);       b.pc += 4;   /* top*640 */
    *b.c++ = A_MOV_IMM(1, 2);          b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 24);      b.pc += 4;   /* 0x02000000 */
    *b.c++ = A_ADD_REG(0, 1, 0);       b.pc += 4;   /* destination */
    *b.c++ = A_LDR(10, 3, 12);         b.pc += 4;   /* bottom */
    *b.c++ = A_SUB_REG(10, 10, 9);     b.pc += 4;
    *b.c++ = A_ADD_IMM(10, 10, 1);     b.pc += 4;   /* rows */
    *b.c++ = A_MOV_LSL(12, 10, 9);     b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 10, 7);      b.pc += 4;
    *b.c++ = A_ADD_REG(12, 12, 1);     b.pc += 4;   /* bytes */
    *b.c++ = A_MOV_IMM(2, 0);          b.pc += 4;
    uint32_t wc12_loop = b.pc;
    *b.c++ = A_STR_POST(2, 0, 4);      b.pc += 4;
    *b.c++ = A_SUBS_IMM(12, 12, 4);    b.pc += 4;
    *b.c++ = A_BNE(b.pc, wc12_loop);     b.pc += 4;
    *b.c++ = A_LDR(0, 3, 8);           b.pc += 4;   /* left */
    *b.c++ = A_MOV_IMM(1, 0x70);       b.pc += 4;
    *b.c++ = A_STRB(0, 1, 0);          b.pc += 4;
    *b.c++ = A_STR(0, 3, 0x18);        b.pc += 4;
    *b.c++ = A_MOV_LSL(0, 9, 3);       b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0x74);       b.pc += 4;
    *b.c++ = A_STRB(0, 1, 0);          b.pc += 4;
    *b.c++ = A_STR(9, 3, 0x1C);        b.pc += 4;
    rom_emit_branch(&b, "i_wc12_done", 0xEA000000u);

    /* VDU 13: carriage return; on Acorn this is a full newline. */
    uint32_t wc_c13_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "wc_c13_pc", wc_c13_pc);
    *b.c++ = A_MOV_IMM(3, 0x78);       b.pc += 4;
    *b.c++ = A_MOV_LSL(3, 3, 4);       b.pc += 4;
    *b.c++ = A_LDR(0, 3, 8);           b.pc += 4;
    *b.c++ = A_MOV_IMM(2, 0x70);       b.pc += 4;
    *b.c++ = A_STRB(0, 2, 0);          b.pc += 4;
    *b.c++ = A_STR(0, 3, 0x18);        b.pc += 4;
    emit_row_advance(&b.c, &b.pc);
    rom_emit_branch(&b, "i_wc13_done", 0xEA000000u);

    /* VDU 127: destructive backspace. */
    uint32_t wc_c127_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "wc_c127_pc", wc_c127_pc);
    *b.c++ = A_MOV_IMM(3, 0x78);       b.pc += 4;
    *b.c++ = A_MOV_LSL(3, 3, 4);       b.pc += 4;
    *b.c++ = A_MOV_IMM(2, 0x70);       b.pc += 4;
    *b.c++ = A_LDRB(0, 2, 0);          b.pc += 4;
    *b.c++ = A_LDR(1, 3, 8);           b.pc += 4;
    *b.c++ = A_CMP_R(0, 1);            b.pc += 4;
    rom_emit_branch(&b, "i_wc127_move", 0xDA000000u);
    *b.c++ = A_SUB_IMM(0, 0, 1);       b.pc += 4;
    *b.c++ = A_STRB(0, 2, 0);          b.pc += 4;
    *b.c++ = A_STR(0, 3, 0x18);        b.pc += 4;
    uint32_t wc127_erase_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "wc127_erase_pc", wc127_erase_pc);
    *b.c++ = A_MOV_IMM(2, 0x74);       b.pc += 4;
    *b.c++ = A_LDRB(1, 2, 0);          b.pc += 4;   /* pixel y */
    *b.c++ = A_MOV_LSL(12, 1, 6);      b.pc += 4;
    *b.c++ = A_MOV_LSL(5, 1, 4);       b.pc += 4;
    *b.c++ = A_ADD_REG(12, 12, 5);     b.pc += 4;   /* y*80 */
    *b.c++ = A_MOV_IMM(5, 2);          b.pc += 4;
    *b.c++ = A_MOV_LSL(5, 5, 24);      b.pc += 4;
    *b.c++ = A_ADD_REG(12, 5, 12);     b.pc += 4;
    *b.c++ = A_MOV_IMM(2, 0x70);       b.pc += 4;
    *b.c++ = A_LDRB(0, 2, 0);          b.pc += 4;
    *b.c++ = A_ADD_REG(12, 12, 0);     b.pc += 4;   /* cell address */
    *b.c++ = A_MOV_IMM(0, 0);          b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 8);          b.pc += 4;
    uint32_t wc127_loop = b.pc;
    *b.c++ = A_STR(0, 12, 0);          b.pc += 4;
    *b.c++ = A_STR(0, 12, 4);          b.pc += 4;
    *b.c++ = A_ADD_IMM(12, 12, 80);    b.pc += 4;
    *b.c++ = A_SUBS_IMM(1, 1, 1);      b.pc += 4;
    *b.c++ = A_BNE(b.pc, wc127_loop);    b.pc += 4;
    rom_emit_branch(&b, "i_wc127_done", 0xEA000000u);
    uint32_t wc_draw_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "wc_draw_pc", wc_draw_pc);
    emit_draw_char(&b.c, &b.pc);
    uint32_t wc_ret_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "wc_ret_pc", wc_ret_pc);
    rom_emit_branch(&b, "i_b_done_writec", 0xEA000000u);
    rom_patch_name(&b, "i_wc_normal", "wc_normal_pc");
    rom_patch_name(&b, "i_wc_ret1", "wc_ret_pc");
    rom_patch_name(&b, "i_wc_ap17", "wc_ap17_pc");
    rom_patch_name(&b, "i_wc_ap31", "wc_ap31_pc");
    rom_patch_name(&b, "i_wc_ret2", "wc_ret_pc");
    rom_patch_name(&b, "i_wc_17ok", "wc_17ok_pc");
    rom_patch_name(&b, "i_wc_ret3", "wc_ret_pc");
    rom_patch_name(&b, "i_wc_xok", "wc_xok_pc");
    rom_patch_name(&b, "i_wc_yok", "wc_yok_pc");
    rom_patch_name(&b, "i_wc_ret4", "wc_ret_pc");
    rom_patch_name(&b, "i_wc_v17", "wc_v17_pc");
    rom_patch_name(&b, "i_wc_v20", "wc_v20_pc");
    rom_patch_name(&b, "i_wc_home", "wc_home_pc");
    rom_patch_name(&b, "i_wc_v31", "wc_v31_pc");
    rom_patch_name(&b, "i_wc_v28", "wc_v28_arm_pc");
    rom_patch_name(&b, "i_wc_v26", "wc_v26_pc");
    rom_patch_name(&b, "i_wc_ap28", "wc_ap28_pc");
    rom_patch_name(&b, "i_wc_ret28arm", "wc_ret_pc");
    rom_patch_name(&b, "i_wc28_l", "wc28_l_pc");
    rom_patch_name(&b, "i_wc28_r", "wc28_r_pc");
    rom_patch_name(&b, "i_wc28_b", "wc28_b_pc");
    rom_patch_name(&b, "i_wc28_t", "wc28_t_pc");
    rom_patch_name(&b, "i_wc28_xok", "wc28_done_pc");
    rom_patch_name(&b, "i_wc28_yok", "wc28_done_pc");
    rom_patch_name(&b, "i_wc28_done", "wc_ret_pc");
    rom_patch_name(&b, "i_wc26_done", "wc_ret_pc");
    rom_patch_name(&b, "i_wc_c8", "wc_c8_pc");
    rom_patch_name(&b, "i_wc_c9", "wc_c9_pc");
    rom_patch_name(&b, "i_wc_c10", "wc_c10_pc");
    rom_patch_name(&b, "i_wc_c11", "wc_c11_pc");
    rom_patch_name(&b, "i_wc_c12", "wc_c12_pc");
    rom_patch_name(&b, "i_wc_c13", "wc_c13_pc");
    rom_patch_name(&b, "i_wc_c127", "wc_c127_pc");
    rom_patch_name(&b, "i_wc_v24", "wc_v24_arm_pc");
    rom_patch_name(&b, "i_wc_ap24", "wc_ap24_pc");
    rom_patch_name(&b, "i_wc_ret24arm", "wc_ret_pc");
    rom_patch_name(&b, "i_wc24_done", "wc_ret_pc");
    rom_patch_name(&b, "i_wc_v23", "wc_v23_arm_pc");
    rom_patch_name(&b, "i_wc_ap23", "wc_ap23_pc");
    rom_patch_name(&b, "i_wc_ret23arm", "wc_ret_pc");
    rom_patch_name(&b, "i_wc_v19", "wc_v19_arm_pc");
    rom_patch_name(&b, "i_wc_ap19", "wc_ap19_pc");
    rom_patch_name(&b, "i_wc_ret19arm", "wc_ret_pc");
    rom_patch_name(&b, "i_wc19_exit", "wc_ret_pc");
    rom_patch_name(&b, "i_wc23_done", "wc23_done_pc");
    rom_patch_name(&b, "i_wc23_exit", "wc_ret_pc");
    rom_patch_name(&b, "i_wc8_done", "wc8_done_pc");
    rom_patch_name(&b, "i_wc8_exit", "wc_ret_pc");
    rom_patch_name(&b, "i_wc8_done2", "wc_ret_pc");
    rom_patch_name(&b, "i_wc9_wrap", "wc9_wrap_pc");
    rom_patch_name(&b, "i_wc9_exit", "wc_ret_pc");
    rom_patch_name(&b, "i_wc9_done", "wc_ret_pc");
    rom_patch_name(&b, "i_wc10_done", "wc_ret_pc");
    rom_patch_name(&b, "i_wc11_done", "wc11_done_pc");
    rom_patch_name(&b, "i_wc11_exit", "wc_ret_pc");
    rom_patch_name(&b, "i_wc11_done2", "wc_ret_pc");
    rom_patch_name(&b, "i_wc12_done", "wc_ret_pc");
    rom_patch_name(&b, "i_wc13_done", "wc_ret_pc");
    rom_patch_name(&b, "i_wc127_move", "wc127_erase_pc");
    rom_patch_name(&b, "i_wc127_done", "wc_ret_pc");
    rom_patch_name(&b, "i_wc_draw", "wc_draw_pc");
    rom_patch_name(&b, "i_wc_ret5", "wc_ret_pc");
    rom_patch_name(&b, "i_wc_ret6", "wc_ret_pc");
    rom_patch_name(&b, "i_wc_ret7", "wc_ret_pc");
    rom_patch_name(&b, "i_wc_ret8", "wc_ret_pc");

    /* OS_WriteS / OS_Write0: r0 points at a NUL-terminated string. */
    uint32_t writes_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4;
    *b.c++ = A_MOV_REG(4, 0);         b.pc += 4;
    uint32_t writes_loop = b.pc;
    *b.c++ = A_LDRB_POST(0, 4, 1);    b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0);         b.pc += 4;
    rom_emit_branch(&b, "i_writes_done", 0x0A000000u);
    emit_draw_char(&b.c, &b.pc);
    *b.c++ = A_B(b.pc, writes_loop);    b.pc += 4;
    uint32_t writes_done = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "writes_done", writes_done);
    rom_emit_branch(&b, "i_b_writes_done", 0xEA000000u);
    rom_patch_name(&b, "i_writes_done", "writes_done");

    /* OS_Find: r0 = 0 closes the handle in r1; otherwise r1 is a path and
     * a free slot in the four-entry handle table at 0x1400 is allocated. */
    uint32_t find_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4;
    *b.c++ = A_CMP_IMM(0, 0);          b.pc += 4;
    rom_emit_branch(&b, "i_find_close", 0x0A000000u);
    *b.c++ = A_MOV_REG(4, 1);          b.pc += 4;   /* filename */
    *b.c++ = A_MOV_REG(0, 1);          b.pc += 4;
    rom_emit_branch(&b, "i_find_canon", 0xEB000000u);
    *b.c++ = A_MOV_REG(4, 0);          b.pc += 4;   /* canonical name */
    *b.c++ = A_MOV_IMM(7, 0x14);       b.pc += 4;
    *b.c++ = A_MOV_LSL(7, 7, 8);       b.pc += 4;   /* handle table 0x1400 */
    *b.c++ = A_MOV_IMM(8, 0);          b.pc += 4;   /* slot index */
    uint32_t find_slot_loop = b.pc;
    *b.c++ = A_LDR(9, 7, 0);           b.pc += 4;
    *b.c++ = A_CMP_IMM(9, 0);          b.pc += 4;
    rom_emit_branch(&b, "i_find_slot_free", 0x0A000000u);
    *b.c++ = A_ADD_IMM(7, 7, 16);      b.pc += 4;
    *b.c++ = A_ADD_IMM(8, 8, 1);       b.pc += 4;
    *b.c++ = A_CMP_IMM(8, 4);          b.pc += 4;
    *b.c++ = A_BLT(b.pc, find_slot_loop); b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 0);          b.pc += 4;
    rom_emit_branch(&b, "i_find_noslot", 0xEA000000u);
    uint32_t find_slot_free_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "find_slot_free_pc", find_slot_free_pc);
    *b.c++ = A_MOV_IMM(9, 1);          b.pc += 4;
    *b.c++ = A_STR(9, 7, 0);           b.pc += 4;   /* allocate slot */
    *b.c++ = A_MOV_IMM(5, 0x38);       b.pc += 4;
    *b.c++ = A_MOV_LSL(5, 5, 20);      b.pc += 4;
    *b.c++ = A_ADD_IMM(5, 5, R2_RESOURCE_TABLE_OFF & 0xFF0000u); b.pc += 4;
    *b.c++ = A_ADD_IMM(5, 5, R2_RESOURCE_TABLE_OFF & 0xFF00u);   b.pc += 4;
    *b.c++ = A_ADD_IMM(5, 5, R2_RESOURCE_TABLE_OFF & 0xFFu);     b.pc += 4;
    uint32_t find_loop = b.pc;
    *b.c++ = A_LDR(6, 5, 0);           b.pc += 4;   /* name pointer */
    *b.c++ = A_CMP_IMM(6, 0);          b.pc += 4;
    rom_emit_branch(&b, "i_find_end", 0x0A000000u);
    *b.c++ = A_MOV_REG(0, 4);          b.pc += 4;
    *b.c++ = A_MOV_REG(1, 6);          b.pc += 4;
    uint32_t find_cmp = b.pc;
    *b.c++ = A_LDRB_POST(2, 0, 1);     b.pc += 4;
    *b.c++ = A_LDRB_POST(3, 1, 1);     b.pc += 4;
    *b.c++ = A_CMP_IMM(2, 0);          b.pc += 4;
    rom_emit_branch(&b, "i_find_endcmp", 0x0A000000u);
    *b.c++ = A_ORR_IMM(2, 2, 0x20);    b.pc += 4;
    *b.c++ = A_ORR_IMM(3, 3, 0x20);    b.pc += 4;
    *b.c++ = A_CMP_R(2, 3);            b.pc += 4;
    rom_emit_branch(&b, "i_find_next", 0x1A000000u);
    *b.c++ = A_B(b.pc, find_cmp);        b.pc += 4;
    uint32_t find_endcmp_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "find_endcmp_pc", find_endcmp_pc);
    *b.c++ = A_CMP_IMM(3, 0);          b.pc += 4;
    rom_emit_branch(&b, "i_find_next2", 0x1A000000u);
    *b.c++ = A_MOV_IMM(9, 0x380);      b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 1);          b.pc += 4;
    *b.c++ = A_STR(0, 9, 0);           b.pc += 4;   /* canonical match marker */
    *b.c++ = A_LDR(9, 5, 4);           b.pc += 4;   /* start pointer */
    *b.c++ = A_STR(9, 7, 4);           b.pc += 4;
    *b.c++ = A_LDR(9, 5, 8);           b.pc += 4;   /* extent */
    *b.c++ = A_STR(9, 7, 8);           b.pc += 4;
    *b.c++ = A_MOV_IMM(9, 0);          b.pc += 4;
    *b.c++ = A_STR(9, 7, 12);          b.pc += 4;   /* position = 0 */
    *b.c++ = A_MOV_IMM(9, 0x314);      b.pc += 4;
    *b.c++ = A_LDR(0, 9, 0);           b.pc += 4;
    *b.c++ = A_ADD_IMM(0, 0, 1);       b.pc += 4;
    *b.c++ = A_STR(0, 9, 0);           b.pc += 4;   /* open-file count */
    *b.c++ = A_ADD_IMM(0, 8, 1);       b.pc += 4;   /* handle = slot + 1 */
    rom_emit_branch(&b, "i_find_done", 0xEA000000u);
    uint32_t find_next_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "find_next_pc", find_next_pc);
    *b.c++ = A_ADD_IMM(5, 5, 12);      b.pc += 4;
    *b.c++ = A_B(b.pc, find_loop);       b.pc += 4;
    uint32_t find_end_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "find_end_pc", find_end_pc);
    *b.c++ = A_MOV_IMM(9, 0);          b.pc += 4;
    *b.c++ = A_STR(9, 7, 0);           b.pc += 4;   /* release transient slot */
    *b.c++ = A_MOV_REG(0, 4);          b.pc += 4;   /* canonical name */
    rom_emit_branch(&b, "i_find_ov_call", 0xEB000000u);
    *b.c++ = A_CMP_IMM(0, 0);          b.pc += 4;
    rom_emit_branch(&b, "i_find_ov_miss", 0x0A000000u);
    *b.c++ = A_MOV_IMM(9, 0x3F0);      b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 1);          b.pc += 4;
    *b.c++ = A_STR(0, 9, 0);           b.pc += 4;   /* writable overlay found */
    rom_emit_branch(&b, "i_find_finish", 0xEA000000u);
    uint32_t find_ov_miss_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "find_ov_miss_pc", find_ov_miss_pc);
    *b.c++ = A_MOV_IMM(0, 1);          b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0x38); b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 20); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, 462144 & 0xFF0000u); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, 462144 & 0xFF00u); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, 462144 & 0xFFu); b.pc += 4;
    *b.c++ = A_BL(b.pc, raise_err_pc);   b.pc += 4;
    *b.c++ = A_MOV_IMM(9, 0x370);      b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 1);          b.pc += 4;
    *b.c++ = A_STR(0, 9, 0);           b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 0);          b.pc += 4;
    rom_emit_branch(&b, "i_find_miss_finish", 0xEA000000u);
    rom_patch_name(&b, "i_find_ov_miss", "find_ov_miss_pc");
    uint32_t find_close_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "find_close_pc", find_close_pc);
    *b.c++ = A_CMP_IMM(1, 1);          b.pc += 4;
    rom_emit_branch(&b, "i_close_low", 0xBA000000u);
    *b.c++ = A_CMP_IMM(1, 5);          b.pc += 4;
    rom_emit_branch(&b, "i_close_high", 0xAA000000u);
    *b.c++ = A_SUB_IMM(4, 1, 1);       b.pc += 4;
    *b.c++ = A_MOV_LSL(4, 4, 4);       b.pc += 4;
    *b.c++ = A_ADD_IMM(4, 4, 0x1400u); b.pc += 4;
    *b.c++ = A_MOV_IMM(5, 0);          b.pc += 4;
    *b.c++ = A_STR(5, 4, 0);           b.pc += 4;   /* free slot */
    *b.c++ = A_MOV_IMM(5, 0x314);      b.pc += 4;
    *b.c++ = A_LDR(6, 5, 0);           b.pc += 4;
    *b.c++ = A_SUB_IMM(6, 6, 1);       b.pc += 4;
    *b.c++ = A_STR(6, 5, 0);           b.pc += 4;   /* open count-- */
    *b.c++ = A_MOV_IMM(5, 0x358);      b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 1);          b.pc += 4;
    *b.c++ = A_STR(6, 5, 0);           b.pc += 4;   /* close marker */
    uint32_t find_close_bad_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "find_close_bad_pc", find_close_bad_pc);
    *b.c++ = A_MOV_IMM(0, 0);          b.pc += 4;
    rom_emit_branch(&b, "i_close_finish", 0xEA000000u);
    uint32_t find_finish_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "find_finish_pc", find_finish_pc);
    rom_emit_branch(&b, "i_find_epilogue", 0xEA000000u);
    rom_patch_name(&b, "i_find_miss_finish", "find_finish_pc");
    rom_patch_name(&b, "i_find_end", "find_end_pc");
    rom_patch_name(&b, "i_find_next", "find_next_pc");
    rom_patch_name(&b, "i_find_next2", "find_next_pc");
    rom_patch_name(&b, "i_find_endcmp", "find_endcmp_pc");
    rom_patch_name(&b, "i_find_done", "find_finish_pc");
    rom_patch_name(&b, "i_find_slot_free", "find_slot_free_pc");
    rom_patch_name(&b, "i_find_noslot", "find_finish_pc");
    rom_patch_name(&b, "i_find_close", "find_close_pc");
    rom_patch_name(&b, "i_close_low", "find_close_bad_pc");
    rom_patch_name(&b, "i_close_high", "find_close_bad_pc");
    rom_patch_name(&b, "i_close_finish", "find_finish_pc");

    /* OS_BGet: read one byte from the handle in r0. */
    uint32_t bget_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4;
    *b.c++ = A_CMP_IMM(0, 1);          b.pc += 4;
    rom_emit_branch(&b, "i_bget_bad0", 0xBA000000u);
    *b.c++ = A_CMP_IMM(0, 5);          b.pc += 4;
    rom_emit_branch(&b, "i_bget_bad1", 0xAA000000u);
    *b.c++ = A_SUB_IMM(4, 0, 1);       b.pc += 4;
    *b.c++ = A_MOV_LSL(4, 4, 4);       b.pc += 4;
    *b.c++ = A_ADD_IMM(4, 4, 0x1400u); b.pc += 4;
    *b.c++ = A_LDR(1, 4, 4);           b.pc += 4;   /* start */
    *b.c++ = A_LDR(2, 4, 12);          b.pc += 4;   /* position */
    *b.c++ = A_LDR(3, 4, 8);           b.pc += 4;   /* extent */
    *b.c++ = A_CMP_R(2, 3);            b.pc += 4;
    rom_emit_branch(&b, "i_bget_eof", 0xAA000000u);
    *b.c++ = A_ADD_REG(1, 1, 2);       b.pc += 4;
    *b.c++ = A_LDRB(0, 1, 0);          b.pc += 4;
    *b.c++ = A_ADD_IMM(2, 2, 1);       b.pc += 4;
    *b.c++ = A_STR(2, 4, 12);          b.pc += 4;   /* position++ */
    rom_emit_branch(&b, "i_bget_done", 0xEA000000u);
    uint32_t bget_eof_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "bget_eof_pc", bget_eof_pc);
    *b.c++ = A_MOV_IMM(0, 0);          b.pc += 4;
    rom_emit_branch(&b, "i_bget_finish", 0xEA000000u);
    uint32_t bget_bad_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "bget_bad_pc", bget_bad_pc);
    *b.c++ = A_MOV_IMM(0, 2);          b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0x38); b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 20); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, 0x70D60u & 0xFF0000u); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, 0x70D60u & 0xFF00u); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, 0x70D60u & 0xFFu); b.pc += 4;
    *b.c++ = A_BL(b.pc, raise_err_pc);   b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 0);          b.pc += 4;
    rom_emit_branch(&b, "i_bget_bad_finish", 0xEA000000u);
    uint32_t bget_finish_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "bget_finish_pc", bget_finish_pc);
    rom_patch_name(&b, "i_bget_bad_finish", "bget_finish_pc");
    rom_patch_name(&b, "i_bget_bad0", "bget_bad_pc");
    rom_patch_name(&b, "i_bget_bad1", "bget_bad_pc");
    rom_patch_name(&b, "i_bget_eof", "bget_eof_pc");
    rom_patch_name(&b, "i_bget_done", "bget_finish_pc");

    /* OS_CLI: walk module command tables, match the first word of the
     * command string, and call the command handler. */
    uint32_t cli_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4;
    *b.c++ = A_MOV_REG(4, 0);         b.pc += 4;   /* command string */
    /* *FREE and *MAP: report the on-disc free map directly. */
    *b.c++ = A_LDRB(0, 4, 0); b.pc += 4;
    *b.c++ = A_ORR_IMM(0, 0, 0x20); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0x66); b.pc += 4;
    rom_emit_branch(&b, "i_cli_t1", 0x1A000000u);
    *b.c++ = A_LDRB(0, 4, 1); b.pc += 4;
    *b.c++ = A_ORR_IMM(0, 0, 0x20); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0x72); b.pc += 4;
    rom_emit_branch(&b, "i_cli_t2", 0x1A000000u);
    *b.c++ = A_LDRB(0, 4, 2); b.pc += 4;
    *b.c++ = A_ORR_IMM(0, 0, 0x20); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0x65); b.pc += 4;
    rom_emit_branch(&b, "i_cli_t3", 0x1A000000u);
    *b.c++ = A_LDRB(0, 4, 3); b.pc += 4;
    *b.c++ = A_ORR_IMM(0, 0, 0x20); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0x65); b.pc += 4;
    rom_emit_branch(&b, "i_cli_t4", 0x1A000000u);
    *b.c++ = A_LDRB(0, 4, 4); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0); b.pc += 4;
    rom_emit_branch(&b, "i_cli_t5", 0x0A000000u);
    *b.c++ = A_CMP_IMM(0, 0x20); b.pc += 4;
    rom_emit_branch(&b, "i_cli_t6", 0x0A000000u);
    rom_emit_branch(&b, "i_cli_t7", 0xEA000000u);
    uint32_t cli_free_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "cli_free_pc", cli_free_pc);
    *b.c++ = A_MOV_IMM(0, 5); b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 29); b.pc += 4;
    *b.c++ = A_SWI(29); b.pc += 4;
    *b.c++ = A_MOV_IMM(5, 0x1B); b.pc += 4;
    *b.c++ = A_MOV_LSL(5, 5, 8); b.pc += 4;
    *b.c++ = A_ADD_IMM(5, 5, 0x90); b.pc += 4;
    *b.c++ = A_STR(0, 5, 0); b.pc += 4;
    *b.c++ = A_MOV_REG(0, 4); b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 1); b.pc += 4;
    *b.c++ = A_SWI(1); b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 3); b.pc += 4;
    *b.c++ = A_SWI(3); b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 1); b.pc += 4;
    rom_emit_branch(&b, "i_cli_t8", 0xEA000000u);
    uint32_t cli_try_map_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "cli_try_map_pc", cli_try_map_pc);
    *b.c++ = A_LDRB(0, 4, 0); b.pc += 4;
    *b.c++ = A_ORR_IMM(0, 0, 0x20); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0x6D); b.pc += 4;
    rom_emit_branch(&b, "i_cli_t9", 0x1A000000u);
    *b.c++ = A_LDRB(0, 4, 1); b.pc += 4;
    *b.c++ = A_ORR_IMM(0, 0, 0x20); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0x61); b.pc += 4;
    rom_emit_branch(&b, "i_cli_t10", 0x1A000000u);
    *b.c++ = A_LDRB(0, 4, 2); b.pc += 4;
    *b.c++ = A_ORR_IMM(0, 0, 0x20); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0x70); b.pc += 4;
    rom_emit_branch(&b, "i_cli_t11", 0x1A000000u);
    *b.c++ = A_LDRB(0, 4, 3); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0); b.pc += 4;
    rom_emit_branch(&b, "i_cli_t12", 0x0A000000u);
    *b.c++ = A_CMP_IMM(0, 0x20); b.pc += 4;
    rom_emit_branch(&b, "i_cli_t13", 0x0A000000u);
    rom_emit_branch(&b, "i_cli_t14", 0xEA000000u);
    uint32_t cli_map_hex8_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4;
    *b.c++ = A_STMDB(13, 0x4000u); b.pc += 4;   /* save lr only; r7 advances */
    /* emit 8 digits, shifts 28..0 */
    {
        const int shifts[8] = {28,24,20,16,12,8,4,0};
        for (int d = 0; d < 8; d++) {
            *b.c++ = A_LSR_IMM(2, 0, shifts[d]); b.pc += 4;
            *b.c++ = A_AND_IMM(2, 2, 0xF); b.pc += 4;
            *b.c++ = A_ADD_IMM(2, 2, '0'); b.pc += 4;
            *b.c++ = A_CMP_IMM(2, 0x3A); b.pc += 4;   /* '9'+1 */
            rom_emit_branch(&b, "i_h8", 0xBA000000u);
            *b.c++ = A_ADD_IMM(2, 2, 0x27); b.pc += 4; /* 'a'-'0'-10 = 0x27 */
            uint32_t h8_ok = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "h8_ok", h8_ok);
            *b.c++ = A_STRB_POST(2, 7, 1); b.pc += 4;
            rom_patch_name(&b, "i_h8", "h8_ok");
        }
    }
    *b.c++ = A_LDMIA(13, 0x4000u); b.pc += 4;
    *b.c++ = A_MOV_REG(15, 14); b.pc += 4;

    uint32_t cli_map_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "cli_map_pc", cli_map_pc);
    *b.c++ = A_MOV_IMM(0, 5); b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 29); b.pc += 4;
    *b.c++ = A_SWI(29); b.pc += 4;
    *b.c++ = A_MOV_IMM(5, 0x3E); b.pc += 4;
    *b.c++ = A_MOV_LSL(5, 5, 8); b.pc += 4;
    *b.c++ = A_LDRB(6, 5, 254); b.pc += 4;
    *b.c++ = A_MOV_IMM(7, 0x1B); b.pc += 4;
    *b.c++ = A_MOV_LSL(7, 7, 8); b.pc += 4;
    *b.c++ = A_ADD_IMM(7, 7, 0x90); b.pc += 4;
    *b.c++ = A_STR(6, 7, 4); b.pc += 4;
    *b.c++ = A_MOV_IMM(5, 0x3D); b.pc += 4;
    *b.c++ = A_MOV_LSL(5, 5, 8); b.pc += 4;
    *b.c++ = A_LDRB(6, 5, 0); b.pc += 4;
    *b.c++ = A_LDRB(0, 5, 1); b.pc += 4;
    *b.c++ = A_MOV_LSL(0, 0, 8); b.pc += 4;
    *b.c++ = A_ORR_REG(6, 6, 0); b.pc += 4;
    *b.c++ = A_LDRB(0, 5, 2); b.pc += 4;
    *b.c++ = A_MOV_LSL(0, 0, 16); b.pc += 4;
    *b.c++ = A_ORR_REG(6, 6, 0); b.pc += 4;
    *b.c++ = A_STR(6, 7, 8); b.pc += 4;
    *b.c++ = A_MOV_IMM(5, 0x3E); b.pc += 4;
    *b.c++ = A_MOV_LSL(5, 5, 8); b.pc += 4;
    *b.c++ = A_LDRB(6, 5, 0); b.pc += 4;
    *b.c++ = A_LDRB(0, 5, 1); b.pc += 4;
    *b.c++ = A_MOV_LSL(0, 0, 8); b.pc += 4;
    *b.c++ = A_ORR_REG(6, 6, 0); b.pc += 4;
    *b.c++ = A_LDRB(0, 5, 2); b.pc += 4;
    *b.c++ = A_MOV_LSL(0, 0, 16); b.pc += 4;
    *b.c++ = A_ORR_REG(6, 6, 0); b.pc += 4;
    *b.c++ = A_STR(6, 7, 12); b.pc += 4;
    /* ---- textual fragment list (hex) appended to scratch 0x1CF0 ---- */
    *b.c++ = A_MOV_IMM(5, 0x1C); b.pc += 4;
    *b.c++ = A_MOV_LSL(5, 5, 8); b.pc += 4;
    *b.c++ = A_ADD_IMM(5, 5, 0xF0); b.pc += 4;   /* 0x1CF0 list base */
    *b.c++ = A_MOV_REG(7, 5); b.pc += 4;         /* write cursor */
    *b.c++ = A_MOV_IMM(5, 0x3E); b.pc += 4;
    *b.c++ = A_MOV_LSL(5, 5, 8); b.pc += 4;      /* 0x3E00 lengths */
    *b.c++ = A_LDRB(6, 5, 254); b.pc += 4;       /* FreeEnd */
    *b.c++ = A_MOV_IMM(8, 0); b.pc += 4;         /* offset */
    *b.c++ = A_MOV_IMM(9, 0x3D); b.pc += 4;
    *b.c++ = A_MOV_LSL(9, 9, 8); b.pc += 4;      /* 0x3D00 starts */
    uint32_t cli_map_frag = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4;
    *b.c++ = A_CMP_R(8, 6); b.pc += 4;
    rom_emit_branch(&b, "i_cli_mf_done", 0xAA000000u);
    /* print "S" + 8 hex + " " + "L" + 8 hex + "\n" */
    *b.c++ = A_MOV_IMM(0, 'S'); b.pc += 4;
    *b.c++ = A_STRB_POST(0, 7, 1); b.pc += 4;
    /* start sector -> emit 8 hex digits */
    *b.c++ = A_ADD_REG(3, 9, 8); b.pc += 4;
    *b.c++ = A_LDRB(0, 3, 0); b.pc += 4;
    *b.c++ = A_LDRB(1, 3, 1); b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 8); b.pc += 4;
    *b.c++ = A_ORR_REG(0, 0, 1); b.pc += 4;
    *b.c++ = A_LDRB(1, 3, 2); b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 16); b.pc += 4;
    *b.c++ = A_ORR_REG(0, 0, 1); b.pc += 4;
    *b.c++ = A_BL(b.pc, cli_map_hex8_pc); b.pc += 4;
    *b.c++ = A_MOV_IMM(0, ' '); b.pc += 4;
    *b.c++ = A_STRB_POST(0, 7, 1); b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 'L'); b.pc += 4;
    *b.c++ = A_STRB_POST(0, 7, 1); b.pc += 4;
    *b.c++ = A_ADD_REG(3, 5, 8); b.pc += 4;
    *b.c++ = A_LDRB(0, 3, 0); b.pc += 4;
    *b.c++ = A_LDRB(1, 3, 1); b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 8); b.pc += 4;
    *b.c++ = A_ORR_REG(0, 0, 1); b.pc += 4;
    *b.c++ = A_LDRB(1, 3, 2); b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 16); b.pc += 4;
    *b.c++ = A_ORR_REG(0, 0, 1); b.pc += 4;
    *b.c++ = A_BL(b.pc, cli_map_hex8_pc); b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 0x0A); b.pc += 4;
    *b.c++ = A_STRB_POST(0, 7, 1); b.pc += 4;
    *b.c++ = A_ADD_IMM(8, 8, 3); b.pc += 4;
    *b.c++ = A_B(b.pc, cli_map_frag); b.pc += 4;
    uint32_t cli_map_list_done = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "cli_map_list_done", cli_map_list_done);
    rom_patch_name(&b, "i_cli_mf_done", "cli_map_list_done");
    /* save list length, NUL-terminate, print via OS_WriteN */
    *b.c++ = A_MOV_IMM(0, 0); b.pc += 4;
    *b.c++ = A_STRB_POST(0, 7, 1); b.pc += 4;
    *b.c++ = A_MOV_IMM(3, 0x1C); b.pc += 4;
    *b.c++ = A_MOV_LSL(3, 3, 8); b.pc += 4;
    *b.c++ = A_ADD_IMM(3, 3, 0xF0); b.pc += 4;
    *b.c++ = A_SUB_REG(1, 7, 3); b.pc += 4;
    *b.c++ = A_SUB_IMM(1, 1, 1); b.pc += 4;     /* exclude NUL */
    *b.c++ = A_MOV_REG(0, 3); b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 0x46); b.pc += 4;
    *b.c++ = A_SWI(0x46); b.pc += 4;
    *b.c++ = A_MOV_REG(0, 4); b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 1); b.pc += 4;
    *b.c++ = A_SWI(1); b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 3); b.pc += 4;
    *b.c++ = A_SWI(3); b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 1); b.pc += 4;
    rom_emit_branch(&b, "i_cli_t15", 0xEA000000u);
    uint32_t cli_try_ex_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "cli_try_ex_pc", cli_try_ex_pc);
    *b.c++ = A_LDRB(0, 4, 0);         b.pc += 4;
    *b.c++ = A_ORR_IMM(0, 0, 0x20);   b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0x65);      b.pc += 4;   /* 'e' */
    rom_emit_branch(&b, "i_cli_e1", 0x1A000000u);
    *b.c++ = A_LDRB(0, 4, 1);         b.pc += 4;
    *b.c++ = A_ORR_IMM(0, 0, 0x20);   b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0x78);      b.pc += 4;   /* 'x' */
    rom_emit_branch(&b, "i_cli_e2", 0x1A000000u);
    *b.c++ = A_LDRB(0, 4, 2);         b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0);         b.pc += 4;
    rom_emit_branch(&b, "i_cli_e3", 0x0A000000u);
    *b.c++ = A_CMP_IMM(0, 0x20);      b.pc += 4;
    rom_emit_branch(&b, "i_cli_e4", 0x0A000000u);
    rom_emit_branch(&b, "i_cli_e5", 0xEA000000u);
    uint32_t cli_try_rename_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "cli_try_rename_pc", cli_try_rename_pc);
    *b.c++ = A_LDRB(0, 4, 0); b.pc += 4;
    *b.c++ = A_ORR_IMM(0, 0, 0x20); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0x72); b.pc += 4;
    rom_emit_branch(&b, "i_cli_rnm_0", 0x1A000000u);
    *b.c++ = A_LDRB(0, 4, 1); b.pc += 4;
    *b.c++ = A_ORR_IMM(0, 0, 0x20); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0x65); b.pc += 4;
    rom_emit_branch(&b, "i_cli_rnm_1", 0x1A000000u);
    *b.c++ = A_LDRB(0, 4, 2); b.pc += 4;
    *b.c++ = A_ORR_IMM(0, 0, 0x20); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0x6E); b.pc += 4;
    rom_emit_branch(&b, "i_cli_rnm_2", 0x1A000000u);
    *b.c++ = A_LDRB(0, 4, 3); b.pc += 4;
    *b.c++ = A_ORR_IMM(0, 0, 0x20); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0x61); b.pc += 4;
    rom_emit_branch(&b, "i_cli_rnm_3", 0x1A000000u);
    *b.c++ = A_LDRB(0, 4, 4); b.pc += 4;
    *b.c++ = A_ORR_IMM(0, 0, 0x20); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0x6D); b.pc += 4;
    rom_emit_branch(&b, "i_cli_rnm_4", 0x1A000000u);
    *b.c++ = A_LDRB(0, 4, 5); b.pc += 4;
    *b.c++ = A_ORR_IMM(0, 0, 0x20); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0x65); b.pc += 4;
    rom_emit_branch(&b, "i_cli_rnm_5", 0x1A000000u);
    *b.c++ = A_LDRB(0, 4, 6); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0x20); b.pc += 4;
    rom_emit_branch(&b, "i_cli_rnm_sp", 0x1A000000u);
    *b.c++ = A_MOV_REG(5, 4); b.pc += 4;
    *b.c++ = A_ADD_IMM(5, 5, 6); b.pc += 4;
    uint32_t cli_rnm_s1 = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4;
    *b.c++ = A_LDRB(0, 5, 0); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0x20); b.pc += 4;
    rom_emit_branch(&b, "i_cli_rnm_s1", 0x1A000000u);
    *b.c++ = A_ADD_IMM(5, 5, 1); b.pc += 4;
    *b.c++ = A_B(b.pc, cli_rnm_s1); b.pc += 4;
    uint32_t cli_rnm_old = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "cli_rnm_old", cli_rnm_old);
    *b.c++ = A_MOV_IMM(6, 0x1D); b.pc += 4;
    *b.c++ = A_MOV_LSL(6, 6, 8); b.pc += 4;
    *b.c++ = A_MOV_IMM(7, 0); b.pc += 4;
    uint32_t cli_rnm_c1 = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4;
    *b.c++ = A_LDRB_POST(0, 5, 1); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0); b.pc += 4;
    rom_emit_branch(&b, "i_cli_rnm_c1n", 0x0A000000u);
    *b.c++ = A_CMP_IMM(0, 0x20); b.pc += 4;
    rom_emit_branch(&b, "i_cli_rnm_c1s", 0x0A000000u);
    *b.c++ = A_CMP_IMM(7, 10); b.pc += 4;
    rom_emit_branch(&b, "i_cli_rnm_c1f", 0xAA000000u);
    *b.c++ = A_STRB_POST(0, 6, 1); b.pc += 4;
    *b.c++ = A_ADD_IMM(7, 7, 1); b.pc += 4;
    *b.c++ = A_B(b.pc, cli_rnm_c1); b.pc += 4;
    uint32_t cli_rnm_c1e = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "cli_rnm_c1e", cli_rnm_c1e);
    *b.c++ = A_MOV_IMM(8, 0); b.pc += 4;
    *b.c++ = A_STRB(8, 6, 0); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0); b.pc += 4;
    rom_emit_branch(&b, "i_cli_rnm_nonew", 0x0A000000u);
    uint32_t cli_rnm_s2 = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4;
    *b.c++ = A_LDRB(0, 5, 0); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0); b.pc += 4;
    rom_emit_branch(&b, "i_cli_rnm_s2e", 0x0A000000u);
    *b.c++ = A_CMP_IMM(0, 0x20); b.pc += 4;
    rom_emit_branch(&b, "i_cli_rnm_s2s", 0x1A000000u);
    *b.c++ = A_ADD_IMM(5, 5, 1); b.pc += 4;
    *b.c++ = A_B(b.pc, cli_rnm_s2); b.pc += 4;
    uint32_t cli_rnm_new = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "cli_rnm_new", cli_rnm_new);
    *b.c++ = A_MOV_IMM(6, 0x1D); b.pc += 4;
    *b.c++ = A_MOV_LSL(6, 6, 8); b.pc += 4;
    *b.c++ = A_ADD_IMM(6, 6, 0x40); b.pc += 4;
    *b.c++ = A_MOV_IMM(7, 0); b.pc += 4;
    uint32_t cli_rnm_c2 = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4;
    *b.c++ = A_LDRB_POST(0, 5, 1); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0); b.pc += 4;
    rom_emit_branch(&b, "i_cli_rnm_c2n", 0x0A000000u);
    *b.c++ = A_CMP_IMM(0, 0x20); b.pc += 4;
    rom_emit_branch(&b, "i_cli_rnm_c2s", 0x0A000000u);
    *b.c++ = A_CMP_IMM(7, 10); b.pc += 4;
    rom_emit_branch(&b, "i_cli_rnm_c2f", 0xAA000000u);
    *b.c++ = A_STRB_POST(0, 6, 1); b.pc += 4;
    *b.c++ = A_ADD_IMM(7, 7, 1); b.pc += 4;
    *b.c++ = A_B(b.pc, cli_rnm_c2); b.pc += 4;
    uint32_t cli_rnm_c2e = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "cli_rnm_c2e", cli_rnm_c2e);
    *b.c++ = A_MOV_IMM(8, 0); b.pc += 4;
    *b.c++ = A_STRB(8, 6, 0); b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0x1D); b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 8); b.pc += 4;
    *b.c++ = A_MOV_IMM(2, 0x1D); b.pc += 4;
    *b.c++ = A_MOV_LSL(2, 2, 8); b.pc += 4;
    *b.c++ = A_ADD_IMM(2, 2, 0x40); b.pc += 4;
    rom_emit_branch(&b, "i_cli_rnm_call", 0xEB000000u);
    *b.c++ = A_MOV_IMM(0, 1); b.pc += 4;
    rom_emit_branch(&b, "i_cli_rnm_done", 0xEA000000u);
    uint32_t cli_try_compact_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4;
    *b.c++ = A_LDRB(0, 4, 0); b.pc += 4;
    *b.c++ = A_ORR_IMM(0, 0, 0x20); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0x63); b.pc += 4;
    rom_emit_branch(&b, "i_cli_cmp_0", 0x1A000000u);
    *b.c++ = A_LDRB(0, 4, 1); b.pc += 4;
    *b.c++ = A_ORR_IMM(0, 0, 0x20); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0x6F); b.pc += 4;
    rom_emit_branch(&b, "i_cli_cmp_1", 0x1A000000u);
    *b.c++ = A_LDRB(0, 4, 2); b.pc += 4;
    *b.c++ = A_ORR_IMM(0, 0, 0x20); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0x6D); b.pc += 4;
    rom_emit_branch(&b, "i_cli_cmp_2", 0x1A000000u);
    *b.c++ = A_LDRB(0, 4, 3); b.pc += 4;
    *b.c++ = A_ORR_IMM(0, 0, 0x20); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0x70); b.pc += 4;
    rom_emit_branch(&b, "i_cli_cmp_3", 0x1A000000u);
    *b.c++ = A_LDRB(0, 4, 4); b.pc += 4;
    *b.c++ = A_ORR_IMM(0, 0, 0x20); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0x61); b.pc += 4;
    rom_emit_branch(&b, "i_cli_cmp_4", 0x1A000000u);
    *b.c++ = A_LDRB(0, 4, 5); b.pc += 4;
    *b.c++ = A_ORR_IMM(0, 0, 0x20); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0x63); b.pc += 4;
    rom_emit_branch(&b, "i_cli_cmp_5", 0x1A000000u);
    *b.c++ = A_LDRB(0, 4, 6); b.pc += 4;
    *b.c++ = A_ORR_IMM(0, 0, 0x20); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0x74); b.pc += 4;
    rom_emit_branch(&b, "i_cli_cmp_6", 0x1A000000u);
    *b.c++ = A_LDRB(0, 4, 7); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0); b.pc += 4;
    rom_emit_branch(&b, "i_cli_cmp_7", 0x0A000000u);
    *b.c++ = A_CMP_IMM(0, 0x20); b.pc += 4;
    rom_emit_branch(&b, "i_cli_cmp_8", 0x1A000000u);
    uint32_t cli_compact_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4;
    *b.c++ = A_MOV_IMM(5, 0xBE); b.pc += 4;
    *b.c++ = A_MOV_LSL(5, 5, 4); b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0); b.pc += 4;
    *b.c++ = A_STR(6, 5, 0); b.pc += 4;
    BL_FWD(adfs_map_compact_pc);
    *b.c++ = A_MOV_IMM(5, 0xBE); b.pc += 4;
    *b.c++ = A_MOV_LSL(5, 5, 4); b.pc += 4;
    *b.c++ = A_STR(0, 5, 4); b.pc += 4;       /* 0xBE4 moved */
    *b.c++ = A_MOV_IMM(0, 1); b.pc += 4;
    rom_emit_branch(&b, "i_cli_cmp_done", 0xEA000000u);
    /* *DIR name: set current directory (scratch CSDSEC 0x1F90). */
    uint32_t cli_try_dir_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4;
    *b.c++ = A_LDRB(0, 4, 0); b.pc += 4;
    *b.c++ = A_ORR_IMM(0, 0, 0x20); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0x64); b.pc += 4;   /* 'd' */
    rom_emit_branch(&b, "i_cli_dir_0", 0x1A000000u);
    *b.c++ = A_LDRB(0, 4, 1); b.pc += 4;
    *b.c++ = A_ORR_IMM(0, 0, 0x20); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0x69); b.pc += 4;   /* 'i' */
    rom_emit_branch(&b, "i_cli_dir_1", 0x1A000000u);
    *b.c++ = A_LDRB(0, 4, 2); b.pc += 4;
    *b.c++ = A_ORR_IMM(0, 0, 0x20); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0x72); b.pc += 4;   /* 'r' */
    rom_emit_branch(&b, "i_cli_dir_2", 0x1A000000u);
    *b.c++ = A_LDRB(0, 4, 3); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0x20); b.pc += 4;
    rom_emit_branch(&b, "i_cli_dir_3", 0x1A000000u);
    *b.c++ = A_ADD_IMM(1, 4, 4); b.pc += 4;    /* name at r4+4 */
    /* *DIR $: bare root selects sector 2 directly. */
    *b.c++ = A_LDRB(0, 1, 0); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0x24); b.pc += 4;    /* '$' */
    rom_emit_branch(&b, "i_cli_dir_root0", 0x1A000000u);
    *b.c++ = A_LDRB(0, 1, 1); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0); b.pc += 4;
    rom_emit_branch(&b, "i_cli_dir_root1", 0x1A000000u);
    *b.c++ = A_MOV_IMM(6, 0x1F); b.pc += 4;
    *b.c++ = A_MOV_LSL(6, 6, 8); b.pc += 4;
    *b.c++ = A_ADD_IMM(6, 6, 0x90); b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 2); b.pc += 4;
    *b.c++ = A_STR(0, 6, 0); b.pc += 4;        /* CSDSEC = root */
    *b.c++ = A_MOV_IMM(0, 1); b.pc += 4;
    rom_emit_branch(&b, "i_cli_dir_root_done", 0xEA000000u);
    /* named directory: resolve. */
    BL_FWD(adfs_resolve_pc);
    *b.c++ = A_CMP_IMM(0, 0); b.pc += 4;
    rom_emit_branch(&b, "i_cli_dir_fail", 0x0A000000u);
    /* adfs_resolve returns the object sector in r5. */
    *b.c++ = A_MOV_IMM(6, 0x1F); b.pc += 4;
    *b.c++ = A_MOV_LSL(6, 6, 8); b.pc += 4;
    *b.c++ = A_ADD_IMM(6, 6, 0x90); b.pc += 4;
    *b.c++ = A_STR(5, 6, 0); b.pc += 4;        /* CSDSEC */
    *b.c++ = A_MOV_IMM(0, 1); b.pc += 4;
    rom_emit_branch(&b, "i_cli_dir_done", 0xEA000000u);
    /* *LIB name: set library directory (scratch LIBSEC 0x1FB0). */
    uint32_t cli_try_lib_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4;
    *b.c++ = A_LDRB(0, 4, 0); b.pc += 4;
    *b.c++ = A_ORR_IMM(0, 0, 0x20); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0x6C); b.pc += 4;   /* 'l' */
    rom_emit_branch(&b, "i_cli_lib_0", 0x1A000000u);
    *b.c++ = A_LDRB(0, 4, 1); b.pc += 4;
    *b.c++ = A_ORR_IMM(0, 0, 0x20); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0x69); b.pc += 4;   /* 'i' */
    rom_emit_branch(&b, "i_cli_lib_1", 0x1A000000u);
    *b.c++ = A_LDRB(0, 4, 2); b.pc += 4;
    *b.c++ = A_ORR_IMM(0, 0, 0x20); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0x62); b.pc += 4;   /* 'b' */
    rom_emit_branch(&b, "i_cli_lib_2", 0x1A000000u);
    *b.c++ = A_LDRB(0, 4, 3); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0x20); b.pc += 4;
    rom_emit_branch(&b, "i_cli_lib_sp", 0x1A000000u);
    /* name starts at r4+4 */
    *b.c++ = A_MOV_IMM(1, 0); b.pc += 4;     /* placeholder */
    *b.c++ = A_ADD_IMM(1, 4, 4); b.pc += 4;  /* r1 = name */
    /* *LIB $: bare root selects sector 2 directly. */
    *b.c++ = A_LDRB(0, 1, 0); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0x24); b.pc += 4;    /* '$' */
    rom_emit_branch(&b, "i_cli_lib_root0", 0x1A000000u);
    *b.c++ = A_LDRB(0, 1, 1); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0); b.pc += 4;
    rom_emit_branch(&b, "i_cli_lib_root1", 0x1A000000u);
    *b.c++ = A_MOV_IMM(6, 0x1F); b.pc += 4;
    *b.c++ = A_MOV_LSL(6, 6, 8); b.pc += 4;
    *b.c++ = A_ADD_IMM(6, 6, 0xB0); b.pc += 4;   /* 0x1FB0 LIBSEC */
    *b.c++ = A_MOV_IMM(0, 2); b.pc += 4;
    *b.c++ = A_STR(0, 6, 0); b.pc += 4;        /* LIBSEC = root */
    *b.c++ = A_MOV_IMM(0, 1); b.pc += 4;
    rom_emit_branch(&b, "i_cli_lib_root_done", 0xEA000000u);
    /* named directory: resolve. */
    BL_FWD(adfs_resolve_pc);
    *b.c++ = A_CMP_IMM(0, 0); b.pc += 4;
    rom_emit_branch(&b, "i_cli_lib_fail", 0x0A000000u);
    /* adfs_resolve returns the object sector in r5. */
    *b.c++ = A_MOV_IMM(6, 0x1F); b.pc += 4;
    *b.c++ = A_MOV_LSL(6, 6, 8); b.pc += 4;
    *b.c++ = A_ADD_IMM(6, 6, 0xB0); b.pc += 4;   /* 0x1FB0 LIBSEC */
    *b.c++ = A_STR(5, 6, 0); b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 1); b.pc += 4;
    rom_emit_branch(&b, "i_cli_lib_done", 0xEA000000u);
    uint32_t cli_lib_fail = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4;
    *b.c++ = A_MOV_IMM(0, 0); b.pc += 4;
    rom_emit_branch(&b, "i_cli_lib_done2", 0xEA000000u);
    uint32_t cli_try_cdir_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "cli_try_cdir_pc", cli_try_cdir_pc);
    *b.c++ = A_MOV_IMM(6, 0x1E); b.pc += 4;
    *b.c++ = A_MOV_LSL(6, 6, 8); b.pc += 4;
    *b.c++ = A_ADD_IMM(6, 6, 0x70); b.pc += 4;
    *b.c++ = A_STR(4, 6, 0); b.pc += 4;
    *b.c++ = A_LDRB(0, 4, 0); b.pc += 4;
    *b.c++ = A_ORR_IMM(0, 0, 0x20); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0x63); b.pc += 4;
    rom_emit_branch(&b, "i_cli_cdir_0", 0x1A000000u);
    *b.c++ = A_LDRB(0, 4, 1); b.pc += 4;
    *b.c++ = A_ORR_IMM(0, 0, 0x20); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0x64); b.pc += 4;
    rom_emit_branch(&b, "i_cli_cdir_1", 0x1A000000u);
    *b.c++ = A_LDRB(0, 4, 2); b.pc += 4;
    *b.c++ = A_ORR_IMM(0, 0, 0x20); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0x69); b.pc += 4;
    rom_emit_branch(&b, "i_cli_cdir_2", 0x1A000000u);
    *b.c++ = A_LDRB(0, 4, 3); b.pc += 4;
    *b.c++ = A_ORR_IMM(0, 0, 0x20); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0x72); b.pc += 4;
    rom_emit_branch(&b, "i_cli_cdir_3", 0x1A000000u);
    *b.c++ = A_LDRB(0, 4, 4); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0x20); b.pc += 4;
    rom_emit_branch(&b, "i_cli_cdir_sp", 0x1A000000u);
    *b.c++ = A_MOV_REG(5, 4); b.pc += 4;
    *b.c++ = A_ADD_IMM(5, 5, 4); b.pc += 4;
    uint32_t cli_cdir_s = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4;
    *b.c++ = A_LDRB(0, 5, 0); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0x20); b.pc += 4;
    rom_emit_branch(&b, "i_cli_cdir_s", 0x1A000000u);
    *b.c++ = A_ADD_IMM(5, 5, 1); b.pc += 4;
    *b.c++ = A_B(b.pc, cli_cdir_s); b.pc += 4;
    uint32_t cli_cdir_cp = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "cli_cdir_cp", cli_cdir_cp);
    *b.c++ = A_MOV_IMM(6, 0x1D); b.pc += 4;
    *b.c++ = A_MOV_LSL(6, 6, 8); b.pc += 4;
    *b.c++ = A_ADD_IMM(6, 6, 0x80); b.pc += 4;
    *b.c++ = A_MOV_IMM(7, 0); b.pc += 4;
    *b.c++ = A_LDRB_POST(0, 5, 1); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0); b.pc += 4;
    rom_emit_branch(&b, "i_cli_cdir_cpn", 0x0A000000u);
    *b.c++ = A_CMP_IMM(0, 0x20); b.pc += 4;
    rom_emit_branch(&b, "i_cli_cdir_cps", 0x0A000000u);
    *b.c++ = A_CMP_IMM(7, 10); b.pc += 4;
    rom_emit_branch(&b, "i_cli_cdir_cpf", 0xAA000000u);
    *b.c++ = A_STRB_POST(0, 6, 1); b.pc += 4;
    *b.c++ = A_ADD_IMM(7, 7, 1); b.pc += 4;
    *b.c++ = A_B(b.pc, cli_cdir_cp + 16u); b.pc += 4;
    uint32_t cli_cdir_cpe = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "cli_cdir_cpe", cli_cdir_cpe);
    *b.c++ = A_MOV_IMM(8, 0); b.pc += 4;
    *b.c++ = A_STRB(8, 6, 0); b.pc += 4;
    *b.c++ = A_CMP_IMM(7, 0); b.pc += 4;
    rom_emit_branch(&b, "i_cli_cdir_empty", 0x0A000000u);
    *b.c++ = A_MOV_IMM(1, 0x1D); b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 8); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, 0x80); b.pc += 4;
    rom_emit_branch(&b, "i_cli_cdir_call", 0xEB000000u);
    *b.c++ = A_MOV_IMM(0, 1); b.pc += 4;
    rom_emit_branch(&b, "i_cli_cdir_done", 0xEA000000u);

    uint32_t cli_try_rmv_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "cli_try_rmv_pc", cli_try_rmv_pc);
    *b.c++ = A_LDRB(0, 4, 0); b.pc += 4;
    *b.c++ = A_ORR_IMM(0, 0, 0x20); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0x72); b.pc += 4;
    rom_emit_branch(&b, "i_cli_rmv_0", 0x1A000000u);
    *b.c++ = A_LDRB(0, 4, 1); b.pc += 4;
    *b.c++ = A_ORR_IMM(0, 0, 0x20); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0x65); b.pc += 4;
    rom_emit_branch(&b, "i_cli_rmv_1", 0x1A000000u);
    *b.c++ = A_LDRB(0, 4, 2); b.pc += 4;
    *b.c++ = A_ORR_IMM(0, 0, 0x20); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0x6D); b.pc += 4;
    rom_emit_branch(&b, "i_cli_rmv_2", 0x1A000000u);
    *b.c++ = A_LDRB(0, 4, 3); b.pc += 4;
    *b.c++ = A_ORR_IMM(0, 0, 0x20); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0x6F); b.pc += 4;
    rom_emit_branch(&b, "i_cli_rmv_3", 0x1A000000u);
    *b.c++ = A_LDRB(0, 4, 4); b.pc += 4;
    *b.c++ = A_ORR_IMM(0, 0, 0x20); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0x76); b.pc += 4;
    rom_emit_branch(&b, "i_cli_rmv_4", 0x1A000000u);
    *b.c++ = A_LDRB(0, 4, 5); b.pc += 4;
    *b.c++ = A_ORR_IMM(0, 0, 0x20); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0x65); b.pc += 4;
    rom_emit_branch(&b, "i_cli_rmv_5", 0x1A000000u);
    *b.c++ = A_LDRB(0, 4, 6); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0x20); b.pc += 4;
    rom_emit_branch(&b, "i_cli_rmv_sp", 0x1A000000u);
    *b.c++ = A_MOV_REG(5, 4); b.pc += 4;
    *b.c++ = A_ADD_IMM(5, 5, 6); b.pc += 4;
    uint32_t cli_rmv_s = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4;
    *b.c++ = A_LDRB(0, 5, 0); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0x20); b.pc += 4;
    rom_emit_branch(&b, "i_cli_rmv_s", 0x1A000000u);
    *b.c++ = A_ADD_IMM(5, 5, 1); b.pc += 4;
    *b.c++ = A_B(b.pc, cli_rmv_s); b.pc += 4;
    uint32_t cli_rmv_cp = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "cli_rmv_cp", cli_rmv_cp);
    *b.c++ = A_MOV_IMM(6, 0x1D); b.pc += 4;
    *b.c++ = A_MOV_LSL(6, 6, 8); b.pc += 4;
    *b.c++ = A_ADD_IMM(6, 6, 0xA0); b.pc += 4;
    *b.c++ = A_MOV_IMM(7, 0); b.pc += 4;
    *b.c++ = A_LDRB_POST(0, 5, 1); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0); b.pc += 4;
    rom_emit_branch(&b, "i_cli_rmv_cpn", 0x0A000000u);
    *b.c++ = A_CMP_IMM(0, 0x20); b.pc += 4;
    rom_emit_branch(&b, "i_cli_rmv_cps", 0x0A000000u);
    *b.c++ = A_CMP_IMM(7, 10); b.pc += 4;
    rom_emit_branch(&b, "i_cli_rmv_cpf", 0xAA000000u);
    *b.c++ = A_STRB_POST(0, 6, 1); b.pc += 4;
    *b.c++ = A_ADD_IMM(7, 7, 1); b.pc += 4;
    *b.c++ = A_B(b.pc, cli_rmv_cp + 16u); b.pc += 4;
    uint32_t cli_rmv_cpe = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "cli_rmv_cpe", cli_rmv_cpe);
    *b.c++ = A_MOV_IMM(8, 0); b.pc += 4;
    *b.c++ = A_STRB(8, 6, 0); b.pc += 4;
    *b.c++ = A_CMP_IMM(7, 0); b.pc += 4;
    rom_emit_branch(&b, "i_cli_rmv_empty", 0x0A000000u);
    *b.c++ = A_MOV_IMM(1, 0x1D); b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 8); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, 0xA0); b.pc += 4;
    rom_emit_branch(&b, "i_cli_rmv_call", 0xEB000000u);
    *b.c++ = A_MOV_IMM(0, 1); b.pc += 4;
    rom_emit_branch(&b, "i_cli_rmv_done", 0xEA000000u);

    uint32_t cli_try_fx_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "cli_try_fx_pc", cli_try_fx_pc);
    *b.c++ = A_LDRB(0, 4, 0); b.pc += 4;
    *b.c++ = A_ORR_IMM(0, 0, 0x20); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0x66); b.pc += 4;
    rom_emit_branch(&b, "ifx_fx_fail_12", 0x1A000000u);
    *b.c++ = A_LDRB(0, 4, 1); b.pc += 4;
    *b.c++ = A_ORR_IMM(0, 0, 0x20); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0x78); b.pc += 4;
    rom_emit_branch(&b, "ifx_fx_fail_28", 0x1A000000u);
    *b.c++ = A_LDRB(0, 4, 2); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0x20); b.pc += 4;
    rom_emit_branch(&b, "ifx_fx_fail_40", 0x1A000000u);
    *b.c++ = A_MOV_REG(5, 4); b.pc += 4;
    *b.c++ = A_ADD_IMM(5, 5, 2); b.pc += 4;
    uint32_t fx_skip = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "fx_skip", fx_skip);
    *b.c++ = A_LDRB(0, 5, 0); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0x20); b.pc += 4;
    rom_emit_branch(&b, "ifx_fx_reason_60", 0x1A000000u);
    *b.c++ = A_ADD_IMM(5, 5, 1); b.pc += 4;
    rom_emit_branch(&b, "ifx_fx_skip_68", 0xEA000000u);
    uint32_t fx_reason = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "fx_reason", fx_reason);
    *b.c++ = A_CMP_IMM(0, 0x30); b.pc += 4;
    rom_emit_branch(&b, "ifx_fx_amp_76", 0xBA000000u);
    *b.c++ = A_CMP_IMM(0, 0x39); b.pc += 4;
    rom_emit_branch(&b, "ifx_fx_rok_84", 0xDA000000u);
    rom_emit_branch(&b, "ifx_fx_fail_88", 0xEA000000u);
    uint32_t fx_amp = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "fx_amp", fx_amp);
    *b.c++ = A_CMP_IMM(0, 0x26); b.pc += 4;
    rom_emit_branch(&b, "ifx_fx_fail_96", 0x1A000000u);
    uint32_t fx_rok = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "fx_rok", fx_rok);
    *b.c++ = A_MOV_IMM(0, 10); b.pc += 4;
    *b.c++ = A_MOV_REG(1, 5); b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 21); b.pc += 4;
    *b.c++ = A_SWI(21); b.pc += 4;
    *b.c++ = A_MOV_REG(6, 2); b.pc += 4;
    *b.c++ = A_MOV_REG(5, 1); b.pc += 4;
    *b.c++ = A_MOV_IMM(7, 0); b.pc += 4;
    *b.c++ = A_LDRB(0, 5, 0); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0); b.pc += 4;
    rom_emit_branch(&b, "ifx_fx_call_136", 0x0A000000u);
    *b.c++ = A_CMP_IMM(0, 0x0D); b.pc += 4;
    rom_emit_branch(&b, "ifx_fx_call_144", 0x0A000000u);
    uint32_t fx_sep = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "fx_sep", fx_sep);
    *b.c++ = A_LDRB(0, 5, 0); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0x20); b.pc += 4;
    rom_emit_branch(&b, "ifx_fx_sepa_156", 0x0A000000u);
    *b.c++ = A_CMP_IMM(0, 0x2C); b.pc += 4;
    rom_emit_branch(&b, "ifx_fx_sepa_164", 0x0A000000u);
    rom_emit_branch(&b, "ifx_fx_arg_168", 0xEA000000u);
    uint32_t fx_sepa = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "fx_sepa", fx_sepa);
    *b.c++ = A_ADD_IMM(5, 5, 1); b.pc += 4;
    rom_emit_branch(&b, "ifx_fx_sep_176", 0xEA000000u);
    uint32_t fx_arg = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "fx_arg", fx_arg);
    *b.c++ = A_CMP_IMM(0, 0); b.pc += 4;
    rom_emit_branch(&b, "ifx_fx_call_184", 0x0A000000u);
    *b.c++ = A_CMP_IMM(0, 0x0D); b.pc += 4;
    rom_emit_branch(&b, "ifx_fx_call_192", 0x0A000000u);
    *b.c++ = A_CMP_IMM(0, 0x30); b.pc += 4;
    rom_emit_branch(&b, "ifx_fx_amp1_200", 0xBA000000u);
    *b.c++ = A_CMP_IMM(0, 0x39); b.pc += 4;
    rom_emit_branch(&b, "ifx_fx_aok_208", 0xDA000000u);
    rom_emit_branch(&b, "ifx_fx_fail_212", 0xEA000000u);
    uint32_t fx_amp1 = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "fx_amp1", fx_amp1);
    *b.c++ = A_CMP_IMM(0, 0x26); b.pc += 4;
    rom_emit_branch(&b, "ifx_fx_fail_220", 0x1A000000u);
    uint32_t fx_aok = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "fx_aok", fx_aok);
    *b.c++ = A_MOV_IMM(0, 10); b.pc += 4;
    *b.c++ = A_MOV_REG(1, 5); b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 21); b.pc += 4;
    *b.c++ = A_SWI(21); b.pc += 4;
    *b.c++ = A_MOV_REG(7, 2); b.pc += 4;
    *b.c++ = A_LDRB(0, 5, 0); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0); b.pc += 4;
    rom_emit_branch(&b, "i_fx_a2n", 0x0A000000u);
    *b.c++ = A_CMP_IMM(0, 0x0D); b.pc += 4;
    rom_emit_branch(&b, "i_fx_a2r", 0x0A000000u);
    uint32_t fx_sep2 = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4;
    *b.c++ = A_LDRB(0, 5, 0); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0x20); b.pc += 4;
    rom_emit_branch(&b, "i_fx_s2a", 0x0A000000u);
    *b.c++ = A_CMP_IMM(0, 0x2C); b.pc += 4;
    rom_emit_branch(&b, "i_fx_s2b", 0x0A000000u);
    rom_emit_branch(&b, "i_fx_a2g", 0xEA000000u);
    uint32_t fx_sep2a = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "fx_sep2a", fx_sep2a);
    *b.c++ = A_ADD_IMM(5, 5, 1); b.pc += 4;
    *b.c++ = A_B(b.pc, fx_sep2); b.pc += 4;
    uint32_t fx_arg2 = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "fx_arg2", fx_arg2);
    *b.c++ = A_CMP_IMM(0, 0); b.pc += 4;
    rom_emit_branch(&b, "i_fx_a2z", 0x0A000000u);
    *b.c++ = A_CMP_IMM(0, 0x0D); b.pc += 4;
    rom_emit_branch(&b, "i_fx_a2z2", 0x0A000000u);
    *b.c++ = A_CMP_IMM(0, 0x30); b.pc += 4;
    rom_emit_branch(&b, "i_fx_a2d", 0xBA000000u);
    *b.c++ = A_CMP_IMM(0, 0x39); b.pc += 4;
    rom_emit_branch(&b, "i_fx_a2okb", 0xDA000000u);
    rom_emit_branch(&b, "i_fx_a2f", 0xEA000000u);
    uint32_t fx_amp2 = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "fx_amp2", fx_amp2);
    *b.c++ = A_CMP_IMM(0, 0x26); b.pc += 4;
    rom_emit_branch(&b, "i_fx_a2f2", 0x1A000000u);
    uint32_t fx_a2ok = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "fx_a2ok", fx_a2ok);
    *b.c++ = A_MOV_IMM(0, 10); b.pc += 4;
    *b.c++ = A_MOV_REG(1, 5); b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 21); b.pc += 4;
    *b.c++ = A_SWI(21); b.pc += 4;
    *b.c++ = A_MOV_REG(8, 2); b.pc += 4;
    uint32_t fx_call = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "fx_call", fx_call);
    *b.c++ = A_MOV_REG(0, 6); b.pc += 4;
    *b.c++ = A_MOV_REG(1, 7); b.pc += 4;
    *b.c++ = A_MOV_IMM(2, 0); b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 6); b.pc += 4;
    *b.c++ = A_SWI(6); b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 1); b.pc += 4;
    rom_emit_branch(&b, "ifx_fx_done_268", 0xEA000000u);
    uint32_t fx_fail = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "fx_fail", fx_fail);
    rom_emit_branch(&b, "ifx_fx_nospec_272", 0xEA000000u);
    rom_patch_name(&b, "ifx_fx_fail_12", "fx_fail");
    rom_patch_name(&b, "ifx_fx_fail_28", "fx_fail");
    rom_patch_name(&b, "ifx_fx_fail_40", "fx_fail");
    rom_patch_name(&b, "ifx_fx_reason_60", "fx_reason");
    rom_patch_name(&b, "ifx_fx_skip_68", "fx_skip");
    rom_patch_name(&b, "ifx_fx_amp_76", "fx_amp");
    rom_patch_name(&b, "ifx_fx_rok_84", "fx_rok");
    rom_patch_name(&b, "i_fx_a2n", "fx_call");
    rom_patch_name(&b, "i_fx_a2r", "fx_call");
    rom_patch_name(&b, "i_fx_s2a", "fx_sep2a");
    rom_patch_name(&b, "i_fx_s2b", "fx_sep2a");
    rom_patch_name(&b, "i_fx_a2g", "fx_arg2");
    rom_patch_name(&b, "i_fx_a2z", "fx_call");
    rom_patch_name(&b, "i_fx_a2z2", "fx_call");
    rom_patch_name(&b, "i_fx_a2d", "fx_amp2");
    rom_patch_name(&b, "i_fx_a2okb", "fx_a2ok");
    rom_patch_name(&b, "i_fx_a2f", "fx_fail");
    rom_patch_name(&b, "i_fx_a2f2", "fx_fail");
    rom_patch_name(&b, "ifx_fx_fail_88", "fx_fail");
    rom_patch_name(&b, "ifx_fx_fail_96", "fx_fail");
    rom_patch_name(&b, "ifx_fx_call_136", "fx_call");
    rom_patch_name(&b, "ifx_fx_call_144", "fx_call");
    rom_patch_name(&b, "ifx_fx_sepa_156", "fx_sepa");
    rom_patch_name(&b, "ifx_fx_sepa_164", "fx_sepa");
    rom_patch_name(&b, "ifx_fx_arg_168", "fx_arg");
    rom_patch_name(&b, "ifx_fx_sep_176", "fx_sep");
    rom_patch_name(&b, "ifx_fx_call_184", "fx_call");
    rom_patch_name(&b, "ifx_fx_call_192", "fx_call");
    rom_patch_name(&b, "ifx_fx_amp1_200", "fx_amp1");
    rom_patch_name(&b, "ifx_fx_aok_208", "fx_aok");
    rom_patch_name(&b, "ifx_fx_fail_212", "fx_fail");
    rom_patch_name(&b, "ifx_fx_fail_220", "fx_fail");
    uint32_t cli_try_esc_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "cli_try_esc_pc", cli_try_esc_pc);
    *b.c++ = A_LDRB(0, 4, 0); b.pc += 4;
    *b.c++ = A_ORR_IMM(0, 0, 0x20); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0x65); b.pc += 4;
    rom_emit_branch(&b, "i_esc_0", 0x1A000000u);
    *b.c++ = A_LDRB(0, 4, 1); b.pc += 4;
    *b.c++ = A_ORR_IMM(0, 0, 0x20); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0x73); b.pc += 4;
    rom_emit_branch(&b, "i_esc_1", 0x1A000000u);
    *b.c++ = A_LDRB(0, 4, 2); b.pc += 4;
    *b.c++ = A_ORR_IMM(0, 0, 0x20); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0x63); b.pc += 4;
    rom_emit_branch(&b, "i_esc_2", 0x1A000000u);
    *b.c++ = A_LDRB(0, 4, 3); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0x20); b.pc += 4;
    rom_emit_branch(&b, "i_esc_sp", 0x1A000000u);
    *b.c++ = A_MOV_REG(5, 4); b.pc += 4;
    *b.c++ = A_ADD_IMM(5, 5, 3); b.pc += 4;
    uint32_t esc_skip = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4;
    *b.c++ = A_LDRB(0, 5, 0); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0x20); b.pc += 4;
    rom_emit_branch(&b, "i_esc_sk", 0x1A000000u);
    *b.c++ = A_ADD_IMM(5, 5, 1); b.pc += 4;
    *b.c++ = A_B(b.pc, esc_skip); b.pc += 4;
    uint32_t esc_word = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "esc_word", esc_word);
    *b.c++ = A_LDRB(0, 5, 0); b.pc += 4;
    *b.c++ = A_ORR_IMM(0, 0, 0x20); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0x6F); b.pc += 4;
    rom_emit_branch(&b, "i_esc_o", 0x1A000000u);
    *b.c++ = A_LDRB(0, 5, 1); b.pc += 4;
    *b.c++ = A_ORR_IMM(0, 0, 0x20); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0x6E); b.pc += 4;
    rom_emit_branch(&b, "i_esc_on", 0x0A000000u);
    *b.c++ = A_CMP_IMM(0, 0x66); b.pc += 4;
    rom_emit_branch(&b, "i_esc_of1", 0x1A000000u);
    *b.c++ = A_LDRB(0, 5, 2); b.pc += 4;
    *b.c++ = A_ORR_IMM(0, 0, 0x20); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0x66); b.pc += 4;
    rom_emit_branch(&b, "i_esc_of2", 0x1A000000u);
    *b.c++ = A_MOV_IMM(1, 0x16); b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 8); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, 0xC0); b.pc += 4;
    *b.c++ = A_LDRB(2, 1, 0); b.pc += 4;
    *b.c++ = A_AND_IMM(2, 2, 0xFD); b.pc += 4;
    *b.c++ = A_STRB(2, 1, 0); b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 1); b.pc += 4;
    rom_emit_branch(&b, "i_esc_done", 0xEA000000u);
    uint32_t esc_on_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "esc_on_pc", esc_on_pc);
    *b.c++ = A_MOV_IMM(1, 0x16); b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 8); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, 0xC0); b.pc += 4;
    *b.c++ = A_LDRB(2, 1, 0); b.pc += 4;
    *b.c++ = A_ORR_IMM(2, 2, 2); b.pc += 4;
    *b.c++ = A_STRB(2, 1, 0); b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 1); b.pc += 4;
    rom_emit_branch(&b, "i_esc_ok", 0xEA000000u);
    uint32_t esc_fail_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4;
    rom_emit_branch(&b, "i_esc_fail", 0xEA000000u);
    /* *SET name value: OS_SetVarVal (SWI 23).  (e.g. *SET File$Path ...) */
    uint32_t cli_try_set_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4;
    *b.c++ = A_LDRB(0, 4, 0); b.pc += 4;
    *b.c++ = A_ORR_IMM(0, 0, 0x20); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0x73); b.pc += 4;   /* 's' */
    rom_emit_branch(&b, "i_cli_set_0", 0x1A000000u);
    *b.c++ = A_LDRB(0, 4, 1); b.pc += 4;
    *b.c++ = A_ORR_IMM(0, 0, 0x20); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0x65); b.pc += 4;   /* 'e' */
    rom_emit_branch(&b, "i_cli_set_1", 0x1A000000u);
    *b.c++ = A_LDRB(0, 4, 2); b.pc += 4;
    *b.c++ = A_ORR_IMM(0, 0, 0x20); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0x74); b.pc += 4;   /* 't' */
    rom_emit_branch(&b, "i_cli_set_2", 0x1A000000u);
    *b.c++ = A_LDRB(0, 4, 3); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0x20); b.pc += 4;
    rom_emit_branch(&b, "i_cli_set_3", 0x1A000000u);
    /* name at r4+4; scan to space; NUL-terminate name; value after space */
    *b.c++ = A_ADD_IMM(1, 4, 4); b.pc += 4;
    *b.c++ = A_MOV_REG(6, 1); b.pc += 4;
    uint32_t cli_set_name = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4;
    *b.c++ = A_LDRB(0, 6, 0); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0x20); b.pc += 4;
    rom_emit_branch(&b, "i_cli_set_nmsp", 0x0A000000u);
    *b.c++ = A_CMP_IMM(0, 0); b.pc += 4;
    rom_emit_branch(&b, "i_cli_set_nmend", 0x0A000000u);
    *b.c++ = A_ADD_IMM(6, 6, 1); b.pc += 4;
    *b.c++ = A_B(b.pc, cli_set_name); b.pc += 4;
    uint32_t cli_set_nmsp = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4;
    *b.c++ = A_MOV_IMM(0, 0); b.pc += 4;
    *b.c++ = A_STRB(0, 6, 0); b.pc += 4;      /* NUL-terminate name */
    /* value: r6+1 (after space); name in r1; OS_SetVarVal */
    *b.c++ = A_ADD_IMM(7, 6, 1); b.pc += 4;   /* value ptr */
    *b.c++ = A_MOV_REG(0, 1); b.pc += 4;      /* name */
    *b.c++ = A_MOV_REG(1, 7); b.pc += 4;      /* value string */
    *b.c++ = A_MOV_IMM(12, 23); b.pc += 4;
    *b.c++ = A_SWI(23); b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 1); b.pc += 4;
    rom_emit_branch(&b, "i_cli_set_done", 0xEA000000u);
    /* *SAVE name start end: OS_File 1 (multi-sector contiguous save). */
    uint32_t cli_try_save_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4;
    *b.c++ = A_LDRB(0, 4, 0); b.pc += 4;
    *b.c++ = A_ORR_IMM(0, 0, 0x20); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0x73); b.pc += 4;   /* 's' */
    rom_emit_branch(&b, "i_cli_sv_0", 0x1A000000u);
    *b.c++ = A_LDRB(0, 4, 1); b.pc += 4;
    *b.c++ = A_ORR_IMM(0, 0, 0x20); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0x61); b.pc += 4;   /* 'a' */
    rom_emit_branch(&b, "i_cli_sv_1", 0x1A000000u);
    *b.c++ = A_LDRB(0, 4, 2); b.pc += 4;
    *b.c++ = A_ORR_IMM(0, 0, 0x20); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0x76); b.pc += 4;   /* 'v' */
    rom_emit_branch(&b, "i_cli_sv_2", 0x1A000000u);
    *b.c++ = A_LDRB(0, 4, 3); b.pc += 4;
    *b.c++ = A_ORR_IMM(0, 0, 0x20); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0x65); b.pc += 4;   /* 'e' */
    rom_emit_branch(&b, "i_cli_sv_3", 0x1A000000u);
    *b.c++ = A_LDRB(0, 4, 4); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0x20); b.pc += 4;
    rom_emit_branch(&b, "i_cli_sv_4", 0x1A000000u);
    /* name at r4+5; scan to space; NUL-terminate */
    *b.c++ = A_ADD_IMM(1, 4, 5); b.pc += 4;
    *b.c++ = A_MOV_REG(6, 1); b.pc += 4;
    uint32_t cli_sv_name = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4;
    *b.c++ = A_LDRB(0, 6, 0); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0x20); b.pc += 4;
    rom_emit_branch(&b, "i_cli_sv_nmsp", 0x0A000000u);
    *b.c++ = A_CMP_IMM(0, 0); b.pc += 4;
    rom_emit_branch(&b, "i_cli_sv_nmend", 0x0A000000u);
    *b.c++ = A_ADD_IMM(6, 6, 1); b.pc += 4;
    *b.c++ = A_B(b.pc, cli_sv_name); b.pc += 4;
    uint32_t cli_sv_nmsp = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4;
    *b.c++ = A_MOV_IMM(0, 0); b.pc += 4;
    *b.c++ = A_STRB(0, 6, 0); b.pc += 4;
    /* scratch 0x1FA0: [0]name [4]start [8]end [12]name reload */
    *b.c++ = A_MOV_IMM(3, 0x1F); b.pc += 4;
    *b.c++ = A_MOV_LSL(3, 3, 8); b.pc += 4;
    *b.c++ = A_ADD_IMM(3, 3, 0xA0); b.pc += 4;
    *b.c++ = A_STR(1, 3, 0); b.pc += 4;        /* name ptr */
    /* parse start (after space) */
    *b.c++ = A_MOV_IMM(0, 10); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 6, 1); b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 21); b.pc += 4;
    *b.c++ = A_SWI(21); b.pc += 4;
    *b.c++ = A_STR(2, 3, 4); b.pc += 4;        /* start */
    /* parse end (R1=terminator from previous read; then read) */
    *b.c++ = A_MOV_IMM(0, 10); b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 21); b.pc += 4;
    *b.c++ = A_SWI(21); b.pc += 4;
    *b.c++ = A_STR(2, 3, 8); b.pc += 4;        /* end */
    /* OS_File 1 */
    *b.c++ = A_LDR(1, 3, 0); b.pc += 4;        /* name */
    *b.c++ = A_MOV_IMM(0, 1); b.pc += 4;
    *b.c++ = A_MOV_IMM(2, 0); b.pc += 4;       /* load */
    *b.c++ = A_MOV_IMM(3, 0); b.pc += 4;       /* exec (r3 clobbered; reload name after) */
    *b.c++ = A_MOV_IMM(4, 0x1F); b.pc += 4;
    *b.c++ = A_MOV_LSL(4, 4, 8); b.pc += 4;
    *b.c++ = A_ADD_IMM(4, 4, 0xA0); b.pc += 4;
    *b.c++ = A_LDR(4, 4, 4); b.pc += 4;        /* R4 start */
    *b.c++ = A_MOV_IMM(5, 0x1F); b.pc += 4;
    *b.c++ = A_MOV_LSL(5, 5, 8); b.pc += 4;
    *b.c++ = A_ADD_IMM(5, 5, 0xA0); b.pc += 4;
    *b.c++ = A_LDR(5, 5, 8); b.pc += 4;        /* R5 end */
    /* name in r1 was set; but r3 reused; name still in scratch[0]; reload r1 */
    *b.c++ = A_MOV_IMM(1, 0x1F); b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 8); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, 0xA0); b.pc += 4;
    *b.c++ = A_LDR(1, 1, 0); b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 8); b.pc += 4;
    *b.c++ = A_SWI(8); b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 1); b.pc += 4;
    rom_emit_branch(&b, "i_cli_sv_done", 0xEA000000u);
    /* *LOAD name addr: resolve; read ceil(len/256) sectors to addr. */
    uint32_t cli_try_load_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4;
    *b.c++ = A_LDRB(0, 4, 0); b.pc += 4;
    *b.c++ = A_ORR_IMM(0, 0, 0x20); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0x6C); b.pc += 4;   /* 'l' */
    rom_emit_branch(&b, "i_cli_ld_0", 0x1A000000u);
    *b.c++ = A_LDRB(0, 4, 1); b.pc += 4;
    *b.c++ = A_ORR_IMM(0, 0, 0x20); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0x6F); b.pc += 4;   /* 'o' */
    rom_emit_branch(&b, "i_cli_ld_1", 0x1A000000u);
    *b.c++ = A_LDRB(0, 4, 2); b.pc += 4;
    *b.c++ = A_ORR_IMM(0, 0, 0x20); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0x61); b.pc += 4;   /* 'a' */
    rom_emit_branch(&b, "i_cli_ld_2", 0x1A000000u);
    *b.c++ = A_LDRB(0, 4, 3); b.pc += 4;
    *b.c++ = A_ORR_IMM(0, 0, 0x20); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0x64); b.pc += 4;   /* 'd' */
    rom_emit_branch(&b, "i_cli_ld_3", 0x1A000000u);
    *b.c++ = A_LDRB(0, 4, 4); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0x20); b.pc += 4;
    rom_emit_branch(&b, "i_cli_ld_4", 0x1A000000u);
    /* name at r4+5; scan to space; NUL-terminate */
    *b.c++ = A_ADD_IMM(1, 4, 5); b.pc += 4;
    *b.c++ = A_MOV_REG(6, 1); b.pc += 4;
    uint32_t cli_ld_name = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4;
    *b.c++ = A_LDRB(0, 6, 0); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0x20); b.pc += 4;
    rom_emit_branch(&b, "i_cli_ld_nmsp", 0x0A000000u);
    *b.c++ = A_CMP_IMM(0, 0); b.pc += 4;
    rom_emit_branch(&b, "i_cli_ld_nmend", 0x0A000000u);
    *b.c++ = A_ADD_IMM(6, 6, 1); b.pc += 4;
    *b.c++ = A_B(b.pc, cli_ld_name); b.pc += 4;
    uint32_t cli_ld_nmsp = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4;
    *b.c++ = A_MOV_IMM(0, 0); b.pc += 4;
    *b.c++ = A_STRB(0, 6, 0); b.pc += 4;
    /* scratch base 0x1FA0: [0]name [4]dest [8]srcsec [12]sectors */
    *b.c++ = A_MOV_IMM(2, 0x1F); b.pc += 4;
    *b.c++ = A_MOV_LSL(2, 2, 8); b.pc += 4;
    *b.c++ = A_ADD_IMM(2, 2, 0xA0); b.pc += 4;
    *b.c++ = A_STR(1, 2, 0); b.pc += 4;
    /* parse addr after space (OS_ReadUnsigned base10 -> R2) */
    *b.c++ = A_MOV_IMM(0, 10); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 6, 1); b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 21); b.pc += 4;
    *b.c++ = A_SWI(21); b.pc += 4;
    *b.c++ = A_MOV_IMM(3, 0x1F); b.pc += 4;
    *b.c++ = A_MOV_LSL(3, 3, 8); b.pc += 4;
    *b.c++ = A_ADD_IMM(3, 3, 0xA0); b.pc += 4;
    *b.c++ = A_STR(2, 3, 4); b.pc += 4;        /* dest */
    /* name ptr */
    *b.c++ = A_LDR(1, 3, 0); b.pc += 4;
    BL_FWD(adfs_resolve_pc);
    *b.c++ = A_CMP_IMM(0, 0); b.pc += 4;
    rom_emit_branch(&b, "i_cli_ld_fail", 0x0A000000u);
    /* file start sector (entry r8+22,23,24) -> scratch [8] */
    *b.c++ = A_LDRB(5, 8, 22); b.pc += 4;
    *b.c++ = A_LDRB(0, 8, 23); b.pc += 4;
    *b.c++ = A_MOV_LSL(0, 0, 8); b.pc += 4;
    *b.c++ = A_ORR_REG(5, 5, 0); b.pc += 4;
    *b.c++ = A_LDRB(0, 8, 24); b.pc += 4;
    *b.c++ = A_MOV_LSL(0, 0, 16); b.pc += 4;
    *b.c++ = A_ORR_REG(5, 5, 0); b.pc += 4;
    *b.c++ = A_MOV_IMM(3, 0x1F); b.pc += 4;
    *b.c++ = A_MOV_LSL(3, 3, 8); b.pc += 4;
    *b.c++ = A_ADD_IMM(3, 3, 0xA0); b.pc += 4;
    *b.c++ = A_STR(5, 3, 8); b.pc += 4;
    /* file length -> sectors -> scratch [12] */
    *b.c++ = A_LDRB(0, 8, 18); b.pc += 4;
    *b.c++ = A_LDRB(1, 8, 19); b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 8); b.pc += 4;
    *b.c++ = A_ORR_REG(0, 0, 1); b.pc += 4;
    *b.c++ = A_LDRB(1, 8, 20); b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 16); b.pc += 4;
    *b.c++ = A_ORR_REG(0, 0, 1); b.pc += 4;
    *b.c++ = A_LDRB(1, 8, 21); b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 24); b.pc += 4;
    *b.c++ = A_ORR_REG(0, 0, 1); b.pc += 4;
    *b.c++ = A_ADD_IMM(0, 0, 255); b.pc += 4;
    *b.c++ = A_LSR_IMM(0, 0, 8); b.pc += 4;
    *b.c++ = A_STR(0, 3, 12); b.pc += 4;       /* sectors */
    uint32_t cli_ld_sec = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4;
    /* reload scratch */
    *b.c++ = A_MOV_IMM(3, 0x1F); b.pc += 4;
    *b.c++ = A_MOV_LSL(3, 3, 8); b.pc += 4;
    *b.c++ = A_ADD_IMM(3, 3, 0xA0); b.pc += 4;
    *b.c++ = A_LDR(9, 3, 12); b.pc += 4;       /* sectors */
    *b.c++ = A_CMP_IMM(9, 0); b.pc += 4;
    rom_emit_branch(&b, "i_cli_ld_done", 0x0A000000u);
    /* dest r7 = scratch[4]; srcsec r5 = scratch[8] */
    *b.c++ = A_LDR(7, 3, 4); b.pc += 4;
    *b.c++ = A_LDR(5, 3, 8); b.pc += 4;
    BL_FWD(adfs_read_pc);   /* reads to r7, advances r7 */
    *b.c++ = A_CMP_IMM(0, 0); b.pc += 4;
    rom_emit_branch(&b, "i_cli_ld_rdfail", 0x0A000000u);
    /* advance srcsec; decrement sectors (saved scratch; r9 clobbered by read) */
    *b.c++ = A_MOV_IMM(3, 0x1F); b.pc += 4;
    *b.c++ = A_MOV_LSL(3, 3, 8); b.pc += 4;
    *b.c++ = A_ADD_IMM(3, 3, 0xA0); b.pc += 4;
    *b.c++ = A_LDR(5, 3, 8); b.pc += 4;
    *b.c++ = A_ADD_IMM(5, 5, 1); b.pc += 4;
    *b.c++ = A_STR(5, 3, 8); b.pc += 4;
    *b.c++ = A_LDR(9, 3, 12); b.pc += 4;
    *b.c++ = A_SUB_IMM(9, 9, 1); b.pc += 4;
    *b.c++ = A_STR(9, 3, 12); b.pc += 4;
    /* persist dest (r7 advanced by read; r7=dest+256). store back scratch[4] */
    *b.c++ = A_STR(7, 3, 4); b.pc += 4;
    *b.c++ = A_B(b.pc, cli_ld_sec); b.pc += 4;
    uint32_t cli_ld_done = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4;
    *b.c++ = A_MOV_IMM(0, 1); b.pc += 4;
    rom_emit_branch(&b, "i_cli_ld_ret", 0xEA000000u);
    uint32_t cli_ld_fail = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4;
    *b.c++ = A_MOV_IMM(0, 0); b.pc += 4;
    rom_emit_branch(&b, "i_cli_ld_ret2", 0xEA000000u);
    /* *CAT: list the current directory (root) names, one per line. */
    uint32_t cli_try_cat_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4;
    *b.c++ = A_LDRB(0, 4, 0); b.pc += 4;
    *b.c++ = A_ORR_IMM(0, 0, 0x20); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0x63); b.pc += 4;   /* 'c' */
    rom_emit_branch(&b, "i_cli_cat_0", 0x1A000000u);
    *b.c++ = A_LDRB(0, 4, 1); b.pc += 4;
    *b.c++ = A_ORR_IMM(0, 0, 0x20); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0x61); b.pc += 4;   /* 'a' */
    rom_emit_branch(&b, "i_cli_cat_1", 0x1A000000u);
    *b.c++ = A_LDRB(0, 4, 2); b.pc += 4;
    *b.c++ = A_ORR_IMM(0, 0, 0x20); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0x74); b.pc += 4;   /* 't' */
    rom_emit_branch(&b, "i_cli_cat_2", 0x1A000000u);
    *b.c++ = A_LDRB(0, 4, 3); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0); b.pc += 4;
    rom_emit_branch(&b, "i_cli_cat_3", 0x0A000000u);
    *b.c++ = A_CMP_IMM(0, 0x20); b.pc += 4;
    rom_emit_branch(&b, "i_cli_cat_4", 0x1A000000u);
    uint32_t cli_cat_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4;
    *b.c++ = A_MOV_IMM(5, 0x1F); b.pc += 4;
    *b.c++ = A_MOV_LSL(5, 5, 8); b.pc += 4;
    *b.c++ = A_ADD_IMM(5, 5, 0x90); b.pc += 4;   /* 0x1F90 CSDSEC */
    *b.c++ = A_LDR(5, 5, 0); b.pc += 4;          /* current directory sector */
    *b.c++ = A_CMP_IMM(5, 0); b.pc += 4;
    rom_emit_branch(&b, "i_cli_cat_csd", 0x1A000000u);
    *b.c++ = A_MOV_IMM(5, 2); b.pc += 4;         /* default root */
    uint32_t cli_cat_csd = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4;
    *b.c++ = A_MOV_IMM(7, 0x38); b.pc += 4;
    *b.c++ = A_MOV_LSL(7, 7, 8); b.pc += 4;
    BL_FWD(adfs_read_dir_pc);
    *b.c++ = A_CMP_IMM(0, 0); b.pc += 4;
    rom_emit_branch(&b, "i_cli_cat_fail", 0x0A000000u);
    *b.c++ = A_MOV_IMM(7, 0x38); b.pc += 4;
    *b.c++ = A_MOV_LSL(7, 7, 8); b.pc += 4;
    *b.c++ = A_ADD_IMM(7, 7, 5); b.pc += 4;    /* first entry */
    *b.c++ = A_MOV_IMM(9, 47); b.pc += 4;
    uint32_t cli_cat_scan = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4;
    *b.c++ = A_LDRB(0, 7, 0); b.pc += 4;
    *b.c++ = A_AND_IMM(0, 0, 0x7F); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0); b.pc += 4;
    rom_emit_branch(&b, "i_cli_cat_end", 0x0A000000u);
    /* print name: copy up to 10 bytes masked 0x7F, stop on 0/0x0D */
    *b.c++ = A_MOV_REG(6, 7); b.pc += 4;
    *b.c++ = A_MOV_IMM(8, 10); b.pc += 4;
    uint32_t cli_cat_nm = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4;
    *b.c++ = A_LDRB(0, 6, 0); b.pc += 4;
    *b.c++ = A_AND_IMM(0, 0, 0x7F); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0); b.pc += 4;
    rom_emit_branch(&b, "i_cli_cat_nmz", 0x0A000000u);
    *b.c++ = A_CMP_IMM(0, 0x0D); b.pc += 4;
    rom_emit_branch(&b, "i_cli_cat_nmd", 0x0A000000u);
    *b.c++ = A_MOV_IMM(12, 0); b.pc += 4;
    *b.c++ = A_SWI(0); b.pc += 4;
    *b.c++ = A_ADD_IMM(6, 6, 1); b.pc += 4;
    *b.c++ = A_SUBS_IMM(8, 8, 1); b.pc += 4;
    *b.c++ = A_BNE(b.pc, cli_cat_nm); b.pc += 4;
    uint32_t cli_cat_nmd = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4;
    *b.c++ = A_MOV_IMM(12, 3); b.pc += 4;
    *b.c++ = A_SWI(3); b.pc += 4;
    *b.c++ = A_ADD_IMM(7, 7, 26); b.pc += 4;
    *b.c++ = A_SUBS_IMM(9, 9, 1); b.pc += 4;
    *b.c++ = A_BNE(b.pc, cli_cat_scan); b.pc += 4;
    uint32_t cli_cat_done = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4;
    *b.c++ = A_MOV_IMM(0, 1); b.pc += 4;
    rom_emit_branch(&b, "i_cli_cat_done", 0xEA000000u);
    uint32_t cli_cat_fail = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4;
    *b.c++ = A_MOV_IMM(0, 0); b.pc += 4;
    rom_emit_branch(&b, "i_cli_cat_fail2", 0xEA000000u);
    uint32_t cli_no_special_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "cli_no_special_pc", cli_no_special_pc);
    *b.c++ = A_MOV_IMM(5, 0x56);      b.pc += 4;
    *b.c++ = A_MOV_LSL(5, 5, 4);      b.pc += 4;
    *b.c++ = A_ADD_IMM(5, 5, 4);      b.pc += 4;   /* 0x564 */
    *b.c++ = A_LDR(5, 5, 0);          b.pc += 4;   /* module-list head */
    uint32_t cli_module_loop = b.pc;
    *b.c++ = A_CMP_IMM(5, 0);         b.pc += 4;
    rom_emit_branch(&b, "i_cli_no_module", 0x0A000000u);
    *b.c++ = A_LDR(6, 5, 24);         b.pc += 4;   /* +24 help & command keyword table (PRM) */
    *b.c++ = A_CMP_IMM(6, 0);         b.pc += 4;
    rom_emit_branch(&b, "i_cli_no_table", 0x0A000000u);
    uint32_t cli_cmd_loop = b.pc;
    *b.c++ = A_LDR(7, 6, 0);          b.pc += 4;   /* command name */
    *b.c++ = A_CMP_IMM(7, 0);         b.pc += 4;
    rom_emit_branch(&b, "i_cli_no_cmd", 0x0A000000u);
    *b.c++ = A_MOV_REG(8, 4);         b.pc += 4;
    *b.c++ = A_MOV_REG(9, 7);         b.pc += 4;
    uint32_t cli_cmp_loop = b.pc;
    *b.c++ = A_LDRB_POST(10, 8, 1);   b.pc += 4;
    *b.c++ = A_LDRB_POST(0, 9, 1);    b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0);         b.pc += 4;
    rom_emit_branch(&b, "i_cli_name_end", 0x0A000000u);
    *b.c++ = A_CMP_R(10, 0);          b.pc += 4;
    rom_emit_branch(&b, "i_cli_cmp_fail", 0x1A000000u);
    *b.c++ = A_B(b.pc, cli_cmp_loop);   b.pc += 4;
    uint32_t cli_name_end_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "cli_name_end_pc", cli_name_end_pc);
    *b.c++ = A_CMP_IMM(10, 0);        b.pc += 4;
    rom_emit_branch(&b, "i_cli_zero", 0x0A000000u);
    *b.c++ = A_CMP_IMM(10, 0x20);     b.pc += 4;
    rom_emit_branch(&b, "i_cli_space", 0x1A000000u);
    uint32_t cli_match_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "cli_match_pc", cli_match_pc);
    *b.c++ = A_LDR(7, 6, 4);          b.pc += 4;   /* code offset */
    *b.c++ = A_ADD_REG(7, 5, 7);      b.pc += 4;
    *b.c++ = A_MOV_REG(14, 15);       b.pc += 4;
    *b.c++ = A_MOV_REG(15, 7);        b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 1);         b.pc += 4;
    rom_emit_branch(&b, "i_cli_finish", 0xEA000000u);
    uint32_t cli_cmd_next_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "cli_cmd_next_pc", cli_cmd_next_pc);
    *b.c++ = A_ADD_IMM(6, 6, 12);     b.pc += 4;
    *b.c++ = A_B(b.pc, cli_cmd_loop);   b.pc += 4;
    uint32_t cli_next_module_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "cli_next_module_pc", cli_next_module_pc);
    *b.c++ = A_LDR(5, 5, 0);          b.pc += 4;
    *b.c++ = A_B(b.pc, cli_module_loop); b.pc += 4;
    uint32_t cli_not_found_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "cli_not_found_pc", cli_not_found_pc);
    *b.c++ = A_MOV_IMM(0, 6);         b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0x38); b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 20); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, 462304 & 0xFF0000u); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, 462304 & 0xFF00u); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, 462304 & 0xFFu); b.pc += 4;
    *b.c++ = A_BL(b.pc, raise_err_pc);  b.pc += 4;
    *b.c++ = A_MOV_IMM(2, 0x374);     b.pc += 4;
    *b.c++ = A_MOV_IMM(3, 1);         b.pc += 4;
    *b.c++ = A_STR(3, 2, 0);          b.pc += 4;   /* unknown-command marker */
    *b.c++ = A_MOV_IMM(0, 0);         b.pc += 4;
    rom_emit_branch(&b, "i_cli_not_done", 0xEA000000u);
    rom_patch_name(&b, "i_cli_no_module", "cli_not_found_pc");
    rom_patch_name(&b, "i_cli_no_table", "cli_next_module_pc");
    rom_patch_name(&b, "i_cli_no_cmd", "cli_next_module_pc");
    rom_patch_name(&b, "i_cli_name_end", "cli_name_end_pc");
    rom_patch_name(&b, "i_cli_cmp_fail", "cli_cmd_next_pc");
    rom_patch_name(&b, "i_cli_zero", "cli_match_pc");
    rom_patch_name(&b, "i_cli_space", "cli_cmd_next_pc");

    /* OS_File (object info, R0=0): return type/length for a resource. */
    uint32_t fileinfo_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4;
    *b.c++ = A_MOV_REG(7, 0);         b.pc += 4;   /* reason (0 or 5) */
    *b.c++ = A_MOV_REG(4, 1);         b.pc += 4;   /* filename */
    *b.c++ = A_MOV_REG(0, 1);         b.pc += 4;
    rom_emit_branch(&b, "i_fileinfo_canon", 0xEB000000u);
    *b.c++ = A_MOV_REG(4, 0);         b.pc += 4;   /* canonical name */
    *b.c++ = A_MOV_IMM(5, 0x38);      b.pc += 4;
    *b.c++ = A_MOV_LSL(5, 5, 20);     b.pc += 4;
    *b.c++ = A_ADD_IMM(5, 5, R2_RESOURCE_TABLE_OFF & 0xFF0000u); b.pc += 4;
    *b.c++ = A_ADD_IMM(5, 5, R2_RESOURCE_TABLE_OFF & 0xFF00u);   b.pc += 4;
    *b.c++ = A_ADD_IMM(5, 5, R2_RESOURCE_TABLE_OFF & 0xFFu);     b.pc += 4;
    uint32_t fileinfo_loop = b.pc;
    *b.c++ = A_LDR(6, 5, 0);          b.pc += 4;
    *b.c++ = A_CMP_IMM(6, 0);         b.pc += 4;
    rom_emit_branch(&b, "i_fileinfo_no", 0x0A000000u);
    *b.c++ = A_MOV_REG(0, 4);         b.pc += 4;
    *b.c++ = A_MOV_REG(1, 6);         b.pc += 4;
    uint32_t fileinfo_cmp = b.pc;
    *b.c++ = A_LDRB_POST(2, 0, 1);    b.pc += 4;
    *b.c++ = A_LDRB_POST(3, 1, 1);    b.pc += 4;
    *b.c++ = A_CMP_IMM(2, 0);         b.pc += 4;
    rom_emit_branch(&b, "i_fileinfo_endcmp", 0x0A000000u);
    *b.c++ = A_ORR_IMM(2, 2, 0x20);   b.pc += 4;
    *b.c++ = A_ORR_IMM(3, 3, 0x20);   b.pc += 4;
    *b.c++ = A_CMP_R(2, 3);           b.pc += 4;
    rom_emit_branch(&b, "i_fileinfo_next", 0x1A000000u);
    *b.c++ = A_B(b.pc, fileinfo_cmp);   b.pc += 4;
    uint32_t fileinfo_endcmp_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "fileinfo_endcmp_pc", fileinfo_endcmp_pc);
    *b.c++ = A_CMP_IMM(3, 0);         b.pc += 4;
    rom_emit_branch(&b, "i_fileinfo_next2", 0x1A000000u);
    *b.c++ = A_LDR(4, 5, 8);          b.pc += 4;   /* length */
    *b.c++ = A_CMP_IMM(7, 5);         b.pc += 4;
    rom_emit_branch(&b, "i_fileinfo_r5", 0x0A000000u);
    *b.c++ = A_MOV_IMM(2, 0x8C);      b.pc += 4;
    *b.c++ = A_STR(4, 2, 0);          b.pc += 4;   /* reason 0 length */
    rom_emit_branch(&b, "i_fileinfo_len_done", 0xEA000000u);
    uint32_t fileinfo_r5_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "fileinfo_r5_pc", fileinfo_r5_pc);
    *b.c++ = A_MOV_IMM(2, 0x350);     b.pc += 4;
    *b.c++ = A_STR(4, 2, 0);          b.pc += 4;   /* reason 5 length */
    uint32_t fileinfo_len_done_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "fileinfo_len_done_pc", fileinfo_len_done_pc);
    *b.c++ = A_MOV_IMM(0, 1);         b.pc += 4;   /* file type */
    *b.c++ = A_MOV_IMM(2, 0);         b.pc += 4;
    *b.c++ = A_MOV_IMM(3, 0);         b.pc += 4;
    *b.c++ = A_MOV_IMM(5, 0);         b.pc += 4;
    rom_emit_branch(&b, "i_fileinfo_done", 0xEA000000u);
    uint32_t fileinfo_next_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "fileinfo_next_pc", fileinfo_next_pc);
    *b.c++ = A_ADD_IMM(5, 5, 12);     b.pc += 4;
    *b.c++ = A_B(b.pc, fileinfo_loop);  b.pc += 4;
    uint32_t fileinfo_no_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "fileinfo_no_pc", fileinfo_no_pc);
    *b.c++ = A_MOV_IMM(5, 0x32);       b.pc += 4;
    *b.c++ = A_MOV_LSL(5, 5, 8);       b.pc += 4;
    *b.c++ = A_LDR(6, 5, 0);           b.pc += 4;
    *b.c++ = A_CMP_IMM(6, 0);          b.pc += 4;
    rom_emit_branch(&b, "i_info_ov_none", 0x0A000000u);
    *b.c++ = A_MOV_REG(0, 4);          b.pc += 4;
    *b.c++ = A_MOV_REG(1, 6);          b.pc += 4;
    uint32_t info_ov_cmp = b.pc;
    *b.c++ = A_LDRB_POST(2, 0, 1);     b.pc += 4;
    *b.c++ = A_LDRB_POST(3, 1, 1);     b.pc += 4;
    *b.c++ = A_CMP_IMM(2, 0);          b.pc += 4;
    rom_emit_branch(&b, "i_info_ov_end", 0x0A000000u);
    *b.c++ = A_ORR_IMM(2, 2, 0x20);    b.pc += 4;
    *b.c++ = A_ORR_IMM(3, 3, 0x20);    b.pc += 4;
    *b.c++ = A_CMP_R(2, 3);            b.pc += 4;
    rom_emit_branch(&b, "i_info_ov_next", 0x1A000000u);
    *b.c++ = A_B(b.pc, info_ov_cmp);     b.pc += 4;
    uint32_t info_ov_end_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "info_ov_end_pc", info_ov_end_pc);
    *b.c++ = A_CMP_IMM(3, 0);          b.pc += 4;
    rom_emit_branch(&b, "i_info_ov_next2", 0x1A000000u);
    rom_emit_branch(&b, "i_info_ov_call", 0xEB000000u);
    rom_emit_branch(&b, "i_fileinfo_finish", 0xEA000000u);
    uint32_t info_ov_none_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "info_ov_none_pc", info_ov_none_pc);
    *b.c++ = A_MOV_IMM(0, 1);          b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0x38); b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 20); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, 462144 & 0xFF0000u); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, 462144 & 0xFF00u); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, 462144 & 0xFFu); b.pc += 4;
    *b.c++ = A_BL(b.pc, raise_err_pc);   b.pc += 4;
    *b.c++ = A_MOV_IMM(2, 0x36C);      b.pc += 4;
    *b.c++ = A_MOV_IMM(3, 1);          b.pc += 4;
    *b.c++ = A_STR(3, 2, 0);           b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 0);          b.pc += 4;
    rom_emit_branch(&b, "i_info_miss_finish", 0xEA000000u);
    rom_patch_name(&b, "i_info_ov_none", "info_ov_none_pc");
    rom_patch_name(&b, "i_info_ov_end", "info_ov_end_pc");
    rom_patch_name(&b, "i_info_ov_next", "info_ov_none_pc");
    rom_patch_name(&b, "i_info_ov_next2", "info_ov_none_pc");
    uint32_t fileinfo_finish_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "fileinfo_finish_pc", fileinfo_finish_pc);
    rom_emit_branch(&b, "i_fileinfo_epilogue", 0xEA000000u);
    rom_patch_name(&b, "i_fileinfo_finish", "fileinfo_finish_pc");
    rom_patch_name(&b, "i_info_miss_finish", "fileinfo_finish_pc");
    rom_patch_name(&b, "i_fileinfo_no", "fileinfo_no_pc");
    rom_patch_name(&b, "i_fileinfo_next", "fileinfo_next_pc");
    rom_patch_name(&b, "i_fileinfo_next2", "fileinfo_next_pc");
    rom_patch_name(&b, "i_fileinfo_endcmp", "fileinfo_endcmp_pc");
    rom_patch_name(&b, "i_fileinfo_r5", "fileinfo_r5_pc");
    rom_patch_name(&b, "i_fileinfo_len_done", "fileinfo_len_done_pc");
    rom_patch_name(&b, "i_fileinfo_done", "fileinfo_finish_pc");

    /* OS_Args: reasons 0/2/3 operate on the handle in r0. */
    uint32_t args_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4;
    *b.c++ = A_CMP_IMM(0, 1);          b.pc += 4;
    rom_emit_branch(&b, "i_args_bad0", 0xBA000000u);
    *b.c++ = A_CMP_IMM(0, 5);          b.pc += 4;
    rom_emit_branch(&b, "i_args_bad1", 0xAA000000u);
    *b.c++ = A_SUB_IMM(4, 0, 1);       b.pc += 4;
    *b.c++ = A_MOV_LSL(4, 4, 4);       b.pc += 4;
    *b.c++ = A_ADD_IMM(4, 4, 0x1400u); b.pc += 4;
    *b.c++ = A_CMP_IMM(1, 0);          b.pc += 4;
    rom_emit_branch(&b, "i_args_extent", 0x0A000000u);
    *b.c++ = A_CMP_IMM(1, 2);          b.pc += 4;
    rom_emit_branch(&b, "i_args_ptr", 0x0A000000u);
    *b.c++ = A_CMP_IMM(1, 3);          b.pc += 4;
    rom_emit_branch(&b, "i_args_set", 0x0A000000u);
    rom_emit_branch(&b, "i_args_bad", 0xEA000000u);
    uint32_t args_extent_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "args_extent_pc", args_extent_pc);
    *b.c++ = A_LDR(2, 4, 8);           b.pc += 4;
    *b.c++ = A_MOV_IMM(3, 0);          b.pc += 4;
    rom_emit_branch(&b, "i_args_done2", 0xEA000000u);
    uint32_t args_ptr_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "args_ptr_pc", args_ptr_pc);
    *b.c++ = A_LDR(2, 4, 12);          b.pc += 4;
    *b.c++ = A_MOV_IMM(3, 0);          b.pc += 4;
    rom_emit_branch(&b, "i_args_done3", 0xEA000000u);
    uint32_t args_set_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "args_set_pc", args_set_pc);
    *b.c++ = A_STR(2, 4, 12);          b.pc += 4;
    *b.c++ = A_MOV_IMM(2, 0);          b.pc += 4;
    *b.c++ = A_MOV_IMM(3, 0);          b.pc += 4;
    rom_emit_branch(&b, "i_args_done4", 0xEA000000u);
    uint32_t args_bad_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "args_bad_pc", args_bad_pc);
    *b.c++ = A_MOV_IMM(0, 2);          b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0x38); b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 20); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, 462176 & 0xFF0000u); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, 462176 & 0xFF00u); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, 462176 & 0xFFu); b.pc += 4;
    *b.c++ = A_BL(b.pc, raise_err_pc);   b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 0);          b.pc += 4;
    rom_emit_branch(&b, "i_args_bad_done", 0xEA000000u);

    /* OS_GBPB read bytes: copy up to R2 bytes from the handle in R0 at file
     * offset R3 into the buffer at R1. */
    uint32_t gbpb_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4;
    /* R0 = reason (0 catalogue, 3/4 read), R1 = handle, R2 = buffer,
     * R3 = count, R4 = start offset for reason 3. */
    *b.c++ = A_CMP_IMM(0, 0);          b.pc += 4;
    rom_emit_branch(&b, "i_gbpb_zero", 0x0A000000u);
    *b.c++ = A_CMP_IMM(0, 3);          b.pc += 4;
    rom_emit_branch(&b, "i_gbpb_r3", 0x0A000000u);
    *b.c++ = A_CMP_IMM(0, 4);          b.pc += 4;
    rom_emit_branch(&b, "i_gbpb_r4", 0x0A000000u);
    *b.c++ = A_CMP_IMM(0, 6);          b.pc += 4;
    rom_emit_branch(&b, "i_gbpb_csdir", 0x0A000000u);
    rom_emit_branch(&b, "i_gbpb_bad", 0xEA000000u);
    uint32_t gbpb_csdir_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "gbpb_csdir_pc", gbpb_csdir_pc);
    *b.c++ = A_MOV_IMM(3, 0);          b.pc += 4;
    *b.c++ = A_STRB(3, 2, 0);          b.pc += 4;   /* zero byte */
    *b.c++ = A_MOV_IMM(3, 1);          b.pc += 4;
    *b.c++ = A_STRB(3, 2, 1);          b.pc += 4;   /* name length */
    *b.c++ = A_MOV_IMM(3, 0x24);       b.pc += 4;
    *b.c++ = A_STRB(3, 2, 2);          b.pc += 4;   /* '$' */
    *b.c++ = A_MOV_IMM(3, 0);          b.pc += 4;
    *b.c++ = A_STRB(3, 2, 3);          b.pc += 4;   /* privilege */
    rom_emit_branch(&b, "i_gbpb_csdone", 0xEA000000u);
    uint32_t gbpb_read_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "gbpb_read_pc", gbpb_read_pc);
    *b.c++ = A_CMP_IMM(1, 1);          b.pc += 4;
    rom_emit_branch(&b, "i_gbpb_low", 0xBA000000u);
    *b.c++ = A_CMP_IMM(1, 5);          b.pc += 4;
    rom_emit_branch(&b, "i_gbpb_high", 0xAA000000u);
    *b.c++ = A_SUB_IMM(6, 1, 1);       b.pc += 4;
    *b.c++ = A_MOV_LSL(6, 6, 4);       b.pc += 4;
    *b.c++ = A_ADD_IMM(6, 6, 0x1400u); b.pc += 4;
    *b.c++ = A_MOV_REG(10, 4);         b.pc += 4;   /* start offset */
    *b.c++ = A_CMP_IMM(0, 4);          b.pc += 4;
    rom_emit_branch(&b, "i_gbpb_cur", 0x0A000000u);
    rom_emit_branch(&b, "i_gbpb_off", 0xEA000000u);
    uint32_t gbpb_cur_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "gbpb_cur_pc", gbpb_cur_pc);
    *b.c++ = A_LDR(10, 6, 12);         b.pc += 4;   /* current position */
    uint32_t gbpb_off_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "gbpb_off_pc", gbpb_off_pc);
    *b.c++ = A_MOV_REG(11, 1);         b.pc += 4;   /* preserve handle */
    *b.c++ = A_MOV_REG(0, 1);          b.pc += 4;   /* handle */
    *b.c++ = A_MOV_REG(1, 2);          b.pc += 4;   /* buffer */
    *b.c++ = A_MOV_REG(2, 3);          b.pc += 4;   /* count */
    *b.c++ = A_MOV_REG(3, 10);         b.pc += 4;   /* offset */
    *b.c++ = A_MOV_REG(4, 1);          b.pc += 4;   /* buffer */
    *b.c++ = A_MOV_REG(5, 2);          b.pc += 4;   /* count */
    *b.c++ = A_LDR(8, 6, 8);           b.pc += 4;   /* extent */
    *b.c++ = A_CMP_R(3, 8);            b.pc += 4;
    rom_emit_branch(&b, "i_gbpb_none", 0xAA000000u);
    *b.c++ = A_SUB_REG(9, 8, 3);       b.pc += 4;   /* available */
    *b.c++ = A_CMP_R(5, 9);            b.pc += 4;
    rom_emit_branch(&b, "i_gbpb_noclamp", 0xDA000000u);
    *b.c++ = A_MOV_REG(5, 9);          b.pc += 4;   /* clamp count */
    uint32_t gbpb_noclamp_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "gbpb_noclamp_pc", gbpb_noclamp_pc);
    *b.c++ = A_LDR(7, 6, 4);           b.pc += 4;   /* start pointer */
    *b.c++ = A_ADD_REG(7, 7, 3);       b.pc += 4;   /* source */
    *b.c++ = A_MOV_REG(10, 5);         b.pc += 4;
    *b.c++ = A_CMP_IMM(10, 0);         b.pc += 4;
    rom_emit_branch(&b, "i_gbpb_nocopy", 0x0A000000u);
    uint32_t gbpb_copy_loop = b.pc;
    *b.c++ = A_LDRB_POST(0, 7, 1);     b.pc += 4;
    *b.c++ = A_STRB_POST(0, 4, 1);     b.pc += 4;
    *b.c++ = A_SUBS_IMM(10, 10, 1);    b.pc += 4;
    *b.c++ = A_BNE(b.pc, gbpb_copy_loop); b.pc += 4;
    uint32_t gbpb_after_copy_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "gbpb_after_copy_pc", gbpb_after_copy_pc);
    *b.c++ = A_MOV_REG(10, 4);         b.pc += 4;   /* buffer end */
    *b.c++ = A_ADD_REG(3, 3, 5);       b.pc += 4;   /* next offset */
    *b.c++ = A_SUB_REG(2, 2, 5);       b.pc += 4;   /* remaining */
    *b.c++ = A_MOV_REG(4, 3);          b.pc += 4;
    *b.c++ = A_MOV_REG(3, 2);          b.pc += 4;
    *b.c++ = A_MOV_REG(2, 10);         b.pc += 4;
    *b.c++ = A_MOV_REG(1, 11);         b.pc += 4;   /* handle */
    *b.c++ = A_STR(4, 6, 12);          b.pc += 4;   /* position */
    *b.c++ = A_MOV_IMM(7, 0x320);      b.pc += 4;
    *b.c++ = A_LDR(8, 7, 0);           b.pc += 4;
    *b.c++ = A_ADD_REG(8, 8, 5);       b.pc += 4;
    *b.c++ = A_STR(8, 7, 0);           b.pc += 4;   /* bytes transferred */
    rom_emit_branch(&b, "i_gbpb_done", 0xEA000000u);
    uint32_t gbpb_none_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "gbpb_none_pc", gbpb_none_pc);
    *b.c++ = A_MOV_REG(2, 1);          b.pc += 4;   /* buffer unchanged */
    *b.c++ = A_MOV_REG(4, 3);          b.pc += 4;   /* next offset */
    *b.c++ = A_MOV_REG(3, 5);          b.pc += 4;   /* remaining = count */
    *b.c++ = A_MOV_REG(1, 11);         b.pc += 4;   /* handle */
    rom_emit_branch(&b, "i_gbpb_none_done", 0xEA000000u);
    uint32_t gbpb_bad_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "gbpb_bad_pc", gbpb_bad_pc);
    *b.c++ = A_MOV_IMM(0, 2);          b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0x38); b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 20); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, 462176 & 0xFF0000u); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, 462176 & 0xFF00u); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, 462176 & 0xFFu); b.pc += 4;
    *b.c++ = A_BL(b.pc, raise_err_pc);   b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 0);          b.pc += 4;
    rom_emit_branch(&b, "i_gbpb_bad_done", 0xEA000000u);
    uint32_t gbpb_return_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "gbpb_return_pc", gbpb_return_pc);
    *b.c++ = A_ADD_IMM(13, 13, 4);     b.pc += 4;   /* drop saved r4 */
    *b.c++ = A_LDMIA(13, 0x47E0u);     b.pc += 4;   /* restore r5-r10, lr */
    *b.c++ = A_MOVS_PC_R14;            b.pc += 4;
    rom_patch_name(&b, "i_gbpb_r3", "gbpb_read_pc");
    rom_patch_name(&b, "i_gbpb_r4", "gbpb_read_pc");
    rom_patch_name(&b, "i_gbpb_bad", "gbpb_bad_pc");
    rom_patch_name(&b, "i_gbpb_csdir", "gbpb_csdir_pc");
    rom_patch_name(&b, "i_gbpb_low", "gbpb_bad_pc");
    rom_patch_name(&b, "i_gbpb_high", "gbpb_bad_pc");
    rom_patch_name(&b, "i_gbpb_cur", "gbpb_cur_pc");
    rom_patch_name(&b, "i_gbpb_off", "gbpb_off_pc");
    rom_patch_name(&b, "i_gbpb_noclamp", "gbpb_noclamp_pc");
    rom_patch_name(&b, "i_gbpb_nocopy", "gbpb_after_copy_pc");
    rom_patch_name(&b, "i_gbpb_none", "gbpb_none_pc");

    /* OS_GBPB reason 0: enumerate resource names at index R3 into the
     * caller's buffer, packed NUL-terminated.  Returns R2 = remaining count,
     * R3 = next index, R4 = entries read. */
    uint32_t gbpb_dir_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "gbpb_dir_pc", gbpb_dir_pc);
    *b.c++ = A_MOV_REG(4, 1);          b.pc += 4;   /* buffer */
    *b.c++ = A_MOV_REG(5, 2);          b.pc += 4;   /* remaining count */
    *b.c++ = A_MOV_REG(6, 3);          b.pc += 4;   /* index */
    *b.c++ = A_MOV_IMM(9, 0);          b.pc += 4;   /* entries read */
    *b.c++ = A_MOV_LSL(7, 6, 1);       b.pc += 4;
    *b.c++ = A_ADD_REG(7, 7, 6);       b.pc += 4;
    *b.c++ = A_MOV_LSL(7, 7, 2);       b.pc += 4;   /* index * 12 */
    *b.c++ = A_MOV_IMM(8, 0x38);       b.pc += 4;
    *b.c++ = A_MOV_LSL(8, 8, 20);      b.pc += 4;
    *b.c++ = A_ADD_IMM(8, 8, R2_RESOURCE_TABLE_OFF & 0xFF0000u); b.pc += 4;
    *b.c++ = A_ADD_IMM(8, 8, R2_RESOURCE_TABLE_OFF & 0xFF00u);   b.pc += 4;
    *b.c++ = A_ADD_IMM(8, 8, R2_RESOURCE_TABLE_OFF & 0xFFu);     b.pc += 4;
    *b.c++ = A_ADD_REG(7, 7, 8);       b.pc += 4;
    uint32_t gbpb_dir_loop = b.pc;
    *b.c++ = A_CMP_IMM(5, 0);          b.pc += 4;
    rom_emit_branch(&b, "i_dir_done", 0x0A000000u);
    *b.c++ = A_LDR(8, 7, 0);           b.pc += 4;   /* name pointer */
    *b.c++ = A_CMP_IMM(8, 0);          b.pc += 4;
    rom_emit_branch(&b, "i_dir_end", 0x0A000000u);
    uint32_t gbpb_dir_copy = b.pc;
    *b.c++ = A_LDRB_POST(10, 8, 1);    b.pc += 4;
    *b.c++ = A_STRB_POST(10, 4, 1);    b.pc += 4;
    *b.c++ = A_CMP_IMM(10, 0);         b.pc += 4;
    *b.c++ = A_BNE(b.pc, gbpb_dir_copy); b.pc += 4;
    *b.c++ = A_ADD_IMM(9, 9, 1);       b.pc += 4;
    *b.c++ = A_ADD_IMM(6, 6, 1);       b.pc += 4;
    *b.c++ = A_ADD_IMM(7, 7, 12);      b.pc += 4;
    *b.c++ = A_SUB_IMM(5, 5, 1);       b.pc += 4;
    *b.c++ = A_B(b.pc, gbpb_dir_loop);   b.pc += 4;
    uint32_t gbpb_dir_done_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "gbpb_dir_done_pc", gbpb_dir_done_pc);
    *b.c++ = A_MOV_REG(2, 5);          b.pc += 4;   /* remaining */
    *b.c++ = A_MOV_REG(3, 6);          b.pc += 4;   /* next index */
    *b.c++ = A_MOV_REG(4, 9);          b.pc += 4;   /* entries read */
    *b.c++ = A_MOV_IMM(8, 0x35C);      b.pc += 4;
    *b.c++ = A_STR(9, 8, 0);           b.pc += 4;   /* entries marker */
    *b.c++ = A_MOV_IMM(8, 0x360);      b.pc += 4;
    *b.c++ = A_STR(6, 8, 0);           b.pc += 4;   /* next index marker */
    rom_emit_branch(&b, "i_dir_done_branch", 0xEA000000u);
    rom_patch_name(&b, "i_dir_done", "gbpb_dir_done_pc");
    rom_patch_name(&b, "i_dir_end", "gbpb_dir_done_pc");
    rom_patch_name(&b, "i_gbpb_zero", "gbpb_dir_pc");

    /* OS_FSControl: reason 0 selects a named FS from the mount table,
     * reason 1 deselects, reason 21 returns the active FS identity. */
    uint32_t fsc_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4;
    *b.c++ = A_MOV_REG(7, 0);          b.pc += 4;   /* reason */
    *b.c++ = A_CMP_IMM(7, 0);          b.pc += 4;
    rom_emit_branch(&b, "i_fsc_select", 0x0A000000u);
    *b.c++ = A_CMP_IMM(7, 1);          b.pc += 4;
    rom_emit_branch(&b, "i_fsc_deselect", 0x0A000000u);
    *b.c++ = A_CMP_IMM(7, 2);          b.pc += 4;
    rom_emit_branch(&b, "i_fsc_add", 0x0A000000u);
    *b.c++ = A_CMP_IMM(7, 3);          b.pc += 4;
    rom_emit_branch(&b, "i_fsc_remove", 0x0A000000u);
    *b.c++ = A_CMP_IMM(7, 5);          b.pc += 4;
    rom_emit_branch(&b, "i_fsc_free", 0x0A000000u);
    *b.c++ = A_CMP_IMM(7, 21);         b.pc += 4;
    rom_emit_branch(&b, "i_fsc_readname", 0x0A000000u);
    *b.c++ = A_MOV_IMM(0, 0);          b.pc += 4;
    rom_emit_branch(&b, "i_fsc_done", 0xEA000000u);

    /* OS_FSControl 5: R0 = total free bytes, R1 = largest creatable
     * object in bytes (public FileCore_FreeSpace). */
    uint32_t fsc_free_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "fsc_free_pc", fsc_free_pc);
    rom_emit_branch(&b, "i_fsc_free_call", 0xEB000000u);
    rom_emit_branch(&b, "i_fsc_free_done", 0xEA000000u);

    uint32_t fsc_select_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "fsc_select_pc", fsc_select_pc);
    *b.c++ = A_MOV_IMM(4, 0x338);      b.pc += 4;
    *b.c++ = A_LDR(4, 4, 0);           b.pc += 4;   /* RAM mount table */
    *b.c++ = A_MOV_IMM(5, 0x33C);      b.pc += 4;
    *b.c++ = A_LDR(5, 5, 0);           b.pc += 4;   /* mount count */
    *b.c++ = A_MOV_IMM(6, 0);          b.pc += 4;
    uint32_t fsc_sel_loop = b.pc;
    *b.c++ = A_CMP_R(6, 5);            b.pc += 4;
    rom_emit_branch(&b, "i_fsc_sel_no", 0xAA000000u);
    *b.c++ = A_LDR(8, 4, 4);           b.pc += 4;   /* entry name */
    *b.c++ = A_MOV_REG(9, 1);          b.pc += 4;   /* requested name */
    uint32_t fsc_sel_cmp = b.pc;
    *b.c++ = A_LDRB_POST(0, 9, 1);     b.pc += 4;
    *b.c++ = A_LDRB_POST(2, 8, 1);     b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0);          b.pc += 4;
    rom_emit_branch(&b, "i_fsc_sel_end", 0x0A000000u);
    *b.c++ = A_ORR_IMM(0, 0, 0x20);    b.pc += 4;
    *b.c++ = A_ORR_IMM(2, 2, 0x20);    b.pc += 4;
    *b.c++ = A_CMP_R(0, 2);            b.pc += 4;
    rom_emit_branch(&b, "i_fsc_sel_next", 0x1A000000u);
    *b.c++ = A_B(b.pc, fsc_sel_cmp);     b.pc += 4;
    uint32_t fsc_sel_end_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "fsc_sel_end_pc", fsc_sel_end_pc);
    *b.c++ = A_CMP_IMM(2, 0);          b.pc += 4;
    rom_emit_branch(&b, "i_fsc_sel_end2", 0x1A000000u);
    *b.c++ = A_LDR(8, 4, 0);           b.pc += 4;   /* FS number */
    *b.c++ = A_MOV_IMM(9, 0x324);      b.pc += 4;
    *b.c++ = A_STR(8, 9, 0);           b.pc += 4;   /* activate */
    *b.c++ = A_MOV_IMM(0, 1);          b.pc += 4;
    *b.c++ = A_MOV_IMM(9, 0x340);      b.pc += 4;
    *b.c++ = A_STR(0, 9, 0);           b.pc += 4;   /* select marker */
    rom_emit_branch(&b, "i_fsc_sel_ok", 0xEA000000u);
    uint32_t fsc_sel_next_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "fsc_sel_next_pc", fsc_sel_next_pc);
    *b.c++ = A_ADD_IMM(4, 4, 16);      b.pc += 4;
    *b.c++ = A_ADD_IMM(6, 6, 1);       b.pc += 4;
    *b.c++ = A_B(b.pc, fsc_sel_loop);    b.pc += 4;
    uint32_t fsc_sel_none_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "fsc_sel_none_pc", fsc_sel_none_pc);
    *b.c++ = A_MOV_IMM(0, 4);          b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0x38); b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 20); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, 462240 & 0xFF0000u); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, 462240 & 0xFF00u); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, 462240 & 0xFFu); b.pc += 4;
    *b.c++ = A_BL(b.pc, raise_err_pc);   b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 0);          b.pc += 4;
    *b.c++ = A_MOV_IMM(9, 0x340);      b.pc += 4;
    *b.c++ = A_STR(0, 9, 0);           b.pc += 4;
    rom_emit_branch(&b, "i_fsc_sel_fail", 0xEA000000u);

    uint32_t fsc_deselect_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "fsc_deselect_pc", fsc_deselect_pc);
    *b.c++ = A_MOV_IMM(4, 0);          b.pc += 4;
    *b.c++ = A_MOV_IMM(5, 0x324);      b.pc += 4;
    *b.c++ = A_STR(4, 5, 0);           b.pc += 4;   /* active FS = none */
    *b.c++ = A_MOV_IMM(0, 1);          b.pc += 4;
    *b.c++ = A_MOV_IMM(5, 0x344);      b.pc += 4;
    *b.c++ = A_STR(0, 5, 0);           b.pc += 4;   /* deselect marker */
    rom_emit_branch(&b, "i_fsc_deselect_done", 0xEA000000u);

    uint32_t fsc_add_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "fsc_add_pc", fsc_add_pc);
    *b.c++ = A_MOV_IMM(4, 0x338);      b.pc += 4;
    *b.c++ = A_LDR(4, 4, 0);           b.pc += 4;
    *b.c++ = A_MOV_IMM(5, 0x33C);      b.pc += 4;
    *b.c++ = A_LDR(5, 5, 0);           b.pc += 4;
    *b.c++ = A_CMP_IMM(5, 4);          b.pc += 4;
    rom_emit_branch(&b, "i_fsc_add_full", 0xAA000000u);
    *b.c++ = A_MOV_LSL(6, 5, 4);       b.pc += 4;
    *b.c++ = A_ADD_REG(6, 6, 4);       b.pc += 4;
    *b.c++ = A_STR(2, 6, 0);           b.pc += 4;
    *b.c++ = A_STR(1, 6, 4);           b.pc += 4;
    *b.c++ = A_STR(3, 6, 8);           b.pc += 4;
    *b.c++ = A_MOV_IMM(8, 1);          b.pc += 4;
    *b.c++ = A_STR(8, 6, 12);          b.pc += 4;
    *b.c++ = A_ADD_IMM(5, 5, 1);       b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0x33C);      b.pc += 4;
    *b.c++ = A_STR(5, 6, 0);           b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0x3C0);      b.pc += 4;
    *b.c++ = A_STR(5, 6, 0);           b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 1);          b.pc += 4;
    rom_emit_branch(&b, "i_fsc_add_ok", 0xEA000000u);
    uint32_t fsc_add_fail_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "fsc_add_fail_pc", fsc_add_fail_pc);
    *b.c++ = A_MOV_IMM(0, 0);          b.pc += 4;
    rom_emit_branch(&b, "i_fsc_add_fail", 0xEA000000u);

    uint32_t fsc_remove_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "fsc_remove_pc", fsc_remove_pc);
    *b.c++ = A_MOV_IMM(4, 0x338);      b.pc += 4;
    *b.c++ = A_LDR(4, 4, 0);           b.pc += 4;
    *b.c++ = A_MOV_IMM(5, 0x33C);      b.pc += 4;
    *b.c++ = A_LDR(5, 5, 0);           b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0);          b.pc += 4;
    uint32_t fsc_remove_loop = b.pc;
    *b.c++ = A_CMP_R(6, 5);            b.pc += 4;
    rom_emit_branch(&b, "i_fsc_rem_fail0", 0xAA000000u);
    *b.c++ = A_MOV_LSL(8, 6, 4);       b.pc += 4;
    *b.c++ = A_ADD_REG(8, 8, 4);       b.pc += 4;
    *b.c++ = A_LDR(9, 8, 0);           b.pc += 4;
    *b.c++ = A_CMP_R(9, 2);            b.pc += 4;
    rom_emit_branch(&b, "i_fsc_rem_found", 0x0A000000u);
    *b.c++ = A_ADD_IMM(6, 6, 1);       b.pc += 4;
    *b.c++ = A_B(b.pc, fsc_remove_loop); b.pc += 4;
    uint32_t fsc_rem_found_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "fsc_rem_found_pc", fsc_rem_found_pc);
    *b.c++ = A_SUB_IMM(5, 5, 1);       b.pc += 4;
    *b.c++ = A_MOV_IMM(9, 0x33C);      b.pc += 4;
    *b.c++ = A_STR(5, 9, 0);           b.pc += 4;
    *b.c++ = A_CMP_R(6, 5);            b.pc += 4;
    rom_emit_branch(&b, "i_fsc_rem_last", 0x0A000000u);
    *b.c++ = A_MOV_LSL(9, 5, 4);       b.pc += 4;
    *b.c++ = A_ADD_REG(9, 9, 4);       b.pc += 4;
    *b.c++ = A_LDR(10, 9, 0);  *b.c++ = A_STR(10, 8, 0);  b.pc += 8;
    *b.c++ = A_LDR(10, 9, 4);  *b.c++ = A_STR(10, 8, 4);  b.pc += 8;
    *b.c++ = A_LDR(10, 9, 8);  *b.c++ = A_STR(10, 8, 8);  b.pc += 8;
    *b.c++ = A_LDR(10, 9, 12); *b.c++ = A_STR(10, 8, 12); b.pc += 8;
    uint32_t fsc_rem_done_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "fsc_rem_done_pc", fsc_rem_done_pc);
    *b.c++ = A_MOV_IMM(9, 0x3C4);      b.pc += 4;
    *b.c++ = A_STR(5, 9, 0);           b.pc += 4;
    *b.c++ = A_MOV_IMM(9, 0x3C8);      b.pc += 4;
    *b.c++ = A_STR(2, 9, 0);           b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 1);          b.pc += 4;
    rom_emit_branch(&b, "i_fsc_rem_ok", 0xEA000000u);
    uint32_t fsc_rem_fail_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "fsc_rem_fail_pc", fsc_rem_fail_pc);
    *b.c++ = A_MOV_IMM(0, 0);          b.pc += 4;
    rom_emit_branch(&b, "i_fsc_rem_fail", 0xEA000000u);

    uint32_t fsc_readname_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "fsc_readname_pc", fsc_readname_pc);
    *b.c++ = A_MOV_IMM(4, 0x338);      b.pc += 4;
    *b.c++ = A_LDR(4, 4, 0);           b.pc += 4;   /* RAM mount table */
    *b.c++ = A_MOV_IMM(5, 0x33C);      b.pc += 4;
    *b.c++ = A_LDR(5, 5, 0);           b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0x324);      b.pc += 4;
    *b.c++ = A_LDR(6, 6, 0);           b.pc += 4;   /* active */
    *b.c++ = A_CMP_IMM(6, 0);          b.pc += 4;
    rom_emit_branch(&b, "i_fsc_rn_none0", 0x0A000000u);
    uint32_t fsc_rn_loop = b.pc;
    *b.c++ = A_CMP_IMM(5, 0);          b.pc += 4;
    rom_emit_branch(&b, "i_fsc_rn_none1", 0x0A000000u);
    *b.c++ = A_LDR(7, 4, 0);           b.pc += 4;
    *b.c++ = A_CMP_R(7, 6);            b.pc += 4;
    rom_emit_branch(&b, "i_fsc_rn_found", 0x0A000000u);
    *b.c++ = A_ADD_IMM(4, 4, 16);      b.pc += 4;
    *b.c++ = A_SUB_IMM(5, 5, 1);       b.pc += 4;
    *b.c++ = A_B(b.pc, fsc_rn_loop);     b.pc += 4;
    uint32_t fsc_rn_found_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "fsc_rn_found_pc", fsc_rn_found_pc);
    *b.c++ = A_LDR(1, 4, 4);           b.pc += 4;   /* name */
    *b.c++ = A_LDR(2, 4, 8);           b.pc += 4;   /* version */
    *b.c++ = A_MOV_REG(0, 7);          b.pc += 4;   /* number */
    *b.c++ = A_MOV_IMM(7, 0x348);      b.pc += 4;
    *b.c++ = A_STR(0, 7, 0);           b.pc += 4;   /* active marker */
    *b.c++ = A_MOV_IMM(6, 0x34C);      b.pc += 4;
    *b.c++ = A_LDR(7, 1, 0);           b.pc += 4;
    *b.c++ = A_STR(7, 6, 0);           b.pc += 4;   /* name-word marker */
    rom_emit_branch(&b, "i_fsc_rn_ok", 0xEA000000u);
    uint32_t fsc_rn_none_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "fsc_rn_none_pc", fsc_rn_none_pc);
    *b.c++ = A_MOV_IMM(0, 0);          b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0);          b.pc += 4;
    *b.c++ = A_MOV_IMM(2, 0);          b.pc += 4;
    rom_emit_branch(&b, "i_fsc_rn_none_done", 0xEA000000u);

    /* OS_Module: reason 6 claims a block, reason 7 frees it.  The heap is a
     * singly-linked list of blocks with {size, used, next} headers. */
    uint32_t module_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4;
    *b.c++ = A_CMP_IMM(0, 6);          b.pc += 4;
    rom_emit_branch(&b, "i_mod_claim", 0x0A000000u);
    *b.c++ = A_CMP_IMM(0, 7);          b.pc += 4;
    rom_emit_branch(&b, "i_mod_free", 0x0A000000u);
    rom_emit_branch(&b, "i_mod_done", 0xEA000000u);
    uint32_t module_claim_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "module_claim_pc", module_claim_pc);
    *b.c++ = A_ADD_IMM(3, 3, 3);       b.pc += 4;
    *b.c++ = A_LSR_IMM(3, 3, 2);       b.pc += 4;
    *b.c++ = A_MOV_LSL(3, 3, 2);       b.pc += 4;   /* round up to 4 */
    *b.c++ = A_CMP_IMM(3, 0);          b.pc += 4;
    rom_emit_branch(&b, "i_mod_fail0", 0x0A000000u);
    *b.c++ = A_MOV_IMM(4, 2);          b.pc += 4;
    *b.c++ = A_MOV_LSL(4, 4, 16);      b.pc += 4;   /* 0x20000 */
    uint32_t mod_loop = b.pc; rom_sym_set(&b, "mod_loop", mod_loop);
    *b.c++ = A_LDR(5, 4, 0);           b.pc += 4;   /* size */
    *b.c++ = A_CMP_R(5, 3);            b.pc += 4;
    rom_emit_branch(&b, "i_mod_small", 0xBA000000u);
    *b.c++ = A_LDR(6, 4, 4);           b.pc += 4;   /* used */
    *b.c++ = A_CMP_IMM(6, 0);          b.pc += 4;
    rom_emit_branch(&b, "i_mod_used", 0x1A000000u);
    *b.c++ = A_SUB_REG(7, 5, 3);       b.pc += 4;   /* remainder */
    *b.c++ = A_CMP_IMM(7, 28);         b.pc += 4;
    rom_emit_branch(&b, "i_mod_whole", 0xBA000000u);
    *b.c++ = A_STR(3, 4, 0);           b.pc += 4;   /* allocated size */
    *b.c++ = A_MOV_IMM(6, 1);          b.pc += 4;
    *b.c++ = A_STR(6, 4, 4);           b.pc += 4;
    *b.c++ = A_ADD_IMM(8, 4, 12);      b.pc += 4;
    *b.c++ = A_ADD_REG(8, 8, 3);       b.pc += 4;   /* new block */
    *b.c++ = A_SUB_IMM(7, 7, 12);      b.pc += 4;
    *b.c++ = A_STR(7, 8, 0);           b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0);          b.pc += 4;
    *b.c++ = A_STR(6, 8, 4);           b.pc += 4;
    *b.c++ = A_LDR(6, 4, 8);           b.pc += 4;
    *b.c++ = A_STR(6, 8, 8);           b.pc += 4;
    *b.c++ = A_STR(8, 4, 8);           b.pc += 4;
    rom_emit_branch(&b, "i_mod_alloc", 0xEA000000u);
    uint32_t mod_whole_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "mod_whole_pc", mod_whole_pc);
    *b.c++ = A_MOV_IMM(6, 1);          b.pc += 4;
    *b.c++ = A_STR(6, 4, 4);           b.pc += 4;
    uint32_t mod_alloc_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "mod_alloc_pc", mod_alloc_pc);
    *b.c++ = A_ADD_IMM(2, 4, 12);      b.pc += 4;   /* payload */
    *b.c++ = A_MOV_IMM(6, 0x39C);      b.pc += 4;
    *b.c++ = A_LDR(7, 6, 0);           b.pc += 4;
    *b.c++ = A_ADD_IMM(7, 7, 1);       b.pc += 4;
    *b.c++ = A_STR(7, 6, 0);           b.pc += 4;   /* claim count */
    rom_emit_branch(&b, "i_mod_ok", 0xEA000000u);
    uint32_t mod_next_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "mod_next_pc", mod_next_pc);
    *b.c++ = A_LDR(4, 4, 8);           b.pc += 4;
    *b.c++ = A_CMP_IMM(4, 0);          b.pc += 4;
    rom_emit_branch(&b, "i_mod_end", 0x1A000000u);
    uint32_t mod_fail_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "mod_fail_pc", mod_fail_pc);
    *b.c++ = A_MOV_IMM(2, 0);          b.pc += 4;
    rom_emit_branch(&b, "i_mod_fail", 0xEA000000u);
    uint32_t mod_free_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "mod_free_pc", mod_free_pc);
    *b.c++ = A_SUB_IMM(4, 2, 12);      b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0);          b.pc += 4;
    *b.c++ = A_STR(6, 4, 4);           b.pc += 4;   /* mark free */
    rom_emit_branch(&b, "i_mod_free_done", 0xEA000000u);
    rom_patch_name(&b, "i_mod_claim", "module_claim_pc");
    rom_patch_name(&b, "i_mod_free", "mod_free_pc");
    rom_patch_name(&b, "i_mod_fail0", "mod_fail_pc");
    rom_patch_name(&b, "i_mod_small", "mod_next_pc");
    rom_patch_name(&b, "i_mod_used", "mod_next_pc");
    rom_patch_name(&b, "i_mod_whole", "mod_whole_pc");
    rom_patch_name(&b, "i_mod_alloc", "mod_alloc_pc");
    rom_patch_name(&b, "i_mod_end", "mod_loop");

    /* OS_ReadVarVal: r0 = name, r1 = buffer.  Integer variables live in an
     * eight-entry table of {name pointer, value}. */
    uint32_t readvar_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4;
    *b.c++ = A_MOV_REG(4, 0);          b.pc += 4;
    *b.c++ = A_MOV_REG(5, 1);          b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0x19);       b.pc += 4;
    *b.c++ = A_MOV_LSL(6, 6, 8);       b.pc += 4;   /* 0x1900 */
    *b.c++ = A_ADD_IMM(6, 6, 0x80);    b.pc += 4;   /* 0x1980 */
    *b.c++ = A_MOV_IMM(7, 0x19);       b.pc += 4;
    *b.c++ = A_MOV_LSL(7, 7, 8);       b.pc += 4;
    *b.c++ = A_ADD_IMM(7, 7, 0xC0);    b.pc += 4;   /* 0x19C0 */
    *b.c++ = A_LDR(7, 7, 0);           b.pc += 4;   /* count */
    *b.c++ = A_MOV_IMM(8, 0);          b.pc += 4;
    uint32_t vdu_rv_loop = b.pc;
    *b.c++ = A_CMP_R(8, 7);            b.pc += 4;
    rom_emit_branch(&b, "i_rv_next0", 0xAA000000u);
    *b.c++ = A_LDR(9, 6, 0);           b.pc += 4;   /* name */
    *b.c++ = A_MOV_REG(0, 4);          b.pc += 4;
    *b.c++ = A_MOV_REG(1, 9);          b.pc += 4;
    uint32_t rv_cmp = b.pc;
    *b.c++ = A_LDRB_POST(2, 0, 1);     b.pc += 4;
    *b.c++ = A_LDRB_POST(3, 1, 1);     b.pc += 4;
    *b.c++ = A_CMP_IMM(2, 0);          b.pc += 4;
    rom_emit_branch(&b, "i_rv_endcmp", 0x0A000000u);
    *b.c++ = A_ORR_IMM(2, 2, 0x20);    b.pc += 4;
    *b.c++ = A_ORR_IMM(3, 3, 0x20);    b.pc += 4;
    *b.c++ = A_CMP_R(2, 3);            b.pc += 4;
    rom_emit_branch(&b, "i_rv_next1", 0x1A000000u);
    *b.c++ = A_B(b.pc, rv_cmp);          b.pc += 4;
    uint32_t rv_endcmp_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "rv_endcmp_pc", rv_endcmp_pc);
    *b.c++ = A_CMP_IMM(3, 0);          b.pc += 4;
    rom_emit_branch(&b, "i_rv_next2", 0x1A000000u);
    *b.c++ = A_LDR(10, 6, 4);          b.pc += 4;   /* value */
    *b.c++ = A_STR(10, 5, 0);          b.pc += 4;   /* to caller buffer */
    *b.c++ = A_MOV_IMM(9, 0x19);       b.pc += 4;
    *b.c++ = A_MOV_LSL(9, 9, 8);       b.pc += 4;
    *b.c++ = A_ADD_IMM(9, 9, 0xC8);    b.pc += 4;   /* 0x19C8 */
    *b.c++ = A_STR(10, 9, 0);          b.pc += 4;   /* read value marker */
    *b.c++ = A_MOV_IMM(9, 0x19);       b.pc += 4;
    *b.c++ = A_MOV_LSL(9, 9, 8);       b.pc += 4;
    *b.c++ = A_ADD_IMM(9, 9, 0xC4);    b.pc += 4;   /* 0x19C4 */
    *b.c++ = A_MOV_IMM(10, 1);         b.pc += 4;
    *b.c++ = A_STR(10, 9, 0);          b.pc += 4;   /* read marker */
    *b.c++ = A_MOV_IMM(2, 4);          b.pc += 4;
    rom_emit_branch(&b, "i_rv_ok", 0xEA000000u);
    uint32_t rv_next_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "rv_next_pc", rv_next_pc);
    *b.c++ = A_ADD_IMM(6, 6, 8);       b.pc += 4;
    *b.c++ = A_ADD_IMM(8, 8, 1);       b.pc += 4;
    *b.c++ = A_B(b.pc, vdu_rv_loop);     b.pc += 4;
    uint32_t rv_none_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "rv_none_pc", rv_none_pc);
    *b.c++ = A_MOV_IMM(2, 0);          b.pc += 4;
    *b.c++ = A_MOV_IMM(9, 0x19);       b.pc += 4;
    *b.c++ = A_MOV_LSL(9, 9, 8);       b.pc += 4;
    *b.c++ = A_ADD_IMM(9, 9, 0xC4);    b.pc += 4;
    *b.c++ = A_MOV_IMM(10, 0);         b.pc += 4;
    *b.c++ = A_STR(10, 9, 0);          b.pc += 4;
    rom_emit_branch(&b, "i_rv_none_done", 0xEA000000u);
    rom_patch_name(&b, "i_rv_next0", "rv_none_pc");
    rom_patch_name(&b, "i_rv_next1", "rv_next_pc");
    rom_patch_name(&b, "i_rv_next2", "rv_next_pc");
    rom_patch_name(&b, "i_rv_endcmp", "rv_endcmp_pc");

    /* OS_SetVarVal: r0 = name, r1 = integer value. */
    uint32_t setvar_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4;
    *b.c++ = A_MOV_REG(4, 0);          b.pc += 4;
    *b.c++ = A_MOV_REG(5, 1);          b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0x19);       b.pc += 4;
    *b.c++ = A_MOV_LSL(6, 6, 8);       b.pc += 4;
    *b.c++ = A_ADD_IMM(6, 6, 0x80);    b.pc += 4;
    *b.c++ = A_MOV_IMM(7, 0x19);       b.pc += 4;
    *b.c++ = A_MOV_LSL(7, 7, 8);       b.pc += 4;
    *b.c++ = A_ADD_IMM(7, 7, 0xC0);    b.pc += 4;
    *b.c++ = A_LDR(8, 7, 0);           b.pc += 4;   /* count */
    *b.c++ = A_MOV_IMM(9, 0);          b.pc += 4;
    uint32_t sv_loop = b.pc;
    *b.c++ = A_CMP_R(9, 8);            b.pc += 4;
    rom_emit_branch(&b, "i_sv_new", 0xAA000000u);
    *b.c++ = A_LDR(10, 6, 0);          b.pc += 4;
    *b.c++ = A_MOV_REG(0, 4);          b.pc += 4;
    *b.c++ = A_MOV_REG(1, 10);         b.pc += 4;
    uint32_t sv_cmp = b.pc;
    *b.c++ = A_LDRB_POST(2, 0, 1);     b.pc += 4;
    *b.c++ = A_LDRB_POST(3, 1, 1);     b.pc += 4;
    *b.c++ = A_CMP_IMM(2, 0);          b.pc += 4;
    rom_emit_branch(&b, "i_sv_endcmp", 0x0A000000u);
    *b.c++ = A_ORR_IMM(2, 2, 0x20);    b.pc += 4;
    *b.c++ = A_ORR_IMM(3, 3, 0x20);    b.pc += 4;
    *b.c++ = A_CMP_R(2, 3);            b.pc += 4;
    rom_emit_branch(&b, "i_sv_next1", 0x1A000000u);
    *b.c++ = A_B(b.pc, sv_cmp);          b.pc += 4;
    uint32_t sv_endcmp_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "sv_endcmp_pc", sv_endcmp_pc);
    *b.c++ = A_CMP_IMM(3, 0);          b.pc += 4;
    rom_emit_branch(&b, "i_sv_next2", 0x1A000000u);
    *b.c++ = A_STR(5, 6, 4);           b.pc += 4;   /* update value */
    rom_emit_branch(&b, "i_sv_ok", 0xEA000000u);
    uint32_t sv_next_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "sv_next_pc", sv_next_pc);
    *b.c++ = A_ADD_IMM(6, 6, 8);       b.pc += 4;
    *b.c++ = A_ADD_IMM(9, 9, 1);       b.pc += 4;
    *b.c++ = A_B(b.pc, sv_loop);         b.pc += 4;
    uint32_t sv_new_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "sv_new_pc", sv_new_pc);
    *b.c++ = A_CMP_IMM(8, 8);          b.pc += 4;
    rom_emit_branch(&b, "i_sv_full", 0xAA000000u);
    *b.c++ = A_MOV_LSL(6, 8, 3);       b.pc += 4;
    *b.c++ = A_ADD_IMM(6, 6, 0x1980u); b.pc += 4;
    *b.c++ = A_STR(4, 6, 0);           b.pc += 4;   /* name */
    *b.c++ = A_STR(5, 6, 4);           b.pc += 4;   /* value */
    *b.c++ = A_ADD_IMM(8, 8, 1);       b.pc += 4;
    *b.c++ = A_STR(8, 7, 0);           b.pc += 4;   /* count */
    rom_emit_branch(&b, "i_sv_full_done", 0xEA000000u);
    rom_patch_name(&b, "i_sv_new", "sv_new_pc");
    rom_patch_name(&b, "i_sv_next1", "sv_next_pc");
    rom_patch_name(&b, "i_sv_next2", "sv_next_pc");
    rom_patch_name(&b, "i_sv_endcmp", "sv_endcmp_pc");

    /* OS_ReadMonotonicTime: return the IRQ-maintained tick count. */
    uint32_t tick_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4;
    *b.c++ = A_MOV_IMM(2, 0x3A0);     b.pc += 4;
    *b.c++ = A_LDR(0, 2, 0);          b.pc += 4;
    rom_emit_branch(&b, "i_tick_done", 0xEA000000u);

    /* OS_ReadUnsigned (PRM Vol 1): R0 = base 2-36 with flags, R1 = string.
     * Supports a leading '&' for hexadecimal.  On exit R0 is preserved,
     * R1 points at the terminator and R2 holds the value. */
    uint32_t readnum_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4;
    *b.c++ = A_MOV_REG(7, 0); b.pc += 4;
    *b.c++ = A_AND_IMM(6, 0, 0x3F); b.pc += 4;
    *b.c++ = A_CMP_IMM(6, 2); b.pc += 4;
    rom_emit_branch(&b, "i_rn_blo", 0xAA000000u);
    *b.c++ = A_MOV_IMM(6, 10); b.pc += 4;
    uint32_t rn_base_lo_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "rn_base_lo_pc", rn_base_lo_pc);
    *b.c++ = A_CMP_IMM(6, 36); b.pc += 4;
    rom_emit_branch(&b, "i_rn_bhi", 0xDA000000u);
    *b.c++ = A_MOV_IMM(6, 10); b.pc += 4;
    uint32_t rn_base_hi_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "rn_base_hi_pc", rn_base_hi_pc);
    *b.c++ = A_MOV_REG(4, 1); b.pc += 4;
    *b.c++ = A_MOV_IMM(5, 0); b.pc += 4;
    *b.c++ = A_LDRB(0, 4, 0); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0x26); b.pc += 4;
    rom_emit_branch(&b, "i_rn_notamp", 0x1A000000u);
    *b.c++ = A_MOV_IMM(6, 16); b.pc += 4;
    *b.c++ = A_ADD_IMM(4, 4, 1); b.pc += 4;
    rom_emit_branch(&b, "i_rn_amp_done", 0xEA000000u);

    /* Optional base_digits prefix (e.g. 2_1010). */
    uint32_t rn_prefix_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "rn_prefix_pc", rn_prefix_pc);
    *b.c++ = A_MOV_REG(10, 4); b.pc += 4;
    *b.c++ = A_MOV_IMM(8, 0); b.pc += 4;
    uint32_t rn_prefix_loop = b.pc;
    *b.c++ = A_LDRB(0, 10, 0); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0x30); b.pc += 4;
    rom_emit_branch(&b, "i_rn_p1", 0xBA000000u);
    *b.c++ = A_CMP_IMM(0, 0x39); b.pc += 4;
    rom_emit_branch(&b, "i_rn_p2", 0xCA000000u);
    *b.c++ = A_SUB_IMM(9, 0, 0x30); b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 10); b.pc += 4;
    *b.c++ = A_MUL(8, 8, 0); b.pc += 4;
    *b.c++ = A_ADD_REG(8, 8, 9); b.pc += 4;
    *b.c++ = A_ADD_IMM(10, 10, 1); b.pc += 4;
    *b.c++ = A_B(b.pc, rn_prefix_loop); b.pc += 4;
    uint32_t rn_prefix_done_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "rn_prefix_done_pc", rn_prefix_done_pc);
    *b.c++ = A_LDRB(0, 10, 0); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0x5F); b.pc += 4;   /* '_' */
    rom_emit_branch(&b, "i_rn_p3", 0x1A000000u);
    *b.c++ = A_CMP_IMM(8, 2); b.pc += 4;
    rom_emit_branch(&b, "i_rn_p4", 0xBA000000u);
    *b.c++ = A_CMP_IMM(8, 36); b.pc += 4;
    rom_emit_branch(&b, "i_rn_p5", 0xCA000000u);
    *b.c++ = A_MOV_REG(6, 8); b.pc += 4;
    *b.c++ = A_ADD_IMM(4, 10, 1); b.pc += 4;
    uint32_t rn_prefix_none_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "rn_prefix_none_pc", rn_prefix_none_pc);

    uint32_t rn_loop_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "rn_loop_pc", rn_loop_pc);
    *b.c++ = A_LDRB(0, 4, 0); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0x30); b.pc += 4;
    rom_emit_branch(&b, "i_rn_d1", 0xBA000000u);
    *b.c++ = A_CMP_IMM(0, 0x39); b.pc += 4;
    rom_emit_branch(&b, "i_rn_dec", 0xDA000000u);
    *b.c++ = A_ORR_IMM(0, 0, 0x20); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0x61); b.pc += 4;
    rom_emit_branch(&b, "i_rn_d2", 0xBA000000u);
    *b.c++ = A_CMP_IMM(0, 0x7A); b.pc += 4;
    rom_emit_branch(&b, "i_rn_d3", 0xCA000000u);
    *b.c++ = A_SUB_IMM(9, 0, 0x57); b.pc += 4;
    rom_emit_branch(&b, "i_rn_have", 0xEA000000u);
    uint32_t rn_dec_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "rn_dec_pc", rn_dec_pc);
    *b.c++ = A_SUB_IMM(9, 0, 0x30); b.pc += 4;
    uint32_t rn_have_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "rn_have_pc", rn_have_pc);
    *b.c++ = A_CMP_R(9, 6); b.pc += 4;
    rom_emit_branch(&b, "i_rn_d4", 0xAA000000u);
    *b.c++ = A_MUL(5, 5, 6); b.pc += 4;
    *b.c++ = A_ADD_REG(5, 5, 9); b.pc += 4;
    *b.c++ = A_ADD_IMM(4, 4, 1); b.pc += 4;
    *b.c++ = A_B(b.pc, rn_loop_pc); b.pc += 4;
    uint32_t rn_done_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "rn_done_pc", rn_done_pc);
    *b.c++ = A_MOV_REG(0, 7); b.pc += 4;
    *b.c++ = A_MOV_REG(1, 4); b.pc += 4;
    *b.c++ = A_MOV_REG(2, 5); b.pc += 4;
    rom_emit_branch(&b, "i_rn_ret", 0xEA000000u);
    rom_patch_name(&b, "i_rn_blo", "rn_base_lo_pc");
    rom_patch_name(&b, "i_rn_bhi", "rn_base_hi_pc");
    rom_patch_name(&b, "i_rn_notamp", "rn_prefix_pc");
    rom_patch_name(&b, "i_rn_d1", "rn_done_pc");
    rom_patch_name(&b, "i_rn_dec", "rn_dec_pc");
    rom_patch_name(&b, "i_rn_d2", "rn_done_pc");
    rom_patch_name(&b, "i_rn_d3", "rn_done_pc");
    rom_patch_name(&b, "i_rn_have", "rn_have_pc");
    rom_patch_name(&b, "i_rn_d4", "rn_done_pc");
    rom_patch_name(&b, "i_rn_amp_done", "rn_loop_pc");
    rom_patch_name(&b, "i_rn_p1", "rn_prefix_done_pc");
    rom_patch_name(&b, "i_rn_p2", "rn_prefix_done_pc");
    rom_patch_name(&b, "i_rn_p3", "rn_prefix_none_pc");
    rom_patch_name(&b, "i_rn_p4", "rn_prefix_none_pc");
    rom_patch_name(&b, "i_rn_p5", "rn_prefix_none_pc");

    /* OS_ReadSysInfo (SWI &58): reason 9 returns version strings. */
    uint32_t readsysinfo_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4;
    *b.c++ = A_CMP_IMM(0, 9); b.pc += 4;
    rom_emit_branch(&b, "i_rsi_reason", 0x1A000000u);
    *b.c++ = A_CMP_IMM(1, 8); b.pc += 4;
    rom_emit_branch(&b, "i_rsi_bad", 0xAA000000u);
    *b.c++ = A_MOV_IMM(2, 0x38); b.pc += 4;
    *b.c++ = A_MOV_LSL(2, 2, 20); b.pc += 4;
    *b.c++ = A_ADD_IMM(2, 2, R2_SYSINFO_TABLE_OFF & 0xFF0000u); b.pc += 4;
    *b.c++ = A_ADD_IMM(2, 2, R2_SYSINFO_TABLE_OFF & 0xFF00u); b.pc += 4;
    *b.c++ = A_ADD_IMM(2, 2, R2_SYSINFO_TABLE_OFF & 0xFFu); b.pc += 4;
    *b.c++ = A_MOV_LSL(3, 1, 2); b.pc += 4;
    *b.c++ = A_LDR_REG(0, 2, 3); b.pc += 4;
    rom_emit_branch(&b, "i_rsi_ret", 0xEA000000u);
    uint32_t rsi_zero_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "rsi_zero_pc", rsi_zero_pc);
    *b.c++ = A_MOV_IMM(0, 0); b.pc += 4;
    rom_emit_branch(&b, "i_rsi_ret2", 0xEA000000u);

    /* Keyboard translation and ring buffer.
     * State at 0x1680: +0 head, +4 tail, +8 count, +12 modifiers
     * (bit0 shift, bit1 caps); ring at 0x1690 (32 bytes). */
    uint32_t key_feed_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "key_feed_pc", key_feed_pc);
    *b.c++ = A_STMDB(13, 0x47FFu); b.pc += 4;   /* save r0-r10, lr */
    *b.c++ = A_MOV_IMM(4, 0x16); b.pc += 4;
    *b.c++ = A_MOV_LSL(4, 4, 8); b.pc += 4;
    *b.c++ = A_ADD_IMM(4, 4, 0x80); b.pc += 4;
    *b.c++ = A_MOV_REG(1, 0); b.pc += 4;
    *b.c++ = A_TST_IMM(1, 0x80); b.pc += 4;
    rom_emit_branch(&b, "i_kf_break_20", 0x1A000000u);
    *b.c++ = A_MOV_REG(2, 1); b.pc += 4;
    *b.c++ = A_MOV_REG(6, 2); b.pc += 4;
    *b.c++ = A_LSR_IMM(6, 6, 3); b.pc += 4;
    *b.c++ = A_AND_IMM(7, 2, 7); b.pc += 4;
    *b.c++ = A_MOV_IMM(8, 1); b.pc += 4;
    *b.c++ = A_MOV_LSL_REG(8, 8, 7); b.pc += 4;
    *b.c++ = A_ADD_IMM(9, 4, 0x30); b.pc += 4;
    *b.c++ = A_ADD_REG(9, 9, 6); b.pc += 4;
    *b.c++ = A_LDRB(0, 9, 0); b.pc += 4;
    *b.c++ = A_ORR_REG(0, 0, 8); b.pc += 4;
    *b.c++ = A_STRB(0, 9, 0); b.pc += 4;
    *b.c++ = A_CMP_IMM(2, 3); b.pc += 4;
    rom_emit_branch(&b, "i_kf_shift_32", 0x0A000000u);
    *b.c++ = A_CMP_IMM(2, 6); b.pc += 4;
    rom_emit_branch(&b, "i_kf_shift_40", 0x0A000000u);
    *b.c++ = A_CMP_IMM(2, 4); b.pc += 4;
    rom_emit_branch(&b, "i_kf_ctrl_44", 0x0A000000u);
    *b.c++ = A_CMP_IMM(2, 7); b.pc += 4;
    rom_emit_branch(&b, "i_kf_ctrl_48", 0x0A000000u);
    *b.c++ = A_CMP_IMM(2, 5); b.pc += 4;
    rom_emit_branch(&b, "i_kf_alt_52", 0x0A000000u);
    *b.c++ = A_CMP_IMM(2, 8); b.pc += 4;
    rom_emit_branch(&b, "i_kf_alt_56", 0x0A000000u);
    *b.c++ = A_CMP_IMM(2, 112); b.pc += 4;
    rom_emit_branch(&b, "i_kf_esc", 0x1A000000u);
    *b.c++ = A_MOV_IMM(0, 0x16); b.pc += 4;
    *b.c++ = A_MOV_LSL(0, 0, 8); b.pc += 4;
    *b.c++ = A_ADD_IMM(0, 0, 0xC0); b.pc += 4;
    *b.c++ = A_LDRB(3, 0, 0); b.pc += 4;
    *b.c++ = A_TST_IMM(3, 2); b.pc += 4;
    uint32_t kf_esc_off_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4;
    rom_emit_branch(&b, "i_kf_esc_off", 0x0A000000u);
    *b.c++ = A_ORR_IMM(3, 3, 1); b.pc += 4;
    *b.c++ = A_STRB(3, 0, 0); b.pc += 4;
    uint32_t kf_esc_ok_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "kf_esc_ok_pc", kf_esc_ok_pc);
    *b.c++ = A_CMP_IMM(2, 64); b.pc += 4;
    rom_emit_branch(&b, "i_kf_caps_48", 0x0A000000u);
    *b.c++ = A_LDRB(3, 4, 12); b.pc += 4;
    *b.c++ = A_TST_IMM(3, 1); b.pc += 4;
    rom_emit_branch(&b, "i_kf_hi_60", 0x1A000000u);
    *b.c++ = A_TST_IMM(3, 2); b.pc += 4;
    rom_emit_branch(&b, "i_kf_lo_68", 0x0A000000u);
    *b.c++ = A_MOV_IMM(5, 0x72); b.pc += 4;
    *b.c++ = A_MOV_LSL(5, 5, 12); b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 0x38); b.pc += 4;
    *b.c++ = A_MOV_LSL(0, 0, 20); b.pc += 4;
    *b.c++ = A_ORR_REG(5, 5, 0); b.pc += 4;
    *b.c++ = A_LDRB_REG(1, 5, 2); b.pc += 4;
    *b.c++ = A_CMP_IMM(1, 0x61); b.pc += 4;
    rom_emit_branch(&b, "i_kf_lo_88", 0xBA000000u);
    *b.c++ = A_CMP_IMM(1, 0x7A); b.pc += 4;
    rom_emit_branch(&b, "i_kf_lo_96", 0xCA000000u);
    rom_emit_branch(&b, "i_kf_hi_100", 0xEA000000u);
    uint32_t kf_hi = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "kf_hi", kf_hi);
    *b.c++ = A_MOV_IMM(5, 0x72); b.pc += 4;
    *b.c++ = A_MOV_LSL(5, 5, 12); b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 0x38); b.pc += 4;
    *b.c++ = A_MOV_LSL(0, 0, 20); b.pc += 4;
    *b.c++ = A_ORR_REG(5, 5, 0); b.pc += 4;
    *b.c++ = A_ADD_IMM(5, 5, 0x80); b.pc += 4;
    rom_emit_branch(&b, "i_kf_load_116", 0xEA000000u);
    uint32_t kf_lo = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "kf_lo", kf_lo);
    *b.c++ = A_MOV_IMM(5, 0x72); b.pc += 4;
    *b.c++ = A_MOV_LSL(5, 5, 12); b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 0x38); b.pc += 4;
    *b.c++ = A_MOV_LSL(0, 0, 20); b.pc += 4;
    *b.c++ = A_ORR_REG(5, 5, 0); b.pc += 4;
    uint32_t kf_load = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "kf_load", kf_load);
    *b.c++ = A_LDRB_REG(1, 5, 2); b.pc += 4;
    *b.c++ = A_CMP_IMM(1, 0xFF); b.pc += 4;
    rom_emit_branch(&b, "i_kf_done_136", 0x0A000000u);
    *b.c++ = A_LDRB(3, 4, 12); b.pc += 4;
    *b.c++ = A_TST_IMM(3, 4); b.pc += 4;
    rom_emit_branch(&b, "i_kf_noc", 0x0A000000u);
    *b.c++ = A_CMP_IMM(1, 0x61); b.pc += 4;
    rom_emit_branch(&b, "i_kf_c1", 0xBA000000u);
    *b.c++ = A_CMP_IMM(1, 0x7A); b.pc += 4;
    rom_emit_branch(&b, "i_kf_c2", 0xCA000000u);
    *b.c++ = A_SUB_IMM(1, 1, 0x20); b.pc += 4;
    uint32_t kf_c1_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "kf_c1_pc", kf_c1_pc);
    *b.c++ = A_CMP_IMM(1, 0x40); b.pc += 4;
    rom_emit_branch(&b, "i_kf_c3", 0xBA000000u);
    *b.c++ = A_CMP_IMM(1, 0x5F); b.pc += 4;
    rom_emit_branch(&b, "i_kf_c4", 0xCA000000u);
    *b.c++ = A_AND_IMM(1, 1, 0x1F); b.pc += 4;
    uint32_t kf_noc_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "kf_noc_pc", kf_noc_pc);
    *b.c++ = A_LDRB(2, 4, 8); b.pc += 4;
    *b.c++ = A_CMP_IMM(2, 32); b.pc += 4;
    rom_emit_branch(&b, "i_kf_done_148", 0xAA000000u);
    *b.c++ = A_LDRB(3, 4, 0); b.pc += 4;
    *b.c++ = A_ADD_REG(3, 3, 2); b.pc += 4;
    *b.c++ = A_AND_IMM(3, 3, 31); b.pc += 4;
    *b.c++ = A_ADD_IMM(5, 4, 0x10); b.pc += 4;
    *b.c++ = A_STRB_REG(1, 5, 3); b.pc += 4;
    *b.c++ = A_ADD_IMM(2, 2, 1); b.pc += 4;
    *b.c++ = A_STRB(2, 4, 8); b.pc += 4;
    rom_emit_branch(&b, "i_kf_done_184", 0xEA000000u);
    uint32_t kf_ctrl_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "kf_ctrl_pc", kf_ctrl_pc);
    *b.c++ = A_LDRB(3, 4, 12); b.pc += 4;
    *b.c++ = A_ORR_IMM(3, 3, 4); b.pc += 4;
    *b.c++ = A_STRB(3, 4, 12); b.pc += 4;
    rom_emit_branch(&b, "i_kf_ctrl_done", 0xEA000000u);
    uint32_t kf_alt_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "kf_alt_pc", kf_alt_pc);
    *b.c++ = A_LDRB(3, 4, 12); b.pc += 4;
    *b.c++ = A_ORR_IMM(3, 3, 8); b.pc += 4;
    *b.c++ = A_STRB(3, 4, 12); b.pc += 4;
    rom_emit_branch(&b, "i_kf_alt_done", 0xEA000000u);
    uint32_t kf_shift = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "kf_shift", kf_shift);
    *b.c++ = A_LDRB(3, 4, 12); b.pc += 4;
    *b.c++ = A_ORR_IMM(3, 3, 1); b.pc += 4;
    *b.c++ = A_STRB(3, 4, 12); b.pc += 4;
    rom_emit_branch(&b, "i_kf_done_200", 0xEA000000u);
    uint32_t kf_caps = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "kf_caps", kf_caps);
    *b.c++ = A_LDRB(3, 4, 12); b.pc += 4;
    *b.c++ = A_EOR_IMM(3, 3, 2); b.pc += 4;
    *b.c++ = A_STRB(3, 4, 12); b.pc += 4;
    rom_emit_branch(&b, "i_kf_done_216", 0xEA000000u);
    uint32_t kf_break = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "kf_break", kf_break);
    *b.c++ = A_AND_IMM(2, 1, 0x7F); b.pc += 4;
    *b.c++ = A_MOV_REG(6, 2); b.pc += 4;
    *b.c++ = A_LSR_IMM(6, 6, 3); b.pc += 4;
    *b.c++ = A_AND_IMM(7, 2, 7); b.pc += 4;
    *b.c++ = A_MOV_IMM(8, 1); b.pc += 4;
    *b.c++ = A_MOV_LSL_REG(8, 8, 7); b.pc += 4;
    *b.c++ = A_ADD_IMM(9, 4, 0x30); b.pc += 4;
    *b.c++ = A_ADD_REG(9, 9, 6); b.pc += 4;
    *b.c++ = A_LDRB(0, 9, 0); b.pc += 4;
    *b.c++ = A_BIC_REG(0, 0, 8); b.pc += 4;
    *b.c++ = A_STRB(0, 9, 0); b.pc += 4;
    *b.c++ = A_CMP_IMM(2, 3); b.pc += 4;
    rom_emit_branch(&b, "i_kf_clshift_228", 0x0A000000u);
    *b.c++ = A_CMP_IMM(2, 6); b.pc += 4;
    rom_emit_branch(&b, "i_kf_clshift_236", 0x0A000000u);
    *b.c++ = A_CMP_IMM(2, 4); b.pc += 4;
    rom_emit_branch(&b, "i_kf_clctrl_244", 0x0A000000u);
    *b.c++ = A_CMP_IMM(2, 7); b.pc += 4;
    rom_emit_branch(&b, "i_kf_clctrl_248", 0x0A000000u);
    *b.c++ = A_CMP_IMM(2, 5); b.pc += 4;
    rom_emit_branch(&b, "i_kf_clalt_252", 0x0A000000u);
    *b.c++ = A_CMP_IMM(2, 8); b.pc += 4;
    rom_emit_branch(&b, "i_kf_clalt_256", 0x0A000000u);
    rom_emit_branch(&b, "i_kf_done_240", 0xEA000000u);
    uint32_t kf_clctrl_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "kf_clctrl_pc", kf_clctrl_pc);
    *b.c++ = A_LDRB(3, 4, 12); b.pc += 4;
    *b.c++ = A_AND_IMM(3, 3, 0xFB); b.pc += 4;
    *b.c++ = A_STRB(3, 4, 12); b.pc += 4;
    rom_emit_branch(&b, "i_kf_clctrl_done", 0xEA000000u);
    uint32_t kf_clalt_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "kf_clalt_pc", kf_clalt_pc);
    *b.c++ = A_LDRB(3, 4, 12); b.pc += 4;
    *b.c++ = A_AND_IMM(3, 3, 0xF7); b.pc += 4;
    *b.c++ = A_STRB(3, 4, 12); b.pc += 4;
    rom_emit_branch(&b, "i_kf_clalt_done", 0xEA000000u);
    uint32_t kf_clshift = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "kf_clshift", kf_clshift);
    *b.c++ = A_LDRB(3, 4, 12); b.pc += 4;
    *b.c++ = A_AND_IMM(3, 3, 0xFE); b.pc += 4;
    *b.c++ = A_STRB(3, 4, 12); b.pc += 4;
    uint32_t kf_done = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "kf_done", kf_done);
    *b.c++ = A_LDMIA(13, 0x47FFu); b.pc += 4;
    *b.c++ = A_MOV_REG(15, 14); b.pc += 4;
    uint32_t key_scan_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4;
    *b.c++ = A_STMDB(13, 0x5000u); b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 0x32); b.pc += 4;
    *b.c++ = A_MOV_LSL(12, 12, 20); b.pc += 4;
    uint32_t ks_loop = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "ks_loop", ks_loop);
    *b.c++ = A_LDRB(0, 12, 0x20); b.pc += 4;
    *b.c++ = A_TST_IMM(0, 0x80); b.pc += 4;
    rom_emit_branch(&b, "i_ks_done_280", 0x0A000000u);
    *b.c++ = A_LDRB(0, 12, 4); b.pc += 4;
    rom_emit_branch(&b, "i_kf_entry_312", 0xEB000000u);
    rom_emit_branch(&b, "i_ks_loop_316", 0xEA000000u);
    uint32_t ks_done = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "ks_done", ks_done);
    *b.c++ = A_LDMIA(13, 0x5000u); b.pc += 4;
    *b.c++ = A_MOV_REG(15, 14); b.pc += 4;
    rom_patch_name(&b, "i_kf_break_20", "kf_break");
    rom_patch_name(&b, "i_kf_shift_32", "kf_shift");
    rom_patch_name(&b, "i_kf_shift_40", "kf_shift");
    rom_patch_name(&b, "i_kf_caps_48", "kf_caps");
    rom_patch_name(&b, "i_kf_hi_60", "kf_hi");
    rom_patch_name(&b, "i_kf_lo_68", "kf_lo");
    rom_patch_name(&b, "i_kf_lo_88", "kf_lo");
    rom_patch_name(&b, "i_kf_lo_96", "kf_lo");
    rom_patch_name(&b, "i_kf_hi_100", "kf_hi");
    rom_patch_name(&b, "i_kf_load_116", "kf_load");
    rom_patch_name(&b, "i_kf_done_136", "kf_done");
    rom_patch_name(&b, "i_kf_ctrl_44", "kf_ctrl_pc");
    rom_patch_name(&b, "i_kf_ctrl_48", "kf_ctrl_pc");
    rom_patch_name(&b, "i_kf_alt_52", "kf_alt_pc");
    rom_patch_name(&b, "i_kf_alt_56", "kf_alt_pc");
    rom_patch_name(&b, "i_kf_esc", "kf_esc_ok_pc");
    rom_patch_name(&b, "i_kf_esc_off", "kf_esc_ok_pc");
    rom_patch_name(&b, "i_kf_ctrl_done", "kf_done");
    rom_patch_name(&b, "i_kf_alt_done", "kf_done");
    rom_patch_name(&b, "i_kf_clctrl_244", "kf_clctrl_pc");
    rom_patch_name(&b, "i_kf_clctrl_248", "kf_clctrl_pc");
    rom_patch_name(&b, "i_kf_clalt_252", "kf_clalt_pc");
    rom_patch_name(&b, "i_kf_clalt_256", "kf_clalt_pc");
    rom_patch_name(&b, "i_kf_clctrl_done", "kf_done");
    rom_patch_name(&b, "i_kf_clalt_done", "kf_done");
    rom_patch_name(&b, "i_kf_noc", "kf_noc_pc");
    rom_patch_name(&b, "i_kf_c1", "kf_c1_pc");
    rom_patch_name(&b, "i_kf_c2", "kf_c1_pc");
    rom_patch_name(&b, "i_kf_c3", "kf_noc_pc");
    rom_patch_name(&b, "i_kf_c4", "kf_noc_pc");
    rom_patch_name(&b, "i_kf_done_148", "kf_done");
    rom_patch_name(&b, "i_kf_done_184", "kf_done");
    rom_patch_name(&b, "i_kf_done_200", "kf_done");
    rom_patch_name(&b, "i_kf_done_216", "kf_done");
    rom_patch_name(&b, "i_kf_clshift_228", "kf_clshift");
    rom_patch_name(&b, "i_kf_clshift_236", "kf_clshift");
    rom_patch_name(&b, "i_kf_done_240", "kf_done");
    rom_patch_name(&b, "i_ks_done_280", "ks_done");
    rom_patch_name(&b, "i_kf_entry_312", "key_feed_pc");
    rom_patch_name(&b, "i_ks_loop_316", "ks_loop");

    /* OS_ReadEscapeState (SWI 44): R0 = pending escape (0/1). */
    uint32_t readesc_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "readesc_pc", readesc_pc);
    *b.c++ = A_MOV_IMM(3, 0x16); b.pc += 4;
    *b.c++ = A_MOV_LSL(3, 3, 8); b.pc += 4;
    *b.c++ = A_ADD_IMM(3, 3, 0xC0); b.pc += 4;
    *b.c++ = A_LDRB(0, 3, 0); b.pc += 4;
    *b.c++ = A_AND_IMM(0, 0, 1); b.pc += 4;
    rom_emit_branch(&b, "i_readesc_done", 0xEA000000u);
    /* OS_ReadC (SWI 4): non-blocking keyboard read; 0xFF when empty. */
    uint32_t readc_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "readc_pc", readc_pc);
    *b.c++ = A_BL(b.pc, key_scan_pc); b.pc += 4;
    *b.c++ = A_MOV_IMM(3, 0x16); b.pc += 4;
    *b.c++ = A_MOV_LSL(3, 3, 8); b.pc += 4;
    *b.c++ = A_ADD_IMM(3, 3, 0x80); b.pc += 4;
    *b.c++ = A_LDRB(1, 3, 8); b.pc += 4;
    *b.c++ = A_CMP_IMM(1, 0); b.pc += 4;
    rom_emit_branch(&b, "i_rc_none", 0x0A000000u);
    *b.c++ = A_LDRB(2, 3, 4); b.pc += 4;
    *b.c++ = A_ADD_IMM(4, 3, 0x10); b.pc += 4;
    *b.c++ = A_LDRB_REG(0, 4, 2); b.pc += 4;
    *b.c++ = A_ADD_IMM(2, 2, 1); b.pc += 4;
    *b.c++ = A_AND_IMM(2, 2, 31); b.pc += 4;
    *b.c++ = A_STRB(2, 3, 4); b.pc += 4;
    *b.c++ = A_SUB_IMM(1, 1, 1); b.pc += 4;
    *b.c++ = A_STRB(1, 3, 8); b.pc += 4;
    rom_emit_branch(&b, "i_rc_done", 0xEA000000u);
    uint32_t rc_none_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "rc_none_pc", rc_none_pc);
    *b.c++ = A_B(b.pc, readc_pc); b.pc += 4;   /* block until a key arrives */
    /* OS_WriteN: write R1 bytes from R0 through the console. */
    uint32_t writen_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4;
    *b.c++ = A_MOV_REG(4, 0);          b.pc += 4;
    *b.c++ = A_MOV_REG(5, 1);          b.pc += 4;
    uint32_t wn_loop = b.pc;
    *b.c++ = A_CMP_IMM(5, 0);          b.pc += 4;
    rom_emit_branch(&b, "i_wn_done", 0x0A000000u);
    *b.c++ = A_LDRB(0, 4, 0);          b.pc += 4;
    *b.c++ = A_MOV_IMM(12, 0);         b.pc += 4;
    *b.c++ = A_SWI(0);                 b.pc += 4;   /* nested OS_WriteC */
    *b.c++ = A_ADD_IMM(4, 4, 1);       b.pc += 4;
    *b.c++ = A_SUB_IMM(5, 5, 1);       b.pc += 4;
    *b.c++ = A_B(b.pc, wn_loop);         b.pc += 4;
    uint32_t wn_done_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "wn_done_pc", wn_done_pc);
    *b.c++ = A_MOV_IMM(2, 0x3BC);      b.pc += 4;
    *b.c++ = A_MOV_IMM(3, 1);          b.pc += 4;
    *b.c++ = A_STR(3, 2, 0);           b.pc += 4;
    rom_emit_branch(&b, "i_wn_finish", 0xEA000000u);
    rom_patch_name(&b, "i_wn_done", "wn_done_pc");

    /* RAMFS find: match "RAMFILE" and allocate a handle backed by RAM. */
    uint32_t ramfind_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4;
    *b.c++ = A_CMP_IMM(0, 0);          b.pc += 4;
    *b.c++ = A_BEQ(b.pc, find_pc);       b.pc += 4;   /* close uses the generic path */
    *b.c++ = A_MOV_REG(4, 1);          b.pc += 4;
    *b.c++ = A_MOV_REG(0, 1);          b.pc += 4;
    rom_emit_branch(&b, "i_ram_canon", 0xEB000000u);
    *b.c++ = A_MOV_REG(4, 0);          b.pc += 4;
    *b.c++ = A_MOV_IMM(5, 0x30);       b.pc += 4;
    *b.c++ = A_MOV_LSL(5, 5, 8);       b.pc += 4;   /* 0x3000 record */
    *b.c++ = A_LDR(5, 5, 0);           b.pc += 4;   /* name pointer */
    uint32_t ram_cmp = b.pc;
    *b.c++ = A_LDRB_POST(2, 4, 1);     b.pc += 4;
    *b.c++ = A_LDRB_POST(3, 5, 1);     b.pc += 4;
    *b.c++ = A_CMP_IMM(2, 0);          b.pc += 4;
    rom_emit_branch(&b, "i_ram_endcmp", 0x0A000000u);
    *b.c++ = A_ORR_IMM(2, 2, 0x20);    b.pc += 4;
    *b.c++ = A_ORR_IMM(3, 3, 0x20);    b.pc += 4;
    *b.c++ = A_CMP_R(2, 3);            b.pc += 4;
    rom_emit_branch(&b, "i_ram_mismatch", 0x1A000000u);
    *b.c++ = A_B(b.pc, ram_cmp);         b.pc += 4;
    uint32_t ram_endcmp_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "ram_endcmp_pc", ram_endcmp_pc);
    *b.c++ = A_CMP_IMM(3, 0);          b.pc += 4;
    rom_emit_branch(&b, "i_ram_no0", 0x1A000000u);
    *b.c++ = A_MOV_IMM(7, 0x14);       b.pc += 4;
    *b.c++ = A_MOV_LSL(7, 7, 8);       b.pc += 4;   /* 0x1400 */
    *b.c++ = A_MOV_IMM(8, 0);          b.pc += 4;
    uint32_t ram_slot_loop = b.pc;
    *b.c++ = A_LDR(9, 7, 0);           b.pc += 4;
    *b.c++ = A_CMP_IMM(9, 0);          b.pc += 4;
    rom_emit_branch(&b, "i_ram_slot_free", 0x0A000000u);
    *b.c++ = A_ADD_IMM(7, 7, 16);      b.pc += 4;
    *b.c++ = A_ADD_IMM(8, 8, 1);       b.pc += 4;
    *b.c++ = A_CMP_IMM(8, 4);          b.pc += 4;
    *b.c++ = A_BLT(b.pc, ram_slot_loop); b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 0);          b.pc += 4;
    rom_emit_branch(&b, "i_ram_noslot", 0xEA000000u);
    uint32_t ram_slot_free_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "ram_slot_free_pc", ram_slot_free_pc);
    *b.c++ = A_MOV_IMM(9, 1);          b.pc += 4;
    *b.c++ = A_STR(9, 7, 0);           b.pc += 4;
    *b.c++ = A_MOV_IMM(9, 0x3100);     b.pc += 4;
    *b.c++ = A_STR(9, 7, 4);           b.pc += 4;   /* data */
    *b.c++ = A_MOV_IMM(9, 0x30);       b.pc += 4;
    *b.c++ = A_MOV_LSL(9, 9, 8);       b.pc += 4;
    *b.c++ = A_LDR(9, 9, 8);           b.pc += 4;   /* extent */
    *b.c++ = A_STR(9, 7, 8);           b.pc += 4;
    *b.c++ = A_MOV_IMM(9, 0);          b.pc += 4;
    *b.c++ = A_STR(9, 7, 12);          b.pc += 4;
    *b.c++ = A_MOV_IMM(9, 0x314);      b.pc += 4;
    *b.c++ = A_LDR(0, 9, 0);           b.pc += 4;
    *b.c++ = A_ADD_IMM(0, 0, 1);       b.pc += 4;
    *b.c++ = A_STR(0, 9, 0);           b.pc += 4;
    *b.c++ = A_ADD_IMM(0, 8, 1);       b.pc += 4;   /* handle */
    *b.c++ = A_MOV_IMM(9, 0x3D0);      b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 1);          b.pc += 4;
    *b.c++ = A_STR(1, 9, 0);           b.pc += 4;   /* RAMFS find marker */
    rom_emit_branch(&b, "i_ram_ok", 0xEA000000u);
    uint32_t ram_no_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "ram_no_pc", ram_no_pc);
    *b.c++ = A_MOV_IMM(0, 0);          b.pc += 4;
    rom_emit_branch(&b, "i_ram_none_done", 0xEA000000u);
    rom_patch_name(&b, "i_ram_endcmp", "ram_endcmp_pc");
    rom_patch_name(&b, "i_ram_mismatch", "ram_no_pc");
    rom_patch_name(&b, "i_ram_no0", "ram_no_pc");
    rom_patch_name(&b, "i_ram_slot_free", "ram_slot_free_pc");
    rom_patch_name(&b, "i_ram_noslot", "ram_no_pc");

    /* RAMFS file metadata and save/delete. */
    uint32_t ramfile_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4;
    *b.c++ = A_MOV_REG(7, 0);          b.pc += 4;   /* reason */
    *b.c++ = A_CMP_IMM(7, 1);          b.pc += 4;
    rom_emit_branch(&b, "i_ram_save", 0x0A000000u);
    *b.c++ = A_CMP_IMM(7, 6);          b.pc += 4;
    rom_emit_branch(&b, "i_ram_delete", 0x0A000000u);
    *b.c++ = A_MOV_IMM(4, 0x30);       b.pc += 4;
    *b.c++ = A_MOV_LSL(4, 4, 8);       b.pc += 4;
    *b.c++ = A_LDR(4, 4, 8);           b.pc += 4;   /* length */
    *b.c++ = A_MOV_IMM(2, 0x3D4);      b.pc += 4;
    *b.c++ = A_STR(4, 2, 0);           b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 1);          b.pc += 4;
    rom_emit_branch(&b, "i_ram_meta_done", 0xEA000000u);
    uint32_t ram_save_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "ram_save_pc", ram_save_pc);
    *b.c++ = A_LDR(4, 13, 0);          b.pc += 4;   /* saved caller r4 */
    *b.c++ = A_LDR(5, 13, 4);          b.pc += 4;   /* saved caller r5 */
    *b.c++ = A_SUB_REG(5, 5, 4);       b.pc += 4;   /* length */
    *b.c++ = A_MOV_IMM(6, 0x31);       b.pc += 4;
    *b.c++ = A_MOV_LSL(6, 6, 8);       b.pc += 4;   /* 0x3100 */
    *b.c++ = A_MOV_REG(8, 4);          b.pc += 4;
    *b.c++ = A_MOV_REG(9, 5);          b.pc += 4;
    *b.c++ = A_CMP_IMM(9, 0);          b.pc += 4;
    rom_emit_branch(&b, "i_ram_save_empty", 0x0A000000u);
    uint32_t ram_save_loop = b.pc;
    *b.c++ = A_LDRB_POST(0, 8, 1);     b.pc += 4;
    *b.c++ = A_STRB_POST(0, 6, 1);     b.pc += 4;
    *b.c++ = A_SUBS_IMM(9, 9, 1);      b.pc += 4;
    *b.c++ = A_BNE(b.pc, ram_save_loop); b.pc += 4;
    uint32_t ram_save_done_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "ram_save_done_pc", ram_save_done_pc);
    *b.c++ = A_MOV_IMM(0, 0x30);       b.pc += 4;
    *b.c++ = A_MOV_LSL(0, 0, 8);       b.pc += 4;
    *b.c++ = A_STR(5, 0, 8);           b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 0x3D8);      b.pc += 4;
    *b.c++ = A_STR(5, 0, 0);           b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 1);          b.pc += 4;
    rom_emit_branch(&b, "i_ram_save_done", 0xEA000000u);
    uint32_t ram_delete_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "ram_delete_pc", ram_delete_pc);
    *b.c++ = A_MOV_IMM(0, 0);          b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0x30);       b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 8);       b.pc += 4;
    *b.c++ = A_STR(0, 1, 8);           b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0x3DC);      b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 1);          b.pc += 4;
    *b.c++ = A_STR(0, 1, 0);           b.pc += 4;
    rom_emit_branch(&b, "i_ram_delete_done", 0xEA000000u);
    rom_patch_name(&b, "i_ram_save", "ram_save_pc");
    rom_patch_name(&b, "i_ram_delete", "ram_delete_pc");
    rom_patch_name(&b, "i_ram_save_empty", "ram_save_done_pc");

    /* OS_BPut: write R1 at the handle's position, growing the extent. */
    uint32_t bput_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4;
    *b.c++ = A_CMP_IMM(0, 1);          b.pc += 4;
    rom_emit_branch(&b, "i_bput_bad0", 0xBA000000u);
    *b.c++ = A_CMP_IMM(0, 5);          b.pc += 4;
    rom_emit_branch(&b, "i_bput_bad1", 0xAA000000u);
    *b.c++ = A_SUB_IMM(4, 0, 1);       b.pc += 4;
    *b.c++ = A_MOV_LSL(4, 4, 4);       b.pc += 4;
    *b.c++ = A_ADD_IMM(4, 4, 0x1400u); b.pc += 4;
    *b.c++ = A_LDR(2, 4, 12);          b.pc += 4;
    *b.c++ = A_LDR(3, 4, 8);           b.pc += 4;
    *b.c++ = A_CMP_R(2, 3);            b.pc += 4;
    rom_emit_branch(&b, "i_bput_no_grow", 0xBA000000u);
    *b.c++ = A_ADD_IMM(3, 2, 1);       b.pc += 4;
    *b.c++ = A_STR(3, 4, 8);           b.pc += 4;
    *b.c++ = A_LDR(5, 4, 4);           b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0x31);       b.pc += 4;
    *b.c++ = A_MOV_LSL(6, 6, 8);       b.pc += 4;   /* 0x3100 RAMFILE data */
    *b.c++ = A_CMP_R(5, 6);            b.pc += 4;
    rom_emit_branch(&b, "i_bput_not_ram", 0x1A000000u);
    *b.c++ = A_MOV_IMM(6, 0x30);       b.pc += 4;
    *b.c++ = A_MOV_LSL(6, 6, 8);       b.pc += 4;
    *b.c++ = A_STR(3, 6, 8);           b.pc += 4;   /* RAMFILE size */
    rom_emit_branch(&b, "i_bput_ram_done", 0xEA000000u);
    uint32_t bput_chk_scratch_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "bput_chk_scratch_pc", bput_chk_scratch_pc);
    *b.c++ = A_MOV_IMM(6, 0x33);       b.pc += 4;
    *b.c++ = A_MOV_LSL(6, 6, 8);       b.pc += 4;   /* 0x3300 SCRATCH data */
    *b.c++ = A_CMP_R(5, 6);            b.pc += 4;
    rom_emit_branch(&b, "i_bput_not_scratch", 0x1A000000u);
    *b.c++ = A_MOV_IMM(6, 0x32);       b.pc += 4;
    *b.c++ = A_MOV_LSL(6, 6, 8);       b.pc += 4;
    *b.c++ = A_STR(3, 6, 8);           b.pc += 4;   /* SCRATCH size */
    uint32_t bput_no_grow_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "bput_no_grow_pc", bput_no_grow_pc);
    *b.c++ = A_LDR(5, 4, 4);           b.pc += 4;
    *b.c++ = A_ADD_REG(5, 5, 2);       b.pc += 4;
    *b.c++ = A_STRB(1, 5, 0);          b.pc += 4;
    *b.c++ = A_ADD_IMM(2, 2, 1);       b.pc += 4;
    *b.c++ = A_STR(2, 4, 12);          b.pc += 4;
    rom_emit_branch(&b, "i_bput_done", 0xEA000000u);
    uint32_t bput_bad_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "bput_bad_pc", bput_bad_pc);
    *b.c++ = A_MOV_IMM(0, 2);          b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0x38); b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 20); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, 462176 & 0xFF0000u); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, 462176 & 0xFF00u); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, 462176 & 0xFFu); b.pc += 4;
    *b.c++ = A_BL(b.pc, raise_err_pc);   b.pc += 4;
    rom_emit_branch(&b, "i_bput_bad_done", 0xEA000000u);
    rom_patch_name(&b, "i_bput_bad0", "bput_bad_pc");
    rom_patch_name(&b, "i_bput_bad1", "bput_bad_pc");
    rom_patch_name(&b, "i_bput_no_grow", "bput_no_grow_pc");
    rom_patch_name(&b, "i_bput_not_ram", "bput_chk_scratch_pc");
    rom_patch_name(&b, "i_bput_ram_done", "bput_no_grow_pc");
    rom_patch_name(&b, "i_bput_not_scratch", "bput_no_grow_pc");

    /* Shared writable-record find: R4 = canonical name.  Matches the
     * SCRATCH record and allocates a handle backed by its RAM data.  No
     * caller is wired yet; this commit only introduces the routine. */
    uint32_t ovfind_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "ovfind_pc", ovfind_pc);
    *b.c++ = A_MOV_IMM(5, 0x32);       b.pc += 4;
    *b.c++ = A_MOV_LSL(5, 5, 8);       b.pc += 4;
    *b.c++ = A_LDR(6, 5, 0);           b.pc += 4;
    *b.c++ = A_CMP_IMM(6, 0);          b.pc += 4;
    rom_emit_branch(&b, "i_ovf_none", 0x0A000000u);
    *b.c++ = A_MOV_REG(0, 4);          b.pc += 4;
    *b.c++ = A_MOV_REG(1, 6);          b.pc += 4;
    uint32_t ovf_cmp = b.pc;
    *b.c++ = A_LDRB_POST(2, 0, 1);     b.pc += 4;
    *b.c++ = A_LDRB_POST(3, 1, 1);     b.pc += 4;
    *b.c++ = A_CMP_IMM(2, 0);          b.pc += 4;
    rom_emit_branch(&b, "i_ovf_end", 0x0A000000u);
    *b.c++ = A_ORR_IMM(2, 2, 0x20);    b.pc += 4;
    *b.c++ = A_ORR_IMM(3, 3, 0x20);    b.pc += 4;
    *b.c++ = A_CMP_R(2, 3);            b.pc += 4;
    rom_emit_branch(&b, "i_ovf_next", 0x1A000000u);
    *b.c++ = A_B(b.pc, ovf_cmp);         b.pc += 4;
    uint32_t ovf_end_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "ovf_end_pc", ovf_end_pc);
    *b.c++ = A_CMP_IMM(3, 0);          b.pc += 4;
    rom_emit_branch(&b, "i_ovf_next2", 0x1A000000u);
    *b.c++ = A_MOV_IMM(7, 0x14);       b.pc += 4;
    *b.c++ = A_MOV_LSL(7, 7, 8);       b.pc += 4;
    *b.c++ = A_MOV_IMM(8, 0);          b.pc += 4;
    uint32_t ovf_slot = b.pc;
    *b.c++ = A_LDR(9, 7, 0);           b.pc += 4;
    *b.c++ = A_CMP_IMM(9, 0);          b.pc += 4;
    rom_emit_branch(&b, "i_ovf_free", 0x0A000000u);
    *b.c++ = A_ADD_IMM(7, 7, 16);      b.pc += 4;
    *b.c++ = A_ADD_IMM(8, 8, 1);       b.pc += 4;
    *b.c++ = A_CMP_IMM(8, 4);          b.pc += 4;
    *b.c++ = A_BLT(b.pc, ovf_slot);      b.pc += 4;
    uint32_t ovf_fail_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "ovf_fail_pc", ovf_fail_pc);
    *b.c++ = A_MOV_IMM(0, 0);          b.pc += 4;
    *b.c++ = A_MOV_REG(15, 14);        b.pc += 4;
    uint32_t ovf_free_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "ovf_free_pc", ovf_free_pc);
    *b.c++ = A_MOV_IMM(9, 1);          b.pc += 4;
    *b.c++ = A_STR(9, 7, 0);           b.pc += 4;
    *b.c++ = A_MOV_IMM(9, 0x32);       b.pc += 4;
    *b.c++ = A_MOV_LSL(9, 9, 8);       b.pc += 4;
    *b.c++ = A_LDR(9, 9, 4);           b.pc += 4;   /* data base */
    *b.c++ = A_STR(9, 7, 4);           b.pc += 4;
    *b.c++ = A_MOV_IMM(9, 0x32);       b.pc += 4;
    *b.c++ = A_MOV_LSL(9, 9, 8);       b.pc += 4;
    *b.c++ = A_LDR(9, 9, 8);           b.pc += 4;   /* extent */
    *b.c++ = A_STR(9, 7, 8);           b.pc += 4;
    *b.c++ = A_MOV_IMM(9, 0);          b.pc += 4;
    *b.c++ = A_STR(9, 7, 12);          b.pc += 4;
    *b.c++ = A_MOV_IMM(9, 0x314);      b.pc += 4;
    *b.c++ = A_LDR(0, 9, 0);           b.pc += 4;
    *b.c++ = A_ADD_IMM(0, 0, 1);       b.pc += 4;
    *b.c++ = A_STR(0, 9, 0);           b.pc += 4;
    *b.c++ = A_ADD_IMM(0, 8, 1);       b.pc += 4;
    *b.c++ = A_MOV_REG(15, 14);        b.pc += 4;
    rom_patch_name(&b, "i_ovf_none", "ovf_fail_pc");
    rom_patch_name(&b, "i_ovf_end", "ovf_end_pc");
    rom_patch_name(&b, "i_ovf_next", "ovf_fail_pc");
    rom_patch_name(&b, "i_ovf_next2", "ovf_fail_pc");
    rom_patch_name(&b, "i_ovf_free", "ovf_free_pc");
    (void)ovfind_pc;

    /* Shared writable-record file operation: R7 = reason, record 0x3200. */
    uint32_t ovfile_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "ovfile_pc", ovfile_pc);
    *b.c++ = A_CMP_IMM(7, 1);          b.pc += 4;
    rom_emit_branch(&b, "i_ovfile_save", 0x0A000000u);
    *b.c++ = A_CMP_IMM(7, 6);          b.pc += 4;
    rom_emit_branch(&b, "i_ovfile_del", 0x0A000000u);
    *b.c++ = A_MOV_IMM(4, 0x32);       b.pc += 4;
    *b.c++ = A_MOV_LSL(4, 4, 8);       b.pc += 4;
    *b.c++ = A_LDR(4, 4, 8);           b.pc += 4;
    *b.c++ = A_MOV_IMM(2, 0x3F4);      b.pc += 4;
    *b.c++ = A_STR(4, 2, 0);           b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 1);          b.pc += 4;
    *b.c++ = A_MOV_REG(15, 14);        b.pc += 4;
    uint32_t ovfile_save_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "ovfile_save_pc", ovfile_save_pc);
    *b.c++ = A_LDR(4, 13, 0);          b.pc += 4;
    *b.c++ = A_MOV_IMM(5, 0x33);       b.pc += 4;
    *b.c++ = A_MOV_LSL(5, 5, 8);       b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0x3F8);      b.pc += 4;
    *b.c++ = A_LDR(8, 13, 4);          b.pc += 4;   /* caller end */
    *b.c++ = A_SUB_REG(8, 8, 4);       b.pc += 4;   /* length */
    *b.c++ = A_MOV_REG(9, 8);          b.pc += 4;
    *b.c++ = A_CMP_IMM(9, 0);          b.pc += 4;
    rom_emit_branch(&b, "i_ovfile_empty", 0x0A000000u);
    uint32_t ovfile_copy = b.pc;
    *b.c++ = A_LDRB_POST(0, 4, 1);     b.pc += 4;
    *b.c++ = A_STRB_POST(0, 5, 1);     b.pc += 4;
    *b.c++ = A_SUBS_IMM(9, 9, 1);      b.pc += 4;
    *b.c++ = A_BNE(b.pc, ovfile_copy);   b.pc += 4;
    uint32_t ovfile_saved_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "ovfile_saved_pc", ovfile_saved_pc);
    *b.c++ = A_MOV_IMM(4, 0x32);       b.pc += 4;
    *b.c++ = A_MOV_LSL(4, 4, 8);       b.pc += 4;
    *b.c++ = A_STR(8, 4, 8);           b.pc += 4;   /* record size */
    *b.c++ = A_STR(8, 6, 0);           b.pc += 4;   /* save marker */
    *b.c++ = A_MOV_IMM(0, 1);          b.pc += 4;
    *b.c++ = A_MOV_REG(15, 14);        b.pc += 4;
    uint32_t ovfile_del_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "ovfile_del_pc", ovfile_del_pc);
    *b.c++ = A_MOV_IMM(4, 0x32);       b.pc += 4;
    *b.c++ = A_MOV_LSL(4, 4, 8);       b.pc += 4;
    *b.c++ = A_MOV_IMM(9, 0);          b.pc += 4;
    *b.c++ = A_STR(9, 4, 0);           b.pc += 4;   /* remove name */
    *b.c++ = A_STR(9, 4, 8);           b.pc += 4;
    *b.c++ = A_MOV_IMM(4, 0x3FC);      b.pc += 4;
    *b.c++ = A_MOV_IMM(9, 1);          b.pc += 4;
    *b.c++ = A_STR(9, 4, 0);           b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 1);          b.pc += 4;
    *b.c++ = A_MOV_REG(15, 14);        b.pc += 4;
    rom_patch_name(&b, "i_ovfile_save", "ovfile_save_pc");
    rom_patch_name(&b, "i_ovfile_del", "ovfile_del_pc");
    rom_patch_name(&b, "i_ovfile_empty", "ovfile_saved_pc");
    rom_patch_name(&b, "i_find_ov_call", "ovfind_pc");
    rom_patch_name(&b, "i_info_ov_call", "ovfile_pc");
    (void)ovfile_pc;

    /* OS_GenerateError: copy R0's {errno, message} into the kernel block. */
    uint32_t generr_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4;
    *b.c++ = A_LDR(2, 0, 0);           b.pc += 4;
    *b.c++ = A_LDR(3, 0, 4);           b.pc += 4;
    *b.c++ = A_MOV_IMM(4, 0x1A);       b.pc += 4;
    *b.c++ = A_MOV_LSL(4, 4, 8);       b.pc += 4;
    *b.c++ = A_STR(2, 4, 0);           b.pc += 4;
    *b.c++ = A_STR(3, 4, 4);           b.pc += 4;
    *b.c++ = A_LDR(2, 4, 8);           b.pc += 4;
    *b.c++ = A_ADD_IMM(2, 2, 1);       b.pc += 4;
    *b.c++ = A_STR(2, 4, 8);           b.pc += 4;
    *b.c++ = A_MOV_REG(0, 4);          b.pc += 4;
    rom_emit_branch(&b, "i_generr_done", 0xEA000000u);

    /* OS_Exit: record the code and stop the kernel. */
    uint32_t exit_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4;
    *b.c++ = A_MOV_IMM(2, 0x1A);       b.pc += 4;
    *b.c++ = A_MOV_LSL(2, 2, 8);       b.pc += 4;
    *b.c++ = A_STR(0, 2, 12);          b.pc += 4;   /* exit code */
    *b.c++ = A_MOV_IMM(3, 1);          b.pc += 4;
    *b.c++ = A_STR(3, 2, 16);          b.pc += 4;   /* exited marker */
    *b.c++ = A_SPIN;                   b.pc += 4;

    /* Read one ADFS sector: R5 = logical sector, R7 = destination. */
    adfs_read_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4;
    *b.c++ = A_LSR_IMM(8, 5, 5);      b.pc += 4;   /* track */
    *b.c++ = A_MOV_LSL(9, 5, 27);     b.pc += 4;
    *b.c++ = A_LSR_IMM(9, 9, 27);     b.pc += 4;   /* rem */
    *b.c++ = A_LSR_IMM(10, 9, 4);     b.pc += 4;   /* side */
    *b.c++ = A_MOV_LSL(9, 9, 28);     b.pc += 4;
    *b.c++ = A_LSR_IMM(9, 9, 28);     b.pc += 4;
    *b.c++ = A_MOV_IMM(4, 0x32);      b.pc += 4;
    *b.c++ = A_MOV_LSL(4, 4, 4);      b.pc += 4;
    *b.c++ = A_ADD_IMM(4, 4, 5);      b.pc += 4;
    *b.c++ = A_MOV_LSL(4, 4, 16);     b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 0x0E);      b.pc += 4;
    *b.c++ = A_CMP_IMM(10, 0);        b.pc += 4;
    rom_emit_branch(&b, "i_ar_side", 0x1A000000u);
    *b.c++ = A_ADD_IMM(0, 0, 0x10);   b.pc += 4;
    uint32_t ar_side_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "ar_side_pc", ar_side_pc);
    *b.c++ = A_STRB(0, 4, 0x40);      b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 0x08);      b.pc += 4;
    *b.c++ = A_STRB(0, 4, 0x18);      b.pc += 4;
    *b.c++ = A_MOV_IMM(4, 0x33);      b.pc += 4;
    *b.c++ = A_MOV_LSL(4, 4, 4);      b.pc += 4;
    *b.c++ = A_ADD_IMM(4, 4, 1);      b.pc += 4;
    *b.c++ = A_MOV_LSL(4, 4, 16);     b.pc += 4;
    *b.c++ = A_STRB(8, 4, 4);         b.pc += 4;
    *b.c++ = A_STRB(8, 4, 12);        b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 0x10);      b.pc += 4;
    *b.c++ = A_STRB(0, 4, 0);         b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0x40000);   b.pc += 4;
    uint32_t ar_seek = b.pc;
    *b.c++ = A_LDRB(0, 4, 0);         b.pc += 4;
    *b.c++ = A_TST_IMM(0, 0x01);      b.pc += 4;
    rom_emit_branch(&b, "i_ar_seek_done", 0x0A000000u);
    *b.c++ = A_SUBS_IMM(6, 6, 1);     b.pc += 4;
    *b.c++ = A_BNE(b.pc, ar_seek);      b.pc += 4;
    rom_emit_branch(&b, "i_ar_seek_fail", 0xEA000000u);
    uint32_t ar_seek_done_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "ar_seek_done_pc", ar_seek_done_pc);
    *b.c++ = A_STRB(9, 4, 8);         b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 0x80);      b.pc += 4;
    *b.c++ = A_STRB(0, 4, 0);         b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0x40000);   b.pc += 4;
    uint32_t ar_wait = b.pc;
    *b.c++ = A_LDRB(0, 4, 0);         b.pc += 4;
    *b.c++ = A_TST_IMM(0, 0x02);      b.pc += 4;
    rom_emit_branch(&b, "i_ar_drq", 0x1A000000u);
    *b.c++ = A_TST_IMM(0, 0x01);      b.pc += 4;
    rom_emit_branch(&b, "i_ar_fail", 0x0A000000u);
    *b.c++ = A_SUBS_IMM(6, 6, 1);     b.pc += 4;
    *b.c++ = A_BNE(b.pc, ar_wait);      b.pc += 4;
    rom_emit_branch(&b, "i_ar_to", 0xEA000000u);
    uint32_t ar_drq_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "ar_drq_pc", ar_drq_pc);
    *b.c++ = A_MOV_IMM(8, 256);       b.pc += 4;
    uint32_t ar_read = b.pc;
    *b.c++ = A_LDRB(0, 4, 12);        b.pc += 4;
    *b.c++ = A_STRB_POST(0, 7, 1);    b.pc += 4;
    *b.c++ = A_SUBS_IMM(8, 8, 1);     b.pc += 4;
    rom_emit_branch(&b, "i_ar_bytes", 0x0A000000u);
    uint32_t ar_next = b.pc;
    *b.c++ = A_LDRB(0, 4, 0);         b.pc += 4;
    *b.c++ = A_TST_IMM(0, 0x02);      b.pc += 4;
    *b.c++ = A_BNE(b.pc, ar_read);      b.pc += 4;
    *b.c++ = A_B(b.pc, ar_next);        b.pc += 4;
    uint32_t ar_ok_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "ar_ok_pc", ar_ok_pc);
    *b.c++ = A_MOV_IMM(0, 1);         b.pc += 4;
    *b.c++ = A_MOV_REG(15, 14);       b.pc += 4;
    uint32_t ar_fail_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "ar_fail_pc", ar_fail_pc);
    *b.c++ = A_MOV_IMM(0, 0);         b.pc += 4;
    *b.c++ = A_MOV_REG(15, 14);       b.pc += 4;
    rom_patch_name(&b, "i_ar_side", "ar_side_pc");
    rom_patch_name(&b, "i_ar_seek_done", "ar_seek_done_pc");
    rom_patch_name(&b, "i_ar_seek_fail", "ar_fail_pc");
    rom_patch_name(&b, "i_ar_drq", "ar_drq_pc");
    rom_patch_name(&b, "i_ar_fail", "ar_fail_pc");
    rom_patch_name(&b, "i_ar_to", "ar_fail_pc");
    rom_patch_name(&b, "i_ar_bytes", "ar_ok_pc");
    (void)adfs_read_pc;

    /* Write one ADFS sector: R5 = logical sector, R7 = source. */
    adfs_write_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4;
    *b.c++ = A_LSR_IMM(8, 5, 5);      b.pc += 4;   /* track */
    *b.c++ = A_MOV_LSL(9, 5, 27);     b.pc += 4;
    *b.c++ = A_LSR_IMM(9, 9, 27);     b.pc += 4;   /* rem */
    *b.c++ = A_LSR_IMM(10, 9, 4);     b.pc += 4;   /* side */
    *b.c++ = A_MOV_LSL(9, 9, 28);     b.pc += 4;
    *b.c++ = A_LSR_IMM(9, 9, 28);     b.pc += 4;   /* sector */
    *b.c++ = A_MOV_IMM(4, 0x32);      b.pc += 4;
    *b.c++ = A_MOV_LSL(4, 4, 4);      b.pc += 4;
    *b.c++ = A_ADD_IMM(4, 4, 5);      b.pc += 4;
    *b.c++ = A_MOV_LSL(4, 4, 16);     b.pc += 4;   /* 0x03250000 */
    *b.c++ = A_MOV_IMM(0, 0x0E);      b.pc += 4;
    *b.c++ = A_CMP_IMM(10, 0);        b.pc += 4;
    rom_emit_branch(&b, "i_aw_side", 0x1A000000u);
    *b.c++ = A_ADD_IMM(0, 0, 0x10);   b.pc += 4;
    uint32_t aw_side_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "aw_side_pc", aw_side_pc);
    *b.c++ = A_STRB(0, 4, 0x40);      b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 0x08);      b.pc += 4;
    *b.c++ = A_STRB(0, 4, 0x18);      b.pc += 4;
    *b.c++ = A_MOV_IMM(4, 0x33);      b.pc += 4;
    *b.c++ = A_MOV_LSL(4, 4, 4);      b.pc += 4;
    *b.c++ = A_ADD_IMM(4, 4, 1);      b.pc += 4;
    *b.c++ = A_MOV_LSL(4, 4, 16);     b.pc += 4;   /* 0x03310000 */
    *b.c++ = A_STRB(8, 4, 4);         b.pc += 4;   /* track register */
    *b.c++ = A_STRB(8, 4, 12);        b.pc += 4;   /* seek target */
    *b.c++ = A_MOV_IMM(0, 0x10);      b.pc += 4;
    *b.c++ = A_STRB(0, 4, 0);         b.pc += 4;   /* seek */
    *b.c++ = A_MOV_IMM(6, 0x40000);   b.pc += 4;
    uint32_t aw_seek = b.pc;
    *b.c++ = A_LDRB(0, 4, 0);         b.pc += 4;
    *b.c++ = A_TST_IMM(0, 0x01);      b.pc += 4;
    rom_emit_branch(&b, "i_aw_seek_done", 0x0A000000u);
    *b.c++ = A_SUBS_IMM(6, 6, 1);     b.pc += 4;
    *b.c++ = A_BNE(b.pc, aw_seek);      b.pc += 4;
    rom_emit_branch(&b, "i_aw_seek_fail", 0xEA000000u);
    uint32_t aw_seek_done_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "aw_seek_done_pc", aw_seek_done_pc);
    *b.c++ = A_STRB(9, 4, 8);         b.pc += 4;   /* sector */
    *b.c++ = A_MOV_IMM(0, 0xA0);      b.pc += 4;
    *b.c++ = A_STRB(0, 4, 0);         b.pc += 4;   /* write sector */
    *b.c++ = A_MOV_IMM(6, 0x40000);   b.pc += 4;
    *b.c++ = A_MOV_IMM(8, 256);       b.pc += 4;
    uint32_t aw_wait = b.pc;
    *b.c++ = A_LDRB(0, 4, 0);         b.pc += 4;
    *b.c++ = A_TST_IMM(0, 0x02);      b.pc += 4;
    rom_emit_branch(&b, "i_aw_drq", 0x1A000000u);
    *b.c++ = A_TST_IMM(0, 0x01);      b.pc += 4;
    rom_emit_branch(&b, "i_aw_fail", 0x0A000000u);
    *b.c++ = A_SUBS_IMM(6, 6, 1);     b.pc += 4;
    *b.c++ = A_BNE(b.pc, aw_wait);      b.pc += 4;
    rom_emit_branch(&b, "i_aw_to", 0xEA000000u);
    uint32_t aw_drq_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "aw_drq_pc", aw_drq_pc);
    *b.c++ = A_LDRB_POST(0, 7, 1);    b.pc += 4;
    *b.c++ = A_STRB(0, 4, 12);        b.pc += 4;
    *b.c++ = A_SUBS_IMM(8, 8, 1);     b.pc += 4;
    *b.c++ = A_BNE(b.pc, aw_wait);      b.pc += 4;
    uint32_t aw_done_wait = b.pc;
    *b.c++ = A_LDRB(0, 4, 0);         b.pc += 4;
    *b.c++ = A_TST_IMM(0, 0x01);      b.pc += 4;
    rom_emit_branch(&b, "i_aw_ok", 0x0A000000u);
    *b.c++ = A_SUBS_IMM(6, 6, 1);     b.pc += 4;
    *b.c++ = A_BNE(b.pc, aw_done_wait); b.pc += 4;
    rom_emit_branch(&b, "i_aw_to2", 0xEA000000u);
    uint32_t aw_ok_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "aw_ok_pc", aw_ok_pc);
    *b.c++ = A_MOV_IMM(0, 1);         b.pc += 4;
    *b.c++ = A_MOV_REG(15, 14);       b.pc += 4;
    uint32_t aw_fail_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "aw_fail_pc", aw_fail_pc);
    *b.c++ = A_MOV_IMM(0, 0xD0);       b.pc += 4;   /* force interrupt */
    *b.c++ = A_STRB(0, 4, 0);          b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 0);          b.pc += 4;
    *b.c++ = A_MOV_REG(15, 14);        b.pc += 4;
    rom_patch_name(&b, "i_aw_side", "aw_side_pc");
    rom_patch_name(&b, "i_aw_seek_done", "aw_seek_done_pc");
    rom_patch_name(&b, "i_aw_seek_fail", "aw_fail_pc");
    rom_patch_name(&b, "i_aw_drq", "aw_drq_pc");
    rom_patch_name(&b, "i_aw_fail", "aw_fail_pc");
    rom_patch_name(&b, "i_aw_to", "aw_fail_pc");
    rom_patch_name(&b, "i_aw_ok", "aw_ok_pc");
    rom_patch_name(&b, "i_aw_to2", "aw_fail_pc");

    /* Read a 1280-byte old-ADFS directory: five contiguous 256-byte sectors
     * into R7.  R5 = first sector.  Returns R0 = 1 on success.
     *
     * Single-entry write-through directory cache.  Only the canonical
     * 0x3800 directory buffer is cached (the 0x4800 buffer is used for
     * nested-directory and single-sector reads that bypass this routine).
     * Metadata lives at 0x9FF8 (valid) / 0x9FFC (base sector). */
    adfs_read_dir_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4;
    *b.c++ = A_STMDB(13, 0x4810u);     b.pc += 4;   /* save r4, r11, lr */
    *b.c++ = A_MOV_IMM(4, 0x9F);       b.pc += 4;
    *b.c++ = A_MOV_LSL(4, 4, 8);       b.pc += 4;
    *b.c++ = A_ADD_IMM(4, 4, 0xF8);    b.pc += 4;   /* 0x9FF8 cache valid */
    *b.c++ = A_LDR(0, 4, 0);           b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0);          b.pc += 4;
    rom_emit_branch(&b, "i_ard_hitv", 0x0A000000u);
    *b.c++ = A_LDR(0, 4, 4);           b.pc += 4;   /* cached base sector */
    *b.c++ = A_CMP_R(0, 5);            b.pc += 4;
    rom_emit_branch(&b, "i_ard_hitb", 0x1A000000u);
    *b.c++ = A_MOV_IMM(0, 0x38);       b.pc += 4;
    *b.c++ = A_MOV_LSL(0, 0, 8);       b.pc += 4;   /* 0x3800 */
    *b.c++ = A_CMP_R(7, 0);            b.pc += 4;
    rom_emit_branch(&b, "i_ard_hitp", 0x1A000000u);
    /* Count cache hits for the deterministic probe at 0x9FF0. */
    *b.c++ = A_MOV_IMM(4, 0x9F);       b.pc += 4;
    *b.c++ = A_MOV_LSL(4, 4, 8);       b.pc += 4;
    *b.c++ = A_ADD_IMM(4, 4, 0xF0);    b.pc += 4;
    *b.c++ = A_LDR(0, 4, 0);           b.pc += 4;
    *b.c++ = A_ADD_IMM(0, 0, 1);       b.pc += 4;
    *b.c++ = A_STR(0, 4, 0);           b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 1);          b.pc += 4;
    *b.c++ = A_LDMIA(13, 0x4810u);     b.pc += 4;
    *b.c++ = A_MOV_REG(15, 14);        b.pc += 4;
    uint32_t ard_miss_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "ard_miss_pc", ard_miss_pc);
    /* Invalidate before a read that may fail part-way through. */
    *b.c++ = A_MOV_IMM(0, 0);          b.pc += 4;
    *b.c++ = A_STR(0, 4, 0);           b.pc += 4;
    *b.c++ = A_MOV_IMM(11, 5);         b.pc += 4;   /* sectors remaining */
    uint32_t ard_loop = b.pc;
    *b.c++ = A_BL(b.pc, adfs_read_pc);   b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0);          b.pc += 4;
    rom_emit_branch(&b, "i_ard_fail", 0x0A000000u);
    *b.c++ = A_ADD_IMM(5, 5, 1);       b.pc += 4;
    *b.c++ = A_SUBS_IMM(11, 11, 1);    b.pc += 4;
    *b.c++ = A_BNE(b.pc, ard_loop);      b.pc += 4;
    /* If the destination was 0x3800 (R7 is now 0x3D00), cache it. */
    *b.c++ = A_MOV_IMM(4, 0x3D);       b.pc += 4;
    *b.c++ = A_MOV_LSL(4, 4, 8);       b.pc += 4;
    *b.c++ = A_CMP_R(7, 4);            b.pc += 4;
    rom_emit_branch(&b, "i_ard_nocache", 0x1A000000u);
    *b.c++ = A_MOV_IMM(4, 0x9F);       b.pc += 4;
    *b.c++ = A_MOV_LSL(4, 4, 8);       b.pc += 4;
    *b.c++ = A_ADD_IMM(4, 4, 0xF8);    b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 1);          b.pc += 4;
    *b.c++ = A_STR(0, 4, 0);           b.pc += 4;   /* valid */
    *b.c++ = A_SUB_IMM(0, 5, 5);       b.pc += 4;   /* first sector */
    *b.c++ = A_STR(0, 4, 4);           b.pc += 4;
    uint32_t ard_nocache_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "ard_nocache_pc", ard_nocache_pc);
    *b.c++ = A_MOV_IMM(0, 1);          b.pc += 4;
    *b.c++ = A_LDMIA(13, 0x4810u);     b.pc += 4;
    *b.c++ = A_MOV_REG(15, 14);        b.pc += 4;
    uint32_t ard_fail_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "ard_fail_pc", ard_fail_pc);
    *b.c++ = A_MOV_IMM(0, 0);          b.pc += 4;
    *b.c++ = A_LDMIA(13, 0x4810u);     b.pc += 4;
    *b.c++ = A_MOV_REG(15, 14);        b.pc += 4;
    rom_patch_name(&b, "i_ard_hitv", "ard_miss_pc");
    rom_patch_name(&b, "i_ard_hitb", "ard_miss_pc");
    rom_patch_name(&b, "i_ard_hitp", "ard_miss_pc");
    rom_patch_name(&b, "i_ard_fail", "ard_fail_pc");
    rom_patch_name(&b, "i_ard_nocache", "ard_nocache_pc");

    /* ADFS free-space total: read the old-map free list in sectors 0 and 1
     * and sum the fragment lengths. Returns R0 = free bytes (0 on failure). */
    adfs_free_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "adfs_free_pc", adfs_free_pc);
    *b.c++ = A_STMDB(13, 0x4910u);     b.pc += 4;   /* save r4, r8, r11, lr */
    *b.c++ = A_MOV_IMM(5, 0);          b.pc += 4;   /* sector 0 */
    *b.c++ = A_MOV_IMM(7, 0x3D);       b.pc += 4;
    *b.c++ = A_MOV_LSL(7, 7, 8);       b.pc += 4;   /* 0x3D00 */
    *b.c++ = A_BL(b.pc, adfs_read_pc);   b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0);          b.pc += 4;
    rom_emit_branch(&b, "i_af_free_fail1", 0x0A000000u);
    *b.c++ = A_MOV_IMM(5, 1);          b.pc += 4;   /* sector 1 */
    *b.c++ = A_MOV_IMM(7, 0x3E);       b.pc += 4;
    *b.c++ = A_MOV_LSL(7, 7, 8);       b.pc += 4;   /* 0x3E00 */
    *b.c++ = A_BL(b.pc, adfs_read_pc);   b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0);          b.pc += 4;
    rom_emit_branch(&b, "i_af_free_fail2", 0x0A000000u);
    *b.c++ = A_MOV_IMM(2, 0x3E);       b.pc += 4;
    *b.c++ = A_MOV_LSL(2, 2, 8);       b.pc += 4;   /* lengths base */
    *b.c++ = A_LDRB(9, 2, 254);        b.pc += 4;   /* free-list end */
    *b.c++ = A_MOV_IMM(10, 0);         b.pc += 4;   /* byte offset */
    *b.c++ = A_MOV_IMM(8, 0);          b.pc += 4;   /* sector total */
    *b.c++ = A_MOV_IMM(11, 0x3D);      b.pc += 4;
    *b.c++ = A_MOV_LSL(11, 11, 8);     b.pc += 4;   /* starts base */
    *b.c++ = A_MOV_IMM(12, 0);         b.pc += 4;   /* largest fragment sectors */
    uint32_t af_free_loop = b.pc;
    *b.c++ = A_CMP_R(10, 9);           b.pc += 4;
    rom_emit_branch(&b, "i_af_free_end", 0xAA000000u);
    *b.c++ = A_ADD_REG(3, 2, 10);      b.pc += 4;
    *b.c++ = A_LDRB(4, 3, 0);          b.pc += 4;
    *b.c++ = A_LDRB(5, 3, 1);          b.pc += 4;
    *b.c++ = A_MOV_LSL(5, 5, 8);       b.pc += 4;
    *b.c++ = A_ORR_REG(4, 4, 5);       b.pc += 4;
    *b.c++ = A_LDRB(5, 3, 2);          b.pc += 4;
    *b.c++ = A_MOV_LSL(5, 5, 16);      b.pc += 4;
    *b.c++ = A_ORR_REG(4, 4, 5);       b.pc += 4;   /* length */
    *b.c++ = A_ADD_REG(8, 8, 4);       b.pc += 4;
    *b.c++ = A_CMP_R(4, 12);           b.pc += 4;
    rom_emit_branch(&b, "i_af_free_max", 0xDA000000u);
    *b.c++ = A_MOV_REG(12, 4);         b.pc += 4;   /* largest */
    uint32_t af_free_max = b.pc; rom_sym_set(&b, "af_free_max", af_free_max);
    *b.c++ = A_ADD_IMM(10, 10, 3);     b.pc += 4;
    *b.c++ = A_B(b.pc, af_free_loop);    b.pc += 4;
    uint32_t af_free_end_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "af_free_end_pc", af_free_end_pc);
    *b.c++ = A_MOV_LSL(0, 8, 8);       b.pc += 4;   /* total bytes */
    *b.c++ = A_MOV_LSL(1, 12, 8);      b.pc += 4;   /* largest bytes */
    *b.c++ = A_LDMIA(13, 0x4910u);     b.pc += 4;
    *b.c++ = A_MOV_REG(15, 14);        b.pc += 4;
    uint32_t af_free_fail_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "af_free_fail_pc", af_free_fail_pc);
    *b.c++ = A_MOV_IMM(0, 0);          b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0);          b.pc += 4;
    *b.c++ = A_LDMIA(13, 0x4910u);     b.pc += 4;
    *b.c++ = A_MOV_REG(15, 14);        b.pc += 4;
    rom_patch_name(&b, "i_af_free_fail1", "af_free_fail_pc");
    rom_patch_name(&b, "i_af_free_fail2", "af_free_fail_pc");
    rom_patch_name(&b, "i_af_free_end", "af_free_end_pc");
    rom_patch_name(&b, "i_af_free_max", "af_free_max");
    rom_patch_name(&b, "i_fsc_free_call", "adfs_free_pc");

    uint32_t adfs_cks_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4;
    *b.c++ = A_MOV_IMM(1, 255); b.pc += 4;
    *b.c++ = A_MOV_IMM(2, 254); b.pc += 4;
    uint32_t cks_loop = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "cks_loop", cks_loop);
    *b.c++ = A_CMP_IMM(1, 255); b.pc += 4;
    rom_emit_branch(&b, "i_cks_nofold", 0xDA000000u);
    *b.c++ = A_ADD_IMM(1, 1, 1); b.pc += 4;
    *b.c++ = A_AND_IMM(1, 1, 0xFF); b.pc += 4;
    uint32_t cks_nofold = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "cks_nofold", cks_nofold);
    *b.c++ = A_LDRB_REG(3, 0, 2); b.pc += 4;
    *b.c++ = A_ADD_REG(1, 1, 3); b.pc += 4;
    *b.c++ = A_SUBS_IMM(2, 2, 1); b.pc += 4;
    rom_emit_branch(&b, "i_cks_loop", 0xAA000000u);
    *b.c++ = A_AND_IMM(0, 1, 0xFF); b.pc += 4;
    *b.c++ = A_MOV_REG(15, 14); b.pc += 4;
    rom_patch_name(&b, "i_cks_nofold", "cks_nofold");
    rom_patch_name(&b, "i_cks_loop", "cks_loop");

    /* ADFS map statistics over in-memory old map at 0x3D00/0x3E00.
     * R0 = total free sectors, R1 = largest contiguous free fragment. */
    uint32_t adfs_map_stat_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4;

    *b.c++ = A_STMDB(13, 0x4FF0u); b.pc += 4;
    *b.c++ = A_MOV_IMM(4, 0x3D); b.pc += 4;
    *b.c++ = A_MOV_LSL(4, 4, 8); b.pc += 4;
    *b.c++ = A_MOV_IMM(5, 0x3E); b.pc += 4;
    *b.c++ = A_MOV_LSL(5, 5, 8); b.pc += 4;
    *b.c++ = A_LDRB(6, 5, 254); b.pc += 4;
    *b.c++ = A_MOV_IMM(8, 0); b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 0); b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0); b.pc += 4;
    uint32_t mstat_scan = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4;
    *b.c++ = A_CMP_R(8, 6); b.pc += 4;
    rom_emit_branch(&b, "i_mstat_end", 0xAA000000u);
    *b.c++ = A_ADD_REG(3, 5, 8); b.pc += 4;
    *b.c++ = A_LDRB(2, 3, 0); b.pc += 4;
    *b.c++ = A_LDRB(1, 3, 1); b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 8); b.pc += 4;
    *b.c++ = A_ORR_REG(2, 2, 1); b.pc += 4;
    *b.c++ = A_LDRB(1, 3, 2); b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 16); b.pc += 4;
    *b.c++ = A_ORR_REG(2, 2, 1); b.pc += 4;
    *b.c++ = A_ADD_REG(0, 0, 2); b.pc += 4;
    *b.c++ = A_CMP_R(2, 1); b.pc += 4;
    rom_emit_branch(&b, "i_mstat_max", 0xDA000000u);
    *b.c++ = A_MOV_REG(1, 2); b.pc += 4;
    uint32_t mstat_max = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "mstat_max", mstat_max);
    *b.c++ = A_ADD_IMM(8, 8, 3); b.pc += 4;
    *b.c++ = A_B(b.pc, mstat_scan); b.pc += 4;
    uint32_t mstat_end = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "mstat_end", mstat_end);
    *b.c++ = A_LDMIA(13, 0x4FF0u); b.pc += 4;
    *b.c++ = A_MOV_REG(15, 14); b.pc += 4;
    rom_patch_name(&b, "i_mstat_end", "mstat_end");
    rom_patch_name(&b, "i_mstat_max", "mstat_max");

    uint32_t adfs_map_alloc_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4;
    *b.c++ = A_STMDB(13, 0x4FF0u); b.pc += 4;
    *b.c++ = A_SUB_IMM(13, 13, 16); b.pc += 4;
    *b.c++ = A_STR(0, 13, 0); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0); b.pc += 4;
    rom_emit_branch(&b, "i_ma_zero", 0x0A000000u);
    *b.c++ = A_MOV_IMM(5, 0); b.pc += 4;
    *b.c++ = A_MOV_IMM(7, 0x3D); b.pc += 4;
    *b.c++ = A_MOV_LSL(7, 7, 8); b.pc += 4;
    *b.c++ = A_BL(b.pc, adfs_read_pc); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0); b.pc += 4;
    rom_emit_branch(&b, "i_ma_rd1", 0x0A000000u);
    *b.c++ = A_MOV_IMM(5, 1); b.pc += 4;
    *b.c++ = A_MOV_IMM(7, 0x3E); b.pc += 4;
    *b.c++ = A_MOV_LSL(7, 7, 8); b.pc += 4;
    *b.c++ = A_BL(b.pc, adfs_read_pc); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0); b.pc += 4;
    rom_emit_branch(&b, "i_ma_rd2", 0x0A000000u);
    *b.c++ = A_MOV_IMM(4, 0x3D); b.pc += 4;
    *b.c++ = A_MOV_LSL(4, 4, 8); b.pc += 4;
    *b.c++ = A_MOV_IMM(5, 0x3E); b.pc += 4;
    *b.c++ = A_MOV_LSL(5, 5, 8); b.pc += 4;
    *b.c++ = A_STR(4, 13, 8); b.pc += 4;
    *b.c++ = A_STR(5, 13, 12); b.pc += 4;
    *b.c++ = A_LDRB(6, 5, 254); b.pc += 4;
    *b.c++ = A_MOV_IMM(8, 0); b.pc += 4;
    uint32_t ma_scan = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "ma_scan", ma_scan);
    *b.c++ = A_CMP_R(8, 6); b.pc += 4;
    rom_emit_branch(&b, "i_ma_end", 0xAA000000u);
    *b.c++ = A_ADD_REG(3, 5, 8); b.pc += 4;
    *b.c++ = A_LDRB(0, 3, 0); b.pc += 4;
    *b.c++ = A_LDRB(1, 3, 1); b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 8); b.pc += 4;
    *b.c++ = A_ORR_REG(0, 0, 1); b.pc += 4;
    *b.c++ = A_LDRB(1, 3, 2); b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 16); b.pc += 4;
    *b.c++ = A_ORR_REG(0, 0, 1); b.pc += 4;
    *b.c++ = A_LDR(9, 13, 0); b.pc += 4;
    *b.c++ = A_CMP_R(0, 9); b.pc += 4;
    rom_emit_branch(&b, "i_ma_found", 0xAA000000u);
    *b.c++ = A_ADD_IMM(8, 8, 3); b.pc += 4;
    rom_emit_branch(&b, "i_ma_scan_loop", 0xEA000000u);
    uint32_t ma_found = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "ma_found", ma_found);
    *b.c++ = A_ADD_REG(3, 4, 8); b.pc += 4;
    *b.c++ = A_LDRB(10, 3, 0); b.pc += 4;
    *b.c++ = A_LDRB(1, 3, 1); b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 8); b.pc += 4;
    *b.c++ = A_ORR_REG(10, 10, 1); b.pc += 4;
    *b.c++ = A_LDRB(1, 3, 2); b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 16); b.pc += 4;
    *b.c++ = A_ORR_REG(10, 10, 1); b.pc += 4;
    *b.c++ = A_STR(10, 13, 4); b.pc += 4;
    *b.c++ = A_SUB_REG(11, 0, 9); b.pc += 4;
    *b.c++ = A_CMP_IMM(11, 0); b.pc += 4;
    rom_emit_branch(&b, "i_ma_remove", 0x0A000000u);
    *b.c++ = A_ADD_REG(1, 10, 9); b.pc += 4;
    *b.c++ = A_STRB(1, 3, 0); b.pc += 4;
    *b.c++ = A_LSR_IMM(2, 1, 8); b.pc += 4;
    *b.c++ = A_STRB(2, 3, 1); b.pc += 4;
    *b.c++ = A_LSR_IMM(2, 2, 8); b.pc += 4;
    *b.c++ = A_STRB(2, 3, 2); b.pc += 4;
    *b.c++ = A_ADD_REG(3, 5, 8); b.pc += 4;
    *b.c++ = A_STRB(11, 3, 0); b.pc += 4;
    *b.c++ = A_LSR_IMM(2, 11, 8); b.pc += 4;
    *b.c++ = A_STRB(2, 3, 1); b.pc += 4;
    *b.c++ = A_LSR_IMM(2, 2, 8); b.pc += 4;
    *b.c++ = A_STRB(2, 3, 2); b.pc += 4;
    rom_emit_branch(&b, "i_ma_update", 0xEA000000u);
    uint32_t ma_remove = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "ma_remove", ma_remove);
    *b.c++ = A_MOV_REG(1, 8); b.pc += 4;
    uint32_t ma_shift = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "ma_shift", ma_shift);
    *b.c++ = A_ADD_IMM(2, 1, 3); b.pc += 4;
    *b.c++ = A_CMP_R(2, 6); b.pc += 4;
    rom_emit_branch(&b, "i_ma_shift_done", 0xAA000000u);
    *b.c++ = A_ADD_REG(3, 4, 2); b.pc += 4;
    *b.c++ = A_ADD_REG(7, 4, 1); b.pc += 4;
    *b.c++ = A_LDRB(0, 3, 0); b.pc += 4;
    *b.c++ = A_STRB(0, 7, 0); b.pc += 4;
    *b.c++ = A_LDRB(0, 3, 1); b.pc += 4;
    *b.c++ = A_STRB(0, 7, 1); b.pc += 4;
    *b.c++ = A_LDRB(0, 3, 2); b.pc += 4;
    *b.c++ = A_STRB(0, 7, 2); b.pc += 4;
    *b.c++ = A_ADD_REG(3, 5, 2); b.pc += 4;
    *b.c++ = A_ADD_REG(7, 5, 1); b.pc += 4;
    *b.c++ = A_LDRB(0, 3, 0); b.pc += 4;
    *b.c++ = A_STRB(0, 7, 0); b.pc += 4;
    *b.c++ = A_LDRB(0, 3, 1); b.pc += 4;
    *b.c++ = A_STRB(0, 7, 1); b.pc += 4;
    *b.c++ = A_LDRB(0, 3, 2); b.pc += 4;
    *b.c++ = A_STRB(0, 7, 2); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, 3); b.pc += 4;
    rom_emit_branch(&b, "i_ma_shift_loop", 0xEA000000u);
    uint32_t ma_shift_done = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "ma_shift_done", ma_shift_done);
    *b.c++ = A_SUB_IMM(6, 6, 3); b.pc += 4;
    *b.c++ = A_STRB(6, 5, 254); b.pc += 4;
    uint32_t ma_update = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "ma_update", ma_update);
    *b.c++ = A_MOV_REG(0, 4); b.pc += 4;
    *b.c++ = A_BL(b.pc, adfs_cks_pc); b.pc += 4;
    *b.c++ = A_STRB(0, 4, 255); b.pc += 4;
    *b.c++ = A_MOV_REG(0, 5); b.pc += 4;
    *b.c++ = A_BL(b.pc, adfs_cks_pc); b.pc += 4;
    *b.c++ = A_STRB(0, 5, 255); b.pc += 4;
    *b.c++ = A_STR(4, 13, 8); b.pc += 4;
    *b.c++ = A_STR(5, 13, 12); b.pc += 4;
    *b.c++ = A_MOV_IMM(5, 0); b.pc += 4;
    *b.c++ = A_MOV_REG(7, 4); b.pc += 4;
    *b.c++ = A_BL(b.pc, adfs_write_pc); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0); b.pc += 4;
    rom_emit_branch(&b, "i_ma_wr1", 0x0A000000u);
    *b.c++ = A_LDR(7, 13, 12); b.pc += 4;
    *b.c++ = A_MOV_IMM(5, 1); b.pc += 4;
    *b.c++ = A_BL(b.pc, adfs_write_pc); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0); b.pc += 4;
    rom_emit_branch(&b, "i_ma_wr2", 0x0A000000u);
    *b.c++ = A_MOV_IMM(3, 0xBE0); b.pc += 4;   /* clear ADFS errno */
    *b.c++ = A_MOV_IMM(2, 0); b.pc += 4;
    *b.c++ = A_STR(2, 3, 0); b.pc += 4;
    *b.c++ = A_LDR(0, 13, 4); b.pc += 4;
    rom_emit_branch(&b, "i_ma_ok", 0xEA000000u);
    /* No contiguous fragment fits.  errno 98 "compaction required"
     * (total free >= requested but largest < requested) vs errno 1. */
    uint32_t ma_full = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "ma_full", ma_full);
    *b.c++ = A_LDR(9, 13, 0); b.pc += 4;
    *b.c++ = A_BL(b.pc, adfs_map_stat_pc); b.pc += 4;
    *b.c++ = A_LDR(9, 13, 0); b.pc += 4;
    *b.c++ = A_MOV_IMM(2, 1); b.pc += 4;
    *b.c++ = A_CMP_R(0, 9); b.pc += 4;
    rom_emit_branch(&b, "i_ma_full_space", 0xBA000000u);
    *b.c++ = A_CMP_R(1, 9); b.pc += 4;
    rom_emit_branch(&b, "i_ma_full_frag", 0xAA000000u);
    *b.c++ = A_MOV_IMM(2, 98); b.pc += 4;
    uint32_t ma_full_set = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "ma_full_set", ma_full_set);
    *b.c++ = A_MOV_IMM(3, 0xBE0); b.pc += 4;
    *b.c++ = A_STR(2, 3, 0); b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 0); b.pc += 4;
    rom_emit_branch(&b, "i_ma_full_done", 0xEA000000u);
    uint32_t ma_fail = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "ma_fail", ma_fail);
    *b.c++ = A_MOV_IMM(3, 0xBE0); b.pc += 4;
    *b.c++ = A_MOV_IMM(2, 1); b.pc += 4;
    *b.c++ = A_STR(2, 3, 0); b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 0); b.pc += 4;
    uint32_t ma_done = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "ma_done", ma_done);
    *b.c++ = A_ADD_IMM(13, 13, 16); b.pc += 4;
    *b.c++ = A_LDMIA(13, 0x4FF0u); b.pc += 4;
    *b.c++ = A_MOV_REG(15, 14); b.pc += 4;
    rom_patch_name(&b, "i_ma_zero", "ma_fail");
    rom_patch_name(&b, "i_ma_rd1", "ma_fail");
    rom_patch_name(&b, "i_ma_rd2", "ma_fail");
    rom_patch_name(&b, "i_ma_end", "ma_full");
    rom_patch_name(&b, "i_ma_full_space", "ma_full_set");
    rom_patch_name(&b, "i_ma_full_frag", "ma_full_set");
    rom_patch_name(&b, "i_ma_full_done", "ma_done");
    rom_patch_name(&b, "i_ma_found", "ma_found");
    rom_patch_name(&b, "i_ma_scan_loop", "ma_scan");
    rom_patch_name(&b, "i_ma_remove", "ma_remove");
    rom_patch_name(&b, "i_ma_update", "ma_update");
    rom_patch_name(&b, "i_ma_shift_done", "ma_shift_done");
    rom_patch_name(&b, "i_ma_shift_loop", "ma_shift");
    rom_patch_name(&b, "i_ma_wr1", "ma_fail");
    rom_patch_name(&b, "i_ma_wr2", "ma_fail");
    rom_patch_name(&b, "i_ma_ok", "ma_done");

    uint32_t adfs_map_free_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4;
    *b.c++ = A_STMDB(13, 0x4FF0u); b.pc += 4;
    *b.c++ = A_SUB_IMM(13, 13, 16); b.pc += 4;
    *b.c++ = A_STR(0, 13, 0); b.pc += 4;
    *b.c++ = A_STR(1, 13, 4); b.pc += 4;
    *b.c++ = A_MOV_IMM(5, 0); b.pc += 4;
    *b.c++ = A_MOV_IMM(7, 0x3D); b.pc += 4;
    *b.c++ = A_MOV_LSL(7, 7, 8); b.pc += 4;
    *b.c++ = A_BL(b.pc, adfs_read_pc); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0); b.pc += 4;
    rom_emit_branch(&b, "i_mf_rd1", 0x0A000000u);
    *b.c++ = A_MOV_IMM(5, 1); b.pc += 4;
    *b.c++ = A_MOV_IMM(7, 0x3E); b.pc += 4;
    *b.c++ = A_MOV_LSL(7, 7, 8); b.pc += 4;
    *b.c++ = A_BL(b.pc, adfs_read_pc); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0); b.pc += 4;
    rom_emit_branch(&b, "i_mf_rd2", 0x0A000000u);
    *b.c++ = A_MOV_IMM(4, 0x3D); b.pc += 4;
    *b.c++ = A_MOV_LSL(4, 4, 8); b.pc += 4;
    *b.c++ = A_MOV_IMM(5, 0x3E); b.pc += 4;
    *b.c++ = A_MOV_LSL(5, 5, 8); b.pc += 4;
    *b.c++ = A_STR(4, 13, 8); b.pc += 4;
    *b.c++ = A_STR(5, 13, 12); b.pc += 4;
    *b.c++ = A_LDRB(6, 5, 254); b.pc += 4;
    *b.c++ = A_MOV_IMM(8, 0); b.pc += 4;
    uint32_t mf_scan = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "mf_scan", mf_scan);
    *b.c++ = A_CMP_R(8, 6); b.pc += 4;
    rom_emit_branch(&b, "i_mf_scan_end", 0xAA000000u);
    *b.c++ = A_ADD_REG(3, 4, 8); b.pc += 4;
    *b.c++ = A_LDRB(0, 3, 0); b.pc += 4;
    *b.c++ = A_LDRB(1, 3, 1); b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 8); b.pc += 4;
    *b.c++ = A_ORR_REG(0, 0, 1); b.pc += 4;
    *b.c++ = A_LDRB(1, 3, 2); b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 16); b.pc += 4;
    *b.c++ = A_ORR_REG(0, 0, 1); b.pc += 4;
    *b.c++ = A_LDR(9, 13, 0); b.pc += 4;
    *b.c++ = A_CMP_R(0, 9); b.pc += 4;
    rom_emit_branch(&b, "i_mf_at", 0xAA000000u);
    *b.c++ = A_ADD_IMM(8, 8, 3); b.pc += 4;
    rom_emit_branch(&b, "i_mf_scan_loop", 0xEA000000u);
    uint32_t mf_at = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "mf_at", mf_at);
    *b.c++ = A_CMP_R(8, 6); b.pc += 4;
    rom_emit_branch(&b, "i_mf_tryprev", 0xAA000000u);
    *b.c++ = A_LDR(9, 13, 0); b.pc += 4;
    *b.c++ = A_LDR(10, 13, 4); b.pc += 4;
    *b.c++ = A_ADD_REG(10, 10, 9); b.pc += 4;
    *b.c++ = A_CMP_R(0, 10); b.pc += 4;
    rom_emit_branch(&b, "i_mf_tryprev2", 0x1A000000u);
    *b.c++ = A_ADD_REG(3, 4, 8); b.pc += 4;
    *b.c++ = A_STRB(9, 3, 0); b.pc += 4;
    *b.c++ = A_LSR_IMM(1, 9, 8); b.pc += 4;
    *b.c++ = A_STRB(1, 3, 1); b.pc += 4;
    *b.c++ = A_LSR_IMM(1, 1, 8); b.pc += 4;
    *b.c++ = A_STRB(1, 3, 2); b.pc += 4;
    *b.c++ = A_ADD_REG(3, 5, 8); b.pc += 4;
    *b.c++ = A_LDRB(0, 3, 0); b.pc += 4;
    *b.c++ = A_LDRB(1, 3, 1); b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 8); b.pc += 4;
    *b.c++ = A_ORR_REG(0, 0, 1); b.pc += 4;
    *b.c++ = A_LDRB(1, 3, 2); b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 16); b.pc += 4;
    *b.c++ = A_ORR_REG(0, 0, 1); b.pc += 4;
    *b.c++ = A_LDR(10, 13, 4); b.pc += 4;
    *b.c++ = A_ADD_REG(0, 0, 10); b.pc += 4;
    *b.c++ = A_STRB(0, 3, 0); b.pc += 4;
    *b.c++ = A_LSR_IMM(1, 0, 8); b.pc += 4;
    *b.c++ = A_STRB(1, 3, 1); b.pc += 4;
    *b.c++ = A_LSR_IMM(1, 1, 8); b.pc += 4;
    *b.c++ = A_STRB(1, 3, 2); b.pc += 4;
    rom_emit_branch(&b, "i_mf_update", 0xEA000000u);
    uint32_t mf_tryprev = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "mf_tryprev", mf_tryprev);
    *b.c++ = A_CMP_IMM(8, 0); b.pc += 4;
    rom_emit_branch(&b, "i_mf_insert", 0x0A000000u);
    *b.c++ = A_SUB_IMM(7, 8, 3); b.pc += 4;
    *b.c++ = A_ADD_REG(3, 4, 7); b.pc += 4;
    *b.c++ = A_LDRB(0, 3, 0); b.pc += 4;
    *b.c++ = A_LDRB(1, 3, 1); b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 8); b.pc += 4;
    *b.c++ = A_ORR_REG(0, 0, 1); b.pc += 4;
    *b.c++ = A_LDRB(1, 3, 2); b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 16); b.pc += 4;
    *b.c++ = A_ORR_REG(0, 0, 1); b.pc += 4;
    *b.c++ = A_ADD_REG(3, 5, 7); b.pc += 4;
    *b.c++ = A_LDRB(9, 3, 0); b.pc += 4;
    *b.c++ = A_LDRB(1, 3, 1); b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 8); b.pc += 4;
    *b.c++ = A_ORR_REG(9, 9, 1); b.pc += 4;
    *b.c++ = A_LDRB(1, 3, 2); b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 16); b.pc += 4;
    *b.c++ = A_ORR_REG(9, 9, 1); b.pc += 4;
    *b.c++ = A_ADD_REG(0, 0, 9); b.pc += 4;
    *b.c++ = A_LDR(10, 13, 0); b.pc += 4;
    *b.c++ = A_CMP_R(0, 10); b.pc += 4;
    rom_emit_branch(&b, "i_mf_insert2", 0x1A000000u);
    *b.c++ = A_LDR(10, 13, 4); b.pc += 4;
    *b.c++ = A_ADD_REG(9, 9, 10); b.pc += 4;
    *b.c++ = A_ADD_REG(3, 5, 7); b.pc += 4;
    *b.c++ = A_STRB(9, 3, 0); b.pc += 4;
    *b.c++ = A_LSR_IMM(1, 9, 8); b.pc += 4;
    *b.c++ = A_STRB(1, 3, 1); b.pc += 4;
    *b.c++ = A_LSR_IMM(1, 1, 8); b.pc += 4;
    *b.c++ = A_STRB(1, 3, 2); b.pc += 4;
    rom_emit_branch(&b, "i_mf_update2", 0xEA000000u);
    uint32_t mf_insert_end = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "mf_insert_end", mf_insert_end);
    *b.c++ = A_MOV_REG(8, 6); b.pc += 4;
    uint32_t mf_insert = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "mf_insert", mf_insert);
    *b.c++ = A_MOV_REG(1, 6); b.pc += 4;
    *b.c++ = A_SUB_IMM(1, 1, 3); b.pc += 4;
    uint32_t mf_shift = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "mf_shift", mf_shift);
    *b.c++ = A_CMP_R(1, 8); b.pc += 4;
    rom_emit_branch(&b, "i_mf_shift_done", 0xBA000000u);
    *b.c++ = A_ADD_IMM(2, 1, 3); b.pc += 4;
    *b.c++ = A_ADD_REG(3, 4, 1); b.pc += 4;
    *b.c++ = A_ADD_REG(7, 4, 2); b.pc += 4;
    *b.c++ = A_LDRB(0, 3, 0); b.pc += 4;
    *b.c++ = A_STRB(0, 7, 0); b.pc += 4;
    *b.c++ = A_LDRB(0, 3, 1); b.pc += 4;
    *b.c++ = A_STRB(0, 7, 1); b.pc += 4;
    *b.c++ = A_LDRB(0, 3, 2); b.pc += 4;
    *b.c++ = A_STRB(0, 7, 2); b.pc += 4;
    *b.c++ = A_ADD_REG(3, 5, 1); b.pc += 4;
    *b.c++ = A_ADD_REG(7, 5, 2); b.pc += 4;
    *b.c++ = A_LDRB(0, 3, 0); b.pc += 4;
    *b.c++ = A_STRB(0, 7, 0); b.pc += 4;
    *b.c++ = A_LDRB(0, 3, 1); b.pc += 4;
    *b.c++ = A_STRB(0, 7, 1); b.pc += 4;
    *b.c++ = A_LDRB(0, 3, 2); b.pc += 4;
    *b.c++ = A_STRB(0, 7, 2); b.pc += 4;
    *b.c++ = A_SUB_IMM(1, 1, 3); b.pc += 4;
    rom_emit_branch(&b, "i_mf_shift_loop", 0xEA000000u);
    uint32_t mf_shift_done = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "mf_shift_done", mf_shift_done);
    *b.c++ = A_ADD_IMM(6, 6, 3); b.pc += 4;
    *b.c++ = A_STRB(6, 5, 254); b.pc += 4;
    *b.c++ = A_ADD_REG(3, 4, 8); b.pc += 4;
    *b.c++ = A_LDR(9, 13, 0); b.pc += 4;
    *b.c++ = A_STRB(9, 3, 0); b.pc += 4;
    *b.c++ = A_LSR_IMM(1, 9, 8); b.pc += 4;
    *b.c++ = A_STRB(1, 3, 1); b.pc += 4;
    *b.c++ = A_LSR_IMM(1, 1, 8); b.pc += 4;
    *b.c++ = A_STRB(1, 3, 2); b.pc += 4;
    *b.c++ = A_ADD_REG(3, 5, 8); b.pc += 4;
    *b.c++ = A_LDR(10, 13, 4); b.pc += 4;
    *b.c++ = A_STRB(10, 3, 0); b.pc += 4;
    *b.c++ = A_LSR_IMM(1, 10, 8); b.pc += 4;
    *b.c++ = A_STRB(1, 3, 1); b.pc += 4;
    *b.c++ = A_LSR_IMM(1, 1, 8); b.pc += 4;
    *b.c++ = A_STRB(1, 3, 2); b.pc += 4;
    uint32_t mf_update = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "mf_update", mf_update);
    *b.c++ = A_MOV_REG(0, 4); b.pc += 4;
    *b.c++ = A_BL(b.pc, adfs_cks_pc); b.pc += 4;
    *b.c++ = A_STRB(0, 4, 255); b.pc += 4;
    *b.c++ = A_MOV_REG(0, 5); b.pc += 4;
    *b.c++ = A_BL(b.pc, adfs_cks_pc); b.pc += 4;
    *b.c++ = A_STRB(0, 5, 255); b.pc += 4;
    *b.c++ = A_STR(4, 13, 8); b.pc += 4;
    *b.c++ = A_STR(5, 13, 12); b.pc += 4;
    *b.c++ = A_MOV_IMM(5, 0); b.pc += 4;
    *b.c++ = A_MOV_REG(7, 4); b.pc += 4;
    *b.c++ = A_BL(b.pc, adfs_write_pc); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0); b.pc += 4;
    rom_emit_branch(&b, "i_mf_wr1", 0x0A000000u);
    *b.c++ = A_LDR(7, 13, 12); b.pc += 4;
    *b.c++ = A_MOV_IMM(5, 1); b.pc += 4;
    *b.c++ = A_BL(b.pc, adfs_write_pc); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0); b.pc += 4;
    rom_emit_branch(&b, "i_mf_wr2", 0x0A000000u);
    *b.c++ = A_MOV_IMM(0, 1); b.pc += 4;
    rom_emit_branch(&b, "i_mf_ok", 0xEA000000u);
    uint32_t mf_fail = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "mf_fail", mf_fail);
    *b.c++ = A_MOV_IMM(0, 0); b.pc += 4;
    uint32_t mf_done = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "mf_done", mf_done);
    *b.c++ = A_ADD_IMM(13, 13, 16); b.pc += 4;
    *b.c++ = A_LDMIA(13, 0x4FF0u); b.pc += 4;
    *b.c++ = A_MOV_REG(15, 14); b.pc += 4;
    rom_patch_name(&b, "i_mf_rd1", "mf_fail");
    rom_patch_name(&b, "i_mf_rd2", "mf_fail");
    rom_patch_name(&b, "i_mf_scan_end", "mf_insert_end");
    rom_patch_name(&b, "i_mf_at", "mf_at");
    rom_patch_name(&b, "i_mf_scan_loop", "mf_scan");
    rom_patch_name(&b, "i_mf_tryprev", "mf_tryprev");
    rom_patch_name(&b, "i_mf_tryprev2", "mf_insert");
    rom_patch_name(&b, "i_mf_update", "mf_update");
    rom_patch_name(&b, "i_mf_insert", "mf_insert");
    rom_patch_name(&b, "i_mf_insert2", "mf_insert");
    rom_patch_name(&b, "i_mf_update2", "mf_update");
    rom_patch_name(&b, "i_mf_shift_done", "mf_shift_done");
    rom_patch_name(&b, "i_mf_shift_loop", "mf_shift");
    rom_patch_name(&b, "i_mf_wr1", "mf_fail");
    rom_patch_name(&b, "i_mf_wr2", "mf_fail");
    rom_patch_name(&b, "i_mf_ok", "mf_done");

    /* ADFS map find: read-only scan of on-disc old map (sectors 0/1) for
     * the lowest-start contiguous free fragment of at least R0 sectors.
     * Returns R0 = first sector, or 0.  Does not modify the map. */
    uint32_t adfs_map_find_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4;
    *b.c++ = A_STMDB(13, 0x4FF0u); b.pc += 4;
    *b.c++ = A_SUB_IMM(13, 13, 16); b.pc += 4;
    *b.c++ = A_STR(0, 13, 0); b.pc += 4;
    *b.c++ = A_MOV_IMM(5, 0); b.pc += 4;
    *b.c++ = A_MOV_IMM(7, 0x3D); b.pc += 4;
    *b.c++ = A_MOV_LSL(7, 7, 8); b.pc += 4;
    *b.c++ = A_BL(b.pc, adfs_read_pc); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0); b.pc += 4;
    rom_emit_branch(&b, "i_mfind_rd1", 0x0A000000u);
    *b.c++ = A_MOV_IMM(5, 1); b.pc += 4;
    *b.c++ = A_MOV_IMM(7, 0x3E); b.pc += 4;
    *b.c++ = A_MOV_LSL(7, 7, 8); b.pc += 4;
    *b.c++ = A_BL(b.pc, adfs_read_pc); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0); b.pc += 4;
    rom_emit_branch(&b, "i_mfind_rd2", 0x0A000000u);
    *b.c++ = A_MOV_IMM(4, 0x3D); b.pc += 4;
    *b.c++ = A_MOV_LSL(4, 4, 8); b.pc += 4;
    *b.c++ = A_MOV_IMM(5, 0x3E); b.pc += 4;
    *b.c++ = A_MOV_LSL(5, 5, 8); b.pc += 4;
    *b.c++ = A_LDRB(6, 5, 254); b.pc += 4;
    *b.c++ = A_MOV_IMM(8, 0); b.pc += 4;
    uint32_t mfind_scan = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4;
    *b.c++ = A_CMP_R(8, 6); b.pc += 4;
    rom_emit_branch(&b, "i_mfind_end", 0xAA000000u);
    *b.c++ = A_ADD_REG(3, 5, 8); b.pc += 4;
    *b.c++ = A_LDRB(0, 3, 0); b.pc += 4;
    *b.c++ = A_LDRB(1, 3, 1); b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 8); b.pc += 4;
    *b.c++ = A_ORR_REG(0, 0, 1); b.pc += 4;
    *b.c++ = A_LDRB(1, 3, 2); b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 16); b.pc += 4;
    *b.c++ = A_ORR_REG(0, 0, 1); b.pc += 4;
    *b.c++ = A_LDR(9, 13, 0); b.pc += 4;
    *b.c++ = A_CMP_R(0, 9); b.pc += 4;
    rom_emit_branch(&b, "i_mfind_found", 0xAA000000u);
    *b.c++ = A_ADD_IMM(8, 8, 3); b.pc += 4;
    *b.c++ = A_B(b.pc, mfind_scan); b.pc += 4;
    uint32_t mfind_found = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "mfind_found", mfind_found);
    *b.c++ = A_ADD_REG(3, 4, 8); b.pc += 4;
    *b.c++ = A_LDRB(0, 3, 0); b.pc += 4;
    *b.c++ = A_LDRB(1, 3, 1); b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 8); b.pc += 4;
    *b.c++ = A_ORR_REG(0, 0, 1); b.pc += 4;
    *b.c++ = A_LDRB(1, 3, 2); b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 16); b.pc += 4;
    *b.c++ = A_ORR_REG(0, 0, 1); b.pc += 4;
    rom_emit_branch(&b, "i_mfind_done", 0xEA000000u);
    uint32_t mfind_fail = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "mfind_fail", mfind_fail);
    *b.c++ = A_MOV_IMM(0, 0); b.pc += 4;
    uint32_t mfind_done = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "mfind_done", mfind_done);
    *b.c++ = A_ADD_IMM(13, 13, 16); b.pc += 4;
    *b.c++ = A_LDMIA(13, 0x4FF0u); b.pc += 4;
    *b.c++ = A_MOV_REG(15, 14); b.pc += 4;
    rom_patch_name(&b, "i_mfind_rd1", "mfind_fail");
    rom_patch_name(&b, "i_mfind_rd2", "mfind_fail");
    rom_patch_name(&b, "i_mfind_end", "mfind_fail");
    rom_patch_name(&b, "i_mfind_found", "mfind_found");
    rom_patch_name(&b, "i_mfind_done", "mfind_done");

    /* ADFS whole-disc old-map compaction (public *Compact semantics:
     * collect free space by moving files).  Scope: relocate root-level
     * regular files downward into lower free space; fixed sectors 0/1
     * (map), 2-6 (root directory) and subdirectories are not moved.
     * Free totals preserved; fragments stay sorted + merged.
     * Returns R0 = number of files moved. */
    adfs_map_compact_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4;
    *b.c++ = A_STMDB(13, 0x4FF0u); b.pc += 4;
    *b.c++ = A_SUB_IMM(13, 13, 32); b.pc += 4;
    *b.c++ = A_MOV_IMM(9, 0); b.pc += 4;
    *b.c++ = A_STR(9, 13, 24); b.pc += 4;      /* moved count */
    *b.c++ = A_MOV_IMM(3, 0xBE0); b.pc += 4;   /* scratch moved at 0xBE8 */
    *b.c++ = A_STR(9, 3, 8); b.pc += 4;
    uint32_t compact_restart = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4;
    *b.c++ = A_MOV_IMM(5, 2); b.pc += 4;
    *b.c++ = A_MOV_IMM(7, 0x38); b.pc += 4;
    *b.c++ = A_MOV_LSL(7, 7, 8); b.pc += 4;
    *b.c++ = A_BL(b.pc, adfs_read_dir_pc); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0); b.pc += 4;
    rom_emit_branch(&b, "i_cmp_rd", 0x0A000000u);
    *b.c++ = A_MOV_IMM(4, 0x38); b.pc += 4;
    *b.c++ = A_MOV_LSL(4, 4, 8); b.pc += 4;
    *b.c++ = A_ADD_IMM(4, 4, 5); b.pc += 4;
    *b.c++ = A_MOV_IMM(11, 47); b.pc += 4;
    uint32_t compact_scan = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4;
    *b.c++ = A_CMP_IMM(11, 0); b.pc += 4;
    rom_emit_branch(&b, "i_cmp_done", 0x0A000000u);
    *b.c++ = A_LDRB(0, 4, 0); b.pc += 4;
    *b.c++ = A_AND_IMM(0, 0, 0x7F); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0); b.pc += 4;
    rom_emit_branch(&b, "i_cmp_next0", 0x0A000000u);
    /* length 32-bit */
    *b.c++ = A_LDRB(0, 4, 18); b.pc += 4;
    *b.c++ = A_LDRB(1, 4, 19); b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 8); b.pc += 4;
    *b.c++ = A_ORR_REG(0, 0, 1); b.pc += 4;
    *b.c++ = A_LDRB(1, 4, 20); b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 16); b.pc += 4;
    *b.c++ = A_ORR_REG(0, 0, 1); b.pc += 4;
    *b.c++ = A_LDRB(1, 4, 21); b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 24); b.pc += 4;
    *b.c++ = A_ORR_REG(0, 0, 1); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0); b.pc += 4;
    rom_emit_branch(&b, "i_cmp_next1", 0x0A000000u);
    *b.c++ = A_ADD_IMM(0, 0, 255); b.pc += 4;
    *b.c++ = A_LSR_IMM(10, 0, 8); b.pc += 4;   /* Ls sectors */
    *b.c++ = A_STR(10, 13, 12); b.pc += 4;
    /* source start sector S */
    *b.c++ = A_LDRB(0, 4, 22); b.pc += 4;
    *b.c++ = A_LDRB(1, 4, 23); b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 8); b.pc += 4;
    *b.c++ = A_ORR_REG(0, 0, 1); b.pc += 4;
    *b.c++ = A_LDRB(1, 4, 24); b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 16); b.pc += 4;
    *b.c++ = A_ORR_REG(0, 0, 1); b.pc += 4;
    *b.c++ = A_STR(0, 13, 8); b.pc += 4;       /* save S */
    /* directory check: read first sector into 0x4800, look for Hugo */
    *b.c++ = A_MOV_REG(5, 0); b.pc += 4;
    *b.c++ = A_MOV_IMM(7, 0x48); b.pc += 4;
    *b.c++ = A_MOV_LSL(7, 7, 8); b.pc += 4;
    *b.c++ = A_STR(4, 13, 0); b.pc += 4;
    *b.c++ = A_BL(b.pc, adfs_read_pc); b.pc += 4;
    *b.c++ = A_LDR(4, 13, 0); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0); b.pc += 4;
    rom_emit_branch(&b, "i_cmp_next2", 0x0A000000u);
    *b.c++ = A_MOV_IMM(1, 0x48); b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 8); b.pc += 4;
    *b.c++ = A_LDRB(0, 1, 1); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0x48); b.pc += 4;
    rom_emit_branch(&b, "i_cmp_next3", 0x1A000000u);
    *b.c++ = A_LDRB(0, 1, 2); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0x75); b.pc += 4;
    rom_emit_branch(&b, "i_cmp_next4", 0x1A000000u);
    *b.c++ = A_LDRB(0, 1, 3); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0x67); b.pc += 4;
    rom_emit_branch(&b, "i_cmp_next5", 0x1A000000u);
    *b.c++ = A_LDRB(0, 1, 4); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0x6F); b.pc += 4;
    rom_emit_branch(&b, "i_cmp_next6", 0x1A000000u);
    rom_emit_branch(&b, "i_cmp_isdir", 0xEA000000u);
    uint32_t compact_regular = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "compact_regular", compact_regular);
    *b.c++ = A_LDR(0, 13, 12); b.pc += 4;      /* Ls */
    *b.c++ = A_STR(4, 13, 0); b.pc += 4;
    *b.c++ = A_BL(b.pc, adfs_map_find_pc); b.pc += 4;
    *b.c++ = A_LDR(4, 13, 0); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0); b.pc += 4;
    rom_emit_branch(&b, "i_cmp_next7", 0x0A000000u);
    *b.c++ = A_MOV_REG(10, 0); b.pc += 4;      /* T */
    *b.c++ = A_LDR(9, 13, 8); b.pc += 4;       /* S */
    *b.c++ = A_CMP_R(10, 9); b.pc += 4;
    rom_emit_branch(&b, "i_cmp_next8", 0xAA000000u);
    *b.c++ = A_STR(10, 13, 16); b.pc += 4;     /* save T */
    *b.c++ = A_STR(4, 13, 0); b.pc += 4;
    /* copy Ls sectors S->T (disjoint, forward safe) */
    *b.c++ = A_MOV_IMM(8, 0); b.pc += 4;
    uint32_t compact_copy = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4;
    *b.c++ = A_LDR(9, 13, 12); b.pc += 4;
    *b.c++ = A_CMP_R(8, 9); b.pc += 4;
    rom_emit_branch(&b, "i_cmp_copied", 0xAA000000u);
    *b.c++ = A_LDR(5, 13, 8); b.pc += 4;
    *b.c++ = A_ADD_REG(5, 5, 8); b.pc += 4;
    *b.c++ = A_MOV_IMM(7, 0x48); b.pc += 4;
    *b.c++ = A_MOV_LSL(7, 7, 8); b.pc += 4;
    *b.c++ = A_BL(b.pc, adfs_read_pc); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0); b.pc += 4;
    rom_emit_branch(&b, "i_cmp_cfail", 0x0A000000u);
    *b.c++ = A_LDR(5, 13, 16); b.pc += 4;
    *b.c++ = A_ADD_REG(5, 5, 8); b.pc += 4;
    *b.c++ = A_MOV_IMM(7, 0x48); b.pc += 4;
    *b.c++ = A_MOV_LSL(7, 7, 8); b.pc += 4;
    *b.c++ = A_BL(b.pc, adfs_write_pc); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0); b.pc += 4;
    rom_emit_branch(&b, "i_cmp_cfail2", 0x0A000000u);
    *b.c++ = A_ADD_IMM(8, 8, 1); b.pc += 4;
    *b.c++ = A_B(b.pc, compact_copy); b.pc += 4;
    uint32_t compact_copied = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "compact_copied", compact_copied);
    *b.c++ = A_LDR(4, 13, 0); b.pc += 4;
    /* alloc dest (removes T..T+Ls) */
    *b.c++ = A_LDR(0, 13, 12); b.pc += 4;
    *b.c++ = A_STR(4, 13, 0); b.pc += 4;
    *b.c++ = A_BL(b.pc, adfs_map_alloc_pc); b.pc += 4;
    *b.c++ = A_LDR(4, 13, 0); b.pc += 4;
    /* free source */
    *b.c++ = A_LDR(0, 13, 8); b.pc += 4;
    *b.c++ = A_LDR(1, 13, 12); b.pc += 4;
    *b.c++ = A_STR(4, 13, 0); b.pc += 4;
    *b.c++ = A_BL(b.pc, adfs_map_free_pc); b.pc += 4;
    *b.c++ = A_LDR(4, 13, 0); b.pc += 4;
    /* rewrite entry start sector bytes 22-24 */
    *b.c++ = A_LDR(9, 13, 16); b.pc += 4;
    *b.c++ = A_STRB(9, 4, 22); b.pc += 4;
    *b.c++ = A_LSR_IMM(0, 9, 8); b.pc += 4;
    *b.c++ = A_STRB(0, 4, 23); b.pc += 4;
    *b.c++ = A_LSR_IMM(0, 0, 8); b.pc += 4;
    *b.c++ = A_STRB(0, 4, 24); b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0x38); b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 8); b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 0); b.pc += 4;
    *b.c++ = A_STRB(0, 1, 1279); b.pc += 4;
    *b.c++ = A_MOV_IMM(5, 2); b.pc += 4;
    *b.c++ = A_MOV_IMM(7, 0x38); b.pc += 4;
    *b.c++ = A_MOV_LSL(7, 7, 8); b.pc += 4;
    *b.c++ = A_STR(4, 13, 0); b.pc += 4;
    rom_emit_branch(&b, "i_cmp_wdir", 0xEB000000u);
    *b.c++ = A_LDR(4, 13, 0); b.pc += 4;
    /* bump moved, restart */
    *b.c++ = A_LDR(9, 13, 24); b.pc += 4;
    *b.c++ = A_ADD_IMM(9, 9, 1); b.pc += 4;
    *b.c++ = A_STR(9, 13, 24); b.pc += 4;
    *b.c++ = A_MOV_IMM(3, 0xBE0); b.pc += 4;
    *b.c++ = A_STR(9, 3, 8); b.pc += 4;        /* 0xBE8 moved */
    *b.c++ = A_B(b.pc, compact_restart); b.pc += 4;
    uint32_t compact_next = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "compact_next", compact_next);
    *b.c++ = A_ADD_IMM(4, 4, 26); b.pc += 4;
    *b.c++ = A_SUB_IMM(11, 11, 1); b.pc += 4;
    *b.c++ = A_B(b.pc, compact_scan); b.pc += 4;
    uint32_t compact_done = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "compact_done", compact_done);
    *b.c++ = A_LDR(0, 13, 24); b.pc += 4;
    *b.c++ = A_ADD_IMM(13, 13, 32); b.pc += 4;
    *b.c++ = A_LDMIA(13, 0x4FF0u); b.pc += 4;
    *b.c++ = A_MOV_REG(15, 14); b.pc += 4;
    uint32_t compact_fail = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "compact_fail", compact_fail);
    *b.c++ = A_MOV_IMM(0, 0); b.pc += 4;
    *b.c++ = A_ADD_IMM(13, 13, 32); b.pc += 4;
    *b.c++ = A_LDMIA(13, 0x4FF0u); b.pc += 4;
    *b.c++ = A_MOV_REG(15, 14); b.pc += 4;
    rom_patch_name(&b, "i_cmp_rd", "compact_fail");
    rom_patch_name(&b, "i_cmp_done", "compact_done");
    rom_patch_name(&b, "i_cmp_next0", "compact_next");
    rom_patch_name(&b, "i_cmp_next1", "compact_next");
    rom_patch_name(&b, "i_cmp_next2", "compact_next");
    rom_patch_name(&b, "i_cmp_next3", "compact_regular");
    rom_patch_name(&b, "i_cmp_next4", "compact_regular");
    rom_patch_name(&b, "i_cmp_next5", "compact_regular");
    rom_patch_name(&b, "i_cmp_next6", "compact_regular");
    rom_patch_name(&b, "i_cmp_isdir", "compact_next");
    rom_patch_name(&b, "i_cmp_next7", "compact_next");
    rom_patch_name(&b, "i_cmp_next8", "compact_next");
    rom_patch_name(&b, "i_cmp_copied", "compact_copied");
    rom_patch_name(&b, "i_cmp_cfail", "compact_fail");
    rom_patch_name(&b, "i_cmp_cfail2", "compact_fail");

    adfs_write_dir_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "adfs_write_dir_pc", adfs_write_dir_pc);
    *b.c++ = A_STMDB(13, 0x48A0u); b.pc += 4;
    *b.c++ = A_MOV_IMM(11, 5); b.pc += 4;
    uint32_t wd_loop = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "wd_loop", wd_loop);
    *b.c++ = A_BL(b.pc, adfs_write_pc); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0); b.pc += 4;
    rom_emit_branch(&b, "i_wd_fail", 0x0A000000u);
    *b.c++ = A_ADD_IMM(5, 5, 1); b.pc += 4;
    *b.c++ = A_SUBS_IMM(11, 11, 1); b.pc += 4;
    rom_emit_branch(&b, "i_wd_loop", 0x1A000000u);
    /* Write-through: if the canonical 0x3800 buffer was written (R7 is now
     * 0x3D00), it still matches the disc, so refresh the cache entry. */
    *b.c++ = A_MOV_IMM(4, 0x3D); b.pc += 4;
    *b.c++ = A_MOV_LSL(4, 4, 8); b.pc += 4;
    *b.c++ = A_CMP_R(7, 4); b.pc += 4;
    rom_emit_branch(&b, "i_wd_nocache", 0x1A000000u);
    *b.c++ = A_MOV_IMM(4, 0x9F); b.pc += 4;
    *b.c++ = A_MOV_LSL(4, 4, 8); b.pc += 4;
    *b.c++ = A_ADD_IMM(4, 4, 0xF8); b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 1); b.pc += 4;
    *b.c++ = A_STR(0, 4, 0); b.pc += 4;      /* valid */
    *b.c++ = A_SUB_IMM(0, 5, 5); b.pc += 4;  /* first sector */
    *b.c++ = A_STR(0, 4, 4); b.pc += 4;
    uint32_t wd_nocache = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "wd_nocache", wd_nocache);
    *b.c++ = A_MOV_IMM(0, 1); b.pc += 4;
    rom_emit_branch(&b, "i_wd_ok", 0xEA000000u);
    uint32_t wd_fail = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "wd_fail", wd_fail);
    /* A failed write leaves the buffer and disc divergent: drop the entry. */
    *b.c++ = A_MOV_IMM(4, 0x9F); b.pc += 4;
    *b.c++ = A_MOV_LSL(4, 4, 8); b.pc += 4;
    *b.c++ = A_ADD_IMM(4, 4, 0xF8); b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 0); b.pc += 4;
    *b.c++ = A_STR(0, 4, 0); b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 0); b.pc += 4;
    uint32_t wd_done = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "wd_done", wd_done);
    *b.c++ = A_LDMIA(13, 0x48A0u); b.pc += 4;
    *b.c++ = A_MOV_REG(15, 14); b.pc += 4;
    rom_patch_name(&b, "i_wd_fail", "wd_fail");
    rom_patch_name(&b, "i_wd_loop", "wd_loop");
    rom_patch_name(&b, "i_wd_nocache", "wd_nocache");
    rom_patch_name(&b, "i_wd_ok", "wd_done");

    rom_patch_name(&b, "i_cmp_wdir", "adfs_write_dir_pc");

    uint32_t adfs_dir_add_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4;
    *b.c++ = A_STMDB(13, 0x4FF0u); b.pc += 4;
    *b.c++ = A_SUB_IMM(13, 13, 28); b.pc += 4;
    *b.c++ = A_STR(4, 13, 0); b.pc += 4;
    *b.c++ = A_STR(2, 13, 4); b.pc += 4;
    *b.c++ = A_STR(3, 13, 8); b.pc += 4;
    *b.c++ = A_STR(5, 13, 12); b.pc += 4;
    *b.c++ = A_STR(6, 13, 16); b.pc += 4;
    *b.c++ = A_STR(7, 13, 24); b.pc += 4;
    *b.c++ = A_MOV_IMM(5, 2); b.pc += 4;
    *b.c++ = A_MOV_IMM(7, 0x38); b.pc += 4;
    *b.c++ = A_MOV_LSL(7, 7, 8); b.pc += 4;
    *b.c++ = A_BL(b.pc, adfs_read_dir_pc); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0); b.pc += 4;
    rom_emit_branch(&b, "i_da_rd", 0x0A000000u);
    *b.c++ = A_MOV_IMM(1, 0x38); b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 8); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, 5); b.pc += 4;
    *b.c++ = A_MOV_IMM(2, 47); b.pc += 4;
    uint32_t da_scan = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "da_scan", da_scan);
    *b.c++ = A_LDRB(0, 1, 0); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0); b.pc += 4;
    rom_emit_branch(&b, "i_da_found", 0x0A000000u);
    *b.c++ = A_ADD_IMM(1, 1, 26); b.pc += 4;
    *b.c++ = A_SUBS_IMM(2, 2, 1); b.pc += 4;
    rom_emit_branch(&b, "i_da_scan_loop", 0x1A000000u);
    rom_emit_branch(&b, "i_da_full", 0xEA000000u);
    uint32_t da_found = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "da_found", da_found);
    *b.c++ = A_STR(1, 13, 20); b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 0); b.pc += 4;
    *b.c++ = A_MOV_IMM(2, 26); b.pc += 4;
    *b.c++ = A_MOV_REG(3, 1); b.pc += 4;
    uint32_t da_zero = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "da_zero", da_zero);
    *b.c++ = A_STRB(0, 3, 0); b.pc += 4;
    *b.c++ = A_ADD_IMM(3, 3, 1); b.pc += 4;
    *b.c++ = A_SUBS_IMM(2, 2, 1); b.pc += 4;
    rom_emit_branch(&b, "i_da_zero_loop", 0x1A000000u);
    *b.c++ = A_LDR(4, 13, 0); b.pc += 4;
    *b.c++ = A_LDR(0, 4, 0); b.pc += 4;
    *b.c++ = A_LDR(5, 13, 20); b.pc += 4;
    *b.c++ = A_MOV_IMM(3, 0); b.pc += 4;
    uint32_t da_copy = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "da_copy", da_copy);
    *b.c++ = A_LDRB(0, 4, 0); b.pc += 4;
    *b.c++ = A_ADD_IMM(4, 4, 1); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0); b.pc += 4;
    rom_emit_branch(&b, "i_da_copy_done", 0x0A000000u);
    *b.c++ = A_CMP_IMM(3, 10); b.pc += 4;
    rom_emit_branch(&b, "i_da_copy_done2", 0xAA000000u);
    *b.c++ = A_STRB(0, 5, 0); b.pc += 4;
    *b.c++ = A_ADD_IMM(5, 5, 1); b.pc += 4;
    *b.c++ = A_ADD_IMM(3, 3, 1); b.pc += 4;
    rom_emit_branch(&b, "i_da_copy_loop", 0xEA000000u);
    uint32_t da_copy_done = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "da_copy_done", da_copy_done);
    *b.c++ = A_CMP_IMM(3, 10); b.pc += 4;
    rom_emit_branch(&b, "i_da_noterm", 0xAA000000u);
    *b.c++ = A_MOV_IMM(0, 0x0D); b.pc += 4;
    *b.c++ = A_STRB(0, 5, 0); b.pc += 4;
    uint32_t da_noterm = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "da_noterm", da_noterm);
    *b.c++ = A_LDR(5, 13, 20); b.pc += 4;
    *b.c++ = A_LDRB(0, 5, 0); b.pc += 4;
    *b.c++ = A_ORR_IMM(0, 0, 0x80); b.pc += 4;
    *b.c++ = A_STRB(0, 5, 0); b.pc += 4;
    *b.c++ = A_LDRB(0, 5, 1); b.pc += 4;
    *b.c++ = A_ORR_IMM(0, 0, 0x80); b.pc += 4;
    *b.c++ = A_STRB(0, 5, 1); b.pc += 4;
    *b.c++ = A_LDR(7, 13, 24); b.pc += 4;
    *b.c++ = A_CMP_IMM(7, 0); b.pc += 4;
    rom_emit_branch(&b, "i_da_nodflag", 0x0A000000u);
    *b.c++ = A_LDRB(0, 5, 3); b.pc += 4;
    *b.c++ = A_ORR_IMM(0, 0, 0x80); b.pc += 4;
    *b.c++ = A_STRB(0, 5, 3); b.pc += 4;
    uint32_t da_nodflag_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "da_nodflag_pc", da_nodflag_pc);
    rom_patch_name(&b, "i_da_nodflag", "da_nodflag_pc");
    *b.c++ = A_LDR(0, 13, 4); b.pc += 4;
    *b.c++ = A_STRB(0, 5, 10); b.pc += 4;
    *b.c++ = A_LSR_IMM(1, 0, 8); b.pc += 4;
    *b.c++ = A_STRB(1, 5, 11); b.pc += 4;
    *b.c++ = A_LSR_IMM(1, 1, 8); b.pc += 4;
    *b.c++ = A_STRB(1, 5, 12); b.pc += 4;
    *b.c++ = A_LSR_IMM(1, 1, 8); b.pc += 4;
    *b.c++ = A_STRB(1, 5, 13); b.pc += 4;
    *b.c++ = A_LDR(0, 13, 8); b.pc += 4;
    *b.c++ = A_STRB(0, 5, 14); b.pc += 4;
    *b.c++ = A_LSR_IMM(1, 0, 8); b.pc += 4;
    *b.c++ = A_STRB(1, 5, 15); b.pc += 4;
    *b.c++ = A_LSR_IMM(1, 1, 8); b.pc += 4;
    *b.c++ = A_STRB(1, 5, 16); b.pc += 4;
    *b.c++ = A_LSR_IMM(1, 1, 8); b.pc += 4;
    *b.c++ = A_STRB(1, 5, 17); b.pc += 4;
    *b.c++ = A_LDR(0, 13, 12); b.pc += 4;
    *b.c++ = A_STRB(0, 5, 18); b.pc += 4;
    *b.c++ = A_LSR_IMM(1, 0, 8); b.pc += 4;
    *b.c++ = A_STRB(1, 5, 19); b.pc += 4;
    *b.c++ = A_LSR_IMM(1, 1, 8); b.pc += 4;
    *b.c++ = A_STRB(1, 5, 20); b.pc += 4;
    *b.c++ = A_LSR_IMM(1, 1, 8); b.pc += 4;
    *b.c++ = A_STRB(1, 5, 21); b.pc += 4;
    *b.c++ = A_LDR(0, 13, 16); b.pc += 4;
    *b.c++ = A_STRB(0, 5, 22); b.pc += 4;
    *b.c++ = A_LSR_IMM(1, 0, 8); b.pc += 4;
    *b.c++ = A_STRB(1, 5, 23); b.pc += 4;
    *b.c++ = A_LSR_IMM(1, 1, 8); b.pc += 4;
    *b.c++ = A_STRB(1, 5, 24); b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 0); b.pc += 4;
    *b.c++ = A_STRB(0, 5, 25); b.pc += 4;
    *b.c++ = A_LDR(0, 5, 0); b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0x38); b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 8); b.pc += 4;
    *b.c++ = A_STRB(0, 1, 1279); b.pc += 4;
    *b.c++ = A_MOV_IMM(5, 2); b.pc += 4;
    *b.c++ = A_MOV_IMM(7, 0x38); b.pc += 4;
    *b.c++ = A_MOV_LSL(7, 7, 8); b.pc += 4;
    *b.c++ = A_BL(b.pc, adfs_write_dir_pc); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0); b.pc += 4;
    rom_emit_branch(&b, "i_da_wr", 0x0A000000u);
    *b.c++ = A_MOV_IMM(0, 1); b.pc += 4;
    rom_emit_branch(&b, "i_da_ok", 0xEA000000u);
    uint32_t da_fail = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "da_fail", da_fail);
    *b.c++ = A_MOV_IMM(0, 0); b.pc += 4;
    uint32_t da_done = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "da_done", da_done);
    *b.c++ = A_ADD_IMM(13, 13, 28); b.pc += 4;
    *b.c++ = A_LDMIA(13, 0x4FF0u); b.pc += 4;
    *b.c++ = A_MOV_REG(15, 14); b.pc += 4;
    rom_patch_name(&b, "i_da_rd", "da_fail");
    rom_patch_name(&b, "i_da_found", "da_found");
    rom_patch_name(&b, "i_da_scan_loop", "da_scan");
    rom_patch_name(&b, "i_da_full", "da_fail");
    rom_patch_name(&b, "i_da_zero_loop", "da_zero");
    rom_patch_name(&b, "i_da_copy_done", "da_copy_done");
    rom_patch_name(&b, "i_da_copy_done2", "da_copy_done");
    rom_patch_name(&b, "i_da_copy_loop", "da_copy");
    rom_patch_name(&b, "i_da_noterm", "da_noterm");
    rom_patch_name(&b, "i_da_wr", "da_fail");
    rom_patch_name(&b, "i_da_ok", "da_done");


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
    adfs_resolve_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4;
    *b.c++ = A_STMDB(13, 0x4810u);     b.pc += 4;   /* save r4, r11, lr */
    *b.c++ = A_MOV_REG(4, 1);          b.pc += 4;   /* r4 = path */
    *b.c++ = A_MOV_IMM(5, 2);          b.pc += 4;   /* r5 = root directory */

    uint32_t af_component = b.pc;
    *b.c++ = A_LDRB(0, 4, 0);          b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0);          b.pc += 4;
    rom_emit_branch(&b, "i_af_empty", 0x0A000000u);
    *b.c++ = A_CMP_IMM(0, 0x24);       b.pc += 4;   /* '$' */
    rom_emit_branch(&b, "i_af_dollar", 0x0A000000u);
    *b.c++ = A_CMP_IMM(0, 0x5E);       b.pc += 4;   /* '^' */
    rom_emit_branch(&b, "i_af_caret", 0x0A000000u);
    *b.c++ = A_CMP_IMM(0, 0x40);       b.pc += 4;   /* '@' (CSD, root) */
    rom_emit_branch(&b, "i_af_at", 0x0A000000u);
    *b.c++ = A_CMP_IMM(0, 0x25);       b.pc += 4;   /* '%' (library, root) */
    rom_emit_branch(&b, "i_af_pct", 0x0A000000u);

    uint32_t af_scan = b.pc; rom_sym_set(&b, "af_scan", af_scan);
    *b.c++ = A_MOV_IMM(7, 0x38);       b.pc += 4;
    *b.c++ = A_MOV_LSL(7, 7, 8);       b.pc += 4;   /* r7 = 0x3800 */
    *b.c++ = A_BL(b.pc, adfs_read_dir_pc); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0);          b.pc += 4;
    rom_emit_branch(&b, "i_af_rd_fail", 0x0A000000u);
    *b.c++ = A_MOV_IMM(2, 0x38);       b.pc += 4;
    *b.c++ = A_MOV_LSL(2, 2, 8);       b.pc += 4;   /* r2 = 0x3800 */
    *b.c++ = A_LDRB(0, 2, 1275);       b.pc += 4;   /* "Hugo" */
    *b.c++ = A_CMP_IMM(0, 0x48);       b.pc += 4;
    rom_emit_branch(&b, "i_af_dh", 0x1A000000u);
    *b.c++ = A_LDRB(0, 2, 1276);       b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0x75);       b.pc += 4;
    rom_emit_branch(&b, "i_af_du", 0x1A000000u);
    *b.c++ = A_LDRB(0, 2, 1277);       b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0x67);       b.pc += 4;
    rom_emit_branch(&b, "i_af_dg", 0x1A000000u);
    *b.c++ = A_LDRB(0, 2, 1278);       b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0x6F);       b.pc += 4;
    rom_emit_branch(&b, "i_af_do", 0x1A000000u);

    *b.c++ = A_ADD_IMM(8, 2, 5);       b.pc += 4;   /* first entry */
    *b.c++ = A_MOV_IMM(9, 47);         b.pc += 4;   /* entry limit */
    uint32_t af_entry = b.pc;
    *b.c++ = A_LDRB(0, 8, 0);          b.pc += 4;
    *b.c++ = A_AND_IMM(0, 0, 0x7F);    b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0);          b.pc += 4;
    rom_emit_branch(&b, "i_af_end", 0x0A000000u);
    *b.c++ = A_MOV_REG(10, 4);         b.pc += 4;   /* component scan pointer */
    *b.c++ = A_MOV_REG(11, 8);         b.pc += 4;   /* entry name pointer */
    uint32_t af_cmp = b.pc; rom_sym_set(&b, "af_cmp", af_cmp);
    *b.c++ = A_LDRB_POST(0, 10, 1);    b.pc += 4;
    *b.c++ = A_LDRB_POST(1, 11, 1);    b.pc += 4;
    *b.c++ = A_AND_IMM(1, 1, 0x7F);    b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0x2A);       b.pc += 4;   /* '*' */
    rom_emit_branch(&b, "i_af_star", 0x0A000000u);
    *b.c++ = A_CMP_IMM(1, 0x0D);       b.pc += 4;
    rom_emit_branch(&b, "i_af_ee1", 0x0A000000u);
    *b.c++ = A_CMP_IMM(1, 0);          b.pc += 4;
    rom_emit_branch(&b, "i_af_ee2", 0x0A000000u);
    *b.c++ = A_CMP_IMM(0, 0x23);       b.pc += 4;   /* '#' */
    rom_emit_branch(&b, "i_af_hash", 0x0A000000u);
    *b.c++ = A_CMP_IMM(0, 0);          b.pc += 4;
    rom_emit_branch(&b, "i_af_ce1", 0x0A000000u);
    *b.c++ = A_CMP_IMM(0, 0x2E);       b.pc += 4;   /* '.' */
    rom_emit_branch(&b, "i_af_ce2", 0x0A000000u);
    *b.c++ = A_ORR_IMM(0, 0, 0x20);    b.pc += 4;
    *b.c++ = A_ORR_IMM(1, 1, 0x20);    b.pc += 4;
    *b.c++ = A_CMP_R(0, 1);            b.pc += 4;
    rom_emit_branch(&b, "i_af_ne", 0x1A000000u);
    *b.c++ = A_B(b.pc, af_cmp);          b.pc += 4;
    uint32_t af_ee_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "af_ee_pc", af_ee_pc);
    *b.c++ = A_CMP_IMM(0, 0);          b.pc += 4;
    rom_emit_branch(&b, "i_af_ok1", 0x0A000000u);
    *b.c++ = A_CMP_IMM(0, 0x2E);       b.pc += 4;
    rom_emit_branch(&b, "i_af_ok2", 0x0A000000u);
    rom_emit_branch(&b, "i_af_next0", 0xEA000000u);
    uint32_t af_next = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "af_next", af_next);
    *b.c++ = A_ADD_IMM(8, 8, 26);      b.pc += 4;
    *b.c++ = A_SUBS_IMM(9, 9, 1);      b.pc += 4;
    *b.c++ = A_BNE(b.pc, af_entry);      b.pc += 4;
    rom_emit_branch(&b, "i_af_none", 0xEA000000u);

    /* '*' matches the rest of the entry name within this component. */
    uint32_t af_star_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "af_star_pc", af_star_pc);
    *b.c++ = A_CMP_IMM(1, 0x0D);       b.pc += 4;
    rom_emit_branch(&b, "i_af_star_p1", 0x0A000000u);
    *b.c++ = A_CMP_IMM(1, 0);          b.pc += 4;
    rom_emit_branch(&b, "i_af_star_p2", 0x0A000000u);
    uint32_t af_star_entry = b.pc;
    *b.c++ = A_LDRB_POST(1, 11, 1);    b.pc += 4;
    *b.c++ = A_AND_IMM(1, 1, 0x7F);    b.pc += 4;
    *b.c++ = A_CMP_IMM(1, 0x0D);       b.pc += 4;
    rom_emit_branch(&b, "i_af_star_e1", 0x0A000000u);
    *b.c++ = A_CMP_IMM(1, 0);          b.pc += 4;
    rom_emit_branch(&b, "i_af_star_e2", 0x0A000000u);
    *b.c++ = A_B(b.pc, af_star_entry);   b.pc += 4;
    uint32_t af_star_path_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "af_star_path_pc", af_star_path_pc);
    uint32_t af_star_ploop = b.pc;
    *b.c++ = A_LDRB_POST(0, 10, 1);    b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0);          b.pc += 4;
    rom_emit_branch(&b, "i_af_star_d1", 0x0A000000u);
    *b.c++ = A_CMP_IMM(0, 0x2E);       b.pc += 4;
    rom_emit_branch(&b, "i_af_star_d2", 0x0A000000u);
    *b.c++ = A_B(b.pc, af_star_ploop);   b.pc += 4;
    uint32_t af_star_done_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "af_star_done_pc", af_star_done_pc);
    *b.c++ = A_B(b.pc, af_ee_pc);        b.pc += 4;
    rom_patch_name(&b, "i_af_star_p1", "af_star_path_pc");
    rom_patch_name(&b, "i_af_star_p2", "af_star_path_pc");
    rom_patch_name(&b, "i_af_star_e1", "af_star_path_pc");
    rom_patch_name(&b, "i_af_star_e2", "af_star_path_pc");
    rom_patch_name(&b, "i_af_star_d1", "af_star_done_pc");
    rom_patch_name(&b, "i_af_star_d2", "af_star_done_pc");

    uint32_t af_match_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "af_match_pc", af_match_pc);
    *b.c++ = A_CMP_IMM(0, 0);          b.pc += 4;   /* NUL ends the path */
    rom_emit_branch(&b, "i_af_last", 0x0A000000u);
    *b.c++ = A_LDRB(6, 8, 22);         b.pc += 4;   /* object sector */
    *b.c++ = A_LDRB(0, 8, 23);         b.pc += 4;
    *b.c++ = A_MOV_LSL(0, 0, 8);       b.pc += 4;
    *b.c++ = A_ORR_REG(6, 6, 0);       b.pc += 4;
    *b.c++ = A_LDRB(0, 8, 24);         b.pc += 4;
    *b.c++ = A_MOV_LSL(0, 0, 16);      b.pc += 4;
    *b.c++ = A_ORR_REG(6, 6, 0);       b.pc += 4;
    *b.c++ = A_MOV_REG(5, 6);          b.pc += 4;
    *b.c++ = A_MOV_REG(4, 10);         b.pc += 4;   /* past the '.' */
    *b.c++ = A_B(b.pc, af_component);    b.pc += 4;

    uint32_t af_open_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "af_open_pc", af_open_pc);
    *b.c++ = A_LDRB(6, 8, 18);         b.pc += 4;   /* object length */
    *b.c++ = A_LDRB(0, 8, 19);         b.pc += 4;
    *b.c++ = A_MOV_LSL(0, 0, 8);       b.pc += 4;
    *b.c++ = A_ORR_REG(6, 6, 0);       b.pc += 4;
    *b.c++ = A_LDRB(0, 8, 20);         b.pc += 4;
    *b.c++ = A_MOV_LSL(0, 0, 16);      b.pc += 4;
    *b.c++ = A_ORR_REG(6, 6, 0);       b.pc += 4;
    *b.c++ = A_LDRB(0, 8, 21);         b.pc += 4;
    *b.c++ = A_MOV_LSL(0, 0, 24);      b.pc += 4;
    *b.c++ = A_ORR_REG(6, 6, 0);       b.pc += 4;
    *b.c++ = A_LDRB(5, 8, 22);         b.pc += 4;   /* object sector */
    *b.c++ = A_LDRB(0, 8, 23);         b.pc += 4;
    *b.c++ = A_MOV_LSL(0, 0, 8);       b.pc += 4;
    *b.c++ = A_ORR_REG(5, 5, 0);       b.pc += 4;
    *b.c++ = A_LDRB(0, 8, 24);         b.pc += 4;
    *b.c++ = A_MOV_LSL(0, 0, 16);      b.pc += 4;
    *b.c++ = A_ORR_REG(5, 5, 0);       b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 1);          b.pc += 4;   /* success */
    *b.c++ = A_LDMIA(13, 0x4810u);     b.pc += 4;
    *b.c++ = A_MOV_REG(15, 14);        b.pc += 4;
    uint32_t af_resolve_fail_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "af_resolve_fail_pc", af_resolve_fail_pc);
    *b.c++ = A_MOV_IMM(0, 0);          b.pc += 4;
    *b.c++ = A_LDMIA(13, 0x4810u);     b.pc += 4;
    *b.c++ = A_MOV_REG(15, 14);        b.pc += 4;
    uint32_t af_root_ok_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "af_root_ok_pc", af_root_ok_pc);
    *b.c++ = A_MOV_IMM(0, 1);          b.pc += 4;
    *b.c++ = A_LDMIA(13, 0x4810u);     b.pc += 4;
    *b.c++ = A_MOV_REG(15, 14);        b.pc += 4;

    /* ADFS Find: resolve the path, then open the resolved object. */
    uint32_t adfs_find_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4;
    *b.c++ = A_CMP_IMM(0, 0);          b.pc += 4;
    *b.c++ = A_BEQ(b.pc, find_pc);       b.pc += 4;   /* close */
    *b.c++ = A_BL(b.pc, adfs_resolve_pc); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0);          b.pc += 4;
    rom_emit_branch(&b, "i_af_res_fail", 0x0A000000u);
    *b.c++ = A_MOV_IMM(2, 0x580);      b.pc += 4;
    *b.c++ = A_STR(6, 2, 0);           b.pc += 4;
    *b.c++ = A_MOV_IMM(7, 0x37);       b.pc += 4;
    *b.c++ = A_MOV_LSL(7, 7, 8);       b.pc += 4;
    *b.c++ = A_BL(b.pc, adfs_read_pc);   b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0);          b.pc += 4;
    rom_emit_branch(&b, "i_af_read_fail", 0x0A000000u);
    rom_emit_branch(&b, "i_af_to_alloc", 0xEA000000u);

    /* '@' (CSD): directory sector from CSD scratch (0x1F90), default
     * root sector 2.  CSD name handling is minimal. */
    uint32_t af_csd_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "af_csd_pc", af_csd_pc);
    *b.c++ = A_MOV_IMM(5, 0x1F); b.pc += 4;
    *b.c++ = A_MOV_LSL(5, 5, 8); b.pc += 4;
    *b.c++ = A_ADD_IMM(5, 5, 0x90); b.pc += 4;   /* 0x1F90 CSDSEC */
    *b.c++ = A_LDR(5, 5, 0); b.pc += 4;
    *b.c++ = A_CMP_IMM(5, 0); b.pc += 4;
    rom_emit_branch(&b, "i_af_csdroot", 0x0A000000u);
    rom_emit_branch(&b, "i_af_csdgo", 0xEA000000u);
    uint32_t af_csd_root = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "af_csd_root", af_csd_root);
    *b.c++ = A_MOV_IMM(5, 2); b.pc += 4;
    uint32_t af_csd_go = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "af_csd_go", af_csd_go);
    *b.c++ = A_ADD_IMM(4, 4, 1); b.pc += 4;      /* skip '@' */
    *b.c++ = A_LDRB(0, 4, 0); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0); b.pc += 4;
    rom_emit_branch(&b, "i_af_csdend", 0x0A000000u);
    *b.c++ = A_CMP_IMM(0, 0x2E); b.pc += 4;
    rom_emit_branch(&b, "i_af_csddot", 0x0A000000u);
    *b.c++ = A_B(b.pc, af_csd_go); b.pc += 4;
    uint32_t af_csd_next = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "af_csd_next", af_csd_next);
    *b.c++ = A_ADD_IMM(4, 4, 1); b.pc += 4;
    *b.c++ = A_B(b.pc, af_component); b.pc += 4;
    uint32_t af_dollar_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "af_dollar_pc", af_dollar_pc);
    *b.c++ = A_LDRB(1, 4, 1);          b.pc += 4;
    *b.c++ = A_CMP_IMM(1, 0);          b.pc += 4;
    rom_emit_branch(&b, "i_af_d1", 0x0A000000u);
    *b.c++ = A_CMP_IMM(1, 0x2E);       b.pc += 4;
    rom_emit_branch(&b, "i_af_d2", 0x0A000000u);
    rom_emit_branch(&b, "i_af_dnot", 0xEA000000u);
    uint32_t af_dollar_ok_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "af_dollar_ok_pc", af_dollar_ok_pc);
    *b.c++ = A_MOV_IMM(5, 2);          b.pc += 4;
    *b.c++ = A_ADD_IMM(4, 4, 1);       b.pc += 4;
    *b.c++ = A_LDRB(0, 4, 0);          b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0);          b.pc += 4;
    rom_emit_branch(&b, "i_af_dend", 0x0A000000u);
    *b.c++ = A_ADD_IMM(4, 4, 1);       b.pc += 4;
    *b.c++ = A_B(b.pc, af_component);    b.pc += 4;

    /* '%' (library): directory sector from LIBSEC scratch (0x1FB0),
     * default root sector 2. */
    uint32_t af_lib_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "af_lib_pc", af_lib_pc);
    *b.c++ = A_MOV_IMM(5, 0x1F); b.pc += 4;
    *b.c++ = A_MOV_LSL(5, 5, 8); b.pc += 4;
    *b.c++ = A_ADD_IMM(5, 5, 0xB0); b.pc += 4;   /* 0x1FB0 LIBSEC */
    *b.c++ = A_LDR(5, 5, 0); b.pc += 4;          /* library sector */
    *b.c++ = A_CMP_IMM(5, 0); b.pc += 4;
    rom_emit_branch(&b, "i_af_libroot", 0x0A000000u);
    rom_emit_branch(&b, "i_af_libgo", 0xEA000000u);
    uint32_t af_lib_root = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "af_lib_root", af_lib_root);
    *b.c++ = A_MOV_IMM(5, 2); b.pc += 4;
    uint32_t af_lib_go = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "af_lib_go", af_lib_go);
    *b.c++ = A_ADD_IMM(4, 4, 1); b.pc += 4;      /* skip '%' */
    *b.c++ = A_LDRB(0, 4, 0); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0); b.pc += 4;
    rom_emit_branch(&b, "i_af_libend", 0x0A000000u);
    *b.c++ = A_CMP_IMM(0, 0x2E); b.pc += 4;
    rom_emit_branch(&b, "i_af_libdot", 0x0A000000u);
    *b.c++ = A_B(b.pc, af_lib_go); b.pc += 4;
    uint32_t af_lib_next = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "af_lib_next", af_lib_next);
    *b.c++ = A_ADD_IMM(4, 4, 1); b.pc += 4;
    *b.c++ = A_B(b.pc, af_component); b.pc += 4;
    uint32_t af_caret_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "af_caret_pc", af_caret_pc);
    *b.c++ = A_LDRB(1, 4, 1);          b.pc += 4;
    *b.c++ = A_CMP_IMM(1, 0);          b.pc += 4;
    rom_emit_branch(&b, "i_af_c1", 0x0A000000u);
    *b.c++ = A_CMP_IMM(1, 0x2E);       b.pc += 4;
    rom_emit_branch(&b, "i_af_c2", 0x0A000000u);
    rom_emit_branch(&b, "i_af_cnot", 0xEA000000u);
    uint32_t af_caret_ok_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "af_caret_ok_pc", af_caret_ok_pc);
    *b.c++ = A_MOV_IMM(7, 0x38);       b.pc += 4;
    *b.c++ = A_MOV_LSL(7, 7, 8);       b.pc += 4;
    *b.c++ = A_BL(b.pc, adfs_read_dir_pc); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0);          b.pc += 4;
    rom_emit_branch(&b, "i_af_crd", 0x0A000000u);
    *b.c++ = A_MOV_IMM(2, 0x38);       b.pc += 4;
    *b.c++ = A_MOV_LSL(2, 2, 8);       b.pc += 4;
    *b.c++ = A_LDRB(6, 2, 1238);       b.pc += 4;   /* parent sector */
    *b.c++ = A_LDRB(0, 2, 1239);       b.pc += 4;
    *b.c++ = A_MOV_LSL(0, 0, 8);       b.pc += 4;
    *b.c++ = A_ORR_REG(6, 6, 0);       b.pc += 4;
    *b.c++ = A_LDRB(0, 2, 1240);       b.pc += 4;
    *b.c++ = A_MOV_LSL(0, 0, 16);      b.pc += 4;
    *b.c++ = A_ORR_REG(6, 6, 0);       b.pc += 4;
    *b.c++ = A_MOV_REG(5, 6);          b.pc += 4;
    *b.c++ = A_ADD_IMM(4, 4, 1);       b.pc += 4;
    *b.c++ = A_LDRB(0, 4, 0);          b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0);          b.pc += 4;
    rom_emit_branch(&b, "i_af_cend", 0x0A000000u);
    *b.c++ = A_ADD_IMM(4, 4, 1);       b.pc += 4;
    *b.c++ = A_B(b.pc, af_component);    b.pc += 4;

    uint32_t af_alloc_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "af_alloc_pc", af_alloc_pc);
    *b.c++ = A_MOV_IMM(7, 0x14);       b.pc += 4;
    *b.c++ = A_MOV_LSL(7, 7, 8);       b.pc += 4;
    *b.c++ = A_MOV_IMM(8, 0);          b.pc += 4;
    uint32_t af_slot = b.pc;
    *b.c++ = A_LDR(9, 7, 0);           b.pc += 4;
    *b.c++ = A_CMP_IMM(9, 0);          b.pc += 4;
    rom_emit_branch(&b, "i_af_slot_free", 0x0A000000u);
    *b.c++ = A_ADD_IMM(7, 7, 16);      b.pc += 4;
    *b.c++ = A_ADD_IMM(8, 8, 1);       b.pc += 4;
    *b.c++ = A_CMP_IMM(8, 4);          b.pc += 4;
    *b.c++ = A_BLT(b.pc, af_slot);       b.pc += 4;
    rom_emit_branch(&b, "i_af_noslot", 0xEA000000u);
    uint32_t af_slot_free_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "af_slot_free_pc", af_slot_free_pc);
    *b.c++ = A_MOV_IMM(9, 1);          b.pc += 4;
    *b.c++ = A_STR(9, 7, 0);           b.pc += 4;
    *b.c++ = A_MOV_IMM(9, 0x37);       b.pc += 4;
    *b.c++ = A_MOV_LSL(9, 9, 8);       b.pc += 4;
    *b.c++ = A_STR(9, 7, 4);           b.pc += 4;
    *b.c++ = A_MOV_IMM(2, 0x580);      b.pc += 4;
    *b.c++ = A_LDR(6, 2, 0);           b.pc += 4;
    *b.c++ = A_STR(6, 7, 8);           b.pc += 4;   /* full object extent */
    *b.c++ = A_MOV_IMM(9, 0);          b.pc += 4;
    *b.c++ = A_STR(9, 7, 12);          b.pc += 4;
    *b.c++ = A_MOV_IMM(9, 0x314);      b.pc += 4;
    *b.c++ = A_LDR(0, 9, 0);           b.pc += 4;
    *b.c++ = A_ADD_IMM(0, 0, 1);       b.pc += 4;
    *b.c++ = A_STR(0, 9, 0);           b.pc += 4;
    *b.c++ = A_MOV_LSL(2, 8, 3);       b.pc += 4;
    *b.c++ = A_ADD_IMM(2, 2, 0x1440u); b.pc += 4;
    *b.c++ = A_STR(5, 2, 0);           b.pc += 4;
    *b.c++ = A_MOV_IMM(3, 0x580);      b.pc += 4;
    *b.c++ = A_LDR(3, 3, 0);           b.pc += 4;
    *b.c++ = A_STR(3, 2, 4);           b.pc += 4;
    *b.c++ = A_ADD_IMM(0, 8, 1);       b.pc += 4;
    *b.c++ = A_MOV_IMM(2, 0x570);      b.pc += 4;
    *b.c++ = A_STR(0, 2, 0);           b.pc += 4;
    rom_emit_branch(&b, "i_af_ok_done", 0xEA000000u);
    uint32_t af_nomatch_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "af_nomatch_pc", af_nomatch_pc);
    *b.c++ = A_MOV_IMM(0, 1);          b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0x38);       b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 20);      b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, R2_ERR_FILE_OFF & 0xFF0000u); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, R2_ERR_FILE_OFF & 0xFF00u);   b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, R2_ERR_FILE_OFF & 0xFFu);     b.pc += 4;
    *b.c++ = A_BL(b.pc, raise_err_pc);   b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 0);          b.pc += 4;
    rom_emit_branch(&b, "i_af_fail_done", 0xEA000000u);

    rom_patch_name(&b, "i_af_empty", "af_resolve_fail_pc");
    rom_patch_name(&b, "i_af_dollar", "af_dollar_pc");
    rom_patch_name(&b, "i_af_caret", "af_caret_pc");
    rom_patch_name(&b, "i_af_at", "af_csd_pc");
    rom_patch_name(&b, "i_af_pct", "af_lib_pc");
    rom_patch_name(&b, "i_af_rd_fail", "af_resolve_fail_pc");
    rom_patch_name(&b, "i_af_dh", "af_resolve_fail_pc");
    rom_patch_name(&b, "i_af_du", "af_resolve_fail_pc");
    rom_patch_name(&b, "i_af_dg", "af_resolve_fail_pc");
    rom_patch_name(&b, "i_af_do", "af_resolve_fail_pc");
    rom_patch_name(&b, "i_af_end", "af_resolve_fail_pc");
    rom_patch_name(&b, "i_af_ee1", "af_ee_pc");
    rom_patch_name(&b, "i_af_ee2", "af_ee_pc");
    rom_patch_name(&b, "i_af_ce1", "af_next");
    rom_patch_name(&b, "i_af_ce2", "af_next");
    rom_patch_name(&b, "i_af_ne", "af_next");
    rom_patch_name(&b, "i_af_star", "af_star_pc");
    rom_patch_name(&b, "i_af_hash", "af_cmp");
    rom_patch_name(&b, "i_af_ok1", "af_match_pc");
    rom_patch_name(&b, "i_af_ok2", "af_match_pc");
    rom_patch_name(&b, "i_af_next0", "af_next");
    rom_patch_name(&b, "i_af_none", "af_resolve_fail_pc");
    rom_patch_name(&b, "i_af_last", "af_open_pc");
    rom_patch_name(&b, "i_af_res_fail", "af_nomatch_pc");
    rom_patch_name(&b, "i_af_read_fail", "af_nomatch_pc");
    rom_patch_name(&b, "i_af_to_alloc", "af_alloc_pc");
    rom_patch_name(&b, "i_af_d1", "af_dollar_ok_pc");
    rom_patch_name(&b, "i_af_d2", "af_dollar_ok_pc");
    rom_patch_name(&b, "i_af_dnot", "af_scan");
    rom_patch_name(&b, "i_af_dend", "af_root_ok_pc");
    rom_patch_name(&b, "i_af_csdroot", "af_csd_root");
    rom_patch_name(&b, "i_af_csdgo", "af_csd_go");
    rom_patch_name(&b, "i_af_csdend", "af_csd_next");
    rom_patch_name(&b, "i_af_csddot", "af_csd_next");
    rom_patch_name(&b, "i_af_libroot", "af_lib_root");
    rom_patch_name(&b, "i_af_libgo", "af_lib_go");
    rom_patch_name(&b, "i_af_libend", "af_lib_next");
    rom_patch_name(&b, "i_af_libdot", "af_lib_next");
    rom_patch_name(&b, "i_af_c1", "af_caret_ok_pc");
    rom_patch_name(&b, "i_af_c2", "af_caret_ok_pc");
    rom_patch_name(&b, "i_af_cnot", "af_scan");
    rom_patch_name(&b, "i_af_crd", "af_resolve_fail_pc");
    rom_patch_name(&b, "i_af_cend", "af_resolve_fail_pc");
    rom_patch_name(&b, "i_af_slot_free", "af_slot_free_pc");
    rom_patch_name(&b, "i_af_noslot", "af_nomatch_pc");

    /* ADFS File (reason 0/5): resolve the path, report length and type. */
    uint32_t adfs_file_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4;
    *b.c++ = A_CMP_IMM(0, 1);          b.pc += 4;
    rom_emit_branch(&b, "i_afl_save", 0x0A000000u);
    *b.c++ = A_CMP_IMM(0, 6);          b.pc += 4;
    rom_emit_branch(&b, "i_afl_del", 0x0A000000u);
    *b.c++ = A_CMP_IMM(0, 8);          b.pc += 4;
    rom_emit_branch(&b, "i_afl_mkdir", 0x0A000000u);
    *b.c++ = A_CMP_IMM(0, 9);          b.pc += 4;
    rom_emit_branch(&b, "i_afl_wrlea", 0x0A000000u);
    *b.c++ = A_CMP_IMM(0, 10);         b.pc += 4;
    rom_emit_branch(&b, "i_afl_wrattr", 0x0A000000u);
    *b.c++ = A_CMP_IMM(0, 11);         b.pc += 4;
    rom_emit_branch(&b, "i_afl_wrdate", 0x0A000000u);
    *b.c++ = A_BL(b.pc, adfs_resolve_pc); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0);          b.pc += 4;
    rom_emit_branch(&b, "i_afl_res_fail", 0x0A000000u);
    *b.c++ = A_LDRB(3, 8, 10);         b.pc += 4;   /* load address */
    *b.c++ = A_LDRB(0, 8, 11);         b.pc += 4;
    *b.c++ = A_MOV_LSL(0, 0, 8);       b.pc += 4;
    *b.c++ = A_ORR_REG(3, 3, 0);       b.pc += 4;
    *b.c++ = A_LDRB(0, 8, 12);         b.pc += 4;
    *b.c++ = A_MOV_LSL(0, 0, 16);      b.pc += 4;
    *b.c++ = A_ORR_REG(3, 3, 0);       b.pc += 4;
    *b.c++ = A_LDRB(0, 8, 13);         b.pc += 4;
    *b.c++ = A_MOV_LSL(0, 0, 24);      b.pc += 4;
    *b.c++ = A_ORR_REG(3, 3, 0);       b.pc += 4;
    *b.c++ = A_MOV_IMM(2, 0x540);      b.pc += 4;
    *b.c++ = A_STR(3, 2, 0);           b.pc += 4;
    *b.c++ = A_LDRB(3, 8, 14);         b.pc += 4;   /* execution address */
    *b.c++ = A_LDRB(0, 8, 15);         b.pc += 4;
    *b.c++ = A_MOV_LSL(0, 0, 8);       b.pc += 4;
    *b.c++ = A_ORR_REG(3, 3, 0);       b.pc += 4;
    *b.c++ = A_LDRB(0, 8, 16);         b.pc += 4;
    *b.c++ = A_MOV_LSL(0, 0, 16);      b.pc += 4;
    *b.c++ = A_ORR_REG(3, 3, 0);       b.pc += 4;
    *b.c++ = A_LDRB(0, 8, 17);         b.pc += 4;
    *b.c++ = A_MOV_LSL(0, 0, 24);      b.pc += 4;
    *b.c++ = A_ORR_REG(3, 3, 0);       b.pc += 4;
    *b.c++ = A_MOV_IMM(2, 0x550);      b.pc += 4;
    *b.c++ = A_STR(3, 2, 0);           b.pc += 4;
    *b.c++ = A_LDRB(3, 8, 25);         b.pc += 4;   /* attributes */
    *b.c++ = A_MOV_IMM(2, 0x560);      b.pc += 4;
    *b.c++ = A_STR(3, 2, 0);           b.pc += 4;
    *b.c++ = A_MOV_IMM(2, 0x580);      b.pc += 4;
    *b.c++ = A_STR(6, 2, 0);           b.pc += 4;
    *b.c++ = A_MOV_IMM(7, 0x37);       b.pc += 4;
    *b.c++ = A_MOV_LSL(7, 7, 8);       b.pc += 4;
    *b.c++ = A_BL(b.pc, adfs_read_pc);   b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0);          b.pc += 4;
    rom_emit_branch(&b, "i_afl_rd_fail", 0x0A000000u);
    *b.c++ = A_MOV_IMM(2, 0x37);       b.pc += 4;
    *b.c++ = A_MOV_LSL(2, 2, 8);       b.pc += 4;
    *b.c++ = A_LDRB(0, 2, 1);          b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0x48);       b.pc += 4;
    rom_emit_branch(&b, "i_afl_h", 0x1A000000u);
    *b.c++ = A_LDRB(0, 2, 2);          b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0x75);       b.pc += 4;
    rom_emit_branch(&b, "i_afl_u", 0x1A000000u);
    *b.c++ = A_LDRB(0, 2, 3);          b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0x67);       b.pc += 4;
    rom_emit_branch(&b, "i_afl_g", 0x1A000000u);
    *b.c++ = A_LDRB(0, 2, 4);          b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0x6F);       b.pc += 4;
    rom_emit_branch(&b, "i_afl_o", 0x1A000000u);
    *b.c++ = A_MOV_IMM(3, 2);          b.pc += 4;   /* directory */
    rom_emit_branch(&b, "i_afl_type_done", 0xEA000000u);
    uint32_t afl_file_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "afl_file_pc", afl_file_pc);
    *b.c++ = A_MOV_IMM(3, 1);          b.pc += 4;   /* file */
    uint32_t afl_type_done_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "afl_type_done_pc", afl_type_done_pc);
    *b.c++ = A_MOV_IMM(2, 0x5C0);      b.pc += 4;
    *b.c++ = A_STR(3, 2, 0);           b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 1);          b.pc += 4;
    rom_emit_branch(&b, "i_afl_ok", 0xEA000000u);
    uint32_t afl_nomatch_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "afl_nomatch_pc", afl_nomatch_pc);
    *b.c++ = A_MOV_IMM(0, 1);          b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0x38);       b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 20);      b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, R2_ERR_FILE_OFF & 0xFF0000u); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, R2_ERR_FILE_OFF & 0xFF00u);   b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, R2_ERR_FILE_OFF & 0xFFu);     b.pc += 4;
    *b.c++ = A_BL(b.pc, raise_err_pc);   b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 0);          b.pc += 4;
    rom_emit_branch(&b, "i_afl_fail_done", 0xEA000000u);
    rom_patch_name(&b, "i_afl_res_fail", "afl_nomatch_pc");
    rom_patch_name(&b, "i_afl_rd_fail", "afl_file_pc");
    rom_patch_name(&b, "i_afl_h", "afl_file_pc");
    rom_patch_name(&b, "i_afl_u", "afl_file_pc");
    rom_patch_name(&b, "i_afl_g", "afl_file_pc");
    rom_patch_name(&b, "i_afl_o", "afl_file_pc");
    rom_patch_name(&b, "i_afl_type_done", "afl_type_done_pc");

    uint32_t adfs_save_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "adfs_save_pc", adfs_save_pc);
    *b.c++ = A_LDR(4, 13, 0); b.pc += 4;
    *b.c++ = A_LDR(5, 13, 4); b.pc += 4;
    *b.c++ = A_STMDB(13, 0x4FF0u); b.pc += 4;
    *b.c++ = A_SUB_IMM(13, 13, 32); b.pc += 4;
    *b.c++ = A_STR(1, 13, 0); b.pc += 4;      /* name */
    *b.c++ = A_STR(2, 13, 4); b.pc += 4;      /* load */
    *b.c++ = A_STR(3, 13, 8); b.pc += 4;      /* exec */
    *b.c++ = A_STR(4, 13, 20); b.pc += 4;     /* source */
    *b.c++ = A_MOV_REG(0, 5); b.pc += 4;
    *b.c++ = A_SUB_REG(0, 0, 4); b.pc += 4;
    *b.c++ = A_STR(0, 13, 12); b.pc += 4;     /* length */
    *b.c++ = A_CMP_IMM(0, 0); b.pc += 4;
    rom_emit_branch(&b, "i_as_zero", 0x0A000000u);
    /* Allocate ceil(length/256) contiguous sectors. */
    *b.c++ = A_ADD_IMM(9, 0, 255); b.pc += 4;
    *b.c++ = A_LSR_IMM(9, 9, 8); b.pc += 4;
    *b.c++ = A_STR(9, 13, 24); b.pc += 4;     /* sector count */
    *b.c++ = A_MOV_REG(0, 9); b.pc += 4;
    *b.c++ = A_BL(b.pc, adfs_map_alloc_pc); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0); b.pc += 4;
    rom_emit_branch(&b, "i_as_alloc_fail", 0x0A000000u);
    *b.c++ = A_STR(0, 13, 16); b.pc += 4;     /* first sector */
    *b.c++ = A_LDR(4, 13, 20); b.pc += 4;     /* source */
    *b.c++ = A_LDR(5, 13, 16); b.pc += 4;     /* current sector */
    *b.c++ = A_LDR(12, 13, 24); b.pc += 4;    /* sectors remaining */
    *b.c++ = A_LDR(11, 13, 12); b.pc += 4;    /* bytes remaining */
    uint32_t as_sector = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "as_sector", as_sector);
    *b.c++ = A_LDR(4, 13, 20); b.pc += 4;     /* source (write clobbers r4) */
    /* Zero the 256-byte staging sector at 0x3600. */
    *b.c++ = A_MOV_IMM(1, 0x36); b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 8); b.pc += 4;
    *b.c++ = A_MOV_IMM(2, 0); b.pc += 4;
    *b.c++ = A_MOV_IMM(3, 256); b.pc += 4;
    uint32_t as_zero = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "as_zero", as_zero);
    *b.c++ = A_STRB(2, 1, 0); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, 1); b.pc += 4;
    *b.c++ = A_SUBS_IMM(3, 3, 1); b.pc += 4;
    rom_emit_branch(&b, "i_as_zero_loop", 0x1A000000u);
    /* Copy min(remaining, 256) bytes from the source. */
    *b.c++ = A_MOV_REG(1, 4); b.pc += 4;
    *b.c++ = A_MOV_IMM(2, 0x36); b.pc += 4;
    *b.c++ = A_MOV_LSL(2, 2, 8); b.pc += 4;
    *b.c++ = A_MOV_REG(3, 11); b.pc += 4;
    *b.c++ = A_CMP_IMM(3, 256); b.pc += 4;
    rom_emit_branch(&b, "i_as_copy_short", 0xDA000000u);
    *b.c++ = A_MOV_IMM(3, 256); b.pc += 4;
    uint32_t as_copy_short_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "as_copy_short_pc", as_copy_short_pc);
    *b.c++ = A_MOV_REG(10, 3); b.pc += 4;     /* bytes this sector */
    uint32_t as_copy = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "as_copy", as_copy);
    *b.c++ = A_LDRB(0, 1, 0); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, 1); b.pc += 4;
    *b.c++ = A_STRB(0, 2, 0); b.pc += 4;
    *b.c++ = A_ADD_IMM(2, 2, 1); b.pc += 4;
    *b.c++ = A_SUBS_IMM(3, 3, 1); b.pc += 4;
    rom_emit_branch(&b, "i_as_copy_loop", 0x1A000000u);
    *b.c++ = A_ADD_REG(4, 4, 10); b.pc += 4;  /* advance source */
    *b.c++ = A_STR(4, 13, 20); b.pc += 4;     /* write clobbers r4 */
    *b.c++ = A_SUB_REG(11, 11, 10); b.pc += 4;/* bytes remaining */
    *b.c++ = A_MOV_IMM(7, 0x36); b.pc += 4;
    *b.c++ = A_MOV_LSL(7, 7, 8); b.pc += 4;
    *b.c++ = A_BL(b.pc, adfs_write_pc); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0); b.pc += 4;
    rom_emit_branch(&b, "i_as_wr_fail", 0x0A000000u);
    *b.c++ = A_ADD_IMM(5, 5, 1); b.pc += 4;
    *b.c++ = A_SUBS_IMM(12, 12, 1); b.pc += 4;
    rom_emit_branch(&b, "i_as_sector_loop", 0x1A000000u);
    *b.c++ = A_LDR(4, 13, 0); b.pc += 4;
    *b.c++ = A_LDR(2, 13, 4); b.pc += 4;
    *b.c++ = A_LDR(3, 13, 8); b.pc += 4;
    *b.c++ = A_LDR(5, 13, 12); b.pc += 4;
    *b.c++ = A_LDR(6, 13, 16); b.pc += 4;
    *b.c++ = A_MOV_IMM(7, 0); b.pc += 4;
    *b.c++ = A_BL(b.pc, adfs_dir_add_pc); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0); b.pc += 4;
    rom_emit_branch(&b, "i_as_dir_fail", 0x0A000000u);
    *b.c++ = A_MOV_IMM(0, 1); b.pc += 4;
    rom_emit_branch(&b, "i_as_ok", 0xEA000000u);
    uint32_t as_alloc_fail_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "as_alloc_fail_pc", as_alloc_fail_pc);
    *b.c++ = A_MOV_IMM(1, 0xBE0); b.pc += 4;
    *b.c++ = A_LDR(0, 1, 0); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 98); b.pc += 4;
    rom_emit_branch(&b, "i_as_alloc_compact", 0x1A000000u);
    *b.c++ = A_MOV_IMM(0, 98); b.pc += 4;
    rom_emit_branch(&b, "i_as_alloc_98", 0xEA000000u);
    uint32_t as_free = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "as_free", as_free);
    *b.c++ = A_LDR(0, 13, 16); b.pc += 4;
    *b.c++ = A_LDR(1, 13, 24); b.pc += 4;
    *b.c++ = A_BL(b.pc, adfs_map_free_pc); b.pc += 4;
    uint32_t as_fail = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "as_fail", as_fail);
    *b.c++ = A_MOV_IMM(0, 0); b.pc += 4;
    uint32_t as_done = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "as_done", as_done);
    *b.c++ = A_ADD_IMM(13, 13, 32); b.pc += 4;
    *b.c++ = A_LDMIA(13, 0x4FF0u); b.pc += 4;
    *b.c++ = A_MOV_REG(15, 14); b.pc += 4;
    rom_patch_name(&b, "i_as_zero", "as_fail");
    rom_patch_name(&b, "i_as_alloc_fail", "as_alloc_fail_pc");
    rom_patch_name(&b, "i_as_zero_loop", "as_zero");
    rom_patch_name(&b, "i_as_copy_short", "as_copy_short_pc");
    rom_patch_name(&b, "i_as_copy_loop", "as_copy");
    rom_patch_name(&b, "i_as_alloc_compact", "as_fail");
    rom_patch_name(&b, "i_as_alloc_98", "as_done");
    rom_patch_name(&b, "i_as_wr_fail", "as_free");
    rom_patch_name(&b, "i_as_sector_loop", "as_sector");
    rom_patch_name(&b, "i_as_dir_fail", "as_free");
    rom_patch_name(&b, "i_as_ok", "as_done");

    uint32_t adfs_delete_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "adfs_delete_pc", adfs_delete_pc);
    *b.c++ = A_STMDB(13, 0x4FF0u); b.pc += 4;
    *b.c++ = A_SUB_IMM(13, 13, 32); b.pc += 4;
    *b.c++ = A_STR(1, 13, 0); b.pc += 4;
    *b.c++ = A_BL(b.pc, adfs_resolve_pc); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0); b.pc += 4;
    rom_emit_branch(&b, "i_ad_res_fail", 0x0A000000u);
    *b.c++ = A_STR(5, 13, 4); b.pc += 4;
    *b.c++ = A_STR(6, 13, 8); b.pc += 4;
    *b.c++ = A_STR(8, 13, 12); b.pc += 4;
    /* Compute the sector count first: the directory probe below clobbers
     * r6/r8 through adfs_read. */
    *b.c++ = A_MOV_REG(0, 6); b.pc += 4;
    *b.c++ = A_ADD_IMM(0, 0, 255); b.pc += 4;
    *b.c++ = A_LSR_IMM(0, 0, 8); b.pc += 4;
    *b.c++ = A_STR(0, 13, 16); b.pc += 4;
    /* Refuse to delete a non-empty directory.  Read the object's first
     * sector and look for the Hugo header (the D bit in the name is an
     * access bit and is not reliable). */
    *b.c++ = A_MOV_IMM(7, 0x48); b.pc += 4;
    *b.c++ = A_MOV_LSL(7, 7, 8); b.pc += 4;
    *b.c++ = A_BL(b.pc, adfs_read_pc); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0); b.pc += 4;
    rom_emit_branch(&b, "i_ad_notdir", 0x0A000000u);
    *b.c++ = A_MOV_IMM(1, 0x48); b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 8); b.pc += 4;
    *b.c++ = A_LDRB(0, 1, 1); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0x48); b.pc += 4;
    rom_emit_branch(&b, "i_ad_h", 0x1A000000u);
    *b.c++ = A_LDRB(0, 1, 2); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0x75); b.pc += 4;
    rom_emit_branch(&b, "i_ad_u", 0x1A000000u);
    *b.c++ = A_LDRB(0, 1, 3); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0x67); b.pc += 4;
    rom_emit_branch(&b, "i_ad_g", 0x1A000000u);
    *b.c++ = A_LDRB(0, 1, 4); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0x6F); b.pc += 4;
    rom_emit_branch(&b, "i_ad_o", 0x1A000000u);
    *b.c++ = A_MOV_IMM(7, 0x48); b.pc += 4;
    *b.c++ = A_MOV_LSL(7, 7, 8); b.pc += 4;
    *b.c++ = A_BL(b.pc, adfs_read_dir_pc); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0); b.pc += 4;
    rom_emit_branch(&b, "i_ad_dr_fail", 0x0A000000u);
    *b.c++ = A_MOV_IMM(1, 0x48); b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 8); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, 5); b.pc += 4;
    *b.c++ = A_MOV_IMM(2, 47); b.pc += 4;
    uint32_t ad_dscan = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "ad_dscan", ad_dscan);
    *b.c++ = A_LDRB(0, 1, 0); b.pc += 4;
    *b.c++ = A_AND_IMM(0, 0, 0x7F); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0); b.pc += 4;
    rom_emit_branch(&b, "i_ad_nonempty", 0x1A000000u);
    *b.c++ = A_ADD_IMM(1, 1, 26); b.pc += 4;
    *b.c++ = A_SUBS_IMM(2, 2, 1); b.pc += 4;
    rom_emit_branch(&b, "i_ad_dscan_loop", 0x1A000000u);
    uint32_t ad_count_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "ad_count_pc", ad_count_pc);
    *b.c++ = A_LDR(0, 13, 16); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0); b.pc += 4;
    rom_emit_branch(&b, "i_ad_nofree", 0x0A000000u);
    *b.c++ = A_LDR(0, 13, 4); b.pc += 4;
    *b.c++ = A_LDR(1, 13, 16); b.pc += 4;
    *b.c++ = A_BL(b.pc, adfs_map_free_pc); b.pc += 4;
    uint32_t ad_nofree = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "ad_nofree", ad_nofree);
    *b.c++ = A_LDR(1, 13, 12); b.pc += 4;
    *b.c++ = A_MOV_IMM(2, 26); b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 0); b.pc += 4;
    uint32_t ad_zero = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "ad_zero", ad_zero);
    *b.c++ = A_STRB(0, 1, 0); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, 1); b.pc += 4;
    *b.c++ = A_SUBS_IMM(2, 2, 1); b.pc += 4;
    rom_emit_branch(&b, "i_ad_zero_loop", 0x1A000000u);
    *b.c++ = A_MOV_IMM(1, 0x38); b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 8); b.pc += 4;
    *b.c++ = A_STRB(0, 1, 1279); b.pc += 4;
    *b.c++ = A_MOV_IMM(5, 2); b.pc += 4;
    *b.c++ = A_MOV_IMM(7, 0x38); b.pc += 4;
    *b.c++ = A_MOV_LSL(7, 7, 8); b.pc += 4;
    *b.c++ = A_BL(b.pc, adfs_write_dir_pc); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0); b.pc += 4;
    rom_emit_branch(&b, "i_ad_wr_fail", 0x0A000000u);
    *b.c++ = A_MOV_IMM(0, 1); b.pc += 4;
    rom_emit_branch(&b, "i_ad_ok", 0xEA000000u);
    uint32_t ad_fail = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "ad_fail", ad_fail);
    *b.c++ = A_MOV_IMM(0, 0); b.pc += 4;
    uint32_t ad_done = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "ad_done", ad_done);
    *b.c++ = A_ADD_IMM(13, 13, 32); b.pc += 4;
    *b.c++ = A_LDMIA(13, 0x4FF0u); b.pc += 4;
    *b.c++ = A_MOV_REG(15, 14); b.pc += 4;
    rom_patch_name(&b, "i_ad_res_fail", "ad_fail");
    rom_patch_name(&b, "i_ad_notdir", "ad_count_pc");
    rom_patch_name(&b, "i_ad_h", "ad_count_pc");
    rom_patch_name(&b, "i_ad_u", "ad_count_pc");
    rom_patch_name(&b, "i_ad_g", "ad_count_pc");
    rom_patch_name(&b, "i_ad_o", "ad_count_pc");
    rom_patch_name(&b, "i_ad_dr_fail", "ad_fail");
    rom_patch_name(&b, "i_ad_nonempty", "ad_fail");
    rom_patch_name(&b, "i_ad_dscan_loop", "ad_dscan");
    rom_patch_name(&b, "i_ad_nofree", "ad_nofree");
    rom_patch_name(&b, "i_ad_zero_loop", "ad_zero");
    rom_patch_name(&b, "i_ad_wr_fail", "ad_fail");
    rom_patch_name(&b, "i_ad_ok", "ad_done");
    rom_patch_name(&b, "i_afl_save", "adfs_save_pc");
    rom_patch_name(&b, "i_afl_del", "adfs_delete_pc");
    /* ADFS rename: resolve the old name, rewrite the entry name in place,
     * preserve the access bits and write the directory back.  R1 = old,
     * R2 = new, returns R0 = 1 on success. */
    uint32_t adfs_rename_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "adfs_rename_pc", adfs_rename_pc);
    *b.c++ = A_STMDB(13, 0x4FF0u); b.pc += 4;
    *b.c++ = A_SUB_IMM(13, 13, 16); b.pc += 4;
    *b.c++ = A_STR(2, 13, 4); b.pc += 4;
    *b.c++ = A_BL(b.pc, adfs_resolve_pc); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0); b.pc += 4;
    rom_emit_branch(&b, "i_rn_res_fail", 0x0A000000u);
    /* Refuse an existing destination name. */
    *b.c++ = A_STR(8, 13, 8); b.pc += 4;
    *b.c++ = A_LDR(1, 13, 4); b.pc += 4;
    *b.c++ = A_BL(b.pc, adfs_resolve_pc); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0); b.pc += 4;
    rom_emit_branch(&b, "i_rn_exists", 0x1A000000u);
    *b.c++ = A_LDR(8, 13, 8); b.pc += 4;
    *b.c++ = A_MOV_IMM(10, 0x1D); b.pc += 4;
    *b.c++ = A_MOV_LSL(10, 10, 8); b.pc += 4;
    *b.c++ = A_ADD_IMM(10, 10, 0xE0); b.pc += 4;
    *b.c++ = A_MOV_IMM(3, 0); b.pc += 4;
    uint32_t rn_snap = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4;
    *b.c++ = A_CMP_IMM(3, 10); b.pc += 4;
    rom_emit_branch(&b, "i_rn_snap_done", 0xAA000000u);
    *b.c++ = A_LDRB_REG(0, 8, 3); b.pc += 4;
    *b.c++ = A_STRB_REG(0, 10, 3); b.pc += 4;
    *b.c++ = A_ADD_IMM(3, 3, 1); b.pc += 4;
    *b.c++ = A_B(b.pc, rn_snap); b.pc += 4;
    uint32_t rn_snap_done = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "rn_snap_done", rn_snap_done);
    *b.c++ = A_MOV_IMM(0, 0); b.pc += 4;
    *b.c++ = A_MOV_IMM(3, 0); b.pc += 4;
    uint32_t rn_zero = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4;
    *b.c++ = A_CMP_IMM(3, 10); b.pc += 4;
    rom_emit_branch(&b, "i_rn_zero_done", 0xAA000000u);
    *b.c++ = A_STRB_REG(0, 8, 3); b.pc += 4;
    *b.c++ = A_ADD_IMM(3, 3, 1); b.pc += 4;
    *b.c++ = A_B(b.pc, rn_zero); b.pc += 4;
    uint32_t rn_zero_done = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "rn_zero_done", rn_zero_done);
    *b.c++ = A_LDR(4, 13, 4); b.pc += 4;
    *b.c++ = A_MOV_REG(5, 8); b.pc += 4;
    *b.c++ = A_MOV_IMM(3, 0); b.pc += 4;
    uint32_t rn_copy = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4;
    *b.c++ = A_CMP_IMM(3, 10); b.pc += 4;
    rom_emit_branch(&b, "i_rn_copy_done", 0xAA000000u);
    *b.c++ = A_LDRB_POST(0, 4, 1); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0); b.pc += 4;
    rom_emit_branch(&b, "i_rn_copy_end", 0x0A000000u);
    *b.c++ = A_STRB_POST(0, 5, 1); b.pc += 4;
    *b.c++ = A_ADD_IMM(3, 3, 1); b.pc += 4;
    *b.c++ = A_B(b.pc, rn_copy); b.pc += 4;
    uint32_t rn_copy_done = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "rn_copy_done", rn_copy_done);
    *b.c++ = A_CMP_IMM(3, 10); b.pc += 4;
    rom_emit_branch(&b, "i_rn_pad_skip", 0xAA000000u);
    *b.c++ = A_MOV_IMM(0, 0x0D); b.pc += 4;
    *b.c++ = A_STRB(0, 5, 0); b.pc += 4;
    uint32_t rn_pad_skip = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "rn_pad_skip", rn_pad_skip);
    *b.c++ = A_MOV_IMM(3, 0); b.pc += 4;
    uint32_t rn_merge = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4;
    *b.c++ = A_CMP_IMM(3, 10); b.pc += 4;
    rom_emit_branch(&b, "i_rn_merge_done", 0xAA000000u);
    *b.c++ = A_LDRB_REG(1, 10, 3); b.pc += 4;
    *b.c++ = A_AND_IMM(1, 1, 0x80); b.pc += 4;
    *b.c++ = A_LDRB_REG(0, 8, 3); b.pc += 4;
    *b.c++ = A_ORR_REG(0, 0, 1); b.pc += 4;
    *b.c++ = A_STRB_REG(0, 8, 3); b.pc += 4;
    *b.c++ = A_ADD_IMM(3, 3, 1); b.pc += 4;
    *b.c++ = A_B(b.pc, rn_merge); b.pc += 4;
    uint32_t rn_merge_done = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "rn_merge_done", rn_merge_done);
    *b.c++ = A_MOV_IMM(1, 0x38); b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 8); b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 0); b.pc += 4;
    *b.c++ = A_STRB(0, 1, 1279); b.pc += 4;
    *b.c++ = A_MOV_IMM(5, 2); b.pc += 4;
    *b.c++ = A_MOV_IMM(7, 0x38); b.pc += 4;
    *b.c++ = A_MOV_LSL(7, 7, 8); b.pc += 4;
    *b.c++ = A_BL(b.pc, adfs_write_dir_pc); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0); b.pc += 4;
    rom_emit_branch(&b, "i_rn_wr_fail", 0x0A000000u);
    *b.c++ = A_MOV_IMM(0, 1); b.pc += 4;
    rom_emit_branch(&b, "i_rn_ok", 0xEA000000u);
    uint32_t rn_fail = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "rn_fail", rn_fail);
    *b.c++ = A_MOV_IMM(0, 0); b.pc += 4;
    uint32_t rn_done = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "rn_done", rn_done);
    *b.c++ = A_MOV_IMM(6, 0x1E); b.pc += 4;
    *b.c++ = A_MOV_LSL(6, 6, 8); b.pc += 4;
    *b.c++ = A_ADD_IMM(6, 6, 0xC0); b.pc += 4;
    *b.c++ = A_STR(0, 6, 0); b.pc += 4;
    *b.c++ = A_ADD_IMM(13, 13, 16); b.pc += 4;
    *b.c++ = A_LDMIA(13, 0x4FF0u); b.pc += 4;
    *b.c++ = A_MOV_REG(15, 14); b.pc += 4;
    rom_patch_name(&b, "i_rn_res_fail", "rn_fail");
    rom_patch_name(&b, "i_rn_exists", "rn_fail");
    rom_patch_name(&b, "i_rn_snap_done", "rn_snap_done");
    rom_patch_name(&b, "i_rn_zero_done", "rn_zero_done");
    rom_patch_name(&b, "i_rn_copy_done", "rn_copy_done");
    rom_patch_name(&b, "i_rn_copy_end", "rn_copy_done");
    rom_patch_name(&b, "i_rn_pad_skip", "rn_pad_skip");
    rom_patch_name(&b, "i_rn_merge_done", "rn_merge_done");
    rom_patch_name(&b, "i_rn_wr_fail", "rn_fail");
    rom_patch_name(&b, "i_rn_ok", "rn_done");
    uint32_t adfs_mkdir_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "adfs_mkdir_pc", adfs_mkdir_pc);
    *b.c++ = A_STMDB(13, 0x4FF0u); b.pc += 4;
    *b.c++ = A_SUB_IMM(13, 13, 16); b.pc += 4;
    *b.c++ = A_STR(1, 13, 0); b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 5); b.pc += 4;
    *b.c++ = A_BL(b.pc, adfs_map_alloc_pc); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0); b.pc += 4;
    rom_emit_branch(&b, "i_mk_alloc_fail", 0x0A000000u);
    *b.c++ = A_STR(0, 13, 4); b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0x42); b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 8); b.pc += 4;
    *b.c++ = A_MOV_IMM(2, 0); b.pc += 4;
    *b.c++ = A_MOV_IMM(3, 0x500); b.pc += 4;
    uint32_t mk_zero = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "mk_zero", mk_zero);
    *b.c++ = A_STRB_POST(2, 1, 1); b.pc += 4;
    *b.c++ = A_SUBS_IMM(3, 3, 1); b.pc += 4;
    rom_emit_branch(&b, "i_mk_zero", 0x1A000000u);
    *b.c++ = A_MOV_IMM(1, 0x42); b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 8); b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 0); b.pc += 4;
    *b.c++ = A_STRB(0, 1, 1227); b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 0x48); b.pc += 4;
    *b.c++ = A_STRB(0, 1, 1); b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 0x75); b.pc += 4;
    *b.c++ = A_STRB(0, 1, 2); b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 0x67); b.pc += 4;
    *b.c++ = A_STRB(0, 1, 3); b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 0x6F); b.pc += 4;
    *b.c++ = A_STRB(0, 1, 4); b.pc += 4;
    *b.c++ = A_LDR(4, 13, 0); b.pc += 4;
    *b.c++ = A_ADD_IMM(5, 1, 0x4C0); b.pc += 4;
    *b.c++ = A_ADD_IMM(5, 5, 0x0C); b.pc += 4;
    *b.c++ = A_MOV_IMM(3, 0); b.pc += 4;
    uint32_t mk_copy = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "mk_copy", mk_copy);
    *b.c++ = A_CMP_IMM(3, 10); b.pc += 4;
    rom_emit_branch(&b, "i_mk_named", 0xAA000000u);
    *b.c++ = A_LDRB_POST(0, 4, 1); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0); b.pc += 4;
    rom_emit_branch(&b, "i_mk_pad", 0x0A000000u);
    *b.c++ = A_STRB_POST(0, 5, 1); b.pc += 4;
    *b.c++ = A_ADD_IMM(3, 3, 1); b.pc += 4;
    rom_emit_branch(&b, "i_mk_copy", 0xEA000000u);
    uint32_t mk_pad = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "mk_pad", mk_pad);
    *b.c++ = A_MOV_IMM(0, 0x20); b.pc += 4;
    *b.c++ = A_STRB_POST(0, 5, 1); b.pc += 4;
    *b.c++ = A_ADD_IMM(3, 3, 1); b.pc += 4;
    *b.c++ = A_CMP_IMM(3, 10); b.pc += 4;
    rom_emit_branch(&b, "i_mk_pad_loop", 0xBA000000u);
    uint32_t mk_named = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "mk_named", mk_named);
    *b.c++ = A_MOV_IMM(0, 2); b.pc += 4;
    *b.c++ = A_STRB(0, 1, 1238); b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 0x48); b.pc += 4;
    *b.c++ = A_STRB(0, 1, 1275); b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 0x75); b.pc += 4;
    *b.c++ = A_STRB(0, 1, 1276); b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 0x67); b.pc += 4;
    *b.c++ = A_STRB(0, 1, 1277); b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 0x6F); b.pc += 4;
    *b.c++ = A_STRB(0, 1, 1278); b.pc += 4;
    *b.c++ = A_LDR(5, 13, 4); b.pc += 4;
    *b.c++ = A_MOV_IMM(7, 0x42); b.pc += 4;
    *b.c++ = A_MOV_LSL(7, 7, 8); b.pc += 4;
    *b.c++ = A_BL(b.pc, adfs_write_dir_pc); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0); b.pc += 4;
    rom_emit_branch(&b, "i_mk_wr_fail", 0x0A000000u);
    *b.c++ = A_LDR(4, 13, 0); b.pc += 4;
    *b.c++ = A_MOV_IMM(2, 0); b.pc += 4;
    *b.c++ = A_MOV_IMM(3, 0); b.pc += 4;
    *b.c++ = A_MOV_IMM(5, 0x500); b.pc += 4;
    *b.c++ = A_LDR(6, 13, 4); b.pc += 4;
    *b.c++ = A_MOV_IMM(7, 1); b.pc += 4;
    *b.c++ = A_BL(b.pc, adfs_dir_add_pc); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0); b.pc += 4;
    rom_emit_branch(&b, "i_mk_dir_fail", 0x0A000000u);
    *b.c++ = A_MOV_IMM(0, 1); b.pc += 4;
    rom_emit_branch(&b, "i_mk_ok", 0xEA000000u);
    uint32_t mk_free = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "mk_free", mk_free);
    *b.c++ = A_LDR(0, 13, 4); b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 5); b.pc += 4;
    *b.c++ = A_BL(b.pc, adfs_map_free_pc); b.pc += 4;
    uint32_t mk_fail = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "mk_fail", mk_fail);
    *b.c++ = A_MOV_IMM(0, 0); b.pc += 4;
    uint32_t mk_done = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "mk_done", mk_done);
    *b.c++ = A_ADD_IMM(13, 13, 16); b.pc += 4;
    *b.c++ = A_LDMIA(13, 0x4FF0u); b.pc += 4;
    *b.c++ = A_MOV_REG(15, 14); b.pc += 4;
    rom_patch_name(&b, "i_mk_alloc_fail", "mk_fail");
    rom_patch_name(&b, "i_mk_zero", "mk_zero");
    rom_patch_name(&b, "i_mk_named", "mk_named");
    rom_patch_name(&b, "i_mk_pad", "mk_pad");
    rom_patch_name(&b, "i_mk_copy", "mk_copy");
    rom_patch_name(&b, "i_mk_pad_loop", "mk_pad");
    rom_patch_name(&b, "i_mk_wr_fail", "mk_free");
    rom_patch_name(&b, "i_mk_dir_fail", "mk_free");
    rom_patch_name(&b, "i_mk_ok", "mk_done");
    rom_patch_name(&b, "i_afl_mkdir", "adfs_mkdir_pc");
    uint32_t adfs_wrlea_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "adfs_wrlea_pc", adfs_wrlea_pc);
    *b.c++ = A_STMDB(13, 0x4FF0u); b.pc += 4;
    *b.c++ = A_SUB_IMM(13, 13, 16); b.pc += 4;
    *b.c++ = A_STR(2, 13, 4); b.pc += 4;
    *b.c++ = A_STR(3, 13, 8); b.pc += 4;
    *b.c++ = A_BL(b.pc, adfs_resolve_pc); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0); b.pc += 4;
    rom_emit_branch(&b, "i_wl_res_fail", 0x0A000000u);
    *b.c++ = A_LDR(2, 13, 4); b.pc += 4;
    *b.c++ = A_LDR(3, 13, 8); b.pc += 4;
    *b.c++ = A_STRB(2, 8, 10); b.pc += 4;
    *b.c++ = A_LSR_IMM(0, 2, 8); b.pc += 4;
    *b.c++ = A_STRB(0, 8, 11); b.pc += 4;
    *b.c++ = A_LSR_IMM(0, 0, 8); b.pc += 4;
    *b.c++ = A_STRB(0, 8, 12); b.pc += 4;
    *b.c++ = A_LSR_IMM(0, 0, 8); b.pc += 4;
    *b.c++ = A_STRB(0, 8, 13); b.pc += 4;
    *b.c++ = A_STRB(3, 8, 14); b.pc += 4;
    *b.c++ = A_LSR_IMM(0, 3, 8); b.pc += 4;
    *b.c++ = A_STRB(0, 8, 15); b.pc += 4;
    *b.c++ = A_LSR_IMM(0, 0, 8); b.pc += 4;
    *b.c++ = A_STRB(0, 8, 16); b.pc += 4;
    *b.c++ = A_LSR_IMM(0, 0, 8); b.pc += 4;
    *b.c++ = A_STRB(0, 8, 17); b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0x38); b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 8); b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 0); b.pc += 4;
    *b.c++ = A_STRB(0, 1, 1279); b.pc += 4;
    *b.c++ = A_MOV_IMM(5, 2); b.pc += 4;
    *b.c++ = A_MOV_IMM(7, 0x38); b.pc += 4;
    *b.c++ = A_MOV_LSL(7, 7, 8); b.pc += 4;
    *b.c++ = A_BL(b.pc, adfs_write_dir_pc); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0); b.pc += 4;
    rom_emit_branch(&b, "i_wl_wr_fail", 0x0A000000u);
    *b.c++ = A_MOV_IMM(0, 1); b.pc += 4;
    rom_emit_branch(&b, "i_wl_ok", 0xEA000000u);
    uint32_t wl_fail = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "wl_fail", wl_fail);
    *b.c++ = A_MOV_IMM(0, 0); b.pc += 4;
    uint32_t wl_done = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "wl_done", wl_done);
    *b.c++ = A_ADD_IMM(13, 13, 16); b.pc += 4;
    *b.c++ = A_LDMIA(13, 0x4FF0u); b.pc += 4;
    *b.c++ = A_MOV_REG(15, 14); b.pc += 4;
    rom_patch_name(&b, "i_wl_res_fail", "wl_fail");
    rom_patch_name(&b, "i_wl_wr_fail", "wl_fail");
    rom_patch_name(&b, "i_wl_ok", "wl_done");
    rom_patch_name(&b, "i_afl_wrlea", "adfs_wrlea_pc");
    uint32_t adfs_wrattr_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "adfs_wrattr_pc", adfs_wrattr_pc);
    *b.c++ = A_STMDB(13, 0x4FF0u); b.pc += 4;
    *b.c++ = A_SUB_IMM(13, 13, 8); b.pc += 4;
    *b.c++ = A_STR(2, 13, 4); b.pc += 4;
    *b.c++ = A_BL(b.pc, adfs_resolve_pc); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0); b.pc += 4;
    rom_emit_branch(&b, "i_wa_res_fail", 0x0A000000u);
    *b.c++ = A_LDR(4, 13, 4); b.pc += 4;
    *b.c++ = A_MOV_IMM(3, 0); b.pc += 4;
    uint32_t wa_loop = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "wa_loop", wa_loop);
    *b.c++ = A_CMP_IMM(3, 10); b.pc += 4;
    rom_emit_branch(&b, "i_wa_done", 0xAA000000u);
    *b.c++ = A_LDRB_REG(0, 8, 3); b.pc += 4;
    *b.c++ = A_TST_IMM(4, 1); b.pc += 4;
    rom_emit_branch(&b, "i_wa_set", 0x1A000000u);
    *b.c++ = A_AND_IMM(0, 0, 0x7F); b.pc += 4;
    rom_emit_branch(&b, "i_wa_store", 0xEA000000u);
    uint32_t wa_set = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "wa_set", wa_set);
    *b.c++ = A_ORR_IMM(0, 0, 0x80); b.pc += 4;
    uint32_t wa_store = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "wa_store", wa_store);
    *b.c++ = A_STRB_REG(0, 8, 3); b.pc += 4;
    *b.c++ = A_LSR_IMM(4, 4, 1); b.pc += 4;
    *b.c++ = A_ADD_IMM(3, 3, 1); b.pc += 4;
    rom_emit_branch(&b, "i_wa_loop", 0xEA000000u);
    uint32_t wa_done = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "wa_done", wa_done);
    *b.c++ = A_LDRB(0, 8, 0); b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0x1C); b.pc += 4;
    *b.c++ = A_MOV_LSL(6, 6, 8); b.pc += 4;
    *b.c++ = A_STR(0, 6, 0); b.pc += 4;
    *b.c++ = A_LDRB(0, 8, 1); b.pc += 4;
    *b.c++ = A_STR(0, 6, 4); b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0x38); b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 8); b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 0); b.pc += 4;
    *b.c++ = A_STRB(0, 1, 1279); b.pc += 4;
    *b.c++ = A_MOV_IMM(5, 2); b.pc += 4;
    *b.c++ = A_MOV_IMM(7, 0x38); b.pc += 4;
    *b.c++ = A_MOV_LSL(7, 7, 8); b.pc += 4;
    *b.c++ = A_BL(b.pc, adfs_write_dir_pc); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0); b.pc += 4;
    rom_emit_branch(&b, "i_wa_wr_fail", 0x0A000000u);
    *b.c++ = A_MOV_IMM(0, 1); b.pc += 4;
    rom_emit_branch(&b, "i_wa_ok", 0xEA000000u);
    uint32_t wa_fail = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "wa_fail", wa_fail);
    *b.c++ = A_MOV_IMM(0, 0); b.pc += 4;
    uint32_t wa_done2 = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "wa_done2", wa_done2);
    *b.c++ = A_ADD_IMM(13, 13, 8); b.pc += 4;
    *b.c++ = A_LDMIA(13, 0x4FF0u); b.pc += 4;
    *b.c++ = A_MOV_REG(15, 14); b.pc += 4;
    rom_patch_name(&b, "i_wa_res_fail", "wa_fail");
    rom_patch_name(&b, "i_wa_done", "wa_done");
    rom_patch_name(&b, "i_wa_set", "wa_set");
    rom_patch_name(&b, "i_wa_store", "wa_store");
    rom_patch_name(&b, "i_wa_loop", "wa_loop");
    rom_patch_name(&b, "i_wa_wr_fail", "wa_fail");
    rom_patch_name(&b, "i_wa_ok", "wa_done2");
    rom_patch_name(&b, "i_afl_wrattr", "adfs_wrattr_pc");
    rom_patch_name(&b, "i_afl_wrdate", "adfs_wrlea_pc");

    /* ADFS BGet: reload the sector holding the current position. */
    uint32_t adfs_bget_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4;
    *b.c++ = A_CMP_IMM(0, 1);          b.pc += 4;
    rom_emit_branch(&b, "i_ab_low", 0xBA000000u);
    *b.c++ = A_CMP_IMM(0, 5);          b.pc += 4;
    rom_emit_branch(&b, "i_ab_high", 0xAA000000u);
    *b.c++ = A_SUB_IMM(4, 0, 1);       b.pc += 4;
    *b.c++ = A_MOV_LSL(4, 4, 4);       b.pc += 4;
    *b.c++ = A_ADD_IMM(4, 4, 0x1400u); b.pc += 4;
    *b.c++ = A_SUB_IMM(5, 0, 1);       b.pc += 4;
    *b.c++ = A_MOV_LSL(5, 5, 3);       b.pc += 4;
    *b.c++ = A_ADD_IMM(5, 5, 0x1440u); b.pc += 4;
    *b.c++ = A_LDR(2, 4, 12);          b.pc += 4;
    *b.c++ = A_LDR(3, 5, 4);           b.pc += 4;
    *b.c++ = A_CMP_R(2, 3);            b.pc += 4;
    rom_emit_branch(&b, "i_ab_eof0", 0xAA000000u);
    *b.c++ = A_LSR_IMM(6, 2, 8);       b.pc += 4;
    *b.c++ = A_MOV_IMM(9, 0x5D0);      b.pc += 4;
    *b.c++ = A_STR(0, 9, 0);           b.pc += 4;
    *b.c++ = A_LDR(5, 5, 0);           b.pc += 4;
    *b.c++ = A_ADD_REG(5, 5, 6);       b.pc += 4;
    *b.c++ = A_MOV_IMM(7, 0x37);       b.pc += 4;
    *b.c++ = A_MOV_LSL(7, 7, 8);       b.pc += 4;
    *b.c++ = A_BL(b.pc, adfs_read_pc);   b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0);          b.pc += 4;
    rom_emit_branch(&b, "i_ab_fail", 0x0A000000u);
    *b.c++ = A_MOV_IMM(0, 0x5D0);      b.pc += 4;
    *b.c++ = A_LDR(0, 0, 0);           b.pc += 4;
    *b.c++ = A_SUB_IMM(4, 0, 1);       b.pc += 4;
    *b.c++ = A_MOV_LSL(4, 4, 4);       b.pc += 4;
    *b.c++ = A_ADD_IMM(4, 4, 0x1400u); b.pc += 4;
    *b.c++ = A_LDR(2, 4, 12);          b.pc += 4;
    *b.c++ = A_MOV_IMM(7, 0x37);       b.pc += 4;
    *b.c++ = A_MOV_LSL(7, 7, 8);       b.pc += 4;
    *b.c++ = A_AND_IMM(2, 2, 0xFF);    b.pc += 4;
    *b.c++ = A_ADD_REG(7, 7, 2);       b.pc += 4;
    *b.c++ = A_LDRB(0, 7, 0);          b.pc += 4;
    *b.c++ = A_LDR(2, 4, 12);          b.pc += 4;
    *b.c++ = A_ADD_IMM(2, 2, 1);       b.pc += 4;
    *b.c++ = A_STR(2, 4, 12);          b.pc += 4;
    rom_emit_branch(&b, "i_ab_done", 0xEA000000u);
    uint32_t ab_eof_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "ab_eof_pc", ab_eof_pc);
    *b.c++ = A_MOV_IMM(0, 0);          b.pc += 4;
    rom_emit_branch(&b, "i_ab_eof_done", 0xEA000000u);
    rom_patch_name(&b, "i_ab_low", "ab_eof_pc");
    rom_patch_name(&b, "i_ab_high", "ab_eof_pc");
    rom_patch_name(&b, "i_ab_eof0", "ab_eof_pc");
    rom_patch_name(&b, "i_ab_fail", "ab_eof_pc");

    /* ADFS catalogue (FS 3, OS_GBPB reason 0): copy decoded root names. */
    uint32_t adfs_dir_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4;
    *b.c++ = A_CMP_IMM(0, 0);          b.pc += 4;
    rom_emit_branch(&b, "i_adfsd_bad", 0x1A000000u);
    *b.c++ = A_MOV_REG(4, 1);          b.pc += 4;   /* buffer */
    *b.c++ = A_MOV_REG(5, 2);          b.pc += 4;   /* remaining */
    *b.c++ = A_MOV_REG(8, 3);          b.pc += 4;   /* index */
    *b.c++ = A_MOV_IMM(9, 0);          b.pc += 4;   /* read count */
    *b.c++ = A_MOV_IMM(6, 0x4B);       b.pc += 4;
    *b.c++ = A_MOV_LSL(6, 6, 4);       b.pc += 4;
    *b.c++ = A_LDR(6, 6, 0);           b.pc += 4;   /* total entries */
    *b.c++ = A_CMP_R(8, 6);            b.pc += 4;
    rom_emit_branch(&b, "i_adfsd_done0", 0xAA000000u);
    *b.c++ = A_MOV_IMM(7, 0x35);       b.pc += 4;
    *b.c++ = A_MOV_LSL(7, 7, 8);       b.pc += 4;   /* names buffer */
    *b.c++ = A_MOV_REG(0, 8);          b.pc += 4;
    uint32_t adfsd_walk = b.pc;
    *b.c++ = A_CMP_IMM(0, 0);          b.pc += 4;
    rom_emit_branch(&b, "i_adfsd_found", 0x0A000000u);
    uint32_t adfsd_scan = b.pc;
    *b.c++ = A_LDRB_POST(1, 7, 1);     b.pc += 4;
    *b.c++ = A_CMP_IMM(1, 0);          b.pc += 4;
    *b.c++ = A_BNE(b.pc, adfsd_scan);    b.pc += 4;
    *b.c++ = A_SUB_IMM(0, 0, 1);       b.pc += 4;
    *b.c++ = A_B(b.pc, adfsd_walk);      b.pc += 4;
    uint32_t adfsd_found_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "adfsd_found_pc", adfsd_found_pc);
    uint32_t adfsd_loop = b.pc;
    *b.c++ = A_CMP_IMM(5, 0);          b.pc += 4;
    rom_emit_branch(&b, "i_adfsd_done1", 0x0A000000u);
    *b.c++ = A_CMP_R(8, 6);            b.pc += 4;
    rom_emit_branch(&b, "i_adfsd_done2", 0xAA000000u);
    *b.c++ = A_LDRB(0, 7, 0);          b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0);          b.pc += 4;
    rom_emit_branch(&b, "i_adfsd_done3", 0x0A000000u);
    uint32_t adfsd_copy = b.pc;
    *b.c++ = A_LDRB_POST(0, 7, 1);     b.pc += 4;
    *b.c++ = A_STRB_POST(0, 4, 1);     b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0);          b.pc += 4;
    *b.c++ = A_BNE(b.pc, adfsd_copy);    b.pc += 4;
    *b.c++ = A_ADD_IMM(9, 9, 1);       b.pc += 4;
    *b.c++ = A_ADD_IMM(8, 8, 1);       b.pc += 4;
    *b.c++ = A_SUB_IMM(5, 5, 1);       b.pc += 4;
    *b.c++ = A_B(b.pc, adfsd_loop);      b.pc += 4;
    uint32_t adfsd_done_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "adfsd_done_pc", adfsd_done_pc);
    *b.c++ = A_MOV_REG(2, 5);          b.pc += 4;
    *b.c++ = A_MOV_REG(3, 8);          b.pc += 4;
    *b.c++ = A_MOV_REG(4, 9);          b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0x4C);       b.pc += 4;
    *b.c++ = A_MOV_LSL(6, 6, 4);       b.pc += 4;
    *b.c++ = A_STR(9, 6, 0);           b.pc += 4;   /* entries returned */
    *b.c++ = A_MOV_IMM(6, 0x4E);       b.pc += 4;
    *b.c++ = A_MOV_LSL(6, 6, 4);       b.pc += 4;
    *b.c++ = A_STR(8, 6, 0);           b.pc += 4;   /* next index */
    rom_emit_branch(&b, "i_adfsd_done", 0xEA000000u);
    uint32_t adfsd_bad_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "adfsd_bad_pc", adfsd_bad_pc);
    *b.c++ = A_MOV_IMM(0, 2);          b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0x38);       b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 20);      b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, R2_ERR_HANDLE_OFF & 0xFF0000u); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, R2_ERR_HANDLE_OFF & 0xFF00u);   b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, R2_ERR_HANDLE_OFF & 0xFFu);     b.pc += 4;
    *b.c++ = A_BL(b.pc, raise_err_pc);   b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 0);          b.pc += 4;
    rom_emit_branch(&b, "i_adfsd_bad_done", 0xEA000000u);
    rom_patch_name(&b, "i_adfsd_bad", "adfsd_bad_pc");
    rom_patch_name(&b, "i_adfsd_done0", "adfsd_done_pc");
    rom_patch_name(&b, "i_adfsd_found", "adfsd_found_pc");
    rom_patch_name(&b, "i_adfsd_done1", "adfsd_done_pc");
    rom_patch_name(&b, "i_adfsd_done2", "adfsd_done_pc");
    rom_patch_name(&b, "i_adfsd_done3", "adfsd_done_pc");

    /* ADFS GBPB dispatch proof: catalogue or echo arguments. */
    /* ADFS catalogue with information (OS_GBPB reason 1).
     * R1 = buffer, R2 = count, R3 = index.  Each record is:
     *   +0 load, +4 exec, +8 length, +12 attributes, +16 type,
     *   +20 name (NUL-terminated), padded to a word boundary. */
    uint32_t adfs_dirinfo_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "adfs_dirinfo_pc", adfs_dirinfo_pc);
    *b.c++ = A_CMP_IMM(0, 1);          b.pc += 4;
    rom_emit_branch(&b, "i_adi_bad", 0x1A000000u);
    *b.c++ = A_MOV_REG(4, 1);          b.pc += 4;   /* buffer */
    *b.c++ = A_MOV_REG(5, 2);          b.pc += 4;   /* remaining */
    *b.c++ = A_MOV_REG(6, 3);          b.pc += 4;   /* index */
    *b.c++ = A_MOV_IMM(7, 0x680);      b.pc += 4;
    *b.c++ = A_STR(4, 7, 0);           b.pc += 4;
    *b.c++ = A_MOV_IMM(7, 0x690);      b.pc += 4;
    *b.c++ = A_STR(5, 7, 0);           b.pc += 4;
    *b.c++ = A_MOV_IMM(7, 0x6A0);      b.pc += 4;
    *b.c++ = A_STR(6, 7, 0);           b.pc += 4;
    *b.c++ = A_MOV_IMM(7, 0x6B0);      b.pc += 4;
    *b.c++ = A_MOV_IMM(8, 0);          b.pc += 4;
    *b.c++ = A_STR(8, 7, 0);           b.pc += 4;   /* entries read */
    *b.c++ = A_MOV_IMM(5, 2);          b.pc += 4;   /* root directory */
    *b.c++ = A_MOV_IMM(7, 0x38);       b.pc += 4;
    *b.c++ = A_MOV_LSL(7, 7, 8);       b.pc += 4;
    *b.c++ = A_BL(b.pc, adfs_read_dir_pc); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0);          b.pc += 4;
    rom_emit_branch(&b, "i_adi_rd", 0x0A000000u);

    uint32_t adi_loop_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4;
    *b.c++ = A_MOV_IMM(7, 0x690);      b.pc += 4;
    *b.c++ = A_LDR(5, 7, 0);           b.pc += 4;   /* remaining */
    *b.c++ = A_CMP_IMM(5, 0);          b.pc += 4;
    rom_emit_branch(&b, "i_adi_done", 0x0A000000u);
    *b.c++ = A_MOV_IMM(7, 0x6A0);      b.pc += 4;
    *b.c++ = A_LDR(6, 7, 0);           b.pc += 4;   /* index */
    *b.c++ = A_MOV_LSL(8, 6, 5);       b.pc += 4;   /* i*32 */
    *b.c++ = A_MOV_LSL(9, 6, 2);       b.pc += 4;   /* i*4 */
    *b.c++ = A_SUB_REG(8, 8, 9);       b.pc += 4;
    *b.c++ = A_MOV_LSL(9, 6, 1);       b.pc += 4;   /* i*2 */
    *b.c++ = A_SUB_REG(8, 8, 9);       b.pc += 4;   /* i*26 */
    *b.c++ = A_ADD_IMM(8, 8, 0x3800u); b.pc += 4;
    *b.c++ = A_ADD_IMM(8, 8, 5);       b.pc += 4;
    *b.c++ = A_LDRB(0, 8, 0);          b.pc += 4;
    *b.c++ = A_AND_IMM(0, 0, 0x7F);    b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0);          b.pc += 4;
    rom_emit_branch(&b, "i_adi_empty", 0x0A000000u);
    *b.c++ = A_MOV_IMM(7, 0x6C0);      b.pc += 4;
    *b.c++ = A_STR(8, 7, 0);           b.pc += 4;   /* entry pointer */

    /* Type: read the object's first sector and require the Hugo header. */
    *b.c++ = A_LDRB(5, 8, 22);         b.pc += 4;
    *b.c++ = A_LDRB(0, 8, 23);         b.pc += 4;
    *b.c++ = A_MOV_LSL(0, 0, 8);       b.pc += 4;
    *b.c++ = A_ORR_REG(5, 5, 0);       b.pc += 4;
    *b.c++ = A_LDRB(0, 8, 24);         b.pc += 4;
    *b.c++ = A_MOV_LSL(0, 0, 16);      b.pc += 4;
    *b.c++ = A_ORR_REG(5, 5, 0);       b.pc += 4;
    *b.c++ = A_MOV_IMM(7, 0x37);       b.pc += 4;
    *b.c++ = A_MOV_LSL(7, 7, 8);       b.pc += 4;
    *b.c++ = A_BL(b.pc, adfs_read_pc);   b.pc += 4;
    *b.c++ = A_MOV_IMM(10, 1);         b.pc += 4;   /* file */
    *b.c++ = A_CMP_IMM(0, 0);          b.pc += 4;
    rom_emit_branch(&b, "i_adi_type_file", 0x0A000000u);
    *b.c++ = A_MOV_IMM(2, 0x37);       b.pc += 4;
    *b.c++ = A_MOV_LSL(2, 2, 8);       b.pc += 4;
    *b.c++ = A_LDRB(0, 2, 1);          b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0x48);       b.pc += 4;
    rom_emit_branch(&b, "i_adi_h", 0x1A000000u);
    *b.c++ = A_LDRB(0, 2, 2);          b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0x75);       b.pc += 4;
    rom_emit_branch(&b, "i_adi_u", 0x1A000000u);
    *b.c++ = A_LDRB(0, 2, 3);          b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0x67);       b.pc += 4;
    rom_emit_branch(&b, "i_adi_g", 0x1A000000u);
    *b.c++ = A_LDRB(0, 2, 4);          b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0x6F);       b.pc += 4;
    rom_emit_branch(&b, "i_adi_o", 0x1A000000u);
    *b.c++ = A_MOV_IMM(10, 2);         b.pc += 4;   /* directory */
    uint32_t adi_type_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "adi_type_pc", adi_type_pc);
    *b.c++ = A_MOV_IMM(7, 0x6D0);      b.pc += 4;
    *b.c++ = A_STR(10, 7, 0);          b.pc += 4;
    *b.c++ = A_MOV_IMM(7, 0x680);      b.pc += 4;
    *b.c++ = A_LDR(4, 7, 0);           b.pc += 4;   /* buffer */
    *b.c++ = A_MOV_IMM(7, 0x6C0);      b.pc += 4;
    *b.c++ = A_LDR(8, 7, 0);           b.pc += 4;   /* entry */

    /* load */
    *b.c++ = A_LDRB(3, 8, 10);         b.pc += 4;
    *b.c++ = A_LDRB(0, 8, 11);         b.pc += 4;
    *b.c++ = A_MOV_LSL(0, 0, 8);       b.pc += 4;
    *b.c++ = A_ORR_REG(3, 3, 0);       b.pc += 4;
    *b.c++ = A_LDRB(0, 8, 12);         b.pc += 4;
    *b.c++ = A_MOV_LSL(0, 0, 16);      b.pc += 4;
    *b.c++ = A_ORR_REG(3, 3, 0);       b.pc += 4;
    *b.c++ = A_LDRB(0, 8, 13);         b.pc += 4;
    *b.c++ = A_MOV_LSL(0, 0, 24);      b.pc += 4;
    *b.c++ = A_ORR_REG(3, 3, 0);       b.pc += 4;
    *b.c++ = A_STR_POST(3, 4, 4);      b.pc += 4;
    /* exec */
    *b.c++ = A_LDRB(3, 8, 14);         b.pc += 4;
    *b.c++ = A_LDRB(0, 8, 15);         b.pc += 4;
    *b.c++ = A_MOV_LSL(0, 0, 8);       b.pc += 4;
    *b.c++ = A_ORR_REG(3, 3, 0);       b.pc += 4;
    *b.c++ = A_LDRB(0, 8, 16);         b.pc += 4;
    *b.c++ = A_MOV_LSL(0, 0, 16);      b.pc += 4;
    *b.c++ = A_ORR_REG(3, 3, 0);       b.pc += 4;
    *b.c++ = A_LDRB(0, 8, 17);         b.pc += 4;
    *b.c++ = A_MOV_LSL(0, 0, 24);      b.pc += 4;
    *b.c++ = A_ORR_REG(3, 3, 0);       b.pc += 4;
    *b.c++ = A_STR_POST(3, 4, 4);      b.pc += 4;
    /* length */
    *b.c++ = A_LDRB(3, 8, 18);         b.pc += 4;
    *b.c++ = A_LDRB(0, 8, 19);         b.pc += 4;
    *b.c++ = A_MOV_LSL(0, 0, 8);       b.pc += 4;
    *b.c++ = A_ORR_REG(3, 3, 0);       b.pc += 4;
    *b.c++ = A_LDRB(0, 8, 20);         b.pc += 4;
    *b.c++ = A_MOV_LSL(0, 0, 16);      b.pc += 4;
    *b.c++ = A_ORR_REG(3, 3, 0);       b.pc += 4;
    *b.c++ = A_LDRB(0, 8, 21);         b.pc += 4;
    *b.c++ = A_MOV_LSL(0, 0, 24);      b.pc += 4;
    *b.c++ = A_ORR_REG(3, 3, 0);       b.pc += 4;
    *b.c++ = A_STR_POST(3, 4, 4);      b.pc += 4;
    /* attributes */
    *b.c++ = A_LDRB(3, 8, 25);         b.pc += 4;
    *b.c++ = A_STR_POST(3, 4, 4);      b.pc += 4;
    /* type */
    *b.c++ = A_MOV_IMM(7, 0x6D0);      b.pc += 4;
    *b.c++ = A_LDR(3, 7, 0);           b.pc += 4;
    *b.c++ = A_STR_POST(3, 4, 4);      b.pc += 4;

    /* name, capped at 10 characters */
    *b.c++ = A_MOV_REG(9, 8);          b.pc += 4;
    *b.c++ = A_MOV_IMM(11, 0);         b.pc += 4;
    uint32_t adi_name_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4;
    *b.c++ = A_CMP_IMM(11, 10);        b.pc += 4;
    rom_emit_branch(&b, "i_adi_name_end", 0xAA000000u);
    *b.c++ = A_LDRB_POST(0, 9, 1);     b.pc += 4;
    *b.c++ = A_AND_IMM(0, 0, 0x7F);    b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0x0D);       b.pc += 4;
    rom_emit_branch(&b, "i_adi_name_cr", 0x0A000000u);
    *b.c++ = A_CMP_IMM(0, 0);          b.pc += 4;
    rom_emit_branch(&b, "i_adi_name_nul", 0x0A000000u);
    *b.c++ = A_STRB_POST(0, 4, 1);     b.pc += 4;
    *b.c++ = A_ADD_IMM(11, 11, 1);     b.pc += 4;
    *b.c++ = A_B(b.pc, adi_name_pc);     b.pc += 4;
    uint32_t adi_name_end_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "adi_name_end_pc", adi_name_end_pc);
    *b.c++ = A_MOV_IMM(0, 0);          b.pc += 4;
    *b.c++ = A_STRB_POST(0, 4, 1);     b.pc += 4;   /* NUL */
    uint32_t adi_align_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4;
    *b.c++ = A_AND_IMM(0, 4, 3);       b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0);          b.pc += 4;
    rom_emit_branch(&b, "i_adi_aligned", 0x0A000000u);
    *b.c++ = A_MOV_IMM(0, 0);          b.pc += 4;
    *b.c++ = A_STRB_POST(0, 4, 1);     b.pc += 4;
    *b.c++ = A_B(b.pc, adi_align_pc);    b.pc += 4;
    uint32_t adi_aligned_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "adi_aligned_pc", adi_aligned_pc);
    *b.c++ = A_MOV_IMM(7, 0x680);      b.pc += 4;
    *b.c++ = A_STR(4, 7, 0);           b.pc += 4;
    *b.c++ = A_MOV_IMM(7, 0x6A0);      b.pc += 4;
    *b.c++ = A_LDR(6, 7, 0);           b.pc += 4;
    *b.c++ = A_ADD_IMM(6, 6, 1);       b.pc += 4;
    *b.c++ = A_STR(6, 7, 0);           b.pc += 4;
    *b.c++ = A_MOV_IMM(7, 0x6B0);      b.pc += 4;
    *b.c++ = A_LDR(6, 7, 0);           b.pc += 4;
    *b.c++ = A_ADD_IMM(6, 6, 1);       b.pc += 4;
    *b.c++ = A_STR(6, 7, 0);           b.pc += 4;
    *b.c++ = A_MOV_IMM(7, 0x690);      b.pc += 4;
    *b.c++ = A_LDR(5, 7, 0);           b.pc += 4;
    *b.c++ = A_SUB_IMM(5, 5, 1);       b.pc += 4;
    *b.c++ = A_STR(5, 7, 0);           b.pc += 4;
    *b.c++ = A_B(b.pc, adi_loop_pc);     b.pc += 4;

    uint32_t adi_done_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "adi_done_pc", adi_done_pc);
    *b.c++ = A_MOV_IMM(7, 0x690);      b.pc += 4;
    *b.c++ = A_LDR(2, 7, 0);           b.pc += 4;   /* remaining */
    *b.c++ = A_MOV_IMM(7, 0x6A0);      b.pc += 4;
    *b.c++ = A_LDR(3, 7, 0);           b.pc += 4;   /* next index */
    *b.c++ = A_MOV_IMM(7, 0x6B0);      b.pc += 4;
    *b.c++ = A_LDR(4, 7, 0);           b.pc += 4;   /* entries read */
    rom_emit_branch(&b, "i_adi_done_b", 0xEA000000u);
    uint32_t adi_zero_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "adi_zero_pc", adi_zero_pc);
    *b.c++ = A_MOV_IMM(2, 0);          b.pc += 4;
    *b.c++ = A_MOV_IMM(3, 0);          b.pc += 4;
    *b.c++ = A_MOV_IMM(4, 0);          b.pc += 4;
    rom_emit_branch(&b, "i_adi_zero_b", 0xEA000000u);
    uint32_t adi_bad_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "adi_bad_pc", adi_bad_pc);
    *b.c++ = A_MOV_IMM(0, 2);          b.pc += 4;
    *b.c++ = A_MOV_IMM(1, 0x38); b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 20); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, R2_ERR_REASON_OFF & 0xFF0000u); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, R2_ERR_REASON_OFF & 0xFF00u);   b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, R2_ERR_REASON_OFF & 0xFFu);     b.pc += 4;
    *b.c++ = A_BL(b.pc, raise_err_pc);   b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 0);          b.pc += 4;
    rom_emit_branch(&b, "i_adi_bad_b", 0xEA000000u);

    rom_patch_name(&b, "i_adi_bad", "adi_bad_pc");
    rom_patch_name(&b, "i_adi_rd", "adi_zero_pc");
    rom_patch_name(&b, "i_adi_done", "adi_done_pc");
    rom_patch_name(&b, "i_adi_empty", "adi_done_pc");
    rom_patch_name(&b, "i_adi_type_file", "adi_type_pc");
    rom_patch_name(&b, "i_adi_h", "adi_type_pc");
    rom_patch_name(&b, "i_adi_u", "adi_type_pc");
    rom_patch_name(&b, "i_adi_g", "adi_type_pc");
    rom_patch_name(&b, "i_adi_o", "adi_type_pc");
    rom_patch_name(&b, "i_adi_name_end", "adi_name_end_pc");
    rom_patch_name(&b, "i_adi_name_cr", "adi_name_end_pc");
    rom_patch_name(&b, "i_adi_name_nul", "adi_name_end_pc");
    rom_patch_name(&b, "i_adi_aligned", "adi_aligned_pc");

    uint32_t adfs_gbpb_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4;
    *b.c++ = A_CMP_IMM(0, 0);          b.pc += 4;
    *b.c++ = A_BEQ(b.pc, adfs_dir_pc);   b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 1);          b.pc += 4;
    rom_emit_branch(&b, "i_ag_info", 0x0A000000u);
    *b.c++ = A_CMP_IMM(0, 3);          b.pc += 4;
    rom_emit_branch(&b, "i_ag_r3", 0x0A000000u);
    *b.c++ = A_CMP_IMM(0, 4);          b.pc += 4;
    rom_emit_branch(&b, "i_ag_r4", 0x0A000000u);
    rom_emit_branch(&b, "i_ag_bad", 0xEA000000u);
    uint32_t ag_read3_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "ag_read3_pc", ag_read3_pc);
    *b.c++ = A_MOV_REG(10, 4);         b.pc += 4;   /* start offset */
    rom_emit_branch(&b, "i_ag_off", 0xEA000000u);
    uint32_t ag_read4_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "ag_read4_pc", ag_read4_pc);
    *b.c++ = A_SUB_IMM(5, 1, 1);       b.pc += 4;
    *b.c++ = A_MOV_LSL(5, 5, 4);       b.pc += 4;
    *b.c++ = A_ADD_IMM(5, 5, 0x1400u); b.pc += 4;
    *b.c++ = A_LDR(10, 5, 12);         b.pc += 4;   /* current position */
    uint32_t ag_off_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "ag_off_pc", ag_off_pc);
    *b.c++ = A_MOV_REG(11, 1);         b.pc += 4;   /* preserve handle */
    *b.c++ = A_MOV_REG(0, 1);          b.pc += 4;
    *b.c++ = A_MOV_REG(1, 2);          b.pc += 4;
    *b.c++ = A_MOV_REG(2, 3);          b.pc += 4;
    *b.c++ = A_MOV_REG(3, 10);         b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 1);          b.pc += 4;
    rom_emit_branch(&b, "i_ag_low", 0xBA000000u);
    *b.c++ = A_CMP_IMM(0, 5);          b.pc += 4;
    rom_emit_branch(&b, "i_ag_high", 0xAA000000u);
    *b.c++ = A_MOV_REG(4, 2);          b.pc += 4;   /* preserve count */
    *b.c++ = A_MOV_IMM(2, 0x680);      b.pc += 4;
    *b.c++ = A_STR(0, 2, 0);           b.pc += 4;
    *b.c++ = A_MOV_IMM(2, 0x690);      b.pc += 4;
    *b.c++ = A_STR(1, 2, 0);           b.pc += 4;
    *b.c++ = A_MOV_IMM(2, 0x6A0);      b.pc += 4;
    *b.c++ = A_STR(4, 2, 0);           b.pc += 4;
    *b.c++ = A_MOV_IMM(2, 0x6B0);      b.pc += 4;
    *b.c++ = A_STR(3, 2, 0);           b.pc += 4;
    *b.c++ = A_MOV_IMM(2, 0x6C0);      b.pc += 4;
    *b.c++ = A_MOV_IMM(3, 0);          b.pc += 4;
    *b.c++ = A_STR(3, 2, 0);           b.pc += 4;
    *b.c++ = A_SUB_IMM(4, 0, 1);       b.pc += 4;
    *b.c++ = A_MOV_LSL(4, 4, 3);       b.pc += 4;
    *b.c++ = A_ADD_IMM(4, 4, 0x1440u); b.pc += 4;
    *b.c++ = A_LDR(3, 4, 0);           b.pc += 4;
    *b.c++ = A_MOV_IMM(2, 0x6D0);      b.pc += 4;
    *b.c++ = A_STR(3, 2, 0);           b.pc += 4;
    *b.c++ = A_LDR(3, 4, 4);           b.pc += 4;
    *b.c++ = A_MOV_IMM(2, 0x6E0);      b.pc += 4;
    *b.c++ = A_STR(3, 2, 0);           b.pc += 4;
    uint32_t ag_loop = b.pc;
    *b.c++ = A_MOV_IMM(2, 0x6B0);      b.pc += 4;
    *b.c++ = A_LDR(3, 2, 0);           b.pc += 4;
    *b.c++ = A_MOV_IMM(2, 0x6E0);      b.pc += 4;
    *b.c++ = A_LDR(2, 2, 0);           b.pc += 4;
    *b.c++ = A_CMP_R(3, 2);            b.pc += 4;
    rom_emit_branch(&b, "i_ag_done", 0xAA000000u);
    *b.c++ = A_MOV_IMM(2, 0x6A0);      b.pc += 4;
    *b.c++ = A_LDR(1, 2, 0);           b.pc += 4;
    *b.c++ = A_CMP_IMM(1, 0);          b.pc += 4;
    rom_emit_branch(&b, "i_ag_done2", 0x0A000000u);
    *b.c++ = A_MOV_IMM(2, 0x6B0);      b.pc += 4;
    *b.c++ = A_LDR(0, 2, 0);           b.pc += 4;
    *b.c++ = A_LSR_IMM(0, 0, 8);       b.pc += 4;
    *b.c++ = A_MOV_IMM(2, 0x6D0);      b.pc += 4;
    *b.c++ = A_LDR(5, 2, 0);           b.pc += 4;
    *b.c++ = A_ADD_REG(5, 5, 0);       b.pc += 4;
    *b.c++ = A_MOV_IMM(7, 0x37);       b.pc += 4;
    *b.c++ = A_MOV_LSL(7, 7, 8);       b.pc += 4;
    *b.c++ = A_BL(b.pc, adfs_read_pc);   b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0);          b.pc += 4;
    rom_emit_branch(&b, "i_ag_fail", 0x0A000000u);
    *b.c++ = A_MOV_IMM(2, 0x6E0);      b.pc += 4;
    *b.c++ = A_LDR(2, 2, 0);           b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0x6B0);      b.pc += 4;
    *b.c++ = A_LDR(3, 6, 0);           b.pc += 4;
    *b.c++ = A_SUB_REG(2, 2, 3);       b.pc += 4;
    *b.c++ = A_MOV_IMM(6, 0x6A0);      b.pc += 4;
    *b.c++ = A_LDR(1, 6, 0);           b.pc += 4;
    *b.c++ = A_CMP_R(1, 2);            b.pc += 4;
    rom_emit_branch(&b, "i_ag_c1", 0xDA000000u);
    *b.c++ = A_MOV_REG(1, 2);          b.pc += 4;
    uint32_t ag_c1_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "ag_c1_pc", ag_c1_pc);
    *b.c++ = A_AND_IMM(3, 3, 0xFF);    b.pc += 4;
    *b.c++ = A_MOV_IMM(2, 256);        b.pc += 4;
    *b.c++ = A_SUB_REG(2, 2, 3);       b.pc += 4;
    *b.c++ = A_CMP_R(1, 2);            b.pc += 4;
    rom_emit_branch(&b, "i_ag_c2", 0xDA000000u);
    *b.c++ = A_MOV_REG(1, 2);          b.pc += 4;
    uint32_t ag_c2_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "ag_c2_pc", ag_c2_pc);
    *b.c++ = A_MOV_IMM(2, 0x6F0);      b.pc += 4;
    *b.c++ = A_STR(1, 2, 0);           b.pc += 4;
    *b.c++ = A_MOV_IMM(2, 0x6B0);      b.pc += 4;
    *b.c++ = A_LDR(3, 2, 0);           b.pc += 4;
    *b.c++ = A_AND_IMM(3, 3, 0xFF);    b.pc += 4;
    *b.c++ = A_MOV_IMM(5, 0x37);       b.pc += 4;
    *b.c++ = A_MOV_LSL(5, 5, 8);       b.pc += 4;
    *b.c++ = A_ADD_REG(5, 5, 3);       b.pc += 4;
    *b.c++ = A_MOV_IMM(2, 0x690);      b.pc += 4;
    *b.c++ = A_LDR(4, 2, 0);           b.pc += 4;
    *b.c++ = A_MOV_IMM(2, 0x6F0);      b.pc += 4;
    *b.c++ = A_LDR(6, 2, 0);           b.pc += 4;
    uint32_t ag_copy = b.pc;
    *b.c++ = A_LDRB_POST(0, 5, 1);     b.pc += 4;
    *b.c++ = A_STRB_POST(0, 4, 1);     b.pc += 4;
    *b.c++ = A_SUBS_IMM(6, 6, 1);      b.pc += 4;
    *b.c++ = A_BNE(b.pc, ag_copy);       b.pc += 4;
    *b.c++ = A_MOV_IMM(2, 0x690);      b.pc += 4;
    *b.c++ = A_STR(4, 2, 0);           b.pc += 4;
    *b.c++ = A_MOV_IMM(2, 0x6F0);      b.pc += 4;
    *b.c++ = A_LDR(6, 2, 0);           b.pc += 4;
    *b.c++ = A_MOV_IMM(2, 0x6A0);      b.pc += 4;
    *b.c++ = A_LDR(1, 2, 0);           b.pc += 4;
    *b.c++ = A_SUB_REG(1, 1, 6);       b.pc += 4;
    *b.c++ = A_STR(1, 2, 0);           b.pc += 4;
    *b.c++ = A_MOV_IMM(2, 0x6B0);      b.pc += 4;
    *b.c++ = A_LDR(3, 2, 0);           b.pc += 4;
    *b.c++ = A_ADD_REG(3, 3, 6);       b.pc += 4;
    *b.c++ = A_STR(3, 2, 0);           b.pc += 4;
    *b.c++ = A_MOV_IMM(2, 0x6C0);      b.pc += 4;
    *b.c++ = A_LDR(1, 2, 0);           b.pc += 4;
    *b.c++ = A_ADD_REG(1, 1, 6);       b.pc += 4;
    *b.c++ = A_STR(1, 2, 0);           b.pc += 4;
    *b.c++ = A_B(b.pc, ag_loop);         b.pc += 4;
    uint32_t ag_done_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "ag_done_pc", ag_done_pc);
    *b.c++ = A_MOV_IMM(2, 0x680);      b.pc += 4;
    *b.c++ = A_LDR(0, 2, 0);           b.pc += 4;
    *b.c++ = A_SUB_IMM(4, 0, 1);       b.pc += 4;
    *b.c++ = A_MOV_LSL(4, 4, 4);       b.pc += 4;
    *b.c++ = A_ADD_IMM(4, 4, 0x1400u); b.pc += 4;
    *b.c++ = A_MOV_IMM(2, 0x6B0);      b.pc += 4;
    *b.c++ = A_LDR(3, 2, 0);           b.pc += 4;
    *b.c++ = A_STR(3, 4, 12);          b.pc += 4;
    *b.c++ = A_MOV_IMM(2, 0x690);      b.pc += 4;
    *b.c++ = A_LDR(1, 2, 0);           b.pc += 4;
    *b.c++ = A_MOV_IMM(2, 0x6A0);      b.pc += 4;
    *b.c++ = A_LDR(2, 2, 0);           b.pc += 4;
    *b.c++ = A_MOV_IMM(4, 0x6B0);      b.pc += 4;
    *b.c++ = A_LDR(3, 4, 0);           b.pc += 4;
    *b.c++ = A_MOV_IMM(4, 0x700);      b.pc += 4;
    *b.c++ = A_MOV_IMM(5, 0x6C0);      b.pc += 4;
    *b.c++ = A_LDR(5, 5, 0);           b.pc += 4;
    *b.c++ = A_STR(5, 4, 0);           b.pc += 4;
    *b.c++ = A_MOV_REG(4, 3);          b.pc += 4;   /* next offset */
    *b.c++ = A_MOV_REG(3, 2);          b.pc += 4;   /* remaining */
    *b.c++ = A_MOV_REG(2, 1);          b.pc += 4;   /* buffer end */
    *b.c++ = A_MOV_REG(1, 11);         b.pc += 4;   /* handle */
    rom_emit_branch(&b, "i_ag_ok_done", 0xEA000000u);
    uint32_t ag_fail_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "ag_fail_pc", ag_fail_pc);
    *b.c++ = A_MOV_IMM(0, 0);          b.pc += 4;
    rom_emit_branch(&b, "i_ag_fail_done", 0xEA000000u);
    rom_patch_name(&b, "i_ag_info", "adfs_dirinfo_pc");
    rom_patch_name(&b, "i_ag_r3", "ag_read3_pc");
    rom_patch_name(&b, "i_ag_r4", "ag_read4_pc");
    rom_patch_name(&b, "i_ag_bad", "ag_fail_pc");
    rom_patch_name(&b, "i_ag_off", "ag_off_pc");
    uint32_t ag_return_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "ag_return_pc", ag_return_pc);
    *b.c++ = A_ADD_IMM(13, 13, 4);     b.pc += 4;   /* drop saved r4 */
    *b.c++ = A_LDMIA(13, 0x47E0u);     b.pc += 4;   /* restore r5-r10, lr */
    *b.c++ = A_MOVS_PC_R14;            b.pc += 4;
    rom_patch_name(&b, "i_ag_low", "ag_fail_pc");
    rom_patch_name(&b, "i_ag_high", "ag_fail_pc");
    rom_patch_name(&b, "i_ag_done", "ag_done_pc");
    rom_patch_name(&b, "i_ag_done2", "ag_done_pc");
    rom_patch_name(&b, "i_ag_fail", "ag_fail_pc");
    rom_patch_name(&b, "i_ag_c1", "ag_c1_pc");
    rom_patch_name(&b, "i_ag_c2", "ag_c2_pc");

    /* OS_NewLine: return the cursor to column 0 and advance one text row. */
    uint32_t newline_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4;
    *b.c++ = A_MOV_IMM(3, 0x78);      b.pc += 4;
    *b.c++ = A_MOV_LSL(3, 3, 4);      b.pc += 4;
    *b.c++ = A_LDR(0, 3, 8);          b.pc += 4;   /* window left */
    *b.c++ = A_MOV_IMM(4, 0x70);      b.pc += 4;
    *b.c++ = A_STRB(0, 4, 0);         b.pc += 4;
    *b.c++ = A_STR(0, 3, 24);         b.pc += 4;   /* cursor x */
    emit_row_advance(&b.c, &b.pc);
    rom_emit_branch(&b, "i_b_done_newline", 0xEA000000u);

    /* Canonicalise: skip a filing-system prefix and '$.' before the leaf
     * name, so "Resources:$.messages" resolves to "messages". */
    canon_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "canon_pc", canon_pc);
    *b.c++ = A_MOV_REG(1, 0);          b.pc += 4;
    uint32_t canon_scan = b.pc;
    *b.c++ = A_LDRB(2, 1, 0);          b.pc += 4;
    *b.c++ = A_CMP_IMM(2, 0);          b.pc += 4;
    rom_emit_branch(&b, "i_canon_none", 0x0A000000u);
    *b.c++ = A_CMP_IMM(2, 0x3A);       b.pc += 4;
    rom_emit_branch(&b, "i_canon_colon", 0x0A000000u);
    *b.c++ = A_ADD_IMM(1, 1, 1);       b.pc += 4;
    *b.c++ = A_B(b.pc, canon_scan);      b.pc += 4;
    uint32_t canon_colon_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "canon_colon_pc", canon_colon_pc);
    *b.c++ = A_ADD_IMM(1, 1, 1);       b.pc += 4;
    *b.c++ = A_LDRB(2, 1, 0);          b.pc += 4;
    *b.c++ = A_CMP_IMM(2, 0x24);       b.pc += 4;
    rom_emit_branch(&b, "i_canon_dollar", 0x1A000000u);
    *b.c++ = A_ADD_IMM(1, 1, 1);       b.pc += 4;
    uint32_t canon_dollar_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "canon_dollar_pc", canon_dollar_pc);
    *b.c++ = A_LDRB(2, 1, 0);          b.pc += 4;
    *b.c++ = A_CMP_IMM(2, 0x2E);       b.pc += 4;
    rom_emit_branch(&b, "i_canon_dot", 0x1A000000u);
    *b.c++ = A_ADD_IMM(1, 1, 1);       b.pc += 4;
    uint32_t canon_dot_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "canon_dot_pc", canon_dot_pc);
    *b.c++ = A_MOV_REG(0, 1);          b.pc += 4;
    *b.c++ = A_MOV_REG(15, 14);        b.pc += 4;
    uint32_t canon_none_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "canon_none_pc", canon_none_pc);
    *b.c++ = A_MOV_REG(15, 14);        b.pc += 4;

    /* FileSwitch dispatcher: scan the (FS number, reason) operation table. */
    uint32_t fs_dispatch_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "fs_dispatch_pc", fs_dispatch_pc);
    *b.c++ = A_MOV_IMM(4, 0x31C);     b.pc += 4;
    *b.c++ = A_STR(10, 4, 0);         b.pc += 4;   /* last op */
    *b.c++ = A_MOV_IMM(4, 0x318);     b.pc += 4;
    *b.c++ = A_LDR(5, 4, 0);          b.pc += 4;
    *b.c++ = A_ADD_IMM(5, 5, 1);      b.pc += 4;
    *b.c++ = A_STR(5, 4, 0);          b.pc += 4;   /* routed ops */
    *b.c++ = A_MOV_IMM(4, 0x38);      b.pc += 4;
    *b.c++ = A_MOV_LSL(4, 4, 20);     b.pc += 4;
    *b.c++ = A_ADD_IMM(4, 4, R2_FS_TABLE_OFF & 0xFF0000u); b.pc += 4;
    *b.c++ = A_ADD_IMM(4, 4, R2_FS_TABLE_OFF & 0xFF00u);   b.pc += 4;
    *b.c++ = A_ADD_IMM(4, 4, R2_FS_TABLE_OFF & 0xFFu);     b.pc += 4;
    *b.c++ = A_MOV_IMM(5, 15);        b.pc += 4;   /* entries */
    *b.c++ = A_MOV_IMM(6, 0);         b.pc += 4;
    uint32_t fs_scan_loop = b.pc;
    *b.c++ = A_CMP_R(6, 5);           b.pc += 4;
    rom_emit_branch(&b, "i_fs_scan_none", 0xAA000000u);
    *b.c++ = A_MOV_LSL(7, 6, 1);      b.pc += 4;
    *b.c++ = A_ADD_REG(7, 7, 6);      b.pc += 4;
    *b.c++ = A_MOV_LSL(7, 7, 2);      b.pc += 4;   /* index * 12 */
    *b.c++ = A_ADD_REG(7, 7, 4);      b.pc += 4;
    *b.c++ = A_LDR(8, 7, 0);          b.pc += 4;   /* entry FS */
    *b.c++ = A_MOV_IMM(9, 0x324);     b.pc += 4;
    *b.c++ = A_LDR(9, 9, 0);          b.pc += 4;   /* active FS */
    *b.c++ = A_CMP_R(8, 9);           b.pc += 4;
    rom_emit_branch(&b, "i_fs_fs_mismatch", 0x1A000000u);
    *b.c++ = A_LDR(8, 7, 4);          b.pc += 4;   /* entry reason */
    *b.c++ = A_CMP_R(8, 10);          b.pc += 4;
    rom_emit_branch(&b, "i_fs_reason_mismatch", 0x1A000000u);
    *b.c++ = A_MOV_IMM(8, 0x330);     b.pc += 4;
    *b.c++ = A_LDR(9, 8, 0);          b.pc += 4;
    *b.c++ = A_ADD_IMM(9, 9, 1);      b.pc += 4;
    *b.c++ = A_STR(9, 8, 0);          b.pc += 4;   /* FS match count */
    *b.c++ = A_LDR(8, 7, 8);          b.pc += 4;   /* handler */
    *b.c++ = A_MOV_REG(12, 8);        b.pc += 4;   /* ip = handler */
    *b.c++ = A_LDM_NOWB(13, 0x07F0u); b.pc += 4;   /* restore caller r4-r10 */
    *b.c++ = A_MOV_REG(15, 12);       b.pc += 4;
    uint32_t fs_scan_next_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "fs_scan_next_pc", fs_scan_next_pc);
    *b.c++ = A_ADD_IMM(6, 6, 1);      b.pc += 4;
    *b.c++ = A_B(b.pc, fs_scan_loop);   b.pc += 4;
    uint32_t fs_scan_none_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "fs_scan_none_pc", fs_scan_none_pc);
    *b.c++ = A_MOV_IMM(7, 0x334);     b.pc += 4;
    *b.c++ = A_LDR(8, 7, 0);          b.pc += 4;
    *b.c++ = A_ADD_IMM(8, 8, 1);      b.pc += 4;
    *b.c++ = A_STR(8, 7, 0);          b.pc += 4;   /* FS reject count */
    *b.c++ = A_MOV_IMM(0, 0);         b.pc += 4;
    rom_emit_branch(&b, "i_fs_none_done", 0xEA000000u);
    rom_patch_name(&b, "i_fs_scan_none", "fs_scan_none_pc");
    rom_patch_name(&b, "i_fs_fs_mismatch", "fs_scan_next_pc");
    rom_patch_name(&b, "i_fs_reason_mismatch", "fs_scan_next_pc");

    /* OS_Byte 117/118: read/write VDU variables. */
    uint32_t osbyte_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4;
    *b.c++ = A_CMP_IMM(0, 0);          b.pc += 4;
    rom_emit_branch(&b, "i_osb_ver", 0x0A000000u);
    *b.c++ = A_CMP_IMM(0, 128);        b.pc += 4;
    rom_emit_branch(&b, "i_osb_buf", 0x0A000000u);
    *b.c++ = A_CMP_IMM(0, 129);        b.pc += 4;
    rom_emit_branch(&b, "i_osb_get", 0x0A000000u);
    *b.c++ = A_CMP_IMM(0, 124);        b.pc += 4;
    rom_emit_branch(&b, "i_osb_eclr", 0x0A000000u);
    *b.c++ = A_CMP_IMM(0, 125);        b.pc += 4;
    rom_emit_branch(&b, "i_osb_eset", 0x0A000000u);
    *b.c++ = A_CMP_IMM(0, 126);        b.pc += 4;
    rom_emit_branch(&b, "i_osb_eclr2", 0x0A000000u);
    *b.c++ = A_CMP_IMM(0, 229);        b.pc += 4;
    rom_emit_branch(&b, "i_osb_estat", 0x0A000000u);
    *b.c++ = A_CMP_IMM(0, 117);        b.pc += 4;
    rom_emit_branch(&b, "i_osb_read", 0x0A000000u);
    *b.c++ = A_CMP_IMM(0, 118);        b.pc += 4;
    rom_emit_branch(&b, "i_osb_write", 0x0A000000u);
    *b.c++ = A_CMP_IMM(0, 166);        b.pc += 4;
    rom_emit_branch(&b, "i_osb_wl", 0x0A000000u);
    *b.c++ = A_CMP_IMM(0, 167);        b.pc += 4;
    rom_emit_branch(&b, "i_osb_wb", 0x0A000000u);
    *b.c++ = A_CMP_IMM(0, 168);        b.pc += 4;
    rom_emit_branch(&b, "i_osb_wr", 0x0A000000u);
    *b.c++ = A_CMP_IMM(0, 169);        b.pc += 4;
    rom_emit_branch(&b, "i_osb_wt", 0x0A000000u);
    *b.c++ = A_CMP_IMM(0, 121);        b.pc += 4;
    rom_emit_branch(&b, "i_osb_key1", 0x0A000000u);
    *b.c++ = A_CMP_IMM(0, 122);        b.pc += 4;
    rom_emit_branch(&b, "i_osb_key2", 0x0A000000u);
    *b.c++ = A_CMP_IMM(0, 15);         b.pc += 4;
    rom_emit_branch(&b, "i_osb_fl1", 0x0A000000u);
    *b.c++ = A_CMP_IMM(0, 21);         b.pc += 4;
    rom_emit_branch(&b, "i_osb_fl2", 0x0A000000u);
    *b.c++ = A_CMP_IMM(0, 161);        b.pc += 4;
    rom_emit_branch(&b, "i_osb_cr", 0x0A000000u);
    *b.c++ = A_CMP_IMM(0, 162);        b.pc += 4;
    rom_emit_branch(&b, "i_osb_cw", 0x0A000000u);
    *b.c++ = A_CMP_IMM(0, 160);        b.pc += 4;
    rom_emit_branch(&b, "i_osb_pal", 0x0A000000u);
    *b.c++ = A_MOV_IMM(2, 0);          b.pc += 4;
    rom_emit_branch(&b, "i_osb_done0", 0xEA000000u);
    uint32_t osb_read_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "osb_read_pc", osb_read_pc);
    *b.c++ = A_MOV_IMM(3, 0x78);       b.pc += 4;
    *b.c++ = A_MOV_LSL(3, 3, 4);       b.pc += 4;
    *b.c++ = A_MOV_LSL(4, 1, 2);       b.pc += 4;
    *b.c++ = A_ADD_REG(3, 3, 4);       b.pc += 4;
    *b.c++ = A_LDR(2, 3, 0);           b.pc += 4;
    rom_emit_branch(&b, "i_osb_rdone", 0xEA000000u);
    uint32_t osb_write_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "osb_write_pc", osb_write_pc);
    *b.c++ = A_MOV_IMM(3, 0x78);       b.pc += 4;
    *b.c++ = A_MOV_LSL(3, 3, 4);       b.pc += 4;
    *b.c++ = A_MOV_LSL(4, 1, 2);       b.pc += 4;
    *b.c++ = A_ADD_REG(3, 3, 4);       b.pc += 4;
    *b.c++ = A_STR(2, 3, 0);           b.pc += 4;
    *b.c++ = A_CMP_IMM(1, 6);          b.pc += 4;
    rom_emit_branch(&b, "i_osb_x", 0x0A000000u);
    *b.c++ = A_CMP_IMM(1, 7);          b.pc += 4;
    rom_emit_branch(&b, "i_osb_y", 0x0A000000u);
    rom_emit_branch(&b, "i_osb_wdone", 0xEA000000u);
    uint32_t osb_x_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "osb_x_pc", osb_x_pc);
    *b.c++ = A_CMP_IMM(2, 79);         b.pc += 4;
    rom_emit_branch(&b, "i_osb_x_ok", 0xDA000000u);
    *b.c++ = A_MOV_IMM(2, 79);         b.pc += 4;
    uint32_t osb_x_ok_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "osb_x_ok_pc", osb_x_ok_pc);
    *b.c++ = A_MOV_IMM(3, 0x70);       b.pc += 4;
    *b.c++ = A_STRB(2, 3, 0);          b.pc += 4;
    rom_emit_branch(&b, "i_osb_x_done", 0xEA000000u);
    uint32_t osb_y_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "osb_y_pc", osb_y_pc);
    *b.c++ = A_CMP_IMM(2, 31);         b.pc += 4;
    rom_emit_branch(&b, "i_osb_y_ok", 0xDA000000u);
    *b.c++ = A_MOV_IMM(2, 31);         b.pc += 4;
    uint32_t osb_y_ok_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "osb_y_ok_pc", osb_y_ok_pc);
    *b.c++ = A_MOV_LSL(3, 2, 3);       b.pc += 4;
    *b.c++ = A_MOV_IMM(4, 0x74);       b.pc += 4;
    *b.c++ = A_STRB(3, 4, 0);          b.pc += 4;
    rom_emit_branch(&b, "i_osb_ydone", 0xEA000000u);
    uint32_t osb_wl_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "osb_wl_pc", osb_wl_pc);
    *b.c++ = A_MOV_IMM(3, 0x78);       b.pc += 4;
    *b.c++ = A_MOV_LSL(3, 3, 4);       b.pc += 4;
    *b.c++ = A_LDR(2, 3, 8);           b.pc += 4;
    *b.c++ = A_STR(1, 3, 8);           b.pc += 4;
    rom_emit_branch(&b, "i_osb_wl_done", 0xEA000000u);
    uint32_t osb_wb_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "osb_wb_pc", osb_wb_pc);
    *b.c++ = A_MOV_IMM(3, 0x78);       b.pc += 4;
    *b.c++ = A_MOV_LSL(3, 3, 4);       b.pc += 4;
    *b.c++ = A_LDR(2, 3, 12);          b.pc += 4;
    *b.c++ = A_STR(1, 3, 12);          b.pc += 4;
    rom_emit_branch(&b, "i_osb_wb_done", 0xEA000000u);
    uint32_t osb_wr_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "osb_wr_pc", osb_wr_pc);
    *b.c++ = A_MOV_IMM(3, 0x78);       b.pc += 4;
    *b.c++ = A_MOV_LSL(3, 3, 4);       b.pc += 4;
    *b.c++ = A_LDR(2, 3, 16);          b.pc += 4;
    *b.c++ = A_STR(1, 3, 16);          b.pc += 4;
    rom_emit_branch(&b, "i_osb_wr_done", 0xEA000000u);
    uint32_t osb_wt_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "osb_wt_pc", osb_wt_pc);
    *b.c++ = A_MOV_IMM(3, 0x78);       b.pc += 4;
    *b.c++ = A_MOV_LSL(3, 3, 4);       b.pc += 4;
    *b.c++ = A_LDR(2, 3, 20);          b.pc += 4;
    *b.c++ = A_STR(1, 3, 20);          b.pc += 4;
    rom_emit_branch(&b, "i_osb_wt_done", 0xEA000000u);
    uint32_t osb_key_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "osb_key_pc", osb_key_pc);
    *b.c++ = A_BL(b.pc, key_scan_pc); b.pc += 4;
    *b.c++ = A_AND_IMM(1, 1, 0x7F); b.pc += 4;
    *b.c++ = A_MOV_IMM(4, 0x16); b.pc += 4;
    *b.c++ = A_MOV_LSL(4, 4, 8); b.pc += 4;
    *b.c++ = A_ADD_IMM(4, 4, 0xB0); b.pc += 4;
    uint32_t osb_key_loop_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "osb_key_loop_pc", osb_key_loop_pc);
    *b.c++ = A_CMP_IMM(1, 128); b.pc += 4;
    rom_emit_branch(&b, "i_osb_nokey", 0xAA000000u);
    *b.c++ = A_MOV_REG(5, 1); b.pc += 4;
    *b.c++ = A_LSR_IMM(5, 5, 3); b.pc += 4;
    *b.c++ = A_AND_IMM(6, 1, 7); b.pc += 4;
    *b.c++ = A_MOV_IMM(7, 1); b.pc += 4;
    *b.c++ = A_MOV_LSL_REG(7, 7, 6); b.pc += 4;
    *b.c++ = A_ADD_REG(5, 5, 4); b.pc += 4;
    *b.c++ = A_LDRB(0, 5, 0); b.pc += 4;
    *b.c++ = A_TST_REG(0, 7); b.pc += 4;
    rom_emit_branch(&b, "i_osb_key_bne", 0x1A000000u);
    *b.c++ = A_ADD_IMM(1, 1, 1); b.pc += 4;
    rom_emit_branch(&b, "i_osb_key_loop", 0xEA000000u);
    uint32_t osb_key_found_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "osb_key_found_pc", osb_key_found_pc);
    *b.c++ = A_MOV_IMM(2, 0); b.pc += 4;
    rom_emit_branch(&b, "i_osb_key_done", 0xEA000000u);
    uint32_t osb_key_none_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "osb_key_none_pc", osb_key_none_pc);
    *b.c++ = A_MOV_IMM(1, 0xFF); b.pc += 4;
    *b.c++ = A_MOV_IMM(2, 0); b.pc += 4;
    rom_emit_branch(&b, "i_osb_nokey_done", 0xEA000000u);
    uint32_t osb_flush_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "osb_flush_pc", osb_flush_pc);
    *b.c++ = A_MOV_IMM(3, 0x32);       b.pc += 4;
    *b.c++ = A_MOV_LSL(3, 3, 20);      b.pc += 4;
    uint32_t osb_flush_loop = b.pc;
    *b.c++ = A_LDRB(0, 3, 0x20);       b.pc += 4;
    *b.c++ = A_TST_IMM(0, 0x80);       b.pc += 4;
    rom_emit_branch(&b, "i_osb_flush_done", 0x0A000000u);
    *b.c++ = A_LDRB(0, 3, 4);          b.pc += 4;
    *b.c++ = A_B(b.pc, osb_flush_loop);  b.pc += 4;
    uint32_t osb_flush_done_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "osb_flush_done_pc", osb_flush_done_pc);
    *b.c++ = A_MOV_IMM(3, 0x16);       b.pc += 4;
    *b.c++ = A_MOV_LSL(3, 3, 8);       b.pc += 4;
    *b.c++ = A_ADD_IMM(3, 3, 0x80);    b.pc += 4;
    *b.c++ = A_MOV_IMM(0, 0);          b.pc += 4;
    *b.c++ = A_STRB(0, 3, 8);          b.pc += 4;   /* count */
    *b.c++ = A_STRB(0, 3, 0);          b.pc += 4;   /* head */
    *b.c++ = A_STRB(0, 3, 4);          b.pc += 4;   /* tail */
    *b.c++ = A_MOV_IMM(2, 0);          b.pc += 4;
    rom_emit_branch(&b, "i_osb_flush_done2", 0xEA000000u);
    /* OS_Byte 161/162: read/write the CMOS RAM file at 0xD00. */
    uint32_t osb_cr_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "osb_cr_pc", osb_cr_pc);
    *b.c++ = A_MOV_IMM(3, 0xD0);       b.pc += 4;
    *b.c++ = A_MOV_LSL(3, 3, 4);       b.pc += 4;   /* 0xD00 */
    *b.c++ = A_ADD_REG(3, 3, 1);       b.pc += 4;   /* + address */
    *b.c++ = A_LDRB(2, 3, 0);          b.pc += 4;
    rom_emit_branch(&b, "i_osb_cr_done", 0xEA000000u);
    uint32_t osb_cw_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "osb_cw_pc", osb_cw_pc);
    *b.c++ = A_MOV_IMM(3, 0xD0);       b.pc += 4;
    *b.c++ = A_MOV_LSL(3, 3, 4);       b.pc += 4;
    *b.c++ = A_ADD_REG(3, 3, 1);       b.pc += 4;
    *b.c++ = A_STRB(2, 3, 0);          b.pc += 4;
    rom_emit_branch(&b, "i_osb_cw_done", 0xEA000000u);
    /* OS_Byte 160: read/write the logical -> physical palette map. */
    uint32_t osb_pal_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "osb_pal_pc", osb_pal_pc);
    *b.c++ = A_CMP_IMM(1, 16);         b.pc += 4;
    rom_emit_branch(&b, "i_osb_pal_bad", 0xAA000000u);
    *b.c++ = A_MOV_IMM(3, 0x1B);       b.pc += 4;
    *b.c++ = A_MOV_LSL(3, 3, 8);       b.pc += 4;   /* 0x1B00 */
    *b.c++ = A_ADD_IMM(3, 3, 0x80);    b.pc += 4;   /* 0x1B80 */
    *b.c++ = A_ADD_REG(3, 3, 1);       b.pc += 4;
    *b.c++ = A_LDRB(4, 3, 0);          b.pc += 4;   /* old physical */
    *b.c++ = A_CMP_IMM(2, 0);          b.pc += 4;
    rom_emit_branch(&b, "i_osb_pal_read", 0x0A000000u);
    *b.c++ = A_STRB(2, 3, 0);          b.pc += 4;
    uint32_t osb_pal_read_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "osb_pal_read_pc", osb_pal_read_pc);
    *b.c++ = A_MOV_REG(2, 4);          b.pc += 4;
    rom_emit_branch(&b, "i_osb_pal_done", 0xEA000000u);
    uint32_t osb_pal_bad_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "osb_pal_bad_pc", osb_pal_bad_pc);
    *b.c++ = A_MOV_IMM(2, 0);          b.pc += 4;
    rom_patch_name(&b, "i_osb_pal_bad", "osb_pal_bad_pc");
    rom_patch_name(&b, "i_osb_pal_read", "osb_pal_read_pc");
    uint32_t osb_buf_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "osb_buf_pc", osb_buf_pc);
    *b.c++ = A_BL(b.pc, key_scan_pc); b.pc += 4;
    *b.c++ = A_MOV_IMM(3, 0x16); b.pc += 4;
    *b.c++ = A_MOV_LSL(3, 3, 8); b.pc += 4;
    *b.c++ = A_ADD_IMM(3, 3, 0x80); b.pc += 4;
    *b.c++ = A_LDRB(1, 3, 8); b.pc += 4;
    *b.c++ = A_MOV_IMM(2, 0); b.pc += 4;
    rom_emit_branch(&b, "i_osb_buf_done", 0xEA000000u);
    uint32_t osb_get_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "osb_get_pc", osb_get_pc);
    *b.c++ = A_BL(b.pc, key_scan_pc); b.pc += 4;
    *b.c++ = A_MOV_IMM(4, 0x16); b.pc += 4;
    *b.c++ = A_MOV_LSL(4, 4, 8); b.pc += 4;
    *b.c++ = A_ADD_IMM(4, 4, 0xC0); b.pc += 4;
    *b.c++ = A_LDRB(0, 4, 0); b.pc += 4;
    *b.c++ = A_TST_IMM(0, 1); b.pc += 4;
    rom_emit_branch(&b, "i_osb_get_esc", 0x1A000000u);
    *b.c++ = A_MOV_IMM(3, 0x16); b.pc += 4;
    *b.c++ = A_MOV_LSL(3, 3, 8); b.pc += 4;
    *b.c++ = A_ADD_IMM(3, 3, 0x80); b.pc += 4;
    *b.c++ = A_LDRB(0, 3, 8); b.pc += 4;
    *b.c++ = A_CMP_IMM(0, 0); b.pc += 4;
    rom_emit_branch(&b, "i_osb_get_none", 0x0A000000u);
    *b.c++ = A_LDRB(2, 3, 4); b.pc += 4;
    *b.c++ = A_ADD_IMM(4, 3, 0x10); b.pc += 4;
    *b.c++ = A_LDRB_REG(1, 4, 2); b.pc += 4;
    *b.c++ = A_ADD_IMM(2, 2, 1); b.pc += 4;
    *b.c++ = A_AND_IMM(2, 2, 31); b.pc += 4;
    *b.c++ = A_STRB(2, 3, 4); b.pc += 4;
    *b.c++ = A_SUB_IMM(0, 0, 1); b.pc += 4;
    *b.c++ = A_STRB(0, 3, 8); b.pc += 4;
    *b.c++ = A_MOV_IMM(2, 0); b.pc += 4;
    rom_emit_branch(&b, "i_osb_get_done", 0xEA000000u);
    uint32_t osb_get_none_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "osb_get_none_pc", osb_get_none_pc);
    *b.c++ = A_MOV_IMM(1, 0xFF); b.pc += 4;
    *b.c++ = A_MOV_IMM(2, 0xFF); b.pc += 4;
    rom_emit_branch(&b, "i_osb_get_none_done", 0xEA000000u);
    uint32_t osb_eclr_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "osb_eclr_pc", osb_eclr_pc);
    *b.c++ = A_MOV_IMM(1, 0x16); b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 8); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, 0xC0); b.pc += 4;
    *b.c++ = A_LDRB(2, 1, 0); b.pc += 4;
    *b.c++ = A_AND_IMM(2, 2, 0xFE); b.pc += 4;
    *b.c++ = A_STRB(2, 1, 0); b.pc += 4;
    *b.c++ = A_MOV_IMM(2, 0); b.pc += 4;
    rom_emit_branch(&b, "i_osb_eclr_done", 0xEA000000u);
    uint32_t osb_eset_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "osb_eset_pc", osb_eset_pc);
    *b.c++ = A_MOV_IMM(1, 0x16); b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 8); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, 0xC0); b.pc += 4;
    *b.c++ = A_LDRB(2, 1, 0); b.pc += 4;
    *b.c++ = A_ORR_IMM(2, 2, 1); b.pc += 4;
    *b.c++ = A_STRB(2, 1, 0); b.pc += 4;
    *b.c++ = A_MOV_IMM(2, 0); b.pc += 4;
    rom_emit_branch(&b, "i_osb_eset_done", 0xEA000000u);
    uint32_t osb_estat_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "osb_estat_pc", osb_estat_pc);
    *b.c++ = A_MOV_IMM(1, 0x16); b.pc += 4;
    *b.c++ = A_MOV_LSL(1, 1, 8); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, 0xC0); b.pc += 4;
    *b.c++ = A_LDRB(2, 1, 0); b.pc += 4;
    *b.c++ = A_AND_IMM(2, 2, 1); b.pc += 4;
    *b.c++ = A_MOV_REG(1, 2); b.pc += 4;
    *b.c++ = A_MOV_IMM(2, 0); b.pc += 4;
    rom_emit_branch(&b, "i_osb_estat_done", 0xEA000000u);
    uint32_t osb_get_escape_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "osb_get_escape_pc", osb_get_escape_pc);
    *b.c++ = A_MOV_IMM(1, 0x1B); b.pc += 4;
    *b.c++ = A_MOV_IMM(2, 27); b.pc += 4;
    rom_emit_branch(&b, "i_osb_get_esc_done", 0xEA000000u);
    uint32_t osb_done_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "osb_done_pc", osb_done_pc);
    rom_patch_name(&b, "i_osb_pal_done", "osb_done_pc");
    rom_emit_branch(&b, "i_osb_exit", 0xEA000000u);

    /* OS_Byte 0: R1=1 returns machine type 6; R2 is corrupted to zero. */
    uint32_t osb_version_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "osb_version_pc", osb_version_pc);
    *b.c++ = A_CMP_IMM(1, 1);          b.pc += 4;
    rom_emit_branch(&b, "i_osb_v1", 0x1A000000u);
    *b.c++ = A_MOV_IMM(1, 6);          b.pc += 4;
    uint32_t osb_v_done_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "osb_v_done_pc", osb_v_done_pc);
    *b.c++ = A_MOV_IMM(2, 0);          b.pc += 4;
    rom_emit_branch(&b, "i_osb_vret", 0xEA000000u);
    rom_patch_name(&b, "i_osb_read", "osb_read_pc");
    rom_patch_name(&b, "i_osb_write", "osb_write_pc");
    rom_patch_name(&b, "i_osb_buf", "osb_buf_pc");
    rom_patch_name(&b, "i_osb_get", "osb_get_pc");
    rom_patch_name(&b, "i_osb_eclr", "osb_eclr_pc");
    rom_patch_name(&b, "i_osb_eset", "osb_eset_pc");
    rom_patch_name(&b, "i_osb_eclr2", "osb_eclr_pc");
    rom_patch_name(&b, "i_osb_estat", "osb_estat_pc");
    rom_patch_name(&b, "i_osb_eclr_done", "osb_done_pc");
    rom_patch_name(&b, "i_osb_eset_done", "osb_done_pc");
    rom_patch_name(&b, "i_osb_estat_done", "osb_done_pc");
    rom_patch_name(&b, "i_osb_get_esc", "osb_get_escape_pc");
    rom_patch_name(&b, "i_osb_get_esc_done", "osb_done_pc");
    rom_patch_name(&b, "i_osb_buf_done", "osb_done_pc");
    rom_patch_name(&b, "i_osb_get_none", "osb_get_none_pc");
    rom_patch_name(&b, "i_osb_get_done", "osb_done_pc");
    rom_patch_name(&b, "i_osb_get_none_done", "osb_done_pc");
    rom_patch_name(&b, "i_osb_ver", "osb_version_pc");
    rom_patch_name(&b, "i_osb_v1", "osb_v_done_pc");
    rom_patch_value(&b, "i_osb_vret", rom_site_addr(&b, "i_osb_exit"));
    rom_patch_name(&b, "i_osb_done0", "osb_done_pc");
    rom_patch_name(&b, "i_osb_rdone", "osb_done_pc");
    rom_patch_name(&b, "i_osb_wl", "osb_wl_pc");
    rom_patch_name(&b, "i_osb_wb", "osb_wb_pc");
    rom_patch_name(&b, "i_osb_wr", "osb_wr_pc");
    rom_patch_name(&b, "i_osb_wt", "osb_wt_pc");
    rom_patch_name(&b, "i_osb_wl_done", "osb_done_pc");
    rom_patch_name(&b, "i_osb_wb_done", "osb_done_pc");
    rom_patch_name(&b, "i_osb_wr_done", "osb_done_pc");
    rom_patch_name(&b, "i_osb_key1", "osb_key_pc");
    rom_patch_name(&b, "i_osb_key2", "osb_key_pc");
    rom_patch_name(&b, "i_osb_nokey", "osb_key_none_pc");
    rom_patch_name(&b, "i_osb_key_bne", "osb_key_found_pc");
    rom_patch_name(&b, "i_osb_key_loop", "osb_key_loop_pc");
    rom_patch_name(&b, "i_osb_fl1", "osb_flush_pc");
    rom_patch_name(&b, "i_osb_fl2", "osb_flush_pc");
    rom_patch_name(&b, "i_osb_cr", "osb_cr_pc");
    rom_patch_name(&b, "i_osb_pal", "osb_pal_pc");
    rom_patch_name(&b, "i_osb_cw", "osb_cw_pc");
    rom_patch_name(&b, "i_osb_cr_done", "osb_done_pc");
    rom_patch_name(&b, "i_osb_cw_done", "osb_done_pc");
    rom_patch_name(&b, "i_osb_key_done", "osb_done_pc");
    rom_patch_name(&b, "i_osb_nokey_done", "osb_done_pc");
    rom_patch_name(&b, "i_osb_flush_done", "osb_flush_done_pc");
    rom_patch_name(&b, "i_osb_flush_done2", "osb_done_pc");
    rom_patch_name(&b, "i_osb_wt_done", "osb_done_pc");
    rom_patch_name(&b, "i_osb_wdone", "osb_done_pc");
    rom_patch_name(&b, "i_osb_x", "osb_x_pc");
    rom_patch_name(&b, "i_osb_y", "osb_y_pc");
    rom_patch_name(&b, "i_osb_x_ok", "osb_x_ok_pc");
    rom_patch_name(&b, "i_osb_x_done", "osb_done_pc");
    rom_patch_name(&b, "i_osb_y_ok", "osb_y_ok_pc");
    rom_patch_name(&b, "i_osb_ydone", "osb_done_pc");

    /* OS_Word 0: read a VDU variable into [R1+4]. */
    uint32_t osword_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4;
    *b.c++ = A_CMP_IMM(0, 0);          b.pc += 4;
    rom_emit_branch(&b, "i_osw_zero", 0x0A000000u);
    *b.c++ = A_CMP_IMM(0, 14);         b.pc += 4;
    rom_emit_branch(&b, "i_osw_rt", 0x0A000000u);
    *b.c++ = A_CMP_IMM(0, 15);         b.pc += 4;
    rom_emit_branch(&b, "i_osw_wt", 0x0A000000u);
    rom_emit_branch(&b, "i_osw_done0", 0xEA000000u);
    uint32_t osw_zero_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "osw_zero_pc", osw_zero_pc);
    *b.c++ = A_LDR(2, 1, 0);           b.pc += 4;
    *b.c++ = A_MOV_IMM(3, 0x78);       b.pc += 4;
    *b.c++ = A_MOV_LSL(3, 3, 4);       b.pc += 4;
    *b.c++ = A_MOV_LSL(4, 2, 2);       b.pc += 4;
    *b.c++ = A_ADD_REG(3, 3, 4);       b.pc += 4;
    *b.c++ = A_LDR(2, 3, 0);           b.pc += 4;
    *b.c++ = A_STR(2, 1, 4);           b.pc += 4;
    rom_emit_branch(&b, "i_osw_zero_done", 0xEA000000u);
    uint32_t osw_rt_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "osw_rt_pc", osw_rt_pc);
    *b.c++ = A_MOV_IMM(3, 0xC0);       b.pc += 4;
    *b.c++ = A_MOV_LSL(3, 3, 4);       b.pc += 4;   /* 0xC00 */
    *b.c++ = A_LDR(2, 3, 0);           b.pc += 4;   /* base low */
    *b.c++ = A_LDRB(5, 3, 4);          b.pc += 4;   /* base high */
    *b.c++ = A_MOV_IMM(4, 0x3a0);      b.pc += 4;
    *b.c++ = A_LDR(4, 4, 0);           b.pc += 4;   /* centisecond ticks */
    *b.c++ = A_ADDS_REG(2, 2, 4);      b.pc += 4;   /* low, set carry */
    *b.c++ = A_ADC_IMM0(5, 5);         b.pc += 4;   /* propagate into high */
    *b.c++ = A_STR(2, 1, 0);           b.pc += 4;
    *b.c++ = A_STRB(5, 1, 4);          b.pc += 4;
    rom_emit_branch(&b, "i_osw_rt_done", 0xEA000000u);
    uint32_t osw_wt_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "osw_wt_pc", osw_wt_pc);
    *b.c++ = A_MOV_IMM(3, 0xC0);       b.pc += 4;
    *b.c++ = A_MOV_LSL(3, 3, 4);       b.pc += 4;
    *b.c++ = A_LDR(2, 1, 0);           b.pc += 4;
    *b.c++ = A_STR(2, 3, 0);           b.pc += 4;
    *b.c++ = A_LDRB(2, 1, 4);          b.pc += 4;
    *b.c++ = A_STRB(2, 3, 4);          b.pc += 4;
    rom_emit_branch(&b, "i_osw_wt_done", 0xEA000000u);
    uint32_t osw_done_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "osw_done_pc", osw_done_pc);
    rom_emit_branch(&b, "i_osw_exit", 0xEA000000u);
    rom_patch_name(&b, "i_osw_zero", "osw_zero_pc");
    rom_patch_name(&b, "i_osw_rt", "osw_rt_pc");
    rom_patch_name(&b, "i_osw_wt", "osw_wt_pc");
    rom_patch_name(&b, "i_osw_zero_done", "osw_done_pc");
    rom_patch_name(&b, "i_osw_rt_done", "osw_done_pc");
    rom_patch_name(&b, "i_osw_wt_done", "osw_done_pc");
    rom_patch_name(&b, "i_osw_done0", "osw_done_pc");

    /* OS_ReadVduVariables: R0 = list of variables (-1 terminated), R1 = out. */
    uint32_t readvdu_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4;
    *b.c++ = A_MOV_IMM(3, 0x78);       b.pc += 4;
    *b.c++ = A_MOV_LSL(3, 3, 4);       b.pc += 4;
    uint32_t vdu_list_loop = b.pc;
    *b.c++ = A_LDR_POST(2, 0, 4);      b.pc += 4;
    *b.c++ = A_CMN_IMM(2, 1);          b.pc += 4;
    rom_emit_branch(&b, "i_rv_done", 0x0A000000u);
    *b.c++ = A_MOV_LSL(4, 2, 2);       b.pc += 4;
    *b.c++ = A_ADD_REG(4, 3, 4);       b.pc += 4;
    *b.c++ = A_LDR(4, 4, 0);           b.pc += 4;
    *b.c++ = A_STR_POST(4, 1, 4);      b.pc += 4;
    *b.c++ = A_B(b.pc, vdu_list_loop);   b.pc += 4;
    uint32_t rv_done_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "rv_done_pc", rv_done_pc);
    rom_emit_branch(&b, "i_rv_exit", 0xEA000000u);
    rom_patch_name(&b, "i_rv_done", "rv_done_pc");

    uint32_t done_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "done_pc", done_pc);
    *b.c++ = A_LDMIA(13, 0x47F0u);    b.pc += 4;
    *b.c++ = A_MOVS_PC_R14;           b.pc += 4;
    rom_patch_name(&b, "i_osb_exit", "done_pc");
    rom_patch_name(&b, "i_osw_exit", "done_pc");
    rom_patch_name(&b, "i_rv_exit", "done_pc");
    rom_patch_name(&b, "i_find_canon", "canon_pc");
    rom_patch_name(&b, "i_fileinfo_canon", "canon_pc");
    rom_patch_name(&b, "i_canon_none", "canon_none_pc");
    rom_patch_name(&b, "i_canon_colon", "canon_colon_pc");
    rom_patch_name(&b, "i_canon_dollar", "canon_dollar_pc");
    rom_patch_name(&b, "i_canon_dot", "canon_dot_pc");
    rom_patch_name(&b, "i_fsc_select", "fsc_select_pc");
    rom_patch_name(&b, "i_fsc_deselect", "fsc_deselect_pc");
    rom_patch_name(&b, "i_fsc_readname", "fsc_readname_pc");
    rom_patch_name(&b, "i_fsc_done", "done_pc");
    rom_patch_name(&b, "i_fsc_free", "fsc_free_pc");
    rom_patch_name(&b, "i_fsc_free_done", "done_pc");
    rom_patch_name(&b, "i_gbpb_csdone", "done_pc");
    rom_patch_name(&b, "i_fsc_sel_no", "fsc_sel_none_pc");
    rom_patch_name(&b, "i_fsc_sel_end", "fsc_sel_end_pc");
    rom_patch_name(&b, "i_fsc_sel_next", "fsc_sel_next_pc");
    rom_patch_name(&b, "i_fsc_sel_end2", "fsc_sel_next_pc");
    rom_patch_name(&b, "i_fsc_sel_ok", "done_pc");
    rom_patch_name(&b, "i_fsc_sel_fail", "done_pc");
    rom_patch_name(&b, "i_fsc_deselect_done", "done_pc");
    rom_patch_name(&b, "i_fsc_add", "fsc_add_pc");
    rom_patch_name(&b, "i_fsc_remove", "fsc_remove_pc");
    rom_patch_name(&b, "i_fsc_add_full", "fsc_add_fail_pc");
    rom_patch_name(&b, "i_fsc_add_ok", "done_pc");
    rom_patch_name(&b, "i_fsc_add_fail", "done_pc");
    rom_patch_name(&b, "i_fsc_rem_fail0", "fsc_rem_fail_pc");
    rom_patch_name(&b, "i_fsc_rem_found", "fsc_rem_found_pc");
    rom_patch_name(&b, "i_fsc_rem_last", "fsc_rem_done_pc");
    rom_patch_name(&b, "i_fsc_rem_ok", "done_pc");
    rom_patch_name(&b, "i_fsc_rem_fail", "done_pc");
    rom_patch_name(&b, "i_fsc_rn_none0", "fsc_rn_none_pc");
    rom_patch_name(&b, "i_fsc_rn_none1", "fsc_rn_none_pc");
    rom_patch_name(&b, "i_fsc_rn_found", "fsc_rn_found_pc");
    rom_patch_name(&b, "i_fsc_rn_ok", "done_pc");
    rom_patch_name(&b, "i_fsc_rn_none_done", "done_pc");
    rom_patch_name(&b, "i_gbpb_done", "gbpb_return_pc");
    rom_patch_name(&b, "i_find_finish", "done_pc");
    rom_patch_name(&b, "i_find_epilogue", "done_pc");
    rom_patch_name(&b, "i_fileinfo_epilogue", "done_pc");
    rom_patch_name(&b, "i_bget_finish", "done_pc");
    rom_patch_name(&b, "i_b_done_writec", "done_pc");
    rom_patch_name(&b, "i_b_writes_done", "done_pc");
    rom_patch_name(&b, "i_b_done_newline", "done_pc");
    rom_patch_name(&b, "i_find_done", "done_pc");
    rom_patch_name(&b, "i_bget_done", "done_pc");
    rom_patch_name(&b, "i_cli_finish", "done_pc");
    rom_patch_name(&b, "i_esc_0", "cli_no_special_pc");
    rom_patch_name(&b, "i_esc_1", "cli_no_special_pc");
    rom_patch_name(&b, "i_esc_2", "cli_no_special_pc");
    rom_patch_name(&b, "i_esc_sp", "cli_no_special_pc");
    rom_patch_name(&b, "i_esc_sk", "esc_word");
    rom_patch_name(&b, "i_esc_o", "cli_no_special_pc");
    rom_patch_name(&b, "i_esc_on", "esc_on_pc");
    rom_patch_name(&b, "i_esc_of1", "cli_no_special_pc");
    rom_patch_name(&b, "i_esc_of2", "cli_no_special_pc");
    rom_patch_name(&b, "i_esc_done", "done_pc");
    rom_patch_name(&b, "i_esc_ok", "done_pc");
    rom_patch_name(&b, "i_esc_fail", "cli_no_special_pc");
    rom_patch_name(&b, "ifx_fx_done_268", "done_pc");
    rom_patch_name(&b, "ifx_fx_nospec_272", "cli_try_esc_pc");
    rom_patch_name(&b, "i_cli_rnm_0", "cli_try_cdir_pc");
    rom_patch_name(&b, "i_cli_rnm_1", "cli_try_cdir_pc");
    rom_patch_name(&b, "i_cli_rnm_2", "cli_try_cdir_pc");
    rom_patch_name(&b, "i_cli_rnm_3", "cli_try_cdir_pc");
    rom_patch_name(&b, "i_cli_rnm_4", "cli_try_cdir_pc");
    rom_patch_name(&b, "i_cli_rnm_5", "cli_try_cdir_pc");
    rom_patch_name(&b, "i_cli_rnm_sp", "cli_try_cdir_pc");
    rom_patch_name(&b, "i_cli_rnm_s1", "cli_rnm_old");
    rom_patch_name(&b, "i_cli_rnm_c1n", "cli_rnm_c1e");
    rom_patch_name(&b, "i_cli_rnm_c1s", "cli_rnm_c1e");
    rom_patch_name(&b, "i_cli_rnm_c1f", "cli_try_cdir_pc");
    rom_patch_name(&b, "i_cli_rnm_nonew", "cli_try_cdir_pc");
    rom_patch_name(&b, "i_cli_rnm_s2e", "cli_try_cdir_pc");
    rom_patch_name(&b, "i_cli_rnm_s2s", "cli_rnm_new");
    rom_patch_name(&b, "i_cli_rnm_c2n", "cli_rnm_c2e");
    rom_patch_name(&b, "i_cli_rnm_c2s", "cli_rnm_c2e");
    rom_patch_name(&b, "i_cli_rnm_c2f", "cli_try_cdir_pc");
    rom_patch_name(&b, "i_cli_rnm_call", "adfs_rename_pc");
    rom_patch_name(&b, "i_cli_rnm_done", "done_pc");
    rom_patch_name(&b, "i_cli_cdir_0", "cli_try_rmv_pc");
    rom_patch_name(&b, "i_cli_cdir_1", "cli_try_rmv_pc");
    rom_patch_name(&b, "i_cli_cdir_2", "cli_try_rmv_pc");
    rom_patch_name(&b, "i_cli_cdir_3", "cli_try_rmv_pc");
    rom_patch_name(&b, "i_cli_cdir_sp", "cli_try_rmv_pc");
    rom_patch_name(&b, "i_cli_cdir_s", "cli_cdir_cp");
    rom_patch_name(&b, "i_cli_cdir_cpn", "cli_cdir_cpe");
    rom_patch_name(&b, "i_cli_cdir_cps", "cli_cdir_cpe");
    rom_patch_name(&b, "i_cli_cdir_cpf", "cli_try_rmv_pc");
    rom_patch_name(&b, "i_cli_cdir_empty", "cli_try_rmv_pc");
    rom_patch_name(&b, "i_cli_cdir_call", "adfs_mkdir_pc");
    rom_patch_name(&b, "i_cli_cdir_done", "done_pc");
    rom_patch_name(&b, "i_cli_rmv_0", "cli_try_fx_pc");
    rom_patch_name(&b, "i_cli_rmv_1", "cli_try_fx_pc");
    rom_patch_name(&b, "i_cli_rmv_2", "cli_try_fx_pc");
    rom_patch_name(&b, "i_cli_rmv_3", "cli_try_fx_pc");
    rom_patch_name(&b, "i_cli_rmv_4", "cli_try_fx_pc");
    rom_patch_name(&b, "i_cli_rmv_5", "cli_try_fx_pc");
    rom_patch_name(&b, "i_cli_rmv_sp", "cli_try_fx_pc");
    rom_patch_name(&b, "i_cli_rmv_s", "cli_rmv_cp");
    rom_patch_name(&b, "i_cli_rmv_cpn", "cli_rmv_cpe");
    rom_patch_name(&b, "i_cli_rmv_cps", "cli_rmv_cpe");
    rom_patch_name(&b, "i_cli_rmv_cpf", "cli_try_fx_pc");
    rom_patch_name(&b, "i_cli_rmv_empty", "cli_try_fx_pc");
    rom_patch_name(&b, "i_cli_rmv_call", "adfs_delete_pc");
    rom_patch_name(&b, "i_cli_rmv_done", "done_pc");
    rom_patch_name(&b, "i_rsi_reason", "rsi_zero_pc");
    rom_patch_name(&b, "i_rsi_bad", "rsi_zero_pc");
    rom_patch_name(&b, "i_rsi_ret", "done_pc");
    rom_patch_name(&b, "i_rsi_ret2", "done_pc");
    rom_patch_name(&b, "i_swi_readc", "readc_pc");
    rom_patch_name(&b, "i_swi_readesc", "readesc_pc");
    rom_patch_name(&b, "i_readesc_done", "done_pc");
    rom_patch_name(&b, "i_kb_feed_0", "key_feed_pc");
    rom_patch_name(&b, "i_kb_feed_1", "key_feed_pc");
    rom_patch_name(&b, "i_kb_feed_2", "key_feed_pc");
    rom_patch_name(&b, "i_kb_feed_3", "key_feed_pc");
    rom_patch_name(&b, "i_kb_feed_4", "key_feed_pc");
    rom_patch_name(&b, "i_kb_feed_5", "key_feed_pc");
    rom_patch_name(&b, "i_kb_feed_6", "key_feed_pc");
    rom_patch_name(&b, "i_kb_feed_7", "key_feed_pc");
    rom_patch_name(&b, "i_kb_feed_8", "key_feed_pc");
    rom_patch_name(&b, "i_kb_feed_9", "key_feed_pc");
    rom_patch_name(&b, "i_kb_feed_10", "key_feed_pc");
    rom_patch_name(&b, "i_kb_feed_11", "key_feed_pc");
    rom_patch_name(&b, "i_kb_feed_12", "key_feed_pc");
    rom_patch_name(&b, "i_kb_feed_13", "key_feed_pc");
    rom_patch_name(&b, "i_rc_none", "rc_none_pc");
    rom_patch_name(&b, "i_rc_done", "done_pc");
    rom_patch_name(&b, "i_swi_notwi", "swi_wi_ok_pc");
    rom_patch_name(&b, "i_swi_notwi2", "swi_wi_ok_pc");
    rom_patch_name(&b, "i_swi_wid", "done_pc");
    rom_patch_name(&b, "i_rn_ret", "done_pc");
    rom_patch_name(&b, "i_cli_t1", "cli_try_map_pc");
    rom_patch_name(&b, "i_cli_t2", "cli_try_map_pc");
    rom_patch_name(&b, "i_cli_t3", "cli_try_map_pc");
    rom_patch_name(&b, "i_cli_t4", "cli_try_map_pc");
    rom_patch_name(&b, "i_cli_t5", "cli_free_pc");
    rom_patch_name(&b, "i_cli_t6", "cli_free_pc");
    rom_patch_name(&b, "i_cli_t7", "cli_try_map_pc");
    rom_patch_name(&b, "i_cli_t8", "done_pc");
    rom_patch_name(&b, "i_cli_t9", "cli_try_ex_pc");
    rom_patch_name(&b, "i_cli_t10", "cli_try_ex_pc");
    rom_patch_name(&b, "i_cli_t11", "cli_try_ex_pc");
    rom_patch_name(&b, "i_cli_t12", "cli_map_pc");
    rom_patch_name(&b, "i_cli_t13", "cli_map_pc");
    rom_patch_name(&b, "i_cli_t14", "cli_no_special_pc");
    rom_patch_name(&b, "i_cli_t15", "done_pc");
    rom_patch_name(&b, "i_cli_e1", "cli_try_rename_pc");
    rom_patch_name(&b, "i_cli_e2", "cli_try_rename_pc");
    rom_patch_name(&b, "i_cli_e3", "cli_map_pc");
    rom_patch_name(&b, "i_cli_e4", "cli_map_pc");
    rom_patch_name(&b, "i_cli_e5", "cli_try_rename_pc");
    rom_patch_name(&b, "i_cli_not_done", "done_pc");
    rom_patch_name(&b, "i_fileinfo_finish", "done_pc");
    rom_patch_name(&b, "i_fileinfo_done", "done_pc");
    rom_patch_name(&b, "i_args_extent", "args_extent_pc");
    rom_patch_name(&b, "i_args_ptr", "args_ptr_pc");
    rom_patch_name(&b, "i_args_set", "args_set_pc");
    rom_patch_name(&b, "i_args_done2", "done_pc");
    rom_patch_name(&b, "i_args_done3", "done_pc");
    rom_patch_name(&b, "i_args_done4", "done_pc");
    rom_patch_name(&b, "i_args_bad0", "args_bad_pc");
    rom_patch_name(&b, "i_args_bad1", "args_bad_pc");
    rom_patch_name(&b, "i_args_bad", "args_bad_pc");
    rom_patch_name(&b, "i_args_bad_done", "done_pc");
    rom_patch_name(&b, "i_gbpb_none_done", "gbpb_return_pc");
    rom_patch_name(&b, "i_gbpb_bad_done", "done_pc");
    rom_patch_name(&b, "i_dir_done_branch", "done_pc");
    rom_patch_name(&b, "i_swi_fs", "fs_dispatch_pc");
    rom_patch_name(&b, "i_swi_unknown_done", "done_pc");
    rom_patch_name(&b, "i_mod_done", "done_pc");
    rom_patch_name(&b, "i_mod_ok", "done_pc");
    rom_patch_name(&b, "i_mod_fail", "done_pc");
    rom_patch_name(&b, "i_mod_free_done", "done_pc");
    rom_patch_name(&b, "i_tick_done", "done_pc");
    rom_patch_name(&b, "i_generr_done", "done_pc");
    rom_patch_name(&b, "i_af_ok_done", "done_pc");
    rom_patch_name(&b, "i_af_fail_done", "done_pc");
    rom_patch_name(&b, "i_ab_done", "done_pc");
    rom_patch_name(&b, "i_ab_eof_done", "done_pc");
    rom_patch_name(&b, "i_afl_ok", "done_pc");
    rom_patch_name(&b, "i_afl_fail_done", "done_pc");
    rom_patch_name(&b, "i_ag_ok_done", "ag_return_pc");
    rom_patch_name(&b, "i_adi_done_b", "gbpb_return_pc");
    rom_patch_name(&b, "i_adi_zero_b", "done_pc");
    rom_patch_name(&b, "i_adi_bad_b", "done_pc");
    rom_patch_name(&b, "i_ag_fail_done", "done_pc");
    rom_patch_name(&b, "i_adfsd_done", "done_pc");
    rom_patch_name(&b, "i_adfsd_bad_done", "done_pc");
    rom_patch_name(&b, "i_bput_done", "done_pc");
    rom_patch_name(&b, "i_bput_bad_done", "done_pc");
    rom_patch_name(&b, "i_fs_none_done", "done_pc");
    rom_patch_name(&b, "i_ram_canon", "canon_pc");
    rom_patch_name(&b, "i_ram_ok", "done_pc");
    rom_patch_name(&b, "i_ram_none_done", "done_pc");
    rom_patch_name(&b, "i_ram_meta_done", "done_pc");
    rom_patch_name(&b, "i_ram_save_done", "done_pc");
    rom_patch_name(&b, "i_ram_delete_done", "done_pc");
    rom_patch_name(&b, "i_wn_finish", "done_pc");
    rom_patch_name(&b, "i_rv_ok", "done_pc");
    rom_patch_name(&b, "i_rv_none_done", "done_pc");
    rom_patch_name(&b, "i_sv_ok", "done_pc");
    rom_patch_name(&b, "i_sv_full", "done_pc");
    rom_patch_name(&b, "i_sv_full_done", "done_pc");

    /* IRQ handler: count the interrupt, ack timer 0 and leave IRQ A masked.
     * It is called as a subroutine from Stage 5, so MOVS b.pc,r14 returns to
     * the caller; the copied IRQ vector still points here for completeness. */
    uint32_t irq_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "irq_pc", irq_pc);
    *b.c++ = A_MOV_IMM(2, 0x3a0); b.pc += 4;
    *b.c++ = A_LDR(1, 2, 0); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, 1); b.pc += 4;
    *b.c++ = A_STR(1, 2, 0); b.pc += 4;   /* monotonic ticks */
    *b.c++ = A_MOV_IMM(2, 0x5c); b.pc += 4;
    *b.c++ = A_LDR(1, 2, 0); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, 1); b.pc += 4;
    *b.c++ = A_STR(1, 2, 0); b.pc += 4;
    *b.c++ = A_MOV_IMM(12, R2_IOC_BASE); b.pc += 4;
    *b.c++ = A_LDRB(1, 12, 0x24); b.pc += 4;             /* IRQ request B */
    *b.c++ = A_TST_IMM(1, 0x80); b.pc += 4;              /* KART Rx full */
    rom_emit_branch(&b, "i_irq_timer", 0x0A000000u);
    *b.c++ = A_LDRB(0, 12, 4); b.pc += 4;                /* KART data */
    *b.c++ = A_MOV_IMM(2, 0xB80); b.pc += 4;
    *b.c++ = A_STR(0, 2, 0); b.pc += 4;                  /* key byte */
    *b.c++ = A_MOV_IMM(2, 0xB90); b.pc += 4;
    *b.c++ = A_LDR(1, 2, 0); b.pc += 4;
    *b.c++ = A_ADD_IMM(1, 1, 1); b.pc += 4;
    *b.c++ = A_STR(1, 2, 0); b.pc += 4;                  /* KART IRQ count */
    *b.c++ = A_STMDB(13, 0x4000u); b.pc += 4;           /* preserve handler lr */
    *b.c++ = A_BL(b.pc, key_feed_pc); b.pc += 4;           /* translate and buffer */
    *b.c++ = A_LDMIA(13, 0x4000u); b.pc += 4;
    uint32_t irq_timer_pc = ROM_BASE_ADDR + (uint32_t)(b.c - rom) * 4; rom_sym_set(&b, "irq_timer_pc", irq_timer_pc);
    rom_patch_name(&b, "i_irq_timer", "irq_timer_pc");
    *b.c++ = A_MOV_IMM(1, 0x20); b.pc += 4;
    *b.c++ = A_STRB(1, 12, 0x14); b.pc += 4;             /* ack IRQ A timer 0 */
    *b.c++ = A_MOV_IMM(1, 0); b.pc += 4;
    *b.c++ = A_STRB(1, 12, 0x18); b.pc += 4;             /* disable IRQ A */
    *b.c++ = A_MOVS_PC_R14; b.pc += 4;

    rom_patch_raw(&b, "i_s5_psr_lit", ((usr_pc - 4) & 0x03FFFFFCu) | (3u << 26)); /* I/F set, USR */
    rom_patch_raw(&b, "i_vec08_lit", A_B(0x08u, swi_pc));
    rom_patch_raw(&b, "i_vec0c_lit", A_B(0x0cu, swi_pc));
    rom_patch_raw(&b, "i_vec18_lit", A_B(0x18u, irq_pc));
    rom_patch_raw(&b, "i_vec1c_lit", A_B(0x1cu, irq_pc));

    /* The vector table is copied to logical RAM by Stage 2.  Patch its SWI
     * and IRQ slots here so the copy installs the Stage 5 handlers. */
    /* SOPHIE's ARM26 model uses SWI=0x08 and IRQ=0x18; real ARM/Arculator
     * use SWI=0x0c and IRQ=0x1c.  Populate both pairs so the same ROM boots
     * in either emulator. */
    rom[2] = A_B(0x00000008u, swi_pc);
    rom[3] = A_B(0x0000000cu, swi_pc);
    rom[6] = A_B(0x00000018u, irq_pc);
    rom[7] = A_B(0x0000001cu, irq_pc);
    rom_patch_name(&b, "i_irq_call", "irq_pc");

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
            { 31, 0xFF, readvdu_pc },{ 88, 0xFF, readsysinfo_pc },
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
            { 3, 0, adfs_file_pc },{ 3, 1, args_pc },
            { 3, 2, adfs_find_pc },
            { 3, 3, adfs_bget_pc },{ 3, 4, adfs_gbpb_pc },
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
    rom_resolve_fixups(&b);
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
