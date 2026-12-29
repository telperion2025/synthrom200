/* SPDX-License-Identifier: Apache-2.0
 * sound.c - the sound system: SoundDMA, SoundChannels and SoundScheduler.
 *
 * Written from the RISC OS Programmer's Reference Manuals' chapter on sound
 * and the data sheets of the VIDC and the MEMC only.
 *
 * Two buffers take turns: the MEMC plays one and asks, with bit 1 of the
 * IOC's IRQ B, for the next when it starts.  k_sound then dispatches what the
 * scheduler has queued, and has each channel's voice fill its part of the
 * other buffer.  Interrupts are off meanwhile, unless a voice allows them.
 */
#include "sound.h"

typedef const oserror *err;
#define IOC(off)    BYTE(0x03200000 + (off))
#define MEMC_BITS   WORD(0x114)                 /* what its control register holds */
#define SOUND_DMA   0x800u
#define SOUND_IRQ   2u
#define SPEAKER     WORD(0x01807F00)            /* bits for the IOC: IQ_SPEAKER */

typedef struct { u32 time, swi, r0, r1; } event;
static struct {
    u32 channels, length, period, handler, scheduler;
    u32 physical, next, on, changed;
    signed char stereo[CHANNELS];
    u32 volume, tuning;
    struct { const u8 *code; const char *name; } voice[VOICES];
    /* Times are in beats * 4096. */
    u32 tempo, bar, now, bar_start, ticks, last;
    u32 count;                                  /* in QUEUE, which is sorted */
} S __attribute__((section(".kernel_bss")));
/* The stack pointer of IRQ mode, while sound_enter needs it. */
u32 sound_stack __attribute__((section(".kernel_bss")));

/* What the private word of SoundDMA points to.  Programs that show the music
 * look at two things in it: [3] = the buffer, and the last byte of [4] = log2
 * of the channels. */
u32 sound_dma[5] __attribute__((section(".kernel_bss")));

static void channels_fill(u32 *r);
static const u32 own_handler[4] = { 0, 0, (u32)TO_LOG, (u32)LOG_SCALE };

/* ---- logarithms ---- */

/* The DAC has 8 chords of 16 steps, each chord's twice as large. */
u8 to_log(int v)
{
    u32 m = v < 0 ? -v : v, chord = 0, sign = v < 0;
    m = (m * 4080 + 16384) >> 15;               /* full scale: 255 * 16 */
    m += 16;
    while (chord < 7 && m >= 32u << chord) chord++;
    m = ((m + (1u << chord >> 1)) >> chord) - 16;
    if (m > 15) {
        if (chord < 7) chord++, m = 0;
        else m = 15;
    }
    return (chord << 4 | m) << 1 | sign;
}
static void set_volume(u32 volume)
{
    int down = 127 - volume, i;
    S.volume = volume;
    for (i = 0; i < 256; i++) {
        int m = (i >> 1) - down;
        LOG_SCALE[i] = m < 0 ? 0 : m << 1 | (i & 1);
    }
    for (i = 0; i < 4096; i++) {
        u32 m = to_log(i * 8 + 4);
        TO_LOG[i] = LOG_SCALE[m];
        TO_LOG[8191 - i] = LOG_SCALE[m | 1];
    }
}

/* ---- pitch ---- */

/* 15 bits: octave and 1/4096 octaves, &4000 = middle C -> how far a wave goes
 * on at each sample, 65536 = once. */
static u32 step_of(u32 pitch)
{
    /* 32768 * 2 ^ (1/2, 1/4, ... 1/4096) */
    static const unsigned short root[12] = { 46341, 38968, 35734, 34219, 33485, 33125,
                                             32946, 32857, 32812, 32790, 32779, 32774 };
    int e = pitch + S.tuning - 0x4000, i;
    u32 f = 32768, k = S.period * 1123680;     /* 261.626 Hz * 65536 * 65536 us */
    for (i = 0; i < 12; i++) if (e & 0x800 >> i) f = f * root[i] >> 15;
    k = (k >> 12) * (f >> 1);                   /* k * 4 */
    e = 18 - ((e >> 12) - 4);
    k = e <= 0 ? 0xFFFF : e > 31 ? 0 : k >> e;
    return k > 0xFFFF ? 0xFFFF : k ? k : 1;
}

/* ---- channels and voices ---- */

/* amplitude, pitch and duration as Sound_Control has them */
static void control(u32 c, u32 amplitude, u32 pitch, u32 duration)
{
    /* 127 + 16 * log2(n / 15) */
    static const u8 bbc[16] = { 0, 64, 80, 90, 96, 102, 106, 109, 112, 115, 118, 120,
                                122, 124, 125, 127 };
    channel_block *b;
    u32 flag = KILL, irqs;
    c = (c & 0xFFFF) - 1;
    amplitude &= 0xFFFF, pitch &= 0xFFFF, duration &= 0xFFFF;
    if (c >= S.channels) return;
    b = &BLOCKS[c];
    if (amplitude > 0xFFF0) amplitude = bbc[0x10000 - amplitude];
    else if (amplitude && amplitude < 16) amplitude = 127;      /* an envelope */
    else if (amplitude >= 0x180 && amplitude < 0x200) amplitude &= 127, flag = INITIALISE;
    else if (amplitude >= 0x100 && amplitude < 0x180) amplitude &= 127;
    else if (amplitude) return;
    if (!amplitude) flag = QUIET;
    if (flag == INITIALISE && !(b->flags & (KILL | ACTIVE))) flag = KILL;
    if (pitch < 0x100) pitch = 0x4000 + ((int)pitch - 53) * 256 / 3;
    pitch = pitch < 0x8000 ? step_of(pitch) : pitch & 0x7FFF;
    irqs = irqs_off();
    if (flag != QUIET) {
        b->amplitude = 0x80 | amplitude;
        b->pitch = (flag == KILL ? 0 : b->pitch & 0xFFFF0000) | pitch;
        b->fills = duration == 0xFF || duration == 0xFFFF ? 0x7FFFFFFF
                 : duration * 50000 / (S.length * S.period);
        if (flag == INITIALISE && b->flags & KILL) flag = KILL;
    } else {
        b->amplitude &= 0x7F;
    }
    b->flags = (b->flags & (ACTIVE | FLUSH)) | flag;
    irqs_back(irqs);
}

static u32 attach(u32 c, u32 slot)              /* -> the one before */
{
    channel_block *b = &BLOCKS[c];
    u32 old = b->voice, irqs;
    const u8 *code;
    if (slot && !S.voice[slot - 1].code) return old;
    irqs = irqs_off();
    if (old && (code = S.voice[old - 1].code)) voice_enter(c, (u32)code + 20);
    b->voice = 0;
    b->flags = b->flags & (ACTIVE | FLUSH) ? 2 : 0;
    if (slot && voice_enter(c, (u32)S.voice[slot - 1].code + 16) == c) b->voice = slot;
    irqs_back(irqs);
    return old;
}
static const char *title(const u8 *code) { return (const char *)code + ((const u32 *)code)[7]; }
static int same(const char *a, const char *b)
{
    while ((u8)*a > ' ' && *a == *b) a++, b++;
    return (u8)*a <= ' ' && !*b;
}
static void install(u32 *r)
{
    u32 slot = r[1], reason = r[0], i;
    const u8 *code = (const u8 *)(reason < 4 ? r[2] : r[0]);
    const char *old = 0;
    if (reason == 0 || reason == 2) {
        code = slot - 1 < VOICES ? S.voice[slot - 1].code : 0;
        old = code ? title(code) : 0;
        if (reason) r[2] = (u32)old, r[3] = code ? (u32)S.voice[slot - 1].name : 0;
        else r[0] = (u32)old;
        return;
    }
    if (reason == 3) {
        if (slot - 1 < VOICES) S.voice[slot - 1].name = (const char *)r[3];
        return;
    }
    for (i = 0; !slot && i < VOICES; i++) if (!S.voice[i].code) slot = i + 1;
    if (slot - 1 >= VOICES) {
        old = "No room for this voice";
        slot = 0;
    } else {
        if (S.voice[slot - 1].code) old = title(S.voice[slot - 1].code);
        for (i = 0; old && i < CHANNELS; i++) if (BLOCKS[i].voice == slot) attach(i, 0);
        S.voice[slot - 1].code = code;
        S.voice[slot - 1].name = reason == 1 ? (const char *)r[3] : 0;
    }
    r[1] = slot;
    r[reason == 1 ? 2 : 0] = (u32)old;
}
static void remove(u32 *r)
{
    u32 slot = r[1] - 1, i;
    if (slot >= VOICES || !S.voice[slot].code) {
        r[0] = (u32)"No such voice";
        r[1] = 0;
        return;
    }
    r[0] = (u32)title(S.voice[slot].code);
    for (i = 0; i < CHANNELS; i++) if (BLOCKS[i].voice == slot + 1) attach(i, 0);
    S.voice[slot].code = 0;
}

/* Each voice's part of the buffer from r12 to r10, r11 bytes from one of its
 * samples to the next. */
static void channels_fill(u32 *r)
{
    u32 c, start = r[12];
    u8 *p;
    for (c = 0; c < S.channels; c++) {
        channel_block *b = &BLOCKS[c];
        u32 f = b->flags, at = 0;
        const u8 *code = b->voice ? S.voice[b->voice - 1].code : 0;
        if (f & KILL) at = 8;
        else if (f & INITIALISE) at = 4;
        else if (f & QUIET) at = 12;
        b->flags &= ~(QUIET | KILL | INITIALISE | FILL);
        if (code && (f & (KILL | INITIALISE | FILL | ACTIVE))) {
            r[7] = c;
            r[9] = (u32)b;
            r[12] = start + c;
            f = sound_enter(r, (u32)code + at);
            /* A program may have asked for something while it was busy. */
            b->flags = (b->flags & (QUIET | KILL | INITIALISE)) | (f & (ACTIVE | FLUSH));
        } else if (f & (QUIET | FLUSH)) {
            if (f & FLUSH) b->flags--;
            for (p = (u8 *)start + c; p < (u8 *)r[10]; p += r[11]) *p = 0;
        }
    }
}

/* ---- the scheduler ---- */

static void advance(void)
{
    u32 t = TICKS;
    S.now += (t - S.ticks) * S.tempo;
    S.ticks = t;
    if (S.bar && S.now - S.bar_start >= S.bar << 12) {
        do S.bar_start += S.bar << 12; while (S.now - S.bar_start >= S.bar << 12);
        os_event(12, 2, 0);                        /* a new bar */
    }
}
/* busy: a SWI may not call others now */
static void dispatch(u32 busy)
{
    advance();
    while (S.count && !(busy && QUEUE[0].swi != Sound_ControlPacked) && (int)(S.now - QUEUE[0].time) >= 0) {
        event e = QUEUE[0];
        u32 r[11] = { e.r0, e.r1 };
        S.count--;
        mem_copy(QUEUE, QUEUE + 1, S.count * sizeof e);
        if (e.swi == Sound_ControlPacked) control(e.r0, e.r0 >> 16, e.r1, e.r1 >> 16);
        else swi(e.swi, r);
    }
}
/* -> 0, or -1 if the queue is full */
static u32 schedule(int delay, u32 number, u32 r0, u32 r1)
{
    u32 irqs = irqs_off(), t, i;
    advance();
    if (S.count == EVENTS) {
        irqs_back(irqs);
        return -1;
    }
    if (delay == -1) t = S.count ? S.last : S.now;
    else if (delay < 0) t = S.now;
    else t = (S.bar ? S.bar_start : S.now) + ((u32)delay << 12);
    S.last = t;
    for (i = S.count; i && (int)(QUEUE[i - 1].time - t) > 0; i--) ;
    mem_copy(QUEUE + i + 1, QUEUE + i, (S.count - i) * sizeof(event));
    QUEUE[i].time = t;
    QUEUE[i].swi = number ? number & 0xFDFFFF : Sound_ControlPacked;
    QUEUE[i].r0 = r0;
    QUEUE[i].r1 = r1;
    S.count++;
    irqs_back(irqs);
    return 0;
}
static u32 beat(int bar)
{
    u32 old = S.bar, irqs = irqs_off();
    advance();
    if (!bar) old = S.bar ? (S.now - S.bar_start) >> 12 : 0;
    else if (bar != -1) {
        S.bar = bar < 0 ? 0 : bar;
        S.bar_start = S.now;
    }
    irqs_back(irqs);
    return old;
}
static void clear_queue(void)
{
    u32 irqs = irqs_off();
    S.count = S.bar = 0;
    S.tempo = 0x1000;
    S.ticks = TICKS;
    irqs_back(irqs);
}

/* ---- the hardware ---- */

static void memc(u32 a) { WORD(a) = a; }
/* The MEMC gets addresses / 16 on its address lines 2 to 16. */
static void play(u32 n)
{
    u32 start = S.physical + n * MAX_BUFFER, end = start + S.length * S.channels - 16;
    memc(0x036A0000 | end >> 2);
    memc(0x03680000 | start >> 2);
}
static void enable(u32 on)
{
    u32 irqs = irqs_off();
    S.on = on;
    MEMC_BITS = (MEMC_BITS & ~SOUND_DMA) | (on ? SOUND_DMA : 0);
    if (on) {
        mem_set(BUFFERS, 0, 2 * MAX_BUFFER);
        play(0);
        memc(0x036C0000);                       /* now */
        play(1);
        S.next = 0;
    }
    memc(MEMC_BITS);
    IOC(0x28) = (IOC(0x28) & ~SOUND_IRQ) | (on ? SOUND_IRQ : 0);
    irqs_back(irqs);
}
static void set_stereo(void)
{
    u32 i;
    for (i = 0; i < 8; i++) {                   /* 1 = left ... 7 = right */
        int at = S.stereo[i & (S.channels - 1)];
        u32 v = 4 + (at < 0 ? -((63 - at * 3) / 127) : (63 + at * 3) / 127);
        WORD(VIDC) = (i == 7 ? 0x60u : 0x64 + 4 * i) << 24 | v;
    }
}
static void configure(u32 *r)
{
    u32 old[5] = { S.channels, S.length, S.period, S.handler, S.scheduler };
    u32 n = r[0], irqs = irqs_off(), was = S.on;
    if (n) S.channels = n > 4 ? 8 : n > 2 ? 4 : n;
    if (r[1]) S.length = r[1];
    if (r[2]) S.period = r[2];
    if (r[3]) S.handler = r[3];
    if (r[4]) S.scheduler = r[4];
    n = S.channels;
    if (S.length < 16) S.length = 16;
    if (S.length > MAX_BUFFER / n) S.length = MAX_BUFFER / n;
    S.length &= ~15u / n;
    S.length &= ~3u;
    if (S.period < 4 * n) S.period = 4 * n;
    if (S.period > 255) S.period = 255;
    S.period &= -n;
    if (r[0] | r[1] | r[2]) {
        if (was) enable(0);
        S.changed = 0x80000000;
        for (; n < CHANNELS; n++) BLOCKS[n].flags = 0;
        WORD(VIDC) = 0xC0000100 | (S.period / S.channels - 2);
        set_stereo();
        if (was) enable(1);
    }
    irqs_back(irqs);
    mem_copy(r, old, sizeof old);
}

/* The MEMC has started a buffer: fill the other.  busy: this comes from a wait
 * in a SWI, not from an interrupt. */
void k_sound(u32 busy)
{
    u32 r[13], size = S.length * S.channels;
    u8 *buffer = BUFFERS + S.next * MAX_BUFFER;
    IOC(0x28) &= ~SOUND_IRQ;
    if (S.scheduler) {
        mem_set(r, 0, sizeof r);
        sound_enter(r, *(u32 *)S.scheduler);
    } else {
        dispatch(busy);
    }
    r[4] = size;
    r[6] = S.changed;
    r[8] = S.period;
    r[9] = S.handler;
    r[10] = (u32)buffer + size;
    r[11] = S.channels;
    r[12] = (u32)buffer;
    S.changed = 0;
    if (S.handler == (u32)own_handler) channels_fill(r);
    else sound_enter(r, *(u32 *)S.handler);
    play(S.next);
    sound_dma[3] = (u32)buffer;
    sound_dma[4] = (u32)(S.channels >> 3 ? 3 : S.channels >> 1) << 24;
    S.next ^= 1;
    if (S.on) IOC(0x28) |= SOUND_IRQ;
}

void sound_reset(void)
{
    u32 i, r[11];
    mem_set(&S, 0, sizeof S);
    mem_set(BLOCKS, 0, CHANNELS * sizeof(channel_block));
    sound_stack = 0;
    sound_dma[3] = (u32)BUFFERS;
    S.physical = k_physical((u32)BUFFERS);
    S.handler = (u32)own_handler;
    S.tuning = 0x4000;
    S.channels = 1, S.length = 208, S.period = 48;
    set_volume(127);
    make_waves();
    for (i = 0; i < 9; i++) {
        r[0] = (u32)own_voices[i], r[1] = 0;
        install(r);
    }
    for (i = 0; i < CHANNELS; i++) attach(i, i + 1);
    clear_queue();
    S.on = 1;
    r[0] = 1, r[1] = r[2] = r[3] = r[4] = 0;
    configure(r);
}

static void speaker(u32 on)
{
    SPEAKER = on ? 0 : 0x20;
    IOC(0) = 0xDF | SPEAKER;
}
/* *Configure SoundDefault, when its memory has been read */
void sound_default(u32 v)
{
    speaker(v >> 7);
    set_volume((v >> 4 & 7) * 16 + 15);
    attach(0, (v & 15) + 1);
}

/* VDU 7, as OS_Byte 211 to 214 say */
void k_bell(void)
{
    const u8 *b = (const u8 *)&VD(0x390 + 211 - 166);
    s8 a = b[1];                                /* -15 to 0: (n + 1) * 8 */
    control(b[0], a < 0 ? (a >> 3) - 1 : 1, b[2], b[3]);
}
/* OS_Word 7: b = channel, amplitude, pitch and duration of 16 bits */
void k_sound_word(const u8 *b)
{
    control(b[0] | b[1] << 8, b[2] | b[3] << 8, b[4] | b[5] << 8, b[6] | b[7] << 8);
}

/* ---- SWIs and commands ---- */

static u32 on_off(u32 want, u32 is, void (*set)(u32))   /* 1 = off, 2 = on */
{
    if (want == 1 || want == 2) set(want - 1);
    return is ? 2 : 1;
}
static err attach_named(u32 *r)
{
    ROM_ERROR(none, 0x20001, "Voice not found");
    u32 i;
    if (r[0] - 1 >= CHANNELS) { r[0] = 0; return 0; }
    for (i = 0; i < VOICES; i++) {
        if (!S.voice[i].code) continue;
        if (same((const char *)r[1], title(S.voice[i].code))
            || (S.voice[i].name && same((const char *)r[1], S.voice[i].name))) {
            attach(r[0] - 1, i + 1);
            return 0;
        }
    }
    return none;
}
err sound_swi(u32 *r, u32 number)
{
    ROM_ERROR(bad, 0x1E6, "Unknown sound operation");
    u32 old;
    switch (number) {
    case 0x140: configure(r); return 0;
    case 0x141: r[0] = on_off(r[0], S.on, enable); return 0;
    case 0x142:
        if (r[0] - 1 >= CHANNELS) { r[1] = -128; return 0; }
        old = (int)S.stereo[r[0] - 1];
        if ((int)r[1] >= -127 && (int)r[1] <= 127) {
            S.stereo[r[0] - 1] = r[1];
            set_stereo();
        }
        r[1] = old;
        return 0;
    case 0x143: r[0] = on_off(r[0], !SPEAKER, speaker); return 0;
    case 0x180:
        old = S.volume;
        if (r[0] - 1 < 127) set_volume(r[0]);
        r[0] = old;
        return 0;
    case 0x181: r[0] = TO_LOG[r[0] >> 19]; return 0;
    case 0x182: r[0] = LOG_SCALE[r[0] & 255]; return 0;
    case 0x183: install(r); return 0;
    case 0x184: remove(r); return 0;
    case 0x185:
        if (r[0] - 1 >= CHANNELS || r[1] > VOICES) { r[0] = 0; return 0; }
        r[1] = attach(r[0] - 1, r[1]);
        return 0;
    case 0x186: control(r[0], r[0] >> 16, r[1], r[1] >> 16); return 0;
    case 0x187:
        old = S.tuning;
        if (r[0]) S.tuning = r[0];
        r[0] = old;
        return 0;
    case 0x188: if (r[0] < 0x8000) r[0] = step_of(r[0]); return 0;
    case 0x189: control(r[0], r[1], r[2], r[3]); return 0;
    case 0x18A: return attach_named(r);
    case 0x18B: case 0x18C:
        if (r[0] - 1 >= CHANNELS || r[1] > 255) { r[0] = 0; return 0; }
        {
            u32 *w = (u32 *)&BLOCKS[r[0] - 1] + (r[1] >> 2);
            old = *w;
            if (number == 0x18C) *w = r[2];
            r[2] = old;
        }
        return 0;
    case 0x1C0: clear_queue(); r[0] = 0; return 0;
    case 0x1C1: r[0] = schedule(r[0], r[1], r[2], r[3]); return 0;
    case 0x1C3: r[0] = EVENTS - S.count; return 0;
    case 0x1C5:
        old = S.tempo;
        if (r[0]) { advance(); S.tempo = r[0] & 0xFFFF; }
        r[0] = old;
        return 0;
    case 0x1C6: r[0] = beat(r[0]); return 0;
    case 0x1C2: case 0x1C4: case 0x1C7: return 0;       /* the scheduler's own */
    }
    return bad;
}

/* A number of a command: decimal, &hex, base_digits, or negative */
static err number(const char **s, int *v)
{
    u32 r[11] = { 10 };
    int minus;
    err e;
    while (**s == ' ') ++*s;
    minus = **s == '-';
    r[1] = (u32)(*s + minus);
    e = swi(OS_ReadUnsigned, r);
    *v = minus ? -(int)r[2] : (int)r[2];
    *s = (const char *)r[1];
    return e;
}
static err numbers(const char *s, int *v, u32 n)
{
    err e = 0;
    while (n-- && !e) e = number(&s, v++);
    return e;
}
ROM_ERROR(parameter, 0x20000, "Bad parameter");
static int in(int v, int low, int high) { return v >= low && v <= high; }

static err switch_command(const char *s, void (*set)(u32))
{
    while (*s == ' ') s++;
    if ((s[0] | 32) != 'o' || !in(s[1] | 32, 'f', 'n')) return parameter;
    set((s[1] | 32) == 'n');
    return 0;
}
err audio_command(const char *s) { return switch_command(s, enable); }
err speaker_command(const char *s) { return switch_command(s, speaker); }
err stereo_command(const char *s)
{
    int v[2];
    err e = numbers(s, v, 2);
    if (e) return e;
    if (!in(v[0], 1, CHANNELS) || !in(v[1], -127, 127)) return parameter;
    S.stereo[v[0] - 1] = v[1];
    set_stereo();
    return 0;
}
err volume_command(const char *s)
{
    int v;
    err e = numbers(s, &v, 1);
    if (e) return e;
    if (!in(v, 1, 127)) return parameter;
    set_volume(v);
    return 0;
}
err tuning_command(const char *s)
{
    int v;
    err e = numbers(s, &v, 1);
    if (e) return e;
    if (!in(v, -16383, 16383)) return parameter;
    S.tuning = v ? S.tuning + v : 0x4000;
    return 0;
}
err tempo_command(const char *s)
{
    int v;
    err e = numbers(s, &v, 1);
    if (e) return e;
    if (!in(v, 0, 0xFFFF)) return parameter;
    advance();
    if (v) S.tempo = v;
    return 0;
}
static err check_sound(const int *v)
{
    int a = v[1] & 0xFFFF;
    if (!in(v[0], 1, CHANNELS) || (a && a < 0xFFF1 && !in(a, 0x100, 0x1FF))
        || !in(v[2], 0, 0xFFFF) || !in(v[3], 0, 0xFFFF)) return parameter;
    return 0;
}
err sound_command(const char *s)
{
    int v[4];
    err e = numbers(s, v, 4);
    if (!e) e = check_sound(v);
    if (!e) control(v[0], v[1], v[2], v[3]);
    return e;
}
err qsound_command(const char *s)
{
    int v[5];
    err e = numbers(s, v, 5);
    if (!e) e = check_sound(v);
    if (!e) schedule(v[4], 0, v[0] | v[1] << 16, v[2] | v[3] << 16);
    return e;
}
err channel_command(const char *s)
{
    int v;
    u32 r[2];
    err e = number(&s, &v);
    if (e) return e;
    if (!in(v, 1, CHANNELS)) return parameter;
    while (*s == ' ') s++;
    if (in(*s, '0', '9')) {
        r[0] = v;
        e = number(&s, &v);
        if (e) return e;
        if (!in(v, 0, VOICES)) return parameter;
        attach(r[0] - 1, v);
        return 0;
    }
    r[0] = v;
    r[1] = (u32)s;
    return attach_named(r);
}
err voices_command(const char *s)
{
    u32 i, c, r[11];
    char line[16];
    (void)s;
    os(OS_Write0, (u32)"       Voice Name\r\n", 0, 0, 0);
    for (i = 0; i < VOICES; i++) {
        if (!S.voice[i].code) continue;
        mem_set(line, ' ', sizeof line);
        for (c = 0; c < CHANNELS; c++) if (BLOCKS[c].voice == i + 1) line[c] = '1' + c;
        if (i >= 9) line[10] = '0' + (i + 1) / 10;
        line[11] = '0' + (i + 1) % 10;
        line[13] = 0;
        r[0] = (u32)line;
        swi(OS_Write0, r);
        os(OS_Write0, (u32)title(S.voice[i].code), 0, 0, 0);
        os(OS_NewLine, 0, 0, 0, 0);
    }
    return 0;
}
