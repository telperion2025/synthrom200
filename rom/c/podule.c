/* SPDX-License-Identifier: Apache-2.0
 * podule.c - expansion cards: what is in the four slots, the SWIs and commands
 * of the module Podule, the modules that cards carry, and their interrupts.
 *
 * Written from the public RISC OS 2 descriptions only.  A card shows a byte in
 * each word of its 16K.  At the start is its identity and, after 16 bytes, a list
 * of chunks.  An extension ROM is the same without the interrupts, with 64K of
 * bytes and "ExtnROM0" as its last ones.  One of the chunks can be a loader: code that reaches the rest of its
 * memory, the code space, which starts with more of that list.
 *
 * The Econet card of ../../econet has no code: its modules are packed in this ROM
 * (librarymod.S), and here they are as if they were at the end of its list.
 */
#include "kernel.h"
#include "command.h"
#include "hooks.h"
#include "podule.h"
#include "library.h"

enum { CARDS = 4, CLAIMS = 12, SPACE = 0x1000, TITLE = 4 };
enum { EXTENSION = CARDS };                     /* a ROM like a card, at the end of the memory map */
enum { LOADER = 0x80, MODULE = 0x81, DESCRIPTION = 0xF5 };
enum { DIRECTORY = 1, POINTERS = 2 };           /* bits of byte 1 of the identity */
#define BASE(slot)  ((slot) == EXTENSION ? 0x03FC0003 : 0x033C0000u + ((slot) << 14))   /* synchronous cycles */
#define ROOM(slot)  ((slot) == EXTENSION ? 0x10000u : SPACE)    /* its bytes */
#define COMBINED(slot) (BASE(slot) | (112 + 4 * (slot)))        /* and its CMOS memory */
#define UNPLUGGED(slot) (177 + (slot))          /* a bit for each module */
#define CMOS        ((u8 *)0xD00)
#define DEVICES     WORD(0x01807D38)            /* IQ_DEVICES of ../irq.h */
#define IOC_MASK    BYTE(0x03200028)
#define MODULES_AT  0x01800000u

ROM_ERROR(bad_slot, 0x500, "Bad podule number");
ROM_ERROR(no_card, 0x502, "No installed podule");
ROM_ERROR(not_extended, 0x503, "Podule identity is not extended");
ROM_ERROR(not_acorn, 0x504, "Podule is not 'Acorn'");
ROM_ERROR(no_loader, 0x505, "No loader to call");
const struct { u32 n; char t[24]; } loader_error = { 0x506, "Unknown error in loader" };
ROM_ERROR(bad_chunk, 0x507, "Bad chunk number");
ROM_ERROR(out_of_range, 0x581, "Address out of range for podule");
ROM_ERROR(no_memory, 0x101, "No room in module area");

static struct cards {                           /* in the module area, or 0 */
    struct { u32 *loader, private, moved; } card[CARDS + 1];    /* moved: reset it first */
    struct claim { u32 device, routine, private, at, mask; } claims[CLAIMS];    /* latest last */
    u32 count;
    u32 *code, from;                            /* a module that is being added */
    char name[48];
} *W __attribute__((section(".kernel_bss")));
typedef struct { u32 type, size, at, in_code; } chunk;
enum { IN_CODE = 1, IN_ROM_PACKED };            /* chunk.in_code; at = its number in library.h */
static const char packed_names[][12] = { "Econet", "NetFS", "NetPrint", "NetStatus", "NetFiler" };

static err room(void)
{
    if (W) return 0;
    if (!(W = get_room(sizeof *W))) return no_memory;
    mem_set(W, 0, sizeof *W);
    return 0;
}

/* ---- reading a card ---- */

/* r3 of a SWI: a slot, or an address of the card */
static err which(u32 given, u32 *slot)
{
    u32 at = given & 0x03FF0000;
    if (given == ~1u) { *slot = EXTENSION; return 0; }
    *slot = given < CARDS ? given : given >> 14 & 3;
    if (given < CARDS || (at & ~0x00180000u) == 0x03240000 || at == 0x03000000) return 0;
    return bad_slot;
}
static u32 raw(u32 slot, u32 at) { return BYTE(BASE(slot) + 4 * at); }
/* The loader of a card, with r[0-2].  entry: 0 read, 4 write, 8 reset, 12 any */
static err enter_loader(u32 slot, u32 entry, u32 *r)
{
    if (!W || !W->card[slot].loader) return no_loader;
    W->card[slot].moved = entry != 8;
    return loader_enter((u32)W->card[slot].loader + entry, r, COMBINED(slot), &W->card[slot].private);
}
/* The start of the card can be read again. */
static err settle(u32 slot)
{
    u32 r[3] = { 0, 0, 0 };
    return W && W->card[slot].loader && W->card[slot].moved ? enter_loader(slot, 8, r) : 0;
}
static err identity(u32 slot, u32 *id)
{
    err e = settle(slot);
    u32 i;
    if (slot == EXTENSION)
        for (i = 0; i < 8; i++)
            if (raw(slot, ROOM(slot) - 8 + i) != (u8)"ExtnROM0"[i]) return no_card;
    *id = raw(slot, 0);
    return e;
}
static err code_bytes(u32 slot, u32 entry, u32 at, u32 n, u8 *p)
{
    err e = 0;
    u32 r[3];
    for (; n && !e; n--, at++, p++) {
        r[0] = *p;
        r[1] = at;
        r[2] = 0;
        e = enter_loader(slot, entry, r);
        if (!entry && !e) *p = r[0];
    }
    return e;
}
static err fetch(u32 slot, u32 in_code, u32 at, u32 n, void *to)
{
    u8 *p = to;
    err e;
    if (in_code == IN_ROM_PACKED) { unpack(at, to); return 0; }
    if (in_code) return code_bytes(slot, 0, at, n, p);
    if (at > ROOM(slot) || n > ROOM(slot) - at) return out_of_range;
    if ((e = settle(slot))) return e;
    while (n--) *p++ = raw(slot, at++);
    return 0;
}
/* Is there a card with an extended identity?  *has = byte 1 of it */
static err extended(u32 slot, u32 *has)
{
    u32 id;
    err e = identity(slot, &id);
    if (e) return e;
    *has = raw(slot, 1);
    return id & 2 ? no_card : id & 0x78 ? not_extended : id & 0x80 ? not_acorn : 0;
}
/* Chunk n of a card; its type is 0 if there are not that many. */
static err find_chunk(u32 slot, u32 n, chunk *c)
{
    u32 has, at = 16, entry[2];
    err e = extended(slot, &has);
    c->type = c->in_code = 0;
    if (e || !(has & DIRECTORY)) return e;
    for (;;) {
        if (!c->in_code && at > ROOM(slot) - 8) break;
        if ((e = fetch(slot, c->in_code, at, 1, entry))) return e;
        if (*(u8 *)entry) {
            at += 8;
            if (n--) continue;
            if ((e = fetch(slot, c->in_code, at - 8, 8, entry))) return e;
            c->type = entry[0] & 0xFF;
            c->size = entry[0] >> 8;
            c->at = entry[1];
            break;
        }
        if (c->in_code || !W || !W->card[slot].loader) break;
        c->in_code = IN_CODE;
        at = 0;
    }
    if (!c->type && !c->in_code && n < PACKED_END - PACKED_NET && raw(slot, 3) == 0x45 && raw(slot, 4) == 0x4E
        && raw(slot, 5) == 0x59 && raw(slot, 6) == 0x53) {      /* identity() has made them readable */
        c->type = MODULE;
        c->in_code = IN_ROM_PACKED;
        c->at = PACKED_NET + n;
        c->size = packed_size(c->at);
    }
    return 0;
}
/* The same, and a loader is loaded. */
static err enumerate(u32 slot, u32 n, chunk *c)
{
    err e = find_chunk(slot, n, c);
    u32 *code;
    if (e || c->type != LOADER || c->in_code || (W && W->card[slot].loader)) return e;
    if ((e = room())) return e;
    if (!(code = get_room(c->size + 4))) return no_memory;
    if ((e = fetch(slot, 0, c->at, c->size, code))) give_back(code);
    else W->card[slot].loader = code;
    return e;
}
static err say_text(u32 slot, chunk *c)
{
    u32 i;
    u8 b = 0;
    err e = 0;
    for (i = 0; i < c->size && !(e = fetch(slot, c->in_code, c->at + i, 1, &b)) && b; i++)
        os(OS_WriteC, b, 0, 0, 0);
    return e;
}

/* ---- the modules of cards ---- */

/* A text of a module, a word of its header -> W->name */
static err module_text(u32 slot, chunk *c, u32 word)
{
    u32 at = 0, i;
    err e = room();
    if (e) return e;
    W->name[0] = 0;
    if (c->in_code == IN_ROM_PACKED) {
        const char *s = packed_names[c->at - PACKED_NET];
        at = str_len(s) + 1;
        mem_copy(W->name, s, at);
        if (word != TITLE) mem_copy(W->name + at - 1, "\t1.00 (30 Dec 2026)", 20);
        return 0;
    }
    if (c->size < 32 || (e = fetch(slot, c->in_code, c->at + 4 * word, 4, &at))) return e;
    for (i = 0; at && at + i < c->size && i < sizeof W->name - 1; i++) {
        if ((e = fetch(slot, c->in_code, c->at + at + i, 1, W->name + i))) return e;
        if ((u8)W->name[i] < ' ' && W->name[i] != '\t') break;
    }
    W->name[i] = 0;
    return 0;
}
static int plugged_out(u32 slot, u32 n) { return n < 8 && CMOS[UNPLUGGED(slot)] >> n & 1; }
/* Module n of a card -> its state, as OS_Module 19 has it, W->name and *at = the
 * number of its chunk; NO_MODULE after the last */
u32 card_module(u32 slot, u32 n, u32 *at)
{
    chunk c;
    module *m;
    u32 i, k = 0;
    if (slot > EXTENSION) return NO_MODULE;
    for (i = 0; !enumerate(slot, i, &c) && c.type; i++) {
        if (c.type != MODULE || k++ != n) continue;
        if (module_text(slot, &c, TITLE)) break;
        *at = i;
        if (plugged_out(slot, n)) return ~0u;
        for (m = LOADED; m; m = m->next)
            if (m->card == BASE(slot) && is_word(W->name, (char *)m->base + m->base[TITLE])) return 1;
        return 0;
    }
    return NO_MODULE;
}
const char *card_module_name(void) { return W->name; }
/* Its help text -> W->name */
const char *card_module_help(u32 slot, u32 at)
{
    chunk c;
    if (find_chunk(slot, at, &c) || module_text(slot, &c, TITLE + 1)) return "";
    return W->name;
}
/* The module called s -> 1, its slot and number */
int card_module_called(const char *s, u32 *slot, u32 *n)
{
    u32 at;
    for (*slot = 0; *slot <= EXTENSION; ++*slot)
        for (*n = 0; card_module(*slot, *n, &at) != NO_MODULE; ++*n)
            if (is_word(s, W->name)) return 1;
    return 0;
}
void card_module_plug(u32 slot, u32 n, u32 out)
{
    u32 at = UNPLUGGED(slot), bit = 1u << n;
    if (n < 8) os(OS_Byte, 162, at, (CMOS[at] & ~bit) | (out ? bit : 0), 0);
}
/* Its code, in memory.  The kernel adds it to the list next, and asks
 * k_card_of where it came from. */
static err load_module(u32 slot, u32 at, u32 **code)
{
    chunk c;
    err e = enumerate(slot, at, &c);
    u32 r[11] = { 6, 0, 0, 0 };
    if (e || (e = room())) return e;
    if (c.type != MODULE || c.size < 32) return bad_chunk;
    r[3] = c.size;
    if ((e = swi(OS_Module, r))) return e;
    if ((e = fetch(slot, c.in_code, c.at, c.size, (void *)r[2]))) {
        r[0] = 7;
        swi(OS_Module, r);
        return e;
    }
    W->code = *code = (u32 *)r[2];
    W->from = BASE(slot);
    return 0;
}
/* OS_Module 17: r2 = chunk, r3 = card -> an error, or the code in the high word */
unsigned long long k_card_module(swi_frame *f)
{
    u32 slot, *code = 0;
    err e = which(f->r3, &slot);
    if (!e) e = load_module(slot, f->r2, &code);
    return (unsigned long long)(u32)code << 32 | (u32)e;
}
/* For *RMReInit: module n of a card, or 0 */
u32 card_module_load(u32 slot, u32 n)
{
    u32 at, *code = 0;
    if (card_module(slot, n, &at) == NO_MODULE || load_module(slot, at, &code)) return 0;
    return (u32)code;
}
/* The card that the module at code is from, or 0 */
u32 k_card_of(u32 *code)
{
    if (!W || !code || W->code != code) return 0;
    W->code = 0;
    return W->from;
}

/* Before a reset without the switch, which does not reach the cards: their
 * identities have to be there after it. */
void k_card_settle(void)
{
    u32 slot, r[3];
    for (slot = 0; slot < CARDS; slot++) enter_loader(slot, 8, r);
}
/* After any reset the loaders are read again, and after a hard one the modules
 * start. */
void podules_reset(u32 hard)
{
    chunk c;
    u32 slot, i, n;
    err e;
    W = 0;                                      /* the reset freed it */
    DEVICES &= ~(1u << 8 | 1u << 13);
    for (slot = 0; slot <= EXTENSION; slot++) {
        n = 0;
        for (i = 0; !enumerate(slot, i, &c) && c.type; i++) {
            u32 r[11] = { 17, (u32)"", i, slot == EXTENSION ? ~1u : slot };
            if (c.type != MODULE || plugged_out(slot, n++) || !hard) continue;
            if ((e = swi(OS_Module, r))) say_line(e->text);
        }
    }
}

/* ---- SWIs ---- */

err podule_swi(u32 *r, u32 n)
{
    ROM_ERROR(unknown, 0x1E6, "Unknown Podule operation");
    u32 slot, has, i;
    u8 *p = (u8 *)r[2];
    chunk c;
    err e;
    if (n > 9) return unknown;
    if ((e = which(r[3], &slot))) return e;
    switch (n) {
    case 0:                                     /* ReadID */
        return identity(slot, r);
    case 1:                                     /* ReadHeader */
        if ((e = extended(slot, &has))) return e;
        return fetch(slot, 0, 0, has & POINTERS ? 16 : 8, p);
    case 2:                                     /* EnumerateChunks */
        if ((e = enumerate(slot, r[0], &c))) return e;
        if (!c.type) { r[0] = 0; return 0; }
        if (c.type == MODULE) {
            if ((e = module_text(slot, &c, TITLE))) return e;
            r[4] = (u32)W->name;
        }
        r[0]++;
        r[1] = c.size;
        r[2] = c.type;
        return 0;
    case 3:                                     /* ReadChunk */
        if ((e = find_chunk(slot, r[0], &c))) return e;
        return c.type ? fetch(slot, c.in_code, c.at, c.size, p) : bad_chunk;
    case 4:                                     /* ReadBytes, WriteBytes */
    case 5:
        if (!W || !W->card[slot].loader) return no_loader;
        return code_bytes(slot, 4 * (n - 4), r[0], r[1], p);
    case 6:                                     /* CallLoader */
        return enter_loader(slot, 12, r);
    case 7:                                     /* RawRead, RawWrite */
    case 8:
        if (r[0] > ROOM(slot) || r[1] > ROOM(slot) - r[0]) return out_of_range;
        for (i = 0; i < r[1]; i++) {
            if (n == 7) p[i] = raw(slot, r[0] + i);
            else BYTE(BASE(slot) + 4 * (r[0] + i)) = p[i];
        }
        if (n == 8 && W) W->card[slot].moved = 1;       /* it could be the latch */
        return 0;
    }
    r[3] = COMBINED(slot);                      /* HardwareAddress */
    return 0;
}

/* ---- commands ---- */

err podules_command(void)
{
    u32 slot, id, i;
    u8 h[8];
    chunk c;
    err e;
    for (slot = 0; slot < CARDS; slot++) {
        say("Podule ");
        say_number(slot, 0);
        say(": ");
        if ((e = identity(slot, &id))) return e;
        if (id & 2) say("No installed podule");
        else if (id & 0x78) { say("Simple podule &"); say_hex(id >> 3 & 15, 1); }
        else {
            c.type = 0;
            for (i = 0; !enumerate(slot, i, &c) && c.type && c.type != DESCRIPTION; i++) ;
            if (c.type == DESCRIPTION) e = say_text(slot, &c);
            else if (!(e = fetch(slot, 0, 0, 8, h))) {
                say("Podule type &"); say_hex(h[3] | h[4] << 8, 4);
                say(" of manufacturer &"); say_hex(h[5] | h[6] << 8, 4);
            }
        }
        new_line();
        if (e) return e;
    }
    return 0;
}

enum { PIECE = 256 };
static err transfer(const char *s, u32 save)
{
    char name[PIECE];
    u8 b[PIECE];
    u32 slot, size = ~0u, at = 0, n, r[11], file[11];
    err e, end;
    if (!number_at(&s, &slot, ~0u)) goto bad;
    if (slot >= CARDS) return bad_slot;
    n = length_of(s);
    if (!n || n >= sizeof name) goto bad;
    mem_copy(name, s, n);
    name[n] = 0;
    s = skip(s + n);
    if (save && !number_at(&s, &size, ~0u)) goto bad;
    if (length_of(s) && (!number_at(&s, &at, ~0u) || length_of(s))) goto bad;
    n = raw(slot, 0);
    if (n & 2) return no_card;
    if (!W || !W->card[slot].loader) return no_loader;
    file[0] = save ? 0x8F : 0x4F;               /* an error if it is not there */
    file[1] = (u32)name;
    if ((e = swi(OS_Find, file))) return e;
    while (size && !e) {
        n = size < PIECE ? size : PIECE;
        if (save && (e = code_bytes(slot, 0, at, n, b))) break;
        r[0] = save ? 2 : 4;
        r[1] = file[0];
        r[2] = (u32)b;
        r[3] = n;
        if ((e = swi(OS_GBPB, r))) break;
        if (!save) {
            n -= r[3];
            if (!n) break;
            e = code_bytes(slot, 4, at, n, b);
        }
        at += n;
        size -= n;
    }
    if (e) e = problem(e->number, e->text);     /* closing may forget it */
    r[0] = 0;
    r[1] = file[0];
    end = swi(OS_Find, r);
    return e ? e : end;
bad:
    return wrong_use(save ? "Syntax: *PoduleSave <expansion card number> <filename> <size> [<offset>]"
                          : "Syntax: *PoduleLoad <expansion card number> <filename> [<offset>]");
}
err poduleload_command(const char *s) { return transfer(s, 0); }
err podulesave_command(const char *s) { return transfer(s, 1); }

/* ---- interrupts ---- */

static void drop(u32 i)
{
    W->count--;
    mem_copy(W->claims + i, W->claims + i + 1, (W->count - i) * sizeof *W->claims);
}
/* OS_ClaimDeviceVector and OS_ReleaseDeviceVector for devices 8 and 13: r0-r2 as
 * for the others, r3 = where its interrupt shows and r4 = the bits there */
err k_card_claim(swi_frame *f)
{
    ROM_ERROR(not_claimed, 0x1A1, "Bad vector release");
    struct claim new = { f->r0 & 15, f->r1, f->r2, f->r3, f->r4 };
    int release = (f->number & 0xFF) == 0x4C;
    u32 i;
    err e;
    if (!release && (e = room())) return e;
    for (i = W ? W->count : 0; i--; ) {
        if (mem_cmp(W->claims + i, &new, sizeof new)) continue;
        drop(i);
        if (release) return 0;
    }
    if (release) return not_claimed;
    if (W->count == CLAIMS) return no_memory;
    W->claims[W->count++] = new;
    DEVICES |= 1u << new.device;
    return 0;
}
/* From the interrupt */
void k_card_irq(u32 device)
{
    u32 i, r[11];
    for (i = W ? W->count : 0; i--; ) {
        struct claim *c = W->claims + i;
        if (c->device != device || !(BYTE(c->at) & c->mask)) continue;
        card_interrupt(c->routine, c->private);
        return;
    }
    mem_set(r, 0, sizeof r);
    if (!vector(2, r)) IOC_MASK = IOC_MASK & ~(1u << (device - 8));     /* nobody wants it */
}
/* A program has ended: its routines go, those of modules stay. */
void k_card_drop(void)
{
    u32 i;
    for (i = W ? W->count : 0; i--; ) if (W->claims[i].routine < MODULES_AT) drop(i);
}
