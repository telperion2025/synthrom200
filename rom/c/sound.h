/* SPDX-License-Identifier: Apache-2.0
 * sound.h - what the parts of the sound system share.
 */
#ifndef SOUND_H
#define SOUND_H
#include "kernel.h"

/* The buffers are where programs that draw the volume look for them: some read
 * the second one, at 0x01F07000, without asking where it is.  The sound hardware
 * can reach them (k_physical); kernel.c, sound_page. */
#define BUFFERS    ((u8 *)0x01F06000)                   /* two */
/* 16K of RAM.  1.75K of it from 0x01C04000 stays as it is: with small pages it is
 * the start of the physical RAM, where the boot test leaves its results; the
 * shapes of the pointer are in a gap of these, and after WAVES (kernel.c).  The
 * last 1K is the stack of IRQ mode: see ../irq.h. */
#define LOG_SCALE  ((u8 *)0x01C04700)                   /* 256 bytes: log -> log
                                                         * at the volume */
#define TO_LOG     ((u8 *)0x01C04800)                   /* 8K: at the volume */
#define WAVES      ((u8 (*)[256])0x01C06800)
#define BLOCKS     ((channel_block *)0x01C07000)
#define QUEUE      ((event *)0x01C07800)
enum { MAX_BUFFER = 4096, CHANNELS = 8, VOICES = 32, EVENTS = 64, WAVE_COUNT = 7 };

/* The control block of a channel, for its voice. */
typedef struct {
    u8 amplitude;                               /* bit 7: gate; 0-127, log */
    u8 voice, instance, flags;
    u32 pitch, timbre;
    int fills;                                  /* how much longer */
    u32 work[60];
} channel_block;
/* Flags: what to do at the next buffer, or what the voice is doing. */
enum { QUIET = 0x80, KILL = 0x40, INITIALISE = 0x20, FILL = 0x10, ACTIVE = 8,
       OVERRUN = 4, FLUSH = 3 };

/* A log as the VIDC wants it: bit 0 = sign; 16 more are twice as loud. */
u8 to_log(int linear);                          /* -32767 to 32767 */
void make_waves(void);                          /* voices.c */

u32  k_physical(u32 address);                   /* kernel.c */

/* soundmod.S: enters code in IRQ mode with r0-r12 = r[0-12], and the address
 * to return to in r14 and on its stack -> r0 */
u32  sound_enter(const u32 *r, u32 code);
/* The same in SVC mode, with only r0. */
u32  voice_enter(u32 r0, u32 code);
/* Samples from a wave of 256 logs: n at p, every step; louder by -quiet.
 * phase: high half = where it is, low half = how much to go on. -> phase */
u32  wave_fill(u8 *p, const u8 *wave, u32 phase, int quiet, u32 step, u32 n);
extern const u8 own_voices[][32];
#endif
