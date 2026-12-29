/* SPDX-License-Identifier: Apache-2.0
 * sprites.h - OS_SpriteOp: areas of sprites, plotting them, and drawing into
 * them instead of on the screen.
 *
 * Written from the public RISC OS 2 descriptions only.  Included by oscalls.h
 * after bytes.h, whose macros it uses with those of the headers before it.
 *
 * There is no system area, as on a machine whose SpriteSize is 0, so sprites
 * must be in an area of the program's own.  Within the routines r9 = the area,
 * r8 = the sprite, r10 = the block at &780 and r11 = VD_BASE.
 *
 * Area:   +0 size, +4 number of sprites, +8 first one, +12 first free byte.
 * Sprite: +0 its length, +4 name, +16 words in a row - 1, +20 rows - 1, +24
 * and +28 first and last bit used in a row, +32 image, +36 mask (the same as
 * the image if there is none), +40 mode, +44 palette.  Rows go downwards.
 */
#ifndef ROM_SPRITES_H
#define ROM_SPRITES_H

#define SP_BASE    (RMA_BASE + 0x7300u)
#define SP_R(n)    (4u * (n))   /* r0-r7 of the call, and its results */
#define SP_NAME    0x20u        /* a name, in lower case, filled up with 0 */
#define SP_OUT     0x2Cu        /* where drawing goes: r0-r3 of that call */
#define SP_X       0x3Cu        /* plotting: bottom left pixel, */
#define SP_Y       0x40u
#define SP_W       0x44u        /* pixels in the sprite, */
#define SP_H       0x48u
#define SP_FLAGS   0x4Cu        /* bit 3: use its mask, bit 4: only the shape,
                                 * in the graphics background */
#define SP_TABLE   0x50u        /* colours for its colours, or 0 */
#define SP_FIRST   0x54u        /* first bit used */
#define SP_ROWLEN  0x58u        /* bytes in a row */
#define SP_IMAGE   0x5Cu        /* addresses; no mask: 0 */
#define SP_MASK    0x60u
#define SP_BPC     0x64u        /* log2 of the bits in a pixel */
#define SP_XM      0x68u        /* scale: times, divided by */
#define SP_YM      0x6Cu
#define SP_XD      0x70u
#define SP_YD      0x74u
#define SP_OUTH    0x78u        /* size on the screen */
#define SP_X0      0x7Cu        /* first pixel in the window, how many, */
#define SP_COUNT   0x80u
#define SP_SX      0x84u        /* which one of the sprite, and the rest */
#define SP_ERR     0x88u
#define SP_SBITS   0x8Cu        /* all bits of a pixel: here, on the screen */
#define SP_DBITS   0x90u
#define SP_HANDLE  0x94u
#define SP_SCREEN  0x98u        /* the screen's state while drawing is not on it */
#define SP_STATE   (0xF0u + 0x48u)
#define SP_SAVE    (SP_STATE + 4u)      /* size of a save area */
#define SP_FRAME   0x1D0u       /* r13 of the call, as failures may come from deep
                                 * within */
#define SP_SIZE    0x200u

#define SP_NEEDS   0x7BD00u     /* ROM offset: what each reason needs */
#define SP_MODES   (SP_NEEDS + 0x40u)   /* log2 of the bits in a pixel */
#define SP_ROMEND  (SP_NEEDS + 0x60u)
#define N_AREA     1u
#define N_SPRITE   3u
#define N_NOTHING  4u

#define S_NEXT     0u
#define S_NAME     4u
#define S_WORDS    16u
#define S_ROWS     20u
#define S_FIRST    24u
#define S_LAST     28u
#define S_IMAGE    32u
#define S_MASK     36u
#define S_MODE     40u
#define S_HEADER   44u

#define SP(rd)     do { I(A_MOV_IMM(rd, RMA_BASE)); \
                        I(A_ADD_IMM(rd, rd, SP_BASE - RMA_BASE)); } while (0)
#define SPV(rd, off) do { SP(rd); I(A_LDR(rd, rd, off)); } while (0)
#define SSP(rs, off, rt) do { SP(rt); I(A_STR(rs, rt, off)); } while (0)

/* As FAIL_ON, wherever r13 is.  Uses r1. */
#define SP_FAIL_ON(cond, err) do { I(COND((cond) >> 28, A_MOV_IMM(12, err))); \
                                   TO(cond, "sp_fail"); } while (0)
#define A_LDR_AT(rd, rn, rm)   (0xE7900000u | (uint32_t)(rn) << 16 | (uint32_t)(rd) << 12 | (uint32_t)(rm))
#define A_STR_AT(rd, rn, rm)   (0xE7800000u | (uint32_t)(rn) << 16 | (uint32_t)(rd) << 12 | (uint32_t)(rm))
#define A_ANDS_REG(rd, rn, rm) (A_AND_REG(rd, rn, rm) | 0x00100000u)
#define A_CMP_REG_LSL(rn, rm, n) (0xE1500000u | (uint32_t)(rn) << 16 | (uint32_t)(n) << 7 | (uint32_t)(rm))

static const struct { uint8_t reason, needs; const char *to; } sprite_ops[] = {
    { 2, N_NOTHING, "sp_screen_save" }, { 3, N_NOTHING, "sp_screen_load" },
    { 8, N_AREA, "sp_read" },       { 9, N_AREA, "sp_init" },
    { 10, N_AREA, "sp_load" },      { 11, N_AREA, "sp_merge" },
    { 12, N_AREA, "sp_save" },      { 13, N_AREA, "sp_name_of" },
    { 14, N_AREA, "sp_get" },       { 15, N_AREA, "sp_create" },
    { 16, N_AREA, "sp_get_box" },   { 24, N_SPRITE, "sp_select" },
    { 25, N_SPRITE, "sp_delete" },  { 26, N_SPRITE, "sp_rename" },
    { 27, N_SPRITE, "sp_copy_as" }, { 28, N_SPRITE, "sp_put" },
    { 29, N_SPRITE, "sp_make_mask" }, { 30, N_SPRITE, "sp_drop_mask" },
    { 33, N_SPRITE, "sp_flip" },    { 34, N_SPRITE, "sp_put_at" },
    { 40, N_SPRITE, "sp_info" },    { 41, N_SPRITE, "sp_read_pixel" },
    { 42, N_SPRITE, "sp_write_pixel" }, { 43, N_SPRITE, "sp_read_mask" },
    { 44, N_SPRITE, "sp_write_mask" }, { 47, N_SPRITE, "sp_mirror" },
    { 48, N_SPRITE, "sp_shape" },   { 49, N_SPRITE, "sp_shape_at" },
    { 50, N_SPRITE, "sp_shape_scaled" }, { 52, N_SPRITE, "sp_put_scaled" },
    { 53, N_SPRITE, "sp_put_grey" }, { 60, N_NOTHING, "sp_output" },
    { 61, N_NOTHING, "sp_output" }, { 62, N_SPRITE, "sp_output_size" },
    /* c/sprops.c */
    { 31, N_SPRITE, 0 }, { 32, N_SPRITE, 0 }, { 35, N_SPRITE, 0 }, { 36, N_SPRITE, 0 },
    { 45, N_SPRITE, 0 }, { 46, N_SPRITE, 0 }, { 51, N_NOTHING, 0 }, { 54, N_SPRITE, 0 } };

static void emit_sprites(rom_asm *ra, uint32_t *rom, uint32_t **cp, uint32_t *pcp)
{
    uint32_t *c = *cp, pc = *pcp;
    static const uint8_t modes[32] = { 0, 1, 3, 0, 1, 2, 1, 2, 1, 2, 4, 1, 2, 3, 2, 3,
        2, 2, 0, 1, 2, 3, 2, 0, 3, 0, 1, 2, 3, 255, 255, 255 };
    uint8_t *data = (uint8_t *)rom;
    memcpy(data + SP_MODES, modes, sizeof modes);
    for (unsigned i = 0; i < sizeof sprite_ops / sizeof sprite_ops[0]; i++)
        data[SP_NEEDS + sprite_ops[i].reason] = sprite_ops[i].needs;

    /* OS_SpriteOp: r0 = reason, + 256: r1 = area, r2 = name, + 512: r1 = area,
     * r2 = sprite. */
    L("sp_swi");
    SP(12);
    I(A_STR(13, 12, SP_FRAME));
    I(A_STMIA(12, 0x000Fu));
    I(A_ADD_IMM(12, 13, F_R4));
    I(A_LDM_NOWB(12, 0x00F0u));
    SP(12);
    I(A_ADD_IMM(12, 12, SP_R(4)));
    I(A_STMIA(12, 0x00F0u));
    VD(11);
    HIDE_CURSOR(10);
    I(A_MOV_IMM(10, 0x780));
    I(A_MOV_REG(9, 1));
    I(A_MOV_REG(8, 2));
    I(A_AND_IMM(6, 0, 0xFF));
    I(A_LSR_IMM(5, 0, 8));
    I(A_CMP_IMM(6, 64));
    SP_FAIL_ON(IF_HS, E_REASON);
    ROMADDR(4, SP_NEEDS);
    I(A_LDRB_REG(4, 4, 6));
    I(A_CMP_IMM(4, 0));
    SP_FAIL_ON(IF_EQ, E_REASON);
    I(A_TST_IMM(4, N_AREA));
    BEQ("sp_go");
    I(A_CMP_IMM(5, 0));
    BNE("sp_user");
    V(9, VD_SYSTEM);                            /* names in the system area */
    I(A_MOV_IMM(5, 1));
    I(A_CMP_IMM(9, 0));
    SP_FAIL_ON(IF_EQ, E_NOSPRITES);
    L("sp_user");
    I(A_CMP_IMM(5, 2));
    SP_FAIL_ON(IF_HI, E_REASON);
    BEQ("sp_go");
    I(A_TST_IMM(4, N_SPRITE & ~N_AREA));
    TO(0x1B000000u, "sp_need");                 /* BLNE */
    L("sp_go");
    for (unsigned i = 0; i < sizeof sprite_ops / sizeof sprite_ops[0]; i++) {
        if (!sprite_ops[i].to) continue;
        I(A_CMP_IMM(6, sprite_ops[i].reason));
        BEQ(sprite_ops[i].to);
    }
    SP(0);
    I(A_MOV_REG(1, 8));
    I(A_MOV_REG(2, 9));
    CALL("kc_sprite_op");
    I(A_CMP_IMM(0, 0));
    BNE("ks_end");
    /* All leave here: the results are in SP_R. */
    L("sp_end");
    SP(12);
    I(A_LDM_NOWB(12, 0x00FFu));
    I(A_ADD_IMM(12, 13, F_R4));
    I(A_STMIA(12, 0x00F0u));
    I(A_ADD_IMM(12, 13, F_R0));
    I(A_STMIA(12, 0x000Fu));
    B("oc_ret");

    /* ---- areas ---- */

    /* Name r2 -> SP_NAME.  Uses r0, r1, r3, r5, r12. */
    L("sp_canonical");
    SP(1);
    I(A_ADD_IMM(1, 1, SP_NAME));
    I(A_MOV_REG(5, 2));
    I(A_MOV_IMM(3, 12));
    L("sp_canonical_next");
    I(A_LDRB(0, 5, 0));
    I(A_CMP_IMM(0, ' '));
    I(COND_LE(A_MOV_IMM(0, 0)));
    I(COND_GT(A_ADD_IMM(5, 5, 1)));
    I(A_SUB_IMM(12, 0, 'A'));
    I(A_CMP_IMM(12, 26));
    I(COND_LO(A_ADD_IMM(0, 0, 32)));
    I(A_STRB_POST(0, 1, 1));
    I(A_SUBS_IMM(3, 3, 1));
    BNE("sp_canonical_next");
    RET();
    /* The sprite with name r2 -> r8, Z set if there is one.  Uses r0-r7, r12. */
    L("sp_find");
    PUSH(0x4000u);
    CALL("sp_canonical");
    I(A_LDR(6, 9, 4));
    I(A_LDR(8, 9, 8));
    I(A_ADD_REG(8, 8, 9));
    L("sp_find_next");
    I(A_SUBS_IMM(6, 6, 1));
    I(COND_MI(A_LDMIA(13, 0x8000u)));           /* Z is clear */
    SP(1);
    I(A_ADD_IMM(1, 1, SP_NAME));
    I(A_ADD_IMM(4, 8, S_NAME));
    I(A_MOV_IMM(3, 12));
    L("sp_find_char");
    I(A_LDRB_POST(0, 1, 1));
    I(A_LDRB_POST(5, 4, 1));
    I(A_SUB_IMM(12, 5, 'A'));
    I(A_CMP_IMM(12, 26));
    I(COND_LO(A_ADD_IMM(5, 5, 32)));
    I(A_CMP_R(0, 5));
    BNE("sp_find_other");
    I(A_CMP_IMM(0, 0));
    I(COND_NE(A_SUBS_IMM(3, 3, 1)));
    BNE("sp_find_char");
    POP(0x8000u);
    L("sp_find_other");
    I(A_LDR(0, 8, S_NEXT));
    I(A_ADD_REG(8, 8, 0));
    B("sp_find_next");
    /* The same, but it must be there.  Keeps r0-r7. */
    L("sp_need");
    PUSH(0x40FFu);
    CALL("sp_find");
    POP(0x40FFu);
    SP_FAIL_ON(IF_NE, E_NOSPRITE);
    RET();
    /* Fails unless r0 more bytes fit in.  Uses r1, r2. */
    L("sp_room");
    I(A_LDR(1, 9, 12));
    I(A_ADD_REG(1, 1, 0));
    I(A_LDR(2, 9, 0));
    I(A_CMP_R(2, 1));
    I(COND_CS(A_MOV_REG(15, 14)));
    SP_FAIL_ON(0xEA000000u, E_SPRITEROOM);
    /* Moves r2 bytes, a multiple of 4, from r0 to r1.  Uses r0-r3. */
    L("sp_move");
    I(A_CMP_R(1, 0));
    BHI("sp_move_up");
    L("sp_move_down");
    I(A_SUBS_IMM(2, 2, 4));
    I(COND_LT(A_MOV_REG(15, 14)));
    I(A_LDR_POST(3, 0, 4));
    I(A_STR_POST(3, 1, 4));
    B("sp_move_down");
    L("sp_move_up");
    I(A_SUBS_IMM(2, 2, 4));
    I(COND_LT(A_MOV_REG(15, 14)));
    I(A_LDR_AT(3, 0, 2));
    I(A_STR_AT(3, 1, 2));
    B("sp_move_up");
    /* Takes r1 bytes at r0 out of the area.  Uses r0-r3. */
    L("sp_close");
    I(A_LDR(3, 9, 12));
    I(A_ADD_REG(2, 3, 9));
    I(A_SUB_REG(3, 3, 1));
    I(A_STR(3, 9, 12));
    I(A_MOV_REG(3, 0));
    I(A_ADD_REG(0, 0, 1));
    I(A_MOV_REG(1, 3));
    I(A_SUB_REG(2, 2, 0));
    B("sp_move");
    /* Makes a gap of r1 bytes at r0; there must be room.  Uses r0-r3. */
    L("sp_open");
    I(A_LDR(3, 9, 12));
    I(A_ADD_REG(2, 3, 9));
    I(A_ADD_REG(3, 3, 1));
    I(A_STR(3, 9, 12));
    I(A_SUB_REG(2, 2, 0));
    I(A_ADD_REG(1, 1, 0));
    B("sp_move");
    /* Deletes sprite r8.  Uses r0-r3. */
    L("sp_remove");
    I(A_LDR(0, 9, 4));
    I(A_SUB_IMM(0, 0, 1));
    I(A_STR(0, 9, 4));
    I(A_MOV_REG(0, 8));
    I(A_LDR(1, 8, S_NEXT));
    B("sp_close");

    L("sp_read");
    I(A_LDM_NOWB(9, 0x003Cu));
    SP(12);
    I(A_ADD_IMM(12, 12, SP_R(2)));
    I(A_STMIA(12, 0x003Cu));
    B("sp_end");
    L("sp_init");
    I(A_MOV_IMM(0, 0));
    I(A_STR(0, 9, 4));
    I(A_LDR(0, 9, 8));
    I(A_CMP_IMM(0, 16));
    I(COND_LO(A_MOV_IMM(0, 16)));
    I(A_STR(0, 9, 8));
    I(A_STR(0, 9, 12));
    B("sp_end");
    /* Length of file r8 -> r4.  Uses r0-r5. */
    L("sp_file");
    PUSH(0x4000u);
    I(A_MOV_REG(1, 8));
    I(A_MOV_IMM(0, 5));
    I(A_SWI(OS_File | OS_X));
    BVS("sp_failed");
    I(A_CMP_IMM(0, 1));
    SP_FAIL_ON(IF_NE, E_NOTFOUND);
    I(A_CMP_IMM(4, 12));
    SP_FAIL_ON(0x3A000000u, E_SPRITEFILE);
    POP(0x8000u);
    /* A SWI failed: its error is returned.  May be reached with things still
     * stacked. */
    L("sp_failed");
    SPV(13, SP_FRAME);
    B("oc_ret");
    L("sp_fail");
    SPV(13, SP_FRAME);
    B("oc_fail");
    L("sp_load");
    CALL("sp_file");
    I(A_LDR(5, 9, 0));
    I(A_ADD_IMM(4, 4, 4));
    I(A_CMP_R(5, 4));
    SP_FAIL_ON(0x3A000000u, E_SPRITEROOM);
    I(A_ADD_IMM(2, 9, 4));
    I(A_MOV_REG(1, 8));
    I(A_MOV_IMM(3, 0));
    I(A_MOV_IMM(0, 0xFF));
    I(A_SWI(OS_File | OS_X));
    BVS("sp_failed");
    B("sp_end");
    /* Its sprites come after those here, and replace those with the same
     * names. */
    L("sp_merge");
    CALL("sp_file");
    I(A_MOV_REG(0, 4));
    CALL("sp_room");
    I(A_LDR(7, 9, 12));
    I(A_ADD_REG(7, 7, 9));                      /* loaded here */
    I(A_MOV_REG(2, 7));
    I(A_MOV_REG(1, 8));
    I(A_MOV_IMM(3, 0));
    I(A_MOV_IMM(0, 0xFF));
    I(A_SWI(OS_File | OS_X));
    BVS("sp_failed");
    I(A_LDM_NOWB(7, 0x0070u));                  /* number, first, end */
    I(A_SUB_REG(2, 6, 5));
    I(A_ADD_REG(0, 7, 5));
    I(A_SUB_IMM(0, 0, 4));
    I(A_MOV_REG(1, 7));
    PUSH(0x0014u);
    CALL("sp_move");
    POP(0x0014u);
    I(A_LDR(0, 9, 12));
    I(A_ADD_REG(0, 0, 2));
    I(A_STR(0, 9, 12));
    I(A_LDR(0, 9, 4));
    I(A_ADD_REG(0, 0, 4));
    I(A_STR(0, 9, 4));
    I(A_MOV_REG(12, 4));
    L("sp_merge_next");                         /* r7 = a new one */
    I(A_SUBS_IMM(12, 12, 1));
    BMI("sp_end");
    PUSH(0x1080u);
    I(A_ADD_IMM(2, 7, S_NAME));
    CALL("sp_find");
    POP(0x1080u);
    I(A_CMP_R(8, 7));
    BEQ("sp_merge_kept");
    I(A_LDR(4, 8, S_NEXT));
    CALL("sp_remove");
    I(A_SUB_REG(7, 7, 4));
    L("sp_merge_kept");
    I(A_LDR(0, 7, S_NEXT));
    I(A_ADD_REG(7, 7, 0));
    B("sp_merge_next");
    L("sp_save");
    I(A_MOV_REG(1, 8));
    I(A_MOV_IMM(2, 0xF00));
    I(A_ADD_IMM(2, 2, 0xF9));
    I(A_ADD_IMM(4, 9, 4));
    I(A_LDR(5, 9, 12));
    I(A_ADD_REG(5, 5, 9));
    I(A_MOV_IMM(0, 10));
    I(A_SWI(OS_File | OS_X));
    BVS("sp_failed");
    B("sp_end");
    /* Name of sprite r5 (from 1) -> r3, r4 = room there -> its length */
    L("sp_name_of");
    SPV(5, SP_R(5));
    I(A_LDR(6, 9, 4));
    I(A_SUBS_IMM(5, 5, 1));
    I(COND_CS(A_CMP_R(6, 5)));
    SP_FAIL_ON(IF_LS, E_NOSPRITE);
    I(A_LDR(8, 9, 8));
    I(A_ADD_REG(8, 8, 9));
    L("sp_name_of_next");
    I(A_SUBS_IMM(5, 5, 1));
    I(COND_CS(A_LDR(0, 8, S_NEXT)));
    I(COND_CS(A_ADD_REG(8, 8, 0)));
    BHS("sp_name_of_next");
    SPV(3, SP_R(3));
    SPV(4, SP_R(4));
    I(A_MOV_IMM(5, 0));
    L("sp_name_of_char");
    I(A_CMP_R(5, 4));
    SP_FAIL_ON(IF_HS, E_OVERFLOW);
    I(A_ADD_IMM(1, 8, S_NAME));
    I(A_LDRB_REG(0, 1, 5));
    I(A_CMP_IMM(5, 12));
    I(COND_CS(A_MOV_IMM(0, 0)));
    I(A_STRB_REG(0, 3, 5));
    I(A_CMP_IMM(0, 0));
    I(COND_NE(A_ADD_IMM(5, 5, 1)));
    BNE("sp_name_of_char");
    SSP(5, SP_R(4), 12);
    B("sp_end");
    L("sp_select");
    SPV(0, SP_R(0));
    I(A_CMP_IMM(0, 256));
    BLO("sp_choose");
    SSP(8, SP_R(2), 12);
    SV(9, VD_CHOSEN);
    SV(8, VD_CHOSEN + 4);
    B("sp_end");
    L("sp_choose");
    I(A_MOV_IMM(0, 0));
    SV(0, VD_CHOSEN);
    SP(12);
    I(A_ADD_IMM(12, 12, SP_NAME));
    I(A_LDM_NOWB(12, 0x0007u));
    I(A_ADD_IMM(12, 11, VD_CHOSEN + 4));
    I(A_STMIA(12, 0x0007u));
    B("sp_end");
    L("sp_delete");
    CALL("sp_remove");
    B("sp_end");
    /* r3 = new name */
    L("sp_new_name");
    PUSH(0x4100u);
    SPV(2, SP_R(3));
    CALL("sp_find");
    POP(0x4100u);
    SP_FAIL_ON(IF_EQ, E_SPRITETHERE);
    RET();
    L("sp_put_name");                           /* SP_NAME -> r8.  Uses r0-r3. */
    SP(12);
    I(A_ADD_IMM(12, 12, SP_NAME));
    I(A_LDM_NOWB(12, 0x0007u));
    I(A_ADD_IMM(12, 8, S_NAME));
    I(A_STMIA(12, 0x0007u));
    RET();
    L("sp_rename");
    CALL("sp_new_name");
    CALL("sp_put_name");
    B("sp_end");
    L("sp_copy_as");
    CALL("sp_new_name");
    I(A_LDR(0, 8, S_NEXT));
    CALL("sp_room");
    I(A_MOV_REG(0, 8));
    I(A_LDR(2, 8, S_NEXT));
    I(A_LDR(1, 9, 12));
    I(A_ADD_REG(4, 1, 2));
    I(A_STR(4, 9, 12));
    I(A_ADD_REG(1, 1, 9));
    I(A_MOV_REG(8, 1));
    CALL("sp_move");
    I(A_LDR(0, 9, 4));
    I(A_ADD_IMM(0, 0, 1));
    I(A_STR(0, 9, 4));
    CALL("sp_put_name");
    B("sp_end");

    /* ---- new sprites ---- */

    /* Mode r0 -> r0 = log2 of the bits in a pixel.  Uses r1. */
    L("sp_mode");
    I(A_CMP_IMM(0, 29));
    SP_FAIL_ON(IF_HS, E_MODE);
    ROMADDR(1, SP_MODES);
    I(A_LDRB_REG(0, 1, 0));
    RET();
    /* A sprite of r4 by r5 pixels for mode r6, with the name r2 and the palette
     * if r7 is not 0 -> r8.  It replaces one with that name. */
    L("sp_make");
    PUSH(0x4CF0u);
    I(A_CMP_IMM(4, 0));
    I(COND_NE(A_CMP_IMM(5, 0)));
    SP_FAIL_ON(IF_EQ, E_SPRITESIZE);
    CALL("sp_find");
    TO(0x0B000000u, "sp_remove");               /* BLEQ */
    I(A_LDM_NOWB(13, 0x00F0u));
    I(A_MOV_REG(0, 6));
    CALL("sp_mode");
    I(A_CMP_IMM(7, 0));                         /* bytes of palette */
    I(COND_NE(A_MOV_IMM(7, 128)));
    I(A_CMP_IMM(0, 1));
    I(COND_LO(A_LSR_IMM(7, 7, 3)));
    I(COND_EQ(A_LSR_IMM(7, 7, 2)));
    I(A_LSL_BY(4, 4, 0));                       /* bits in a row */
    I(A_ADD_IMM(10, 4, 31));
    I(A_LSR_IMM(10, 10, 5));                    /* words in a row */
    I(A_MUL(0, 5, 10));
    I(A_MOV_LSL(0, 0, 2));
    I(A_ADD_REG(0, 0, 7));
    I(A_ADD_IMM(0, 0, S_HEADER));
    I(A_MOV_REG(11, 0));                        /* its length */
    CALL("sp_room");
    I(A_LDR(8, 9, 12));
    I(A_ADD_REG(0, 8, 11));
    I(A_STR(0, 9, 12));
    I(A_ADD_REG(8, 8, 9));
    I(A_LDR(0, 9, 4));
    I(A_ADD_IMM(0, 0, 1));
    I(A_STR(0, 9, 4));
    I(A_STR(11, 8, S_NEXT));
    CALL("sp_put_name");
    I(A_SUB_IMM(0, 10, 1));
    I(A_STR(0, 8, S_WORDS));
    I(A_SUB_IMM(0, 5, 1));
    I(A_STR(0, 8, S_ROWS));
    I(A_MOV_IMM(0, 0));
    I(A_STR(0, 8, S_FIRST));
    I(A_SUB_IMM(0, 4, 1));
    I(A_AND_IMM(0, 0, 31));
    I(A_STR(0, 8, S_LAST));
    I(A_ADD_IMM(0, 7, S_HEADER));
    I(A_STR(0, 8, S_IMAGE));
    I(A_STR(0, 8, S_MASK));
    I(A_STR(6, 8, S_MODE));
    I(A_ADD_IMM(1, 8, S_HEADER));
    I(A_MOV_REG(0, 7));
    CALL("sp_palette");
    I(A_ADD_REG(0, 8, 11));
    I(A_MOV_IMM(2, 0));
    L("sp_make_blank");
    I(A_STR_POST(2, 1, 4));
    I(A_CMP_R(1, 0));
    BLO("sp_make_blank");
    POP(0x8CF0u);
    /* r0 bytes of palette -> r1, which moves on: two words of &BBGGRR00 for
     * each colour.  Uses r0, r2-r4. */
    L("sp_palette");
    I(A_MOV_IMM(2, 0x1B00));
    L("sp_palette_next");
    I(A_CMP_IMM(0, 0));
    I(COND_EQ(A_MOV_REG(15, 14)));
    I(A_LDR_POST(3, 2, 4));                     /* &BGR */
    I(A_AND_IMM(4, 3, 0xF));
    I(A_MOV_LSL(4, 4, 8));
    I(A_AND_IMM(12, 3, 0xF0));
    I(A_ORR_REG_LSL(4, 4, 12, 12));
    I(A_AND_IMM(12, 3, 0xF00));
    I(A_ORR_REG_LSL(4, 4, 12, 16));
    I(A_ORR_REG_LSL(4, 4, 4, 4));
    I(A_STR_POST(4, 1, 4));
    I(A_STR_POST(4, 1, 4));
    I(A_SUB_IMM(0, 0, 8));
    B("sp_palette_next");

    /* r2 = name, r3 = palette or not, r4, r5 = size, r6 = mode */
    L("sp_create");
    SP(12);
    I(A_ADD_IMM(12, 12, SP_R(2)));
    I(A_LDM_NOWB(12, 0x007Cu));
    I(A_MOV_REG(7, 3));
    CALL("sp_make");
    B("sp_end");
    /* From the screen: between the last two points, or r4, r5, r6, r7 */
    L("sp_get_box");
    SP(12);
    I(A_ADD_IMM(12, 12, SP_R(4)));
    I(A_LDM_NOWB(12, 0x00F0u));
    for (unsigned i = 0; i < 4; i++) {
        V(0, i & 1 ? VD_ORGY : VD_ORGX);
        I(A_ADD_REG(4 + i, 4 + i, 0));
        V(0, i & 1 ? VD_YEIG : VD_XEIG);
        I(A_ASR_REG(4 + i, 4 + i, 0));
    }
    B("sp_get_pixels");
    L("sp_get");
    I(A_ADD_IMM(12, 11, VD_P0));
    I(A_LDM_NOWB(12, 0x00F0u));
    /* The sprite has the size of the box even if a part of that is outside the
     * screen: programs save what is behind something that moves over the edge.
     * There its words are 0. */
    L("sp_get_pixels");
    for (unsigned i = 0; i < 2; i++) {          /* r4 r5 = bottom left */
        I(A_CMP_R(4 + i, 6 + i));
        I(COND_GT(A_MOV_REG(0, 4 + i)));
        I(COND_GT(A_MOV_REG(4 + i, 6 + i)));
        I(COND_GT(A_MOV_REG(6 + i, 0)));
    }
    PUSH(0x00F0u);
    I(A_SUB_REG(4, 6, 4));
    I(A_ADD_IMM(4, 4, 1));
    I(A_SUB_REG(5, 7, 5));
    I(A_ADD_IMM(5, 5, 1));
    I(A_LDR(6, 10, B_MODE));
    SPV(7, SP_R(3));
    SPV(2, SP_R(2));
    CALL("sp_make");
    POP(0x00F0u);
    I(A_LDR(0, 8, S_IMAGE));
    I(A_ADD_REG(6, 0, 8));                      /* r6 = where to */
    V(0, VD_BPR);
    V(1, VD_YMAX);
    I(A_MUL(2, 0, 1));
    I(A_ADD_REG(2, 2, 0));
    PUSH(0x0004u);                              /* the size of the screen */
    SCREEN(10);
    L("sp_get_row");
    I(A_MOV_REG(0, 4));
    I(A_MOV_REG(1, 7));
    CALL("gp_address");
    I(A_MOV_REG(2, 0));
    PUSH(0x0200u);
    I(A_MOV_REG(9, 1));
    I(A_LDR(3, 8, S_WORDS));
    L("sp_get_word");
    I(A_LDR(0, 13, 4));
    I(A_SUB_REG(1, 2, 10));
    I(A_CMP_R(1, 0));
    I(COND_CS(A_MOV_IMM(0, 0)));
    I(COND_LO(A_MOV_REG(0, 2)));
    TO(0x3B000000u, "gp_fetch");                /* BLLO */
    I(A_ADD_IMM(2, 2, 4));
    I(A_CMP_IMM(3, 0));                         /* in the last word nothing */
    I(COND_EQ(A_LDR(1, 8, S_LAST)));            /* after the last pixel */
    I(COND_EQ(A_RSB_IMM(1, 1, 31)));
    I(COND_EQ(A_LSL_BY(0, 0, 1)));
    I(COND_EQ(A_LSR_REG(0, 0, 1)));
    I(A_STR_POST(0, 6, 4));
    I(A_SUBS_IMM(3, 3, 1));
    BGE("sp_get_word");
    POP(0x0200u);
    I(A_SUB_IMM(7, 7, 1));
    I(A_CMP_R(7, 5));
    BGE("sp_get_row");
    I(A_ADD_IMM(13, 13, 4));
    B("sp_end");

    /* ---- changing them ---- */

    /* Everything about sprite r8 -> SP_W to SP_BPC.  Uses r0-r3, r12. */
    L("sp_look");
    PUSH(0x4000u);
    I(A_LDR(0, 8, S_MODE));
    CALL("sp_mode");
    SP(12);
    I(A_STR(0, 12, SP_BPC));
    I(A_LDR(1, 8, S_WORDS));
    I(A_MOV_LSL(2, 1, 5));
    I(A_ADD_IMM(1, 1, 1));
    I(A_MOV_LSL(1, 1, 2));
    I(A_STR(1, 12, SP_ROWLEN));
    I(A_LDR(1, 8, S_LAST));
    I(A_ADD_REG(2, 2, 1));
    I(A_ADD_IMM(2, 2, 1));
    I(A_LDR(1, 8, S_FIRST));
    I(A_STR(1, 12, SP_FIRST));
    I(A_SUB_REG(2, 2, 1));
    I(A_LSR_REG(2, 2, 0));
    I(A_STR(2, 12, SP_W));
    I(A_LDR(1, 8, S_ROWS));
    I(A_ADD_IMM(1, 1, 1));
    I(A_STR(1, 12, SP_H));
    I(A_LDR(1, 8, S_IMAGE));
    I(A_LDR(2, 8, S_MASK));
    I(A_CMP_R(1, 2));
    I(A_ADD_REG(1, 1, 8));
    I(A_ADD_REG(2, 2, 8));
    I(COND_EQ(A_MOV_IMM(2, 0)));
    I(A_STR(1, 12, SP_IMAGE));
    I(A_STR(2, 12, SP_MASK));
    POP(0x8000u);
    /* Bytes in its image, or in its mask -> r4.  Uses r0-r3, r12. */
    L("sp_plane");
    PUSH(0x4000u);
    CALL("sp_look");
    SPV(0, SP_ROWLEN);
    SPV(1, SP_H);
    I(A_MUL(4, 1, 0));
    POP(0x8000u);
    /* A mask with all of it solid. */
    L("sp_make_mask");
    CALL("sp_plane");
    SPV(0, SP_MASK);
    I(A_CMP_IMM(0, 0));
    BNE("sp_end");
    I(A_MOV_REG(0, 4));
    CALL("sp_room");
    I(A_LDR(5, 8, S_NEXT));
    I(A_STR(5, 8, S_MASK));
    I(A_ADD_REG(0, 5, 4));
    I(A_STR(0, 8, S_NEXT));
    I(A_ADD_REG(0, 8, 5));
    I(A_MOV_REG(1, 4));
    CALL("sp_open");
    I(A_ADD_REG(0, 8, 5));
    I(A_MOV_IMM(1, 0));
    I(A_MVN(1, 1));
    L("sp_make_mask_word");
    I(A_STR_POST(1, 0, 4));
    I(A_SUBS_IMM(4, 4, 4));
    BNE("sp_make_mask_word");
    B("sp_end");
    L("sp_drop_mask");
    CALL("sp_plane");
    SPV(0, SP_MASK);
    I(A_CMP_IMM(0, 0));
    BEQ("sp_end");
    I(A_LDR(1, 8, S_IMAGE));
    I(A_STR(1, 8, S_MASK));
    I(A_LDR(1, 8, S_NEXT));
    I(A_SUB_REG(1, 1, 4));
    I(A_STR(1, 8, S_NEXT));
    I(A_MOV_REG(1, 4));
    CALL("sp_close");
    B("sp_end");
    /* Upside down */
    L("sp_flip");
    CALL("sp_look");
    SPV(7, SP_IMAGE);
    CALL("sp_flip_plane");
    SPV(7, SP_MASK);
    I(A_CMP_IMM(7, 0));
    TO(0x1B000000u, "sp_flip_plane");
    B("sp_end");
    L("sp_flip_plane");
    SPV(4, SP_ROWLEN);
    SPV(5, SP_H);
    I(A_SUB_IMM(5, 5, 1));
    I(A_MUL(0, 5, 4));
    I(A_ADD_REG(5, 7, 0));                      /* r7 = top row, r5 = bottom */
    L("sp_flip_row");
    I(A_CMP_R(7, 5));
    I(COND_CS(A_MOV_REG(15, 14)));
    I(A_MOV_REG(3, 4));
    L("sp_flip_word");
    I(A_LDR(0, 7, 0));
    I(A_LDR(1, 5, 0));
    I(A_STR_POST(1, 7, 4));
    I(A_STR_POST(0, 5, 4));
    I(A_SUBS_IMM(3, 3, 4));
    BNE("sp_flip_word");
    I(A_SUB_REG(5, 5, 4));
    I(A_SUB_REG(5, 5, 4));
    B("sp_flip_row");
    /* Left to right */
    L("sp_mirror");
    CALL("sp_look");
    SPV(7, SP_IMAGE);
    CALL("sp_mirror_plane");
    SPV(7, SP_MASK);
    I(A_CMP_IMM(7, 0));
    TO(0x1B000000u, "sp_mirror_plane");
    B("sp_end");
    L("sp_mirror_plane");
    PUSH(0x4700u);
    SPV(8, SP_H);
    L("sp_mirror_row");                         /* r7 = row, r5 r6 = pixels */
    I(A_MOV_IMM(5, 0));
    SPV(6, SP_W);
    I(A_SUB_IMM(6, 6, 1));
    L("sp_mirror_pixel");
    I(A_CMP_R(5, 6));
    BGE("sp_mirror_next");
    I(A_MOV_REG(0, 5));
    CALL("sp_bits");
    I(A_LSR_REG(4, 2, 1));
    I(A_AND_REG(4, 4, 3));                      /* r4 = the left one */
    I(A_MOV_REG(0, 6));
    CALL("sp_bits");
    I(A_LSR_REG(9, 2, 1));
    I(A_AND_REG(9, 9, 3));                      /* r9 = the right one */
    CALL("sp_set_bits");
    I(A_MOV_REG(0, 5));
    CALL("sp_bits");
    I(A_MOV_REG(4, 9));
    CALL("sp_set_bits");
    I(A_ADD_IMM(5, 5, 1));
    I(A_SUB_IMM(6, 6, 1));
    B("sp_mirror_pixel");
    L("sp_mirror_next");
    SPV(0, SP_ROWLEN);
    I(A_ADD_REG(7, 7, 0));
    I(A_SUBS_IMM(8, 8, 1));
    BNE("sp_mirror_row");
    POP(0x8700u);
    /* Pixel r0 of the row at r7 -> r0 = address, r1 = shift, r2 = the word,
     * r3 = all bits of a pixel. */
    L("sp_bits");
    SPV(1, SP_BPC);
    I(A_LSL_BY(0, 0, 1));
    I(A_MOV_IMM(3, 1));
    I(A_LSL_BY(1, 3, 1));                       /* bits in one */
    I(A_LSL_BY(3, 3, 1));
    I(A_SUB_IMM(3, 3, 1));
    SPV(1, SP_FIRST);
    I(A_ADD_REG(1, 1, 0));
    I(A_LSR_IMM(0, 1, 5));
    I(A_ADD_REG_LSL(0, 7, 0, 2));
    I(A_AND_IMM(1, 1, 31));
    I(A_LDR(2, 0, 0));
    RET();
    /* After sp_bits: the pixel becomes r4.  Uses r2, r12. */
    L("sp_set_bits");
    I(A_AND_REG(12, 4, 3));
    I(A_LSL_BY(12, 12, 1));
    I(A_LSL_BY(3, 3, 1));
    I(A_BIC_REG(2, 2, 3));
    I(A_ORR_REG(2, 2, 12));
    I(A_STR(2, 0, 0));
    RET();
    /* r3 = width, r4 = height, r5 = 1: it has a mask, r6 = mode */
    L("sp_info");
    CALL("sp_look");
    SP(12);
    I(A_LDR(0, 12, SP_W));
    I(A_STR(0, 12, SP_R(3)));
    I(A_LDR(0, 12, SP_H));
    I(A_STR(0, 12, SP_R(4)));
    I(A_LDR(0, 12, SP_MASK));
    I(A_CMP_IMM(0, 0));
    I(COND_NE(A_MOV_IMM(0, 1)));
    I(A_STR(0, 12, SP_R(5)));
    I(A_LDR(0, 8, S_MODE));
    I(A_STR(0, 12, SP_R(6)));
    B("sp_end");
    /* Pixel r3, r4 (from the bottom) of the plane at r7: as sp_bits. */
    L("sp_pixel");
    PUSH(0x4000u);
    SP(12);
    I(A_LDR(0, 12, SP_R(3)));
    I(A_LDR(1, 12, SP_W));
    I(A_CMP_R(0, 1));
    I(COND_LO(A_LDR(2, 12, SP_R(4))));
    I(COND_LO(A_LDR(3, 12, SP_H)));
    I(COND_LO(A_CMP_R(2, 3)));
    SP_FAIL_ON(IF_HS, E_SPRITESIZE);
    I(A_SUB_REG(3, 3, 2));
    I(A_SUB_IMM(3, 3, 1));
    I(A_LDR(2, 12, SP_ROWLEN));
    I(A_MUL(1, 3, 2));
    I(A_ADD_REG(7, 7, 1));
    CALL("sp_bits");
    POP(0x8000u);
    L("sp_read_pixel");                         /* r5 = colour, r6 = tint */
    CALL("sp_look");
    SPV(7, SP_IMAGE);
    CALL("sp_pixel");
    I(A_LSR_REG(0, 2, 1));
    I(A_AND_REG(0, 0, 3));
    I(A_MOV_IMM(1, 0));
    I(A_CMP_IMM(3, 0xFF));
    TO(0x0B000000u, "vd_split");                /* BLEQ */
    SSP(0, SP_R(5), 12);
    SSP(1, SP_R(6), 12);
    B("sp_end");
    L("sp_write_pixel");
    CALL("sp_look");
    SPV(7, SP_IMAGE);
    CALL("sp_pixel");
    SPV(4, SP_R(5));
    I(A_CMP_IMM(3, 0xFF));
    BNE("sp_write_bits");
    PUSH(0x000Fu);
    I(A_MOV_REG(0, 4));
    SPV(1, SP_R(6));
    I(A_LSR_IMM(1, 1, 6));
    CALL("vd_join");
    I(A_MOV_REG(4, 0));
    POP(0x000Fu);
    L("sp_write_bits");
    CALL("sp_set_bits");
    B("sp_end");
    L("sp_read_mask");                          /* r5 = 1: solid */
    CALL("sp_look");
    SPV(7, SP_MASK);
    I(A_MOV_IMM(0, 1));
    I(A_CMP_IMM(7, 0));
    BEQ("sp_read_mask_end");
    CALL("sp_pixel");
    I(A_LSR_REG(0, 2, 1));
    I(A_ANDS_REG(0, 0, 3));
    I(COND_NE(A_MOV_IMM(0, 1)));
    L("sp_read_mask_end");
    SSP(0, SP_R(5), 12);
    B("sp_end");
    L("sp_write_mask");
    CALL("sp_look");
    SPV(7, SP_MASK);
    I(A_CMP_IMM(7, 0));
    BEQ("sp_end");
    CALL("sp_pixel");
    SPV(4, SP_R(5));
    I(A_CMP_IMM(4, 0));
    I(COND_NE(A_MOV_REG(4, 3)));
    B("sp_write_bits");

    /* ---- plotting ----
     * At the graphics cursor or at r3, r4; r5 = action, + 8: with its mask;
     * r6 -> scale: x and y times, x and y divided by; r7 = table of colours. */
    static const struct { const char *name; uint8_t at, scale, table, shape; } puts_[] = {
        { "sp_put", 0, 0, 0, 0 }, { "sp_put_at", 1, 0, 0, 0 },
        { "sp_put_scaled", 1, 1, 1, 0 }, { "sp_put_grey", 1, 1, 1, 2 },
        { "sp_shape", 0, 0, 0, 1 }, { "sp_shape_at", 1, 0, 0, 1 },
        { "sp_shape_scaled", 1, 1, 0, 1 } };
    for (unsigned i = 0; i < sizeof puts_ / sizeof puts_[0]; i++) {
        L(puts_[i].name);
        CALL("sp_look");
        SP(12);
        if (puts_[i].shape == 0) {
            I(A_LDR(5, 12, SP_R(5)));
            I(A_AND_IMM(5, 5, 15));
        } else if (puts_[i].shape == 1) {
            V(5, VD_GBA);
            I(A_AND_IMM(5, 5, 7));
            I(A_ORR_IMM(5, 5, 24));
        } else {
            I(A_MOV_IMM(5, 8));
        }
        /* -1 is none, too: programs do that. */
        if (puts_[i].table) {
            I(A_LDR(7, 12, SP_R(7)));
            I(A_CMN_IMM(7, 1));
            I(COND_EQ(A_MOV_IMM(7, 0)));
        } else I(A_MOV_IMM(7, 0));
        if (puts_[i].scale) {
            I(A_LDR(6, 12, SP_R(6)));
            I(A_CMN_IMM(6, 1));
            I(COND_EQ(A_MOV_IMM(6, 0)));
        } else I(A_MOV_IMM(6, 0));
        I(A_STR(5, 12, SP_FLAGS));
        I(A_STR(7, 12, SP_TABLE));
        B(puts_[i].at ? "sp_draw_at" : "sp_draw_cursor");
    }
    L("sp_draw_cursor");
    V(3, VD_P0);
    V(4, VD_P0 + 4);
    B("sp_draw");
    L("sp_draw_at");
    I(A_LDR(3, 12, SP_R(3)));
    I(A_LDR(4, 12, SP_R(4)));
    V(0, VD_ORGX);
    I(A_ADD_REG(3, 3, 0));
    V(0, VD_XEIG);
    I(A_ASR_REG(3, 3, 0));
    V(0, VD_ORGY);
    I(A_ADD_REG(4, 4, 0));
    V(0, VD_YEIG);
    I(A_ASR_REG(4, 4, 0));
    L("sp_draw");                               /* r5 = flags, r12 = SP_BASE */
    I(A_STR(3, 12, SP_X));
    I(A_STR(4, 12, SP_Y));
    I(A_AND_IMM(0, 5, 7));
    SV(0, VD_ACTION);
    I(A_TST_IMM(5, 8));
    I(A_MOV_IMM(0, 0));
    I(COND_EQ(A_STR(0, 12, SP_MASK)));
    I(A_TST_IMM(5, 16));
    TO(0x1B000000u, "sp_fill");
    SP(12);
    I(A_LDR(0, 12, SP_BPC));                    /* can it go as it is? */
    V(1, VD_BPC);
    I(A_CMP_R(0, 1));
    I(COND_EQ(A_CMP_IMM(6, 0)));
    I(COND_EQ(A_CMP_IMM(7, 0)));
    BNE("sp_draw_slow");
    I(A_LDR(4, 12, SP_H));
    I(A_LDR(5, 12, SP_IMAGE));
    I(A_LDR(9, 12, SP_MASK));
    I(A_LDR(7, 12, SP_Y));
    I(A_ADD_REG(7, 7, 4));
    I(A_SUB_IMM(7, 7, 1));                      /* the top row */
    I(A_LDR(0, 12, SP_FLAGS));
    I(A_TST_IMM(0, 16));
    I(COND_NE(A_MOV_IMM(5, ROW_BUF)));
    L("sp_draw_row");
    SP(12);
    I(A_MOV_REG(0, 5));
    I(A_LDR(1, 12, SP_FIRST));
    I(A_LDR(2, 12, SP_X));
    I(A_MOV_REG(3, 7));
    I(A_LDR(6, 12, SP_W));
    I(A_MOV_REG(8, 9));
    CALL("gp_blit");
    SP(12);
    I(A_LDR(0, 12, SP_ROWLEN));
    I(A_LDR(1, 12, SP_FLAGS));
    I(A_TST_IMM(1, 16));
    I(COND_EQ(A_ADD_REG(5, 5, 0)));
    I(A_CMP_IMM(9, 0));
    I(COND_NE(A_ADD_REG(9, 9, 0)));
    I(A_SUB_IMM(7, 7, 1));
    I(A_SUBS_IMM(4, 4, 1));
    BNE("sp_draw_row");
    L("sp_draw_end");
    I(A_MOV_IMM(0, 0));
    SV(0, VD_ACTION);
    B("sp_end");
    /* A row of the graphics background colour.  Uses r0-r2. */
    L("sp_fill");
    V(0, VD_GBW);
    I(A_MOV_IMM(1, ROW_BUF));
    I(A_MOV_IMM(2, ROW_SIZE / 4));
    L("sp_fill_word");
    I(A_STR_POST(0, 1, 4));
    I(A_SUBS_IMM(2, 2, 1));
    BNE("sp_fill_word");
    RET();

    /* Pixel by pixel: another size, other colours or another depth. */
    L("sp_draw_slow");
    I(A_MOV_REG(0, 6));
    I(A_MOV_IMM(2, 0));
    I(A_SUB_IMM(2, 2, 3));
    CHANGED(3, "vd_changed");
    I(A_CMP_IMM(6, 0));
    I(A_MOV_IMM(0, 1));
    I(A_MOV_IMM(1, 1));
    I(A_MOV_IMM(2, 1));
    I(A_MOV_IMM(3, 1));
    I(COND_NE(A_LDM_NOWB(6, 0x000Fu)));
    I(A_CMP_IMM(2, 0));
    I(COND_NE(A_CMP_IMM(3, 0)));
    I(COND_NE(A_CMP_IMM(0, 0)));
    I(COND_NE(A_CMP_IMM(1, 0)));
    BEQ("sp_draw_end");
    I(A_ADD_IMM(4, 12, SP_XM));
    I(A_STMIA(4, 0x000Fu));
    for (unsigned i = 0; i < 2; i++) {          /* bits of a pixel */
        if (i) V(1, VD_BPC);
        else I(A_LDR(1, 12, SP_BPC));
        I(A_MOV_IMM(0, 1));
        I(A_LSL_BY(1, 0, 1));
        I(A_LSL_BY(0, 0, 1));
        I(A_SUB_IMM(0, 0, 1));
        I(A_STR(0, 12, i ? SP_DBITS : SP_SBITS));
    }
    I(A_LDR(0, 12, SP_H));
    I(A_LDR(2, 12, SP_YM));
    I(A_LDR(1, 12, SP_YD));
    I(A_MUL(3, 0, 2));
    I(A_MOV_REG(0, 3));
    CALL("cm_div");
    SSP(0, SP_OUTH, 12);
    I(A_LDR(0, 12, SP_W));
    I(A_LDR(2, 12, SP_XM));
    I(A_LDR(1, 12, SP_XD));
    I(A_MUL(3, 0, 2));
    I(A_MOV_REG(0, 3));
    CALL("cm_div");
    SP(12);
    I(A_LDR(4, 12, SP_X));                      /* from r4 */
    I(A_ADD_REG(5, 4, 0));                      /* to r5 - 1 */
    V(1, VD_WR);
    I(A_ADD_IMM(1, 1, 1));
    I(A_CMP_R(5, 1));
    I(COND_GT(A_MOV_REG(5, 1)));
    V(1, VD_WL);
    I(A_SUBS_REG(0, 1, 4));                     /* pixels cut off */
    I(COND_LT(A_MOV_IMM(0, 0)));
    I(A_ADD_REG(4, 4, 0));
    I(A_SUBS_REG(5, 5, 4));
    BLE("sp_draw_end");
    I(A_STR(4, 12, SP_X0));
    I(A_STR(5, 12, SP_COUNT));
    I(A_LDR(2, 12, SP_XD));
    I(A_LDR(1, 12, SP_XM));
    I(A_MUL(3, 0, 2));
    I(A_MOV_REG(0, 3));
    CALL("cm_div");
    SP(12);
    I(A_STR(0, 12, SP_SX));
    I(A_STR(1, 12, SP_ERR));
    I(A_MOV_IMM(4, 0));                         /* r4 = row, from the top */
    I(A_MOV_IMM(5, 0));
    I(A_MVN(5, 5));                             /* r5 = the sprite's row */
    L("sp_slow_row");
    SP(12);
    I(A_LDR(0, 12, SP_OUTH));
    I(A_CMP_R(4, 0));
    BGE("sp_draw_end");
    I(A_LDR(1, 12, SP_Y));
    I(A_ADD_REG(7, 1, 0));
    I(A_SUB_REG(7, 7, 4));
    I(A_SUB_IMM(7, 7, 1));                      /* r7 = row on the screen */
    V(0, VD_WT);
    I(A_CMP_R(7, 0));
    BGT("sp_slow_next");
    V(0, VD_WB);
    I(A_CMP_R(7, 0));
    BLT("sp_draw_end");
    I(A_LDR(2, 12, SP_YD));
    I(A_LDR(1, 12, SP_YM));
    I(A_MUL(0, 2, 4));
    CALL("cm_div");
    I(A_CMP_R(0, 5));
    I(A_MOV_REG(5, 0));
    TO(0x1B000000u, "sp_line");
    SP(12);
    I(A_LDR(8, 12, SP_MASK));
    I(A_CMP_IMM(8, 0));
    I(COND_NE(A_MOV_IMM(8, ROW_BUF + ROW_SIZE)));
    I(A_MOV_IMM(0, ROW_BUF));
    I(A_MOV_IMM(1, 0));
    I(A_LDR(2, 12, SP_X0));
    I(A_MOV_REG(3, 7));
    I(A_LDR(6, 12, SP_COUNT));
    CALL("gp_blit");
    L("sp_slow_next");
    I(A_ADD_IMM(4, 4, 1));
    B("sp_slow_row");
    /* The visible part of row r5, as it will be on the screen -> ROW_BUF, its
     * mask after it.  Uses r0-r3, r12. */
    L("sp_line");
    PUSH(0x4FF0u);
    I(A_MOV_IMM(10, ROW_BUF));
    SP(11);
    I(A_LDR(0, 11, SP_ROWLEN));
    I(A_MUL(1, 5, 0));
    I(A_LDR(5, 11, SP_IMAGE));
    I(A_ADD_REG(5, 5, 1));
    I(A_LDR(6, 11, SP_MASK));
    I(A_CMP_IMM(6, 0));
    I(COND_NE(A_ADD_REG(6, 6, 1)));
    I(A_LDR(2, 11, SP_COUNT));
    I(A_LDR(3, 11, SP_SX));
    I(A_LDR(4, 11, SP_ERR));
    I(A_MOV_IMM(7, 0));                         /* r7 = shift, r8 = pixels, */
    I(A_MOV_IMM(8, 0));                         /* r9 = mask of this word */
    I(A_MOV_IMM(9, 0));
    L("sp_line_pixel");
    I(A_LDR(0, 11, SP_FIRST));
    I(A_LDR(1, 11, SP_BPC));
    I(A_ADD_REG_LSLR(0, 0, 3, 1));
    I(A_LSR_IMM(12, 0, 5));
    I(A_AND_IMM(0, 0, 31));
    I(A_LDR_INDEX(1, 5, 12));
    I(A_LSR_REG(1, 1, 0));
    I(A_CMP_IMM(6, 0));
    I(COND_NE(A_LDR_INDEX(12, 6, 12)));
    I(COND_NE(A_LSR_REG(12, 12, 0)));
    I(COND_EQ(A_MOV_IMM(12, 1)));
    I(A_LDR(0, 11, SP_SBITS));
    I(A_AND_REG(1, 1, 0));
    I(A_TST_REG(12, 0));
    I(A_LDR(0, 11, SP_DBITS));
    I(COND_NE(A_ORR_REG_LSLR(9, 9, 0, 7)));
    I(A_LDR(12, 11, SP_TABLE));
    I(A_CMP_IMM(12, 0));
    I(COND_NE(A_LDRB_REG(1, 12, 1)));
    I(A_AND_REG(1, 1, 0));
    I(A_ORR_REG_LSLR(8, 8, 1, 7));
    L("sp_line_shift");                         /* a bit for each one in r0 */
    I(A_ADD_IMM(7, 7, 1));
    I(A_LSR_IMM(0, 0, 1));
    I(A_CMP_IMM(0, 0));
    BNE("sp_line_shift");
    I(A_CMP_IMM(7, 32));
    I(COND_EQ(A_STR(9, 10, ROW_SIZE)));
    I(COND_EQ(A_STR_POST(8, 10, 4)));
    I(COND_EQ(A_MOV_IMM(7, 0)));
    I(COND_EQ(A_MOV_IMM(8, 0)));
    I(COND_EQ(A_MOV_IMM(9, 0)));
    I(A_LDR(0, 11, SP_XD));
    I(A_LDR(1, 11, SP_XM));
    I(A_ADD_REG(4, 4, 0));
    L("sp_line_step");
    I(A_CMP_R(4, 1));
    I(COND_CS(A_SUB_REG(4, 4, 1)));
    I(COND_CS(A_ADD_IMM(3, 3, 1)));
    BHS("sp_line_step");
    I(A_SUBS_IMM(2, 2, 1));
    BNE("sp_line_pixel");
    I(A_STR(9, 10, ROW_SIZE));
    I(A_STR(8, 10, 0));
    POP(0x4FF0u);
    SPV(0, SP_FLAGS);
    I(A_TST_IMM(0, 16));
    BNE("sp_fill");
    RET();

    /* ---- drawing into a sprite ----
     * 60: into its image, 61: its mask; r2 = 0: on the screen again.  r3 = 0,
     * or a place to keep the state of the VDU drivers for it.  Returns r0-r3
     * that would bring back what there was. */
    L("sp_output");
    SPV(4, SP_R(2));
    I(A_CMP_IMM(4, 0));
    BEQ("sp_output_known");
    I(A_CMP_IMM(5, 0));
    BNE("sp_output_user");
    V(9, VD_SYSTEM);
    I(A_MOV_IMM(5, 1));
    I(A_CMP_IMM(9, 0));
    SP_FAIL_ON(IF_EQ, E_NOSPRITES);
    L("sp_output_user");
    I(A_CMP_IMM(5, 1));
    TO(0x0B000000u, "sp_need");
    CALL("sp_look");
    SPV(0, SP_ROWLEN);
    I(A_CMP_IMM(0, ROW_BYTES));                 /* room in ROW_BUF */
    SP_FAIL_ON(IF_HI, E_SPRITESIZE);
    I(A_CMP_IMM(6, 61));
    SPV(7, SP_IMAGE);
    BNE("sp_output_plane");
    SPV(7, SP_MASK);
    I(A_CMP_IMM(7, 0));
    SP_FAIL_ON(IF_EQ, E_NOMASK);
    L("sp_output_plane");                       /* r7 = where to draw */
    SSP(8, SP_R(2), 12);
    L("sp_output_known");
    CALL("sp_keep");
    SP(12);
    I(A_ADD_IMM(12, 12, SP_OUT));
    I(A_LDM_NOWB(12, 0x000Fu));
    PUSH(0x000Fu);                              /* what there was */
    SP(12);
    I(A_LDM_NOWB(12, 0x000Fu));
    I(A_CMP_IMM(2, 0));
    BNE("sp_output_sprite");
    CALL("sp_screen");
    B("sp_output_end");
    L("sp_output_sprite");
    I(A_ORR_IMM(0, 6, 0x200));
    SV(0, VD_SPRITE);                           /* not 0 */
    PUSH(0x000Fu);
    I(A_CMP_IMM(3, 1));
    I(COND_HI(A_LDR(1, 3, 0)));
    I(COND_HI(A_CMP_IMM(1, 0)));
    BHI("sp_output_back");
    CALL("sp_begin");
    B("sp_output_place");
    L("sp_output_back");
    I(A_ADD_IMM(0, 3, 4));
    CALL("sp_restore");
    L("sp_output_place");
    I(A_STR(7, 10, B_SCREEN));                  /* it may have moved */
    POP(0x000Fu);
    I(A_MOV_REG(4, 0));
    I(A_MOV_REG(5, 1));
    I(A_MOV_REG(6, 2));
    I(A_MOV_REG(7, 3));
    L("sp_output_end");                         /* r4-r7 = what is current */
    SP(12);
    I(A_ADD_IMM(12, 12, SP_OUT));
    I(A_STMIA(12, 0x00F0u));
    POP(0x000Fu);
    I(A_CMP_IMM(0, 0));
    I(COND_EQ(A_MOV_IMM(0, 0x200)));
    I(COND_EQ(A_ORR_IMM(0, 0, 60)));
    SP(12);
    I(A_STMIA(12, 0x000Fu));
    B("sp_end");
    L("sp_output_size");
    CALL("sp_look");
    I(A_MOV_IMM(0, SP_SAVE));
    SSP(0, SP_R(3), 12);
    B("sp_end");

    /* The state of what is drawn on now is kept.  Uses r0-r3, r12. */
    L("sp_keep");
    PUSH(0x4000u);
    V(0, VD_SPRITE);
    I(A_CMP_IMM(0, 0));
    SP(0);
    I(COND_EQ(A_ADD_IMM(0, 0, SP_SCREEN)));
    BEQ("sp_keep_it");
    I(A_LDR(0, 0, SP_OUT + 12));
    I(A_CMP_IMM(0, 1));
    I(COND(9, A_LDMIA(13, 0x8000u)));           /* LS: there is no place */
    I(A_MOV_IMM(1, 1));
    I(A_STR_POST(1, 0, 4));
    L("sp_keep_it");                            /* at r0 */
    I(A_MOV_REG(1, 0));
    I(A_MOV_REG(0, 11));
    I(A_MOV_IMM(2, 0xF0));
    CALL("sp_move_down");
    I(A_MOV_REG(0, 10));
    I(A_MOV_IMM(2, 0x48));
    CALL("sp_move_down");
    POP(0x8000u);
    L("sp_restore");                            /* from r0 */
    PUSH(0x4000u);
    I(A_MOV_REG(1, 11));
    I(A_MOV_IMM(2, 0xF0));
    CALL("sp_move_down");
    I(A_MOV_REG(1, 10));
    I(A_MOV_IMM(2, 0x48));
    CALL("sp_move_down");
    POP(0x8000u);
    /* Drawing is on the screen again, if it was not; -> r4-r7 = 0.  From
     * OS_SpriteOp, a change of mode and the prompt.  Uses r0-r3. */
    L("sp_screen");
    PUSH(0x4000u);
    V(0, VD_SPRITE);
    I(A_CMP_IMM(0, 0));
    BEQ("sp_screen_end");
    SP(0);
    I(A_ADD_IMM(0, 0, SP_SCREEN));
    CALL("sp_restore");
    I(A_MOV_IMM(0, 0));
    SV(0, VD_SPRITE);
    L("sp_screen_end");
    I(A_MOV_IMM(4, 0));
    I(A_MOV_IMM(5, 0));
    I(A_MOV_IMM(6, 0));
    I(A_MOV_IMM(7, 0));
    SP(0);
    I(A_ADD_IMM(0, 0, SP_OUT));
    I(A_STMIA(0, 0x00F0u));
    POP(0x8000u);
    /* The state for sprite r8 when it is first drawn into. */
    L("sp_begin");
    PUSH(0x43F0u);
    I(A_LDR(0, 8, S_MODE));
    SV(0, VD_MODE);
    I(A_STR(0, 10, B_MODE));
    CALL("vd_mode_entry");
    static const uint8_t kept[][2] = { { 20, VD_BPP }, { 24, VD_BPC }, { 32, VD_XEIG },
        { 36, VD_YEIG } };
    for (unsigned i = 0; i < sizeof kept / sizeof kept[0]; i++) {
        I(A_LDR(0, 4, kept[i][0]));
        SV(0, kept[i][1]);
    }
    V(1, VD_BPC);
    I(A_STR(1, 10, 44));
    I(A_MOV_IMM(0, 8));                         /* the height of a character */
    SV(0, VD_CELLH);
    SP(12);
    I(A_LDR(2, 12, SP_W));
    I(A_STR(2, 10, 52));
    I(A_LSR_IMM(3, 2, 3));
    I(A_STR(3, 10, B_COLS));
    I(A_SUB_IMM(2, 2, 1));
    SV(2, VD_XMAX);
    I(A_LDR(2, 12, SP_H));
    I(A_STR(2, 10, 56));
    I(A_LSR_IMM(3, 2, 3));
    I(A_STR(3, 10, B_ROWS));
    I(A_SUB_IMM(2, 2, 1));
    SV(2, VD_YMAX);
    I(A_LDR(1, 12, SP_ROWLEN));
    I(A_STR(1, 10, 40));
    SV(1, VD_BPR);
    I(A_ADD_IMM(2, 2, 1));
    I(A_MUL(0, 2, 1));
    I(A_STR(0, 10, 48));
    I(A_MOV_IMM(0, 0));
    SV(0, VD_NEED);
    V(0, VD_FLAGS);
    I(A_AND_IMM(0, 0, 4));
    SV(0, VD_FLAGS);
    CALL("vd_dots");
    CALL("vd_20");
    CALL("vd_26");
    POP(0x83F0u);

    /* ---- the screen as a file ----
     * r2 = its name; the graphics window is one sprite. */

    /* A SWI about the file failed.  Closes it.  Keeps the error. */
    L("sp_file_failed");
    CALL("sp_file_close");
    B("sp_failed");
    L("sp_file_close");
    SPV(1, SP_HANDLE);
    I(A_MOV_IMM(0, 0));
    PUSH(0x4000u);
    I(A_SWI(OS_Find | OS_X));
    POP(0x8000u);
    /* r0 = how, r8 = name */
    L("sp_file_open");
    PUSH(0x4000u);
    I(A_MOV_REG(1, 8));
    I(A_SWI(OS_Find | OS_X));
    BVS("sp_failed");
    I(A_CMP_IMM(0, 0));
    SP_FAIL_ON(IF_EQ, E_NOTFOUND);
    SSP(0, SP_HANDLE, 12);
    POP(0x8000u);
    /* r3 bytes at r2: r0 = 2: out, 4: in */
    L("sp_file_bytes");
    PUSH(0x4010u);
    SPV(1, SP_HANDLE);
    I(A_SWI(OS_GBPB | OS_X));
    BVS("sp_file_failed");
    I(A_CMP_IMM(3, 0));
    BNE("sp_file_short");
    POP(0x8010u);
    L("sp_file_short");
    CALL("sp_file_close");
    SP_FAIL_ON(0xEA000000u, E_SPRITEFILE);
    /* r3 = not 0: with the palette */
    L("sp_screen_save");
    CALL("sp_screen");
    I(A_MOV_IMM(1, ROW_BUF));                    /* the header */
    I(A_MOV_IMM(0, 0));
    for (unsigned i = 0; i < 14; i++) I(A_STR(0, 1, 4 * i));
    I(A_MOV_IMM(0, 1));
    I(A_STR(0, 1, 0));
    I(A_MOV_IMM(0, 16));
    I(A_STR(0, 1, 4));
    I(A_ADD_IMM(1, 1, 12));
    static const char name[12] = "screendump";
    for (unsigned i = 0; i < 10; i++) {
        I(A_MOV_IMM(0, (uint8_t)name[i]));
        I(A_STRB(0, 1, S_NAME + i));
    }
    V(3, VD_BPC);
    V(4, VD_WL);
    I(A_LSL_BY(4, 4, 3));
    V(5, VD_WR);
    I(A_ADD_IMM(5, 5, 1));
    I(A_LSL_BY(5, 5, 3));
    I(A_SUB_IMM(5, 5, 1));
    I(A_AND_IMM(0, 4, 31));
    I(A_STR(0, 1, S_FIRST));
    I(A_AND_IMM(0, 5, 31));
    I(A_STR(0, 1, S_LAST));
    I(A_LSR_IMM(4, 4, 5));                      /* first word of a row */
    I(A_LSR_IMM(5, 5, 5));
    I(A_SUB_REG(5, 5, 4));                      /* words - 1 */
    I(A_STR(5, 1, S_WORDS));
    I(A_ADD_IMM(5, 5, 1));
    V(6, VD_WT);
    V(7, VD_WB);
    I(A_SUB_REG(7, 6, 7));                      /* rows - 1 */
    I(A_STR(7, 1, S_ROWS));
    I(A_LDR(0, 10, B_MODE));
    I(A_STR(0, 1, S_MODE));
    SPV(9, SP_R(3));                            /* r9 = bytes of palette */
    I(A_CMP_IMM(9, 0));
    I(COND_NE(A_MOV_IMM(9, 128)));
    V(3, VD_BPP);
    I(A_CMP_IMM(3, 1));
    I(COND_LO(A_LSR_IMM(9, 9, 3)));
    I(COND_EQ(A_LSR_IMM(9, 9, 2)));
    I(A_ADD_IMM(0, 9, S_HEADER));
    I(A_STR(0, 1, S_IMAGE));
    I(A_STR(0, 1, S_MASK));
    I(A_ADD_IMM(2, 7, 1));
    I(A_MUL(3, 2, 5));
    I(A_ADD_REG_LSL(0, 0, 3, 2));
    I(A_STR(0, 1, S_NEXT));
    I(A_ADD_IMM(0, 0, 16));
    I(A_MOV_IMM(2, ROW_BUF));
    I(A_STR(0, 2, 8));                          /* the end of the file */
    PUSH(0x0010u);
    I(A_ADD_IMM(1, 1, S_HEADER));
    I(A_MOV_REG(0, 9));
    CALL("sp_palette");
    POP(0x0010u);
    I(A_MOV_IMM(0, 0x80));
    CALL("sp_file_open");
    I(A_MOV_IMM(2, ROW_BUF));
    I(A_ADD_IMM(3, 9, S_HEADER + 12));
    I(A_MOV_IMM(0, 2));
    CALL("sp_file_bytes");
    L("sp_screen_save_row");                    /* r6 = row, r7 = rows - 1 */
    I(A_MOV_IMM(0, 0));
    I(A_MOV_REG(1, 6));
    CALL("gp_address");
    I(A_ADD_REG_LSL(2, 0, 4, 2));
    I(A_MOV_LSL(3, 5, 2));
    I(A_MOV_IMM(0, 2));
    CALL("sp_file_bytes");
    I(A_SUB_IMM(6, 6, 1));
    I(A_SUBS_IMM(7, 7, 1));
    BGE("sp_screen_save_row");
    CALL("sp_file_close");
    I(A_MOV_REG(1, 8));
    I(A_MOV_IMM(2, 0xF00));
    I(A_ADD_IMM(2, 2, 0xF9));
    I(A_MOV_IMM(0, 18));
    I(A_SWI(OS_File | OS_X));
    BVS("sp_failed");
    B("sp_end");
    /* Its first sprite -> the bottom left of the graphics window, and its
     * palette, if it has one. */
    L("sp_screen_load");
    I(A_MOV_IMM(0, 0x40));
    CALL("sp_file_open");
    I(A_MOV_IMM(2, ROW_BUF));
    I(A_MOV_IMM(3, 12));
    I(A_MOV_IMM(0, 4));
    CALL("sp_file_bytes");
    I(A_MOV_IMM(5, ROW_BUF));
    I(A_LDR(4, 5, 0));
    I(A_CMP_IMM(4, 0));
    I(A_LDR(4, 5, 4));
    I(COND_NE(A_CMP_IMM(4, 16)));               /* one at the start of it */
    BNE("sp_file_short");
    I(A_MOV_IMM(2, ROW_BUF));
    I(A_MOV_IMM(3, S_HEADER));
    I(A_MOV_IMM(0, 4));
    CALL("sp_file_bytes");
    I(A_MOV_IMM(8, ROW_BUF));
    CALL("sp_look");
    I(A_LDR(4, 8, S_IMAGE));
    I(A_SUBS_IMM(4, 4, S_HEADER));              /* bytes of palette */
    BLT("sp_file_short");
    I(A_LDR(5, 8, S_MODE));                     /* it goes to its own mode */
    I(A_MOV_IMM(0, 135));
    SWI_(OS_Byte);
    I(A_CMP_R(2, 5));
    BEQ("sp_screen_load_mode");
    SWI_(0x100 + 22);
    I(A_MOV_REG(0, 5));
    SWI_(OS_WriteC);
    L("sp_screen_load_mode");
    SPV(0, SP_BPC);
    V(1, VD_BPC);
    SPV(5, SP_ROWLEN);
    I(A_CMP_R(0, 1));
    I(COND_EQ(A_CMP_IMM(5, ROW_BYTES)));
    BHI("sp_screen_load_bad");
    I(A_CMP_R(0, 1));
    BNE("sp_screen_load_bad");
    I(A_CMP_IMM(4, 512));
    BHI("sp_screen_load_bad");
    I(A_CMP_IMM(4, 0));
    I(A_MOV_REG(3, 4));
    BEQ("sp_screen_load_rows");
    I(A_MOV_IMM(2, ROW_BUF));
    I(A_MOV_IMM(0, 4));
    CALL("sp_file_bytes");
    I(A_MOV_IMM(6, 0));
    L("sp_screen_load_colour");
    I(A_MOV_IMM(0, ROW_BUF));
    I(A_ADD_REG_LSL(0, 0, 6, 3));
    I(A_LDR(1, 0, 0));                          /* &BBGGRR00 -> &BGR */
    I(A_LSR_IMM(2, 1, 12));
    I(A_AND_IMM(3, 2, 0xF));
    I(A_LSR_IMM(2, 1, 16));
    I(A_AND_IMM(2, 2, 0xF0));
    I(A_ORR_REG(3, 3, 2));
    I(A_LSR_IMM(2, 1, 20));
    I(A_AND_IMM(2, 2, 0xF00));
    I(A_ORR_REG(1, 3, 2));
    I(A_MOV_REG(0, 6));
    CALL("vd_palette");
    I(A_ADD_IMM(6, 6, 1));
    I(A_CMP_IMM(6, 16));
    I(COND_LO(A_CMP_REG_LSL(4, 6, 3)));         /* CMP r4, r6, LSL #3 */
    BHI("sp_screen_load_colour");
    L("sp_screen_load_rows");
    SPV(6, SP_H);
    V(7, VD_WB);
    I(A_ADD_REG(7, 7, 6));
    L("sp_screen_load_row");
    I(A_SUB_IMM(7, 7, 1));
    I(A_MOV_IMM(2, ROW_BUF));
    I(A_MOV_REG(3, 5));
    I(A_MOV_IMM(0, 4));
    CALL("sp_file_bytes");
    PUSH(0x0040u);
    I(A_MOV_IMM(0, ROW_BUF));
    SPV(1, SP_FIRST);
    V(2, VD_WL);
    I(A_MOV_REG(3, 7));
    SPV(6, SP_W);
    I(A_MOV_IMM(8, 0));
    CALL("gp_blit");
    POP(0x0040u);
    I(A_SUBS_IMM(6, 6, 1));
    BNE("sp_screen_load_row");
    CALL("sp_file_close");
    B("sp_end");
    L("sp_screen_load_bad");
    CALL("sp_file_close");
    SP_FAIL_ON(0xEA000000u, E_MODE);

    *cp = c;
    *pcp = pc;
}
#endif
