/* SPDX-License-Identifier: Apache-2.0
 * clock.h - the battery-backed clock, and OS_Word 1-4, 14 and 15.
 *
 * Written from the public RISC OS 2 descriptions and the PCF8583 data sheet
 * only.  Included by mksynthrom.c after commands.h, whose macros it uses
 * with those of oscalls.h.
 *
 * The clock chip is read once, when the prompt starts.  From then on the time
 * is the word at CK_BASE plus the ticks of timer 0.  The chip counts years
 * modulo 4 only; the year itself is in the CMOS RAM, and is put forward when
 * the chip has gone on to the next one.  Setting the time writes both.
 *
 * Sys$Date, Sys$Time and Sys$Year are variables whose value is the clock: an
 * entry with 1, 2 or 3 at +8 is filled in when it is looked up.
 */
#ifndef ROM_CLOCK_H
#define ROM_CLOCK_H

#define CK_BASE   0xC00u    /* time at tick 0: 5 bytes, centiseconds since 1900 */
#define CK_CHIP   0xA0u     /* I2C address */
#define CMOS_RAM  0xD00u    /* a copy of its memory, as OS_Byte 161 reads it */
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
    I(A_ORR_IMM(0, 0, 0xDC));
    PUSH(0x0002u);
    IQ(1);
    I(A_LDR(1, 1, IQ_SPEAKER));
    I(A_ORR_REG(0, 0, 1));
    POP(0x0002u);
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

    /* Writes the r3 bytes from r4 on to chip address r5.  Uses r0-r4. */
    L("ck_program");
    PUSH(0x4000u);
    CALL("ck_start");
    I(A_MOV_IMM(1, CK_CHIP));
    CALL("ck_send");
    BNE("ck_program_end");
    I(A_MOV_REG(1, 5));
    CALL("ck_send");
    BNE("ck_program_end");
    L("ck_program_byte");
    I(A_LDRB_POST(1, 4, 1));
    CALL("ck_send");
    BNE("ck_program_end");
    I(A_SUBS_IMM(3, 3, 1));
    BNE("ck_program_byte");
    L("ck_program_end");
    CALL("ck_stop");
    POP(0x8000u);
    /* Writes year r9 to the CMOS RAM.  Uses r0-r5. */
    L("ck_program_year");
    PUSH(0x4200u);
    I(A_MOV_REG(0, 9));
    I(A_MOV_IMM(1, 100));
    PUSH(0x1000u);
    CALL("cm_div");
    POP(0x1000u);
    OW(4, OW_TIMEBUF + 0x20);
    I(A_STRB(1, 4, 0));
    I(A_STRB(0, 4, 1));
    I(A_MOV_IMM(3, 2));
    I(A_MOV_IMM(5, CK_YEAR));
    I(A_MOV_IMM(2, CMOS_RAM));
    I(A_STRB(1, 2, 128));
    I(A_STRB(0, 2, 129));
    CALL("ck_program");
    POP(0x8200u);

    /* The chip's memory, from address 64 on and then from 16 on, is that of
     * OS_Byte 161, 192 and 48 bytes: copies it to CMOS_RAM.  Keeps all
     * registers. */
    static const struct { uint8_t at, count, from; } piece[] = { { 0, 192, 64 }, { 192, 48, 16 } };
    L("ck_memory");
    PUSH(0x5FFFu);
    for (unsigned i = 0; i < 2; i++) {
        I(A_MOV_IMM(12, R2_IOC_BASE));
        I(A_MOV_IMM(4, CMOS_RAM));
        if (piece[i].at) I(A_ADD_IMM(4, 4, piece[i].at));
        I(A_MOV_IMM(5, piece[i].from));
        I(A_MOV_IMM(3, piece[i].count));
        CALL("ck_registers");
        I(A_MOV_IMM(0, 0));
        BNE("ck_memory_read");
    }
    I(A_MOV_IMM(0, 1));
    L("ck_memory_read");
    CALL("kc_config");
    I(A_CMP_IMM(0, 0));
    BEQ("ck_memory_end");
    for (unsigned i = 0; i < 2; i++) {          /* the chip was blank */
        I(A_MOV_IMM(12, R2_IOC_BASE));
        I(A_MOV_IMM(4, CMOS_RAM));
        if (piece[i].at) I(A_ADD_IMM(4, 4, piece[i].at));
        I(A_MOV_IMM(5, piece[i].from));
        I(A_MOV_IMM(3, piece[i].count));
        CALL("ck_program");
    }
    L("ck_memory_end");
    POP(0x5FFFu);
    RET();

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
    /* The year: that of the CMOS RAM, or the next if that is what the chip
     * says.  If the RAM holds none, 2024 to 2027.  (Some emulators' chips
     * always say 0, so nothing else can be made of the two bits.) */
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
    BLO("ck_year");
    I(A_MOV_REG(9, 0));
    I(A_SUB_REG(0, 10, 9));
    I(A_AND_IMM(0, 0, 3));
    I(A_CMP_IMM(0, 1));
    BNE("ck_year_known");
    I(A_ADD_IMM(9, 9, 1));
    CALL("ck_program_year");
    B("ck_year_known");
    L("ck_year");
    I(A_SUB_REG(0, 10, 9));
    I(A_AND_IMM(0, 0, 3));
    I(A_ADD_REG(9, 9, 0));
    L("ck_year_known");
    CALL("ck_compute");
    L("ck_read_end");
    LINES(3);                                   /* both lines high */
    POP(0x5FFFu);
    RET();

    /* Sets the time to that of year r9 and the bytes at r11: 1/100 s, s, min,
     * h, date, month.  Uses r0-r3, r8. */
    L("ck_compute");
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
    RET();
    /* The other way: the time now -> r9 and r11 -> the bytes, and the weekday
     * (Sunday = 0) at +6.  Uses r0-r7, r10, r12. */
    L("ck_parts");
    PUSH(0x4000u);
    CALL("ck_now");
    OW(9, OW_TIMEBUF + 0x10);
    I(A_STRB(3, 9, N_LOAD));
    I(A_STR(2, 9, N_EXEC));
    CALL("cm_split");
    OW(11, OW_TIMEBUF);
    PUSH(0x0040u);
    I(A_ADD_IMM(0, 7, 1));
    I(A_MOV_IMM(1, 7));
    CALL("cm_div");
    I(A_STRB(1, 11, 6));
    CALL("cm_ymd");
    I(A_MOV_REG(9, 4));
    I(A_ADD_IMM(7, 7, 1));
    I(A_STRB(7, 11, 4));
    I(A_ADD_IMM(3, 3, 1));
    I(A_STRB(3, 11, 5));
    POP(0x0001u);
    static const uint8_t part[] = { 100, 60, 60 };
    for (unsigned i = 0; i < 3; i++) {
        I(A_MOV_IMM(1, part[i]));
        CALL("cm_div");
        I(A_STRB(1, 11, i));
    }
    I(A_STRB(0, 11, 3));
    POP(0x8000u);
    /* Writes the time to the chip.  Uses r0-r12. */
    L("ck_write");
    PUSH(0x4000u);
    CALL("ck_parts");
    for (unsigned i = 0; i < 6; i++) {
        I(A_LDRB(0, 11, i));
        I(A_MOV_IMM(1, 10));
        CALL("cm_div");
        I(A_ORR_REG_LSL(0, 1, 0, 4));
        if (i == 4) I(A_ORR_REG_LSL(0, 0, 9, 6));   /* STRB drops the rest */
        if (i == 5) {
            I(A_LDRB(1, 11, 6));
            I(A_ORR_REG_LSL(0, 0, 1, 5));
        }
        I(A_STRB(0, 11, i));
    }
    I(A_MOV_IMM(12, R2_IOC_BASE));
    I(A_MOV_REG(4, 11));
    I(A_MOV_IMM(3, 6));
    I(A_MOV_IMM(5, 1));
    CALL("ck_program");
    CALL("ck_program_year");
    LINES(3);
    POP(0x8000u);

    /* Number at r8 -> r0, r8 past it; r1 = how many digits.  Skips spaces.
     * Uses r2. */
    L("ck_digits");
    I(A_LDRB(2, 8, 0));
    I(A_CMP_IMM(2, ' '));
    I(COND_EQ(A_ADD_IMM(8, 8, 1)));
    BEQ("ck_digits");
    I(A_MOV_IMM(0, 0));
    I(A_MOV_IMM(1, 0));
    L("ck_digit");
    I(A_LDRB(2, 8, 0));
    I(A_SUB_IMM(2, 2, '0'));
    I(A_CMP_IMM(2, 10));
    I(COND_CS(A_MOV_REG(15, 14)));
    I(A_CMP_IMM(1, 4));
    I(COND_CS(A_MOV_REG(15, 14)));
    I(A_ADD_REG_LSL(0, 0, 0, 2));
    I(A_ADD_REG_LSL(0, 2, 0, 1));               /* * 10 + digit */
    I(A_ADD_IMM(1, 1, 1));
    I(A_ADD_IMM(8, 8, 1));
    B("ck_digit");
    /* Text at r8 to the bytes at r11 and r9: "Fri,25 Dec 2026", the weekday
     * and the year may be left out; "12:34:56", the seconds may be left out;
     * or a year.  Z clear if it cannot be right.  Uses r0-r3. */
    L("ck_text_date");
    PUSH(0x4000u);
    I(A_LDRB(0, 8, 0));
    I(A_CMP_IMM(0, 'A'));
    BLO("ck_text_day");
    L("ck_text_comma");
    I(A_LDRB_POST(0, 8, 1));
    I(A_CMP_IMM(0, ' '));
    BLO("ck_text_bad");
    I(A_CMP_IMM(0, ','));
    BNE("ck_text_comma");
    L("ck_text_day");
    CALL("ck_digits");
    I(A_CMP_IMM(1, 0));
    BEQ("ck_text_bad");
    I(A_CMP_IMM(0, 32));
    BHS("ck_text_bad");
    I(A_STRB(0, 11, 4));
    I(A_LDRB_POST(0, 8, 1));
    I(A_CMP_IMM(0, ' '));
    BNE("ck_text_bad");
    ROMADDR(3, CM_MONTHS);
    I(A_MOV_IMM(2, 1));
    L("ck_text_month");
    for (unsigned i = 0; i < 3; i++) {
        if (i == 0) {
            I(A_LDRB(0, 8, i));
            I(A_LDRB(1, 3, i + 1));
        } else {
            I(COND_EQ(A_LDRB(0, 8, i)));
            I(COND_EQ(A_LDRB(1, 3, i + 1)));
        }
        if (i == 0) {
            I(A_EOR_REG(0, 0, 1));
            I(A_BIC_IMM(0, 0, 0x20));
            I(A_CMP_IMM(0, 0));
        } else {
            I(COND_EQ(A_EOR_REG(0, 0, 1)));
            I(COND_EQ(A_BIC_IMM(0, 0, 0x20)));
            I(COND_EQ(A_CMP_IMM(0, 0)));
        }
    }
    BEQ("ck_text_named");
    I(A_ADD_IMM(3, 3, 4));
    I(A_ADD_IMM(2, 2, 1));
    I(A_CMP_IMM(2, 13));
    BNE("ck_text_month");
    B("ck_text_bad");
    L("ck_text_named");
    I(A_STRB(2, 11, 5));
    I(A_ADD_IMM(8, 8, 3));
    CALL("ck_digits");
    I(A_CMP_IMM(1, 0));
    BEQ("ck_text_check");
    B("ck_text_as_year");
    L("ck_text_year");
    PUSH(0x4000u);
    CALL("ck_digits");
    L("ck_text_as_year");
    I(A_MOV_REG(9, 0));
    L("ck_text_check");                         /* 1901 to 2099, and the date */
    I(A_SUB_IMM(0, 9, 0x760));
    I(A_SUB_IMM(0, 0, 13));
    I(A_CMP_IMM(0, 199));
    BHS("ck_text_bad");
    ROMADDR(3, CM_MONTHS - 4);
    I(A_LDRB(2, 11, 5));
    I(A_ADD_REG_LSL(3, 3, 2, 2));
    I(A_LDRB(1, 3, 0));
    I(A_CMP_IMM(2, 2));
    I(COND_EQ(A_TST_IMM(9, 3)));
    I(COND_EQ(A_MOV_IMM(1, 29)));
    I(A_LDRB(0, 11, 4));
    I(A_SUB_IMM(0, 0, 1));
    I(A_CMP_R(0, 1));
    BHS("ck_text_bad");
    I(A_CMP_R(0, 0));
    POP(0x8000u);
    L("ck_text_bad");
    I(A_CMN_IMM(14, 0));
    POP(0x8000u);
    L("ck_text_time");
    PUSH(0x4000u);
    I(A_MOV_IMM(0, 0));
    I(A_STRB(0, 11, 0));
    I(A_STRB(0, 11, 1));
    for (unsigned i = 0; i < 3; i++) {
        if (i) {
            I(A_LDRB(0, 8, 0));
            I(A_CMP_IMM(0, ':'));
            if (i == 2) BNE("ck_text_time_end");
            else        BNE("ck_text_bad");
            I(A_ADD_IMM(8, 8, 1));
        }
        CALL("ck_digits");
        I(A_CMP_IMM(1, 0));
        BEQ("ck_text_bad");
        I(A_CMP_IMM(0, i ? 60 : 24));
        BHS("ck_text_bad");
        I(A_STRB(0, 11, 3 - i));
    }
    L("ck_text_time_end");
    I(A_CMP_R(0, 0));
    POP(0x8000u);

    /* Variable r8 is one of the clock: gives it its value.  Keeps all. */
    static const struct { char name[12]; uint8_t from, length; } code[] = {
        { "Sys$Date", 0, 10 }, { "Sys$Time", 16, 8 }, { "Sys$Year", 11, 4 } };
    L("ck_var_read");
    PUSH(0x5FFFu);
    OW(1, OW_TIMEBUF + 0x40);
    I(A_MOV_IMM(0, 0));
    I(A_STRB(0, 1, 0));
    I(A_MOV_IMM(0, 14));
    I(A_SWI(OS_Word | OS_X));
    OW(1, OW_TIMEBUF + 0x40);
    I(A_LDR(2, 8, 8));
    for (unsigned i = 0; i < 3; i++) {
        I(A_CMP_IMM(2, i + 1));
        I(COND_EQ(A_ADD_IMM(1, 1, code[i].from)));
        I(COND_EQ(A_MOV_IMM(3, code[i].length)));
    }
    I(A_STR(3, 8, 4));
    I(A_ADD_IMM(4, 8, 64));
    L("ck_var_char");
    I(A_LDRB_POST(0, 1, 1));
    I(A_STRB_POST(0, 4, 1));
    I(A_SUBS_IMM(3, 3, 1));
    BNE("ck_var_char");
    I(A_STRB(3, 4, 0));
    POP(0x5FFFu);
    RET();
    /* Makes the three, in the last entries.  Uses r0-r2. */
    L("ck_var_make");
    I(A_MOV_IMM(1, RMA_BASE));
    I(A_ADD_IMM(1, 1, (OC_VARS - RMA_BASE) + (OC_NVARS - 3) * OC_VARSIZE));
    for (unsigned i = 0; i < 3; i++) {
        I(A_MOV_IMM(0, 1));
        I(A_STR(0, 1, 0));
        I(A_MOV_IMM(0, i + 1));
        I(A_STR(0, 1, 8));
        for (unsigned j = 0; j < sizeof code[i].name; j++) {
            I(A_MOV_IMM(0, (uint8_t)code[i].name[j]));
            I(A_STRB(0, 1, 16 + j));
        }
        I(A_ADD_IMM(1, 1, OC_VARSIZE));
    }
    RET();
    /* OS_SetVarVal on one of them: r8 = entry. */
    L("ck_var_set");
    I(A_LDR(10, 13, F_R4));
    I(A_CMP_IMM(10, 1));
    FAIL_IF(IF_EQ, E_VARTYPE);
    I(A_LDR(7, 8, 8));
    I(A_LDR(8, 13, F_R1));
    I(A_CMP_IMM(10, 0));
    BNE("ck_var_from");
    OW(8, OW_VALUE);
    I(A_LDR(1, 13, F_R2));
    I(A_MOV_IMM(0, 0));
    I(A_STRB_REG(0, 8, 1));
    L("ck_var_from");
    PUSH(0x0080u);
    CALL("ck_parts");
    POP(0x0080u);
    I(A_CMP_IMM(7, 2));
    BHI("ck_var_year");
    BEQ("ck_var_time");
    CALL("ck_text_date");
    B("ck_var_done");
    L("ck_var_time");
    CALL("ck_text_time");
    B("ck_var_done");
    L("ck_var_year");
    CALL("ck_text_year");
    L("ck_var_done");
    FAIL_IF(IF_NE, E_CLOCK);
    CALL("ck_compute");
    CALL("ck_write");
    B("oc_ret");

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
        { 4, "ck_set_interval" }, { 7, "ck_sound" }, { 14, "ck_clock" }, { 15, "ck_set_clock" } };
    for (unsigned i = 0; i < sizeof word / sizeof word[0]; i++) {
        I(A_CMP_IMM(0, word[i].n));
        BEQ(word[i].to);
    }
    B("oc_ret");
    L("ck_sound");
    I(A_MOV_REG(0, 1));
    CALL("kc_sound_word");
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

    /* 15: sets the clock: block +0 = 5: from 5 bytes, 8: from the time as
     * text, 15: the date, 24: both, as OS_Word 14 gives them.  What makes no
     * sense is ignored. */
    L("ck_set_clock");
    I(A_LDRB_POST(4, 8, 1));
    I(A_CMP_IMM(4, 5));
    BEQ("ck_set_bytes");
    I(A_CMP_IMM(4, 8));
    I(COND_NE(A_CMP_IMM(4, 15)));
    I(COND_NE(A_CMP_IMM(4, 24)));
    BNE("oc_ret");
    PUSH(0x0010u);
    CALL("ck_parts");
    I(A_LDR(4, 13, 0));
    I(A_CMP_IMM(4, 8));
    BEQ("ck_set_text_time");
    CALL("ck_text_date");
    BNE("ck_set_ignore");
    I(A_LDR(4, 13, 0));
    I(A_CMP_IMM(4, 15));
    BEQ("ck_set_text");
    I(A_LDRB_POST(0, 8, 1));
    I(A_CMP_IMM(0, '.'));
    BNE("ck_set_ignore");
    L("ck_set_text_time");
    CALL("ck_text_time");
    BNE("ck_set_ignore");
    L("ck_set_text");
    CALL("ck_compute");
    CALL("ck_write");
    L("ck_set_ignore");
    POP(0x0010u);
    B("oc_ret");
    L("ck_set_bytes");
    CALL("ck_fetch");
    I(A_MOV_IMM(0, TICKS));
    I(A_LDR(0, 0, 0));
    I(A_SUBS_REG(2, 2, 0));
    I(A_SBC_IMM0(3, 3));
    I(A_MOV_IMM(0, CK_BASE));
    I(A_STR(2, 0, 0));
    I(A_STRB(3, 0, 4));
    CALL("ck_write");
    B("oc_ret");
#undef LINES

    *cp = c;
    *pcp = pc;
}
#endif
