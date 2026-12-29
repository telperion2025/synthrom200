/* SPDX-License-Identifier: Apache-2.0
 * bytes.h - OS_Byte once the prompt has started: the screen, the keyboard,
 * CMOS RAM and the variables 166 to 255.
 *
 * Written from the public RISC OS 2 descriptions only.  Included by oscalls.h
 * after vdu.h, whose macros it uses with those of the headers before it.
 *
 * The other codes, and all of them during the self-tests at boot, are in
 * mksynthrom.c; those tests use some codes for other things.
 */
#ifndef ROM_BYTES_H
#define ROM_BYTES_H

#define BY_KEYS    VD_ROMEND    /* internal key number -> its bit at &16B0 */
#define BY_ROMEND  (BY_KEYS + 0x80u)

static void bytes_tables(uint8_t *data)
{
    /* Archimedes key numbers, by internal key number; 0xFF: no such key */
    static const uint8_t keys[128] = {
        0xFF, 0xFF, 0xFF, 0x4C, 0x3B, 0x5E, 0x58, 0x61,         /* Shift */
        0x60, 0x70, 0x71, 0x72, 0xFF, 0xFF, 0xFF, 0xFF,
        0x27, 0x13, 0x14, 0x15, 0x04, 0x18, 0x07, 0x1B,         /* Q */
        0x1C, 0x62, 0x4A, 0x37, 0x0B, 0x0C, 0x0A, 0x0E,
        0x0D, 0x28, 0x29, 0x2B, 0x17, 0x2E, 0x19, 0x1A,         /* Print, W */
        0xFF, 0x63, 0x38, 0x39, 0x0F, 0x10, 0x1D, 0x1E,
        0x11, 0x12, 0x3E, 0x2A, 0x16, 0x2D, 0x2F, 0x30,         /* 1 */
        0x31, 0x59, 0x4B, 0x3A, 0x67, 0x1F, 0x20, 0x21,
        0x5D, 0x3C, 0x4F, 0x3F, 0x2C, 0x42, 0x43, 0xFF,         /* Caps, A */
        0xFF, 0x47, 0x23, 0xFF, 0x66, 0x22, 0x36, 0x46,
        0xFF, 0x3D, 0x50, 0x40, 0x41, 0x53, 0x44, 0x45,         /* S */
        0x32, 0x34, 0x25, 0x24, 0xFF, 0x1C, 0xFF, 0xFF,
        0x26, 0x4E, 0x5F, 0x51, 0x52, 0x54, 0x55, 0x56,         /* Tab, Z */
        0x57, 0x35, 0x65, 0x5A, 0x5C, 0xFF, 0xFF, 0xFF,
        0x00, 0x01, 0x02, 0x03, 0x05, 0x06, 0x08, 0x09,         /* Escape, f1 */
        0x33, 0x64, 0x48, 0x49, 0x5B, 0xFF, 0xFF, 0xFF };
    memcpy(data + BY_KEYS, keys, sizeof keys);
}

static void emit_bytes(rom_asm *ra, uint32_t *rom, uint32_t **cp, uint32_t *pcp)
{
    uint32_t *c = *cp, pc = *pcp;
    bytes_tables((uint8_t *)rom);

    /* OS_Word 10-12, with r1 = block: a character's shape, a colour, and
     * setting a colour, which is VDU 19. */
    L("cs_word");
    I(A_CMP_IMM(0, 12));
    I(COND_EQ(A_MOV_REG(9, 1)));
    BEQ("cs_word_set");
    I(A_CMP_IMM(0, 11));
    BEQ("cs_word_read");
    I(A_CMP_IMM(0, 21));
    BEQ("cs_word_mouse");
    I(A_CMP_IMM(0, 10));
    BNE("cs_word_old");
    I(A_LDRB(0, 1, 0));
    I(A_SUBS_IMM(0, 0, 32));
    BLO("oc_ret");
    I(A_MOV_IMM(2, 0x7400));
    I(A_ADD_REG_LSL(2, 2, 0, 3));
    for (unsigned i = 0; i < 8; i++) {
        I(A_LDRB_POST(0, 2, 1));
        I(A_STRB(0, 1, 1 + i));
    }
    B("oc_ret");
    L("cs_word_read");
    I(A_MOV_REG(4, 1));
    I(A_LDRB(0, 4, 0));
    I(A_MOV_IMM(1, 16));
    CALL("cs_colour");
    I(A_MOV_IMM(0, 16));
    I(A_STRB(0, 4, 1));
    for (unsigned i = 1; i < 4; i++) {
        I(A_LSR_IMM(0, 2, 8 * i));
        I(A_STRB(0, 4, 1 + i));
    }
    B("oc_ret");
    L("cs_word_set");
    VD(11);
    CALL("vd_19");
    B("oc_ret");
    /* r0 = code, r1, r2 = its arguments.  r11 = VD_BASE. */
    L("by_byte");
    VD(11);
    I(A_MOV_IMM(10, 0x780));
    static const struct { uint8_t code; const char *to; } codes[] = {
        { 0, "by_version" }, { 5, "by_printer" }, { 128, "by_space" }, { 15, "by_flush_all" }, { 21, "by_flush" }, { 19, "by_sync" },
        { 20, "by_font" }, { 25, "by_font" }, { 106, "by_pointer" },
        { 112, "by_bank" }, { 113, "by_shown" },
        { 117, "by_status" }, { 121, "by_scan" }, { 122, "by_scan_most" },
        { 127, "by_eof" }, { 134, "by_cursor" }, { 165, "by_cursor" }, { 135, "by_read" },
        { 138, "by_insert" }, { 145, "by_remove" }, { 152, "by_next" }, { 160, "by_vdu" },
        { 161, "by_cmos" }, { 162, "by_cmos_write" }, { 163, "by_dots" },
        { 198, "by_old" }, { 199, "by_old" } };
    for (unsigned i = 0; i < sizeof codes / sizeof codes[0]; i++) {
        I(A_CMP_IMM(0, codes[i].code));
        BEQ(codes[i].to);
    }
    I(A_CMP_IMM(0, 166));
    BHS("by_variable");
    /* 12 with 0: auto-repeat as it is configured */
    I(A_CMP_IMM(0, 12));
    I(COND_EQ(A_CMP_IMM(1, 0)));
    BNE("by_sets");
    I(A_MOV_IMM(4, CMOS_RAM));
    I(A_LDRB(5, 4, 12));
    I(A_STRB(5, 11, BY(196)));
    I(A_LDRB(1, 4, 13));
    L("by_sets");
    /* These set a variable and return what it was. */
    static const uint8_t sets[][2] = { { 2, 177 }, { 3, 236 }, { 4, 237 },
        { 6, 246 }, { 9, 195 }, { 10, 194 }, { 11, 196 }, { 12, 197 } };
    for (unsigned i = 0; i < sizeof sets / sizeof sets[0]; i++) {
        I(A_CMP_IMM(0, sets[i][0]));
        I(COND_EQ(A_MOV_IMM(0, sets[i][1])));
        I(COND_EQ(A_MOV_IMM(2, 0)));
        BEQ("by_variable");
    }
    B("by_old");

    /* 166-255: new = (old AND r2) EOR r1; -> r1 = old, r2 = the next one */
    L("by_variable");
    I(A_ADD_REG(4, 11, 0));
    I(A_LDRB(5, 4, BY(0)));
    I(A_LDRB(6, 4, BY(1)));
    I(A_AND_REG(2, 2, 5));
    I(A_EOR_REG(2, 2, 1));
    I(A_STRB(2, 4, BY(0)));
    I(A_MOV_REG(1, 5));
    I(A_MOV_REG(2, 6));
    L("by_return");                             /* r1, r2 */
    I(A_STR(2, 13, F_R2));
    L("by_return_one");
    I(A_STR(1, 13, F_R1));
    B("oc_ret");
    L("by_return_clear");
    I(A_STR(1, 13, F_R1));
    I(A_STR(2, 13, F_R2));
    CARRY_CLEAR();
    B("oc_ret");
    L("by_return_set");
    I(A_STR(1, 13, F_R1));
    I(A_STR(2, 13, F_R2));
    CARRY_SET();
    B("oc_ret");

    /* 0: the version, as an error if r1 is 0 */
    L("by_version");
    I(A_CMP_IMM(1, 0));
    I(COND_NE(A_MOV_IMM(1, 6)));
    BNE("by_return_one");
    FAIL(E_VERSION);

    /* 15: empty all buffers, or those for input if r1 is 1; 21: buffer r1.
     * There are those of the keyboard, 3, the printer, and 9, the mouse. */
    L("by_flush");
    I(A_CMP_IMM(1, 3));
    BEQ("by_flush_printer");
    I(A_CMP_IMM(1, 9));
    BEQ("by_flush_mouse");
    I(A_CMP_IMM(1, 0));
    BNE("oc_ret");
    I(A_MOV_IMM(4, 0x1680));                    /* the keyboard */
    I(A_STRB(1, 4, 8));
    OW(4, 0);
    I(A_STR(1, 4, OW_KEYLEN));
    B("oc_ret");
    L("by_flush_mouse");
    CALL("kc_flush_mouse");
    B("oc_ret");
    L("by_flush_printer");
    CALL("kc_print_flush");
    B("oc_ret");
    L("by_flush_all");
    I(A_CMP_IMM(1, 0));
    TO(0x0B000000u, "kc_print_flush");
    CALL("kc_flush_mouse");
    I(A_MOV_IMM(0, 15));
    OW(4, 0);
    I(A_MOV_IMM(5, 0));
    I(A_STR(5, 4, OW_KEYLEN));
    B("by_old");

    /* 19: wait for a vertical sync, but not for ever */
    L("by_sync");
    V(4, VD_FRAMES);
    I(A_MOV_IMM(6, TICKS));
    I(A_LDR(5, 6, 0));
    L("by_sync_wait");
    IRQ_WINDOW();
    V(0, VD_FRAMES);
    I(A_LDR(1, 6, 0));
    I(A_SUB_REG(1, 1, 5));
    I(A_CMP_IMM(1, 5));
    I(COND_LO(A_CMP_R(0, 4)));
    BEQ("by_sync_wait");
    B("oc_ret");

    /* 20, 25: the characters as they were at the start */
    L("by_font");
    ROMADDR(4, R2_FONT_OFF);
    I(A_MOV_IMM(5, 0x7400));
    I(A_ADD_IMM(7, 5, 224 * 8));
    L("by_font_word");
    I(A_LDR_POST(0, 4, 4));
    I(A_STR_POST(0, 5, 4));
    I(A_CMP_R(5, 7));
    BLO("by_font_word");
    B("oc_ret");

    /* 112, 113: the bank of the screen that is written to, or is shown.  They
     * count from 1; 0 is the one the mode starts with. */
    L("by_bank");
    HIDE_CURSOR(12);
    L("by_shown");
    I(A_SUB_IMM(4, 0, 112));                    /* 0 or 1 */
    I(A_ADD_REG(4, 4, 11));
    I(A_LDRB(5, 4, BY(250)));
    I(A_SUBS_IMM(6, 1, 1));
    I(COND_LO(A_MOV_IMM(6, 0)));
    I(A_CMP_IMM(6, 32));
    BHS("by_bank_end");
    I(A_LDR(7, 10, 48));
    I(A_MUL(8, 7, 6));                          /* its offset */
    I(A_ADD_REG(7, 7, 8));
    VIDEO_LIMIT(12);
    I(A_CMP_R(7, 12));
    BHI("by_bank_end");
    I(A_STRB(1, 4, BY(250)));
    I(A_CMP_IMM(0, 113));
    BEQ("by_bank_show");
    I(A_SUB_REG(12, 8, 12));
    I(A_ADD_IMM(12, 12, 0x2000000));
    I(A_STR(12, 10, 0x780 - 0x164) & ~(1u << 23));
    I(A_ADD_IMM(8, 8, 0x2000000));
    I(A_STR(8, 10, B_SCREEN));
    B("by_bank_end");
    L("by_bank_show");
    CALL("vd_show");
    L("by_bank_end");
    I(A_MOV_REG(1, 5));
    B("by_return_one");

    /* 117: bit 0 VDU 2, 3 a text window, 5 VDU 5, 7 VDU 21 */
    L("by_status");
    V(0, VD_FLAGS);
    I(A_MOV_IMM(1, 0));
    I(A_TST_IMM(0, 4));
    I(COND_NE(A_ORR_IMM(1, 1, 1)));
    I(A_TST_IMM(0, 1));
    I(COND_NE(A_ORR_IMM(1, 1, 0x20)));
    I(A_TST_IMM(0, 2));
    I(COND_NE(A_ORR_IMM(1, 1, 0x80)));
    I(A_LDM_NOWB(10, 0x00FCu));                 /* columns, rows, window */
    I(A_SUB_IMM(2, 2, 1));
    I(A_SUB_IMM(3, 3, 1));
    I(A_CMP_IMM(4, 0));
    I(COND_EQ(A_CMP_R(5, 3)));
    I(COND_EQ(A_CMP_R(6, 2)));
    I(COND_EQ(A_CMP_IMM(7, 0)));
    I(COND_NE(A_ORR_IMM(1, 1, 8)));
    B("by_return_one");

    /* 127: is file r1 at its end? */
    L("by_eof");
    I(A_MOV_IMM(0, 5));
    I(A_SWI(OS_Args | OS_X));
    BVS("oc_ret");                              /* fails with its error */
    I(A_MOV_REG(1, 2));
    B("by_return_one");

    /* 134, 165: the cursor's column and row in the window */
    L("by_cursor");
    I(A_LDR(1, 10, B_X));
    I(A_LDR(2, 10, B_LEFT));
    I(A_SUB_REG(1, 1, 2));
    I(A_LDR(2, 10, B_Y));
    I(A_LDR(3, 10, B_TOP));
    I(A_SUB_REG(2, 2, 3));
    B("by_return");

    /* 135: the character at the cursor, or 0; and the mode */
    L("by_read");
    HIDE_CURSOR(12);
    I(A_MOV_IMM(8, 0));                         /* its 8 rows: r6, r7 */
    L("by_read_row");
    I(A_MOV_IMM(9, 0));
    L("by_read_pixel");
    I(A_LDR(0, 10, B_X));
    I(A_ADD_REG_LSL(0, 9, 0, 3));
    I(A_LDR(1, 10, B_Y));
    V(2, VD_CELLH);
    I(A_MUL(3, 1, 2));
    I(A_ADD_REG(3, 3, 8));
    I(A_CMP_IMM(2, 16));                        /* each row is there twice */
    I(COND_EQ(A_ADD_REG(3, 3, 8)));
    V(1, VD_YMAX);
    I(A_SUB_REG(1, 1, 3));
    CALL("gp_address");
    I(A_LDR(0, 0, 0));
    V(2, VD_TBW);
    I(A_EOR_REG(0, 0, 2));
    I(A_LSR_REG(4, 0, 1));
    CALL("gp_mask");
    I(A_TST_REG(4, 1));                         /* C is not used */
    I(A_MOV_LSL(5, 5, 1));
    I(COND_NE(A_ORR_IMM(5, 5, 1)));
    I(A_ADD_IMM(9, 9, 1));
    I(A_CMP_IMM(9, 8));
    BNE("by_read_pixel");
    I(A_AND_IMM(5, 5, 0xFF));
    I(A_CMP_IMM(8, 4));                         /* the bytes in their order */
    I(A_LSR_IMM(7, 7, 8));
    I(COND_LO(A_LSR_IMM(6, 6, 8)));
    I(COND_LO(A_ORR_REG_LSL(6, 6, 5, 24)));
    I(COND_CS(A_ORR_REG_LSL(7, 7, 5, 24)));
    I(A_ADD_IMM(8, 8, 1));
    I(A_CMP_IMM(8, 8));
    BNE("by_read_row");
    I(A_MOV_IMM(3, 0x7400));
    I(A_MOV_IMM(1, 32));
    L("by_read_next");
    I(A_LDR_POST(4, 3, 4));
    I(A_LDR_POST(5, 3, 4));
    I(A_CMP_R(4, 6));
    I(COND_EQ(A_CMP_R(5, 7)));
    BEQ("by_read_end");
    I(A_ADD_IMM(1, 1, 1));
    I(A_CMP_IMM(1, 256));
    BNE("by_read_next");
    I(A_MOV_IMM(1, 0));
    L("by_read_end");
    I(A_LDR(2, 10, B_MODE));
    B("by_return");

    /* 5: another printer, when this one has everything */
    L("by_printer");
    CALL("kc_print_type");
    I(A_MOV_IMM(0, 245));
    I(A_LDR(1, 13, F_R1));
    I(A_MOV_IMM(2, 0));
    B("by_variable");
    /* 128: how many characters there are in a buffer, or can still go into that
     * of the printer */
    L("by_space");
    I(A_AND_IMM(3, 1, 0xFF));
    I(A_CMP_IMM(3, 255 - 3));
    BNE("by_old");
    I(A_MOV_IMM(0, 0));
    CALL("kc_print_buffer");
    I(A_LSR_IMM(2, 0, 8));
    I(A_AND_IMM(1, 0, 0xFF));
    B("by_return");
    /* 138, 145 and 152 for the printer: r0 = 1 to 3, as k_print_buffer has it */
    L("by_put_printer");
    I(A_MOV_REG(1, 2));
    I(A_MOV_IMM(0, 1));
    CALL("kc_print_buffer");
    I(A_ADD_IMM(3, 13, F_R1));
    I(A_LDM_NOWB(3, 0x0006u));
    B("by_buffer_end");
    L("by_get_printer");
    CALL("kc_print_buffer");
    I(A_LDR(1, 13, F_R1));
    I(A_MOV_REG(2, 0));
    L("by_buffer_end");
    I(A_CMN_IMM(0, 1));
    BEQ("by_return_set");
    B("by_return_clear");

    /* 138: r2 into buffer r1; C set if there is no room */
    L("by_insert");
    I(A_CMP_IMM(1, 3));
    BEQ("by_put_printer");
    I(A_CMP_IMM(1, 0));
    BNE("by_return_set");
    I(A_MOV_IMM(4, 0x1680));
    I(A_LDRB(5, 4, 8));
    I(A_CMP_IMM(5, 32));
    BHS("by_return_set");
    I(A_LDRB(3, 4, 4));
    I(A_ADD_REG(3, 3, 5));
    I(A_AND_IMM(3, 3, 31));
    I(A_LDR(6, 4, KA_LITERAL));
    I(A_MOV_IMM(7, 1));
    I(A_LSL_BY(7, 7, 3));
    I(A_BIC_REG(6, 6, 7));
    I(A_STR(6, 4, KA_LITERAL));
    I(A_ADD_REG(3, 3, 4));
    I(A_STRB(2, 3, 0x10));
    I(A_ADD_IMM(5, 5, 1));
    I(A_STRB(5, 4, 8));
    B("by_return_clear");
    /* 145: the next one of buffer r1 -> r2, 152: without taking it away; C set
     * if there is none */
    L("by_remove");
    I(A_CMP_IMM(1, 3));
    I(COND_EQ(A_MOV_IMM(0, 3)));
    BEQ("by_get_printer");
    I(A_CMP_IMM(1, 0));
    BNE("by_return_set");
    CALL("iq_keys");
    CALL("in_get");
    I(A_CMP_IMM(1, 0));
    I(A_MOV_REG(2, 0));
    I(A_LDR(1, 13, F_R1));
    BEQ("by_return_set");
    B("by_return_clear");
    L("by_next");
    I(A_CMP_IMM(1, 3));
    I(COND_EQ(A_MOV_IMM(0, 2)));
    BEQ("by_get_printer");
    I(A_CMP_IMM(1, 0));
    BNE("by_return_set");
    CALL("iq_keys");
    I(A_MOV_IMM(4, 0x1680));
    I(A_LDRB(5, 4, 8));
    I(A_CMP_IMM(5, 0));
    BEQ("by_return_set");
    I(A_LDRB(3, 4, 4));
    I(A_ADD_REG(3, 3, 4));
    I(A_LDRB(2, 3, 0x10));
    B("by_return_clear");

    /* 160: the byte r1 of the old list of VDU variables, and the next one:
     * 0-7 the graphics window, 8-11 the text window, 85 the mode */
    L("by_vdu");
    I(A_MOV_REG(4, 1));
    CALL("by_vdu_byte");
    I(A_MOV_REG(5, 0));
    I(A_ADD_IMM(4, 4, 1));
    CALL("by_vdu_byte");
    I(A_MOV_REG(1, 5));
    I(A_MOV_REG(2, 0));
    B("by_return");
    L("by_vdu_byte");                           /* r4 -> r0.  Uses r1. */
    I(A_MOV_IMM(0, 0));
    I(A_CMP_IMM(4, 85));
    I(COND_EQ(A_LDRB(0, 10, B_MODE)));
    I(A_CMP_IMM(4, 12));
    I(COND_CS(A_MOV_REG(15, 14)));
    I(A_CMP_IMM(4, 8));
    BLO("by_vdu_half");
    I(A_SUB_IMM(1, 4, 8));
    I(A_ADD_REG_LSL(1, 10, 1, 2));
    I(A_LDRB(0, 1, B_LEFT));
    RET();
    L("by_vdu_half");
    I(A_BIC_IMM(1, 4, 1));
    I(A_ADD_REG_LSL(1, 11, 1, 1));
    I(A_LDR(0, 1, VD_WL));
    I(A_TST_IMM(4, 1));
    I(COND_NE(A_LSR_IMM(0, 0, 8)));
    I(A_AND_IMM(0, 0, 0xFF));
    RET();

    /* 161: byte r1 of CMOS RAM -> r2, 162: r2 -> it */
    L("by_cmos");
    I(A_AND_IMM(1, 1, 0xFF));
    I(A_MOV_IMM(3, CMOS_RAM));
    I(A_LDRB_REG(2, 3, 1));
    B("by_return");
    L("by_cmos_write");
    I(A_AND_IMM(1, 1, 0xFF));
    I(A_MOV_IMM(3, CMOS_RAM));
    I(A_CMP_IMM(1, 240));                       /* not the check byte */
    BHS("oc_ret");
    I(A_ADD_REG(4, 3, 1));
    I(A_STRB(2, 4, 0));
    I(A_ADD_IMM(5, 1, 64));                     /* where the chip has it */
    I(A_CMP_IMM(1, 192));
    I(COND_CS(A_SUB_IMM(5, 1, 176)));
    I(A_MOV_IMM(3, 1));
    I(A_MOV_IMM(12, R2_IOC_BASE));
    CALL("ck_program");
    B("oc_ret");

    /* 163, 242: length of the pattern of dotted lines, or r2 = 0: the pattern
     * they start with, more than 64: read it -> r2 */
    L("by_dots");
    I(A_CMP_IMM(1, 242));
    BNE("oc_ret");
    I(A_CMP_IMM(2, 0));
    BNE("by_dots_length");
    CALL("vd_dots");
    B("oc_ret");
    L("by_dots_length");
    I(A_CMP_IMM(2, 64));
    I(A_LDR(3, 11, VD_DOTLEN));
    I(COND_HI(A_STR(3, 13, F_R2)));
    I(COND(9, A_STR(2, 11, VD_DOTLEN)));
    B("oc_ret");

    /* ---- keys that are held down ----
     * They are known by an internal number: 0-2 for either Shift, Ctrl or
     * Alt, 3-127. */

    /* Key r0 -> Z clear if it is down.  Keeps r0.  Uses r1-r3. */
    L("by_down");
    I(A_CMP_IMM(0, 3));
    BHS("by_down_one");
    PUSH(0x4001u);
    I(A_ADD_IMM(0, 0, 3));
    CALL("by_down_one");
    I(COND_EQ(A_ADD_IMM(0, 0, 3)));
    TO(0x0B000000u, "by_down_one");             /* BLEQ */
    POP(0x8001u);
    L("by_down_one");
    ROMADDR(1, BY_KEYS);
    I(A_LDRB_REG(1, 1, 0));
    I(A_MOV_IMM(2, 0x1680));
    I(A_ADD_IMM(2, 2, 0x30));
    I(A_LSR_IMM(3, 1, 3));
    I(A_CMP_IMM(3, 16));
    I(COND_CS(A_MOV_IMM(2, 0)));
    I(COND_LO(A_LDRB_REG(2, 2, 3)));
    I(A_AND_IMM(1, 1, 7));
    I(A_LSR_REG(2, 2, 1));
    I(A_TST_IMM(2, 1));
    RET();
    /* The first key from r0 on that is down -> r0, or 255.  Uses r1-r3. */
    L("by_first");
    PUSH(0x4000u);
    L("by_first_next");
    I(A_CMP_IMM(0, 128));
    I(COND_CS(A_MOV_IMM(0, 255)));
    I(COND_CS(A_LDMIA(13, 0x8000u)));
    CALL("by_down");
    I(COND_NE(A_LDMIA(13, 0x8000u)));
    I(A_ADD_IMM(0, 0, 1));
    B("by_first_next");
    /* 121: r1 with bit 7 set: is key r1 EOR 128 down (r1 = 255)?  Else the
     * first one from r1 on; 122: the first one from 16 on -> r1 */
    L("by_scan_most");
    I(A_MOV_IMM(1, 16));
    L("by_scan");
    CALL("iq_keys");
    I(A_AND_IMM(0, 1, 0x7F));
    I(A_TST_IMM(1, 0x80));
    BNE("by_scan_one");
    CALL("by_first");
    I(A_MOV_REG(1, 0));
    B("by_return_one");
    L("by_scan_one");
    CALL("by_down");
    I(A_MOV_IMM(1, 0));
    I(COND_NE(A_MOV_IMM(1, 0xFF)));
    B("by_return_one");
    /* 129 with r2 = 255: r1 = 128 to 255: is key r1 EOR 255 down?  r1 = 1 to
     * 127: the first one from r1 EOR 127 on. */
    L("by_inkey");
    CALL("iq_keys");
    I(A_LDR(1, 13, F_R1));
    I(A_TST_IMM(1, 0x80));
    I(A_EOR_IMM(0, 1, 0x7F));
    I(A_AND_IMM(0, 0, 0x7F));
    BNE("by_inkey_one");
    CALL("by_first");
    I(A_MOV_REG(1, 0));
    I(A_MOV_IMM(2, 0));
    B("by_return_clear");
    L("by_inkey_one");
    CALL("by_down");
    I(A_MOV_IMM(1, 0));
    I(COND_NE(A_MOV_IMM(1, 0xFF)));
    I(A_MOV_REG(2, 1));
    B("by_return_clear");

    *cp = c;
    *pcp = pc;
}
#endif
