/* SPDX-License-Identifier: Apache-2.0
 * testcard.c - an expansion card for Arculator, for the tests of the ROM.
 *
 * scripts/arculator-test.sh compiles it against Arculator's podule_api.h and
 * puts it with the other podules of the copy the tests build.  In a slot it is
 * called "testcard", and "rom" says which file is in its ROM.
 *
 * In each word of the card's space there is a byte:
 *   &0000-&1FFF  2K of the ROM (128K) or RAM (32K, after it): the page in the latch
 *   &2000        reads 1 while it asks for an interrupt; a write of n asks for one
 *                in n ms, and of 0 stops asking
 *   &3000        writing: the latch.  It is 0 after a reset.
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include "podule_api.h"

enum { PAGE = 0x800, ROM = 0x20000, ALL = 0x28000 };
typedef struct { uint8_t memory[ALL], latch, asks, due; } card;
static const podule_callbacks_t *calls;

static uint8_t *at(card *c, uint32_t addr)
{
    return c->memory + (c->latch * PAGE + (addr >> 2 & (PAGE - 1))) % ALL;
}
static uint8_t read_b(podule_t *p, podule_io_type type, uint32_t addr)
{
    card *c = p->p;
    if (type != PODULE_IO_TYPE_IOC) return 0xFF;
    addr &= 0x3FFF;
    return addr < 0x2000 ? *at(c, addr) : addr < 0x3000 ? c->asks : 0xFF;
}
static void write_b(podule_t *p, podule_io_type type, uint32_t addr, uint8_t v)
{
    card *c = p->p;
    if (type != PODULE_IO_TYPE_IOC) return;
    addr &= 0x3FFF;
    if (addr >= 0x3000) c->latch = v;
    else if (addr >= 0x2000) {
        c->asks = 0;
        calls->set_irq(p, 0);
        c->due = v;
        if (v) calls->set_timer_delay_us(p, v * 1000);
    } else if (at(c, addr) >= c->memory + ROM) *at(c, addr) = v;
}
static int run(podule_t *p, int us)
{
    card *c = p->p;
    (void)us;
    if (!c->due) return 0;                      /* Arculator calls it at the start */
    c->due = 0;
    c->asks = 1;
    calls->set_irq(p, 1);
    return 0;
}
static void reset(podule_t *p)
{
    card *c = p->p;
    c->latch = c->asks = c->due = 0;
}
static int start(podule_t *p)
{
    const char *name = calls->config_get_string(p, "rom", "");
    FILE *f = fopen(name, "rb");
    card *c = calloc(1, sizeof *c);
    size_t n;
    if (!f || !c) return 1;
    n = fread(c->memory, 1, ROM, f);
    fclose(f);
    p->p = c;
    return !n;
}
static void end(podule_t *p) { free(p->p); }

static const podule_header_t header = {
    .version = PODULE_API_VERSION, .short_name = "testcard", .name = "Test card of synthrom200",
    .functions = { .init = start, .close = end, .read_b = read_b, .write_b = write_b,
                   .reset = reset, .run = run }
};
const podule_header_t *podule_probe(const podule_callbacks_t *callbacks, char *path)
{
    (void)path;
    calls = callbacks;
    return &header;
}
