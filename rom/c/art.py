#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Draws the sprites of the desktop and writes them as wimpart.c.

    python3 art.py > wimpart.c

They are for mode 12: a pixel is twice as high as it is wide.  The drawings
are this project's own.
"""
import struct

GLYPHS = '''
A:.#.,#.#,###,#.#,#.# B:##.,#.#,##.,#.#,##. C:.##,#..,#..,#..,.## D:##.,#.#,#.#,#.#,##.
E:###,#..,##.,#..,### F:###,#..,##.,#..,#.. L:#..,#..,#..,#..,### M:#.#,###,###,#.#,#.#
O:###,#.#,#.#,#.#,### P:##.,#.#,##.,#..,#.. S:.##,#..,.#.,..#,##. T:###,.#.,.#.,.#.,.#.
U:#.#,#.#,#.#,#.#,### X:#.#,#.#,.#.,#.#,#.# Y:#.#,#.#,.#.,.#.,.#. R:##.,#.#,##.,#.#,#.#
N:#.#,###,###,###,#.# I:###,.#.,.#.,.#.,### Z:###,..#,.#.,#..,### ?:##.,..#,.#.,...,.#.
W:#.#,#.#,###,###,#.#
'''
GLYPHS = {g[0]: g[2:].split(',') for g in GLYPHS.split()}
CLEAR = -1


class Picture:
    def __init__(self, w, h):
        self.w, self.h = w, h
        self.p = [[CLEAR] * w for _ in range(h)]

    def set(self, x, y, c):
        if 0 <= x < self.w and 0 <= y < self.h:
            self.p[y][x] = c

    def box(self, x0, y0, x1, y1, c, edge=None):
        for y in range(y0, y1 + 1):
            for x in range(x0, x1 + 1):
                e = edge is not None and (x in (x0, x1) or y in (y0, y1))
                self.set(x, y, edge if e else c)
        return self

    def disc(self, cx, cy, r, c, edge=None):        # r in units of pixel widths
        for y in range(self.h):
            for x in range(self.w):
                d = (x - cx) ** 2 + ((y - cy) * 2) ** 2
                if d <= r * r:
                    self.set(x, y, edge if edge is not None and d > (r - 1.7) ** 2 else c)
        return self

    def text(self, x, y, s, c):
        for g in s:
            for j, row in enumerate(GLYPHS[g]):
                for i, on in enumerate(row):
                    if on == '#':
                        self.set(x + i, y + j, c)
            x += 4
        return self


def page(label, colour, ink=0):
    p = Picture(34, 17).box(5, 0, 28, 16, 0, 7)
    for i in range(6):                          # a folded corner
        for j in range(3):
            p.set(28 - i, j, CLEAR if i + 2 * j < 5 else 2)
    for i in range(6):
        p.set(23 + i, (i + 1) // 2, 7)
    for y in (3, 5):
        p.box(8, y, 21, y, 3)
    n = len(label) * 4 - 1
    p.box(7, 8, 26, 14, colour, 7)
    return p.text(17 - n // 2, 9, label, ink)


def small_page(colour):
    p = Picture(16, 9).box(3, 0, 13, 8, 0, 7)
    return p.box(5, 4, 11, 6, colour)


def folder(open_):
    p = Picture(34, 17).box(3, 1, 14, 4, 12, 7).box(2, 3, 31, 15, 12, 7)
    if open_:
        p.box(5, 6, 28, 12, 0, 7)
        for y in range(7, 16):
            s = (15 - y) * 3 // 8
            for x in range(1, 30):
                p.set(x + s, y, 7 if y in (7, 15) or x in (1, 29) else 12)
    return p


def small_folder():
    return Picture(16, 9).box(2, 0, 7, 2, 12, 7).box(1, 1, 15, 8, 12, 7)


def application():
    p = Picture(34, 17).box(3, 0, 30, 16, 1, 7).box(3, 0, 30, 3, 8, 7)
    p.box(26, 1, 28, 2, 0)
    p.disc(17, 9, 9, 14, 7)
    p.box(16, 6, 17, 10, 7)
    return p.box(16, 12, 17, 12, 7)


def drive(floppy):
    p = Picture(34, 17)
    if floppy:
        p.box(4, 0, 29, 16, 8, 7).box(10, 0, 23, 6, 2, 7).box(18, 1, 20, 5, 8)
        return p.box(8, 9, 25, 16, 0, 7).box(11, 11, 22, 11, 3).box(11, 13, 22, 13, 3)
    p.box(1, 4, 32, 14, 2, 7).box(3, 6, 30, 9, 4, 7).box(26, 11, 29, 12, 10)
    return p.box(4, 11, 15, 11, 4).box(4, 15, 7, 15, 7).box(26, 15, 29, 15, 7)


def ram():
    p = Picture(34, 17).box(3, 3, 30, 12, 2, 7)     # a board with chips
    for x in range(6, 26, 7):
        p.box(x, 4, x + 4, 8, 7)
    p.box(5, 13, 28, 15, 9)
    for x in range(7, 28, 3):
        p.box(x, 13, x, 15, 7)
    return p.box(17, 14, 17, 15, CLEAR)


def chip():
    p = Picture(34, 17).box(5, 2, 28, 14, 7, 5)
    for x in range(7, 28, 4):
        p.box(x, 0, x + 1, 1, 3).box(x, 15, x + 1, 16, 3)
    p.disc(17, 8, 8, 13)
    return p.text(12, 6, 'ROM', 0)


def shelf():
    p = Picture(34, 17).box(2, 0, 31, 16, 12, 7).box(2, 8, 31, 8, 7)
    p.box(5, 2, 9, 7, 11, 7).box(12, 3, 17, 7, 10, 7).box(20, 2, 24, 7, 8, 7)
    return p.box(6, 11, 13, 15, 14, 7).box(18, 10, 22, 15, 15, 7).box(25, 11, 28, 15, 13, 7)


def switch(on, round_):
    p = Picture(22, 11)
    if round_:
        p.disc(10, 5, 10, 0, 7)
        return p.disc(10, 5, 5, 11) if on else p
    p.box(1, 0, 20, 10, 0, 7)
    if on:
        for i in range(8):
            for j in range(2):
                p.set(4 + j + (i // 2), 5 + (i + 1) // 2 - 1, 10)
                p.set(8 + i + j, 8 - i * 7 // 8, 10)
    return p


def arrow(dx, dy):
    p = Picture(20, 10).box(0, 0, 19, 9, 1, 7)
    for i in range(5):
        for j in range(-i, i + 1):
            if dy:
                p.set(9 + j, 2 + i if dy < 0 else 7 - i, 7)
            else:
                p.set(6 + i if dx < 0 else 13 - i, 5 + (j if abs(j) <= i // 2 else 0), 7)
    return p


def palette():
    p = Picture(34, 17).disc(16, 8, 15, 12, 7)
    for x, y, c in ((9, 4, 11), (17, 3, 9), (24, 6, 10), (8, 10, 8), (15, 13, 14)):
        p.box(x - 1, y, x + 2, y + 1, c)
    return p.box(21, 10, 25, 12, CLEAR, 7)


TYPES = [('fff', 'TEXT', 8), ('ffe', 'COM', 13), ('ffd', 'DATA', 4), ('ffc', 'UTIL', 13),
         ('ffb', 'BAS', 11), ('ffa', 'MOD', 5), ('ff9', 'SPR', 15), ('ff8', 'CODE', 13),
         ('ff7', 'FONT', 5), ('ff6', 'FONT', 5), ('fed', 'PAL', 10), ('fec', 'TEM', 10),
         ('feb', 'OBEY', 11), ('fea', 'DESK', 10), ('ff5', 'PS', 4), ('aff', 'DRAW', 10),
         ('xxx', '??', 4)]
GLYPHS['K'] = ['#.#', '#.#', '##.', '#.#', '#.#']

SPRITES = [('directory', folder(False)), ('directoryo', folder(True)), ('small_dir', small_folder()),
           ('application', application()), ('small_app', small_page(14)),
           ('harddisc', drive(False)), ('floppydisc', drive(True)), ('ramdisc', ram()), ('apps', shelf()),
           ('switcher', chip()), ('palette', palette()), ('optoff', switch(0, 0)), ('opton', switch(1, 0)),
           ('radiooff', switch(0, 1)), ('radioon', switch(1, 1)),
           ('left', arrow(-1, 0)), ('right', arrow(1, 0)), ('up', arrow(0, -1)), ('down', arrow(0, 1))]
for number, label, colour in TYPES:
    light = colour in (4, 5, 8, 10, 11, 13)
    SPRITES.append(('file_' + number, page(label, colour, 0 if light else 7)))
    SPRITES.append(('small_' + number, small_page(colour)))


def sprite(name, pic):
    if pic.w == 34:                             # 32 pixels are a word less
        assert all(row[0] == row[33] == CLEAR for row in pic.p), name
        pic.p = [row[1:33] for row in pic.p]
        pic.w = 32
    words = (pic.w * 4 + 31) // 32
    image = mask = b''
    for row in pic.p:
        row = row + [CLEAR] * (words * 8 - pic.w)
        for x in range(0, len(row), 2):
            a, b = row[x], row[x + 1]
            image += bytes([max(a, 0) | max(b, 0) << 4])
            mask += bytes([(15 if a >= 0 else 0) | (240 if b >= 0 else 0)])
    size = 44 + len(image) * 2
    return struct.pack('<I12s8I', size, name.encode(), words - 1, pic.h - 1, 0,
                       (pic.w * 4 - 1) % 32, 44, 44 + len(image), 12, 0)[:44] + image + mask


body = b''.join(sprite(*s) for s in SPRITES)
area = struct.pack('<4I', len(body) + 16, len(SPRITES), 16, len(body) + 16) + body


def pack(data):
    """n < 128: n + 1 bytes follow; n >= 128: n - 125 bytes again, from as far
    back as the next two bytes say.  unpack() in wimp.c undoes it."""
    out, plain, i, seen = bytearray(), bytearray(), 0, {}
    def flush():
        while plain:
            out.append(min(len(plain), 128) - 1)
            out.extend(plain[:128])
            del plain[:128]
    while i < len(data):
        best = at = 0
        for j in seen.get(data[i:i + 4], ()):
            n = 4
            while n < 130 and i + n < len(data) and data[j + n] == data[i + n]:
                n += 1
            if n > best:
                best, at = n, j
        step = best or 1
        if best:
            flush()
            out.extend([best + 125, (i - at) & 255, (i - at) >> 8])
        else:
            plain.append(data[i])
        for k in range(i, i + step):
            seen.setdefault(data[k:k + 4], []).append(k)
        i += step
    flush()
    return bytes(out)


packed = pack(area)
print('/* SPDX-License-Identifier: Apache-2.0')
print(' * Made by art.py.  Do not edit. */')
print('#include "wimp.h"\n')
print('const u32 art_size = %d;' % len(area))
print('const u8 packed_art[%d] = {' % len(packed))
for i in range(0, len(packed), 16):
    print('    ' + ' '.join('%d,' % b for b in packed[i:i + 16]))
print('};')
