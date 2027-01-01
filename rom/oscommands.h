/* SPDX-License-Identifier: Apache-2.0
 * oscommands.h - the star commands that are not about a filing system.
 *
 * Written from the public RISC OS 2 descriptions only.  Included by
 * oscalls.h after commands.h, whose command table and macros it uses.
 * OS_CLI tries these commands first, on the line as it was typed: those that
 * want <Name> and | translated do that themselves.
 */
#ifndef ROM_OSCOMMANDS_H
#define ROM_OSCOMMANDS_H

static void emit_oscommands(rom_asm *ra, uint32_t *rom, uint32_t **cp, uint32_t *pcp)
{
    uint32_t *c = *cp, pc = *pcp;

    /* Skips spaces at r4; r0 = the next character, flags as after comparing
     * it with a space (LO: the line has ended). */
    L("om_space");
    I(A_LDRB(0, 4, 0));
    I(A_CMP_IMM(0, ' '));
    I(COND_NE(A_MOV_REG(15, 14)));
    I(A_ADD_IMM(4, 4, 1));
    B("om_space");
    /* Translates the rest of the line -> r0 = text, ended by 0, r1 = length. */
    L("om_text");
    PUSH(0x4360u);                              /* r5, r6, r8, r9 */
    OW(5, OW_RESULT);
    I(A_ADD_IMM(6, 5, 255));
    I(A_MOV_IMM(8, 0));
    CALL("gs_trans");
    I(A_CMP_IMM(9, 0));
    STOP_IF(IF_NE, E_OVERFLOW);
    I(A_MOV_IMM(0, 0));
    I(A_STRB(0, 5, 0));
    OW(0, OW_RESULT);
    I(A_SUB_REG(1, 5, 0));
    POP(0x8360u);
    /* Number at r4 -> r0; it has to be there, and a space, a comma or the end
     * of the line after it, which is skipped.  Uses r1-r3, r7. */
    L("om_number");
    PUSH(0x4000u);
    CALL("om_space");
    I(A_CMP_IMM(0, '&'));
    I(COND_NE(A_SUB_IMM(1, 0, '0')));
    I(COND_NE(A_CMP_IMM(1, 9)));
    BHI("cm_syntax");
    I(A_MOV_REG(7, 4));
    CALL("ev_number");
    I(A_MOV_REG(4, 7));
    PUSH(0x0001u);
    CALL("om_space");
    BLO("om_number_end");
    I(A_CMP_IMM(0, ','));
    I(COND_EQ(A_ADD_IMM(4, 4, 1)));
    BEQ("om_number_end");
    I(A_LDRB(0, 7, 0));                         /* what ended the digits */
    I(A_CMP_IMM(0, ' '));
    BNE("cm_syntax");
    L("om_number_end");
    POP(0x8001u);

    L("cm_echo");
    CALL("om_text");
    SWI_(OS_WriteN);
    SWI_(OS_NewLine);
    B("cm_exit");

    /* *Error [<number>] <text> */
    L("cm_error");
    CALL("om_space");
    BLO("cm_syntax");
    I(A_MOV_IMM(5, 0));
    I(A_CMP_IMM(0, '&'));
    I(COND_NE(A_SUB_IMM(1, 0, '0')));
    I(COND_NE(A_CMP_IMM(1, 9)));
    BHI("cm_error_text");
    CALL("om_number");
    I(A_MOV_REG(5, 0));
    L("cm_error_text");
    CALL("om_text");
    I(A_MOV_REG(1, 0));
    I(A_MOV_REG(0, 5));
    CALL("x_raise");
    B("cm_exit");

    L("cm_fx");
    CALL("om_number");
    I(A_MOV_REG(5, 0));
    I(A_MOV_IMM(6, 0));
    I(A_MOV_IMM(8, 0));
    CALL("om_space");
    BLO("cm_fx_go");
    CALL("om_number");
    I(A_MOV_REG(6, 0));
    CALL("om_space");
    BLO("cm_fx_go");
    CALL("om_number");
    I(A_MOV_REG(8, 0));
    CALL("cm_last");
    L("cm_fx_go");
    I(A_MOV_REG(0, 5));
    I(A_MOV_REG(1, 6));
    I(A_MOV_REG(2, 8));
    TRY(OS_Byte);
    B("cm_exit");

    /* *Ignore [<number>]: the character that is not printed, or none */
    L("cm_ignore");
    CALL("om_space");
    I(A_MOV_IMM(1, 0x80));
    BLO("cm_ignore_go");
    CALL("om_number");
    I(A_MOV_REG(5, 0));
    CALL("cm_last");
    I(A_CMP_IMM(5, 255));
    BHI("cm_syntax");
    I(A_MOV_IMM(0, 6));
    I(A_MOV_REG(1, 5));
    TRY(OS_Byte);
    I(A_MOV_IMM(1, 0));
    L("cm_ignore_go");
    I(A_MOV_IMM(0, 182));
    I(A_MOV_IMM(2, 0x7F));
    TRY(OS_Byte);
    B("cm_exit");

    L("cm_time");
    CALL("cm_last");
    OW(1, OW_RESULT);
    I(A_MOV_IMM(0, 0));
    I(A_STRB(0, 1, 0));
    I(A_MOV_IMM(0, 14));
    TRY(OS_Word);
    OW(0, OW_RESULT);
    I(A_MOV_IMM(1, 24));
    SWI_(OS_WriteN);
    SWI_(OS_NewLine);
    B("cm_exit");

    /* *Configure, *Status: c/config.c */
    L("cm_configure");
    I(A_MOV_IMM(1, 0));
    B("cm_config_go");
    L("cm_status");
    I(A_MOV_IMM(1, 1));
    L("cm_config_go");
    I(A_MOV_REG(0, 4));
    CALL("kc_configure");
    I(A_CMP_IMM(0, 0));
    BEQ("cm_exit");
    I(A_ADD_IMM(1, 0, 4));
    I(A_LDR(0, 0, 0));
    CALL("x_raise");
    B("cm_exit");

    /* ---- system variables ---- */

    /* *Key <n> [<text>] is *Set Key$<n> <text>.  The text can follow the number
     * directly: "*Key1MODE 12|M". */
    L("cm_key");
    CALL("om_space");
    I(A_SUB_IMM(1, 0, '0'));
    I(A_CMP_IMM(1, 9));
    BHI("cm_syntax");
    I(A_MOV_REG(7, 4));
    CALL("ev_number");
    I(A_MOV_REG(4, 7));
    PUSH(0x0001u);
    CALL("om_space");
    I(A_CMP_IMM(0, ','));
    I(COND_EQ(A_ADD_IMM(4, 4, 1)));
    POP(0x0001u);
    I(A_CMP_IMM(0, 16));
    BHS("cm_syntax");
    WORK(1, W_A);
    static const char key[] = "Key$";
    for (unsigned i = 0; i < 4; i++) {
        I(A_MOV_IMM(2, (uint8_t)key[i]));
        I(A_STRB_POST(2, 1, 1));
    }
    I(A_CMP_IMM(0, 10));
    I(COND_CS(A_MOV_IMM(2, '1')));
    I(COND_CS(A_STRB_POST(2, 1, 1)));
    I(COND_CS(A_SUB_IMM(0, 0, 10)));
    I(A_ADD_IMM(0, 0, '0'));
    I(A_STRB_POST(0, 1, 1));
    I(A_MOV_IMM(0, 0));
    I(A_STRB(0, 1, 0));
    B("cm_set_value");
    /* *Set <name> <text>, *SetMacro <name> <text> */
    L("cm_set");
    I(A_MOV_IMM(5, 0));
    B("cm_set_name");
    L("cm_setmacro");
    I(A_MOV_IMM(5, 2));
    L("cm_set_name");
    CALL("cm_first");
    CALL("om_space");
    BLO("cm_syntax");
    I(A_CMP_IMM(5, 0));
    BNE("cm_set_as");
    L("cm_set_value");
    I(A_MOV_IMM(5, 0));
    L("cm_set_as");
    I(A_MOV_REG(1, 4));
    I(A_MOV_IMM(2, 0));
    L("cm_set_go");                             /* value r1, r2 of type r5 */
    WORK(0, W_A);
    I(A_MOV_IMM(3, 0));
    I(A_MOV_REG(4, 5));
    TRY(OS_SetVarVal);
    B("cm_exit");

    /* Value of the expression at r4 -> r1 = 0 and r2 = number, or r1 = text
     * and r2 = its length. */
    L("om_evaluate");
    PUSH(0x4000u);
    I(A_MOV_REG(0, 4));
    OW(1, OW_RESULT);
    I(A_MOV_IMM(2, 255));
    TRY(OS_EvaluateExpression);
    POP(0x8000u);
    L("cm_seteval");
    CALL("cm_first");
    CALL("om_space");
    BLO("cm_syntax");
    CALL("om_evaluate");
    I(A_MOV_IMM(5, 4));                         /* text as it stands */
    I(A_CMP_IMM(1, 0));
    BNE("cm_set_go");
    OW(1, OW_VAL);
    I(A_STR(2, 1, 0));
    I(A_MOV_IMM(2, 4));
    I(A_MOV_IMM(5, 1));
    B("cm_set_go");
    L("cm_eval");
    CALL("om_space");
    BLO("cm_syntax");
    CALL("om_evaluate");
    I(A_CMP_IMM(1, 0));
    BNE("cm_eval_text");
    PRINT("Result is an integer, value : ");
    I(A_MOV_REG(5, 2));
    I(A_CMP_IMM(5, 0));
    I(COND_MI(A_SWI(OS_X | (OS_WriteI + '-'))));
    I(A_MOV_REG(0, 5));
    I(A_MOV_IMM(1, 0));
    I(A_CMP_IMM(5, 0));
    I(COND_MI(A_SUB_REG(0, 1, 5)));
    I(A_MOV_IMM(1, 1));
    I(A_MOV_IMM(2, ' '));
    CALL("cm_decout");
    SWI_(OS_NewLine);
    B("cm_exit");
    L("cm_eval_text");
    I(A_MOV_REG(5, 2));
    PRINT("Result is a string, value : ");
    OW(0, OW_RESULT);
    I(A_MOV_REG(1, 5));
    SWI_(OS_WriteN);
    SWI_(OS_NewLine);
    B("cm_exit");

    /* *Unset <name>, which may have wildcards */
    L("cm_unset");
    CALL("cm_first");
    CALL("cm_last");
    I(A_MOV_IMM(10, 0));                        /* how many */
    I(A_MOV_IMM(3, 0));
    CALL("oc_var_start");
    L("cm_unset_next");
    WORK(0, W_A);
    CALL("oc_var_find");
    BNE("cm_unset_end");
    I(A_LDR(0, 8, 8));
    I(A_CMP_IMM(0, 0));
    I(COND_EQ(A_STR(0, 8, 0)));
    I(A_LDR(1, 8, 12));
    I(A_ADD_REG(8, 8, 1));
    I(A_ADD_IMM(10, 10, 1));
    B("cm_unset_next");
    L("cm_unset_end");
    I(A_CMP_IMM(10, 0));
    STOP_IF(IF_EQ, E_NOVAR);
    B("cm_exit");

    /* *Show [<name>]: the variables that match, in alphabetical order */
    L("cm_show");
    WORK(1, W_A);
    CALL("cm_arg");
    I(COND_EQ(A_MOV_IMM(0, '*')));
    I(COND_EQ(A_STRB(0, 1, 0)));
    I(COND_EQ(A_MOV_IMM(0, 0)));
    I(COND_EQ(A_STRB(0, 1, 1)));
    CALL("cm_last");
    I(A_MOV_IMM(10, 0));                        /* the last one shown */
    L("cm_show_next");
    I(A_MOV_IMM(9, 0));                         /* the first one after it */
    I(A_MOV_IMM(3, 0));
    CALL("oc_var_start");
    L("cm_show_find");
    WORK(0, W_A);
    CALL("oc_var_find");
    BNE("cm_show_found");
    I(A_MOV_REG(1, 10));
    I(A_CMP_IMM(1, 0));
    BEQ("cm_show_after");
    CALL("om_order");
    BLS("cm_show_no");
    L("cm_show_after");
    I(A_MOV_REG(1, 9));
    I(A_CMP_IMM(1, 0));
    BEQ("cm_show_best");
    CALL("om_order");
    BHS("cm_show_no");
    L("cm_show_best");
    I(A_MOV_REG(9, 8));
    L("cm_show_no");
    I(A_LDR(1, 8, 12));
    I(A_ADD_REG(8, 8, 1));
    B("cm_show_find");
    L("cm_show_found");
    I(A_CMP_IMM(9, 0));
    BEQ("cm_show_end");
    I(A_MOV_REG(10, 9));
    I(A_ADD_IMM(0, 9, 16));
    SWI_(OS_Write0);
    I(A_LDR(4, 9, 0));                          /* type + 1 */
    I(A_LDR(6, 9, 4));
    I(A_ADD_IMM(7, 9, 64));
    I(A_CMP_IMM(4, 2));
    BLO("cm_show_value");
    BHI("cm_show_macro");
    PRINT("(Number)");
    CALL("oc_decimal");
    B("cm_show_value");
    L("cm_show_macro");
    PRINT("(Macro)");
    L("cm_show_value");
    PRINT(" : ");
    L("cm_show_char");
    I(A_SUBS_IMM(6, 6, 1));
    BMI("cm_show_line");
    I(A_LDRB_POST(5, 7, 1));
    I(A_CMP_IMM(5, 127));                       /* control characters as |A */
    I(COND_EQ(A_MOV_IMM(5, '?')));
    BEQ("cm_show_bar");
    I(A_CMP_IMM(5, ' '));
    BHS("cm_show_plain");
    I(A_ADD_IMM(5, 5, 0x40));
    L("cm_show_bar");
    CHAR('|');
    L("cm_show_plain");
    I(A_MOV_REG(0, 5));
    SWI_(OS_WriteC);
    B("cm_show_char");
    L("cm_show_line");
    SWI_(OS_NewLine);
    B("cm_show_next");
    L("cm_show_end");
    I(A_CMP_IMM(10, 0));
    BNE("cm_exit");
    STOP(E_NOVAR);
    /* Compares the names of variables r8 and r1, in either case, for HI, HS
     * and LS.  Uses r0-r3, r12. */
    L("om_order");
    I(A_ADD_IMM(0, 8, 16));
    I(A_ADD_IMM(1, 1, 16));
    L("om_order_char");
    for (int r = 2; r < 4; r++) {
        I(A_LDRB_POST(r, r - 2, 1));
        I(A_SUB_IMM(12, r, 'a'));
        I(A_CMP_IMM(12, 26));
        I(COND_LO(A_SUB_IMM(r, r, 32)));
    }
    I(A_CMP_R(2, 3));
    I(COND_NE(A_MOV_REG(15, 14)));
    I(A_CMP_IMM(2, 0));
    BNE("om_order_char");
    RET();

    /* ---- *If <expression> Then <command> [Else <command>] ---- */

    /* Copies the line from r4 to r1 up to the word, or to its end.  Z set: the
     * word was there, and r4 is past it.  Uses r0, r2, r3, r5. */
    static const char *const word[2][5] = {
        { "om_then", "then", "om_then_char", "om_then_no", "om_then_end" },
        { "om_else", "else", "om_else_char", "om_else_no", "om_else_end" } };
    for (unsigned w = 0; w < 2; w++) {
        L(word[w][0]);
        I(A_MOV_IMM(3, ' '));                   /* the character before */
        I(A_MOV_IMM(5, 0));                     /* 1 inside quotes */
        L(word[w][2]);
        I(A_CMP_IMM(3, ' '));
        I(COND_EQ(A_CMP_IMM(5, 0)));
        for (unsigned i = 0; i < 4; i++) {
            I(COND_EQ(A_LDRB(0, 4, i)));
            I(COND_EQ(A_ORR_IMM(0, 0, 0x20)));
            I(COND_EQ(A_CMP_IMM(0, (uint8_t)word[w][1][i])));
        }
        BNE(word[w][3]);
        I(A_LDRB(0, 4, 4));
        I(A_CMP_IMM(0, ' '));
        BHI(word[w][3]);
        I(A_ADD_IMM(4, 4, 4));
        I(A_MOV_IMM(0, 0));
        I(A_STRB(0, 1, 0));
        I(A_CMP_IMM(0, 0));
        RET();
        L(word[w][3]);
        I(A_LDRB(3, 4, 0));
        I(A_CMP_IMM(3, ' '));
        BLO(word[w][4]);
        I(A_ADD_IMM(4, 4, 1));
        I(A_STRB_POST(3, 1, 1));
        I(A_CMP_IMM(3, '"'));
        I(COND_EQ(A_EOR_IMM(5, 5, 1)));
        B(word[w][2]);
        L(word[w][4]);
        I(A_MOV_IMM(0, 0));
        I(A_STRB(0, 1, 0));
        I(A_CMN_IMM(14, 0));
        RET();
    }
    L("cm_if");
    CALL("om_space");
    BLO("cm_syntax");
    I(A_MOV_REG(6, 4));                         /* the command it is in */
    I(A_MOV_IMM(2, 0));
    L("cm_if_length");
    I(A_LDRB_REG(0, 6, 2));
    I(A_CMP_IMM(0, ' '));
    I(COND_CS(A_ADD_IMM(2, 2, 1)));
    BHS("cm_if_length");
    I(A_CMP_IMM(2, 0x100));
    STOP_IF(IF_HS, E_OVERFLOW);
    OW(1, OW_COMMAND);
    CALL("om_then");
    BNE("cm_syntax");
    I(A_MOV_REG(6, 4));
    OW(4, OW_COMMAND);
    CALL("om_evaluate");
    I(A_CMP_IMM(1, 0));
    STOP_IF(IF_NE, E_EXPR);                     /* text is neither */
    I(A_MOV_REG(4, 6));
    PUSH(0x0004u);
    OW(1, OW_COMMAND);
    CALL("om_else");
    POP(0x0004u);
    BNE("cm_if_one");
    I(A_CMP_IMM(2, 0));                         /* after Else, when false */
    BNE("cm_if_run");
    OW(1, OW_COMMAND);
    L("cm_if_else");
    I(A_LDRB_POST(0, 4, 1));
    I(A_CMP_IMM(0, ' '));
    I(COND_LO(A_MOV_IMM(0, 0)));
    I(A_STRB_POST(0, 1, 1));
    BHS("cm_if_else");
    B("cm_if_run");
    L("cm_if_one");
    I(A_CMP_IMM(2, 0));
    BEQ("cm_exit");
    L("cm_if_run");                             /* OS_CLI starts again with it */
    WORK(6, W_VARS);
    I(A_LDR(13, 6, V_SP));
    OW(4, OW_COMMAND);
    I(A_STR(4, 13, 0));
    I(A_MOV_IMM(0, 2));
    POP(0x4FF0u);
    RET();

    /* ---- files of characters ---- */

    L("cm_screenload");
    I(A_MOV_IMM(6, 3));
    B("cm_screen_file");
    L("cm_screensave");
    I(A_MOV_IMM(6, 2));
    L("cm_screen_file");
    WORK(1, W_A);
    CALL("cm_arg");
    BEQ("cm_syntax");
    CALL("cm_last");
    I(A_MOV_REG(0, 6));
    WORK(2, W_A);
    I(A_MOV_IMM(3, 1));
    TRY(0x2E);
    B("cm_exit");
    L("cm_exec");
    WORK(1, W_A);
    CALL("cm_arg");
    I(A_MOV_REG(5, 2));                         /* 0: no name */
    CALL("cm_last");
    CALL("in_give_up");
    I(A_CMP_IMM(5, 0));
    BEQ("cm_exit");
    I(A_MOV_IMM(0, 0x40));
    I(A_MOV_IMM(6, OW_EXEC));
    B("cm_char_file");
    L("cm_spool");
    I(A_MOV_IMM(7, 0x80));
    B("cm_spool_go");
    L("cm_spoolon");
    I(A_MOV_IMM(7, 0xC0));
    L("cm_spool_go");
    CALL("in_close_spool");
    WORK(1, W_A);
    CALL("cm_arg");
    BEQ("cm_exit");
    CALL("cm_last");
    I(A_MOV_REG(0, 7));
    I(A_MOV_IMM(6, OW_SPOOL));
    L("cm_char_file");
    PUSH(0x0001u);
    WORK(1, W_A);
    TRY(OS_Find);
    POP(0x0080u);
    I(A_CMP_IMM(0, 0));
    STOP_IF(IF_EQ, E_NOTFOUND);
    I(A_MOV_REG(5, 0));
    I(A_CMP_IMM(7, 0xC0));                      /* *SpoolOn goes on at the end */
    BNE("cm_char_open");
    I(A_MOV_REG(1, 5));
    I(A_MOV_IMM(0, 2));
    SWI_(OS_Args);
    I(A_MOV_REG(1, 5));
    I(A_MOV_IMM(0, 1));
    SWI_(OS_Args);
    L("cm_char_open");
    OW(1, 0);
    I(A_ADD_REG(1, 1, 6));
    I(A_STR(5, 1, 0));
    B("cm_exit");

    /* *Opt [<option>[,<value>]]: 1 = describe files as they are loaded and
     * saved, 4 = what the disc does when it is started; 0 = the default. */
    L("cm_opt");
    CALL("om_space");
    I(A_MOV_IMM(5, 0));
    I(A_MOV_IMM(6, 0));
    BLO("cm_opt_go");
    CALL("om_number");
    I(A_MOV_REG(5, 0));
    CALL("om_space");
    BLO("cm_opt_go");
    CALL("om_number");
    I(A_MOV_REG(6, 0));
    CALL("cm_last");
    L("cm_opt_go");
    I(A_CMP_IMM(5, 1));
    BHI("cm_opt_disc");
    OW(1, OW_OPT1);
    I(A_STR(6, 1, 0));
    B("cm_exit");
    L("cm_opt_disc");
    I(A_CMP_IMM(5, 4));
    BNE("cm_syntax");
    I(A_CMP_IMM(6, 4));
    BHS("cm_syntax");
    I(A_MOV_IMM(0, 0x324));
    I(A_LDR(0, 0, 0));
    I(A_CMP_IMM(0, 3));
    STOP_IF(IF_NE, E_REASON);
    CALL("kc_csd");
    I(A_MOV_REG(5, 0));                         /* disc of the current dir */
    CALL("x_set_option");
    I(A_CMP_IMM(0, 0));
    STOP_IF(IF_EQ, E_WRITE);
    B("cm_exit");

    *cp = c;
    *pcp = pc;
}
#endif
