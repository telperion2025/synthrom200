/* SPDX-License-Identifier: Apache-2.0
 * input.h - characters in: the keyboard, function keys and the *Exec file;
 * and out to the *Spool file.
 *
 * Written from the public RISC OS 2 descriptions only.  Included by
 * oscalls.h after commands.h, whose macros it uses with those of
 * oscalls.h.
 */
#ifndef ROM_INPUT_H
#define ROM_INPUT_H

/* Lets interrupts in for a moment, in SVC mode. */
#define IRQ_WINDOW() do { TEQP(3u); I(0xE1A00000u); TEQP(PSR_I | 3u); } while (0)

static void emit_input(rom_asm *ra, uint32_t *rom, uint32_t **cp, uint32_t *pcp)
{
    uint32_t *c = *cp, pc = *pcp;

    /* Next character -> r0, with r1 = 1; or r1 = 0 if there is none.  From
     * the function key being typed out, the *Exec file or the keyboard, in
     * this order.  Uses r0-r7. */
    L("in_get");
    PUSH(0x4000u);
    L("in_again");
    I(A_MOV_IMM(3, 0x1680));
    I(A_MOV_IMM(0, 1));
    I(A_STRB(0, 3, KA_LAST));
    OW(5, 0);
    I(A_LDR(0, 5, OW_KEYPOS));
    I(A_LDR(1, 5, OW_KEYLEN));
    I(A_CMP_R(0, 1));
    BHS("in_not_soft");
    I(A_ADD_IMM(1, 0, 1));
    I(A_STR(1, 5, OW_KEYPOS));
    I(A_ADD_IMM(1, 5, OW_KEY));
    I(A_LDRB_REG(0, 1, 0));
    B("in_got");
    L("in_not_soft");
    I(A_LDR(1, 5, OW_EXEC));
    I(A_CMP_IMM(1, 0));
    BEQ("in_keyboard");
    I(A_SWI(OS_BGet | OS_X));
    BVS("in_exec_end");                         /* it cannot be read: give up */
    TO(0x3A000000u, "in_got");                  /* C clear: not at its end */
    L("in_exec_end");
    CALL("in_close_exec");
    B("in_again");
    L("in_keyboard");
    I(A_MOV_IMM(3, 0x1680));
    I(A_LDRB(1, 3, 8));                         /* characters in the buffer */
    I(A_CMP_IMM(1, 0));
    I(COND_EQ(A_LDMIA(13, 0x8000u)));
    I(A_SUB_IMM(1, 1, 1));
    I(A_STRB(1, 3, 8));
    I(A_LDRB(2, 3, 4));
    I(A_ADD_IMM(4, 3, 0x10));
    I(A_LDRB_REG(0, 4, 2));
    I(A_LDR(4, 3, KA_LITERAL));
    I(A_LSR_REG(4, 4, 2));
    I(A_AND_IMM(4, 4, 1));
    I(A_STRB(4, 3, KA_LAST));
    I(A_ADD_IMM(2, 2, 1));
    I(A_AND_IMM(2, 2, 31));
    I(A_STRB(2, 3, 4));
    I(A_CMP_IMM(4, 0));
    BNE("in_got");
    I(A_SUB_IMM(1, 0, KEY_F0));
    I(A_CMP_IMM(1, 16));
    BHS("in_got");
    BY_LOAD(2, 225);                            /* 1: its text, 0: nothing */
    I(A_CMP_IMM(2, 1));
    I(COND_HI(A_ADD_REG(0, 1, 2)));
    BHI("in_got");
    BLO("in_again");
    CALL("in_soft");
    B("in_again");
    L("in_got");
    I(A_MOV_IMM(1, 1));
    POP(0x8000u);

    /* Key r2 was pressed and gives character r1, 255 for none: what do Alt,
     * now or with the key before, make of it?  r4 = &1680, r10 not 0 if the key
     * repeats.  -> r6 = 0: nothing, 1: r1 is another character, 2: there is no
     * character.  The tables are in latin1.h.  Uses r0, r3, r5-r9. */
    L("in_alt");
    I(A_MOV_IMM(6, 0));
    I(A_CMP_IMM(1, 32));
    I(COND_LO(A_MOV_REG(15, 14)));
    I(A_CMP_IMM(1, 127));
    I(COND_NE(A_CMP_IMM(1, 0xFF)));
    I(COND_EQ(A_MOV_REG(15, 14)));
    I(A_SUB_IMM(0, 1, KEY_COPY));               /* cursor and function keys */
    I(A_CMP_IMM(0, KEY_F0 + 13 - KEY_COPY));
    I(COND_LO(A_MOV_REG(15, 14)));
    I(A_LDRB(3, 4, 12));
    I(A_TST_IMM(3, 4));                         /* Ctrl */
    I(COND_NE(A_MOV_REG(15, 14)));
    I(A_LDRB(5, 4, KA_ACCENT));
    I(A_CMP_IMM(5, 0));
    BEQ("in_alt_no_accent");
    ROMADDR(0, R2_ACCENTS_OFF);
    L("in_alt_accent");
    I(A_LDRB_POST(7, 0, 1));
    I(A_LDRB_POST(8, 0, 1));
    I(A_LDRB_POST(9, 0, 1));
    I(A_CMP_IMM(7, 0));
    BEQ("in_alt_no_accent");
    I(A_CMP_R(7, 5));
    I(COND_EQ(A_CMP_R(8, 1)));
    BNE("in_alt_accent");
    I(A_MOV_REG(1, 9));
    B("in_alt_take");
    L("in_alt_no_accent");
    I(A_MOV_IMM(7, 0));
    I(A_STRB(7, 4, KA_ACCENT));
    I(A_TST_IMM(3, 8));
    I(COND_EQ(A_MOV_REG(15, 14)));
    I(A_MOV_IMM(6, 2));
    I(A_SUB_IMM(0, 1, '0'));
    I(A_CMP_IMM(0, 10));
    BHS("in_alt_symbol");
    I(A_CMP_IMM(2, 0x20));                      /* a digit above the letters? */
    BLO("in_alt_symbol");
    I(A_CMP_IMM(10, 0));
    I(COND_NE(A_MOV_REG(15, 14)));
    I(A_LDRB(5, 4, KA_NUMBER));
    I(A_ADD_REG_LSL(5, 5, 5, 2));
    I(A_ADD_REG_LSL(5, 0, 5, 1));               /* modulo 256 */
    I(A_STRB(5, 4, KA_NUMBER));
    I(A_MOV_IMM(5, 1));
    I(A_STRB(5, 4, KA_DIGITS));
    RET();
    L("in_alt_symbol");
    ROMADDR(0, R2_ALTMAP_OFF);
    I(A_TST_IMM(3, 1));
    I(COND_NE(A_ADD_IMM(0, 0, 0x80)));
    I(A_LDRB_REG(1, 0, 2));
    I(A_CMP_IMM(1, CEDILLA));
    I(COND(9, A_STRB(1, 4, KA_ACCENT)));        /* LS: an accent, or none */
    I(COND(9, A_MOV_REG(15, 14)));
    I(A_AND_IMM(3, 3, 3));
    I(A_CMP_IMM(3, 2));                         /* only Caps Lock */
    BNE("in_alt_take");
    I(A_CMP_IMM(1, 0xE0));
    I(COND_CS(A_SUB_IMM(1, 1, 0x20)));
    I(A_CMP_IMM(1, 0x9B));
    I(COND_EQ(A_MOV_IMM(1, 0x9A)));
    L("in_alt_take");
    I(A_MOV_IMM(0, 0));
    I(A_STRB(0, 4, KA_ACCENT));
    I(A_MOV_IMM(6, 1));
    RET();
    /* Alt was released: r6 = 1 if a number was typed, r1 = its character. */
    L("in_alt_end");
    I(A_LDRB(1, 4, KA_NUMBER));
    I(A_LDRB(6, 4, KA_DIGITS));
    I(A_MOV_IMM(0, 0));
    I(A_STRB(0, 4, KA_NUMBER));
    I(A_STRB(0, 4, KA_DIGITS));
    I(A_CMP_IMM(1, 0));
    I(COND_EQ(A_MOV_IMM(6, 0)));
    RET();

    /* Function key r1 was pressed: its text, Key$n, is typed next. */
    L("in_soft");
    PUSH(0x5FF0u);
    OW(5, OW_NAME);
    static const char key[] = "Key$";
    for (unsigned i = 0; i < 4; i++) {
        I(A_MOV_IMM(0, (uint8_t)key[i]));
        I(A_STRB(0, 5, i));
    }
    I(A_ADD_IMM(2, 5, 4));
    I(A_CMP_IMM(1, 10));
    I(COND_CS(A_MOV_IMM(0, '1')));
    I(COND_CS(A_STRB_POST(0, 2, 1)));
    I(COND_CS(A_SUB_IMM(1, 1, 10)));
    I(A_ADD_IMM(1, 1, '0'));
    I(A_STRB(1, 2, 0));
    I(A_MOV_IMM(1, 0));
    I(A_STRB(1, 2, 1));
    I(A_MOV_REG(0, 5));
    I(A_MOV_IMM(3, 0));
    CALL("oc_var_start");
    CALL("oc_var_find");
    BNE("in_soft_end");
    OW(5, OW_KEY);
    I(A_ADD_IMM(6, 5, 0x100));
    CALL("gs_value");
    OW(4, 0);
    I(A_ADD_IMM(0, 4, OW_KEY));
    I(A_SUB_REG(5, 5, 0));
    I(A_STR(5, 4, OW_KEYLEN));
    I(A_MOV_IMM(0, 0));
    I(A_STR(0, 4, OW_KEYPOS));
    L("in_soft_end");
    POP(0x5FF0u);
    RET();

    /* Closes the *Exec file, or the *Spool file.  Uses r0, r1. */
    static const struct { const char *name, *end; uint32_t handle; } out[] = {
        { "in_close_exec", "in_no_exec", OW_EXEC },
        { "in_close_spool", "in_no_spool", OW_SPOOL } };
    for (unsigned i = 0; i < 2; i++) {
        L(out[i].name);
        PUSH(0x5000u);
        OW(12, 0);
        I(A_LDR(1, 12, out[i].handle));
        I(A_MOV_IMM(0, 0));
        I(A_STR(0, 12, out[i].handle));
        I(A_CMP_IMM(1, 0));
        I(COND_NE(A_SWI(OS_Find | OS_X)));
        POP(0x5000u);
        RET();
    }
    /* The user gave up: no more printing.  And no more typing from a key or a
     * file.  Keep all. */
    L("in_escaped");
    PUSH(0x500Fu);
    BY_LOAD(0, 230);
    I(A_CMP_IMM(0, 0));                         /* Escape has these effects */
    TO(0x0B000000u, "kc_print_flush");
    POP(0x500Fu);
    L("in_give_up");
    PUSH(0x5003u);
    OW(12, 0);
    I(A_MOV_IMM(0, 0));
    I(A_STR(0, 12, OW_KEYLEN));
    CALL("in_close_exec");
    POP(0x5003u);
    RET();

    /* File handle r6 is being closed: forget it.  Keeps all. */
    L("in_closed");
    PUSH(0x0003u);
    OW(1, 0);
    I(A_LDR(0, 1, OW_EXEC));
    I(A_CMP_R(0, 6));
    I(COND_EQ(A_MOV_IMM(0, 0)));
    I(COND_EQ(A_STR(0, 1, OW_EXEC)));
    I(A_LDR(0, 1, OW_SPOOL));
    I(A_CMP_R(0, 6));
    I(COND_EQ(A_MOV_IMM(0, 0)));
    I(COND_EQ(A_STR(0, 1, OW_SPOOL)));
    I(A_LDR(0, 1, OW_PRINTER));
    I(A_CMP_R(0, 6));
    I(COND_EQ(A_MOV_IMM(0, 0)));
    I(COND_EQ(A_STR(0, 1, OW_PRINTER)));
    POP(0x0003u);
    RET();

    /* OS_ReadC: waits for a character. */
    L("in_readc");
    CALL("iq_keys");
    I(A_MOV_IMM(3, 0x16C0));
    I(A_LDRB(1, 3, 0));
    I(A_TST_IMM(1, 1));
    BNE("oc_readc_escape");
    CALL("in_get");
    I(A_CMP_IMM(1, 0));
    BNE("oc_readc_end");
    IRQ_WINDOW();
    B("in_readc");

    /* OS_Byte 129: a character within r1 + 256 * r2 centiseconds -> r1, with
     * r2 = 0.  r2 = 27 after Escape, 255 if none came; C set for both.  With
     * r2 = 255, r1 = 0 it returns the version of the operating system. */
    L("in_inkey");
    I(A_CMP_IMM(2, 0x80));
    BHS("in_inkey_scan");
    I(A_ORR_REG_LSL(9, 1, 2, 8));
    I(A_MOV_IMM(8, TICKS));
    I(A_LDR(0, 8, 0));
    I(A_ADD_REG(9, 9, 0));                      /* when to stop */
    L("in_inkey_wait");
    CALL("iq_keys");
    I(A_MOV_IMM(3, 0x16C0));
    I(A_LDRB(1, 3, 0));
    I(A_TST_IMM(1, 1));
    I(COND_NE(A_MOV_IMM(2, 27)));
    BNE("in_inkey_none");
    CALL("in_get");
    I(A_CMP_IMM(1, 0));
    BNE("in_inkey_got");
    IQ(1);
    I(A_LDR(1, 1, IQ_ON));                      /* no ticks before the prompt */
    I(A_LDR(0, 8, 0));
    I(A_SUB_REG(0, 9, 0));
    I(A_CMP_IMM(1, 0));
    I(COND_NE(A_CMP_IMM(0, 0)));
    I(A_MOV_IMM(2, 0xFF));
    TO(0xDA000000u, "in_inkey_none");           /* BLE */
    IRQ_WINDOW();
    B("in_inkey_wait");
    L("in_inkey_got");
    I(A_STR(0, 13, F_R1));
    I(A_MOV_IMM(2, 0));
    I(A_STR(2, 13, F_R2));
    CARRY_CLEAR();
    B("oc_ret");
    L("in_inkey_none");
    I(A_MOV_REG(1, 2));
    I(A_STR(1, 13, F_R1));
    I(A_STR(2, 13, F_R2));
    CARRY_SET();
    B("oc_ret");
    L("in_inkey_scan");
    I(A_AND_IMM(0, 2, 0xFF));
    I(A_CMP_IMM(0, 0xFF));
    I(COND_EQ(A_CMP_IMM(1, 0)));
    BNE("by_inkey");
    I(A_MOV_IMM(1, 0xA1));
    I(A_STR(1, 13, F_R1));
    I(A_MOV_IMM(2, 0));
    I(A_STR(2, 13, F_R2));
    CARRY_CLEAR();
    B("oc_ret");

    /* OS_Byte 198, 199: handle of the *Exec or *Spool file; the new one is
     * (old AND r2) EOR r1. */
    L("in_handles");
    OW(4, 0);
    I(A_CMP_IMM(0, 199));
    I(COND_EQ(A_ADD_IMM(4, 4, OW_SPOOL - OW_EXEC)));
    I(A_LDR(5, 4, OW_EXEC));
    I(0xE0020005u);                             /* AND r0, r2, r5 */
    I(A_EOR_REG(0, 0, 1));
    I(A_STR(0, 4, OW_EXEC));
    I(A_STR(5, 13, F_R1));
    B("oc_ret");

    /* Character r0 goes to the screen: also to the *Spool file, if there is
     * one.  Keeps all registers but r12, r14. */
    L("in_spool");
    OW(12, 0);
    I(A_LDR(12, 12, OW_SPOOL));
    I(A_CMP_IMM(12, 0));
    I(COND_EQ(A_MOV_REG(15, 14)));
    PUSH(0x4007u);
    BY_LOAD(1, 236);                            /* OS_Byte 3: not now */
    I(A_TST_IMM(1, 0x10));
    I(COND_NE(A_LDMIA(13, 0x8007u)));
    I(A_AND_IMM(0, 0, 0xFF));
    I(A_MOV_REG(1, 12));
    I(A_SWI(OS_BPut | OS_X));
    I(COND_VC(A_LDMIA(13, 0x8007u)));
    /* It cannot be written, as when the disc is full: say so, once, and close
     * it. */
    OW(12, 0);
    I(A_MOV_IMM(2, 0));
    I(A_STR(2, 12, OW_SPOOL));
    I(A_MOV_IMM(0, 0x1A00));
    I(A_LDR(0, 0, 4));                          /* message of the last error */
    I(A_SWI(OS_NewLine | OS_X));
    I(A_SWI(OS_Write0 | OS_X));
    I(A_SWI(OS_NewLine | OS_X));
    I(A_MOV_IMM(0, 0));                         /* r1 = the handle */
    I(A_SWI(OS_Find | OS_X));
    POP(0x4007u);
    RET();

    *cp = c;
    *pcp = pc;
}
#endif
