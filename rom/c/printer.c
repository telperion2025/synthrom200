/* SPDX-License-Identifier: Apache-2.0
 * printer.c - the printer: its buffer, the parallel port, the kinds of printer
 * that *FX5 chooses from, and the device printer:.
 *
 * Written from the public RISC OS 2 descriptions and the hardware guides only.
 * ../vdu.h sends characters here for VDU 1 and 2 and OS_Byte 3, and ../bytes.h
 * the OS_Byte calls.
 *
 * A character for the parallel port waits in the buffer until the printer has
 * taken the one before: it says so by an interrupt.  If that does not come,
 * the clock looks whether the printer is busy, and goes on if it is not.
 * Those for the serial port wait there, too, and serial.c takes them.
 */
#include "fs.h"

#define STREAMS    BYTE(0x018007D6)             /* OS_Byte 236, */
#define TYPE       BYTE(0x018007DF)             /* 245, */
#define IGNORED    BYTE(0x018007E0)             /* 246 */
#define NO_IGNORE  BYTE(0x018007A0)             /* and 182, bit 7 */
#define HANDLE     WORD(0x01807538)             /* OW_PRINTER */
#define VDU_2      4u                           /* of VD_FLAGS */

#define IRQ_A      BYTE(0x03200010)
#define IRQ_CLEAR  BYTE(0x03200014)
#define IRQ_MASK   BYTE(0x03200018)
enum { IS_BUSY = 1, TAKEN = 4 };                /* of these */
#define DATA       BYTE(0x03350010)
#define LATCH_B    BYTE(0x03350018)             /* as floppy.c has it, and the strobe */
enum { QUIET = 0x08, STROBE = 0x18 };

enum { SIZE = 1024, ROOM = SIZE - 1, PATIENCE = 2 };
enum { SINK, PARALLEL, SERIAL, USER };
static struct {
    u8 *buffer;
    u32 first, count;
    u32 port;                                   /* all of them are for that */
    u32 waiting, sent;                          /* for the last one, since then */
    u32 file_type;                              /* the printer that HANDLE is for */
} P __attribute__((section(".kernel_bss")));

static ERR(no_printer, 0x1C7, "There is no such printer");
static ERR(escape, 0x11, "Escape");
#define GIVEN_UP ((err)1)                       /* by Escape: not an error yet */

void fdc_poll(u32 which);                       /* calls.S: the clock, the keyboard */

/* ---- the parallel port ---- */

/* The next character, if the printer is ready.  With IRQs off. */
static void send(void)
{
    u32 i;
    if (P.waiting && !(IRQ_A & TAKEN) && TICKS - P.sent < PATIENCE) return;
    P.waiting = 0;
    IRQ_CLEAR = TAKEN;
    if (!P.count || P.port == SERIAL) {
        IRQ_MASK &= ~TAKEN;
        return;
    }
    if (IRQ_A & IS_BUSY) return;
    DATA = P.buffer[P.first];
    P.first = (P.first + 1) % SIZE;
    P.count--;
    LATCH_B = STROBE;
    for (i = 10; i--; ) (void)IRQ_A;            /* 5 us or more */
    LATCH_B = QUIET;
    P.waiting = 1;
    P.sent = TICKS;
    IRQ_MASK |= TAKEN;
    if (!P.count) os(0x22, 0, PARALLEL + 2, 0, 0);      /* event: buffer 3 is empty */
}
/* At each tick, and when the printer interrupts */
void k_print_go(void)
{
    if (P.waiting || (P.count && P.port != SERIAL)) send();
}
/* The next character for the serial port, or ~0; take: it is sent now */
u32 k_print_next(u32 take)
{
    u32 c;
    if (!P.count || P.port != SERIAL) return ~0u;
    c = P.buffer[P.first];
    if (take) {
        P.first = (P.first + 1) % SIZE;
        if (!--P.count) os(0x22, 0, 3, 0, 0);
    }
    return c;
}
/* Lets things go on for a moment.  Returns 0 after Escape. */
int k_print_pause(void)
{
    u32 r[11];
    irqs_back(3);                               /* on */
    irqs_off();
    fdc_poll(1);
    fdc_poll(0);
    k_print_go();
    swi(OS_ReadEscapeState, r);
    return !(r[10] & CARRY);
}
/* Until there are no more than that.  Returns 0 after Escape. */
static int wait(u32 most)
{
    while (P.count > most) if (!k_print_pause()) return 0;
    return 1;
}
void k_print_flush(void) { P.count = 0; }

static err insert(u32 port, u32 c)
{
    if (!P.buffer && !(P.buffer = get_room(SIZE))) return fs_no_memory;
    if (!wait(P.port == port ? ROOM - 1 : 0)) return GIVEN_UP;
    P.port = port;
    P.buffer[(P.first + P.count++) % SIZE] = c;
    if (port == SERIAL) k_serial_go(); else send();
    return 0;
}

/* ---- all printers ---- */

static void close_file(void)
{
    u32 r[11] = { 0, HANDLE };
    HANDLE = 0;
    if (r[1]) swi(OS_Find, r);
}
/* The file or device that PrinterType$n names stays open until there is another
 * printer, so that what is printed in parts is all there. */
static err open_file(u32 type)
{
    static const char prefix[] = "PrinterType$";
    char name[16], path[PATH + 1];
    u32 r[11] = { type, (u32)name + sizeof prefix - 1, 4 };
    err e;
    close_file();
    mem_copy(name, prefix, sizeof prefix);
    swi(0xD5, r);                               /* OS_ConvertCardinal1 */
    r[0] = (u32)name;
    r[1] = (u32)path;
    r[2] = PATH;
    r[3] = 0;
    r[4] = 3;
    if (swi(OS_ReadVarVal, r)) return E(no_printer);
    path[r[2]] = 0;
    r[0] = 0x80;
    r[1] = (u32)path;
    if ((e = swi(OS_Find, r))) return e;
    if (!r[0]) return E(no_printer);
    HANDLE = r[0];
    P.file_type = type;
    return 0;
}
static err put(u32 type, u32 c)
{
    oserror kept;
    u32 r[11];
    err e = 0;
    if (type == SINK) return 0;
    if (type == SERIAL && !serial_there()) return serial_none();
    if (type == PARALLEL || type == SERIAL) return insert(type, c);
    if ((!HANDLE || P.file_type != type) && (e = open_file(type))) return e;
    r[0] = c;
    r[1] = HANDLE;
    if ((e = keep(&kept, swi(OS_BPut, r)))) {
        close_file();
        e = keep(ERROR, e);
    }
    return e;
}

/* A character for the screen goes to the printer, too; filter: but not the
 * one to be ignored.  After an error no more of them do. */
err k_print(u32 c, u32 filter)
{
    err e;
    if (filter && !(NO_IGNORE & 0x80) && c == IGNORED) return 0;
    e = put(TYPE, c);
    if (!e || e == GIVEN_UP) return 0;
    STREAMS &= ~8;
    VD_FLAGS &= ~VDU_2;
    return e;
}
/* OS_PrintChar: C set if it was given up */
err k_print_char(swi_frame *f)
{
    err e = put(TYPE, f->r0 & 0xFF);
    f->lr &= ~CARRY;
    if (e != GIVEN_UP) return e;
    f->lr |= CARRY;
    return 0;
}
/* OS_Byte 5: there will be another printer when this one has everything. */
void k_print_type(void)
{
    if (!wait(0)) k_print_flush();
    close_file();
}
/* About buffer n, 1 to 3: how many more it can take, put c there, look at the next one
 * or take it.  Returns ~0 if it is full or empty. */
u32 k_print_buffer(u32 why, u32 c, u32 n)
{
    if (n != 3) return k_serial_buffer(n, why, c);
    if (!why) return ROOM - P.count;
    if (why == 1) {
        if (P.count == ROOM && (TYPE == PARALLEL || TYPE == SERIAL)) return ~0u;
        put(TYPE, c & 0xFF);
        return 0;
    }
    if (!P.count) return ~0u;
    c = P.buffer[P.first];
    if (why == 3) {
        P.first = (P.first + 1) % SIZE;
        P.count--;
    }
    return c;
}

/* ---- the device printer: ---- */

/* What is after # -> its number */
static err special(const char *s, u32 *type)
{
    static const struct { char name[11]; u8 type; } names[] = {
        { "null", SINK }, { "sink", SINK }, { "parallel", PARALLEL }, { "centronics", PARALLEL },
        { "serial", SERIAL }, { "rs423", SERIAL }, { "user", USER } };
    u32 i, j, r[11] = { 10, (u32)s, 0 };
    *type = TYPE;
    if (!s) return 0;
    for (i = 0; i < sizeof names / sizeof names[0]; i++) {
        for (j = 0; s[j] && fold((u8)s[j]) == fold((u8)names[i].name[j]); j++) ;
        if (!s[j] && !names[i].name[j]) {
            *type = names[i].type;
            return 0;
        }
    }
    if (swi(OS_ReadUnsigned, r) || *(char *)r[1] || r[2] > 255) return E(no_printer);
    *type = r[2];
    return 0;
}
static err device_put(u32 type, u32 c)
{
    err e = put(type, c);
    if (e != GIVEN_UP) return e;
    os(OS_Byte, 126, 0, 0, 0);
    return E(escape);
}
/* As a routine of a filing system in a module: from redirect.c */
err printer_call(u32 which, u32 *r)
{
    const u8 *p;
    u32 type;
    err e = 0;
    r[8] = 0;
    switch (which) {
    case OPEN:
        if (!r[0]) { r[1] = 0; return 0; }      /* nothing to read */
        e = special((const char *)r[6], &type);
        r[0] = 1u << 31;                        /* it can be written to */
        r[1] = type + 1;
        r[2] = 0;
        break;
    case PUT:
        return device_put(r[1] - 1, r[0] & 0xFF);
    case ARGS:
        if (r[0] != 7) r[2] = r[3] = 0;
        break;
    case WHOLE:
        if (r[0] == 5) r[0] = 0;                /* there never is a file */
        else if (!r[0] && !(e = special((const char *)r[6], &type)))
            for (p = (const u8 *)r[4]; p < (const u8 *)r[5] && !e; p++) e = device_put(type, *p);
    }
    return e;
}
