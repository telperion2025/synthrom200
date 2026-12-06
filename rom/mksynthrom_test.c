/*
 * mksynthrom_test.c - unit tests for the generator's encoder/fixup layer.
 *
 * The generator is written as one translation unit with static helpers, so
 * the tests include it directly after renaming main.  They cover the pieces
 * that the byte-for-byte ROM check cannot explain on failure: branch
 * encoding, immediate vs deferred symbol binding, latest-site patching and
 * the direct LDR/ADD literal patches.
 */
#define main mksynthrom_main
#include "mksynthrom.c"
#undef main

static int failures;

#define CHECK(cond) do {                                                   \
        if (!(cond)) {                                                     \
            fprintf(stderr, "%s:%d: check failed: %s\n",                   \
                    __FILE__, __LINE__, #cond);                            \
            failures++;                                                    \
        }                                                                  \
    } while (0)

/* Decode the 24-bit PC-relative word emitted by enc_branch(). */
static uint32_t branch_target(uint32_t word, uint32_t pc)
{
    uint32_t off = word & 0x00FFFFFFu;
    if (off & 0x00800000u)
        off |= 0xFF000000u;
    return pc + 8u + (off << 2);
}

static void reset_builder(rom_builder *b, uint32_t *mem, size_t words)
{
    memset(mem, 0, words * sizeof *mem);
    memset(b, 0, sizeof *b);
    b->rom = mem;
    b->c = mem;
    b->pc = ROM_BASE_ADDR;
}

static void test_branch_encoder(void)
{
    uint32_t pc = 0x03800100u;
    uint32_t target = 0x03802000u;
    uint32_t w = enc_branch(0xEA000000u, pc, target);

    CHECK((w & 0xFF000000u) == 0xEA000000u);
    CHECK(branch_target(w, pc) == target);

    /* A backward branch across the 64 MiB wrap must decode exactly. */
    pc = 0x03FFFFF0u;
    target = 0x03800000u;
    w = enc_branch(0xEA000000u, pc, target);
    CHECK(branch_target(w, pc) == target);
}

static void test_immediate_binding(void)
{
    static rom_builder b;
    uint32_t mem[8];

    reset_builder(&b, mem, 8);
    rom_emit_branch(&b, "site", 0xEA000000u);
    rom_sym_set(&b, "lab", ROM_BASE_ADDR + 16u);
    rom_patch_name(&b, "site", "lab");
    rom_resolve_fixups(&b);

    CHECK(mem[0] == enc_branch(0xEA000000u, ROM_BASE_ADDR,
                               ROM_BASE_ADDR + 16u));
}

static void test_deferred_binding(void)
{
    static rom_builder b;
    uint32_t mem[8];

    reset_builder(&b, mem, 8);
    rom_emit_branch(&b, "site", 0xEA000000u);
    rom_patch_name(&b, "site", "later");
    rom_sym_set(&b, "later", ROM_BASE_ADDR + 8u);
    rom_resolve_fixups(&b);

    CHECK(mem[0] == enc_branch(0xEA000000u, ROM_BASE_ADDR,
                               ROM_BASE_ADDR + 8u));
}

static void test_numeric_binding(void)
{
    static rom_builder b;
    uint32_t mem[8];

    reset_builder(&b, mem, 8);
    rom_emit_branch(&b, "site", 0x1A000000u);
    rom_patch_value(&b, "site", ROM_BASE_ADDR + 12u);
    rom_resolve_fixups(&b);

    CHECK(mem[0] == enc_branch(0x1A000000u, ROM_BASE_ADDR,
                               ROM_BASE_ADDR + 12u));
}

static void test_latest_emission_wins(void)
{
    static rom_builder b;
    uint32_t mem[8];

    reset_builder(&b, mem, 8);
    rom_emit_placeholder(&b, "site", 0xEA000000u);
    rom_emit_branch(&b, "site", 0x1A000000u);
    rom_sym_set(&b, "lab", ROM_BASE_ADDR + 8u);
    rom_patch_name(&b, "site", "lab");
    rom_resolve_fixups(&b);

    CHECK(mem[0] == enc_branch(0xEA000000u, ROM_BASE_ADDR, 0u));
    CHECK(mem[1] == enc_branch(0x1A000000u, ROM_BASE_ADDR + 4u,
                               ROM_BASE_ADDR + 8u));
}

static void test_label_helpers(void)
{
    static rom_builder b;
    uint32_t mem[8];

    reset_builder(&b, mem, 8);
    b.c = mem + 3;
    CHECK(rom_here(&b) == ROM_BASE_ADDR + 12u);
    CHECK(rom_label(&b, "lab") == ROM_BASE_ADDR + 12u);
    CHECK(rom_sym_get(&b, "lab") == ROM_BASE_ADDR + 12u);
}

static void test_literal_patches(void)
{
    static rom_builder b;
    uint32_t mem[8];

    reset_builder(&b, mem, 8);
    rom_emit_ldr(&b, "ldr", 0, 15);
    rom_emit_addimm(&b, "add", 6, 15);
    rom_patch_ldr_offset(&b, "ldr", 0x24u);
    rom_patch_add_offset(&b, "add", 0x3Cu);
    rom_resolve_fixups(&b);

    CHECK(mem[0] == A_LDR(0, 15, 0x24u));
    CHECK(mem[1] == A_ADD_IMM(6, 15, 0x3Cu));
}

int main(void)
{
    test_branch_encoder();
    test_immediate_binding();
    test_deferred_binding();
    test_numeric_binding();
    test_latest_emission_wins();
    test_label_helpers();
    test_literal_patches();

    if (failures) {
        fprintf(stderr, "mksynthrom_test: %d failed\n", failures);
        return 1;
    }
    printf("mksynthrom_test: all passed\n");
    return 0;
}
