/* SPDX-License-Identifier: Apache-2.0
 * irq.h - interrupts, the 100 Hz ticker, vectors, events and callbacks.
 *
 * Written from the public RISC OS 2 descriptions only.  Included by
 * oscalls.h, whose macros and frame layout it uses.
 *
 * When interrupts are on.  Programs and the prompt run in USR mode with IRQs
 * enabled.  SWIs run with them disabled, so the kernel is never entered twice
 * at a bad moment; OS_ReadC lets them in while it waits for a key.  A tick
 * that comes during a longer SWI is not lost: iq_poll counts it, from the
 * end of every SWI and from the waits in the disc driver, and the routines
 * that want it are called when the SWI ends.  Those waits read the keyboard
 * too: it keeps a key until its last one is read, and loses more.
 *
 * The IRQ handler does its work in SVC mode, because routines called on a
 * tick or an event may themselves call SWIs.
 *
 * Sources: timer 0 at 100 Hz (IRQ A bit 5), vertical sync (IRQ A bit 3),
 * printer acknowledge (IRQ A bit 2), keyboard receive (IRQ B bit 7), sound
 * (IRQ B bit 1) and the serial port (IRQ B bit 2).  Any other goes to the claimants of IrqV.
 */
#ifndef ROM_IRQ_H
#define ROM_IRQ_H

#define IQ_BASE    (RMA_BASE + 0x7D00u)
#define IQ_ON      0x00u    /* not 0: the prompt has started, IRQs are in use */
#define IQ_OWED    0x04u    /* ticks counted but not yet passed on */
#define IQ_BUSY    0x08u    /* passing ticks on */
#define IQ_CALL    0x0Cu    /* callback wanted */
#define IQ_VSYNC   0x10u    /* vertical syncs not yet passed on */
#define IQ_RETURN  0x14u    /* return address of an IRQ that does a callback */
#define IQ_ESCAPE  0x18u    /* Escape was pressed, handler not yet called */
#define IQ_CLAIMED 0x1Cu    /* some vector was claimed */
#define IQ_ADDED   0x20u    /* 3 x {routine, r12}: OS_AddCallBack */
#define IQ_NADDED  3u
#define IQ_DEVICES 0x38u    /* bit n: device n was claimed */
#define IQ_VECTORS 0x40u    /* {vector + 1, routine, r12}, oldest first */
#define IQ_NVEC    16u
#define IQ_TICKERS 0x100u   /* {due, routine, r12, interval or 0} */
#define IQ_NTICK   16u
#define IQ_SPEAKER 0x200u   /* bit 5: the loudspeaker is off */
#define IQ_FLAGS   0x204u   /* for the next call of iq_vector: C and V of the caller, as
                             * bit 31 = C, 30 = C EOR V */
#define IQ_DIRECT  0x208u   /* vector + 1: its SWI is to go to the ROM's own routine, once */
#define IQ_SIZE    0x20Cu

/* What the next reset is to know of this one: see reset.h. */
#define RS_BASE    (RMA_BASE + 0x7F00u)
#define RS_CREATED 0x0Cu    /* the filing systems of FileCore_Create: c/created.c */
#define RS_MARK    0x10u    /* RS_GUARD, RS_MARKER: memory is in order; the
                             * other way round: but clear it all the same */
#define RS_RAM     0x18u    /* its size */
#define RS_KIND    0x1Cu    /* what OS_Byte 253 returns: 0 after a soft reset, */
#define RS_POWER   1u       /* switching on, */
#define RS_HARD    2u       /* or a hard reset */
#define RS_PRINTER 0x20u    /* OS_Byte 5, 6, 182 and 255, over a soft one */
#define RS_DISC    0x24u    /* the size of the RAM disc, over a soft one, */
#define RS_SCREEN  0x28u    /* the size of the screen memory */
#define RS_HEAP    0x2Cu    /* what the module area has got since the boot, over a
                             * soft one, and its pages: c/areas.c */
#define RS_HEAP_PAGES 0x30u
#define RS_LIBRARY 0x78u    /* where the unpacked C library is, over a soft one: c/library.c */
#define RS_LOW     0x7Cu    /* RS_GUARD: the start of RAM is where k_start puts it */
#define RS_PAGES   0x80u    /* and its pages, a byte for each: c/areas.c */
#define RS_SIZE    0x100u
#define RS_MARKER  0x5a5aa55au      /* also what the memory test writes */
#define RS_GUARD   0xa55a5aa5u
#define RS(rd)     do { I(A_MOV_IMM(rd, RMA_BASE)); \
                        I(A_ADD_IMM(rd, rd, RS_BASE - RMA_BASE)); } while (0)
#define KERNEL_BLOCK 2u     /* of the module area, in use until any reset */

#define TICKS      0x3A0u   /* OS_ReadMonotonicTime */
#define EVENT_MASK 0xA0u    /* + 0x1A00: bit n for event n */
#define V_IRQ      0x02u
#define V_DEVICE   0x40u    /* + device number 0-15 */
#define V_EVENT    0x10u
#define V_TICKER   0x1Cu
#define V_UNKNOWN  0x18u    /* UKSWIV */
#define IQ_NVECTOR 0x24u    /* numbers there are */
#define EV_VSYNC   4u
#define EV_TIMER   5u
#define EV_KEY     11u
#define KEY_STATE  0x16E0u  /* of key_scan in mksynthrom.c, and: */
#define KEY_HELD   2u       /* the key that repeats, or 0 */
#define KEY_DUE    4u       /* when it does */
/* From &1680, the state of the keyboard buffer: */
#define KA_LITERAL 0x70u    /* a bit for each place: a character made with Alt,
                             * not a cursor or function key with that code */
#define KA_ACCENT  0x74u    /* for the next letter, or 0 */
#define KA_NUMBER  0x75u    /* typed on the keypad with Alt, */
#define KA_DIGITS  0x76u    /* if this is 1 */
#define KA_LAST    0x77u    /* 1: OS_ReadC's last character was no key's code;
                             * c/wimpin.c looks here */
#define PSR_I      0x08000000u
#define PSR_F      0x04000000u
#define USR_ON     0x00000000u              /* USR mode, IRQs enabled */
#define TEQP(psr)  do { I(0xE33FF000u | A_IMM12(psr)); I(0xE1A00000u); } while (0)
#define IQ(rd)     do { I(A_MOV_IMM(rd, RMA_BASE)); \
                        I(A_ADD_IMM(rd, rd, IQ_BASE - RMA_BASE)); } while (0)

static void emit_irq(rom_asm *ra, uint32_t *rom, uint32_t **cp, uint32_t *pcp)
{
    uint32_t *c = *cp, pc = *pcp;

    /* Called once at each reset, before the first SWI: clears the workspace
     * above those of the self-tests, but for the system variables and what is
     * at RS_BASE.  Uses r0-r3. */
    L("iq_clear");
    I(A_MOV_IMM(2, 0));
    I(A_MOV_IMM(3, RMA_BASE));
    I(A_ADD_IMM(0, 3, 0x100));
    I(A_ADD_IMM(1, 3, OC_VARS - RMA_BASE));
    L("iq_clear_word");
    I(A_STR_POST(2, 0, 4));
    I(A_CMP_R(0, 1));
    BLO("iq_clear_word");
    I(A_ADD_IMM(0, 3, OC_VARSEND - RMA_BASE));
    I(A_ADD_IMM(1, 3, RS_BASE - RMA_BASE));
    L("iq_clear_more");
    I(A_STR_POST(2, 0, 4));
    I(A_CMP_R(0, 1));
    BLO("iq_clear_more");
    BOOT_LIMIT(2, 0);
    I(A_MOV_IMM(1, RMA_BASE));
    I(A_STR(2, 1, VD_BASE - RMA_BASE + VD_APPEND));
    RET();

    /* Starts or restarts interrupts, in SVC mode with IRQs off.  Forgets the
     * routines of a program that has ended, but leaves the events that are
     * enabled: modules need theirs.  Keeps all registers. */
    L("iq_start");
    PUSH(0x5FFFu);
    IQ(4);
    TEQP(PSR_I | 2);
    I(A_MOV_IMM(13, SVC_BASE));
    I(A_ADD_IMM(13, 13, 0x8000));               /* c/sound.h */
    TEQP(PSR_I | 3);
    I(A_MOV_IMM(0, 0));
    I(A_STR(0, 4, IQ_BUSY));
    I(A_STR(0, 4, IQ_CALL));
    I(A_STR(0, 4, IQ_ESCAPE));
    I(A_ADD_IMM(5, 4, IQ_TICKERS));
    I(A_MOV_IMM(6, IQ_NTICK));
    L("iq_start_ticker");
    I(A_LDR(1, 5, 4));
    I(A_CMP_IMM(1, RMA_BASE));
    I(COND_LO(A_STR(0, 5, 4)));
    I(A_ADD_IMM(5, 5, 16));
    I(A_SUBS_IMM(6, 6, 1));
    BNE("iq_start_ticker");
    I(A_MOV_IMM(6, IQ_NVEC));
    I(A_ADD_IMM(5, 4, IQ_VECTORS + (IQ_NVEC - 1) * 12));
    L("iq_start_vector");
    I(A_LDR(1, 5, 0));
    I(A_CMP_IMM(1, 0));
    BEQ("iq_start_next");
    I(A_LDR(1, 5, 4));
    I(A_CMP_IMM(1, RMA_BASE));
    BHS("iq_start_next");
    I(A_MOV_REG(7, 5));
    CALL("iq_drop");
    L("iq_start_next");
    I(A_SUB_IMM(5, 5, 12));
    I(A_SUBS_IMM(6, 6, 1));
    BNE("iq_start_vector");
    CALL("kc_card_drop");
    I(A_LDR(0, 4, IQ_ON));
    I(A_CMP_IMM(0, 0));
    BNE("iq_restarted");
    I(A_MOV_IMM(3, 0x1680));
    I(A_STR(0, 3, KA_LITERAL));
    I(A_STR(0, 3, KA_ACCENT));
    I(A_MOV_IMM(0, 1));
    I(A_STR(0, 4, IQ_ON));
    CALL("vd_start");
    RS(5);
    I(A_MOV_IMM(6, RMA_BASE));
    I(A_ADD_IMM(6, 6, VD_BASE - RMA_BASE));
    I(A_LDR(0, 5, RS_KIND));
    I(A_STRB(0, 6, BY(253)));
    I(A_CMP_IMM(0, 0));
    I(COND_EQ(A_LDRB(0, 5, RS_PRINTER)));
    I(COND_EQ(A_STRB(0, 6, BY(245))));
    I(COND_EQ(A_LDRB(0, 5, RS_PRINTER + 1)));
    I(COND_EQ(A_STRB(0, 6, BY(246))));
    I(COND_EQ(A_LDRB(0, 5, RS_PRINTER + 2)));
    I(COND_EQ(A_STRB(0, 6, BY(182))));
    CALL("kc_start");
    I(A_MOV_IMM(12, R2_IOC_BASE));
    I(A_MOV_IMM(0, (20000 - 1) & 0xFF));        /* 2 MHz / 20000 */
    I(A_STRB(0, 12, 0x40));
    I(A_MOV_IMM(0, (20000 - 1) >> 8));
    I(A_STRB(0, 12, 0x44));
    I(A_STRB(0, 12, 0x48));                     /* go */
    I(A_MOV_IMM(0, 0x28));
    I(A_STRB(0, 12, 0x14));                     /* clear old requests */
    I(A_STRB(0, 12, 0x18));                     /* timer 0, vertical sync */
    I(A_MOV_IMM(0, 0x82));
    I(A_STRB(0, 12, 0x28));                     /* keyboard receive, sound */
    CALL("ck_memory");
    CALL("vd_monitor");
    CALL("ck_read");
    CALL("kc_make_vars");
    OW(0, OW_MODULES);
    I(A_LDR(0, 0, 0));
    I(A_CMP_IMM(0, 0));                         /* not after a soft reset */
    TO(0x0B000000u, "md_rom");
    I(A_MOV_IMM(0, 0));
    CALL("rs_mark");
    B("iq_started");
    L("iq_restarted");                          /* the prompt is on the screen */
    I(A_MOV_IMM(11, RMA_BASE));
    I(A_ADD_IMM(11, 11, VD_BASE - RMA_BASE));
    I(A_MOV_IMM(10, 0x780));
    CALL("sp_screen");
    L("iq_started");
    POP(0x5FFFu);
    RET();

    /* Counts a waiting tick or vertical sync, with IRQs off.  Before the
     * prompt it does nothing.  Keeps all registers but r14. */
    L("iq_poll");
    PUSH(0x1003u);
    IQ(12);
    I(A_LDR(0, 12, IQ_ON));
    I(A_CMP_IMM(0, 0));
    BEQ("iq_poll_end");
    I(A_MOV_IMM(0, R2_IOC_BASE));
    I(A_LDRB(0, 0, 0x10));
    I(A_TST_IMM(0, 0x28));
    BEQ("iq_poll_end");
    I(A_AND_IMM(0, 0, 0x28));
    I(A_MOV_IMM(1, R2_IOC_BASE));
    I(A_STRB(0, 1, 0x14));                      /* clear them */
    I(A_TST_IMM(0, 0x08));
    I(COND_NE(A_LDR(1, 12, IQ_VSYNC)));
    I(COND_NE(A_ADD_IMM(1, 1, 1)));
    I(COND_NE(A_STR(1, 12, IQ_VSYNC)));
    I(COND_NE(A_MOV_IMM(12, RMA_BASE)));
    I(COND_NE(A_ADD_IMM(12, 12, VD_BASE - RMA_BASE)));
    I(COND_NE(A_LDR(1, 12, VD_FRAMES)));
    I(COND_NE(A_ADD_IMM(1, 1, 1)));
    I(COND_NE(A_STR(1, 12, VD_FRAMES)));
    IQ(12);
    I(A_TST_IMM(0, 0x20));
    BEQ("iq_poll_end");
    I(A_LDR(1, 12, IQ_OWED));
    I(A_ADD_IMM(1, 1, 1));
    I(A_STR(1, 12, IQ_OWED));
    I(A_MOV_IMM(0, TICKS));
    I(A_LDR(1, 0, 0));
    I(A_ADD_IMM(1, 1, 1));
    I(A_STR(1, 0, 0));
    L("iq_poll_end");
    POP(0x1003u);
    RET();

    /* The sound asks for a buffer while a SWI is busy, or the serial port or the
     * keyboard has a byte.  Escape only makes a note here: iq_keys calls its handler. */
    L("iq_poll_b");
    PUSH(0x5FFFu);
    I(A_MOV_IMM(4, R2_IOC_BASE));
    CALL("iq_serial");
    I(A_LDRB(0, 4, 0x24));
    I(A_TST_IMM(0, 2));
    I(COND_NE(A_MOV_IMM(0, 1)));
    TO(0x1B000000u, "kc_sound");
    I(A_LDRB(0, 4, 0x24));
    I(A_TST_IMM(0, 0x80));
    TO(0x1B000000u, "x_key_scan");
    POP(0x5FFFu);
    RET();

    /* The serial port has a byte, or needs one?  At 19200 baud the next comes in
     * half a millisecond, so this is called again and again in what takes long
     * with IRQs off.  Keeps all registers but r14. */
    L("iq_serial");
    PUSH(0x5001u);
    I(A_MOV_IMM(0, R2_IOC_BASE));
    I(A_LDRB(0, 0, 0x24));
    I(A_TST_IMM(0, 4));
    I(COND_EQ(A_LDMIA(13, 0x9001u)));
    IQ(12);
    I(A_LDR(12, 12, IQ_DEVICES));
    I(A_TST_IMM(12, 1u << 10));                 /* a module drives it? */
    I(COND_NE(A_LDMIA(13, 0x9001u)));
    PUSH(0x000Eu);
    CALL("kc_serial_go");
    POP(0x000Eu);
    POP(0x9001u);

    /* Key r0 has gone down, or up with bit 7: is it one to repeat?  The last
     * one is.  r3 = KEY_STATE.  Uses r0 and r1. */
    L("ks_held");
    I(A_TST_IMM(0, 0x80));
    BNE("ks_let_go");
    static const uint8_t once[] = { 0x00, 0x0F, 0x4C, 0x58, 0x3B, 0x61, 0x5E, 0x60, 0x5D, 0x22, 0x0E };
    for (unsigned i = 0; i < sizeof once; i++) {    /* Escape, Break, Shift ... */
        I(A_CMP_IMM(0, once[i]));
        I(COND_EQ(A_MOV_REG(15, 14)));
    }
    I(A_CMP_IMM(0, 0x6F));                      /* buttons of the mouse */
    I(COND_HI(A_MOV_REG(15, 14)));
    I(A_STRB(0, 3, KEY_HELD));
    I(A_MOV_IMM(0, RMA_BASE));
    I(A_ADD_IMM(0, 0, VD_BASE - RMA_BASE));
    I(A_LDRB(0, 0, BY(196)));
    I(A_MOV_IMM(1, TICKS));
    I(A_LDR(1, 1, 0));
    I(A_ADD_REG(1, 1, 0));
    I(A_STR(1, 3, KEY_DUE));
    RET();
    L("ks_let_go");
    I(A_LDRB(1, 3, KEY_HELD));
    I(A_EOR_IMM(0, 0, 0x80));
    I(A_CMP_R(0, 1));
    I(COND_EQ(A_MOV_IMM(0, 0)));
    I(COND_EQ(A_STRB(0, 3, KEY_HELD)));
    RET();
    /* Each tick: enters the key held down again when it is time, but not if
     * the keyboard has more to say, as that may be that it has been let go.
     * Uses r0-r3. */
    L("ks_repeat");
    I(A_MOV_IMM(3, 0x1600));
    I(A_ADD_IMM(3, 3, KEY_STATE - 0x1600u));
    I(A_LDRB(0, 3, KEY_HELD));
    I(A_CMP_IMM(0, 0));
    I(COND_EQ(A_MOV_REG(15, 14)));
    I(A_LDRB(1, 3, 0));                         /* half of a message */
    I(A_CMP_IMM(1, 0));
    I(COND_NE(A_MOV_REG(15, 14)));
    I(A_MOV_IMM(1, R2_IOC_BASE));
    I(A_LDRB(1, 1, 0x20));
    I(A_TST_IMM(1, 0x80));
    I(COND_NE(A_MOV_REG(15, 14)));
    I(A_MOV_IMM(1, TICKS));
    I(A_LDR(1, 1, 0));
    I(A_LDR(2, 3, KEY_DUE));
    I(A_SUB_REG(2, 1, 2));
    I(A_CMP_IMM(2, 0));
    I(COND_MI(A_MOV_REG(15, 14)));
    I(A_MOV_IMM(2, RMA_BASE));
    I(A_ADD_IMM(2, 2, VD_BASE - RMA_BASE));
    I(A_LDRB(2, 2, BY(196)));                   /* no delay: no repeat */
    I(A_CMP_IMM(2, 0));
    I(COND_EQ(A_MOV_REG(15, 14)));
    I(A_MOV_IMM(2, RMA_BASE));
    I(A_ADD_IMM(2, 2, VD_BASE - RMA_BASE));
    I(A_LDRB(2, 2, BY(197)));
    I(A_CMP_IMM(2, 0));
    I(COND_EQ(A_MOV_IMM(2, 1)));
    I(A_ADD_REG(1, 1, 2));
    I(A_STR(1, 3, KEY_DUE));
    TO(0xEA000000u, "x_key_feed");

    /* The bytes of a floppy disc's sector come and go by FIQ, between the
     * controller's data register and r9.  In FIQ mode, r8 = controller, r10 =
     * bytes left, r12 = IOC, r13 = 1 to write: fdc_start in c/calls.S. */
    L("fq_fiq");
    I(A_CMP_IMM(13, 0));
    I(COND_EQ(A_LDRB(11, 8, 12)));
    I(COND_EQ(A_STRB_POST(11, 9, 1)));
    I(COND_NE(A_LDRB_POST(11, 9, 1)));
    I(COND_NE(A_STRB(11, 8, 12)));
    I(A_SUBS_IMM(10, 10, 1));
    I(COND_EQ(A_STRB(10, 12, 0x38)));           /* that was all */
    I(0xE25EF004u);                             /* SUBS pc, r14, #4 */
    /* The IRQ vector. */
    L("iq_irq");
    I(A_SUB_IMM(14, 14, 4));
    PUSH(0x500Fu);
    TEQP(PSR_I | 3);
    PUSH(0x4FF0u);
    I(A_MOV_IMM(12, R2_IOC_BASE));
    I(A_LDRB(4, 12, 0x14));
    I(A_LDRB(5, 12, 0x24));
    IQ(6);                                      /* OS_ClaimDeviceVector */
    I(A_LDR(6, 6, IQ_DEVICES));
    I(A_CMP_IMM(6, 0));
    BNE("iq_device");
    L("iq_no_device");
    I(A_AND_IMM(4, 4, 0x2C));
    I(A_AND_IMM(5, 5, 0x86));
    I(A_ORR_REG(4, 4, 5));
    I(A_CMP_IMM(4, 0));
    I(COND_EQ(A_MOV_IMM(12, V_IRQ)));
    TO(0x0B000000u, "iq_vector");
    CALL("iq_poll");
    /* The program's last error must survive the routines called here. */
    I(A_MOV_IMM(4, 0x1A00));
    I(A_LDR(5, 4, 0));
    I(A_LDR(6, 4, 4));
    I(A_LDR(7, 4, 8));
    PUSH(0x00F0u);
    I(A_MOV_IMM(0, R2_IOC_BASE));
    I(A_LDRB(0, 0, 0x24));
    I(A_TST_IMM(0, 4));                         /* the serial port */
    TO(0x1B000000u, "kc_serial_go");
    CALL("iq_keys");
    CALL("iq_serial");
    I(A_MOV_IMM(0, R2_IOC_BASE));
    I(A_LDRB(0, 0, 0x14));
    I(A_TST_IMM(0, 4));                         /* the printer has a character */
    TO(0x1B000000u, "kc_print_go");
    I(A_MOV_IMM(0, R2_IOC_BASE));
    I(A_LDRB(0, 0, 0x24));
    I(A_TST_IMM(0, 2));                         /* the sound has a new buffer */
    I(COND_NE(A_MOV_IMM(0, 0)));
    TO(0x1B000000u, "kc_sound");
    CALL("iq_serial");
    CALL("iq_pass");
    POP(0x00F0u);
    I(A_STR(5, 4, 0));
    I(A_STR(6, 4, 4));
    I(A_STR(7, 4, 8));
    POP(0x4FF0u);
    TEQP(PSR_I | 2);
    /* A callback, if this goes back to USR mode with IRQs enabled. */
    I(A_LDR(0, 13, 20));
    I(A_TST_IMM(0, 3));
    I(COND_EQ(A_TST_IMM(0, PSR_I)));
    BNE("iq_return");
    IQ(1);
    I(A_LDR(0, 1, IQ_CALL));
    I(A_CMP_IMM(0, 0));
    BEQ("iq_return");
    I(A_LDR(0, 13, 20));
    I(A_STR(0, 1, IQ_RETURN));
    I(A_LDMIA(13, 0x500Fu));
    TEQP(PSR_I | 3);
    IQ(14);
    I(A_LDR(14, 14, IQ_RETURN));
    B("iq_callback");
    L("iq_return");
    I(0xE8FD900Fu);                             /* LDMFD r13!,{r0-r3,r12,pc}^ */

    /* r4, r5 = IOC requests, r6 = claimed devices, r12 = IOC.  The highest
     * device that asks gets the interrupt, with r3 = IOC. */
    L("iq_device");
    I(A_ORR_REG_LSL(7, 4, 5, 8));
    I(A_TST_REG(7, 6));
    BEQ("iq_no_device");
    I(A_AND_REG(7, 7, 6));
    I(A_MOV_IMM(8, V_DEVICE + 16));
    I(A_MOV_LSL(7, 7, 15));
    L("iq_device_next");
    I(A_SUB_IMM(8, 8, 1));
    I(0xE1B07087u);                             /* MOVS r7, r7, LSL #1 */
    TO(0x5A000000u, "iq_device_next");          /* BPL */
    I(A_CMP_IMM(8, V_DEVICE + 13));             /* expansion cards */
    I(COND_NE(A_CMP_IMM(8, V_DEVICE + 8)));
    I(COND_EQ(A_SUB_IMM(0, 8, V_DEVICE)));
    BEQ("iq_card");
    I(A_MOV_REG(3, 12));
    I(A_MOV_REG(12, 8));
    CALL("iq_vector");
    B("iq_device_done");
    L("iq_card");
    CALL("kc_card_irq");
    L("iq_device_done");
    I(A_MOV_IMM(12, R2_IOC_BASE));
    I(A_LDRB(4, 12, 0x14));
    I(A_LDRB(5, 12, 0x24));
    B("iq_no_device");
    /* OS_ClaimDeviceVector and OS_ReleaseDeviceVector: r0 = device, r1 =
     * routine, r2 = its r12. */
    L("iq_claim_device");
    I(A_BIC_IMM(4, 0, 0x80000000u));
    I(A_CMP_IMM(4, 16));
    FAIL_IF(IF_HS, E_VECTOR);
    I(A_CMP_IMM(4, 13));
    I(COND_NE(A_CMP_IMM(4, 8)));
    BEQ("ks_card_claim");
    IQ(5);
    I(A_LDR(6, 5, IQ_DEVICES));
    I(A_MOV_IMM(7, 1));
    I(0xE1866417u);                             /* ORR r6, r6, r7, LSL r4 */
    I(A_STR(6, 5, IQ_DEVICES));
    I(A_ADD_IMM(0, 4, V_DEVICE));
    CALL("iq_find");
    I(A_CMP_IMM(7, 0));
    TO(0x1B000000u, "iq_drop");
    B("iq_add");
    L("iq_release_device");
    I(A_BIC_IMM(4, 0, 0x80000000u));
    I(A_AND_IMM(4, 4, 15));
    I(A_CMP_IMM(4, 13));
    I(COND_NE(A_CMP_IMM(4, 8)));
    BEQ("ks_card_claim");
    I(A_ADD_IMM(0, 4, V_DEVICE));
    CALL("iq_find");
    I(A_CMP_IMM(7, 0));
    FAIL_IF(IF_EQ, E_NOVECTOR);
    CALL("iq_drop");
    I(A_MOV_IMM(6, IQ_NVEC));                   /* none left? */
    IQ(5);
    I(A_ADD_IMM(7, 5, IQ_VECTORS));
    I(A_ADD_IMM(8, 0, 1));
    L("iq_release_next");
    I(A_LDR(9, 7, 0));
    I(A_CMP_R(9, 8));
    BEQ("oc_ret");
    I(A_ADD_IMM(7, 7, 12));
    I(A_SUBS_IMM(6, 6, 1));
    BNE("iq_release_next");
    I(A_LDR(6, 5, IQ_DEVICES));
    I(A_MOV_IMM(7, 1));
    I(0xE1C66417u);                             /* BIC r6, r6, r7, LSL r4 */
    I(A_STR(6, 5, IQ_DEVICES));
    B("oc_ret");

    /* OS_AddCallBack: r0 = routine, r1 = its r12, called once when a SWI
     * returns to the program or the prompt waits. */
    L("iq_add_callback");
    IQ(4);
    I(A_MOV_IMM(5, IQ_NADDED));
    L("iq_add_callback_next");
    I(A_LDR(6, 4, IQ_ADDED));
    I(A_CMP_IMM(6, 0));
    I(COND_EQ(A_STR(0, 4, IQ_ADDED)));
    I(COND_EQ(A_STR(1, 4, IQ_ADDED + 4)));
    BEQ("oc_ret");
    I(A_ADD_IMM(4, 4, 8));
    I(A_SUBS_IMM(5, 5, 1));
    BNE("iq_add_callback_next");
    FAIL(E_RMA);
    /* Calls them.  Keeps all registers but r14. */
    L("iq_added");
    PUSH(0x5FFFu);
    I(A_MOV_IMM(7, 0x1A00));                    /* the last error stays */
    I(A_LDM_NOWB(7, 0x0007u));
    PUSH(0x0007u);
    L("iq_added_next");
    IQ(4);
    I(A_LDR(5, 4, IQ_ADDED));
    I(A_LDR(12, 4, IQ_ADDED + 4));
    I(A_CMP_IMM(5, 0));
    BEQ("iq_added_end");
    for (uint32_t i = 0; i < (IQ_NADDED - 1) * 8; i += 4) {
        I(A_LDR(6, 4, IQ_ADDED + 8 + i));
        I(A_STR(6, 4, IQ_ADDED + i));
    }
    I(A_MOV_IMM(6, 0));
    I(A_STR(6, 4, IQ_ADDED + (IQ_NADDED - 1) * 8));
    I(A_MOV_REG(14, 15));
    I(A_MOV_REG(15, 5));
    TEQP(PSR_I | 3);
    B("iq_added_next");
    L("iq_added_end");
    POP(0x0007u);
    I(A_MOV_IMM(7, 0x1A00));
    I(A_STMIA(7, 0x0007u));
    POP(0x5FFFu);
    RET();

    /* End of a SWI, for the return address in r14: passes on the ticks that
     * were counted in SWIs, or a program that does little else would keep
     * them waiting; and does the callback if one is wanted.  Both only on the
     * way to USR mode with IRQs enabled.  r11 and r12 are on the stack. */
    L("iq_swi_end");
    I(A_TST_IMM(14, 3));
    I(COND_EQ(A_TST_IMM(14, PSR_I)));
    BNE("iq_swi_return");
    IQ(12);
    I(A_LDR(12, 12, IQ_OWED));
    I(A_CMP_IMM(12, 0));
    BEQ("iq_swi_passed");
    PUSH(0x40F0u);
    I(A_MOV_IMM(4, 0x1A00));                    /* the last error, as above */
    I(A_LDR(5, 4, 0));
    I(A_LDR(6, 4, 4));
    I(A_LDR(7, 4, 8));
    CALL("iq_pass");
    I(A_STR(5, 4, 0));
    I(A_STR(6, 4, 4));
    I(A_STR(7, 4, 8));
    POP(0x40F0u);
    L("iq_swi_passed");
    IQ(12);
    I(A_LDR(12, 12, IQ_ADDED));
    I(A_CMP_IMM(12, 0));
    BEQ("iq_swi_added");
    PUSH(0x4000u);
    CALL("iq_added");
    POP(0x4000u);
    L("iq_swi_added");
    IQ(12);
    I(A_LDR(12, 12, IQ_CALL));
    I(A_CMP_IMM(12, 0));
    BEQ("iq_swi_return");
    POP(0x1800u);
    B("iq_callback");
    L("iq_swi_return");
    POP(0x1800u);
    I(A_MOVS_PC_R14);

    /* Calls the callback handler in SVC mode with IRQs off, after storing
     * r0-r15 in its buffer.  It returns to the program by loading them. */
    L("iq_callback");
    PUSH(0x1800u);
    IQ(12);
    I(A_MOV_IMM(11, 0));
    I(A_STR(11, 12, IQ_CALL));
    I(A_MOV_IMM(12, 0x1700));
    I(A_LDR(11, 12, 0xF4));                     /* environment slot 7 */
    I(A_CMP_IMM(11, 0));
    I(COND_NE(A_LDR(12, 12, 0xFC)));
    I(COND_NE(A_CMP_IMM(12, 0)));               /* no buffer */
    I(COND_EQ(A_LDMIA(13, 0x1800u)));
    I(COND_EQ(A_MOVS_PC_R14));
    I(A_STMIA(12, 0x07FFu));
    POP(0x0003u);                               /* the program's r11, r12 */
    I(A_STMIA(12, 0x0003u));
    I(0xE8CC6000u);                             /* STMIA r12,{r13,r14}^ */
    I(0xE1A00000u);
    I(A_STR(14, 12, 8));
    I(A_MOV_IMM(0, 0x1700));
    I(A_LDR(1, 0, 0xF4));
    I(A_LDR(12, 0, 0xF8));
    SVC_SP(c, pc);
    I(A_MOV_REG(15, 1));

    /* Reads the keyboard; calls the escape handler if Escape was pressed.
     * Keeps all registers but r14. */
    L("iq_keys");
    PUSH(0x5FFFu);
    CALL("x_key_scan");
    IQ(4);
    I(A_LDR(0, 4, IQ_ESCAPE));
    I(A_CMP_IMM(0, 0));
    I(COND_NE(A_MOV_IMM(0, 0)));
    I(COND_NE(A_STR(0, 4, IQ_ESCAPE)));
    TO(0x1B000000u, "iq_escape");
    POP(0x5FFFu);
    RET();

    /* Starts the ROM again, as the reset switch does, but the devices have to be
     * quiet first.  r3 bit 2 set: Ctrl is down, a hard reset. */
    L("iq_reset");
    TEQP(PSR_I | PSR_F | 3);
    SVC_SP(c, pc);
    PUSH(0x0008u);
    IQ(1);
    I(A_LDR(1, 1, IQ_ON));
    I(A_CMP_IMM(1, 0));
    I(COND_NE(A_MOV_IMM(1, 0x45)));             /* Service_PreReset */
    TO(0x1B000000u, "md_services");
    IQ(1);
    I(A_LDR(1, 1, IQ_ON));
    I(A_CMP_IMM(1, 0));
    TO(0x1B000000u, "kc_card_settle");
    POP(0x0008u);
    I(A_AND_IMM(0, 3, 4));
    I(A_CMP_IMM(0, 0));
    TO(0x1B000000u, "rs_mark");
    I(A_MOV_IMM(1, RMA_BASE));
    I(A_ADD_IMM(1, 1, VD_BASE - RMA_BASE));
    I(A_LDRB(0, 1, BY(200)));                   /* OS_Byte 200: as if it */
    I(A_BIC_IMM(0, 0, 1));                      /* were switched on */
    I(A_CMP_IMM(0, 2));
    RS(1);
    I(A_MOV_IMM(0, 0));
    I(COND_EQ(A_STR(0, 1, RS_MARK)));
    I(A_MOV_IMM(12, R2_IOC_BASE));
    I(A_MOV_IMM(0, 0));
    I(A_STRB(0, 12, 0x18));
    I(A_STRB(0, 12, 0x28));
    I(A_STRB(0, 12, 0x38));
    I(A_MOV_IMM(0, 0x100));                     /* control register of the MEMC */
    I(A_LDR(0, 0, 0x14));
    I(A_BIC_IMM(0, 0, 0x800));                  /* sound DMA off */
    I(A_STR(0, 0, 0));
    I(A_MOV_IMM(0, ROM_BASE_ADDR));             /* a branch, as seen from 0 */
    I(A_LDR(0, 0, 0));
    I(A_MOV_LSL(0, 0, 8));
    I(A_LSR_IMM(0, 0, 6));
    I(A_ADD_IMM(15, 0, 8));

    /* Calls the escape handler: r11 bit 6 set, r12 = its workspace.  It
     * returns 1 in r12 to ask for a callback.  Keeps r13 only. */
    L("iq_escape");
    PUSH(0x4000u);
    I(A_MOV_IMM(3, 0x1800));
    I(A_LDR(4, 3, 0x0C));                       /* environment slot 9 */
    I(A_CMP_IMM(4, 0));
    BEQ("iq_escape_end");
    I(A_LDR(12, 3, 0x10));
    I(A_MOV_IMM(11, 0x40));
    I(A_MOV_REG(14, 15));
    I(A_MOV_REG(15, 4));
    CALL("iq_ask");
    L("iq_escape_end");
    POP(0x4000u);
    RET();

    /* A handler returned r12: 1 asks for a callback.  Uses r0. */
    L("iq_ask");
    I(A_CMP_IMM(12, 1));
    I(COND_NE(A_MOV_REG(15, 14)));
    IQ(0);
    I(A_STR(12, 0, IQ_CALL));
    RET();

    /* Passes on the ticks and vertical syncs counted so far: after a load from a
     * disc there are many, and the sound cannot wait for all of them. */
    L("iq_pass");
    PUSH(0x5FFFu);
    IQ(4);
    I(A_LDR(0, 4, IQ_BUSY));
    I(A_CMP_IMM(0, 0));
    BNE("iq_pass_end");
    I(A_MOV_IMM(0, 1));
    I(A_STR(0, 4, IQ_BUSY));
    L("iq_pass_tick");
    I(A_LDR(0, 4, IQ_OWED));
    I(A_SUBS_IMM(0, 0, 1));
    BMI("iq_pass_sync");
    I(A_STR(0, 4, IQ_OWED));
    CALL("iq_tick");
    CALL("iq_poll");
    CALL("iq_poll_b");
    B("iq_pass_tick");
    L("iq_pass_sync");
    I(A_LDR(0, 4, IQ_VSYNC));
    I(A_SUBS_IMM(0, 0, 1));
    BMI("iq_pass_done");
    I(A_STR(0, 4, IQ_VSYNC));
    CALL("kc_vsync");
    CALL("iq_poll");
    CALL("iq_poll_b");
    I(A_MOV_IMM(0, EV_VSYNC));
    CALL("iq_event");
    B("iq_pass_sync");
    L("iq_pass_done");
    I(A_MOV_IMM(0, 0));
    I(A_STR(0, 4, IQ_BUSY));
    L("iq_pass_end");
    POP(0x5FFFu);
    RET();

    /* One tick: the interval timer, the routines that are due, then TickerV.
     * Keeps r4. */
    L("iq_tick");
    PUSH(0x4010u);
    CALL("ks_repeat");
    CALL("kc_print_go");
    CALL("iq_serial");
    OW(5, OW_INTERVAL);
    I(A_LDM_NOWB(5, 0x0006u));
    I(A_ADD_IMM(1, 1, 1));
    I(A_CMP_IMM(1, 0));
    I(COND_EQ(A_ADD_IMM(2, 2, 1)));
    I(A_AND_IMM(2, 2, 0xFF));
    I(A_STMIA(5, 0x0006u));
    I(COND_EQ(A_CMP_IMM(2, 0)));
    I(COND_EQ(A_MOV_IMM(0, EV_TIMER)));
    TO(0x0B000000u, "iq_event");
    I(A_ADD_IMM(5, 4, IQ_TICKERS));
    I(A_MOV_IMM(6, IQ_NTICK));
    L("iq_tick_next");
    I(A_LDR(7, 5, 4));
    I(A_CMP_IMM(7, 0));
    BEQ("iq_tick_skip");
    I(A_MOV_IMM(0, TICKS));
    I(A_LDR(0, 0, 0));
    I(A_LDR(1, 5, 0));
    I(A_SUB_REG(0, 0, 1));
    I(A_CMP_IMM(0, 0));
    BMI("iq_tick_skip");
    I(A_LDR(2, 5, 12));
    I(A_CMP_IMM(2, 0));
    I(COND_NE(A_ADD_REG(1, 1, 2)));
    I(COND_NE(A_STR(1, 5, 0)));
    I(COND_EQ(A_STR(2, 5, 4)));                 /* once only */
    I(A_LDR(12, 5, 8));
    PUSH(0x0060u);
    I(A_MOV_REG(14, 15));
    I(A_MOV_REG(15, 7));
    POP(0x0060u);
    L("iq_tick_skip");
    I(A_ADD_IMM(5, 5, 16));
    I(A_SUBS_IMM(6, 6, 1));
    BNE("iq_tick_next");
    CALL("iq_serial");
    I(A_MOV_IMM(12, V_TICKER));
    CALL("iq_vector");
    POP(0x4010u);
    RET();

    /* Event r0 with r1, r2 as its arguments, if it is enabled: EventV, then
     * the event handler.  Keeps all registers but r14. */
    L("iq_event");
    PUSH(0x5FFFu);
    I(A_MOV_IMM(3, 0x1A00));
    I(A_LDR(3, 3, EVENT_MASK));
    I(A_MOV_IMM(4, 1));
    I(A_MOV_LSL_REG(4, 4, 0));
    I(A_TST_REG(3, 4));
    BEQ("iq_event_end");
    I(A_LDR(3, 13, 12));
    I(A_LDR(4, 13, 16));
    I(A_MOV_IMM(12, V_EVENT));
    CALL("iq_vector");
    I(A_CMP_IMM(12, 0));
    BNE("iq_event_end");
    I(A_MOV_IMM(3, 0x1800));
    I(A_LDR(4, 3, 0x18));                       /* environment slot 10 */
    I(A_CMP_IMM(4, 0));
    BEQ("iq_event_end");
    I(A_LDR(12, 3, 0x1C));
    I(A_MOV_REG(14, 15));
    I(A_MOV_REG(15, 4));
    CALL("iq_ask");
    L("iq_event_end");
    POP(0x5FFFu);
    RET();

    /* Calls the claimants of vector r12, the latest first, with r0-r9 and
     * their own r12.  One returns to r14 to pass the call on, or to the
     * address on the stack to keep it.  Returns r12 = 1 if one kept it; r10
     * is used, r0-r9 are what they left.  They also get the caller's r11.
     * One may first call the rest, and the ROM's routine, with an address of its
     * own on the stack: r10 tells who is next, so it is to be kept for that. */
    L("iq_vector");
    PUSH(0x4800u);
    IQ(10);                                     /* for once */
    I(A_LDR(11, 10, IQ_FLAGS));
    I(A_ORR_REG(12, 12, 11));
    I(A_MOV_IMM(11, 0));
    I(A_STR(11, 10, IQ_FLAGS));
    PUSH(0x1000u);
    I(A_MOV_IMM(11, (IQ_NVEC - 1) * 12));
    L("iq_vector_next");
    IQ(10);
    I(A_ADD_IMM(10, 10, IQ_VECTORS));
    I(A_ADD_REG(10, 10, 11));
    PUSH(0x0800u);
    I(A_LDR(11, 10, 0));
    I(A_LDR(12, 13, 4));
    I(A_BIC_IMM(12, 12, 0xC0000000u));
    I(A_ADD_IMM(12, 12, 1));
    I(A_CMP_R(11, 12));
    BNE("iq_vector_skip");
    I(A_LDR(11, 13, 8));
    CALL("iq_vector_call");
    uint32_t kept = ra_label(ra, "iq_vector_kept", ROM_BASE_ADDR + (uint32_t)(c - rom) * 4);
    I(A_MOV_IMM(12, 1));
    I(A_ADD_IMM(13, 13, 12));
    POP(0x8000u);
    L("iq_vector_call");
    PUSH(0x4000u);
    I(A_LDR(14, 13, 8));
    I(A_AND_IMM(14, 14, 0xC0000000u));
    I(A_ORR_REG(10, 10, 14));
    I(A_MOV_REG(12, 10));
    L("iq_vector_enter");
    I(A_BIC_IMM(12, 12, 0xC0000000u));
    I(A_LDR(14, 12, 4));
    PUSH(0x4000u);
    I(A_LDR(12, 12, 8));
    I(A_ADDS_REG(14, 10, 10));                  /* C and V */
    I(A_MOV_REG(14, 15));
    POP(0x8000u);
    /* passed on */
    I(A_LDR(14, 13, 0));
    I(A_BIC_IMM(14, 14, 0xFC000003u));
    I(A_SUB_IMM(12, 15, ROM_BASE_ADDR + (uint32_t)(c - rom) * 4 + 8 - kept));
    I(A_CMP_R(14, 12));
    BNE("iq_vector_rest");
    I(A_ADD_IMM(13, 13, 4));
    L("iq_vector_skip");
    POP(0x0800u);
    I(A_SUBS_IMM(11, 11, 12));
    TO(0x5A000000u, "iq_vector_next");          /* BPL */
    I(A_MOV_IMM(12, 0));
    I(A_ADD_IMM(13, 13, 8));
    POP(0x8000u);

    /* From the dispatcher, r12 = the number of a SWI up to &46: its vector,
     * if it has one that is claimed.  The claimants get the caller's r0-r9.
     * If none keeps the call, the ROM's own routine follows. */
    static const uint8_t vectors[][2] = {        /* SWI, vector */
        { OS_WriteC, 0x03 }, { OS_ReadC, 0x04 }, { OS_CLI, 0x05 }, { OS_Byte, 0x06 },
        { OS_Word, 0x07 }, { OS_File, 0x08 }, { OS_Args, 0x09 }, { OS_BGet, 0x0A },
        { OS_BPut, 0x0B }, { OS_GBPB, 0x0C }, { OS_Find, 0x0D }, { OS_ReadLine, 0x0E },
        { 0x29, 0x0F }, { 0x1C, 0x1A }, { 0x33, 0x1D }, { 0x40, 0x1E }, { 0x2E, 0x1F } };
    /* The claimants before the one whose entry is at r10; then its SWI. */
    L("iq_vector_rest");
    I(A_BIC_IMM(12, 10, 0xC0000000u));
    IQ(14);
    I(A_ADD_IMM(14, 14, IQ_VECTORS));
    I(A_SUB_REG(14, 12, 14));
    I(A_CMP_IMM(14, IQ_NVEC * 12));
    I(COND_CS(A_LDR_POST(15, 13, 4)));          /* r10 is not one */
    PUSH(0x0300u);
    I(A_LDR(9, 12, 0));
    L("iq_rest_next");
    I(A_SUBS_IMM(14, 14, 12));
    BMI("iq_rest_none");
    I(A_SUB_IMM(12, 12, 12));
    I(A_LDR(8, 12, 0));
    I(A_CMP_R(8, 9));
    BNE("iq_rest_next");
    POP(0x0300u);
    I(A_AND_IMM(10, 10, 0xC0000000u));
    I(A_ORR_REG(10, 10, 12));
    B("iq_vector_enter");
    L("iq_rest_none");
    I(A_MOV_REG(12, 9));
    POP(0x0300u);
    IQ(14);
    I(A_STR(12, 14, IQ_DIRECT));
    for (unsigned i = 0; i < sizeof vectors / 2; i++) {
        I(A_CMP_IMM(12, vectors[i][1] + 1u));
        I(COND_EQ(A_SWI(vectors[i][0] | OS_X)));
        if (i % 6 == 5) I(COND_EQ(A_LDR_POST(15, 13, 4)));
    }
    POP(0x8000u);
    L("iq_swi");
    IQ(4);
    I(A_LDR(5, 4, IQ_CLAIMED));
    I(A_CMP_IMM(5, 0));
    BEQ("iq_swi_default");
    I(A_MOV_IMM(5, 0));
    for (unsigned i = 0; i < sizeof vectors / 2; i++) {
        I(A_CMP_IMM(12, vectors[i][0]));
        I(COND_EQ(A_MOV_IMM(5, vectors[i][1])));
    }
    I(A_LDR(6, 4, IQ_DIRECT));
    I(A_SUB_IMM(6, 6, 1));
    I(A_CMP_R(5, 6));
    I(COND_EQ(A_MOV_IMM(6, 0)));
    I(COND_EQ(A_STR(6, 4, IQ_DIRECT)));
    BEQ("iq_swi_default");
    I(A_CMP_IMM(5, 0));
    BNE("iq_swi_call");
    /* Text goes through WrchV one character at a time. */
    I(A_CMP_IMM(12, OS_Write0));
    I(COND_EQ(A_MOV_REG(6, 0)));
    BEQ("iq_text");
    I(A_CMP_IMM(12, OS_WriteN));
    I(COND_EQ(A_MOV_REG(6, 0)));
    I(COND_EQ(A_MOV_REG(7, 1)));
    BEQ("iq_text_n");
    I(A_CMP_IMM(12, OS_NewLine));
    BEQ("iq_text_line");
    I(A_CMP_IMM(12, OS_WriteS));
    BNE("iq_swi_default");
    I(A_LDR(6, 13, F_LR));
    I(A_BIC_IMM(6, 6, 0xFC000003u));
    L("iq_text");
    I(A_LDRB_POST(0, 6, 1));
    I(A_CMP_IMM(0, 0));
    BEQ("iq_text_end");
    I(A_SWI(OS_WriteC | OS_X));
    TO(0x7A000000u, "iq_text");
    B("oc_ret");
    L("iq_text_end");
    I(A_LDR(12, 13, F_NUM));
    I(A_AND_IMM(12, 12, 0xFF));
    I(A_CMP_IMM(12, OS_Write0));
    I(COND_EQ(A_STR(6, 13, F_R0)));
    BEQ("oc_ret");
    I(A_LDR(7, 13, F_LR));
    I(A_AND_IMM(7, 7, 0xFC000003u));
    I(A_ADD_IMM(6, 6, 3));
    I(A_BIC_IMM(6, 6, 3));
    I(A_ORR_REG(6, 6, 7));
    I(A_STR(6, 13, F_LR));
    B("oc_ret");
    L("iq_text_n");
    I(A_SUBS_IMM(7, 7, 1));
    BLO("oc_ret");
    I(A_LDRB_POST(0, 6, 1));
    I(A_SWI(OS_WriteC | OS_X));
    TO(0x7A000000u, "iq_text_n");
    B("oc_ret");
    L("iq_text_line");
    I(A_MOV_IMM(0, 10));
    I(A_SWI(OS_WriteC | OS_X));
    BVS("oc_ret");
    I(A_MOV_IMM(0, 13));
    I(A_SWI(OS_WriteC | OS_X));
    B("oc_ret");
    L("iq_swi_call");
    I(A_MOV_REG(12, 5));
    I(A_LDM_NOWB(13, 0x03F0u));
    CALL("iq_vector");
    I(A_MOV_REG(10, 15));                       /* the claimant's flags */
    I(A_MOV_REG(11, 13));
    I(A_STMIA(11, 0x03F0u));
    I(A_ADD_IMM(11, 13, F_R0));
    I(A_STMIA(11, 0x000Fu));
    I(A_CMP_IMM(12, 0));
    BNE("md_swi_done");
    I(A_LDR(12, 13, F_NUM));
    I(A_BIC_IMM(12, 12, SWI_KEEP));
    I(A_BIC_IMM(12, 12, OS_X));
    B("iq_swi_default");
    /* A SWI that nobody has: r12 = its number, also in r11 for UKSWIV */
    L("iq_unknown");
    I(A_MOV_REG(11, 12));
    I(A_MOV_IMM(12, V_UNKNOWN));
    I(A_LDM_NOWB(13, 0x03F0u));
    CALL("iq_vector");
    I(A_MOV_REG(10, 15));
    I(A_CMP_IMM(12, 0));
    BNE("md_swi_done");
    I(A_MOV_IMM(4, 0x1800));                    /* the handler of the program: */
    I(A_LDR(10, 4, 0x30));                      /* environment slot 12 */
    I(A_LDR(12, 4, 0x34));
    I(A_LDR(11, 13, F_NUM));
    I(A_BIC_IMM(11, 11, SWI_KEEP));
    I(A_BIC_IMM(11, 11, OS_X));
    I(A_CMP_IMM(10, 0));
    BNE("md_swi_enter");
    B("swi_unknown");
    /* OS_UpCall: a claimant or the handler of the program, slot 16, may keep it. */
    L("iq_upcall");
    I(A_MOV_IMM(4, 0x1800));
    I(A_LDR(10, 4, 0x60));
    I(A_LDR(12, 4, 0x64));
    I(A_CMP_IMM(10, 0));
    BEQ("oc_ret");
    B("md_swi_enter");
    /* OS_CallAVector: r9 = vector.  Then its SWI's own routine, if any. */
    L("iq_call_vector");
    I(A_LDR(9, 13, F_R4 + 20));
    I(A_CMP_IMM(9, IQ_NVECTOR));
    FAIL_IF(IF_HS, E_VECTOR);
    I(A_LDR(4, 13, F_LR));
    I(A_AND_IMM(5, 4, C_FLAG));
    I(A_CMP_IMM(5, 0));
    I(COND_NE(A_MOV_IMM(5, 0xC0000000u)));
    I(A_TST_IMM(4, 0x10000000u));               /* V */
    I(COND_NE(A_EOR_IMM(5, 5, 0x40000000u)));
    IQ(4);
    I(A_STR(5, 4, IQ_FLAGS));
    I(A_LDR(4, 13, F_NUM));
    I(A_AND_IMM(4, 4, OS_X));
    I(A_MOV_IMM(12, 0xFF));
    for (unsigned i = 0; i < sizeof vectors / 2; i++) {
        I(A_CMP_IMM(9, vectors[i][1]));
        I(COND_EQ(A_MOV_IMM(12, vectors[i][0])));
    }
    I(A_CMP_IMM(12, 0xFF));
    I(COND_NE(A_ORR_REG(4, 4, 12)));
    I(COND_NE(A_STR(4, 13, F_NUM)));
    I(COND_NE(A_MOV_REG(5, 9)));
    BNE("iq_swi_call");
    I(A_MOV_REG(12, 9));
    I(A_LDM_NOWB(13, 0x03F0u));
    CALL("iq_vector");
    I(A_MOV_REG(10, 15));
    I(A_CMP_IMM(12, 0));
    BNE("md_swi_done");
    PUSH(0x03FFu);                              /* those of the buffers have a routine */
    I(A_MOV_REG(0, 13));
    I(A_LDR(1, 13, 40 + F_R4 + 20));
    I(A_LDR(2, 13, 40 + F_LR));
    CALL("kc_unhooked");
    I(A_MOV_REG(10, 0));
    POP(0x03FFu);
    B("md_swi_done");

    /* Removes the vector entry at r7, moving the later ones down.  Uses
     * r7-r10. */
    L("iq_drop");
    IQ(10);
    I(A_ADD_IMM(10, 10, IQ_VECTORS + (IQ_NVEC - 1) * 12));
    L("iq_drop_next");
    I(A_CMP_R(7, 10));
    I(COND_CS(A_MOV_IMM(8, 0)));
    I(COND_CS(A_STR(8, 7, 0)));
    I(COND_CS(A_MOV_REG(15, 14)));
    for (uint32_t i = 0; i < 12; i += 4) {
        I(A_LDR(8, 7, 12 + i));
        I(A_STR(8, 7, i));
    }
    I(A_ADD_IMM(7, 7, 12));
    B("iq_drop_next");

    /* ---- SWIs ---- */

    /* OS_Claim, OS_AddToVector and OS_Release: r0 = vector, r1 = routine,
     * r2 = its r12.  OS_Claim first removes an entry just like the new one. */
    L("iq_claim");
    I(A_CMP_IMM(0, IQ_NVECTOR));
    FAIL_IF(IF_HS, E_VECTOR);
    CALL("iq_find");
    I(A_CMP_IMM(7, 0));
    TO(0x1B000000u, "iq_drop");
    B("iq_add");
    L("iq_add_swi");
    I(A_CMP_IMM(0, IQ_NVECTOR));
    FAIL_IF(IF_HS, E_VECTOR);
    L("iq_add");
    IQ(7);
    I(A_ADD_IMM(7, 7, IQ_VECTORS));
    I(A_MOV_IMM(8, IQ_NVEC));
    L("iq_add_next");
    I(A_LDR(9, 7, 0));
    I(A_CMP_IMM(9, 0));
    BEQ("iq_add_here");
    I(A_ADD_IMM(7, 7, 12));
    I(A_SUBS_IMM(8, 8, 1));
    BNE("iq_add_next");
    FAIL(E_RMA);
    L("iq_add_here");
    I(A_STR(1, 7, 4));
    I(A_STR(2, 7, 8));
    I(A_ADD_IMM(9, 0, 1));
    I(A_STR(9, 7, 0));
    IQ(7);
    I(A_STR(9, 7, IQ_CLAIMED));
    B("oc_ret");
    L("iq_release");
    CALL("iq_find");
    I(A_CMP_IMM(7, 0));
    FAIL_IF(IF_EQ, E_NOVECTOR);
    CALL("iq_drop");
    B("oc_ret");
    /* r7 = latest entry for r0-r2, or 0.  Uses r8-r10. */
    L("iq_find");
    IQ(10);
    I(A_ADD_IMM(10, 10, IQ_VECTORS));
    I(A_ADD_IMM(7, 10, IQ_NVEC * 12));
    I(A_ADD_IMM(8, 0, 1));
    L("iq_find_next");
    I(A_CMP_R(7, 10));
    I(COND_EQ(A_MOV_IMM(7, 0)));
    I(COND_EQ(A_MOV_REG(15, 14)));
    I(A_SUB_IMM(7, 7, 12));
    I(A_LDR(9, 7, 0));
    I(A_CMP_R(9, 8));
    I(COND_EQ(A_LDR(9, 7, 4)));
    I(COND_EQ(A_CMP_R(9, 1)));
    I(COND_EQ(A_LDR(9, 7, 8)));
    I(COND_EQ(A_CMP_R(9, 2)));
    BNE("iq_find_next");
    RET();

    /* OS_CallAfter, OS_CallEvery: r0 = centiseconds, r1 = routine, r2 = its
     * r12.  OS_CallEvery repeats every r0 + 1.  OS_RemoveTickerEvent: r0 =
     * routine, r1 = its r12. */
    L("iq_every");
    I(A_ADD_IMM(3, 0, 1));
    I(A_MOV_REG(0, 3));
    B("iq_ticker");
    L("iq_after");
    I(A_MOV_IMM(3, 0));
    L("iq_ticker");
    I(A_CMP_IMM(0, 0));
    FAIL_IF(0x4A000000u, E_TIME);
    IQ(7);
    I(A_ADD_IMM(7, 7, IQ_TICKERS));
    I(A_MOV_IMM(8, IQ_NTICK));
    L("iq_ticker_next");
    I(A_LDR(9, 7, 4));
    I(A_CMP_IMM(9, 0));
    BEQ("iq_ticker_here");
    I(A_ADD_IMM(7, 7, 16));
    I(A_SUBS_IMM(8, 8, 1));
    BNE("iq_ticker_next");
    FAIL(E_RMA);
    L("iq_ticker_here");
    I(A_MOV_IMM(9, TICKS));
    I(A_LDR(9, 9, 0));
    I(A_ADD_REG(9, 9, 0));
    I(A_STR(9, 7, 0));
    I(A_STR(2, 7, 8));
    I(A_STR(3, 7, 12));
    I(A_STR(1, 7, 4));
    B("oc_ret");
    L("iq_remove");
    IQ(7);
    I(A_ADD_IMM(7, 7, IQ_TICKERS));
    I(A_MOV_IMM(8, IQ_NTICK));
    L("iq_remove_next");
    I(A_LDR(9, 7, 4));
    I(A_CMP_R(9, 0));
    I(COND_EQ(A_LDR(9, 7, 8)));
    I(COND_EQ(A_CMP_R(9, 1)));
    I(COND_EQ(A_MOV_IMM(9, 0)));
    I(COND_EQ(A_STR(9, 7, 4)));
    BEQ("oc_ret");
    I(A_ADD_IMM(7, 7, 16));
    I(A_SUBS_IMM(8, 8, 1));
    BNE("iq_remove_next");
    B("oc_ret");

    /* OS_GenerateEvent: r0 = event, r1, r2 = its arguments. */
    L("iq_generate");
    I(A_CMP_IMM(0, 32));
    I(A_LDR(4, 13, F_R4));
    TO(0x3B000000u, "iq_event");
    B("oc_ret");

    /* OS_SetCallBack, OS_IntOn, OS_IntOff, OS_EnterOS.  The last three
     * change the state that the SWI returns to.  The byte at &16C8 is what
     * the boot test reads. */
    L("iq_setcallback");
    IQ(4);
    I(A_MOV_IMM(5, 1));
    I(A_STR(5, 4, IQ_CALL));
    B("oc_ret");
    L("iq_intoff");
    I(A_MOV_IMM(5, 1));
    I(A_MOV_IMM(6, PSR_I));
    B("iq_int");
    L("iq_inton");
    I(A_MOV_IMM(5, 0));
    I(A_MOV_IMM(6, 0));
    L("iq_int");
    I(A_MOV_IMM(4, 0x1600));
    I(A_STRB(5, 4, 0xC8));
    IQ(4);
    I(A_LDR(4, 4, IQ_ON));
    I(A_CMP_IMM(4, 0));
    BEQ("oc_ret");
    I(A_LDR(4, 13, F_LR));
    I(A_BIC_IMM(4, 4, PSR_I));
    I(A_ORR_REG(4, 4, 6));
    I(A_STR(4, 13, F_LR));
    B("oc_ret");
    L("iq_enteros");
    I(A_LDR(4, 13, F_LR));
    I(A_ORR_IMM(4, 4, 3));
    I(A_STR(4, 13, F_LR));
    B("oc_ret");

    *cp = c;
    *pcp = pc;
}
#endif
