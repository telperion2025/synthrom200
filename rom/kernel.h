/* SPDX-License-Identifier: Apache-2.0
 * kernel.h - calls the parts of the kernel that are written in C: c/kernel.c.
 *
 * Included by oscalls.h after modules.h.  The address of each function is in
 * the C code's image, in the order of kernel_calls here.  They are entered in
 * SVC mode with their arguments in r0-r3 and use r0-r3 and r12.  C code
 * calls iq_poll, iq_poll_b, gp_set, gp_span, ks_file_command, ks_command,
 * oc_env_start, iq_vector and vd_scroll through their addresses at C_CALLS.
 */
#ifndef ROM_KERNEL_H
#define ROM_KERNEL_H

#define K_BASE     (RMA_BASE + 0x6300u) /* workspace, as in c/link.ld */
#define K_SIZE     0x0F00u
#define K_TABLE    (CI_BASE + 0x80u)
#define C_CALLS    0x759F4u     /* ROM offset, as in c/calls.S */

static const char *const kernel_calls[] = {
    "kc_start", "kc_mode", "kc_vsync", "kc_hide_cursor",
    "kc_mouse_move", "kc_mouse_button", "kc_mouse", "kc_word21",
    "kc_byte106", "kc_vdu23", "kc_cursors", "kc_flush_mouse",
    "kc_read_map", "kc_set_map", "kc_program_end",
    "kc_ecf_origin", "kc_path", "kc_fpe", "kc_fault", "kc_fscontrol",
    "kc_name", "kc_drive", "kc_disc_name", "kc_resolve", "kc_read_dir",
    "kc_write_dir", "kc_allocate", "kc_extend", "kc_release", "kc_save",
    "kc_delete", "kc_mkdir", "kc_rename", "kc_compact",
    "kc_hard", "kc_sound", "kc_sound_word", "kc_bell",
    "kc_config", "kc_configure", "kc_boot",
    "kc_ram_area", "kc_filing_system",
    "kc_disc_map", "kc_address", "kc_set_option",
    "kc_fs_call", "kc_fs_command", "kc_fs_look", "kc_fs_whole", "kc_fs_base",
    "kc_print", "kc_print_char", "kc_print_type", "kc_print_buffer", "kc_flush", "kc_print_go",
    "kc_mode_check", "kc_first_mode", "kc_country_byte", "kc_plug_in", "kc_modules", "kc_help", "kc_syntax", "kc_tidy",
    "kc_shown", "kc_set_dir", "kc_mounted", "kc_dismount", "kc_show_char", "kc_keep_regs", "kc_plot_sprite",
    "kc_redirect", "kc_redirect_start", "kc_redirect_handler", "kc_redirect_none", "kc_alias_lines",
    "kc_obey_line", "kc_obey_end", "kc_closed", "kc_out", "kc_plot", "kc_input_end", "kc_escaped",
    "kc_typed", "kc_next_key", "kc_byte", "kc_readline", "kc_copy_end", "kc_scrolled",
    "kc_serial_go", "kc_serial_op", "kc_serial_byte", "kc_serial_out", "kc_escape_char",
    "kc_heap_back", "kc_heap_grow", "kc_transient",
    "kc_more", "kc_env_start", "kc_env_clear", "kc_exception",
    "kc_set_var", "kc_read_var", "kc_make_vars",
    "kc_buffer", "kc_unhooked", "kc_unknown_vdu", "kc_unknown_plot", "kc_error", "kc_new_mode", "kc_mode_set",
    "kc_flash_colour", "kc_paged", "kc_claim_screen", "kc_more_byte", "kc_more_word",
    "kc_sprite_op", "kc_changed", "kc_dictionary",
    "kc_cursor", "kc_draw_graphic", "kc_teletext", "kc_teletext_blank",
    "kc_font_plot", "kc_font_text",
    "kc_card_module", "kc_card_of", "kc_card_claim", "kc_card_irq", "kc_card_drop", "kc_card_settle",
    "kc_run", "kc_move", "kc_iic", "kc_vdu_address", "kc_colour_blocks", "kc_csd", "kc_kept", "kc_goes_inside", "kc_choose" };

static void emit_kernel(rom_asm *ra, uint32_t *rom, uint32_t **cp, uint32_t *pcp)
{
    uint32_t *c = *cp, pc = *pcp;
    for (unsigned i = 0; i < sizeof kernel_calls / sizeof kernel_calls[0]; i++) {
        L(kernel_calls[i]);
        ROMADDR(12, K_TABLE);
        I(A_LDR(15, 12, 4 * i));
    }

    /* SWIs: each gets the frame of the dispatcher and returns 0 or an error. */
    static const char *const swis[][2] = {
        { "ks_mouse", "kc_mouse" }, { "ks_cursors", "kc_cursors" },
        { "ks_read_map", "kc_read_map" }, { "ks_set_map", "kc_set_map" },
        { "ks_ecf", "kc_ecf_origin" }, { "ks_ram_area", "kc_ram_area" },
        { "ks_print_char", "kc_print_char" }, { "ks_card_claim", "kc_card_claim" }, { "ks_serial", "kc_serial_op" }, { "ks_more", "kc_more" }, { "oc_control", "kc_more" }, { "ks_iic", "kc_iic" },
        { "cs_screen", "kc_claim_screen" }, { "cs_keys", "kc_more" }, { "oc_readline", "kc_readline" } };
    for (unsigned i = 0; i < sizeof swis / sizeof swis[0]; i++) {
        L(swis[i][0]);
        I(A_MOV_REG(0, 13));
        CALL(swis[i][1]);
        B("ks_end");
    }
    L("ks_end");
    I(A_CMP_IMM(0, 0));
    TO(0x1B000000u, "md_raise");
    B("oc_ret");

    /* OS_FSControl: 1 = run the command at R2_EXPAND, which may not come back;
     * if it does, r0-r3 are as they were. */
    L("ks_fscontrol");
    I(A_MOV_REG(0, 13));
    CALL("kc_fscontrol");
    I(A_CMP_IMM(0, 1));
    BNE("ks_end");
    I(A_LDR(0, 13, F_NUM));
    I(A_ORR_IMM(0, 0, SWI_KEEP));
    I(A_STR(0, 13, F_NUM));
    CALL("st_begin");
    I(A_MOV_IMM(4, R2_EXPAND & 0xFF00u));
    I(A_ADD_IMM(4, 4, R2_EXPAND & 0xFFu));
    B("cli_run");
    /* For C: the command r0, one of files or another one -> 0: no such one */
    static const char *const commands[][2] = {
        { "ks_file_command", "cm_try" }, { "ks_command", "cm_try_os" } };
    for (unsigned i = 0; i < 2; i++) {
        L(commands[i][0]);
        PUSH(0x4010u);
        I(A_MOV_REG(4, 0));
        CALL(commands[i][1]);
        POP(0x8010u);
    }

    /* Takes the text cursor off the screen.  Keeps all registers but r14. */
    L("vd_hide");
    PUSH(0x500Fu);
    CALL("kc_hide_cursor");
    POP(0x900Fu);

    /* OS_Word 21 and OS_Byte 106 */
    L("cs_word_mouse");
    I(A_MOV_REG(0, 1));
    CALL("kc_word21");
    B("oc_ret");
    L("by_country");                            /* 20, 25, 70, 71, 114 and 144 */
    I(A_MOV_REG(0, 13));
    CALL("kc_country_byte");
    B("oc_ret");
    L("by_pointer");
    I(A_MOV_REG(0, 1));
    CALL("kc_byte106");
    I(A_MOV_REG(1, 0));
    B("by_return_one");

    /* From the keyboard, on any stack: r0, r1 = how the mouse has moved; r0 =
     * a button.  Keep all registers but r0, r14. */
    L("ks_mouse_move");
    PUSH(0x500Eu);
    CALL("kc_mouse_move");
    POP(0x900Eu);
    L("ks_mouse_button");
    PUSH(0x500Eu);
    CALL("kc_mouse_button");
    POP(0x900Eu);

    /* ---- discs: c/disc.c ----
     * All keep r1-r12 but for what they return; r0 = the result, 0 if it
     * failed.  A sector has its drive in the top three bits. */
    /* r1 = name -> r5 = sector, r6 = length, r8 = entry, or 0 */
    L("x_resolve");
    PUSH(0x5FFEu);
    I(A_MOV_REG(0, 1));
    I(A_SUB_IMM(13, 13, 12));
    I(A_MOV_REG(1, 13));
    CALL("kc_resolve");
    I(A_LDMIA(13, 0x000Eu));
    I(A_CMP_IMM(0, 0));
    for (unsigned i = 0; i < 3; i++)            /* r5, r6 and r8 */
        I(COND_NE(A_STR(1 + (int)i, 13, i < 2 ? 16 + 4 * i : 28)));
    POP(0x9FFEu);
    /* r1 = name, r2 = load, r3 = exec, [sp] = start, end of the data */
    L("x_save");
    PUSH(0x5FFEu);
    I(A_MOV_REG(0, 1));
    I(A_MOV_REG(1, 2));
    I(A_MOV_REG(2, 3));
    I(A_ADD_IMM(3, 13, 4 * 13));
    CALL("kc_save");
    POP(0x9FFEu);
    /* Sector r5 from or to r7 -> r0 = 1, or 0 if it failed, r7 = after it.
     * x_write_on: the next one will be written soon, or at least a directory. */
    static const char *const hard[] = { "hd_read", "hd_write", "x_write_on" };
    for (unsigned i = 0; i < 3; i++) {
        L(hard[i]);
        PUSH(0x5FFEu);
        I(A_ADD_IMM(0, 7, 0x100));
        I(A_STR(0, 13, 24));
        I(A_MOV_IMM(0, i));
        I(A_MOV_REG(1, 5));
        I(A_MOV_REG(2, 7));
        I(A_MOV_IMM(3, 1));
        CALL("kc_hard");
        POP(0x9FFEu);
    }
    static const struct { const char *name, *to; int r0, r1; } discs[] = {
        { "x_read_dir", "kc_read_dir", 5, 1 },  /* r5 = sector */
        { "x_write_dir", "kc_write_dir", 5, 1 },
        { "x_alloc", "kc_allocate", 0, 1 },     /* r0 sectors, r1 = directory */
        { "x_extend", "kc_extend", 0, 1 },      /* r0 sectors at r1 */
        { "x_free", "kc_release", 0, 1 },       /* r0 = sector, r1 = count */
        { "x_delete", "kc_delete", 1, 1 },      /* r1 = name */
        { "x_mkdir", "kc_mkdir", 1, 1 },
        { "x_rename", "kc_rename", 1, 2 },      /* r1 = old, r2 = new name */
        { "x_disc_map", "kc_disc_map", 5, 1 },  /* r5 = sector */
        { "x_address", "kc_address", 0, 1 },    /* r0 = sector -> as in OC_DIR */
        { "x_set_option", "kc_set_option", 5, 6 },  /* r5 = sector, r6 = *Opt 4 */
        { "x_compact", "kc_compact", 5, 1 },    /* r5 = drive */
        { "x_copy_name", "kc_name", 1, 0 },     /* r1 = name, r0 = to */
        { "x_drive", "kc_drive", 1, 1 },        /* r1 = name of a drive */
        { "x_disc_name", "kc_disc_name", 5, 1 } }; /* r5 = drive, r1 = to */
    for (unsigned i = 0; i < sizeof discs / sizeof discs[0]; i++) {
        L(discs[i].name);
        PUSH(0x5FFEu);
        if (discs[i].r1 == 0) {
            I(A_MOV_REG(2, 0));
            I(A_MOV_REG(0, 1));
            I(A_MOV_REG(1, 2));
        } else {
            if (discs[i].r0) I(A_MOV_REG(0, discs[i].r0));
            if (discs[i].r1 != 1) I(A_MOV_REG(1, discs[i].r1));
        }
        CALL(discs[i].to);
        POP(0x9FFEu);
    }

    *cp = c;
    *pcp = pc;
}

/* Before the screen is read or changed; r11 = VD_BASE.  Uses rs. */
#define HIDE_CURSOR(rs) do { V(rs, VD_CURSOR); I(A_CMP_IMM(rs, 0)); \
                             TO(0x1B000000u, "vd_hide"); } while (0)
#endif
