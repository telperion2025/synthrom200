/* SPDX-License-Identifier: Apache-2.0
 * reset.h - the soft reset.
 *
 * Written from the public RISC OS 2 descriptions only: a soft reset does not
 * start the relocatable modules again, it keeps the settings of the printer,
 * and the vectors that programs have claimed are given back.  Modules hear of
 * it by service call &27.  Included by oscalls.h after commands.h.
 *
 * The first part of the boot in mksynthrom.c maps the memory and looks at
 * RS_BASE (irq.h).  What it finds there, and not the way to the reset, says
 * whether the memory can be kept.
 */
#ifndef ROM_RESET_H
#define ROM_RESET_H

static void emit_reset(rom_asm *ra, uint32_t *rom, uint32_t **cp, uint32_t *pcp)
{
    uint32_t *c = *cp, pc = *pcp;

    /* Says that the next reset is a soft one, if r0 = 0, or a hard one.  Uses
     * r0-r3. */
    L("rs_mark");
    I(A_LDR(1, 15, 24));
    I(A_LDR(2, 15, 24));
    RS(3);
    I(A_CMP_IMM(0, 0));
    I(COND_EQ(A_STR(2, 3, RS_MARK)));
    I(COND_EQ(A_STR(1, 3, RS_MARK + 4)));
    B("rs_mark_hard");
    *c++ = RS_MARKER; pc += 4;
    *c++ = RS_GUARD; pc += 4;
    L("rs_mark_hard");
    I(COND_NE(A_STR(1, 3, RS_MARK)));
    I(COND_NE(A_STR(2, 3, RS_MARK + 4)));
    I(A_MOV_IMM(0, 0x20));
    I(A_LDR(0, 0, 0));
    I(A_STR(0, 3, RS_RAM));
    RET();

    /* A soft reset comes here when the memory is mapped as after any reset,
     * in SVC mode, r4 = size of the RAM.  The module area and the variables
     * stay as they are, but for the blocks of the desktop and the like; the
     * rest starts again.  If the module area is damaged it goes on at rs_hard,
     * and so does the next reset, should this one stop on the way. */
    L("rs_soft");
    SVC_SP(c, pc);
    I(A_MOV_IMM(0, 1));
    CALL("rs_mark");
    CALL("kc_heap_back");
    CALL("rs_blocks");
    I(COND_NE(A_MOV_IMM(8, RS_HARD)));
    TO(0x1A000000u, "rs_hard");
    I(A_MOV_IMM(0, ROM_BASE_ADDR));             /* the vectors */
    I(A_LDM_NOWB(0, 0x01FEu));
    I(A_MOV_IMM(0, 0));
    I(A_STMIA(0, 0x01FEu));
    I(A_MOV_IMM(0, 0x3300000));                 /* the disc controller */
    I(A_ADD_IMM(0, 0, 0x10000));
    I(A_MOV_IMM(1, 0xD0));                      /* stops what it does */
    I(A_STRB(1, 0, 0));
    OW(8, OW_MODULES);
    I(A_LDR(8, 8, 0));
    PUSH(0x0100u);
    RS(2);
    I(A_MOV_IMM(0, 0));
    I(A_STR(0, 2, RS_KIND));
    I(A_MOV_IMM(3, RMA_BASE));
    I(A_ADD_IMM(3, 3, VD_BASE - RMA_BASE));
    I(A_LDRB(0, 3, BY(245)));
    I(A_STRB(0, 2, RS_PRINTER));
    I(A_LDRB(0, 3, BY(246)));
    I(A_STRB(0, 2, RS_PRINTER + 1));
    I(A_LDRB(0, 3, BY(182)));
    I(A_STRB(0, 2, RS_PRINTER + 2));
    I(A_LDRB(0, 3, BY(255)));
    I(A_STRB(0, 2, RS_PRINTER + 3));
    CALL("iq_clear");
    POP(0x0100u);
    OW(0, OW_MODULES);
    I(A_STR(8, 0, 0));
    /* Lower down: keys, events, open files, characters */
    static const struct { uint32_t from, size; } low[] = {
        { 0x780, 0x80 }, { 0x1680, 0x80 }, { 0x1A00, 0xB0 }, { OC_SLOTS, 0x400 } };
    I(A_MOV_IMM(2, 0));
    for (unsigned i = 0; i < sizeof low / sizeof low[0]; i++) {
        I(A_MOV_IMM(0, low[i].from & 0xFF00u));
        if (low[i].from & 0xFFu) I(A_ADD_IMM(0, 0, low[i].from & 0xFFu));
        I(A_MOV_IMM(1, low[i].size));
        I(A_STR_POST(2, 0, 4));
        I(A_SUBS_IMM(1, 1, 4));
        I(A_BNE(pc, pc - 8));
    }
    ROMADDR(0, R2_FONT_OFF);
    I(A_MOV_IMM(1, 0x7400));
    I(A_MOV_IMM(3, 224));
    I(A_LDMIA(0, 0x0030u));
    I(A_STMIA(1, 0x0030u));
    I(A_SUBS_IMM(3, 3, 1));
    I(A_BNE(pc, pc - 12));
    I(A_MOV_IMM(0, 0x16C0));
    I(A_MOV_IMM(1, 2));
    I(A_STRB(1, 0, 0));                         /* Escape works */
    I(A_ADD_IMM(0, 0, 0x1F80 - 0x16C0));
    I(A_STR(2, 0, 0x34));                       /* $ is the library again */
    I(A_STR(1, 0, 0x30));
    I(A_MOV_IMM(0, 0x1A00));
    I(A_MOV_IMM(1, 1));
    I(A_STR(1, 0, 0x8C));                       /* so does the mouse */
    I(A_STR(1, 0, 0x94));                       /* *If: not in one */
    /* The screen, as it is at a hard reset */
    emit_video_setup(&c, &pc, R2_VIDEO_TABLE_OFF, R2_FILL_TABLE_OFF);
    I(A_MOV_IMM(0, 22));
    SWI_(OS_WriteC);
    I(A_MOV_IMM(0, 0));
    SWI_(OS_WriteC);
    ROMADDR(0, R2_BANNER_OFF);
    SWI_(OS_Write0);
    SWI_(OS_NewLine);
    B("sup_restart");

    /* Is the module area in order?  Z set: yes, and it has none of the
     * kernel's own blocks any more.  Uses
     * r0-r3, r5-r7. */
    L("rs_blocks");
    PUSH(0x4010u);
    BOOT_LIMIT(1, 0);                           /* r0 = its size at first */
    RS(1);
    I(A_LDR(1, 1, RS_HEAP));
    I(A_ADD_REG(0, 0, 1));
    I(A_MOV_IMM(4, HEAP_BASE));
    I(A_ADD_REG(1, 4, 0));                      /* the end */
    I(A_MOV_IMM(5, 0));                         /* the last block, if free */
    L("rs_block");
    I(A_LDM_NOWB(4, 0x000Cu));                  /* size, in use? */
    I(A_LDR(6, 4, 8));
    I(A_TST_IMM(2, 3));
    I(COND_EQ(A_CMP_IMM(3, 0)));
    BEQ("rs_block_known");
    I(A_TST_IMM(2, 3));
    BNE("rs_blocks_end");
    I(A_CMP_IMM(3, 1));
    BEQ("rs_block_known");
    I(A_CMP_IMM(3, KERNEL_BLOCK));
    BNE("rs_blocks_end");
    L("rs_block_known");
    I(A_SUB_REG(0, 1, 4));                      /* does it fit? */
    I(A_CMP_R(2, 0));
    BHS("rs_blocks_bad");
    I(A_ADD_REG(7, 4, 2));
    I(A_ADD_IMM(7, 7, 12));
    I(A_CMP_IMM(6, 0));
    I(COND_NE(A_CMP_R(6, 7)));                  /* the next one follows */
    BNE("rs_blocks_end");
    I(A_CMP_IMM(3, 1));
    I(COND_EQ(A_MOV_IMM(5, 0)));
    BEQ("rs_block_next");
    I(A_CMP_IMM(5, 0));
    BNE("rs_block_join");
    I(A_MOV_REG(5, 4));
    I(A_MOV_IMM(3, 0));
    I(A_STR(3, 5, 4));
    B("rs_block_next");
    L("rs_block_join");
    I(A_LDR(3, 5, 0));
    I(A_ADD_REG(3, 3, 2));
    I(A_ADD_IMM(3, 3, 12));
    I(A_STR(3, 5, 0));
    I(A_STR(6, 5, 8));
    L("rs_block_next");
    I(A_MOV_REG(4, 6));
    I(A_CMP_IMM(4, 0));
    BNE("rs_block");
    I(A_CMP_R(7, 1));                           /* up to the end */
    L("rs_blocks_end");
    POP(0x8010u);
    L("rs_blocks_bad");
    I(A_CMP_IMM(13, 0));
    POP(0x8010u);

    *cp = c;
    *pcp = pc;
}
#endif
