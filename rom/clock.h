/* SPDX-License-Identifier: Apache-2.0
 * clock.h - the battery-backed clock, and OS_Word 1-4, 14 and 15.
 *
 * Written from the public RISC OS 2 descriptions and the PCF8583 data sheet
 * only.  Included by mksynthrom.c after commands.h, whose macros it uses
 * with those of oscalls.h.
 *
 * The clock chip is read once, when the prompt starts.  From then on the time
 * is the word at CK_BASE plus the ticks of timer 0.  The chip counts years
 * modulo 4 only; the year itself is in the CMOS RAM.
 */
#ifndef ROM_CLOCK_H
#define ROM_CLOCK_H

#define CK_BASE   0xC00u    /* time at tick 0: 5 bytes, centiseconds since 1900 */
#define CK_CHIP   0xA0u     /* I2C address */
#define CK_YEAR   0xC0u     /* chip address of the year, then the century */
#define CK_DAYS   (CM_MONTHS + 0x30u)   /* ROM offset: weekdays, 4 bytes each */

#define A_SUBS_REG(rd, rn, rm) (A_SUB_REG(rd, rn, rm) | 0x00100000u)
#define A_SBC_IMM0(rd, rn)     (0xE2C00000u | ((uint32_t)(rn) << 16) | ((uint32_t)(rd) << 12))
#define A_ADC_REG(rd, rn, rm)  (0xE0A00000u | ((uint32_t)(rn) << 16) | \
                                ((uint32_t)(rd) << 12) | (uint32_t)(rm))
#define A_SBC_REG(rd, rn, rm)  (0xE0C00000u | ((uint32_t)(rn) << 16) | \
                                ((uint32_t)(rd) << 12) | (uint32_t)(rm))

static void emit_clock(rom_asm *ra, uint32_t *rom, uint32_t **cp, uint32_t *pcp)
{
    uint32_t *c = *cp, pc = *pcp;
    static const char days[7][4] = { "Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat" };
    memcpy((uint8_t *)rom + CK_DAYS, days, sizeof days);

    /* ---- I2C, through bits 0 (data) and 1 (clock) of the IOC control
     * register.  r12 = IOC. ---- */

    /* Sets the two lines to the bits of r0 and waits 5 us or more.  Uses r0. */
    L("ck_lines");
    I(A_ORR_IMM(0, 0, 0xFC));
    I(A_STRB(0, 12, 0));
    I(A_MOV_IMM(0, 12));
    L("ck_wait");
    I(A_SUBS_IMM(0, 0, 1));
    BNE("ck_wait");
    RET();
#define LINES(v) do { I(A_MOV_IMM(0, v)); CALL("ck_lines"); } while (0)
    /* Start: data falls while the clock is high. */
    L("ck_start");
    PUSH(0x4000u);
    LINES(1);
    LINES(3);
    LINES(2);
    LINES(0);
    POP(0x8000u);
    L("ck_stop");
    PUSH(0x4000u);
    LINES(0);
    LINES(2);
    LINES(3);
    POP(0x8000u);
    /* Sends r1 -> Z set if it was acknowledged.  Uses r0-r2. */
    L("ck_send");
    PUSH(0x4000u);
    I(A_MOV_IMM(2, 8));
    L("ck_send_bit");
    for (unsigned clock = 0; clock < 3; clock++) {
        I(A_LSR_IMM(0, 1, 7));
        I(A_AND_IMM(0, 0, 1));
        if (clock == 1) I(A_ORR_IMM(0, 0, 2));
        CALL("ck_lines");
    }
    I(A_MOV_LSL(1, 1, 1));
    I(A_SUBS_IMM(2, 2, 1));
    BNE("ck_send_bit");
    LINES(1);
    LINES(3);
    I(A_LDRB(1, 12, 0));
    LINES(1);
    LINES(0);
    I(A_TST_IMM(1, 1));
    POP(0x8000u);
    /* Reads a byte -> r1, and acknowledges it if r3 is not 1.  Uses r0, r2. */
    L("ck_receive");
    PUSH(0x4000u);
    I(A_MOV_IMM(1, 0));
    I(A_MOV_IMM(2, 8));
    LINES(1);
    L("ck_receive_bit");
    LINES(3);
    I(A_LDRB(0, 12, 0));
    I(A_AND_IMM(0, 0, 1));
    I(A_ORR_REG_LSL(1, 0, 1, 1));
    LINES(1);
    I(A_SUBS_IMM(2, 2, 1));
    BNE("ck_receive_bit");
    for (unsigned clock = 0; clock < 3; clock++) {
        I(A_CMP_IMM(3, 1));                     /* the last: data stays high */
        I(A_MOV_IMM(0, clock == 1 ? 2 : 0));
        I(COND_EQ(A_ORR_IMM(0, 0, 1)));
        CALL("ck_lines");
    }
    POP(0x8000u);
    /* Reads r3 bytes from chip address r5 on to r4.  Z set if the chip is
     * there.  Uses r0-r5. */
    L("ck_registers");
    PUSH(0x4000u);
    CALL("ck_start");
    I(A_MOV_IMM(1, CK_CHIP));
    CALL("ck_send");
    BNE("ck_registers_end");
    I(A_MOV_REG(1, 5));
    CALL("ck_send");
    BNE("ck_registers_end");
    CALL("ck_start");
    I(A_MOV_IMM(1, CK_CHIP | 1));
    CALL("ck_send");
    BNE("ck_registers_end");
    L("ck_registers_byte");
    CALL("ck_receive");
    I(A_STRB_POST(1, 4, 1));
    I(A_SUBS_IMM(3, 3, 1));
    BNE("ck_registers_byte");
    L("ck_registers_end");
    PUSH(0x0008u);
    CALL("ck_stop");
    POP(0x0008u);
    I(A_CMP_IMM(3, 0));
    POP(0x8000u);

    /* Sets the time from the chip.  Leaves it alone if there is none or what
     * it says cannot be true.  Keeps all registers. */
    L("ck_read");
    PUSH(0x5FFFu);
    I(A_MOV_IMM(12, R2_IOC_BASE));
    OW(4, OW_TIMEBUF);
    I(A_MOV_REG(11, 4));
    I(A_MOV_IMM(5, 1));
    I(A_MOV_IMM(3, 6));                         /* 1/100 s, s, min, h, date, month */
    CALL("ck_registers");
    BNE("ck_read_end");
    I(A_MOV_IMM(5, CK_YEAR));
    I(A_MOV_IMM(3, 2));
    CALL("ck_registers");
    BNE("ck_read_end");
    /* BCD -> numbers, checked against the lowest and highest. */
    static const struct { uint8_t mask, low, high; } field[] = {
        { 0xFF, 0, 99 }, { 0x7F, 0, 59 }, { 0x7F, 0, 59 }, { 0x3F, 0, 23 },
        { 0x3F, 1, 31 }, { 0x1F, 1, 12 } };
    I(A_LDRB(10, 11, 4));
    I(A_LSR_IMM(10, 10, 6));                    /* year modulo 4 */
    for (unsigned i = 0; i < 6; i++) {
        I(A_LDRB(0, 11, i));
        I(A_AND_IMM(0, 0, field[i].mask));
        I(A_LSR_IMM(1, 0, 4));
        I(A_AND_IMM(0, 0, 15));
        I(A_ADD_REG_LSL(1, 1, 1, 2));
        I(A_ADD_REG_LSL(0, 0, 1, 1));           /* + tens * 10 */
        I(A_STRB(0, 11, i));
        I(A_CMP_IMM(0, field[i].high));
        BHI("ck_read_end");
        if (field[i].low) {
            I(A_CMP_IMM(0, 0));
            BEQ("ck_read_end");
        }
    }
    /* The year: that of the CMOS RAM or up to 3 later.  If the RAM holds
     * none, 2024 to 2027. */
    I(A_LDRB(0, 11, 6));
    I(A_LDRB(1, 11, 7));
    I(A_MOV_IMM(9, 0x7E0));
    I(A_ADD_IMM(9, 9, 8));                      /* 2024 */
    I(A_CMP_IMM(0, 100));
    BHS("ck_year");
    I(A_CMP_IMM(1, 19));
    BLO("ck_year");
    I(A_CMP_IMM(1, 21));
    BHS("ck_year");
    I(A_MOV_IMM(2, 100));
    I(A_MUL(3, 1, 2));
    I(A_ADD_REG(0, 3, 0));
    I(A_MOV_IMM(1, 0x760));
    I(A_ADD_IMM(1, 1, 13));                     /* 1901 or later */
    I(A_CMP_R(0, 1));
    I(COND_CS(A_MOV_REG(9, 0)));
    L("ck_year");
    I(A_SUB_REG(0, 10, 9));
    I(A_AND_IMM(0, 0, 3));
    I(A_ADD_REG(9, 9, 0));
    /* Days since 1900 -> r8. */
    I(A_SUB_IMM(1, 9, 0x760));
    I(A_SUB_IMM(1, 1, 12));                     /* years since 1900 */
    I(A_MOV_IMM(2, 0x16C));
    I(A_ADD_IMM(2, 2, 1));                      /* 365 */
    I(A_MUL(8, 1, 2));
    I(A_SUB_IMM(1, 1, 1));
    I(A_LSR_IMM(1, 1, 2));
    I(A_ADD_REG(8, 8, 1));                      /* 29 February of the others */
    I(A_LDRB(3, 11, 5));
    ROMADDR(2, CM_MONTHS);
    I(A_CMP_IMM(3, 3));
    BLO("ck_month");
    I(A_TST_IMM(9, 3));                         /* and of this year */
    I(COND_EQ(A_ADD_IMM(8, 8, 1)));
    L("ck_month");
    I(A_SUBS_IMM(3, 3, 1));
    I(COND_NE(A_LDRB_POST(0, 2, 4)));
    I(COND_NE(A_ADD_REG(8, 8, 0)));
    BNE("ck_month");
    I(A_LDRB(0, 11, 4));
    I(A_ADD_REG(8, 8, 0));
    I(A_SUB_IMM(8, 8, 1));
    /* Centiseconds: days * &83D600 + the time of day, less the ticks. */
    I(A_LDRB(0, 11, 3));
    static const uint8_t unit[] = { 60, 60, 100 };
    for (unsigned i = 0; i < 3; i++) {
        I(A_MOV_IMM(1, unit[i]));
        I(A_MUL(2, 0, 1));
        I(A_LDRB(0, 11, 2 - i));
        I(A_ADD_REG(0, 0, 2));
    }
    I(A_MOV_IMM(1, 0xD600));
    I(A_MUL(2, 8, 1));
    I(A_MOV_IMM(1, 0x83));
    I(A_MUL(3, 8, 1));
    I(A_LSR_IMM(1, 3, 16));
    I(A_MOV_LSL(3, 3, 16));
    I(A_ADDS_REG(2, 2, 3));
    I(A_ADC_IMM0(1, 1));
    I(A_ADDS_REG(2, 2, 0));
    I(A_ADC_IMM0(1, 1));
    I(A_MOV_IMM(0, TICKS));
    I(A_LDR(0, 0, 0));
    I(A_SUBS_REG(2, 2, 0));
    I(A_SBC_IMM0(1, 1));
    I(A_MOV_IMM(0, CK_BASE));
    I(A_STR(2, 0, 0));
    I(A_STRB(1, 0, 4));
    L("ck_read_end");
    I(A_MOV_IMM(0, 0xFF));                      /* both lines high */
    I(A_STRB(0, 12, 0));
    POP(0x5FFFu);
    RET();

    /* The time now -> r2 (low word), r3.  Keeps the rest. */
    L("ck_now");
    I(A_MOV_IMM(3, CK_BASE));
    I(A_LDR(2, 3, 0));
    I(A_LDRB(3, 3, 4));
    PUSH(0x0001u);
    I(A_MOV_IMM(0, TICKS));
    I(A_LDR(0, 0, 0));
    I(A_ADDS_REG(2, 2, 0));
    I(A_ADC_IMM0(3, 3));
    POP(0x0001u);
    I(A_AND_IMM(3, 3, 0xFF));
    RET();

    /* ---- OS_Word: r0 = reason, r1 = block ---- */

    L("ck_word");
    I(A_MOV_REG(8, 1));
    static const struct { uint8_t n; const char *to; } word[] = {
        { 1, "ck_time" }, { 2, "ck_set_time" }, { 3, "ck_interval" },
        { 4, "ck_set_interval" }, { 14, "ck_clock" }, { 15, "ck_set_clock" } };
    for (unsigned i = 0; i < sizeof word / sizeof word[0]; i++) {
        I(A_CMP_IMM(0, word[i].n));
        BEQ(word[i].to);
    }
    B("oc_ret");
    /* 1, 2: a clock of 5 bytes that a program can set. */
    L("ck_time");
    OW(4, OW_TIME);
    I(A_LDM_NOWB(4, 0x000Cu));
    I(A_MOV_IMM(0, TICKS));
    I(A_LDR(0, 0, 0));
    I(A_ADDS_REG(2, 2, 0));
    I(A_ADC_IMM0(3, 3));
    B("ck_store");
    L("ck_set_time");
    CALL("ck_fetch");
    I(A_MOV_IMM(0, TICKS));
    I(A_LDR(0, 0, 0));
    I(A_SUBS_REG(2, 2, 0));
    I(A_SBC_IMM0(3, 3));
    OW(4, OW_TIME);
    I(A_STMIA(4, 0x000Cu));
    B("oc_ret");
    /* 3, 4: a clock that also gives event 5 when it gets to 0. */
    L("ck_interval");
    OW(4, OW_INTERVAL);
    I(A_LDM_NOWB(4, 0x000Cu));
    B("ck_store");
    L("ck_set_interval");
    CALL("ck_fetch");
    OW(4, OW_INTERVAL);
    I(A_STMIA(4, 0x000Cu));
    B("oc_ret");
    /* Block r8 -> r2, r3.  Uses r0. */
    L("ck_fetch");
    I(A_MOV_IMM(2, 0));
    for (uint32_t i = 0; i < 4; i++) {
        I(A_LDRB(0, 8, i));
        I(A_ORR_REG_LSL(2, 2, 0, 8 * i));
    }
    I(A_LDRB(3, 8, 4));
    RET();
    L("ck_store");
    for (uint32_t i = 0; i < 4; i++) {
        I(i ? A_LSR_IMM(0, 2, 8 * i) : A_MOV_REG(0, 2));
        I(A_STRB(0, 8, i));
    }
    I(A_STRB(3, 8, 4));
    B("oc_ret");

    /* 14: the clock, as text (block +0 = 0), as BCD (1) or as 5 bytes (3). */
    L("ck_clock");
    I(A_LDRB(4, 8, 0));
    CALL("ck_now");
    I(A_CMP_IMM(4, 3));
    BEQ("ck_store");
    BHI("oc_ret");
    I(A_CMP_IMM(4, 2));
    BEQ("oc_ret");
    OW(9, OW_TIMEBUF);                          /* as cm_split wants it */
    I(A_STRB(3, 9, N_LOAD));
    I(A_STR(2, 9, N_EXEC));
    PUSH(0x0010u);
    CALL("cm_split");
    I(A_MOV_REG(9, 6));                         /* time of day */
    I(A_ADD_IMM(0, 7, 1));
    I(A_MOV_IMM(1, 7));
    CALL("cm_div");
    I(A_MOV_REG(11, 1));                        /* weekday, Sunday = 0 */
    CALL("cm_ymd");
    I(A_ADD_IMM(10, 7, 1));                     /* day */
    I(A_MOV_REG(7, 3));                         /* month - 1 */
    I(A_MOV_REG(0, 9));
    I(A_MOV_IMM(1, 100));
    CALL("cm_div");
    I(A_MOV_IMM(1, 60));
    CALL("cm_div");
    PUSH(0x0002u);                              /* seconds */
    I(A_MOV_IMM(1, 60));
    CALL("cm_div");
    PUSH(0x0003u);                              /* hours, minutes */
    I(A_LDR(0, 13, 12));                        /* the reason */
    I(A_CMP_IMM(0, 1));
    BEQ("ck_bcd");
    ROMADDR(5, CK_DAYS);
    I(A_ADD_REG_LSL(5, 5, 11, 2));
    CALL("ck_three");
    CALL("ck_comma");
    I(A_MOV_REG(0, 10));
    CALL("ck_two");
    I(A_MOV_IMM(0, ' '));
    I(A_STRB_POST(0, 8, 1));
    I(A_ADD_IMM(5, 6, 1));
    CALL("ck_three");
    I(A_MOV_IMM(0, ' '));
    I(A_STRB_POST(0, 8, 1));
    I(A_MOV_REG(0, 4));
    I(A_MOV_IMM(1, 100));
    CALL("cm_div");
    PUSH(0x0002u);
    CALL("ck_two");
    POP(0x0001u);
    CALL("ck_two");
    static const uint8_t mark[] = { '.', ':', ':' };
    for (unsigned i = 0; i < 3; i++) {
        I(A_MOV_IMM(0, mark[i]));
        I(A_STRB_POST(0, 8, 1));
        POP(0x0001u);
        CALL("ck_two");
    }
    I(A_MOV_IMM(0, 13));
    I(A_STRB(0, 8, 0));
    B("ck_clock_end");
    /* year, month, date, weekday (Sunday = 1), hours, minutes, seconds */
    L("ck_bcd");
    I(A_MOV_REG(0, 4));
    I(A_MOV_IMM(1, 100));
    CALL("cm_div");
    I(A_MOV_REG(0, 1));
    CALL("ck_bcd_byte");
    I(A_ADD_IMM(0, 7, 1));
    CALL("ck_bcd_byte");
    I(A_MOV_REG(0, 10));
    CALL("ck_bcd_byte");
    I(A_ADD_IMM(0, 11, 1));
    CALL("ck_bcd_byte");
    for (unsigned i = 0; i < 3; i++) {
        POP(0x0001u);
        CALL("ck_bcd_byte");
    }
    L("ck_clock_end");
    POP(0x0010u);
    B("oc_ret");
    /* r0 as two digits, or as a BCD byte, to r8.  Uses r0-r3, r12. */
    L("ck_two");
    PUSH(0x4000u);
    I(A_MOV_IMM(1, 10));
    CALL("cm_div");
    I(A_ADD_IMM(0, 0, '0'));
    I(A_STRB_POST(0, 8, 1));
    I(A_ADD_IMM(1, 1, '0'));
    I(A_STRB_POST(1, 8, 1));
    POP(0x8000u);
    L("ck_bcd_byte");
    PUSH(0x4000u);
    I(A_MOV_IMM(1, 10));
    CALL("cm_div");
    I(A_ORR_REG_LSL(0, 1, 0, 4));
    I(A_STRB_POST(0, 8, 1));
    POP(0x8000u);
    /* Three letters from r5. */
    L("ck_three");
    for (unsigned i = 0; i < 3; i++) {
        I(A_LDRB(0, 5, i));
        I(A_STRB_POST(0, 8, 1));
    }
    RET();
    L("ck_comma");
    I(A_MOV_IMM(0, ','));
    I(A_STRB_POST(0, 8, 1));
    RET();

    /* 15: sets the clock until the next reset, from 5 bytes (block +0 = 5). */
    L("ck_set_clock");
    I(A_LDRB_POST(4, 8, 1));
    I(A_CMP_IMM(4, 5));
    BNE("oc_ret");
    CALL("ck_fetch");
    I(A_MOV_IMM(0, TICKS));
    I(A_LDR(0, 0, 0));
    I(A_SUBS_REG(2, 2, 0));
    I(A_SBC_IMM0(3, 3));
    I(A_MOV_IMM(0, CK_BASE));
    I(A_STR(2, 0, 0));
    I(A_STRB(3, 0, 4));
    B("oc_ret");
#undef LINES

    *cp = c;
    *pcp = pc;
}
#endif
