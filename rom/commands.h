/*
 * commands.h -- the filing system star commands.
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Included by mksynthrom.c.  OS_CLI calls cm_try with the command in r4.  A
 * command here is matched whole, or cut short with a dot ("*FileI."), in any
 * case; "*." is *Cat.  They are for ADFS and RAM; those for a filing system in
 * a module go to c/fsmodule.c.
 * The table also holds the commands of oscommands.h, which do not; OS_CLI
 * looks for those with cm_try_os before it translates the line.
 *
 * The commands use the public SWIs in their X form, so every rule about open,
 * locked or missing files is in one place.  An error from a SWI is already
 * raised when it comes back: the command only has to stop (cm_exit).
 */

/* Workspace, in the module area. */
#define CM_WORK    (RMA_BASE + 0x3900u)
#define W_A        0x000u       /* a path */
#define W_B        0x100u       /* another one */
#define W_BUF      0x200u       /* one OS_GBPB 10 entry: E_* below */
#define W_VARS     0x240u
#define W_DIR      0x300u       /* what comes before the matched names */
#define W_DST      0x400u       /* destination of *Copy */
#define W_LIST     0x500u       /* matched names, 77 entries of 32 bytes */
#define W_COPY     0xF00u       /* file data */
#define W_COPYSIZE 0x1B00u
#define CM_SIZE    (W_COPY + W_COPYSIZE)

#define V_SP       0x00u        /* stack pointer to leave with */
#define V_HANDLE   0x04u        /* files to close when leaving, or 0 */
#define V_HANDLE2  0x08u
#define V_OPTS     0x0Cu        /* option letters given: bit n = 'A' + n */
#define V_COUNT    0x10u
#define V_BYTES    0x14u
#define V_OP       0x18u        /* 0 count, 1 wipe, 2 copy */
#define V_ENTRY    0x1Cu        /* table entry of the command */

#define N_LOAD     0u
#define N_EXEC     4u
#define N_LEN      8u
#define N_ATTR     12u
#define N_TYPE     16u
#define N_NAME     20u

#define CM_TABLE   0x76400u     /* ROM offset: {name[12], syntax[52]} */
#define CM_TYPES   0x75E00u     /* ROM offset: {type, name[8]} */
#define CM_MONTHS  0x75F00u     /* ROM offset: {days, name[3]} */
#define CM_PATHMAX 126          /* OS_File takes no more */

#define OPT(c) (1u << ((c) - 'A'))

#define CM_LIST(X) \
    X(cat,      "Cat",      "[<directory>]") \
    X(ex,       "Ex",       "[<directory>]") \
    X(info,     "Info",     "<object>") \
    X(fileinfo, "FileInfo", "<object>") \
    X(dir,      "Dir",      "[<directory>]") \
    X(up,       "Up",       "[<levels>]") \
    X(cdir,     "CDir",     "<directory>") \
    X(access,   "Access",   "<object> [<attributes>]") \
    X(save,     "Save",     "<file> <start> <end>|+<length>") \
    X(load,     "Load",     "<file> [<address>]") \
    X(lib,      "Lib",      "[<directory>]") \
    X(type,     "Type",     "<file>") \
    X(list,     "List",     "<file>") \
    X(print,    "Print",    "<file>") \
    X(dump,     "Dump",     "<file> [<offset>]") \
    X(copy,     "Copy",     "<source> <destination> [<options>]") \
    X(rename,   "Rename",   "<object> <new name>") \
    X(delete,   "Delete",   "<object>") \
    X(remove,   "Remove",   "<object>") \
    X(wipe,     "Wipe",     "<objects> [<options>]") \
    X(create,   "Create",   "<file> [<length>]") \
    X(settype,  "SetType",  "<file> <type>") \
    X(stamp,    "Stamp",    "<file>") \
    X(count,    "Count",    "<objects>") \
    X(enumdir,  "EnumDir",  "<directory> <file> [<pattern>]") \
    X(free,     "Free",     "[<disc>]") \
    X(map,      "Map",      "[<disc>]") \
    X(compact,  "Compact",  "[<disc>]") \
    X(build,    "Build",    "<file>") \
    X(append,   "Append",   "<file>") \
    X(close,    "Close",    "") \
    X(shut,     "Shut",     "") \
    X(drive,    "Drive",    "<drive>") \
    X(mount,    "Mount",    "[<disc>]") \
    X(dismount, "Dismount", "[<disc>]") \
    X(exec,     "Exec",     "[<file>]") \
    X(obey,     "Obey",     "[-v] [-c] <file> [<parameters>]") \
    X(spool,    "Spool",    "[<file>]") \
    X(spoolon,  "SpoolOn",  "[<file>]") \
    X(rmload,   "RMLoad",   "<file> [<parameters>]") \
    X(rmrun,    "RMRun",    "<file> [<parameters>]") \
    X(echo,     "Echo",     "<text>") \
    X(configure, "Configure", "[<option> [<value>]]") \
    X(status,   "Status",   "[<option>]") \
    X(error,    "Error",    "[<number>] <text>") \
    X(eval,     "Eval",     "<expression>") \
    X(fx,       "FX",       "<reason>[,<r1>[,<r2>]]") \
    X(help,     "Help",     "[<subject>]") \
    X(ignore,   "Ignore",   "[<number>]") \
    X(if,       "If",       "<expression> Then <command> [Else ..]") \
    X(key,      "Key",      "<key number> [<text>]") \
    X(modules,  "Modules",  "") \
    X(opt,      "Opt",      "[<option>[,<value>]]") \
    X(rmclear,  "RMClear",  "") \
    X(rmensure, "RMEnsure", "<module> <version> [<command>]") \
    X(rmkill,   "RMKill",   "<module>") \
    X(rmreinit, "RMReInit", "<module> [<parameters>]") \
    X(rmtidy,   "RMTidy",   "") \
    X(screenload, "ScreenLoad", "<file>") \
    X(screensave, "ScreenSave", "<file>") \
    X(set,      "Set",      "<name> <text>") \
    X(seteval,  "SetEval",  "<name> <expression>") \
    X(setmacro, "SetMacro", "<name> <text>") \
    X(show,     "Show",     "[<name>]") \
    X(time,     "Time",     "") \
    X(unset,    "Unset",    "<name>") \
    X(shutdown, "ShutDown", "") \
    X(ram,      "RAM",      "") \
    X(adfs,     "ADFS",     "")
#define CM_FIRST_OS cm_n_echo   /* the first that needs no filing system */

#define X(id, name, args) cm_n_##id,
enum cm_number { CM_LIST(X) CM_COUNT };
#undef X

static void cm_tables(uint32_t *rom)
{
    struct entry { char name[12], syntax[52]; };
#define X(id, name, args) { name, "Syntax: *" name " " args },
    static const struct entry t[] = { CM_LIST(X) };
#undef X
    static const struct { uint32_t type; char name[8]; } types[] = {
        { 0xFFF, "Text" }, { 0xFFE, "Command" }, { 0xFFD, "Data" },
        { 0xFFC, "Utility" }, { 0xFFB, "BASIC" }, { 0xFFA, "Module" },
        { 0xFF9, "Sprite" }, { 0xFF8, "Absolut" }, { 0xFF7, "BBCfont" },
        { 0xFF6, "Font" }, { 0xFF5, "PoScrip" }, { 0xFF4, "Printou" },
        { 0xFF2, "Config" }, { 0xFEF, "Desktop" }, { 0xFEB, "Obey" },
        { 0xFEC, "Templat" }, { 0xFED, "Palette" }, { 0xAFF, "DrawFil" } };
    static const char month[12][5] = {
        "\037Jan", "\034Feb", "\037Mar", "\036Apr", "\037May", "\036Jun",
        "\037Jul", "\037Aug", "\036Sep", "\037Oct", "\036Nov", "\037Dec" };
    uint8_t *r = (uint8_t *)rom;
    _Static_assert(CM_TABLE + sizeof t <= 0x77800u, "command table size");
    _Static_assert(CM_TYPES + sizeof types + 4 <= CM_MONTHS, "type table size");
    memcpy(r + CM_TABLE, t, sizeof t);
    memcpy(r + CM_TYPES, types, sizeof types);
    memset(r + CM_TYPES + sizeof types, 0, 4);
    for (int i = 0; i < 12; i++)
        memcpy(r + CM_MONTHS + 4 * i, month[i], 4);
}

/* rd = workspace + offset; rd = ROM address */
#define WORK(rd, off) do { I(A_MOV_IMM(rd, RMA_BASE)); \
        I(A_ADD_IMM(rd, rd, CM_WORK - RMA_BASE)); \
        if ((off) != 0) I(A_ADD_IMM(rd, rd, off)); } while (0)
#define ROMADDR(rd, off) do { I(A_MOV_IMM(rd, ROM_BASE_ADDR)); \
        I(A_ADD_IMM(rd, rd, (off) & 0xFF0000u)); \
        I(A_ADD_IMM(rd, rd, (off) & 0xFF00u)); \
        if ((off) & 0xFFu) I(A_ADD_IMM(rd, rd, (off) & 0xFFu)); } while (0)
#define SWI_(n)  I(A_SWI((n) | OS_X))
#define TRY(n)   do { SWI_(n); BVS("cm_exit"); } while (0)
#define STOP_IF(cond, err) do { I(A_MOV_IMM(12, err)); TO(cond, "cm_fail"); } while (0)
#define STOP(err) STOP_IF(0xEA000000u, err)
#define CHAR(ch) SWI_(OS_WriteI + (ch))
#define GETVAR(rd, v) do { WORK(rd, W_VARS); I(A_LDR(rd, rd, v)); } while (0)
/* v = rs; uses rt */
#define SETVAR(rs, v, rt) do { WORK(rt, W_VARS); I(A_STR(rs, rt, v)); } while (0)
#define PRINT(s) do { static const char s_[] = s; \
        SWI_(OS_WriteS); \
        for (size_t i_ = 0; i_ < sizeof s_; i_ += 4) { \
            uint8_t w4_[4] = { 0, 0, 0, 0 }; \
            for (size_t j_ = 0; j_ < 4 && i_ + j_ < sizeof s_; j_++) \
                w4_[j_] = (uint8_t)s_[i_ + j_]; \
            I(w4_[0] | (uint32_t)w4_[1] << 8 | (uint32_t)w4_[2] << 16 | \
              (uint32_t)w4_[3] << 24); \
        } } while (0)

static void emit_commands(rom_asm *ra, uint32_t *rom, uint32_t **cp, uint32_t *pcp)
{
    uint32_t *c = *cp, pc = *pcp;

    /* r4 = command -> r0 = 1 if it was one of these; 0 if not, with r4 kept;
     * 2 if r4 is now another command to do instead. */
    L("cm_try_os");
    PUSH(0x4FF0u);
    I(A_LDRB(0, 4, 0));
    I(A_CMP_IMM(0, '|'));                       /* a comment */
    I(COND_EQ(A_MOV_IMM(0, 1)));
    I(COND_EQ(A_LDMIA(13, 0x8FF0u)));
    ROMADDR(5, CM_TABLE);
    I(A_ADD_IMM(5, 5, CM_FIRST_OS * 64));
    I(A_MOV_IMM(6, CM_FIRST_OS));
    I(A_MOV_IMM(10, CM_COUNT));
    B("cm_word");
    L("cm_try");
    PUSH(0x4FF0u);
    I(A_MOV_IMM(0, 0x324));
    I(A_LDR(0, 0, 0));
    I(A_CMP_IMM(0, 3));                         /* ADFS */
    BNE("cm_none");
    ROMADDR(5, CM_TABLE);
    I(A_MOV_IMM(6, 0));
    I(A_MOV_IMM(10, CM_FIRST_OS));
    L("cm_word");
    I(A_MOV_IMM(7, 0));
    L("cm_letter");
    I(A_LDRB_REG(0, 4, 7));
    I(A_LDRB_REG(1, 5, 7));
    I(A_CMP_IMM(0, '.'));
    BEQ("cm_found_dot");
    I(A_CMP_IMM(1, 0));
    BEQ("cm_word_end");
    I(A_ADD_IMM(7, 7, 1));
    I(A_ORR_IMM(0, 0, 0x20));
    I(A_ORR_IMM(1, 1, 0x20));
    I(A_CMP_R(0, 1));
    BEQ("cm_letter");
    L("cm_next_word");
    I(A_ADD_IMM(5, 5, 64));
    I(A_ADD_IMM(6, 6, 1));
    I(A_CMP_R(6, 10));
    BNE("cm_word");
    L("cm_none");
    I(A_MOV_IMM(0, 0));
    POP(0x4FF0u);
    RET();
    L("cm_word_end");
    I(A_CMP_IMM(0, 0x20));
    I(COND_HI(A_CMP_IMM(0, '"')));              /* *Load"name" */
    BLS("cm_found");
    I(A_CMP_IMM(6, cm_n_fx));                   /* "*FX15" and the like */
    I(COND_NE(A_CMP_IMM(6, cm_n_key)));
    I(COND_NE(A_CMP_IMM(6, cm_n_opt)));
    BNE("cm_next_word");
    I(A_SUB_IMM(0, 0, '0'));
    I(A_CMP_IMM(0, 10));
    BHS("cm_next_word");
    B("cm_found");
    L("cm_found_dot");
    I(A_CMP_IMM(6, CM_FIRST_OS));               /* "*E." is a file command */
    BLO("cm_found_short");
    I(A_CMP_IMM(7, 2));
    BLO("cm_next_word");
    L("cm_found_short");
    I(A_ADD_IMM(7, 7, 1));
    L("cm_found");
    I(A_ADD_REG(4, 4, 7));                      /* the arguments */
    /* For a filing system in a module?  r0 = 3 if there is no such command
     * while one is selected; another module may have it. */
    I(A_CMP_IMM(6, cm_n_opt));
    BEQ("cm_try_module");
    I(A_CMP_IMM(6, CM_FIRST_OS));
    BHS("cm_do");
    L("cm_try_module");
    I(A_MOV_REG(0, 5));
    I(A_MOV_REG(1, 4));
    CALL("kc_fs_command");
    I(A_CMP_IMM(0, 0));
    BEQ("cm_do");
    I(A_CMP_IMM(0, 2));
    I(COND_EQ(A_MOV_IMM(0, 3)));
    I(COND_LO(A_MOV_IMM(0, 1)));
    BLS("cm_module_done");
    CALL("md_raise");
    I(A_MOV_IMM(0, 1));
    L("cm_module_done");
    POP(0x8FF0u);
    L("cm_do");
    WORK(0, W_VARS);
    I(A_MOV_IMM(1, 0));
    for (uint32_t v = 0; v <= V_ENTRY; v += 4)
        I(A_STR(1, 0, v));
    I(A_STR(13, 0, V_SP));
    I(A_STR(5, 0, V_ENTRY));
    I(A_ADD_REG_LSL(15, 15, 6, 2));
    RET();                                      /* skipped by the pipeline */
#define X(id, name, args) B("cm_" #id);
    CM_LIST(X)
#undef X

    /* Leave from any depth: closes the command's files. */
    L("cm_exit");
    WORK(6, W_VARS);
    I(A_LDR(13, 6, V_SP));
    for (uint32_t v = V_HANDLE; v <= V_HANDLE2; v += 4) {
        I(A_LDR(1, 6, v));
        I(A_CMP_IMM(1, 0));
        I(A_MOV_IMM(0, 0));
        I(COND_NE(A_SWI(OS_Find | OS_X)));
    }
    I(A_MOV_IMM(0, 1));
    POP(0x4FF0u);
    RET();
    /* Leave with error r12 (E_*), or with the syntax of the command. */
    L("cm_fail");
    I(A_MOV_LSL(1, 12, 5));
    I(A_ADD_REG_LSL(1, 1, 12, 2));
    ROMADDR(0, OC_ERRORS);
    I(A_ADD_REG(1, 1, 0));
    I(A_LDR_POST(0, 1, 4));
    CALL("x_raise");
    B("cm_exit");
    L("cm_syntax");
    GETVAR(1, V_ENTRY);
    I(A_ADD_IMM(1, 1, 12));
    I(A_MOV_IMM(0, 0xDC));
    CALL("x_raise");
    B("cm_exit");

    /* ---- arguments ---- */

    /* Copies the next word at r4, without ", to r1, ended by 0.  Z set: there was none.
     * Uses r0, r2. */
    L("cm_arg");
    I(A_LDRB(0, 4, 0));
    I(A_CMP_IMM(0, ' '));
    I(COND_EQ(A_ADD_IMM(4, 4, 1)));
    BEQ("cm_arg");
    I(A_MOV_IMM(2, 0));
    L("cm_arg_char");
    I(A_LDRB(0, 4, 0));
    I(A_CMP_IMM(0, 0x20));
    BLS("cm_arg_end");
    I(A_ADD_IMM(4, 4, 1));
    I(A_CMP_IMM(0, '"'));
    BEQ("cm_arg_char");
    I(A_STRB_REG(0, 1, 2));
    I(A_ADD_IMM(2, 2, 1));
    I(A_CMP_IMM(2, CM_PATHMAX + 1));
    BNE("cm_arg_char");
    STOP(E_BADNAME);
    L("cm_arg_end");
    I(A_MOV_IMM(0, 0));
    I(A_STRB_REG(0, 1, 2));
    I(A_CMP_IMM(2, 0));
    RET();
    /* The same for the first word, to W_A; it has to be there. */
    L("cm_first");
    PUSH(0x4000u);
    WORK(1, W_A);
    CALL("cm_arg");
    BEQ("cm_syntax");
    POP(0x4000u);
    RET();
    /* There must be no more words.  Uses r0. */
    L("cm_last");
    I(A_LDRB(0, 4, 0));
    I(A_CMP_IMM(0, ' '));
    I(COND_EQ(A_ADD_IMM(4, 4, 1)));
    BEQ("cm_last");
    BHI("cm_syntax");
    RET();
    /* Hexadecimal number at r4 -> r0.  Z set: there is none.  Uses r1, r2. */
    L("cm_hex");
    I(A_LDRB(1, 4, 0));
    I(A_CMP_IMM(1, ' '));
    I(COND_NE(A_CMP_IMM(1, '&')));
    I(COND_EQ(A_ADD_IMM(4, 4, 1)));
    BEQ("cm_hex");
    I(A_MOV_IMM(0, 0));
    I(A_MOV_IMM(2, 0));
    L("cm_hex_digit");
    I(A_LDRB(1, 4, 0));
    I(A_CMP_IMM(1, 0x20));
    BLS("cm_hex_end");
    I(A_SUB_IMM(1, 1, '0'));
    I(A_CMP_IMM(1, 10));
    BLO("cm_hex_add");
    I(A_ADD_IMM(1, 1, '0'));
    I(A_ORR_IMM(1, 1, 0x20));
    I(A_SUB_IMM(1, 1, 'a'));
    I(A_CMP_IMM(1, 6));
    BHS("cm_syntax");
    I(A_ADD_IMM(1, 1, 10));
    L("cm_hex_add");
    I(A_ORR_REG_LSL(0, 1, 0, 4));
    I(A_ADD_IMM(4, 4, 1));
    I(A_ADD_IMM(2, 2, 1));
    I(A_CMP_IMM(2, 9));
    BNE("cm_hex_digit");
    B("cm_syntax");
    L("cm_hex_end");
    I(A_CMP_IMM(2, 0));
    RET();
    /* Options at r4, such as "~C R": changes V_OPTS from the default r0.
     * Letters that are not in r3 are errors.  Uses r0-r2, r5. */
    L("cm_options");
    PUSH(0x4000u);
    I(A_MOV_IMM(5, 0));                         /* 1 after a ~ */
    L("cm_option");
    I(A_LDRB_POST(1, 4, 1));
    I(A_CMP_IMM(1, 0));
    BEQ("cm_options_end");
    I(A_CMP_IMM(1, ' '));
    BEQ("cm_option");
    I(A_CMP_IMM(1, '~'));
    I(COND_EQ(A_MOV_IMM(5, 1)));
    BEQ("cm_option");
    I(A_ORR_IMM(1, 1, 0x20));
    I(A_SUB_IMM(1, 1, 'a'));
    I(A_CMP_IMM(1, 26));
    BHS("cm_syntax");
    I(A_MOV_IMM(2, 1));
    I(A_MOV_LSL_REG(2, 2, 1));
    I(A_TST_REG(3, 2));
    BEQ("cm_syntax");
    I(A_ORR_REG(0, 0, 2));
    I(A_CMP_IMM(5, 0));
    I(COND_NE(A_BIC_REG(0, 0, 2)));
    I(A_MOV_IMM(5, 0));
    B("cm_option");
    L("cm_options_end");
    SETVAR(0, V_OPTS, 1);
    POP(0x4000u);
    RET();

    /* ---- output ---- */

    /* r0 = text: prints it and spaces to make up r1 characters.  Uses r0-r3. */
    L("cm_pad");
    PUSH(0x4030u);
    I(A_MOV_REG(4, 0));
    I(A_MOV_REG(5, 1));
    L("cm_pad_char");
    I(A_LDRB_POST(0, 4, 1));
    I(A_CMP_IMM(0, 0x20));
    BLS("cm_pad_space");
    SWI_(OS_WriteC);
    I(A_SUB_IMM(5, 5, 1));
    B("cm_pad_char");
    L("cm_pad_space");
    I(A_CMP_IMM(5, 0));
    TO(0xDA000000u, "cm_pad_end");              /* BLE */
    CHAR(' ');
    I(A_SUB_IMM(5, 5, 1));
    B("cm_pad_space");
    L("cm_pad_end");
    POP(0x4030u);
    RET();
    /* r0 = number, printed as r1 hexadecimal digits.  Uses r0-r3. */
    L("cm_hexout");
    PUSH(0x4030u);
    I(A_MOV_REG(4, 0));
    I(A_MOV_LSL(5, 1, 2));
    L("cm_hexout_digit");
    I(A_SUBS_IMM(5, 5, 4));
    I(COND_MI(A_LDMIA(13, 0x8030u)));
    I(A_LSR_REG(0, 4, 5));
    I(A_AND_IMM(0, 0, 15));
    I(A_CMP_IMM(0, 10));
    I(COND_CS(A_ADD_IMM(0, 0, 7)));
    I(A_ADD_IMM(0, 0, '0'));
    SWI_(OS_WriteC);
    B("cm_hexout_digit");
    /* r0 = number, printed in decimal, at least r1 wide, filled with r2.
     * Uses r0-r3. */
    L("cm_decout");
    PUSH(0x41F0u);
    I(A_MOV_REG(6, 1));
    I(A_MOV_REG(7, 2));
    I(A_MOV_IMM(4, 0));                         /* digits on the stack */
    L("cm_dec_digit");
    I(A_MOV_IMM(1, 10));
    CALL("cm_div");
    PUSH(0x0002u);
    I(A_ADD_IMM(4, 4, 1));
    I(A_CMP_IMM(0, 0));
    BNE("cm_dec_digit");
    L("cm_dec_fill");
    I(A_CMP_R(4, 6));
    BHS("cm_dec_out");
    I(A_MOV_REG(0, 7));
    SWI_(OS_WriteC);
    I(A_SUB_IMM(6, 6, 1));
    B("cm_dec_fill");
    L("cm_dec_out");
    POP(0x0001u);
    I(A_ADD_IMM(0, 0, '0'));
    SWI_(OS_WriteC);
    I(A_SUBS_IMM(4, 4, 1));
    BNE("cm_dec_out");
    POP(0x41F0u);
    RET();
    /* r0 / r1 -> r0, remainder r1.  Uses r2, r3, r12. */
    L("cm_div");
    I(A_MOV_REG(12, 1));
    I(A_MOV_IMM(1, 0));
    I(A_MOV_IMM(2, 32));
    L("cm_div_bit");
    I(A_LSR_IMM(3, 0, 31));
    I(A_ORR_REG_LSL(1, 3, 1, 1));
    I(A_MOV_LSL(0, 0, 1));
    I(A_CMP_R(1, 12));
    I(COND_CS(A_SUB_REG(1, 1, 12)));
    I(COND_CS(A_ORR_IMM(0, 0, 1)));
    I(A_SUBS_IMM(2, 2, 1));
    BNE("cm_div_bit");
    RET();

    /* r9 = catalogue entry: prints its name, filled up to r1. */
    L("cm_name");
    I(A_ADD_IMM(0, 9, N_NAME));
    B("cm_pad");
    /* Prints its attributes, such as "DL/" or "WR/r", filled up to r1. */
    L("cm_attr");
    PUSH(0x4070u);
    I(A_MOV_REG(6, 1));
    I(A_LDR(4, 9, N_ATTR));
    I(A_LDR(5, 9, N_TYPE));
    static const struct { uint8_t ch, bit; } at[] = {
        { 'L', 8 }, { 'W', 2 }, { 'R', 1 }, { '/', 0 }, { 'w', 0x20 }, { 'r', 0x10 } };
    I(A_CMP_IMM(5, 2));
    I(COND_EQ(A_BIC_IMM(4, 4, 3)));
    I(COND_EQ(A_SUB_IMM(6, 6, 1)));
    I(COND_EQ(A_SWI(OS_X | (OS_WriteI + 'D'))));
    for (unsigned i = 0; i < 6; i++) {
        if (at[i].bit) {
            I(A_TST_IMM(4, at[i].bit));
            I(COND_NE(A_SUB_IMM(6, 6, 1)));
            I(COND_NE(A_SWI(OS_X | (OS_WriteI + at[i].ch))));
        } else {
            I(A_SUB_IMM(6, 6, 1));
            CHAR(at[i].ch);
        }
    }
    L("cm_attr_fill");
    I(A_CMP_IMM(6, 0));
    TO(0xDA000000u, "cm_attr_end");
    CHAR(' ');
    I(A_SUB_IMM(6, 6, 1));
    B("cm_attr_fill");
    L("cm_attr_end");
    POP(0x4070u);
    RET();

    /* Prints entry r9 in full.  r8 = 0 for *Ex, 1 for *FileInfo. */
    L("cm_details");
    PUSH(0x40F0u);
    I(A_MOV_IMM(1, 12));
    CALL("cm_name");
    I(A_MOV_IMM(1, 8));
    CALL("cm_attr");
    I(A_LDR(4, 9, N_LOAD));
    I(A_LSR_IMM(0, 4, 20));
    I(A_ADD_IMM(0, 0, 1));
    I(A_CMP_IMM(0, 0x1000));                    /* with a type and a date? */
    BEQ("cm_typed");
    I(A_MOV_REG(0, 4));
    I(A_MOV_IMM(1, 8));
    CALL("cm_hexout");
    CHAR(' ');
    I(A_LDR(0, 9, N_EXEC));
    I(A_MOV_IMM(1, 8));
    CALL("cm_hexout");
    PRINT("            ");
    B("cm_size");
    L("cm_typed");
    I(A_MOV_LSL(4, 4, 12));
    I(A_LSR_IMM(4, 4, 20));                     /* r4 = type */
    ROMADDR(5, CM_TYPES);
    L("cm_type_next");
    I(A_LDR_POST(0, 5, 4));
    I(A_CMP_IMM(0, 0));
    BEQ("cm_type_hex");
    I(A_CMP_R(0, 4));
    I(COND_NE(A_ADD_IMM(5, 5, 8)));
    BNE("cm_type_next");
    I(A_MOV_IMM(6, 8));                         /* names of 7 have no 0 */
    L("cm_type_char");
    I(A_LDRB_POST(0, 5, 1));
    I(A_CMP_IMM(0, 0));
    I(COND_EQ(A_MOV_IMM(0, ' ')));
    I(COND_EQ(A_SUB_IMM(5, 5, 1)));
    SWI_(OS_WriteC);
    I(A_SUBS_IMM(6, 6, 1));
    BNE("cm_type_char");
    B("cm_type_end");
    L("cm_type_hex");
    CHAR('&');
    I(A_MOV_REG(0, 4));
    I(A_MOV_IMM(1, 3));
    CALL("cm_hexout");
    PRINT("    ");
    L("cm_type_end");
    CHAR(' ');
    CALL("cm_date");
    L("cm_size");
    CHAR(' ');
    I(A_LDR(0, 9, N_LEN));
    I(A_CMP_IMM(8, 0));
    BEQ("cm_size_short");
    I(A_MOV_IMM(1, 8));
    CALL("cm_hexout");
    B("cm_size_bytes");
    L("cm_size_short");
    I(A_MOV_IMM(1, 6));
    I(A_MOV_IMM(2, ' '));
    I(A_CMP_IMM(0, 0x1000));
    BLO("cm_size_small");
    I(A_ADD_IMM(0, 0, 0x300));                  /* round up */
    I(A_ADD_IMM(0, 0, 0xFF));
    I(A_LSR_IMM(0, 0, 10));
    CALL("cm_decout");
    PRINT(" K");
    B("cm_details_end");
    L("cm_size_small");
    CALL("cm_decout");
    L("cm_size_bytes");
    PRINT(" bytes");
    L("cm_details_end");
    SWI_(OS_NewLine);
    POP(0x40F0u);
    RET();

    /* Prints the time stamp of entry r9: centiseconds since 1900 in 5 bytes.
     * With r8 not 0 the centiseconds are printed too. */
    L("cm_date");
    PUSH(0x4CF0u);
    CALL("cm_split");
    /* r6 -> hours, minutes, seconds, hundredths on the stack */
    static const uint8_t unit[] = { 100, 60, 60 };
    I(A_MOV_REG(0, 6));
    for (unsigned i = 0; i < 3; i++) {
        I(A_MOV_IMM(1, unit[i]));
        CALL("cm_div");
        PUSH(0x0002u);
    }
    for (unsigned i = 0; i < 4; i++) {
        if (i) POP(0x0001u);
        if (i == 3) {
            I(A_CMP_IMM(8, 0));
            BEQ("cm_date_day");
        }
        if (i) {
            PUSH(0x0001u);
            CHAR(i == 3 ? '.' : ':');
            POP(0x0001u);
        }
        I(A_MOV_IMM(1, 2));
        I(A_MOV_IMM(2, '0'));
        CALL("cm_decout");
    }
    L("cm_date_day");
    CHAR(' ');
    CALL("cm_ymd");
    I(A_ADD_IMM(0, 7, 1));
    I(A_MOV_IMM(1, 2));
    I(A_MOV_IMM(2, '0'));
    CALL("cm_decout");
    CHAR('-');
    for (uint32_t i = 1; i < 4; i++) {
        I(A_LDRB(0, 6, i));
        SWI_(OS_WriteC);
    }
    CHAR('-');
    I(A_MOV_REG(0, 4));
    I(A_MOV_IMM(1, 4));
    CALL("cm_decout");
    POP(0x4CF0u);
    RET();

    /* Time stamp at r9 -> r7 = days since 1900, r6 = centiseconds since
     * midnight.  Uses r0, r4, r5, r10, r11. */
    L("cm_split");
    I(A_LDRB(4, 9, N_LOAD));
    I(A_LDR(5, 9, N_EXEC));
    I(A_MOV_IMM(6, 0));                         /* remainder: time of day */
    I(A_MOV_IMM(7, 0));                         /* quotient: days */
    I(A_MOV_IMM(10, 0x830000));
    I(A_ADD_IMM(10, 10, 0xD600));               /* 8640000 */
    I(A_MOV_IMM(11, 40));
    L("cm_date_bit");
    I(A_LSR_IMM(0, 4, 7));
    I(A_AND_IMM(0, 0, 1));
    I(A_ORR_REG_LSL(6, 0, 6, 1));
    I(A_LSR_IMM(0, 5, 31));
    I(A_ORR_REG_LSL(4, 0, 4, 1));
    I(A_MOV_LSL(5, 5, 1));
    I(A_MOV_LSL(7, 7, 1));
    I(A_CMP_R(6, 10));
    I(COND_CS(A_SUB_REG(6, 6, 10)));
    I(COND_CS(A_ORR_IMM(7, 7, 1)));
    I(A_SUBS_IMM(11, 11, 1));
    BNE("cm_date_bit");
    RET();
    /* r7 = days since 1900 -> r4 = year, r3 = month - 1, r7 = day - 1 and
     * r6 -> entry of the month at CM_MONTHS.  Uses r0, r5. */
    L("cm_ymd");
    I(A_MOV_IMM(4, 0x760));
    I(A_ADD_IMM(4, 4, 12));                     /* year: 1900 */
    L("cm_date_year");                          /* 1900 had no 29 February */
    I(A_MOV_IMM(5, 28));
    I(A_TST_IMM(4, 3));
    I(COND_EQ(A_MOV_IMM(5, 29)));
    I(A_MOV_IMM(0, 0x760));
    I(A_ADD_IMM(0, 0, 12));
    I(A_CMP_R(4, 0));
    I(COND_EQ(A_MOV_IMM(5, 28)));
    I(A_ADD_IMM(0, 5, 0x150));
    I(A_ADD_IMM(0, 0, 1));                      /* days in the year */
    I(A_CMP_R(7, 0));
    I(COND_CS(A_SUB_REG(7, 7, 0)));
    I(COND_CS(A_ADD_IMM(4, 4, 1)));
    BHS("cm_date_year");
    ROMADDR(6, CM_MONTHS);
    I(A_MOV_IMM(3, 0));
    L("cm_date_month");
    I(A_LDRB(0, 6, 0));
    I(A_CMP_IMM(3, 1));
    I(COND_EQ(A_MOV_REG(0, 5)));                /* February */
    I(A_CMP_R(7, 0));
    I(COND_LO(A_MOV_REG(15, 14)));
    I(A_SUB_REG(7, 7, 0));
    I(A_ADD_IMM(6, 6, 4));
    I(A_ADD_IMM(3, 3, 1));
    B("cm_date_month");

    /* ---- directories ---- */

    /* r5 = sector of a directory: prints "ADFS::disc.$.path", or RAM. */
    L("cm_dirpath");
    PUSH(0x4FF0u);
    I(A_LSR_IMM(0, 5, 29));
    I(A_CMP_IMM(0, 7));
    BEQ("cm_dirpath_ram");
    I(A_CMP_IMM(0, 6));                         /* that of FileCore_Create */
    I(COND_EQ(A_MOV_IMM(0, OC_CREATED)));
    I(COND_EQ(A_ADD_IMM(0, 0, OC_CREATED_NAME)));
    I(COND_EQ(A_SWI(0x20002)));
    BEQ("cm_dirpath_disc");
    PRINT("ADFS::");
    B("cm_dirpath_disc");
    L("cm_dirpath_ram");
    PRINT("RAM::");
    L("cm_dirpath_disc");
    PUSH(0x0020u);
    CALL("cm_discname");
    POP(0x0020u);
    CALL("cm_dirwalk");
    PRINT(".$");
    I(A_MOV_REG(0, 10));
    SWI_(OS_Write0);
    POP(0x4FF0u);
    RET();
    /* r10 -> the path of directory r5 after the $, in W_B.  Uses r0-r11. */
    L("cm_dirwalk");
    PUSH(0x4000u);
    WORK(10, W_B);                              /* the path grows down to r10 */
    I(A_ADD_IMM(10, 10, 0xFF));
    I(A_MOV_IMM(0, 0));
    I(A_STRB(0, 10, 0));
    I(A_MOV_IMM(11, 20));                       /* a broken disc may loop */
    L("cm_dirpath_up");
    I(A_BIC_IMM(0, 5, 0xE0000000u));            /* 0 or 2 on any drive */
    I(A_BIC_IMM(0, 0, 2));
    I(A_CMP_IMM(0, 0));
    I(COND_NE(A_CMP_IMM(11, 0)));
    BEQ("cm_dirpath_root");
    I(A_SUB_IMM(11, 11, 1));
    I(A_MOV_REG(9, 5));
    CALL("cm_readdir");
    CALL("cm_parent");
    PUSH(0x0020u);
    CALL("cm_readdir");
    POP(0x0020u);
    I(A_ADD_IMM(8, 7, 5));
    I(A_MOV_REG(0, 9));
    CALL("x_address");
    I(A_MOV_REG(9, 0));
    DINFO(6, DI_LIMIT);
    L("cm_dirpath_entry");
    I(A_LDRB(1, 8, 22));
    I(A_LDRB(0, 8, 23));
    I(A_ORR_REG_LSL(1, 1, 0, 8));
    I(A_LDRB(0, 8, 24));
    I(A_ORR_REG_LSL(1, 1, 0, 16));
    I(A_CMP_R(1, 9));
    BEQ("cm_dirpath_name");
    I(A_ADD_IMM(8, 8, 26));
    I(A_SUBS_IMM(6, 6, 1));
    BNE("cm_dirpath_entry");
    B("cm_dirpath_up");
    L("cm_dirpath_name");
    I(A_MOV_IMM(6, 0));                         /* anything can be past the end */
    L("cm_dirpath_length");
    I(A_LDRB_REG(0, 8, 6));
    I(A_AND_IMM(0, 0, 0x7F));
    I(A_CMP_IMM(0, 0x20));
    BLS("cm_dirpath_back");
    I(A_ADD_IMM(6, 6, 1));
    I(A_CMP_IMM(6, 10));
    BNE("cm_dirpath_length");
    L("cm_dirpath_back");
    I(A_SUBS_IMM(6, 6, 1));
    BLO("cm_dirpath_dot");
    I(A_LDRB_REG(0, 8, 6));
    I(A_AND_IMM(0, 0, 0x7F));
    I(A_SUB_IMM(10, 10, 1));
    I(A_STRB(0, 10, 0));
    B("cm_dirpath_back");
    L("cm_dirpath_dot");
    I(A_SUB_IMM(10, 10, 1));
    I(A_MOV_IMM(0, '.'));
    I(A_STRB(0, 10, 0));
    B("cm_dirpath_up");
    L("cm_dirpath_root");
    POP(0x8000u);
    /* r5 = sector of the parent of the directory at OC_DIR */
    L("cm_parent");
    DINFO(5, DI_PARENT);
    RET();
    /* Directory at sector r5 -> r7 = OC_DIR.  Uses r0-r4, r6, r8. */
    L("cm_readdir");
    PUSH(0x4E00u);
    CALL("x_read_dir");
    I(A_CMP_IMM(0, 0));
    STOP_IF(IF_EQ, E_DISC);
    I(A_MOV_IMM(7, OC_DIR));
    POP(0x4E00u);
    RET();
    /* Prints the name of the disc that sector r5 is on, or writes it to
     * OW_DISC. */
    L("cm_discname");
    PUSH(0x4000u);
    CALL("cm_disctext");
    OW(0, OW_DISC);
    SWI_(OS_Write0);
    POP(0x8000u);
    L("cm_disctext");
    PUSH(0x4000u);
    OW(1, OW_DISC);
    CALL("x_disc_name");
    I(A_CMP_IMM(0, 0));
    STOP_IF(IF_EQ, E_DISC);
    POP(0x8000u);
    /* Free space map of the disc that sector r5 is on -> 0x3D00 and 0x3E00. */
    L("cm_readmap");
    PUSH(0x4000u);
    CALL("x_disc_map");
    I(A_CMP_IMM(0, 0));
    STOP_IF(IF_EQ, E_DISC);
    POP(0x8000u);
    /* The argument at r4, a drive or the name of a disc, or that of the current
     * directory -> r5 = its sector 0 and the map as above.  Nothing may follow. */
    L("cm_on_drive");
    PUSH(0x4000u);
    WORK(1, W_A);
    CALL("cm_arg");
    CALL("cm_last");
    WORK(1, W_A);
    CALL("x_drive");
    I(A_MOV_REG(5, 0));
    I(A_CMP_IMM(5, 1));
    BEQ("cm_no_disc");
    CALL("cm_readmap");
    POP(0x8000u);

    /* Fills W_LIST with the objects that match W_A, whose last part may have
     * wildcards; W_DIR = what comes before their names.  r11 = how many, not
     * 0.  Uses r0-r8, r10 and W_B. */
    L("cm_match");
    PUSH(0x4010u);
    WORK(5, W_A);
    WORK(6, W_DIR);
    I(A_MOV_REG(7, 5));                         /* last part */
    I(A_MOV_REG(1, 5));
    L("cm_match_scan");
    I(A_LDRB_POST(0, 1, 1));
    I(A_CMP_IMM(0, '.'));
    I(COND_NE(A_CMP_IMM(0, ':')));
    I(COND_EQ(A_MOV_REG(7, 1)));
    I(A_CMP_IMM(0, 0));
    BNE("cm_match_scan");
    WORK(1, W_B);
    I(A_MOV_REG(2, 5));
    L("cm_match_dir");
    I(A_CMP_R(2, 7));
    I(COND_NE(A_LDRB_POST(0, 2, 1)));
    I(COND_NE(A_STRB_POST(0, 6, 1)));
    I(COND_NE(A_STRB_POST(0, 1, 1)));
    BNE("cm_match_dir");
    I(A_MOV_IMM(0, 0));
    I(A_STRB(0, 6, 0));
    I(A_STRB(0, 1, 0));
    I(A_CMP_R(7, 5));
    BEQ("cm_match_name");
    I(A_SUB_IMM(1, 1, 1));
    I(A_LDRB(2, 1, 0));
    I(A_CMP_IMM(2, '.'));
    I(COND_EQ(A_STRB(0, 1, 0)));                /* W_B = the directory */
    L("cm_match_name");
    WORK(10, W_LIST);
    I(A_MOV_IMM(11, 0));
    I(A_LDRB(0, 7, 0));
    I(A_CMP_IMM(0, '$'));
    I(COND_NE(A_CMP_IMM(0, '@')));
    I(COND_NE(A_CMP_IMM(0, '^')));
    I(COND_NE(A_CMP_IMM(0, '%')));
    BNE("cm_match_enum");
    I(A_MOV_IMM(0, 5));                         /* a directory by its sign */
    I(A_MOV_REG(1, 5));
    TRY(OS_File);
    I(A_CMP_IMM(0, 0));
    STOP_IF(IF_EQ, E_NOTFOUND);
    I(A_STR(2, 10, N_LOAD));
    I(A_STR(3, 10, N_EXEC));
    I(A_STR(4, 10, N_LEN));
    I(A_STR(5, 10, N_ATTR));
    I(A_STR(0, 10, N_TYPE));
    I(A_LDRB(0, 7, 0));
    I(A_STR(0, 10, N_NAME));
    I(A_MOV_IMM(11, 1));
    B("cm_match_end");
    L("cm_match_enum");
    I(A_MOV_IMM(4, 0));
    L("cm_match_next");
    I(A_MOV_IMM(0, 10));
    WORK(1, W_B);
    I(A_MOV_REG(2, 10));
    I(A_MOV_IMM(3, 1));
    I(A_MOV_IMM(5, 32));
    I(A_MOV_REG(6, 7));
    TRY(OS_GBPB);
    I(A_ADD_REG(11, 11, 3));
    I(A_ADD_REG_LSL(10, 10, 3, 5));
    I(A_CMN_IMM(4, 1));
    I(COND_NE(A_CMP_IMM(11, 77)));
    BNE("cm_match_next");
    I(A_CMP_IMM(11, 0));
    STOP_IF(IF_EQ, E_NOTFOUND);
    L("cm_match_end");
    POP(0x4010u);
    RET();
    /* W_A = path of list entry r9.  Uses r0-r2. */
    L("cm_path");
    PUSH(0x4000u);
    WORK(1, W_DIR);
    WORK(2, W_A);
    CALL("cm_join");
    POP(0x4000u);
    WORK(1, W_A);
    L("cm_fits");                               /* path from r1 to r2 */
    I(A_SUB_REG(1, 2, 1));
    I(A_CMP_IMM(1, CM_PATHMAX + 1));
    I(COND_LO(A_MOV_REG(15, 14)));
    I(COND_EQ(A_MOV_REG(15, 14)));
    STOP(E_BADNAME);                            /* too long: do not cut it */
    L("cm_join");                               /* r2 = r1, then the name */
    I(A_LDRB_POST(0, 1, 1));
    I(A_CMP_IMM(0, 0));
    I(COND_NE(A_STRB_POST(0, 2, 1)));
    BNE("cm_join");
    I(A_ADD_IMM(1, 9, N_NAME));
    L("cm_join_name");
    I(A_LDRB_POST(0, 1, 1));
    I(A_STRB_POST(0, 2, 1));
    I(A_CMP_IMM(0, 0));
    BNE("cm_join_name");
    RET();

    /* The word at r4, a directory, or the current one -> W_A.  Fails if it
     * is not a directory.  r5 = its sector. */
    L("cm_directory");
    PUSH(0x4000u);
    WORK(1, W_A);
    CALL("cm_arg");
    I(A_MOV_IMM(0, '@'));
    I(COND_EQ(A_STR(0, 1, 0)));
    CALL("cm_last");
    CALL("cm_sector");
    POP(0x4000u);
    RET();
    /* W_A = directory -> r5 = sector */
    L("cm_sector");
    PUSH(0x4F00u);
    I(A_MOV_IMM(0, 5));
    WORK(1, W_A);
    TRY(OS_File);
    I(A_CMP_IMM(0, 0));
    STOP_IF(IF_EQ, E_NOTFOUND);
    I(A_CMP_IMM(0, 2));
    STOP_IF(IF_NE, E_NOTDIR);
    WORK(1, W_A);
    CALL("oc_resolve");                         /* the SWI does not tell */
    POP(0x4F00u);
    RET();

    /* ---- *Cat, *Ex, *Info, *FileInfo ---- */
    static const char *const which[] = { "cm_cat", "cm_ex" };
    for (unsigned ex = 0; ex < 2; ex++) {
        L(which[ex]);
        I(A_MOV_IMM(8, ex));
        if (!ex) B("cm_cat_go");
    }
    L("cm_cat_go");
    PUSH(0x0100u);
    CALL("cm_directory");
    I(A_CMP_IMM(5, 0));
    I(COND_EQ(A_MOV_IMM(5, 2)));
    CALL("cm_readmap");                         /* before anything is printed */
    PRINT("Dir. ");
    CALL("cm_dirpath");
    PRINT("  Option ");
    I(A_MOV_IMM(4, 0x3E00));
    I(A_LDRB(0, 4, 0xFD));                      /* start-up option */
    I(A_AND_IMM(4, 0, 3));
    I(A_MOV_REG(0, 4));
    I(A_MOV_IMM(1, 2));
    CALL("cm_hexout");
    static const char *const opt[] = { "cm_opt0", "cm_opt1", "cm_opt2", "cm_opt3" };
    for (unsigned i = 0; i < 4; i++) {
        I(A_CMP_IMM(4, i));
        BNE(opt[i]);
        if (i == 0) PRINT(" (Off)");
        if (i == 1) PRINT(" (Load)");
        if (i == 2) PRINT(" (Run)");
        if (i == 3) PRINT(" (Exec)");
        L(opt[i]);
    }
    static const char *const unset[] = { "cm_cat_csd", "cm_cat_lib", "cm_cat_urd" };
    for (unsigned i = 0; i < 3; i++) {
        SWI_(OS_NewLine);
        if (i == 0) PRINT("CSD  ");
        if (i == 1) PRINT("Lib. ");
        if (i == 2) PRINT("URD  ");
        I(A_MOV_IMM(0, i));
        CALL("kc_shown");
        I(A_CMP_IMM(0, 0));
        I(COND_NE(A_MOV_REG(5, 0)));
        BEQ(unset[i]);
        CALL("cm_dirpath");
        L(unset[i]);
    }
    SWI_(OS_NewLine);
    POP(0x0100u);
    I(A_MOV_IMM(4, 0));
    I(A_MOV_IMM(7, 4));                         /* columns left */
    WORK(9, W_BUF);
    L("cm_cat_next");
    I(A_MOV_IMM(0, 10));
    WORK(1, W_A);
    I(A_MOV_REG(2, 9));
    I(A_MOV_IMM(3, 1));
    I(A_MOV_IMM(5, 32));
    I(A_MOV_IMM(6, 0));
    TRY(OS_GBPB);
    I(A_CMP_IMM(3, 0));
    BEQ("cm_cat_end");
    I(A_CMP_IMM(8, 0));
    BEQ("cm_cat_short");
    I(A_MOV_IMM(8, 0));
    CALL("cm_details");
    I(A_MOV_IMM(8, 1));
    B("cm_cat_more");
    L("cm_cat_short");
    I(A_MOV_IMM(1, 11));
    CALL("cm_name");
    I(A_SUBS_IMM(7, 7, 1));
    I(A_MOV_IMM(1, 9));
    I(COND_EQ(A_MOV_IMM(1, 0)));                /* last column: no spaces */
    CALL("cm_attr");
    I(A_CMP_IMM(7, 0));
    I(COND_EQ(A_SWI(OS_NewLine | OS_X)));
    I(COND_EQ(A_MOV_IMM(7, 4)));
    L("cm_cat_more");
    I(A_CMN_IMM(4, 1));
    BNE("cm_cat_next");
    L("cm_cat_end");
    I(A_CMP_IMM(7, 4));
    I(COND_NE(A_SWI(OS_NewLine | OS_X)));
    B("cm_exit");

    L("cm_info");
    I(A_MOV_IMM(8, 0));
    B("cm_info_go");
    L("cm_fileinfo");
    I(A_MOV_IMM(8, 1));
    L("cm_info_go");
    PUSH(0x0100u);
    CALL("cm_first");
    CALL("cm_last");
    POP(0x0100u);
    L("cm_info_path");
    PUSH(0x0100u);
    CALL("cm_match");
    POP(0x0100u);
    WORK(9, W_LIST);
    L("cm_info_next");
    CALL("cm_details");
    I(A_ADD_IMM(9, 9, 32));
    I(A_SUBS_IMM(11, 11, 1));
    BNE("cm_info_next");
    B("cm_exit");

    /* ---- *Dir, *Lib, *Up, *CDir ---- */
    L("cm_dir");
    I(A_MOV_IMM(6, 0));
    B("cm_dir_set");
    L("cm_lib");
    I(A_MOV_IMM(6, 1));
    L("cm_dir_set");
    PUSH(0x0040u);
    WORK(1, W_A);
    CALL("cm_arg");
    I(A_MOV_IMM(0, '$'));
    I(COND_EQ(A_STR(0, 1, 0)));
    CALL("cm_last");
    CALL("cm_sector");
    POP(0x0040u);
    I(A_MOV_REG(0, 5));
    I(A_MOV_REG(1, 6));
    CALL("kc_set_dir");
    B("cm_exit");
    L("cm_up");
    CALL("cm_hex");
    I(A_MOV_REG(7, 0));
    I(COND_EQ(A_MOV_IMM(7, 1)));
    CALL("cm_last");
    I(A_MOV_IMM(0, 0x1F00));
    I(A_LDR(0, 0, 0x90));
    I(A_MOV_IMM(1, 0));
    CALL("kc_set_dir");                         /* for *Back */
    L("cm_up_next");
    I(A_CMP_IMM(7, 0));
    BEQ("cm_exit");
    WORK(1, W_A);
    I(A_MOV_IMM(0, '^'));
    I(A_STR(0, 1, 0));
    CALL("cm_sector");
    I(A_MOV_IMM(6, 0x1F00));
    I(A_STR(5, 6, 0x90));
    I(A_SUB_IMM(7, 7, 1));
    I(A_BIC_IMM(0, 5, 0xE0000000u));
    I(A_CMP_IMM(0, 2));                         /* no further than $ */
    BNE("cm_up_next");
    B("cm_exit");
    L("cm_cdir");
    CALL("cm_first");
    CALL("cm_last");
    I(A_MOV_IMM(0, 8));
    WORK(1, W_A);
    I(A_MOV_IMM(4, 0));
    TRY(OS_File);
    B("cm_exit");

    /* ---- *Access, *Stamp, *SetType: change every match ---- */
    L("cm_access");
    CALL("cm_first");
    I(A_MOV_IMM(6, 0));                         /* attributes */
    I(A_MOV_IMM(7, 0));                         /* shift: public ones */
    L("cm_access_letter");
    I(A_LDRB_POST(0, 4, 1));
    I(A_CMP_IMM(0, 0));
    BEQ("cm_access_do");
    I(A_CMP_IMM(0, ' '));
    BEQ("cm_access_letter");
    I(A_CMP_IMM(0, '/'));
    I(COND_EQ(A_MOV_IMM(7, 4)));
    BEQ("cm_access_letter");
    I(A_ORR_IMM(0, 0, 0x20));
    I(A_MOV_IMM(1, 0));
    I(A_CMP_IMM(0, 'r'));
    I(COND_EQ(A_MOV_IMM(1, 1)));
    I(A_CMP_IMM(0, 'w'));
    I(COND_EQ(A_MOV_IMM(1, 2)));
    I(A_MOV_LSL_REG(1, 1, 7));
    I(A_CMP_IMM(0, 'l'));
    I(COND_EQ(A_MOV_IMM(1, 8)));
    I(A_CMP_IMM(1, 0));
    BEQ("cm_syntax");
    I(A_ORR_REG(6, 6, 1));
    B("cm_access_letter");
    L("cm_access_do");
    PUSH(0x0040u);
    CALL("cm_match");
    POP(0x0040u);
    WORK(9, W_LIST);
    L("cm_access_next");
    CALL("cm_path");
    WORK(1, W_A);
    I(A_MOV_REG(5, 6));
    I(A_LDR(0, 9, N_TYPE));
    I(A_CMP_IMM(0, 2));
    I(COND_EQ(A_AND_IMM(5, 5, 8)));             /* directories: only L */
    I(A_MOV_IMM(0, 4));
    TRY(OS_File);
    I(A_ADD_IMM(9, 9, 32));
    I(A_SUBS_IMM(11, 11, 1));
    BNE("cm_access_next");
    B("cm_exit");

    L("cm_stamp");
    CALL("cm_first");
    CALL("cm_last");
    CALL("cm_match");
    WORK(9, W_LIST);
    L("cm_stamp_next");
    CALL("cm_path");
    WORK(1, W_A);
    I(A_MOV_IMM(0, 9));
    TRY(OS_File);
    I(A_ADD_IMM(9, 9, 32));
    I(A_SUBS_IMM(11, 11, 1));
    BNE("cm_stamp_next");
    B("cm_exit");

    L("cm_settype");
    CALL("cm_first");
    WORK(1, W_DST);
    CALL("cm_arg");
    BEQ("cm_syntax");
    CALL("cm_last");
    ROMADDR(5, CM_TYPES);                       /* a name? */
    L("cm_settype_next");
    I(A_LDR_POST(6, 5, 4));
    I(A_CMP_IMM(6, 0));
    BEQ("cm_settype_hex");
    I(A_MOV_IMM(3, 0));
    WORK(1, W_DST);
    L("cm_settype_char");
    I(A_LDRB_REG(0, 5, 3));
    I(A_CMP_IMM(3, 7));                         /* names are cut to 7 */
    BEQ("cm_settype_do");
    I(A_LDRB_REG(2, 1, 3));
    I(A_ADD_IMM(3, 3, 1));
    I(A_ORR_IMM(0, 0, 0x20));
    I(A_ORR_IMM(2, 2, 0x20));
    I(A_CMP_R(0, 2));
    I(COND_NE(A_ADD_IMM(5, 5, 8)));
    BNE("cm_settype_next");
    I(A_CMP_IMM(0, 0x20));
    BNE("cm_settype_char");
    B("cm_settype_do");
    L("cm_settype_hex");
    WORK(4, W_DST);
    CALL("cm_hex");
    I(A_MOV_REG(6, 0));
    I(A_CMP_IMM(6, 0x1000));
    BHS("cm_syntax");
    L("cm_settype_do");
    PUSH(0x0040u);
    CALL("cm_match");
    POP(0x0040u);
    WORK(9, W_LIST);
    L("cm_settype_file");
    CALL("cm_path");
    I(A_LDR(1, 9, N_LOAD));
    I(A_LDR(3, 9, N_EXEC));
    I(A_LSR_IMM(0, 1, 20));
    I(A_ADD_IMM(0, 0, 1));
    I(A_CMP_IMM(0, 0x1000));
    I(A_MOV_REG(2, 6));
    BEQ("cm_settype_date");
    CALL("oc_stamp");                           /* it had no date */
    B("cm_settype_write");
    L("cm_settype_date");
    I(A_AND_IMM(1, 1, 0xFF));
    I(A_ORR_REG_LSL(2, 1, 6, 8));
    I(A_ORR_IMM(2, 2, 0xFF000000u));
    I(A_ORR_IMM(2, 2, 0x00F00000u));
    L("cm_settype_write");
    I(A_LDR(5, 9, N_ATTR));
    I(A_MOV_IMM(0, 1));
    WORK(1, W_A);
    TRY(OS_File);
    I(A_ADD_IMM(9, 9, 32));
    I(A_SUBS_IMM(11, 11, 1));
    BNE("cm_settype_file");
    B("cm_exit");

    /* ---- *Save, *Load, *Create ---- */
    L("cm_save");
    CALL("cm_first");
    CALL("cm_hexword");
    BEQ("cm_syntax");
    I(A_MOV_REG(6, 0));                         /* start */
    L("cm_save_space");
    I(A_LDRB(0, 4, 0));
    I(A_CMP_IMM(0, ' '));
    I(COND_EQ(A_ADD_IMM(4, 4, 1)));
    BEQ("cm_save_space");
    I(A_MOV_IMM(7, 0));
    I(A_CMP_IMM(0, '+'));
    I(COND_EQ(A_ADD_IMM(4, 4, 1)));
    I(COND_EQ(A_MOV_REG(7, 6)));
    CALL("cm_hexword");
    BEQ("cm_syntax");
    I(A_ADD_REG(7, 7, 0));                      /* end */
    I(A_CMP_R(7, 6));
    BLO("cm_syntax");
    CALL("cm_hexword");
    I(COND_EQ(A_MOV_REG(0, 6)));
    I(A_MOV_REG(8, 0));                         /* execution address */
    CALL("cm_hexword");
    I(COND_EQ(A_MOV_REG(0, 6)));
    I(A_MOV_REG(2, 0));                         /* load address */
    CALL("cm_last");
    I(A_MOV_REG(3, 8));
    I(A_MOV_REG(4, 6));
    I(A_MOV_REG(5, 7));
    I(A_MOV_IMM(0, 0));
    WORK(1, W_A);
    TRY(OS_File);
    B("cm_describe");
    L("cm_load");
    CALL("cm_first");
    CALL("cm_hexword");
    I(A_MOV_REG(6, 0));
    I(A_MOV_IMM(7, 0));
    I(COND_EQ(A_MOV_IMM(7, 1)));                /* its own address */
    CALL("cm_last");
    I(A_MOV_IMM(0, 5));
    WORK(1, W_A);
    TRY(OS_File);
    I(A_CMP_IMM(0, 0));
    STOP_IF(IF_EQ, E_NOTFOUND);
    I(A_CMP_IMM(7, 0));
    I(COND_NE(A_MOV_REG(6, 2)));
    MEMORY_LIMIT(3);                         /* it must fit in memory */
    I(A_CMP_IMM(6, RMA_BASE));                  /* also in the module area or */
    I(COND_CS(A_MOV_IMM(3, 0x2000000)));        /* on the screen */
    I(A_CMP_IMM(6, APP_BASE));
    STOP_IF(IF_LO, E_NOADDR);
    I(A_CMP_R(6, 3));
    STOP_IF(IF_HI, E_NOADDR);
    I(A_SUB_REG(3, 3, 6));
    I(A_CMP_R(4, 3));
    STOP_IF(IF_HI, E_NOADDR);
    I(A_MOV_IMM(0, 0xFF));
    WORK(1, W_A);
    I(A_MOV_REG(2, 6));
    I(A_MOV_IMM(3, 0));
    TRY(OS_File);
    L("cm_describe");                           /* after *Opt 1,1: its *Info */
    OW(0, OW_OPT1);
    I(A_LDR(0, 0, 0));
    I(A_CMP_IMM(0, 0));
    BEQ("cm_exit");
    I(A_MOV_IMM(8, 0));
    B("cm_info_path");
    L("cm_create");
    CALL("cm_first");
    CALL("cm_hexword");
    I(A_MOV_REG(5, 0));
    CALL("cm_last");
    I(A_MOV_IMM(0, 11));
    WORK(1, W_A);
    I(A_MOV_IMM(2, 0xFF0));
    I(A_ORR_IMM(2, 2, 0x0D));
    I(A_MOV_IMM(4, 0));
    TRY(OS_File);
    B("cm_exit");
    /* A hexadecimal word -> r0, or 0 and Z set if there are no more. */
    L("cm_hexword");
    B("cm_hex");

    /* ---- *Type, *List, *Print, *Dump ---- */
    L("cm_type");
    I(A_MOV_IMM(8, 0));
    B("cm_type_go");
    L("cm_list");
    I(A_MOV_IMM(8, 1));
    B("cm_type_go");
    L("cm_print");
    I(A_MOV_IMM(8, 2));
    L("cm_type_go");
    CALL("cm_first");
    CALL("cm_last");
    CALL("cm_openin");
    I(A_MOV_IMM(6, 0));                         /* line number */
    I(A_MOV_IMM(7, 0));                         /* last character */
    I(A_MOV_IMM(9, 1));                         /* 1: at the start of a line */
    L("cm_type_byte");
    GETVAR(1, V_HANDLE);
    TRY(OS_BGet);
    BHS("cm_type_done");
    I(A_MOV_REG(5, 0));
    I(A_CMP_IMM(8, 2));
    BEQ("cm_type_raw");
    I(A_CMP_IMM(5, 13));                        /* CR, LF or a pair of them */
    I(COND_NE(A_CMP_IMM(5, 10)));
    BNE("cm_type_text");
    I(A_ADD_REG(0, 5, 7));
    I(A_CMP_IMM(0, 23));
    I(COND_EQ(A_MOV_IMM(7, 0)));
    BEQ("cm_type_byte");
    CALL("cm_type_number");
    SWI_(OS_NewLine);
    I(A_MOV_REG(7, 5));
    I(A_MOV_IMM(9, 1));
    B("cm_type_byte");
    L("cm_type_text");
    I(A_MOV_REG(7, 5));
    CALL("cm_type_number");
    I(A_MOV_IMM(9, 0));
    I(A_MOV_REG(0, 5));
    I(A_MOV_IMM(1, 0));
    CALL("kc_show_char");
    B("cm_type_byte");
    L("cm_type_raw");
    I(A_MOV_REG(0, 5));
    SWI_(OS_WriteC);
    B("cm_type_byte");
    L("cm_type_done");
    I(A_CMP_IMM(8, 2));
    I(COND_NE(A_CMP_IMM(9, 0)));
    BNE("cm_exit");
    SWI_(OS_NewLine);
    B("cm_exit");
    L("cm_type_number");                        /* *List, start of a line */
    I(A_CMP_IMM(8, 1));
    I(COND_EQ(A_CMP_IMM(9, 1)));
    I(COND_NE(A_MOV_REG(15, 14)));
    PUSH(0x4000u);
    I(A_ADD_IMM(6, 6, 1));
    I(A_MOV_REG(0, 6));
    I(A_MOV_IMM(1, 5));
    I(A_MOV_IMM(2, ' '));
    CALL("cm_decout");
    CHAR(' ');
    POP(0x4000u);
    RET();
    /* Opens W_A for reading; V_HANDLE = r1 = handle. */
    L("cm_openin");
    PUSH(0x4000u);
    I(A_MOV_IMM(0, 0x40));
    WORK(1, W_A);
    TRY(OS_Find);
    I(A_CMP_IMM(0, 0));
    STOP_IF(IF_EQ, E_NOTFOUND);
    SETVAR(0, V_HANDLE, 1);
    I(A_MOV_REG(1, 0));
    POP(0x4000u);
    RET();

    L("cm_dump");
    CALL("cm_first");
    CALL("cm_hexword");
    I(A_MOV_REG(6, 0));                         /* position */
    CALL("cm_last");
    CALL("cm_openin");
    I(A_MOV_IMM(0, 1));
    I(A_MOV_REG(2, 6));
    TRY(OS_Args);
    PRINT("Address  : 00 01 02 03 04 05 06 07 08 09 0A 0B 0C 0D 0E 0F : ASCII data");
    SWI_(OS_NewLine);
    L("cm_dump_line");
    I(A_MOV_IMM(0, 4));
    GETVAR(1, V_HANDLE);
    WORK(2, W_BUF);
    I(A_MOV_IMM(3, 16));
    TRY(OS_GBPB);
    I(A_CMP_IMM(3, 16));
    BEQ("cm_exit");
    I(A_MOV_IMM(5, 16));
    I(A_SUB_REG(5, 5, 3));                      /* bytes in the line */
    I(A_MOV_REG(0, 6));
    I(A_MOV_IMM(1, 8));
    CALL("cm_hexout");
    PRINT(" : ");
    WORK(7, W_BUF);
    I(A_MOV_IMM(8, 0));
    L("cm_dump_hex");
    I(A_CMP_R(8, 5));
    BHS("cm_dump_gap");
    I(A_LDRB_REG(0, 7, 8));
    I(A_MOV_IMM(1, 2));
    CALL("cm_hexout");
    CHAR(' ');
    B("cm_dump_hex_next");
    L("cm_dump_gap");
    PRINT("   ");
    L("cm_dump_hex_next");
    I(A_ADD_IMM(8, 8, 1));
    I(A_CMP_IMM(8, 16));
    BNE("cm_dump_hex");
    PRINT(": ");
    I(A_MOV_IMM(8, 0));
    L("cm_dump_char");
    I(A_LDRB_REG(0, 7, 8));
    I(A_MOV_IMM(1, 1));
    CALL("kc_show_char");
    I(A_ADD_IMM(8, 8, 1));
    I(A_CMP_R(8, 5));
    BNE("cm_dump_char");
    SWI_(OS_NewLine);
    I(A_ADD_IMM(6, 6, 16));
    I(A_CMP_IMM(5, 16));
    BEQ("cm_dump_line");
    B("cm_exit");

    /* ---- *Rename, *Delete, *Remove ---- */
    L("cm_rename");
    CALL("cm_first");
    WORK(1, W_DST);
    CALL("cm_arg");
    BEQ("cm_syntax");
    CALL("cm_last");
    WORK(1, W_DST);
    CALL("oc_copy_name");
    CALL("oc_check_name");
    I(A_CMP_IMM(0, 0));
    STOP_IF(IF_NE, E_BADNAME);
    WORK(1, W_A);
    CALL("oc_resolve");
    STOP_IF(IF_EQ, E_NOTFOUND);
    I(A_CMP_IMM(8, 0));
    STOP_IF(IF_EQ, E_RENAME);
    I(A_LDRB(0, 8, 2));
    I(A_TST_IMM(0, 0x80));
    STOP_IF(IF_NE, E_LOCKED);
    I(A_CMP_IMM(9, 1));
    BNE("cm_rename_go");
    CALL("oc_is_open");
    I(A_CMP_IMM(0, 0));
    STOP_IF(IF_NE, E_OPEN);
    L("cm_rename_go");
    WORK(1, W_A);                               /* both without a disc name */
    CALL("cm_plain");
    WORK(1, W_DST);
    CALL("cm_plain");
    WORK(1, W_A);
    WORK(2, W_DST);
    CALL("x_rename");
    I(A_CMP_IMM(0, 0));
    BNE("cm_exit");
    STOP(E_RENAME);
    /* The path at r1, as OS_File would see it.  Uses r0, r1, r4, r5, r12. */
    L("cm_plain");
    PUSH(0x4000u);
    I(A_MOV_REG(5, 1));
    CALL("oc_copy_name");
    I(A_MOV_IMM(1, OC_NAME));
    L("cm_plain_char");
    I(A_LDRB_POST(0, 1, 1));
    I(A_STRB_POST(0, 5, 1));
    I(A_CMP_IMM(0, 0));
    BNE("cm_plain_char");
    POP(0x4000u);
    RET();

    L("cm_delete");
    I(A_MOV_IMM(8, 1));
    B("cm_delete_go");
    L("cm_remove");                             /* no error if there is none */
    I(A_MOV_IMM(8, 0));
    L("cm_delete_go");
    CALL("cm_first");
    CALL("cm_last");
    I(A_MOV_IMM(0, 6));
    WORK(1, W_A);
    TRY(OS_File);
    I(A_CMP_IMM(0, 0));
    I(COND_EQ(A_CMP_IMM(8, 1)));
    STOP_IF(IF_EQ, E_NOTFOUND);
    B("cm_exit");

    /* ---- *Copy, *Wipe, *Count ---- */
    L("cm_count");
    CALL("cm_first");
    I(A_MOV_IMM(0, OPT('R')));
    I(A_MOV_IMM(3, OPT('R')));
    CALL("cm_options");
    I(A_MOV_IMM(0, 0));
    B("cm_tree");
    L("cm_wipe");
    CALL("cm_first");
    I(A_MOV_IMM(0, OPT('C')));
    I(A_ORR_IMM(0, 0, OPT('V')));
    I(A_MOV_REG(3, 0));
    I(A_ORR_IMM(3, 3, OPT('R')));
    I(A_ORR_IMM(3, 3, OPT('F')));
    CALL("cm_options");
    I(A_MOV_IMM(0, 1));
    B("cm_tree");
    L("cm_copy");
    CALL("cm_first");
    WORK(1, W_DST);
    CALL("cm_arg");
    BEQ("cm_syntax");
    I(A_MOV_IMM(0, OPT('C')));
    I(A_ORR_IMM(0, 0, OPT('V')));
    I(A_MOV_REG(3, 0));
    I(A_ORR_IMM(3, 3, OPT('R')));
    I(A_ORR_IMM(3, 3, OPT('F')));
    I(A_ORR_IMM(3, 3, OPT('D')));
    CALL("cm_options");
    I(A_MOV_IMM(0, 2));
    L("cm_tree");
    SETVAR(0, V_OP, 1);
    CALL("cm_match");
    /* r10 = where in W_DST the matched name goes, or 0 */
    I(A_MOV_IMM(10, 0));
    GETVAR(0, V_OP);
    WORK(2, W_DST);
    I(A_CMP_IMM(0, 2));
    I(COND_NE(A_STR(10, 2, 0)));                /* no destination */
    BNE("cm_tree_all");
    L("cm_tree_star");
    I(A_LDRB_POST(0, 2, 1));
    I(A_CMP_IMM(0, '*'));
    BEQ("cm_tree_star_found");
    I(A_CMP_IMM(0, 0));
    BNE("cm_tree_star");
    I(A_CMP_IMM(11, 1));                        /* many files to one name */
    BNE("cm_syntax");
    B("cm_tree_all");
    L("cm_tree_star_found");                    /* only as the whole name */
    I(A_LDRB(0, 2, 0));
    I(A_CMP_IMM(0, 0));
    STOP_IF(IF_NE, E_BADNAME);
    I(A_SUB_IMM(10, 2, 1));
    WORK(1, W_DST);
    I(A_CMP_R(1, 10));
    BEQ("cm_tree_all");
    I(A_SUB_IMM(1, 10, 1));
    I(A_LDRB(0, 1, 0));
    I(A_CMP_IMM(0, '.'));
    STOP_IF(IF_NE, E_BADNAME);
    L("cm_tree_all");
    WORK(9, W_LIST);
    L("cm_tree_next");
    CALL("cm_path");
    WORK(1, W_DST);
    WORK(2, W_B);
    I(A_CMP_IMM(10, 0));
    I(A_MOV_IMM(0, 0));
    I(COND_NE(A_STRB(0, 10, 0)));               /* drop the * */
    BNE("cm_tree_join");
    L("cm_tree_copy");
    I(A_LDRB_POST(0, 1, 1));
    I(A_STRB_POST(0, 2, 1));
    I(A_CMP_IMM(0, 0));
    BNE("cm_tree_copy");
    B("cm_tree_go");
    L("cm_tree_join");
    CALL("cm_join");
    L("cm_tree_go");
    WORK(1, W_B);
    CALL("cm_fits");
    I(A_LDM_NOWB(9, 0x00FFu));
    WORK(12, W_BUF);
    I(A_STMIA(12, 0x00FFu));
    GETVAR(0, V_OP);
    I(A_CMP_IMM(0, 2));
    I(COND_EQ(A_LDR(0, 9, N_TYPE)));
    I(COND_EQ(A_CMP_IMM(0, 2)));
    BNE("cm_tree_visit");
    CALL("cm_not_inside");
    L("cm_tree_visit");
    CALL("cm_visit");
    I(A_ADD_IMM(9, 9, 32));
    I(A_SUBS_IMM(11, 11, 1));
    BNE("cm_tree_next");
    L("cm_tree_end");
    GETVAR(4, V_OP);
    GETVAR(0, V_OPTS);
    I(A_CMP_IMM(4, 0));
    I(COND_EQ(A_ORR_IMM(0, 0, OPT('V'))));
    I(A_TST_IMM(0, OPT('V')));
    BEQ("cm_exit");
    GETVAR(5, V_COUNT);
    I(A_MOV_REG(0, 5));
    I(A_MOV_IMM(1, 0));
    CALL("cm_decout");
    PRINT(" file");
    I(A_CMP_IMM(5, 1));
    I(COND_NE(A_SWI(OS_X | (OS_WriteI + 's'))));
    I(A_CMP_IMM(4, 0));
    BNE("cm_tree_wiped");
    PRINT(" counted");
    L("cm_tree_wiped");
    I(A_CMP_IMM(4, 1));
    BNE("cm_tree_copied");
    PRINT(" deleted");
    L("cm_tree_copied");
    I(A_CMP_IMM(4, 2));
    BNE("cm_tree_total");
    PRINT(" copied");
    L("cm_tree_total");
    PRINT(", total ");
    GETVAR(0, V_BYTES);
    I(A_MOV_IMM(1, 0));
    CALL("cm_decout");
    PRINT(" bytes");
    SWI_(OS_NewLine);
    B("cm_exit");

    /* Fails if W_B would be inside directory W_A.  Uses r0-r3, r12. */
    L("cm_not_inside");
    PUSH(0x4FF0u);
    WORK(1, W_A);
    CALL("oc_resolve");
    PUSH(0x0020u);
    WORK(1, W_B);                               /* the directory it goes to */
    CALL("cm_plain");
    WORK(1, W_B);
    I(A_MOV_IMM(2, 0));
    L("cm_inside_scan");
    I(A_LDRB_POST(0, 1, 1));
    I(A_CMP_IMM(0, '.'));
    I(COND_EQ(A_SUB_IMM(2, 1, 1)));
    I(A_CMP_IMM(0, 0));
    BNE("cm_inside_scan");
    I(A_MOV_IMM(5, 0x1F00));
    I(A_LDR(5, 5, 0x90));                       /* current directory */
    I(A_CMP_IMM(2, 0));
    BEQ("cm_inside_up");
    I(A_STRB(0, 2, 0));
    PUSH(0x0004u);
    WORK(1, W_B);
    CALL("oc_resolve");
    POP(0x0004u);
    I(A_MOV_IMM(0, '.'));
    I(A_STRB(0, 2, 0));
    STOP_IF(IF_EQ, E_NOTFOUND);
    L("cm_inside_up");
    I(A_LDR(0, 13, 0));
    I(A_CMP_R(0, 5));
    STOP_IF(IF_EQ, E_SELFCOPY);
    I(A_BIC_IMM(0, 5, 0xE0000000u));
    I(A_BIC_IMM(0, 0, 2));
    I(A_CMP_IMM(0, 0));
    BEQ("cm_inside_end");
    CALL("cm_readdir");
    CALL("cm_parent");
    B("cm_inside_up");
    L("cm_inside_end");
    POP(0x0020u);
    POP(0x4FF0u);
    RET();

    /* The object W_A, with its entry in W_BUF; copied to W_B.
     * r0 = 1 if it is gone afterwards.  Keeps r4-r11. */
    L("cm_visit");
    PUSH(0x4FF0u);
    WORK(9, W_BUF);
    I(A_LDM_NOWB(9, 0x01F0u));                  /* load exec length attr type */
    GETVAR(10, V_OP);
    GETVAR(11, V_OPTS);
    I(A_CMP_IMM(8, 2));
    BNE("cm_visit_file");
    I(A_TST_IMM(11, OPT('R')));
    BEQ("cm_visit_stay");                       /* directories need R */
    I(A_CMP_IMM(10, 0));
    BEQ("cm_visit_count_dir");
    /* A locked one cannot be deleted: say so before it is empty. */
    I(A_AND_IMM(0, 7, 8));
    I(A_TST_IMM(11, OPT('F')));
    I(COND_NE(A_MOV_IMM(0, 0)));
    I(A_CMP_IMM(10, 2));
    BNE("cm_visit_locked");
    I(A_TST_IMM(11, OPT('D')));
    I(COND_EQ(A_MOV_IMM(0, 0)));
    L("cm_visit_locked");
    I(A_CMP_IMM(0, 0));
    STOP_IF(IF_NE, E_LOCKED);
    CALL("cm_confirm");
    BEQ("cm_visit_stay");
    I(A_CMP_IMM(10, 2));
    BNE("cm_visit_wipe_dir");
    I(A_MOV_IMM(0, 8));
    WORK(1, W_B);
    I(A_MOV_IMM(4, 0));
    TRY(OS_File);
    L("cm_visit_count_dir");
    CALL("cm_descend");
    I(A_CMP_IMM(10, 2));
    BNE("cm_visit_stay");
    I(A_TST_IMM(11, OPT('D')));
    BEQ("cm_visit_stay");
    B("cm_visit_delete_dir");
    L("cm_visit_wipe_dir");
    CALL("cm_descend");
    /* A directory that is not empty, because files were kept, stays. */
    L("cm_visit_delete_dir");
    I(A_TST_IMM(7, 8));                         /* locked, and forced */
    BEQ("cm_visit_unlocked");
    I(A_MOV_IMM(0, 4));
    WORK(1, W_A);
    I(A_MOV_IMM(5, 0));
    TRY(OS_File);
    L("cm_visit_unlocked");
    I(A_MOV_IMM(6, 0x1A00));
    I(A_LDR(5, 6, 8));                          /* errors raised so far */
    I(A_MOV_IMM(0, 6));
    WORK(1, W_A);
    PUSH(0x0060u);
    SWI_(OS_File);
    POP(0x0060u);
    I(A_MOV_IMM(0, 1));
    TO(0x7A000000u, "cm_visit_end");            /* BVC */
    I(A_LDR(0, 6, 0));
    I(A_CMP_IMM(0, 0xB4));                      /* not empty */
    BNE("cm_exit");
    I(A_STR(5, 6, 8));
    B("cm_visit_stay");

    L("cm_visit_file");
    I(A_CMP_IMM(10, 0));
    BEQ("cm_visit_add");
    CALL("cm_confirm");
    BEQ("cm_visit_stay");
    I(A_CMP_IMM(10, 1));
    BEQ("cm_visit_wipe");
    /* Copy it. */
    PUSH(0x01F0u);
    I(A_TST_IMM(11, OPT('F')));
    BEQ("cm_copy_open");
    I(A_MOV_IMM(0, 5));
    WORK(1, W_B);
    TRY(OS_File);
    I(A_CMP_IMM(0, 1));
    I(COND_EQ(A_TST_IMM(5, 8)));
    BEQ("cm_copy_open");                        /* no file: Z clear; see next */
    I(A_CMP_IMM(0, 1));
    BNE("cm_copy_open");
    I(A_MOV_IMM(0, 4));                         /* forced: unlock it */
    WORK(1, W_B);
    I(A_MOV_IMM(5, 3));
    TRY(OS_File);
    L("cm_copy_open");
    CALL("cm_openin");
    /* A long one gets all its space first: growing copies it, again and again. */
    I(A_LDR(5, 13, 8));                         /* its length */
    I(A_CMP_IMM(5, 0x10000));
    BLO("cm_copy_new");
    I(A_MOV_IMM(0, 7));
    WORK(1, W_B);
    I(A_MOV_IMM(2, 0));
    I(A_MOV_IMM(3, 0));
    I(A_MOV_IMM(4, 0));
    SWI_(OS_File);
    TO(0x6A000000u, "cm_copy_new");             /* BVS */
    I(A_MOV_IMM(0, 0xC0));
    WORK(1, W_B);
    SWI_(OS_Find);
    TO(0x6A000000u, "cm_copy_new");
    I(A_CMP_IMM(0, 0));
    BNE("cm_copy_opened");
    L("cm_copy_new");
    I(A_MOV_IMM(0, 0x80));
    WORK(1, W_B);
    TRY(OS_Find);
    L("cm_copy_opened");
    SETVAR(0, V_HANDLE2, 1);
    L("cm_copy_block");
    I(A_MOV_IMM(0, 4));
    GETVAR(1, V_HANDLE);
    WORK(2, W_COPY);
    I(A_MOV_IMM(3, W_COPYSIZE));
    TRY(OS_GBPB);
    I(A_MOV_IMM(5, W_COPYSIZE));
    I(A_SUB_REG(3, 5, 3));
    I(A_MOV_REG(5, 3));
    I(A_MOV_IMM(0, 2));
    GETVAR(1, V_HANDLE2);
    WORK(2, W_COPY);
    TRY(OS_GBPB);
    I(A_CMP_IMM(5, W_COPYSIZE));
    BEQ("cm_copy_block");
    for (uint32_t v = V_HANDLE; v <= V_HANDLE2; v += 4) {
        GETVAR(1, v);
        I(A_MOV_IMM(0, 0));
        SETVAR(0, v, 2);
        TRY(OS_Find);
    }
    POP(0x01F0u);
    PUSH(0x01F0u);
    I(A_MOV_REG(2, 4));                         /* its type, date, attributes */
    I(A_MOV_REG(3, 5));
    I(A_MOV_REG(5, 7));
    I(A_MOV_IMM(0, 1));
    WORK(1, W_B);
    TRY(OS_File);
    POP(0x01F0u);
    CALL("cm_visit_note");
    I(A_TST_IMM(11, OPT('D')));
    BNE("cm_visit_remove");
    B("cm_visit_stay");
    L("cm_visit_wipe");
    CALL("cm_visit_note");
    L("cm_visit_remove");
    I(A_TST_IMM(11, OPT('F')));
    BEQ("cm_visit_delete");
    I(A_MOV_IMM(0, 4));
    WORK(1, W_A);
    I(A_MOV_IMM(5, 3));
    TRY(OS_File);
    L("cm_visit_delete");
    I(A_MOV_IMM(0, 6));
    WORK(1, W_A);
    TRY(OS_File);
    I(A_MOV_IMM(0, 1));
    B("cm_visit_end");
    L("cm_visit_add");
    CALL("cm_visit_note");
    L("cm_visit_stay");
    I(A_MOV_IMM(0, 0));
    L("cm_visit_end");
    POP(0x4FF0u);
    RET();
    L("cm_visit_note");                         /* one more file, r6 bytes */
    WORK(1, W_VARS);
    I(A_LDR(0, 1, V_COUNT));
    I(A_ADD_IMM(0, 0, 1));
    I(A_STR(0, 1, V_COUNT));
    I(A_LDR(0, 1, V_BYTES));
    I(A_ADD_REG(0, 0, 6));
    I(A_STR(0, 1, V_BYTES));
    RET();

    /* Asks about the object if option C is on.  Z set: leave it. */
    L("cm_confirm");
    PUSH(0x4010u);
    GETVAR(4, V_OPTS);
    I(A_TST_IMM(4, OPT('C')));
    BEQ("cm_confirm_all");
    GETVAR(0, V_OP);
    I(A_CMP_IMM(0, 2));
    BEQ("cm_confirm_copy");
    PRINT("Delete ");
    B("cm_confirm_ask");
    L("cm_confirm_copy");
    PRINT("Copy ");
    L("cm_confirm_ask");
    WORK(0, W_A);
    SWI_(OS_Write0);
    GETVAR(0, V_OP);
    I(A_CMP_IMM(0, 2));
    BNE("cm_confirm_wait");
    PRINT(" as ");
    WORK(0, W_B);
    SWI_(OS_Write0);
    L("cm_confirm_wait");
    PRINT(" (Y/N/Q/A) ? ");
    L("cm_confirm_key");
    SWI_(OS_ReadC);
    I(COND_CS(A_MOV_IMM(0, 27)));
    I(A_CMP_IMM(0, 27));
    BEQ("cm_confirm_quit");
    I(A_ORR_IMM(0, 0, 0x20));
    I(A_CMP_IMM(0, 'y'));
    I(COND_NE(A_CMP_IMM(0, 'n')));
    I(COND_NE(A_CMP_IMM(0, 'q')));
    I(COND_NE(A_CMP_IMM(0, 'a')));
    BNE("cm_confirm_key");
    I(A_BIC_IMM(4, 0, 0x20));
    I(A_MOV_REG(0, 4));
    SWI_(OS_WriteC);
    SWI_(OS_NewLine);
    I(A_CMP_IMM(4, 'Q'));
    BEQ("cm_tree_end");
    I(A_CMP_IMM(4, 'A'));
    BNE("cm_confirm_yes");
    GETVAR(4, V_OPTS);                          /* no more questions */
    I(A_BIC_IMM(4, 4, OPT('C')));
    SETVAR(4, V_OPTS, 0);
    L("cm_confirm_yes");
    I(A_CMP_IMM(4, 'N'));
    POP(0x4010u);
    RET();
    L("cm_confirm_all");
    I(A_CMP_IMM(13, 0));                        /* Z clear */
    POP(0x4010u);
    RET();
    L("cm_confirm_quit");
    I(A_MOV_IMM(0, 126));
    SWI_(OS_Byte);
    SWI_(OS_NewLine);
    B("cm_exit");

    /* Visits everything in directory W_A, for a copy to directory W_B. */
    L("cm_descend");
    PUSH(0x4FF0u);
    WORK(0, W_A);
    CALL("cm_strlen");
    I(A_MOV_REG(7, 0));
    WORK(0, W_B);
    CALL("cm_strlen");
    I(A_MOV_REG(8, 0));
    I(A_MOV_IMM(10, 0));                        /* index */
    WORK(9, W_BUF);
    L("cm_descend_next");
    I(A_MOV_IMM(0, 0));
    WORK(1, W_B);
    I(A_STRB_REG(0, 1, 8));
    WORK(1, W_A);
    I(A_STRB_REG(0, 1, 7));
    I(A_MOV_IMM(0, 10));
    I(A_MOV_REG(2, 9));
    I(A_MOV_IMM(3, 1));
    I(A_MOV_REG(4, 10));
    I(A_MOV_IMM(5, 32));
    I(A_MOV_IMM(6, 0));
    TRY(OS_GBPB);
    I(A_CMP_IMM(3, 0));
    BEQ("cm_descend_end");
    for (int i = 0; i < 2; i++) {
        WORK(2, i ? W_B : W_A);
        I(A_ADD_REG(2, 2, i ? 8 : 7));
        I(A_MOV_IMM(0, '.'));
        I(A_STRB_POST(0, 2, 1));
        I(A_ADD_IMM(1, 9, N_NAME));
        CALL("cm_join_name");
        WORK(1, i ? W_B : W_A);
        CALL("cm_fits");
    }
    CALL("cm_visit");
    I(A_CMP_IMM(0, 0));
    I(COND_EQ(A_ADD_IMM(10, 10, 1)));
    B("cm_descend_next");
    L("cm_descend_end");
    POP(0x4FF0u);
    RET();
    L("cm_strlen");                             /* r0 -> r0; uses r1, r2 */
    I(A_MOV_REG(1, 0));
    L("cm_strlen_char");
    I(A_LDRB_POST(2, 1, 1));
    I(A_CMP_IMM(2, 0));
    BNE("cm_strlen_char");
    I(A_SUB_REG(0, 1, 0));
    I(A_SUB_IMM(0, 0, 1));
    RET();

    /* ---- *EnumDir, *Build, *Append ---- */
    L("cm_openout");                            /* W_A, r0 = &80 or &C0 */
    PUSH(0x4000u);
    WORK(1, W_A);
    TRY(OS_Find);
    I(A_CMP_IMM(0, 0));
    STOP_IF(IF_EQ, E_NOTFOUND);
    SETVAR(0, V_HANDLE, 1);
    I(A_MOV_REG(1, 0));
    POP(0x4000u);
    RET();
    L("cm_enumdir");
    WORK(1, W_DST);
    CALL("cm_arg");
    BEQ("cm_syntax");
    CALL("cm_first");
    WORK(1, W_B);
    CALL("cm_arg");
    I(A_MOV_IMM(0, '*'));
    I(COND_EQ(A_STR(0, 1, 0)));
    CALL("cm_last");
    I(A_MOV_IMM(0, 0x80));
    CALL("cm_openout");
    I(A_MOV_IMM(4, 0));
    L("cm_enum_next");
    I(A_MOV_IMM(0, 9));
    WORK(1, W_DST);
    WORK(2, W_BUF);
    I(A_MOV_IMM(3, 1));
    I(A_MOV_IMM(5, 32));
    WORK(6, W_B);
    TRY(OS_GBPB);
    I(A_CMP_IMM(3, 0));
    BEQ("cm_exit");
    WORK(5, W_BUF);
    L("cm_enum_char");
    I(A_LDRB_POST(0, 5, 1));
    I(A_CMP_IMM(0, 0));
    I(COND_EQ(A_MOV_IMM(0, 10)));
    GETVAR(1, V_HANDLE);
    TRY(OS_BPut);
    I(A_CMP_IMM(0, 10));
    BNE("cm_enum_char");
    I(A_CMN_IMM(4, 1));
    BNE("cm_enum_next");
    B("cm_exit");

    L("cm_build");
    CALL("cm_first");
    CALL("cm_last");
    I(A_MOV_IMM(0, 0x80));
    CALL("cm_openout");
    B("cm_build_go");
    L("cm_append");
    CALL("cm_first");
    CALL("cm_last");
    I(A_MOV_IMM(0, 0xC0));
    CALL("cm_openout");
    I(A_MOV_IMM(0, 2));                         /* extent */
    TRY(OS_Args);
    I(A_MOV_IMM(0, 1));
    TRY(OS_Args);
    L("cm_build_go");
    I(A_MOV_IMM(6, 0));
    L("cm_build_line");
    I(A_ADD_IMM(6, 6, 1));
    I(A_MOV_REG(0, 6));
    I(A_MOV_IMM(1, 4));
    I(A_MOV_IMM(2, ' '));
    CALL("cm_decout");
    CHAR(' ');
    WORK(0, W_LIST);
    I(A_MOV_IMM(1, 255));
    I(A_MOV_IMM(2, ' '));
    I(A_MOV_IMM(3, 255));
    SWI_(OS_ReadLine);
    BHS("cm_build_end");
    WORK(2, W_LIST);
    I(A_MOV_IMM(0, 10));                        /* lines end in LF */
    I(A_STRB_REG(0, 2, 1));
    I(A_ADD_IMM(3, 1, 1));
    I(A_MOV_IMM(0, 2));
    GETVAR(1, V_HANDLE);
    TRY(OS_GBPB);
    B("cm_build_line");
    L("cm_build_end");
    I(A_MOV_IMM(0, 126));                       /* Escape ends the text */
    SWI_(OS_Byte);
    SWI_(OS_NewLine);
    B("cm_exit");

    /* ---- *Close, *Shut, *Free, *Map, *Compact ---- */
    L("cm_close");
    L("cm_shut");
    CALL("cm_last");
    I(A_MOV_IMM(0, 0));
    I(A_MOV_IMM(1, 0));
    TRY(OS_Find);
    B("cm_exit");
    L("cm_shutdown");
    CALL("cm_last");
    I(A_MOV_IMM(0, 23));
    TRY(OS_FSControl);
    B("cm_exit");
    /* *Drive, *Mount: the root of a disc becomes the current directory. */
    L("cm_drive");
    CALL("cm_first");
    CALL("cm_last");
    WORK(1, W_A);
    CALL("x_drive");
    I(A_CMP_IMM(0, 1));
    BNE("cm_mount_set");
    L("cm_no_disc");
    I(A_MOV_IMM(1, OC_DINFO));
    I(A_LDR(0, 1, DI_REASON));
    I(A_CMP_IMM(0, 2));
    STOP_IF(IF_EQ, E_UNKNOWN);
    I(A_CMP_IMM(0, 3));
    STOP_IF(IF_EQ, E_ABSENT);
    STOP(E_NODISC);
    /* *RAM and *ADFS: the filing system of names without one */
    L("cm_adfs");
    I(A_MOV_IMM(0, 0));
    CALL("kc_filing_system");
    B("cm_exit");
    L("cm_ram");
    I(A_MOV_IMM(0, 1));
    CALL("kc_filing_system");
    I(A_CMP_IMM(0, 0));
    STOP_IF(IF_EQ, E_NORAM);
    B("cm_exit");
    L("cm_mount");
    CALL("cm_on_drive");
    I(A_MOV_REG(0, 5));
    CALL("kc_mounted");
    B("cm_exit");
    L("cm_mount_set");
    I(A_ADD_IMM(0, 0, 2));
    I(A_MOV_IMM(1, 0));
    CALL("kc_set_dir");
    B("cm_exit");
    /* *Dismount closes the files on a disc and leaves its directories. */
    L("cm_dismount");
    CALL("cm_on_drive");
    I(A_LSR_IMM(5, 5, 29));
    I(A_MOV_IMM(6, OC_HANDLES));
    L("cm_dismount_file");
    I(A_SUB_IMM(1, 6, 1));
    I(A_MOV_LSL(0, 1, 4));
    I(A_ADD_IMM(0, 0, OC_SLOTS));
    I(A_LDR(2, 0, 0));
    I(A_LDR(3, 0, 4));
    I(A_CMP_IMM(2, 0));
    BEQ("cm_dismount_next");
    I(A_CMP_IMM(3, OC_ADFS));
    BNE("cm_dismount_next");
    I(A_MOV_LSL(0, 1, 5));
    I(A_ADD_IMM(0, 0, OC_FILES));
    I(A_LDR(0, 0, OF_DIR));
    I(A_LSR_IMM(0, 0, 29));
    I(A_CMP_R(0, 5));
    BNE("cm_dismount_next");
    I(A_MOV_IMM(0, 0));
    I(A_MOV_REG(1, 6));
    TRY(OS_Find);
    L("cm_dismount_next");
    I(A_SUBS_IMM(6, 6, 1));
    BNE("cm_dismount_file");
    I(A_MOV_IMM(1, 0x1F00));
    for (unsigned i = 0; i < 2; i++) {          /* *Dir and *Lib directories */
        I(A_LDR(0, 1, i ? 0xB0 : 0x90));
        I(A_LSR_IMM(0, 0, 29));
        I(A_CMP_R(0, 5));
        I(COND_EQ(A_MOV_IMM(0, 0)));
        I(COND_EQ(A_STR(0, 1, i ? 0xB0 : 0x90)));
    }
    I(A_MOV_REG(0, 5));
    CALL("kc_dismounted");
    B("cm_exit");
    L("cm_free");
    CALL("cm_on_drive");
    CALL("cm_total");
    I(A_MOV_LSL(4, 0, 8));                      /* bytes free */
    I(A_MOV_IMM(1, 0x3D00));
    I(A_LDRB(5, 1, 0xFC));                      /* sectors on the disc */
    I(A_LDRB(0, 1, 0xFD));
    I(A_ORR_REG_LSL(5, 5, 0, 8));
    I(A_LDRB(0, 1, 0xFE));
    I(A_ORR_REG_LSL(5, 5, 0, 16));
    I(A_MOV_LSL(5, 5, 8));
    I(A_SUB_REG(5, 5, 4));                      /* bytes used */
    for (unsigned i = 0; i < 2; i++) {
        if (i) PRINT("Bytes used &");
        else PRINT("Bytes free &");
        I(A_MOV_REG(0, 4 + (int)i));
        I(A_MOV_IMM(1, 8));
        CALL("cm_hexout");
        PRINT(" = ");
        I(A_MOV_REG(0, 4 + (int)i));
        I(A_MOV_IMM(1, 10));
        I(A_MOV_IMM(2, ' '));
        CALL("cm_decout");
        SWI_(OS_NewLine);
    }
    B("cm_exit");
    /* Sum of the free sectors -> r0.  Uses r1-r3. */
    L("cm_total");
    PUSH(0x4000u);
    I(A_MOV_IMM(0, 0));
    I(A_MOV_IMM(2, 0));
    L("cm_total_next");
    I(A_MOV_IMM(3, 0x3E00));
    I(A_LDRB(1, 3, 0xFE));
    I(A_CMP_R(2, 1));
    I(COND_CS(A_LDMIA(13, 0x8000u)));
    I(A_ADD_REG(3, 3, 2));
    I(A_LDRB(1, 3, 0));
    I(A_ADD_REG(0, 0, 1));
    I(A_LDRB(1, 3, 1));
    I(A_ADD_REG_LSL(0, 0, 1, 8));
    I(A_LDRB(1, 3, 2));
    I(A_ADD_REG_LSL(0, 0, 1, 16));
    I(A_ADD_IMM(2, 2, 3));
    B("cm_total_next");
    L("cm_map");
    CALL("cm_on_drive");
    PRINT("Address  : Length");
    SWI_(OS_NewLine);
    I(A_MOV_IMM(6, 0));
    L("cm_map_next");
    I(A_MOV_IMM(5, 0x3E00));
    I(A_LDRB(0, 5, 0xFE));
    I(A_CMP_R(6, 0));
    BHS("cm_exit");
    for (unsigned i = 0; i < 2; i++) {
        I(A_MOV_IMM(5, i ? 0x3E00 : 0x3D00));
        I(A_ADD_REG(5, 5, 6));
        I(A_LDRB(4, 5, 0));
        I(A_LDRB(0, 5, 1));
        I(A_ORR_REG_LSL(4, 4, 0, 8));
        I(A_LDRB(0, 5, 2));
        I(A_ORR_REG_LSL(4, 4, 0, 16));
        I(A_MOV_LSL(0, 4, 8));
        I(A_MOV_IMM(1, 8));
        CALL("cm_hexout");
        if (!i) PRINT(" : ");
    }
    SWI_(OS_NewLine);
    I(A_ADD_IMM(6, 6, 3));
    B("cm_map_next");
    L("cm_compact");
    CALL("cm_on_drive");
    I(A_MOV_IMM(0, 0x314));                     /* open files would move */
    I(A_LDR(0, 0, 0));
    I(A_CMP_IMM(0, 0));
    STOP_IF(IF_NE, E_OPEN);
    CALL("x_compact");
    I(A_CMP_IMM(0, 0));
    STOP_IF(IF_EQ, E_DISC);
    B("cm_exit");

    *cp = c;
    *pcp = pc;
}
