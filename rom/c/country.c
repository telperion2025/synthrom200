/* SPDX-License-Identifier: Apache-2.0
 * country.c - the module International: countries, alphabets and keyboards.
 *
 * Written from the public RISC OS 2 descriptions only.  An alphabet is what
 * the characters from 160 on look like; those here follow the parts of ISO
 * 8859 with these names.  Most are a letter of the console's font with an
 * accent; the others were drawn for this project.  BFont differs from Latin1
 * only in the pound sign at 96.  The only keyboard layout is that of the UK:
 * others need a module, which Service_International 6 tells of the change.
 */
#include "kernel.h"
#include "command.h"

#define CMOS    ((u8 *)0xD00)
#define COUNTRY BYTE(0x018007DA)                /* OS_Byte 240 */
#define FONT    ((const u8 *)0x03874400 - 32 * 8)   /* R2_FONT_OFF */
enum { SERVICE = 0x43, UK = 1, LATIN1 = 101 };

static const struct { u8 number, alphabet; char name[10]; } countries[] = {
    { 0, 0, "Default" }, { 1, 101, "UK" }, { 2, 100, "Master" }, { 3, 100, "Compact" },
    { 4, 101, "Italy" }, { 5, 101, "Spain" }, { 6, 101, "France" }, { 7, 101, "Germany" },
    { 8, 101, "Portugal" }, { 9, 103, "Esperanto" }, { 10, 107, "Greece" },
    { 11, 101, "Sweden" }, { 12, 101, "Finland" }, { 14, 101, "Denmark" },
    { 15, 101, "Norway" }, { 16, 101, "Iceland" }, { 17, 101, "Canada1" },
    { 18, 101, "Canada2" }, { 19, 101, "Canada" }, { 20, 103, "Turkey" },
    { 22, 101, "Ireland" }, { 80, 101, "ISO1" }, { 81, 102, "ISO2" }, { 82, 103, "ISO3" },
    { 83, 104, "ISO4" } };
static const struct { u8 number; char name[7]; } alphabets[] = {
    { 100, "BFont" }, { 101, "Latin1" }, { 102, "Latin2" }, { 103, "Latin3" },
    { 104, "Latin4" }, { 107, "Greek" } };
#define COUNT(a) (sizeof (a) / sizeof (a)[0])

static struct { u8 alphabet, keyboard; } now __attribute__((section(".kernel_bss")));

/* ---- shapes ---- */

/* Where an alphabet differs from Latin1: the character, what it is made of,
 * less than 32 + their number for one of drawn[], and its accent */
static const u8 latin2[][3] = {
    { 161, 65, 13 }, { 162, 1, 0 }, { 163, 2, 0 }, { 165, 76, 2 }, { 166, 83, 1 }, { 169, 83, 2 },
    { 170, 83, 12 }, { 171, 84, 2 }, { 172, 90, 1 }, { 174, 90, 2 }, { 175, 90, 5 }, { 177, 97, 13 },
    { 178, 3, 0 }, { 179, 4, 0 }, { 181, 108, 2 }, { 182, 115, 1 }, { 183, 5, 0 }, { 185, 115, 2 },
    { 186, 115, 12 }, { 187, 116, 2 }, { 188, 122, 1 }, { 189, 6, 0 }, { 190, 122, 2 }, { 191, 122, 5 },
    { 192, 82, 1 }, { 195, 65, 3 }, { 197, 76, 1 }, { 198, 67, 1 }, { 200, 67, 2 }, { 202, 69, 13 },
    { 204, 69, 2 }, { 207, 68, 2 }, { 208, 7, 0 }, { 209, 78, 1 }, { 210, 78, 2 }, { 213, 79, 4 },
    { 216, 82, 2 }, { 217, 85, 10 }, { 219, 85, 4 }, { 222, 84, 12 }, { 224, 114, 1 }, { 227, 97, 3 },
    { 229, 108, 1 }, { 230, 99, 1 }, { 232, 99, 2 }, { 234, 101, 13 }, { 236, 101, 2 }, { 239, 100, 2 },
    { 240, 8, 0 }, { 241, 110, 1 }, { 242, 110, 2 }, { 245, 111, 4 }, { 248, 114, 2 }, { 249, 117, 10 },
    { 251, 117, 4 }, { 254, 116, 12 }, { 255, 9, 0 },
};
static const u8 latin3[][3] = {
    { 161, 10, 0 }, { 162, 1, 0 }, { 166, 72, 6 }, { 169, 73, 5 }, { 170, 83, 12 }, { 171, 71, 3 },
    { 172, 74, 6 }, { 175, 90, 5 }, { 177, 11, 0 }, { 182, 104, 6 }, { 185, 12, 0 }, { 186, 115, 12 },
    { 187, 103, 3 }, { 188, 106, 6 }, { 191, 122, 5 }, { 197, 67, 5 }, { 198, 67, 6 }, { 213, 71, 5 },
    { 216, 71, 6 }, { 221, 85, 3 }, { 222, 83, 6 }, { 229, 99, 5 }, { 230, 99, 6 }, { 245, 103, 5 },
    { 248, 103, 6 }, { 253, 117, 3 }, { 254, 115, 6 }, { 255, 9, 0 },
};
static const u8 latin4[][3] = {
    { 161, 65, 13 }, { 162, 13, 0 }, { 163, 82, 12 }, { 165, 73, 7 }, { 166, 76, 12 }, { 169, 83, 2 },
    { 170, 69, 8 }, { 171, 71, 12 }, { 172, 14, 0 }, { 174, 90, 2 }, { 177, 97, 13 }, { 178, 3, 0 },
    { 179, 114, 12 }, { 181, 105, 7 }, { 182, 108, 12 }, { 183, 5, 0 }, { 185, 115, 2 }, { 186, 101, 8 },
    { 187, 103, 12 }, { 188, 15, 0 }, { 189, 16, 0 }, { 190, 122, 2 }, { 191, 17, 0 }, { 192, 65, 8 },
    { 199, 73, 13 }, { 200, 67, 2 }, { 202, 69, 13 }, { 204, 69, 5 }, { 207, 73, 8 }, { 208, 7, 0 },
    { 209, 78, 12 }, { 210, 79, 8 }, { 211, 75, 12 }, { 217, 85, 13 }, { 221, 85, 7 }, { 222, 85, 8 },
    { 224, 97, 8 }, { 231, 105, 13 }, { 232, 99, 2 }, { 234, 101, 13 }, { 236, 101, 5 }, { 239, 105, 8 },
    { 240, 8, 0 }, { 241, 110, 12 }, { 242, 111, 8 }, { 243, 107, 12 }, { 249, 117, 13 }, { 253, 117, 7 },
    { 254, 117, 8 }, { 255, 9, 0 },
};
static const u8 greek[][3] = {
    { 161, 144, 0 }, { 162, 145, 0 }, { 175, 152, 0 }, { 181, 18, 0 }, { 182, 65, 1 }, { 184, 69, 1 },
    { 185, 72, 1 }, { 186, 73, 1 }, { 188, 79, 1 }, { 190, 89, 1 }, { 191, 28, 1 }, { 192, 37, 14 },
    { 193, 65, 0 }, { 194, 66, 0 }, { 195, 19, 0 }, { 196, 20, 0 }, { 197, 69, 0 }, { 198, 90, 0 },
    { 199, 72, 0 }, { 200, 21, 0 }, { 201, 73, 0 }, { 202, 75, 0 }, { 203, 22, 0 }, { 204, 77, 0 },
    { 205, 78, 0 }, { 206, 23, 0 }, { 207, 79, 0 }, { 208, 24, 0 }, { 209, 80, 0 }, { 211, 25, 0 },
    { 212, 84, 0 }, { 213, 89, 0 }, { 214, 26, 0 }, { 215, 88, 0 }, { 216, 27, 0 }, { 217, 28, 0 },
    { 218, 73, 11 }, { 219, 89, 11 }, { 220, 29, 1 }, { 221, 33, 1 }, { 222, 35, 1 }, { 223, 37, 1 },
    { 224, 117, 14 }, { 225, 29, 0 }, { 226, 30, 0 }, { 227, 31, 0 }, { 228, 32, 0 }, { 229, 33, 0 },
    { 230, 34, 0 }, { 231, 35, 0 }, { 232, 36, 0 }, { 233, 37, 0 }, { 234, 38, 0 }, { 235, 39, 0 },
    { 236, 181, 0 }, { 237, 40, 0 }, { 238, 41, 0 }, { 239, 111, 0 }, { 240, 42, 0 }, { 241, 43, 0 },
    { 242, 44, 0 }, { 243, 45, 0 }, { 244, 46, 0 }, { 245, 117, 0 }, { 246, 47, 0 }, { 247, 48, 0 },
    { 248, 49, 0 }, { 249, 50, 0 }, { 250, 37, 11 }, { 251, 117, 11 }, { 252, 111, 1 }, { 253, 117, 1 },
    { 254, 50, 1 },
};
/* The letters that are not in Latin1 */
static const u8 drawn[][8] = {
    { 0x44, 0x38, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },    /* ˘ */
    { 0x40, 0x40, 0x50, 0x60, 0xC0, 0x40, 0x7C, 0x00 },    /* Ł */
    { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x08, 0x0C },    /* ˛ */
    { 0x30, 0x10, 0x14, 0x18, 0x30, 0x10, 0x38, 0x00 },    /* ł */
    { 0x28, 0x10, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },    /* ˇ */
    { 0x12, 0x24, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },    /* ˝ */
    { 0x38, 0x24, 0x22, 0x72, 0x22, 0x24, 0x38, 0x00 },    /* Đ */
    { 0x04, 0x1E, 0x04, 0x34, 0x4C, 0x44, 0x3C, 0x00 },    /* đ */
    { 0x10, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },    /* ˙ */
    { 0x44, 0xFE, 0x44, 0x7C, 0x44, 0x44, 0x44, 0x00 },    /* Ħ */
    { 0x40, 0xF0, 0x40, 0x58, 0x64, 0x44, 0x44, 0x00 },    /* ħ */
    { 0x00, 0x00, 0x30, 0x10, 0x10, 0x10, 0x38, 0x00 },    /* ı */
    { 0x00, 0x00, 0x48, 0x50, 0x60, 0x50, 0x48, 0x00 },    /* ĸ */
    { 0x7C, 0x10, 0x10, 0x7C, 0x10, 0x10, 0x10, 0x00 },    /* Ŧ */
    { 0x20, 0x20, 0x70, 0x20, 0x70, 0x24, 0x18, 0x00 },    /* ŧ */
    { 0x44, 0x64, 0x54, 0x4C, 0x44, 0x44, 0x04, 0x18 },    /* Ŋ */
    { 0x00, 0x00, 0x58, 0x64, 0x44, 0x44, 0x04, 0x18 },    /* ŋ */
    { 0x10, 0x54, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },    /* ΅ */
    { 0x7C, 0x40, 0x40, 0x40, 0x40, 0x40, 0x40, 0x00 },    /* Γ */
    { 0x10, 0x10, 0x28, 0x28, 0x44, 0x44, 0x7C, 0x00 },    /* Δ */
    { 0x38, 0x44, 0x44, 0x7C, 0x44, 0x44, 0x38, 0x00 },    /* Θ */
    { 0x10, 0x10, 0x28, 0x28, 0x44, 0x44, 0x44, 0x00 },    /* Λ */
    { 0x7C, 0x00, 0x00, 0x38, 0x00, 0x00, 0x7C, 0x00 },    /* Ξ */
    { 0x7C, 0x44, 0x44, 0x44, 0x44, 0x44, 0x44, 0x00 },    /* Π */
    { 0x7C, 0x40, 0x20, 0x10, 0x20, 0x40, 0x7C, 0x00 },    /* Σ */
    { 0x10, 0x38, 0x54, 0x54, 0x54, 0x38, 0x10, 0x00 },    /* Φ */
    { 0x54, 0x54, 0x54, 0x38, 0x10, 0x10, 0x10, 0x00 },    /* Ψ */
    { 0x38, 0x44, 0x44, 0x44, 0x44, 0x28, 0x6C, 0x00 },    /* Ω */
    { 0x00, 0x00, 0x34, 0x48, 0x48, 0x48, 0x34, 0x00 },    /* α */
    { 0x30, 0x48, 0x48, 0x70, 0x48, 0x48, 0x70, 0x40 },    /* β */
    { 0x00, 0x00, 0x44, 0x44, 0x28, 0x28, 0x10, 0x10 },    /* γ */
    { 0x38, 0x20, 0x10, 0x38, 0x44, 0x44, 0x38, 0x00 },    /* δ */
    { 0x00, 0x00, 0x38, 0x40, 0x30, 0x40, 0x38, 0x00 },    /* ε */
    { 0x7C, 0x08, 0x10, 0x20, 0x40, 0x38, 0x04, 0x18 },    /* ζ */
    { 0x00, 0x00, 0x58, 0x64, 0x44, 0x44, 0x04, 0x04 },    /* η */
    { 0x30, 0x48, 0x48, 0x78, 0x48, 0x48, 0x30, 0x00 },    /* θ */
    { 0x00, 0x00, 0x10, 0x10, 0x10, 0x10, 0x08, 0x00 },    /* ι */
    { 0x00, 0x00, 0x48, 0x50, 0x60, 0x50, 0x48, 0x00 },    /* κ */
    { 0x60, 0x10, 0x10, 0x28, 0x28, 0x44, 0x44, 0x00 },    /* λ */
    { 0x00, 0x00, 0x44, 0x44, 0x28, 0x28, 0x10, 0x00 },    /* ν */
    { 0x3C, 0x40, 0x38, 0x40, 0x40, 0x38, 0x04, 0x18 },    /* ξ */
    { 0x00, 0x00, 0x7C, 0x28, 0x28, 0x28, 0x28, 0x00 },    /* π */
    { 0x00, 0x00, 0x38, 0x44, 0x44, 0x78, 0x40, 0x40 },    /* ρ */
    { 0x00, 0x00, 0x3C, 0x40, 0x40, 0x38, 0x04, 0x18 },    /* ς */
    { 0x00, 0x00, 0x3E, 0x48, 0x48, 0x48, 0x30, 0x00 },    /* σ */
    { 0x00, 0x00, 0x7C, 0x10, 0x10, 0x10, 0x08, 0x00 },    /* τ */
    { 0x00, 0x00, 0x58, 0x54, 0x54, 0x38, 0x10, 0x10 },    /* φ */
    { 0x00, 0x00, 0x44, 0x28, 0x10, 0x28, 0x44, 0x44 },    /* χ */
    { 0x00, 0x00, 0x54, 0x54, 0x54, 0x38, 0x10, 0x10 },    /* ψ */
    { 0x00, 0x00, 0x28, 0x44, 0x54, 0x54, 0x28, 0x00 },    /* ω */
};

/* Two rows at the top, or below the letter */
static const u8 accents[][2] = { { 0, 0 },
    { 0x08, 0x10 }, { 0x28, 0x10 }, { 0x44, 0x38 },     /* acute, caron, breve */
    { 0x12, 0x24 }, { 0x10, 0x00 }, { 0x10, 0x28 },     /* double acute, dot, circumflex */
    { 0x34, 0x48 }, { 0x7C, 0x00 }, { 0x20, 0x10 },     /* tilde, macron, grave */
    { 0x38, 0x28 }, { 0x28, 0x00 },                     /* ring, diaeresis */
    { 0x10, 0x30 }, { 0x08, 0x0C },                     /* below: cedilla, ogonek */
    { 0x10, 0x44 } };                                   /* diaeresis with acute */
enum { CARON = 2, BELOW = 12, BELOW_END = 14 };


/* The eight rows of a letter with its accent.  A capital gives up two rows. */
static void compose(u8 *row, u32 base, u32 accent)
{
    const u8 *a = accents[accent];
    int capital = base - 'A' < 26;
    mem_copy(row, base <= COUNT(drawn) ? drawn[base - 1] : FONT + 8 * base, 8);
    if (!accent) return;
    if (accent >= BELOW && accent < BELOW_END) {
        row[7] |= a[1];
        return;
    }
    if (accent == CARON && (base == 'd' || base == 'l' || base == 't' || base == 'L')) {
        row[0] |= 2;                            /* it is at their side */
        row[1] |= 4;
        return;
    }
    if (capital) {
        row[2] = row[0];                        /* rows 0, 1, 3, 5 and 6 stay */
        row[4] = row[3];
        row[3] = row[1];
        row[0] = row[1] = 0;
    } else if (base == 'i' || base == 'j') row[0] = row[1] = 0;
    row[0] |= a[0];
    row[1] |= a[1];
}
/* Characters from to last of an alphabet, with VDU 23 -> 0 if it is not known */
static int define(u32 alphabet, u32 from, u32 last)
{
    static const struct { u8 number, count; const u8 (*list)[3]; } own[] = {
        { 100, 0, 0 }, { 101, 0, 0 }, { 102, COUNT(latin2), latin2 },
        { 103, COUNT(latin3), latin3 }, { 104, COUNT(latin4), latin4 },
        { 107, COUNT(greek), greek } };
    u32 a, c, i;
    u8 row[8];
    for (a = 0; own[a].number != alphabet; a++) if (a == COUNT(own) - 1) return 0;
    for (c = from < 32 ? 32 : from; c <= last && c < 256; c++) {
        if (c - 127 < 33) continue;             /* not in any of them */
        mem_copy(row, FONT + 8 * (alphabet == 100 && c == 96 ? 0xA3 : c), 8);
        for (i = 0; i < own[a].count; i++)
            if (own[a].list[i][0] == c) compose(row, own[a].list[i][1], own[a].list[i][2]);
        os(OS_WriteC, 23, 0, 0, 0);
        os(OS_WriteC, c, 0, 0, 0);
        for (i = 0; i < 8; i++) os(OS_WriteC, row[i], 0, 0, 0);
    }
    return 1;
}

/* ---- the service call ---- */

enum { COUNTRY_CALLED, ALPHABET_CALLED, COUNTRY_NAME, ALPHABET_NAME, ALPHABET_OF, DEFINE, NEW_KEYBOARD };

static int give_name(u32 *r, const char *name)
{
    u32 i;
    for (i = 0; name[i] && i < r[5]; i++) ((char *)r[4])[i] = name[i];
    r[5] = i;
    return 1;
}
static int known(u32 *r)
{
    u32 i;
    switch (r[2]) {
    case COUNTRY_CALLED: case COUNTRY_NAME: case ALPHABET_OF:
        for (i = 0; i < COUNT(countries); i++) {
            if (r[2] == COUNTRY_CALLED) {
                if (!is_word((const char *)r[3], countries[i].name)) continue;
                r[4] = countries[i].number;
                return 1;
            }
            if (countries[i].number != r[3]) continue;
            if (r[2] == COUNTRY_NAME) return give_name(r, countries[i].name);
            if (!countries[i].alphabet) break;
            r[4] = countries[i].alphabet;
            return 1;
        }
        break;
    case ALPHABET_CALLED: case ALPHABET_NAME:
        for (i = 0; i < COUNT(alphabets); i++) {
            if (r[2] == ALPHABET_CALLED) {
                if (!is_word((const char *)r[3], alphabets[i].name)) continue;
                r[4] = alphabets[i].number;
                return 1;
            }
            if (alphabets[i].number == r[3]) return give_name(r, alphabets[i].name);
        }
        break;
    case DEFINE:
        return define(r[3], r[4], r[5]);
    }
    return 0;
}
/* From the module's header, with r0-r8 */
void country_service(u32 *r) { if (r[1] == SERVICE && known(r)) r[1] = 0; }

/* Asks all modules -> 1 if one has the answer, which is r4 or the length r5 */
static int ask(u32 why, u32 r3, u32 *r4, u32 *r5)
{
    u32 r[11] = { 0, SERVICE, why, r3, r4 ? *r4 : 0, r5 ? *r5 : 0 };
    if (swi(OS_ServiceCall, r) || r[1]) return 0;
    if (r4) *r4 = r[4];
    if (r5) *r5 = r[5];
    return 1;
}
static int alphabet_of(u32 country, u32 *alphabet) { return ask(ALPHABET_OF, country, alphabet, 0); }

/* ---- OS_Byte 20, 25, 70 and 71 ---- */

static void set_alphabet(u32 n)
{
    u32 from = 32, last = 255;
    now.alphabet = n;
    ask(DEFINE, n, &from, &last);
}
/* 20: all characters, 25: r1 = 0 the same, 1 to 7: 32 of them */
static void as_before(u32 group)
{
    u32 from = 32 * group, last = from + 31, c, i;
    if (group > 7) return;
    if (!group) from = 32, last = 255;
    for (c = from; c <= last; c++)
        for (i = 0; i < 8; i++) ((u8 *)0x7400)[8 * (c - 32) + i] = FONT[8 * c + i];
    if (now.alphabet != LATIN1) ask(DEFINE, now.alphabet, &from, &last);
}
static void set_keyboard(u32 n)
{
    u32 r[11] = { 0, SERVICE, NEW_KEYBOARD, n, now.alphabet };
    now.keyboard = n;
    swi(OS_ServiceCall, r);
}
/* The one that is configured; that of the keyboard is always the UK. */
static u32 usual(void) { return CMOS[186] ? CMOS[186] : UK; }

static u32 country_byte(u32 n)
{
    u32 was = COUNTRY, alphabet;
    if (n == 127) return was;
    if (!n) n = usual();
    if (!alphabet_of(n, &alphabet)) return 0;
    COUNTRY = n;
    set_alphabet(alphabet);
    set_keyboard(n);
    return was;
}
static u32 alphabet_byte(u32 n)
{
    char name[4];
    u32 to = (u32)name, room = sizeof name, was = n & 128 ? now.keyboard : now.alphabet;
    if ((n & 127) == 127) return was;
    if (n & 128) {
        n = n == 128 ? usual() : n & 127;
        if (!ask(COUNTRY_NAME, n, &to, &room)) return 0;
        set_keyboard(n);
    } else {
        /* a country's number stands for its alphabet, too */
        if (!ask(ALPHABET_NAME, n, &to, &room) && !alphabet_of(n ? n : usual(), &n)) return 0;
        set_alphabet(n);
    }
    return was;
}
void country_reset(void)
{
    now.alphabet = LATIN1;                      /* the console's font has it */
    now.keyboard = COUNTRY = UK;
    if (usual() != UK) country_byte(0);
}
/* What ../bytes.h leaves to C.  r1 and r2 are the results. */
void k_country_byte(swi_frame *f)
{
    u32 a = f->r1 & 0xFF;
    switch (f->r0 & 0xFF) {
    case 20: as_before(0); break;
    case 25: as_before(a); break;
    case 70: f->r1 = country_byte(a); break;
    case 71: f->r1 = alphabet_byte(a); break;
    default: screen_byte(f);                    /* kernel.c */
    }
}

/* ---- commands ---- */

/* The word s to its end, in a buffer, for the service call */
static const char *word(const char *s, char *to)
{
    u32 n = length_of(s);
    if (n > 31) n = 31;
    mem_copy(to, s, n);
    to[n] = 0;
    return to;
}
static int say_called(u32 why, u32 n)
{
    char name[33];
    u32 to = (u32)name, room = 32;
    if (!ask(why, n, &to, &room)) return 0;
    name[room] = 0;
    say_line(name);
    return 1;
}
static void list(const char *title, u32 why)
{
    char name[33];
    u32 i, at = 0;
    say_line(title);
    for (i = 0; i < 127; i++) {
        u32 to = (u32)name, room = 32;
        if (!ask(why, i, &to, &room)) continue;
        name[room] = 0;
        if (at + 11 > 77) { new_line(); at = 0; }
        say_name(name, 11);
        at += 11;
    }
    new_line();
}
/* The number of the country s, or an error */
err country_called(const char *s, u32 *n)
{
    char name[32];
    return ask(COUNTRY_CALLED, (u32)word(s, name), n, 0) ? 0 : problem(0x640, "Unknown country");
}
/* What *Status shows for it */
void say_country(u32 n) { if (!say_called(COUNTRY_NAME, n)) { say_number(n, 0); new_line(); } }

err alphabet_command(const char *s)
{
    char name[32];
    u32 n;
    if (!length_of(s)) return say_called(ALPHABET_NAME, now.alphabet), (err)0;
    word(s, name);
    if (!ask(ALPHABET_CALLED, (u32)name, &n, 0)
        && !(ask(COUNTRY_CALLED, (u32)name, &n, 0) && alphabet_of(n ? n : usual(), &n)))
        return problem(0x641, "Unknown alphabet");
    os(OS_Byte, 71, n, 0, 0);
    return 0;
}
err alphabets_command(void) { return list("Alphabets:", ALPHABET_NAME), (err)0; }
err countries_command(void) { return list("Countries:", COUNTRY_NAME), (err)0; }
err country_command(const char *s)
{
    u32 n;
    err e;
    if (!length_of(s)) return say_country(COUNTRY), (err)0;
    if ((e = country_called(s, &n))) return e;
    os(OS_Byte, 70, n, 0, 0);
    return 0;
}
err keyboard_command(const char *s)
{
    u32 n;
    err e;
    if (!length_of(s)) return say_country(now.keyboard), (err)0;
    if ((e = country_called(s, &n))) return e;
    os(OS_Byte, 71, 128 | n, 0, 0);
    return 0;
}
