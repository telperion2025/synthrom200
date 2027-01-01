/* SPDX-License-Identifier: Apache-2.0
 * start.h - starting things: command aliases, Run$Path, what to do with a
 * file of each type, applications (directories with a !Run file), and *Obey.
 *
 * Written from the public RISC OS 2 descriptions only.  Included by
 * oscalls.h after commands.h, whose macros it uses with those of
 * oscalls.h.
 *
 * *Obey keeps the file in the module area and the prompt takes its commands
 * from there, one by one, until it ends or one of them gives an error.  An
 * Obey file inside another one is done at once, before the rest.  *Obey itself
 * does the same, so that a program finds everything done.  What is left when
 * one of the commands starts a program is for the prompt, or the desktop.
 */
#ifndef ROM_START_H
#define ROM_START_H

/* A file being obeyed: the block at OW_OBEY, then its arguments and text. */
#define OB_NEXT   0u            /* the one to go on with after it */
#define OB_POS    4u
#define OB_END    8u
#define OB_VERBOSE 12u
#define OB_ARGS   16u

#define ST_DEPTH  30u           /* aliases of aliases */
#define ST_NOREST 1u            /* st_args: drop what the text does not use */

#define COPYTEXT(rd, s) do { static const char t_[] = s; \
        for (unsigned i_ = 0; i_ < sizeof t_ - 1; i_++) { \
            I(A_MOV_IMM(0, (uint8_t)t_[i_])); \
            I(A_STRB_POST(0, rd, 1)); \
        } } while (0)

static void emit_start(rom_asm *ra, uint32_t *rom, uint32_t **cp, uint32_t *pcp)
{
    uint32_t *c = *cp, pc = *pcp;

    /* ---- parameters ---- */

    /* Copies the text r4 to r3 to r5, up to r6, with %0 to %9 replaced by the
     * words at r11, %*n by those from number n on, and %% by %.  Words after
     * the last one used are added, unless r8 = ST_NOREST.  r5 = end, r9 = 1
     * if it did not fit.  Uses r0-r2, r4, r7, r10, r12. */
    L("st_args");
    PUSH(0x4000u);
    I(A_MOV_IMM(9, 0));
    I(A_MOV_IMM(10, 0));                        /* first word not used */
    L("st_args_char");
    I(A_CMP_R(4, 3));
    BHS("st_args_rest");
    I(A_LDRB_POST(0, 4, 1));
    I(A_CMP_IMM(0, '%'));
    I(COND_EQ(A_CMP_R(4, 3)));
    I(A_CMP_IMM(0, '%'));
    BNE("st_args_store");
    I(A_CMP_R(4, 3));
    BHS("st_args_store");
    I(A_LDRB(1, 4, 0));
    I(A_CMP_IMM(1, '%'));
    I(COND_EQ(A_ADD_IMM(4, 4, 1)));
    BEQ("st_args_store");
    I(A_MOV_IMM(2, 0));                         /* 1: up to the end */
    I(A_CMP_IMM(1, '*'));
    BNE("st_args_number");
    I(A_ADD_IMM(1, 4, 1));
    I(A_CMP_R(1, 3));
    BHS("st_args_store");
    I(A_LDRB(1, 4, 1));
    I(A_MOV_IMM(2, 1));
    L("st_args_number");
    I(A_SUB_IMM(1, 1, '0'));
    I(A_CMP_IMM(1, 10));
    BHS("st_args_store");
    I(A_ADD_IMM(4, 4, 1));
    I(A_ADD_REG(4, 4, 2));
    I(A_ADD_IMM(0, 1, 1));
    I(A_CMP_IMM(2, 0));
    I(COND_NE(A_MOV_IMM(0, 255)));
    I(A_CMP_R(0, 10));
    I(COND_CS(A_MOV_REG(10, 0)));
    CALL("st_word");
    L("st_args_word");
    I(A_MOV_IMM(12, 0));                        /* 1 inside quotes */
    L("st_args_copy");
    I(A_LDRB_POST(0, 7, 1));
    I(A_CMP_IMM(0, ' '));
    BLO("st_args_char");
    BNE("st_args_quote");
    I(A_CMP_IMM(2, 0));
    I(COND_EQ(A_CMP_IMM(12, 0)));
    BEQ("st_args_char");
    L("st_args_quote");
    I(A_CMP_IMM(0, '"'));
    I(COND_EQ(A_EOR_IMM(12, 12, 1)));
    I(A_CMP_R(5, 6));
    I(COND_LO(A_STRB_POST(0, 5, 1)));
    I(COND_CS(A_MOV_IMM(9, 1)));
    B("st_args_copy");
    L("st_args_store");
    I(A_CMP_R(5, 6));
    I(COND_LO(A_STRB_POST(0, 5, 1)));
    I(COND_CS(A_MOV_IMM(9, 1)));
    B("st_args_char");
    L("st_args_rest");
    I(A_TST_IMM(8, ST_NOREST));
    I(COND_NE(A_LDMIA(13, 0x8000u)));
    I(A_CMP_IMM(10, 255));
    I(COND_EQ(A_LDMIA(13, 0x8000u)));
    I(A_MOV_REG(1, 10));
    CALL("st_word");
    I(A_LDRB(0, 7, 0));
    I(A_CMP_IMM(0, ' '));
    I(COND_LO(A_LDMIA(13, 0x8000u)));
    I(A_MOV_IMM(10, 255));                      /* comes back here, and ends */
    I(A_MOV_IMM(2, 1));
    I(A_CMP_R(5, 6));
    I(A_MOV_IMM(0, ' '));
    I(COND_LO(A_STRB_POST(0, 5, 1)));
    B("st_args_word");
    /* Word number r1 at r11 -> r7.  Uses r0, r1, r12. */
    L("st_word");
    I(A_MOV_REG(7, 11));
    L("st_word_space");
    I(A_LDRB(0, 7, 0));
    I(A_CMP_IMM(0, ' '));
    I(COND_EQ(A_ADD_IMM(7, 7, 1)));
    BEQ("st_word_space");
    I(COND_LO(A_MOV_REG(15, 14)));
    I(A_SUBS_IMM(1, 1, 1));
    I(COND_MI(A_MOV_REG(15, 14)));
    I(A_MOV_IMM(12, 0));
    L("st_word_skip");
    I(A_LDRB(0, 7, 0));
    I(A_CMP_IMM(0, ' '));
    I(COND_LO(A_MOV_REG(15, 14)));
    I(COND_EQ(A_CMP_IMM(12, 0)));
    BEQ("st_word_space");
    I(A_CMP_IMM(0, '"'));
    I(COND_EQ(A_EOR_IMM(12, 12, 1)));
    I(A_ADD_IMM(7, 7, 1));
    B("st_word_skip");

    /* OS_SubstituteArgs: r0 = words (bit 31: add no more than is asked for),
     * r1 = buffer, r2 = size, r3 = text, r4 = its length -> r2 = length with
     * the 0 at the end. */
    L("st_swi");
    I(A_LDR(7, 13, F_R4));
    I(A_LSR_IMM(8, 0, 31));
    I(A_BIC_IMM(11, 0, 0x80000000u));
    I(A_MOV_REG(5, 1));
    I(A_CMP_IMM(2, 0));
    FAIL_IF(IF_EQ, E_OVERFLOW);
    I(A_ADD_REG(6, 1, 2));
    I(A_SUB_IMM(6, 6, 1));
    I(A_MOV_REG(4, 3));
    I(A_ADD_REG(3, 3, 7));
    CALL("st_args");
    I(A_MOV_IMM(0, 0));
    I(A_STRB_POST(0, 5, 1));
    I(A_LDR(1, 13, F_R1));
    I(A_SUB_REG(5, 5, 1));
    I(A_STR(5, 13, F_R2));
    I(A_CMP_IMM(9, 0));
    FAIL_IF(IF_NE, E_OVERFLOW);
    B("oc_ret");

    /* ---- aliases ---- */

    /* OS_CLI begins with a new command.  Keeps r0-r4. */
    L("st_begin");
    OW(12, 0);
    I(A_MOV_IMM(11, 0));
    I(A_STR(11, 12, OW_DEPTH));
    RET();
    /* The text at OW_RESULT, up to r5, with the words at r11 becomes the
     * command: r4 = that, r0 = 2.  r0 = 1: too long or too many, an error.
     * Uses r0-r12. */
    L("st_command");
    PUSH(0x4000u);
    OW(4, OW_RESULT);
    I(A_MOV_REG(3, 5));
    OW(5, OW_EXPR);
    I(A_ADD_IMM(6, 5, 255));
    I(A_MOV_IMM(8, 0));
    CALL("st_args");
    OW(4, OW_EXPR);
    OW(1, OW_COMMAND);
    L("st_command_copy");
    I(A_CMP_R(4, 5));
    I(A_MOV_IMM(0, 0));
    I(COND_LO(A_LDRB_POST(0, 4, 1)));
    I(A_STRB_POST(0, 1, 1));
    BLO("st_command_copy");
    OW(12, 0);
    I(A_LDR(0, 12, OW_DEPTH));
    I(A_ADD_IMM(0, 0, 1));
    I(A_STR(0, 12, OW_DEPTH));
    I(A_CMP_IMM(0, ST_DEPTH));
    I(A_MOV_IMM(12, E_DEPTH));
    BHI("st_raise");
    I(A_CMP_IMM(9, 0));
    I(A_MOV_IMM(12, E_OVERFLOW));
    BNE("st_raise");
    OW(0, OW_COMMAND);
    CALL("kc_alias_lines");                     /* does all but the last line */
    OW(4, OW_COMMAND);
    I(A_CMP_IMM(0, 0));
    I(A_MOV_IMM(0, 2));
    I(COND_NE(A_MOV_IMM(0, 1)));
    POP(0x8000u);
    /* Raises error r12, returns r0 = 1 to the address on the stack. */
    L("st_raise");
    CALL("x_raise_number");
    I(A_MOV_IMM(0, 1));
    POP(0x8000u);

    /* r4 = command.  If there is a variable Alias$<command>, r0 = 2 and r4 =
     * what it stands for (or r0 = 1, an error).  If not, r0 = 0; a % before
     * the command says not to look, and is skipped. */
    L("st_alias");
    PUSH(0x4000u);
    I(A_LDRB(0, 4, 0));
    I(A_CMP_IMM(0, '%'));
    I(COND_EQ(A_ADD_IMM(4, 4, 1)));
    BEQ("st_alias_no");
    OW(1, OW_NAME);
    COPYTEXT(1, "Alias$");
    I(A_MOV_IMM(2, 0));
    L("st_alias_name");
    I(A_LDRB_REG(0, 4, 2));
    I(A_CMP_IMM(0, ' '));
    BLS("st_alias_look");
    I(A_CMP_IMM(0, '*'));                       /* no wildcards */
    I(COND_NE(A_CMP_IMM(0, '#')));
    BEQ("st_alias_no");
    I(A_STRB_REG(0, 1, 2));
    I(A_ADD_IMM(2, 2, 1));
    I(A_CMP_IMM(2, 40));
    BNE("st_alias_name");
    L("st_alias_no");
    I(A_MOV_IMM(0, 0));
    POP(0x8000u);
    L("st_alias_look");
    I(A_CMP_IMM(2, 0));
    BEQ("st_alias_no");
    I(A_MOV_IMM(0, 0));
    I(A_STRB_REG(0, 1, 2));
    PUSH(0x0004u);
    CALL("st_variable");
    POP(0x0004u);
    BNE("st_alias_no");
    I(A_ADD_REG(11, 4, 2));
    CALL("st_command");
    POP(0x8000u);
    /* Value of the variable OW_NAME -> OW_RESULT up to r5, ended by 0.  Z
     * clear: there is none.  Keeps r4, r10. */
    L("st_variable");
    PUSH(0x4000u);
    OW(0, OW_NAME);
    I(A_MOV_IMM(3, 0));
    CALL("oc_var_start");
    CALL("oc_var_find");
    BNE("st_variable_end");
    OW(5, OW_RESULT);
    I(A_ADD_IMM(6, 5, 255));
    CALL("gs_value");
    I(A_MOV_IMM(0, 0));
    I(A_STRB(0, 5, 0));
    I(A_CMP_R(0, 0));
    L("st_variable_end");
    POP(0x8000u);

    /* ---- running a file ---- */

    /* Reached from OS_CLI, inside its frame: r4 = name, ended by 0; the whole
     * line is at R2_ENVSTR.  r11 = 1 if it was *Run.  Goes on to run_load
     * for a program, with r5 = sector, r6 = length, r8 = catalogue entry. */
    L("st_run");
    OW(12, 0);
    I(A_STR(11, 12, OW_EXPLICIT));
    I(A_MOV_REG(1, 4));                         /* a name with a place in it? */
    L("st_run_place");
    I(A_LDRB_POST(0, 1, 1));
    I(A_CMP_IMM(0, ':'));
    BEQ("st_run_colon");
    I(A_CMP_IMM(0, 0));
    BNE("st_run_place");
    I(A_LDRB(0, 4, 0));
    static const char place[] = "$&@^%\\-";
    for (unsigned i = 0; i < sizeof place - 1; i++)
        I(i ? COND_NE(A_CMP_IMM(0, (uint8_t)place[i])) : A_CMP_IMM(0, (uint8_t)place[i]));
    BEQ("st_run_here");
    OW(1, OW_NAME);
    COPYTEXT(1, "Run$Path");
    I(A_MOV_IMM(0, 0));
    I(A_STRB(0, 1, 0));
    CALL("st_variable");
    OW(10, OW_RESULT);
    BEQ("st_run_try");
    I(A_MOV_REG(1, 10));
    COPYTEXT(1, ",%.");                         /* here, then the library */
    I(A_MOV_IMM(0, 0));
    I(A_STRB(0, 1, 0));
    B("st_run_try");
    /* "Lib:Name": Lib$Path says in which places, if there is one. */
    L("st_run_colon");
    I(A_SUB_REG(2, 1, 4));
    I(A_CMP_IMM(2, 50));
    BHS("st_run_here");
    I(A_MOV_REG(10, 1));
    I(A_MOV_REG(2, 4));
    OW(1, OW_NAME);
    L("st_run_lib");
    I(A_LDRB_POST(0, 2, 1));
    I(A_CMP_IMM(0, ':'));
    I(COND_NE(A_STRB_POST(0, 1, 1)));
    BNE("st_run_lib");
    COPYTEXT(1, "$Path");
    I(A_MOV_IMM(0, 0));
    I(A_STRB(0, 1, 0));
    CALL("st_variable");
    I(COND_EQ(A_MOV_REG(4, 10)));
    OW(10, OW_RESULT);
    BEQ("st_run_try");
    L("st_run_here");
    I(A_MOV_IMM(10, 0));
    /* The place at r10 and the name at r4 make W_B. */
    L("st_run_try");
    WORK(1, W_B);
    I(A_MOV_REG(3, 1));
    I(A_CMP_IMM(10, 0));
    BEQ("st_run_name");
    L("st_run_prefix");
    I(A_LDRB_POST(0, 10, 1));
    I(A_CMP_IMM(0, ','));
    BEQ("st_run_name");
    I(A_CMP_IMM(0, 0));
    I(COND_EQ(A_MOV_IMM(10, 0)));               /* the last one */
    BEQ("st_run_name");
    I(A_CMP_IMM(0, ' '));
    BEQ("st_run_prefix");
    I(A_STRB_POST(0, 1, 1));
    I(A_SUB_REG(0, 1, 3));
    I(A_CMP_IMM(0, CM_PATHMAX - 40));
    BLO("st_run_prefix");
    B("st_run_next");
    L("st_run_name");
    I(A_MOV_REG(2, 4));
    L("st_run_letter");
    I(A_LDRB_POST(0, 2, 1));
    I(A_STRB_POST(0, 1, 1));
    I(A_SUB_REG(12, 1, 3));
    I(A_CMP_IMM(12, CM_PATHMAX - 5));
    BHS("st_run_next");
    I(A_CMP_IMM(0, 0));
    BNE("st_run_letter");
    CALL("st_run_look");
    BEQ("st_run_next");
    I(A_CMP_IMM(9, 1));
    BEQ("st_run_found");
    /* A directory: an application, if its name begins with "!". */
    WORK(1, W_B);
    I(A_MOV_REG(2, 1));
    L("st_run_leaf");
    I(A_LDRB_POST(0, 1, 1));
    I(A_CMP_IMM(0, '.'));
    I(COND_NE(A_CMP_IMM(0, ':')));
    I(COND_EQ(A_MOV_REG(2, 1)));
    I(A_CMP_IMM(0, 0));
    BNE("st_run_leaf");
    I(A_LDRB(0, 2, 0));
    I(A_CMP_IMM(0, '!'));
    BNE("st_run_next");
    I(A_SUB_IMM(1, 1, 1));
    COPYTEXT(1, ".!Run");
    I(A_MOV_IMM(0, 0));
    I(A_STRB(0, 1, 0));
    CALL("st_run_look");
    BEQ("st_run_next");
    I(A_CMP_IMM(9, 1));
    BEQ("st_run_found");
    L("st_run_next");
    /* Without a readable disc the other places are not there either, and
     * waiting for the drive again would only take longer. */
    DINFO(0, DI_VALID);
    I(A_CMN_IMM(5, 1));                         /* it was not on a disc */
    I(COND_EQ(A_MOV_IMM(0, 1)));
    I(A_CMP_IMM(0, 0));
    I(COND_NE(A_CMP_IMM(10, 0)));
    BNE("st_run_try");
    OW(12, 0);
    I(A_LDR(11, 12, OW_EXPLICIT));
    B("run_none");
    /* As oc_resolve, for W_B; in a filing system of a module, r5 and r11 are ~0
     * and r8 is no more than what a directory has there. */
    L("st_run_look");
    PUSH(0x4410u);
    WORK(0, W_B);
    WORK(1, W_BUF);
    CALL("kc_fs_look");
    I(A_CMP_IMM(0, 0));
    BEQ("st_run_disc");
    I(A_MOV_IMM(5, 0));
    I(A_SUB_IMM(5, 5, 1));
    I(A_MOV_REG(11, 5));
    WORK(8, W_BUF);
    I(A_LDR(6, 8, 28));
    I(A_SUBS_IMM(9, 0, 1));
    POP(0x8410u);
    L("st_run_disc");
    WORK(1, W_B);
    CALL("oc_resolve");
    POP(0x8410u);
    /* What to do depends on the type. */
    L("st_run_found");
    I(A_LDRB(0, 8, 13));                        /* &FFFtttdd: typed */
    I(A_CMP_IMM(0, 0xFF));
    I(A_LDRB(1, 8, 12));
    I(COND_EQ(A_CMP_IMM(1, 0xF0)));
    BLO("run_load");
    I(A_AND_IMM(1, 1, 15));
    I(A_LDRB(0, 8, 11));
    I(A_ORR_REG_LSL(7, 0, 1, 8));
    I(A_MOV_IMM(0, 0xF00));
    I(A_ORR_IMM(0, 0, 0xF8));
    I(A_CMP_R(7, 0));
    BEQ("run_load");
    CALL("st_action");
    I(A_CMP_IMM(0, 2));
    BEQ("cli_again");
    BHI("run_type");
    B("x_done");

    /* The file of type r7 at entry r8, in the directory at sector r11, is run
     * by the command Alias$@RunType_<type>, with its whole name as %0.
     * r0 = 2: r4 = the command; 1: there was an error; 3: no such action. */
    L("st_action");
    PUSH(0x4FF0u);
    CALL("st_leave");
    OW(4, OW_ARENA);
    PUSH(0x0180u);
    CALL("st_path");
    POP(0x0180u);
    I(A_MOV_IMM(0, R2_ENVSTR));                 /* and what came after it */
    L("st_action_word");
    I(A_LDRB(1, 0, 0));
    I(A_CMP_IMM(1, ' '));
    I(COND_HI(A_ADD_IMM(0, 0, 1)));
    BHI("st_action_word");
    I(A_ADD_IMM(2, 4, 255));
    I(A_ADD_IMM(2, 2, 100));
    L("st_action_rest");
    I(A_LDRB_POST(1, 0, 1));
    I(A_CMP_R(4, 2));
    I(COND_CS(A_MOV_IMM(1, 0)));
    I(A_STRB_POST(1, 4, 1));
    I(A_CMP_IMM(1, 0));
    BNE("st_action_rest");
    OW(1, OW_NAME);
    COPYTEXT(1, "Alias$@RunType_");
    for (int sh = 8; sh >= 0; sh -= 4) {
        I(sh ? A_LSR_IMM(0, 7, (unsigned)sh) : A_MOV_REG(0, 7));
        I(A_AND_IMM(0, 0, 15));
        I(A_CMP_IMM(0, 10));
        I(COND_CS(A_ADD_IMM(0, 0, 7)));
        I(A_ADD_IMM(0, 0, '0'));
        I(A_STRB_POST(0, 1, 1));
    }
    I(A_MOV_IMM(0, 0));
    I(A_STRB(0, 1, 0));
    PUSH(0x0080u);
    CALL("st_variable");
    POP(0x0080u);
    BEQ("st_action_do");
    /* None: these are there from the start. */
    static const struct { uint8_t type; const char *label, *text; } start[] = {
        { 0xEB, "st_type_obey", "Obey %*0" },
        { 0xEA, "st_type_desktop", "Desktop -File %0" },
        { 0xED, "st_type_palette", "WimpPalette %0" },
        { 0xF7, "st_type_font", "Print %*0" },  /* characters, as VDU codes */
        { 0xFA, "st_type_module", "RMRun %*0" },
        { 0xFB, "st_type_basic", "BASIC -quit \"%0\" %*1" },
        { 0xFE, "st_type_exec", "Exec %*0" },
        { 0xFF, "st_type_text", "Type %*0" } };
    I(A_SUB_IMM(7, 7, 0xF00));
    for (unsigned i = 0; i < sizeof start / sizeof start[0]; i++) {
        I(A_CMP_IMM(7, start[i].type));
        BNE(start[i].label);
        OW(5, OW_RESULT);
        for (const char *t = start[i].text; *t; t++) {
            I(A_MOV_IMM(0, (uint8_t)*t));
            I(A_STRB_POST(0, 5, 1));
        }
        B("st_action_do");
        L(start[i].label);
    }
    I(A_CMP_IMM(7, 0xFC));                      /* it is not a command's work */
    I(A_MOV_IMM(0, 3));
    I(COND_NE(A_LDMIA(13, 0x8FF0u)));
    OW(0, OW_ARENA);
    CALL("kc_transient");
    I(A_CMP_IMM(0, 0));
    BEQ("st_action_end");
    CALL("md_raise");
    I(A_MOV_IMM(0, 1));
    L("st_action_end");
    POP(0x8FF0u);
    L("st_action_do");
    OW(11, OW_ARENA);
    CALL("st_command");
    I(A_ADD_IMM(13, 13, 4));                    /* r4 is the command */
    POP(0x8FE0u);

    /* The commands' ways out, cm_exit and cm_fail, lead to the caller of the
     * one that has just stacked r4-r11 and r14.  Uses r0, r1. */
    L("st_leave");
    WORK(0, W_VARS);
    I(A_MOV_IMM(1, 0));
    I(A_STR(1, 0, V_HANDLE));
    I(A_STR(1, 0, V_HANDLE2));
    I(A_STR(13, 0, V_SP));
    RET();

    /* Writes the whole name of catalogue entry r8 in the directory at sector
     * r11 to r4, which moves on; r8 = 0: of the directory only.  Uses r0-r11. */
    L("st_path");
    PUSH(0x4000u);
    I(A_CMN_IMM(11, 1));                        /* st_run_look's name */
    BNE("st_path_entry");
    WORK(0, W_B);
    I(A_MOV_REG(1, 4));
    I(A_MOV_IMM(2, 0));
    CALL("kc_fs_whole");
    I(A_MOV_REG(4, 0));
    POP(0x8000u);
    L("st_path_entry");
    I(A_SUB_IMM(13, 13, 12));                   /* its name */
    I(A_MOV_REG(2, 13));
    I(A_CMP_IMM(8, 0));
    BEQ("st_path_leaf");
    I(A_MOV_IMM(1, 0));
    L("st_path_letter");
    I(A_LDRB_REG(0, 8, 1));
    I(A_AND_IMM(0, 0, 0x7F));
    I(A_CMP_IMM(0, ' '));
    BLS("st_path_leaf");
    I(A_STRB_POST(0, 2, 1));
    I(A_ADD_IMM(1, 1, 1));
    I(A_CMP_IMM(1, 10));
    BNE("st_path_letter");
    L("st_path_leaf");
    I(A_MOV_IMM(0, 0));
    I(A_STRB(0, 2, 0));
    I(A_LSR_IMM(0, 11, 29));
    I(A_CMP_IMM(0, 7));
    BEQ("st_path_ram");
    I(A_CMP_IMM(0, 6));
    BNE("st_path_adfs");
    I(A_MOV_IMM(1, OC_CREATED));
    I(A_ADD_IMM(1, 1, OC_CREATED_NAME));
    L("st_path_created");
    I(A_LDRB_POST(0, 1, 1));
    I(A_CMP_IMM(0, 0));
    BEQ("st_path_disc");
    I(A_STRB_POST(0, 4, 1));
    B("st_path_created");
    L("st_path_adfs");
    COPYTEXT(4, "ADFS::");
    B("st_path_disc");
    L("st_path_ram");
    COPYTEXT(4, "RAM::");
    L("st_path_disc");
    PUSH(0x0810u);
    I(A_MOV_REG(5, 11));
    CALL("cm_disctext");
    POP(0x0810u);
    OW(1, OW_DISC);
    CALL("st_path_add");
    COPYTEXT(4, ".$");
    PUSH(0x0010u);
    I(A_MOV_REG(5, 11));
    CALL("cm_dirwalk");
    POP(0x0010u);
    I(A_MOV_REG(1, 10));
    CALL("st_path_add");
    I(A_LDRB(0, 13, 0));
    I(A_CMP_IMM(0, 0));
    BEQ("st_path_end");
    I(A_MOV_IMM(0, '.'));
    I(A_STRB_POST(0, 4, 1));
    I(A_MOV_REG(1, 13));
    CALL("st_path_add");
    L("st_path_end");
    I(A_MOV_IMM(0, 0));
    I(A_STRB(0, 4, 0));
    I(A_ADD_IMM(13, 13, 12));
    POP(0x8000u);
    L("st_path_add");
    I(A_LDRB_POST(0, 1, 1));
    I(A_CMP_IMM(0, 0));
    I(COND_NE(A_STRB_POST(0, 4, 1)));
    BNE("st_path_add");
    RET();

    /* ---- *Obey [-v] [-c] <file> [<words>] ---- */

    L("cm_obey");
    I(A_MOV_IMM(10, 0));
    L("cm_obey_option");
    CALL("om_space");
    I(A_CMP_IMM(0, '-'));
    BNE("cm_obey_file");
    I(A_LDRB(0, 4, 1));
    I(A_ORR_IMM(0, 0, 0x20));
    I(A_CMP_IMM(0, 'v'));
    I(COND_EQ(A_MOV_IMM(10, 1)));
    I(COND_NE(A_CMP_IMM(0, 'c')));              /* it is always kept */
    BNE("cm_syntax");
    I(A_LDRB(0, 4, 2));
    I(A_CMP_IMM(0, ' '));
    BNE("cm_syntax");
    I(A_ADD_IMM(4, 4, 2));
    B("cm_obey_option");
    L("cm_obey_file");
    CALL("cm_first");
    I(A_MOV_REG(7, 4));
    I(A_MOV_IMM(0, 5));
    WORK(1, W_A);
    TRY(OS_File);
    I(A_CMP_IMM(0, 1));
    STOP_IF(IF_LO, E_NOTFOUND);
    STOP_IF(IF_HI, E_ISDIR);
    I(A_MOV_REG(9, 4));                         /* length */
    I(A_MOV_IMM(8, 0));
    L("cm_obey_words");
    I(A_LDRB_REG(0, 7, 8));
    I(A_ADD_IMM(8, 8, 1));
    I(A_CMP_IMM(0, ' '));
    BHS("cm_obey_words");
    I(A_CMP_IMM(9, 0x20000));
    STOP_IF(IF_HS, E_RMA);
    I(A_ADD_REG(3, 8, 9));
    I(A_ADD_IMM(3, 3, OB_ARGS));
    I(A_MOV_IMM(0, 6));
    TRY(OS_Module);
    I(A_MOV_REG(6, 2));
    I(A_MOV_IMM(0, KERNEL_BLOCK));
    I(A_SUB_IMM(1, 6, 8));
    I(A_STR(0, 1, 0));
    I(A_STR(10, 6, OB_VERBOSE));
    I(A_ADD_IMM(1, 6, OB_ARGS));
    L("cm_obey_args");
    I(A_LDRB_POST(0, 7, 1));
    I(A_CMP_IMM(0, ' '));
    I(COND_LO(A_MOV_IMM(0, 0)));
    I(A_STRB_POST(0, 1, 1));
    BHS("cm_obey_args");
    I(A_STR(1, 6, OB_POS));
    I(A_ADD_REG(0, 1, 9));
    I(A_STR(0, 6, OB_END));
    I(A_MOV_REG(2, 1));
    I(A_MOV_IMM(3, 0));
    I(A_MOV_IMM(0, 0xFF));
    WORK(1, W_A);
    I(A_CMP_IMM(9, 0));
    I(COND_NE(A_SWI(OS_File | OS_X)));
    BVS("cm_obey_free");
    /* Obey$Dir is where the file is. */
    PUSH(0x0040u);
    WORK(0, W_A);
    OW(1, OW_ARENA);
    I(A_MOV_IMM(2, 1));
    CALL("kc_fs_whole");
    I(A_MOV_REG(4, 0));
    I(A_CMP_IMM(0, 0));
    BNE("cm_obey_where");
    WORK(1, W_A);
    CALL("oc_resolve");
    OW(4, OW_ARENA);
    I(A_MOV_IMM(8, 0));
    CALL("st_path");
    L("cm_obey_where");
    OW(1, OW_ARENA);
    I(A_SUB_REG(2, 4, 1));
    OW(5, OW_NAME);
    I(A_MOV_REG(3, 5));
    COPYTEXT(3, "Obey$Dir");
    I(A_MOV_IMM(0, 0));
    I(A_STRB(0, 3, 0));
    I(A_MOV_REG(0, 5));
    I(A_MOV_IMM(3, 0));
    I(A_MOV_IMM(4, 4));
    SWI_(OS_SetVarVal);
    POP(0x0040u);
    BVS("cm_obey_free");
    OW(1, 0);
    I(A_LDR(0, 1, OW_OBEY));
    I(A_STR(0, 6, OB_NEXT));
    I(A_STR(6, 1, OW_OBEY));
    I(A_MOV_IMM(0, SVC_BASE));                  /* too deep: do it later */
    I(A_SUB_REG(0, 13, 0));
    I(A_CMP_IMM(0, 0xC00));
    BLO("cm_exit");
    I(A_SUB_IMM(13, 13, 256));
    L("cm_obey_next");
    OW(7, 0);
    I(A_LDR(7, 7, OW_OBEY));
    I(A_CMP_IMM(7, 0));
    BEQ("cm_obey_done");
    I(A_LDR(0, 7, OB_POS));
    I(A_LDR(1, 7, OB_END));
    I(A_CMP_R(0, 1));
    BLO("cm_obey_line");
    CALL("ob_drop");
    I(A_CMP_R(7, 6));
    BNE("cm_obey_next");
    L("cm_obey_done");
    I(A_ADD_IMM(13, 13, 256));
    CALL("st_leave");                           /* it was for other commands */
    B("cm_exit");
    L("cm_obey_line");
    I(A_MOV_IMM(0, 0xFF));
    I(A_MOV_REG(1, 13));
    I(A_MOV_IMM(2, 0));
    I(A_MOV_IMM(3, 0xEB));
    SWI_(OS_Word);
    BVS("cm_obey_error");
    I(A_CMP_IMM(2, 1));
    BLO("cm_obey_done");
    BHI("cm_obey_escape");
    I(A_MOV_REG(0, 13));
    SWI_(OS_CLI);
    TO(0x7A000000u, "cm_obey_next");            /* BVC */
    L("cm_obey_error");
    I(A_MOV_IMM(0, 0xFF));
    I(A_MOV_IMM(2, 1));                         /* no more commands */
    I(A_MOV_IMM(3, 0xEB));
    SWI_(OS_Word);
    B("cm_obey_done");
    L("cm_obey_escape");
    I(A_MOV_IMM(0, 126));
    SWI_(OS_Byte);
    I(A_ADD_IMM(13, 13, 256));
    CALL("st_leave");
    STOP(E_ESCAPE);
    L("cm_obey_free");
    I(A_MOV_REG(2, 6));
    I(A_MOV_IMM(0, 7));
    SWI_(OS_Module);
    B("cm_exit");

    /* The prompt asks for the next command (OS_Word 255; there is no such
     * call for programs).  r1 = buffer of 256, r2 = 0 -> r2 = 1 if there is
     * one, 0 if not, 2 if the user pressed Escape.  r2 = 1: no more of them.
     * r3 = &EB while a program runs. */
    L("ob_word");
    I(A_CMP_IMM(2, 0));
    BNE("ob_forget");
    I(A_STR(2, 13, F_R2));
    CALL("iq_keys");
    CALL("iq_added");
    L("ob_again");
    OW(4, 0);
    I(A_LDR(7, 4, OW_OBEY));
    I(A_CMP_IMM(7, 0));
    BEQ("ob_none");
    I(A_MOV_IMM(0, 0x16C0));
    I(A_LDRB(0, 0, 0));
    I(A_TST_IMM(0, 1));
    I(COND_NE(A_MOV_IMM(0, 2)));
    I(COND_NE(A_STR(0, 13, F_R2)));
    BNE("ob_forget");
    I(A_LDR(4, 7, OB_POS));
    I(A_LDR(2, 7, OB_END));
    I(A_CMP_R(4, 2));
    BLO("ob_line");
    CALL("ob_drop");
    B("ob_again");
    L("ob_line");
    PUSH(0x0014u);
    I(A_MOV_REG(0, 7));
    CALL("kc_obey_line");
    POP(0x0014u);
    I(A_MOV_REG(3, 4));
    L("ob_line_char");
    I(A_LDRB(0, 3, 0));
    I(A_CMP_IMM(0, 10));
    I(COND_NE(A_CMP_IMM(0, 13)));
    BEQ("ob_line_end");
    I(A_ADD_IMM(3, 3, 1));
    I(A_CMP_R(3, 2));
    BLO("ob_line_char");
    L("ob_line_end");
    I(A_ADD_IMM(0, 3, 1));
    I(A_STR(0, 7, OB_POS));
    PUSH(0x0080u);
    I(A_ADD_IMM(11, 7, OB_ARGS));
    I(A_LDR(5, 13, F_R1 + 4));
    I(A_ADD_IMM(6, 5, 255));
    I(A_MOV_IMM(8, ST_NOREST));
    CALL("st_args");
    POP(0x0080u);
    I(A_MOV_IMM(0, 0));
    I(A_STRB(0, 5, 0));
    I(A_CMP_IMM(9, 0));
    FAIL_IF(IF_NE, E_OVERFLOW);
    I(A_LDR(0, 7, OB_VERBOSE));
    I(A_CMP_IMM(0, 0));
    BEQ("ob_line_ready");
    I(A_LDR(0, 13, F_R1));
    SWI_(OS_Write0);
    SWI_(OS_NewLine);
    L("ob_line_ready");
    I(A_MOV_IMM(0, 1));
    I(A_STR(0, 13, F_R2));
    B("oc_ret");
    L("ob_none");                               /* the first after a reset */
    I(A_LDR(0, 13, F_R1));
    CALL("kc_boot");
    I(A_CMP_IMM(0, 3));                         /* a hard reset, with Ctrl */
    I(COND_EQ(A_MOV_IMM(3, 4)));
    BEQ("iq_reset");
    I(A_STR(0, 13, F_R2));
    B("oc_ret");
    L("ob_forget");
    CALL("ob_clear");
    B("oc_ret");
    /* No more commands, after an error.  Keeps all but r0-r2, r12. */
    L("ob_clear");
    PUSH(0x4080u);
    L("ob_clear_next");
    OW(7, 0);
    I(A_LDR(7, 7, OW_OBEY));
    I(A_CMP_IMM(7, 0));
    I(COND_EQ(A_LDMIA(13, 0x8080u)));
    CALL("ob_drop");
    B("ob_clear_next");
    /* Frees the file r7, the first one. */
    L("ob_drop");
    PUSH(0x4000u);
    I(A_MOV_REG(0, 7));
    CALL("kc_obey_end");
    OW(1, 0);
    I(A_LDR(0, 7, OB_NEXT));
    I(A_STR(0, 1, OW_OBEY));
    I(A_MOV_REG(2, 7));
    I(A_MOV_IMM(0, 7));
    SWI_(OS_Module);
    POP(0x8000u);

    *cp = c;
    *pcp = pc;
}
#endif
