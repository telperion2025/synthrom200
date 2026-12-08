/*
 * asm.h - symbolic two-pass assembler layer for the synthetic ROM generator.
 *
 * The generator in mksynthrom.c hand-encodes ARM words and, historically,
 * resolved every forward branch and PC-relative literal by capturing a word
 * index (`int i_x = (int)(c - rom)`) and patching `rom[i_x]` later by hand.
 * There are ~950 such sites; inserting one instruction silently invalidates
 * every later index, which is why edits kept breaking the boot.
 *
 * This header adds a small symbol table plus a fixup list so those sites can
 * be written as named labels instead:
 *
 *     ra_branch(&ra, "sup_esc", 0x0A000000u, rom, &c, &pc);   // beq sup_esc
 *     ...
 *     ra_label(&ra, "sup_esc", ROM_BASE_ADDR + (uint32_t)(c - rom) * 4);
 *     ...
 *     ra_resolve(&ra, rom);        // second pass, one place
 *
 * The encodings are produced with the same helpers mksynthrom.c already uses
 * (enc_branch, A_LDR, A_ADD_IMM, A_BL), so a migrated site is byte-identical
 * to the hand-patched form.  `ra_resolve` is a no-op for sites already
 * applied directly.
 *
 * The includer must provide, before including this file:
 *     uint32_t enc_branch(uint32_t cond, uint32_t pc, uint32_t target);
 *     uint32_t A_LDR(int rd, int rn, uint32_t off);
 *     uint32_t A_ADD_IMM(int rd, int rn, uint32_t imm);
 *     uint32_t A_BL(uint32_t pc, uint32_t target);
 *     #define ROM_BASE_ADDR ...
 *
 * Licence: Apache-2.0 (see LICENSE).
 */
#ifndef ROM_ASM_H
#define ROM_ASM_H

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

#define RA_MAX_SYM 4096
#define RA_MAX_FIX 16384

enum {
    RA_BRANCH = 1,   /* conditional/unconditional B: patch cond/base word */
    RA_LDR,          /* PC-relative LDR literal: patch the 12-bit offset */
    RA_ADD,          /* PC-relative ADD literal: patch the 12-bit offset */
    RA_APPLIED,      /* patched directly, nothing left to do */
    RA_PLACEHOLDER   /* reserved zero-target word, intentionally unpatched */
};

typedef struct {
    const char *name;
    uint32_t    value;
} ra_symbol;

typedef struct {
    const char *site;    /* emission-site name (may repeat across loops) */
    const char *target;  /* symbol to bind, or NULL once value is known */
    int         kind;
    int         at;      /* word index in the image */
    uint32_t    base;    /* branch opcode/condition */
    int         rd, rn;  /* for LDR/ADD literal fixups */
    uint32_t    value;
    int         has_value;
} ra_fix;

typedef struct {
    ra_symbol syms[RA_MAX_SYM];
    int    nsyms;
    ra_fix fixes[RA_MAX_FIX];
    int    nfixes;
} rom_asm;

static inline void ra_init(rom_asm *a)
{
    memset(a, 0, sizeof *a);
}

static inline void ra_sym_set(rom_asm *a, const char *name, uint32_t value)
{
    for (int i = a->nsyms - 1; i >= 0; i--) {
        if (strcmp(a->syms[i].name, name) == 0) {
            a->syms[i].value = value;
            return;
        }
    }
    if (a->nsyms >= RA_MAX_SYM) {
        fprintf(stderr, "mksynthrom: too many symbols (max %d)\n", RA_MAX_SYM);
        exit(1);
    }
    a->syms[a->nsyms].name = name;
    a->syms[a->nsyms].value = value;
    a->nsyms++;
}

static inline uint32_t ra_sym_get(rom_asm *a, const char *name)
{
    for (int i = a->nsyms - 1; i >= 0; i--) {
        if (strcmp(a->syms[i].name, name) == 0)
            return a->syms[i].value;
    }
    fprintf(stderr, "mksynthrom: undefined symbol '%s'\n", name);
    exit(1);
}

/* Define a label at an explicit address (usually the current pc). */
static inline uint32_t ra_label(rom_asm *a, const char *name, uint32_t pc)
{
    ra_sym_set(a, name, pc);
    return pc;
}

static inline ra_fix *ra_add(rom_asm *a, const char *site, int kind,
                             uint32_t *rom, uint32_t *c)
{
    if (a->nfixes >= RA_MAX_FIX) {
        fprintf(stderr, "mksynthrom: too many fixups (max %d)\n", RA_MAX_FIX);
        exit(1);
    }
    ra_fix *f = &a->fixes[a->nfixes++];
    memset(f, 0, sizeof *f);
    f->site = site;
    f->kind = kind;
    f->at = (int)(c - rom);
    return f;
}

static inline ra_fix *ra_find(rom_asm *a, const char *site)
{
    /* A site may be emitted several times by unrolled loops; a patch always
     * refers to the most recent emission. */
    for (int i = a->nfixes - 1; i >= 0; i--) {
        if (strcmp(a->fixes[i].site, site) == 0)
            return &a->fixes[i];
    }
    fprintf(stderr, "mksynthrom: patch for unknown site '%s'\n", site);
    exit(1);
}

/* Emit a branch placeholder and record a fixup.  `cond` is the full opcode
 * word (e.g. 0xEA000000 for B, 0x0A000000 for BEQ, 0xEB000000 for BL). */
static inline void ra_branch(rom_asm *a, const char *site, uint32_t cond,
                             uint32_t *rom, uint32_t **cp, uint32_t *pcp)
{
    ra_fix *f = ra_add(a, site, RA_BRANCH, rom, *cp);
    f->base = cond;
    uint32_t word = (cond == 0xEB000000u) ? A_BL(*pcp, 0)
                                          : enc_branch(cond, *pcp, 0);
    **cp = word;
    (*cp)++;
    *pcp += 4;
}

/* Emit a branch word that is intentionally never patched (historical
 * zero-target placeholder); the resolver rejects a genuinely forgotten one. */
static inline void ra_placeholder(rom_asm *a, const char *site, uint32_t cond,
                                  uint32_t *rom, uint32_t **cp, uint32_t *pcp)
{
    ra_add(a, site, RA_PLACEHOLDER, rom, *cp);
    uint32_t word = (cond == 0xEB000000u) ? A_BL(*pcp, 0)
                                          : enc_branch(cond, *pcp, 0);
    **cp = word;
    (*cp)++;
    *pcp += 4;
}

/* Emit a PC-relative LDR (usually rd, rn=15) whose offset is fixed later. */
static inline void ra_ldr(rom_asm *a, const char *site, int rd, int rn,
                          uint32_t *rom, uint32_t **cp, uint32_t *pcp)
{
    ra_fix *f = ra_add(a, site, RA_LDR, rom, *cp);
    f->rd = rd;
    f->rn = rn;
    **cp = A_LDR(rd, rn, 0);
    (*cp)++;
    *pcp += 4;
}

/* Emit a PC-relative ADD immediate whose offset is fixed later. */
static inline void ra_add_lit(rom_asm *a, const char *site, int rd, int rn,
                              uint32_t *rom, uint32_t **cp, uint32_t *pcp)
{
    ra_fix *f = ra_add(a, site, RA_ADD, rom, *cp);
    f->rd = rd;
    f->rn = rn;
    **cp = A_ADD_IMM(rd, rn, 0);
    (*cp)++;
    *pcp += 4;
}

/* Bind a site to a symbol name (resolved in the second pass). */
static inline void ra_patch_sym(rom_asm *a, const char *site, const char *target)
{
    ra_fix *f = ra_find(a, site);
    f->target = target;
    f->has_value = 0;
}

/* Bind a site to a numeric address immediately. */
static inline void ra_patch_val(rom_asm *a, const char *site, uint32_t value)
{
    ra_fix *f = ra_find(a, site);
    f->value = value;
    f->has_value = 1;
    f->target = NULL;
}

/* Direct literal patches, matching the historical `rom[i_x] = A_LDR(...)` form. */
static inline void ra_patch_ldr(rom_asm *a, const char *site, uint32_t off)
{
    ra_fix *f = ra_find(a, site);
    /* The caller passes the already-computed offset; store it as a raw word. */
    f->value = off;
    f->has_value = 1;
    f->kind = RA_APPLIED;
}

static inline void ra_resolve(rom_asm *a, uint32_t *rom)
{
    for (int i = 0; i < a->nfixes; i++) {
        ra_fix *f = &a->fixes[i];
        if (f->kind == RA_APPLIED || f->kind == RA_PLACEHOLDER)
            continue;
        if (!f->has_value && f->target == NULL) {
            fprintf(stderr, "mksynthrom: unresolved fixup '%s' at word %d\n",
                    f->site, f->at);
            exit(1);
        }
        uint32_t target = f->has_value ? f->value : ra_sym_get(a, f->target);
        if (target < ROM_BASE_ADDR || target >= ROM_BASE_ADDR + 0x80000u) {
            fprintf(stderr,
                    "mksynthrom: fixup '%s' target 0x%08x outside ROM image\n",
                    f->site, target);
            exit(1);
        }
        uint32_t site_pc = ROM_BASE_ADDR + (uint32_t)f->at * 4;
        switch (f->kind) {
        case RA_BRANCH:
            rom[f->at] = enc_branch(f->base, site_pc, target);
            break;
        case RA_LDR:
            rom[f->at] = A_LDR(f->rd, f->rn, target - (site_pc + 8));
            break;
        case RA_ADD:
            rom[f->at] = A_ADD_IMM(f->rd, f->rn, target - (site_pc + 8));
            break;
        default:
            break;
        }
    }
}

#endif /* ROM_ASM_H */
