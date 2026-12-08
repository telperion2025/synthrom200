/*
 * asm_test.c - unit tests for the symbolic two-pass assembler (asm.h).
 *
 * Like the discarded mksynthrom_test.c from commit 5d057e7, this includes the
 * generator translation unit (with main renamed) so the tests exercise the
 * real encoders and the real fixup resolver.  The byte-for-byte ROM check
 * cannot explain *why* an edit broke boot; these tests can.
 *
 * Licence: Apache-2.0 (see LICENSE).
 */
#define main mksynthrom_main
#include "mksynthrom.c"
#undef main

#include "asm.h"

static int failures;

#define CHECK(cond) do {                                                   \
        if (!(cond)) {                                                     \
            fprintf(stderr, "%s:%d: check failed: %s\n",                   \
                    __FILE__, __LINE__, #cond);                            \
            failures++;                                                    \
        }                                                                  \
    } while (0)

/* Decode a 24-bit PC-relative branch word back to its target address. */
static uint32_t branch_target(uint32_t word, uint32_t pc)
{
    uint32_t off = word & 0x00FFFFFFu;
    if (off & 0x00800000u)
        off |= 0xFF000000u;
    return pc + 8u + (off << 2);
}

static void test_branch_encoder(void)
{
    uint32_t pc = 0x03800100u, target = 0x03802000u;
    uint32_t w = enc_branch(0xEA000000u, pc, target);
    CHECK((w & 0xFF000000u) == 0xEA000000u);
    CHECK(branch_target(w, pc) == target);

    /* Backward branch across the 64 MiB wrap must decode exactly. */
    pc = 0x03FFFFF0u; target = 0x03800000u;
    w = enc_branch(0xEA000000u, pc, target);
    CHECK(branch_target(w, pc) == target);
}

static void test_imm_encoder(void)
{
    CHECK(A_MOV_IMM(0, 0)   == 0xE3A00000u);
    CHECK(A_MOV_IMM(1, 0xFF) == 0xE3A010FFu);
    CHECK(A_MOV_IMM(0, 0x100) == 0xE3A00C01u);
}

/* A forward branch written as a label must match the hand-patched form. */
static void test_forward_branch(void)
{
    uint32_t mem[16]; uint32_t *c = mem; uint32_t pc = ROM_BASE_ADDR;
    rom_asm a; ra_init(&a);

    ra_branch(&a, "b1", 0xEA000000u, mem, &c, &pc);
    *c++ = A_MOV_IMM(0, 1); pc += 4;
    ra_branch(&a, "b2", 0x0A000000u, mem, &c, &pc);
    ra_label(&a, "end", pc);            /* end = ROM_BASE_ADDR + 12 */
    ra_patch_sym(&a, "b1", "end");
    ra_patch_sym(&a, "b2", "end");
    ra_resolve(&a, mem);

    CHECK(mem[0] == enc_branch(0xEA000000u, ROM_BASE_ADDR,
                               ROM_BASE_ADDR + 12u));
    CHECK(mem[1] == A_MOV_IMM(0, 1));
    CHECK(mem[2] == enc_branch(0x0A000000u, ROM_BASE_ADDR + 8u,
                               ROM_BASE_ADDR + 12u));
}

/* A backward branch to an already-defined label. */
static void test_backward_branch(void)
{
    uint32_t mem[16]; uint32_t *c = mem; uint32_t pc = ROM_BASE_ADDR;
    rom_asm a; ra_init(&a);

    ra_label(&a, "top", pc);
    *c++ = A_MOV_IMM(0, 0); pc += 4;
    *c++ = A_MOV_IMM(1, 1); pc += 4;
    ra_branch(&a, "loop", 0xEA000000u, mem, &c, &pc);
    ra_patch_sym(&a, "loop", "top");
    ra_resolve(&a, mem);

    CHECK(mem[2] == enc_branch(0xEA000000u, ROM_BASE_ADDR + 8u,
                               ROM_BASE_ADDR));
}

/* Numeric binding, no symbol lookup. */
static void test_numeric_binding(void)
{
    uint32_t mem[8]; uint32_t *c = mem; uint32_t pc = ROM_BASE_ADDR;
    rom_asm a; ra_init(&a);

    ra_branch(&a, "site", 0x1A000000u, mem, &c, &pc);
    ra_patch_val(&a, "site", ROM_BASE_ADDR + 8u);
    ra_resolve(&a, mem);

    CHECK(mem[0] == enc_branch(0x1A000000u, ROM_BASE_ADDR,
                               ROM_BASE_ADDR + 8u));
}

/* A site emitted twice: the patch binds the most recent emission. */
static void test_latest_emission_wins(void)
{
    uint32_t mem[8]; uint32_t *c = mem; uint32_t pc = ROM_BASE_ADDR;
    rom_asm a; ra_init(&a);

    ra_placeholder(&a, "site", 0xEA000000u, mem, &c, &pc);
    ra_branch(&a, "site", 0x1A000000u, mem, &c, &pc);
    ra_label(&a, "lab", ROM_BASE_ADDR + 8u);
    ra_patch_sym(&a, "site", "lab");
    ra_resolve(&a, mem);

    CHECK(mem[0] == enc_branch(0xEA000000u, ROM_BASE_ADDR, 0u));
    CHECK(mem[1] == enc_branch(0x1A000000u, ROM_BASE_ADDR + 4u,
                               ROM_BASE_ADDR + 8u));
}

/* PC-relative literal load resolves to the right offset. */
static void test_literal_ldr(void)
{
    uint32_t mem[8]; uint32_t *c = mem; uint32_t pc = ROM_BASE_ADDR;
    rom_asm a; ra_init(&a);

    ra_ldr(&a, "ldr", 0, 15, mem, &c, &pc);   /* word 0 */
    *c++ = A_MOV_IMM(0, 0); pc += 4;          /* word 1 */
    *c++ = A_MOV_IMM(0, 0); pc += 4;          /* word 2 */
    ra_label(&a, "data", ROM_BASE_ADDR + 12u); /* word 3 */
    ra_patch_sym(&a, "ldr", "data");
    ra_resolve(&a, mem);

    CHECK(mem[0] == A_LDR(0, 15, 12u - (0u + 8u)));
}

/* PC-relative ADD literal resolves to the right offset. */
static void test_literal_add(void)
{
    uint32_t mem[8]; uint32_t *c = mem; uint32_t pc = ROM_BASE_ADDR;
    rom_asm a; ra_init(&a);

    ra_add_lit(&a, "add", 6, 15, mem, &c, &pc); /* word 0 */
    *c++ = A_MOV_IMM(0, 0); pc += 4;
    *c++ = A_MOV_IMM(0, 0); pc += 4;
    ra_label(&a, "data", ROM_BASE_ADDR + 12u);
    ra_patch_sym(&a, "add", "data");
    ra_resolve(&a, mem);

    CHECK(mem[0] == A_ADD_IMM(6, 15, 12u - (0u + 8u)));
}

/* A resolved label must not disturb unrelated words. */
static void test_no_clobber(void)
{
    uint32_t mem[8]; uint32_t *c = mem; uint32_t pc = ROM_BASE_ADDR;
    rom_asm a; ra_init(&a);

    *c++ = 0xDEADBEEFu; pc += 4;
    ra_branch(&a, "b", 0xEA000000u, mem, &c, &pc);
    ra_label(&a, "end", pc);
    ra_patch_sym(&a, "b", "end");
    ra_resolve(&a, mem);

    CHECK(mem[0] == 0xDEADBEEFu);
    CHECK(mem[1] == enc_branch(0xEA000000u, ROM_BASE_ADDR + 4u, pc));
}

int main(void)
{
    test_branch_encoder();
    test_imm_encoder();
    test_forward_branch();
    test_backward_branch();
    test_numeric_binding();
    test_latest_emission_wins();
    test_literal_ldr();
    test_literal_add();
    test_no_clobber();

    if (failures) {
        fprintf(stderr, "asm_test: %d failed\n", failures);
        return 1;
    }
    printf("asm_test: all passed\n");
    return 0;
}
