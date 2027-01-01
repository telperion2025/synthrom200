/*
 * mksynthrom.c - generate the synthetic (clean-room) RISC OS 2.00-compatible
 * boot ROM image for synthrom200.
 *
 * The image is a 512 KB (0x80000 byte) file built by build_rom200_boot():
 * hand-encoded ARM vectors and fault handlers, RAM sizing and MEMC paging,
 * VIDC/IOC setup, the keyboard protocol, a console and a supervisor command
 * line, written from public documentation (see NOTICE).  Arculator is the
 * reference emulator; see scripts/arculator-test.sh.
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
static uint32_t A_BGT(uint32_t pc, uint32_t target) { return enc_branch(0xCA000000u, pc, target); }
static uint32_t A_BEQ(uint32_t pc, uint32_t target) { return enc_branch(0x0A000000u, pc, target); }
static uint32_t A_STR(int rd, int rn, uint32_t off)  { return 0xE5800000u | ((uint32_t)rn << 16) | ((uint32_t)rd << 12) | enc_off12(off, "STR"); }
static uint32_t A_LDR(int rd, int rn, uint32_t off)  { return 0xE5900000u | ((uint32_t)rn << 16) | ((uint32_t)rd << 12) | enc_off12(off, "LDR"); }
static uint32_t A_STRB(int rd, int rn, uint32_t off) { return 0xE5C00000u | ((uint32_t)rn << 16) | ((uint32_t)rd << 12) | enc_off12(off, "STRB"); }
static uint32_t A_LDRB(int rd, int rn, uint32_t off) { return 0xE5D00000u | ((uint32_t)rn << 16) | ((uint32_t)rd << 12) | enc_off12(off, "LDRB"); }
static uint32_t A_LDRB_REG(int rd, int rn, int rm) { return 0xE7D00000u | ((uint32_t)rn << 16) | ((uint32_t)rd << 12) | (uint32_t)rm; }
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
/* ARM2: MUL Rd,Rm,Rs is unpredictable when Rd == Rm.  Multiplication is
 * commutative, so swap Rm/Rs when that avoids the clash; fail the build if
 * it cannot be avoided (Rd == Rm == Rs). */
static uint32_t A_MUL(int rd, int rm, int rs)
{
    if (rd == rm) { int t = rm; rm = rs; rs = t; }
    if (rd == rm) enc_fail("MUL Rd==Rm (ARM2 restriction)", (uint64_t)rd, (uint64_t)rs);
    return 0xE0000090u | ((uint32_t)rd << 16) | ((uint32_t)rs << 8) | (uint32_t)rm;
}
static uint32_t A_SUB_REG(int rd, int rn, int rm)    { return 0xE0400000u | ((uint32_t)rn << 16) | ((uint32_t)rd << 12) | (uint32_t)rm; }
static uint32_t A_ADDS_REG(int rd, int rn, int rm)   { return 0xE0900000u | ((uint32_t)rn << 16) | ((uint32_t)rd << 12) | (uint32_t)rm; }
static uint32_t A_ADC_IMM0(int rd, int rn)           { return 0xE2A00000u | ((uint32_t)rn << 16) | ((uint32_t)rd << 12); }
static uint32_t A_CMP_IMM(int rn, uint32_t imm)      { return 0xE3500000u | ((uint32_t)rn << 16) | A_IMM12(imm); }
static uint32_t A_SWI(uint32_t number)               { return 0xEF000000u | (number & 0x00FFFFFFu); }
static uint32_t A_BL(uint32_t pc, uint32_t target)   { return 0xEB000000u | (((target - (pc + 8)) >> 2) & 0x00FFFFFFu); }

static uint32_t A_BIC_IMM(int rd, int rn, uint32_t imm) { return 0xE3C00000u | ((uint32_t)rn << 16) | ((uint32_t)rd << 12) | A_IMM12(imm); }

#define A_MOVS_PC_R14 0xE1B0F00Eu

/* RISC OS 2 SWI numbers (Programmer's Reference Manual). */
enum {
    OS_WriteC = 0x00, OS_WriteS = 0x01, OS_Write0 = 0x02, OS_NewLine = 0x03,
    OS_ReadC = 0x04, OS_CLI = 0x05, OS_Byte = 0x06, OS_Word = 0x07,
    OS_File = 0x08, OS_Args = 0x09, OS_BGet = 0x0A, OS_BPut = 0x0B,
    OS_GBPB = 0x0C, OS_Find = 0x0D, OS_ReadLine = 0x0E, OS_Control = 0x0F,
    OS_GetEnv = 0x10, OS_Exit = 0x11,
    OS_IntOn = 0x13, OS_IntOff = 0x14, OS_EnterOS = 0x16,
    OS_SetCallBack = 0x1B, OS_Module = 0x1E, OS_Claim = 0x1F,
    OS_Release = 0x20, OS_ReadUnsigned = 0x21, OS_GenerateEvent = 0x22,
    OS_ReadVarVal = 0x23, OS_SetVarVal = 0x24, OS_GSTrans = 0x27,
    OS_FSControl = 0x29,
    OS_GenerateError = 0x2B, OS_ReadEscapeState = 0x2C,
    OS_EvaluateExpression = 0x2D, OS_SubstituteArgs = 0x43,
    OS_ServiceCall = 0x30, OS_ReadVduVariables = 0x31, OS_UpCall = 0x33,
    OS_SWINumberToString = 0x38, OS_SWINumberFromString = 0x39,
    OS_CallAfter = 0x3B, OS_CallEvery = 0x3C, OS_RemoveTickerEvent = 0x3D,
    OS_ChangeEnvironment = 0x40, OS_ReadMonotonicTime = 0x42,
    OS_WriteN = 0x46, OS_AddToVector = 0x47, OS_ReadSysInfo = 0x58,
    OS_WriteI = 0x100,
    OS_X = 0x20000          /* return errors to the caller with V set */
};
#define SWI_KEEP 0x80000000u    /* dispatcher frame: r0-r3 come back unchanged */
#define APP_BASE  0x8000u       /* application space: programs load here */
#define SVC_BASE  0x01C00000u   /* SVC stack: 8K, in the last page of the first */
#define SVC_STACK 0x01C02000u   /* 32K of RAM.  C modules expect it at 1 MB * n */
#define USR_STACK 0x7000u       /* USR stack 0x6000-0x6FFF, grows down */
#define A_SPIN        0xEAFFFFFEu

#define ROM_BASE_ADDR 0x03800000u

/* Video memory lives 192K into DRAM: MEMC can only show the first 512K, and
 * nothing needs more than 480K.  This is so during the boot; then the screen
 * goes to the start: c/kernel.c, screen_first. */
#define RMA_PHYSICAL    0x00028000u
#define R2_SCREEN_OFF   0x00030000u
#define VIDEO_SIZE      0x00028000u     /* 160K up to 1 MB of RAM, */
#define VIDEO_MORE      0x00050000u     /* and 480K with more */
#define VIDEO(code)     (VIDEO_SIZE + ((code) > 1 ? VIDEO_MORE : 0))
/* Logical memory above application space, where RISC OS 2 puts it.  See
 * r2_logical_of() for the physical pages behind it. */
#define RMA_BASE      0x01800000u     /* module headers and variables, 32K */
#define RMA_SIZE      0x00008000u
#define HEAP_BASE     0x01840000u     /* relocatable module area heap */
/* Its size depends on the page size: 128K up to 1 MB of RAM, 256K with 2 MB,
 * 512K with 4 MB or more.  MEMORY_LIMIT is the run-time counterpart. */
#define HEAP_SIZE(code) (0x10000u << (code))
#define SYSTEM_RAM    (0x8000u + VIDEO_SIZE + RMA_SIZE)
                    /* and VIDEO_MORE and the heap; the rest is 0-APP_BASE +
                     * programs */
#define ROM_WORDS     0x400u   /* 4KB dummy ROM image */

#include "asm.h"
#include "latin1.h"

/* ldr r13, [r15]; b over it; the word */
#define SVC_SP(c, pc) do { *(c)++ = A_LDR(13, 15, 0); *(c)++ = 0xEA000000u; \
    *(c)++ = SVC_STACK; (pc) += 12; } while (0)

#define W_START  0x40u
#define W_IRQ    0x200u
#define W_FAIL   0x280u
#define W_POOL   0x2C0u
#define W_VIDEO_TABLE 0x300u
#define W_FILL_TABLE  0x380u

/* Control word: 32K pages, OS mode and video DMA enabled. */
#define MEMC_CTRL_WORD (0x03600000u | (7u << 17) | (3u << 2) | (1u << 12) | (1u << 10))

/* 640x256, 1bpp, 16 MHz mode.  Palette 0 is black and palette 1 is white;
 * the CRTC values follow the VIDC1 register layout (VIDC datasheet). */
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
    0xBC098000u,                 /* VCER = VCSR: hardware cursor off (zero
                                  * height); a visible cursor overlays the
                                  * text with whatever Cinit points at */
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
    *c++ = A_ADD_IMM(10, 10, R2_SCREEN_OFF / 4); pc += 4;
    *c++ = A_STR(10, 10, 0);        pc += 4;   /* vstart = screen base */
    *c++ = A_SUB_IMM(11, 10, 0x20000); pc += 4;
    *c++ = A_STR(11, 11, 0);        pc += 4;   /* vinit = screen base (MEMC starts each frame here) */
    *c++ = A_MOV_IMM(10, 2);        pc += 4;
    *c++ = A_MOV_LSL(10, 10, 17);   pc += 4;
    *c++ = A_ADD_REG(10, 9, 10);    pc += 4;
    *c++ = A_MOV_IMM(11, 0x14);     pc += 4;
    *c++ = A_MOV_LSL(11, 11, 12);   pc += 4;
    *c++ = A_ADD_REG(10, 10, 11);   pc += 4;
    *c++ = A_STR(10, 10, 0);        pc += 4;   /* vend = screen base + 64K */

    *c++ = A_MOV_IMM(4, 2);         pc += 4;
    *c++ = A_MOV_LSL(4, 4, 24);     pc += 4;   /* physical DRAM base */
    *c++ = A_ADD_IMM(4, 4, R2_SCREEN_OFF); pc += 4;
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


#define R2_FONT_OFF        0x74400u       /* 224 x 8-byte console font (0x20-0xFF) */
#define R2_FAULT_MSG_OFF   0x74B00u       /* 4 x 32-byte fault messages */



#define R2_WORDS        (0x80000u / 4u)   /* 512 KB */
#define R2_VIDC_OFF     0xda40u
#define R2_CODE_OFF     0xdadcu
#define R2_VIDC_BASE    0x03400000u
#define R2_IOC_BASE     0x03200000u
#define R2_MEMC_CTRL    0x036e150cu       /* OS mode + video DMA enabled, 32K pages */
/* MEMC page size must be RAM/128 (8K for 1 MB, 16K for 2 MB, 32K for 4 MB):
 * it also sets the DRAM address multiplexing, so a wrong size scrambles
 * physical addresses.  Boot probes RAM with 8K pages (linear on every size)
 * and then selects the size from the probe; later writes OR the page-size
 * code (bits 2-3) into R2_MEMC_CTRL_NOPS. */
#define R2_MEMC_CTRL_NOPS  (R2_MEMC_CTRL & ~0xCu)
#define R2_MEMC_CTRL_PROBE (R2_MEMC_CTRL_NOPS | (1u << 2))
#define R2_TIMER_LATCH  0x4e20u           /* 20 ms (20000 decimal) */
#define R2_VIDEO_TABLE_OFF 0x70000u       /* 640x256 1bpp VIDC table */
#define R2_FILL_TABLE_OFF  0x70080u       /* repeating pixel pattern */
#define R2_BANNER_OFF      0x70100u       /* first SWI-driven console string */
#define R2_SWI_TABLE_OFF    0x78800u       /* {swi, fs reason or 0xFF, handler} */
#define R2_SWI_TABLE_ENTRIES 34
#define R2_ERRBLK           0x7B00u        /* RAM: error block given to programs */
#define R2_EXPAND           0x7104u        /* RAM: command after <Name> expansion */
#define R2_EXPAND_SIZE      0x2FCu
#define R2_ENVSTR           0x7C00u        /* RAM: command line for OS_GetEnv */

/* RISC OS low-level key numbers -> unshifted/shifted ASCII.
 * Key numbers are the Archimedes keyboard's low-level key numbers
 * (row << 4 | column, as sent by the keyboard and listed in the RISC OS PRM
 * low-level key number table): Escape &00, A &3C, Return &47, Space &5F,
 * Left Shift &4C, Right Shift &58, Left Ctrl &3B, Right Ctrl &61, Alt &5E,
 * Alt Gr &60, Caps Lock &5D.  All are below &80, so bit 7 can mark release
 * and the shifted table at +&80 never overlaps the unshifted one. */
/* From &80 on, but for the pound and currency signs, these are codes that the
 * keyboard buffer has for keys; c/keys.c changes them if Shift or Ctrl is down,
 * and says what they stand for. */
#define KEY_COPY  0x8B
#define KEY_LEFT  0x8C
#define KEY_RIGHT 0x8D
#define KEY_DOWN  0x8E
#define KEY_UP    0x8F
#define KEY_PAGE_DOWN 0x9E
#define KEY_PAGE_UP   0x9F
#define KEY_INSERT    0xCD
#define KEY_F(n)  ((n) < 10 ? 0x80 + (n) : 0xC0 + (n))      /* 0: Print */
static const struct { uint8_t key, lo, hi; } r2_keymap[] = {
    { 0x5F,' ',' '},
    { 0x11,'1','!'},
    { 0x12,'2','@'},
    { 0x13,'3','#'},
    { 0x14,'4','$'},
    { 0x15,'5','%'},
    { 0x16,'6','^'},
    { 0x17,'7','&'},
    { 0x18,'8','*'},
    { 0x19,'9','('},
    { 0x1A,'0',')'},
    { 0x1B,'-','_'},
    { 0x1C,'=','+'},
    { 0x1D,0xA3,0xA4} /* pound and currency signs */,
    { 0x55,',','<'},
    { 0x56,'.','>'},
    { 0x57,'/','?'},
    { 0x45,';',':'},
    { 0x46,'\'','"'},
    { 0x31,'[','{'},
    { 0x33,'\\','|'},
    { 0x32,']','}'},
    { 0x10,'`','~'},
    { 0x3C,'a','A'},
    { 0x52,'b','B'},
    { 0x50,'c','C'},
    { 0x3E,'d','D'},
    { 0x29,'e','E'},
    { 0x3F,'f','F'},
    { 0x40,'g','G'},
    { 0x41,'h','H'},
    { 0x2E,'i','I'},
    { 0x42,'j','J'},
    { 0x43,'k','K'},
    { 0x44,'l','L'},
    { 0x54,'m','M'},
    { 0x53,'n','N'},
    { 0x2F,'o','O'},
    { 0x30,'p','P'},
    { 0x27,'q','Q'},
    { 0x2A,'r','R'},
    { 0x3D,'s','S'},
    { 0x2B,'t','T'},
    { 0x2D,'u','U'},
    { 0x51,'v','V'},
    { 0x28,'w','W'},
    { 0x4F,'x','X'},
    { 0x2C,'y','Y'},
    { 0x4E,'z','Z'},
    { 0x47,13,13}   /* Return */,
    { 0x00,27,27}   /* Escape */,
    { 0x1E,127,127} /* Backspace */,
    { 0x34,127,127} /* Delete */,
    { 0x26,9,9}     /* Tab */,
    { 0x22,1,1},    /* Num Lock and Scroll Lock: only for c/keys.c */
    { 0x0E,1,1},
    { 0x23,'/','/'} /* keypad */,
    { 0x24,'*','*'},
    { 0x25,'#','#'},
    { 0x37,'7','7'},
    { 0x38,'8','8'},
    { 0x39,'9','9'},
    { 0x3A,'-','-'},
    { 0x48,'4','4'},
    { 0x49,'5','5'},
    { 0x4A,'6','6'},
    { 0x4B,'+','+'},
    { 0x5A,'1','1'},
    { 0x5B,'2','2'},
    { 0x5C,'3','3'},
    { 0x65,'0','0'},
    { 0x66,'.','.'},
    { 0x67,13,13}   /* Enter */,
    { 0x62,KEY_LEFT,KEY_LEFT},
    { 0x64,KEY_RIGHT,KEY_RIGHT},
    { 0x63,KEY_DOWN,KEY_DOWN},
    { 0x59,KEY_UP,KEY_UP},
    { 0x35,KEY_COPY,KEY_COPY},
    { 0x0D,KEY_F(0),KEY_F(0)} /* Print */,
    { 0x01,KEY_F(1),KEY_F(1)},
    { 0x02,KEY_F(2),KEY_F(2)},
    { 0x03,KEY_F(3),KEY_F(3)},
    { 0x04,KEY_F(4),KEY_F(4)},
    { 0x05,KEY_F(5),KEY_F(5)},
    { 0x06,KEY_F(6),KEY_F(6)},
    { 0x07,KEY_F(7),KEY_F(7)},
    { 0x08,KEY_F(8),KEY_F(8)},
    { 0x09,KEY_F(9),KEY_F(9)},
    { 0x0A,KEY_F(10),KEY_F(10)},
    { 0x0B,KEY_F(11),KEY_F(11)},
    { 0x0C,KEY_F(12),KEY_F(12)},
    { 0x1F,KEY_INSERT,KEY_INSERT},
    { 0x21,KEY_PAGE_UP,KEY_PAGE_UP},
    { 0x36,KEY_PAGE_DOWN,KEY_PAGE_DOWN},
};
#define R2_KEYMAP_OFF       0x72000u
#define R2_ACCENTS_OFF      0x74B80u       /* latin1_accents */
#define R2_ALTMAP_OFF       0x74D00u       /* latin1_alt by key number, +&80 with Shift */
#define R2_MODE_TABLE_OFF   0x70200u       /* 16 modes x 8 words (32 bytes) */
#define R2_ERR_FILE_OFF     0x70120u
#define R2_ERR_SWI_OFF      0x70140u
#define R2_ERR_RUNTYPE_OFF  0x70160u
#define R2_ERR_RUNMEM_OFF   0x70190u
#define R2_ERR_CLI_OFF      0x701E0u
#define R2_ERR_DISC_OFF     0x701C0u

/* Console font: printable ASCII 0x20-0x7E (0x7F blank), 5x8 cells written
 * for this project.  Rows are 5 pixels wide with bit 4 leftmost; the image
 * stores them shifted left by 2 in the RISC OS convention (bit 7 leftmost),
 * and the expansion table reverses them for VIDC (bit 0 leftmost). */
/* RISC OS 2 numbered-mode geometry (public mode table).  Each entry is
 * {columns, rows, x pixels, y pixels, bytes per row, depth shift, size,
 * reserved}.  Depth shift is log2(colour bits): 0=1bpp, 1=2bpp, 2=4bpp,
 * 3=8bpp.  Text-only modes 3/6 are modelled as their bitmap equivalents so
 * the VDU driver can honour their geometry. */
static const uint32_t r2_mode_table[16][8] = {
    { 80, 32, 640, 256,  80, 0, 20480, 0 }, /* 0: 640x256 1bpp */
    { 40, 32, 320, 256,  80, 1, 20480, 0 }, /* 1: 320x256 2bpp */
    { 20, 32, 160, 256,  80, 2, 20480, 0 }, /* 2: 160x256 4bpp */
    { 80, 25, 640, 250,  80, 0, 20000, 0 }, /* 3: text 80x25 */
    { 40, 32, 320, 256,  40, 0, 10240, 0 }, /* 4: 320x256 1bpp */
    { 20, 32, 160, 256,  40, 1, 10240, 0 }, /* 5: 160x256 2bpp */
    { 40, 25, 320, 250,  40, 0, 10000, 0 }, /* 6: text 40x25 */
    { 40, 25, 320, 250, 160, 2, 40000, 0 }, /* 7: teletext 40x25 */
    { 80, 32, 640, 256, 160, 1, 40960, 0 }, /* 8: 640x256 2bpp */
    { 40, 32, 320, 256, 160, 2, 40960, 0 }, /* 9: 320x256 4bpp */
    { 20, 32, 160, 256, 160, 3, 40960, 0 }, /* 10: 160x256 8bpp */
    { 80, 25, 640, 250, 160, 1, 40000, 0 }, /* 11: 640x250 2bpp */
    { 80, 32, 640, 256, 320, 2, 81920, 0 }, /* 12: 640x256 4bpp */
    { 40, 32, 320, 256, 320, 3, 81920, 0 }, /* 13: 320x256 8bpp */
    { 80, 25, 640, 250, 320, 2, 80000, 0 }, /* 14: 640x250 4bpp */
    { 80, 32, 640, 256, 640, 3, 163840, 0 } /* 15: 640x256 8bpp */
};

static const uint8_t r2_font[96][8] = {
    { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 }, /* 0x20   */
    { 0x04, 0x04, 0x04, 0x04, 0x04, 0x00, 0x04, 0x00 }, /* 0x21 ! */
    { 0x0A, 0x0A, 0x0A, 0x00, 0x00, 0x00, 0x00, 0x00 }, /* 0x22 " */
    { 0x0A, 0x0A, 0x1F, 0x0A, 0x1F, 0x0A, 0x0A, 0x00 }, /* 0x23 # */
    { 0x04, 0x0F, 0x14, 0x0E, 0x05, 0x1E, 0x04, 0x00 }, /* 0x24 $ */
    { 0x18, 0x19, 0x02, 0x04, 0x08, 0x13, 0x03, 0x00 }, /* 0x25 % */
    { 0x0C, 0x12, 0x14, 0x08, 0x15, 0x12, 0x0D, 0x00 }, /* 0x26 & */
    { 0x04, 0x04, 0x08, 0x00, 0x00, 0x00, 0x00, 0x00 }, /* 0x27 ' */
    { 0x02, 0x04, 0x08, 0x08, 0x08, 0x04, 0x02, 0x00 }, /* 0x28 ( */
    { 0x08, 0x04, 0x02, 0x02, 0x02, 0x04, 0x08, 0x00 }, /* 0x29 ) */
    { 0x00, 0x04, 0x15, 0x0E, 0x15, 0x04, 0x00, 0x00 }, /* 0x2A asterisk */
    { 0x00, 0x04, 0x04, 0x1F, 0x04, 0x04, 0x00, 0x00 }, /* 0x2B + */
    { 0x00, 0x00, 0x00, 0x00, 0x00, 0x0C, 0x04, 0x08 }, /* 0x2C , */
    { 0x00, 0x00, 0x00, 0x1F, 0x00, 0x00, 0x00, 0x00 }, /* 0x2D - */
    { 0x00, 0x00, 0x00, 0x00, 0x00, 0x0C, 0x0C, 0x00 }, /* 0x2E . */
    { 0x00, 0x01, 0x02, 0x04, 0x08, 0x10, 0x00, 0x00 }, /* 0x2F slash */
    { 0x0E, 0x11, 0x13, 0x15, 0x19, 0x11, 0x0E, 0x00 }, /* 0x30 0 */
    { 0x04, 0x0C, 0x04, 0x04, 0x04, 0x04, 0x0E, 0x00 }, /* 0x31 1 */
    { 0x0E, 0x11, 0x01, 0x02, 0x04, 0x08, 0x1F, 0x00 }, /* 0x32 2 */
    { 0x1F, 0x02, 0x04, 0x02, 0x01, 0x11, 0x0E, 0x00 }, /* 0x33 3 */
    { 0x02, 0x06, 0x0A, 0x12, 0x1F, 0x02, 0x02, 0x00 }, /* 0x34 4 */
    { 0x1F, 0x10, 0x1E, 0x01, 0x01, 0x11, 0x0E, 0x00 }, /* 0x35 5 */
    { 0x06, 0x08, 0x10, 0x1E, 0x11, 0x11, 0x0E, 0x00 }, /* 0x36 6 */
    { 0x1F, 0x01, 0x02, 0x04, 0x08, 0x08, 0x08, 0x00 }, /* 0x37 7 */
    { 0x0E, 0x11, 0x11, 0x0E, 0x11, 0x11, 0x0E, 0x00 }, /* 0x38 8 */
    { 0x0E, 0x11, 0x11, 0x0F, 0x01, 0x02, 0x0C, 0x00 }, /* 0x39 9 */
    { 0x00, 0x0C, 0x0C, 0x00, 0x0C, 0x0C, 0x00, 0x00 }, /* 0x3A : */
    { 0x00, 0x0C, 0x0C, 0x00, 0x0C, 0x04, 0x08, 0x00 }, /* 0x3B ; */
    { 0x02, 0x04, 0x08, 0x10, 0x08, 0x04, 0x02, 0x00 }, /* 0x3C < */
    { 0x00, 0x00, 0x1F, 0x00, 0x1F, 0x00, 0x00, 0x00 }, /* 0x3D = */
    { 0x08, 0x04, 0x02, 0x01, 0x02, 0x04, 0x08, 0x00 }, /* 0x3E > */
    { 0x0E, 0x11, 0x01, 0x02, 0x04, 0x00, 0x04, 0x00 }, /* 0x3F ? */
    { 0x0E, 0x11, 0x01, 0x0D, 0x15, 0x15, 0x0E, 0x00 }, /* 0x40 @ */
    { 0x0E, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11, 0x00 }, /* 0x41 A */
    { 0x1E, 0x11, 0x11, 0x1E, 0x11, 0x11, 0x1E, 0x00 }, /* 0x42 B */
    { 0x0E, 0x11, 0x10, 0x10, 0x10, 0x11, 0x0E, 0x00 }, /* 0x43 C */
    { 0x1C, 0x12, 0x11, 0x11, 0x11, 0x12, 0x1C, 0x00 }, /* 0x44 D */
    { 0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x1F, 0x00 }, /* 0x45 E */
    { 0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x10, 0x00 }, /* 0x46 F */
    { 0x0E, 0x11, 0x10, 0x17, 0x11, 0x11, 0x0F, 0x00 }, /* 0x47 G */
    { 0x11, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11, 0x00 }, /* 0x48 H */
    { 0x0E, 0x04, 0x04, 0x04, 0x04, 0x04, 0x0E, 0x00 }, /* 0x49 I */
    { 0x07, 0x02, 0x02, 0x02, 0x02, 0x12, 0x0C, 0x00 }, /* 0x4A J */
    { 0x11, 0x12, 0x14, 0x18, 0x14, 0x12, 0x11, 0x00 }, /* 0x4B K */
    { 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x1F, 0x00 }, /* 0x4C L */
    { 0x11, 0x1B, 0x15, 0x15, 0x11, 0x11, 0x11, 0x00 }, /* 0x4D M */
    { 0x11, 0x11, 0x19, 0x15, 0x13, 0x11, 0x11, 0x00 }, /* 0x4E N */
    { 0x0E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E, 0x00 }, /* 0x4F O */
    { 0x1E, 0x11, 0x11, 0x1E, 0x10, 0x10, 0x10, 0x00 }, /* 0x50 P */
    { 0x0E, 0x11, 0x11, 0x11, 0x15, 0x12, 0x0D, 0x00 }, /* 0x51 Q */
    { 0x1E, 0x11, 0x11, 0x1E, 0x14, 0x12, 0x11, 0x00 }, /* 0x52 R */
    { 0x0F, 0x10, 0x10, 0x0E, 0x01, 0x01, 0x1E, 0x00 }, /* 0x53 S */
    { 0x1F, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04, 0x00 }, /* 0x54 T */
    { 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E, 0x00 }, /* 0x55 U */
    { 0x11, 0x11, 0x11, 0x11, 0x11, 0x0A, 0x04, 0x00 }, /* 0x56 V */
    { 0x11, 0x11, 0x11, 0x15, 0x15, 0x15, 0x0A, 0x00 }, /* 0x57 W */
    { 0x11, 0x11, 0x0A, 0x04, 0x0A, 0x11, 0x11, 0x00 }, /* 0x58 X */
    { 0x11, 0x11, 0x0A, 0x04, 0x04, 0x04, 0x04, 0x00 }, /* 0x59 Y */
    { 0x1F, 0x01, 0x02, 0x04, 0x08, 0x10, 0x1F, 0x00 }, /* 0x5A Z */
    { 0x0E, 0x08, 0x08, 0x08, 0x08, 0x08, 0x0E, 0x00 }, /* 0x5B [ */
    { 0x00, 0x10, 0x08, 0x04, 0x02, 0x01, 0x00, 0x00 }, /* 0x5C backslash */
    { 0x0E, 0x02, 0x02, 0x02, 0x02, 0x02, 0x0E, 0x00 }, /* 0x5D ] */
    { 0x04, 0x0A, 0x11, 0x00, 0x00, 0x00, 0x00, 0x00 }, /* 0x5E ^ */
    { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x1F }, /* 0x5F _ */
    { 0x08, 0x04, 0x02, 0x00, 0x00, 0x00, 0x00, 0x00 }, /* 0x60 ` */
    { 0x00, 0x00, 0x0E, 0x01, 0x0F, 0x11, 0x0F, 0x00 }, /* 0x61 a */
    { 0x10, 0x10, 0x16, 0x19, 0x11, 0x11, 0x1E, 0x00 }, /* 0x62 b */
    { 0x00, 0x00, 0x0E, 0x10, 0x10, 0x11, 0x0E, 0x00 }, /* 0x63 c */
    { 0x01, 0x01, 0x0D, 0x13, 0x11, 0x11, 0x0F, 0x00 }, /* 0x64 d */
    { 0x00, 0x00, 0x0E, 0x11, 0x1F, 0x10, 0x0E, 0x00 }, /* 0x65 e */
    { 0x06, 0x09, 0x08, 0x1C, 0x08, 0x08, 0x08, 0x00 }, /* 0x66 f */
    { 0x00, 0x00, 0x0F, 0x11, 0x11, 0x0F, 0x01, 0x0E }, /* 0x67 g */
    { 0x10, 0x10, 0x16, 0x19, 0x11, 0x11, 0x11, 0x00 }, /* 0x68 h */
    { 0x04, 0x00, 0x0C, 0x04, 0x04, 0x04, 0x0E, 0x00 }, /* 0x69 i */
    { 0x02, 0x00, 0x06, 0x02, 0x02, 0x02, 0x12, 0x0C }, /* 0x6A j */
    { 0x10, 0x10, 0x12, 0x14, 0x18, 0x14, 0x12, 0x00 }, /* 0x6B k */
    { 0x0C, 0x04, 0x04, 0x04, 0x04, 0x04, 0x0E, 0x00 }, /* 0x6C l */
    { 0x00, 0x00, 0x1A, 0x15, 0x15, 0x11, 0x11, 0x00 }, /* 0x6D m */
    { 0x00, 0x00, 0x16, 0x19, 0x11, 0x11, 0x11, 0x00 }, /* 0x6E n */
    { 0x00, 0x00, 0x0E, 0x11, 0x11, 0x11, 0x0E, 0x00 }, /* 0x6F o */
    { 0x00, 0x00, 0x1E, 0x11, 0x11, 0x1E, 0x10, 0x10 }, /* 0x70 p */
    { 0x00, 0x00, 0x0F, 0x11, 0x11, 0x0F, 0x01, 0x01 }, /* 0x71 q */
    { 0x00, 0x00, 0x16, 0x19, 0x10, 0x10, 0x10, 0x00 }, /* 0x72 r */
    { 0x00, 0x00, 0x0F, 0x10, 0x0E, 0x01, 0x1E, 0x00 }, /* 0x73 s */
    { 0x08, 0x08, 0x1C, 0x08, 0x08, 0x09, 0x06, 0x00 }, /* 0x74 t */
    { 0x00, 0x00, 0x11, 0x11, 0x11, 0x13, 0x0D, 0x00 }, /* 0x75 u */
    { 0x00, 0x00, 0x11, 0x11, 0x11, 0x0A, 0x04, 0x00 }, /* 0x76 v */
    { 0x00, 0x00, 0x11, 0x11, 0x15, 0x15, 0x0A, 0x00 }, /* 0x77 w */
    { 0x00, 0x00, 0x11, 0x0A, 0x04, 0x0A, 0x11, 0x00 }, /* 0x78 x */
    { 0x00, 0x00, 0x11, 0x11, 0x11, 0x0F, 0x01, 0x0E }, /* 0x79 y */
    { 0x00, 0x00, 0x1F, 0x02, 0x04, 0x08, 0x1F, 0x00 }, /* 0x7A z */
    { 0x02, 0x04, 0x04, 0x08, 0x04, 0x04, 0x02, 0x00 }, /* 0x7B { */
    { 0x04, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04, 0x00 }, /* 0x7C | */
    { 0x08, 0x04, 0x04, 0x02, 0x04, 0x04, 0x08, 0x00 }, /* 0x7D } */
    { 0x00, 0x00, 0x08, 0x15, 0x02, 0x00, 0x00, 0x00 }, /* 0x7E ~ */
    { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 }, /* 0x7F DEL */
};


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
    0xb8098000u, 0xbc098000u,   /* VCER = VCSR: hardware cursor off */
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

/* MEMC1a CAM words for 8K (code 1) and 16K (code 2) pages, following the
 * MEMC address-bus layout (as decoded by Arculator, the reference emulator):
 *   8K:  P[5:0]=A[6:1], P[6]=A[0], L[9:0]=A[22:13], L[11:10]=A[11:10]
 *   16K: P[4:0]=A[6:2], P[6:5]=A[1:0], L[8:0]=A[22:14], L[10:9]=A[11:10]
 * PPL (A[9:8]) is 0.  Code 3 (32K) uses r2_cam_word above. */
enum { CAM_PIECES = 8 };
static uint32_t r2_cam_word_ps(int code, uint32_t L, uint32_t P)
{
    if (code == 3)
        return r2_cam_word(L, P);
    if (P > 0x7Fu)
        enc_fail("CAM physical page", P, 0x7Fu);
    if (code == 1)
        return ((L & 0x3FFu) << 13) | (((L >> 10) & 3u) << 10)
             | ((P & 0x3Fu) << 1) | ((P >> 6) & 1u);
    if (code == 2)
        return ((L & 0x1FFu) << 14) | (((L >> 9) & 3u) << 10)
             | ((P & 0x1Fu) << 2) | ((P >> 5) & 3u);
    enc_fail("CAM page-size code", (uint64_t)code, 3);
    return 0;
}

#define COND_EQ(i) (((i) & 0x0FFFFFFFu) | 0x00000000u)
#define COND_NE(i) (((i) & 0x0FFFFFFFu) | 0x10000000u)
#define COND_MI(i) (((i) & 0x0FFFFFFFu) | 0x40000000u)
#define COND_CS(i) (((i) & 0x0FFFFFFFu) | 0x20000000u)
#define COND_LO(i) (((i) & 0x0FFFFFFFu) | 0x30000000u)
#define COND_HI(i) (((i) & 0x0FFFFFFFu) | 0x80000000u)
#define COND_VC(i) (((i) & 0x0FFFFFFFu) | 0x70000000u)
#define COND_GE(i) (((i) & 0x0FFFFFFFu) | 0xA0000000u)
#define COND_LT(i) (((i) & 0x0FFFFFFFu) | 0xB0000000u)


static uint32_t A_LSR_REG(int rd, int rm, int rs)
{ return 0xE1A00030u | ((uint32_t)rd << 12) | ((uint32_t)rs << 8) | (uint32_t)rm; }
static uint32_t A_ORR_REG_LSL(int rd, int rn, int rm, int n)
{ return 0xE1800000u | ((uint32_t)rn << 16) | ((uint32_t)rd << 12) | ((uint32_t)(n & 31) << 7) | (uint32_t)rm; }
static uint32_t A_ADD_REG_LSL(int rd, int rn, int rm, int n)
{ return 0xE0800000u | ((uint32_t)rn << 16) | ((uint32_t)rd << 12) | ((uint32_t)(n & 31) << 7) | (uint32_t)rm; }

/* The logical address of a physical RAM page.  From the bottom of RAM:
 *   32K unused, kernel workspace and the start of application space (with
 *   8K pages, the end of the heap after it), module area, screen memory,
 *   heap, the rest of application space.
 * So all of the heap is there on a machine with 512K, too.  Application space
 * is contiguous from &8000 to RAM size - system RAM - heap size. */
static uint32_t r2_logical_of(int code, uint32_t phys)
{
    uint32_t video = VIDEO(code), heap = R2_SCREEN_OFF + video;
    uint32_t size = HEAP_SIZE(code), low = code == 1 ? 0x10000u : 0;
    if (phys < RMA_PHYSICAL - low)
        return phys - 0x8000u;
    if (phys < RMA_PHYSICAL)
        return phys - RMA_PHYSICAL + HEAP_BASE + size;
    if (phys < R2_SCREEN_OFF)
        return phys - RMA_PHYSICAL + RMA_BASE;
    if (phys < heap)
        return phys - heap + 0x02000000u;
    if (phys < heap + size - low)
        return phys - heap + HEAP_BASE;
    return phys - SYSTEM_RAM - (video - VIDEO_SIZE) - size;
}
static uint32_t A_ADDHI_IMM(int rd, int rn, uint32_t imm)
{ return 0x82800000u | ((uint32_t)rn << 16) | ((uint32_t)rd << 12) | A_IMM12(imm); }

static void check_rom_handler(const char *name, uint32_t h)
{
    if (h < ROM_BASE_ADDR || h >= ROM_BASE_ADDR + 0x80000u)
        enc_fail(name, h, ROM_BASE_ADDR + 0x80000u);
}


#include "oscalls.h"

struct fixed_range { const char *name; uint32_t start, len; };

static void check_layout(void)
{
    static const struct fixed_range rom[] = {
        { "video table",     0x70000u, 0x80u },
        { "fill table",      0x70080u, 0x80u },
        { "banner",          R2_BANNER_OFF, 0x20u },
        { "err file",        R2_ERR_FILE_OFF, 0x20u },
        { "err SWI",         R2_ERR_SWI_OFF, 0x20u },
        { "run errors",      R2_ERR_RUNTYPE_OFF, 0x80u },
        { "err CLI",         R2_ERR_CLI_OFF, 0x20u },
        { "mode table",      R2_MODE_TABLE_OFF, 0x200u },
        { "C code 1",        CI_GAP1, sizeof c_gap1 },
        { "font",            R2_FONT_OFF, 0x700u },
        { "fault messages",  R2_FAULT_MSG_OFF, 0x80u },
        { "accents",         R2_ACCENTS_OFF, sizeof latin1_accents },
        { "Alt characters",  R2_ALTMAP_OFF, 0x100u },
        { "SWI table",       R2_SWI_TABLE_OFF, R2_SWI_TABLE_ENTRIES * 12u },

        { "keymap",          0x72000u, 0x100u },
        { "rename buffers",  0x1D00u, 0xC0u },
        { "rename attrs",    0x1DE0u, 0x10u },
        { "VDU variables",   0x780u, 0x80u },
        { "RTC clock",       0xC00u, 0x08u },
        { "CMOS RAM",        0xD00u, 0x100u },
        { "palette colours", 0x1B00u, 0x40u },
        { "palette map",     0x1B80u, 0x10u },
        { "CLI free map",    0x1B90u, 0x160u },
        { "rename results",  0x1E20u, 0x80u },
        { "rename result2",  0x1EA0u, 0x60u },
                { "font cache",      0x7400u, 0x700u },
        { "pow10 table",     OC_POWERS, 0x28u },
        { "C code",          CI_HIGH, sizeof c_high },
        { "C code 2",        CM_TABLE_END, sizeof c_gap2 },
        { "C code 3",        0x789C0u, sizeof c_gap3 },
        { "C code 4",        0x72100u, sizeof c_gap4 },
        { "C code 5",        VD_MASKS + 0xF00u, sizeof c_gap5 },
        { "C code 7",        0x75A20u, sizeof c_gap7 },
        { "C code 8",        0x76100u, sizeof c_gap8 },
        { "C code 9",        OC_ERRORS_END, sizeof c_gap9 },
        { "SWI errors",      OC_ERRORS, OC_ERRORS_END - OC_ERRORS },
        { "default handler", OC_DEFAULT, 40u },     /* and C_CALLS */
        { "star commands",   CM_TABLE, CM_TABLE_END - CM_TABLE },
        { "SWI names",       MD_NAMES, 0x800u },
        { "names, dates",    CS_ROM, CS_ROMSIZE },
        { "VDU tables",      VD_ROM, VD_MASKS + 0xF00u - VD_ROM },
        { "VDU tables 2",    VD_DOUBLE, SP_ROMEND - VD_DOUBLE },
        { "file types",      CM_TYPES, 0x100u },
        { "months, weekdays", CM_MONTHS, 0x4Cu },
        { "operators",       EV_OPS, sizeof ev_ops },
        { "KERN workspace",  0x1F10u, 0x10u },
        { "service probe",   0xBF8u, 0x08u },
    };
    static const struct fixed_range ram[] = {
        { "handle slots",    OC_SLOTS, OC_HANDLES * 16u },
        { "mount RAM",       0x1600u, 0x80u },
        { "key state",       0x1680u, 0x40u },
        { "escape state",    0x16C0u, 0x04u },
        { "KART state",      KEY_STATE, 0x08u },
        { "Alt state",       0x1680u + KA_LITERAL, 0x08u },
        { "input probe",     0x1700u, 0x40u },
        { "error block",     0x1A00u, 0x40u },
        { "mouse state",     0x1A80u, 0x20u },
        { "event state",     0x1AA0u, 0x10u },
        { "event counts",    0x1AC0u, 0x20u },
        { "C02 OS_Word",     0x1F00u, 0x10u },
        { "screen address",  0x10C0u, 0x04u },  /* for programs that look there */
        { "expand buffer",   R2_EXPAND, R2_EXPAND_SIZE },
        { "file sector",     OC_BUF, 0x100u },
        { "SWI text",        OC_TEXT, 0x4Cu },
        { "file name",       OC_NAME, 0x81u },
        { "ADFS handle state", OC_STARTS, OC_HANDLES * 8u },
        { "ADFS scratch",    0x5C0u, 0x40u },
        { "ADFS test bytes", 0x600u, 0x40u },
        { "ADFS GBPB args",  0x680u, 0x80u },
        { "ADFS bulk out",   0x700u, 0x80u },
        { "ADFS path test",  0x800u, 0x100u },
        { "ADFS dir buffer", 0x3800u, 0x500u },
        { "ADFS free map",   0x3D00u, 0x200u },
        { "directory",       OC_DIR, 0x80Du },  /* and self-test buffers */
        { "about it",        OC_DINFO, 0x60u },
        { "two sectors",     OC_DINFO + 0x100u, 0x200u },
        { "file buffer",     0x2000u, 0x200u },
        { "RAMFS record",    0x3000u, 0x10u },
        { "RAMFS data",      0x3100u, 0x100u },
        { "overlay record",  0x3200u, 0x10u },
        { "overlay data",    0x3300u, 0x100u },
        { "FDC buffer",      0x3400u, 0x100u },
        { "ADFS names",      0x3500u, 0x100u },
        { "ADFS catalogue",  0x3600u, 0x100u },
        { "ADFS file sector",0x3700u, 0x100u },
        { "ADFS dir cache",  0x7FF0u, 0x10u },
        { "ADFS errno",      0xBE0u, 0x10u },
        { "compact probe",   0x1FC0u, 0x40u },
        { "CSD/library",     0x1FB0u, 0x10u },
        { "LOAD scratch",    0x1FA0u, 0x10u },
        { "CSD",             0x1F90u, 0x04u },
        { "boot scratch",    0x5000u, 0x100u },
        { "floppy block",    0x5500u, 0x400u },
        { "new map",         0x5900u, 0x400u },
        { "names of discs",  0x5D00u, 0x80u },
        { "USR stack",       0x6000u, 0x1000u },
        { "error text",      R2_ERRBLK, 0x100u },
        { "command tail",    R2_ENVSTR, 0x100u },
        { "line buffer",     0x4000u, 0x100u },
        { "open files",      OC_FILES, OC_HANDLES * 32u },
        { "file state",      OC_STATE, 12u },
        { "variables",       OC_VARS, OC_VARSEND - OC_VARS },
        { "star commands",   CM_WORK, CM_SIZE },
        { "command texts",   OW_BASE, OW_SIZE },
        { "interrupts",      IQ_BASE, IQ_SIZE },
        { "other calls",     CS_BASE, CS_SIZE },
        { "VDU",             VD_BASE, VD_SIZE },
        { "rows of pixels",  ROW_BUF, 2 * ROW_SIZE },
        { "C kernel",        K_BASE, K_SIZE },
        { "sprites",         SP_BASE, SP_SIZE },
        { "reset",           RS_BASE + RS_MARK, RS_SIZE - RS_MARK },
        { "application",     APP_BASE, RMA_PHYSICAL - 0x8000u - APP_BASE },
        
        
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
        if (ram[i].start + ram[i].len > RMA_BASE + RMA_SIZE)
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

/* Emit the OS_CLI variable-expansion pass (R200-G01).  It copies the command
 * string (R4) to R2_EXPAND, replacing each <Name> with the value of that
 * system variable, and sets R4 to the copy, so the command matcher sees it.  An unknown <Name> is copied as it stands and |
 * takes the next character literally.  Single pass, no recursion; text that
 * does not fit is cut off. */
static void emit_cli_expand(rom_asm *ra, uint32_t **cpp, uint32_t *pcp, uint32_t *rom)
{
    uint32_t *c = *cpp;
    uint32_t pc = *pcp;
#define EH() (ROM_BASE_ADDR + (uint32_t)(c - rom) * 4)
    struct { int idx; uint32_t base; uint32_t *label; } pend[48];
    int npend = 0;
#define EB(baseop, lblvar) do { \
        int _i = (int)(c - rom); *c++ = enc_branch((baseop), pc, 0); pc += 4; \
        pend[npend].idx = _i; pend[npend].base = (baseop); \
        pend[npend].label = &(lblvar); npend++; \
    } while (0)
    uint32_t Lcopy, Lexp, Lesc, Lfind, Lhave, Llit, Lcopydone;

    /* R5 = output, R3 = where the final NUL goes at the latest */
    *c++ = A_MOV_IMM(5, R2_EXPAND & 0xFF00u); pc += 4;
    *c++ = A_ADD_IMM(5, 5, R2_EXPAND & 0xFFu); pc += 4;
    *c++ = A_ADD_IMM(3, 5, 0x2F8); pc += 4;
Lcopy = EH();
    *c++ = A_CMP_R(5, 3);       pc += 4;
    EB(0x2A000000u, Lcopydone); /* full */
    *c++ = A_LDRB(0, 4, 0);     pc += 4;
    *c++ = A_CMP_IMM(0, 0);     pc += 4;
    EB(0x0A000000u, Lcopydone);
    *c++ = A_CMP_IMM(0, '|');   pc += 4;
    EB(0x0A000000u, Lesc);      /* escape: copy next char literally */
    *c++ = A_CMP_IMM(0, '<');   pc += 4;
    EB(0x0A000000u, Lexp);
    *c++ = A_STRB(0, 5, 0);     pc += 4;
    *c++ = A_ADD_IMM(5, 5, 1);  pc += 4;
    *c++ = A_ADD_IMM(4, 4, 1);  pc += 4;
    EB(0xEA000000u, Lcopy);
Lexp = EH();                    /* R4 at '<' */
    oc_to(ra, 0xEB000000u, "cli_word", rom, &c, &pc);
    *c++ = A_ADD_IMM(6, 4, 1);  pc += 4;   /* R6 = name start */
    *c++ = A_MOV_REG(7, 6);     pc += 4;
Lfind = EH();
    *c++ = A_LDRB(0, 7, 0);     pc += 4;
    *c++ = A_CMP_IMM(0, 0);     pc += 4;
    EB(0x0A000000u, Llit);      /* no '>' -> literal */
    *c++ = A_CMP_IMM(0, '>');   pc += 4;
    EB(0x0A000000u, Lhave);
    *c++ = A_ADD_IMM(7, 7, 1);  pc += 4;
    EB(0xEA000000u, Lfind);
Lhave = EH();                   /* R7 at '>' */
    oc_to(ra, 0xEB000000u, "oc_expand", rom, &c, &pc);
    EB(0x1A000000u, Llit);
    *c++ = A_ADD_IMM(4, 7, 1);  pc += 4;   /* after '>' */
    EB(0xEA000000u, Lcopy);
Llit = EH();
    *c++ = A_MOV_IMM(0, '<');   pc += 4;
    *c++ = A_STRB(0, 5, 0);     pc += 4;
    *c++ = A_ADD_IMM(5, 5, 1);  pc += 4;
    *c++ = A_ADD_IMM(4, 4, 1);  pc += 4;   /* copy '<', continue */
    EB(0xEA000000u, Lcopy);
Lesc = EH();
    *c++ = A_ADD_IMM(4, 4, 1);  pc += 4;   /* skip '|' */
    *c++ = A_LDRB(0, 4, 0);     pc += 4;
    *c++ = A_CMP_IMM(0, 0);     pc += 4;
    EB(0x0A000000u, Lcopydone); /* trailing '|' -> end */
    *c++ = A_STRB(0, 5, 0);     pc += 4;
    *c++ = A_ADD_IMM(5, 5, 1);  pc += 4;
    *c++ = A_ADD_IMM(4, 4, 1);  pc += 4;
    EB(0xEA000000u, Lcopy);
Lcopydone = EH();
    *c++ = A_MOV_IMM(0, 0);     pc += 4;
    *c++ = A_STRB(0, 5, 0);     pc += 4;   /* NUL */
    *c++ = A_MOV_IMM(4, R2_EXPAND & 0xFF00u); pc += 4;
    *c++ = A_ADD_IMM(4, 4, R2_EXPAND & 0xFFu); pc += 4;

    for (int k = 0; k < npend; k++)
        rom[pend[k].idx] = enc_branch(pend[k].base,
                                      ROM_BASE_ADDR + (uint32_t)pend[k].idx * 4,
                                      *pend[k].label);
    *cpp = c;
    *pcp = pc;
#undef EB
#undef EH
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
    ra_ldr(&ra, "memc_lit", 0, 15, rom, &c, &pc);  /* patched below */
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
    ra_ldr(&ra, "timer_lit", 0, 15, rom, &c, &pc); /* timer latch */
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
    uint32_t lit_memc  = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4; *c++ = R2_MEMC_CTRL_PROBE; pc += 4;
    uint32_t lit_timer = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4; *c++ = R2_TIMER_LATCH; pc += 4;

    /* Patch PC-relative loads now that literal addresses are known. */
    ra_patch_val(&ra, "memc_lit", lit_memc);
    ra_patch_val(&ra, "timer_lit", lit_timer);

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
    ra_ldr(&ra, "marker", 2, 15, rom, &c, &pc);        /* literal: marker */
    ra_ldr(&ra, "guard_lit", 8, 15, rom, &c, &pc);     /* literal: guard */
    ra_add_lit(&ra, "sizes_lit", 6, 15, rom, &c, &pc); /* literal: sizes */
    *c++ = A_MOV_IMM(4, 0x00080000u); pc += 4;      /* r4 = detected size, min 512K */

    uint32_t probe_loop = ra_label(&ra, "probe_loop", ROM_BASE_ADDR + (uint32_t)(c - rom) * 4);
    *c++ = A_LDR_POST(5, 6, 4); pc += 4;            /* r5 = candidate size */
    *c++ = A_CMN_IMM(5, 1); pc += 4;                /* terminator? */
    ra_branch(&ra, "probe_done_br", 0x0A000000u, rom, &c, &pc);
    *c++ = A_LSR_IMM(9, 5, 1); pc += 4;             /* r9 = candidate / 2 */
    *c++ = A_SUB_IMM(9, 9, 4); pc += 4;
    *c++ = A_ADD_REG(9, 9, 0); pc += 4;             /* guard = base + size/2 - 4 */
    *c++ = A_LDR(10, 9, 0); pc += 4;                /* a soft reset keeps them */
    *c++ = A_STR(8, 9, 0); pc += 4;                 /* write guard */
    *c++ = A_SUB_IMM(1, 0, 4); pc += 4;             /* addr = base + size - 4 */
    *c++ = A_ADD_REG(1, 1, 5); pc += 4;
    *c++ = A_LDR(11, 1, 0); pc += 4;
    *c++ = A_STR(2, 1, 0); pc += 4;                 /* write marker */
    *c++ = A_LDR(3, 1, 0); pc += 4;                 /* read marker back */
    *c++ = A_LDR(12, 9, 0); pc += 4;                /* and guard */
    *c++ = A_STR(11, 1, 0); pc += 4;
    *c++ = A_STR(10, 9, 0); pc += 4;
    *c++ = A_CMP_R(3, 2); pc += 4;
    ra_branch(&ra, "probe_fail_br", 0x1A000000u, rom, &c, &pc);
    *c++ = A_CMP_R(12, 8); pc += 4;
    ra_branch(&ra, "guard_fail_br", 0x1A000000u, rom, &c, &pc);
    *c++ = A_MOV_REG(4, 5); pc += 4;                /* success: r4 = candidate size */
    uint32_t probe_fail = ra_label(&ra, "probe_fail", ROM_BASE_ADDR + (uint32_t)(c - rom) * 4);
    ra_branch(&ra, "probe_next_br", 0xEA000000u, rom, &c, &pc);
    ra_patch_sym(&ra, "probe_fail_br", "probe_fail");
    ra_patch_sym(&ra, "guard_fail_br", "probe_fail");
    ra_patch_sym(&ra, "probe_next_br", "probe_loop");
    uint32_t probe_done = ra_label(&ra, "probe_done", ROM_BASE_ADDR + (uint32_t)(c - rom) * 4);
    ra_patch_sym(&ra, "probe_done_br", "probe_done");

    /* Select the MEMC page size from the detected RAM: code 1 (8K) up to
     * 1 MB, 2 (16K) for 2 MB, 3 (32K) for 4 MB and above. */
    *c++ = A_MOV_IMM(10, 1); pc += 4;               /* r10 = page-size code */
    *c++ = A_CMP_IMM(4, 0x100000); pc += 4;
    *c++ = A_ADDHI_IMM(10, 10, 1); pc += 4;
    *c++ = A_CMP_IMM(4, 0x200000); pc += 4;
    *c++ = A_ADDHI_IMM(10, 10, 1); pc += 4;
    ra_ldr(&ra, "s1_memc_nops", 11, 15, rom, &c, &pc);
    *c++ = A_ORR_REG_LSL(11, 11, 10, 2); pc += 4;   /* control word */
    *c++ = A_STR(11, 11, 0); pc += 4;               /* MEMC control */

    /* Program CAM words for detected_size / page_size pages, minus the 32K of
     * physical RAM deliberately left unused at the bottom, so kernel
     * workspace L is at physical L + 0x8000 whatever the page size. */
    *c++ = A_ADD_IMM(9, 10, 12); pc += 4;           /* r9 = log2(page size) */
    *c++ = A_LSR_REG(5, 4, 9); pc += 4;             /* r5 = physical pages */
    *c++ = A_MOV_IMM(9, 8); pc += 4;
    *c++ = A_LSR_REG(9, 9, 10); pc += 4;            /* r9 = pages in 32K */
    *c++ = A_SUB_REG(5, 5, 9); pc += 4;             /* r5 = usable logical pages */
    ra_add_lit(&ra, "cam_ptr_lit", 6, 15, rom, &c, &pc); /* what is where */
    *c++ = A_SUB_IMM(3, 10, 1); pc += 4;
    *c++ = A_ADD_REG_LSL(6, 6, 3, 7); pc += 4;      /* for this page size */
    *c++ = A_MOV_IMM(7, 0x38); pc += 4;
    *c++ = A_MOV_LSL(7, 7, 20); pc += 4;            /* r7 = ROM/CAM window */
    *c++ = A_ADD_IMM(11, 6, CAM_PIECES * 4); pc += 4;
    /* r9 = physical page, r5 = how many there still are, r6 = its piece */
    uint32_t cam_loop = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_LDR(1, 6, 0); pc += 4;
    *c++ = A_LSR_IMM(0, 1, 16); pc += 4;            /* where the piece ends */
    *c++ = A_CMP_R(9, 0); pc += 4;
    *c++ = 0x22866004u; pc += 4;                    /* ADDHS r6, r6, #4 */
    *c++ = 0x2A000000u | (0x00FFFFFFu & (uint32_t)-6); pc += 4;     /* BHS cam_loop */
    *c++ = A_ADD_REG(1, 1, 9); pc += 4;             /* logical page */
    *c++ = A_MOV_LSL(1, 1, 20); pc += 4;
    *c++ = 0xE1891621u; pc += 4;                    /* ORR r1, r9, r1, LSR #12 */
    *c++ = A_MOV_REG(0, 7); pc += 4;                /* 0x03800000 | the word: */
    *c++ = A_MOV_REG(3, 11); pc += 4;               /* a value for each bit */
    *c++ = A_LDR_POST(12, 3, 4); pc += 4;
    *c++ = 0xE1B010A1u; pc += 4;                    /* MOVS r1, r1, LSR #1 */
    *c++ = 0x2180000Cu; pc += 4;                    /* ORRCS r0, r0, r12 */
    *c++ = 0x1AFFFFFBu; pc += 4;                    /* BNE to the LDR */
    *c++ = A_STR(0, 0, 0); pc += 4;                 /* CAM write (data bus ignored) */
    *c++ = A_ADD_IMM(9, 9, 1); pc += 4;
    *c++ = A_SUBS_IMM(5, 5, 1); pc += 4;
    *c++ = A_BNE(pc, cam_loop); pc += 4;
    uint32_t cam_done = ra_label(&ra, "cam_done", ROM_BASE_ADDR + (uint32_t)(c - rom) * 4);

    /* The page of the SVC stack: ldr r0 from the words, one for each size. */
    *c++ = A_ADD_REG_LSL(6, 15, 10, 2); pc += 4;
    *c++ = A_LDR(0, 6, 0); pc += 4;
    *c++ = 0xEA000002u; pc += 4;
    for (int code = 1; code <= 3; code++) {
        *c++ = r2_cam_word_ps(code, SVC_BASE >> (12 + code), (8u >> code) - 1);
        pc += 4;
    }
    *c++ = A_ORR_REG(0, 0, 7); pc += 4;
    *c++ = A_STR(0, 0, 0); pc += 4;

    /* While it runs, the screen is at the start of RAM and what the boot has
     * there after it: c/kernel.c, screen_first.  They change places again. */
    *c++ = A_MOV_IMM(5, 0x02000000u); pc += 4;
    *c++ = A_CMP_IMM(4, 0x100000); pc += 4;
    *c++ = A_ADD_IMM(6, 5, R2_SCREEN_OFF); pc += 4;
    *c++ = COND_HI(A_ADD_IMM(6, 6, VIDEO_MORE - 0x8000)); pc += 4;
    *c++ = A_MOV_IMM(9, 0x28000); pc += 4;
    *c++ = COND_HI(A_ADD_IMM(9, 9, 0x8000)); pc += 4;
    *c++ = A_ADD_IMM(1, 5, 0x28000); pc += 4;       /* the module area */
    *c++ = COND_HI(A_ADD_IMM(1, 6, 0x28000)); pc += 4;
    *c++ = A_ADD_IMM(1, 1, RS_BASE - RMA_BASE); pc += 4;
    *c++ = A_LDR(3, 1, RS_LOW); pc += 4;
    *c++ = A_CMP_R(3, 8); pc += 4;
    *c++ = 0x1A000007u; pc += 4;                    /* BNE past the loop */
    *c++ = A_MOV_IMM(3, 0); pc += 4;
    *c++ = A_STR(3, 1, RS_LOW); pc += 4;
    *c++ = A_LDR(0, 5, 0); pc += 4;
    *c++ = A_LDR(12, 6, 0); pc += 4;
    *c++ = A_STR_POST(12, 5, 4); pc += 4;
    *c++ = A_STR_POST(0, 6, 4); pc += 4;
    *c++ = A_SUBS_IMM(9, 9, 4); pc += 4;
    *c++ = 0x1AFFFFF9u; pc += 4;                    /* BNE to the LDR */

    /* Was the machine running?  Then this is a soft reset, irq.h, or a hard
     * one.  r8 = what OS_Byte 253 will return. */
    *c++ = A_MOV_IMM(0, RMA_BASE); pc += 4;
    *c++ = A_ADD_IMM(0, 0, RS_BASE - RMA_BASE); pc += 4;
    *c++ = A_LDR(1, 0, RS_MARK); pc += 4;
    *c++ = A_LDR(3, 0, RS_MARK + 4); pc += 4;
    *c++ = A_LDR(5, 0, RS_RAM); pc += 4;
    *c++ = A_CMP_R(5, 4); pc += 4;
    *c++ = COND_EQ(A_CMP_R(1, 8)); pc += 4;
    *c++ = COND_EQ(A_CMP_R(3, 2)); pc += 4;
    oc_to(&ra, 0x0A000000u, "rs_soft", rom, &c, &pc);
    *c++ = A_CMP_R(5, 4); pc += 4;
    *c++ = COND_EQ(A_CMP_R(1, 2)); pc += 4;
    *c++ = COND_EQ(A_CMP_R(3, 8)); pc += 4;
    *c++ = A_MOV_IMM(8, RS_POWER); pc += 4;
    *c++ = COND_EQ(A_MOV_IMM(8, RS_HARD)); pc += 4;
    ra_label(&ra, "rs_hard", ROM_BASE_ADDR + (uint32_t)(c - rom) * 4);

    /* Zero all CAM-mapped RAM, through the physical window. */
    *c++ = A_MOV_IMM(0, 0); pc += 4;
    *c++ = A_MOV_IMM(1, 0); pc += 4;
    *c++ = A_MOV_IMM(2, 0); pc += 4;
    *c++ = A_MOV_IMM(3, 0); pc += 4;
    *c++ = A_MOV_IMM(5, 0x02000000u); pc += 4;
    *c++ = A_ADD_IMM(5, 5, 0x8000); pc += 4;
    *c++ = A_SUB_IMM(6, 4, 0x8000); pc += 4;        /* skip the unused first 32K */
    *c++ = A_LSR_IMM(6, 6, 4); pc += 4;             /* 16-byte blocks */
    uint32_t zero_loop = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_STMIA(5, 0x0f); pc += 4;
    *c++ = A_SUBS_IMM(6, 6, 1); pc += 4;
    *c++ = A_BNE(pc, zero_loop); pc += 4;

    /* Publish detected size in low RAM (zero-page word at 0x20). */
    *c++ = A_MOV_IMM(7, 0x20); pc += 4;
    *c++ = A_STR(4, 7, 0); pc += 4;
    *c++ = A_MOV_IMM(7, RMA_BASE); pc += 4;
    *c++ = A_ADD_IMM(7, 7, RS_BASE - RMA_BASE); pc += 4;
    *c++ = A_STR(8, 7, RS_KIND); pc += 4;
    *c++ = A_CMP_IMM(4, 0x100000); pc += 4;
    *c++ = A_MOV_IMM(3, VIDEO_SIZE); pc += 4;
    *c++ = COND_HI(A_ADD_IMM(3, 3, VIDEO_MORE)); pc += 4;
    *c++ = A_STR(3, 7, RS_SCREEN); pc += 4;

    /* Stage 1 complete: continue to Stage 2 (branch patched below). */
    ra_branch(&ra, "stage2_br", 0xEA000000u, rom, &c, &pc);

    /* Literal pools emitted after all Stage 1 code. */
    uint32_t marker_pc = ra_label(&ra, "marker_pc", ROM_BASE_ADDR + (uint32_t)(c - rom) * 4);
    *c++ = 0x5a5aa55au; pc += 4;
    uint32_t guard_pc = ra_label(&ra, "guard_pc", ROM_BASE_ADDR + (uint32_t)(c - rom) * 4);
    *c++ = 0xa55a5aa5u; pc += 4;
    uint32_t sizes_pc = ra_label(&ra, "sizes_pc", ROM_BASE_ADDR + (uint32_t)(c - rom) * 4);
    static const uint32_t r2_sizes[] = {
        0x00080000u, 0x00100000u, 0x00200000u, 0x00400000u, 0x00800000u, 0xffffffffu
    };
    for (unsigned i = 0; i < sizeof r2_sizes / sizeof r2_sizes[0]; i++) {
        *c++ = r2_sizes[i]; pc += 4;
    }
    uint32_t s1_nops_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = R2_MEMC_CTRL_NOPS; pc += 4;
    ra_patch_val(&ra, "s1_memc_nops", s1_nops_pc);
    /* For each page-size code, the pieces of r2_logical_of(): the physical page
     * where one ends << 16 | what to add for the logical page, 12 bits; and
     * what each bit of physical page | logical page << 8 is in a CAM word. */
    uint32_t cam_table_pc = ra_label(&ra, "cam_table_pc", ROM_BASE_ADDR + (uint32_t)(c - rom) * 4);
    for (int code = 1; code <= 3; code++) {
        uint32_t skip = 8u >> code, maxp = code == 3 ? 256u : 128u, piece[CAM_PIECES] = { 0 };
        unsigned n = 0;
        for (uint32_t p = skip; p < maxp; p++) {
            uint32_t to = r2_logical_of(code, p << (12 + code)) >> (12 + code);
            uint32_t add = (to - p) & 0xFFFu;
            if (p > skip && (piece[n] & 0xFFFu) != add && ++n >= CAM_PIECES)
                enc_fail("CAM pieces", n, CAM_PIECES);
            piece[n] = (p + 1) << 16 | add;
            uint32_t bits = p | to << 8, word = 0;
            for (int i = 0; i < 20; i++)
                if (bits >> i & 1) word |= r2_cam_word_ps(code, (1u << i) >> 8, (1u << i) & 0xFFu & (maxp - 1));
            if (to > 0xFFF || word != r2_cam_word_ps(code, to, p)) enc_fail("CAM word", p, 0);
        }
        for (unsigned i = 0; i < CAM_PIECES; i++) *c++ = piece[i];
        for (int i = 0; i < 20; i++)
            *c++ = r2_cam_word_ps(code, (1u << i) >> 8, (1u << i) & 0xFFu & (maxp - 1));
        for (unsigned i = CAM_PIECES + 20; i < 32; i++) *c++ = 0;
    }
    ra_patch_sym(&ra, "marker", "marker_pc");
    ra_patch_sym(&ra, "guard_lit", "guard_pc");
    ra_patch_sym(&ra, "sizes_lit", "sizes_pc");
    ra_patch_sym(&ra, "cam_ptr_lit", "cam_table_pc");

    /* ---------------- Stage 2: kernel-init side effects ----------------
     * Clean-room reimplementation of the observable hardware effects from
     * ROM200's Stage 2.  The original performs IOC setup, a CMOS/keyboard
     * poll, low-RAM initialisation, vector-table setup and a large memory
     * zeroing pass.  We reproduce the side effects with safe logical
     * addresses that are guaranteed mapped by our Stage 1 CAM table.
     */
    uint32_t stage2_pc = ra_label(&ra, "stage2_pc", ROM_BASE_ADDR + (uint32_t)(c - rom) * 4);
    ra_patch_sym(&ra, "stage2_br", "stage2_pc");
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
    ra_branch(&ra, "i_s2_poll", 0x0A000000u, rom, &c, &pc);
    uint32_t s2_poll_done = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    ra_patch_val(&ra, "i_s2_poll", s2_poll_done);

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
    ra_ldr(&ra, "s2_memc_lit", 2, 15, rom, &c, &pc); /* patched */
    *c++ = A_STR(2, 1, 0x114); pc += 4;
    *c++ = A_MOV_IMM(2, 0); pc += 4;
    *c++ = A_STR(2, 1, 0x110); pc += 4;

    /* Set a stack pointer inside mapped logical RAM. */
    SVC_SP(c, pc);           /* SVC stack */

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

    /* Stage 2 complete: continue to Stage 3 (resolved below). */
    ra_branch(&ra, "stage3_br", 0xEA000000u, rom, &c, &pc);

    /* Literal pool for Stage 2. */
    uint32_t s2_lit_memc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4; *c++ = R2_MEMC_CTRL; pc += 4;
    ra_patch_val(&ra, "s2_memc_lit", s2_lit_memc);

    /* ---------------- Stage 3: real-mode/minimal kernel stub ----------------
     * Reproduces the next shape of ROM200 boot: switch to physical ROM
     * addressing, set up ROM/RAM physical pointers and a small IOC-driven
     * timer wait, then settle.  This is not the Acorn kernel; it only keeps
     * the synthetic boot sequence moving forward through a recognisable
     * hardware state.
     */
    uint32_t stage3_pc = ra_label(&ra, "stage3_pc", ROM_BASE_ADDR + (uint32_t)(c - rom) * 4);
    ra_patch_sym(&ra, "stage3_br", "stage3_pc");

    /* MEMC control: keep the boot ROM window mapped while we set up pointers.
     * We deliberately leave OS mode enabled here; disabling it would unmap
     * 0x03800000 and break instruction fetch in some emulators. */
    *c++ = A_MOV_IMM(1, 0); pc += 4;
    *c++ = A_LDR(1, 1, 0x20); pc += 4;                /* r1 = detected RAM size */
    *c++ = A_MOV_IMM(2, 1); pc += 4;                  /* r2 = page-size code */
    *c++ = A_CMP_IMM(1, 0x100000); pc += 4;
    *c++ = A_ADDHI_IMM(2, 2, 1); pc += 4;
    *c++ = A_CMP_IMM(1, 0x200000); pc += 4;
    *c++ = A_ADDHI_IMM(2, 2, 1); pc += 4;
    ra_ldr(&ra, "s3_memc_lit", 0, 15, rom, &c, &pc);
    *c++ = A_ORR_REG_LSL(0, 0, 2, 2); pc += 4;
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
    ra_ldr(&ra, "s3_timer_lit", 2, 15, rom, &c, &pc);
    *c++ = A_STRB(2, 12, 0x50); pc += 4;
    *c++ = A_LSR_IMM(2, 2, 8); pc += 4;
    *c++ = A_STRB(2, 12, 0x54); pc += 4;
    *c++ = A_MOV_IMM(2, 0); pc += 4;
    *c++ = A_STRB(2, 12, 0x58); pc += 4;
    *c++ = A_LDRB(2, 12, 0x20); pc += 4;
    *c++ = A_TST_IMM(2, 0x40); pc += 4;
    ra_branch(&ra, "i_s3_wait", 0x0A000000u, rom, &c, &pc);
    uint32_t s3_wait_done = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    ra_patch_val(&ra, "i_s3_wait", s3_wait_done);

    /* Stage 3 complete: continue to Stage 5. */
    ra_branch(&ra, "stage5_br", 0xEA000000u, rom, &c, &pc);

    /* Literal pool for Stage 3. */
    uint32_t s3_lit_memc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = R2_MEMC_CTRL_NOPS; pc += 4;  /* OS mode set; page size ORed in */
    uint32_t s3_lit_timer = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = R2_TIMER_LATCH; pc += 4;
    ra_patch_val(&ra, "s3_memc_lit", s3_lit_memc);
    ra_patch_val(&ra, "s3_timer_lit", s3_lit_timer);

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
    /* BL fixups: CLI code emitted before the ADFS routine addresses are
     * known records the instruction index here; patched once assigned. */
    int bl_fix_idx[64];
    uint32_t *bl_fix_target[64];
    int n_bl_fix = 0;
#define BL_FWD(var) do { \
        bl_fix_idx[n_bl_fix] = (int)(c - rom); \
        bl_fix_target[n_bl_fix] = &(var); \
        n_bl_fix++; \
        *c++ = A_BL(pc, 0); pc += 4; \
    } while (0)
    uint32_t stage5_pc = ra_label(&ra, "stage5_pc", ROM_BASE_ADDR + (uint32_t)(c - rom) * 4);
    ra_patch_sym(&ra, "stage5_br", "stage5_pc");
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
    ra_branch(&ra, "i_irq_call", 0xEB000000u, rom, &c, &pc);
    *c++ = A_MOV_IMM(1, 0); pc += 4;
    *c++ = A_STRB(1, 12, 0x28); pc += 4;             /* and off until the prompt */
    oc_to(&ra, 0xEB000000u, "iq_clear", rom, &c, &pc);

    /* Boot continues in SVC mode: the self-tests below program MEMC/IOC
     * and write the physical RAM window, which abort in USR mode on a real
     * MEMC.  The supervisor prompt drops to USR mode itself. */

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
    *c++ = A_ADD_IMM(0, 0, R2_SCREEN_OFF); pc += 4;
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

    /* D03: initialise the mouse state block at 0x1A80.
     * +0 buttons, +4 x, +8 y, +12 active.  The driver maintains position
     * and buttons here; hardware quadrature (R200-I01) is not modelled. */
    *c++ = A_MOV_IMM(4, 0x1A);       pc += 4;
    *c++ = A_MOV_LSL(4, 4, 8);       pc += 4;   /* 0x1A00 */
    *c++ = A_ADD_IMM(4, 4, 0x80);    pc += 4;   /* 0x1A80 */
    *c++ = A_MOV_IMM(0, 0);          pc += 4;
    *c++ = A_STR(0, 4, 0);           pc += 4;   /* buttons = 0 */
    *c++ = A_STR(0, 4, 4);           pc += 4;   /* x = 0 */
    *c++ = A_STR(0, 4, 8);           pc += 4;   /* y = 0 */
    *c++ = A_MOV_IMM(0, 1);          pc += 4;
    *c++ = A_STR(0, 4, 12);          pc += 4;   /* active = 1 */
    *c++ = A_MOV_IMM(0, 0);          pc += 4;
    *c++ = A_STR(0, 4, 16);          pc += 4;   /* 0x1A90 cond in_if = 0 */
    *c++ = A_MOV_IMM(0, 1);          pc += 4;
    *c++ = A_STR(0, 4, 20);          pc += 4;   /* 0x1A94 cond active = 1 */
    *c++ = A_MOV_IMM(0, 0);          pc += 4;
    *c++ = A_STR(0, 4, 24);          pc += 4;   /* 0x1A98 cond else_seen = 0 */
    *c++ = A_MOV_IMM(0, 0);          pc += 4;
    *c++ = A_STR(0, 4, 0x20);        pc += 4;   /* 0x1AA0 event mask = 0 */
    *c++ = A_STR(0, 4, 0x24);        pc += 4;   /* 0x1AA4 event counter = 0 */
    for (uint32_t n = 0x40; n < 0x60; n += 4) {     /* 0x1AC0: how often events are enabled */
        *c++ = A_STR(0, 4, n);       pc += 4;
    }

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

    /* Copy the ROM console glyphs into a 224-cell RAM font at 0x7400 so
     * VDU 23 can redefine characters. */
    *c++ = A_MOV_IMM(5, 0x38);       pc += 4;
    *c++ = A_MOV_LSL(5, 5, 20);      pc += 4;
    *c++ = A_ADD_IMM(5, 5, R2_FONT_OFF & 0xFF0000u); pc += 4;
    *c++ = A_ADD_IMM(5, 5, R2_FONT_OFF & 0xFF00u);   pc += 4;   /* ROM font */
    *c++ = A_MOV_IMM(4, 0x74);       pc += 4;
    *c++ = A_MOV_LSL(4, 4, 8);       pc += 4;   /* 0x7400 */
    *c++ = A_MOV_IMM(6, 224);        pc += 4;   /* 0x20-0xFF */
    uint32_t font_copy_loop = pc;
    *c++ = A_LDMIA(5, 0x0003);       pc += 4;
    *c++ = A_STMIA(4, 0x0003);       pc += 4;
    *c++ = A_SUBS_IMM(6, 6, 1);      pc += 4;
    *c++ = A_BNE(pc, font_copy_loop);pc += 4;

    SVC_SP(c, pc);

    /* Initialise a single free heap block at HEAP_BASE: RAM size / 8, at
     * least 128K and at most 512K. */
    *c++ = A_MOV_IMM(1, 0x20);      pc += 4;
    *c++ = A_LDR(3, 1, 0);          pc += 4;
    *c++ = A_CMP_IMM(3, 0x100000);  pc += 4;
    *c++ = COND_LO(A_MOV_IMM(3, 0x100000)); pc += 4;
    *c++ = A_CMP_IMM(3, 0x400000);  pc += 4;
    *c++ = COND_HI(A_MOV_IMM(3, 0x400000)); pc += 4;
    *c++ = A_LSR_IMM(3, 3, 3);      pc += 4;
    *c++ = A_SUB_IMM(3, 3, 12);     pc += 4;
    *c++ = A_MOV_IMM(1, HEAP_BASE); pc += 4;
    *c++ = A_STR(3, 1, 0);          pc += 4;   /* block size */
    *c++ = A_MOV_IMM(3, 0);         pc += 4;
    *c++ = A_STR(3, 1, 4);          pc += 4;   /* free */
    *c++ = A_STR(3, 1, 8);          pc += 4;   /* next = 0 */


    /* ADFS is the filing system.  The boot only ever reads a disc: it must
     * never write to it. */
    *c++ = A_MOV_IMM(6, 0x324);      pc += 4;
    *c++ = A_MOV_IMM(0, 3);          pc += 4;
    *c++ = A_STR(0, 6, 0);           pc += 4;
    *c++ = A_MOV_IMM(7, 0x02000000u); pc += 4;
    *c++ = A_ADD_IMM(7, 7, 0x580);   pc += 4;
    *c++ = A_STR(0, 7, 0x18);        pc += 4;   /* marker[598], for the tests */

    /* Supervisor prompt: the loop below prints "* " (it used to be printed
     * twice, giving "* * " on the first line). */


    /* Supervisor prompt loop: print "* ", read a line with echo via
     * OS_ReadC/OS_WriteC, run OS_CLI on RETURN, reprint the prompt.
     * Interrupts start here.  The fault handlers re-enter here in
     * SVC mode ("sup_restart"). */
    ra_label(&ra, "sup_restart", ROM_BASE_ADDR + (uint32_t)(c - rom) * 4);
    *c++ = A_MOV_IMM(3, 0x1A00);    pc += 4;
    *c++ = A_MOV_IMM(1, 0);         pc += 4;
    *c++ = A_STR(1, 3, 28);         pc += 4;   /* no program running */
    SVC_SP(c, pc);   /* fresh SVC stack */
    *c++ = A_MOV_IMM(0, 0);         pc += 4;
    oc_to(&ra, 0xEB000000u, "kc_program_end", rom, &c, &pc);
    oc_to(&ra, 0xEB000000u, "ob_clear", rom, &c, &pc);
    *c++ = A_MOV_IMM(1, 0);         pc += 4;
    oc_to(&ra, 0xEB000000u, "oc_env_clear", rom, &c, &pc);
    /* The first time, the banner follows. */
    *c++ = A_MOV_IMM(7, RMA_BASE);  pc += 4;
    *c++ = A_ADD_IMM(7, 7, IQ_BASE - RMA_BASE); pc += 4;
    *c++ = A_LDR(7, 7, IQ_ON);      pc += 4;
    *c++ = A_STMDB(13, 0x0080u);    pc += 4;
    oc_to(&ra, 0xEB000000u, "iq_start", rom, &c, &pc);
    *c++ = A_LDMIA(13, 0x0080u);    pc += 4;
    *c++ = A_CMP_IMM(7, 0);         pc += 4;
    oc_to(&ra, 0x1A000000u, "sup_no_banner", rom, &c, &pc);
    *c++ = A_MOV_IMM(0, ROM_BASE_ADDR); pc += 4;
    *c++ = A_ADD_IMM(0, 0, R2_BANNER_OFF & 0xFF0000u); pc += 4;
    *c++ = A_ADD_IMM(0, 0, R2_BANNER_OFF & 0xFF00u); pc += 4;
    *c++ = A_SWI(OS_Write0);        pc += 4;
    *c++ = A_SWI(OS_NewLine);       pc += 4;
    ra_label(&ra, "sup_no_banner", ROM_BASE_ADDR + (uint32_t)(c - rom) * 4);
    *c++ = A_MOV_IMM(1, 0);         pc += 4;
    *c++ = A_MOV_IMM(12, R2_IOC_BASE); pc += 4;
    /* Start the keyboard reset handshake (key_scan answers the replies). */
    *c++ = A_MOV_IMM(2, 0x16);      pc += 4;
    *c++ = A_MOV_LSL(2, 2, 8);      pc += 4;
    *c++ = A_STRB(1, 2, 0xE0);      pc += 4;   /* KART phase = 0 */
    *c++ = A_MOV_IMM(1, 0xFF);      pc += 4;
    *c++ = A_STRB(1, 12, 4);        pc += 4;   /* send HRST */
    /* The command line runs in USR mode, as on RISC OS: boot and the kernel
     * self-tests run in SVC (they touch MEMC, IOC and the physical RAM
     * window); from here hardware is reached only through SWIs.
     * TEQP pc,#0: mode USR, interrupts enabled. */
    *c++ = 0xE33FF000u | A_IMM12(USR_ON); pc += 4;
    *c++ = 0xE1A00000u;             pc += 4;   /* NOP after mode change */
    *c++ = A_MOV_IMM(13, USR_STACK);   pc += 4;   /* user stack (0x6000-0x6FFF) */
    /* r5 = line buffer 0x4000, r6 = length; r5/r6 survive SWI calls (the
     * dispatcher preserves r4-r10/lr but not r0-r3). */
    *c++ = A_MOV_IMM(5, 0x4000);    pc += 4;
    *c++ = A_MOV_IMM(3, 0x1A00);    pc += 4;
    oc_to(&ra, 0xEA000000u, "sup_noerr_pc", rom, &c, &pc);  /* what to start with */
    uint32_t sup_loop = pc;
    *c++ = A_MOV_REG(0, 5);         pc += 4;
    *c++ = A_MOV_IMM(1, 255);       pc += 4;
    *c++ = A_MOV_IMM(2, ' ');       pc += 4;
    *c++ = A_MOV_IMM(3, 255);       pc += 4;
    *c++ = A_SWI(OS_ReadLine);      pc += 4;
    ra_branch(&ra, "sup_esc", 0x2A000000u, rom, &c, &pc);   /* C: Escape */
    /* Replace the CR with NUL: the CLI matchers end a word at NUL or space. */
    *c++ = A_MOV_REG(6, 1);         pc += 4;
    *c++ = A_MOV_IMM(0, 0);         pc += 4;
    *c++ = A_STRB_REG(0, 5, 6);     pc += 4;
    *c++ = A_CMP_IMM(6, 0);         pc += 4;   /* empty line: nothing to run */
    ra_branch(&ra, "sup_empty", 0x0A000000u, rom, &c, &pc);
    ra_patch_sym(&ra, "sup_empty", "sup_noerr_pc");
    uint32_t sup_go = pc;
    *c++ = A_MOV_IMM(3, 0x1A);      pc += 4;
    *c++ = A_MOV_LSL(3, 3, 8);      pc += 4;   /* error block 0x1A00 */
    *c++ = A_LDR(7, 3, 8);          pc += 4;   /* r7 = raise count (kept over SWIs) */
    *c++ = A_MOV_REG(0, 5);         pc += 4;
    *c++ = A_SWI(OS_CLI); pc += 4;
    /* Report an error raised by the command, as the supervisor does. */
    *c++ = A_MOV_IMM(3, 0x1A);      pc += 4;
    *c++ = A_MOV_LSL(3, 3, 8);      pc += 4;
    *c++ = A_LDR(0, 3, 8);          pc += 4;
    *c++ = A_CMP_R(0, 7);           pc += 4;
    ra_branch(&ra, "sup_noerr", 0x0A000000u, rom, &c, &pc);
    ra_label(&ra, "sup_show_err", ROM_BASE_ADDR + (uint32_t)(c - rom) * 4);
    *c++ = A_MOV_IMM(0, 0xFF);      pc += 4;   /* no more of an *Obey file, nor */
    *c++ = A_MOV_IMM(2, 1);         pc += 4;   /* of where its output went */
    *c++ = A_SWI(OS_Word | OS_X);   pc += 4;
    *c++ = A_MOV_IMM(3, 0x1A00);    pc += 4;
    *c++ = A_LDR(0, 3, 4);          pc += 4;   /* message pointer */
    *c++ = A_SWI(OS_Write0); pc += 4;   /* print message */
    *c++ = A_SWI(OS_NewLine); pc += 4;
    ra_label(&ra, "sup_noerr_pc", ROM_BASE_ADDR + (uint32_t)(c - rom) * 4);
    ra_patch_sym(&ra, "sup_noerr", "sup_noerr_pc");
    /* The next command of an *Obey file, if there is one. */
    *c++ = A_MOV_IMM(0, 0xFF);      pc += 4;
    *c++ = A_MOV_REG(1, 5);         pc += 4;
    *c++ = A_MOV_IMM(2, 0);         pc += 4;
    *c++ = A_SWI(OS_Word | OS_X);   pc += 4;
    *c++ = A_MOV_IMM(3, 0x1A00);    pc += 4;
    oc_to(&ra, 0x6A000000u, "sup_show_err", rom, &c, &pc);   /* BVS */
    *c++ = A_CMP_IMM(2, 1);         pc += 4;
    *c++ = A_BEQ(pc, sup_go);       pc += 4;
    oc_to(&ra, 0x8A000000u, "sup_esc_pc", rom, &c, &pc);     /* BHI */
    *c++ = A_MOV_IMM(6, 0);         pc += 4;
    *c++ = A_MOV_IMM(0, '*');       pc += 4;
    *c++ = A_SWI(OS_WriteC); pc += 4;
    *c++ = A_MOV_IMM(0, ' ');       pc += 4;
    *c++ = A_SWI(OS_WriteC); pc += 4;
    *c++ = A_B(pc, sup_loop);       pc += 4;
    /* Escape drops the line and is acknowledged here. */
    ra_label(&ra, "sup_esc_pc", ROM_BASE_ADDR + (uint32_t)(c - rom) * 4);
    *c++ = A_MOV_IMM(0, 126);       pc += 4;
    *c++ = A_SWI(OS_Byte);          pc += 4;
    *c++ = A_SWI(OS_NewLine);       pc += 4;
    for (const char *t = "Escape"; *t; t++) {
        *c++ = A_SWI(OS_WriteI + (uint32_t)*t); pc += 4;
    }
    *c++ = A_SWI(OS_NewLine);       pc += 4;
    ra_branch(&ra, "sup_esc_done", 0xEA000000u, rom, &c, &pc);
    ra_patch_sym(&ra, "sup_esc_done", "sup_noerr_pc");
    ra_patch_sym(&ra, "sup_esc", "sup_esc_pc");

    /* A program ended (OS_Exit), or was stopped by an error it did not
     * handle (sup_prog_err).  Entered in SVC mode: drop the program's
     * stacks and go back to the prompt in USR mode. */
    for (int err = 0; err < 2; err++) {
        ra_label(&ra, err ? "sup_prog_err" : "sup_reenter", ROM_BASE_ADDR + (uint32_t)(c - rom) * 4);
        *c++ = A_MOV_IMM(3, 0x1A00);    pc += 4;
        *c++ = A_MOV_IMM(1, 0);         pc += 4;
        *c++ = A_STR(1, 3, 28);         pc += 4;   /* no program running */
        SVC_SP(c, pc);
        *c++ = 0xE33FF003u;             pc += 4;   /* TEQP pc,#3: interrupts on */
        *c++ = A_MOV_IMM(0, err);       pc += 4;
        /* In the desktop another task goes on, and this never returns. */
        oc_to(&ra, 0xEB000000u, "kc_program_end", rom, &c, &pc);
        oc_to(&ra, 0xEB000000u, "oc_env_clear", rom, &c, &pc);
        oc_to(&ra, 0xEB000000u, "iq_start", rom, &c, &pc);
        *c++ = A_MOV_IMM(3, 0x16C0);    pc += 4;   /* no old escape condition */
        *c++ = A_MOV_IMM(0, 2);         pc += 4;   /* but Escape works */
        *c++ = A_STRB(0, 3, 0);         pc += 4;
        *c++ = A_MOV_IMM(3, 0x1A00);    pc += 4;
        *c++ = 0xE33FF000u | A_IMM12(USR_ON); pc += 4;
        *c++ = 0xE1A00000u;             pc += 4;
        *c++ = A_MOV_IMM(13, USR_STACK); pc += 4;
        *c++ = A_MOV_IMM(5, 0x4000);    pc += 4;   /* line buffer */
        ra_branch(&ra, err ? "sup_prog_err_go" : "sup_reenter_go", 0xEA000000u, rom, &c, &pc);
        ra_patch_sym(&ra, err ? "sup_prog_err_go" : "sup_reenter_go",
                     err ? "sup_show_err" : "sup_noerr_pc");
    }

    /* Fault handlers (entered in SVC mode with IRQs off).  Each records a
     * RISC OS-style hardware error (&80000000 + n) through the shared error
     * path, prints "<message> &<address>", and restarts the supervisor
     * prompt with a fresh stack.  r14 holds the PSR bits; strip them. */
    {
        static const struct { const char *name; uint32_t kind, back; } fh[] = {
            { "flt_undef", 1, 4 }, { "flt_pabt", 2, 4 },
            { "flt_dabt", 3, 8 },  { "flt_addrex", 4, 8 },
        };
        for (unsigned k = 0; k < 4; k++) {
            ra_label(&ra, fh[k].name, ROM_BASE_ADDR + (uint32_t)(c - rom) * 4);
            if (k == 0) {       /* c/fpemod.S; other instructions go on after the branch */
                *c++ = A_STMDB(13, 0x1000u); pc += 4;
                *c++ = A_MOV_REG(12, 15);    pc += 4;
                *c++ = A_STMDB(13, 0x1000u); pc += 4;
                ra_branch(&ra, "flt_fpe", 0xEA000000u, rom, &c, &pc);
                ra_patch_sym(&ra, "flt_fpe", "kc_fpe");
            }
            /* The registers, for *ShowRegs */
            *c++ = A_STMDB(13, 0x5FFFu);       pc += 4;
            *c++ = A_MOV_REG(0, 13);           pc += 4;
            *c++ = A_MOV_IMM(1, fh[k].back);   pc += 4;
            oc_to(&ra, 0xEB000000u, "kc_keep_regs", rom, &c, &pc);
            *c++ = A_MOV_REG(0, 13);           pc += 4;
            *c++ = A_MOV_IMM(1, fh[k].kind);   pc += 4;
            oc_to(&ra, 0xEB000000u, "kc_exception", rom, &c, &pc);
            *c++ = A_LDR(14, 13, 52);          pc += 4;
            *c++ = A_MOV_IMM(7, fh[k].kind);   pc += 4;
            *c++ = A_SUB_IMM(8, 14, fh[k].back); pc += 4;
            ra_branch(&ra, fh[k].kind == 4 ? "flt_go4" : fh[k].kind == 3 ? "flt_go3"
                      : fh[k].kind == 2 ? "flt_go2" : "flt_go1", 0xEA000000u, rom, &c, &pc);
        }
        ra_label(&ra, "flt_common", ROM_BASE_ADDR + (uint32_t)(c - rom) * 4);
        ra_patch_sym(&ra, "flt_go1", "flt_common");
        ra_patch_sym(&ra, "flt_go2", "flt_common");
        ra_patch_sym(&ra, "flt_go3", "flt_common");
        ra_patch_sym(&ra, "flt_go4", "flt_common");
        *c++ = 0xE3C00000u | (8u << 16) | (8u << 12) | A_IMM12(0xFC000003u); pc += 4; /* bic r8,#PSR */
        SVC_SP(c, pc);   /* fresh SVC stack */
        /* A program with an error handler gets it as an error. */
        *c++ = A_MOV_REG(0, 7);            pc += 4;
        *c++ = A_MOV_REG(1, 8);            pc += 4;
        *c++ = A_MOV_IMM(2, R2_ERRBLK);    pc += 4;
        oc_to(&ra, 0xEB000000u, "kc_fault", rom, &c, &pc);
        *c++ = A_MOV_IMM(3, 0x1A00);       pc += 4;
        *c++ = A_LDR(0, 3, 28);            pc += 4;   /* program running? */
        *c++ = A_CMP_IMM(0, 0);            pc += 4;
        oc_to(&ra, 0x1B000000u, "oc_error_handler", rom, &c, &pc);
        oc_to(&ra, 0xEB000000u, "kc_redirect_none", rom, &c, &pc);
        *c++ = A_MOV_IMM(9, 0x38);         pc += 4;
        *c++ = A_MOV_LSL(9, 9, 20);        pc += 4;
        *c++ = A_ADD_IMM(9, 9, R2_FAULT_MSG_OFF & 0xFF0000u); pc += 4;
        *c++ = A_ADD_IMM(9, 9, R2_FAULT_MSG_OFF & 0xFF00u);   pc += 4;
        *c++ = A_SUB_IMM(0, 7, 1);         pc += 4;
        *c++ = A_ADD_REG_LSL(9, 9, 0, 5);  pc += 4;   /* message (32 bytes each) */
        *c++ = A_MOV_IMM(1, 0x80000000u);  pc += 4;
        *c++ = A_ADD_REG(0, 1, 0);         pc += 4;   /* errno &80000000+n-1 */
        *c++ = A_MOV_REG(1, 9);            pc += 4;
        ra_branch(&ra, "flt_raise", 0xEB000000u, rom, &c, &pc);
        *c++ = A_SWI(OS_NewLine); pc += 4;
        *c++ = A_MOV_REG(0, 9);            pc += 4;
        *c++ = A_SWI(OS_Write0); pc += 4;   /* message */
        *c++ = A_MOV_IMM(6, 8);            pc += 4;
        uint32_t flt_hex = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
        *c++ = A_LSR_IMM(0, 8, 28);        pc += 4;
        *c++ = A_CMP_IMM(0, 10);           pc += 4;
        *c++ = COND_LT(A_ADD_IMM(0, 0, '0'));      pc += 4;
        *c++ = COND_GE(A_ADD_IMM(0, 0, 'A' - 10)); pc += 4;
        *c++ = A_SWI(OS_WriteC); pc += 4;
        *c++ = A_MOV_LSL(8, 8, 4);         pc += 4;
        *c++ = A_SUBS_IMM(6, 6, 1);        pc += 4;
        *c++ = A_BNE(pc, flt_hex);         pc += 4;
        *c++ = A_SWI(OS_NewLine); pc += 4;
        /* A program faulted: go back to the prompt as OS_Exit does.  The
         * keyboard is already set up, and resetting it here would lose or
         * repeat the key that is still held down. */
        oc_to(&ra, 0xEB000000u, "ob_clear", rom, &c, &pc);
        *c++ = A_MOV_IMM(3, 0x1A00);       pc += 4;
        *c++ = A_LDR(0, 3, 28);            pc += 4;   /* program running? */
        *c++ = A_CMP_IMM(0, 0);            pc += 4;
        ra_branch(&ra, "flt_prog", 0x1A000000u, rom, &c, &pc);
        ra_patch_sym(&ra, "flt_prog", "sup_reenter");
        ra_branch(&ra, "flt_restart", 0xEA000000u, rom, &c, &pc);
        ra_patch_sym(&ra, "flt_restart", "sup_restart");
    }

    /* OS_ServiceCall: a jump of the SWI dispatcher, which ends at done_pc. */
    uint32_t servicecall_swi_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_REG(11, 13); pc += 4;
    *c++ = A_LDM_NOWB(11, 0x03F0u); pc += 4;        /* as the caller had them */
    *c++ = A_STMDB(13, 0x1C00u); pc += 4;
    oc_to(&ra, 0xEB000000u, "md_services", rom, &c, &pc);
    *c++ = A_LDMIA(13, 0x1C00u); pc += 4;
    *c++ = A_MOV_REG(11, 13); pc += 4;              /* what modules give in r4-r8 */
    *c++ = A_STMIA(11, 0x03F0u); pc += 4;
    oc_to(&ra, 0xEA000000u, "x_done", rom, &c, &pc);

    /* Error raising (r0 = number, r1 = text): record the error and count it;
     * the SWI exit path sees the count move. */
    uint32_t adfs_read_pc;
    uint32_t adfs_write_pc;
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
     * 0x17E8) and no program is running, call it here with R0 = error
     * block.  A program's handler is entered from the SWI exit path. */
    *c++ = A_LDR(3, 2, 28);          pc += 4;   /* program running? */
    *c++ = A_CMP_IMM(3, 0);          pc += 4;
    ra_branch(&ra, "i_re_prog", 0x1A000000u, rom, &c, &pc);
    ra_patch_sym(&ra, "i_re_prog", "re_skip");
    *c++ = A_MOV_IMM(3, 0x17);       pc += 4;
    *c++ = A_MOV_LSL(3, 3, 8);       pc += 4;
    *c++ = A_ADD_IMM(3, 3, 0xE8);    pc += 4;   /* 0x17E8 */
    *c++ = A_LDR(3, 3, 0);           pc += 4;   /* handler */
    *c++ = A_CMP_IMM(3, 0);          pc += 4;
    ra_branch(&ra, "i_re_noh", 0x0A000000u, rom, &c, &pc);
    *c++ = A_STMDB(13, 0x4000u);     pc += 4;   /* save lr */
    *c++ = A_MOV_REG(0, 2);          pc += 4;   /* r0 = error block */
    *c++ = A_MOV_REG(14, 15);        pc += 4;   /* lr = return address */
    *c++ = A_MOV_REG(15, 3);         pc += 4;   /* call handler */
    *c++ = A_LDMIA(13, 0x4000u);     pc += 4;   /* restore lr */
    uint32_t re_skip_pc = ra_label(&ra, "re_skip", ROM_BASE_ADDR + (uint32_t)(c - rom) * 4);
    *c++ = A_MOV_REG(0, 2);          pc += 4;   /* return error pointer */
    *c++ = A_MOV_REG(15, 14);        pc += 4;
    uint32_t swi_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    /* The number is the low 24 bits of the SWI instruction itself, at
     * lr - 4; bit 17 is the X bit.  Frame, from the stack pointer up:
     *   +0  r4-r10, lr      (handlers may read or rewrite these)
     *   +32 raise count on entry, +36 number | X bit | SWI_KEEP
     *   +40 r0-r3, +56 r11, r12
     * SWI_KEEP marks calls that return r0-r3 unchanged. */
    *c++ = A_STMDB(13, 0x1800u);    pc += 4;   /* save r11, r12 */
    *c++ = A_STMDB(13, 0x000Fu);    pc += 4;   /* save r0-r3 */
    *c++ = A_BIC_IMM(12, 14, 0xFC000003u); pc += 4;
    *c++ = A_SUB_IMM(12, 12, 4);    pc += 4;
    *c++ = A_LDR(12, 12, 0);        pc += 4;   /* the SWI instruction */
    *c++ = A_BIC_IMM(12, 12, 0xFF000000u); pc += 4;
    *c++ = A_BIC_IMM(11, 12, OS_X); pc += 4;
    *c++ = A_CMP_IMM(11, OS_NewLine + 1); pc += 4;
    *c++ = COND_LO(A_ORR_IMM(12, 12, SWI_KEEP)); pc += 4;
    *c++ = A_CMP_IMM(11, OS_WriteN); pc += 4;
    *c++ = COND_EQ(A_ORR_IMM(12, 12, SWI_KEEP)); pc += 4;
    *c++ = A_SUB_IMM(11, 11, OS_WriteI); pc += 4;
    *c++ = A_CMP_IMM(11, 0x100);    pc += 4;
    *c++ = COND_LO(A_ORR_IMM(12, 12, SWI_KEEP)); pc += 4;
    *c++ = A_MOV_IMM(11, 0x1A00);   pc += 4;
    *c++ = A_LDR(11, 11, 8);        pc += 4;   /* raise count */
    *c++ = A_STMDB(13, 0x1800u);    pc += 4;
    *c++ = A_STMDB(13, 0x47F0u);    pc += 4;   /* save r4-r10, lr */
    *c++ = A_BIC_IMM(12, 12, SWI_KEEP); pc += 4;
    *c++ = A_BIC_IMM(12, 12, OS_X); pc += 4;
    *c++ = A_MOV_IMM(4, 0x58);      pc += 4;
    *c++ = A_STR(12, 4, 0);         pc += 4;   /* last SWI */
    *c++ = A_MOV_IMM(4, 0x54);      pc += 4;
    *c++ = A_LDR(5, 4, 0);          pc += 4;
    *c++ = A_ADD_IMM(5, 5, 1);      pc += 4;
    *c++ = A_STR(5, 4, 0);          pc += 4;   /* SWI count (r4/r5 are saved) */
    *c++ = A_CMP_IMM(12, OS_WriteN);  pc += 4;
    oc_to(&ra, 0x9A000000u, "iq_swi", rom, &c, &pc);    /* BLS */
    ra_label(&ra, "iq_swi_default", ROM_BASE_ADDR + (uint32_t)(c - rom) * 4);
    *c++ = A_MOV_IMM(6, 0);          pc += 4;   /* table index */
    /* OS_WriteI+n: SWI &100+n writes the low byte through OS_WriteC. */
    *c++ = A_CMP_IMM(12, OS_WriteI);     pc += 4;
    ra_branch(&ra, "i_swi_notwi", 0xBA000000u, rom, &c, &pc);
    *c++ = A_CMP_IMM(12, OS_WriteI + 0x100);     pc += 4;
    ra_branch(&ra, "i_swi_notwi2", 0xAA000000u, rom, &c, &pc);
    *c++ = A_AND_IMM(0, 12, 0xFF);   pc += 4;
    *c++ = A_SWI(OS_WriteC); pc += 4;
    ra_branch(&ra, "i_swi_wid", 0xEA000000u, rom, &c, &pc);
    uint32_t swi_wi_ok_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_CMP_IMM(12, OS_ReadC); pc += 4;
    ra_branch(&ra, "i_swi_readc", 0x0A000000u, rom, &c, &pc);
    *c++ = A_CMP_IMM(12, OS_ReadEscapeState); pc += 4;
    ra_branch(&ra, "i_swi_readesc", 0x0A000000u, rom, &c, &pc);
    *c++ = A_CMP_IMM(12, OS_IntOff); pc += 4;
    ra_branch(&ra, "i_swi_intoff", 0x0A000000u, rom, &c, &pc);
    *c++ = A_CMP_IMM(12, OS_IntOn); pc += 4;
    ra_branch(&ra, "i_swi_inton", 0x0A000000u, rom, &c, &pc);
    *c++ = A_CMP_IMM(12, OS_Claim); pc += 4;
    ra_branch(&ra, "i_swi_claim", 0x0A000000u, rom, &c, &pc);
    *c++ = A_CMP_IMM(12, OS_Release); pc += 4;
    ra_branch(&ra, "i_swi_release", 0x0A000000u, rom, &c, &pc);
    *c++ = A_CMP_IMM(12, OS_AddToVector); pc += 4;
    ra_branch(&ra, "i_swi_addvec", 0x0A000000u, rom, &c, &pc);
    *c++ = A_CMP_IMM(12, OS_ChangeEnvironment); pc += 4;
    ra_branch(&ra, "i_swi_cenv", 0x0A000000u, rom, &c, &pc);
    *c++ = A_CMP_IMM(12, OS_CallAfter); pc += 4;
    ra_branch(&ra, "i_swi_ca", 0x0A000000u, rom, &c, &pc);
    *c++ = A_CMP_IMM(12, OS_CallEvery); pc += 4;
    ra_branch(&ra, "i_swi_ce", 0x0A000000u, rom, &c, &pc);
    *c++ = A_CMP_IMM(12, OS_RemoveTickerEvent); pc += 4;
    ra_branch(&ra, "i_swi_rt", 0x0A000000u, rom, &c, &pc);
    *c++ = A_CMP_IMM(12, OS_SetCallBack); pc += 4;
    oc_to(&ra, 0x0A000000u, "iq_setcallback", rom, &c, &pc);
    *c++ = A_CMP_IMM(12, OS_EnterOS); pc += 4;
    oc_to(&ra, 0x0A000000u, "iq_enteros", rom, &c, &pc);
    /* Handle OS_UpCall (SWI &33, slot 16). */
    *c++ = A_CMP_IMM(12, OS_UpCall); pc += 4;
    oc_to(&ra, 0x0A000000u, "iq_upcall", rom, &c, &pc);
    *c++ = A_MOV_IMM(7, 0x38);       pc += 4;
    *c++ = A_MOV_LSL(7, 7, 20);      pc += 4;
    *c++ = A_ADD_IMM(7, 7, R2_SWI_TABLE_OFF & 0xFF0000u); pc += 4;
    *c++ = A_ADD_IMM(7, 7, R2_SWI_TABLE_OFF & 0xFF00u);   pc += 4;
    *c++ = A_ADD_IMM(7, 7, R2_SWI_TABLE_OFF & 0xFFu);     pc += 4;
    uint32_t swi_loop = pc;
    *c++ = A_CMP_IMM(6, R2_SWI_TABLE_ENTRIES);         pc += 4;
    ra_branch(&ra, "i_swi_none", 0xAA000000u, rom, &c, &pc);
    *c++ = A_MOV_LSL(8, 6, 1);       pc += 4;
    *c++ = A_ADD_REG(8, 8, 6);       pc += 4;
    *c++ = A_MOV_LSL(8, 8, 2);       pc += 4;   /* index * 12 */
    *c++ = A_ADD_REG(8, 8, 7);       pc += 4;
    *c++ = A_LDR(9, 8, 0);           pc += 4;   /* SWI number */
    *c++ = A_CMP_R(9, 12);           pc += 4;
    ra_branch(&ra, "i_swi_found", 0x0A000000u, rom, &c, &pc);
    *c++ = A_ADD_IMM(6, 6, 1);       pc += 4;
    *c++ = A_B(pc, swi_loop);        pc += 4;
    uint32_t swi_found_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_LDR(9, 8, 8);           pc += 4;
    *c++ = A_MOV_REG(15, 9);         pc += 4;   /* jump to handler */
    uint32_t swi_unknown_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(0, 0x1E0);      pc += 4;
    *c++ = A_ADD_IMM(0, 0, 6);       pc += 4;   /* &1E6: no such SWI */
    *c++ = A_MOV_IMM(1, 0x38);       pc += 4;
    *c++ = A_MOV_LSL(1, 1, 20);      pc += 4;
    *c++ = A_ADD_IMM(1, 1, R2_ERR_SWI_OFF & 0xFF0000u); pc += 4;
    *c++ = A_ADD_IMM(1, 1, R2_ERR_SWI_OFF & 0xFF00u);   pc += 4;
    *c++ = A_ADD_IMM(1, 1, R2_ERR_SWI_OFF & 0xFFu);     pc += 4;
    *c++ = A_BL(pc, raise_err_pc);   pc += 4;
    ra_branch(&ra, "i_swi_unknown_done", 0xEA000000u, rom, &c, &pc);
    ra_patch_sym(&ra, "i_swi_none", "cs_swi");
    ra_label(&ra, "swi_unknown", swi_unknown_pc);
    ra_patch_val(&ra, "i_swi_found", swi_found_pc);

    /* OS_WriteC: draw the caller's r0. */
    uint32_t writec_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    oc_to(&ra, 0xEB000000u, "in_spool", rom, &c, &pc);
    oc_to(&ra, 0xEA000000u, "vd_write", rom, &c, &pc);

    /* OS_Write0: write the NUL-terminated string at r0; r0 returns pointing
     * after the NUL. */
    uint32_t write0_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_REG(11, 0);        pc += 4;
    uint32_t write0_loop = pc;
    *c++ = A_LDRB_POST(0, 11, 1);   pc += 4;
    *c++ = A_CMP_IMM(0, 0);         pc += 4;
    *c++ = COND_NE(A_SWI(OS_WriteC)); pc += 4;
    *c++ = A_BNE(pc, write0_loop);  pc += 4;
    *c++ = A_STR(11, 13, 40);       pc += 4;   /* frame r0 */
    ra_branch(&ra, "i_write0_done", 0xEA000000u, rom, &c, &pc);
    /* OS_WriteS: the string follows the SWI instruction; return to the word
     * after its NUL, keeping the caller's PSR bits. */
    uint32_t writes_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_BIC_IMM(11, 14, 0xFC000003u); pc += 4;
    uint32_t writes_loop = pc;
    *c++ = A_LDRB_POST(0, 11, 1);   pc += 4;
    *c++ = A_CMP_IMM(0, 0);         pc += 4;
    *c++ = COND_NE(A_SWI(OS_WriteC)); pc += 4;
    *c++ = A_BNE(pc, writes_loop);  pc += 4;
    *c++ = A_ADD_IMM(11, 11, 3);    pc += 4;
    *c++ = A_BIC_IMM(11, 11, 3);    pc += 4;
    *c++ = A_LDR(1, 13, 28);        pc += 4;   /* frame lr */
    *c++ = A_AND_IMM(1, 1, 0xFC000003u); pc += 4;
    *c++ = A_ORR_REG(11, 11, 1);    pc += 4;
    *c++ = A_STR(11, 13, 28);       pc += 4;
    ra_branch(&ra, "i_b_writes_done", 0xEA000000u, rom, &c, &pc);

    /* OS_CLI: walk module command tables, match the first word of the
     * command string, and call the command handler. */
    uint32_t cli_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_REG(4, 0);         pc += 4;   /* command string */
    /* With "{ > file }" or the like, c/redirect.c does the rest of it as a
     * command of its own. */
    oc_to(&ra, 0xEB000000u, "kc_redirect", rom, &c, &pc);
    *c++ = A_CMN_IMM(0, 1);         pc += 4;
    oc_to(&ra, 0x1A000000u, "ks_end", rom, &c, &pc);
    oc_to(&ra, 0xEB000000u, "st_begin", rom, &c, &pc);
    uint32_t cli_again_pc = ra_label(&ra, "cli_again", pc);   /* do r4 instead */
    {   /* skip spaces; a blank command (NUL/CR/LF) does nothing */
        uint32_t sk = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
        *c++ = A_LDRB(0, 4, 0);         pc += 4;
        *c++ = A_CMP_IMM(0, 0x20);      pc += 4;
        *c++ = COND_EQ(A_ADD_IMM(4, 4, 1)); pc += 4;
        *c++ = A_BEQ(pc, sk);           pc += 4;
        *c++ = COND_LO(A_MOV_IMM(0, 1)); pc += 4;
        ra_branch(&ra, "i_cli_blank1", 0x3A000000u, rom, &c, &pc);   /* BLO: done */
    }
    /* Skip a leading '*' so interactive "*cmd" reaches the matchers. */
    *c++ = A_LDRB(0, 4, 0);         pc += 4;
    *c++ = A_CMP_IMM(0, 0x2A);      pc += 4;
    int i_cli_star = (int)(c - rom); *c++ = A_BEQ(pc, 0); pc += 4;
    *c++ = A_B(pc, 0);              pc += 4;   /* no star: straight to matcher */
    uint32_t cli_after_star = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_ADD_IMM(4, 4, 1);      pc += 4;   /* skip the '*' */
    {   /* skip spaces; a blank command (NUL/CR/LF) does nothing */
        uint32_t sk = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
        *c++ = A_LDRB(0, 4, 0);         pc += 4;
        *c++ = A_CMP_IMM(0, 0x20);      pc += 4;
        *c++ = COND_EQ(A_ADD_IMM(4, 4, 1)); pc += 4;
        *c++ = A_BEQ(pc, sk);           pc += 4;
        *c++ = COND_LO(A_MOV_IMM(0, 1)); pc += 4;
        ra_branch(&ra, "i_cli_blank2", 0x3A000000u, rom, &c, &pc);   /* BLO: done */
    }
    uint32_t cli_expand_start = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    oc_to(&ra, 0xEB000000u, "st_alias", rom, &c, &pc);
    *c++ = A_CMP_IMM(0, 1);         pc += 4;
    ra_branch(&ra, "i_cli_al_done", 0x0A000000u, rom, &c, &pc);
    *c++ = A_BGT(pc, cli_again_pc); pc += 4;
    /* The commands of oscommands.h; *If gives another command to do. */
    oc_to(&ra, 0xEB000000u, "cm_try_os", rom, &c, &pc);
    *c++ = A_CMP_IMM(0, 1);         pc += 4;
    ra_branch(&ra, "i_cli_os_done", 0x0A000000u, rom, &c, &pc);
    *c++ = A_BGT(pc, cli_again_pc); pc += 4;
    emit_cli_expand(&ra, &c, &pc, rom);
    /* The filing system commands of commands.h. */
    oc_to(&ra, 0xEB000000u, "cm_try", rom, &c, &pc);
    *c++ = A_CMP_IMM(0, 3);         pc += 4;
    oc_to(&ra, 0x0A000000u, "md_cli", rom, &c, &pc);
    *c++ = A_CMP_IMM(0, 0);         pc += 4;
    ra_branch(&ra, "i_cli_cm_done", 0x1A000000u, rom, &c, &pc);
    /* The commands of modules, which come back to cli_run for a program. */
    oc_to(&ra, 0xEA000000u, "md_cli", rom, &c, &pc);
    /* No command matched: try the word as a program on the disc.  Accepts
     * "name args", "/name args" and "Run name args".  Absolute files (type
     * &FF8) load and start at &8000; files with a load and an execution
     * address use those.  The program runs in USR mode in application space.
     * r4 = command text (the expansion buffer, so it may be cut up). */
    uint32_t cli_run_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(11, 0);        pc += 4;   /* r11 = 1: file named explicitly */
    *c++ = A_LDRB(0, 4, 0);         pc += 4;
    *c++ = A_CMP_IMM(0, '/');       pc += 4;
    *c++ = COND_EQ(A_ADD_IMM(4, 4, 1)); pc += 4;
    *c++ = COND_EQ(A_MOV_IMM(11, 1)); pc += 4;
    ra_branch(&ra, "i_run_slash", 0x0A000000u, rom, &c, &pc);
    for (int i = 0; i < 3; i++) {
        *c++ = A_LDRB(0, 4, (uint32_t)i); pc += 4;
        *c++ = A_ORR_IMM(0, 0, 0x20); pc += 4;
        *c++ = A_CMP_IMM(0, (uint32_t)"run"[i]); pc += 4;
        ra_branch(&ra, i == 0 ? "i_run_no0" : i == 1 ? "i_run_no1" : "i_run_no2",
                  0x1A000000u, rom, &c, &pc);
    }
    *c++ = A_LDRB(0, 4, 3);         pc += 4;
    *c++ = A_CMP_IMM(0, ' ');       pc += 4;
    *c++ = COND_EQ(A_ADD_IMM(4, 4, 4)); pc += 4;
    *c++ = COND_EQ(A_MOV_IMM(11, 1)); pc += 4;
    uint32_t run_name_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    ra_patch_val(&ra, "i_run_slash", run_name_pc);
    ra_patch_val(&ra, "i_run_no0", run_name_pc);
    ra_patch_val(&ra, "i_run_no1", run_name_pc);
    ra_patch_val(&ra, "i_run_no2", run_name_pc);
    *c++ = A_LDRB(0, 4, 0);         pc += 4;   /* skip spaces */
    *c++ = A_CMP_IMM(0, ' ');       pc += 4;
    *c++ = COND_EQ(A_ADD_IMM(4, 4, 1)); pc += 4;
    *c++ = A_BEQ(pc, run_name_pc);  pc += 4;
    /* Keep the command line for OS_GetEnv, then end the name at a space. */
    *c++ = A_MOV_REG(1, 4);         pc += 4;
    *c++ = A_MOV_IMM(2, R2_ENVSTR); pc += 4;
    uint32_t run_copy = pc;
    *c++ = A_LDRB_POST(0, 1, 1);    pc += 4;
    *c++ = A_STRB_POST(0, 2, 1);    pc += 4;
    *c++ = A_CMP_IMM(0, 0);         pc += 4;
    *c++ = COND_NE(A_CMP_IMM(2, R2_ENVSTR + 0x100)); pc += 4;
    *c++ = A_BNE(pc, run_copy);     pc += 4;
    *c++ = A_MOV_IMM(0, 0);         pc += 4;
    *c++ = A_SUB_IMM(2, 2, 1);      pc += 4;
    *c++ = A_STRB(0, 2, 0);         pc += 4;
    *c++ = A_LDRB(0, 4, 0);         pc += 4;   /* it can be in quotes */
    *c++ = A_MOV_IMM(2, ' ');       pc += 4;
    *c++ = A_CMP_IMM(0, '"');       pc += 4;
    *c++ = COND_EQ(A_MOV_IMM(2, '"')); pc += 4;
    *c++ = COND_EQ(A_ADD_IMM(4, 4, 1)); pc += 4;
    *c++ = A_MOV_REG(1, 4);         pc += 4;
    uint32_t run_word = pc;
    *c++ = A_LDRB_POST(0, 1, 1);    pc += 4;
    *c++ = A_CMP_R(0, 2);           pc += 4;
    *c++ = COND_NE(A_CMP_IMM(0, 0)); pc += 4;
    *c++ = A_BNE(pc, run_word);     pc += 4;
    *c++ = A_MOV_IMM(0, 0);         pc += 4;
    *c++ = A_SUB_IMM(1, 1, 1);      pc += 4;
    *c++ = A_STRB(0, 1, 0);         pc += 4;
    /* start.h finds it, along Run$Path, and comes back to run_load with r8 =
     * directory entry, r5 = sector, r6 = length if it is a program. */
    oc_to(&ra, 0xEA000000u, "st_run", rom, &c, &pc);
    ra_label(&ra, "run_load", pc);
    /* r7 = load address, r1 = execution address (unaligned in the entry) */
    for (int f = 0; f < 2; f++) {
        int rd = f ? 1 : 7;
        *c++ = A_LDRB(rd, 8, (uint32_t)(10 + f * 4)); pc += 4;
        for (int i = 1; i < 4; i++) {
            *c++ = A_LDRB(0, 8, (uint32_t)(10 + f * 4 + i)); pc += 4;
            *c++ = A_ORR_REG_LSL(rd, rd, 0, 8 * i); pc += 4;
        }
    }
    *c++ = A_LSR_IMM(0, 7, 20);     pc += 4;
    *c++ = A_ADD_IMM(0, 0, 1);      pc += 4;
    *c++ = A_CMP_IMM(0, 0x1000);    pc += 4;   /* &FFFtttxx: typed file */
    ra_branch(&ra, "i_run_untyped", 0x1A000000u, rom, &c, &pc);
    *c++ = A_MOV_LSL(0, 7, 12);     pc += 4;
    *c++ = A_LSR_IMM(0, 0, 20);     pc += 4;
    *c++ = A_SUB_IMM(0, 0, 0xF00);  pc += 4;
    *c++ = A_CMP_IMM(0, 0xF8);      pc += 4;
    ra_branch(&ra, "i_run_type", 0x1A000000u, rom, &c, &pc);
    *c++ = A_MOV_IMM(7, APP_BASE);  pc += 4;
    *c++ = A_MOV_IMM(1, APP_BASE);  pc += 4;
    uint32_t run_addr_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    ra_patch_val(&ra, "i_run_untyped", run_addr_pc);
    /* Whole sectors are read, so the rounded length has to fit. */
    *c++ = A_CMP_IMM(6, 0x800000); pc += 4;   /* no address wrap below */
    ra_branch(&ra, "i_run_big0", 0x8A000000u, rom, &c, &pc);   /* BHI */
    *c++ = A_ADD_IMM(12, 6, 255);   pc += 4;
    *c++ = A_LSR_IMM(12, 12, 8);    pc += 4;   /* r12 = sectors */
    oc_to(&ra, 0xEB000000u, "md_limit", rom, &c, &pc);   /* r2 = memory limit */
    *c++ = A_CMP_IMM(7, APP_BASE);  pc += 4;
    ra_branch(&ra, "i_run_big1", 0x3A000000u, rom, &c, &pc);
    *c++ = A_CMP_R(7, 2);           pc += 4;
    ra_branch(&ra, "i_run_big2", 0x2A000000u, rom, &c, &pc);   /* BHS */
    *c++ = A_ADD_REG_LSL(0, 7, 12, 8); pc += 4;
    *c++ = A_CMP_R(0, 2);           pc += 4;
    ra_branch(&ra, "i_run_big3", 0x8A000000u, rom, &c, &pc);
    *c++ = A_CMP_IMM(1, APP_BASE);  pc += 4;
    ra_branch(&ra, "i_run_big4", 0x3A000000u, rom, &c, &pc);
    *c++ = A_CMP_R(1, 2);           pc += 4;
    ra_branch(&ra, "i_run_big5", 0x2A000000u, rom, &c, &pc);
    /* r5 = ~0: from a filing system in a module, by its name. */
    *c++ = A_CMN_IMM(5, 1);         pc += 4;
    ra_branch(&ra, "i_run_sectors", 0x1A000000u, rom, &c, &pc);
    *c++ = A_STMDB(13, 0x0006u);    pc += 4;
    *c++ = A_MOV_IMM(0, 16);        pc += 4;
    *c++ = A_MOV_REG(2, 7);         pc += 4;
    *c++ = A_MOV_IMM(3, 0);         pc += 4;
    *c++ = A_MOV_IMM(1, RMA_BASE);  pc += 4;
    *c++ = A_ADD_IMM(1, 1, CM_WORK - RMA_BASE); pc += 4;
    *c++ = A_ADD_IMM(1, 1, W_B);    pc += 4;
    *c++ = A_SWI(OS_File | OS_X);   pc += 4;
    *c++ = A_LDMIA(13, 0x0006u);    pc += 4;
    ra_branch(&ra, "i_run_loaded_too", 0x7A000000u, rom, &c, &pc);  /* BVC */
    oc_to(&ra, 0xEA000000u, "oc_ret", rom, &c, &pc);
    ra_patch_val(&ra, "i_run_sectors", ROM_BASE_ADDR + (uint32_t)(c - rom) * 4);
    /* adfs_read uses r0 and r4-r10: r5 = sector in, r7 advances. */
    uint32_t run_sector = pc;
    *c++ = A_CMP_IMM(12, 0);        pc += 4;
    ra_branch(&ra, "i_run_loaded", 0x0A000000u, rom, &c, &pc);
    BL_FWD(adfs_read_pc);
    *c++ = A_CMP_IMM(0, 0);         pc += 4;
    ra_branch(&ra, "i_run_disc", 0x0A000000u, rom, &c, &pc);
    *c++ = A_ADD_IMM(5, 5, 1);      pc += 4;
    *c++ = A_SUB_IMM(12, 12, 1);    pc += 4;
    *c++ = A_B(pc, run_sector);     pc += 4;
    uint32_t run_loaded_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    ra_patch_val(&ra, "i_run_loaded", run_loaded_pc);
    ra_patch_val(&ra, "i_run_loaded_too", run_loaded_pc);
    /* Start it: USR mode, fresh stacks, r14 -> an OS_Exit. */
    *c++ = A_MOV_IMM(3, 0x1A00);    pc += 4;
    *c++ = A_MOV_IMM(0, 1);         pc += 4;
    *c++ = A_STR(0, 3, 28);         pc += 4;   /* program running */
    *c++ = A_MOV_IMM(3, 0x1700);    pc += 4;
    *c++ = A_STR(2, 3, 0xA0);       pc += 4;   /* environment: memory limit */
    oc_to(&ra, 0xEB000000u, "oc_env_start", rom, &c, &pc);
    SVC_SP(c, pc);
    *c++ = 0xE33FF000u | A_IMM12(USR_ON); pc += 4;
    *c++ = 0xE1A00000u;             pc += 4;
    *c++ = A_MOV_IMM(13, USR_STACK); pc += 4;
    *c++ = A_MOV_REG(14, 15);       pc += 4;   /* = the OS_Exit below */
    *c++ = A_MOV_REG(15, 1);        pc += 4;
    *c++ = A_SWI(OS_Exit);          pc += 4;
    /* Failures.  A bare word that is not a file is an unknown command. */
    ra_label(&ra, "run_none", pc);
    *c++ = A_CMP_IMM(11, 0);        pc += 4;
    ra_branch(&ra, "i_run_bare", 0x0A000000u, rom, &c, &pc);
    static const struct { uint32_t errno_, text; const char *from[7]; } run_err[] = {
        { 2, R2_ERR_FILE_OFF, { 0 } },
        { 7, R2_ERR_RUNTYPE_OFF, { "i_run_type" } },
        { 8, R2_ERR_RUNMEM_OFF, { "i_run_big0", "i_run_big1", "i_run_big2",
                                  "i_run_big3", "i_run_big4", "i_run_big5" } },
        { 9, R2_ERR_DISC_OFF, { "i_run_disc" } },
    };
    for (unsigned e = 0; e < sizeof run_err / sizeof run_err[0]; e++) {
        uint32_t here = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
        for (int i = 0; run_err[e].from[i]; i++)
            ra_patch_val(&ra, run_err[e].from[i], here);
        if (e == 1) ra_label(&ra, "run_type", here);
        *c++ = A_MOV_IMM(0, run_err[e].errno_); pc += 4;
        *c++ = A_MOV_IMM(1, 0x03800000u); pc += 4;
        *c++ = A_ADD_IMM(1, 1, run_err[e].text & 0xFF0000u); pc += 4;
        *c++ = A_ADD_IMM(1, 1, run_err[e].text & 0xFF00u); pc += 4;
        *c++ = A_ADD_IMM(1, 1, run_err[e].text & 0xFFu); pc += 4;
        *c++ = A_BL(pc, raise_err_pc);  pc += 4;
        static char site[4][20];
        snprintf(site[e], sizeof site[e], "i_run_edone%u", e);
        ra_branch(&ra, site[e], 0xEA000000u, rom, &c, &pc);
    }
    uint32_t cli_not_found_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(0, 6);         pc += 4;
    *c++ = A_MOV_IMM(1, 0x38); pc += 4;
    *c++ = A_MOV_LSL(1, 1, 20); pc += 4;
    *c++ = A_ADD_IMM(1, 1, R2_ERR_CLI_OFF & 0xFF0000u); pc += 4;
    *c++ = A_ADD_IMM(1, 1, R2_ERR_CLI_OFF & 0xFF00u); pc += 4;
    *c++ = A_ADD_IMM(1, 1, R2_ERR_CLI_OFF & 0xFFu); pc += 4;
    *c++ = A_BL(pc, raise_err_pc);  pc += 4;
    *c++ = A_MOV_IMM(2, 0x374);     pc += 4;
    *c++ = A_MOV_IMM(3, 1);         pc += 4;
    *c++ = A_STR(3, 2, 0);          pc += 4;   /* unknown-command marker */
    *c++ = A_MOV_IMM(0, 0);         pc += 4;
    ra_branch(&ra, "i_cli_not_done", 0xEA000000u, rom, &c, &pc);
    ra_label(&ra, "cli_run", cli_run_pc);
    ra_patch_val(&ra, "i_run_bare", cli_not_found_pc);

    /* OS_FSControl is in c/fscontrol.c. */
    uint32_t fsc_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    oc_to(&ra, 0xEA000000u, "ks_fscontrol", rom, &c, &pc);

    /* OS_ReadMonotonicTime: return the IRQ-maintained tick count. */
    uint32_t tick_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(0, 0x3A0);     pc += 4;
    *c++ = A_LDR(0, 0, 0);          pc += 4;
    ra_branch(&ra, "i_tick_done", 0xEA000000u, rom, &c, &pc);

    /* OS_ReadUnsigned (PRM Vol 1): R0 = base 2-36 with flags, R1 = string.
     * Supports a leading '&' for hexadecimal.  On exit R0 is preserved,
     * R1 points at the terminator and R2 holds the value. */
    uint32_t readnum_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_REG(7, 0); pc += 4;
    *c++ = A_AND_IMM(6, 0, 0x3F); pc += 4;
    *c++ = A_CMP_IMM(6, 2); pc += 4;
    ra_branch(&ra, "i_rn_blo", 0xAA000000u, rom, &c, &pc);
    *c++ = A_MOV_IMM(6, 10); pc += 4;
    uint32_t rn_base_lo_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_CMP_IMM(6, 36); pc += 4;
    ra_branch(&ra, "i_rn_bhi", 0xDA000000u, rom, &c, &pc);
    *c++ = A_MOV_IMM(6, 10); pc += 4;
    uint32_t rn_base_hi_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_REG(4, 1); pc += 4;
    *c++ = A_MOV_IMM(5, 0); pc += 4;
    *c++ = A_LDRB(0, 4, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 0x26); pc += 4;
    ra_branch(&ra, "i_rn_notamp", 0x1A000000u, rom, &c, &pc);
    *c++ = A_MOV_IMM(6, 16); pc += 4;
    *c++ = A_ADD_IMM(4, 4, 1); pc += 4;
    ra_branch(&ra, "i_rn_amp_done", 0xEA000000u, rom, &c, &pc);

    /* Optional base_digits prefix (e.g. 2_1010). */
    uint32_t rn_prefix_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_REG(10, 4); pc += 4;
    *c++ = A_MOV_IMM(8, 0); pc += 4;
    uint32_t rn_prefix_loop = pc;
    *c++ = A_LDRB(0, 10, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 0x30); pc += 4;
    ra_branch(&ra, "i_rn_p1", 0xBA000000u, rom, &c, &pc);
    *c++ = A_CMP_IMM(0, 0x39); pc += 4;
    ra_branch(&ra, "i_rn_p2", 0xCA000000u, rom, &c, &pc);
    *c++ = A_SUB_IMM(9, 0, 0x30); pc += 4;
    *c++ = A_MOV_IMM(0, 10); pc += 4;
    *c++ = A_MUL(8, 8, 0); pc += 4;
    *c++ = A_ADD_REG(8, 8, 9); pc += 4;
    *c++ = A_ADD_IMM(10, 10, 1); pc += 4;
    *c++ = A_B(pc, rn_prefix_loop); pc += 4;
    uint32_t rn_prefix_done_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_LDRB(0, 10, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 0x5F); pc += 4;   /* '_' */
    ra_branch(&ra, "i_rn_p3", 0x1A000000u, rom, &c, &pc);
    *c++ = A_CMP_IMM(8, 2); pc += 4;
    ra_branch(&ra, "i_rn_p4", 0xBA000000u, rom, &c, &pc);
    *c++ = A_CMP_IMM(8, 36); pc += 4;
    ra_branch(&ra, "i_rn_p5", 0xCA000000u, rom, &c, &pc);
    *c++ = A_MOV_REG(6, 8); pc += 4;
    *c++ = A_ADD_IMM(4, 10, 1); pc += 4;
    uint32_t rn_prefix_none_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(8, 0); pc += 4;   /* digit counter */

    uint32_t rn_loop_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_LDRB(0, 4, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 0x30); pc += 4;
    ra_branch(&ra, "i_rn_d1", 0xBA000000u, rom, &c, &pc);
    *c++ = A_CMP_IMM(0, 0x39); pc += 4;
    ra_branch(&ra, "i_rn_dec", 0xDA000000u, rom, &c, &pc);
    *c++ = A_ORR_IMM(0, 0, 0x20); pc += 4;
    *c++ = A_CMP_IMM(0, 0x61); pc += 4;
    ra_branch(&ra, "i_rn_d2", 0xBA000000u, rom, &c, &pc);
    *c++ = A_CMP_IMM(0, 0x7A); pc += 4;
    ra_branch(&ra, "i_rn_d3", 0xCA000000u, rom, &c, &pc);
    *c++ = A_SUB_IMM(9, 0, 0x57); pc += 4;
    ra_branch(&ra, "i_rn_have", 0xEA000000u, rom, &c, &pc);
    uint32_t rn_dec_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_SUB_IMM(9, 0, 0x30); pc += 4;
    uint32_t rn_have_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_CMP_R(9, 6); pc += 4;
    ra_branch(&ra, "i_rn_d4", 0xAA000000u, rom, &c, &pc);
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
    ra_branch(&ra, "i_rn_range_done", 0xEA000000u, rom, &c, &pc);
    uint32_t rn_done_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_CMP_IMM(8, 0); pc += 4;
    ra_branch(&ra, "i_rn_noterm", 0x1A000000u, rom, &c, &pc);
    *c++ = A_MOV_IMM(9, 1); pc += 4;
    *c++ = A_MOV_LSL(9, 9, 30); pc += 4;   /* no digits: terminator flag */
    *c++ = A_ORR_REG(7, 7, 9); pc += 4;
    uint32_t rn_term_ok_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_REG(0, 7); pc += 4;
    *c++ = A_MOV_REG(1, 4); pc += 4;
    *c++ = A_MOV_REG(2, 5); pc += 4;
    ra_branch(&ra, "i_rn_ret", 0xEA000000u, rom, &c, &pc);
    ra_patch_val(&ra, "i_rn_blo", rn_base_lo_pc);
    ra_patch_val(&ra, "i_rn_bhi", rn_base_hi_pc);
    ra_patch_val(&ra, "i_rn_notamp", rn_prefix_pc);
    ra_patch_val(&ra, "i_rn_d1", rn_done_pc);
    ra_patch_val(&ra, "i_rn_dec", rn_dec_pc);
    ra_patch_val(&ra, "i_rn_d2", rn_done_pc);
    ra_patch_val(&ra, "i_rn_d3", rn_done_pc);
    ra_patch_val(&ra, "i_rn_have", rn_have_pc);
    ra_patch_val(&ra, "i_rn_d4", rn_range_pc);
    ra_patch_val(&ra, "i_rn_range_done", rn_done_pc);
    ra_patch_val(&ra, "i_rn_noterm", rn_term_ok_pc);
    ra_patch_val(&ra, "i_rn_amp_done", rn_prefix_none_pc);
    ra_patch_val(&ra, "i_rn_p1", rn_prefix_done_pc);
    ra_patch_val(&ra, "i_rn_p2", rn_prefix_done_pc);
    ra_patch_val(&ra, "i_rn_p3", rn_prefix_none_pc);
    ra_patch_val(&ra, "i_rn_p4", rn_prefix_none_pc);
    ra_patch_val(&ra, "i_rn_p5", rn_prefix_none_pc);

    /* OS_ReadSysInfo (SWI &58): reason 9 returns version strings. */
    uint32_t readsysinfo_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    oc_to(&ra, 0xEA000000u, "cs_sysinfo", rom, &c, &pc);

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
    ra_branch(&ra, "i_kf_break_20", 0x1A000000u, rom, &c, &pc);
    *c++ = A_MOV_REG(2, 1); pc += 4;
    *c++ = A_MOV_REG(6, 2); pc += 4;
    *c++ = A_LSR_IMM(6, 6, 3); pc += 4;
    *c++ = A_AND_IMM(7, 2, 7); pc += 4;
    *c++ = A_MOV_IMM(8, 1); pc += 4;
    *c++ = A_MOV_LSL_REG(8, 8, 7); pc += 4;
    *c++ = A_ADD_IMM(9, 4, 0x30); pc += 4;
    *c++ = A_ADD_REG(9, 9, 6); pc += 4;
    *c++ = A_LDRB(0, 9, 0); pc += 4;
    *c++ = A_AND_REG(10, 0, 8); pc += 4;           /* not 0: it repeats */
    *c++ = A_ORR_REG(0, 0, 8); pc += 4;
    *c++ = A_STRB(0, 9, 0); pc += 4;
    *c++ = A_CMP_IMM(2, 0x4C); pc += 4;
    ra_branch(&ra, "i_kf_shift_32", 0x0A000000u, rom, &c, &pc);
    *c++ = A_CMP_IMM(2, 0x58); pc += 4;
    ra_branch(&ra, "i_kf_shift_40", 0x0A000000u, rom, &c, &pc);
    *c++ = A_CMP_IMM(2, 0x3B); pc += 4;
    ra_branch(&ra, "i_kf_ctrl_44", 0x0A000000u, rom, &c, &pc);
    *c++ = A_CMP_IMM(2, 0x61); pc += 4;
    ra_branch(&ra, "i_kf_ctrl_48", 0x0A000000u, rom, &c, &pc);
    *c++ = A_CMP_IMM(2, 0x5E); pc += 4;
    ra_branch(&ra, "i_kf_alt_52", 0x0A000000u, rom, &c, &pc);
    *c++ = A_CMP_IMM(2, 0x60); pc += 4;
    ra_branch(&ra, "i_kf_alt_56", 0x0A000000u, rom, &c, &pc);
    /* Break: two bits of OS_Byte 247, chosen by Shift and Ctrl, say what it
     * does: 0 = a reset, 1 = the same as Escape, 2 = nothing. */
    *c++ = A_CMP_IMM(2, 0x0F); pc += 4;
    ra_branch(&ra, "i_kf_not_break", 0x1A000000u, rom, &c, &pc);
    *c++ = A_MOV_IMM(5, RMA_BASE); pc += 4;
    *c++ = A_ADD_IMM(5, 5, VD_BASE - RMA_BASE); pc += 4;
    *c++ = A_LDRB(5, 5, BY(247)); pc += 4;
    *c++ = A_LDRB(3, 4, 12); pc += 4;
    *c++ = A_TST_IMM(3, 1); pc += 4;                /* Shift */
    *c++ = COND_NE(A_LSR_IMM(5, 5, 2)); pc += 4;
    *c++ = A_TST_IMM(3, 4); pc += 4;                /* Ctrl */
    *c++ = COND_NE(A_LSR_IMM(5, 5, 4)); pc += 4;
    *c++ = A_ANDS_IMM(5, 5, 3); pc += 4;
    oc_to(&ra, 0x0A000000u, "iq_reset", rom, &c, &pc);
    *c++ = A_CMP_IMM(5, 1); pc += 4;
    ra_branch(&ra, "i_kf_break_off", 0x1A000000u, rom, &c, &pc);
    *c++ = A_MOV_IMM(2, 0x00); pc += 4;
    ra_patch_val(&ra, "i_kf_not_break", ROM_BASE_ADDR + (uint32_t)(c - rom) * 4);
    *c++ = A_CMP_IMM(2, 0x00); pc += 4;
    ra_branch(&ra, "i_kf_esc", 0x1A000000u, rom, &c, &pc);
    *c++ = A_MOV_IMM(0, 0x16); pc += 4;
    *c++ = A_MOV_LSL(0, 0, 8); pc += 4;
    *c++ = A_ADD_IMM(0, 0, 0xC0); pc += 4;
    *c++ = A_LDRB(3, 0, 0); pc += 4;
    *c++ = A_MOV_IMM(5, RMA_BASE); pc += 4;
    *c++ = A_ADD_IMM(5, 5, VD_BASE - RMA_BASE); pc += 4;
    *c++ = A_LDRB(5, 5, BY(229)); pc += 4;
    *c++ = A_CMP_IMM(5, 0); pc += 4;                /* Escape is a character? */
    *c++ = COND_NE(A_BIC_IMM(3, 3, 2)); pc += 4;
    *c++ = A_TST_IMM(3, 2); pc += 4;
    uint32_t kf_esc_off_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    ra_branch(&ra, "i_kf_esc_off", 0x0A000000u, rom, &c, &pc);
    *c++ = A_MOV_IMM(5, RMA_BASE); pc += 4;         /* the handler, or event 6 */
    *c++ = A_ADD_IMM(5, 5, VD_BASE - RMA_BASE); pc += 4;
    *c++ = A_LDRB(0, 5, BY(220)); pc += 4;
    *c++ = A_STMDB(13, 0x1000u); pc += 4;
    oc_to(&ra, 0xEB000000u, "kc_escape_char", rom, &c, &pc);
    *c++ = A_LDMIA(13, 0x1000u); pc += 4;
    ra_branch(&ra, "i_kf_esc_done", 0xEA000000u, rom, &c, &pc);
    uint32_t kf_esc_ok_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_CMP_IMM(2, 0x5D); pc += 4;
    ra_branch(&ra, "i_kf_caps_48", 0x0A000000u, rom, &c, &pc);
    *c++ = A_LDRB(3, 4, 12); pc += 4;
    *c++ = A_TST_IMM(3, 1); pc += 4;
    ra_branch(&ra, "i_kf_hi_60", 0x1A000000u, rom, &c, &pc);
    *c++ = A_TST_IMM(3, 2); pc += 4;
    ra_branch(&ra, "i_kf_lo_68", 0x0A000000u, rom, &c, &pc);
    *c++ = A_MOV_IMM(5, 0x72); pc += 4;
    *c++ = A_MOV_LSL(5, 5, 12); pc += 4;
    *c++ = A_MOV_IMM(0, 0x38); pc += 4;
    *c++ = A_MOV_LSL(0, 0, 20); pc += 4;
    *c++ = A_ORR_REG(5, 5, 0); pc += 4;
    *c++ = A_LDRB_REG(1, 5, 2); pc += 4;
    *c++ = A_CMP_IMM(1, 0x61); pc += 4;
    ra_branch(&ra, "i_kf_lo_88", 0xBA000000u, rom, &c, &pc);
    *c++ = A_CMP_IMM(1, 0x7A); pc += 4;
    ra_branch(&ra, "i_kf_lo_96", 0xCA000000u, rom, &c, &pc);
    ra_branch(&ra, "i_kf_hi_100", 0xEA000000u, rom, &c, &pc);
    /* Shift: small letters with *Configure ShCaps, bit 4, and Caps Lock on */
    uint32_t kf_hi_small = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_AND_IMM(3, 3, 0x12); pc += 4;
    *c++ = A_CMP_IMM(3, 0x12); pc += 4;
    ra_branch(&ra, "i_kf_hi_small", 0x1A000000u, rom, &c, &pc);
    *c++ = A_MOV_IMM(5, 0x03800000u); pc += 4;
    *c++ = A_ADD_IMM(5, 5, 0x72000u); pc += 4;
    *c++ = A_LDRB_REG(1, 5, 2); pc += 4;
    *c++ = A_SUB_IMM(1, 1, 0x61); pc += 4;
    *c++ = A_CMP_IMM(1, 26); pc += 4;
    ra_branch(&ra, "i_kf_lo_small", 0x3A000000u, rom, &c, &pc);
    uint32_t kf_hi = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(5, 0x72); pc += 4;
    *c++ = A_MOV_LSL(5, 5, 12); pc += 4;
    *c++ = A_MOV_IMM(0, 0x38); pc += 4;
    *c++ = A_MOV_LSL(0, 0, 20); pc += 4;
    *c++ = A_ORR_REG(5, 5, 0); pc += 4;
    *c++ = A_ADD_IMM(5, 5, 0x80); pc += 4;
    ra_branch(&ra, "i_kf_load_116", 0xEA000000u, rom, &c, &pc);
    uint32_t kf_lo = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(5, 0x72); pc += 4;
    *c++ = A_MOV_LSL(5, 5, 12); pc += 4;
    *c++ = A_MOV_IMM(0, 0x38); pc += 4;
    *c++ = A_MOV_LSL(0, 0, 20); pc += 4;
    *c++ = A_ORR_REG(5, 5, 0); pc += 4;
    uint32_t kf_load = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_LDRB_REG(1, 5, 2); pc += 4;
    oc_to(&ra, 0xEB000000u, "in_alt", rom, &c, &pc);
    *c++ = A_CMP_IMM(6, 1); pc += 4;                /* a character made with Alt */
    ra_branch(&ra, "i_kf_literal", 0x0A000000u, rom, &c, &pc);
    ra_branch(&ra, "i_kf_alt_none", 0x8A000000u, rom, &c, &pc);
    *c++ = A_CMP_IMM(1, 0xFF); pc += 4;
    ra_branch(&ra, "i_kf_done_136", 0x0A000000u, rom, &c, &pc);
    /* c/keys.c puts it into the buffer: r1 = character, r2 = key, r6 = 1 if it
     * was made with Alt */
    uint32_t kf_typed = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    ra_patch_val(&ra, "i_kf_literal", kf_typed);
    *c++ = A_MOV_REG(0, 1); pc += 4;
    *c++ = A_MOV_REG(1, 2); pc += 4;
    *c++ = A_MOV_REG(2, 6); pc += 4;
    *c++ = A_STMDB(13, 0x1000u); pc += 4;
    oc_to(&ra, 0xEB000000u, "kc_typed", rom, &c, &pc);
    *c++ = A_LDMIA(13, 0x1000u); pc += 4;
    ra_branch(&ra, "i_kf_done_184", 0xEA000000u, rom, &c, &pc);
    uint32_t kf_ctrl_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_LDRB(3, 4, 12); pc += 4;
    *c++ = A_ORR_IMM(3, 3, 4); pc += 4;
    *c++ = A_STRB(3, 4, 12); pc += 4;
    ra_branch(&ra, "i_kf_ctrl_done", 0xEA000000u, rom, &c, &pc);
    uint32_t kf_alt_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_LDRB(3, 4, 12); pc += 4;
    *c++ = A_ORR_IMM(3, 3, 8); pc += 4;
    *c++ = A_STRB(3, 4, 12); pc += 4;
    ra_branch(&ra, "i_kf_alt_done", 0xEA000000u, rom, &c, &pc);
    uint32_t kf_shift = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_LDRB(3, 4, 12); pc += 4;
    *c++ = A_ORR_IMM(3, 3, 1); pc += 4;
    *c++ = A_STRB(3, 4, 12); pc += 4;
    ra_branch(&ra, "i_kf_done_200", 0xEA000000u, rom, &c, &pc);
    uint32_t kf_caps = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_LDRB(3, 4, 12); pc += 4;
    *c++ = A_EOR_IMM(3, 3, 2); pc += 4;
    *c++ = A_STRB(3, 4, 12); pc += 4;
    ra_branch(&ra, "i_kf_done_216", 0xEA000000u, rom, &c, &pc);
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
    *c++ = A_CMP_IMM(2, 0x4C); pc += 4;
    ra_branch(&ra, "i_kf_clshift_228", 0x0A000000u, rom, &c, &pc);
    *c++ = A_CMP_IMM(2, 0x58); pc += 4;
    ra_branch(&ra, "i_kf_clshift_236", 0x0A000000u, rom, &c, &pc);
    *c++ = A_CMP_IMM(2, 0x3B); pc += 4;
    ra_branch(&ra, "i_kf_clctrl_244", 0x0A000000u, rom, &c, &pc);
    *c++ = A_CMP_IMM(2, 0x61); pc += 4;
    ra_branch(&ra, "i_kf_clctrl_248", 0x0A000000u, rom, &c, &pc);
    *c++ = A_CMP_IMM(2, 0x5E); pc += 4;
    ra_branch(&ra, "i_kf_clalt_252", 0x0A000000u, rom, &c, &pc);
    *c++ = A_CMP_IMM(2, 0x60); pc += 4;
    ra_branch(&ra, "i_kf_clalt_256", 0x0A000000u, rom, &c, &pc);
    ra_branch(&ra, "i_kf_done_240", 0xEA000000u, rom, &c, &pc);
    uint32_t kf_clctrl_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_LDRB(3, 4, 12); pc += 4;
    *c++ = A_AND_IMM(3, 3, 0xFB); pc += 4;
    *c++ = A_STRB(3, 4, 12); pc += 4;
    ra_branch(&ra, "i_kf_clctrl_done", 0xEA000000u, rom, &c, &pc);
    uint32_t kf_clalt_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_LDRB(3, 4, 12); pc += 4;
    *c++ = A_AND_IMM(3, 3, 0xF7); pc += 4;
    *c++ = A_STRB(3, 4, 12); pc += 4;
    oc_to(&ra, 0xEB000000u, "in_alt_end", rom, &c, &pc);
    *c++ = A_CMP_IMM(6, 1); pc += 4;
    ra_branch(&ra, "i_kf_typed", 0x0A000000u, rom, &c, &pc);
    ra_branch(&ra, "i_kf_clalt_done", 0xEA000000u, rom, &c, &pc);
    uint32_t kf_clshift = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_LDRB(3, 4, 12); pc += 4;
    *c++ = A_AND_IMM(3, 3, 0xFE); pc += 4;
    *c++ = A_STRB(3, 4, 12); pc += 4;
    uint32_t kf_done = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_LDMIA(13, 0x47FFu); pc += 4;
    *c++ = A_MOV_REG(15, 14); pc += 4;
    /* key_scan: poll the KART and run the Archimedes keyboard protocol.
     *   keyboard HRST (&FF) -> reply RAK1 (&FE); RAK1 -> RAK2 (&FD);
     *   RAK2 -> SMAK (&33, enable the keys and the mouse);
     *   key data: first byte (&C0|row down, &D0|row up) -> BACK (&3F);
     *   second byte (&C0/&D0|column) -> key_feed(row << 4 | column,
     *   bit 7 set on release), then SMAK;
     *   mouse data: two bytes below &80, how far it has moved to the right
     *   and up, in 7 bits each -> BACK, then SMAK.  Its buttons are the keys
     *   &70 to &72.
     * State (0x16E0): +0 phase (0 = expect first byte, 1 = second byte of a
     * key, 2 = of the mouse), +1 first byte; the rest is in irq.h.
     * Preserves r1-r3 and r12; r0 is scratch. */
    uint32_t key_scan_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_STMDB(13, 0x500Eu); pc += 4;           /* r1-r3, r12, lr */
    *c++ = A_MOV_IMM(12, 0x32); pc += 4;
    *c++ = A_MOV_LSL(12, 12, 20); pc += 4;          /* IOC */
    *c++ = A_MOV_IMM(3, 0x16); pc += 4;
    *c++ = A_MOV_LSL(3, 3, 8); pc += 4;
    *c++ = A_ADD_IMM(3, 3, 0xE0); pc += 4;          /* r3 = KART state */
    uint32_t ks_loop = ra_label(&ra, "ks_loop", ROM_BASE_ADDR + (uint32_t)(c - rom) * 4);
    *c++ = A_LDRB(0, 12, 0x20); pc += 4;            /* IRQ status B */
    *c++ = A_TST_IMM(0, 0x80); pc += 4;             /* KART Rx full? */
    ra_branch(&ra, "ks_done_br", 0x0A000000u, rom, &c, &pc);
    *c++ = A_LDRB(0, 12, 4); pc += 4;               /* r0 = received byte */
    *c++ = A_CMP_IMM(0, 0xFF); pc += 4;
    *c++ = COND_EQ(A_MOV_IMM(1, 0xFE)); pc += 4;    /* HRST -> RAK1 */
    ra_branch(&ra, "ks_send_1", 0x0A000000u, rom, &c, &pc);
    *c++ = A_CMP_IMM(0, 0xFE); pc += 4;
    *c++ = COND_EQ(A_MOV_IMM(1, 0xFD)); pc += 4;    /* RAK1 -> RAK2 */
    ra_branch(&ra, "ks_send_2", 0x0A000000u, rom, &c, &pc);
    *c++ = A_CMP_IMM(0, 0xFD); pc += 4;
    *c++ = COND_EQ(A_MOV_IMM(1, 0x33)); pc += 4;    /* RAK2 -> SMAK */
    ra_branch(&ra, "ks_send_3", 0x0A000000u, rom, &c, &pc);
    *c++ = A_AND_IMM(1, 0, 0xE0); pc += 4;
    *c++ = A_CMP_IMM(1, 0xC0); pc += 4;             /* key data &C0-&DF? */
    ra_branch(&ra, "ks_not_key", 0x1A000000u, rom, &c, &pc);
    *c++ = A_LDRB(2, 3, 0); pc += 4;
    *c++ = A_CMP_IMM(2, 1); pc += 4;
    ra_branch(&ra, "ks_second_br", 0x0A000000u, rom, &c, &pc);
    *c++ = A_STRB(0, 3, 1); pc += 4;                /* save row byte */
    *c++ = A_MOV_IMM(2, 1); pc += 4;
    *c++ = A_STRB(2, 3, 0); pc += 4;                /* phase = 1 */
    *c++ = A_MOV_IMM(1, 0x3F); pc += 4;             /* BACK */
    ra_branch(&ra, "ks_send_4", 0xEA000000u, rom, &c, &pc);
    ra_label(&ra, "ks_moved", ROM_BASE_ADDR + (uint32_t)(c - rom) * 4);
    *c++ = A_CMP_IMM(0, 0x80); pc += 4;
    ra_branch(&ra, "ks_ignore", 0x2A000000u, rom, &c, &pc);
    *c++ = A_LDRB(2, 3, 0); pc += 4;
    *c++ = A_CMP_IMM(2, 2); pc += 4;
    *c++ = COND_NE(A_MOV_IMM(2, 2)); pc += 4;
    *c++ = COND_EQ(A_MOV_IMM(2, 0)); pc += 4;
    *c++ = A_STRB(2, 3, 0); pc += 4;
    *c++ = COND_NE(A_STRB(0, 3, 1)); pc += 4;
    *c++ = COND_NE(A_MOV_IMM(1, 0x3F)); pc += 4;    /* BACK */
    ra_branch(&ra, "ks_send_5", 0x1A000000u, rom, &c, &pc);
    *c++ = A_MOV_REG(1, 0); pc += 4;
    *c++ = A_LDRB(0, 3, 1); pc += 4;
    oc_to(&ra, 0xEB000000u, "ks_mouse_move", rom, &c, &pc);
    *c++ = A_MOV_IMM(1, 0x33); pc += 4;             /* SMAK */
    ra_branch(&ra, "ks_send_6", 0xEA000000u, rom, &c, &pc);
    ra_label(&ra, "ks_second", ROM_BASE_ADDR + (uint32_t)(c - rom) * 4);
    *c++ = A_MOV_IMM(2, 0); pc += 4;
    *c++ = A_STRB(2, 3, 0); pc += 4;                /* phase = 0 */
    *c++ = A_LDRB(2, 3, 1); pc += 4;
    *c++ = A_AND_IMM(2, 2, 0x0F); pc += 4;
    *c++ = A_MOV_LSL(2, 2, 4); pc += 4;             /* row << 4 */
    *c++ = A_AND_IMM(1, 0, 0x0F); pc += 4;
    *c++ = A_ORR_REG(2, 2, 1); pc += 4;             /* | column */
    *c++ = A_TST_IMM(0, 0x10); pc += 4;             /* &D0 = key up */
    *c++ = COND_NE(A_ORR_IMM(2, 2, 0x80)); pc += 4;
    /* Event 11: r1 = 0 up, 1 down; r2 = key number. */
    *c++ = A_STMDB(13, 0x0004u); pc += 4;
    *c++ = A_MOV_IMM(0, EV_KEY); pc += 4;
    *c++ = A_TST_IMM(2, 0x80); pc += 4;
    *c++ = COND_EQ(A_MOV_IMM(1, 1)); pc += 4;
    *c++ = COND_NE(A_MOV_IMM(1, 0)); pc += 4;
    *c++ = A_AND_IMM(2, 2, 0x7F); pc += 4;
    oc_to(&ra, 0xEB000000u, "iq_event", rom, &c, &pc);
    *c++ = A_LDMIA(13, 0x0004u); pc += 4;
    *c++ = A_AND_IMM(0, 2, 0x7F); pc += 4;
    *c++ = A_SUB_IMM(0, 0, 0x70); pc += 4;
    *c++ = A_CMP_IMM(0, 3); pc += 4;
    *c++ = A_MOV_REG(0, 2); pc += 4;
    oc_to(&ra, 0x3B000000u, "ks_mouse_button", rom, &c, &pc);
    *c++ = A_MOV_REG(0, 2); pc += 4;
    oc_to(&ra, 0xEB000000u, "ks_held", rom, &c, &pc);
    *c++ = A_MOV_REG(0, 2); pc += 4;
    *c++ = A_BL(pc, key_feed_pc); pc += 4;
    *c++ = A_MOV_IMM(1, 0x33); pc += 4;             /* SMAK */
    ra_label(&ra, "ks_send", ROM_BASE_ADDR + (uint32_t)(c - rom) * 4);
    *c++ = A_STRB(1, 12, 4); pc += 4;               /* KART transmit */
    ra_branch(&ra, "ks_loop_br", 0xEA000000u, rom, &c, &pc);
    uint32_t ks_done = ra_label(&ra, "ks_done", ROM_BASE_ADDR + (uint32_t)(c - rom) * 4);
    *c++ = A_LDMIA(13, 0x500Eu); pc += 4;
    *c++ = A_MOV_REG(15, 14); pc += 4;
    ra_patch_sym(&ra, "ks_done_br", "ks_done");
    ra_patch_sym(&ra, "ks_send_1", "ks_send");
    ra_patch_sym(&ra, "ks_send_2", "ks_send");
    ra_patch_sym(&ra, "ks_send_3", "ks_send");
    ra_patch_sym(&ra, "ks_send_4", "ks_send");
    ra_patch_sym(&ra, "ks_send_5", "ks_send");
    ra_patch_sym(&ra, "ks_send_6", "ks_send");
    ra_patch_sym(&ra, "ks_not_key", "ks_moved");
    ra_patch_sym(&ra, "ks_ignore", "ks_loop");
    ra_patch_sym(&ra, "ks_second_br", "ks_second");
    ra_patch_sym(&ra, "ks_loop_br", "ks_loop");
    (void)ks_loop; (void)ks_done;
    ra_patch_val(&ra, "i_kf_break_20", kf_break);
    ra_patch_val(&ra, "i_kf_shift_32", kf_shift);
    ra_patch_val(&ra, "i_kf_shift_40", kf_shift);
    ra_patch_val(&ra, "i_kf_caps_48", kf_caps);
    ra_patch_val(&ra, "i_kf_hi_60", kf_hi_small);
    ra_patch_val(&ra, "i_kf_hi_small", kf_hi);
    ra_patch_val(&ra, "i_kf_lo_small", kf_lo);
    ra_patch_val(&ra, "i_kf_lo_68", kf_lo);
    ra_patch_val(&ra, "i_kf_lo_88", kf_lo);
    ra_patch_val(&ra, "i_kf_lo_96", kf_lo);
    ra_patch_val(&ra, "i_kf_hi_100", kf_hi);
    ra_patch_val(&ra, "i_kf_load_116", kf_load);
    ra_patch_val(&ra, "i_kf_done_136", kf_done);
    ra_patch_val(&ra, "i_kf_ctrl_44", kf_ctrl_pc);
    ra_patch_val(&ra, "i_kf_ctrl_48", kf_ctrl_pc);
    ra_patch_val(&ra, "i_kf_alt_52", kf_alt_pc);
    ra_patch_val(&ra, "i_kf_alt_56", kf_alt_pc);
    ra_patch_val(&ra, "i_kf_esc", kf_esc_ok_pc);
    ra_patch_val(&ra, "i_kf_esc_off", kf_esc_ok_pc);
    ra_patch_val(&ra, "i_kf_ctrl_done", kf_done);
    ra_patch_val(&ra, "i_kf_esc_done", kf_done);
    ra_patch_val(&ra, "i_kf_break_off", kf_done);
    ra_patch_val(&ra, "i_kf_alt_done", kf_done);
    ra_patch_val(&ra, "i_kf_clctrl_244", kf_clctrl_pc);
    ra_patch_val(&ra, "i_kf_clctrl_248", kf_clctrl_pc);
    ra_patch_val(&ra, "i_kf_clalt_252", kf_clalt_pc);
    ra_patch_val(&ra, "i_kf_clalt_256", kf_clalt_pc);
    ra_patch_val(&ra, "i_kf_clctrl_done", kf_done);
    ra_patch_val(&ra, "i_kf_clalt_done", kf_done);
    ra_patch_val(&ra, "i_kf_alt_none", kf_done);
    ra_patch_val(&ra, "i_kf_typed", kf_typed);
    ra_patch_val(&ra, "i_kf_done_184", kf_done);
    ra_patch_val(&ra, "i_kf_done_200", kf_done);
    ra_patch_val(&ra, "i_kf_done_216", kf_done);
    ra_patch_val(&ra, "i_kf_clshift_228", kf_clshift);
    ra_patch_val(&ra, "i_kf_clshift_236", kf_clshift);
    ra_patch_val(&ra, "i_kf_done_240", kf_done);

    /* OS_ReadEscapeState (SWI &2C): R0 = pending escape (0/1).  The carry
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
    ra_branch(&ra, "i_readesc_done", 0xEA000000u, rom, &c, &pc);
    /* OS_WriteN: write R1 bytes from R0 through the console. */
    uint32_t writen_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_REG(4, 0);          pc += 4;
    *c++ = A_MOV_REG(5, 1);          pc += 4;
    uint32_t wn_loop = pc;
    *c++ = A_CMP_IMM(5, 0);          pc += 4;
    ra_branch(&ra, "i_wn_done", 0x0A000000u, rom, &c, &pc);
    *c++ = A_LDRB(0, 4, 0);          pc += 4;
    *c++ = A_SWI(OS_WriteC); pc += 4;   /* nested OS_WriteC */
    *c++ = A_ADD_IMM(4, 4, 1);       pc += 4;
    *c++ = A_SUB_IMM(5, 5, 1);       pc += 4;
    *c++ = A_B(pc, wn_loop);         pc += 4;
    uint32_t wn_done_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(2, 0x3BC);      pc += 4;
    *c++ = A_MOV_IMM(3, 1);          pc += 4;
    *c++ = A_STR(3, 2, 0);           pc += 4;
    ra_branch(&ra, "i_wn_finish", 0xEA000000u, rom, &c, &pc);
    ra_patch_val(&ra, "i_wn_done", wn_done_pc);

    /* OS_GenerateError: R0 -> error number word, then NUL-terminated text. */
    uint32_t generr_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_LDR(2, 0, 0);           pc += 4;
    *c++ = A_ADD_IMM(3, 0, 4);       pc += 4;   /* the text is in the block */
    *c++ = A_MOV_IMM(4, 0x1A);       pc += 4;
    *c++ = A_MOV_LSL(4, 4, 8);       pc += 4;
    *c++ = A_STR(2, 4, 0);           pc += 4;
    *c++ = A_STR(3, 4, 4);           pc += 4;
    *c++ = A_LDR(2, 4, 8);           pc += 4;
    *c++ = A_ADD_IMM(2, 2, 1);       pc += 4;
    *c++ = A_STR(2, 4, 8);           pc += 4;
    *c++ = A_MOV_REG(0, 4);          pc += 4;
    ra_branch(&ra, "i_generr_done", 0xEA000000u, rom, &c, &pc);

    /* OS_Exit: record the code and return to the supervisor prompt, unless
     * the program has an exit handler. */
    uint32_t exit_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    oc_to(&ra, 0xEB000000u, "oc_exit_handler", rom, &c, &pc);
    *c++ = A_MOV_IMM(2, 0x1A);       pc += 4;
    *c++ = A_MOV_LSL(2, 2, 8);       pc += 4;
    *c++ = A_STR(0, 2, 12);          pc += 4;   /* exit code */
    *c++ = A_MOV_IMM(3, 1);          pc += 4;
    *c++ = A_STR(3, 2, 16);          pc += 4;   /* exited marker */
    ra_branch(&ra, "i_exit_sup", 0xEA000000u, rom, &c, &pc);
    ra_patch_sym(&ra, "i_exit_sup", "sup_reenter");

    /* OS_GetEnv: r0 = command line, r1 = memory limit, r2 -> start time. */
    uint32_t getenv_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(0, R2_ENVSTR);  pc += 4;
    *c++ = A_MOV_IMM(1, 0x1700);     pc += 4;
    *c++ = A_LDR(1, 1, 0xA0);        pc += 4;   /* environment slot 0 */
    *c++ = A_MOV_IMM(2, 0xC00);      pc += 4;
    ra_branch(&ra, "i_getenv_done", 0xEA000000u, rom, &c, &pc);

    /* Read or write one ADFS sector: R5 = logical sector, with the drive in the
     * top three bits, R7 = address, which moves on.  In c/, through kernel.h. */
    adfs_read_pc = pc;
    ra_branch(&ra, "i_ar_c", 0xEA000000u, rom, &c, &pc);
    ra_patch_sym(&ra, "i_ar_c", "hd_read");
    adfs_write_pc = pc;
    ra_branch(&ra, "i_aw_c", 0xEA000000u, rom, &c, &pc);
    ra_patch_sym(&ra, "i_aw_c", "hd_write");

    uint32_t newline_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    oc_to(&ra, 0xEA000000u, "vd_newline", rom, &c, &pc);

    /* OS_Byte 117/118: read/write VDU variables. */
    uint32_t osbyte_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    oc_to(&ra, 0xEA000000u, "by_byte", rom, &c, &pc);
    ra_label(&ra, "by_old", ROM_BASE_ADDR + (uint32_t)(c - rom) * 4);
    *c++ = A_CMP_IMM(0, 0);          pc += 4;
    ra_branch(&ra, "i_osb_ver", 0x0A000000u, rom, &c, &pc);
    *c++ = A_CMP_IMM(0, 128);        pc += 4;
    ra_branch(&ra, "i_osb_buf", 0x0A000000u, rom, &c, &pc);
    *c++ = A_CMP_IMM(0, 129);        pc += 4;
    oc_to(&ra, 0x0A000000u, "in_inkey", rom, &c, &pc);
    *c++ = A_CMP_IMM(0, 198);        pc += 4;
    *c++ = COND_NE(A_CMP_IMM(0, 199)); pc += 4;
    oc_to(&ra, 0x0A000000u, "in_handles", rom, &c, &pc);
    *c++ = A_CMP_IMM(0, 124);        pc += 4;
    ra_branch(&ra, "i_osb_eclr", 0x0A000000u, rom, &c, &pc);
    *c++ = A_CMP_IMM(0, 125);        pc += 4;
    ra_branch(&ra, "i_osb_eset", 0x0A000000u, rom, &c, &pc);
    *c++ = A_CMP_IMM(0, 126);        pc += 4;
    ra_branch(&ra, "i_osb_eclr2", 0x0A000000u, rom, &c, &pc);
    *c++ = A_CMP_IMM(0, 229);        pc += 4;
    ra_branch(&ra, "i_osb_estat", 0x0A000000u, rom, &c, &pc);
    *c++ = A_CMP_IMM(0, 117);        pc += 4;
    ra_branch(&ra, "i_osb_read", 0x0A000000u, rom, &c, &pc);
    *c++ = A_CMP_IMM(0, 118);        pc += 4;
    ra_branch(&ra, "i_osb_write", 0x0A000000u, rom, &c, &pc);
    *c++ = A_CMP_IMM(0, 112);        pc += 4;
    ra_branch(&ra, "i_osb_wbank", 0x0A000000u, rom, &c, &pc);
    *c++ = A_CMP_IMM(0, 113);        pc += 4;
    ra_branch(&ra, "i_osb_dbank", 0x0A000000u, rom, &c, &pc);
    *c++ = A_CMP_IMM(0, 250);        pc += 4;
    ra_branch(&ra, "i_osb_rbank", 0x0A000000u, rom, &c, &pc);
    *c++ = A_CMP_IMM(0, 251);        pc += 4;
    ra_branch(&ra, "i_osb_rdbank", 0x0A000000u, rom, &c, &pc);
    *c++ = A_CMP_IMM(0, 135);        pc += 4;
    ra_branch(&ra, "i_osb_mode", 0x0A000000u, rom, &c, &pc);
    *c++ = A_CMP_IMM(0, 166);        pc += 4;
    ra_branch(&ra, "i_osb_wl", 0x0A000000u, rom, &c, &pc);
    *c++ = A_CMP_IMM(0, 167);        pc += 4;
    ra_branch(&ra, "i_osb_wb", 0x0A000000u, rom, &c, &pc);
    *c++ = A_CMP_IMM(0, 168);        pc += 4;
    ra_branch(&ra, "i_osb_wr", 0x0A000000u, rom, &c, &pc);
    *c++ = A_CMP_IMM(0, 169);        pc += 4;
    ra_branch(&ra, "i_osb_wt", 0x0A000000u, rom, &c, &pc);
    *c++ = A_CMP_IMM(0, 121);        pc += 4;
    ra_branch(&ra, "i_osb_key1", 0x0A000000u, rom, &c, &pc);
    *c++ = A_CMP_IMM(0, 122);        pc += 4;
    ra_branch(&ra, "i_osb_key2", 0x0A000000u, rom, &c, &pc);
    *c++ = A_CMP_IMM(0, 15);         pc += 4;
    ra_branch(&ra, "i_osb_fl1", 0x0A000000u, rom, &c, &pc);
    *c++ = A_CMP_IMM(0, 21);         pc += 4;
    ra_branch(&ra, "i_osb_fl2", 0x0A000000u, rom, &c, &pc);
    *c++ = A_CMP_IMM(0, 161);        pc += 4;
    ra_branch(&ra, "i_osb_pw", 0x0A000000u, rom, &c, &pc);
    *c++ = A_CMP_IMM(0, 162);        pc += 4;
    ra_branch(&ra, "i_osb_pr", 0x0A000000u, rom, &c, &pc);
    *c++ = A_CMP_IMM(0, 163);        pc += 4;
    ra_branch(&ra, "i_osb_pl", 0x0A000000u, rom, &c, &pc);
    *c++ = A_CMP_IMM(0, 164);        pc += 4;
    ra_branch(&ra, "i_osb_cr", 0x0A000000u, rom, &c, &pc);
    *c++ = A_CMP_IMM(0, 165);        pc += 4;
    ra_branch(&ra, "i_osb_cw", 0x0A000000u, rom, &c, &pc);
    *c++ = A_CMP_IMM(0, 160);        pc += 4;
    ra_branch(&ra, "i_osb_pal", 0x0A000000u, rom, &c, &pc);
    *c++ = A_CMP_IMM(0, 13);         pc += 4;   /* event disable */
    ra_branch(&ra, "i_osb_evd2", 0x0A000000u, rom, &c, &pc);
    *c++ = A_CMP_IMM(0, 14);         pc += 4;   /* event enable */
    ra_branch(&ra, "i_osb_eve2", 0x0A000000u, rom, &c, &pc);
    *c++ = A_MOV_IMM(2, 0);          pc += 4;
    ra_branch(&ra, "i_osb_done0", 0xEA000000u, rom, &c, &pc);
    uint32_t osb_read_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(3, 0x78);       pc += 4;
    *c++ = A_MOV_LSL(3, 3, 4);       pc += 4;
    *c++ = A_MOV_LSL(4, 1, 2);       pc += 4;
    *c++ = A_ADD_REG(3, 3, 4);       pc += 4;
    *c++ = A_LDR(2, 3, 0);           pc += 4;
    ra_branch(&ra, "i_osb_rdone", 0xEA000000u, rom, &c, &pc);
    uint32_t osb_write_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(3, 0x78);       pc += 4;
    *c++ = A_MOV_LSL(3, 3, 4);       pc += 4;
    *c++ = A_MOV_LSL(4, 1, 2);       pc += 4;
    *c++ = A_ADD_REG(3, 3, 4);       pc += 4;
    *c++ = A_STR(2, 3, 0);           pc += 4;
    *c++ = A_CMP_IMM(1, 6);          pc += 4;
    ra_branch(&ra, "i_osb_x", 0x0A000000u, rom, &c, &pc);
    *c++ = A_CMP_IMM(1, 7);          pc += 4;
    ra_branch(&ra, "i_osb_y", 0x0A000000u, rom, &c, &pc);
    ra_branch(&ra, "i_osb_wdone", 0xEA000000u, rom, &c, &pc);
    uint32_t osb_x_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_CMP_IMM(2, 79);         pc += 4;
    ra_branch(&ra, "i_osb_x_ok", 0xDA000000u, rom, &c, &pc);
    *c++ = A_MOV_IMM(2, 79);         pc += 4;
    uint32_t osb_x_ok_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(3, 0x70);       pc += 4;
    *c++ = A_STRB(2, 3, 0);          pc += 4;
    ra_branch(&ra, "i_osb_x_done", 0xEA000000u, rom, &c, &pc);
    uint32_t osb_y_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_CMP_IMM(2, 31);         pc += 4;
    ra_branch(&ra, "i_osb_y_ok", 0xDA000000u, rom, &c, &pc);
    *c++ = A_MOV_IMM(2, 31);         pc += 4;
    uint32_t osb_y_ok_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_LSL(3, 2, 3);       pc += 4;
    *c++ = A_MOV_IMM(4, 0x74);       pc += 4;
    *c++ = A_STRB(3, 4, 0);          pc += 4;
    ra_branch(&ra, "i_osb_ydone", 0xEA000000u, rom, &c, &pc);
    /* OS_Byte 112: select the VDU driver screen bank.  R1 is the bank
     * number (0 = default); the previous bank is returned in R1.  Banks are
     * ModeSize apart inside screen memory, and the VDU screen base follows
     * the selected bank so text is drawn into it. */
    uint32_t osb_wbank_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(3, 0x78);       pc += 4;
    *c++ = A_MOV_LSL(3, 3, 4);       pc += 4;   /* VDU block */
    *c++ = A_MOV_IMM(4, 0x7E);       pc += 4;
    *c++ = A_MOV_LSL(4, 4, 4);       pc += 4;   /* bank state 0x7E0 */
    *c++ = A_MOV_REG(5, 1);          pc += 4;
    *c++ = A_LDR(6, 3, 48);          pc += 4;   /* mode size */
    *c++ = A_MUL(7, 5, 6);           pc += 4;   /* bank offset */
    *c++ = A_LDR(8, 4, 0);           pc += 4;   /* previous bank */
    *c++ = A_ADD_REG(9, 7, 6);       pc += 4;
    *c++ = A_CMP_IMM(9, VIDEO_SIZE); pc += 4;
    ra_branch(&ra, "i_osb_wbank_bad", 0x8A000000u, rom, &c, &pc);
    *c++ = A_STR(5, 4, 0);           pc += 4;
    *c++ = A_MOV_REG(1, 8);          pc += 4;   /* return previous */
    *c++ = A_MOV_IMM(6, 2);          pc += 4;
    *c++ = A_MOV_LSL(6, 6, 24);      pc += 4;
    *c++ = A_ADD_IMM(6, 6, R2_SCREEN_OFF); pc += 4;
    *c++ = A_ADD_REG(6, 6, 7);       pc += 4;
    *c++ = A_STR(6, 3, 32);          pc += 4;   /* screen base */
    ra_branch(&ra, "i_osb_wbank_done", 0xEA000000u, rom, &c, &pc);
    uint32_t osb_wbank_bad_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_LDR(1, 4, 0);           pc += 4;   /* unchanged */
    ra_branch(&ra, "i_osb_wbank_bad_done", 0xEA000000u, rom, &c, &pc);
    /* OS_Byte 113: select the display hardware bank and reprogram MEMC
     * video DMA start/end.  R1 returns the previous display bank. */
    uint32_t osb_dbank_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(3, 0x78);       pc += 4;
    *c++ = A_MOV_LSL(3, 3, 4);       pc += 4;
    *c++ = A_MOV_IMM(4, 0x7E);       pc += 4;
    *c++ = A_MOV_LSL(4, 4, 4);       pc += 4;
    *c++ = A_MOV_REG(5, 1);          pc += 4;
    *c++ = A_LDR(6, 3, 48);          pc += 4;   /* mode size */
    *c++ = A_MUL(7, 5, 6);           pc += 4;
    *c++ = A_LDR(8, 4, 4);           pc += 4;   /* previous */
    *c++ = A_ADD_REG(9, 7, 6);       pc += 4;
    *c++ = A_CMP_IMM(9, VIDEO_SIZE); pc += 4;
    ra_branch(&ra, "i_osb_dbank_bad", 0x8A000000u, rom, &c, &pc);
    *c++ = A_STR(5, 4, 4);           pc += 4;
    *c++ = A_MOV_REG(1, 8);          pc += 4;
    *c++ = A_MOV_IMM(6, 0x36);       pc += 4;
    *c++ = A_MOV_LSL(6, 6, 20);      pc += 4;   /* MEMC base */
    *c++ = A_LSR_IMM(10, 7, 2);      pc += 4;   /* start / 16 * 4 */
    *c++ = A_MOV_IMM(8, 1);          pc += 4;
    *c++ = A_MOV_LSL(8, 8, 17);      pc += 4;
    *c++ = A_ADD_REG(10, 10, 8);     pc += 4;
    *c++ = A_ADD_IMM(10, 10, R2_SCREEN_OFF / 4); pc += 4;
    *c++ = A_ADD_REG(10, 10, 6);     pc += 4;
    *c++ = A_STR(10, 10, 0);         pc += 4;   /* vstart */
    *c++ = A_SUB_IMM(8, 10, 0x20000); pc += 4;
    *c++ = A_STR(8, 8, 0);           pc += 4;   /* vinit = vstart */
    *c++ = A_LSR_IMM(10, 9, 2);      pc += 4;   /* end / 16 * 4 */
    *c++ = A_MOV_IMM(8, 2);          pc += 4;
    *c++ = A_MOV_LSL(8, 8, 17);      pc += 4;
    *c++ = A_ADD_REG(10, 10, 8);     pc += 4;
    *c++ = A_ADD_IMM(10, 10, R2_SCREEN_OFF / 4); pc += 4;
    *c++ = A_ADD_REG(10, 10, 6);     pc += 4;
    *c++ = A_STR(10, 10, 0);         pc += 4;   /* vend */
    ra_branch(&ra, "i_osb_dbank_done", 0xEA000000u, rom, &c, &pc);
    uint32_t osb_dbank_bad_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_LDR(1, 4, 4);           pc += 4;
    ra_branch(&ra, "i_osb_dbank_bad_done", 0xEA000000u, rom, &c, &pc);
    /* OS_Byte 250/251: read the VDU and display banks. */
    uint32_t osb_rbank_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(3, 0x7E);       pc += 4;
    *c++ = A_MOV_LSL(3, 3, 4);       pc += 4;
    *c++ = A_LDR(1, 3, 0);           pc += 4;
    *c++ = A_LDR(2, 3, 4);           pc += 4;
    ra_branch(&ra, "i_osb_rbank_done", 0xEA000000u, rom, &c, &pc);
    uint32_t osb_rdbank_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(3, 0x7E);       pc += 4;
    *c++ = A_MOV_LSL(3, 3, 4);       pc += 4;
    *c++ = A_LDR(1, 3, 4);           pc += 4;
    *c++ = A_LDR(2, 3, 0);           pc += 4;
    ra_branch(&ra, "i_osb_rdbank_done", 0xEA000000u, rom, &c, &pc);
    /* OS_Byte 135: return the screen mode in R2 (R1 = character under the
     * cursor; this console has no readable glyph buffer, so 0). */
    uint32_t osb_mode_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(3, 0x78);       pc += 4;
    *c++ = A_MOV_LSL(3, 3, 4);       pc += 4;
    *c++ = A_LDR(2, 3, 36);          pc += 4;
    *c++ = A_MOV_IMM(1, 0);          pc += 4;
    ra_branch(&ra, "i_osb_mode_done", 0xEA000000u, rom, &c, &pc);
    uint32_t osb_wl_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(3, 0x78);       pc += 4;
    *c++ = A_MOV_LSL(3, 3, 4);       pc += 4;
    *c++ = A_LDR(2, 3, 8);           pc += 4;
    *c++ = A_STR(1, 3, 8);           pc += 4;
    ra_branch(&ra, "i_osb_wl_done", 0xEA000000u, rom, &c, &pc);
    uint32_t osb_wb_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(3, 0x78);       pc += 4;
    *c++ = A_MOV_LSL(3, 3, 4);       pc += 4;
    *c++ = A_LDR(2, 3, 12);          pc += 4;
    *c++ = A_STR(1, 3, 12);          pc += 4;
    ra_branch(&ra, "i_osb_wb_done", 0xEA000000u, rom, &c, &pc);
    uint32_t osb_wr_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(3, 0x78);       pc += 4;
    *c++ = A_MOV_LSL(3, 3, 4);       pc += 4;
    *c++ = A_LDR(2, 3, 16);          pc += 4;
    *c++ = A_STR(1, 3, 16);          pc += 4;
    ra_branch(&ra, "i_osb_wr_done", 0xEA000000u, rom, &c, &pc);
    uint32_t osb_wt_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(3, 0x78);       pc += 4;
    *c++ = A_MOV_LSL(3, 3, 4);       pc += 4;
    *c++ = A_LDR(2, 3, 20);          pc += 4;
    *c++ = A_STR(1, 3, 20);          pc += 4;
    ra_branch(&ra, "i_osb_wt_done", 0xEA000000u, rom, &c, &pc);
    uint32_t osb_key_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_BL(pc, key_scan_pc); pc += 4;
    *c++ = A_AND_IMM(1, 1, 0x7F); pc += 4;
    *c++ = A_MOV_IMM(4, 0x16); pc += 4;
    *c++ = A_MOV_LSL(4, 4, 8); pc += 4;
    *c++ = A_ADD_IMM(4, 4, 0xB0); pc += 4;
    uint32_t osb_key_loop_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_CMP_IMM(1, 128); pc += 4;
    ra_branch(&ra, "i_osb_nokey", 0xAA000000u, rom, &c, &pc);
    *c++ = A_MOV_REG(5, 1); pc += 4;
    *c++ = A_LSR_IMM(5, 5, 3); pc += 4;
    *c++ = A_AND_IMM(6, 1, 7); pc += 4;
    *c++ = A_MOV_IMM(7, 1); pc += 4;
    *c++ = A_MOV_LSL_REG(7, 7, 6); pc += 4;
    *c++ = A_ADD_REG(5, 5, 4); pc += 4;
    *c++ = A_LDRB(0, 5, 0); pc += 4;
    *c++ = A_TST_REG(0, 7); pc += 4;
    ra_branch(&ra, "i_osb_key_bne", 0x1A000000u, rom, &c, &pc);
    *c++ = A_ADD_IMM(1, 1, 1); pc += 4;
    ra_branch(&ra, "i_osb_key_loop", 0xEA000000u, rom, &c, &pc);
    uint32_t osb_key_found_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(2, 0); pc += 4;
    ra_branch(&ra, "i_osb_key_done", 0xEA000000u, rom, &c, &pc);
    uint32_t osb_key_none_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(1, 0xFF); pc += 4;
    *c++ = A_MOV_IMM(2, 0); pc += 4;
    ra_branch(&ra, "i_osb_nokey_done", 0xEA000000u, rom, &c, &pc);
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
    ra_branch(&ra, "i_osb_flush_done", 0x0A000000u, rom, &c, &pc);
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
    ra_branch(&ra, "i_osb_flush_done2", 0xEA000000u, rom, &c, &pc);
    /* OS_Byte 164/165: read/write the CMOS RAM file at 0xD00 (moved off
     * 161/162, which are now palette forms). */
    uint32_t osb_cr_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(3, 0xD0);       pc += 4;
    *c++ = A_MOV_LSL(3, 3, 4);       pc += 4;   /* 0xD00 */
    *c++ = A_ADD_REG(3, 3, 1);       pc += 4;   /* + address */
    *c++ = A_LDRB(2, 3, 0);          pc += 4;
    ra_branch(&ra, "i_osb_cr_done", 0xEA000000u, rom, &c, &pc);
    uint32_t osb_cw_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(3, 0xD0);       pc += 4;
    *c++ = A_MOV_LSL(3, 3, 4);       pc += 4;
    *c++ = A_ADD_REG(3, 3, 1);       pc += 4;
    *c++ = A_STRB(2, 3, 0);          pc += 4;
    ra_branch(&ra, "i_osb_cw_done", 0xEA000000u, rom, &c, &pc);
    /* OS_Byte 160: read/write the logical -> physical palette map. */
    uint32_t osb_pal_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_CMP_IMM(1, 16);         pc += 4;
    ra_branch(&ra, "i_osb_pal_bad", 0xAA000000u, rom, &c, &pc);
    *c++ = A_MOV_IMM(3, 0x1B);       pc += 4;
    *c++ = A_MOV_LSL(3, 3, 8);       pc += 4;   /* 0x1B00 */
    *c++ = A_ADD_IMM(3, 3, 0x80);    pc += 4;   /* 0x1B80 */
    *c++ = A_ADD_REG(3, 3, 1);       pc += 4;
    *c++ = A_LDRB(4, 3, 0);          pc += 4;   /* old physical */
    *c++ = A_CMP_IMM(2, 0);          pc += 4;
    ra_branch(&ra, "i_osb_pal_read", 0x0A000000u, rom, &c, &pc);
    *c++ = A_STRB(2, 3, 0);          pc += 4;
    uint32_t osb_pal_read_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_REG(2, 4);          pc += 4;
    ra_branch(&ra, "i_osb_pal_done", 0xEA000000u, rom, &c, &pc);
    /* OS_Byte 161: write physical palette entry.  R1 = index 0-15,
     * R2 = 12-bit BGR colour; stored at 0x1B00+4*idx, programmed into the
     * VIDC palette register, old value returned in R2. */
    uint32_t osb_pw_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_CMP_IMM(1, 16);         pc += 4;
    ra_branch(&ra, "i_osb_pw_bad", 0xAA000000u, rom, &c, &pc);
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
    ra_branch(&ra, "i_osb_pw_done", 0xEA000000u, rom, &c, &pc);
    /* OS_Byte 162: read physical palette entry.  R1 = index -> R2 = colour. */
    uint32_t osb_pr_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_CMP_IMM(1, 16);         pc += 4;
    ra_branch(&ra, "i_osb_pr_bad", 0xAA000000u, rom, &c, &pc);
    *c++ = A_MOV_IMM(3, 0x1B);       pc += 4;
    *c++ = A_MOV_LSL(3, 3, 8);       pc += 4;   /* 0x1B00 */
    *c++ = A_MOV_LSL(4, 1, 2);       pc += 4;
    *c++ = A_ADD_REG(3, 3, 4);       pc += 4;
    *c++ = A_LDR(2, 3, 0);           pc += 4;
    ra_branch(&ra, "i_osb_pr_done", 0xEA000000u, rom, &c, &pc);
    /* OS_Byte 163: read palette entry via the logical map.  R1 = logical
     * index -> R2 = colour of the mapped physical entry. */
    uint32_t osb_pl_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_CMP_IMM(1, 16);         pc += 4;
    ra_branch(&ra, "i_osb_pl_bad", 0xAA000000u, rom, &c, &pc);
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
    ra_branch(&ra, "i_osb_pl_done", 0xEA000000u, rom, &c, &pc);
    uint32_t osb_pal_bad_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(2, 0);          pc += 4;
    ra_patch_val(&ra, "i_osb_pal_bad", osb_pal_bad_pc);
    ra_patch_val(&ra, "i_osb_pal_read", osb_pal_read_pc);
    uint32_t osb_buf_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    oc_to(&ra, 0xEB000000u, "iq_keys", rom, &c, &pc);
    *c++ = A_MOV_IMM(3, 0x16); pc += 4;
    *c++ = A_MOV_LSL(3, 3, 8); pc += 4;
    *c++ = A_ADD_IMM(3, 3, 0x80); pc += 4;
    *c++ = A_LDRB(1, 3, 8); pc += 4;
    *c++ = A_MOV_IMM(2, 0); pc += 4;
    ra_branch(&ra, "i_osb_buf_done", 0xEA000000u, rom, &c, &pc);
    uint32_t osb_eclr_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(1, 0x16); pc += 4;
    *c++ = A_MOV_LSL(1, 1, 8); pc += 4;
    *c++ = A_ADD_IMM(1, 1, 0xC0); pc += 4;
    *c++ = A_LDRB(2, 1, 0); pc += 4;
    *c++ = A_BIC_IMM(3, 2, 1); pc += 4;
    *c++ = A_STRB(3, 1, 0); pc += 4;
    *c++ = A_CMP_IMM(0, 126); pc += 4;
    oc_to(&ra, 0x0B000000u, "in_escaped", rom, &c, &pc);
    *c++ = A_CMP_IMM(0, 126); pc += 4;
    *c++ = COND_EQ(A_TST_IMM(2, 1)); pc += 4;
    *c++ = COND_NE(A_CMP_IMM(0, 126)); pc += 4;      /* EQ: 126 cleared one */
    *c++ = A_MOV_IMM(1, 0); pc += 4;
    *c++ = COND_EQ(A_MOV_IMM(1, 0xFF)); pc += 4;
    *c++ = A_MOV_IMM(2, 0); pc += 4;
    ra_branch(&ra, "i_osb_eclr_done", 0xEA000000u, rom, &c, &pc);
    uint32_t osb_eset_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(1, 0x16); pc += 4;
    *c++ = A_MOV_LSL(1, 1, 8); pc += 4;
    *c++ = A_ADD_IMM(1, 1, 0xC0); pc += 4;
    *c++ = A_LDRB(2, 1, 0); pc += 4;
    *c++ = A_ORR_IMM(2, 2, 1); pc += 4;
    *c++ = A_STRB(2, 1, 0); pc += 4;
    /* Call the installed escape handler (env slot) in SVC mode. */
    *c++ = A_STMDB(13, 0x1FFFu); pc += 4;
    oc_to(&ra, 0xEB000000u, "iq_escape", rom, &c, &pc);
    *c++ = A_LDMIA(13, 0x1FFFu); pc += 4;
    *c++ = A_MOV_IMM(2, 0); pc += 4;
    ra_branch(&ra, "i_osb_eset_done", 0xEA000000u, rom, &c, &pc);
    uint32_t osb_estat_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(1, 0x16); pc += 4;
    *c++ = A_MOV_LSL(1, 1, 8); pc += 4;
    *c++ = A_ADD_IMM(1, 1, 0xC0); pc += 4;
    *c++ = A_LDRB(2, 1, 0); pc += 4;
    *c++ = A_AND_IMM(2, 2, 1); pc += 4;
    *c++ = A_MOV_REG(1, 2); pc += 4;
    *c++ = A_MOV_IMM(2, 0); pc += 4;
    ra_branch(&ra, "i_osb_estat_done", 0xEA000000u, rom, &c, &pc);
    /* OS_Byte 13/14: disable/enable event R1.  How often it was enabled is
     * counted in a byte at 0x1AC0 + R1; the bits at 0x1AA0 say which counts are
     * not 0.  R1 comes back as the count before. */
    uint32_t osb_ev_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(3, 0x1A);      pc += 4;
    *c++ = A_MOV_LSL(3, 3, 8);      pc += 4;
    *c++ = A_ADD_IMM(3, 3, 0xA0);   pc += 4;   /* 0x1AA0 mask */
    *c++ = A_AND_IMM(1, 1, 31);     pc += 4;
    *c++ = A_MOV_IMM(4, 1);         pc += 4;
    *c++ = A_MOV_LSL_REG(4, 4, 1);  pc += 4;   /* bit = 1 << R1 */
    *c++ = A_ADD_IMM(3, 3, 0x20);   pc += 4;   /* 0x1AC0 counts */
    *c++ = A_ADD_REG(5, 3, 1);      pc += 4;
    *c++ = A_LDRB(1, 5, 0);         pc += 4;
    *c++ = A_MOV_REG(2, 1);         pc += 4;
    *c++ = A_CMP_IMM(0, 14);        pc += 4;
    ra_branch(&ra, "i_osb_ev_off", 0x1A000000u, rom, &c, &pc);
    *c++ = A_CMP_IMM(1, 255);       pc += 4;
    *c++ = (A_ADD_IMM(2, 1, 1) & 0x0FFFFFFFu) | 0x10000000u; pc += 4; /* NE: one more */
    ra_branch(&ra, "i_osb_ev_store", 0xEA000000u, rom, &c, &pc);
    uint32_t osb_ev_off_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_CMP_IMM(1, 0);         pc += 4;
    *c++ = (A_SUB_IMM(2, 1, 1) & 0x0FFFFFFFu) | 0x10000000u; pc += 4; /* NE: one less */
    uint32_t osb_ev_store_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_STRB(2, 5, 0);         pc += 4;
    *c++ = A_SUB_IMM(3, 3, 0x20);   pc += 4;
    *c++ = A_LDR(5, 3, 0);          pc += 4;
    *c++ = A_BIC_REG(5, 5, 4);      pc += 4;
    *c++ = A_CMP_IMM(2, 0);         pc += 4;
    *c++ = (A_ORR_REG(5, 5, 4) & 0x0FFFFFFFu) | 0x10000000u; pc += 4;
    *c++ = A_STR(5, 3, 0);          pc += 4;
    ra_branch(&ra, "i_osb_ev_done", 0xEA000000u, rom, &c, &pc);
    ra_patch_val(&ra, "i_osb_ev_off", osb_ev_off_pc);
    ra_patch_val(&ra, "i_osb_ev_store", osb_ev_store_pc);
    uint32_t osb_done_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    ra_patch_val(&ra, "i_osb_pal_done", osb_done_pc);
    int i_osb_exit = (int)(c - rom); *c++ = A_B(pc, 0); pc += 4;

    /* OS_Byte 0: R1=1 returns machine type 6; R2 is corrupted to zero. */
    uint32_t osb_version_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_CMP_IMM(1, 1);          pc += 4;
    ra_branch(&ra, "i_osb_v1", 0x1A000000u, rom, &c, &pc);
    *c++ = A_MOV_IMM(1, 6);          pc += 4;
    uint32_t osb_v_done_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(2, 0);          pc += 4;
    ra_branch(&ra, "i_osb_vret", 0xEA000000u, rom, &c, &pc);
    ra_patch_val(&ra, "i_osb_read", osb_read_pc);
    ra_patch_val(&ra, "i_osb_write", osb_write_pc);
    ra_patch_val(&ra, "i_osb_buf", osb_buf_pc);
    ra_patch_val(&ra, "i_osb_eclr", osb_eclr_pc);
    ra_patch_val(&ra, "i_osb_eset", osb_eset_pc);
    ra_patch_val(&ra, "i_osb_eclr2", osb_eclr_pc);
    ra_patch_val(&ra, "i_osb_estat", osb_estat_pc);
    ra_patch_val(&ra, "i_osb_eclr_done", osb_done_pc);
    ra_patch_val(&ra, "i_osb_eset_done", osb_done_pc);
    ra_patch_val(&ra, "i_osb_estat_done", osb_done_pc);
    ra_patch_val(&ra, "i_osb_buf_done", osb_done_pc);
    ra_patch_val(&ra, "i_osb_ver", osb_version_pc);
    ra_patch_val(&ra, "i_osb_v1", osb_v_done_pc);
    ra_patch_val(&ra, "i_osb_vret", ROM_BASE_ADDR + (uint32_t)i_osb_exit * 4);
    ra_patch_val(&ra, "i_osb_done0", osb_done_pc);
    rom[i_osb_ev_dis] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_osb_ev_dis * 4, osb_ev_pc);
    ra_patch_val(&ra, "i_osb_evd2", osb_ev_pc);
    ra_patch_val(&ra, "i_osb_eve2", osb_ev_pc);
    rom[i_osb_ev_en]  = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_osb_ev_en * 4, osb_ev_pc);
    ra_patch_val(&ra, "i_osb_ev_done", osb_done_pc);
    ra_patch_val(&ra, "i_osb_rdone", osb_done_pc);
    ra_patch_val(&ra, "i_osb_wl", osb_wl_pc);
    ra_patch_val(&ra, "i_osb_wb", osb_wb_pc);
    ra_patch_val(&ra, "i_osb_wr", osb_wr_pc);
    ra_patch_val(&ra, "i_osb_wt", osb_wt_pc);
    ra_patch_val(&ra, "i_osb_wl_done", osb_done_pc);
    ra_patch_val(&ra, "i_osb_wb_done", osb_done_pc);
    ra_patch_val(&ra, "i_osb_wr_done", osb_done_pc);
    ra_patch_val(&ra, "i_osb_key1", osb_key_pc);
    ra_patch_val(&ra, "i_osb_key2", osb_key_pc);
    ra_patch_val(&ra, "i_osb_nokey", osb_key_none_pc);
    ra_patch_val(&ra, "i_osb_key_bne", osb_key_found_pc);
    ra_patch_val(&ra, "i_osb_key_loop", osb_key_loop_pc);
    ra_patch_val(&ra, "i_osb_fl1", osb_flush_pc);
    ra_patch_val(&ra, "i_osb_fl2", osb_flush_pc);
    ra_patch_val(&ra, "i_osb_cr", osb_cr_pc);
    ra_patch_val(&ra, "i_osb_pal", osb_pal_pc);
    ra_patch_val(&ra, "i_osb_cw", osb_cw_pc);
    ra_patch_val(&ra, "i_osb_pw", osb_pw_pc);
    ra_patch_val(&ra, "i_osb_pr", osb_pr_pc);
    ra_patch_val(&ra, "i_osb_pl", osb_pl_pc);
    ra_patch_val(&ra, "i_osb_pw_bad", osb_done_pc);
    ra_patch_val(&ra, "i_osb_pr_bad", osb_done_pc);
    ra_patch_val(&ra, "i_osb_pl_bad", osb_done_pc);
    ra_patch_val(&ra, "i_osb_pw_done", osb_done_pc);
    ra_patch_val(&ra, "i_osb_pr_done", osb_done_pc);
    ra_patch_val(&ra, "i_osb_pl_done", osb_done_pc);
    ra_patch_val(&ra, "i_osb_cr_done", osb_done_pc);
    ra_patch_val(&ra, "i_osb_cw_done", osb_done_pc);
    ra_patch_val(&ra, "i_osb_key_done", osb_done_pc);
    ra_patch_val(&ra, "i_osb_nokey_done", osb_done_pc);
    ra_patch_val(&ra, "i_osb_flush_done", osb_flush_done_pc);
    ra_patch_val(&ra, "i_osb_flush_done2", osb_done_pc);
    ra_patch_val(&ra, "i_osb_wt_done", osb_done_pc);
    ra_patch_val(&ra, "i_osb_wdone", osb_done_pc);
    ra_patch_val(&ra, "i_osb_x", osb_x_pc);
    ra_patch_val(&ra, "i_osb_y", osb_y_pc);
    ra_patch_val(&ra, "i_osb_x_ok", osb_x_ok_pc);
    ra_patch_val(&ra, "i_osb_x_done", osb_done_pc);
    ra_patch_val(&ra, "i_osb_y_ok", osb_y_ok_pc);
    ra_patch_val(&ra, "i_osb_ydone", osb_done_pc);
    ra_patch_val(&ra, "i_osb_wbank", osb_wbank_pc);
    ra_patch_val(&ra, "i_osb_wbank_bad", osb_wbank_bad_pc);
    ra_patch_val(&ra, "i_osb_wbank_done", osb_done_pc);
    ra_patch_val(&ra, "i_osb_wbank_bad_done", osb_done_pc);
    ra_patch_val(&ra, "i_osb_dbank", osb_dbank_pc);
    ra_patch_val(&ra, "i_osb_dbank_bad", osb_dbank_bad_pc);
    ra_patch_val(&ra, "i_osb_dbank_done", osb_done_pc);
    ra_patch_val(&ra, "i_osb_dbank_bad_done", osb_done_pc);
    ra_patch_val(&ra, "i_osb_rbank", osb_rbank_pc);
    ra_patch_val(&ra, "i_osb_rbank_done", osb_done_pc);
    ra_patch_val(&ra, "i_osb_rdbank", osb_rdbank_pc);
    ra_patch_val(&ra, "i_osb_rdbank_done", osb_done_pc);
    ra_patch_val(&ra, "i_osb_mode", osb_mode_pc);
    ra_patch_val(&ra, "i_osb_mode_done", osb_done_pc);

    /* OS_Word 0: read a VDU variable into [R1+4]. */
    uint32_t osword_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    oc_to(&ra, 0xEA000000u, "cs_word", rom, &c, &pc);
    ra_label(&ra, "cs_word_old", ROM_BASE_ADDR + (uint32_t)(c - rom) * 4);
    *c++ = A_CMP_IMM(0, 11);         pc += 4;
    ra_branch(&ra, "i_osw_rp", 0x0A000000u, rom, &c, &pc);
    *c++ = A_CMP_IMM(0, 0xFF);       pc += 4;   /* for the prompt */
    *c++ = A_MOV_IMM(4, 0x1A00);     pc += 4;
    *c++ = COND_EQ(A_LDR(4, 4, 28)); pc += 4;
    *c++ = COND_EQ(A_CMP_IMM(3, 0xEB)); pc += 4;    /* and *Obey only */
    *c++ = COND_EQ(A_MOV_IMM(4, 0)); pc += 4;
    *c++ = A_CMP_IMM(0, 0xFF);       pc += 4;
    *c++ = COND_EQ(A_CMP_IMM(4, 0)); pc += 4;
    oc_to(&ra, 0x0A000000u, "ob_word", rom, &c, &pc);
    *c++ = A_CMP_IMM(0, 12);         pc += 4;
    ra_branch(&ra, "i_osw_wp", 0x0A000000u, rom, &c, &pc);
    *c++ = A_CMP_IMM(0, 21);         pc += 4;
    ra_branch(&ra, "i_osw_mouse", 0x0A000000u, rom, &c, &pc);
    oc_to(&ra, 0xEA000000u, "ck_word", rom, &c, &pc);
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
    ra_branch(&ra, "i_osw_rp_done", 0xEA000000u, rom, &c, &pc);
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
    ra_branch(&ra, "i_osw_wp_done", 0xEA000000u, rom, &c, &pc);
    /* OS_Word 21: mouse driver (R200-D03).  Block: +0 = sub-reason (byte).
     *   0 read state  -> +4 buttons, +8 x, +12 y (words)
     *   1 set position <- +8 x, +12 y
     *   6 read active -> +4
     *   7 set active  <- +4
     * State lives at logical 0x1A80 (buttons/x/y/active words).  Hardware
     * quadrature and pointer shape/bounding box (R200-I01/I04) are not
     * modelled; this is the documented synthetic subset. */
    uint32_t osw_mouse_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_LDRB(2, 1, 0);          pc += 4;   /* sub-reason */
    *c++ = A_MOV_IMM(4, 0x1A);       pc += 4;
    *c++ = A_MOV_LSL(4, 4, 8);       pc += 4;   /* 0x1A00 */
    *c++ = A_ADD_IMM(4, 4, 0x80);    pc += 4;   /* 0x1A80 state base */
    *c++ = A_CMP_IMM(2, 0);          pc += 4;
    ra_branch(&ra, "i_osw_m_read", 0x0A000000u, rom, &c, &pc);
    *c++ = A_CMP_IMM(2, 1);          pc += 4;
    ra_branch(&ra, "i_osw_m_set", 0x0A000000u, rom, &c, &pc);
    *c++ = A_CMP_IMM(2, 6);          pc += 4;
    ra_branch(&ra, "i_osw_m_act", 0x0A000000u, rom, &c, &pc);
    *c++ = A_CMP_IMM(2, 7);          pc += 4;
    ra_branch(&ra, "i_osw_m_sact", 0x0A000000u, rom, &c, &pc);
    ra_branch(&ra, "i_osw_m_done", 0xEA000000u, rom, &c, &pc);
    uint32_t osw_m_read_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_MOV_IMM(5, 0x32);       pc += 4;
    *c++ = A_MOV_LSL(5, 5, 20);      pc += 4;   /* 0x03200000 IOC */
    *c++ = A_LDRB(3, 5, 0x08);       pc += 4;   /* IOC_MOUSE buttons */
    *c++ = A_STR(3, 1, 4);           pc += 4;
    *c++ = A_STR(3, 4, 0);           pc += 4;   /* mirror into state */
    *c++ = A_LDR(3, 4, 4);           pc += 4;   /* x */
    *c++ = A_STR(3, 1, 8);           pc += 4;
    *c++ = A_LDR(3, 4, 8);           pc += 4;   /* y */
    *c++ = A_STR(3, 1, 12);          pc += 4;
    ra_branch(&ra, "i_osw_m_read_done", 0xEA000000u, rom, &c, &pc);
    uint32_t osw_m_set_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_LDR(3, 1, 8);           pc += 4;   /* x */
    *c++ = A_STR(3, 4, 4);           pc += 4;
    *c++ = A_LDR(3, 1, 12);          pc += 4;   /* y */
    *c++ = A_STR(3, 4, 8);           pc += 4;
    ra_branch(&ra, "i_osw_m_set_done", 0xEA000000u, rom, &c, &pc);
    uint32_t osw_m_act_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_LDR(3, 4, 12);          pc += 4;   /* active */
    *c++ = A_STR(3, 1, 4);           pc += 4;
    ra_branch(&ra, "i_osw_m_act_done", 0xEA000000u, rom, &c, &pc);
    uint32_t osw_m_sact_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_LDR(3, 1, 4);           pc += 4;   /* active */
    *c++ = A_STR(3, 4, 12);          pc += 4;
    ra_branch(&ra, "i_osw_m_sact_done", 0xEA000000u, rom, &c, &pc);
    uint32_t osw_done_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    ra_branch(&ra, "i_osw_exit", 0xEA000000u, rom, &c, &pc);
    ra_patch_val(&ra, "i_osw_rp", osw_rp_pc);
    ra_patch_val(&ra, "i_osw_wp", osw_wp_pc);
    ra_patch_val(&ra, "i_osw_rp_done", osw_done_pc);
    ra_patch_val(&ra, "i_osw_wp_done", osw_done_pc);
    ra_patch_val(&ra, "i_osw_mouse", osw_mouse_pc);
    ra_patch_val(&ra, "i_osw_m_read", osw_m_read_pc);
    ra_patch_val(&ra, "i_osw_m_set", osw_m_set_pc);
    ra_patch_val(&ra, "i_osw_m_act", osw_m_act_pc);
    ra_patch_val(&ra, "i_osw_m_sact", osw_m_sact_pc);
    ra_patch_val(&ra, "i_osw_m_done", osw_done_pc);
    ra_patch_val(&ra, "i_osw_m_read_done", osw_done_pc);
    ra_patch_val(&ra, "i_osw_m_set_done", osw_done_pc);
    ra_patch_val(&ra, "i_osw_m_act_done", osw_done_pc);
    ra_patch_val(&ra, "i_osw_m_sact_done", osw_done_pc);

    /* OS_ReadVduVariables: R0 = list of variables (-1 terminated), R1 = out. */
    uint32_t readvdu_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    oc_to(&ra, 0xEA000000u, "vd_vars", rom, &c, &pc);

    uint32_t done_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    oc_to(&ra, 0xEB000000u, "iq_poll", rom, &c, &pc);
    *c++ = A_LDMIA(13, 0x47F0u);    pc += 4;   /* r4-r10, lr */
    *c++ = A_LDMIA(13, 0x1800u);    pc += 4;   /* r11 = raise count, r12 = number */
    /* An error was raised if the count moved. */
    *c++ = A_STMDB(13, 0x0001u);    pc += 4;
    *c++ = A_MOV_IMM(0, 0x1A00);    pc += 4;
    *c++ = A_LDR(0, 0, 8);          pc += 4;
    *c++ = A_CMP_R(0, 11);          pc += 4;
    *c++ = A_LDMIA(13, 0x0001u);    pc += 4;
    ra_branch(&ra, "swi_ret_err", 0x1A000000u, rom, &c, &pc);
    *c++ = A_BIC_IMM(14, 14, 0x10000000u); pc += 4;   /* success: V clear */
    *c++ = A_CMP_IMM(12, 0);        pc += 4;
    *c++ = COND_MI(A_LDM_NOWB(13, 0x000Fu)); pc += 4; /* SWI_KEEP: r0-r3 */
    *c++ = A_BIC_IMM(11, 12, OS_X); pc += 4;
    *c++ = A_CMP_IMM(11, OS_CLI);   pc += 4;
    *c++ = COND_EQ(A_LDM_NOWB(13, 0x000Fu)); pc += 4;
    *c++ = A_CMP_IMM(11, OS_Byte);  pc += 4;   /* only r1 and r2 change */
    *c++ = COND_EQ(A_LDR(0, 13, 0)); pc += 4;
    *c++ = COND_EQ(A_LDR(3, 13, 12)); pc += 4;
    ra_label(&ra, "swi_ret", ROM_BASE_ADDR + (uint32_t)(c - rom) * 4);
    *c++ = A_ADD_IMM(13, 13, 16);   pc += 4;
    oc_to(&ra, 0xEA000000u, "iq_swi_end", rom, &c, &pc);
    /* Error.  The kernel's own SVC-mode calls get r0 from the handler and V
     * set.  Programs and modules get r0 -> a RISC OS error block (number, then
     * text).  A program that did not use the X form is stopped, as the
     * default RISC OS error handler does; the prompt prints the text. */
    ra_label(&ra, "swi_ret_err_pc", ROM_BASE_ADDR + (uint32_t)(c - rom) * 4);
    ra_patch_sym(&ra, "swi_ret_err", "swi_ret_err_pc");
    *c++ = 0xE99D000Eu;             pc += 4;   /* LDMIB r13,{r1-r3}: an error keeps them */
    *c++ = A_ORR_IMM(14, 14, 0x10000000u); pc += 4;
    *c++ = A_TST_IMM(14, 3);        pc += 4;
    *c++ = COND_NE(A_BIC_IMM(11, 14, 0xFC000003u)); pc += 4;
    *c++ = COND_EQ(A_MOV_IMM(11, 0)); pc += 4;
    *c++ = A_CMP_IMM(11, ROM_BASE_ADDR); pc += 4;
    ra_branch(&ra, "swi_ret_svc", 0x2A000000u, rom, &c, &pc);
    ra_patch_sym(&ra, "swi_ret_svc", "swi_ret");
    *c++ = A_STMDB(13, 0x000Eu);    pc += 4;   /* r1-r3 */
    *c++ = A_MOV_IMM(1, 0x1A00);    pc += 4;
    *c++ = A_MOV_IMM(0, R2_ERRBLK); pc += 4;
    *c++ = A_LDR(2, 1, 0);          pc += 4;
    *c++ = A_STR(2, 0, 0);          pc += 4;   /* error number */
    *c++ = A_LDR(1, 1, 4);          pc += 4;   /* text */
    *c++ = A_ADD_IMM(2, 0, 4);      pc += 4;
    {
        uint32_t cp = pc;
        *c++ = A_LDRB_POST(3, 1, 1); pc += 4;
        *c++ = A_STRB_POST(3, 2, 1); pc += 4;
        *c++ = A_CMP_IMM(3, 0);     pc += 4;
        *c++ = COND_NE(A_CMP_IMM(2, R2_ERRBLK + 0x100)); pc += 4;
        *c++ = A_BNE(pc, cp);       pc += 4;
    }
    *c++ = A_MOV_IMM(3, 0);         pc += 4;
    *c++ = A_SUB_IMM(2, 2, 1);      pc += 4;
    *c++ = A_STRB(3, 2, 0);         pc += 4;   /* long text is cut short */
    *c++ = A_ADD_IMM(1, 0, 4);      pc += 4;
    *c++ = A_MOV_IMM(2, 0x1A00);    pc += 4;
    *c++ = A_STR(1, 2, 4);          pc += 4;   /* the copy outlives the caller */
    *c++ = A_LDR(3, 2, 28);         pc += 4;   /* program running? */
    *c++ = A_CMP_IMM(3, 0);         pc += 4;
    *c++ = A_LDMIA(13, 0x000Eu);    pc += 4;
    ra_branch(&ra, "swi_ret_noprog", 0x0A000000u, rom, &c, &pc);
    ra_patch_sym(&ra, "swi_ret_noprog", "swi_ret_noprog_pc");
    *c++ = A_TST_IMM(12, OS_X);     pc += 4;
    ra_branch(&ra, "swi_ret_x", 0x1A000000u, rom, &c, &pc);
    ra_patch_sym(&ra, "swi_ret_x", "swi_ret");
    *c++ = A_BIC_IMM(8, 14, 0xFC000003u); pc += 4;   /* where it happened */
    oc_to(&ra, 0xEB000000u, "oc_error_handler", rom, &c, &pc);
    ra_branch(&ra, "swi_ret_stop", 0xEA000000u, rom, &c, &pc);
    ra_patch_sym(&ra, "swi_ret_stop", "sup_prog_err");
    /* No program: it was the prompt, or a module that does not handle it. */
    ra_label(&ra, "swi_ret_noprog_pc", ROM_BASE_ADDR + (uint32_t)(c - rom) * 4);
    *c++ = A_TST_IMM(12, OS_X);     pc += 4;
    ra_branch(&ra, "swi_ret_nostop_x", 0x1A000000u, rom, &c, &pc);
    ra_patch_sym(&ra, "swi_ret_nostop_x", "swi_ret");
    *c++ = A_BIC_IMM(11, 14, 0xFC000003u); pc += 4;
    *c++ = A_CMP_IMM(11, ROM_BASE_ADDR); pc += 4;
    oc_to(&ra, 0x3B000000u, "oc_error_tell", rom, &c, &pc);
    *c++ = A_CMP_IMM(11, ROM_BASE_ADDR); pc += 4;
    oc_to(&ra, 0x3A000000u, "sup_prog_err", rom, &c, &pc);
    ra_branch(&ra, "swi_ret_nostop", 0xEA000000u, rom, &c, &pc);
    ra_patch_sym(&ra, "swi_ret_nostop", "swi_ret");
    rom[i_osb_exit] = A_B(ROM_BASE_ADDR + (uint32_t)i_osb_exit * 4, done_pc);
    ra_patch_val(&ra, "i_osw_exit", done_pc);
    ra_patch_val(&ra, "i_getenv_done", done_pc);
    for (int i = 0; i < 4; i++) {
        char site[20];
        snprintf(site, sizeof site, "i_run_edone%d", i);
        ra_patch_val(&ra, site, done_pc);
    }
    ra_patch_val(&ra, "i_b_writes_done", done_pc);
    ra_patch_val(&ra, "i_write0_done", done_pc);
    ra_patch_val(&ra, "i_cli_cm_done", done_pc);
    ra_patch_val(&ra, "i_cli_os_done", done_pc);
    ra_patch_val(&ra, "i_cli_al_done", done_pc);
    ra_patch_val(&ra, "i_cli_blank1", done_pc);
    ra_patch_val(&ra, "i_cli_blank2", done_pc);
    ra_patch_sym(&ra, "i_swi_readc", "in_readc");
    ra_patch_val(&ra, "i_swi_readesc", readesc_pc);
    ra_patch_sym(&ra, "i_swi_intoff", "iq_intoff");
    ra_patch_sym(&ra, "i_swi_inton", "iq_inton");
    ra_patch_sym(&ra, "i_swi_claim", "iq_claim");
    ra_patch_sym(&ra, "i_swi_release", "iq_release");
    ra_patch_sym(&ra, "i_swi_addvec", "iq_add_swi");
    ra_patch_sym(&ra, "i_swi_cenv", "ks_more");
    ra_patch_sym(&ra, "i_swi_ca", "iq_after");
    ra_patch_sym(&ra, "i_swi_ce", "iq_every");
    ra_patch_sym(&ra, "i_swi_rt", "iq_remove");
    ra_patch_val(&ra, "i_re_noh", re_skip_pc);
    ra_patch_sym(&ra, "i_readesc_done", "oc_readesc_end");
    ra_patch_val(&ra, "i_swi_notwi", swi_wi_ok_pc);
    ra_patch_val(&ra, "i_swi_notwi2", swi_wi_ok_pc);
    ra_patch_val(&ra, "i_swi_wid", done_pc);
    ra_patch_val(&ra, "i_rn_ret", done_pc);
    rom[i_cli_star] = A_BEQ(ROM_BASE_ADDR + (uint32_t)i_cli_star * 4, cli_after_star);
    rom[i_cli_star + 1] = A_B(ROM_BASE_ADDR + (uint32_t)(i_cli_star + 1) * 4, cli_expand_start);
    ra_patch_val(&ra, "i_cli_not_done", done_pc);
    ra_patch_val(&ra, "i_swi_unknown_done", done_pc);
    ra_patch_val(&ra, "i_tick_done", done_pc);
    ra_patch_val(&ra, "i_generr_done", done_pc);
    ra_patch_val(&ra, "i_wn_finish", done_pc);

    ra_label(&ra, "x_done", done_pc);
    ra_label(&ra, "x_raise", raise_err_pc);
    ra_label(&ra, "x_key_scan", key_scan_pc);
    ra_label(&ra, "x_key_feed", key_feed_pc);
    ra_label(&ra, "x_read", adfs_read_pc);
    ra_label(&ra, "x_write", adfs_write_pc);
    emit_os_calls(&ra, rom, &c, &pc);
    emit_irq(&ra, rom, &c, &pc);
    emit_commands(&ra, rom, &c, &pc);
    emit_oscommands(&ra, rom, &c, &pc);
    emit_start(&ra, rom, &c, &pc);
    emit_reset(&ra, rom, &c, &pc);
    emit_modules(&ra, rom, &c, &pc);
    emit_kernel(&ra, rom, &c, &pc);
    emit_gstrans(&ra, rom, &c, &pc);
    emit_clock(&ra, rom, &c, &pc);
    emit_calls(&ra, rom, &c, &pc);
    emit_vdu(&ra, rom, &c, &pc);
    emit_bytes(&ra, rom, &c, &pc);
    emit_sprites(&ra, rom, &c, &pc);
    emit_input(&ra, rom, &c, &pc);
    oc_error_table(rom);
    cm_tables(rom);
    md_name_table(rom);

    /* The self-test's IRQ handler: counts, acknowledges timer 0 and leaves
     * IRQ A masked.  Stage 5 calls it as a subroutine; the real one is iq_irq
     * in irq.h. */
    uint32_t irq_pc = ROM_BASE_ADDR + (uint32_t)(c - rom) * 4;
    *c++ = A_STMDB(13, 0x5FFFu);     pc += 4;   /* save r0-r12, lr */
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
    ra_branch(&ra, "i_irq_timer", 0x0A000000u, rom, &c, &pc);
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
    ra_patch_val(&ra, "i_irq_timer", irq_timer_pc);
    *c++ = A_MOV_IMM(1, 0x20); pc += 4;
    *c++ = A_STRB(1, 12, 0x14); pc += 4;             /* ack IRQ A timer 0 */
    *c++ = A_MOV_IMM(1, 0); pc += 4;
    *c++ = A_STRB(1, 12, 0x18); pc += 4;             /* disable IRQ A */
    *c++ = A_LDMIA(13, 0x5FFFu); pc += 4;             /* restore r0-r12, lr */
    *c++ = A_MOVS_PC_R14; pc += 4;


    /* Hardware vectors (ARM2): 0x00 reset, 0x04 undefined instruction,
     * 0x08 SWI, 0x0C prefetch abort, 0x10 data abort, 0x14 address
     * exception, 0x18 IRQ, 0x1C FIQ.  Stage 2 copies these eight words to
     * logical 0. */
    rom[1] = A_B(0x00000004u, ra_sym_get(&ra, "flt_undef"));
    rom[2] = A_B(0x00000008u, swi_pc);
    rom[3] = A_B(0x0000000cu, ra_sym_get(&ra, "flt_pabt"));
    rom[4] = A_B(0x00000010u, ra_sym_get(&ra, "flt_dabt"));
    rom[5] = A_B(0x00000014u, ra_sym_get(&ra, "flt_addrex"));
    rom[6] = A_B(0x00000018u, ra_sym_get(&ra, "iq_irq"));
    rom[7] = A_B(0x0000001cu, ra_sym_get(&ra, "fq_fiq"));
    ra_patch_val(&ra, "flt_raise", raise_err_pc);
    ra_patch_val(&ra, "i_irq_call", irq_pc);

    for (unsigned i = 0; i < sizeof r300_vidc_table / sizeof r300_vidc_table[0]; i++)
        rom[R2_VIDEO_TABLE_OFF / 4 + i] = r300_vidc_table[i];
    { static const uint32_t pw[10] = {1000000000u,100000000u,10000000u,1000000u,
        100000u,10000u,1000u,100u,10u,1u};
      for (unsigned i=0;i<10;i++) rom[OC_POWERS/4+i]=pw[i]; }
    for (unsigned i = 0; i < sizeof r2_blank_table / sizeof r2_blank_table[0]; i++)
        rom[R2_FILL_TABLE_OFF / 4 + i] = r2_blank_table[i];

    uint8_t *rombytes = (uint8_t *)rom;
    for (unsigned i = 0; i < sizeof r2_font; i++)
        /* r2_font rows are 5 pixels wide with bit 4 leftmost; store them in
         * the RISC OS/VDU 23 convention (bit 7 = leftmost pixel). */
        rombytes[R2_FONT_OFF + i] = (uint8_t)(((const uint8_t *)r2_font)[i] << 2);
    for (unsigned i = 0; i < 128; i++) {
        const char *p = latin1_font[i];
        if (strlen(p) != 8 * 9 - 1) enc_fail("character's picture", i + 128, 8 * 9 - 1);
        for (unsigned j = 0; j < 8 * 9 - 1; j++)
            if (p[j] == '#') rombytes[R2_FONT_OFF + sizeof r2_font + i * 8 + j / 9] |= (uint8_t)(0x80u >> j % 9);
    }
    memcpy(&rombytes[R2_ACCENTS_OFF], latin1_accents, sizeof latin1_accents);
    for (unsigned i = 0; i < sizeof latin1_alt / sizeof latin1_alt[0]; i++) {
        rombytes[R2_ALTMAP_OFF + latin1_alt[i].key] = latin1_alt[i].lo;
        rombytes[R2_ALTMAP_OFF + 0x80 + latin1_alt[i].key] = latin1_alt[i].hi;
    }
    {
        static const char *fm[4] = { "Undefined instruction at &",
            "Abort on instruction fetch at &", "Abort on data transfer at &",
            "Address exception at &" };
        for (unsigned k = 0; k < 4; k++) {
            if (strlen(fm[k]) >= 32) enc_fail("fault message length", k, 32);
            memcpy(&rombytes[R2_FAULT_MSG_OFF + k * 32], fm[k], strlen(fm[k]) + 1);
        }
    }
    for (unsigned i = 0; i < sizeof r2_mode_table; i++)
        rombytes[R2_MODE_TABLE_OFF + i] = ((const uint8_t *)r2_mode_table)[i];
    for (unsigned i = 0; i <= strlen(banner); i++)
        rombytes[R2_BANNER_OFF + i] = (uint8_t)banner[i];
    check_rom_handler("writec", writec_pc);
    check_rom_handler("writes", writes_pc);
    check_rom_handler("newline", newline_pc);
    check_rom_handler("cli", cli_pc);
    check_rom_handler("tick", tick_pc);
    check_rom_handler("readnum", readnum_pc);
    check_rom_handler("writen", writen_pc);
    check_rom_handler("generr", generr_pc);
    check_rom_handler("exit", exit_pc);
    check_rom_handler("readesc", readesc_pc);
    for (int i = 0; i < n_bl_fix; i++)
        rom[bl_fix_idx[i]] = A_BL(ROM_BASE_ADDR + (uint32_t)bl_fix_idx[i] * 4,
                                  *bl_fix_target[i]);

    check_rom_handler("adfs_read", adfs_read_pc);

    /* SWI dispatch table: {number, FS reason or 0xFF, handler}. */
    {
        struct { unsigned num, reason, handler; } swi_entries[] = {
            { OS_WriteC,           0xFF, writec_pc },
            { OS_WriteS,           0xFF, writes_pc },
            { OS_Write0,           0xFF, write0_pc },
            { OS_NewLine,          0xFF, newline_pc },
            { OS_CLI,              0xFF, cli_pc },
            { OS_Byte,             0xFF, osbyte_pc },
            { OS_Word,             0xFF, osword_pc },
            { OS_File,               0xFF, ra_sym_get(&ra, "oc_file") },
            { OS_Args,               0xFF, ra_sym_get(&ra, "oc_args") },
            { OS_BGet,               0xFF, ra_sym_get(&ra, "oc_bget") },
            { OS_BPut,               0xFF, ra_sym_get(&ra, "oc_bput") },
            { OS_GBPB,               0xFF, ra_sym_get(&ra, "oc_gbpb") },
            { OS_Find,               0xFF, ra_sym_get(&ra, "oc_find") },
            { OS_ReadLine,         0xFF, ra_sym_get(&ra, "oc_readline") },
            { OS_Control,          0xFF, ra_sym_get(&ra, "oc_control") },
            { OS_GetEnv,           0xFF, getenv_pc },
            { OS_Exit,             0xFF, exit_pc },
            { OS_Module,           0xFF, ra_sym_get(&ra, "md_swi_module") },
            { OS_SWINumberToString,   0xFF, ra_sym_get(&ra, "md_swi_name") },
            { OS_SWINumberFromString, 0xFF, ra_sym_get(&ra, "md_swi_number") },
            { OS_ReadUnsigned,     0xFF, readnum_pc },
            { OS_GenerateEvent,    0xFF, ra_sym_get(&ra, "iq_generate") },
            { OS_ReadVarVal,         0xFF, ra_sym_get(&ra, "oc_readvar") },
            { OS_SetVarVal,          0xFF, ra_sym_get(&ra, "oc_setvar") },
            { OS_GSTrans,            0xFF, ra_sym_get(&ra, "gs_swi") },
            { OS_EvaluateExpression, 0xFF, ra_sym_get(&ra, "ev_swi") },
            { OS_SubstituteArgs,     0xFF, ra_sym_get(&ra, "st_swi") },
            { OS_FSControl,        0xFF, fsc_pc },
            { OS_GenerateError,    0xFF, generr_pc },
            { OS_ServiceCall,      0xFF, servicecall_swi_pc },
            { OS_ReadVduVariables, 0xFF, readvdu_pc },
            { OS_ReadMonotonicTime,0xFF, tick_pc },
            { OS_WriteN,           0xFF, writen_pc },
            { OS_ReadSysInfo,      0xFF, readsysinfo_pc },
        };
        _Static_assert(sizeof swi_entries / sizeof swi_entries[0] == R2_SWI_TABLE_ENTRIES,
                       "SWI table size");
        unsigned swt = R2_SWI_TABLE_OFF / 4;
        for (unsigned i = 0; i < sizeof swi_entries / sizeof swi_entries[0]; i++) {
            rom[swt + i * 3 + 0] = swi_entries[i].num;
            rom[swt + i * 3 + 1] = swi_entries[i].reason;
            rom[swt + i * 3 + 2] = swi_entries[i].handler;
        }
    }

    /* The keys, and the texts of a few errors. */
    {
        uint8_t *rb = (uint8_t *)rom;
        for (unsigned i = 0; i < 0x100; i++) rb[R2_KEYMAP_OFF + i] = 0xFF;
        for (unsigned i = 0; i < sizeof r2_keymap / sizeof r2_keymap[0]; i++) {
            rb[R2_KEYMAP_OFF + r2_keymap[i].key] = r2_keymap[i].lo;
            rb[R2_KEYMAP_OFF + 0x80 + r2_keymap[i].key] = r2_keymap[i].hi;
        }
        strcpy((char *)rb + R2_ERR_FILE_OFF, "File not found");
        strcpy((char *)rb + R2_ERR_SWI_OFF, "Unknown SWI");
        strcpy((char *)rb + R2_ERR_RUNTYPE_OFF, "No run action for this file type");
        strcpy((char *)rb + R2_ERR_RUNMEM_OFF, "Program does not fit in memory");
        strcpy((char *)rb + R2_ERR_DISC_OFF, "Disc read error");
        strcpy((char *)rb + R2_ERR_CLI_OFF, "Unknown command");
    }

    md_c_image(rom, pc);
    rom[C_CALLS / 4] = ra_sym_get(&ra, "iq_poll");
    rom[C_CALLS / 4 + 1] = ra_sym_get(&ra, "iq_poll_b");
    rom[C_CALLS / 4 + 2] = ra_sym_get(&ra, "gp_set");
    rom[C_CALLS / 4 + 3] = ra_sym_get(&ra, "gp_span");
    rom[C_CALLS / 4 + 4] = ra_sym_get(&ra, "ks_file_command");
    rom[C_CALLS / 4 + 5] = ra_sym_get(&ra, "ks_command");
    rom[C_CALLS / 4 + 6] = ra_sym_get(&ra, "oc_env_start");
    rom[C_CALLS / 4 + 7] = ra_sym_get(&ra, "iq_vector");
    rom[C_CALLS / 4 + 8] = ra_sym_get(&ra, "vd_scroll");

    /* Single resolution pass for every symbolic fixup in the image. */
    ra_resolve(&ra, rom);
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
