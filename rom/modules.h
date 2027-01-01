/* SPDX-License-Identifier: Apache-2.0
 * modules.h - relocatable modules: the module area, OS_Module, the SWIs,
 * commands and service calls of loaded modules, and the *RM commands.
 *
 * Written from the public RISC OS 2 descriptions only.  Included by
 * oscalls.h after start.h, whose macros it uses with those of commands.h.
 *
 * Each instance of a module has a record, MN_* below, in the module area.
 * The records form a list from OW_MODULES in the order the modules were
 * loaded; instances of one module are together, the preferred one first.
 *
 * Module code is entered in SVC mode with IRQs on, except for service calls,
 * which come as they are, and SWIs, which keep the state of the caller.
 */
#ifndef ROM_MODULES_H
#define ROM_MODULES_H

#define MN_NEXT    0u
#define MN_BASE    4u           /* the module */
#define MN_PRIVATE 8u           /* its private word: r12 points here */
#define MN_SERVICE 12u          /* addresses, or 0 */
#define MN_COMMANDS 16u
#define MN_CHUNK   20u          /* number of its first SWI */
#define MN_SWI     24u          /* its SWI handler, or 0 */
#define MN_NAME    28u          /* name of the instance, up to 15 letters */
#define MN_CARD    44u          /* the expansion card it is from, or 0: c/podule.c */
#define MN_SIZE    48u

#define MH_START   0x00u        /* the module header: offsets from it */
#define MH_INIT    0x04u
#define MH_FINAL   0x08u
#define MH_SERVICE 0x0Cu
#define MH_TITLE   0x10u
#define MH_HELP    0x14u
#define MH_COMMANDS 0x18u
#define MH_CHUNK   0x1Cu
#define MH_SWI     0x20u
#define MH_NAMES   0x24u

/* The modules written in C (c/): their addresses, 0, and their code. */
#define CI_BASE    0x20980u     /* ROM offset, as in c/link.ld */
#define CI_END     0x70000u
#define CI_LOW     0x100u       /* and the rest of it */
#define CI_LOW_END 0xDA00u
#define CI_GAP1    0x70400u
#define CI_HIGH    0x7BE00u
#include "c/image.inc"

#define V_FLAG     0x10000000u
#define IIC_CONTROL 0x240u      /* the only one of the kernel from &200 on */
#define MD_NAMES   0x78000u     /* ROM offset: names of the SWIs from 0 on */
#define MD_NAMES_END 0xEDu

static void md_name_table(uint32_t *rom)
{
    static const struct { uint32_t first; const char *names; } t[] = {
        { 0x00, "WriteC WriteS Write0 NewLine ReadC CLI Byte Word File Args "
                "BGet BPut GBPB Find ReadLine Control GetEnv Exit SetEnv IntOn "
                "IntOff CallBack EnterOS BreakPt BreakCtrl UnusedSWI UpdateMEMC "
                "SetCallBack Mouse Heap Module Claim Release ReadUnsigned "
                "GenerateEvent ReadVarVal SetVarVal GSInit GSRead GSTrans "
                "BinaryToDecimal FSControl ChangeDynamicArea GenerateError "
                "ReadEscapeState EvaluateExpression SpriteOp ReadPalette "
                "ServiceCall ReadVduVariables ReadPoint UpCall CallAVector "
                "ReadModeVariable RemoveCursors RestoreCursors SWINumberToString "
                "SWINumberFromString ValidateAddress CallAfter CallEvery "
                "RemoveTickerEvent InstallKeyHandler CheckModeValid "
                "ChangeEnvironment ClaimScreenMemory ReadMonotonicTime "
                "SubstituteArgs PrettyPrint Plot WriteN AddToVector WriteEnv "
                "ReadArgs ReadRAMFsLimits ClaimDeviceVector ReleaseDeviceVector "
                "DelinkApplication RelinkApplication HeapSort ExitAndDie "
                "ReadMemMapInfo ReadMemMapEntries SetMemMapEntries AddCallBack "
                "ReadDefaultHandler SetECFOrigin SerialOp ReadSysInfo Confirm "
                "ChangedBox CRC ReadDynamicArea PrintChar " },
        { 0xC0, "ConvertStandardDateAndTime ConvertDateAndTime " },
        { 0xD0, "ConvertHex1 ConvertHex2 ConvertHex4 ConvertHex6 ConvertHex8 "
                "ConvertCardinal1 ConvertCardinal2 ConvertCardinal3 "
                "ConvertCardinal4 ConvertInteger1 ConvertInteger2 "
                "ConvertInteger3 ConvertInteger4 ConvertBinary1 ConvertBinary2 "
                "ConvertBinary3 ConvertBinary4 ConvertSpacedCardinal1 "
                "ConvertSpacedCardinal2 ConvertSpacedCardinal3 "
                "ConvertSpacedCardinal4 ConvertSpacedInteger1 "
                "ConvertSpacedInteger2 ConvertSpacedInteger3 "
                "ConvertSpacedInteger4 ConvertFixedNetStation "
                "ConvertNetStation ConvertFixedFileSize ConvertFileSize " } };
    uint8_t *start = (uint8_t *)rom + MD_NAMES, *p = start;
    uint32_t n = 0;
    for (unsigned i = 0; i < sizeof t / sizeof t[0]; i++) {
        for (; n < t[i].first; n++)
            *p++ = 0;
        for (const char *s = t[i].names; *s; s++) {
            *p++ = *s == ' ' ? 0 : (uint8_t)*s;
            n += *s == ' ';
        }
    }
    strcpy((char *)p, "IIC_Control");
    p += 12;
    if (n != MD_NAMES_END || p > start + 0x800) {
        fprintf(stderr, "modules: SWI name table\n");
        exit(1);
    }
}

/* The parts of the C code: where in the ROM, up to where */
static const struct { uint32_t at, end; const uint32_t *code; size_t size; } c_parts[] = {
    { CI_BASE, CI_END, c_image, sizeof c_image }, { CI_LOW, CI_LOW_END, c_low, sizeof c_low },
    { CI_HIGH, 0x80000u, c_high, sizeof c_high }, { CI_GAP1, 0x72000u, c_gap1, sizeof c_gap1 },
    { CM_TABLE_END, 0x78000u, c_gap2, sizeof c_gap2 }, { 0x789C0u, 0x79000u, c_gap3, sizeof c_gap3 },
    { 0x72100u, 0x74400u, c_gap4, sizeof c_gap4 },
    { 0x7A900u, 0x7BA00u, c_gap5, sizeof c_gap5 },
    { 0x75A20u, 0x75E00u, c_gap7, sizeof c_gap7 }, { 0x76100u, 0x76400u, c_gap8, sizeof c_gap8 },
    { OC_ERRORS_END, OC_DEFAULT, c_gap9, sizeof c_gap9 } };
static void md_c_image(uint32_t *rom, uint32_t end)
{
    if (getenv("SIZES")) fprintf(stderr, "code ends at %X\n", end - ROM_BASE_ADDR);
    if (end > ROM_BASE_ADDR + CI_BASE) {
        fprintf(stderr, "modules: no room for the C code\n");
        exit(1);
    }
    for (unsigned n = 0; n < sizeof c_parts / sizeof c_parts[0]; n++) {
        for (unsigned i = c_parts[n].at / 4; i < c_parts[n].end / 4; i++) {
            if (rom[i] && n) {
                fprintf(stderr, "modules: the ROM is in use at %X\n", i * 4);
                exit(1);
            }
        }
        if (c_parts[n].size > c_parts[n].end - c_parts[n].at) {
            fprintf(stderr, "modules: the C code at %X is too large\n", c_parts[n].at);
            exit(1);
        }
        memcpy(rom + c_parts[n].at / 4, c_parts[n].code, c_parts[n].size);
    }
}

static void emit_modules(rom_asm *ra, uint32_t *rom, uint32_t **cp, uint32_t *pcp)
{
    uint32_t *c = *cp, pc = *pcp;

    /* The end of the memory for a new program -> r2.  Uses r0.  A program
     * that starts another one may have moved itself up: then its own memory
     * limit and exit handler are below the end of application space, and the
     * handler is above the limit. */
    L("md_limit");
    PUSH(0x4002u);
    MEMORY_LIMIT(2);
    I(A_MOV_IMM(1, 0x1A00));
    I(A_LDR(0, 1, 28));                         /* program running? */
    I(A_CMP_IMM(0, 0));
    BEQ("md_limit_end");
    I(A_MOV_IMM(1, 0x1700));
    I(A_LDR(0, 1, 0xA0 + 11 * 12));
    I(A_CMP_R(0, 2));
    BHS("md_limit_end");
    I(A_LDR(1, 1, 0xA0));
    I(A_CMP_R(0, 1));
    BLO("md_limit_end");
    I(A_CMP_IMM(1, APP_BASE));
    I(COND_HI(A_MOV_REG(2, 1)));
    L("md_limit_end");
    POP(0x8002u);

    /* ---- the module area: a list of blocks {size, used, next} ----
     * used is 1, or KERNEL_BLOCK if a soft reset frees it. */

    /* r3 = size -> r2 = address, or 0.  Uses r0, r1. */
    L("md_claim");
    PUSH(0x4070u);
    I(A_MOV_IMM(2, 0));
    I(A_CMP_IMM(3, 0));
    I(COND_NE(A_CMP_IMM(3, 0x1000000)));
    BEQ("md_claim_end");
    BHS("md_claim_end");
    I(A_ADD_IMM(1, 3, 3));
    I(A_BIC_IMM(1, 1, 3));
    L("md_claim_again");
    I(A_MOV_IMM(4, HEAP_BASE));
    L("md_claim_block");
    I(A_LDR(5, 4, 0));
    I(A_LDR(6, 4, 4));
    I(A_CMP_IMM(6, 0));
    BNE("md_claim_next");
    I(A_CMP_R(5, 1));
    BHS("md_claim_take");
    L("md_claim_next");
    I(A_LDR(4, 4, 8));
    I(A_CMP_IMM(4, 0));
    BNE("md_claim_block");
    PUSH(0x100Au);
    I(A_MOV_REG(0, 1));
    CALL("kc_heap_grow");
    POP(0x100Au);
    I(A_CMP_IMM(0, 0));
    BNE("md_claim_again");
    I(A_MOV_IMM(2, 0));
    B("md_claim_end");
    L("md_claim_take");
    I(A_SUB_REG(6, 5, 1));
    I(A_CMP_IMM(6, 28));
    BLO("md_claim_all");
    I(A_STR(1, 4, 0));                          /* the rest is a new block */
    I(A_ADD_REG(5, 4, 1));
    I(A_ADD_IMM(5, 5, 12));
    I(A_SUB_IMM(6, 6, 12));
    I(A_STR(6, 5, 0));
    I(A_MOV_IMM(6, 0));
    I(A_STR(6, 5, 4));
    I(A_LDR(6, 4, 8));
    I(A_STR(6, 5, 8));
    I(A_STR(5, 4, 8));
    L("md_claim_all");
    I(A_MOV_IMM(6, 1));
    I(A_STR(6, 4, 4));
    I(A_ADD_IMM(2, 4, 12));
    I(A_MOV_IMM(5, 0x39C));
    I(A_LDR(6, 5, 0));
    I(A_ADD_IMM(6, 6, 1));
    I(A_STR(6, 5, 0));                          /* claim count */
    L("md_claim_end");
    I(A_CMP_IMM(2, 0));
    POP(0x8070u);

    /* r2 = address -> r4 = its block; Z clear if there is no such block in
     * use.  Uses r0. */
    L("md_block");
    I(A_MOV_IMM(4, HEAP_BASE));
    L("md_block_next");
    I(A_ADD_IMM(0, 4, 12));
    I(A_CMP_R(0, 2));
    BEQ("md_block_used");
    I(A_LDR(4, 4, 8));
    I(A_CMP_IMM(4, 0));
    BNE("md_block_next");
    I(A_CMP_IMM(13, 0));                        /* never equal */
    RET();
    L("md_block_used");
    I(A_LDR(0, 4, 4));
    I(A_CMP_IMM(0, 1));
    I(COND_HI(A_CMP_R(0, 0)));                  /* KERNEL_BLOCK */
    RET();

    /* Frees the block at r2, if it is one: Z set.  Uses r0. */
    L("md_free");
    PUSH(0x40F0u);
    CALL("md_block");
    I(COND_NE(A_LDMIA(13, 0x80F0u)));
    I(A_MOV_IMM(0, 0));
    I(A_STR(0, 4, 4));
    I(A_MOV_IMM(4, HEAP_BASE));                 /* join free ones */
    L("md_join");
    I(A_LDR(5, 4, 8));
    I(A_CMP_IMM(5, 0));
    I(COND_EQ(A_LDMIA(13, 0x80F0u)));
    I(A_LDR(6, 4, 4));
    I(A_LDR(7, 5, 4));
    I(A_ORR_REG(6, 6, 7));
    I(A_CMP_IMM(6, 0));
    I(COND_NE(A_MOV_REG(4, 5)));
    BNE("md_join");
    I(A_LDR(6, 4, 0));
    I(A_LDR(7, 5, 0));
    I(A_ADD_REG(6, 6, 7));
    I(A_ADD_IMM(6, 6, 12));
    I(A_STR(6, 4, 0));
    I(A_LDR(5, 5, 8));
    I(A_STR(5, 4, 8));
    B("md_join");

    /* ---- names ---- */

    /* Is the word at r1 (which ends with a space, "%" or control character,
     * or is cut short with a dot) the name at r2?  Z set: yes, and r0 = what
     * ended it, r1 = after that.  Any case.  Uses r0, r2, r3. */
    L("md_match");
    I(A_LDRB_POST(0, 1, 1));
    I(A_LDRB_POST(3, 2, 1));
    I(A_CMP_IMM(0, '.'));
    I(COND_EQ(A_MOV_REG(15, 14)));
    I(A_CMP_IMM(3, ' '));
    BLS("md_match_end");
    I(A_EOR_REG(3, 3, 0));
    I(A_CMP_IMM(0, ' '));
    BLS("md_match_no");
    I(A_CMP_IMM(3, 0));
    I(COND_NE(A_CMP_IMM(3, 0x20)));
    BEQ("md_match");
    L("md_match_no");
    I(A_CMP_IMM(13, 0));
    RET();
    L("md_match_end");
    I(A_CMP_IMM(0, '%'));
    I(COND_EQ(A_MOV_REG(15, 14)));
    I(A_CMP_IMM(0, ' '));
    BHI("md_match_no");
    I(A_CMP_R(0, 0));
    RET();

    /* The module named at r1, <title> or <title>%<instance> -> r7 = record;
     * Z set and r7 = 0: none.  md_find_title takes any instance.
     * Uses r0, r2, r3, r12. */
    L("md_find_title");
    I(A_MOV_IMM(12, 1));
    B("md_find_go");
    L("md_find");
    I(A_MOV_IMM(12, 0));
    L("md_find_go");
    PUSH(0x4002u);
    OW(7, OW_MODULES);
    L("md_find_next");
    I(A_LDR(7, 7, MN_NEXT));
    I(A_CMP_IMM(7, 0));
    BEQ("md_find_end");
    CALL("md_title");
    I(A_LDR(1, 13, 0));
    CALL("md_match");
    BNE("md_find_next");
    I(A_CMP_IMM(0, '%'));
    I(COND_EQ(A_CMP_IMM(12, 0)));
    BNE("md_find_yes");
    I(A_ADD_IMM(2, 7, MN_NAME));
    CALL("md_match");
    BNE("md_find_next");
    L("md_find_yes");
    I(A_CMP_IMM(7, 0));
    L("md_find_end");
    POP(0x8002u);
    /* The same, or fail. */
    L("md_need");
    PUSH(0x4000u);
    CALL("md_find");
    I(COND_NE(A_LDMIA(13, 0x8000u)));
    POP(0x4000u);
    FAIL(E_NOMODULE);
    /* Title of r7 -> r2.  Uses r0. */
    L("md_title");
    I(A_LDR(2, 7, MN_BASE));
    I(A_LDR(0, 2, MH_TITLE));
    I(A_ADD_REG(2, 2, 0));
    RET();

    /* ---- entering module code ---- */

    /* Calls r3 with r0-r2, r10-r12.  Z clear: it gave an error, r0 = block.
     * Keeps r4-r11.  Errors it dealt with itself are forgotten. */
    L("md_enter");
    PUSH(0x4FF0u);
    I(A_MOV_IMM(4, 0x1A00));
    I(A_LDR(4, 4, 8));
    PUSH(0x0010u);
    TEQP(3);
    I(A_MOV_REG(14, 15));
    I(A_MOV_REG(15, 3));
    I(A_MOV_REG(14, 15));                       /* its flags */
    TEQP(PSR_I | 3);
    POP(0x0010u);
    I(A_MOV_IMM(5, 0x1A00));
    I(A_TST_IMM(14, V_FLAG));
    I(COND_EQ(A_STR(4, 5, 8)));
    POP(0x8FF0u);
    /* Raises the error at r0, from a copy: the module may go.  Z clear. */
    L("md_raise");
    PUSH(0x4000u);
    I(A_MOV_IMM(1, R2_ERRBLK));
    I(A_LDR_POST(2, 0, 4));
    I(A_STR_POST(2, 1, 4));
    L("md_raise_text");
    I(A_LDRB_POST(2, 0, 1));
    I(A_STRB_POST(2, 1, 1));
    I(A_CMP_IMM(2, 0));
    I(COND_NE(A_CMP_IMM(1, R2_ERRBLK + 0x100)));
    BNE("md_raise_text");
    I(A_MOV_IMM(2, 0));
    I(A_SUB_IMM(1, 1, 1));
    I(A_STRB(2, 1, 0));
    I(A_MOV_IMM(1, R2_ERRBLK));
    I(A_LDR_POST(0, 1, 4));
    CALL("x_raise");
    I(A_CMP_IMM(13, 0));
    POP(0x8000u);
    /* Raises error r12 (E_*).  Z clear. */
    L("md_error");
    PUSH(0x4000u);
    CALL("x_raise_number");
    I(A_CMP_IMM(13, 0));
    POP(0x8000u);

    /* Initialises r7, r11 = parameters, r2 = number of the instance.
     * Z clear: error raised.  Uses r0-r3, r12. */
    L("md_init");
    PUSH(0x4C00u);
    I(A_LDR(1, 7, MN_BASE));
    I(A_LDR(3, 1, MH_INIT));
    I(A_CMP_IMM(3, 0));
    BEQ("md_init_end");
    I(A_ADD_REG(3, 3, 1));
    I(A_MOV_REG(10, 11));
    I(A_MOV_REG(0, 11));
    I(A_LDR(11, 7, MN_CARD));                   /* or its number */
    I(A_CMP_IMM(11, 0));
    I(COND_EQ(A_MOV_REG(11, 2)));
    I(A_ADD_IMM(12, 7, MN_PRIVATE));
    CALL("md_enter");
    BEQ("md_init_end");
    CALL("md_raise");
    L("md_init_end");
    POP(0x8C00u);
    /* Finalises r7 and frees its workspace.  Z clear: error raised.
     * Uses r0-r3, r12. */
    L("md_final");
    PUSH(0x4C00u);
    I(A_LDR(1, 7, MN_BASE));
    I(A_LDR(3, 1, MH_FINAL));
    I(A_CMP_IMM(3, 0));
    BEQ("md_final_end");
    I(A_ADD_REG(3, 3, 1));
    I(A_MOV_IMM(10, 1));
    I(A_MOV_IMM(11, 0));
    I(A_ADD_IMM(12, 7, MN_PRIVATE));
    CALL("md_enter");
    BEQ("md_final_end");
    CALL("md_raise");
    POP(0x8C00u);
    L("md_final_end");
    I(A_LDR(2, 7, MN_PRIVATE));
    CALL("md_free");
    I(A_MOV_IMM(0, 0));
    I(A_STR(0, 7, MN_PRIVATE));
    I(A_CMP_IMM(0, 0));
    POP(0x8C00u);

    /* Finalises and removes r7; its code is freed with the last instance,
     * unless it is at r4.  Z clear: error raised.  Uses r0-r3, r6, r12. */
    L("md_kill");
    PUSH(0x4000u);
    CALL("md_final");
    I(COND_NE(A_LDMIA(13, 0x8000u)));
    POP(0x4000u);
    L("md_drop");
    PUSH(0x4020u);
    CALL("md_unlink");
    I(A_LDR(5, 7, MN_BASE));
    I(A_MOV_REG(2, 7));
    CALL("md_free");
    I(A_CMP_R(5, 4));
    BEQ("md_drop_end");
    OW(6, OW_MODULES);
    L("md_drop_other");
    I(A_LDR(6, 6, MN_NEXT));
    I(A_CMP_IMM(6, 0));
    BEQ("md_drop_code");
    I(A_LDR(0, 6, MN_BASE));
    I(A_CMP_R(0, 5));
    BNE("md_drop_other");
    B("md_drop_end");
    L("md_drop_code");
    I(A_MOV_REG(2, 5));
    CALL("md_free");
    L("md_drop_end");
    I(A_CMP_R(0, 0));
    POP(0x8020u);
    /* Takes r7 out of the list.  Uses r0, r6. */
    L("md_unlink");
    OW(6, OW_MODULES);
    L("md_unlink_next");
    I(A_LDR(0, 6, MN_NEXT));
    I(A_CMP_IMM(0, 0));
    I(COND_EQ(A_MOV_REG(15, 14)));
    I(A_CMP_R(0, 7));
    I(COND_NE(A_MOV_REG(6, 0)));
    BNE("md_unlink_next");
    I(A_LDR(0, 7, MN_NEXT));
    I(A_STR(0, 6, MN_NEXT));
    RET();

    /* Adds the module at r5, of r8 bytes, with parameters r11 -> r7.  A
     * module of the same name goes first.  Z clear: error raised, and the
     * block at r5 is freed if r9 = 1.  Uses r0-r4, r6, r12. */
    L("md_insert");
    PUSH(0x4000u);
    for (uint32_t h = MH_INIT; h <= MH_COMMANDS; h += 4) {
        I(A_LDR(0, 5, h));
        if (h <= MH_SERVICE) {
            I(A_TST_IMM(0, 3));
            BNE("md_insert_bad");
        } else if (h == MH_TITLE) {
            I(A_CMP_IMM(0, 0));
            BEQ("md_insert_bad");
        }
        I(A_CMP_R(0, 8));
        BHS("md_insert_bad");
    }
    I(A_MOV_REG(4, 5));                         /* it may be there already */
    L("md_insert_old");
    I(A_LDR(0, 5, MH_TITLE));
    I(A_ADD_REG(1, 5, 0));
    CALL("md_find_title");
    BEQ("md_insert_new");
    CALL("md_kill");
    BEQ("md_insert_old");
    B("md_insert_stop");
    L("md_insert_new");
    I(A_MOV_IMM(3, MN_SIZE));
    CALL("md_claim");
    I(A_MOV_IMM(12, E_RMA));
    BEQ("md_insert_error");
    I(A_MOV_REG(7, 2));
    I(A_MOV_IMM(0, 0));
    for (uint32_t i = 0; i < MN_SIZE; i += 4)
        I(A_STR(0, 7, i));
    I(A_STR(5, 7, MN_BASE));
    I(A_MOV_REG(0, 5));
    CALL("kc_card_of");
    I(A_STR(0, 7, MN_CARD));
    static const uint8_t to[2][2] = {
        { MH_SERVICE, MN_SERVICE }, { MH_COMMANDS, MN_COMMANDS } };
    for (unsigned i = 0; i < 2; i++) {
        I(A_LDR(0, 5, to[i][0]));
        I(A_CMP_IMM(0, 0));
        I(COND_NE(A_ADD_REG(0, 0, 5)));
        I(A_STR(0, 7, to[i][1]));
    }
    /* A short header may have something else where the SWIs would be. */
    I(A_CMP_IMM(8, MH_NAMES));
    BLS("md_insert_named");
    I(A_LDR(1, 5, MH_CHUNK));
    I(A_LDR(0, 5, MH_SWI));
    I(A_BIC_IMM(1, 1, OS_X));                   /* that of some real module has it */
    I(A_CMP_IMM(1, 0));
    BEQ("md_insert_named");
    I(A_TST_IMM(1, 0x3F));
    I(COND_EQ(A_TST_IMM(1, 0xFF000000u)));
    I(COND_EQ(A_TST_IMM(0, 3)));
    BNE("md_insert_named");
    I(A_CMP_IMM(0, 0));
    BEQ("md_insert_named");
    I(A_CMP_R(0, 8));
    BHS("md_insert_named");
    I(A_ADD_REG(0, 0, 5));
    I(A_STR(1, 7, MN_CHUNK));
    I(A_STR(0, 7, MN_SWI));
    L("md_insert_named");
    I(A_ADD_IMM(1, 7, MN_NAME));
    COPYTEXT(1, "Base");
    OW(6, OW_MODULES);
    L("md_insert_last");
    I(A_LDR(0, 6, MN_NEXT));
    I(A_CMP_IMM(0, 0));
    I(COND_NE(A_MOV_REG(6, 0)));
    BNE("md_insert_last");
    I(A_STR(7, 6, MN_NEXT));
    I(A_MOV_IMM(2, 0));
    CALL("md_init");
    I(COND_EQ(A_LDMIA(13, 0x8000u)));
    I(A_CMP_IMM(9, 0));
    I(COND_NE(A_MOV_IMM(4, 0)));                /* free it too */
    CALL("md_drop");
    I(A_CMP_IMM(13, 0));
    POP(0x8000u);
    L("md_insert_bad");
    I(A_MOV_IMM(12, E_BADMODULE));
    L("md_insert_error");
    CALL("md_error");
    L("md_insert_stop");
    I(A_CMP_IMM(9, 0));
    I(COND_NE(A_MOV_REG(2, 5)));
    I(COND_EQ(A_MOV_IMM(2, 0)));
    CALL("md_free");
    I(A_CMP_IMM(13, 0));
    POP(0x8000u);

    /* ---- OS_Module ---- */

    L("md_swi_module");
    I(A_CMP_IMM(0, 21));
    FAIL_IF(IF_HS, E_REASON);
    I(A_ADD_REG_LSL(15, 15, 0, 2));
    RET();                                      /* skipped by the pipeline */
    static const char *const reason[21] = {
        "md_run", "md_load", "md_start_named", "md_reinit", "md_delete",
        "md_describe", "md_claim_block_for", "md_free_block", "md_tidy",
        "md_clear", "md_add", "md_add_copy", "md_list", "md_extend",
        "md_instance", "md_rename", "md_prefer", "md_card", "md_lookup",
        "ks_more", "ks_more" };
    for (unsigned i = 0; i < 21; i++)
        B(reason[i]);

    /* r1 = parameters, r2 = chunk, r3 = expansion card: its module */
    L("md_card");
    I(A_MOV_REG(0, 13));
    CALL("kc_card_module");
    I(A_CMP_IMM(0, 0));
    BNE("ks_end");
    I(A_MOV_REG(5, 1));
    I(A_LDR(11, 13, F_R1));
    I(A_MOV_IMM(8, 0x1000000));
    I(A_MOV_IMM(9, 1));
    CALL("md_insert");
    B("oc_ret");

    L("md_claim_block_for");
    CALL("md_claim");
    FAIL_IF(IF_EQ, E_RMA);
    I(A_STR(2, 13, F_R2));
    B("oc_ret");
    L("md_free_block");
    CALL("md_free");
    FAIL_IF(IF_NE, E_NOBLOCK);
    B("oc_ret");
    /* r2 = block, r3 = bytes more (or less) -> r2 = the block, moved */
    L("md_extend");
    CALL("md_block");
    FAIL_IF(IF_NE, E_NOBLOCK);
    I(A_MOV_REG(7, 2));
    I(A_LDR(8, 4, 0));                          /* old size */
    I(A_ADDS_REG(3, 3, 8));
    BMI("md_extend_free");
    BEQ("md_extend_free");
    CALL("md_claim");
    FAIL_IF(IF_EQ, E_RMA);
    I(A_STR(2, 13, F_R2));
    I(A_CMP_R(3, 8));
    I(COND_LO(A_MOV_REG(8, 3)));
    I(A_MOV_REG(1, 7));
    L("md_extend_copy");
    I(A_SUBS_IMM(8, 8, 1));
    BMI("md_extend_done");
    I(A_LDRB_POST(0, 1, 1));
    I(A_STRB_POST(0, 2, 1));
    B("md_extend_copy");
    L("md_extend_done");
    I(A_MOV_REG(2, 7));
    CALL("md_free");
    B("oc_ret");
    L("md_extend_free");
    I(A_MOV_IMM(0, 0));
    I(A_STR(0, 13, F_R2));
    B("md_extend_done");
    /* -> r2 = largest free block, r3 = all that is free */
    L("md_describe");
    I(A_MOV_IMM(4, HEAP_BASE));
    I(A_MOV_IMM(2, 0));
    I(A_MOV_IMM(3, 0));
    L("md_describe_next");
    I(A_LDR(0, 4, 0));
    I(A_LDR(1, 4, 4));
    I(A_CMP_IMM(1, 0));
    BNE("md_describe_used");
    I(A_ADD_REG(3, 3, 0));
    I(A_CMP_R(0, 2));
    I(COND_CS(A_MOV_REG(2, 0)));
    L("md_describe_used");
    I(A_LDR(4, 4, 8));
    I(A_CMP_IMM(4, 0));
    BNE("md_describe_next");
    I(A_STR(2, 13, F_R2));
    I(A_STR(3, 13, F_R3));
    B("oc_ret");

    /* r1 = file and parameters */
    L("md_run");
    I(A_MOV_IMM(10, 1));
    B("md_load_go");
    L("md_load");
    I(A_MOV_IMM(10, 0));
    L("md_load_go");
    I(A_SUB_IMM(13, 13, 0x100));
    I(A_MOV_REG(11, 1));
    I(A_MOV_IMM(2, 0));
    L("md_load_name");
    I(A_LDRB(0, 11, 0));
    I(A_CMP_IMM(0, ' '));
    I(COND_LO(A_MOV_IMM(0, 0)));
    I(COND_EQ(A_MOV_IMM(0, 0)));
    I(A_STRB_REG(0, 13, 2));
    I(A_CMP_IMM(0, 0));
    BEQ("md_load_space");
    I(A_ADD_IMM(11, 11, 1));
    I(A_ADD_IMM(2, 2, 1));
    I(A_CMP_IMM(2, 0x100));
    BNE("md_load_name");
    I(A_MOV_IMM(12, E_BADNAME));
    B("md_load_fail");
    L("md_load_space");
    I(A_LDRB(0, 11, 0));
    I(A_CMP_IMM(0, ' '));
    I(COND_EQ(A_ADD_IMM(11, 11, 1)));
    BEQ("md_load_space");
    I(A_MOV_REG(1, 13));
    I(A_MOV_IMM(0, 5));
    SWI_(OS_File);
    BVS("md_load_stop");
    I(A_CMP_IMM(0, 1));
    I(A_MOV_IMM(12, E_NOTFOUND));
    BLO("md_load_fail");
    I(A_MOV_IMM(12, E_ISDIR));
    BHI("md_load_fail");
    I(A_LSR_IMM(0, 2, 8));                      /* type &FFA */
    I(A_ADD_IMM(0, 0, 6));
    I(A_CMP_IMM(0, 0x1000000));
    I(A_MOV_IMM(12, E_BADMODULE));
    BNE("md_load_fail");
    I(A_CMP_IMM(4, MH_CHUNK));
    BLO("md_load_fail");
    I(A_MOV_REG(8, 4));
    I(A_MOV_REG(3, 4));
    CALL("md_claim");
    I(A_MOV_IMM(12, E_RMA));
    BEQ("md_load_fail");
    I(A_MOV_REG(5, 2));
    I(A_MOV_REG(1, 13));
    I(A_MOV_IMM(3, 0));
    I(A_MOV_IMM(0, 0xFF));
    PUSH(0x0020u);                              /* r5 comes back changed */
    SWI_(OS_File);
    POP(0x0020u);
    I(COND_VC(A_ADD_IMM(13, 13, 0x100)));
    BVS("md_load_free");
    I(A_MOV_IMM(9, 1));
    CALL("md_insert");
    BNE("oc_ret");
    I(A_CMP_IMM(10, 0));
    BEQ("oc_ret");
    B("md_start");
    L("md_load_free");
    I(A_MOV_REG(2, 5));
    CALL("md_free");
    L("md_load_stop");                          /* the error is raised */
    I(A_ADD_IMM(13, 13, 0x100));
    B("oc_ret");
    L("md_load_fail");
    I(A_ADD_IMM(13, 13, 0x100));
    B("oc_fail");

    /* r1 = name, r2 = parameters: enters it as a program */
    L("md_start_named");
    I(A_MOV_REG(11, 2));
    CALL("md_need");
    L("md_start");
    I(A_LDR(9, 7, MN_BASE));
    I(A_LDR(0, 9, MH_START));
    I(A_CMP_IMM(0, 0));
    BEQ("oc_ret");
    I(A_TST_IMM(0, 0xFC000000u));               /* an instruction, or offset */
    I(COND_EQ(A_ADD_REG(9, 9, 0)));
    CALL("md_title");
    I(A_MOV_IMM(4, R2_ENVSTR));                 /* for OS_GetEnv */
    L("md_start_title");
    I(A_LDRB_POST(0, 2, 1));
    I(A_AND_IMM(3, 4, 0x80));                   /* half of it is enough */
    I(A_CMP_IMM(3, 0));
    I(COND_NE(A_MOV_IMM(0, 0)));
    I(A_CMP_IMM(0, ' '));
    I(COND_HI(A_STRB_POST(0, 4, 1)));
    BHI("md_start_title");
    I(A_MOV_IMM(0, ' '));
    I(A_STRB_POST(0, 4, 1));
    I(A_MOV_REG(8, 4));
    L("md_start_words");
    I(A_LDRB_POST(0, 11, 1));
    I(A_CMP_IMM(0, ' '));
    I(COND_LO(A_MOV_IMM(0, 0)));
    I(A_STRB_POST(0, 4, 1));
    I(COND_CS(A_CMP_IMM(4, R2_ENVSTR + 0x100)));
    I(COND_NE(A_CMP_IMM(0, 0)));
    BNE("md_start_words");
    I(A_MOV_IMM(0, 0));
    I(A_SUB_IMM(4, 4, 1));
    I(A_STRB(0, 4, 0));
    I(A_MOV_IMM(3, 0x1A00));
    I(A_MOV_IMM(0, 1));
    I(A_STR(0, 3, 28));                         /* program running */
    CALL("md_limit");
    I(A_MOV_IMM(3, 0x1700));
    I(A_STR(2, 3, 0xA0));
    CALL("oc_env_start");
    I(A_ADD_IMM(12, 7, MN_PRIVATE));
    I(A_MOV_REG(0, 8));
    SVC_SP(c, pc);
    TEQP(USR_ON);
    I(A_MOV_IMM(13, USR_STACK));
    I(A_MOV_REG(14, 15));                       /* = the OS_Exit below */
    I(A_MOV_REG(15, 9));
    I(A_SWI(OS_Exit));

    L("md_tidy");
    CALL("kc_tidy");
    B("ks_end");
    L("md_plug_in");                            /* one in the ROM comes back */
    I(A_MOV_REG(5, 0));
    I(A_MOV_IMM(8, 0x1000000));
    I(A_MOV_IMM(9, 0));
    I(A_CMP_IMM(5, ROM_BASE_ADDR));             /* or a copy, from a card */
    I(COND_LO(A_MOV_IMM(9, 1)));
    CALL("md_insert");
    B("oc_ret");
    L("md_reinit");
    I(A_MOV_REG(11, 2));
    I(A_MOV_REG(0, 1));
    CALL("kc_plug_in");
    I(A_CMP_IMM(0, 0));
    BNE("md_plug_in");
    I(A_LDR(1, 13, F_R1));
    CALL("md_need");
    CALL("md_final");
    BNE("oc_ret");
    CALL("md_number");
    CALL("md_init");
    BEQ("oc_ret");
    I(A_MOV_IMM(4, 0));
    CALL("md_drop");
    B("oc_ret");
    L("md_delete");
    CALL("md_need");
    I(A_MOV_IMM(4, 0));
    CALL("md_kill");
    B("oc_ret");
    /* All that agree to go. */
    L("md_clear");
    I(A_MOV_IMM(4, 0));
    I(A_MOV_IMM(5, 0));                         /* how many did not */
    I(A_MOV_IMM(9, 0x1A00));
    I(A_LDR(9, 9, 8));
    L("md_clear_from");
    OW(7, OW_MODULES);
    I(A_MOV_REG(1, 5));
    L("md_clear_skip");
    I(A_LDR(7, 7, MN_NEXT));
    I(A_CMP_IMM(7, 0));
    BEQ("md_clear_end");
    I(A_SUBS_IMM(1, 1, 1));
    BHS("md_clear_skip");
    I(A_LDR(0, 7, MN_BASE));                    /* those in the ROM stay */
    I(A_CMP_IMM(0, ROM_BASE_ADDR));
    I(COND_CS(A_ADD_IMM(5, 5, 1)));
    BHS("md_clear_from");
    CALL("md_kill");
    I(COND_NE(A_ADD_IMM(5, 5, 1)));
    B("md_clear_from");
    L("md_clear_end");
    I(A_MOV_IMM(1, 0x1A00));
    I(A_STR(9, 1, 8));                          /* that is no error */
    B("oc_ret");

    /* r1 = module in memory, which stays where it is, or r2 = its length
     * and it is copied */
    L("md_add");
    I(A_MOV_REG(5, 1));
    I(A_MOV_IMM(8, 0x1000000));
    I(A_MOV_IMM(9, 0));
    B("md_add_go");
    L("md_add_copy");
    I(A_MOV_REG(6, 1));
    I(A_MOV_REG(8, 2));
    I(A_CMP_IMM(8, MH_CHUNK));
    FAIL_IF(IF_LO, E_BADMODULE);
    I(A_MOV_REG(3, 2));
    CALL("md_claim");
    FAIL_IF(IF_EQ, E_RMA);
    I(A_MOV_REG(5, 2));
    I(A_MOV_REG(1, 8));
    L("md_add_byte");
    I(A_LDRB_POST(0, 6, 1));
    I(A_STRB_POST(0, 2, 1));
    I(A_SUBS_IMM(1, 1, 1));
    BNE("md_add_byte");
    I(A_MOV_IMM(9, 1));
    L("md_add_go");
    CALL("md_empty");
    CALL("md_insert");
    B("oc_ret");
    /* The modules in the ROM, once, before the first prompt. */
    L("md_rom");
    PUSH(0x5FFFu);
    ROMADDR(10, CI_BASE);
    L("md_rom_next");
    I(A_LDR_POST(5, 10, 4));
    I(A_CMP_IMM(5, 0));
    BEQ("md_rom_end");
    I(A_MOV_IMM(8, 0x1000000));
    I(A_MOV_IMM(9, 0));
    PUSH(0x0400u);
    CALL("md_empty");
    CALL("md_insert");
    POP(0x0400u);
    B("md_rom_next");
    L("md_rom_end");
    POP(0x5FFFu);
    RET();
    /* r11 -> an empty text */
    L("md_empty");
    OW(11, OW_VAL);
    I(A_MOV_IMM(0, 0));
    I(A_STR(0, 11, 0));
    RET();

    /* The number of instance r7 -> r2.  Uses r0, r1, r3. */
    L("md_number");
    I(A_MOV_IMM(2, 0));
    I(A_LDR(1, 7, MN_BASE));
    OW(3, OW_MODULES);
    L("md_number_next");
    I(A_LDR(3, 3, MN_NEXT));
    I(A_CMP_IMM(3, 0));
    I(COND_NE(A_CMP_R(3, 7)));
    I(COND_EQ(A_MOV_REG(15, 14)));
    I(A_LDR(0, 3, MN_BASE));
    I(A_CMP_R(0, 1));
    I(COND_EQ(A_ADD_IMM(2, 2, 1)));
    B("md_number_next");
    /* r1, r2 = numbers of a module and of an instance -> r3 = the module,
     * r4 = private word, r5 = name of the instance, r1, r2 = the next */
    L("md_list");
    I(A_MOV_REG(9, 1));
    I(A_MOV_REG(10, 2));
    I(A_MOV_IMM(8, 0));
    OW(7, OW_MODULES);
    I(A_LDR(7, 7, MN_NEXT));
    L("md_list_module");
    I(A_CMP_IMM(7, 0));
    FAIL_IF(IF_EQ, E_NOMORE);
    I(A_CMP_R(8, 9));
    BEQ("md_list_instance");
    CALL("md_other");
    I(A_ADD_IMM(8, 8, 1));
    B("md_list_module");
    L("md_list_instance");
    I(A_MOV_IMM(8, 0));
    I(A_LDR(1, 7, MN_BASE));
    L("md_list_which");
    I(A_CMP_R(8, 10));
    BEQ("md_list_this");
    I(A_LDR(7, 7, MN_NEXT));
    I(A_CMP_IMM(7, 0));
    FAIL_IF(IF_EQ, E_NOINSTANCE);
    I(A_LDR(0, 7, MN_BASE));
    I(A_CMP_R(0, 1));
    FAIL_IF(IF_NE, E_NOINSTANCE);
    I(A_ADD_IMM(8, 8, 1));
    B("md_list_which");
    L("md_list_this");
    I(A_LDR(2, 7, MN_NEXT));
    I(A_CMP_IMM(2, 0));
    I(COND_NE(A_LDR(2, 2, MN_BASE)));
    I(A_CMP_R(2, 1));
    I(COND_EQ(A_ADD_IMM(10, 10, 1)));
    I(COND_NE(A_ADD_IMM(9, 9, 1)));
    I(COND_NE(A_MOV_IMM(10, 0)));
    B("md_give");
    /* r1 = name -> r1, r2 = its numbers, the rest as above */
    L("md_lookup");
    CALL("md_need");
    CALL("md_number");
    I(A_MOV_REG(10, 2));
    I(A_MOV_IMM(9, 0));
    I(A_LDR(5, 7, MN_BASE));
    I(A_MOV_REG(6, 7));
    OW(7, OW_MODULES);
    I(A_LDR(7, 7, MN_NEXT));
    L("md_lookup_count");
    I(A_LDR(0, 7, MN_BASE));
    I(A_CMP_R(0, 5));
    BEQ("md_lookup_done");
    CALL("md_other");
    I(A_ADD_IMM(9, 9, 1));
    B("md_lookup_count");
    L("md_lookup_done");
    I(A_MOV_REG(7, 6));
    L("md_give");
    I(A_STR(9, 13, F_R1));
    I(A_STR(10, 13, F_R2));
    I(A_LDR(0, 7, MN_BASE));
    I(A_STR(0, 13, F_R3));
    I(A_LDR(0, 7, MN_PRIVATE));
    I(A_STR(0, 13, F_R4));
    I(A_ADD_IMM(0, 7, MN_NAME));
    I(A_STR(0, 13, F_R5));
    B("oc_ret");
    /* r7 -> the first record of the next module, or 0.  Uses r0, r1. */
    L("md_other");
    I(A_LDR(1, 7, MN_BASE));
    L("md_other_next");
    I(A_LDR(7, 7, MN_NEXT));
    I(A_CMP_IMM(7, 0));
    I(COND_NE(A_LDR(0, 7, MN_BASE)));
    I(COND_NE(A_CMP_R(0, 1)));
    I(A_CMP_IMM(7, 0));
    I(COND_EQ(A_MOV_REG(15, 14)));
    I(A_CMP_R(0, 1));
    BEQ("md_other_next");
    RET();

    /* r1 = <title>%<new instance> [<parameters>] */
    L("md_instance");
    I(A_MOV_REG(9, 1));
    CALL("md_find");
    FAIL_IF(IF_NE, E_INSTANCE);
    CALL("md_find_title");
    FAIL_IF(IF_EQ, E_NOMODULE);
    L("md_instance_name");
    I(A_LDRB_POST(0, 9, 1));
    I(A_CMP_IMM(0, ' '));
    FAIL_IF(IF_LS, E_BADNAME);
    I(A_CMP_IMM(0, '%'));
    BNE("md_instance_name");
    I(A_MOV_IMM(3, MN_SIZE));
    CALL("md_claim");
    FAIL_IF(IF_EQ, E_RMA);
    for (uint32_t i = MN_BASE; i <= MN_SWI; i += 4) {
        I(i == MN_PRIVATE ? A_MOV_IMM(0, 0) : A_LDR(0, 7, i));
        I(A_STR(0, 2, i));
    }
    I(A_MOV_IMM(0, 0));
    I(A_STR(0, 2, MN_CARD));
    I(A_LDR(1, 7, MN_BASE));
    L("md_instance_last");
    I(A_MOV_REG(6, 7));
    I(A_LDR(7, 7, MN_NEXT));
    I(A_CMP_IMM(7, 0));
    BEQ("md_instance_add");
    I(A_LDR(0, 7, MN_BASE));
    I(A_CMP_R(0, 1));
    BEQ("md_instance_last");
    L("md_instance_add");
    I(A_STR(7, 2, MN_NEXT));
    I(A_STR(2, 6, MN_NEXT));
    I(A_MOV_REG(7, 2));
    CALL("md_set_name");
    I(A_MOV_REG(11, 9));
    L("md_instance_space");
    I(A_LDRB(0, 11, 0));
    I(A_CMP_IMM(0, ' '));
    I(COND_EQ(A_ADD_IMM(11, 11, 1)));
    BEQ("md_instance_space");
    CALL("md_number");
    CALL("md_init");
    BEQ("oc_ret");
    I(A_MOV_IMM(4, 0));
    CALL("md_drop");
    B("oc_ret");
    /* The word at r9 becomes the name of instance r7; r9 = after it.  Uses
     * r0, r1. */
    L("md_set_name");
    I(A_ADD_IMM(1, 7, MN_NAME));
    L("md_set_letter");
    I(A_LDRB(0, 9, 0));
    I(A_CMP_IMM(0, ' '));
    I(COND_HI(A_ADD_IMM(9, 9, 1)));
    I(A_ADD_IMM(2, 7, MN_NAME + 15));
    I(COND_HI(A_CMP_R(2, 1)));
    I(COND_HI(A_STRB_POST(0, 1, 1)));
    I(A_CMP_IMM(0, ' '));
    BHI("md_set_letter");
    I(A_MOV_IMM(0, 0));
    I(A_STRB(0, 1, 0));
    RET();
    /* r1 = name, r2 = new name of the instance */
    L("md_rename");
    I(A_MOV_REG(9, 2));
    CALL("md_need");
    CALL("md_set_name");
    B("oc_ret");
    /* r1 = name of what becomes the first instance */
    L("md_prefer");
    CALL("md_need");
    CALL("md_unlink");
    I(A_LDR(1, 7, MN_BASE));
    OW(6, OW_MODULES);
    L("md_prefer_next");
    I(A_LDR(5, 6, MN_NEXT));
    I(A_CMP_IMM(5, 0));
    BEQ("md_prefer_here");
    I(A_LDR(0, 5, MN_BASE));
    I(A_CMP_R(0, 1));
    I(COND_NE(A_MOV_REG(6, 5)));
    BNE("md_prefer_next");
    B("md_prefer_put");
    L("md_prefer_here");                        /* the only one */
    I(A_LDR(5, 7, MN_NEXT));
    OW(6, OW_MODULES);
    L("md_prefer_back");
    I(A_LDR(0, 6, MN_NEXT));
    I(A_CMP_R(0, 5));
    I(COND_NE(A_MOV_REG(6, 0)));
    BNE("md_prefer_back");
    L("md_prefer_put");
    I(A_STR(5, 7, MN_NEXT));
    I(A_STR(7, 6, MN_NEXT));
    B("oc_ret");

    /* ---- SWIs and service calls ---- */

    /* From the dispatcher: r12 = the number of a SWI the ROM does not have. */
    L("md_swi");
    I(A_BIC_IMM(5, 12, 0x3F));
    OW(4, OW_MODULES);
    L("md_swi_next");
    I(A_LDR(4, 4, MN_NEXT));
    I(A_CMP_IMM(4, 0));
    BEQ("iq_unknown");
    I(A_LDR(6, 4, MN_CHUNK));
    I(A_CMP_R(6, 5));
    BNE("md_swi_next");
    I(A_LDR(10, 4, MN_SWI));
    I(A_CMP_IMM(10, 0));
    BEQ("md_swi_next");
    I(A_AND_IMM(11, 12, 0x3F));
    I(A_ADD_IMM(12, 4, MN_PRIVATE));
    /* A routine r10 with r11, r12 and the registers of the caller */
    L("md_swi_enter");
    I(A_LDR(5, 13, F_LR));                      /* N, Z, C and I as they were */
    I(A_AND_IMM(5, 5, 0xE8000000u));
    I(A_ORR_IMM(5, 5, 3));
    I(0xE330F000u | 5u << 16);                  /* TEQP r5, #0 */
    I(0xE1A00000u);
    I(A_LDM_NOWB(13, 0x03F0u));
    I(A_MOV_REG(14, 15));
    I(A_MOV_REG(15, 10));
    I(A_MOV_REG(10, 15));                       /* its flags */
    TEQP(PSR_I | 3);
    /* Results r0-r9, flags r10 */
    L("md_swi_done");
    I(A_MOV_REG(11, 13));
    I(A_STMIA(11, 0x03F0u));
    I(A_LDR(11, 13, F_LR));
    I(A_BIC_IMM(11, 11, 0xF0000000u));
    I(A_AND_IMM(12, 10, 0xE0000000u));
    I(A_ORR_REG(11, 11, 12));
    I(A_STR(11, 13, F_LR));
    I(A_LDR(11, 13, F_NUM - 4));                /* errors it dealt with */
    I(A_MOV_IMM(12, 0x1A00));
    I(A_STR(11, 12, 8));
    I(A_TST_IMM(10, V_FLAG));
    BEQ("x_done");
    I(A_ADD_IMM(11, 13, F_NUM + 8));            /* r1-r3 as it left them */
    I(A_STMIA(11, 0x000Eu));
    CALL("md_raise");
    B("oc_ret");

    /* Service call r1 with r0, r2-r8 to the modules, until one claims it: r1 =
     * 0.  Keeps r9-r12; the modules may change the others. */
    L("md_services");
    PUSH(0x5E00u);
    OW(10, OW_MODULES);
    L("md_services_next");
    I(A_LDR(10, 10, MN_NEXT));
    I(A_CMP_IMM(10, 0));
    BEQ("md_services_end");
    I(A_LDR(11, 10, MN_SERVICE));
    I(A_CMP_IMM(11, 0));
    BEQ("md_services_next");
    I(A_MOV_IMM(9, 0x1A00));
    I(A_LDR(9, 9, 8));
    PUSH(0x0600u);
    I(A_ADD_IMM(12, 10, MN_PRIVATE));
    I(A_MOV_REG(14, 15));
    I(A_MOV_REG(15, 11));
    POP(0x0600u);
    I(A_MOV_IMM(12, 0x1A00));
    I(A_STR(9, 12, 8));
    I(A_CMP_IMM(1, 0));
    BNE("md_services_next");
    L("md_services_end");
    POP(0x9E00u);

    /* ---- commands of modules ---- */

    /* The next command for a table position r6: its name.  r6 -> r8 = its
     * four words, r6 = the name after it.  Uses r0. */
    L("md_entry");
    I(A_LDRB_POST(0, 6, 1));
    I(A_CMP_IMM(0, 0));
    BNE("md_entry");
    I(A_ADD_IMM(6, 6, 3));
    I(A_BIC_IMM(8, 6, 3));
    I(A_ADD_IMM(6, 8, 16));
    RET();

    /* A variable is next in the command line, and what comes before it has been
     * copied to R2_EXPAND up to r5.  If that is the name of a command, as in
     * "Run<Obey$Dir>.File", it ends there: a space follows it.  The beginning of
     * a file name stays as it is.  Uses r0-r2. */
    L("cli_word");
    PUSH(0x41D8u);
    I(A_MOV_IMM(4, R2_EXPAND & 0xFF00u));
    I(A_ADD_IMM(4, 4, R2_EXPAND & 0xFFu));
    I(A_CMP_R(4, 5));
    BEQ("cli_word_end");
    I(A_MOV_REG(1, 4));
    L("cli_word_letter");
    I(A_LDRB_POST(0, 1, 1));
    I(A_ORR_IMM(0, 0, 0x20));
    I(A_SUB_IMM(0, 0, 'a'));
    I(A_CMP_IMM(0, 25));
    I(COND_HI(A_CMP_IMM(0, ('_' | 0x20) - 'a')));
    BHI("cli_word_end");
    I(A_CMP_R(1, 5));
    BLO("cli_word_letter");
    I(A_MOV_IMM(0, 0));
    I(A_STRB(0, 5, 0));
    for (int i = 0; i < 4; i++) {
        I(A_LDRB(0, 4, (uint32_t)i));
        if (i < 3) I(A_ORR_IMM(0, 0, 0x20));
        I(A_CMP_IMM(0, (uint8_t)"run"[i]));
        if (i < 3) BNE("cli_word_table");
    }
    BEQ("cli_word_found");
    L("cli_word_table");
    ROMADDR(6, CM_TABLE);
    I(A_MOV_IMM(7, CM_FIRST_OS));
    L("cli_word_next");
    I(A_MOV_REG(1, 4));
    I(A_MOV_REG(2, 6));
    CALL("md_match");
    BEQ("cli_word_found");
    I(A_MOV_IMM(1, 2));                         /* its name and syntax */
    L("cli_word_skip");
    I(A_LDRB_POST(0, 6, 1));
    I(A_CMP_IMM(0, 0));
    I(COND_EQ(A_SUBS_IMM(1, 1, 1)));
    BNE("cli_word_skip");
    I(A_SUBS_IMM(7, 7, 1));
    BNE("cli_word_next");
    OW(7, OW_MODULES);
    L("cli_word_module");
    I(A_LDR(7, 7, MN_NEXT));
    I(A_CMP_IMM(7, 0));
    BEQ("cli_word_end");
    I(A_LDR(6, 7, MN_COMMANDS));
    I(A_CMP_IMM(6, 0));
    BEQ("cli_word_module");
    L("cli_word_name");
    I(A_LDRB(0, 6, 0));
    I(A_CMP_IMM(0, 0));
    BEQ("cli_word_module");
    I(A_MOV_REG(1, 4));
    I(A_MOV_REG(2, 6));
    CALL("md_match");
    BEQ("cli_word_found");
    CALL("md_entry");
    B("cli_word_name");
    L("cli_word_found");
    I(A_MOV_IMM(0, ' '));
    I(A_STRB_POST(0, 5, 1));
    L("cli_word_end");
    POP(0x81D8u);

    /* OS_CLI: r4 = a command that the ROM does not have.  If no module has
     * it either, it may be a program. */
    L("md_cli");
    I(A_LDRB(0, 4, 0));
    I(A_CMP_IMM(0, '/'));
    BEQ("cli_run");
    OW(7, OW_MODULES);
    L("md_cli_module");
    I(A_LDR(7, 7, MN_NEXT));
    I(A_CMP_IMM(7, 0));
    BEQ("md_cli_none");
    I(A_LDR(6, 7, MN_COMMANDS));
    I(A_CMP_IMM(6, 0));
    BEQ("md_cli_module");
    L("md_cli_name");
    I(A_LDRB(0, 6, 0));
    I(A_CMP_IMM(0, 0));
    BEQ("md_cli_module");
    I(A_MOV_REG(1, 4));
    I(A_MOV_REG(2, 6));
    CALL("md_match");
    I(A_MOV_IMM(5, 0));
    I(COND_EQ(A_MOV_REG(5, 1)));
    I(A_CMP_IMM(0, '.'));
    I(COND_NE(A_SUB_IMM(5, 5, 1)));             /* the space or the end */
    CALL("md_entry");
    I(A_CMP_IMM(5, 0));
    I(COND_NE(A_CMN_IMM(5, 1)));
    BEQ("md_cli_name");
    I(A_LDR(9, 8, 0));                          /* only for *Help? */
    I(A_LDR(10, 8, 4));
    I(A_CMP_IMM(9, 0));
    BEQ("md_cli_name");
    I(A_TST_IMM(10, 0x40000000u));              /* for *Configure */
    BNE("md_cli_name");
    I(A_TST_IMM(10, 0x80000000u));              /* only while its own filing */
    BEQ("md_cli_always");                       /* system is selected? */
    CALL("kc_fs_base");
    I(A_LDR(1, 7, MN_BASE));
    I(A_CMP_R(0, 1));
    BNE("md_cli_name");
    L("md_cli_always");
    /* The parameters go on the stack: the command may do others. */
    I(A_SUB_IMM(13, 13, 0x100));
    I(A_MOV_IMM(1, 0));                         /* how many */
    I(A_MOV_REG(2, 13));
    I(A_MOV_IMM(3, ' '));                       /* what ended the last one */
    L("md_cli_first");
    I(A_LDRB_POST(0, 5, 1));
    I(A_CMP_IMM(0, ' '));
    BEQ("md_cli_first");
    L("md_cli_letter");
    I(A_CMP_IMM(0, ' '));
    I(COND_LO(A_MOV_IMM(0, 0)));
    I(A_STRB_POST(0, 2, 1));
    BLO("md_cli_counted");
    BEQ("md_cli_after");
    I(A_CMP_IMM(3, ' '));
    I(COND_EQ(A_ADD_IMM(1, 1, 1)));
    I(COND_EQ(A_MOV_IMM(3, 0)));
    I(A_CMP_IMM(0, '"'));
    I(COND_EQ(A_EOR_IMM(3, 3, '"')));           /* inside quotes, or not */
    L("md_cli_go_on");
    I(A_LDRB_POST(0, 5, 1));
    I(A_ADD_IMM(12, 13, 0xFF));
    I(A_CMP_R(2, 12));
    I(COND_CS(A_MOV_IMM(0, 0)));
    B("md_cli_letter");
    L("md_cli_after");
    I(A_CMP_IMM(3, 0));
    I(COND_EQ(A_MOV_IMM(3, ' ')));
    B("md_cli_go_on");
    L("md_cli_counted");
    I(A_AND_IMM(0, 10, 0xFF));
    I(A_CMP_R(1, 0));
    BLO("md_cli_syntax");
    I(A_LSR_IMM(0, 10, 16));
    I(A_AND_IMM(0, 0, 0xFF));
    I(A_CMP_R(1, 0));
    BHI("md_cli_syntax");
    I(A_LDR(0, 7, MN_BASE));
    I(A_ADD_REG(3, 9, 0));
    I(A_MOV_REG(0, 13));
    I(A_ADD_IMM(12, 7, MN_PRIVATE));
    CALL("md_enter");
    BEQ("md_cli_done");
    CALL("md_raise");
    L("md_cli_done");
    I(A_ADD_IMM(13, 13, 0x100));
    B("oc_ret");
    L("md_cli_syntax");
    I(A_ADD_IMM(13, 13, 0x100));
    I(A_LDR(1, 8, 8));
    I(A_CMP_IMM(1, 0));
    FAIL_IF(IF_EQ, E_PARAMETERS);
    I(A_LDR(0, 7, MN_BASE));
    I(A_ADD_REG(1, 1, 0));
    I(A_MOV_IMM(0, 0xDC));
    CALL("x_raise");
    B("oc_ret");
    /* Service_UKCommand, r0 = the command.  Claimed: r0 = 0 or an error. */
    L("md_cli_none");
    I(A_MOV_REG(0, 4));
    I(A_MOV_IMM(1, 4));
    PUSH(0x0010u);
    CALL("md_services");
    POP(0x0010u);
    I(A_CMP_IMM(1, 0));
    BNE("cli_run");
    I(A_CMP_IMM(0, 0));
    BEQ("oc_ret");
    CALL("md_raise");
    B("oc_ret");

    /* ---- star commands ---- */

    L("cm_rmload");
    I(A_MOV_IMM(5, 1));
    B("md_command");
    L("cm_rmrun");
    I(A_MOV_IMM(5, 0));
    B("md_command");
    L("cm_rmkill");
    I(A_MOV_IMM(5, 4));
    B("md_command");
    L("cm_rmreinit");
    I(A_MOV_IMM(5, 3));
    L("md_command");                            /* OS_Module r5 with a name */
    CALL("om_space");
    BLO("cm_syntax");
    I(A_MOV_REG(1, 4));
    I(A_MOV_REG(2, 4));
    L("md_command_word");
    I(A_LDRB(0, 2, 0));
    I(A_CMP_IMM(0, ' '));
    I(COND_HI(A_ADD_IMM(2, 2, 1)));
    BHI("md_command_word");
    L("md_command_space");
    I(A_LDRB(0, 2, 0));
    I(A_CMP_IMM(0, ' '));
    I(COND_EQ(A_ADD_IMM(2, 2, 1)));
    BEQ("md_command_space");
    I(A_CMP_IMM(5, 4));
    I(COND_EQ(A_CMP_IMM(0, ' ')));
    BHI("cm_syntax");
    I(A_MOV_REG(0, 5));
    L("md_command_do");
    SWI_(OS_Module);
    CALL("st_leave");                           /* it may have done commands */
    B("cm_exit");
    L("cm_rmclear");
    CALL("cm_last");
    I(A_MOV_IMM(0, 9));
    B("md_command_do");
    L("cm_rmtidy");
    CALL("cm_last");
    I(A_MOV_IMM(0, 8));
    B("md_command_do");

    /* *RMEnsure <module> <version> [<command>] */
    L("cm_rmensure");
    CALL("cm_first");
    CALL("om_space");
    BLO("cm_syntax");
    CALL("md_version");                         /* 0 when a command comes at once */
    I(A_MOV_REG(5, 0));
    WORK(1, W_A);
    CALL("md_find");
    BEQ("cm_rmensure_no");
    PUSH(0x0010u);
    CALL("md_module_version");
    POP(0x0010u);
    I(A_CMP_R(0, 5));
    BHS("cm_exit");
    L("cm_rmensure_no");
    CALL("om_space");
    STOP_IF(IF_LO, E_TOOOLD);
    OW(1, OW_COMMAND);
    I(A_MOV_IMM(2, 255));
    L("cm_rmensure_copy");
    I(A_LDRB_POST(0, 4, 1));
    I(A_SUBS_IMM(2, 2, 1));
    I(COND_EQ(A_MOV_IMM(0, 0)));
    I(A_CMP_IMM(0, ' '));
    I(COND_LO(A_MOV_IMM(0, 0)));
    I(A_STRB_POST(0, 1, 1));
    BHS("cm_rmensure_copy");
    B("cm_if_run");
    /* The version in the help text of r7, or 0 -> r0 = 100 times it.  Uses
     * r1-r4. */
    L("md_module_version");
    I(A_LDR(4, 7, MN_BASE));
    I(A_LDR(0, 4, MH_HELP));
    I(A_CMP_IMM(0, 0));
    I(COND_EQ(A_MOV_REG(15, 14)));
    I(A_ADD_REG(4, 4, 0));
    I(A_MOV_IMM(2, 0));                         /* after the name? */
    L("md_module_digit");
    I(A_LDRB(0, 4, 0));
    I(A_CMP_IMM(0, 0));
    I(COND_EQ(A_MOV_REG(15, 14)));
    I(A_CMP_IMM(0, ' '));
    I(COND_LO(A_CMP_IMM(0, 9)));
    I(COND_EQ(A_MOV_IMM(2, 1)));
    I(A_SUB_IMM(1, 0, '0'));
    I(A_CMP_IMM(1, 10));
    I(COND_CS(A_MOV_IMM(1, 0)));
    I(COND_LO(A_MOV_IMM(1, 1)));
    I(A_TST_REG(1, 2));
    I(COND_EQ(A_ADD_IMM(4, 4, 1)));
    BEQ("md_module_digit");
    /* The version number at r4, which moves on -> r0 = 100 times it.  Uses
     * r1-r3. */
    L("md_version");
    I(A_MOV_IMM(0, 0));
    I(A_MOV_IMM(2, 0));                         /* places after the point + 1 */
    L("md_version_digit");
    I(A_LDRB(1, 4, 0));
    I(A_CMP_IMM(1, '.'));
    I(COND_EQ(A_CMP_IMM(2, 0)));
    I(COND_EQ(A_MOV_IMM(2, 1)));
    I(COND_EQ(A_ADD_IMM(4, 4, 1)));
    BEQ("md_version_digit");
    I(A_SUB_IMM(1, 1, '0'));
    I(A_CMP_IMM(1, 10));
    BHS("md_version_end");
    I(A_ADD_IMM(4, 4, 1));
    I(A_CMP_IMM(2, 3));
    BEQ("md_version_digit");                    /* only two count */
    I(A_ADD_REG_LSL(0, 0, 0, 2));
    I(A_ADD_REG_LSL(0, 1, 0, 1));
    I(A_CMP_IMM(2, 0));
    I(COND_NE(A_ADD_IMM(2, 2, 1)));
    B("md_version_digit");
    L("md_version_end");
    I(A_CMP_IMM(2, 0));
    I(COND_EQ(A_MOV_IMM(2, 1)));
    L("md_version_scale");
    I(A_CMP_IMM(2, 3));
    I(COND_EQ(A_MOV_REG(15, 14)));
    I(A_ADD_REG_LSL(0, 0, 0, 2));
    I(A_MOV_LSL(0, 0, 1));
    I(A_ADD_IMM(2, 2, 1));
    B("md_version_scale");

    /* *Modules and *Help [<subject>]: c/utility.c */
    L("cm_modules");
    CALL("cm_last");
    CALL("kc_modules");
    B("cm_exit");
    L("cm_help");
    I(A_MOV_REG(0, 4));
    ROMADDR(1, CM_TABLE);
    I(A_MOV_IMM(2, CM_COUNT));
    I(A_MOV_IMM(3, CM_FIRST_OS));
    CALL("kc_help");
    I(A_MOV_REG(5, 0));
    CALL("st_leave");                           /* it may have done commands */
    I(A_CMP_IMM(5, 0));
    BEQ("cm_exit");
    I(A_MOV_REG(0, 5));
    CALL("md_raise");
    B("cm_exit");

    /* ---- names of SWIs ---- */

    /* r0 = number, r1, r2 = buffer -> r2 = length with the 0 at the end */
    L("md_swi_name");
    I(A_SUB_IMM(13, 13, 0x40));
    I(A_MOV_REG(4, 13));
    I(A_BIC_IMM(5, 0, 0xFF000000u));
    I(A_TST_IMM(5, OS_X));
    I(A_MOV_IMM(0, 'X'));
    I(COND_NE(A_STRB_POST(0, 4, 1)));
    I(A_BIC_IMM(5, 5, OS_X));
    I(A_CMP_IMM(5, 0x200));
    BHS("md_swi_name_module");
    COPYTEXT(4, "OS_");
    I(A_CMP_IMM(5, 0x100));
    BHS("md_swi_name_writei");
    I(A_CMP_IMM(5, MD_NAMES_END));
    BHS("md_swi_name_no");
    ROMADDR(2, MD_NAMES);
    I(A_MOV_REG(6, 5));
    CALL("md_string");
    I(A_LDRB(0, 2, 0));
    I(A_CMP_IMM(0, 0));
    BNE("md_swi_name_add");
    L("md_swi_name_no");
    COPYTEXT(4, "Undefined");
    B("md_swi_name_end");
    L("md_swi_name_writei");
    COPYTEXT(4, "WriteI+");
    I(A_AND_IMM(5, 5, 0xFF));
    I(A_CMP_IMM(5, ' '));
    BLO("md_swi_name_number");
    I(A_CMP_IMM(5, 0x7F));
    BHS("md_swi_name_number");
    I(A_MOV_IMM(0, '"'));
    I(A_STRB_POST(0, 4, 1));
    I(A_STRB_POST(5, 4, 1));
    I(A_STRB_POST(0, 4, 1));
    B("md_swi_name_end");
    L("md_swi_name_module");
    I(A_CMP_IMM(5, IIC_CONTROL));
    BNE("md_swi_name_chunk");
    ROMADDR(2, MD_NAMES);
    I(A_MOV_IMM(6, MD_NAMES_END));
    CALL("md_string");
    B("md_swi_name_add");
    L("md_swi_name_chunk");
    I(A_BIC_IMM(1, 5, 0x3F));
    I(A_AND_IMM(5, 5, 0x3F));
    OW(7, OW_MODULES);
    L("md_swi_name_next");
    I(A_LDR(7, 7, MN_NEXT));
    I(A_CMP_IMM(7, 0));
    BEQ("md_swi_name_user");
    I(A_LDR(0, 7, MN_CHUNK));
    I(A_CMP_R(0, 1));
    BNE("md_swi_name_next");
    CALL("md_swi_names");
    PUSH(0x0004u);
    BEQ("md_swi_name_prefix");
    CALL("md_swi_code");
    BEQ("md_swi_name_title");
    POP(0x0004u);                               /* its code adds the name */
    I(A_MOV_REG(0, 5));
    I(A_MOV_REG(1, 13));
    I(A_SUB_REG(2, 4, 13));
    I(A_MOV_IMM(3, 0x40));
    I(A_MOV_REG(14, 15));
    I(A_MOV_REG(15, 10));
    I(A_CMP_IMM(2, 0x3F));
    I(COND_CS(A_MOV_IMM(2, 0x3F)));
    I(A_ADD_REG(4, 13, 2));
    B("md_swi_name_end");
    L("md_swi_name_title");
    CALL("md_title");
    L("md_swi_name_prefix");
    CALL("md_swi_copy");
    I(A_MOV_IMM(0, '_'));
    I(A_STRB_POST(0, 4, 1));
    POP(0x0004u);
    CALL("md_swi_names");
    BNE("md_swi_name_number");
    I(A_ADD_IMM(6, 5, 1));                      /* the name, if it has one */
    L("md_swi_name_count");
    I(A_LDRB_POST(0, 2, 1));
    I(A_CMP_IMM(0, 0));
    BNE("md_swi_name_count");
    I(A_LDRB(0, 2, 0));
    I(A_CMP_IMM(0, 0));
    BEQ("md_swi_name_number");
    I(A_SUBS_IMM(6, 6, 1));
    BNE("md_swi_name_count");
    L("md_swi_name_add");
    CALL("md_swi_copy");
    B("md_swi_name_end");
    L("md_swi_name_user");
    COPYTEXT(4, "User");
    B("md_swi_name_end");
    L("md_swi_name_number");                    /* r5 in decimal */
    I(A_MOV_REG(0, 5));
    I(A_MOV_IMM(6, 0));
    L("md_swi_name_digit");
    I(A_MOV_IMM(1, 10));
    CALL("cm_div");
    PUSH(0x0002u);
    I(A_ADD_IMM(6, 6, 1));
    I(A_CMP_IMM(0, 0));
    BNE("md_swi_name_digit");
    L("md_swi_name_digits");
    POP(0x0001u);
    I(A_ADD_IMM(0, 0, '0'));
    I(A_STRB_POST(0, 4, 1));
    I(A_SUBS_IMM(6, 6, 1));
    BNE("md_swi_name_digits");
    L("md_swi_name_end");
    I(A_MOV_IMM(0, 0));
    I(A_STRB_POST(0, 4, 1));
    I(A_SUB_REG(2, 4, 13));
    I(A_LDR(3, 13, 0x40 + F_R2));
    I(A_CMP_R(2, 3));
    BHI("md_swi_name_long");
    I(A_STR(2, 13, 0x40 + F_R2));
    I(A_LDR(1, 13, 0x40 + F_R1));
    I(A_MOV_REG(3, 13));
    L("md_swi_name_out");
    I(A_LDRB_POST(0, 3, 1));
    I(A_STRB_POST(0, 1, 1));
    I(A_SUBS_IMM(2, 2, 1));
    BNE("md_swi_name_out");
    I(A_ADD_IMM(13, 13, 0x40));
    B("oc_ret");
    L("md_swi_name_long");
    I(A_ADD_IMM(13, 13, 0x40));
    FAIL(E_OVERFLOW);
    /* Copies up to 28 letters from r2 to r4, which moves on.  Uses r0, r3. */
    L("md_swi_copy");
    I(A_ADD_IMM(3, 4, 28));
    L("md_swi_letter");
    I(A_LDRB_POST(0, 2, 1));
    I(A_CMP_IMM(0, ' '));
    I(COND_HI(A_CMP_R(3, 4)));
    I(COND_HI(A_STRB_POST(0, 4, 1)));
    BHI("md_swi_letter");
    RET();
    /* The names of the SWIs of r7 -> r2; Z clear: it has none.  Uses r0. */
    L("md_swi_names");
    I(A_LDR(2, 7, MN_BASE));
    I(A_LDR(0, 2, MH_NAMES));
    I(A_ADD_REG(2, 2, 0));
    I(A_SUB_IMM(0, 0, 1));                      /* 0 is too much, too */
    I(A_CMP_IMM(0, 0x1000000));
    BHS("md_match_no");
    I(A_CMP_R(0, 0));
    RET();
    /* The code of r7 for that -> r10, r12 = its private word; Z set: it has
     * none.  Uses r0. */
    L("md_swi_code");
    I(A_LDR(0, 7, MN_BASE));
    I(A_LDR(10, 0, MH_NAMES + 4));
    I(A_ADD_IMM(12, 7, MN_PRIVATE));
    I(A_CMP_IMM(10, 0x1000000));
    I(COND_CS(A_MOV_IMM(10, 0)));
    I(A_CMP_IMM(10, 0));
    I(COND_NE(A_ADD_REG(10, 10, 0)));
    RET();
    /* String number r6 from r2 on -> r2.  Uses r0, r6. */
    L("md_string");
    I(A_SUBS_IMM(6, 6, 1));
    I(COND_MI(A_MOV_REG(15, 14)));
    L("md_string_skip");
    I(A_LDRB_POST(0, 2, 1));
    I(A_CMP_IMM(0, 0));
    BNE("md_string_skip");
    B("md_string");

    /* r1 = name -> r0 = number */
    L("md_swi_number");
    I(A_MOV_IMM(9, 0));
    I(A_LDRB(0, 1, 0));
    I(A_CMP_IMM(0, 'X'));
    I(COND_EQ(A_ADD_IMM(1, 1, 1)));
    I(COND_EQ(A_MOV_IMM(9, OS_X)));
    I(A_MOV_REG(4, 1));
    static const char os[] = "OS_";
    for (unsigned i = 0; i < 3; i++) {
        I(A_LDRB_POST(0, 1, 1));
        I(A_CMP_IMM(0, (uint8_t)os[i]));
        BNE("md_swi_number_module");
    }
    ROMADDR(2, MD_NAMES);
    I(A_MOV_REG(5, 1));
    I(A_MOV_IMM(6, 0));
    L("md_swi_number_os");
    CALL("md_same");
    BEQ("md_swi_number_yes");
    I(A_ADD_IMM(6, 6, 1));
    I(A_CMP_IMM(6, MD_NAMES_END));
    BNE("md_swi_number_os");
    L("md_swi_number_module");
    ROMADDR(2, MD_NAMES);
    I(A_MOV_IMM(6, MD_NAMES_END));
    CALL("md_string");
    I(A_MOV_REG(5, 4));
    CALL("md_same");
    I(COND_EQ(A_MOV_IMM(6, IIC_CONTROL)));
    BEQ("md_swi_number_yes");
    OW(7, OW_MODULES);
    L("md_swi_number_next");
    I(A_LDR(7, 7, MN_NEXT));
    I(A_CMP_IMM(7, 0));
    FAIL_IF(IF_EQ, E_NOSWI);
    I(A_LDR(6, 7, MN_CHUNK));
    I(A_CMP_IMM(6, 0));
    BEQ("md_swi_number_next");
    CALL("md_swi_names");
    BNE("md_swi_number_code");
    I(A_MOV_REG(1, 4));                         /* its prefix, and "_" */
    L("md_swi_number_prefix");
    I(A_LDRB_POST(3, 2, 1));
    I(A_LDRB_POST(0, 1, 1));
    I(A_CMP_IMM(3, 0));
    I(COND_EQ(A_MOV_IMM(12, '_')));
    I(COND_NE(A_MOV_REG(12, 3)));
    I(A_CMP_R(0, 12));
    BNE("md_swi_number_next");
    I(A_CMP_IMM(3, 0));
    BNE("md_swi_number_prefix");
    I(A_MOV_REG(5, 1));
    I(A_ADD_IMM(8, 6, 0x40));
    L("md_swi_number_name");
    I(A_LDRB(0, 2, 0));
    I(A_CMP_IMM(0, 0));
    I(COND_NE(A_CMP_R(6, 8)));
    BEQ("md_swi_number_next");
    CALL("md_same");
    BEQ("md_swi_number_yes");
    I(A_ADD_IMM(6, 6, 1));
    B("md_swi_number_name");
    L("md_swi_number_code");
    CALL("md_swi_code");
    BEQ("md_swi_number_next");
    PUSH(0x0290u);
    I(0xE3E00000u);                             /* MVN r0, #0: text to number */
    I(A_MOV_REG(1, 4));
    I(A_MOV_REG(14, 15));
    I(A_MOV_REG(15, 10));
    POP(0x0290u);
    I(A_CMP_IMM(0, 0x40));
    BHS("md_swi_number_next");
    I(A_ORR_REG(6, 6, 0));
    L("md_swi_number_yes");
    I(A_ORR_REG(6, 6, 9));
    I(A_STR(6, 13, F_R0));
    B("oc_ret");
    /* Z set: the word at r5 is the name at r2.  r2 = the next name.  Uses r0,
     * r1, r3. */
    L("md_same");
    I(A_MOV_REG(1, 5));
    I(A_LDRB(3, 2, 0));
    I(A_CMP_IMM(3, 0));
    I(COND_EQ(A_ADD_IMM(2, 2, 1)));
    BEQ("md_match_no");
    I(A_MOV_IMM(12, 0));                        /* differences */
    L("md_same_letter");
    I(A_LDRB_POST(3, 2, 1));
    I(A_LDRB_POST(0, 1, 1));
    I(A_CMP_IMM(3, 0));
    BEQ("md_same_end");
    I(A_CMP_R(0, 3));
    I(COND_NE(A_MOV_IMM(12, 1)));
    I(COND_NE(A_MOV_REG(1, 5)));                /* stay inside the word */
    B("md_same_letter");
    L("md_same_end");
    I(A_CMP_IMM(0, ' '));
    I(COND_HI(A_MOV_IMM(12, 1)));
    I(A_CMP_IMM(12, 0));
    RET();

    *cp = c;
    *pcp = pc;
}
#endif
