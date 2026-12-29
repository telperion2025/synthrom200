/* SPDX-License-Identifier: Apache-2.0
 * gstrans.h - OS_GSTrans and OS_EvaluateExpression.
 *
 * Written from the public RISC OS 2 descriptions only.  Included by
 * oscalls.h after commands.h, whose macros it uses with those of
 * oscalls.h.
 */
#ifndef ROM_GSTRANS_H
#define ROM_GSTRANS_H

#define GS_SPACE  0x20000000u   /* a space ends the text */
#define GS_NOCTRL 0x40000000u   /* | is an ordinary character */
#define GS_QUOTE  0x80000000u   /* so is " */
#define STACK_LOW 0x1000u       /* do not nest deeper below SVC_BASE + this */

#define EV_OPS    0x76000u      /* ROM offset: {length, priority, code, word?, text[8]} */
enum { EV_ADD = 1, EV_SUB, EV_MUL, EV_DIV, EV_MOD, EV_AND, EV_OR, EV_EOR,
       EV_SHL, EV_ASR, EV_LSR, EV_EQ, EV_NE, EV_LT, EV_GT, EV_LE, EV_GE,
       EV_LEFT, EV_RIGHT };
struct ev_op { uint8_t len, prio, code, word; char text[8]; };
/* Longer signs come before those they start with. */
static const struct ev_op ev_ops[] = {
    { 3, 5, EV_LSR, 0, ">>>" }, { 2, 5, EV_ASR, 0, ">>" }, { 2, 5, EV_SHL, 0, "<<" },
    { 2, 4, EV_GE, 0, ">=" }, { 2, 4, EV_LE, 0, "<=" }, { 2, 4, EV_NE, 0, "<>" },
    { 1, 4, EV_GT, 0, ">" }, { 1, 4, EV_LT, 0, "<" }, { 1, 4, EV_EQ, 0, "=" },
    { 1, 6, EV_ADD, 0, "+" }, { 1, 6, EV_SUB, 0, "-" },
    { 1, 7, EV_MUL, 0, "*" }, { 1, 7, EV_DIV, 0, "/" }, { 3, 7, EV_MOD, 1, "MOD" },
    { 3, 3, EV_AND, 1, "AND" }, { 2, 2, EV_OR, 1, "OR" }, { 3, 2, EV_EOR, 1, "EOR" },
    { 4, 7, EV_LEFT, 1, "LEFT" }, { 5, 7, EV_RIGHT, 1, "RIGHT" },
    { 0, 0, 0, 0, "" } };

#define IS_INT(rn) I(A_CMN_IMM(rn, 1))          /* Z set: an integer */
#define SET_INT(rd) do { I(A_MOV_IMM(rd, 0)); I(A_SUB_IMM(rd, rd, 1)); } while (0)
#define A_MVN(rd, rm) (0xE1E00000u | ((uint32_t)(rd) << 12) | (uint32_t)(rm))
#define COND(cond, op) (((op) & 0x0FFFFFFFu) | ((uint32_t)(cond) << 28))

static void emit_gstrans(rom_asm *ra, uint32_t *rom, uint32_t **cp, uint32_t *pcp)
{
    uint32_t *c = *cp, pc = *pcp;
    memcpy((uint8_t *)rom + EV_OPS, ev_ops, sizeof ev_ops);

    /* Translates the text at r4 to r5, up to r6; r8 = flags.  Returns r4 past
     * the end of the text, r5 past the output, r9 = 1 if it did not fit and
     * r0 = the character that ended it.  Keeps r6, r8, r10, r11; uses r0-r3,
     * r7, r12. */
    L("gs_trans");
    PUSH(0x4C00u);
    I(A_MOV_IMM(9, 0));
    I(A_MOV_IMM(10, 0));                        /* 1 inside quotes */
    I(A_MOV_IMM(11, 0));                        /* top bit from |! */
    L("gs_space");
    I(A_LDRB(0, 4, 0));
    I(A_CMP_IMM(0, ' '));
    I(COND_EQ(A_ADD_IMM(4, 4, 1)));
    BEQ("gs_space");
    I(A_TST_IMM(8, GS_QUOTE));
    BNE("gs_char");
    I(A_CMP_IMM(0, '"'));
    I(COND_EQ(A_MOV_IMM(10, 1)));
    I(COND_EQ(A_ADD_IMM(4, 4, 1)));
    L("gs_char");
    I(A_LDRB_POST(0, 4, 1));
    I(A_CMP_IMM(0, ' '));
    BLO("gs_end");
    BNE("gs_visible");
    I(A_CMP_IMM(10, 0));
    BNE("gs_emit");
    I(A_TST_IMM(8, GS_SPACE));
    BNE("gs_end");
    B("gs_emit");
    L("gs_visible");
    I(A_CMP_IMM(0, '"'));
    BNE("gs_not_quote");
    I(A_CMP_IMM(10, 0));
    BEQ("gs_emit");
    I(A_LDRB(0, 4, 0));                         /* "" is one " */
    I(A_CMP_IMM(0, '"'));
    I(COND_EQ(A_ADD_IMM(4, 4, 1)));
    BEQ("gs_emit");
    I(A_CMP_IMM(0, ' '));
    I(COND_EQ(A_ADD_IMM(4, 4, 1)));
    B("gs_end");
    L("gs_not_quote");
    I(A_CMP_IMM(0, '<'));
    BEQ("gs_angle");
    I(A_CMP_IMM(0, '|'));
    BNE("gs_emit");
    I(A_TST_IMM(8, GS_NOCTRL));
    BNE("gs_emit");
    I(A_LDRB_POST(0, 4, 1));
    I(A_CMP_IMM(0, ' '));
    BLO("gs_end");
    I(A_CMP_IMM(0, '!'));
    I(COND_EQ(A_MOV_IMM(11, 0x80)));
    BEQ("gs_char");
    I(A_CMP_IMM(0, '|'));
    BEQ("gs_emit");
    I(A_CMP_IMM(0, '?'));
    I(COND_EQ(A_MOV_IMM(0, 127)));
    BEQ("gs_emit");
    I(A_CMP_IMM(0, '@'));
    I(COND_CS(A_AND_IMM(0, 0, 0x1F)));
    L("gs_emit");
    I(A_ORR_REG(0, 0, 11));
    I(A_MOV_IMM(11, 0));
    I(A_CMP_R(5, 6));
    I(COND_LO(A_STRB_POST(0, 5, 1)));
    I(COND_CS(A_MOV_IMM(9, 1)));
    B("gs_char");
    L("gs_end");
    POP(0x4C00u);
    RET();
    /* <Name> or <number>; anything else is copied as it stands. */
    L("gs_angle");
    OW(1, OW_NAME);
    I(A_MOV_REG(3, 4));
    I(A_MOV_IMM(2, 0));
    L("gs_name");
    I(A_LDRB_POST(0, 3, 1));
    I(A_CMP_IMM(0, ' '));
    BLS("gs_literal");
    I(A_CMP_IMM(0, '>'));
    BEQ("gs_named");
    I(A_STRB_REG(0, 1, 2));
    I(A_ADD_IMM(2, 2, 1));
    I(A_CMP_IMM(2, 63));
    BNE("gs_name");
    L("gs_literal");
    I(A_MOV_IMM(0, '<'));
    B("gs_emit");
    L("gs_named");
    I(A_CMP_IMM(2, 0));
    BEQ("gs_literal");
    I(A_MOV_IMM(0, 0));
    I(A_STRB_REG(0, 1, 2));
    I(A_MOV_REG(4, 3));
    I(A_MOV_REG(7, 1));
    I(A_LDRB(0, 7, 0));
    I(A_CMP_IMM(0, '&'));
    I(COND_NE(A_SUB_IMM(1, 0, '0')));
    I(COND_NE(A_CMP_IMM(1, 9)));
    BHI("gs_variable");
    CALL("ev_number");
    I(A_LDRB(1, 7, 0));                         /* a name can start with a digit */
    OW(7, OW_NAME);
    I(A_CMP_IMM(1, 0));
    BNE("gs_variable");
    I(A_AND_IMM(0, 0, 0xFF));
    B("gs_emit");
    L("gs_variable");
    PUSH(0x0F40u);                              /* r6, r8-r11 */
    I(A_MOV_REG(0, 7));
    I(A_MOV_IMM(3, 0));
    CALL("oc_var_start");
    CALL("oc_var_find");
    BNE("gs_value_end");
    CALL("gs_value");
    I(A_CMP_IMM(9, 0));
    I(COND_NE(A_STR(9, 13, 8)));
    L("gs_value_end");
    POP(0x0F40u);
    B("gs_char");

    /* Appends the value of variable r8 as text to r5, up to r6; a macro is
     * translated.  r9 = 1 if it did not fit.  Keeps r4, r6, r10, r11. */
    L("gs_value");
    PUSH(0x4050u);
    I(A_MOV_IMM(9, 0));
    I(A_ADD_IMM(7, 8, 64));
    I(A_LDR(2, 8, 4));
    I(A_LDR(1, 8, 0));
    I(A_CMP_IMM(1, 3));                         /* type + 1 */
    I(COND_EQ(A_MOV_IMM(1, SVC_BASE)));
    I(COND_EQ(A_ADD_IMM(1, 1, STACK_LOW)));
    I(COND_EQ(A_CMP_R(13, 1)));
    BHI("gs_macro");
    I(A_LDR(1, 8, 0));
    I(A_CMP_IMM(1, 2));
    BNE("gs_value_byte");
    PUSH(0x0020u);
    CALL("oc_decimal");
    I(A_MOV_REG(2, 6));
    POP(0x0020u);
    I(A_LDR(6, 13, 4));
    L("gs_value_byte");
    I(A_SUBS_IMM(2, 2, 1));
    BMI("gs_value_done");
    I(A_LDRB_POST(0, 7, 1));
    I(A_CMP_R(5, 6));
    I(COND_LO(A_STRB_POST(0, 5, 1)));
    I(COND_CS(A_MOV_IMM(9, 1)));
    B("gs_value_byte");
    L("gs_macro");
    I(A_MOV_REG(4, 7));
    I(A_MOV_IMM(8, GS_QUOTE));
    CALL("gs_trans");
    L("gs_value_done");
    POP(0x4050u);
    RET();

    /* OS_GSTrans: r0 = text, r1 = buffer, r2 = size + flags -> r0 past the
     * end of the text, r2 = length, C set if it did not fit. */
    L("gs_swi");
    I(A_MOV_REG(4, 0));
    I(A_MOV_REG(5, 1));
    I(A_BIC_IMM(6, 2, 0xE0000000u));
    I(A_ADD_REG(6, 6, 1));
    I(A_AND_IMM(8, 2, 0xE0000000u));
    CALL("gs_trans");
    I(A_STR(4, 13, F_R0));
    I(A_LDR(1, 13, F_R1));
    I(A_SUB_REG(1, 5, 1));
    I(A_STR(1, 13, F_R2));
    I(A_CMP_R(5, 6));
    I(COND_LO(A_MOV_IMM(1, 13)));
    I(COND_LO(A_STRB(1, 5, 0)));
    CARRY_CLEAR();
    I(A_CMP_IMM(9, 0));
    BEQ("oc_ret");
    CARRY_SET();
    B("oc_ret");

    /* Number at r7, decimal, &hex or base_digits -> r0, r7 past it.  Uses
     * r1-r3. */
    L("ev_number");
    I(A_MOV_IMM(2, 10));
    I(A_LDRB(1, 7, 0));
    I(A_CMP_IMM(1, '&'));
    I(COND_EQ(A_MOV_IMM(2, 16)));
    I(COND_EQ(A_ADD_IMM(7, 7, 1)));
    L("ev_number_start");
    I(A_MOV_IMM(0, 0));
    L("ev_digit");
    I(A_LDRB(1, 7, 0));
    I(A_CMP_IMM(1, '_'));
    BEQ("ev_base");
    I(A_SUB_IMM(1, 1, '0'));
    I(A_CMP_IMM(1, 10));
    BLO("ev_digit_add");
    I(A_ADD_IMM(1, 1, '0'));
    I(A_BIC_IMM(1, 1, 0x20));
    I(A_SUB_IMM(1, 1, 'A' - 10));
    I(A_CMP_IMM(1, 10));
    I(COND_LO(A_MOV_REG(15, 14)));
    L("ev_digit_add");
    I(A_CMP_R(1, 2));
    I(COND_CS(A_MOV_REG(15, 14)));
    I(A_MUL(3, 0, 2));
    I(A_ADD_REG(0, 3, 1));
    I(A_ADD_IMM(7, 7, 1));
    B("ev_digit");
    L("ev_base");
    I(A_CMP_IMM(2, 10));                        /* once only */
    I(COND_EQ(A_SUB_IMM(1, 0, 2)));
    I(COND_EQ(A_CMP_IMM(1, 35)));
    I(COND_CS(A_MOV_REG(15, 14)));              /* base 2 to 36 */
    I(A_CMP_IMM(2, 10));
    I(COND_NE(A_MOV_REG(15, 14)));
    I(A_MOV_REG(2, 0));
    I(A_ADD_IMM(7, 7, 1));
    B("ev_number_start");

    /* OS_EvaluateExpression: r0 = text, r1 = buffer, r2 = its size -> r1 = 0
     * and r2 = number, or r2 = length of the string in the buffer.
     *
     * A value is r0 = number, r1 = -1; or r0 -> text, r1 = its length.
     * r4 is where the expression goes on, r9 the free room for text. */
    L("ev_swi");
    CALL("oc_frame");
    I(A_MOV_REG(4, 0));
    OW(5, OW_EXPR);
    I(A_ADD_IMM(6, 5, 255));
    I(A_MOV_IMM(8, GS_NOCTRL | GS_QUOTE));
    CALL("gs_trans");
    I(A_CMP_IMM(9, 0));
    ABORT_IF(IF_NE, E_OVERFLOW);
    I(A_MOV_IMM(0, 0));
    I(A_STRB(0, 5, 0));
    OW(4, OW_EXPR);
    OW(9, OW_ARENA);
    I(A_MOV_IMM(5, 0));
    CALL("ev_level");
    CALL("ev_space");
    I(A_CMP_IMM(2, 0));
    ABORT_IF(IF_NE, E_EXPR);
    I(A_LDR(3, 13, F_R1));
    I(A_LDR(4, 13, F_R2));
    IS_INT(1);
    I(COND_EQ(A_STR(0, 13, F_R2)));
    I(COND_EQ(A_MOV_IMM(2, 0)));
    I(COND_EQ(A_STR(2, 13, F_R1)));
    BEQ("oc_ret");
    I(A_CMP_R(1, 4));
    ABORT_IF(IF_HI, E_OVERFLOW);
    I(A_STR(1, 13, F_R2));
    L("ev_result");
    I(A_SUBS_IMM(1, 1, 1));
    BMI("oc_ret");
    I(A_LDRB_POST(2, 0, 1));
    I(A_STRB_POST(2, 3, 1));
    B("ev_result");

    /* r2 = the next character that is not a space, at r4. */
    L("ev_space");
    I(A_LDRB(2, 4, 0));
    I(A_CMP_IMM(2, ' '));
    I(COND_NE(A_MOV_REG(15, 14)));
    I(A_ADD_IMM(4, 4, 1));
    B("ev_space");

    /* Value of the expression at r4, as far as operators of priority r5 or
     * more go. */
    L("ev_level");
    PUSH(0x41E0u);
    CALL("ev_operand");
    L("ev_next");
    I(A_MOV_REG(6, 0));
    I(A_MOV_REG(7, 1));
    CALL("ev_operator");
    I(A_CMP_IMM(2, 0));
    BEQ("ev_level_end");
    I(A_CMP_R(12, 5));
    BLO("ev_level_end");
    I(A_ADD_REG(4, 4, 3));
    I(A_MOV_REG(8, 2));
    PUSH(0x0020u);
    I(A_ADD_IMM(5, 12, 1));
    CALL("ev_level");
    POP(0x0020u);
    CALL("ev_apply");
    B("ev_next");
    L("ev_level_end");
    I(A_MOV_REG(0, 6));
    I(A_MOV_REG(1, 7));
    POP(0x41E0u);
    RET();

    /* The operator at r4: r2 = code or 0, r3 = length, r12 = priority.
     * Uses r0, r1, r10, r11. */
    L("ev_operator");
    PUSH(0x4000u);
    CALL("ev_space");
    ROMADDR(10, EV_OPS);
    L("ev_try");
    I(A_LDRB(2, 10, 0));
    I(A_CMP_IMM(2, 0));
    I(COND_EQ(A_LDMIA(13, 0x8000u)));
    I(A_MOV_IMM(3, 0));
    L("ev_letter");
    I(A_LDRB_REG(0, 4, 3));
    I(A_SUB_IMM(11, 0, 'a'));
    I(A_CMP_IMM(11, 26));
    I(COND_LO(A_SUB_IMM(0, 0, 32)));
    I(A_ADD_IMM(11, 10, 4));
    I(A_LDRB_REG(1, 11, 3));
    I(A_CMP_R(3, 2));
    BEQ("ev_matched");
    I(A_CMP_R(0, 1));
    I(COND_EQ(A_ADD_IMM(3, 3, 1)));
    BEQ("ev_letter");
    L("ev_try_next");
    I(A_ADD_IMM(10, 10, 12));
    B("ev_try");
    L("ev_matched");
    I(A_LDRB(1, 10, 3));                        /* a word ends here too */
    I(A_CMP_IMM(1, 0));
    BEQ("ev_operator_got");
    I(A_SUB_IMM(1, 0, 'A'));
    I(A_CMP_IMM(1, 26));
    BLO("ev_try_next");
    L("ev_operator_got");
    I(A_LDRB(12, 10, 1));
    I(A_LDRB(2, 10, 2));
    POP(0x8000u);

    /* One operand, with the signs and functions before it. */
    L("ev_operand");
    PUSH(0x41C0u);
    CALL("ev_space");
    I(A_CMP_IMM(2, '('));
    BNE("ev_not_bracket");
    I(A_MOV_IMM(0, SVC_BASE));
    I(A_ADD_IMM(0, 0, STACK_LOW));
    I(A_CMP_R(13, 0));
    ABORT_IF(IF_LO, E_EXPR);
    I(A_ADD_IMM(4, 4, 1));
    PUSH(0x0020u);
    I(A_MOV_IMM(5, 0));
    CALL("ev_level");
    POP(0x0020u);
    CALL("ev_space");
    I(A_CMP_IMM(2, ')'));
    ABORT_IF(IF_NE, E_EXPR);
    I(A_ADD_IMM(4, 4, 1));
    B("ev_operand_end");
    L("ev_not_bracket");
    I(A_CMP_IMM(2, '"'));
    BNE("ev_not_text");
    I(A_ADD_IMM(4, 4, 1));
    I(A_MOV_REG(0, 4));
    I(A_MOV_IMM(1, 0));
    L("ev_text");
    I(A_LDRB_POST(2, 4, 1));
    I(A_CMP_IMM(2, 0));
    ABORT_IF(IF_EQ, E_EXPR);
    I(A_CMP_IMM(2, '"'));
    BEQ("ev_operand_end");
    I(A_ADD_IMM(1, 1, 1));
    B("ev_text");
    L("ev_not_text");
    I(A_CMP_IMM(2, '-'));
    I(COND_NE(A_CMP_IMM(2, '+')));
    BNE("ev_not_sign");
    I(A_MOV_REG(6, 2));
    I(A_ADD_IMM(4, 4, 1));
    CALL("ev_operand_deep");
    CALL("ev_int");
    I(A_CMP_IMM(6, '-'));
    I(COND_EQ(A_MOV_IMM(2, 0)));
    I(COND_EQ(A_SUB_REG(0, 2, 0)));
    B("ev_operand_end");
    L("ev_not_sign");
    I(A_CMP_IMM(2, '&'));
    I(COND_NE(A_SUB_IMM(0, 2, '0')));
    I(COND_NE(A_CMP_IMM(0, 9)));
    BHI("ev_word");
    I(A_MOV_REG(7, 4));
    CALL("ev_number");
    I(A_MOV_REG(4, 7));
    SET_INT(1);
    B("ev_operand_end");
    L("ev_word");
    OW(7, OW_NAME);
    I(A_MOV_IMM(6, 0));
    L("ev_word_char");
    I(A_LDRB(0, 4, 0));
    I(A_CMP_IMM(0, ' '));
    BLS("ev_word_end");
    static const char stop[] = "+-*/=<>()\"";
    for (unsigned i = 0; stop[i]; i++) {
        I(i ? COND_NE(A_CMP_IMM(0, (uint8_t)stop[i])) : A_CMP_IMM(0, (uint8_t)stop[i]));
    }
    BEQ("ev_word_end");
    I(A_STRB_REG(0, 7, 6));
    I(A_ADD_IMM(4, 4, 1));
    I(A_ADD_IMM(6, 6, 1));
    I(A_CMP_IMM(6, 63));
    BNE("ev_word_char");
    L("ev_word_end");
    I(A_MOV_IMM(0, 0));
    I(A_STRB_REG(0, 7, 6));
    I(A_CMP_IMM(6, 0));
    ABORT_IF(IF_EQ, E_EXPR);
    static const struct { const char *text, *next; } fn[] = {
        { "NOT", "ev_not_not" }, { "VAL", "ev_not_val" },
        { "STR", "ev_not_str" }, { "LEN", "ev_not_len" } };
    for (unsigned i = 0; i < 4; i++) {
        I(A_CMP_IMM(6, 3));
        for (unsigned k = 0; k < 3; k++) {
            I(COND_EQ(A_LDRB(0, 7, k)));
            I(COND_EQ(A_BIC_IMM(0, 0, 0x20)));
            I(COND_EQ(A_CMP_IMM(0, (uint8_t)fn[i].text[k])));
        }
        BNE(fn[i].next);
        CALL("ev_operand_deep");
        CALL(i < 2 ? "ev_int" : "ev_str");
        if (i == 0) I(A_MVN(0, 0));
        if (i == 3) {
            I(A_MOV_REG(0, 1));
            SET_INT(1);
        }
        B("ev_operand_end");
        L(fn[i].next);
    }
    I(A_MOV_REG(0, 7));
    I(A_MOV_IMM(3, 0));
    CALL("oc_var_start");
    CALL("oc_var_find");
    ABORT_IF(IF_NE, E_OPERAND);
    I(A_LDR(2, 8, 0));                          /* type + 1 */
    I(A_ADD_IMM(0, 8, 64));
    I(A_LDR(1, 8, 4));
    I(A_CMP_IMM(2, 2));
    I(COND_EQ(A_LDR(0, 0, 0)));
    I(COND_EQ(A_SUB_REG(1, 1, 1)));
    I(COND_EQ(A_SUB_IMM(1, 1, 1)));
    BNE("ev_variable_text");
    B("ev_operand_end");
    L("ev_variable_text");
    I(A_CMP_IMM(2, 3));
    BNE("ev_operand_end");
    PUSH(0x0060u);
    I(A_MOV_REG(5, 9));                         /* a macro: into the free room */
    PUSH(0x0200u);
    OW(6, OW_ARENA_END);
    CALL("gs_value");
    I(A_CMP_IMM(9, 0));
    ABORT_IF(IF_NE, E_OVERFLOW);
    POP(0x0001u);
    I(A_SUB_REG(1, 5, 0));
    I(A_MOV_REG(9, 5));
    POP(0x0060u);
    L("ev_operand_end");
    POP(0x41C0u);
    RET();
    L("ev_operand_deep");
    I(A_MOV_IMM(0, SVC_BASE));
    I(A_ADD_IMM(0, 0, STACK_LOW));
    I(A_CMP_R(13, 0));
    ABORT_IF(IF_LO, E_EXPR);
    B("ev_operand");

    /* Value -> number.  Text that is not a number is 0.  Uses r2, r3. */
    L("ev_int");
    IS_INT(1);
    I(COND_EQ(A_MOV_REG(15, 14)));
    PUSH(0x40C0u);
    OW(7, OW_NAME);
    I(A_CMP_IMM(1, 63));
    I(COND_CS(A_MOV_IMM(1, 63)));
    I(A_MOV_IMM(2, 0));
    I(A_STRB_REG(2, 7, 1));
    L("ev_int_copy");
    I(A_SUBS_IMM(1, 1, 1));
    BMI("ev_int_sign");
    I(A_LDRB_REG(2, 0, 1));
    I(A_STRB_REG(2, 7, 1));
    B("ev_int_copy");
    L("ev_int_sign");
    I(A_LDRB(6, 7, 0));
    I(A_CMP_IMM(6, ' '));
    I(COND_EQ(A_ADD_IMM(7, 7, 1)));
    BEQ("ev_int_sign");
    I(A_CMP_IMM(6, '-'));
    I(COND_NE(A_CMP_IMM(6, '+')));
    I(COND_EQ(A_ADD_IMM(7, 7, 1)));
    CALL("ev_number");
    I(A_CMP_IMM(6, '-'));
    I(COND_EQ(A_MOV_IMM(1, 0)));
    I(COND_EQ(A_SUB_REG(0, 1, 0)));
    SET_INT(1);
    POP(0x40C0u);
    RET();
    /* Value -> text.  Uses r2, r3. */
    L("ev_str");
    IS_INT(1);
    I(COND_NE(A_MOV_REG(15, 14)));
    PUSH(0x40F0u);
    OW(7, OW_VAL);
    I(A_STR(0, 7, 0));
    CALL("oc_decimal");
    I(A_MOV_REG(0, 7));
    I(A_MOV_REG(1, 6));
    CALL("ev_keep");
    POP(0x40F0u);
    RET();
    /* Copies the text r0, r1 to the free room -> r0, r1.  Uses r2, r3. */
    L("ev_keep");
    OW(2, OW_ARENA_END);
    I(A_SUB_REG(2, 2, 9));
    I(A_CMP_R(1, 2));
    ABORT_IF(IF_HI, E_OVERFLOW);
    I(A_MOV_IMM(2, 0));
    L("ev_keep_byte");
    I(A_CMP_R(2, 1));
    I(COND_EQ(A_MOV_REG(0, 9)));
    I(COND_EQ(A_ADD_REG(9, 9, 1)));
    I(COND_EQ(A_MOV_REG(15, 14)));
    I(A_LDRB_REG(3, 0, 2));
    I(A_STRB_REG(3, 9, 2));
    I(A_ADD_IMM(2, 2, 1));
    B("ev_keep_byte");

    /* Operator r8 on r6, r7 and r0, r1 -> r0, r1.  Uses r2, r3, r6, r7,
     * r10-r12. */
    L("ev_apply");
    PUSH(0x4000u);
    I(A_CMP_IMM(8, EV_LEFT));
    BHS("ev_part");
    IS_INT(1);
    BEQ("ev_numbers");
    IS_INT(7);
    BEQ("ev_numbers");
    I(A_CMP_IMM(8, EV_ADD));
    BNE("ev_not_join");
    /* Joins two texts. */
    PUSH(0x0003u);
    I(A_MOV_REG(0, 6));
    I(A_MOV_REG(1, 7));
    CALL("ev_keep");
    I(A_MOV_REG(6, 0));
    I(A_MOV_REG(7, 1));
    POP(0x0003u);
    CALL("ev_keep");
    I(A_ADD_REG(1, 1, 7));
    I(A_MOV_REG(0, 6));
    POP(0x8000u);
    L("ev_not_join");
    I(A_CMP_IMM(8, EV_EQ));
    BLO("ev_numbers");
    /* Compares them -> r6 = -1, 0 or 1, to be compared with 0. */
    I(A_MOV_IMM(2, 0));
    L("ev_compare");
    I(A_CMP_R(2, 7));                           /* the first one ends */
    I(COND_NE(A_CMP_R(2, 1)));
    BEQ("ev_compare_end");
    I(A_LDRB_REG(3, 6, 2));
    I(A_LDRB_REG(12, 0, 2));
    I(A_ADD_IMM(2, 2, 1));
    I(A_CMP_R(3, 12));
    BEQ("ev_compare");
    I(A_SUB_REG(6, 3, 12));
    B("ev_compared");
    L("ev_compare_end");
    I(A_SUB_REG(6, 7, 1));
    L("ev_compared");
    I(A_MOV_IMM(0, 0));
    B("ev_order");
    L("ev_numbers");
    CALL("ev_int");
    PUSH(0x0001u);
    I(A_MOV_REG(0, 6));
    I(A_MOV_REG(1, 7));
    CALL("ev_int");
    I(A_MOV_REG(6, 0));
    POP(0x0001u);
    static const struct { uint8_t code; const char *next; } simple[] = {
        { EV_ADD, "ev_n1" }, { EV_SUB, "ev_n2" }, { EV_MUL, "ev_n3" }, { EV_AND, "ev_n4" },
        { EV_OR, "ev_n5" }, { EV_EOR, "ev_n6" }, { EV_SHL, "ev_n7" }, { EV_ASR, "ev_n8" },
        { EV_LSR, "ev_n9" } };
    for (unsigned i = 0; i < sizeof simple / sizeof simple[0]; i++) {
        I(A_CMP_IMM(8, simple[i].code));
        BNE(simple[i].next);
        switch (simple[i].code) {
        case EV_ADD: I(A_ADD_REG(0, 6, 0)); break;
        case EV_SUB: I(A_SUB_REG(0, 6, 0)); break;
        case EV_MUL: I(A_MUL(0, 6, 0)); break;
        case EV_AND: I(0xE0060000u); break;     /* AND r0, r6, r0 */
        case EV_OR:  I(A_ORR_REG(0, 6, 0)); break;
        case EV_EOR: I(A_EOR_REG(0, 6, 0)); break;
        case EV_SHL: I(A_MOV_LSL_REG(0, 6, 0)); break;
        case EV_ASR: I(0xE1A00056u); break;     /* MOV r0, r6, ASR r0 */
        case EV_LSR: I(A_LSR_REG(0, 6, 0)); break;
        }
        B("ev_number_end");
        L(simple[i].next);
    }
    I(A_CMP_IMM(8, EV_EQ));
    BHS("ev_order");
    /* Division, rounded towards 0; the remainder has the sign of r6. */
    I(A_CMP_IMM(0, 0));
    ABORT_IF(IF_EQ, E_DIVZERO);
    I(A_EOR_REG(7, 6, 0));                      /* sign of the quotient */
    I(A_MOV_IMM(2, 0));
    I(COND_MI(A_SUB_REG(0, 2, 0)));
    I(A_MOV_REG(1, 0));
    I(A_CMP_IMM(6, 0));
    I(A_MOV_REG(0, 6));
    I(COND_MI(A_SUB_REG(0, 2, 6)));
    CALL("cm_div");
    I(A_MOV_IMM(2, 0));
    I(A_CMP_IMM(8, EV_MOD));
    BNE("ev_quotient");
    I(A_MOV_REG(0, 1));
    I(A_MOV_REG(7, 6));
    L("ev_quotient");
    I(A_CMP_IMM(7, 0));
    I(COND_MI(A_SUB_REG(0, 2, 0)));
    B("ev_number_end");
    L("ev_order");
    static const struct { uint8_t code, cond; const char *next; } order[] = {
        { EV_EQ, 0x0, "ev_o1" }, { EV_NE, 0x1, "ev_o2" }, { EV_LT, 0xB, "ev_o3" },
        { EV_GT, 0xC, "ev_o4" }, { EV_LE, 0xD, "ev_o5" }, { EV_GE, 0xA, "ev_o6" } };
    for (unsigned i = 0; i < 6; i++) {
        I(A_CMP_IMM(8, order[i].code));
        BNE(order[i].next);
        I(A_CMP_R(6, 0));
        I(A_MOV_IMM(0, 0));
        I(COND(order[i].cond, A_SUB_IMM(0, 0, 1)));
        B("ev_number_end");
        L(order[i].next);
    }
    L("ev_number_end");
    SET_INT(1);
    POP(0x8000u);
    /* text LEFT n, text RIGHT n */
    L("ev_part");
    CALL("ev_int");
    PUSH(0x0001u);
    I(A_MOV_REG(0, 6));
    I(A_MOV_REG(1, 7));
    CALL("ev_str");
    POP(0x0004u);
    I(A_CMP_R(2, 1));
    I(COND_CS(A_MOV_REG(2, 1)));
    I(A_CMP_IMM(8, EV_RIGHT));
    I(COND_EQ(A_ADD_REG(0, 0, 1)));
    I(COND_EQ(A_SUB_REG(0, 0, 2)));
    I(A_MOV_REG(1, 2));
    POP(0x8000u);

    *cp = c;
    *pcp = pc;
}
#endif
