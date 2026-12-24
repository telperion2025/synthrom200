#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Small hand-assembled programs for the program and SWI tests.

They follow the public RISC OS conventions only (SWI number in the
instruction, X bit, V on error, load and start at &8000), so they would run
the same way on a real RISC OS 2 machine.  build() returns {name: bytes}.
"""
import struct

AL, EQ, NE, VS, VC = 0xE, 0x0, 0x1, 0x6, 0x7
X = 0x20000
(WriteC, WriteS, Write0, NewLine) = range(4)
GetEnv, Exit, ReadUnsigned, GenerateError = 0x10, 0x11, 0x21, 0x2B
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

def build():
    return {'SwiTest': switest(), 'GenErr': generr(), 'BadSwi': badswi(),
            'Returns': returns(), 'Fault': fault(), 'Undef': undef()}
