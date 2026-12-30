#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Draws the network's icon, with the tools of rom/c/art.py, and writes it as a
sprite file for netfs.c.  build.sh calls it.  The drawing is this project's own."""
import contextlib, io, os, struct, sys
sys.dont_write_bytecode = True
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '../rom/c'))
with contextlib.redirect_stdout(io.StringIO()):
    import art

def server():
    p = art.Picture(34, 17)
    p.box(8, 0, 25, 9, 1, 7).box(11, 2, 22, 7, 8)       # a screen
    p.box(12, 3, 17, 3, 9).box(12, 5, 20, 5, 9)
    p.box(5, 9, 28, 12, 2, 7).box(22, 10, 25, 10, 11)   # on a computer
    p.box(16, 13, 17, 15, 7)                            # on the wire
    return p.box(1, 15, 32, 16, 10, 7).box(1, 15, 32, 15, 7)

body = art.sprite('fileserver', server())
file = struct.pack('<3I', 1, 16, 16 + len(body)) + body
print('/* SPDX-License-Identifier: Apache-2.0\n * Made by art.py.  Do not edit. */')
print('static const u8 icons[] = {')
for i in range(0, len(file), 24):
    print(','.join(map(str, file[i:i + 24])) + ',')
print('};')
