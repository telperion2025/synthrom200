#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Draws the fonts on the test disc and writes them as RISC OS files.

    python3 mkfont.py out.png       a sample of all characters

The letters are this project's own.  They are made of pieces that touch but do
not cover each other, because outlines are filled with the even-odd rule.
Plain.Medium has an Outlines file of version 6, Plain.Slanted of version 8, and
Pixel.Medium has the older x90y45 with 4 bits for each pixel at two sizes.
"""
import struct, sys
from PIL import Image, ImageChops, ImageDraw

EM, T, X, C = 500, 44, 250, 350                 # em, stem, heights of x and of capitals
K = 0.5523

# ---- pieces: lists of ('m' or 'l', x, y) and ('c', x1, y1, x2, y2, x3, y3) ----

def poly(*p):
    return [('m' if i == 0 else 'l', *q) for i, q in enumerate(p)]
def box(x0, y0, x1, y1):
    return poly((x0, y0), (x0, y1), (x1, y1), (x1, y0))
def V(x, y0, y1):
    return box(x, y0, x + T, y1)
def H(x0, x1, y):
    return box(x0, y, x1, y + T)
def arc(x0, y0, x1, y1, upright):
    """A quarter of an ellipse, starting upright or level."""
    a, b = (x0, y0 + (y1 - y0) * K), (x1 + (x0 - x1) * K, y1)
    if not upright:
        a, b = (x0 + (x1 - x0) * K, y0), (x1, y1 + (y0 - y1) * K)
    return ('c', *a, *b, x1, y1)
def quarter(n, cx, cy, rx, ry, t=T):
    """Of a ring: 1 = top right, 2 = top left, 3 = bottom left, 4 = bottom right."""
    sx, sy = (1 if n in (1, 4) else -1), (1 if n < 3 else -1)
    return [('m', cx + sx * rx, cy), arc(cx + sx * rx, cy, cx, cy + sy * ry, True),
            ('l', cx, cy + sy * (ry - t)),
            arc(cx, cy + sy * (ry - t), cx + sx * (rx - T), cy, False)]
def right(xm, x1, y0, y1, low=T, high=T):
    m = (y0 + y1) / 2
    return [quarter(1, xm, m, x1 - xm, y1 - m, high), quarter(4, xm, m, x1 - xm, m - y0, low)]
def left(x0, xm, y0, y1, low=T, high=T):
    m = (y0 + y1) / 2
    return [quarter(2, xm, m, xm - x0, y1 - m, high), quarter(3, xm, m, xm - x0, m - y0, low)]
def ring(x0, x1, y0, y1, low=T, high=T):
    m = (x0 + x1) / 2
    return left(x0, m, y0, y1, low, high) + right(m, x1, y0, y1, low, high)
def moved(pieces, fx, fy):
    def f(op):
        q = []
        for i in range(1, len(op), 2):
            q += [fx(op[i], op[i + 1]), fy(op[i], op[i + 1])]
        return (op[0], *q)
    return [[f(op) for op in p] for p in pieces]
def turned(pieces, w, h):
    return moved(pieces, lambda x, y: w - x, lambda x, y: h - y)
def mirror(pieces, w):
    return moved(pieces, lambda x, y: w - x, lambda x, y: y)
def sized(pieces, fx, fy, dx=0, dy=0):
    return moved(pieces, lambda x, y: x * fx + dx, lambda x, y: y * fy + dy)
def arch(x0, x1):
    """The right part of n, from the stem at x0"""
    def x(v):
        return x0 + (v - 84) * (x1 - x0 - T) / (196 - 84)
    return [('m', x0, 185), ('c', x(100), 228, x(125), 250, x(152), 250),
            ('c', x1 - 14, 250, x1, 215, x1, 160), ('l', x1, 0), ('l', x1 - T, 0), ('l', x1 - T, 160),
            ('c', x1 - T, 190, x1 - T - 14, 206, x(145), 206), ('c', x(115), 206, x0, 180, x0, 140)]
BOWL = [('m', 84, 200), ('c', 100, 235, 125, 250, 155, 250), ('c', 210, 250, 240, 205, 240, 125),
        ('c', 240, 45, 210, 0, 155, 0), ('c', 125, 0, 100, 15, 84, 50), ('l', 84, 105),
        ('c', 95, 65, 115, 44, 145, 44), ('c', 180, 44, 196, 75, 196, 125),
        ('c', 196, 175, 180, 206, 145, 206), ('c', 115, 206, 95, 185, 84, 145)]
def dot(x, y=0):
    return box(x, y, x + T + 4, y + 50)

w_ = [poly((15, 250), (60, 250), (105, 70), (152, 250), (192, 250), (239, 70), (284, 250), (329, 250),
           (262, 0), (216, 0), (172, 170), (128, 0), (82, 0))]
x_ = [poly((15, 0), (95, 128), (20, 250), (72, 250), (122, 168), (172, 250), (224, 250), (149, 128),
           (229, 0), (177, 0), (122, 88), (67, 0))]
six = right(130, 230, 0, 210) + [
    quarter(3, 130, 105, 100, 105), V(30, 105, 245), quarter(2, 130, 245, 100, 105), H(130, 210, 306),
    H(74, 130, 166)]
less = [poly((230, 235), (230, 185), (95, 125), (230, 65), (230, 15), (30, 105), (30, 145))]
bracket = [V(40, -60, 380), H(84, 130, -60), H(84, 130, 336)]
brace = [V(60, -60, 140), V(60, 180, 380), box(25, 140, 104, 180), H(104, 140, -60), H(104, 140, 336)]

GLYPHS = {                                      # width, pieces
    ' ': (140, []),
    '!': (130, [V(43, 100, 350), dot(41)]),
    '"': (190, [V(40, 230, 350), V(106, 230, 350)]),
    '#': (300, [H(20, 280, 80), H(20, 280, 210)] + [
        V(x, *y) for x in (75, 180) for y in ((0, 80), (124, 210), (254, 350))]),
    '%': (290, ring(20, 115, 190, 350) + ring(175, 270, 0, 160) + [
        poly((45, 0), (85, 0), (245, 350), (205, 350))]),
    '&': (300, six + [H(230, 285, 100)]),
    "'": (124, [V(40, 230, 350)]),
    '(': (150, left(40, 140, -60, 380)),
    ')': (150, right(10, 110, -60, 380)),
    '*': (170, sized(x_, .6, .55, 12, 205)),
    '+': (280, [H(40, 240, 103), V(118, 25, 103), V(118, 147, 225)]),
    ',': (130, [poly((41, 50), (89, 50), (89, 10), (60, -50), (30, -50), (48, 0), (41, 0))]),
    '-': (180, [H(30, 150, 110)]),
    '.': (130, [dot(41)]),
    '/': (170, [poly((10, 0), (55, 0), (160, 350), (115, 350))]),
    '0': (260, ring(30, 230, 0, 350)),
    '1': (260, [V(115, 0, 350), poly((115, 350), (115, 297), (55, 255), (55, 305))]),
    '2': (260, [quarter(1, 130, 250, 100, 100), H(45, 130, 306), H(30, 235, 0),
                poly((186, 250), (230, 250), (90, 44), (30, 44))]),
    '3': (260, right(130, 220, 175, 350, low=22) + right(130, 230, 0, 175, high=22) + [
        H(40, 130, 306), H(75, 130, 153), H(35, 130, 0)]),
    '4': (260, [V(160, 0, 350), poly((160, 350), (160, 280), (75, 128), (22, 128)),
                H(22, 160, 84), H(204, 240, 84)]),
    '5': (260, [H(50, 215, 306), V(50, 197, 306), H(50, 130, 153), H(35, 130, 0)]
          + right(130, 230, 0, 197)),
    '6': (260, six),
    '7': (260, [H(30, 235, 306), poly((235, 306), (187, 306), (80, 0), (130, 0))]),
    '8': (260, ring(42, 218, 175, 350, low=22) + ring(30, 230, 0, 175, high=22)),
    '9': (260, turned(six, 260, 350)),
    ':': (130, [dot(41), dot(41, 170)]),
    ';': (130, [poly((41, 50), (89, 50), (89, 10), (60, -50), (30, -50), (48, 0), (41, 0)), dot(41, 170)]),
    '<': (260, less),
    '=': (280, [H(40, 240, 60), H(40, 240, 146)]),
    '>': (260, mirror(less, 260)),
    '?': (240, [H(30, 110, 306), quarter(1, 110, 262, 95, 88), quarter(4, 110, 262, 95, 95),
                V(66, 95, 211), dot(64)]),
    '@': (380, ring(20, 355, -50, 350) + ring(110, 265, 70, 230)),
    'A': (300, [poly((10, 0), (125, 350), (175, 350), (290, 0), (242, 0), (214, 85), (86, 85), (58, 0)),
                poly((100, 128), (200, 128), (150, 285))]),
    'B': (280, [V(40, 0, 350), H(84, 150, 306), H(84, 150, 160), H(84, 150, 0)]
          + right(150, 238, 182, 350, low=22) + right(150, 255, 0, 182, high=22)),
    'C': (300, left(30, 170, 0, 350) + [H(170, 275, 0), H(170, 275, 306)]),
    'D': (320, [V(40, 0, 350), H(84, 150, 0), H(84, 150, 306)] + right(150, 290, 0, 350)),
    'E': (260, [V(40, 0, 350), H(84, 235, 0), H(84, 210, 157), H(84, 235, 306)]),
    'F': (240, [V(40, 0, 350), H(84, 205, 157), H(84, 225, 306)]),
    'G': (320, left(30, 170, 0, 350) + [H(170, 280, 0), H(170, 275, 306), V(236, 44, 175), H(175, 236, 131)]),
    'H': (320, [V(40, 0, 350), V(236, 0, 350), H(84, 236, 157)]),
    'I': (124, [V(40, 0, 350)]),
    'J': (240, [V(156, 95, 350), quarter(4, 110, 95, 90, 95), H(25, 110, 0)]),
    'K': (290, [V(40, 0, 350), poly((84, 130), (84, 195), (215, 350), (275, 350)),
                poly((132, 185), (165, 223), (285, 0), (230, 0))]),
    'L': (240, [V(40, 0, 350), H(84, 225, 0)]),
    'M': (360, [V(40, 0, 350), V(276, 0, 350),
                poly((84, 350), (180, 190), (276, 350), (276, 270), (180, 110), (84, 270))]),
    'N': (320, [V(40, 0, 350), V(236, 0, 350), poly((84, 350), (84, 270), (236, 0), (236, 80))]),
    'O': (330, ring(25, 305, 0, 350)),
    'P': (270, [V(40, 0, 350), H(84, 150, 306), H(84, 150, 140)] + right(150, 255, 140, 350)),
    'Q': (330, ring(25, 305, 0, 350) + [poly((165, 0), (212, 0), (282, -62), (226, -62))]),
    'R': (285, [V(40, 0, 350), H(84, 150, 306), H(84, 150, 140), poly((158, 140), (210, 140), (280, 0), (226, 0))]
          + right(150, 255, 140, 350)),
    'S': (280, left(30, 145, 153, 350) + right(145, 255, 0, 197) + [H(145, 240, 306), H(35, 145, 0)]),
    'T': (270, [H(15, 255, 306), V(113, 0, 306)]),
    'U': (320, [V(40, 110, 350), V(236, 110, 350), quarter(3, 160, 110, 120, 110), quarter(4, 160, 110, 120, 110)]),
    'V': (290, [poly((10, 350), (58, 350), (145, 65), (232, 350), (280, 350), (170, 0), (120, 0))]),
    'W': (440, sized(w_, 1.28, 1.4)),
    'X': (290, sized(x_, 1.19, 1.4)),
    'Y': (270, [poly((10, 350), (62, 350), (135, 215), (208, 350), (260, 350), (157, 165), (157, 0), (113, 0), (113, 165))]),
    'Z': (280, [poly((25, 350), (255, 350), (255, 308), (84, 44), (255, 44), (255, 0), (25, 0), (25, 42), (196, 306), (25, 306))]),
    '[': (150, bracket),
    '\\': (170, [poly((160, 0), (115, 0), (10, 350), (55, 350))]),
    ']': (150, mirror(bracket, 150)),
    '^': (250, [poly((30, 210), (103, 350), (147, 350), (220, 210), (172, 210), (125, 300), (78, 210))]),
    '_': (250, [H(0, 250, -90)]),
    '`': (180, [poly((40, 350), (92, 350), (125, 285), (90, 285))]),
    'a': (280, mirror([BOWL], 280) + [V(196, 0, 250)]),
    'b': (270, [V(40, 0, 350), BOWL]),
    'c': (240, left(30, 135, 0, 250) + [H(135, 215, 0), H(135, 215, 206)]),
    'd': (280, mirror([BOWL], 280) + [V(196, 0, 350)]),
    'e': (270, left(30, 135, 0, 250) + [H(135, 225, 0), H(76, 240, 103), quarter(1, 135, 147, 105, 103)]),
    'f': (175, [V(60, 0, 270), quarter(2, 140, 270, 80, 80), H(140, 170, 306), H(20, 60, 206), H(104, 165, 206)]),
    'g': (280, mirror([BOWL], 280) + [V(196, 0, 250), quarter(4, 140, 0, 100, 100), H(60, 140, -100)]),
    'h': (280, [V(40, 0, 350), arch(84, 240)]),
    'i': (124, [V(40, 0, 250), dot(38, 300)]),
    'j': (134, [V(50, 0, 250), dot(48, 300), quarter(4, 10, 0, 84, 100)]),
    'k': (245, [V(40, 0, 350), poly((84, 85), (84, 145), (170, 250), (228, 250)),
                poly((127, 134), (160, 172), (238, 0), (184, 0))]),
    'l': (124, [V(40, 0, 350)]),
    'm': (385, [V(40, 0, 250), arch(84, 214), arch(214, 344)]),
    'n': (280, [V(40, 0, 250), arch(84, 240)]),
    'o': (270, ring(30, 240, 0, 250)),
    'p': (270, [V(40, -100, 250), BOWL]),
    'q': (280, mirror([BOWL], 280) + [V(196, -100, 250)]),
    'r': (185, [V(40, 0, 250), [('m', 84, 150), ('c', 92, 215, 120, 250, 170, 250), ('l', 170, 206),
                               ('c', 125, 206, 84, 175, 84, 95)]]),
    's': (225, left(28, 115, 103, 250) + right(115, 202, 0, 147) + [H(115, 190, 206), H(30, 115, 0)]),
    't': (180, [V(55, 80, 330), quarter(3, 135, 80, 80, 80), H(135, 165, 0), H(15, 55, 206), H(99, 165, 206)]),
    'u': (280, turned([V(40, 0, 250), arch(84, 240)], 280, 250)),
    'v': (250, [poly((15, 250), (62, 250), (125, 62), (188, 250), (235, 250), (148, 0), (102, 0))]),
    'w': (344, w_),
    'x': (244, x_),
    'y': (250, [poly((15, 250), (62, 250), (125, 75), (188, 250), (235, 250), (110, -100), (62, -100), (102, 5))]),
    'z': (240, [poly((25, 250), (215, 250), (215, 210), (82, 44), (215, 44), (215, 0), (25, 0), (25, 40), (158, 206), (25, 206))]),
    '{': (160, brace),
    '|': (124, [V(40, -60, 380)]),
    '}': (160, mirror(brace, 160)),
    '~': (270, [poly((30, 95), (30, 140), (95, 175), (175, 130), (240, 165), (240, 120), (175, 85), (95, 130))]),
    '\xa3': (270, [H(30, 240, 0), H(30, 70, 157), H(114, 190, 157), V(70, 44, 255), quarter(2, 160, 255, 90, 95), H(160, 225, 306)]),
    '\xa8': (190, [dot(35, 300), dot(107, 300)]),
    '\xb4': (180, [poly((140, 350), (88, 350), (55, 285), (90, 285))]),
}
GLYPHS['$'] = (280, GLYPHS['S'][1] + [V(123, 350, 395), V(123, -45, 0)])
# Accented letters: the letter, the accent and its place
JOINED = {chr(c): (b, a, x) for c, b, a, x in (
    (0xE0, 'a', '`', 50), (0xE1, 'a', '\xb4', 50), (0xE4, 'a', '\xa8', 45),
    (0xE8, 'e', '`', 45), (0xE9, 'e', '\xb4', 45), (0xEB, 'e', '\xa8', 40),
    (0xF6, 'o', '\xa8', 40), (0xFC, 'u', '\xa8', 45))}

def pieces_of(c, slant=0.0):
    """Whole numbers, as in the files"""
    if c in JOINED:
        b, a, dx = JOINED[c]
        return pieces_of(b, slant) + [[(op[0], *(v + (dx if i % 2 == 0 else 0) for i, v in enumerate(op[1:])))
                                       for op in p] for p in pieces_of(a, slant)]
    return moved(GLYPHS[c][1], lambda x, y: round(x + slant * y), lambda x, y: round(y))
def width_of(c):
    return GLYPHS[JOINED[c][0] if c in JOINED else c][0]
CHARS = sorted(list(GLYPHS) + list(JOINED))

def bounds(pieces):
    q = [op[i:i + 2] for p in pieces for op in p for i in range(1, len(op), 2)]
    if not q:
        return 0, 0, 0, 0
    return min(x for x, _ in q), min(y for _, y in q), max(x for x, _ in q), max(y for _, y in q)

# ---- the files ----

def int_metrics(name, chars, slant):
    n = len(chars) + 1                          # entry 0: characters that are not there
    index = bytearray(256)
    for i, c in enumerate(chars):
        index[ord(c)] = i + 1
    out = name.encode().ljust(40, b'\r') + struct.pack('<iiBBBB', 16, 16, n, 0, 0, 0) + index
    boxes = [(0, 0, 0, 0)] + [bounds(pieces_of(c, slant)) for c in chars]
    for i in range(4):
        out += b''.join(struct.pack('<h', b[i] * 1000 // EM) for b in boxes)
    out += b''.join(struct.pack('<h', w * 1000 // EM) for w in [0] + [width_of(c) for c in chars])
    return out + bytes(2 * n)

def pair(x, y):                                 # 12 bits each
    v = (x & 0xFFF) | (y & 0xFFF) << 12
    return v.to_bytes(3, 'little')
def character(c, slant):
    if c in JOINED:
        b, a, dx = JOINED[c]
        return bytes([0x39, ord(b), ord(a)]) + pair(dx, 0)
    pieces = pieces_of(c, slant)
    x0, y0, x1, y1 = bounds(pieces)
    out = bytes([0x09]) + pair(x0, y0) + pair(x1 - x0, y1 - y0)
    for p in pieces:
        for op in p:
            out += bytes(['?mlc'.index(op[0])]) + b''.join(pair(*op[i:i + 2]) for i in range(1, len(op), 2))
    return out + b'\0'
def outlines(name, slant, version):
    x0, y0, x1, y1 = (f(v) for f, v in zip((min, min, max, max), zip(*(
        bounds(pieces_of(c, slant)) for c in CHARS))))
    chunks = []
    for n in range(8):
        index, body = [], b''
        start = 128 + (version >= 6) * 4        # dependency bytes, a whole word here
        for i in range(32):
            c = chr(n * 32 + i)
            index.append(start + len(body) if c in CHARS else 0)
            if c in CHARS:
                body += character(c, slant)
        if any(index):
            flags = struct.pack('<I', 0x80000080) if version >= 7 else b''
            body = flags + struct.pack('<32I', *index) + bytes(start - 128) + body
            chunks.append(body + bytes(-len(body) % 4))
        else:
            chunks.append(b'')
    head = struct.pack('<4sBBhhhhh', b'FONT', 0, version, EM, x0, y0, x1 - x0, y1 - y0)
    scaffold = 256 if version < 8 else 1        # no hints: a table of zeros
    table = bytes(2 * scaffold - 2) + b'\0'
    table = struct.pack('<H', len(table) + 2) + table
    text = name.encode() + b'\0Outlines\0'
    tail = table + text
    tail += bytes(-len(tail) % 4)
    if version < 8:
        at, offsets = 52 + len(tail), []
        for c in chunks + [b'']:
            offsets.append(at)
            at += len(c)
        return head + struct.pack('<9I', *offsets) + tail + b''.join(chunks)
    where = 52 + len(tail)
    at, offsets = where + 36, []
    for c in chunks + [b'']:
        offsets.append(at)
        at += len(c)
    return head + struct.pack('<IIII5I', where, 8, scaffold, 0, *[0] * 5)[:36] + tail + struct.pack('<9I', *offsets) + b''.join(chunks)

def drawn(c, size_x, size_y, slant=0.0):
    """x0, y0 and a picture (0-255, top row first) of a character with that
    many pixels to the em: what the ROM should show."""
    pieces = pieces_of(c, slant)
    x0, y0, x1, y1 = bounds(pieces)
    px0, py0 = int(x0 * size_x // EM), int(y0 * size_y // EM)
    w, h = max(1, -int(-x1 * size_x // EM) - px0), max(1, -int(-y1 * size_y // EM) - py0)
    S = 8
    im = Image.new('1', (w * S, h * S))
    def at(x, y):
        return (x * size_x / EM - px0) * S - .5, (h - (y * size_y / EM - py0)) * S - .5
    for p in pieces:
        line = []
        for op in p:
            if op[0] == 'c':
                (ax, ay), n = line[-1], 16
                for i in range(1, n + 1):
                    t = i / n
                    u = 1 - t
                    line.append(tuple(u ** 3 * a + 3 * u * u * t * b + 3 * u * t * t * d + t ** 3 * e
                                      for a, b, d, e in zip((ax, ay), op[1:3], op[3:5], op[5:7])))
            else:
                line.append(op[1:])
        one = Image.new('1', im.size)
        ImageDraw.Draw(one).polygon([at(*q) for q in line], fill=1)
        im = ImageChops.logical_xor(im, one)
    return px0, py0, im.convert('L').resize((w, h), Image.BOX)

def x90y45(sizes):
    blocks = []
    for size in sizes:
        offsets, body = [], b''
        for i in range(256):
            c = chr(i)
            if c not in CHARS or c in JOINED:
                offsets.append(0)
                continue
            x, y, im = drawn(c, size * 90 / 72, size * 45 / 72)
            offsets.append(512 + len(body))
            px = [im.getpixel((a, b)) * 15 // 255 for b in range(im.height - 1, -1, -1) for a in range(im.width)] + [0]
            body += struct.pack('<bbBB', x, y, im.width, im.height)
            body += bytes(px[k] | px[k + 1] << 4 for k in range(0, len(px) - 1, 2))
        b = struct.pack('<IIII4b256H', size * 16 * 90, size * 16 * 45, 90, 45, -2, -4, 60, 30, *offsets) + body
        blocks.append(b + bytes(-len(b) % 4))
    at, index = 16 * len(blocks) + 4, b''
    for size, b in zip(sizes, blocks):
        index += struct.pack('<BBBBIII', size, 4, 90, 45, 0, at, len(b))
        at += len(b)
    return index + bytes(4) + b''.join(blocks)

def packed(bits, w):
    """Black and white rows as run lengths, the shortest way: flags and data.
    The pictures are lists of w pixels each, the lowest first."""
    rows = [bits[k:k + w] for k in range(0, len(bits), w)]
    runs, colour, k = [], bits[0], 0            # [length, repeats of the row where it starts]
    single, again = [], {}
    for r in rows:                              # rows that are not all alike, once each
        if single and r == single[-1] and len(set(r)) > 1:
            again[len(single) - 1] = again.get(len(single) - 1, 0) + 1
        else:
            single.append(r)
    flat, told = sum(single, []), set()
    while k < len(flat):
        n = k
        while n < len(flat) and flat[n] == flat[k]:
            n += 1
        # a repeat belongs to the row where the next run starts
        row = k // w
        runs.append((n - k, again.get(row, 0) if row not in told else 0))
        told.add(row)
        k = n
    def number(n, f):
        if n <= f:
            return [n]
        if n <= (13 - f) * 16 + f:
            n -= f + 1
            return [f + 1 + (n >> 4), n & 15]
        n -= (13 - f) * 16 + f + 1 - 16
        digits = [int(c, 16) for c in f'{n:x}']
        return [0] * (len(digits) - 1) + digits
    best = None
    for f in range(1, 13):
        out = []
        for n, more in runs:
            if more:
                out += [15] if more == 1 else [14] + number(more, f)
            out += number(n, f)
        if not best or len(out) < len(best[1]):
            best = f, out
    f, out = best
    out += [0] * (len(out) & 1)
    return 2 | (4 if bits[0] else 0) | f << 4, bytes(a | b << 4 for a, b in zip(out[::2], out[1::2]))

def plain_file(size):
    """b9999x9999 for 90 by 45 dots per inch: black and white, run lengths."""
    head_size, chunks = 80, []
    for n in range(8):
        index, body = [], b''
        for i in range(32 * n, 32 * n + 32):
            c = chr(i)
            if c not in CHARS or c in JOINED or c == ' ':
                index.append(0)
                continue
            x, y, im = drawn(c, size * 90 / 72, size * 45 / 72)
            bits = [int(im.getpixel((a, b)) * 15 // 255 > 7) for b in range(im.height - 1, -1, -1) for a in range(im.width)]
            flags, data = packed(bits, im.width)
            index.append(128 + len(body))
            body += struct.pack('<Bbbbb', flags, x, y, im.width, im.height) + data
            body += bytes(-len(body) % 4)
        chunks.append(struct.pack('<32I', *index) + body if body else b'')
    at, offsets = head_size, []
    for c in chunks + [b'']:
        offsets.append(at)
        at += len(c)
    head = struct.pack('<4sBBBB4h9I5H', b'FONT', 1, 4, 0, 0, -10, -10, 60, 60, *offsets, 10, size * 16, 90, size * 16, 45)
    return (head + b'Two\0Plain\0').ljust(head_size, b'\0') + b''.join(chunks)

EXPECTED = [('Plain.Medium', 20, 'aRg8'), ('Plain.Medium', 40, 'S'), ('Plain.Medium', 9, 'eB\xe9'),
            ('Plain.Slanted', 16, 'dK'), ('Pixel.Medium', 12, 'aR'), ('Pixel.Medium', 17, 'g')]

def expected():
    """What characters look like at 90 by 45 dots per inch, for BFont: length and
    name of the font, size, character, x0, y0, width, height, and a level from 0
    to 15 for each pixel, rows upwards."""
    out = b''
    for font, size, chars in EXPECTED:
        for c in chars:
            x, y, im = drawn(c, size * 90 / 72, size * 45 / 72, 0.2 if 'Slanted' in font else 0.0)
            out += bytes([len(font)]) + font.encode() + struct.pack('<BBbbBB', size, ord(c), x, y, *im.size)
            out += bytes((im.getpixel((a, b)) * 15 + 127) // 255
                         for b in range(im.height - 1, -1, -1) for a in range(im.width))
    return out + b'\0'

def build(more=False):
    """The directory !Fonts for mkadfs.build; more: with the font Two.Kinds, whose
    Outlines slant and whose pixels for 12 and 20 point do not."""
    def font(name, slant, version):
        return {'IntMetrics': (0xFF6, int_metrics(name, CHARS, slant)),
                'Outlines': (0xFF6, outlines(name, slant, version))}
    letters = [c for c in CHARS if c not in JOINED]
    two = {} if not more else {'Two': {'Kinds': {
        **font('Two.Kinds', 0.2, 6), 'x90y45': (0xFF6, x90y45((12,))), 'b400x200': (0xFF6, plain_file(20))}}}
    return {'Expected': (0xFFD, expected()), **two,
            'Plain': {'Medium': font('Plain.Medium', 0.0, 6), 'Slanted': font('Plain.Slanted', 0.2, 8)},
            'Pixel': {'Medium': {'IntMetrics': (0xFF6, int_metrics('Pixel.Medium', letters, 0.0)),
                                 'x90y45': (0xFF6, x90y45((12, 24)))}}}

if __name__ == '__main__':
    page, x, y = Image.new('L', (1000, 620), 255), 10, 60
    for c in CHARS:
        ox, oy, im = drawn(c, 60, 60)
        if x > 940:
            x, y = 10, y + 75
        page.paste(0, (x + ox, y - oy - im.height), im)
        x += width_of(c) * 60 // EM + 2
    page.save(sys.argv[1])
