#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Small hand-assembled programs for the program and SWI tests.

They follow the public RISC OS conventions only (SWI number in the
instruction, X bit, V on error, load and start at &8000), so they would run
the same way on a real RISC OS 2 machine.  build() returns {name: bytes}.
"""
import datetime, struct

AL, EQ, NE, CS, CC, VS, VC = 0xE, 0x0, 0x1, 0x2, 0x3, 0x6, 0x7
X = 0x20000
(WriteC, WriteS, Write0, NewLine) = range(4)
GetEnv, Exit, ReadUnsigned, GenerateError = 0x10, 0x11, 0x21, 0x2B
File, Args, BGet, BPut, GBPB, Find, ReadLine, Control = range(0x08, 0x10)
FSControl = 0x29
ReadVarVal, SetVarVal, ChangeEnvironment, WriteN = 0x23, 0x24, 0x40, 0x46
WriteI = 0x100
Byte, Word, ReadC, IntOn, IntOff, SetCallBack = 0x06, 0x07, 0x04, 0x13, 0x14, 0x1B
GSTrans, EvaluateExpression, SubstituteArgs = 0x27, 0x2D, 0x43
Module, ServiceCall, UpCall, SWINumberToString, SWINumberFromString = 0x1E, 0x30, 0x33, 0x38, 0x39
CallAVector = 0x34
EnterOS, SetEnv, WriteEnv = 0x16, 0x12, 0x48
ClaimDeviceVector, ReleaseDeviceVector, DelinkApplication, RelinkApplication = 0x4B, 0x4C, 0x4D, 0x4E
ReadMemMapInfo, AddCallBack, ReadDefaultHandler, SerialOp, ReadSysInfo = 0x51, 0x54, 0x55, 0x57, 0x58
Confirm, ChangedBox, CRC, ReadDynamicArea = 0x59, 0x5A, 0x5B, 0x5C
Claim, Release, GenerateEvent, AddToVector = 0x1F, 0x20, 0x22, 0x47
CallAfter, CallEvery, RemoveTickerEvent, ReadMonotonicTime = 0x3B, 0x3C, 0x3D, 0x42
EventV, TickerV = 0x10, 0x1C
Heap, GSInit, GSRead, ReadPalette, ReadModeVariable = 0x1D, 0x25, 0x26, 0x2F, 0x35
ValidateAddress, CheckModeValid, PrettyPrint, ReadArgs, HeapSort = 0x3A, 0x3F, 0x44, 0x49, 0x4F
NoSuchSWI = 0x1E6
TestSWI = 0xC0000         # first SWI of the test module

class Asm:
    def __init__(self):
        self.b, self.labels, self.fix = bytearray(), {}, []
    def w(self, v):
        self.b += struct.pack('<I', v & 0xFFFFFFFF)
    def label(self, n):
        self.labels[n] = len(self.b)
    def swi(self, n, cond=AL):
        self.w(cond << 28 | 0x0F000000 | n)
    def b_(self, to, cond=AL):
        self.fix.append(('b', len(self.b), to)); self.w(cond << 28 | 0x0A000000)
    def call(self, to):
        self.fix.append(('b', len(self.b), to)); self.w(0xEB000000)
    def adr(self, rd, to):
        self.fix.append(('a', len(self.b), to)); self.w(0xE28F0000 | rd << 12)
    def ldr(self, rd, to):
        self.fix.append(('l', len(self.b), to)); self.w(0xE59F0000 | rd << 12)
    def at(self, to, base=0):       # offset of a label from the start, or address
        self.fix.append(('o', len(self.b), to)); self.w(base)
    def mov(self, rd, imm):
        assert imm < 256; self.w(0xE3A00000 | rd << 12 | imm)
    def movr(self, rd, rm):
        self.w(0xE1A00000 | rd << 12 | rm)
    def movc(self, rd, rm, cond):
        self.w(cond << 28 | 0x01A00000 | rd << 12 | rm)
    def cmp(self, rn, imm):
        assert imm < 256; self.w(0xE3500000 | rn << 16 | imm)
    def cmpr(self, rn, rm):
        self.w(0xE1500000 | rn << 16 | rm)
    def ldrr(self, rd, rn):
        self.w(0xE5900000 | rn << 16 | rd << 12)
    def imm(self, op, rd, rn, v):   # op = ARM opcode with S bit; v: any encodable
        for r in range(16):
            i = (v << 2 * r | v >> 32 - 2 * r) & 0xFFFFFFFF
            if i < 256:
                return self.w(0xE2000000 | op << 20 | rn << 16 | rd << 12 | r << 8 | i)
        raise ValueError(hex(v))
    def movi(self, rd, v):
        self.imm(0x1A, rd, 0, v)
    def add(self, rd, rn, v):
        self.imm(0x08, rd, rn, v)
    def sub(self, rd, rn, v):
        self.imm(0x04, rd, rn, v)
    def cmpi(self, rn, v):
        self.imm(0x15, 0, rn, v)
    def cmn(self, rn, v):
        self.imm(0x17, 0, rn, v)
    def ldri(self, rd, rn, off):
        self.w(0xE5900000 | rn << 16 | rd << 12 | off)
    def ldrb(self, rd, rn, off):
        self.w(0xE5D00000 | rn << 16 | rd << 12 | off)
    def text(self, s):
        self.b += s.encode() + b'\0'; self.b += bytes(-len(self.b) % 4)
    def done(self):
        for kind, at, to in self.fix:
            d = self.labels[to] - (at + 8)
            v = struct.unpack_from('<I', self.b, at)[0]
            if kind == 'b':
                v |= (d >> 2) & 0xFFFFFF
            elif kind == 'o':
                v += self.labels[to]
            else:
                assert 0 <= d < (256 if kind == 'a' else 4096), (to, d)
                v |= d
            struct.pack_into('<I', self.b, at, v)
        return bytes(self.b)

def stamp(year, month, day, hour, minute, second, cs):
    """5 bytes: centiseconds since 1900."""
    t = datetime.datetime(year, month, day, hour, minute, second) - datetime.datetime(1900, 1, 1)
    return ((t.days * 86400 + t.seconds) * 100 + cs).to_bytes(5, 'little')

class Checks(Asm):
    """A program that prints '<name> passed' or '<name> test <letter> failed'."""
    def __init__(self, name, first=()):     # first: codes to write before the answer
        super().__init__(); self.name, self.n, self.first = name, 0, first
        self.consts, self.late = [], []
    def check(self, letter, bad):   # fail with the letter if `bad`
        self.mov(9, ord(letter)); self.b_('fail', bad)
    def eq(self, letter, reg, v):
        self.n += 1
        self.ldr(8, f'k{self.n}'); self.cmpr(reg, 8); self.check(letter, NE)
        self.consts.append((f'k{self.n}', v))
    def same(self, letter, a, b):   # NUL-terminated text at two labels
        self.n += 1
        self.lea(6, a); self.lea(7, b); self.equal(letter)
    def equal(self, letter):         # the same with the addresses in r6, r7
        self.n += 1; self.label(f's{self.n}')
        self.w(0xE4D64001); self.w(0xE4D75001)           # LDRB r4/r5,[r6/r7],#1
        self.cmpr(4, 5); self.check(letter, NE)
        self.cmp(4, 0); self.b_(f's{self.n}', NE)
    def ldrv(self, rd, v):          # any number
        self.n += 1
        self.ldr(rd, f'k{self.n}')
        self.consts.append((f'k{self.n}', v))
    def lea(self, rd, to):          # address of any label in the program
        self.n += 1
        self.ldr(rd, f'k{self.n}')
        self.consts.append((f'k{self.n}', to))
    def finish(self):
        for n in self.first: self.swi(WriteI + n)
        self.swi(WriteS); self.text(self.name + ' passed'); self.swi(NewLine); self.swi(Exit)
        self.label('fail')
        for n in self.first: self.swi(WriteI + n)
        self.swi(WriteS); self.text(self.name + ' test ')
        self.movr(0, 9); self.swi(WriteC)
        self.swi(WriteS); self.text(' failed'); self.swi(NewLine); self.swi(Exit)
        self.pool()
    def pool(self):                 # the numbers so far; a long program has several
        for k, v in self.consts:
            self.label(k)
            if isinstance(v, str):
                self.late.append((len(self.b), v)); v = 0
            self.w(v)
        self.consts = []
    def pool_here(self):            # between two checks
        self.n += 1; after = f'p{self.n}'
        self.b_(after); self.pool(); self.label(after)
    def done(self):
        for at, v in self.late:
            struct.pack_into('<I', self.b, at, 0x8000 + self.labels[v])
        return super().done()

def switest():
    """Prints 'SWI tests passed <arguments>' or 'SWI test <letter> failed'."""
    a = Asm()
    def check(letter, bad):         # branch to fail with the letter if `bad`
        a.mov(9, ord(letter)); a.b_('fail', bad)
    # A: output calls return r0-r3, r11 and r12 unchanged
    regs = (1, 2, 3, 11, 12)
    a.mov(0, ord('='))
    for r in regs:
        a.mov(r, 0x40 + r)
    a.swi(WriteC); a.swi(WriteI + ord('=')); a.swi(NewLine)
    a.cmp(0, ord('=')); check('A', NE)
    for r in regs:
        a.cmp(r, 0x40 + r); check('A', NE)
    # B: an unknown SWI in the X form comes back with V set and its error
    a.swi(X | 0x3FFF); check('B', VC)
    a.ldrr(1, 0); a.ldr(2, 'nosuch'); a.cmpr(1, 2); check('B', NE)
    # C: OS_ReadUnsigned is &21; V is clear on success
    a.mov(0, 10); a.adr(1, 'num'); a.swi(X | ReadUnsigned); check('C', VS)
    a.ldr(3, 'n1234'); a.cmpr(2, 3); check('C', NE)
    # D: OS_Write0 returns r0 after the NUL
    a.adr(0, 'eq'); a.movr(4, 0); a.swi(Write0); a.w(0xE0400004)   # SUB r0,r0,r4
    a.cmp(0, 3); check('D', NE)
    # OS_WriteS: text in line, execution resumes after it
    a.swi(WriteS); a.text(' SWI tests passed ')
    # OS_GetEnv: print the command line
    a.swi(GetEnv); a.swi(Write0); a.swi(NewLine); a.swi(Exit)
    a.label('fail')
    a.swi(WriteS); a.text('SWI test ')
    a.movr(0, 9); a.swi(WriteC)
    a.swi(WriteS); a.text(' failed'); a.swi(NewLine); a.swi(Exit)
    a.label('nosuch'); a.w(NoSuchSWI)
    a.label('n1234'); a.w(1234)
    a.label('num'); a.text('1234')
    a.label('eq'); a.text('==')
    return a.done()

def generr():
    """An error the program does not handle must stop it and print the text."""
    a = Asm()
    a.adr(0, 'err'); a.swi(GenerateError)
    a.swi(WriteS); a.text('still running'); a.swi(Exit)
    a.label('err'); a.w(42); a.text('Error from a program')
    return a.done()

def badswi():
    """An unknown SWI without the X bit must stop the program."""
    a = Asm()
    a.swi(0x3FFF); a.swi(WriteS); a.text('still running'); a.swi(Exit)
    return a.done()

def returns():
    """Ends with MOV pc,r14 instead of OS_Exit."""
    a = Asm()
    a.movr(4, 14); a.swi(WriteS); a.text('returning'); a.swi(NewLine)
    a.w(0xE1A0F004)
    return a.done()

def fault():
    """Reads the IOC from USR mode: a data abort."""
    a = Asm()
    a.w(0xE3A01632)                 # MOV r1,#&3200000
    a.ldrr(0, 1); a.swi(WriteS); a.text('still running'); a.swi(Exit)
    return a.done()

def undef():
    """Runs an undefined instruction."""
    a = Asm()
    a.w(0xE6000010); a.swi(WriteS); a.text('still running'); a.swi(Exit)
    return a.done()

def filetest():
    """Reads files through every documented file call.  The disc has a 1 KB
    file Data holding the bytes 0-255 four times."""
    a = Checks('Files')
    # A: OS_Find opens for reading; r1 and the rest are preserved
    a.mov(0, 0x40); a.lea(1, 'data'); a.swi(Find)
    a.cmp(0, 0); a.check('A', EQ); a.movr(10, 0); a.movr(1, 0)
    # B: OS_BGet takes the handle in r1 and returns C clear
    for want in (0, 1, 2):
        a.swi(BGet); a.check('B', CS); a.cmp(0, want); a.check('B', NE)
        a.cmpr(1, 10); a.check('B', NE)
    # C: OS_Args: pointer, extent, set pointer, end of file, allocation
    a.mov(0, 0); a.swi(Args); a.eq('C', 2, 3)
    a.mov(0, 2); a.swi(Args); a.eq('C', 2, 1024)
    a.mov(0, 1); a.eq('C', 2, 1024); a.sub(2, 2, 1); a.swi(Args)
    a.mov(0, 5); a.swi(Args); a.eq('C', 2, 0)
    a.swi(BGet); a.check('C', CS); a.eq('C', 0, 255)
    a.mov(0, 5); a.swi(Args); a.cmp(2, 0); a.check('C', EQ)
    a.mov(0, 4); a.swi(Args); a.eq('C', 2, 1024)
    # D: OS_BGet returns C set at the end, and an error the second time
    a.swi(BGet); a.check('D', CC)
    a.swi(X | BGet); a.check('D', VC); a.ldrr(2, 0); a.eq('D', 2, 0xDF)
    # E: OS_GBPB 3 reads 300 bytes from 250, across sector boundaries
    a.mov(0, 3); a.lea(2, 'buf'); a.movi(3, 300); a.mov(4, 250); a.swi(GBPB)
    a.check('E', CS); a.eq('E', 3, 0); a.eq('E', 4, 550)
    a.lea(5, 'buf'); a.w(0xE0420005); a.eq('E', 0, 300)      # SUB r0,r2,r5
    a.ldrb(0, 5, 0); a.eq('E', 0, 250); a.ldrb(0, 5, 6); a.eq('E', 0, 0)
    a.ldrb(0, 5, 299); a.eq('E', 0, 549 & 255); a.ldrb(0, 5, 300); a.eq('E', 0, 0)
    # F: OS_GBPB 4 stops at the end: C set, r3 = bytes not read
    a.mov(0, 1); a.movi(2, 1020); a.swi(Args)
    a.mov(0, 4); a.lea(2, 'buf'); a.mov(3, 10); a.swi(GBPB)
    a.check('F', CC); a.eq('F', 3, 6)
    # G: a file open for reading refuses OS_BPut
    a.mov(0, 65); a.swi(X | BPut); a.check('G', VC); a.ldrr(2, 0); a.eq('G', 2, 0xC1)
    # H: closing; a closed handle is an error
    a.mov(0, 0); a.swi(Find); a.swi(X | BGet); a.check('H', VC)
    a.ldrr(2, 0); a.eq('H', 2, 0xDE)
    # I: a missing file gives handle 0 without an error
    a.mov(0, 0x40); a.lea(1, 'none'); a.swi(X | Find); a.check('I', VS); a.eq('I', 0, 0)
    # J: OS_File 5: type, load, exec, length, attributes (name ended by CR)
    a.mov(0, 5); a.lea(1, 'datacr'); a.swi(File); a.eq('J', 0, 1)
    a.eq('J', 2, 0xFFFFFD00); a.eq('J', 4, 1024); a.eq('J', 5, 3)
    a.mov(0, 5); a.lea(1, 'docs'); a.swi(File); a.eq('J', 0, 2)
    a.mov(0, 5); a.lea(1, 'none'); a.swi(X | File); a.check('J', VS); a.eq('J', 0, 0)
    # K: OS_File 255 loads to r2 and writes nothing past the end
    a.mov(0, 255); a.lea(1, 'note'); a.lea(2, 'buf'); a.mov(3, 0); a.swi(File)
    a.eq('K', 0, 1); a.eq('K', 4, 20)
    a.lea(5, 'buf'); a.ldrb(0, 5, 0); a.eq('K', 0, ord('A'))
    a.ldrb(0, 5, 20); a.eq('K', 0, (250 + 20) & 255)
    # L: OS_GBPB 9: names matching a pattern
    a.mov(0, 9); a.lea(1, 'root'); a.lea(2, 'buf'); a.mov(3, 5); a.mov(4, 0)
    a.movi(5, 256); a.lea(6, 'pat'); a.swi(GBPB); a.check('L', CC); a.eq('L', 3, 2)
    a.cmn(4, 1); a.check('L', NE)
    a.same('L', 'buf', 'data')
    # M: OS_GBPB 10: one record at a time, 20 bytes and the name
    a.mov(0, 10); a.lea(1, 'root'); a.lea(2, 'buf'); a.mov(3, 1); a.mov(4, 0)
    a.movi(5, 256); a.lea(6, 'data'); a.swi(GBPB); a.eq('M', 3, 1)
    a.lea(5, 'buf')
    for off, v in ((0, 0xFFFFFD00), (8, 1024), (12, 3), (16, 1)):
        a.ldri(0, 5, off); a.eq('M', 0, v)
    a.same('M', 'buf20', 'data')
    a.finish()
    for n, t in (('data', 'Data'), ('datacr', 'Data\r'), ('none', 'NoFile'), ('docs', 'Docs'),
                 ('note', '$.Docs.Note'), ('root', '$'), ('pat', 'D*')):
        a.label(n); a.text(t)
    a.label('buf'); a.b += bytes(20); a.label('buf20'); a.b += bytes(600)
    return a.done()

def vartest():
    """System variables: strings, numbers, length, deletion, errors."""
    a = Checks('Variables')
    def read(name, size=64, typ=0, x=0):
        a.lea(0, name); a.lea(1, 'buf'); a.movi(2, size); a.mov(3, 0); a.mov(4, typ)
        a.swi(x | ReadVarVal)
    def terminate():                    # STRB r3,[r1,r2] with r3 = 0
        a.mov(3, 0); a.w(0xE7C13002)
    # A: a string comes back unchanged with its length and type
    a.lea(0, 'name'); a.lea(1, 'value'); a.mov(2, 11); a.mov(3, 0); a.mov(4, 0); a.swi(SetVarVal)
    read('name'); a.eq('A', 2, 11); a.eq('A', 4, 0); terminate(); a.same('A', 'buf', 'value')
    # B: names match in either case and with wildcards
    read('lower'); a.eq('B', 2, 11); read('wild'); a.eq('B', 2, 11)
    # C: a number is four bytes, or decimal text with r4 = 3
    a.lea(0, 'num'); a.lea(1, 'n'); a.mov(2, 4); a.mov(3, 0); a.mov(4, 1); a.swi(SetVarVal)
    read('num'); a.eq('C', 4, 1); a.eq('C', 2, 4); a.lea(5, 'buf'); a.ldrr(0, 5)
    a.eq('C', 0, -1230 & 0xFFFFFFFF)
    read('num', typ=3); a.eq('C', 2, 5); a.eq('C', 4, 0); terminate(); a.same('C', 'buf', 'ntext')
    # D: r2 negative asks for the length: r2 = NOT length
    a.lea(0, 'name'); a.mov(1, 0); a.mov(2, 0); a.sub(2, 2, 1); a.mov(3, 0); a.mov(4, 0)
    a.swi(X | ReadVarVal); a.eq('D', 2, ~11 & 0xFFFFFFFF)
    # E: a buffer that is too small is filled, with an error
    read('name', size=4, x=X); a.check('E', VC); a.ldrr(5, 0); a.eq('E', 5, 0x1E4)
    # F: r2 negative deletes; reading it is then an error
    a.lea(0, 'name'); a.mov(2, 0); a.sub(2, 2, 1); a.mov(3, 0); a.mov(4, 0); a.swi(SetVarVal)
    read('name', x=X); a.check('F', VC); a.ldrr(5, 0); a.eq('F', 5, 0x124)
    a.finish()
    for n, t in (('name', 'Test$Name'), ('lower', 'test$name'), ('wild', 'Test$N*'),
                 ('value', 'Hello there'), ('num', 'Test$Num'), ('ntext', '-1230')):
        a.label(n); a.text(t)
    a.label('n'); a.w(-1230)
    a.label('buf'); a.b += bytes(64)
    return a.done()

def linetest():
    """Echoes a line read with OS_ReadLine (at most 8 characters, space-z)."""
    a = Asm()
    a.swi(WriteS); a.text('Name? ')
    a.adr(0, 'buf'); a.mov(1, 8); a.mov(2, 32); a.mov(3, ord('z')); a.swi(ReadLine)
    a.b_('escape', CS)
    a.movr(4, 1)
    a.swi(WriteS); a.text('Read [')
    a.adr(0, 'buf'); a.movr(1, 4); a.swi(WriteN)
    a.swi(WriteS); a.text(']')
    a.adr(0, 'buf'); a.w(0xE7D00004); a.cmp(0, 13)      # LDRB r0,[r0,r4]
    a.b_('end', EQ); a.swi(WriteS); a.text(' without CR')
    a.label('end'); a.swi(NewLine); a.swi(Exit)
    a.label('escape'); a.swi(NewLine); a.swi(WriteS); a.text('Escape'); a.swi(NewLine); a.swi(Exit)
    a.label('buf'); a.b += bytes(12)
    return a.done()

def handler():
    """Catches its own error with OS_Control, then exits through OS_Exit."""
    a = Checks('Handler')
    a.mov(0, 0); a.mov(1, 0); a.mov(2, 0); a.mov(3, 0); a.swi(Control)
    a.movr(10, 0); a.movr(11, 1)                # old handler and buffer
    a.lea(0, 'caught'); a.lea(1, 'buf'); a.mov(2, 0); a.mov(3, 0); a.swi(Control)
    a.cmpr(0, 10); a.check('A', NE)              # the old values come back
    a.lea(0, 'err'); a.label('raise'); a.swi(GenerateError)
    a.check('B', AL)                            # not reached
    a.label('caught')                           # USR mode, r10 and r11 intact
    a.w(0xE1A0600F); a.w(0xE2066003); a.eq('C', 6, 0)      # MOV r6,pc; AND r6,r6,#3
    a.lea(7, 'buf'); a.ldri(0, 7, 4); a.eq('D', 0, 0x1234)
    a.ldri(0, 7, 0); a.lea(1, 'raise'); a.add(1, 1, 4); a.cmpr(0, 1); a.check('E', NE)
    a.same('F', 'buf8', 'errtext')
    a.movr(0, 10); a.movr(1, 11); a.mov(2, 0); a.mov(3, 0); a.swi(Control)
    a.lea(7, 'caught'); a.cmpr(0, 7); a.check('G', NE)
    # With the old handler back, an error stops the program again
    a.swi(WriteS); a.text('Handler passed'); a.swi(NewLine)
    a.lea(0, 'err'); a.swi(GenerateError)
    a.finish()
    a.label('err'); a.w(0x1234); a.label('errtext'); a.text('Caught error')
    a.label('buf'); a.b += bytes(8); a.label('buf8'); a.b += bytes(252)
    return a.done()

def exittest():
    """OS_Exit enters the exit handler in USR mode with its r12 value."""
    a = Checks('Exit handler')
    a.mov(0, 11); a.lea(1, 'leaving'); a.mov(2, 77); a.mov(3, 0); a.swi(ChangeEnvironment)
    a.swi(Exit)
    a.label('leaving')
    a.eq('A', 12, 77)
    a.w(0xE1A0600F); a.w(0xE2066003); a.eq('B', 6, 0)      # MOV r6,pc; AND r6,r6,#3
    a.finish()
    return a.done()

def counter(a, name, tail=0xE1A0F00E):
    """A routine that adds 1 to the word at r12, then does `tail` (default:
    MOV pc,r14)."""
    a.label(name)
    a.w(0xE92D0003); a.w(0xE59C0000); a.add(0, 0, 1); a.w(0xE58C0000)
    a.w(0xE8BD0003); a.w(tail)

def irqtest():
    """Interrupts while a program runs: every wait here is a loop that calls
    no SWI, so only an interrupt can change the counters."""
    a = Checks('IrqTest')
    waits = [0]
    def clear(n):
        a.lea(12, n); a.mov(0, 0); a.w(0xE58C0000)
    def wait(n, count, letter):         # until word n >= count, or give up
        waits[0] += 1; w = f'w{waits[0]}'
        a.lea(12, n); a.movi(7, 0x100000)
        a.label(w); a.w(0xE59C0000); a.cmp(0, count); a.b_(w + 'x', CS)
        a.w(0xE2577001); a.b_(w, NE); a.check(letter, AL)
        a.label(w + 'x')
    def spin(n=0x40000):
        waits[0] += 1; a.movi(7, n)
        a.label(f'w{waits[0]}'); a.w(0xE2577001); a.b_(f'w{waits[0]}', NE)
    def routine(to, n):
        a.lea(1, to); a.lea(2, n)
    # A: OS_CallEvery; the interval is r0 + 1 centiseconds
    a.mov(0, 0); routine('count', 'n1'); a.swi(CallEvery)
    a.swi(ReadMonotonicTime); a.movr(10, 0)
    wait('n1', 20, 'A')
    # B: the centisecond clock kept the same time
    a.swi(ReadMonotonicTime); a.w(0xE040000A)       # SUB r0,r0,r10
    a.cmp(0, 18); a.check('B', CC); a.cmp(0, 23); a.check('B', CS)
    # C: OS_RemoveTickerEvent stops it
    a.lea(0, 'count'); a.lea(1, 'n1'); a.swi(RemoveTickerEvent)
    clear('n1'); spin(); a.lea(12, 'n1'); a.w(0xE59C0000); a.cmp(0, 0); a.check('C', NE)
    # D: OS_CallAfter calls once
    a.mov(0, 3); routine('count', 'n1'); a.swi(CallAfter)
    wait('n1', 1, 'D'); spin(); a.w(0xE59C0000); a.cmp(0, 1); a.check('D', NE)
    # E: TickerV, claimed and released
    clear('n1'); a.mov(0, TickerV); routine('count', 'n1'); a.swi(Claim)
    wait('n1', 5, 'E')
    a.mov(0, TickerV); routine('count', 'n1'); a.swi(Release)
    clear('n1'); spin(); a.lea(12, 'n1'); a.w(0xE59C0000); a.cmp(0, 0); a.check('E', NE)
    a.mov(0, TickerV); routine('count', 'n1'); a.swi(X | Release); a.check('E', VC)
    a.mov(0, 0x24); a.swi(X | Claim); a.check('E', VC)
    # F: vertical sync events reach the event handler, unless EventV keeps them
    a.mov(0, 10); routine('event', 'n2'); a.mov(3, 0); a.swi(ChangeEnvironment)
    a.mov(0, 14); a.mov(1, 4); a.swi(Byte)
    wait('n2', 3, 'F')
    a.mov(0, EventV); routine('keep', 'n1'); a.swi(Claim)
    clear('n1'); wait('n1', 3, 'G')
    a.lea(12, 'n2'); a.w(0xE59C0000); a.movr(5, 0); spin()
    a.lea(12, 'n2'); a.w(0xE59C0000); a.cmpr(0, 5); a.check('G', NE)
    a.mov(0, EventV); routine('keep', 'n1'); a.swi(Release)
    a.mov(0, 13); a.mov(1, 4); a.swi(Byte)
    # H: OS_GenerateEvent only passes on an event that is enabled
    clear('n2'); a.mov(0, 9); a.swi(GenerateEvent)
    a.w(0xE59C0000); a.cmp(0, 0); a.check('H', NE)
    a.mov(0, 14); a.mov(1, 9); a.swi(Byte); a.mov(0, 9); a.swi(GenerateEvent)
    a.lea(12, 'n2'); a.w(0xE59C0000); a.cmp(0, 1); a.check('H', NE)
    # I: OS_IntOff holds interrupts back and OS_IntOn lets them in
    a.mov(0, 0); routine('count', 'n1'); a.swi(CallEvery); wait('n1', 1, 'I')
    a.swi(IntOff); clear('n1'); spin(); a.lea(12, 'n1'); a.w(0xE59C0000)
    a.movr(5, 0); a.swi(IntOn); a.cmp(5, 0); a.check('I', NE); wait('n1', 1, 'I')
    # J: an interrupt keeps all registers and the flags
    for r in range(15):
        if r != 13:
            a.mov(r, 0x40 + r)
    a.movi(0, 0x20000)
    a.label('hold'); a.w(0xE2500001); a.w(0x1AFFFFFD)   # SUBS r0,r0,#1; BNE
    a.check('J', NE)
    for r in (1, 2, 3, 4, 5, 6, 7, 8, 10, 11, 12, 14):
        a.cmp(r, 0x40 + r); a.check('J', NE)
    a.lea(0, 'count'); a.lea(1, 'n1'); a.swi(RemoveTickerEvent)
    # K: a callback, asked for from a ticker routine
    a.mov(0, 7); routine('callback', 'n2'); a.lea(3, 'regs'); a.swi(ChangeEnvironment)
    clear('n2'); a.mov(0, 1); routine('ask', 'n1'); a.swi(CallAfter)
    a.mov(6, 77); wait('n2', 1, 'K'); a.cmp(6, 77); a.check('K', NE)
    a.finish()
    counter(a, 'count')
    counter(a, 'keep', 0xE8BD8000)                      # LDMFD r13!,{pc}
    counter(a, 'event')
    a.label('ask'); a.w(0xE92D4000); a.swi(SetCallBack); a.w(0xE8BD8000)
    a.label('callback'); a.w(0xE59C0000); a.add(0, 0, 1); a.w(0xE58C0000)
    a.adr(14, 'regs'); a.w(0xE8DE7FFF); a.w(0xE1A00000)  # LDMIA r14,{r0-r14}^
    a.w(0xE59EE03C); a.w(0xE1B0F00E)                    # LDR r14,[r14,#60]; MOVS pc,r14
    a.label('n1'); a.w(0); a.label('n2'); a.w(0)
    a.label('regs'); a.b += bytes(64)
    return a.done()

def vectest():
    """Software vectors: calls that a program sees, changes and answers."""
    a = Checks('Vectors')
    def vector(swi, number, to, r12='text'):
        a.mov(0, number); a.lea(1, to); a.lea(2, r12); a.swi(swi)
    # A: WrchV gets every character, however it is printed
    a.lea(4, 'text'); a.mov(0, 4); a.w(0xE5840000)
    vector(Claim, 3, 'collect'); a.swi(WriteS); a.text('One'); a.swi(NewLine)
    a.lea(0, 'two'); a.swi(Write0); a.lea(0, 'two'); a.mov(1, 2); a.swi(WriteN)
    a.swi(WriteI + ord('3')); a.mov(0, ord('4')); a.swi(WriteC)
    vector(Release, 3, 'collect'); a.lea(4, 'text'); a.w(0xE5940000); a.eq('A', 0, 4 + 11)
    a.lea(1, 'text'); a.add(1, 1, 4); a.lea(2, 'want'); a.mov(3, 11); a.call('same')
    # B: ByteV answers one call, fails one and passes the others on
    vector(Claim, 6, 'bytev'); a.mov(0, 0xEE); a.mov(1, 0); a.mov(2, 9); a.swi(X | Byte)
    a.check('B', CC); a.eq('B', 1, 77); a.eq('B', 2, 9)
    a.mov(0, 0xED); a.swi(X | Byte); a.check('B', VC); a.ldrr(1, 0); a.eq('B', 1, 0x123)
    a.mov(0, 129); a.mov(1, 0); a.mov(2, 0xFF); a.swi(X | Byte); a.check('B', VS); a.eq('B', 1, 0xA1)
    # C: OS_CallAVector, with and without a claimant
    a.mov(9, 6); a.mov(0, 0xEE); a.swi(X | CallAVector); a.check('C', VS); a.eq('C', 1, 77)
    vector(Release, 6, 'bytev')
    a.mov(9, 6); a.mov(0, 129); a.mov(1, 0); a.mov(2, 0xFF); a.swi(X | CallAVector); a.eq('C', 1, 0xA1)
    a.mov(9, 0x30); a.swi(X | CallAVector); a.check('C', VC)
    # D: UKSWIV gets a SWI that does not exist
    a.mov(0, 5); a.swi(X | 0x5F00F); a.check('D', VC); vector(Claim, 0x18, 'unknown')
    a.mov(0, 5); a.swi(X | 0x5F00F); a.check('D', VS); a.eq('D', 0, 6)
    a.swi(X | 0x5F00E); a.check('D', VC); a.ldrr(1, 0); a.eq('D', 1, 0x1E6)
    vector(Release, 0x18, 'unknown'); a.swi(X | 0x5F00F); a.check('D', VC)
    a.finish()
    a.label('same'); a.w(0xE4D10001); a.w(0xE4D24001); a.cmpr(0, 4); a.b_('fail', NE)
    a.w(0xE2533001); a.w(0x1AFFFFF9); a.w(0xE1A0F00E)
    a.label('collect'); a.w(0xE59CA000); a.w(0xE7CC000A); a.w(0xE28AA001); a.w(0xE58CA000)
    a.w(0xE8BD8000)
    a.label('bytev'); a.cmp(0, 0xEE); a.w(0x03A0104D); a.w(0x08BD8000)   # MOVEQ; LDMEQFD {pc}
    a.cmp(0, 0xED); a.w(0x11A0F00E); a.adr(0, 'error'); a.w(0xE8BD4000); a.w(0xE39EF201)
    a.label('unknown'); a.ldr(10, 'number'); a.cmpr(11, 10); a.w(0x11A0F00E)
    a.add(0, 0, 1); a.cmp(0, 0); a.w(0xE8BD8000)
    a.label('number'); a.w(0x5F00F); a.label('error'); a.w(0x123); a.text('Odd')
    a.label('text'); a.b += bytes(64); a.label('two'); a.b += b'2b\0'
    a.label('want'); a.b += b'One\n\r2b2b34'; a.b += bytes(-len(a.b) % 4)
    return a.done()

def kerneltest():
    """Kernel calls from &4B up, and OS_SetEnv."""
    a = Checks('Kernel')
    # A: a call that fails keeps all registers but r0
    for r in range(1, 9): a.mov(r, r)
    a.swi(X | 0x5F); a.check('A', VC)
    for r in range(1, 9): a.eq('A', r, r)
    # B: OS_SetEnv reads the handlers and sets one
    for r in range(8): a.mov(r, 0)
    a.swi(X | SetEnv); a.check('B', VS); a.eq('B', 3, 0); a.cmpr(1, 2); a.check('B', NE)
    for r in range(8): a.mov(r, 0)
    a.lea(4, 'count'); a.swi(X | SetEnv); a.movr(6, 4)
    a.mov(0, 1); a.mov(1, 0); a.mov(2, 0); a.mov(3, 0); a.swi(X | ChangeEnvironment)
    a.lea(5, 'count'); a.cmpr(1, 5); a.check('B', NE)
    a.mov(0, 1); a.movr(1, 6); a.swi(X | ChangeEnvironment)
    # C: memory: pages, areas, the size of the screen
    a.swi(X | ReadMemMapInfo); a.check('C', VS); a.eq('C', 1, 128); a.movr(5, 0)
    a.mov(0, 1); a.swi(X | ReadDynamicArea); a.check('C', VS)
    a.w(0xE1A05205); a.w(0xE2855901); a.cmpr(1, 5); a.check('C', NE)    # 1/8 of the memory, and RMASize
    a.mov(0, 2); a.swi(X | ReadDynamicArea); a.eq('C', 1, 163840)
    a.mov(0, 9); a.swi(X | ReadDynamicArea); a.check('C', VC)
    a.mov(0, 0); a.swi(X | ReadSysInfo); a.eq('C', 0, 163840)
    a.mov(0, 6); a.swi(X | ReadSysInfo); a.check('C', VC)
    # D: OS_ReadDefaultHandler, OS_ChangedBox, OS_SerialOp, OS_PrintChar
    a.mov(0, 6); a.swi(X | ReadDefaultHandler); a.check('D', VS)
    a.w(0xE1A01C21); a.eq('D', 1, 3); a.eq('D', 2, 0)   # in the ROM
    a.mov(0, 1); a.swi(X | ChangedBox); a.eq('D', 0, 0); a.ldrr(4, 1); a.eq('D', 4, 1)
    a.swi(0x100 + ord('.')); a.swi(0x100 + 127)          # one character at the left
    a.mov(0, 0); a.swi(X | ChangedBox); a.eq('D', 0, 1); a.w(0xE591400C); a.eq('D', 4, 7)
    a.mov(0, 3); a.mov(1, 65); a.swi(X | SerialOp); a.check('D', CC)
    a.mov(0, 9); a.swi(X | SerialOp); a.check('D', VC)
    # E: OS_Confirm, with the answer put in the keyboard buffer
    def confirm(key):
        a.mov(0, 138); a.mov(1, 0); a.mov(2, ord(key)); a.swi(X | Byte); a.swi(X | Confirm)
    confirm('Y'); a.check('E', NE); a.eq('E', 0, ord('y'))
    confirm('n'); a.check('E', EQ); a.eq('E', 0, ord('n')); confirm('Q'); a.check('E', CS)
    # F: OS_AddCallBack calls once, in order
    a.lea(0, 'count'); a.lea(1, 'n1'); a.swi(X | AddCallBack); a.lea(12, 'n1'); a.ldrr(0, 12)
    a.eq('F', 0, 1); a.swi(X | IntOn); a.ldrr(0, 12); a.eq('F', 0, 1)
    # G: OS_ClaimDeviceVector: timer 1 of the IOC, 100 times a second
    a.mov(0, 6); a.lea(1, 'timer'); a.lea(2, 'n2'); a.swi(X | ClaimDeviceVector); a.check('G', VS)
    def ioc(r, v): a.mov(0, v); a.w(0xE5C40000 | r)     # STRB r0,[r4,#r]
    def mask(op):
        a.swi(EnterOS); a.movi(4, 0x3200000)
        if op == 0xE3800040: ioc(0x50, 0x20); ioc(0x54, 0x4E); ioc(0x58, 0); ioc(0x14, 0x40)
        a.w(0xE5D40018); a.w(op); a.w(0xE5C40018)       # ORR or BIC r0,r0,#&40
        a.w(0xE33FF000); a.w(0xE1A00000)                # TEQP pc,#0
    mask(0xE3800040); a.lea(12, 'n2'); a.movi(7, 0x100000)
    a.label('wait'); a.ldrr(0, 12); a.cmp(0, 5); a.b_('five', CS)
    a.w(0xE2577001); a.b_('wait', NE); a.check('G', AL); a.label('five')
    mask(0xE3C00040); a.mov(0, 6); a.lea(1, 'timer'); a.lea(2, 'n2')
    a.swi(X | ReleaseDeviceVector); a.check('G', VS); a.swi(X | ReleaseDeviceVector); a.check('G', VC)
    # H: OS_DelinkApplication and OS_RelinkApplication
    a.lea(0, 'n1'); a.mov(1, 16); a.swi(X | DelinkApplication); a.check('H', VS)
    a.lea(0, 'n1'); a.swi(X | RelinkApplication); a.check('H', VS)
    # I: OS_WriteEnv sets what OS_GetEnv gives
    a.lea(0, 'line'); a.lea(1, 'time'); a.swi(X | WriteEnv); a.check('I', VS)
    a.swi(GetEnv); a.ldrr(3, 0); a.lea(4, 'line'); a.ldrr(4, 4); a.cmpr(3, 4); a.check('I', NE)
    a.ldrr(3, 2); a.lea(4, 'time'); a.ldrr(4, 4); a.cmpr(3, 4); a.check('I', NE)
    # J: OS_CRC of all of "123456789" and of "1357", and nothing with a step of 0
    for size, step, crc in (9, 1, 0xBB3D), (8, 2, 0x75a8), (9, 0, 0):
        a.mov(0, 0); a.lea(1, 'digits'); a.add(2, 1, size); a.mov(3, step)
        a.swi(X | CRC); a.check('J', VS)
        a.mov(4, crc >> 8); a.w(0xE1A04404); a.add(4, 4, crc & 255)     # MOV r4,r4,LSL #8
        a.cmpr(0, 4); a.check('J', NE)
    a.finish()
    a.label('digits'); a.text('123456789'); a.label('line'); a.text('New line'); a.label('time'); a.b += bytes(range(1, 9))
    counter(a, 'count')
    a.label('timer'); a.mov(0, 0x40); a.w(0xE5C30014)   # STRB r0,[r3,#&14]
    a.w(0xE59C0000); a.add(0, 0, 1); a.w(0xE58C0000); a.w(0xE1A0F00E)
    a.label('n1'); a.b += bytes(16); a.label('n2'); a.w(0)
    return a.done()

def esctest():
    """Escape is noticed while the program runs and calls no SWI."""
    a = Checks('EscTest')
    a.mov(0, 0); a.mov(1, 0); a.lea(2, 'escape'); a.mov(3, 0); a.swi(Control)
    a.swi(WriteS); a.text('Press Escape'); a.swi(NewLine)
    a.lea(12, 'seen'); a.movi(7, 0x4000000)
    a.label('loop'); a.w(0xE59C0000); a.cmp(0, 0); a.b_('done', NE)
    a.w(0xE2577001); a.b_('loop', NE); a.check('A', AL)
    a.label('done'); a.swi(ReadC); a.check('B', CC); a.cmp(0, 27); a.check('B', NE)
    a.mov(0, 126); a.swi(Byte); a.cmp(1, 0xFF); a.check('C', NE)
    a.finish()
    a.label('escape'); a.w(0xE92D0003); a.adr(0, 'seen'); a.mov(1, 1); a.w(0xE5801000)
    a.w(0xE8BD0003); a.w(0xE1A0F00E)
    a.label('seen'); a.w(0)
    return a.done()

def clocktest():
    """OS_Word 1-4, 14 and 15, and OS_Byte 129."""
    a = Checks('Clocks')
    def word(n, block):
        a.mov(0, n); a.lea(1, block); a.swi(Word)
    def ticks(to):                      # to = OS_ReadMonotonicTime
        a.swi(ReadMonotonicTime); a.movr(to, 0)
    # A: the clock of OS_Word 1 counts on from what OS_Word 2 set
    word(2, 'time'); ticks(10)
    a.label('a'); word(1, 'buf'); a.lea(5, 'buf'); a.ldrb(4, 5, 4); a.cmp(4, 2); a.b_('a', NE)
    a.ldrr(4, 5); a.cmp(4, 30); a.check('A', CS)
    ticks(4); a.w(0xE044400A); a.cmp(4, 9); a.check('A', CC); a.cmp(4, 30); a.check('A', CS)
    # B: the interval timer gives event 5 when it gets to 0, and goes on
    a.mov(0, 10); a.lea(1, 'event'); a.lea(2, 'n'); a.mov(3, 0); a.swi(ChangeEnvironment)
    a.mov(0, 14); a.mov(1, 5); a.swi(Byte)
    word(4, 'minus10'); ticks(10); a.lea(12, 'n'); a.movi(7, 0x100000)
    a.label('b'); a.w(0xE59C0000); a.cmp(0, 0); a.b_('b2', NE); a.w(0xE2577001); a.b_('b', NE)
    a.check('B', AL); a.label('b2')
    ticks(4); a.w(0xE044400A); a.cmp(4, 9); a.check('B', CC); a.cmp(4, 13); a.check('B', CS)
    word(3, 'buf'); a.lea(5, 'buf'); a.ldrb(4, 5, 4); a.eq('B', 4, 0)
    a.mov(0, 13); a.mov(1, 5); a.swi(Byte)
    # C: the time of day as 5 bytes, set and read back; D: as text; E: as BCD
    a.mov(4, 3); a.lea(5, 'old'); a.w(0xE5C54003)      # STRB r4,[r5,#3]: reason 3
    a.mov(0, 14); a.lea(1, 'old'); a.add(1, 1, 3); a.swi(Word)
    word(15, 'leap'); a.mov(4, 3); a.lea(5, 'buf'); a.w(0xE5C54000); word(14, 'buf')
    a.lea(5, 'buf'); a.ldrr(4, 5); a.lea(6, 'leaplow'); a.ldrr(6, 6)
    a.w(0xE0444006); a.cmp(4, 20); a.check('C', CS); a.ldrb(4, 5, 4); a.eq('C', 4, 0x43)
    a.mov(4, 0); a.w(0xE5C54000); word(14, 'buf')
    a.lea(5, 'buf'); a.ldrb(4, 5, 24); a.eq('D', 4, 13)
    a.mov(4, 0); a.w(0xE5C54018); a.same('D', 'buf', 'text')
    a.lea(5, 'buf'); a.mov(4, 1); a.w(0xE5C54000); word(14, 'buf')
    a.lea(5, 'buf'); a.ldrr(4, 5); a.eq('E', 4, 0x07290292)
    a.ldri(4, 5, 4); a.w(0xE3C444FF); a.eq('E', 4, 0x305923)        # BIC r4,r4,#&FF000000
    # put the clock right again
    a.mov(4, 5); a.lea(5, 'old'); a.w(0xE5C54002)
    a.mov(0, 15); a.lea(1, 'old'); a.add(1, 1, 2); a.swi(Word)
    # F: OS_Byte 129 waits for a key as long as it is told
    ticks(10); a.mov(0, 129); a.mov(1, 20); a.mov(2, 0); a.swi(Byte)
    a.check('F', CC); a.eq('F', 2, 255)
    ticks(4); a.w(0xE044400A); a.cmp(4, 19); a.check('F', CC); a.cmp(4, 24); a.check('F', CS)
    # G: and gives the version of the operating system
    a.mov(0, 129); a.mov(1, 0); a.mov(2, 255); a.swi(Byte); a.eq('G', 1, 0xA1)
    a.finish()
    counter(a, 'event')
    # 23:59:30 on 29 February 1992, in centiseconds since 1900
    days = 92 * 365 + (91 // 4) + 59
    t = (days * 86400 + 86370) * 100
    a.label('time'); a.b += struct.pack('<IB3x', 0xFFFFFFFF - 9, 1)
    a.label('minus10'); a.b += struct.pack('<IB3x', 0xFFFFFFFF - 9, 0xFF)
    assert t >> 32 == 0x43, hex(t)
    a.label('leap'); a.b += b'\5' + struct.pack('<IB2x', t & 0xFFFFFFFF, t >> 32)
    a.label('leaplow'); a.w(t)
    a.label('text'); a.text('Sat,29 Feb 1992.23:59:30')
    a.label('n'); a.w(0); a.label('old'); a.b += bytes(8)
    a.label('buf'); a.b += bytes(32)
    return a.done()

def texttest():
    """OS_GSTrans, OS_EvaluateExpression, OS_SubstituteArgs and macros."""
    a = Checks('Texts')
    def trans(name, size=64, flags=0, x=0):     # buffer 'buf', ended by 0
        a.lea(0, name); a.lea(1, 'buf'); a.movi(2, size)
        if flags:
            a.imm(0x18, 2, 2, flags)
        a.swi(x | GSTrans)
    def end():
        a.mov(3, 0); a.w(0xE7C13002)            # STRB r3,[r1,r2]
    def setvar(name, value, typ):
        a.lea(0, name); a.lea(1, value); a.mov(2, 20); a.mov(3, 0); a.mov(4, typ); a.swi(SetVarVal)
    # A: every escape there is; r2 = the length and C is clear
    trans('all'); a.check('A', CS); a.eq('A', 2, 13)
    a.lea(5, 'buf'); a.ldrr(4, 5); a.eq('A', 4, 0x7F0D41 | 0x22 << 24)
    a.ldri(4, 5, 4); a.eq('A', 4, 0x8D627C3C); a.ldri(4, 5, 8); a.eq('A', 4, 0x67202078)
    # B: a space ends it, or a closing quote; r0 is after it
    trans('words', flags=0x20000000); a.eq('B', 2, 3); a.lea(5, 'words'); a.w(0xE0400005); a.eq('B', 0, 6)
    trans('quoted'); a.eq('B', 2, 4); end(); a.same('B', 'buf', 'inside')
    # C: too long for the buffer
    trans('words', size=4); a.check('C', CC); a.eq('C', 2, 4)
    # D: a string is translated when it is set, a macro when it is read
    setvar('x', 'one', 0); setvar('s', 'usex', 0); setvar('m', 'usex', 2); setvar('x', 'two', 0)
    trans('uses'); end(); a.same('D', 'buf', 'uses1')
    a.lea(0, 'm'); a.lea(1, 'buf'); a.mov(2, 64); a.mov(3, 0); a.mov(4, 3); a.swi(ReadVarVal)
    a.eq('D', 4, 0); end(); a.same('D', 'buf', 'uses2')
    # E: numbers and texts from OS_EvaluateExpression
    def value(name, x=0):
        a.lea(0, name); a.lea(1, 'buf'); a.mov(2, 64); a.swi(x | EvaluateExpression)
    value('e1'); a.eq('E', 1, 0); a.eq('E', 2, 0xFFFFFFFF & (1 + 2 * 3 - 0x40))
    value('e2'); a.eq('E', 2, 8); end(); a.same('E', 'buf', 'e2is')
    value('e3'); a.eq('E', 1, 0); a.eq('E', 2, 0xFFFFFFFF)
    # F: mistakes in it
    for e in ('f1', 'f2', 'f3'):
        value(e, x=X); a.check('F', VC)
    # G: words into a text; what it does not use is added, unless bit 31 is set
    for flag, length, want in ((0, 17, 'args1'), (0x80000000, 15, 'args2')):
        a.lea(0, 'args')
        if flag:
            a.w(0xE3800102)                     # ORR r0,r0,#&80000000
        a.lea(1, 'buf'); a.mov(2, 64); a.lea(3, 'use'); a.mov(4, 14); a.swi(SubstituteArgs)
        a.eq('G', 2, length); a.same('G', 'buf', want)
    for v in 'xsm':
        a.lea(0, v); a.mov(2, 0); a.sub(2, 2, 1); a.mov(3, 0); a.swi(SetVarVal)
    a.finish()
    for n, t in (('all', '<65>|M|?|"|<||b|!|M<120>  g<None>h'), ('words', '  abc def ghi'),
                 ('quoted', '"a ""b" c'), ('inside', 'a "b'), ('x', 'TT$X'), ('s', 'TT$S'),
                 ('m', 'TT$M'), ('one', '1st'), ('two', '2nd'), ('usex', 'is <TT$X>'),
                 ('uses', '<TT$S>,<TT$M>'), ('uses1', 'is 1st,is 2nd'), ('uses2', 'is 2nd'),
                 ('e1', '1 + 2*3 - (&3F+1)'), ('e2', '"<TT$X>, " + str(2 << 1) + "th" right 2'),
                 ('e2is', '2nd, 4th'), ('e3', 'TT$X = "2nd" and len "abc" >= 3 and not (7/2 <> 3)'),
                 ('args', 'a "b c" d e'), ('use', '%1-%0 100%% %2'),
                 ('args1', '"b c"-a 100% d e'), ('args2', '"b c"-a 100% d'),
                 ('f1', '1 +'), ('f2', '5 / 0'), ('f3', 'TT$None')):
        a.label(n); a.text(t)
    a.label('buf'); a.b += bytes(68)
    return a.done()

def bigprog(size=40 * 1024):
    """Longer than 32 KB: checks its own last word, then writes and reads all
    memory from its end to the limit given by OS_GetEnv."""
    a = Checks('Memory')
    a.swi(GetEnv); a.movr(10, 1)
    a.cmpi(10, 0x80000); a.check('A', CC)
    a.lea(1, 'last'); a.ldrr(0, 1); a.eq('B', 0, 0x600DF00D)
    a.lea(1, 'last'); a.label('fill'); a.w(0xE4811004); a.cmpr(1, 10); a.b_('fill', CC)
    a.lea(1, 'last'); a.label('test'); a.w(0xE4912004)     # STR/LDR ,[r1],#4
    a.sub(3, 1, 4); a.cmpr(2, 3); a.check('C', NE)
    a.cmpr(1, 10); a.b_('test', CC)
    a.finish()
    a.b += bytes(size - len(a.b)); a.label('last'); a.w(0x600DF00D)
    return a.done()

def writetest():
    """OS_File calls that change the disc.  Run on a scratch copy."""
    a = Checks('Writing')
    def info(letter, name, typ):
        a.mov(0, 5); a.lea(1, name); a.swi(File); a.eq(letter, 0, typ)
    # A: save a block with a load and execution address
    a.mov(0, 0); a.lea(1, 'one'); a.ldr(2, 'load'); a.ldr(3, 'exec')
    a.lea(4, 'block'); a.lea(5, 'blockend'); a.swi(File)
    info('A', 'one', 1); a.eq('A', 2, 0x8000); a.eq('A', 3, 0x8004); a.eq('A', 4, 300)
    # B: save with a type replaces it; the time stamp goes in load and exec
    a.mov(0, 10); a.lea(1, 'one'); a.movi(2, 0xFF0); a.lea(4, 'block'); a.lea(5, 'block8')
    a.swi(File); info('B', 'one', 1); a.eq('B', 4, 8)
    a.w(0xE1A02422); a.eq('B', 2, 0xFFFFF0)                # MOV r2,r2,LSR #8
    # C: write the load address, then the attributes
    a.mov(0, 2); a.lea(1, 'one'); a.ldr(2, 'load'); a.swi(File)
    a.mov(0, 4); a.lea(1, 'one'); a.mov(5, 0x0B); a.swi(File)
    info('C', 'one', 1); a.eq('C', 2, 0x8000); a.eq('C', 5, 0x0B)
    # D: a locked file cannot be deleted; unlocked it can, and is gone
    a.mov(0, 6); a.lea(1, 'one'); a.swi(X | File); a.check('D', VC)
    a.ldrr(2, 0); a.eq('D', 2, 0xC3)
    a.mov(0, 4); a.lea(1, 'one'); a.mov(5, 3); a.swi(File)
    a.mov(0, 6); a.lea(1, 'one'); a.swi(File); a.eq('D', 0, 1); a.eq('D', 4, 8)
    info('D', 'one', 0)
    # E: create a directory and save into it; it cannot be deleted while full
    a.mov(0, 8); a.lea(1, 'dir'); a.mov(4, 0); a.swi(File); info('E', 'dir', 2)
    a.mov(0, 10); a.lea(1, 'two'); a.movi(2, 0xFF0); a.lea(4, 'block'); a.lea(5, 'blockend')
    a.swi(File); info('E', 'two', 1); a.eq('E', 4, 300)
    a.mov(0, 6); a.lea(1, 'dir'); a.swi(X | File); a.check('E', VC)
    a.ldrr(2, 0); a.eq('E', 2, 0xB4)
    # F: what was saved loads back
    a.mov(0, 255); a.lea(1, 'two'); a.lea(2, 'buf'); a.mov(3, 0); a.swi(File)
    a.lea(5, 'buf'); a.ldri(0, 5, 0); a.eq('F', 0, 0x64636261)
    a.ldrb(0, 5, 299); a.eq('F', 0, ord('!')); a.ldrb(0, 5, 300); a.eq('F', 0, 0)
    a.finish()
    a.label('load'); a.w(0x8000); a.label('exec'); a.w(0x8004)
    for n, t in (('one', 'One'), ('dir', 'NewDir'), ('two', '$.NewDir.Two')):
        a.label(n); a.text(t)
    a.label('block'); a.b += b'abcdefgh'; a.label('block8'); a.b += bytes(291) + b'!'
    a.label('blockend'); a.label('buf'); a.b += bytes(304)
    return a.done()

OUT_BYTES = 10000
def out_contents():
    """What outtest() leaves in Docs.Out."""
    d = bytearray((i ^ i >> 8) & 255 for i in range(OUT_BYTES)) + bytes(1990)
    d[5] = ord('Z')
    return bytes(d) + b'abcdefgh' + bytes(52)

def outtest():
    """Writing to open files: OS_Find, OS_BPut, OS_Args, OS_GBPB."""
    a = Checks('Output')
    def args(reason, value=None):       # handle in r10; result in r2
        a.mov(0, reason); a.movr(1, 10)
        if value is not None:
            a.ldr(2, f'v{value}')
        a.swi(Args)
    def refused(letter, number):
        a.check(letter, VC); a.ldrr(5, 0); a.eq(letter, 5, number)
    # A: opening for output makes a file that is there, empty and open
    a.mov(0, 0x80); a.lea(1, 'out'); a.swi(Find); a.movr(10, 0)
    a.cmp(0, 0); a.check('A', EQ)
    a.mov(0, 5); a.lea(1, 'out'); a.swi(File); a.eq('A', 0, 1); a.eq('A', 4, 0)
    # B: OS_BPut keeps its registers and moves the pointer and extent
    a.mov(4, 0); a.ldr(3, f'v{OUT_BYTES}')
    a.label('put'); a.w(0xE0240424); a.movr(1, 10); a.swi(BPut)    # EOR r0,r4,r4,LSR #8
    a.cmpr(1, 10); a.check('B', NE)
    a.add(4, 4, 1); a.cmpr(4, 3); a.b_('put', CC)
    args(0); a.eq('B', 2, OUT_BYTES); args(2); a.eq('B', 2, OUT_BYTES)
    # C: it cannot be opened again, deleted or read past the end
    a.mov(0, 0x40); a.lea(1, 'out'); a.swi(X | Find); refused('C', 0xC2)
    a.mov(0, 6); a.lea(1, 'out'); a.swi(X | File); refused('C', 0xC2)
    a.movr(1, 10); a.swi(BGet); a.check('C', CC)
    # D: overwrite one byte in the middle; the extent stays
    args(1, 5); a.mov(0, ord('Z')); a.movr(1, 10); a.swi(BPut)
    args(2); a.eq('D', 2, OUT_BYTES)
    # E: OS_GBPB past the end fills the gap with zeros
    a.mov(0, 1); a.movr(1, 10); a.lea(2, 'text'); a.mov(3, 8); a.ldr(4, 'v11990'); a.swi(GBPB)
    a.eq('E', 3, 0); a.eq('E', 4, 11998); a.lea(5, 'text8'); a.cmpr(2, 5); a.check('E', NE)
    # F: the pointer and the extent can be moved past the end, and back
    args(1, 12500); args(2); a.eq('F', 2, 12500)
    args(3, 12050); args(2); a.eq('F', 2, 12050); args(0); a.eq('F', 2, 12050)
    # G: a second file, written a byte at a time in turn with the first
    a.mov(0, 0x80); a.lea(1, 'two'); a.swi(Find); a.movr(11, 0)
    args(1, 12040); a.mov(4, 0)
    a.label('turn'); a.movr(0, 4); a.movr(1, 11); a.swi(BPut)
    a.mov(0, 0); a.movr(1, 10); a.cmp(4, 10); a.swi(BPut, CC)
    a.add(4, 4, 1); a.cmpi(4, 0x400); a.b_('turn', CC)
    args(2); a.eq('G', 2, 12050)
    a.mov(0, 0); a.movr(1, 11); a.swi(Find)
    a.mov(0, 0); a.movr(1, 10); a.swi(Find)
    # H: closed: the catalogue has the length, the handle is no longer valid
    a.mov(0, 5); a.lea(1, 'out'); a.swi(File); a.eq('H', 4, 12050)
    a.mov(0, 5); a.lea(1, 'two'); a.swi(File); a.eq('H', 4, 0x400)
    a.mov(0, 0); a.movr(1, 10); a.swi(X | BPut); refused('H', 0xDE)
    # I: a file open for input cannot be written
    a.mov(0, 0x40); a.lea(1, 'two'); a.swi(Find); a.movr(10, 0)
    a.mov(0, 0); a.movr(1, 10); a.swi(X | BPut); refused('I', 0xC1)
    a.mov(0, 0); a.movr(1, 10); a.swi(Find)
    # J: update: add to the end, then read from the start
    a.mov(0, 0xC0); a.lea(1, 'two'); a.swi(Find); a.movr(10, 0)
    args(1, 0x400); a.mov(0, ord('!')); a.movr(1, 10); a.swi(BPut)
    args(1, 5); a.movr(1, 10); a.swi(BGet); a.eq('J', 0, 5)
    args(1, 0x400); a.movr(1, 10); a.swi(BGet); a.eq('J', 0, ord('!'))
    a.mov(0, 0); a.mov(1, 0); a.swi(Find)
    # K: a file that is not there cannot be updated
    a.mov(0, 0xC0); a.lea(1, 'none'); a.swi(Find); a.eq('K', 0, 0)
    # L: an empty file
    a.mov(0, 0x80); a.lea(1, 'empty'); a.swi(Find); a.movr(1, 0); a.mov(0, 0); a.swi(Find)
    a.mov(0, 0x40); a.lea(1, 'empty'); a.swi(Find); a.movr(1, 0); a.swi(BGet); a.check('L', CC)
    a.mov(0, 0); a.swi(Find)
    a.finish()
    for v in (5, 0x400, OUT_BYTES, 11990, 12040, 12050, 12500):
        a.label(f'v{v}'); a.w(v)
    for n, t in (('out', 'Docs.Out'), ('two', 'Two2'), ('none', 'Docs.None'), ('empty', 'Empty')):
        a.label(n); a.text(t)
    a.label('text'); a.b += b'abcdefgh'; a.label('text8'); a.w(0)
    return a.done()

def testmodule():
    """A relocatable module: workspace, commands, SWIs, a service call and
    start code.  It refuses to start with parameters that begin with F."""
    a = Asm()
    for to in ('start', 'init', 'final', 'service', 'title', 'help', 'commands'):
        a.at(to)
    a.w(TestSWI); a.at('swi'); a.at('names')
    a.label('title'); a.text('TestMod')
    a.label('help'); a.text('TestMod\t1.23 (25 Dec 2026)')
    a.label('names'); a.text('TestMod\0Add\0Fail\0Say\0')
    a.label('commands')
    for name, code, info, syntax, text in (
            ('Params', 'params', 0x00030001, 'syntax', 'about'),
            ('ModFail', 'modfail', 0, 'none', 'about2')):
        a.text(name); a.at(code); a.w(info)
        a.at(syntax) if syntax != 'none' else a.w(0)
        a.at(text)
    a.w(0)
    a.label('syntax'); a.text('Syntax: *Params <one> [<two> [<three>]]')
    a.label('about')
    a.text('*Params shows its parameters.\rSyntax: *Params <one> [<two> [<three>]]')
    a.label('about2'); a.text('*ModFail gives an error.')
    a.label('start')                        # USR mode, r0 = parameters
    a.movr(4, 0)
    a.swi(WriteS); a.text('TestMod runs with '); a.movr(0, 4); a.swi(Write0)
    a.swi(NewLine); a.swi(Exit)
    a.label('init')
    a.w(0xE92D4000)                         # STMFD r13!,{r14}
    a.swi(X | 0x5F)                         # unknown: only sets V
    a.ldrb(0, 10, 0); a.cmp(0, ord('F')); a.b_('refuse', EQ)
    a.mov(0, 6); a.mov(3, 16); a.swi(X | Module)
    a.w(0x68BD8000)                         # LDMVSFD r13!,{pc}
    a.w(0xE58C2000); a.mov(0, 0); a.w(0xE5820000)
    a.w(0xE8FD8000)                         # LDMFD r13!,{pc}^
    a.label('refuse'); a.adr(0, 'error2'); a.w(0xE8BD4000)
    a.w(0xE39EF201)                         # ORRS pc,r14,#V
    a.label('final')
    a.w(0xE92D4000); a.swi(X | WriteS); a.text('TestMod ends')
    a.swi(X | NewLine); a.w(0xE8FD8000)
    a.label('service')
    a.cmp(1, 0x27); a.b_('reset', EQ)
    a.cmp(1, 0x99); a.w(0x11B0F00E)         # MOVNES pc,r14
    a.mov(1, 0); a.add(2, 2, 1); a.w(0xE1B0F00E)
    a.label('swi')
    a.cmp(11, 1); a.b_('fail', EQ); a.b_('say', CS)
    a.w(0xE0800001)                         # Add: r0 = r0 + r1, and counts
    a.w(0xE59CA000); a.w(0xE59AB000); a.add(11, 11, 1); a.w(0xE58AB000)
    a.w(0xE1B0F00E)
    a.label('fail'); a.adr(0, 'error'); a.w(0xE39EF201)
    a.label('say')
    a.w(0xE92D4000); a.swi(X | WriteS); a.text('Said by TestMod')
    a.swi(X | NewLine); a.w(0xE8FD8000)
    a.label('params')                       # r0 = text, r1 = how many
    a.w(0xE92D4000); a.movr(4, 0)
    a.add(0, 1, 48); a.swi(X | WriteC); a.swi(X | WriteI + 32)
    a.label('letter'); a.w(0xE4D40001); a.cmp(0, 32)
    a.swi(X | WriteC, CS); a.b_('letter', CS)
    a.swi(X | NewLine); a.w(0xE8FD8000)
    a.label('modfail'); a.adr(0, 'error'); a.w(0xE39EF201)
    a.label('error'); a.w(0x1234); a.text('Error from TestMod')
    a.label('error2'); a.w(0x1235); a.text('TestMod will not start')
    a.label('reset')
    a.w(0xE92D4001); a.swi(X | WriteS); a.text('TestMod hears of a reset')
    a.swi(X | NewLine); a.w(0xE8FD8001)     # LDMFD r13!,{r0,pc}^
    return a.done()

ROMMODULES = 28            # as listed by *Modules

def modtest():
    """The SWIs, service calls and workspace of the loaded TestMod."""
    a = Checks('Modules')
    a.mov(0, 18); a.lea(1, 'name'); a.swi(X | Module); a.check('A', VS)
    a.cmp(4, 0); a.check('A', EQ)
    a.mov(0, 5); a.mov(1, 7); a.mov(4, 99); a.mov(5, 98); a.swi(TestSWI)
    a.eq('B', 0, 12); a.eq('B', 1, 7); a.eq('B', 4, 99); a.eq('B', 5, 98)
    a.swi(X | TestSWI + 1); a.check('C', VC); a.ldrr(1, 0); a.eq('C', 1, 0x1234)
    for text, n in (('say', TestSWI + 2), ('xmodule', X | Module)):
        a.lea(1, text); a.swi(X | SWINumberFromString); a.check('D', VS); a.eq('D', 0, n)
    for n, text in ((TestSWI, 'add'), (X | Module, 'xmodule'), (0x141, 'writei')):
        a.ldr(0, f'n{n}'); a.lea(1, 'buffer'); a.mov(2, 40)
        a.swi(X | SWINumberToString); a.check('E', VS); a.same('E', 'buffer', text)
    a.eq('E', 2, 14)
    a.mov(1, 0x99); a.mov(2, 4); a.swi(ServiceCall); a.eq('F', 1, 0); a.eq('F', 2, 5)
    a.mov(0, 6); a.mov(3, 100); a.swi(X | Module); a.check('G', VS); a.eq('G', 3, 100)
    a.mov(0, 77); a.w(0xE5C20063)                          # STRB r0,[r2,#99]
    a.mov(0, 13); a.mov(3, 200); a.swi(X | Module); a.check('G', VS)
    a.ldrb(0, 2, 99); a.eq('G', 0, 77)
    a.mov(0, 7); a.swi(X | Module); a.check('G', VS)
    a.mov(0, 7); a.swi(X | Module); a.check('G', VC)       # it is free already
    a.ldr(0, 'n786432'); a.swi(X | TestSWI + 0x45); a.check('H', VC)
    a.ldrr(1, 0); a.eq('H', 1, NoSuchSWI)
    a.mov(0, 12); a.mov(1, 50); a.mov(2, 0); a.swi(X | Module); a.check('I', VC)
    a.ldrr(1, 0); a.eq('I', 1, 0x107)
    a.mov(0, 12); a.mov(1, ROMMODULES); a.mov(2, 0); a.swi(X | Module); a.check('J', VS)
    a.eq('J', 1, ROMMODULES + 1); a.ldri(6, 3, 0x1C); a.eq('J', 6, TestSWI)
    a.mov(0, 9); a.swi(UpCall); a.eq('K', 0, 9)            # not claimed
    # a second instance: made, listed, renamed, put first and removed
    a.mov(0, 14); a.lea(1, 'two'); a.swi(X | Module); a.check('L', VS)
    a.mov(0, 14); a.lea(1, 'two'); a.swi(X | Module); a.check('L', VC)
    a.mov(0, 12); a.mov(1, ROMMODULES); a.mov(2, 1); a.swi(X | Module); a.check('M', VS)
    a.eq('M', 1, ROMMODULES + 1); a.eq('M', 2, 0); a.ldrr(6, 5); a.eq('M', 6, 0x6F7754)   # "Two"
    a.mov(0, 15); a.lea(1, 'two'); a.lea(2, 'new'); a.swi(X | Module); a.check('N', VS)
    a.mov(0, 16); a.lea(1, 'other'); a.swi(X | Module); a.check('N', VS)
    a.mov(0, 18); a.lea(1, 'other'); a.swi(X | Module); a.check('N', VS); a.eq('N', 2, 0)
    a.mov(0, 18); a.lea(1, 'base'); a.swi(X | Module); a.check('N', VS); a.eq('N', 2, 1)
    a.mov(0, 4); a.lea(1, 'other'); a.swi(X | Module); a.check('O', VS)
    a.mov(0, 18); a.lea(1, 'other'); a.swi(X | Module); a.check('O', VC)
    a.swi(TestSWI + 2)
    a.finish()
    for n in (TestSWI, X | Module, 0x141):
        a.label(f'n{n}'); a.w(n)
    for n, t in (('name', 'TestMod'), ('say', 'TestMod_Say'), ('add', 'TestMod_Add'),
                 ('xmodule', 'XOS_Module'), ('writei', 'OS_WriteI+"A"'),
                 ('two', 'TestMod%Two'), ('new', 'New'), ('other', 'TestMod%New'),
                 ('base', 'testmod%base')):
        a.label(n); a.text(t)
    a.label('buffer'); a.b += bytes(40)
    return a.done()

def convtest():
    """Conversions, dates, OS_GSInit, OS_ReadArgs, mode variables and others."""
    a = Checks('Conversions'); texts = []
    def text(t):
        texts.append(t); return f't{len(texts)}'
    def convert(letter, swi, value, want, first=0):
        a.lea(0, value) if isinstance(value, str) else a.ldrv(0, value)
        a.lea(1, 'buffer'); a.mov(2, 60); a.swi(X | swi); a.check(letter, VS)
        a.movr(3, 0); a.lea(4, 'buffer'); a.cmpr(3, 4); a.check(letter, NE)
        a.w(0xE0410004); a.eq(letter, 0, len(want)); a.eq(letter, 2, 60 - len(want))
        a.same(letter, 'buffer', text(want))
    for n, v, want in ((0xD0, 0x1F, 'F'), (0xD2, 0x1ABCD, 'ABCD'), (0xD4, 0x12AB, '000012AB'),
                       (0xD5, 0x1FF, '255'), (0xD8, 0xFFFFFFFF, '4294967295'), (0xD8, 0, '0'),
                       (0xD9, 0x1FF, '-1'), (0xDC, 0x80000000, '-2147483648'),
                       (0xDD, 5, '00000101'), (0xE4, 1234567, '1 234 567'), (0xE4, 123, '123'),
                       (0xE6, 0xFC18, '-1 000'), (0xEC, 800, '800 bytes'),
                       (0xEC, 819200, '800 Kbytes'), (0xEB, 5, '   5  bytes')):
        convert('A', n, v, want)
    a.mov(0, 7); a.lea(1, 'buffer'); a.mov(2, 1); a.swi(X | 0xD5); a.check('B', VC)
    a.ldrr(1, 0); a.eq('B', 1, 0x1E4)
    a.ldrv(0, -45); a.lea(1, 'buffer'); a.mov(2, 3); a.swi(X | 0x28); a.check('C', VS)
    a.eq('C', 2, 3); a.ldrv(3, 0xFFFFFF); a.lea(1, 'buffer'); a.ldrr(1, 1); a.w(0xE0011003)
    a.eq('C', 1, 0x35342D)
    # 25 December 2026 is a Friday, day 359, in week 52
    a.lea(3, text('%W3 %WE %DY%ST %MO %M3 %MN %CE%YR %DN %WK')); convert('D', 0xC1, 'xmas',
          'Fri Friday 25th December Dec 12 2026 359 52')
    a.lea(3, text('%24:%MI:%SE.%CS %12%PM %z12 %% %WN %yr')); convert('E', 0xC1, 'xmas',
          '15:04:05.06 03pm 3 % 6 26')
    a.lea(3, text('%zDY%ST/%zMN/%CE%YR %DN %WK %12%AM')); convert('F', 0xC1, 'leap',
          '29th/2/2000 060 09 12am')
    convert('G', 0xC0, 'xmas', '15:04:05 25-Dec-2026')
    # OS_GSInit and OS_GSRead give back what OS_GSTrans would
    a.lea(0, 'gs'); a.mov(2, 0); a.swi(X | GSInit); a.check('H', VS); a.eq('H', 1, ord('a'))
    a.lea(3, 'buffer'); a.label('gsnext'); a.swi(X | GSRead); a.check('H', VS)
    a.b_('gsend', CS); a.w(0xE4C31001); a.b_('gsnext')      # STRB r1,[r3],#1
    a.label('gsend'); a.mov(1, 0); a.w(0xE4C31001)
    a.lea(1, 'gs'); a.w(0xE0400001); a.eq('H', 0, 6)        # at the end of the text
    a.same('H', 'buffer', text('a b\x07c'))
    def args(letter, keys, line, room=80):
        a.lea(0, text(keys)); a.lea(1, text(line)); a.lea(2, 'args'); a.mov(3, room)
        a.swi(X | ReadArgs)
    def arg(letter, n, want):
        a.lea(6, 'args'); a.ldri(6, 6, 4 * n)
        if want is None:
            a.cmp(6, 0); a.check(letter, NE)
        else:
            a.lea(7, text(want)); a.equal(letter)
    args('I', 'from/a,to=into,size/k,quiet/s,mode', 'one -into "t w""o" -Q last')
    a.check('I', VS); a.eq('I', 3, 80 - 20 - 4 - 6 - 5)
    for n, want in enumerate(('one', 't w"o', None, 0, 'last')):
        if want != 0: arg('I', n, want)
    a.lea(6, 'args'); a.ldri(6, 6, 12); a.cmp(6, 0); a.check('I', EQ)
    args('J', 'a/a,b', ''); a.check('J', VC)
    args('J', 'a,b', 'x y z'); a.check('J', VC)
    args('J', 'a,b', 'x -a y'); a.check('J', VC)
    args('J', 'a,b/k', '-b'); a.check('J', VC)
    args('J', 'a,b', 'abc', 11); a.check('J', VC); a.ldrr(1, 0); a.eq('J', 1, 0x1E4)
    args('K', 'n/e,m/k/e,g/g', '3*4 -m -7 a|Gb'); a.check('K', VS)
    a.lea(6, 'args'); a.ldri(5, 6, 0); a.ldrb(1, 5, 0); a.eq('K', 1, 0)
    a.ldrb(1, 5, 1); a.eq('K', 1, 12); a.ldrb(1, 5, 4); a.eq('K', 1, 0)
    a.ldri(5, 6, 4); a.ldrb(1, 5, 1); a.eq('K', 1, 0xF9); a.ldrb(1, 5, 4); a.eq('K', 1, 0xFF)
    a.ldri(5, 6, 8); a.ldrb(1, 5, 0); a.eq('K', 1, 3); a.ldrb(1, 5, 1); a.eq('K', 1, 0)
    a.ldrb(1, 5, 3); a.eq('K', 1, 7)
    a.pool_here()
    # mode variables: columns, colours, scale, row size, depth, height
    for mode, var, want in ((0, 1, 79), (12, 3, 15), (13, 3, 63), (15, 4, 1), (13, 4, 2),
                            (12, 5, 2), (12, 6, 320), (12, 7, 81920), (12, 8, 6),
                            (15, 9, 3), (3, 0, 5), (8, 11, 639), (8, 12, 255),
                            (16, 11, 1055), (20, 5, 1), (20, 9, 2), (22, 4, 0), (23, 0, 48),
                            (27, 5, 1), (27, 12, 479), (28, 3, 63)):
        a.mov(0, mode); a.mov(1, var); a.swi(X | ReadModeVariable); a.check('L', CS)
        a.eq('L', 2, want)
    a.ldrv(0, -1); a.mov(1, 2); a.swi(X | ReadModeVariable); a.check('L', CS); a.eq('L', 2, 31)
    a.mov(0, 99); a.mov(1, 2); a.mov(2, 9); a.swi(X | ReadModeVariable); a.check('L', CC)
    a.mov(0, 12); a.swi(X | CheckModeValid); a.check('M', CS)
    a.mov(0, 99); a.swi(X | CheckModeValid); a.check('M', CC)
    # r1 = the mode that this monitor gets instead; 24 needs more memory than 1 MB has
    for mode, why, other in ((99, -1, 0), (18, -1, 0), (22, -1, 12), (27, -1, 12), (28, -1, 15), (24, -2, -2)):
        a.mov(0, mode); a.swi(X | CheckModeValid); a.check('M', CC); a.eq('M', 0, why); a.eq('M', 1, other)
    a.mov(0, 16); a.swi(X | CheckModeValid); a.check('M', CS); a.eq('M', 0, 16)
    a.movi(0, 0x8000); a.movi(1, 0x9000); a.swi(X | ValidateAddress); a.check('N', CS)
    a.movi(1, 0x1000000); a.swi(X | ValidateAddress); a.check('N', CC)
    a.mov(0, 0); a.mov(1, 16); a.swi(X | ReadPalette); a.check('O', VS); a.eq('O', 2, 0x10)
    a.lea(0, 'pretty'); a.lea(1, 'words'); a.mov(2, 0); a.swi(X | PrettyPrint)
    a.check('P', VS)
    a.finish()
    a.label('xmas'); a.b += stamp(2026, 12, 25, 15, 4, 5, 6)
    a.label('leap'); a.b += stamp(2000, 2, 29, 0, 0, 0, 0); a.b += bytes(2)
    a.label('gs'); a.text('a b|Gc')
    a.label('words'); a.b += b'\x08letter\0\x05two\0\0'; a.b += bytes(-len(a.b) % 4)
    a.label('pretty'); a.text(' '.join(['word'] * 15) + ' long\x1fword \x1b\x02\tthe \x1b\x01s\r')
    a.label('buffer'); a.b += bytes(64)
    a.label('args'); a.b += bytes(84)
    for i, t in enumerate(texts):
        a.label(f't{i + 1}'); a.text(t)
    return a.done()

def words(*v): return b''.join(struct.pack('<h', n) for n in v)
def plot(k, x, y): return bytes([25, k]) + words(x, y)

class ScreenChecks(Checks):
    """Checks that write VDU codes and look at points.  The answer comes in
    mode 0, after the line that the change of mode wiped."""
    def __init__(self, name, command):
        super().__init__(name, (6, 22, 0) + tuple(b'* ' + command + b'\n\r'))
        self.streams, self.tables = [], []
    def vdu(self, *parts):          # numbers are bytes, text and bytes as they are
        data = b''.join(bytes([p]) if isinstance(p, int) else
                        p.encode() if isinstance(p, str) else p for p in parts)
        self.streams.append(data)
        self.lea(0, f's{len(self.streams)}'); self.movi(1, len(data) & 0xFF)
        if len(data) >> 8: self.add(1, 1, len(data) & 0xFF00)
        self.swi(X | WriteN); self.check('A', VS)
    def table(self, *v): self.tables.append(v); return f'w{len(self.tables)}'
    def points(self, letter, *checks):      # x, y, colour (-1: outside)[, tint]
        self.lea(5, self.table(*(n for c in checks for n in (c + (min(c[2], 0),))[:4])))
        self.mov(6, len(checks)); self.mov(9, ord(letter)); self.call('points')
    def values(self, letter, numbers):      # words at r6
        self.lea(7, self.table(*numbers)); self.mov(5, len(numbers))
        self.mov(9, ord(letter)); self.call('values?')
    def variables(self, letter, *pairs):    # number, value
        self.lea(0, self.table(*(n for n, _ in pairs), -1)); self.lea(1, 'values')
        self.swi(X | 0x31); self.check(letter, VS)
        self.lea(6, 'values'); self.values(letter, [v for _, v in pairs])
    def shapes(self, mode, most):   # selects a mode, draws and looks; most: highest colour
        tint = 192 if most == 63 else 0
        self.vdu(22, mode, 18, 0, 1,
                 plot(4, 96, 96), plot(101, 192, 192),              # rectangle
                 plot(4, 400, 96), plot(4, 600, 96), plot(85, 400, 296),    # triangle
                 plot(4, 900, 200), plot(157, 996, 200),            # disc
                 plot(4, 96, 400), plot(5, 400, 400),               # line
                 plot(69, 800, 600))                                # point
        self.variables('B', *([(0, 0)] if mode not in (3, 6, 7, 23) else []), (3, most))
        self.points('C', *((x, y, want, tint if want else 0) for x, y, want in (
                            (96, 96, 1), (192, 192, 1), (144, 144, 1), (80, 144, 0),
                            (208, 144, 0), (144, 208, 0), (408, 280, 1), (592, 100, 1),
                            (560, 240, 0), (900, 200, 1), (900, 296, 1), (900, 304, 0),
                            (992, 200, 1), (1008, 200, 0), (968, 268, 1), (984, 284, 0),
                            (240, 400, 1), (240, 404, 0), (800, 600, 1), (816, 600, 0))))
    def finish(self):
        a = self; super().finish()
        a.label('points'); a.w(0xE8B5000F); a.movr(7, 2); a.movr(8, 3)      # LDMIA r5!,{r0-r3}
        a.w(0xE1A0A00E); a.swi(X | 0x32); a.b_('fail', VS)
        a.cmpr(2, 7); a.b_('fail', NE); a.cmpr(3, 8); a.b_('fail', NE)
        a.cmp(7, 0); a.w(0xA3540000); a.w(0xB3740001); a.b_('fail', NE)     # r4 = 0 or -1
        a.w(0xE2566001); a.w(0x11A0E00A); a.b_('points', NE); a.w(0xE1A0F00A)
        a.label('values?'); a.w(0xE4960004); a.w(0xE4971004); a.cmpr(0, 1); a.b_('fail', NE)
        a.w(0xE2555001); a.b_('values?', NE); a.w(0xE1A0F00E)
        for i, v in enumerate(a.tables):
            a.label(f'w{i + 1}'); a.b += b''.join(struct.pack('<I', n & 0xFFFFFFFF) for n in v)
        a.label('values'); a.b += bytes(80)
        for i, data in enumerate(a.streams):
            a.b += bytes(-len(a.b) % 4)
            a.label(f's{i + 1}'); a.b += data

def vdutest():
    """Modes, colours, windows, plotting and what the screen then holds."""
    a = ScreenChecks('VDU', b'VduTest'); vdu, points, variables = a.vdu, a.points, a.variables
    for mode in range(16):
        if mode == 7: continue                  # teletext has no graphics
        a.shapes(mode, {0: 1, 1: 3, 2: 15, 3: 63}[(0, 1, 2, 0, 0, 1, 0, 2, 1, 2, 3, 1, 2, 3, 2, 3)[mode]])
        points('C', (1280, 0, -1), (0, -4, -1))
    # actions, outlines, fills, windows, the origin, relative points and copies
    vdu(22, 12, 18, 0, 6, plot(4, 0, 0), plot(101, 200, 200), 18, 3, 3, plot(4, 100, 0),
        plot(101, 300, 200), 18, 1, 1, plot(69, 50, 50), 18, 2, 3, plot(69, 60, 60),
        18, 4, 0, plot(69, 70, 60))
    points('D', (150, 50, 5), (250, 50, 3), (50, 50, 7))
    points('D', (60, 60, 2), (70, 60, 9))
    vdu(18, 0, 7, plot(4, 700, 500), plot(149, 700, 700), 18, 0, 4, plot(133, 700, 500))
    points('E', (700, 500, 4), (700, 696, 4), (700, 700, 7))
    points('E', (700, 704, 0), (600, 600, 4), (550, 650, 0))
    vdu(18, 0, 5, plot(4, 0, 900), plot(77, 100, 900)); points('E', (0, 900, 5))
    points('E', (1278, 900, 5), (640, 904, 0))
    vdu(24, words(400, 300, 600, 400), 18, 0, 130, 16, 29, words(100, 100), 18, 0, 1,
        plot(69, 350, 250), plot(65, 2, 0), plot(69, 0, 0), 26)
    points('F', (400, 300, 2), (600, 400, 2), (398, 300, 0))
    points('F', (450, 350, 1), (452, 350, 1), (454, 350, 2))
    vdu(plot(4, 400, 300), plot(4, 600, 400), plot(190, 1001, 700))
    points('G', (1000, 700, 2), (1050, 748, 1), (1052, 748, 1))
    points('G', (450, 350, 1), (1200, 800, 2), (1202, 800, 0))
    vdu(18, 0, 128, plot(4, 400, 300), plot(4, 600, 400), plot(189, 420, 320))
    points('G', (400, 300, 0), (470, 368, 1), (620, 420, 2))
    variables('H', (11, 639), (12, 255), (4, 1), (5, 2), (6, 320), (7, 81920), (130, 639),
              (131, 255), (134, 79), (133, 31), (138, 420), (139, 320), (153, 1), (256, 80),
              (257, 32), (150, 163840))
    # text: windows, colours, scrolling both ways, characters in both cursors
    vdu(22, 12, 23, 200, bytes([0xF0] * 4 + [0x0F] * 4), 28, 10, 20, 19, 11, 17, 3, 17, 129,
        200, 10, 10, 13, 200)
    points('I', (160, 1023 - 11 * 32, 3), (174, 1023 - 11 * 32, 1))
    points('I', (160, 1023 - 13 * 32 - 28, 1), (174, 1023 - 13 * 32 - 28, 3))
    vdu(31, 0, 9, 10); points('I', (160, 1023 - 12 * 32, 3), (160, 1023 - 10 * 32, 0))
    points('I', (160, 1023 - 20 * 32, 1), (320, 1023 - 20 * 32, 0))
    vdu(30, 11); points('I', (160, 1023 - 13 * 32, 3), (160, 1023 - 11 * 32, 1))
    a.mov(0, 0x86); a.swi(X | Byte); a.eq('J', 1, 0); a.eq('J', 2, 0)
    vdu(12, 'abc'); a.mov(0, 0x86); a.swi(X | Byte); a.eq('J', 1, 3); a.eq('J', 2, 0)
    vdu(8); a.mov(0, 0x87); a.swi(X | Byte); a.eq('J', 1, ord('c')); a.eq('J', 2, 12)
    vdu(5, 18, 0, 2, plot(4, 800, 800), 200, 4)
    points('K', (800, 800, 2), (808, 800, 0), (808, 772, 2))
    points('K', (816, 800, 0)); vdu(21, 'x', 6)
    # OS_Byte: variables, banks of the screen, CMOS RAM, the keyboard's buffer
    def byte(letter, n, r1, r2=0, one=None, two=None, bad=VS):
        a.mov(0, n); a.mov(1, r1); a.mov(2, r2); a.swi(X | Byte); a.check(letter, bad)
        if one is not None: a.eq(letter, 1, one)
        if two is not None: a.eq(letter, 2, two)
    byte('L', 0, 1, one=6); byte('L', 0, 0, bad=VC); a.ldrr(1, 0); a.eq('L', 1, 0xF7)
    byte('L', 4, 1, one=0); byte('L', 237, 0, 255, one=1); byte('L', 4, 0, one=1)
    byte('L', 220, 65, one=27); byte('L', 220, 27, one=65)
    a.swi(X | ReadMonotonicTime); a.movr(5, 0); byte('M', 19, 0); byte('M', 19, 0); byte('M', 19, 0)
    a.swi(X | ReadMonotonicTime); a.w(0xE0400005); a.cmp(0, 3); a.check('M', CC)
    a.cmp(0, 9); a.check('M', CS)
    vdu(22, 0, 18, 0, 1); byte('N', 112, 2, one=0); vdu(12, plot(69, 640, 500))
    points('N', (640, 500, 1)); byte('N', 113, 2, one=0); byte('N', 112, 1, one=2)
    points('N', (640, 500, 0)); byte('N', 113, 1, one=2); byte('N', 112, 99, one=1)
    byte('O', 161, 30); a.movr(5, 2); byte('O', 162, 30, 0x5A); byte('O', 161, 30, two=0x5A)
    a.mov(0, 162); a.mov(1, 30); a.movr(2, 5); a.swi(X | Byte)
    byte('P', 152, 0, bad=CC); byte('P', 138, 0, ord('Q'), bad=CS); byte('P', 152, 0, two=ord('Q'))
    byte('P', 145, 0, two=ord('Q'), bad=CS); byte('P', 145, 0, bad=CC)
    byte('P', 129, 0xFF, 0xFF, one=0, two=0); byte('P', 121, 0, one=0xFF)
    vdu(28, 5, 9, 14, 3); byte('Q', 117, 0, one=8); byte('Q', 160, 8, one=5, two=9); vdu(26)
    byte('Q', 117, 0, one=0); vdu(23, 65, bytes(range(1, 9)), 30, 65, 8)
    byte('Q', 135, 0, one=65, two=0); byte('Q', 20, 0); byte('Q', 135, 0, one=0)
    # an arc, a segment and a sector, each from the right anticlockwise to the top,
    # and a sector of three quarters
    vdu(22, 12, 18, 0, 1, plot(4, 200, 800), plot(4, 300, 800), plot(165, 200, 1000),
        plot(4, 500, 800), plot(4, 600, 800), plot(173, 500, 1000), plot(4, 800, 800),
        plot(4, 900, 800), plot(181, 800, 1000), plot(4, 1100, 800), plot(4, 1200, 800),
        plot(181, 1100, 600))
    points('S', (300, 800, 1), (200, 900, 1), (270, 872, 1), (260, 840, 0), (200, 700, 0))
    points('S', (570, 860, 1), (500, 900, 1), (520, 820, 0), (430, 860, 0), (560, 760, 0))
    points('S', (810, 808, 1), (860, 860, 1), (780, 820, 0), (820, 780, 0))
    points('S', (1160, 860, 1), (1040, 860, 1), (1040, 740, 1), (1160, 740, 0))
    # OS_Word 10-12: a character's shape, and colours read and set
    vdu(23, 200, bytes(range(1, 9))); a.pool_here()
    for n, block, want in ((10, bytes([200]) + bytes(11), bytes([200, *range(1, 9), 0, 0, 0])),
                           (12, bytes([2, 16, 0x40, 0x80, 0xC0, 0, 0, 0]), None),
                           (11, bytes([2]) + bytes(7), bytes([2, 16, 0x40, 0x80, 0xC0, 0, 0, 0]))):
        a.streams.append(block); a.mov(0, n); a.lea(1, f's{len(a.streams)}'); a.swi(X | Word)
        a.check('R', VS)
        if want: a.lea(6, f's{len(a.streams)}'); a.values('R', struct.unpack(f'<{len(want) // 4}I', want))
    a.finish()
    return a.done()


class SpriteChecks(ScreenChecks):
    """The same with OS_SpriteOp.  The area is above the program."""
    AREA = 0x18000
    def op(self, letter, reason, *regs, bad=VS):    # regs: r1 on; text is a name or label
        for r in range(len(regs), 0, -1):
            v = regs[r - 1]
            if isinstance(v, bytes): self.lea(r, self.name_at(v))
            elif isinstance(v, str): self.lea(r, v)
            elif v is not None: self.ldrv(r, v)
        self.ldrv(0, reason); self.swi(X | 0x2E); self.check(letter, bad)
    def user(self, letter, reason, name, *regs, bad=VS):
        self.op(letter, 256 + reason, self.AREA, name, *regs, bad=bad)
    def name_at(self, text):
        self.streams.append(text + b'\0'); return f's{len(self.streams)}'
    def error(self, letter, number):                # of the call that failed
        self.ldrr(1, 0); self.eq(letter, 1, number)
    def area(self, letter, address=None, size=0x8000):
        self.ldrv(1, address or self.AREA); self.ldrv(2, size); self.w(0xE5812000)
        self.mov(2, 16); self.w(0xE5812008); self.ldrv(0, 256 + 9); self.swi(X | 0x2E)
        self.check(letter, VS)

# number: columns, rows, highest colour, shifts for x and y, bytes in a row, pixel rows, flags
MODES = {16: (132, 32, 15, 1, 2, 528, 256, 0), 17: (132, 25, 15, 1, 2, 528, 250, None),
         18: (80, 64, 1, 1, 1, 80, 512, 0), 19: (80, 64, 3, 1, 1, 160, 512, 0),
         20: (80, 64, 15, 1, 1, 320, 512, 0), 21: (80, 64, 63, 1, 1, 640, 512, 0),
         23: (144, 56, 1, 1, 1, 144, 896, 48), 24: (132, 32, 63, 1, 2, 1056, 256, 0),
         25: (80, 60, 1, 1, 1, 80, 480, 0), 26: (80, 60, 3, 1, 1, 160, 480, 0),
         27: (80, 60, 15, 1, 1, 320, 480, 0), 28: (80, 60, 63, 1, 1, 640, 480, 0)}

def modetest(mode, screen=327680):
    """Mode16 to Mode28: a mode that a 50 Hz monitor does not show, or a wide one."""
    a = ScreenChecks(f'Mode {mode}', f'Mode{mode}'.encode()); vdu, points = a.vdu, a.points
    cols, rows, most, xe, ye, row, high, flags = MODES[mode]
    wide = row * 8 // {1: 1, 3: 2, 15: 4, 63: 8}[most]
    w, h, px, py = wide << xe, high << ye, 1 << xe, 1 << ye
    tint = 192 if most == 63 else 0
    def look(letter, *checks): points(letter, *((x, y, c, tint if c > 0 else c) for x, y, c in checks))
    a.mov(0, mode); a.swi(X | CheckModeValid); a.check('D', CS); a.eq('D', 0, mode)
    for v, want in enumerate((flags, cols - 1, rows - 1, most, xe, ye, row, row * high)):
        if want is not None:
            a.mov(0, mode); a.mov(1, v); a.swi(X | ReadModeVariable)
            a.check('D', CS); a.eq('D', 2, want)
    a.shapes(mode, most)
    a.variables('E', (1, cols - 1), (2, rows - 1), (4, xe), (5, ye), (6, row), (7, row * high),
                (11, wide - 1), (12, high - 1), (150, screen), (256, cols), (257, rows))
    a.mov(0, 135); a.swi(X | Byte); a.eq('E', 2, mode)
    # the corners, and a triangle over all of the screen
    vdu(12, plot(69, w - px, h - py), plot(69, 0, h - py), plot(69, w - px, 0))
    look('F', (w - px, h - py, 1), (0, h - py, 1), (w - px, 0, 1), (0, 0, 0), (w, 0, -1), (0, h, -1),
         (w - 2 * px, h - py, 0), (w - px, h - 2 * py, 0))
    vdu(16, plot(4, 0, 0), plot(4, w - px, 0), plot(85, 0, h - py))
    look('G', (0, 0, 1), (0, h - 16, 1), (w - 16, 0, 1), (w // 4, h // 2, 1), (w // 2 - 16, h // 2 - 16, 1),
         (w // 2 + 16, h // 2 + 16, 0), (w // 4, 3 * h // 4 + 16, 0), (3 * w // 4 + 16, h // 4, 0))
    # a parallelogram as high as the screen, and copies up and down of a high block
    vdu(16, plot(4, 100, 0), plot(4, 300, 0), plot(117, w - px, h - py))
    look('H', (104, 0, 1), (w - 8, h - py, 1), (90, 0, 0), (w - 220, h - py, 0),
         ((w + 200) // 2, h // 2, 1), (w // 2 - 120, h // 2, 0))
    vdu(16, plot(4, 40, 40), plot(101, 80, h - 200), plot(4, 40, 40), plot(4, w // 2, h - 200),
        plot(190, 40, 80), plot(4, 40, 40), plot(4, w // 2, 78), plot(190, w // 2 - 20, 40))
    look('I', (40, 40, 1), (40, h - 160, 1), (80, h - 160, 1), (84, h - 160, 0), (40, h - 156, 0),
         (w // 2 - 20, 40, 1), (w // 2 + 20, 76, 1), (w // 2 + 24, 60, 0), (w // 2, 100, 0))
    # text at the end of the last row, which scrolls
    vdu(12, 31, cols - 2, rows - 1, 'Q', 31, 3, rows - 1, 'R', 10)
    vdu(31, cols - 2, rows - 2)
    a.mov(0, 135); a.swi(X | Byte); a.eq('K', 1, ord('Q'))
    vdu(30, 11, 31, 3, rows - 1); a.mov(0, 135); a.swi(X | Byte); a.eq('K', 1, ord('R'))
    a.finish(); return a.done()

def spritetest():
    """OS_SpriteOp: areas, making, changing and plotting sprites, and drawing
    into them."""
    a = SpriteChecks('Sprite', b'SpriteTest'); vdu, points, user = a.vdu, a.points, a.user
    def counts(letter, number, used):
        a.op(letter, 256 + 8, a.AREA); a.eq(letter, 2, 0x8000); a.eq(letter, 3, number)
        a.eq(letter, 4, 16); a.eq(letter, 5, used)
    def info(letter, name, *want):
        user(letter, 40, name)
        for r, v in zip((3, 4, 5, 6), want): a.eq(letter, r, v)
    a.area('A'); counts('A', 0, 16)
    a.op('A', 24, 0, b'one', bad=VC); a.error('A', 0x86)      # in the system area
    user('A', 24, b'one', bad=VC); a.error('A', 0x86); user('A', 1, b'one', bad=VC)
    # 10 x 4 pixels of 4 bits: 2 words in a row
    vdu(22, 12); user('B', 15, b'One', 0, 10, 4, 12); counts('B', 1, 16 + 44 + 32)
    info('B', b'ONE', 10, 4, 0, 12); user('B', 15, b'big', 0, 1000, 500, 12, bad=VC)
    a.error('B', 0x83); user('B', 15, b'pal', 1, 3, 2, 12); counts('B', 2, 92 + 44 + 128 + 8)
    user('B', 25, b'pal'); counts('B', 1, 92)
    for x, y, colour in ((0, 0, 1), (9, 0, 2), (0, 3, 3), (9, 3, 4), (4, 1, 5)):
        user('C', 42, b'one', x, y, colour, 0)
    for x, y, colour in ((9, 3, 4), (0, 0, 1), (4, 1, 5), (5, 1, 0)):
        user('C', 41, b'one', x, y); a.eq('C', 5, colour); a.eq('C', 6, 0)
    user('C', 41, b'one', 10, 0, bad=VC)
    # plotted as it is, half outside, with actions, and its shape
    vdu(18, 0, 6, plot(4, 0, 0), plot(101, 400, 400), 18, 0, 128)
    user('D', 34, b'one', 202, 100, 0)
    points('D', (202, 100, 1), (220, 100, 2), (202, 112, 3), (220, 112, 4), (210, 104, 5),
           (204, 100, 0), (200, 100, 6), (222, 100, 6), (202, 96, 6), (202, 116, 6))
    user('D', 34, b'one', -10, 200, 0); points('D', (8, 200, 2), (0, 204, 0), (10, 200, 6))
    user('D', 34, b'one', 100, 100, 3); points('D', (100, 100, 7), (118, 100, 4), (102, 100, 6))
    vdu(plot(4, 300, 300)); user('D', 28, b'one', None, None, 1)
    points('D', (300, 300, 7), (300, 312, 7), (302, 300, 6), (318, 312, 6))
    # a mask
    user('E', 29, b'one'); info('E', b'one', 10, 4, 1, 12); counts('E', 1, 92 + 32)
    user('E', 44, b'one', 4, 1, 0); user('E', 43, b'one', 4, 1); a.eq('E', 5, 0)
    user('E', 43, b'one', 5, 1); a.eq('E', 5, 1)
    user('E', 34, b'one', 100, 200, 8)
    points('E', (100, 200, 1), (108, 204, 6), (110, 204, 0))
    vdu(18, 0, 131); user('E', 49, b'one', 100, 260); vdu(18, 0, 128)
    points('E', (100, 260, 3), (108, 264, 6), (118, 272, 3), (120, 272, 6))
    a.pool_here()
    # copies, names, turning them round
    user('F', 27, b'one', b'Two'); user('F', 27, b'one', b'two', bad=VC); a.error('F', 0x8C)
    user('F', 26, b'two', b'three'); counts('F', 2, 16 + 2 * 108)
    a.op('F', 256 + 13, a.AREA, None, 'values', 13, 2); a.eq('F', 4, 5)
    a.same('F', 'values', a.name_at(b'three')); user('F', 33, b'three')
    user('F', 41, b'three', 0, 0); a.eq('F', 5, 3); user('F', 43, b'three', 4, 2); a.eq('F', 5, 0)
    user('F', 47, b'three'); user('F', 41, b'three', 0, 0); a.eq('F', 5, 4)
    user('F', 41, b'three', 9, 3); a.eq('F', 5, 1); user('F', 43, b'three', 5, 2); a.eq('F', 5, 0)
    user('F', 30, b'one'); info('F', b'one', 10, 4, 0, 12); info('F', b'three', 10, 4, 1, 12)
    user('F', 25, b'three'); counts('F', 1, 92)
    # from the screen
    vdu(plot(4, 218, 112), plot(4, 202, 100)); user('G', 14, b'got', 0)
    info('G', b'got', 9, 4, 0, 12); user('G', 41, b'got', 0, 3); a.eq('G', 5, 3)
    user('G', 16, b'got', 0, 202, 100, 220, 104); info('G', b'got', 10, 2, 0, 12)
    # half outside the screen: the size is that of the box
    vdu(18, 0, 5, plot(69, 0, 0), plot(69, 8, 4)); user('G', 16, b'edge', 0, -10, -8, 8, 4)
    info('G', b'edge', 10, 4, 0, 12); user('G', 34, b'edge', 500, 500, 0)
    points('G', (510, 508, 5), (518, 512, 5)); user('G', 25, b'edge')
    user('G', 41, b'got', 9, 0); a.eq('G', 5, 2); counts('G', 2, 92 + 44 + 16)
    # other sizes and colours, and another depth
    vdu(24, words(0, 0, 1000, 1000), 18, 0, 128)
    user('H', 52, b'one', 602, 600, 0, a.table(3, 2, 1, 1), 'colours')
    points('H', (602, 600, 9), (606, 604, 9), (608, 604, 8), (656, 600, 10), (660, 604, 10),
           (662, 600, 0), (602, 628, 11), (626, 608, 13), (630, 612, 13), (632, 612, 8),
           (600, 600, 0), (602, 632, 0))
    user('H', 52, b'one', 700, 600, 0, a.table(1, 1, 3, 3), 0)
    points('H', (700, 600, 3), (704, 600, 0), (706, 600, 0), (700, 604, 0))
    user('H', 52, b'one', 990, 600, 0, a.table(2, 2, 1, 1), 0)
    points('H', (990, 600, 1), (1000, 600, 0)); vdu(26); points('H', (1026, 600, 0))
    user('H', 50, b'one', 700, 700, None, a.table(2, 2, 1, 1)); vdu(22, 15)
    user('H', 34, b'one', 100, 100, 0); points('H', (118, 112, 1, 0), (100, 100, 0, 64))
    a.pool_here()
    # drawing into a sprite and its mask
    vdu(22, 12, 18, 0, 2, 31, 4, 5); user('I', 29, b'one'); user('I', 15, b'pad', 0, 32, 16, 12)
    a.lea(6, 'state'); a.mov(1, 0); a.w(0xE5861000)
    user('I', 60, b'pad', 'state'); a.eq('I', 0, 0x23C); a.eq('I', 2, 0); a.eq('I', 3, 0)
    vdu(18, 0, 3, plot(4, 0, 0), plot(101, 10, 60), 19, 0, 1, 0, 0, 0, 30, 'A')
    points('I', (0, 0, 3), (12, 0, 0), (64, 0, -1), (0, 64, -1)); a.variables('I', (11, 639), (256, 4))
    user('I', 61, b'one', 0); a.eq('I', 0, 0x23C); a.eq('I', 1, a.AREA)
    a.lea(4, 'state'); a.w(0xE1530004); a.check('I', NE)
    vdu(18, 0, 128, 16); user('I', 60, b'pad', 'state')
    vdu(plot(65, 0, -4), plot(69, 40, 0))       # still colour 3 and at 10, 60
    a.op('I', 60, 0, 0, 0); a.eq('I', 0, 0x23C); a.variables('I', (256, 80), (154, 0), (153, 2))
    a.mov(0, 0x86); a.swi(X | Byte); a.eq('I', 1, 4); a.eq('I', 2, 5)
    user('I', 41, b'pad', 5, 14); a.eq('I', 5, 3); user('I', 41, b'pad', 20, 0); a.eq('I', 5, 3)
    user('I', 41, b'pad', 6, 1); a.eq('I', 5, 0); user('I', 41, b'pad', 2, 15); a.eq('I', 5, 7)
    user('I', 43, b'one', 0, 0); a.eq('I', 5, 0); points('I', (0, 0, 0), (40, 0, 0))
    a.finish()
    a.label('colours'); a.b += bytes(range(8, 24))
    a.label('state'); a.b += bytes(0x140)
    return a.done()

def sprite_file():
    """What SpriteFile leaves in Pics, as the format is documented."""
    data = struct.pack('<3I', 2, 16, 16 + 2 * 164)
    for name, colour in ((b'one', 1), (b'two', 2)):     # 20 x 10, one point set
        rows = [bytearray(12) for _ in range(10)]
        rows[9 - 4][1] = colour << 4                    # x = 3, y = 4 from the bottom
        data += struct.pack('<I12s7I', 164, name, 2, 9, 0, 15, 44, 44, 12) + b''.join(rows)
    return data

def spritefile():
    """Sprite files and the screen as a file.  Leaves Pics and Screen."""
    a = SpriteChecks('Files', b'SpriteFile'); vdu, points, user = a.vdu, a.points, a.user
    second = a.AREA + 0x8000
    a.area('A'); a.area('A', second); vdu(22, 12)
    for name, colour in ((b'one', 1), (b'two', 2)):
        user('A', 15, name, 0, 20, 10, 12); user('A', 42, name, 3, 4, colour, 0)
    a.op('B', 256 + 12, a.AREA, b'Pics')
    a.mov(0, 5); a.lea(1, a.name_at(b'Pics')); a.swi(X | File); a.check('B', VS)
    a.w(0xE1A02602); a.w(0xE1A02A22); a.eq('B', 2, 0xFF9)   # its type, bits 8 to 19
    a.eq('B', 4, 12 + 2 * (44 + 3 * 4 * 10))
    # another "two" and a third are merged with them
    a.op('C', 256 + 15, second, b'two', 0, 8, 8, 12); a.op('C', 256 + 15, second, b'new', 0, 8, 8, 12)
    a.op('C', 256 + 12, second, b'Pics2'); a.op('C', 256 + 11, a.AREA, b'Pics2')
    a.op('C', 256 + 8, a.AREA); a.eq('C', 3, 3); a.eq('C', 5, 16 + 164 + 2 * 76)
    user('C', 40, b'two'); a.eq('C', 3, 8); user('C', 41, b'one', 3, 4); a.eq('C', 5, 1)
    a.op('D', 256 + 10, second, b'Pics'); a.op('D', 256 + 8, second); a.eq('D', 3, 2)
    a.op('D', 256 + 41, second, b'two', 3, 4); a.eq('D', 5, 2)
    a.area('D', second, 100); a.op('D', 256 + 10, second, b'Pics', bad=VC); a.error('D', 0x83)
    a.op('D', 256 + 10, second, b'Nope', bad=VC); a.error('D', 0xD6)
    # part of the screen, with its palette
    vdu(18, 0, 6, plot(4, 0, 0), plot(101, 400, 400), 18, 0, 3, plot(4, 210, 100),
        plot(101, 300, 200), 19, 3, 16, 255, 0, 255, 24, words(202, 96, 330, 300))
    a.op('E', 2, None, b'Screen', 1); vdu(20, 26, 12, 16)
    vdu(24, words(602, 600, 1279, 1023)); a.op('E', 3, None, b'Screen')
    points('E', (602, 600, 6), (608, 604, 6), (610, 604, 3), (700, 704, 3), (702, 704, 6),
           (730, 804, 6), (732, 804, 0), (730, 808, 0), (600, 600, -1))
    a.mov(0, 3); a.mov(1, 16); a.swi(X | ReadPalette); a.check('E', VS)
    a.w(0xE1A02422); a.eq('E', 2, 0xF000F0)       # &BBGGRR
    vdu(22, 0); a.op('F', 3, None, b'Screen')     # back to mode 12
    points('F', (0, 0, 6), (6, 4, 6), (8, 4, 3))
    a.op('F', 3, None, b'ReadMe', bad=VC)
    # the type of a file, set again with the time kept
    a.op('G', 2, None, b'Screen', 0); a.mov(0, 17); a.lea(1, a.name_at(b'Screen'))
    a.swi(X | File); a.eq('G', 0, 1); a.movr(6, 2); a.movr(7, 3)
    a.mov(0, 18); a.ldrv(2, 0xFFD); a.swi(X | File); a.check('G', VS)
    a.mov(0, 17); a.swi(X | File); a.cmpr(3, 7); a.check('G', NE)
    a.w(0xE0262002); a.eq('G', 2, 0x400)
    a.finish(); return a.done()

# Colours of the bottom left, bottom right, top left and top right quarter
RED, GREEN, BLUE, YELLOW, WHITE = (15, 0, 0), (0, 15, 0), (0, 0, 15), (15, 15, 0), (15, 15, 15)
TWO, FOUR = ([(1, WHITE)] * 4), [(1, RED), (2, YELLOW), (1, RED), (3, WHITE)]
MANY = [(1, RED), (2, GREEN), (4, BLUE), (7, WHITE)]
MOST = [(3, RED), (12, GREEN), (48, BLUE), (63, WHITE)]
SCREENS = [(0, TWO), (1, FOUR), (2, MANY), (4, TWO), (5, FOUR), (8, FOUR), (9, MANY), (10, MOST),
           (12, MANY), (13, MOST), (15, MOST)]
NEW_SCREENS = [(16, MANY), (17, MANY), (18, TWO), (19, FOUR), (20, MANY), (21, MOST), (24, MOST),
               (25, TWO), (26, FOUR), (27, MANY), (28, MOST)]

LONG = 2 + 4 * 15

def screens(shown=SCREENS):
    """Fills the screen in each of these modes and waits for a key after each."""
    a = Asm()
    a.adr(4, 'data'); a.mov(6, len(shown))
    a.label('screen'); a.mov(5, LONG)
    a.label('next'); a.w(0xE4D40001); a.swi(WriteC); a.w(0xE2555001); a.b_('next', NE)
    a.swi(ReadC); a.w(0xE2566001); a.b_('screen', NE)
    a.swi(WriteI + 22); a.swi(WriteI + 0); a.swi(Exit)
    a.label('data')
    for mode, quarters in shown:
        codes = bytes([22, mode])
        w, h = 640, 512                 # of a quarter
        if mode in MODES:
            w, h = {528: 1056, 1056: 1056}.get(MODES[mode][5], 640), MODES[mode][6] << MODES[mode][4] >> 1
        for i, (colour, _) in enumerate(quarters):
            x, y = i % 2 * w, i // 2 * h
            codes += bytes([18, 0, colour]) + plot(4, x, y) + plot(101, x + w - 1, y + h - 1)
        a.b += codes.ljust(LONG, b'\x06')
    a.b += bytes(-len(a.b) % 4)
    return a.done()


def heaptest(steps=300):
    """OS_Heap, by a fixed list of claims, frees and changes of size, each
    block filled and checked, and OS_HeapSort."""
    a = Checks('Heap'); heap, size = 0x20000, 0x4000
    def do(reason, letter, bad=VS):
        a.mov(0, reason); a.movi(1, heap); a.swi(X | Heap); a.check(letter, bad)
    a.movi(1, heap); a.mov(2, 0); a.w(0xE5812000)             # no heap there yet
    do(1, 'A', VC); a.ldrr(1, 0); a.eq('A', 1, 0x182)
    a.movi(3, size); do(0, 'B'); do(1, 'B'); a.eq('B', 2, size - 20); a.eq('B', 3, size - 16)
    plan, held, x = [], {}, 12345
    for _ in range(steps):
        x = (x * 1103515245 + 12345) & 0x7FFFFFFF
        slot, n = x >> 8 & 31, (x >> 13) % 380 + 1
        kind = 0 if slot not in held else 1 + (x >> 24 & 1)
        plan.append(kind | slot << 8 | n << 16)
        if kind == 1: del held[slot]
        else: held[slot] = n
    plan += [1 | slot << 8 for slot in held]
    a.lea(10, 'plan')
    a.label('step'); a.w(0xE49A7004)                          # LDR r7,[r10],#4
    a.cmn(7, 1); a.b_('planned', EQ)
    a.w(0xE1A06427); a.w(0xE20660FF)                          # r6 = slot
    a.lea(11, 'slots'); a.w(0xE08BB186)                       # r11 -> {address, size}
    a.w(0xE1A0C827)                                           # r12 = size
    a.w(0xE59B2000)                                           # r2 = address
    a.w(0xE31700FF); a.b_('claim', EQ)
    a.w(0xE59B3004)                                           # check r3 bytes
    a.label('verify'); a.w(0xE2533001); a.w(0xE7D24003); a.w(0xE1540006); a.check('C', NE)
    a.cmp(3, 0); a.b_('verify', NE)
    a.w(0xE3170001); a.b_('change', EQ)
    do(6, 'D'); a.w(0xE59B4004); a.cmpr(3, 4); a.check('D', CC)
    do(3, 'E'); a.b_('step')
    a.label('change'); a.w(0xE59B4004); a.w(0xE04C3004); do(4, 'F')
    a.w(0xE59B3004); a.cmpr(3, 12); a.movc(3, 12, CS)         # what was kept
    a.label('kept'); a.w(0xE2533001); a.w(0xE7D24003); a.w(0xE1540006); a.check('G', NE)
    a.cmp(3, 0); a.b_('kept', NE); a.b_('fill')
    a.label('claim'); a.movr(3, 12); do(2, 'H')
    a.label('fill'); a.w(0xE58B2000); a.w(0xE58BC004); a.movr(3, 12)
    a.label('fills'); a.w(0xE2533001); a.w(0xE7C26003); a.b_('fills', NE); a.b_('step')
    a.label('planned'); do(1, 'I'); a.eq('I', 2, size - 20); a.eq('I', 3, size - 16)
    a.movi(3, 0x1000); do(5, 'J'); do(1, 'J'); a.eq('J', 3, size + 0x1000 - 16)
    a.ldrv(3, -0x2000); do(5, 'J'); do(1, 'J'); a.eq('J', 3, size - 0x1000 - 16)
    a.movi(3, size); do(2, 'K', VC); a.ldrr(1, 0); a.eq('K', 1, 0x184)
    a.ldrv(2, heap + 0x100); do(3, 'L', VC); a.ldrr(1, 0); a.eq('L', 1, 0x185)
    # OS_HeapSort: cardinals, integers, text, a routine, and whole elements
    def sort(letter, kind, before, after, base=None):
        n = len(a.b); a.b_(f'after{n}')
        a.label(f'data{n}')
        for v in before: a.at(v, 0x8000) if isinstance(v, str) else a.w(v)
        a.label(f'after{n}')
        a.mov(0, len(before)); a.lea(1, f'data{n}')
        a.lea(2, kind) if isinstance(kind, str) else a.mov(2, kind)
        a.mov(3, 5); a.swi(X | HeapSort); a.check(letter, VS)
        a.lea(1, f'data{n}')
        for v in after:
            a.w(0xE4910004)                                   # LDR r0,[r1],#4
            a.lea(8, v) if isinstance(v, str) else a.ldrv(8, v)
            a.cmpr(0, 8); a.check(letter, NE)
    numbers = [5, -3, 77, 0, 12, -100, 77, 3, 1]
    card = lambda v: v & 0xFFFFFFFF
    sort('M', 0, numbers, sorted(numbers, key=card))
    sort('N', 1, numbers, sorted(numbers))
    sort('O', 'down', numbers, sorted(numbers, reverse=True))
    sort('P', 4, ['w1', 'w2', 'w3', 'w4'], ['w3', 'w1', 'w4', 'w2'])
    sort('Q', 5, ['w1', 'w2', 'w3', 'w4'], ['w2', 'w3', 'w1', 'w4'])
    a.mov(0, 6); a.lea(1, 'pointers'); a.w(0xE3811103)        # bits 30 and 31
    a.mov(2, 4); a.lea(4, 'elements'); a.mov(5, 7); a.swi(X | HeapSort); a.check('R', VS)
    a.same('R', 'elements', 'inorder')
    a.finish()
    # r0, r1 -> LT if r0 is the larger; r12 must be 5
    a.label('down'); a.w(0xE35C0005); a.w(0x1A000001); a.w(0xE1510000); a.w(0xE1A0F00E)
    a.w(0xE3500000); a.w(0xE1A0F00E)
    for n, t in (('w1', 'delta'), ('w2', 'Zulu'), ('w3', 'bravo'), ('w4', 'echo')):
        a.label(n); a.text(t)
    words = ['kilo', 'lima', 'alfa', 'mike', 'golf', 'hotel']
    # each 7 bytes; no 0 but spaces inside, so that all can be compared
    a.label('elements'); a.b += b''.join(w.encode().ljust(6) + b'\r' for w in words) + b'\0'
    a.label('inorder'); a.b += b''.join(w.encode().ljust(6) + b'\r' for w in sorted(words)) + b'\0'
    a.b += bytes(-len(a.b) % 4)
    a.label('pointers'); a.b += bytes(24)
    a.label('slots'); a.b += bytes(256)
    a.label('plan')
    for v in plan + [-1]: a.w(v)
    return a.done()

def fsctest():
    """OS_FSControl, the calls that write nothing.  It ends by running Hello."""
    a = Checks('FSControl')
    def fs(why, r1=None, r2=None, r3=None, bad=None):    # text: a label
        for reg, v in ((1, r1), (2, r2), (3, r3)):
            if isinstance(v, str): a.lea(reg, v)
            elif v is not None: a.ldrv(reg, v)
        a.mov(0, why); a.swi(X | FSControl)
        if bad: a.check(bad[0], VC); a.ldrr(10, 0); a.eq(bad[0], 10, bad[1])
    def ok(letter, why, *r):
        fs(why, *r); a.check(letter, VS); a.eq(letter, 0, why)
    # A: reasons that do not exist
    fs(3, bad=('A', 0x401)); fs(99, bad=('A', 0x401))
    # B: is there such a filing system?
    ok('B', 13, 'adfs', 0); a.eq('B', 1, 8); a.cmp(2, 0); a.check('B', EQ)
    ok('B', 13, 'ram', 1); a.eq('B', 1, 23)
    ok('B', 13, 'nofs', 1); a.eq('B', 2, 0)
    ok('B', 13, 77); a.eq('B', 1, 77); a.eq('B', 2, 0)
    fs(13, 'adfs', 1, bad=('B', 0xF9)); fs(13, 'star', 0, bad=('B', 0xF9))
    # C: number to name
    ok('C', 33, 8, 'buf', 20); a.eq('C', 1, 8); a.eq('C', 3, 20); a.same('C', 'buf', 'name')
    ok('C', 33, 77, 'buf', 20); a.lea(5, 'buf'); a.ldrb(4, 5, 0); a.eq('C', 4, 0)
    fs(33, 8, 'buf', 4, bad=('C', 0x1E4))
    a.pool_here()
    # D: file types to text, and back
    word = lambda s: int.from_bytes(s.encode(), 'little')
    for t, s in ((0xFFFFF, 'Text    '), (0xFF8, 'Absolute'), (0x123, '&123    ')):
        ok('D', 18, 0, t); a.eq('D', 2, word(s[:4])); a.eq('D', 3, word(s[4:]))
    a.lea(0, 'typevar'); a.lea(1, 'fred'); a.mov(2, 4); a.mov(3, 0); a.mov(4, 0); a.swi(SetVarVal)
    ok('D', 18, 0, 0x123); a.eq('D', 2, word('Fred')); a.eq('D', 3, word('    '))
    for s, t in (('text', 0xFFF), ('fred', 0x123), ('feb', 0xFEB), ('base4', 0xFFF), ('bbc', 0xFF7)):
        ok('E', 31, s); a.eq('E', 2, t)
    fs(31, 'nofs', bad=('E', 0xFC))
    a.lea(0, 'typevar'); a.w(0xE3E02000); a.mov(3, 0); a.mov(4, 0); a.swi(SetVarVal)
    a.pool_here()
    # F: the temporary filing system, and the handles below those of programs
    ok('F', 20); a.cmp(1, 0); a.check('F', EQ)
    a.mov(0, 0x40); a.lea(1, 'data'); a.swi(Find); a.movr(1, 0); a.movr(10, 0)
    fs(21); a.check('F', VS); a.cmp(1, 0); a.check('F', EQ); a.eq('F', 2, 0x1008)
    ok('F', 21, 99); a.eq('F', 1, 0)
    # G: filing systems before names
    ok('G', 11, 'full'); a.eq('G', 2, 8); a.eq('G', 3, 0); a.lea(4, 'data'); a.movr(6, 1)
    a.lea(7, 'data'); a.equal('G')
    ok('G', 11, 'dashes'); a.eq('G', 2, 8); a.movr(6, 1); a.ldrb(5, 3, 0); a.eq('G', 5, ord('X'))
    a.lea(7, 'data'); a.equal('G')
    ok('G', 11, 'data'); a.eq('G', 2, 0xFFFFFFFF)
    fs(11, 'nosuch', bad=('G', 0xF8))
    ok('G', 19)
    a.pool_here()
    # H: all files are closed
    a.mov(0, 0x40); a.lea(1, 'data'); a.swi(Find); a.movr(10, 0)
    ok('H', 22); a.movr(1, 10); a.swi(X | BGet); a.check('H', VC); a.ldrr(2, 0); a.eq('H', 2, 0xDE)
    # I: count
    ok('I', 28, 'docs', None, 1); a.eq('I', 2, 20); a.eq('I', 3, 1)
    ok('I', 28, 'docs', None, 0); a.eq('I', 3, 0)
    ok('I', 28, 'dstar', None, 0); a.eq('I', 2, 1024); a.eq('I', 3, 1)
    for start, n in ((0, 1), (0x40, 0)):
        a.mov(4, 0); a.mov(5, start); a.mov(6, 0); a.mov(7, 255)
        ok('I', 28, 'note', None, 4); a.eq('I', 3, n); a.eq('I', 5, start)
    fs(28, 'nofile', None, 0, bad=('I', 0xD6)); fs(28, 'empty', None, 0, bad=('I', 0xCC))
    a.pool_here()
    # J: directories
    def there(letter, name, typ):
        a.mov(0, 5); a.lea(1, name); a.swi(X | File); a.check(letter, VS); a.eq(letter, 0, typ)
    ok('J', 0, 'docs'); there('J', 'leaf', 1)
    ok('J', 0, 'empty'); there('J', 'leaf', 0); there('J', 'data', 1)
    ok('J', 1, 'docs'); there('J', 'liblea', 1)
    ok('J', 1, 'empty'); there('J', 'liblea', 0)
    fs(0, 'nofile', bad=('J', 0xD6)); there('J', 'data', 1)
    ok('J', 0, 'adfsdocs'); there('J', 'leaf', 1); ok('J', 0, 'empty')
    # K: which filing system
    ok('K', 14, 0); ok('K', 20); a.eq('K', 1, 0)
    a.mov(0, 0x4F); a.lea(1, 'data'); a.swi(X | Find); a.check('K', VC)
    there('K', 'fulldata', 1)
    ok('K', 14, 8); there('K', 'data', 1)
    ok('K', 14, 'adfs'); there('K', 'data', 1)
    fs(14, 'nofs', bad=('K', 0xF8)); fs(14, 23, bad=('K', 0x1C4))
    a.pool_here()
    # L: one in a module
    ok('L', 12, 'module', 16, 0)
    ok('L', 13, 'testfs', 1); a.eq('L', 1, 99); a.cmp(2, 0); a.check('L', EQ)
    ok('L', 33, 99, 'buf', 20); a.same('L', 'buf', 'testfs')
    ok('L', 17, 'testfs', 'fred', 0); fs(17, 'nofs', 'fred', 0, bad=('L', 0xF8))
    ok('L', 14, 'testfs'); fs(16, 99, bad=('L', 0xF9))
    a.mov(0, 0); a.mov(1, 0); a.swi(Args); a.eq('L', 0, 99)
    a.mov(0, 5); a.lea(1, 'data'); a.swi(X | File); a.check('L', VC); a.ldrr(2, 0); a.eq('L', 2, 0xFD)
    there('L', 'fulldata', 1)
    a.pool_here()
    # it goes while it is selected, and comes back
    ok('L', 16, 'testfs'); ok('L', 16, 'testfs'); ok('L', 20); a.eq('L', 1, 0)
    ok('L', 12, 'module', 16, 0); ok('L', 20); a.lea(3, 'module'); a.cmpr(1, 3); a.check('L', NE)
    ok('L', 14, 8); there('L', 'data', 1); ok('L', 16, 'testfs')
    ok('L', 13, 'testfs', 1); a.eq('L', 2, 0)
    # M: a new application
    ok('M', 2, 'fred', 0, 'name'); a.swi(GetEnv); a.movr(6, 0); a.lea(7, 'envstring'); a.equal('M')
    # N: options
    ok('N', 10, 1, 1); ok('N', 10, 0, 0); fs(10, 3, 0, bad=('N', 2))
    # the lists, and the program goes on in another one
    a.swi(WriteS); a.text('FSControl passed'); a.swi(NewLine)
    for why, name in ((5, 'docs'), (9, 'note'), (32, 'note')):
        ok('O', why, name)
    ok('O', 1, 'docs')
    for why, name in ((7, 'empty'), (8, 'empty')): ok('O', why, name)
    ok('O', 1, 'empty')
    fs(4, 'hello'); a.check('P', VC); a.check('P', VS)
    a.finish()
    for n, t in (('adfs', 'adfs:'), ('ram', 'RAM'), ('nofs', 'nofs'), ('star', 'ad*'), ('name', 'adfs'),
                 ('typevar', 'File$Type_123'), ('fred', 'Fred'), ('text', ' text '), ('feb', 'feb'),
                 ('base4', '4_333333'), ('bbc', 'BBC FONT'), ('data', 'Data'), ('full', 'ADFS:Data'),
                 ('dashes', '-adfs#X-Data'), ('nosuch', 'nosuch:Data'), ('docs', 'Docs'),
                 ('dstar', 'D*'), ('note', '$.Docs.Note'), ('nofile', 'NoFile'), ('empty', ''),
                 ('leaf', 'Note'), ('liblea', '%.Note'), ('adfsdocs', 'adfs:Docs'),
                 ('fulldata', 'ADFS:$.Data'), ('testfs', 'TestFS'), ('envstring', 'adfs Fred'),
                 ('hello', 'Hello')):
        a.label(n); a.text(t)
    a.label('module'); a.b += bytes(16)
    a.label('block'); a.w(16 + 40); a.b += bytes(28); a.w(99 | 16 << 8); a.w(0); a.text('TestFS')
    a.label('buf'); a.b += bytes(24)
    return a.done()

def fscwrite():
    """OS_FSControl, the calls that change the disc.  Needs $.Docs.Out."""
    a = Checks('FSControl')
    def fs(why, r1=None, r2=None, r3=None, bad=None, letter=None):
        for reg, v in ((1, r1), (2, r2), (3, r3)):
            if isinstance(v, str): a.lea(reg, v)
            elif v is not None: a.ldrv(reg, v)
        a.mov(0, why); a.swi(X | FSControl)
        if bad: a.check(letter, VC); a.ldrr(10, 0); a.eq(letter, 10, bad)
        else: a.check(letter, VS); a.eq(letter, 0, why)
    def info(letter, name, typ):
        a.mov(0, 5); a.lea(1, name); a.swi(X | File); a.check(letter, VS); a.eq(letter, 0, typ)
    def count(letter, name, n, size=None):
        fs(28, name, None, 1, letter=letter); a.eq(letter, 3, n)
        if size is not None: a.eq(letter, 2, size)
    def crc(name):              # -> r0
        a.mov(0, 255); a.lea(1, name); a.lea(2, 'buf'); a.mov(3, 0); a.swi(File)
        a.lea(1, 'buf'); a.w(0xE0812004); a.mov(0, 0); a.mov(3, 1); a.swi(CRC)
    # A: a directory and all in it, with their attributes and times
    fs(24, 'out', 'locked', letter='A')
    fs(26, 'docs', 'copy', 1 | 2, letter='A'); count('A', 'copy', 2)
    info('A', 'copyout', 1); a.eq('A', 4, 12050); a.eq('A', 5, 0x0B)
    fs(24, 'out', 'usual', letter='A')
    # B: not over a file that is there, or locked; then it is
    fs(26, 'out', 'copyout', 256, bad=0xC4, letter='B')
    fs(26, 'out', 'copyout', 2, letter='B'); info('B', 'copyout', 1); a.eq('B', 5, 3)
    a.pool_here()
    # C: in small pieces, with the caller's memory; a new time stamp
    a.lea(8, 'room'); a.movr(11, 8)
    a.lea(1, 'out'); a.lea(2, 'part'); a.ldrv(3, 0x2000 | 0x400); a.movr(8, 11); a.mov(0, 26)
    a.swi(X | FSControl); a.check('C', VS); a.cmpr(8, 11); a.check('C', NE)
    crc('out'); a.movr(11, 0); crc('part'); a.cmpr(0, 11); a.check('C', NE)
    # D: newer than the other one: the copy with the new time, not the old one
    fs(26, 'memo', 'copymemo', 4096 | 2 | 1024, letter='D'); info('D', 'copymemo', 1); a.eq('D', 3, 0)
    fs(26, 'memo', 'new', 1024, letter='D'); info('D', 'new', 1); a.w(0xE1A02422)
    a.eq('D', 2, 0xFFFFFF)
    fs(26, 'memo', 'new', 4096 | 2 | 256, letter='D'); info('D', 'new', 1)
    a.cmp(3, 0); a.check('D', EQ)
    # E: moved, and renamed
    fs(26, 'part', 'moved', 128, letter='E'); info('E', 'part', 0); info('E', 'moved', 1)
    fs(25, 'moved', 'part', letter='E'); info('E', 'moved', 0); info('E', 'part', 1)
    fs(25, 'moved', 'part', bad=0xD6, letter='E')
    a.pool_here()
    # F: only the directories; a whole tree to a name with *
    fs(26, 'docs', 'instar', 1 | 2048, bad=0xD6, letter='F')
    a.mov(0, 8); a.lea(1, 'in'); a.mov(4, 0); a.swi(File)
    fs(26, 'docs', 'instar', 1 | 2048, letter='F'); info('F', 'indocs', 2); count('F', 'in', 0)
    fs(26, 'dstar', 'instar', 1 | 2, letter='F'); count('F', 'indocs', 2)
    # G: not into itself
    fs(26, 'in', 'indocsx', 1, bad=0x1C1, letter='G'); info('G', 'indocsx', 0)
    fs(26, 'memo', 'memo', 2, bad=0x1C1, letter='G'); info('G', 'memo', 1)
    # H: wiped
    fs(27, 'instar', None, 0, letter='H'); count('H', 'in', 2)
    fs(24, 'inout', 'locked', letter='H')
    fs(27, 'in', None, 1, bad=0xC3, letter='H'); fs(27, 'in', None, 3, letter='H'); info('H', 'in', 0)
    for n in ('copy', 'part', 'new'): fs(27, n, None, 3, letter='H'); info('H', n, 0)
    # I: nothing stays open, and discs can still be read
    fs(23, letter='I'); info('I', 'memo', 1); fs(15, letter='I')
    a.finish()
    for n, t in (('docs', 'Docs'), ('out', 'Docs.Out'), ('memo', 'Docs.Note'), ('copy', 'Copy'),
                 ('copyout', 'Copy.Out'), ('copymemo', 'Copy.Note'), ('locked', 'LWR'),
                 ('usual', 'WR'), ('part', 'Part'), ('new', 'New'), ('moved', 'Moved'),
                 ('in', 'In'), ('instar', 'In.*'), ('indocs', 'In.Docs'), ('dstar', 'Doc*'),
                 ('indocsx', 'In.Docs.X'), ('inout', 'In.Docs.Out')):
        a.label(n); a.text(t)
    a.label('room'); a.at('small', 0x8000); a.w(700)
    a.label('small'); a.b += bytes(700)
    a.label('buf'); a.w(0)
    return a.done()

def fscram():
    """The RAM disc, with a file Kept, as the temporary and the current filing
    system.  It is the temporary one when the program ends."""
    a = Checks('FSControl')
    def fs(letter, why, r1=0, r2=None, r3=None):
        for reg, v in ((1, r1), (2, r2), (3, r3)):
            if isinstance(v, str): a.lea(reg, v)
            elif v is not None: a.ldrv(reg, v)
        a.mov(0, why); a.swi(X | FSControl); a.check(letter, VS)
    def there(letter, name, typ):
        a.mov(0, 5); a.lea(1, name); a.swi(X | File); a.check(letter, VS); a.eq(letter, 0, typ)
    # A: temporary, and back
    there('A', 'kept', 0); fs('A', 11, 'ramkept'); a.eq('A', 2, 8)
    a.movr(6, 1); a.lea(7, 'kept'); a.equal('A'); there('A', 'kept', 1)
    fs('A', 19); there('A', 'kept', 0)
    # B: from one to the other
    fs('B', 26, 'ramkept', 'ramtwo', 2); fs('B', 26, 'hello', 'ramstar', 2)
    fs('B', 28, 'rampat', None, 0); a.eq('B', 3, 3)
    # C: the current one
    fs('C', 14, 23); there('C', 'two', 1); fs('C', 11, 'adfs'); a.eq('C', 2, 23)
    there('C', 'two', 0); fs('C', 19); there('C', 'two', 1); fs('C', 14, 8); there('C', 'two', 0)
    # D: with its directory; its files stay when everything is closed
    fs('D', 0, 'ramroot'); there('D', 'two', 1)
    a.mov(0, 0x40); a.lea(1, 'two'); a.swi(Find); a.movr(1, 0)
    a.mov(0, 21); a.swi(FSControl); a.eq('D', 2, 0x1017)
    fs('D', 23); there('D', 'two', 1); fs('D', 14, 8)
    fs('E', 11, 'ramkept')
    a.finish()
    for n, t in (('kept', 'Kept'), ('two', 'Two'), ('ramkept', 'RAM:Kept'), ('ramtwo', 'RAM:Two'),
                 ('hello', 'Hello'), ('ramstar', 'RAM:$.*'), ('rampat', 'RAM:*'), ('adfs', 'ADFS:'),
                 ('ramroot', 'RAM:$')):
        a.label(n); a.text(t)
    return a.done()

def fscask():
    """Copies with questions, all in Docs to Asked."""
    a = Checks('Copy')
    a.mov(0, 26); a.lea(1, 'from'); a.lea(2, 'to'); a.mov(3, 1 | 8 | 16); a.swi(X | FSControl)
    a.check('A', VS)
    a.finish()
    a.label('from'); a.text('Docs.*'); a.label('to'); a.text('Asked.*')
    return a.done()

def fscapp():
    """Fills the module area, so that the copy is made with the memory of this
    program, which then ends."""
    a = Checks('Copy')
    a.movi(5, 0x100000)
    a.label('claim'); a.mov(0, 6); a.movr(3, 5); a.swi(X | Module); a.b_('claim', VC)
    a.w(0xE1A050A5); a.cmpi(5, 0x800); a.b_('claim', CS)    # half of it
    a.mov(0, 26); a.lea(1, 'from'); a.lea(2, 'to'); a.mov(3, 32); a.swi(FSControl)
    a.check('A', AL)
    a.finish()
    a.label('from'); a.text('Docs.Out'); a.label('to'); a.text('Large')
    return a.done()

def writers():
    """The programs for the session that writes.  Those that only read are not
    among them: a directory in L format has room for 47 names."""
    reads = {'Screens', 'SpriteTest', 'VduTest', 'HeapTest', 'ConvTest', 'ClockTest', 'TextTest'}
    return {**{n: p for n, p in build().items() if n not in reads},
            'FscWrite': fscwrite(), 'FscAsk': fscask(), 'FscApp': fscapp()}

def build():
    return {'SwiTest': switest(), 'GenErr': generr(), 'BadSwi': badswi(),
            'Returns': returns(), 'Fault': fault(), 'Undef': undef(),
            'FileTest': filetest(), 'VarTest': vartest(), 'LineTest': linetest(),
            'CtrlTest': handler(), 'ExitTest': exittest(), 'MemTest': bigprog(),
            'WriteTest': writetest(), 'OutTest': outtest(), 'IrqTest': irqtest(), 'VecTest': vectest(), 'KernelTest': kerneltest(),
            'EscTest': esctest(), 'ClockTest': clocktest(), 'TextTest': texttest(),
            'ModTest': modtest(), 'ConvTest': convtest(), 'HeapTest': heaptest(),
            'VduTest': vdutest(), 'SpriteTest': spritetest(),
            'SpriteFile': spritefile(), 'Screens': screens(),
            'TestMod': (0xFFA, testmodule())}
