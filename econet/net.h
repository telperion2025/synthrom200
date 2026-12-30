/* SPDX-License-Identifier: Apache-2.0
 * net.h - what the network modules share: the SWIs, statuses and text. */
#ifndef NET_H
#define NET_H
#include "../rom/c/sys.h"

typedef const oserror *err;
/* An error in the module: E(name) */
#define ERROR(name, number, words) \
    static const struct { u32 n; char t[sizeof words]; } name##_ = { number, words }
#define E(name) ((err)&name##_)

enum {
    Econet_CreateReceive = 0x40000, Econet_ExamineReceive, Econet_ReadReceive, Econet_AbandonReceive,
    Econet_WaitForReception, Econet_EnumerateReceive, Econet_StartTransmit, Econet_PollTransmit,
    Econet_AbandonTransmit, Econet_DoTransmit, Econet_ReadLocalStationAndNet, Econet_ConvertStatusToString,
    Econet_ConvertStatusToError, Econet_ReadProtection, Econet_SetProtection, Econet_ReadStationNumber,
    Econet_PrintBanner, Econet_ReleasePort = 0x40012, Econet_AllocatePort, Econet_DeAllocatePort,
    Econet_ClaimPort, Econet_StartImmediate, Econet_DoImmediate
};
enum { TRANSMITTED, JAMMED, NET_ERROR, NOT_LISTENING, NO_CLOCK, TX_READY, SENDING,
       RX_READY, RECEIVING, RECEIVED, NO_REPLY, ESCAPED, NOT_PRESENT };
enum { FS_PORT = 0x99, MACHINE_PEEK = 8 };
enum { OS_GenerateEvent = 0x22, OS_CallAVector = 0x34, OS_ValidateAddress = 0x3A,
       OS_ClaimDeviceVector = 0x4B, OS_ReleaseDeviceVector, OS_AddCallBack = 0x54 };
enum { ECONETV = 0x21, Service_Reset = 0x27, Service_Configure = 0x28,
       Service_ReAllocatePorts = 0x48, Service_NetFS = 0x55, Service_EconetDying = 0x56 };

/* ---- text ---- */

#define MAYBE static __attribute__((unused))
MAYBE void say(const char *s) { os(OS_Write0, (u32)s, 0, 0, 0); }
MAYBE void say_char(u32 c) { os(OS_WriteC, c, 0, 0, 0); }
MAYBE void new_line(void) { os(OS_NewLine, 0, 0, 0, 0); }
MAYBE void say_line(const char *s) { say(s); new_line(); }
MAYBE u32 up(u32 c) { return c - 'a' < 26 ? c - 32 : c; }
/* Are they the same up to their ends, a space or less? */
MAYBE int same_word(const char *a, const char *b)
{
    while ((u8)*a > ' ' && up((u8)*a) == up((u8)*b)) a++, b++;
    return (u8)*a <= ' ' && (u8)*b <= ' ';
}
MAYBE const char *skip(const char *s) { while (*s == ' ') s++; return s; }
MAYBE const char *after(const char *s) { while ((u8)*s > ' ') s++; return skip(s); }
/* The number v at p -> its end, a 0 */
MAYBE char *put_number(char *p, u32 v)
{
    char d[10];
    int n = 0;
    do d[n++] = '0' + v % 10; while (v /= 10);
    while (n) *p++ = d[--n];
    *p = 0;
    return p;
}
MAYBE char *put_text(char *p, const char *s)
{
    while (*s) *p++ = *s++;
    *p = 0;
    return p;
}
MAYBE char *put_station(char *p, u32 station, u32 net)
{
    if (net) {
        p = put_number(p, net);
        *p++ = '.';
    }
    return put_number(p, station);
}

/* ---- the kernel ---- */

MAYBE void *room(u32 n)
{
    u32 r[11] = { 6, 0, 0, n };
    return swi(OS_Module, r) ? 0 : (void *)r[2];
}
MAYBE void give(void *p)
{
    u32 r[11] = { 7, 0, (u32)p };
    if (p) swi(OS_Module, r);
}
MAYBE u32 cmos(u32 at)
{
    u32 r[11] = { 161, at };
    swi(OS_Byte, r);
    return r[2] & 0xFF;
}
MAYBE void set_cmos(u32 at, u32 v) { os(OS_Byte, 162, at, v, 0); }
MAYBE void activity(u32 reason, u32 n)          /* to EconetV */
{
    u32 r[11] = { reason, n, 0, 0, 0, 0, 0, 0, 0, ECONETV };
    swi(OS_CallAVector, r);
}
MAYBE void service(u32 which)
{
    u32 r[11] = { 0, which };
    swi(OS_ServiceCall, r);
}
/* After a hard reset the modules have only just started. */
MAYBE int soft_reset(u32 service)
{
    u32 r[11] = { 253, 0, 255 };
    return service == Service_Reset && !swi(OS_Byte, r) && !(r[1] & 0xFF);
}
#endif
