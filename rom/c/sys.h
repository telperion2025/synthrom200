/* SPDX-License-Identifier: Apache-2.0
 * sys.h - what the C code shares: calling the kernel, memory and text.
 */
#ifndef SYS_H
#define SYS_H

typedef unsigned int u32;
typedef unsigned char u8;

typedef struct { u32 number; char text[252]; } oserror;
/* const oserror *name, an error in the ROM: no longer than its text needs */
#define ROM_ERROR(name, n, words) \
    static const struct { u32 number; char text[sizeof(words)]; } name##_error = { n, words }; \
    static const oserror *const name = (const oserror *)&name##_error

/* Calls a SWI in its X form with r[0-9]; they come back changed, and r[10] =
 * the flags.  Returns 0 or the error. */
const oserror *swi(u32 number, u32 *r);
#define CARRY 0x20000000u

/* The same for up to 6 registers; the result is r0. */
u32 os(u32 number, u32 r0, u32 r1, u32 r2, u32 r3);

void *mem_copy(void *to, const void *from, u32 n);      /* may overlap */
void *mem_set(void *to, int v, u32 n);
int   mem_cmp(const void *a, const void *b, u32 n);
u32   str_len(const char *s);

typedef u32 jump[10];
int  jump_set(jump j);
void jump_to(jump j, int value) __attribute__((noreturn));

enum {
    OS_WriteC = 0x00, OS_Write0 = 0x02, OS_NewLine = 0x03, OS_ReadC = 0x04,
    OS_CLI = 0x05, OS_Byte = 0x06, OS_Word = 0x07, OS_File = 0x08,
    OS_Args = 0x09, OS_BGet = 0x0A, OS_BPut = 0x0B, OS_GBPB = 0x0C,
    OS_Find = 0x0D, OS_ReadLine = 0x0E, OS_GetEnv = 0x10, OS_Exit = 0x11,
    OS_Mouse = 0x1C, OS_Module = 0x1E, OS_Claim = 0x1F,
    OS_Release = 0x20, OS_ReadUnsigned = 0x21,
    OS_ReadVarVal = 0x23, OS_SetVarVal = 0x24, OS_GSTrans = 0x27,
    OS_FSControl = 0x29,
    OS_GenerateError = 0x2B, OS_ReadEscapeState = 0x2C, OS_SpriteOp = 0x2E,
    OS_ServiceCall = 0x30, OS_ReadVduVariables = 0x31, OS_ReadPoint = 0x32,
    OS_UpCall = 0x33, OS_ReadModeVariable = 0x35, OS_SWINumberFromString = 0x39,
    OS_ChangeEnvironment = 0x40, OS_ReadMonotonicTime = 0x42, OS_Plot = 0x45,
    OS_WriteN = 0x46,
    Font_FindFont = 0x40081, Font_ReadInfo = 0x40084, Font_StringWidth, Font_Paint,
    Font_SetFont = 0x4008A, Font_SetFontColours = 0x40092, Font_SetPalette,
    Sound_Configure = 0x40140, Sound_Enable, Sound_Stereo,
    Sound_ControlPacked = 0x40186, Sound_AttachNamedVoice = 0x4018A,
    Sound_QSchedule = 0x401C1, Sound_QTempo = 0x401C5, Sound_QBeat
};
#endif
