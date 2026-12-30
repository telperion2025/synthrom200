#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""The ROM of the Econet card, as numbers for card.c.  build.sh calls it."""
import os, sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '../scripts/camp'))
import cards

MODULES = 'econet', 'netfs', 'netprint', 'netstatus', 'netfiler'

def build(directory):
    def made(name):
        with open(f'{directory}/{name}.bin', 'rb') as f:
            return f.read()
    first = cards.identity(0x4E45, 0x5359) + cards.pointers() + cards.chunks(16, [(cards.LOADER, made('loader'))])
    assert len(first) <= cards.PAGE
    return first.ljust(cards.PAGE, b'\xFF') + cards.chunks(0, [
        (cards.DESCRIPTION, cards.text('Virtual Econet')), *((cards.MODULE, made(name)) for name in MODULES)])

if __name__ == '__main__':
    rom = build(sys.argv[1])
    print('/* SPDX-License-Identifier: Apache-2.0\n * Made by build.sh from the sources here.  Do not edit. */')
    for i in range(0, len(rom), 24):
        print(','.join(map(str, rom[i:i + 24])) + ',')
