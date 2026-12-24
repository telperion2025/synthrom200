#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Small hand-assembled programs for the program and SWI tests.

They follow the public RISC OS conventions only (SWI number in the
instruction, X bit, V on error, load and start at &8000), so they would run
the same way on a real RISC OS 2 machine.  build() returns {name: bytes}.
"""
import struct

AL, EQ, NE, CS, CC, VS, VC = 0xE, 0x0, 0x1, 0x2, 0x3, 0x6, 0x7
X = 0x20000
(WriteC, WriteS, Write0, NewLine) = range(4)
GetEnv, Exit, ReadUnsigned, GenerateError = 0x10, 0x11, 0x21, 0x2B
File, Args, BGet, BPut, GBPB, Find, ReadLine, Control = range(0x08, 0x10)
ReadVarVal, SetVarVal, ChangeEnvironment, WriteN = 0x23, 0x24, 0x40, 0x46
WriteI = 0x100
NoSuchSWI = 0x1E6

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
    def adr(self, rd, to):
        self.fix.append(('a', len(self.b), to)); self.w(0xE28F0000 | rd << 12)
    def ldr(self, rd, to):
        self.fix.append(('l', len(self.b), to)); self.w(0xE59F0000 | rd << 12)
    def mov(self, rd, imm):
        assert imm < 256; self.w(0xE3A00000 | rd << 12 | imm)
    def movr(self, rd, rm):
        self.w(0xE1A00000 | rd << 12 | rm)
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
            else:
                assert 0 <= d < (256 if kind == 'a' else 4096), (to, d)
                v |= d
            struct.pack_into('<I', self.b, at, v)
        return bytes(self.b)

class Checks(Asm):
    """A program that prints '<name> passed' or '<name> test <letter> failed'."""
    def __init__(self, name):
        super().__init__(); self.name, self.n = name, 0
    def check(self, letter, bad):   # fail with the letter if `bad`
        self.mov(9, ord(letter)); self.b_('fail', bad)
    def eq(self, letter, reg, v):
        self.n += 1
        self.ldr(8, f'k{self.n}'); self.cmpr(reg, 8); self.check(letter, NE)
        self.consts = getattr(self, 'consts', []) + [(f'k{self.n}', v)]
    def same(self, letter, a, b):   # NUL-terminated text at two labels
        self.n += 1
        self.lea(6, a); self.lea(7, b); self.label(f's{self.n}')
        self.w(0xE4D60001 | 4 << 12); self.w(0xE4D70001 | 5 << 12)   # LDRB r4/r5,[],#1
        self.cmpr(4, 5); self.check(letter, NE)
        self.cmp(4, 0); self.b_(f's{self.n}', NE)
    def lea(self, rd, to):          # address of any label in the program
        self.n += 1
        self.ldr(rd, f'k{self.n}')
        self.consts = getattr(self, 'consts', []) + [(f'k{self.n}', to)]
    def finish(self):
        self.swi(WriteS); self.text(self.name + ' passed'); self.swi(NewLine); self.swi(Exit)
        self.label('fail')
        self.swi(WriteS); self.text(self.name + ' test ')
        self.movr(0, 9); self.swi(WriteC)
        self.swi(WriteS); self.text(' failed'); self.swi(NewLine); self.swi(Exit)
        self.late = []
        for k, v in self.consts:
            self.label(k)
            if isinstance(v, str):
                self.late.append((len(self.b), v)); v = 0
            self.w(v)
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

def build():
    return {'SwiTest': switest(), 'GenErr': generr(), 'BadSwi': badswi(),
            'Returns': returns(), 'Fault': fault(), 'Undef': undef(),
            'FileTest': filetest(), 'VarTest': vartest(), 'LineTest': linetest(),
            'CtrlTest': handler(), 'ExitTest': exittest(), 'MemTest': bigprog(),
            'WriteTest': writetest(), 'OutTest': outtest()}
