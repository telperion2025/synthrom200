/* SPDX-License-Identifier: Apache-2.0
 * kernel.h - calls the parts of the kernel that are written in C: c/kernel.c.
 *
 * Included by oscalls.h after modules.h.  The address of each function is in
 * the C code's image, in the order of kernel_calls here.  They are entered in
 * SVC mode with their arguments in r0-r3 and use r0-r3 and r12.
 */
#ifndef ROM_KERNEL_H
#define ROM_KERNEL_H

#define K_BASE     (RMA_BASE + 0x6300u) /* workspace, as in c/link.ld */
#define K_SIZE     0x0F00u
#define K_TABLE    (CI_BASE + 0x40u)

static const char *const kernel_calls[] = {
    "kc_start", "kc_mode", "kc_vsync", "kc_hide_cursor",
    "kc_mouse_move", "kc_mouse_button", "kc_mouse", "kc_word21",
    "kc_byte106", "kc_vdu23", "kc_cursors", "kc_flush_mouse",
    "kc_read_map", "kc_set_map", "kc_program_end",
    "kc_ecf_origin", "kc_path", "kc_fpe", "kc_fault", "kc_fscontrol" };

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
        { "ks_ecf", "kc_ecf_origin" }, { "ks_fscontrol", "kc_fscontrol" } };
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

    /* Takes the text cursor off the screen.  Keeps all registers but r14. */
    L("vd_hide");
    PUSH(0x500Fu);
    CALL("kc_hide_cursor");
    POP(0x900Fu);

    /* OS_Word 21 and OS_Byte 106 */
    L("cs_word_mouse");
    I(A_MOV_REG(0, 1));
    CALL("kc_word21");
    B("x_done");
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

    *cp = c;
    *pcp = pc;
}

/* Before the screen is read or changed; r11 = VD_BASE.  Uses rs. */
#define HIDE_CURSOR(rs) do { V(rs, VD_CURSOR); I(A_CMP_IMM(rs, 0)); \
                             TO(0x1B000000u, "vd_hide"); } while (0)
#endif
