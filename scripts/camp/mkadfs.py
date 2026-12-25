#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Build an ADFS L (640 KB, old map, Hugo directories) floppy image.

Layout from the RISC OS PRMs (old-map ADFS):
  sector 0: free-space start addresses (3 bytes each), disc size at 0xFC,
            checksum at 0xFF;  sector 1: free-space lengths, disc id 0xFB,
            boot option 0xFD, free-list end 0xFE, checksum 0xFF.
  root directory at sector 2, 5 sectors (1280 bytes): master sequence, "Hugo",
  26-byte entries, tail with name/parent/title, sequence, "Hugo".
Image offset = logical sector * 256 (ADL images are side-interleaved).

Also reads images back (list_dir, check_disc) so tests can inspect what the
ROM wrote.  Usage: mkadfs.py [out.adl]
"""
import struct, sys

SECT, TOTAL = 256, 2 * 80 * 16
img = bytearray(SECT * TOTAL)

def checksum(b):
    s = 255
    for i in range(254, -1, -1):
        if s > 255:
            s = (s + 1) & 255
        s += b[i]
    return s & 255

def put3(buf, off, v):
    buf[off:off + 3] = v.to_bytes(3, 'little')

next_free = 2  # sector allocator

def alloc(nbytes):
    global next_free
    n = (nbytes + SECT - 1) // SECT or 1
    s = next_free
    next_free += n
    return s

def typed(filetype, stamp=0x0000000000):
    load = 0xFFF00000 | (filetype << 8) | ((stamp >> 32) & 0xFF)
    return load, stamp & 0xFFFFFFFF

def make_dir(sector, parent, name, title, entries):
    d = bytearray(1280)
    d[0] = 1
    d[1:5] = b'Hugo'
    off = 5
    for e in sorted(entries, key=lambda e: e['name'].lower()):
        nm = e['name'].encode()[:10]
        nm = nm + (b'\r' if len(nm) < 10 else b'') + b'\0' * 10
        nm = bytearray(nm[:10])
        # attribute bits in the top bit of name bytes: 0 R, 1 W, 2 L, 3 D
        attrs = e.get('attrs', 'RW' if not e.get('dir') else 'DL')
        for i, a in enumerate('RWLD'):
            if a in attrs:
                nm[i] |= 0x80
        d[off:off + 10] = nm
        struct.pack_into('<III', d, off + 10, e['load'], e['exec'], e['len'])
        put3(d, off + 22, e['sector'])
        d[off + 25] = 1
        off += 26
    d[off] = 0  # end of entries
    tail = 1280 - 53
    d[tail] = 0
    d[tail + 1:tail + 11] = (name.encode() + b'\r' + b'\0' * 10)[:10]
    put3(d, tail + 11, parent)
    d[tail + 14:tail + 33] = (title.encode() + b'\r' + b'\0' * 19)[:19]
    d[1274] = 1
    d[1275:1279] = b'Hugo'
    d[1279] = 0
    img[sector * SECT:sector * SECT + 1280] = d

def file_entry(name, data, filetype=None, load=None, exe=None):
    s = alloc(len(data))
    img[s * SECT:s * SECT + len(data)] = data
    if filetype is not None:
        load, exe = typed(filetype)
    return dict(name=name, load=load, exec=exe, len=len(data), sector=s)

def build(path, programs=None):
    """programs: extra Absolute files for the root directory, {name: bytes}."""
    global next_free
    img[:] = bytes(len(img))
    next_free = 2
    root = alloc(1280)
    assert root == 2
    # Hello: an Absolute program (load/run at &8000), hand-encoded:
    #   ADR r0,msg; SWI OS_Write0; SWI OS_NewLine; MOV r0,#'*'; SWI OS_WriteC;
    #   SWI OS_NewLine; SWI OS_Exit; msg: "Hello from a program",0
    hello = struct.pack('<7I', 0xE28F0014, 0xEF000002, 0xEF000003, 0xE3A0002A,
                        0xEF000000, 0xEF000003, 0xEF000011) + b'Hello from a program\0'
    hello += bytes(-len(hello) % 4)
    readme = b'This disc was made for the synthrom200 boot camp.\nSecond line.\n'
    docs = alloc(1280)
    note = file_entry('Note', b'A note inside Docs.\n', filetype=0xFFF)
    make_dir(docs, root, 'Docs', 'Docs', [note])
    entries = [
        file_entry('ReadMe', readme, filetype=0xFFF),
        file_entry('Data', bytes(range(256)) * 4, filetype=0xFFD),
        file_entry('Hello', hello, filetype=0xFF8),             # Absolute: load/run at &8000
        file_entry('Untyped', b'load and exec addresses\n', load=0x00009000, exe=0x00009000),
        dict(name='Docs', load=0, exec=0, len=1280, sector=docs, dir=True, attrs='DL'),
    ]
    for n, d in (programs or {}).items():                       # or (type, bytes)
        t, d = d if isinstance(d, tuple) else (0xFF8, d)
        entries.append(file_entry(n, d, filetype=t))
    make_dir(root, root, '$', 'BootCamp', entries)

    # old free-space map: one free run from next_free to the end of the disc
    s0, s1 = bytearray(SECT), bytearray(SECT)
    put3(s0, 0, next_free)
    put3(s1, 0, TOTAL - next_free)
    disc = b'BootCamp'.ljust(10, b'\0')        # its letters alternate
    s0[0xF7:0xFC], s1[0xF6:0xFB] = disc[::2], disc[1::2]
    put3(s0, 0xFC, TOTAL)
    s1[0xFB:0xFD] = b'\x34\x12'
    s1[0xFD] = 0
    s1[0xFE] = 3
    s0[0xFF] = checksum(s0)
    s1[0xFF] = checksum(s1)
    img[0:SECT] = s0
    img[SECT:2 * SECT] = s1
    open(path, 'wb').write(img)
    return next_free


# ---- reading images back ----
def get3(b, off):
    return int.from_bytes(b[off:off + 3], 'little')

def list_dir(data, sector):
    """Entries of the Hugo directory at `sector`, in on-disc order."""
    d = data[sector * SECT:sector * SECT + 1280]
    out, off = [], 5
    while off + 26 <= 1280 - 53 and d[off]:
        raw = d[off:off + 10]
        name = bytes(c & 0x7F for c in raw).split(b'\r')[0].split(b'\0')[0].decode('latin-1')
        attrs = ''.join(a for i, a in enumerate('RWLD') if raw[i] & 0x80)
        load, exe, ln = struct.unpack_from('<III', d, off + 10)
        out.append(dict(name=name, attrs=attrs, load=load, exec=exe, len=ln, sector=get3(d, off + 22)))
        off += 26
    return out

def find_file(data, name):
    """Directory entry of the file with that path, such as 'Docs.Note'."""
    sector = 2
    for part in name.split('.'):
        e = next(e for e in list_dir(data, sector) if e['name'].lower() == part.lower())
        sector = e['sector']
    return e

def read_file(path, name):
    """Contents of the file with that path."""
    data = open(path, 'rb').read()
    e = find_file(data, name)
    return data[e['sector'] * SECT:e['sector'] * SECT + e['len']]

def file_type(path, name):
    return find_file(open(path, 'rb').read(), name)['load'] >> 8 & 0xFFF

def check_disc(path):
    """Directory order and free-space accounting for an image."""
    data = open(path, 'rb').read()
    s0, s1 = data[0:SECT], data[SECT:2 * SECT]
    total = get3(s0, 0xFC)
    nfree = s1[0xFE] // 3
    free = sum(get3(s1, i * 3) for i in range(nfree))
    owned, shared, unsorted, names, seen = set(range(2)), [], [], {}, set()
    def walk(sector, path):
        if sector in seen:
            return
        seen.add(sector)
        owned.update(range(sector, sector + 5))
        ents = list_dir(data, sector)
        names[path] = [e['name'] for e in ents]
        keys = [e['name'].lower() for e in ents]
        if keys != sorted(keys):
            unsorted.append(path)
        for e in ents:
            if 'D' in e['attrs']:
                walk(e['sector'], path + '.' + e['name'])
            else:
                for n in range(e['sector'], e['sector'] + (e['len'] + SECT - 1) // SECT):
                    shared.append(n) if n in owned else owned.add(n)
    walk(2, '$')
    freeset = set()
    for i in range(nfree):
        st = get3(s0, i * 3)
        freeset.update(range(st, st + get3(s1, i * 3)))
    return dict(names=names, unsorted=unsorted, total=total, free=len(freeset), used=len(owned),
                overlap=len(owned & freeset) + len(shared), lost=total - len(owned | freeset))

if __name__ == '__main__':
    print('used sectors', build(sys.argv[1] if len(sys.argv) > 1 else 'bootcamp.adl'), 'of', TOTAL)
