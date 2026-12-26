/* SPDX-License-Identifier: Apache-2.0
 * voices.c - the nine voices in the ROM.
 *
 * They have the names that the Programmer's Reference Manual gives, but the
 * sounds are this project's own: a wave of a few harmonics or noise, that
 * dies away at its own speed.
 */
#include "sound.h"

enum { BEEP, SOFT, PLUCK, STEEL, HARD, SINE, NOISE };
static const struct {
    u8 wave;
    u8 decay;                                   /* 1/4 log steps in each buffer */
    u8 release;                                 /* log steps in 1/4 buffer */
    u8 fall;                                    /* pitch: 1/256 in each buffer */
} voices[9] = {
    { BEEP, 0, 20, 0 }, { SOFT, 2, 8, 0 }, { PLUCK, 5, 8, 0 }, { STEEL, 3, 6, 0 },
    { HARD, 4, 8, 0 }, { SINE, 14, 12, 14 }, { PLUCK, 18, 12, 18 }, { NOISE, 22, 12, 0 },
    { NOISE, 8, 12, 0 } };

/* sin(2 pi n / 256) * 32767, nearly */
static int sine(u32 n)
{
    int x = n & 127, y = x * (128 - x);
    y = (int)((u32)(16 * y) * 2048 / (u32)(5 * 16384 - 4 * y)) * 16;    /* at most 32768 */
    return n & 128 ? -y : y;
}
void make_waves(void)
{
    static const u8 harmonics[SINE + 1][8] = {  /* 1/16 */
        { 13, 0, 3 }, { 11, 4, 1 }, { 8, 4, 2, 2 }, { 6, 2, 4, 1, 2, 1 },
        { 4, 3, 3, 2, 2, 1, 1 }, { 16 } };
    u32 w, n, h, seed = 1;
    for (w = 0; w <= SINE; w++)
        for (n = 0; n < 256; n++) {
            int v = 0;
            for (h = 0; h < 8; h++)
                if (harmonics[w][h]) v += sine(n * (h + 1) & 255) * harmonics[w][h];
            WAVES[w][n] = to_log(v / 16);
        }
    for (n = 0; n < 256; n++) {
        for (h = 0; h < 8; h++) seed = seed >> 1 ^ (seed & 1 ? 0xEDB88320 : 0);
        WAVES[NOISE][n] = to_log((int)(seed & 0xFFFF) - 0x8000);
    }
}

/* A voice's entries: reason 0 = go on, 1 = start, 2 = stop.  Fills a part of
 * the buffer from p on -> the flags.  timbre = how far it has died away, in
 * 1/16 log steps; work[0] = 1 while it is being released. */
u32 own_voice(u32 which, u32 reason, channel_block *b, u8 *p, u32 length, u8 *end, u32 step)
{
    u32 n = (u32)(end - p + step - 1) / step / 4, i, amplitude;
    const u8 *wave = WAVES[voices[which].wave];
    (void)length;
    if (reason == 1) b->timbre = b->work[0] = 0;
    if (reason == 2 || b->fills <= 0) b->work[0] = 1;
    b->fills--;
    amplitude = LOG_SCALE[(b->amplitude & 127) << 1] >> 1;
    for (i = 0; i < 4; i++) {
        int quiet = 127 - amplitude + (b->timbre >> 4);
        if (voices[which].wave == NOISE) {      /* no two parts the same */
            b->work[1] = b->work[1] * 69069 + 12345;
            b->pitch = (b->pitch & 0xFFFF) | (b->work[1] & 0xFFFF0000);
        }
        b->pitch = wave_fill(p, wave, b->pitch, quiet, step, n);
        p += n * step;
        b->timbre += voices[which].decay;
        if (b->work[0]) b->timbre += voices[which].release << 4;
    }
    if (voices[which].fall) {
        u32 s = b->pitch & 0xFFFF;
        b->pitch -= s * voices[which].fall >> 8;
    }
    return b->timbre >> 4 >= 127 ? 2 : ACTIVE;
}
