/* SPDX-License-Identifier: Apache-2.0
 * pack.c - packs code for the ROM; librarymod.S unpacks it into the module area.
 * build.sh compiles it for the computer it runs on.
 *
 *   pack <linked at BASE> <the same at OTHER> [...] > <packed>
 *
 * The code is a mix of Huffman codes and repeats of what came before (as in
 * LZ77), made for the ARM: there are four codes for the bytes, one for each
 * byte of a word, and repeats that are whole words away are short.  All pieces
 * share the codes.  Before that, the calls (BL and BLNE) of a piece get the address they
 * go to instead of the distance, as more of them are the same then.  That also
 * lets the code be anywhere: the unpacker turns the calls back, and moves
 * words that are addresses in the piece.  Which words are such is only told by
 * their values, so what comes out is compared with a piece linked elsewhere.
 *
 * The result, all words with the low byte first:
 *   for each piece: where its bits start, from here; its size in bytes
 *   for each of the 5 codes: where it starts, from the first of these 5 words
 *   the codes: 16 bytes, how many are 1 to 16 bits long; 16 bytes, how many of
 *   those are repeats; and the values in order, for each length repeats first
 *   the bits, from the top of each word
 * A repeat is a code for its length - 2, instead of a byte, and one of the fifth
 * for how far back it is: 0 to 27 is a number of words - 1, 28 to 62 a number of bytes - 1,
 * and 63 is as far as the last one.  Those numbers are the values 0 to 3, or
 * more: the two top bits of the number, and how many follow (see slot()).
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { PIECES = 16, MOST = 1 << 17, LONGEST = 2048, NEVER = 1 << 30 };
enum { FAR = 4, CODES, REPEAT = 256, VALUES = REPEAT + 64, BITS = 16, UNSEEN = 13 };
enum { BYTES_BACK = 28, SAME = 63, ENOUGH = 200, LOOKS = 1500 };
#define BASE  0x03900000u                       /* LIBRARY of link.ld */
#define OTHER 0x03A00000u

static struct piece { uint8_t *b; uint32_t size; } piece[PIECES];
static int pieces;
static uint32_t often[CODES][VALUES], size_of[CODES][VALUES], code_of[CODES][VALUES];

static void fail(const char *s)
{
    fprintf(stderr, "pack: %s\n", s);
    exit(1);
}
static void *room(size_t n)
{
    void *p = calloc(n, 1);
    if (!p) fail("no memory");
    return p;
}
static uint32_t word(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
static void put_word(uint8_t *p, uint32_t v) { for (int i = 0; i < 4; i++) p[i] = (uint8_t)(v >> 8 * i); }
static struct piece get(const char *name)
{
    struct piece p = { room(MOST), 0 };
    FILE *f = fopen(name, "rb");
    if (!f) fail(name);
    p.size = (uint32_t)fread(p.b, 1, MOST, f);
    fclose(f);
    if (!p.size || p.size & 3 || p.size >= MOST) fail("the size of a piece");
    return p;
}

/* ---- calls and addresses ---- */

static int is_call(uint32_t w) { return w >> 24 == 0xEB || w >> 24 == 0x1B; }     /* BL, BLNE */
static void turn_calls(struct piece p)
{
    for (uint32_t i = 0; i < p.size; i += 4) {
        uint32_t w = word(p.b + i);
        if (is_call(w)) put_word(p.b + i, (w & 0xFF000000) | ((w + (BASE + i + 8) / 4) & 0xFFFFFF));
    }
}
/* What the unpacker does for a piece at OTHER */
static uint32_t turned_back(struct piece p, uint32_t i)
{
    uint32_t w = word(p.b + i), by = OTHER - BASE, to = w & 0xFFFFFF;
    if (w - BASE < p.size) return w + by;
    if (!is_call(w)) return w;
    if (to - BASE / 4 < p.size / 4) to += by / 4;
    return (w & 0xFF000000) | ((to - (OTHER + i + 8) / 4) & 0xFFFFFF);
}
static void check(struct piece p, struct piece there, const char *name)
{
    if (p.size != there.size) fail("a piece has another size elsewhere");
    for (uint32_t i = 0; i < p.size; i += 4)
        if (turned_back(p, i) != word(there.b + i)) {
            fprintf(stderr, "pack: %s: the word at %X cannot move: %08X, not %08X\n", name, i,
                    turned_back(p, i), word(there.b + i));
            exit(1);
        }
}

/* ---- the codes ---- */

static int slot(uint32_t v, uint32_t *more)     /* v -> its value, and how many bits follow */
{
    int top = 1;
    *more = 0;
    if (v < 4) return (int)v;
    while (v >> top > 1) top++;
    *more = (uint32_t)top - 1;
    return 2 * top + (int)(v >> (top - 1) & 1);
}
static int far_slot(uint32_t back, uint32_t last, uint32_t *more, uint32_t *v)
{
    int s;
    *more = *v = 0;
    if (back == last) return SAME;
    *v = back & 3 ? back - 1 : back / 4 - 1;
    s = slot(*v, more);
    if (back & 3) s += BYTES_BACK;
    else if (s >= BYTES_BACK) fail("a repeat of words is too far back");
    if (s >= SAME) fail("a repeat is too far back");
    return s;
}
/* Huffman's: often[] -> size_of[], none longer than BITS */
static void make_code(int c)
{
    uint32_t n[2 * VALUES], count, scale = 1;
    int up[2 * VALUES], nodes, longest;
    do {
        nodes = VALUES;
        count = 0;
        for (int i = 0; i < VALUES; i++) {
            n[i] = often[c][i] ? often[c][i] / scale + 1 : 0;
            count += n[i] != 0;
            up[i] = -1;
        }
        while (count-- > 1) {
            int a = -1, b = -1;                 /* the two least */
            for (int i = 0; i < nodes; i++) {
                if (!n[i] || up[i] >= 0) continue;
                if (a < 0 || n[i] < n[a]) { b = a; a = i; }
                else if (b < 0 || n[i] < n[b]) b = i;
            }
            up[a] = up[b] = nodes;
            up[nodes] = -1;
            n[nodes++] = n[a] + n[b];
        }
        longest = 0;
        for (int i = 0; i < VALUES; i++) {
            int bits = 0;
            for (int j = i; up[j] >= 0; j = up[j]) bits++;
            size_of[c][i] = often[c][i] ? (uint32_t)(bits ? bits : 1) : 0;
            if (bits > longest) longest = bits;
        }
        scale *= 2;
    } while (longest > BITS);
}
static uint32_t unseen = UNSEEN;                /* what a value without a code costs */
static uint32_t cost(int c, int v) { return size_of[c][v] ? size_of[c][v] : unseen; }

/* ---- the bits ---- */

static uint8_t bits[4 * MOST];
static uint32_t filled;
static void put_bits(uint32_t v, uint32_t n)
{
    while (n--) {
        if (filled >= 8 * (sizeof bits - 4)) fail("too much");
        if (v >> n & 1) bits[(filled >> 3) ^ 3] |= (uint8_t)(0x80 >> (filled & 7));
        filled++;
    }
}

/* ---- a piece: the way through it that takes the fewest bits ---- */

static struct step { uint32_t bits, length, back, last; } *step;    /* to here; back 0: a byte */
static void try_repeat(const struct piece *p, uint32_t i, uint32_t back, uint32_t *best)
{
    uint32_t n = 0, more, v, far;
    while (i + n < p->size && n < LONGEST && p->b[i + n] == p->b[i + n - back]) n++;
    if (n < 2) return;
    far = step[i].bits + cost(FAR, far_slot(back, step[i].last, &more, &v));
    far += more;
    for (uint32_t k = 2; k <= n; k++) {
        if (k > 64 && k < n) k = n;
        uint32_t all = far + cost(i & 3, REPEAT + slot(k - 2, &more));
        all += more;
        if (all < step[i + k].bits) step[i + k] = (struct step){ all, k, back, back };
    }
    if (n > *best) *best = n;
}
static void find_way(const struct piece *p)
{
    int *head = room(65536 * sizeof *head), *before = room(p->size * sizeof *before);
    for (uint32_t i = 0; i < 65536; i++) head[i] = -1;
    for (uint32_t i = 1; i <= p->size; i++) step[i].bits = NEVER;
    step[0] = (struct step){ 0, 0, 0, 0 };
    for (uint32_t i = 0; i < p->size; i++) {
        uint32_t all = step[i].bits + cost(i & 3, p->b[i]), best = 0;
        int two, looks = 0;
        if (all < step[i + 1].bits) step[i + 1] = (struct step){ all, 1, 0, step[i].last };
        if (i + 1 == p->size) break;
        if (step[i].last) try_repeat(p, i, step[i].last, &best);
        two = p->b[i] | p->b[i + 1] << 8;
        for (int j = head[two]; j >= 0 && best < ENOUGH && looks < LOOKS; j = before[j], looks++)
            try_repeat(p, i, i - (uint32_t)j, &best);
        before[i] = head[two];
        head[two] = (int)i;
    }
    free(head);
    free(before);
}
/* Counts what is on the way, or writes it */
static void take_way(const struct piece *p, int write)
{
    uint32_t *stop = room((p->size + 1) * sizeof *stop), n = 0, i;
    for (i = p->size; i; i -= step[i].length) stop[n++] = i;
    for (i = 0; n--; i = stop[n]) {
        const struct step *s = &step[stop[n]];
        uint32_t more, v = s->length - 2;
        int c = i & 3, k = s->back ? REPEAT + slot(v, &more) : p->b[i];
        if (write) put_bits(code_of[c][k], size_of[c][k]);
        else often[c][k]++;
        if (!s->back) continue;
        if (write) put_bits(v & ((1u << more) - 1), more);
        k = far_slot(s->back, step[i].last, &more, &v);
        if (write) {
            put_bits(code_of[FAR][k], size_of[FAR][k]);
            put_bits(v & ((1u << more) - 1), more);
        } else often[FAR][k]++;
    }
    free(stop);
}

int main(int argc, char **argv)
{
    static uint8_t out[4 * MOST];
    uint32_t at, first;
    if (argc < 3 || !(argc & 1) || argc / 2 > PIECES) fail("which files?");
    step = room((MOST + 1) * sizeof *step);
    for (int i = 1; i < argc; i += 2) {
        struct piece p = get(argv[i]);
        turn_calls(p);
        check(p, get(argv[i + 1]), argv[i]);
        piece[pieces++] = p;
    }
    for (int c = 0; c < CODES; c++) for (int i = 0; i < VALUES; i++) size_of[c][i] = i < REPEAT && c < FAR ? 8 : 5;
    for (int round = 0; round < 8; round++) {
        memset(often, 0, sizeof often);
        for (int i = 0; i < pieces; i++) {
            find_way(&piece[i]);
            take_way(&piece[i], 0);
        }
        for (int c = 0; c < CODES; c++) make_code(c);
    }

    first = 8 * (uint32_t)pieces;
    at = first + 4 * CODES;
    for (int c = 0; c < CODES; c++) {
        uint32_t code = 0, values = at + 2 * BITS;
        put_word(out + first + 4 * c, at - first);
        for (uint32_t n = 1; n <= BITS; n++, code <<= 1) {
            uint32_t from = values;
            for (int i = REPEAT; i < VALUES; i++)
                if (size_of[c][i] == n) { out[values++] = (uint8_t)i; code_of[c][i] = code++; }
            out[at + BITS + n - 1] = (uint8_t)(values - from);
            for (int i = 0; i < REPEAT; i++)
                if (size_of[c][i] == n) { out[values++] = (uint8_t)i; code_of[c][i] = code++; }
            if (values - from > 255) fail("too many values of one length");
            out[at + n - 1] = (uint8_t)(values - from);
        }
        at = values;
    }
    at = (at + 3) & ~3u;
    unseen = NEVER / MOST;                      /* the last way of all has values with a code */
    for (int i = 0; i < pieces; i++) {
        find_way(&piece[i]);
        filled = 0;
        memset(bits, 0, sizeof bits);
        memset(often, 0, sizeof often);
        take_way(&piece[i], 0);
        for (int c = 0; c < CODES; c++)
            for (int k = 0; k < VALUES; k++) if (often[c][k] && !size_of[c][k]) fail("a value without a code");
        take_way(&piece[i], 1);
        put_word(out + 8 * i, at);
        put_word(out + 8 * i + 4, piece[i].size);
        filled = (filled + 31) / 32 * 4;
        if (at + filled > sizeof out) fail("too much");
        memcpy(out + at, bits, filled);
        fprintf(stderr, "%s: %u -> %u bytes\n", argv[1 + 2 * i], piece[i].size, filled);
        at += filled;
    }
    fprintf(stderr, "packed, with the codes: %u bytes\n", at);
    if (fwrite(out, 1, at, stdout) != at || fflush(stdout)) fail("cannot write");
    return 0;
}
