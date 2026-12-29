# SPDX-License-Identifier: Apache-2.0
"""The ROMs of expansion cards, for programs.py: files for scripts/testcard.c.

Written from the public description of expansion cards.  An identity of 8 bytes,
two pointers to the interrupt bits, a list of chunks and what is in them.  The
code space, which the loader fs/CardLdr.S reaches, is what follows the first 2K
and starts with more of the list.
"""
import struct

PAGE = 0x800
LOADER, MODULE, SPRITES, SERIAL, DESCRIPTION, EMPTY = 0x80, 0x81, 0x83, 0xF1, 0xF5, 0xFF
LARGE = bytes((n * 7 + (n >> 8)) & 0xFF for n in range(3000))   # over two pages

def identity(product, maker=0x5678, flags=3, first=0):
    return struct.pack('<BBBHHB', first, flags, 0, product, maker, 0)

def pointers():
    """Interrupts show in bit 0 at &2000, from &3240000 on, with synchronous
    cycles; there are no fast ones."""
    return struct.pack('<II', 0, 0x182000 << 8 | 1)

def chunks(start, given):
    """A list of chunks at start, 0 at its end, and after it what is in them."""
    at, table, data = start + 8 * len(given) + 4, b'', b''
    for kind, what in given:
        table += struct.pack('<II', kind | len(what) << 8, at + len(data))
        data += what
    return table + bytes(4) + data

def text(s):
    return s.encode() + b'\0'

def build(directory, loader, module):
    """-> two machines: the ROM file for each slot in use"""
    first = identity(0x1234) + pointers() + chunks(16, [(LOADER, loader), (SERIAL, text('Serial 7'))])
    assert len(first) <= PAGE
    paged = first.ljust(PAGE, b'\xFF') + chunks(0, [
        (MODULE, module), (DESCRIPTION, text('Test card with a loader')), (SPRITES, LARGE)])
    second = identity(0x1235) + pointers() + chunks(16, [
        (MODULE, module.replace(b'CardMod', b'CardTwo')), (DESCRIPTION, text('Test card without one'))])
    links = identity(0x1236) + pointers() + chunks(16, [
        (EMPTY, b''), (0xF0, bytes(4)), (DESCRIPTION, text('Test card with links'))])
    roms = dict(paged=paged, simple=b'\x40', plain=second, links=links,
                bare=identity(0x0102, 0x0304, 0), blank=bytes(64))
    assert max(len(second), len(links)) <= PAGE
    for name, rom in roms.items():
        with open(f'{directory}/card-{name}.rom', 'wb') as f:
            f.write(rom)
    file = {name: f'{directory}/card-{name}.rom' for name in roms}
    return dict(usual={0: file['paged'], 1: file['simple'], 2: file['plain']},
                odd={0: file['bare'], 1: file['links'], 2: file['blank'], 3: file['paged']})
