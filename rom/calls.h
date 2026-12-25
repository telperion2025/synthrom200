/* SPDX-License-Identifier: Apache-2.0
 * calls.h - smaller SWIs that programs use: heaps, conversions, dates,
 * OS_ReadArgs, OS_HeapSort, mode variables.
 *
 * Written from the public RISC OS 2 register descriptions only.  Included by
 * oscalls.h after clock.h, whose macros it uses with those of the headers
 * before it.  Handlers are entered and left as described in oscalls.h.
 */
#ifndef ROM_CALLS_H
#define ROM_CALLS_H

#define CS_BASE    (RMA_BASE + 0x100u)
#define CS_TEXT    0x000u       /* a number as text, ending at +&40 */
#define CS_PARTS   0x040u       /* date: words P_* */
#define CS_STAMP   0x080u       /* time stamp: +0 top byte, +4 low word */
#define CS_SORT    0x088u       /* OS_HeapSort: type or routine, its r12 */
#define CS_GSEND   0x090u       /* OS_GSInit: end of the text */
#define CS_KEYS    0x094u       /* OS_InstallKeyHandler */
#define CS_CHANGED 0x098u       /* OS_ChangedBox: 5 words */
#define CS_GS      0x100u       /* text made by OS_GSInit */
#define CS_FORMAT  0x200u       /* Sys$DateFormat; OS_ReadArgs: a number */
#define CS_SIZE    0x300u
#define SCREEN_SIZE 163840u     /* OS_ReadVduVariables 150 */
#define CS_ROM     0x79000u     /* ROM offset of the tables below */
#define CS_NAMES   CS_ROM       /* weekdays and months, 10 bytes each */
#define CS_CODES   (CS_ROM + 0x100u)    /* of dates: {letters, kind, part} */
#define CS_DEFAULT (CS_ROM + 0x160u)    /* date format */
#define CS_FORMATNAME (CS_ROM + 0x180u)
#define CS_UNITS   (CS_ROM + 0x190u)    /* of file sizes, 8 bytes each */
#define CS_ROMSIZE 0x1B0u

enum { P_CS, P_SE, P_MI, P_24, P_12, P_WEEKDAY, P_DAY, P_MONTH, P_YEAR,
       P_CENTURY, P_YEARDAY, P_WEEK };
enum { K_ONE, K_TWO, K_THREE, K_AMPM, K_DAYNAME, K_DAY3, K_MONTHNAME, K_MONTH3,
       K_TH };
struct date_code { char letters[2]; uint8_t kind, part; };
static const struct date_code date_codes[] = {
    { "CS", K_TWO, P_CS }, { "SE", K_TWO, P_SE }, { "MI", K_TWO, P_MI },
    { "12", K_TWO, P_12 }, { "24", K_TWO, P_24 }, { "AM", K_AMPM, P_24 },
    { "PM", K_AMPM, P_24 }, { "WE", K_DAYNAME, P_WEEKDAY },
    { "W3", K_DAY3, P_WEEKDAY }, { "WN", K_ONE, P_WEEKDAY },
    { "DY", K_TWO, P_DAY }, { "ST", K_TH, P_DAY }, { "MO", K_MONTHNAME, P_MONTH },
    { "M3", K_MONTH3, P_MONTH }, { "MN", K_TWO, P_MONTH }, { "CE", K_TWO, P_CENTURY },
    { "YR", K_TWO, P_YEAR }, { "WK", K_TWO, P_WEEK }, { "DN", K_THREE, P_YEARDAY } };

#define CS(rd, off) do { I(A_MOV_IMM(rd, RMA_BASE)); \
        I(A_ADD_IMM(rd, rd, CS_BASE - RMA_BASE)); \
        if ((off) != 0) I(A_ADD_IMM(rd, rd, off)); } while (0)
#define VDU_VARS(rd) I(A_MOV_IMM(rd, 0x780))
/* rd = rn[rm] and back; STRB rd, [rn, #-1]!; MOV rd, rm, ASR #n or rs */
#define A_LDR_INDEX(rd, rn, rm) (0xE7900100u | (uint32_t)(rn) << 16 | (uint32_t)(rd) << 12 | (uint32_t)(rm))
#define A_STR_INDEX(rd, rn, rm) (0xE7800100u | (uint32_t)(rn) << 16 | (uint32_t)(rd) << 12 | (uint32_t)(rm))
#define A_STRB_DOWN(rd, rn)     (0xE5600001u | (uint32_t)(rn) << 16 | (uint32_t)(rd) << 12)
#define A_ASR_REG(rd, rm, rs)   (0xE1A00050u | (uint32_t)(rd) << 12 | (uint32_t)(rs) << 8 | (uint32_t)(rm))
#define A_ASR_IMM(rd, rm, n)    (0xE1A00040u | (uint32_t)(rd) << 12 | (uint32_t)(n) << 7 | (uint32_t)(rm))
#define A_RSB_IMM(rd, rn, v)    (0xE2600000u | (uint32_t)(rn) << 16 | (uint32_t)(rd) << 12 | A_IMM12(v))
#define BGE(to)  TO(0xAA000000u, to)
#define BLT(to)  TO(0xBA000000u, to)
#define BGT(to)  TO(0xCA000000u, to)
#define BLE(to)  TO(0xDA000000u, to)
/* Like FAIL_IF, but r12 is only changed if it fails. */
#define FAIL_ON(cond, err) do { I(COND((cond) >> 28, A_MOV_IMM(12, err))); \
                                TO(cond, "oc_fail"); } while (0)
#define UPPER(r) do { I(A_CMP_IMM(r, 'a')); I(COND_CS(A_SUB_IMM(r, r, 32))); } while (0)

static void emit_calls(rom_asm *ra, uint32_t *rom, uint32_t **cp, uint32_t *pcp)
{
    uint32_t *c = *cp, pc = *pcp;
    static const char names[19][10] = { "Sunday", "Monday", "Tuesday", "Wednesday",
        "Thursday", "Friday", "Saturday", "January", "February", "March", "April",
        "May", "June", "July", "August", "September", "October", "November", "December" };
    static const char units[3][8] = { " bytes", "Kbytes", "Mbytes" };
    uint8_t *data = (uint8_t *)rom;
    memcpy(data + CS_NAMES, names, sizeof names);
    memcpy(data + CS_CODES, date_codes, sizeof date_codes);
    strcpy((char *)data + CS_DEFAULT, "%24:%MI:%SE %DY-%M3-%CE%YR");
    strcpy((char *)data + CS_FORMATNAME, "Sys$DateFormat");
    memcpy(data + CS_UNITS, units, sizeof units);

    /* From the dispatcher: r12 = the number of a SWI not in its table. */
    static const struct { uint8_t first, last; const char *to; } calls[] = {
        { 0x12, 0x12, "cs_setenv" },    { 0x18, 0x19, "cs_none" },      { 0x1A, 0x1A, "cs_memc" },
        { 0x1C, 0x1C, "cs_mouse" },     { 0x1D, 0x1D, "cs_heap" },
        { 0x25, 0x25, "cs_gsinit" },    { 0x26, 0x26, "cs_gsread" },
        { 0x28, 0x28, "cs_convert" },   { 0x2A, 0x2A, "cs_area" },
        { 0x2E, 0x2E, "sp_swi" },       { 0x32, 0x32, "vd_swi_read" },  { 0x45, 0x45, "vd_swi_plot" },
        { 0x34, 0x34, "iq_call_vector" }, { 0x2F, 0x2F, "cs_palette" },   { 0x35, 0x35, "cs_modevar" },
        { 0x36, 0x37, "oc_ret" },       { 0x3A, 0x3A, "cs_address" },
        { 0x3E, 0x3E, "cs_keys" },      { 0x3F, 0x3F, "cs_mode" },
        { 0x41, 0x41, "cs_screen" },    { 0x44, 0x44, "cs_pretty" },
        { 0x49, 0x49, "cs_args" },      { 0x4A, 0x4A, "cs_ramfs" },
        { 0x48, 0x48, "cs_writeenv" }, { 0x4B, 0x4B, "iq_claim_device" }, { 0x4C, 0x4C, "iq_release_device" },
        { 0x4D, 0x4D, "cs_delink" },    { 0x4E, 0x4E, "oc_ret" },
        { 0x50, 0x50, "cs_die" },       { 0x51, 0x51, "cs_pages" },
        { 0x54, 0x54, "iq_add_callback" }, { 0x55, 0x55, "cs_handler" },
        { 0x56, 0x56, "oc_ret" },       { 0x57, 0x57, "cs_serial" },
        { 0x59, 0x59, "cs_confirm" },   { 0x5A, 0x5A, "cs_changed" },
        { 0x5B, 0x5B, "cs_crc" },
        { 0x5C, 0x5C, "cs_dynamic" },   { 0x5D, 0x5D, "cs_no_printer" },
        { 0x4F, 0x4F, "cs_sort" },      { 0xC0, 0xC0, "cs_standard" },
        { 0xC1, 0xC1, "cs_date" },      { 0xD0, 0xE8, "cs_convert" },
        { 0xEB, 0xEC, "cs_filesize" } };
    enum { NCALLS = 0xF0 };
    L("cs_swi");
    I(A_CMP_IMM(12, NCALLS));
    BHS("md_swi");
    I(A_ADD_REG_LSL(15, 15, 12, 2));
    I(A_MOV_REG(0, 0));
    for (unsigned n = 0; n < NCALLS; n++) {
        const char *to = "md_swi";
        for (unsigned i = 0; i < sizeof calls / sizeof calls[0]; i++)
            if (n >= calls[i].first && n <= calls[i].last) to = calls[i].to;
        B(to);
    }

    /* ---- small ones ---- */

    /* OS_BreakCtrl, OS_UnusedSWI: there was no handler. */
    L("cs_none");
    I(A_MOV_IMM(0, 0));
    L("cs_ret_r0");
    I(A_STR(0, 13, F_R0));
    B("oc_ret");
    /* OS_UpdateMEMC: r0 = bits, r1 = which of them to change -> r0 = the bits
     * before. */
    L("cs_memc");
    I(A_MOV_IMM(4, 0x114));
    I(A_LDR(5, 4, 0));
    I(A_BIC_IMM(1, 1, 0xFF000000u));
    I(A_BIC_IMM(1, 1, 0x00FF0000u));
    I(A_BIC_IMM(1, 1, 0x0000F000u));
    I(A_AND_REG(0, 0, 1));
    I(A_BIC_REG(6, 5, 1));
    I(A_ORR_REG(6, 6, 0));
    I(A_STR(6, 4, 0));
    I(A_STR(6, 6, 0));                          /* the address is the value */
    I(A_MOV_REG(0, 5));
    B("cs_ret_r0");
    /* OS_Mouse -> r0 = x, r1 = y, r2 = buttons, r3 = time. */
    L("cs_mouse");
    I(A_MOV_IMM(4, 0x1A80));
    I(A_LDR(2, 4, 0));
    I(A_LDR(0, 4, 4));
    I(A_LDR(1, 4, 8));
    I(A_MOV_IMM(3, TICKS));
    I(A_LDR(3, 3, 0));
    I(A_ADD_IMM(4, 13, F_R0));
    I(A_STMIA(4, 0x000Fu));
    B("oc_ret");
    /* OS_ChangeDynamicArea: no area can change its size. */
    L("cs_area");
    I(A_CMP_IMM(1, 0));
    BEQ("oc_ret");
    FAIL(E_NOMOVE);
    /* OS_ReadPalette: r0 = colour, r1 = type -> r2, r3 = &BBGGRR00 + type. */
    L("cs_palette");
    CALL("cs_colour");
    I(A_LDRB(1, 13, F_R1));
    I(A_ORR_REG(2, 2, 1));
    I(A_STR(2, 13, F_R2));
    I(A_STR(2, 13, F_R3));
    B("oc_ret");
    /* Colour r0, of type r1 (24: the border) -> r2 = &BBGGRR00, with the low
     * digits 0, as the hardware has only 4 bits of each.  Uses r0, r3. */
    L("cs_colour");
    I(A_AND_IMM(0, 0, 0xF));
    I(A_AND_IMM(1, 1, 0xFF));
    I(A_CMP_IMM(1, 24));
    I(COND_EQ(A_MOV_IMM(0, 16)));
    I(A_MOV_IMM(3, 0x1B00));
    I(A_LDR_INDEX(3, 3, 0));                    /* &BGR */
    I(A_AND_IMM(2, 3, 0xF));
    I(A_MOV_LSL(2, 2, 12));
    I(A_AND_IMM(0, 3, 0xF0));
    I(A_ORR_REG_LSL(2, 2, 0, 16));
    I(A_AND_IMM(0, 3, 0xF00));
    I(A_ORR_REG_LSL(2, 2, 0, 20));
    RET();
    /* OS_ValidateAddress: C clear if r0 up to r1 is all memory. */
    L("cs_address");
    MEMORY_LIMIT(4, 5);
    CARRY_SET();
    I(A_LDR(1, 13, F_R1));
    I(A_CMP_R(1, 0));
    BLO("oc_ret");
    I(A_CMP_R(1, 4));
    BLS("cs_carry_clear");
    I(A_CMP_IMM(0, RMA_BASE));
    BLO("oc_ret");
    I(A_CMP_IMM(1, 0x2000000));
    BHI("oc_ret");
    L("cs_carry_clear");
    CARRY_CLEAR();
    B("oc_ret");
    /* OS_SetEnv: like OS_ChangeEnvironment for r0 = exit handler, r1 = end of
     * memory, r4-r7 = handlers of errors in hardware; r2 = end of the
     * application space, r3 = 0. */
    L("cs_setenv");
    static const uint8_t setenv[][2] = {        /* where in the frame, slot */
        { F_R0, 11 }, { F_R1, 0 }, { F_R4, 1 }, { F_R5, 2 }, { F_R6, 3 }, { F_R4 + 12, 4 } };
    for (unsigned i = 0; i < sizeof setenv / 2; i++) {
        I(A_LDR(1, 13, setenv[i][0]));
        I(A_MOV_IMM(0, setenv[i][1]));
        I(A_MOV_IMM(2, 0));
        I(A_MOV_IMM(3, 0));
        I(A_SWI(OS_ChangeEnvironment | OS_X));
        I(COND_VC(A_STR(1, 13, setenv[i][0])));
    }
    CALL("md_limit");
    I(A_STR(2, 13, F_R2));
    I(A_MOV_IMM(0, 0));
    I(A_STR(0, 13, F_R3));
    B("oc_ret");
    /* OS_DelinkApplication: a program's vectors go when it ends, so the list
     * is empty. */
    L("cs_delink");
    I(A_SUBS_IMM(1, 1, 4));
    I(COND_CS(A_MOV_IMM(2, 0)));
    I(COND_CS(A_SUB_IMM(2, 2, 1)));
    I(COND_CS(A_STR(2, 0, 0)));
    I(COND_CS(A_STR(1, 13, F_R1)));
    B("oc_ret");
    /* OS_WriteEnv: r0 = command line, r1 = time, for OS_GetEnv */
    L("cs_writeenv");
    I(A_MOV_REG(4, 0));
    I(A_MOV_REG(5, 1));
    I(A_SWI(OS_GetEnv | OS_X));                 /* -> r0, r2 */
    I(A_MOV_IMM(6, 255));
    L("cs_writeenv_char");
    I(A_LDRB_POST(3, 4, 1));
    I(A_CMP_IMM(3, ' '));
    I(COND_LO(A_MOV_IMM(3, 0)));
    I(A_STRB_POST(3, 0, 1));
    BLO("cs_writeenv_time");
    I(A_SUBS_IMM(6, 6, 1));
    BNE("cs_writeenv_char");
    I(A_STRB(6, 0, 0));
    L("cs_writeenv_time");
    for (unsigned i = 0; i < 5; i++) {
        I(A_LDRB(3, 5, i));
        I(A_STRB(3, 2, i));
    }
    B("oc_ret");
    /* OS_ExitAndDie: OS_Exit after removing module r3 */
    L("cs_die");
    I(A_MOV_REG(1, 3));
    I(A_MOV_IMM(0, 4));
    I(A_SWI(OS_Module | OS_X));
    I(A_ADD_IMM(12, 13, F_R0));
    I(A_LDM_NOWB(12, 0x0007u));
    SWI_(OS_Exit);
    /* OS_ReadMemMapInfo: r0 = size of a page, r1 = how many */
    L("cs_pages");
    I(A_MOV_IMM(0, 0x20));
    I(A_LDR(0, 0, 0));
    I(A_LSR_IMM(0, 0, 7));
    I(A_STR(0, 13, F_R0));
    I(A_MOV_IMM(0, 128));
    I(A_STR(0, 13, F_R1));
    B("oc_ret");
    /* OS_ReadDefaultHandler: r0 = number -> r1-r3 */
    L("cs_handler");
    I(A_MOV_IMM(4, 0));
    I(A_STR(4, 13, F_R2));
    I(A_STR(4, 13, F_R3));
    I(A_CMP_IMM(0, 6));
    I(COND_NE(A_CMP_IMM(0, 9)));
    I(COND_NE(A_CMP_IMM(0, 10)));
    I(COND_NE(A_CMP_IMM(0, 11)));
    BNE("cs_handler_set");
    I(A_MOV_IMM(4, ROM_BASE_ADDR));
    I(A_ADD_IMM(4, 4, OC_DEFAULT & 0xFF000u));
    I(A_ADD_IMM(4, 4, OC_DEFAULT & 0xFFFu));
    L("cs_handler_set");
    I(A_STR(4, 13, F_R1));
    B("oc_ret");
    /* OS_SerialOp and OS_PrintChar: there is no such device; C set means that
     * a byte was not sent or received. */
    L("cs_serial");
    I(A_CMP_IMM(0, 7));
    FAIL_IF(IF_HS, E_REASON);
    I(A_CMP_IMM(0, 0));
    I(A_MOV_IMM(4, 0));
    I(COND_EQ(A_STR(4, 13, F_R2)));
    I(A_CMP_IMM(0, 3));
    I(COND_NE(A_CMP_IMM(0, 4)));
    I(COND_NE(A_STR(4, 13, F_R1)));
    BNE("oc_ret");
    L("cs_no_printer");
    CARRY_SET();
    B("oc_ret");
    /* OS_ReadSysInfo: 0: r0 = size of the screen memory */
    L("cs_sysinfo");
    I(A_CMP_IMM(0, 0));
    FAIL_IF(IF_NE, E_REASON);
    I(A_MOV_IMM(0, SCREEN_SIZE));
    I(A_STR(0, 13, F_R0));
    B("oc_ret");
    /* OS_Confirm: r0 = a key in lower case; Z: it was Y, C: Escape */
    L("cs_confirm");
    I(A_SWI(OS_ReadC | OS_X));
    BVS("oc_ret");
    I(A_LDR(4, 13, F_LR));
    I(A_BIC_IMM(4, 4, 0x60000000u));
    I(COND_CS(A_ORR_IMM(4, 4, C_FLAG)));
    I(A_CMP_IMM(0, 'A'));
    I(COND_CS(A_CMP_IMM(0, 'Z' + 1)));
    I(COND_LO(A_CMP_IMM(0, 'A')));
    I(COND_CS(A_ORR_IMM(0, 0, 0x20)));
    I(A_CMP_IMM(0, 'y'));
    I(COND_EQ(A_ORR_IMM(4, 4, 0x40000000u)));
    I(A_STR(4, 13, F_LR));
    I(A_STR(0, 13, F_R0));
    B("oc_ret");
    /* OS_CRC: r0 = CRC so far, r1 = start, r2 = end, r3 = step -> r0.
     * CRC-16 with the polynomial &8005, low bits first. */
    L("cs_crc");
    I(A_MOV_IMM(6, 0xA000));
    I(A_ORR_IMM(6, 6, 1));
    I(A_CMP_IMM(3, 0));
    BEQ("cs_crc_end");
    L("cs_crc_byte");
    I(A_SUB_REG(5, 2, 1));
    I(A_CMP_IMM(5, 0));
    BEQ("cs_crc_end");
    I(A_EOR_REG(5, 5, 3));
    I(A_CMP_IMM(5, 0));
    BMI("cs_crc_end");                          /* the step went past r2 */
    I(A_LDRB(4, 1, 0));
    I(A_EOR_REG(0, 0, 4));
    I(A_MOV_IMM(5, 8));
    L("cs_crc_bit");
    I(A_TST_IMM(0, 1));
    I(A_LSR_IMM(0, 0, 1));
    I(COND_NE(A_EOR_REG(0, 0, 6)));
    I(A_SUBS_IMM(5, 5, 1));
    BNE("cs_crc_bit");
    I(A_ADD_REG(1, 1, 3));
    B("cs_crc_byte");
    L("cs_crc_end");
    I(A_STR(0, 13, F_R0));
    B("oc_ret");
    /* OS_ChangedBox: r0 = 0: off, 1: on, 2: nothing has changed, -1: read ->
     * r0 = off or on before, r1 -> {off or on, box in pixels}.  The box is the
     * whole screen. */
    L("cs_changed");
    CS(4, CS_CHANGED);
    I(A_LDR(5, 4, 0));
    I(A_STR(5, 13, F_R0));
    I(A_STR(4, 13, F_R1));
    I(A_CMP_IMM(0, 2));
    I(COND_LO(A_STR(0, 4, 0)));
    I(A_MOV_IMM(5, 0));
    I(A_STR(5, 4, 4));
    I(A_STR(5, 4, 8));
    for (unsigned i = 0; i < 2; i++) {          /* its size - 1 */
        I(A_SUB_IMM(0, 5, 1));                  /* -1: this mode */
        I(A_MOV_IMM(1, 11 + i));
        SWI_(0x35);                              /* OS_ReadModeVariable */
        I(A_STR(2, 4, 12 + 4 * i));
    }
    B("oc_ret");
    /* OS_ReadDynamicArea: r0 = number -> r0, r1 = address, size */
    L("cs_dynamic");
    I(A_CMP_IMM(0, 6));
    FAIL_IF(IF_HS, E_AREA);
    I(A_MOV_IMM(1, 0));
    I(A_CMP_IMM(0, 1));
    BEQ("cs_dynamic_rma");
    I(A_CMP_IMM(0, 2));
    BEQ("cs_dynamic_screen");
    I(COND_LO(A_MOV_IMM(4, 0x1C00000)));        /* 0: system heap */
    I(A_CMP_IMM(0, 4));
    I(COND_LO(A_CMP_IMM(0, 3)));
    I(COND_EQ(A_MOV_IMM(4, 0x1400000)));        /* 3: sprites */
    I(A_CMP_IMM(0, 4));
    I(COND_EQ(A_MOV_IMM(4, 0x1E00000)));        /* fonts */
    I(COND_HI(A_MOV_IMM(4, 0x1000000)));        /* RAM disc */
    B("cs_dynamic_set");
    L("cs_dynamic_rma");
    MEMORY_LIMIT(4, 1);
    I(A_MOV_IMM(4, HEAP_BASE));
    B("cs_dynamic_set");
    L("cs_dynamic_screen");
    I(A_MOV_IMM(4, 0x2000000));
    I(A_ADD_IMM(4, 4, R2_SCREEN_OFF));
    I(A_MOV_IMM(1, SCREEN_SIZE));
    L("cs_dynamic_set");
    I(A_STR(4, 13, F_R0));
    I(A_STR(1, 13, F_R1));
    B("oc_ret");
    /* OS_InstallKeyHandler: remembered, not used. */
    L("cs_keys");
    CS(4, CS_KEYS);
    I(A_LDR(5, 4, 0));
    I(A_CMP_IMM(0, 1));
    I(COND_HI(A_STR(0, 4, 0)));
    I(A_MOV_REG(0, 5));
    B("cs_ret_r0");
    /* OS_ClaimScreenMemory: there is none to spare. */
    L("cs_screen");
    I(A_CMP_IMM(0, 0));
    BEQ("cs_carry_clear");
    CARRY_SET();
    I(A_MOV_IMM(0, 0));
    I(A_STR(0, 13, F_R1));
    B("oc_ret");
    /* OS_ReadRAMFsLimits: no RAM disc. */
    L("cs_ramfs");
    I(A_MOV_IMM(0, RMA_BASE));
    I(A_STR(0, 13, F_R1));
    B("cs_ret_r0");

    /* ---- screen modes ---- */

    /* r0 = mode or -1 -> r4 = its entry in the table, r0 = mode; C set if
     * there is no such mode. */
    L("cs_mode_entry");
    I(A_CMN_IMM(0, 1));
    I(COND_EQ(A_MOV_IMM(4, 0x780)));
    I(COND_EQ(A_LDR(0, 4, 36)));
    I(A_BIC_IMM(0, 0, 0x80));                   /* shadow modes */
    B("vd_mode_entry");
    /* OS_CheckModeValid: C set and r0 = -1 if it is not. */
    L("cs_mode");
    CALL("cs_mode_entry");
    BLO("cs_carry_clear");
    CARRY_SET();
    I(A_MOV_IMM(0, 0));
    I(A_STR(0, 13, F_R1));
    I(A_SUB_IMM(0, 0, 1));
    B("cs_ret_r0");
    /* OS_ReadModeVariable: r0 = mode, r1 = variable -> r2; C set if it is not
     * known. */
    L("cs_modevar");
    CALL("cs_mode_entry");
    I(COND_LO(A_CMP_IMM(1, 13)));
    BHS("cs_modevar_none");
    static const uint8_t field[13] = { 0, 0, 4, 0, 32, 36, 16, 28, 0, 20, 24, 8, 12 };
    I(A_ADD_REG_LSL(15, 15, 1, 3));             /* two words for each */
    I(A_MOV_REG(0, 0));
    for (unsigned i = 0; i < 13; i++) {
        I(A_LDR(2, 4, field[i]));
        B(i == 0 ? "cs_mv_flags" : i == 3 ? "cs_mv_colours" : i == 8 ? "cs_mv_shift" :
          i == 1 || i == 2 || i >= 11 ? "cs_mv_less" : "cs_mv_ret");
    }
    L("cs_mv_flags");                           /* no graphics, teletext, gaps */
    I(A_MOV_IMM(2, 0));
    I(A_CMP_IMM(0, 3));
    I(COND_NE(A_CMP_IMM(0, 6)));
    I(COND_EQ(A_MOV_IMM(2, 5)));
    I(A_CMP_IMM(0, 7));
    I(COND_EQ(A_MOV_IMM(2, 7)));
    B("cs_mv_ret");
    L("cs_mv_colours");
    I(A_LDR(1, 4, 20));
    I(A_CMP_IMM(1, 1));
    I(COND_LO(A_MOV_IMM(2, 1)));
    I(COND_EQ(A_MOV_IMM(2, 3)));
    I(COND_HI(A_MOV_IMM(2, 15)));
    I(A_CMP_IMM(1, 3));
    I(COND_EQ(A_MOV_IMM(2, 63)));
    B("cs_mv_ret");
    L("cs_mv_shift");                           /* 5 << r2 = bytes in a row */
    I(A_LDR(1, 4, 16));
    I(A_MOV_IMM(2, 0));
    L("cs_mv_shift_next");
    I(A_LSR_IMM(1, 1, 1));
    I(A_CMP_IMM(1, 5));
    I(A_ADD_IMM(2, 2, 1));
    BHI("cs_mv_shift_next");
    B("cs_mv_ret");
    L("cs_mv_less");
    I(A_SUB_IMM(2, 2, 1));
    L("cs_mv_ret");
    I(A_STR(2, 13, F_R2));
    B("cs_carry_clear");
    L("cs_modevar_none");
    CARRY_SET();
    B("oc_ret");

    /* ---- numbers to text ---- */

    /* OS_ConvertHex1 to OS_ConvertSpacedInteger4: r0 = number, r1 = buffer, r2
     * = its size -> r0 = the buffer, r1 = the 0 at the end, r2 = room left.
     * OS_BinaryToDecimal: like OS_ConvertInteger4, no 0, r2 = length.  The
     * text is made backwards, down from r4. */
    L("cs_convert");
    CS(4, CS_TEXT + 0x40);
    I(A_MOV_IMM(6, 0));                         /* sign */
    I(A_MOV_REG(11, 12));
    I(A_CMP_IMM(12, 0x28));
    I(COND_EQ(A_MOV_IMM(12, 0xDC)));
    I(A_SUB_IMM(5, 12, 0xD0));
    I(A_CMP_IMM(5, 5));
    BLO("cs_hex");
    I(A_SUB_IMM(5, 5, 5));
    I(A_AND_IMM(7, 5, 3));
    I(A_RSB_IMM(7, 7, 3));
    I(A_MOV_LSL(7, 7, 3));                      /* bits not used */
    I(A_LSR_IMM(5, 5, 2));                      /* group */
    I(A_MOV_LSL_REG(0, 0, 7));
    I(A_CMP_IMM(5, 1));
    I(COND_NE(A_CMP_IMM(5, 4)));
    I(COND_NE(A_LSR_REG(0, 0, 7)));
    BNE("cs_unsigned");
    I(A_ASR_REG(0, 0, 7));
    I(A_CMP_IMM(0, 0));
    I(COND_LT(A_RSB_IMM(0, 0, 0)));
    I(COND_LT(A_MOV_IMM(6, '-')));
    L("cs_unsigned");
    I(A_CMP_IMM(5, 2));
    BEQ("cs_binary");
    CALL("cs_decimal");
    B("cs_converted");
    /* r0 -> decimal, with spaces if r5 is 3 or more.  Uses r0-r3, r7, r12. */
    L("cs_decimal");
    PUSH(0x4000u);
    I(A_MOV_IMM(7, 3));
    L("cs_decimal_digit");
    I(A_MOV_IMM(1, 10));
    CALL("cm_div");
    I(A_ADD_IMM(1, 1, '0'));
    I(A_STRB_DOWN(1, 4));
    I(A_CMP_IMM(0, 0));
    I(COND_EQ(A_LDMIA(13, 0x8000u)));
    I(A_SUBS_IMM(7, 7, 1));
    BNE("cs_decimal_digit");
    I(A_MOV_IMM(7, 3));
    I(A_MOV_IMM(1, ' '));
    I(A_CMP_IMM(5, 3));
    I(COND_CS(A_STRB_DOWN(1, 4)));
    B("cs_decimal_digit");
    L("cs_binary");
    I(A_RSB_IMM(7, 7, 32));
    L("cs_binary_digit");
    I(A_AND_IMM(1, 0, 1));
    I(A_ADD_IMM(1, 1, '0'));
    I(A_STRB_DOWN(1, 4));
    I(A_LSR_IMM(0, 0, 1));
    I(A_SUBS_IMM(7, 7, 1));
    BNE("cs_binary_digit");
    B("cs_converted");
    L("cs_hex");
    I(A_MOV_LSL(7, 5, 1));                      /* 1, 2, 4, 6 or 8 digits */
    I(A_CMP_IMM(7, 0));
    I(COND_EQ(A_MOV_IMM(7, 1)));
    L("cs_hex_digit");
    I(A_AND_IMM(1, 0, 15));
    I(A_CMP_IMM(1, 10));
    I(COND_CS(A_ADD_IMM(1, 1, 7)));
    I(A_ADD_IMM(1, 1, '0'));
    I(A_STRB_DOWN(1, 4));
    I(A_LSR_IMM(0, 0, 4));
    I(A_SUBS_IMM(7, 7, 1));
    BNE("cs_hex_digit");
    L("cs_converted");
    I(A_CMP_IMM(6, 0));
    I(COND_NE(A_STRB_DOWN(6, 4)));
    /* Text from r4 to the end of CS_TEXT -> the caller's buffer. */
    L("cs_give");
    CS(5, CS_TEXT + 0x40);
    I(A_LDR(1, 13, F_R1));
    I(A_LDR(2, 13, F_R2));
    I(A_SUB_REG(6, 5, 4));
    I(A_CMP_IMM(11, 0x28));
    BEQ("cs_give_bare");
    I(A_CMP_R(6, 2));
    FAIL_ON(IF_HS, E_OVERFLOW);
    I(A_STR(1, 13, F_R0));
    CALL("cs_give_copy");
    I(A_MOV_IMM(0, 0));
    I(A_STRB(0, 1, 0));
    I(A_STR(1, 13, F_R1));
    I(A_SUB_REG(2, 2, 6));
    I(A_STR(2, 13, F_R2));
    B("oc_ret");
    L("cs_give_bare");
    I(A_CMP_R(6, 2));
    FAIL_ON(IF_HI, E_OVERFLOW);
    I(A_STR(6, 13, F_R2));
    CALL("cs_give_copy");
    B("oc_ret");
    L("cs_give_copy");
    I(A_LDRB_POST(0, 4, 1));
    I(A_STRB_POST(0, 1, 1));
    I(A_CMP_R(4, 5));
    BNE("cs_give_copy");
    RET();
    /* OS_ConvertFixedFileSize (4 places) and OS_ConvertFileSize. */
    L("cs_filesize");
    CS(4, CS_TEXT + 0x40);
    I(A_MOV_REG(11, 12));
    ROMADDR(8, CS_UNITS);
    L("cs_filesize_unit");
    I(A_CMP_IMM(0, 0x1000));
    BLO("cs_filesize_text");
    I(A_LSR_IMM(1, 0, 9));                      /* round */
    I(A_AND_IMM(1, 1, 1));
    I(A_LSR_IMM(0, 0, 10));
    I(A_ADD_REG(0, 0, 1));
    I(A_ADD_IMM(8, 8, 8));
    B("cs_filesize_unit");
    L("cs_filesize_text");
    I(A_MOV_IMM(5, 6));
    L("cs_filesize_byte");
    I(A_SUBS_IMM(5, 5, 1));
    I(A_LDRB_REG(1, 8, 5));
    I(A_CMP_IMM(1, ' '));                       /* one is enough, unless in */
    I(COND_EQ(A_CMP_IMM(11, 0xEC)));            /* columns */
    I(COND_NE(A_STRB_DOWN(1, 4)));
    I(A_CMP_IMM(5, 0));
    BNE("cs_filesize_byte");
    I(A_MOV_IMM(1, ' '));
    I(A_STRB_DOWN(1, 4));
    CS(6, CS_TEXT + 0x40);
    I(A_SUB_IMM(6, 6, 11));
    CALL("cs_decimal");
    I(A_CMP_IMM(11, 0xEB));
    BNE("cs_give");
    I(A_MOV_IMM(1, ' '));
    L("cs_filesize_fill");
    I(A_CMP_R(4, 6));
    I(COND_HI(A_STRB_DOWN(1, 4)));
    BHI("cs_filesize_fill");
    B("cs_give");

    /* ---- dates ---- */

    /* OS_ConvertStandardDateAndTime: the format is Sys$DateFormat. */
    L("cs_standard");
    PUSH(0x4007u);
    ROMADDR(0, CS_FORMATNAME);
    CS(1, CS_FORMAT);
    I(A_MOV_IMM(2, 0xFF));
    I(A_MOV_IMM(3, 0));
    I(A_MOV_IMM(4, 3));                         /* as text */
    SWI_(OS_ReadVarVal);
    CS(3, CS_FORMAT);
    I(COND_VC(A_MOV_IMM(0, 0)));
    I(COND_VC(A_STRB_REG(0, 3, 2)));
    BVS("cs_standard_default");
    B("cs_standard_made");
    L("cs_standard_default");
    ROMADDR(3, CS_DEFAULT);
    L("cs_standard_made");
    POP(0x4007u);
    I(A_LDR(4, 13, F_NUM - 4));                 /* not an error of this call */
    I(A_MOV_IMM(5, 0x1A00));
    I(A_STR(4, 5, 8));
    /* OS_ConvertDateAndTime: r0 -> time in 5 bytes, r1 = buffer, r2 = size, r3
     * -> format -> r0 = buffer, r1 = the 0 at the end, r2 = room left. */
    L("cs_date");
    PUSH(0x400Eu);
    CS(9, CS_STAMP);
    I(A_MOV_IMM(1, 0));
    for (unsigned i = 4; i--; ) {
        I(A_LDRB(2, 0, i));
        I(A_ORR_REG_LSL(1, 2, 1, 8));
    }
    I(A_LDRB(2, 0, 4));
    I(A_STRB(2, 9, N_LOAD));
    I(A_STR(1, 9, N_EXEC));
    CALL("cm_split");
    CS(11, CS_PARTS);
    I(A_ADD_IMM(0, 7, 1));                      /* 1 January 1900: Monday */
    I(A_MOV_IMM(1, 7));
    CALL("cm_div");
    I(A_ADD_IMM(1, 1, 1));
    I(A_STR(1, 11, 4 * P_WEEKDAY));             /* Sunday = 1 */
    I(A_MOV_REG(0, 6));
    static const uint8_t part[] = { 100, 60, 60 };
    for (unsigned i = 0; i < 3; i++) {
        I(A_MOV_IMM(1, part[i]));
        CALL("cm_div");
        I(A_STR(1, 11, 4 * i));
    }
    I(A_STR(0, 11, 4 * P_24));
    I(A_CMP_IMM(0, 12));
    I(COND_HI(A_SUB_IMM(0, 0, 12)));
    I(A_CMP_IMM(0, 0));
    I(COND_EQ(A_MOV_IMM(0, 12)));
    I(A_STR(0, 11, 4 * P_12));
    PUSH(0x0080u);
    CALL("cm_ymd");
    I(A_ADD_IMM(7, 7, 1));
    I(A_STR(7, 11, 4 * P_DAY));
    I(A_ADD_IMM(3, 3, 1));
    I(A_STR(3, 11, 4 * P_MONTH));
    I(A_MOV_REG(0, 4));
    I(A_MOV_IMM(1, 100));
    CALL("cm_div");
    I(A_STR(0, 11, 4 * P_CENTURY));
    I(A_STR(1, 11, 4 * P_YEAR));
    /* Day of the year: days since 1900, less those of the years before. */
    I(A_SUB_IMM(4, 4, 0x760));
    I(A_SUB_IMM(4, 4, 12));
    I(A_MOV_IMM(0, 0x16C));
    I(A_ADD_IMM(0, 0, 1));
    I(A_MUL(1, 4, 0));
    I(A_CMP_IMM(4, 0));
    I(COND_NE(A_SUB_IMM(4, 4, 1)));
    I(A_LSR_IMM(4, 4, 2));
    I(A_ADD_REG(1, 1, 4));
    POP(0x0080u);
    I(A_SUB_REG(7, 7, 1));
    I(A_ADD_IMM(7, 7, 1));
    I(A_STR(7, 11, 4 * P_YEARDAY));
    /* Week 1 has the first Thursday; the days before it are in week 52. */
    I(A_LDR(1, 11, 4 * P_WEEKDAY));
    I(A_SUBS_IMM(1, 1, 1));
    I(COND_EQ(A_MOV_IMM(1, 7)));                /* Monday = 1 */
    I(A_SUB_REG(0, 7, 1));
    I(A_ADD_IMM(0, 0, 10));
    I(A_MOV_IMM(1, 7));
    CALL("cm_div");
    I(A_CMP_IMM(0, 0));
    I(COND_EQ(A_MOV_IMM(0, 52)));
    I(A_STR(0, 11, 4 * P_WEEK));
    POP(0x400Eu);
    /* r8 = format, r9 = buffer, r10 = its end, r11 = the parts */
    I(A_MOV_REG(8, 3));
    I(A_MOV_REG(9, 1));
    I(A_ADD_REG(10, 1, 2));
    I(A_STR(1, 13, F_R0));
    L("cs_date_next");
    I(A_LDRB_POST(0, 8, 1));
    I(A_CMP_IMM(0, ' '));
    BLO("cs_date_end");
    I(A_CMP_IMM(0, '%'));
    BNE("cs_date_char");
    I(A_LDRB_POST(0, 8, 1));
    I(A_CMP_IMM(0, '%'));
    BEQ("cs_date_char");
    I(A_CMP_IMM(0, '0'));
    I(COND_EQ(A_MOV_IMM(0, 0)));
    BEQ("cs_date_char");
    I(A_CMP_IMM(0, ' '));
    BLO("cs_date_end");
    UPPER(0);
    I(A_MOV_IMM(6, 0));                         /* 1: no leading zeros */
    I(A_CMP_IMM(0, 'Z'));
    BNE("cs_date_code");
    I(A_MOV_IMM(6, 1));
    I(A_LDRB_POST(0, 8, 1));
    UPPER(0);
    L("cs_date_code");
    I(A_LDRB_POST(1, 8, 1));
    I(A_CMP_IMM(1, ' '));
    BLO("cs_date_end");
    UPPER(1);
    ROMADDR(2, CS_CODES);
    I(A_MOV_IMM(3, sizeof date_codes / sizeof date_codes[0]));
    L("cs_date_find");
    I(A_LDRB(4, 2, 0));
    I(A_LDRB(5, 2, 1));
    I(A_CMP_R(4, 0));
    I(COND_EQ(A_CMP_R(5, 1)));
    BEQ("cs_date_found");
    I(A_ADD_IMM(2, 2, 4));
    I(A_SUBS_IMM(3, 3, 1));
    BNE("cs_date_find");
    B("cs_date_next");
    L("cs_date_found");
    I(A_LDRB(4, 2, 2));
    I(A_LDRB(5, 2, 3));
    I(A_LDR_INDEX(0, 11, 5));
    I(A_ADD_REG_LSL(15, 15, 4, 2));
    I(A_MOV_REG(0, 0));
    B("cs_date_one"); B("cs_date_two"); B("cs_date_three"); B("cs_date_ampm");
    B("cs_date_dayname"); B("cs_date_day3"); B("cs_date_monthname"); B("cs_date_month3");
    B("cs_date_th");
    L("cs_date_three");
    I(A_MOV_IMM(1, 100));
    CALL("cm_div");
    CALL("cs_date_digit");
    L("cs_date_two");
    I(A_MOV_IMM(1, 10));
    CALL("cm_div");
    CALL("cs_date_digit");
    L("cs_date_one");
    I(A_MOV_IMM(6, 0));
    I(A_MOV_IMM(1, 0));
    CALL("cs_date_digit");
    B("cs_date_next");
    /* Digit r0, r0 = r1; a leading 0 is left out if r6 is 1. */
    L("cs_date_digit");
    I(A_MOV_REG(2, 0));
    I(A_MOV_REG(0, 1));
    I(A_CMP_IMM(2, 0));
    I(COND_EQ(A_CMP_IMM(6, 1)));
    I(COND_NE(A_ADD_IMM(2, 2, '0')));
    I(COND_EQ(A_MOV_REG(15, 14)));
    I(A_MOV_IMM(6, 0));
    L("cs_date_put");                           /* character r2 */
    I(A_CMP_R(9, 10));
    FAIL_ON(IF_HS, E_OVERFLOW);
    I(A_STRB_POST(2, 9, 1));
    RET();
    L("cs_date_char");
    I(A_MOV_REG(2, 0));
    CALL("cs_date_put");
    B("cs_date_next");
    L("cs_date_ampm");
    I(A_CMP_IMM(0, 12));
    I(A_MOV_IMM(2, 'a'));
    I(COND_CS(A_MOV_IMM(2, 'p')));
    CALL("cs_date_put");
    I(A_MOV_IMM(2, 'm'));
    CALL("cs_date_put");
    B("cs_date_next");
    L("cs_date_month3");
    I(A_MOV_IMM(5, 3));
    I(A_ADD_IMM(0, 0, 7));
    B("cs_date_name");
    L("cs_date_day3");
    I(A_MOV_IMM(5, 3));
    B("cs_date_name");
    L("cs_date_monthname");
    I(A_ADD_IMM(0, 0, 7));
    L("cs_date_dayname");
    I(A_MOV_IMM(5, 10));
    L("cs_date_name");
    I(A_SUB_IMM(0, 0, 1));
    ROMADDR(4, CS_NAMES);
    I(A_ADD_REG_LSL(0, 0, 0, 2));
    I(A_ADD_REG_LSL(4, 4, 0, 1));
    L("cs_date_letter");
    I(A_LDRB_POST(2, 4, 1));
    I(A_CMP_IMM(2, 0));
    BEQ("cs_date_next");
    CALL("cs_date_put");
    I(A_SUBS_IMM(5, 5, 1));
    BNE("cs_date_letter");
    B("cs_date_next");
    L("cs_date_th");
    I(A_MOV_IMM(4, 't'));
    I(A_MOV_IMM(5, 'h'));
    static const struct { uint8_t day; char th[2]; } th[] = {
        { 1, "st" }, { 21, "st" }, { 31, "st" }, { 2, "nd" }, { 22, "nd" },
        { 3, "rd" }, { 23, "rd" } };
    for (unsigned i = 0; i < sizeof th / sizeof th[0]; i++) {
        I(A_CMP_IMM(0, th[i].day));
        I(COND_EQ(A_MOV_IMM(4, (uint8_t)th[i].th[0])));
        I(COND_EQ(A_MOV_IMM(5, (uint8_t)th[i].th[1])));
    }
    I(A_MOV_REG(2, 4));
    CALL("cs_date_put");
    I(A_MOV_REG(2, 5));
    CALL("cs_date_put");
    B("cs_date_next");
    L("cs_date_end");
    I(A_MOV_IMM(2, 0));
    CALL("cs_date_put");
    I(A_SUB_REG(2, 10, 9));
    I(A_ADD_IMM(2, 2, 1));
    I(A_SUB_IMM(9, 9, 1));
    I(A_STR(9, 13, F_R1));
    I(A_STR(2, 13, F_R2));
    B("oc_ret");

    /* ---- OS_GSInit and OS_GSRead ---- */

    /* OS_GSInit: r0 = text, r2 = flags -> r0, r2 for OS_GSRead, r1 = the first
     * character.  All of the text is translated here. */
    L("cs_gsinit");
    I(A_MOV_REG(4, 0));
    I(A_AND_IMM(8, 2, 0xE0000000u));
    L("cs_gsinit_space");
    I(A_LDRB_POST(1, 0, 1));
    I(A_CMP_IMM(1, ' '));
    BEQ("cs_gsinit_space");
    I(A_STR(1, 13, F_R1));
    CS(5, CS_GS);
    I(A_ADD_IMM(6, 5, 0x100));
    CALL("gs_trans");
    CALL("cs_gs_back");
    CS(0, CS_GSEND);
    I(A_STR(4, 0, 0));
    I(A_STR(5, 13, F_R2));
    CS(0, CS_GS);
    B("cs_ret_r0");
    /* r4 as gs_trans left it -> at the character that ended the text, or past
     * its last quote.  Uses r0. */
    L("cs_gs_back");
    I(0xE5540001u);                             /* LDRB r0, [r4, #-1] */
    I(A_CMP_IMM(0, '"'));
    I(COND_NE(A_SUB_IMM(4, 4, 1)));
    RET();
    /* OS_GSRead: -> r1 = the next character, or C set and r0 = the end of the
     * original text. */
    L("cs_gsread");
    CS(4, CS_GS);
    I(A_CMP_R(0, 4));
    BLO("cs_gsread_end");
    I(A_CMP_R(0, 2));
    BHS("cs_gsread_last");
    I(A_LDRB_POST(1, 0, 1));
    I(A_STR(1, 13, F_R1));
    I(A_STR(0, 13, F_R0));
    B("cs_carry_clear");
    L("cs_gsread_last");
    CS(4, CS_GSEND);
    I(A_LDR(0, 4, 0));
    I(A_STR(0, 13, F_R0));
    L("cs_gsread_end");
    I(A_LDRB(1, 0, 0));
    I(A_STR(1, 13, F_R1));
    CARRY_SET();
    B("oc_ret");

    /* ---- OS_Heap ----
     * At the start of a heap are "Heap", the offset from here (+4) to the
     * first free block or 0, and the size of the heap twice.  A free block
     * holds the offset to the next one or 0, and its size; a block in use its
     * size, then the memory given out.  Sizes are multiples of 8. */
    L("cs_heap");
    I(A_CMP_IMM(0, 7));
    FAIL_ON(IF_HS, E_HEAPREASON);
    I(A_TST_IMM(1, 3));
    FAIL_ON(IF_NE, E_NOHEAP);
    I(A_MOV_IMM(4, 'p'));                       /* "Heap" */
    static const char magic[] = "aeH";
    for (unsigned i = 0; i < 3; i++) {
        I(A_MOV_LSL(4, 4, 8));
        I(A_ORR_IMM(4, 4, (uint8_t)magic[i]));
    }
    I(A_CMP_IMM(0, 0));
    BEQ("cs_heap_init");
    I(A_LDR(5, 1, 0));
    I(A_CMP_R(4, 5));
    FAIL_ON(IF_NE, E_NOHEAP);
    I(A_LDR(11, 1, 12));
    I(A_ADD_REG(11, 11, 1));                    /* end of the heap */
    I(A_ADD_IMM(12, 1, 4));                     /* start of the free list */
    I(A_ADD_REG_LSL(15, 15, 0, 2));
    I(A_MOV_REG(0, 0));
    B("oc_ret"); B("cs_heap_describe"); B("cs_heap_claim"); B("cs_heap_free");
    B("cs_heap_change"); B("cs_heap_extend"); B("cs_heap_size");
    /* 0: make a heap of r3 bytes */
    L("cs_heap_init");
    I(A_BIC_IMM(3, 3, 7));
    I(A_CMP_IMM(3, 24));
    FAIL_ON(IF_LO, E_HEAPINIT);
    I(A_STR(4, 1, 0));
    I(A_MOV_IMM(5, 12));
    I(A_STR(5, 1, 4));
    I(A_STR(3, 1, 8));
    I(A_STR(3, 1, 12));
    I(A_MOV_IMM(5, 0));
    I(A_STR(5, 1, 16));
    I(A_SUB_IMM(3, 3, 16));
    I(A_STR(3, 1, 20));
    B("oc_ret");
    /* 1: -> r2 = largest block, r3 = all that is free */
    L("cs_heap_describe");
    I(A_MOV_IMM(2, 0));
    I(A_MOV_IMM(3, 0));
    L("cs_heap_describe_next");
    I(A_LDR(5, 12, 0));
    I(A_CMP_IMM(5, 0));
    BEQ("cs_heap_describe_end");
    I(A_ADD_REG(12, 12, 5));
    I(A_LDR(6, 12, 4));
    I(A_ADD_REG(3, 3, 6));
    I(A_CMP_R(6, 2));
    I(COND_HI(A_MOV_REG(2, 6)));
    B("cs_heap_describe_next");
    L("cs_heap_describe_end");
    I(A_CMP_IMM(2, 0));
    I(COND_NE(A_SUB_IMM(2, 2, 4)));
    I(A_STR(2, 13, F_R2));
    I(A_STR(3, 13, F_R3));
    B("oc_ret");
    /* 2: r3 = size -> r2 = block */
    L("cs_heap_claim");
    CALL("cs_heap_take");
    I(A_STR(2, 13, F_R2));
    FAIL_ON(IF_EQ, E_HEAPFULL);
    B("oc_ret");
    /* r3 = bytes -> r2 = block, or Z set and 0.  Uses r4-r9; keeps r12. */
    L("cs_heap_take");
    I(A_MOV_IMM(2, 0));
    I(A_LDR(4, 1, 12));
    I(A_CMP_R(4, 3));
    BHI("cs_heap_take_fits");
    I(A_CMP_IMM(2, 0));
    RET();
    L("cs_heap_take_fits");
    I(A_ADD_IMM(4, 3, 11));
    I(A_BIC_IMM(4, 4, 7));                      /* with its size, rounded */
    I(A_MOV_REG(5, 12));
    L("cs_heap_take_next");
    I(A_LDR(6, 5, 0));
    I(A_CMP_IMM(6, 0));
    I(COND_EQ(A_MOV_REG(15, 14)));
    I(A_ADD_REG(6, 5, 6));
    I(A_LDR(7, 6, 4));
    I(A_CMP_R(7, 4));
    I(COND_LO(A_MOV_REG(5, 6)));
    BLO("cs_heap_take_next");
    I(A_LDR(8, 6, 0));                          /* to the one after it */
    BHI("cs_heap_take_part");
    I(A_CMP_IMM(8, 0));
    I(COND_NE(A_ADD_REG(8, 8, 6)));
    I(COND_NE(A_SUB_REG(8, 8, 5)));
    B("cs_heap_taken");
    L("cs_heap_take_part");
    I(A_ADD_REG(9, 6, 4));
    I(A_SUB_REG(7, 7, 4));
    I(A_STR(7, 9, 4));
    I(A_CMP_IMM(8, 0));
    I(COND_NE(A_SUB_REG(8, 8, 4)));
    I(A_STR(8, 9, 0));
    I(A_SUB_REG(8, 9, 5));
    L("cs_heap_taken");
    I(A_STR(8, 5, 0));
    I(A_STR(4, 6, 0));
    I(A_ADD_IMM(2, 6, 4));
    I(A_CMP_IMM(2, 0));
    RET();
    /* r2 = block -> r10 = its header, r9 = its size.  Uses r4. */
    L("cs_heap_block");
    I(A_SUB_IMM(10, 2, 4));
    I(A_ADD_IMM(4, 1, 16));
    I(A_CMP_R(10, 4));
    FAIL_ON(IF_LO, E_HEAPBLOCK);
    I(A_CMP_R(10, 11));
    FAIL_ON(IF_HS, E_HEAPBLOCK);
    I(A_SUB_REG(4, 10, 4));
    I(A_TST_IMM(4, 7));
    FAIL_ON(IF_NE, E_HEAPBLOCK);
    I(A_LDR(9, 10, 0));
    I(A_TST_IMM(9, 7));
    FAIL_ON(IF_NE, E_HEAPBLOCK);
    I(A_SUB_REG(4, 11, 10));
    I(A_SUBS_IMM(9, 9, 1));                     /* 0 is no size either */
    I(A_CMP_R(9, 4));
    FAIL_ON(IF_HS, E_HEAPBLOCK);
    I(A_ADD_IMM(9, 9, 1));
    RET();
    /* 3: free the block at r2 */
    L("cs_heap_free");
    CALL("cs_heap_block");
    CALL("cs_heap_give");
    B("oc_ret");
    /* Makes the r9 bytes at r10 free.  Uses r4-r8. */
    L("cs_heap_give");
    I(A_MOV_REG(5, 12));                        /* the free block before it */
    L("cs_heap_give_next");
    I(A_LDR(6, 5, 0));
    I(A_CMP_IMM(6, 0));
    BEQ("cs_heap_give_here");
    I(A_ADD_REG(6, 5, 6));
    I(A_CMP_R(6, 10));
    FAIL_ON(IF_EQ, E_HEAPBLOCK);
    I(COND_LO(A_MOV_REG(5, 6)));
    BLO("cs_heap_give_next");
    L("cs_heap_give_here");                     /* r6 = the one after it or 0 */
    I(A_SUB_REG(4, 10, 5));
    I(A_STR(4, 5, 0));
    I(A_STR(9, 10, 4));
    I(A_CMP_IMM(6, 0));
    I(A_SUB_REG(4, 6, 10));
    I(COND_EQ(A_MOV_IMM(4, 0)));
    I(A_STR(4, 10, 0));
    I(A_CMP_R(4, 9));
    BNE("cs_heap_give_apart");
    I(A_LDR(7, 6, 4));                          /* join it to that one */
    I(A_ADD_REG(9, 9, 7));
    I(A_STR(9, 10, 4));
    I(A_LDR(7, 6, 0));
    I(A_CMP_IMM(7, 0));
    I(COND_NE(A_ADD_REG(7, 7, 4)));
    I(A_STR(7, 10, 0));
    L("cs_heap_give_apart");
    I(A_CMP_R(5, 12));
    I(COND_EQ(A_MOV_REG(15, 14)));
    I(A_LDR(7, 5, 4));
    I(A_ADD_REG(8, 5, 7));
    I(A_CMP_R(8, 10));
    I(COND_NE(A_MOV_REG(15, 14)));
    I(A_ADD_REG(4, 7, 9));                      /* and to the one before */
    I(A_STR(4, 5, 4));
    I(A_LDR(4, 10, 0));
    I(A_CMP_IMM(4, 0));
    I(COND_NE(A_ADD_REG(4, 4, 7)));
    I(A_STR(4, 5, 0));
    RET();
    /* 4: change the size of block r2 by r3 -> r2 = where it is now, or 0 */
    L("cs_heap_change");
    CALL("cs_heap_block");
    I(A_SUB_IMM(4, 9, 4));
    I(A_ADDS_REG(3, 3, 4));                     /* bytes wanted */
    BGT("cs_heap_change_some");
    CALL("cs_heap_give");
    I(A_MOV_IMM(2, 0));
    I(A_STR(2, 13, F_R2));
    B("oc_ret");
    L("cs_heap_change_some");
    I(A_LDR(4, 1, 12));
    I(A_CMP_R(3, 4));
    FAIL_ON(IF_HS, E_HEAPFULL);
    I(A_ADD_IMM(4, 3, 11));
    I(A_BIC_IMM(4, 4, 7));
    I(A_CMP_R(4, 9));
    BHI("cs_heap_change_more");
    L("cs_heap_change_cut");                    /* r9 bytes, r4 are enough */
    I(A_STR(4, 10, 0));
    I(A_SUB_REG(9, 9, 4));
    I(A_ADD_REG(10, 10, 4));
    I(A_CMP_IMM(9, 0));
    BEQ("oc_ret");
    CALL("cs_heap_give");
    B("oc_ret");
    L("cs_heap_change_more");                   /* is the block after it free? */
    I(A_ADD_REG(7, 10, 9));
    I(A_MOV_REG(5, 12));
    L("cs_heap_change_next");
    I(A_LDR(6, 5, 0));
    I(A_CMP_IMM(6, 0));
    BEQ("cs_heap_change_move");
    I(A_ADD_REG(6, 5, 6));
    I(A_CMP_R(6, 7));
    I(COND_LO(A_MOV_REG(5, 6)));
    BLO("cs_heap_change_next");
    BNE("cs_heap_change_move");
    I(A_LDR(8, 6, 4));
    I(A_ADD_REG(8, 8, 9));
    I(A_CMP_R(8, 4));
    BLO("cs_heap_change_move");
    I(A_MOV_REG(9, 8));
    I(A_LDR(8, 6, 0));
    I(A_CMP_IMM(8, 0));
    I(COND_NE(A_ADD_REG(8, 8, 6)));
    I(COND_NE(A_SUB_REG(8, 8, 5)));
    I(A_STR(8, 5, 0));
    B("cs_heap_change_cut");
    L("cs_heap_change_move");
    PUSH(0x0600u);
    CALL("cs_heap_take");
    POP(0x0600u);
    FAIL_ON(IF_EQ, E_HEAPFULL);
    I(A_STR(2, 13, F_R2));
    I(A_SUB_IMM(4, 9, 4));
    I(A_ADD_IMM(5, 10, 4));
    L("cs_heap_change_copy");
    I(A_LDR_POST(6, 5, 4));
    I(A_STR_POST(6, 2, 4));
    I(A_SUBS_IMM(4, 4, 4));
    BNE("cs_heap_change_copy");
    CALL("cs_heap_give");
    B("oc_ret");
    /* 5: change the size of the heap by r3 -> r3 = the change */
    L("cs_heap_extend");
    I(A_CMP_IMM(3, 0));
    I(COND_LT(A_RSB_IMM(3, 3, 0)));
    I(A_BIC_IMM(3, 3, 7));
    I(COND_LT(A_RSB_IMM(3, 3, 0)));
    I(A_STR(3, 13, F_R3));
    I(A_CMP_IMM(3, 0));
    BEQ("oc_ret");
    BLT("cs_heap_shrink");
    I(A_MOV_REG(10, 11));
    I(A_MOV_REG(9, 3));
    CALL("cs_heap_grown");
    CALL("cs_heap_give");
    B("oc_ret");
    L("cs_heap_grown");
    I(A_LDR(4, 1, 12));
    I(A_ADD_REG(4, 4, 3));
    I(A_STR(4, 1, 12));
    I(A_STR(4, 1, 8));
    RET();
    L("cs_heap_shrink");                        /* the last block must be free */
    I(A_MOV_REG(5, 12));
    I(A_MOV_REG(6, 12));
    L("cs_heap_shrink_next");
    I(A_LDR(7, 6, 0));
    I(A_CMP_IMM(7, 0));
    I(COND_NE(A_MOV_REG(5, 6)));
    I(COND_NE(A_ADD_REG(6, 6, 7)));
    BNE("cs_heap_shrink_next");
    I(A_CMP_R(6, 12));
    FAIL_ON(IF_EQ, E_HEAPSHRINK);
    I(A_LDR(7, 6, 4));
    I(A_ADD_REG(8, 7, 6));
    I(A_CMP_R(8, 11));
    FAIL_ON(IF_NE, E_HEAPSHRINK);
    I(A_ADDS_REG(7, 7, 3));
    FAIL_ON(0x4A000000u, E_HEAPSHRINK);
    I(A_STR(7, 6, 4));
    I(COND_EQ(A_STR(7, 5, 0)));
    CALL("cs_heap_grown");
    B("oc_ret");
    /* 6: -> r3 = bytes in the block at r2 */
    L("cs_heap_size");
    CALL("cs_heap_block");
    I(A_SUB_IMM(9, 9, 4));
    I(A_STR(9, 13, F_R3));
    B("oc_ret");

    /* ---- OS_HeapSort ----
     * r0 = how many, r1 -> words, r2 = 0 cardinals, 1 integers, 2 and 3
     * pointers to those, 4 pointers to text, any case, 5 case matters, or a
     * routine called with r0, r1 = two of the words and r12 = r3 that returns
     * LT if r0 comes first.  r1 bit 31: fill the words with pointers to the r0
     * elements at r4 of r5 bytes first; bit 30: put the elements in order
     * afterwards, with one element of room at r6 (bit 29) or up to 512 bytes
     * of our own. */
    L("cs_sort");
    CS(6, CS_SORT);
    I(A_STR(2, 6, 0));
    I(A_STR(3, 6, 4));
    I(A_BIC_IMM(4, 1, 0xE0000000u));
    I(A_MOV_REG(5, 0));
    I(A_TST_IMM(1, 0x80000000u));
    BEQ("cs_sort_made");
    I(A_LDR(6, 13, F_R4));
    I(A_LDR(7, 13, F_R5));
    I(A_MOV_IMM(8, 0));
    L("cs_sort_make");
    I(A_CMP_R(8, 5));
    I(COND_LO(A_STR_INDEX(6, 4, 8)));
    I(COND_LO(A_ADD_REG(6, 6, 7)));
    I(COND_LO(A_ADD_IMM(8, 8, 1)));
    BLO("cs_sort_make");
    L("cs_sort_made");
    I(A_CMP_IMM(5, 2));
    BLO("cs_sort_done");
    I(A_LSR_IMM(6, 5, 1));
    L("cs_sort_build");
    I(A_SUBS_IMM(6, 6, 1));
    BMI("cs_sort_built");
    I(A_MOV_REG(8, 6));
    I(A_MOV_REG(9, 5));
    CALL("cs_sift");
    B("cs_sort_build");
    L("cs_sort_built");
    I(A_SUB_IMM(6, 5, 1));
    L("cs_sort_next");
    I(A_LDR(0, 4, 0));
    I(A_LDR_INDEX(1, 4, 6));
    I(A_STR(1, 4, 0));
    I(A_STR_INDEX(0, 4, 6));
    I(A_MOV_IMM(8, 0));
    I(A_MOV_REG(9, 6));
    CALL("cs_sift");
    I(A_SUBS_IMM(6, 6, 1));
    BNE("cs_sort_next");
    L("cs_sort_done");
    I(A_LDR(1, 13, F_R1));
    I(A_TST_IMM(1, 0x40000000u));
    BEQ("oc_ret");
    I(A_CMP_IMM(5, 0));
    BEQ("oc_ret");
    /* Move the elements: r4 = words, r5 = how many, r6 = elements, r7 = size,
     * r8 = room, r9 = index of one, r10 = the place being filled. */
    I(A_LDR(6, 13, F_R4));
    I(A_LDR(7, 13, F_R5));
    CS(8, CS_GS);
    I(A_TST_IMM(1, 0x20000000u));
    I(COND_NE(A_LDR(8, 13, F_R6)));
    BNE("cs_sort_room");
    I(A_CMP_IMM(7, 0x200));
    FAIL_ON(IF_HI, E_OVERFLOW);
    L("cs_sort_room");
    I(A_MOV_IMM(9, 0));
    L("cs_sort_element");
    I(A_MUL(11, 9, 7));
    I(A_ADD_REG(11, 11, 6));                    /* where it is */
    I(A_LDR_INDEX(0, 4, 9));
    I(A_CMP_R(0, 11));
    BEQ("cs_sort_element_done");
    I(A_MOV_REG(0, 8));
    I(A_MOV_REG(1, 11));
    CALL("cs_sort_copy");
    I(A_MOV_REG(10, 9));
    L("cs_sort_cycle");
    I(A_LDR_INDEX(1, 4, 10));
    I(A_MUL(0, 10, 7));
    I(A_ADD_REG(0, 0, 6));
    I(A_STR_INDEX(0, 4, 10));
    I(A_CMP_R(1, 11));
    I(COND_EQ(A_MOV_REG(1, 8)));
    PUSH(0x0002u);
    CALL("cs_sort_copy");
    POP(0x0001u);
    I(A_CMP_R(0, 8));
    BEQ("cs_sort_element_done");
    I(A_SUB_REG(0, 0, 6));
    I(A_MOV_REG(1, 7));
    CALL("cm_div");
    I(A_MOV_REG(10, 0));
    B("cs_sort_cycle");
    L("cs_sort_element_done");
    I(A_ADD_IMM(9, 9, 1));
    I(A_CMP_R(9, 5));
    BLO("cs_sort_element");
    B("oc_ret");
    L("cs_sort_copy");                          /* r7 bytes from r1 to r0 */
    I(A_MOV_REG(2, 7));
    L("cs_sort_copy_byte");
    I(A_LDRB_POST(3, 1, 1));
    I(A_STRB_POST(3, 0, 1));
    I(A_SUBS_IMM(2, 2, 1));
    BNE("cs_sort_copy_byte");
    RET();
    /* Moves word r8 down to its place in the r9 words at r4.  Uses r0-r3,
     * r8, r10-r12. */
    L("cs_sift");
    PUSH(0x4000u);
    I(A_LDR_INDEX(10, 4, 8));
    L("cs_sift_next");
    I(A_MOV_LSL(11, 8, 1));
    I(A_ADD_IMM(11, 11, 1));
    I(A_CMP_R(11, 9));
    BHS("cs_sift_end");
    I(A_ADD_IMM(1, 11, 1));
    I(A_CMP_R(1, 9));
    BHS("cs_sift_child");
    I(A_LDR_INDEX(0, 4, 11));
    I(A_LDR_INDEX(1, 4, 1));
    CALL("cs_compare");
    I(COND_LT(A_ADD_IMM(11, 11, 1)));
    L("cs_sift_child");
    I(A_MOV_REG(0, 10));
    I(A_LDR_INDEX(1, 4, 11));
    CALL("cs_compare");
    BGE("cs_sift_end");
    I(A_LDR_INDEX(1, 4, 11));
    I(A_STR_INDEX(1, 4, 8));
    I(A_MOV_REG(8, 11));
    B("cs_sift_next");
    L("cs_sift_end");
    I(A_STR_INDEX(10, 4, 8));
    POP(0x8000u);
    /* Words r0 and r1 -> LT or GE.  Uses r0-r3, r12. */
    L("cs_compare");
    CS(12, CS_SORT);
    I(A_LDR(2, 12, 0));
    I(A_CMP_IMM(2, 6));
    BLO("cs_compare_kind");
    PUSH(0x4FF0u);
    I(A_LDR(12, 12, 4));
    I(A_MOV_REG(14, 15));
    I(A_MOV_REG(15, 2));
    I(COND_LT(A_MOV_IMM(0, 0)));
    I(COND_GE(A_MOV_IMM(0, 1)));
    POP(0x4FF0u);
    I(A_CMP_IMM(0, 1));
    RET();
    L("cs_compare_kind");
    I(A_CMP_IMM(2, 4));
    BHS("cs_compare_text");
    I(A_CMP_IMM(2, 2));
    I(COND_CS(A_LDR(0, 0, 0)));
    I(COND_CS(A_LDR(1, 1, 0)));
    I(A_TST_IMM(2, 1));
    I(COND_EQ(A_EOR_IMM(0, 0, 0x80000000u)));
    I(COND_EQ(A_EOR_IMM(1, 1, 0x80000000u)));
    I(A_CMP_R(0, 1));
    RET();
    L("cs_compare_text");
    PUSH(0x4000u);
    L("cs_compare_char");
    I(A_LDRB_POST(3, 0, 1));
    I(A_LDRB_POST(12, 1, 1));
    I(A_CMP_IMM(2, 5));
    BEQ("cs_compare_case");
    I(A_CMP_IMM(3, 'z' + 1));
    BHS("cs_compare_upper");
    UPPER(3);
    L("cs_compare_upper");
    I(A_CMP_IMM(12, 'z' + 1));
    BHS("cs_compare_case");
    UPPER(12);
    L("cs_compare_case");
    I(A_CMP_IMM(3, ' '));
    I(COND_LO(A_MOV_IMM(3, 0)));
    I(A_CMP_IMM(12, ' '));
    I(COND_LO(A_MOV_IMM(12, 0)));
    I(A_CMP_R(3, 12));
    BNE("cs_compare_end");
    I(A_CMP_IMM(3, 0));
    BNE("cs_compare_char");
    L("cs_compare_end");
    POP(0x8000u);

    /* ---- OS_ReadArgs ----
     * r0 -> keywords "name=other/flags,...", r1 -> text, r2 = buffer, r3 =
     * its size -> r3 = room left.  The buffer gets a word for each keyword: 0,
     * or the address of its value.  Flags: A must be there, K only with its
     * name, S no value, E a number (0, then 4 bytes), G OS_GSTrans (2 bytes of
     * length first).
     * r5 = text, r6 = words, r7 = room, r8 = its end, r9 = index, r10 = flags,
     * r11 = keyword. */
#define FA 1
#define FK 2
#define FS_ 4
#define FE 8
#define FG 16
    L("cs_args");
    CALL("oc_frame");
    I(A_MOV_REG(5, 1));
    I(A_MOV_REG(6, 2));
    I(A_MOV_REG(7, 2));
    I(A_ADD_REG(8, 2, 3));
    I(A_MOV_REG(11, 0));
    I(A_MOV_IMM(4, 0));
    L("cs_args_clear");
    I(A_ADD_IMM(1, 7, 4));
    I(A_CMP_R(1, 8));
    ABORT_IF(IF_HI, E_OVERFLOW);
    I(A_STR_POST(4, 7, 4));
    CALL("cs_args_flags");
    BEQ("cs_args_clear");
    L("cs_args_next");
    I(A_LDRB_POST(0, 5, 1));
    I(A_CMP_IMM(0, ' '));
    BEQ("cs_args_next");
    BLO("cs_args_end");
    I(A_CMP_IMM(0, '-'));
    BNE("cs_args_place");
    /* A name; or its first letter alone. */
    for (unsigned pass = 0; pass < 2; pass++) {
        static const char *const nexts[] = { "cs_args_name", "cs_args_letter" };
        static const char *const skips[] = { "cs_args_not_name", "cs_args_not_letter" };
        const char *next = nexts[pass], *skip = skips[pass];
        I(A_LDR(11, 13, F_R0));
        I(A_MOV_IMM(9, 0));
        L(next);
        if (pass == 0) {
            CALL("cs_args_match");
        } else {
            I(A_LDRB(0, 5, 1));
            I(A_CMP_IMM(0, '!'));
            BHS(skip);
            I(A_LDRB(0, 5, 0));
            UPPER(0);
            I(A_LDRB(2, 11, 0));
            UPPER(2);
            I(A_ADD_IMM(1, 5, 1));
            I(A_CMP_R(0, 2));
        }
        BEQ("cs_args_named");
        L(skip);
        CALL("cs_args_flags");
        I(A_ADD_IMM(9, 9, 1));
        BEQ(next);
    }
    /* A value without a name: the first keyword without one. */
    L("cs_args_place");
    I(A_SUB_IMM(5, 5, 1));
    I(A_LDR(11, 13, F_R0));
    I(A_MOV_IMM(9, 0));
    L("cs_args_place_next");
    CALL("cs_args_flags");
    I(A_LDR_INDEX(1, 6, 9));
    I(COND_NE(A_ORR_IMM(1, 1, 0x80000000u)));   /* the last one */
    I(A_TST_IMM(10, FK | FS_));
    BNE("cs_args_place_not");
    I(A_BIC_IMM(2, 1, 0x80000000u));
    I(A_CMP_IMM(2, 0));
    BEQ("cs_args_value");
    L("cs_args_place_not");
    I(A_ADD_IMM(9, 9, 1));
    I(A_CMP_IMM(1, 0));
    BGE("cs_args_place_next");
    ABORT(E_PARAMETERS);
    L("cs_args_named");
    I(A_LDR_INDEX(0, 6, 9));
    I(A_CMP_IMM(0, 0));
    ABORT_IF(IF_NE, E_PARAMETERS);
    I(A_MOV_REG(5, 1));
    CALL("cs_args_flags");
    I(A_TST_IMM(10, FS_));
    I(COND_NE(A_STR_INDEX(6, 6, 9)));
    BNE("cs_args_next");
    L("cs_args_space");
    I(A_LDRB_POST(0, 5, 1));
    I(A_CMP_IMM(0, ' '));
    BEQ("cs_args_space");
    ABORT_IF(IF_LO, E_PARAMETERS);
    I(A_SUB_IMM(5, 5, 1));
    L("cs_args_value");
    I(A_STR_INDEX(7, 6, 9));
    I(A_TST_IMM(10, FG));
    BNE("cs_args_gs");
    I(A_MOV_REG(1, 7));
    I(A_MOV_REG(3, 8));
    I(A_TST_IMM(10, FE));
    BNE("cs_args_number");
    CALL("cs_args_copy");
    I(A_MOV_REG(7, 1));
    B("cs_args_next");
    L("cs_args_number");
    CS(1, CS_FORMAT);
    I(A_ADD_IMM(3, 1, 0xFF));
    CALL("cs_args_copy");
    I(A_ADD_IMM(0, 7, 5));
    I(A_CMP_R(0, 8));
    ABORT_IF(IF_HI, E_OVERFLOW);
    CS(0, CS_FORMAT);
    I(A_MOV_REG(1, 0));
    I(A_MOV_IMM(2, 0xFF));
    SWI_(OS_EvaluateExpression);
    BVS("cs_args_failed");
    STATE(0);
    I(A_STR(13, 0, 0));                         /* oc_frame, for this call */
    I(A_CMP_IMM(1, 0));
    ABORT_IF(IF_NE, E_PARAMETERS);
    I(A_STRB_POST(1, 7, 1));
    for (unsigned i = 0; i < 4; i++) {
        I(A_STRB_POST(2, 7, 1));
        I(A_LSR_IMM(2, 2, 8));
    }
    B("cs_args_next");
    L("cs_args_failed");
    CALL("md_raise");
    B("oc_ret");
    L("cs_args_gs");
    PUSH(0x07C0u);
    I(A_MOV_REG(4, 5));
    I(A_ADD_IMM(5, 7, 2));
    I(A_MOV_REG(6, 8));
    I(A_CMP_R(5, 6));
    ABORT_IF(IF_HI, E_OVERFLOW);
    I(A_MOV_IMM(8, GS_SPACE));
    CALL("gs_trans");
    I(A_CMP_IMM(9, 0));
    POP(0x07C0u);
    ABORT_IF(IF_NE, E_OVERFLOW);
    I(A_SUB_REG(0, 5, 7));
    I(A_SUB_IMM(0, 0, 2));
    I(A_STRB(0, 7, 0));
    I(A_LSR_IMM(0, 0, 8));
    I(A_STRB(0, 7, 1));
    I(A_MOV_REG(7, 5));
    CALL("cs_gs_back");
    I(A_MOV_REG(5, 4));
    B("cs_args_next");
    L("cs_args_end");
    I(A_LDR(11, 13, F_R0));
    I(A_MOV_REG(9, 6));
    L("cs_args_check");
    CALL("cs_args_flags");
    I(A_LDR_POST(0, 9, 4));
    I(A_AND_IMM(1, 10, FA));
    I(COND_NE(A_ORR_IMM(1, 1, 2)));
    I(A_CMP_IMM(0, 0));
    BNE("cs_args_given");
    I(A_TST_IMM(1, 1));
    ABORT_IF(IF_NE, E_PARAMETERS);
    L("cs_args_given");
    I(A_TST_IMM(1, 2));
    BEQ("cs_args_check");
    I(A_SUB_REG(3, 8, 7));
    I(A_STR(3, 13, F_R3));
    B("oc_ret");
    /* Flags of the keyword at r11 -> r10; r11 past it, Z set if there is
     * another one.  Uses r0. */
    L("cs_args_flags");
    I(A_MOV_IMM(10, 0));
    L("cs_args_flag");
    I(A_LDRB_POST(0, 11, 1));
    I(A_CMP_IMM(0, ','));
    I(COND_EQ(A_MOV_REG(15, 14)));
    I(A_CMP_IMM(0, '!'));
    BLO("cs_args_last");
    I(A_CMP_IMM(0, '/'));
    BNE("cs_args_flag");
    I(A_LDRB_POST(0, 11, 1));
    I(A_CMP_IMM(0, '!'));
    BLO("cs_args_last");
    UPPER(0);
    static const struct { char letter; uint8_t bit; } flags[] = {
        { 'A', FA }, { 'K', FK }, { 'S', FS_ }, { 'E', FE }, { 'G', FG } };
    for (unsigned i = 0; i < 5; i++) {
        I(A_CMP_IMM(0, (uint8_t)flags[i].letter));
        I(COND_EQ(A_ORR_IMM(10, 10, flags[i].bit)));
    }
    B("cs_args_flag");
    L("cs_args_last");
    I(A_SUB_IMM(11, 11, 1));
    RET();                                      /* Z is clear */
    /* Is the word at r5 a name of the keyword at r11?  Z set if so, and r1 =
     * the end of the word.  Uses r0, r2, r3. */
    L("cs_args_match");
    I(A_MOV_REG(2, 11));
    L("cs_args_match_name");
    I(A_MOV_REG(1, 5));
    L("cs_args_match_char");
    I(A_LDRB_POST(3, 2, 1));
    I(A_CMP_IMM(3, '!'));
    I(COND_LO(A_MOV_IMM(3, ',')));
    I(A_CMP_IMM(3, '='));
    I(COND_NE(A_CMP_IMM(3, '/')));
    I(COND_NE(A_CMP_IMM(3, ',')));
    I(A_LDRB_POST(0, 1, 1));
    BEQ("cs_args_match_end");
    UPPER(3);
    UPPER(0);
    I(A_CMP_R(0, 3));
    BEQ("cs_args_match_char");
    L("cs_args_match_other");                   /* on to its other name */
    I(A_LDRB_POST(3, 2, 1));
    I(A_CMP_IMM(3, '='));
    BEQ("cs_args_match_name");
    I(A_CMP_IMM(3, '!'));
    I(COND_LO(A_MOV_IMM(3, ',')));
    I(A_CMP_IMM(3, '/'));
    I(COND_NE(A_CMP_IMM(3, ',')));
    BNE("cs_args_match_other");
    I(A_CMP_IMM(3, 0));
    RET();
    L("cs_args_match_end");
    I(A_CMP_IMM(0, '!'));
    BLO("cs_args_match_yes");
    I(A_CMP_IMM(3, '='));
    BEQ("cs_args_match_name");
    I(A_CMP_IMM(3, 0));
    RET();
    L("cs_args_match_yes");
    I(A_SUB_IMM(1, 1, 1));
    I(A_CMP_R(1, 1));
    RET();
    /* The word at r5, without its quotes, to r1, not past r3 -> r5, r1 past
     * it.  Uses r0, r2. */
    L("cs_args_copy");
    I(A_MOV_IMM(2, ' '));                       /* what ends it */
    I(A_LDRB(0, 5, 0));
    I(A_CMP_IMM(0, '"'));
    I(COND_EQ(A_MOV_IMM(2, '"')));
    I(COND_EQ(A_ADD_IMM(5, 5, 1)));
    L("cs_args_copy_char");
    I(A_LDRB_POST(0, 5, 1));
    I(A_CMP_IMM(0, ' '));
    BLO("cs_args_copy_ctrl");
    I(A_CMP_R(0, 2));
    BNE("cs_args_copy_put");
    I(A_CMP_IMM(2, '"'));
    BNE("cs_args_copy_end");
    I(A_LDRB(0, 5, 0));                         /* "" is a quote */
    I(A_CMP_IMM(0, '"'));
    BNE("cs_args_copy_end");
    I(A_ADD_IMM(5, 5, 1));
    L("cs_args_copy_put");
    I(A_CMP_R(1, 3));
    ABORT_IF(IF_HS, E_OVERFLOW);
    I(A_STRB_POST(0, 1, 1));
    B("cs_args_copy_char");
    L("cs_args_copy_ctrl");
    I(A_SUB_IMM(5, 5, 1));
    L("cs_args_copy_end");
    I(A_CMP_R(1, 3));
    ABORT_IF(IF_HS, E_OVERFLOW);
    I(A_MOV_IMM(0, 0));
    I(A_STRB_POST(0, 1, 1));
    RET();

    /* ---- OS_PrettyPrint ----
     * r0 -> text, r1 -> dictionary or 0, r2 -> text of entry 0.  Lines end
     * between words.  Character 9 goes on to the next multiple of 8, 13 starts
     * a line, 31 is a space inside a word, 27 and a number is an entry of the
     * dictionary: {length, text, 0} from 1. */
    L("cs_pretty");
    I(A_MOV_REG(5, 1));
    I(A_MOV_REG(6, 2));
    I(A_MOV_REG(4, 0));
    CALL("cs_print");
    B("oc_ret");
    L("cs_print");
    PUSH(0x4000u);
    L("cs_print_next");
    I(A_LDRB(0, 4, 0));
    I(A_CMP_IMM(0, 0));
    I(COND_EQ(A_LDMIA(13, 0x8000u)));
    I(A_CMP_IMM(0, 13));
    BEQ("cs_print_line");
    I(A_CMP_IMM(0, 10));
    BEQ("cs_print_skip");
    I(A_CMP_IMM(0, 9));
    BEQ("cs_print_tab");
    I(A_CMP_IMM(0, 27));
    BEQ("cs_print_entry");
    /* A space goes with the word after it. */
    VDU_VARS(3);
    I(A_LDR(8, 3, 24));                         /* cursor */
    I(A_LDR(9, 3, 16));                         /* right edge */
    I(A_MOV_REG(7, 4));
    I(A_CMP_IMM(0, ' '));
    I(COND_EQ(A_ADD_IMM(7, 7, 1)));
    L("cs_print_measure");
    I(A_LDRB_POST(1, 7, 1));
    I(A_CMP_IMM(1, '!'));
    BHS("cs_print_measure");
    I(A_CMP_IMM(1, 31));
    BEQ("cs_print_measure");
    I(A_SUB_IMM(7, 7, 1));
    I(A_SUB_REG(1, 7, 4));
    I(A_ADD_REG(1, 1, 8));
    I(A_SUB_IMM(1, 1, 1));
    I(A_CMP_R(1, 9));
    BLS("cs_print_word");
    I(A_CMP_IMM(8, 0));
    BEQ("cs_print_word");
    SWI_(OS_NewLine);
    I(A_LDRB(0, 4, 0));
    I(A_CMP_IMM(0, ' '));
    I(COND_EQ(A_ADD_IMM(4, 4, 1)));
    L("cs_print_word");
    I(A_CMP_R(4, 7));
    BHS("cs_print_next");
    I(A_LDRB_POST(0, 4, 1));
    I(A_CMP_IMM(0, 31));
    I(COND_EQ(A_MOV_IMM(0, ' ')));
    SWI_(OS_WriteC);
    B("cs_print_word");
    L("cs_print_line");
    SWI_(OS_NewLine);
    L("cs_print_skip");
    I(A_ADD_IMM(4, 4, 1));
    B("cs_print_next");
    L("cs_print_tab");
    SWI_(OS_WriteI + ' ');
    VDU_VARS(3);
    I(A_LDR(8, 3, 24));
    I(A_TST_IMM(8, 7));
    BNE("cs_print_tab");
    B("cs_print_skip");
    L("cs_print_entry");
    I(A_LDRB(0, 4, 1));
    I(A_CMP_IMM(0, 0));
    I(A_ADD_IMM(4, 4, 2));
    PUSH(0x0010u);
    I(COND_EQ(A_MOV_REG(4, 6)));
    BEQ("cs_print_text");
    I(A_MOV_REG(4, 5));
    I(A_CMP_IMM(5, 0));
    BEQ("cs_print_entry_end");
    L("cs_print_find");
    I(A_LDRB(1, 4, 0));
    I(A_CMP_IMM(1, 0));
    BEQ("cs_print_entry_end");
    I(A_SUBS_IMM(0, 0, 1));
    I(COND_NE(A_ADD_REG(4, 4, 1)));
    BNE("cs_print_find");
    I(A_ADD_IMM(4, 4, 1));
    L("cs_print_text");
    I(A_CMP_IMM(4, 0));
    BEQ("cs_print_entry_end");
    I(A_CMP_IMM(13, STACK_LOW));                /* an entry inside itself */
    BLO("cs_print_entry_end");
    CALL("cs_print");
    L("cs_print_entry_end");
    POP(0x0010u);
    B("cs_print_next");

    *cp = c;
    *pcp = pc;
}

#endif
