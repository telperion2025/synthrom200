@ SPDX-License-Identifier: Apache-2.0
@ soundmod.S - headers of the modules SoundDMA, SoundChannels and
@ SoundScheduler and of the voices, and the code between them and sound.c.
        .syntax unified
        .arch   armv2
        .arm
        .section .modules, "a"
        .word   dma_module, channels_module, scheduler_module
        .section .modules.last, "a"
        .word   wavesynth_module, stringlib_module, percussion_module

        .text
        .align  2
        .macro  module name, chunk, up
\name\()_module:
        .word   0, \name\()_start - \name\()_module, \name\()_stop - \name\()_module, 0
        .word   \name\()_title - \name\()_module, \name\()_help - \name\()_module
        .word   \name\()_commands - \name\()_module
        .word   \chunk
        .word   \name\()_entry - \name\()_module, \name\()_names - \name\()_module, 0
\name\()_entry:
        add     r11, r11, #(\chunk) & 0xFF
        orr     r11, r11, #0x100
        b       swi_entry
\name\()_start:
        .if     \up == 0
        ldr     r11, =sound_dma                 @ see sound.c
        str     r11, [r12]
        .endif
        stmfd   sp!, {r0, r1, lr}
        mov     r0, #\up
        b       tell
\name\()_stop:
        stmfd   sp!, {r0, r1, lr}
        mov     r0, #\up + 1
        b       tell
        .endm
        module  dma, 0x40140, 0
        module  channels, 0x40180, 2
        module  scheduler, 0x401C0, 4
tell:   mov     r1, #0x54               @ Service_Sound: a part starts or ends
        swi     0x20030
        ldmfd   sp!, {r0, r1, lr}
        bics    pc, lr, #0x10000000
swi_entry:
        stmfd   sp!, {r0-r9, lr}
        mov     r0, sp
        mov     r1, r11
        bl      sound_swi
        cmp     r0, #0
        strne   r0, [sp]
        ldmfd   sp!, {r0-r9, lr}
        orrsne  pc, lr, #0x10000000
        bics    pc, lr, #0x10000000

        @ The voices are in sound.c; programs only start these modules again.
        .macro  voices name, title
\name\()_module:
        .word   0, 0, 0, 0
        .word   1f - \name\()_module, 2f - \name\()_module, 0, 0, 0, 0, 0
1:      .asciz  "\title"
2:      .asciz  "\title\()\t1.14 (29 Dec 2026) synthrom200"
        .align  2
        .endm
        voices  wavesynth, "WaveSynth"
        voices  stringlib, "StringLib"
        voices  percussion, "Percussion"

dma_title:
        .asciz  "SoundDMA"
dma_help:
        .asciz  "SoundDMA\t1.14 (26 Dec 2026) synthrom200"
channels_title:
        .asciz  "SoundChannels"
channels_help:
        .asciz  "SoundChannels\t1.14 (26 Dec 2026) synthrom200"
scheduler_title:
        .asciz  "SoundScheduler"
scheduler_help:
        .asciz  "SoundScheduler\t1.06 (26 Dec 2026) synthrom200"
dma_names:
        .asciz  "Sound", "Configure", "Enable", "Stereo", "Speaker"
        .byte   0
channels_names:
        .asciz  "Sound", "Volume", "SoundLog", "LogScale", "InstallVoice"
        .asciz  "RemoveVoice", "AttachVoice", "ControlPacked", "Tuning", "Pitch"
        .asciz  "Control", "AttachNamedVoice", "ReadControlBlock"
        .asciz  "WriteControlBlock"
        .byte   0
scheduler_names:
        .asciz  "Sound", "QInit", "QSchedule", "QRemove", "QFree", "QSDispatch"
        .asciz  "QTempo", "QBeat", "QInterface"
        .byte   0
        .align  2

        .macro  entry base, title, function, least, most
        .asciz  "\title"
        .align  2
        .word   c_\function - \base\()_module
        .word   \most << 16 | \least
        .word   s_\function - \base\()_module
        .word   h_\function - \base\()_module
        .endm
dma_commands:
        entry   dma, Audio, audio_command, 1, 1
        entry   dma, Speaker, speaker_command, 1, 1
        entry   dma, Stereo, stereo_command, 2, 2
        .word   0
channels_commands:
        entry   channels, ChannelVoice, channel_command, 2, 2
        entry   channels, Sound, sound_command, 4, 4
        entry   channels, Tuning, tuning_command, 1, 1
        entry   channels, Voices, voices_command, 0, 0
        entry   channels, Volume, volume_command, 1, 1
        .word   0
scheduler_commands:
        entry   scheduler, QSound, qsound_command, 5, 5
        entry   scheduler, Tempo, tempo_command, 1, 1
        .word   0

        .macro  command function, help, syntax
h_\function:
        .ascii  "\help\r"
s_\function:
        .asciz  "Syntax: \syntax"
        .align  2
c_\function:
        stmfd   sp!, {lr}
        bl      \function
        cmp     r0, #0
        ldmfd   sp!, {lr}
        orrsne  pc, lr, #0x10000000
        bicseq  pc, lr, #0x10000000
        .endm
        command audio_command, "*Audio turns the sound on or off.", "*Audio On|Off"
        command speaker_command, "*Speaker turns the loudspeaker on or off, not the socket.", "*Speaker On|Off"
        command stereo_command, "*Stereo sets where a channel is heard, from -127 (left) to 127.", "*Stereo <channel> <position>"
        command channel_command, "*ChannelVoice gives a channel a voice, by number or name.", "*ChannelVoice <channel> <voice number>|<voice name>"
        command sound_command, "*Sound makes a sound.", "*Sound <channel> <amplitude> <pitch> <duration>"
        command tuning_command, "*Tuning changes the pitch of all sounds, in 1/4096 octaves; 0 is normal.", "*Tuning <change>"
        command voices_command, "*Voices lists the voices and the channels that they have.", "*Voices"
        command volume_command, "*Volume sets how loud all sounds are, from 1 to 127.", "*Volume <volume>"
        command qsound_command, "*QSound makes a sound after a number of beats.", "*QSound <channel> <amplitude> <pitch> <duration> <beats>"
        command tempo_command, "*Tempo sets the number of beats in 1/100 second; &1000 is one.", "*Tempo <tempo>"

@ u32 sound_enter(const u32 *r, u32 code): see sound.h
        .global sound_enter, voice_enter, wave_fill
sound_enter:
        stmfd   sp!, {r4-r11, lr}
        teqp    pc, #0x08000002
        mov     r0, r0
        ldr     r2, =sound_stack
        ldr     r3, [r2]
        stmfd   r13!, {r3}
        str     r13, [r2]
        adr     r14, 1f
        orr     r14, r14, #0x08000002           @ it may restore the flags
        stmfd   r13!, {r14}
        stmfd   r13!, {r1}
        ldmia   r0, {r0-r12}
        ldmfd   r13!, {pc}
1:      teqp    pc, #0x08000002
        mov     r0, r0
        ldr     r2, =sound_stack              @ whatever it left on the stack
        ldr     r13, [r2]
        ldmfd   r13!, {r3}
        str     r3, [r2]
        teqp    pc, #0x08000003
        mov     r0, r0
        ldmfd   sp!, {r4-r11, pc}

@ u32 voice_enter(u32 r0, u32 code)
voice_enter:
        stmfd   sp!, {r4-r11, lr}
        mov     r14, pc                         @ with the flags
        add     r14, r14, #1f - . - 4
        stmfd   sp!, {r14}
        mov     pc, r1
1:      ldmfd   sp!, {r4-r11, pc}
        .ltorg

@ u32 wave_fill(u8 *p, const u8 *wave, u32 phase, int quiet, u32 step, u32 n)
wave_fill:
        stmfd   sp!, {r4-r6, lr}
        ldr     r4, [sp, #16]
        ldr     r5, [sp, #20]
        mov     r6, r3, lsl #1          @ bit 0 of a log is its sign
        .macro  sample
        add     r2, r2, r2, lsl #16
        ldrb    r3, [r1, r2, lsr #24]
        subs    r3, r3, r6
        movmi   r3, #0
        strb    r3, [r0], r4
        .endm
1:      tst     r5, #3
        beq     2f
        sample
        sub     r5, r5, #1
        b       1b
2:      subs    r5, r5, #4
        movmi   r0, r2
        ldmfdmi sp!, {r4-r6, pc}
        sample
        sample
        sample
        sample
        b       2b

@ The voices: r9 = control block, r12 to r10 = the buffer, r11 = step, r8 =
@ sample period; the address to return to is on the stack.
        .macro  voice n
voice_\n:
        b       fill_\n                 @ Fill
        b       fill_\n                 @ Update
        b       start_\n                @ GateOn
        b       stop_\n                 @ GateOff
        ldmfd   r13!, {pc}              @ Instantiate
        ldmfd   r13!, {pc}              @ Free
        ldmfd   r13!, {pc}              @ Install
        .word   name_\n - voice_\n
        .endm
        .macro  entries n, name
fill_\n:
        mov     r1, #0
        b       5f
start_\n:
        mov     r1, #1
        b       5f
stop_\n:
        mov     r1, #2
5:      mov     r0, #\n
        b       own_entry
name_\n:
        .asciz  "\name"
        .align  2
        .endm
own_entry:
        mov     r2, r9
        mov     r3, r12
        stmfd   r13!, {r8, r10, r11}
        bl      own_voice
        add     r13, r13, #12
        ldmfd   r13!, {pc}
        .global own_voices
own_voices:
        voice   0
        voice   1
        voice   2
        voice   3
        voice   4
        voice   5
        voice   6
        voice   7
        voice   8
        entries 0, "WaveSynth-Beep"
        entries 1, "StringLib-Soft"
        entries 2, "StringLib-Pluck"
        entries 3, "StringLib-Steel"
        entries 4, "StringLib-Hard"
        entries 5, "Percussion-Soft"
        entries 6, "Percussion-Medium"
        entries 7, "Percussion-Snare"
        entries 8, "Percussion-Noise"
