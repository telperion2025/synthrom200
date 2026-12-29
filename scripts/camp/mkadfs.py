#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Build an ADFS L (640 KB, old map, Hugo directories) floppy image, or others.

Layout from the RISC OS PRMs (old-map ADFS):
  sector 0: free-space start addresses (3 bytes each), disc size at 0xFC,
            checksum at 0xFF;  sector 1: free-space lengths, disc id 0xFB,
            boot option 0xFD, free-list end 0xFE, checksum 0xFF.
  root directory at sector 2, 5 sectors (1280 bytes): master sequence, "Hugo",
  26-byte entries, tail with name/parent/title, sequence, "Hugo".
The sectors of an L disc go all the way up side 0, then up side 1.  An ADL image
has the tracks of both sides in turn, so read_image and write_image reorder them.

A hard disc has new directories instead: 2048 bytes, "Nick", 77 entries with
an attribute byte, the root at sector 4, and a boot block at sector 12.  An 800K
floppy disc (D) has them too, and files in blocks of 1024 bytes.

Discs of 800K (E) and hard discs can also have the new kind of map, see Shape.

Also reads images back (list_dir, check_disc) so tests can inspect what the
ROM wrote.  Usage: mkadfs.py [out.adl]
"""
import struct, sys

SECT, TOTAL, BIG = 256, 2 * 80 * 16, 2 * 80 * 20
HEADS, SPT = 4, 32                              # of the hard discs made here
img = bytearray(SECT * TOTAL)
new_dirs = False

def in_turn(data, back=False):
    """The tracks of an L disc as an image has them, or back; others are the same."""
    if len(data) != SECT * TOTAL:
        return data
    t, half = 16 * SECT, 80
    order = [i // 2 + i % 2 * half for i in range(2 * half)]
    if back:
        order = [i % half * 2 + i // half for i in range(2 * half)]
    return b''.join(data[i * t:i * t + t] for i in order)

def read_image(path):
    with open(path, 'rb') as f:
        return in_turn(f.read(), True)

def write_image(path, data):
    with open(path, 'wb') as f:
        f.write(in_turn(data))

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
block = 1      # what a file starts at a multiple of, in sectors

class Shape:
    """A new map, as a disc record says: `zones` sectors, each with a header of 32
    bits and a bit for each 1 << shift bytes of its part of the disc; the first
    has the record, too.  Offsets in the map are in bits, places on the disc and
    lengths in blocks of `unit` bytes."""
    def __init__(self, size, bits, shift, zones, spare, total):
        self.size, self.bits, self.shift, self.zones, self.spare, self.total = size, bits, shift, zones, spare, total
        self.unit = max(size, 1 << shift)
        self.per = self.unit >> shift                       # bits for a block
        self.zone = size * 8
        self.use = self.zone - spare
        self.least = -(-(bits + 1) // self.per)             # blocks of the smallest fragment
        self.each = self.use // (bits + 1)                  # ids that begin in a zone
        self.start = self.place(self.first(zones // 2)) * self.unit if zones > 1 else 0
        self.blocks = total // self.unit
    @classmethod
    def read(cls, r):
        return cls(1 << r[0], r[4], r[5], r[9], r[10] | r[11] << 8, int.from_bytes(r[16:20], 'little'))
    def first(self, z):
        return z * self.zone + (32 if z else 512)
    def end(self, z):
        return z * self.zone + 32 + self.use
    def place(self, at):
        z = at // self.zone
        return (z * self.use + at % self.zone - 512) // self.per
    def after(self, z):
        """The first block after a zone"""
        return self.place(self.end(z) - self.per) + 1
    def limit(self, block):
        """The end of the zone that a block is in"""
        return self.after((block * self.per + 480) // self.use)
    def home(self, i):
        """The zone where the search for the pieces of an object begins"""
        return 0 if self.zones == 1 else self.zones // 2 if i == 2 else i // self.each
    def in_order(self, i, pieces):
        begin = self.place(self.first(self.home(i)))
        return sorted(pieces, key=lambda p: (p[0] < begin, p[0]))

FLOPPY = Shape(1024, 15, 7, 1, 1312, BIG * SECT)
shape = None    # of the disc made here

# With a new map a file is an object, in up to several fragments.  An address is
# then the id of an object << 8 and, if files share it, the sector in it, from 1 on.
objects = None  # {id: [(first block, count), ...]}
holder = None   # [id, sectors in use] of the object that small files share now

def new_object(blocks):
    """Every third long one is in two pieces, with a free one between.  No piece
    goes from one zone into the next."""
    global next_free
    least, k = shape.least, shape.unit // SECT
    n = max(blocks, least)
    cut = [n // 2, n - n // 2] if n >= 3 * least and len(objects) % 3 == 1 else [n]
    pieces, at = [], next_free // k
    taken = sorted(objects[2] + objects.get(1, []))         # the map and bad places
    for i, c in enumerate(cut):
        if i:
            at = min(at + least, shape.limit(at))
        while c > 0:
            for b, m in taken:
                if at < b + m and b < at + least:
                    at = b + m
            stop = min([shape.limit(at)] + [b for b, m in taken if b > at])
            if stop - at < least:                           # the end of a zone
                at = stop
                continue
            m = max(min(c, stop - at), least)
            if stop - at - m < least:
                m = stop - at
            pieces.append((at, m))
            at += m
            c -= m
    next_free = at * k
    if shape.zones == 1:
        i = len(objects) + 2    # 1 is for defects, 2 there from the start
    else:
        z = (pieces[0][0] * shape.per + 480) // shape.use
        i = next(i for i in range(max(z * shape.each, 3), 1 << shape.bits) if i not in objects)
    objects[i] = pieces
    return i

def store(sector, data):
    if objects is None:
        img[sector * SECT:sector * SECT + len(data)] = data
    elif data:
        u, at = shape.unit, (max(sector & 255, 1) - 1) * shape.size
        for b, n in shape.in_order(sector >> 8, objects[sector >> 8]):
            part = data[:max(n * u - at, 0)]
            img[b * u + at:b * u + at + len(part)] = part
            data, at = data[len(part):], max(at - n * u, 0)
        assert not data

def alloc(nbytes, small=False):
    global next_free, holder
    if objects is not None:
        if small and 0 < nbytes <= 1024:
            n = -(-nbytes // shape.size)
            if not holder or holder[1] + n > 8:
                holder = [new_object(-(-8 * shape.size // shape.unit)), 0]
            holder[1] += n
            return holder[0] << 8 | holder[1] - n + 1
        return new_object(-(-nbytes // shape.unit)) << 8 if nbytes else 0
    n = (nbytes + SECT - 1) // SECT or 1
    n = (n + block - 1) // block * block
    s = next_free
    next_free += n
    return s

def typed(filetype, stamp=0x0000000000):
    load = 0xFFF00000 | (filetype << 8) | ((stamp >> 32) & 0xFF)
    return load, stamp & 0xFFFFFFFF

def dir_check(d):
    """The check byte of a new directory."""
    s, i, end = 0, 0, 5
    while d[end]:
        end += 26
    def add(v):
        nonlocal s
        s = v ^ (s >> 13 | s << 19 & 0xFFFFFFFF)
    while i + 4 <= end:
        add(int.from_bytes(d[i:i + 4], 'little'))
        i += 4
    for v in d[i:end]:
        add(v)
    for i in range(2008, 2044, 4):
        add(int.from_bytes(d[i:i + 4], 'little'))
    return (s ^ s >> 8 ^ s >> 16 ^ s >> 24) & 255

def dir_size():
    return 2048 if new_dirs else 1280

def make_dir(sector, parent, name, title, entries):
    d = bytearray(dir_size())
    d[0] = 1
    d[1:5] = b'Nick' if new_dirs else b'Hugo'
    off = 5
    for e in sorted(entries, key=lambda e: e['name'].upper()):
        nm = e['name'].encode()[:10]
        nm = nm + (b'\r' if len(nm) < 10 else b'') + b'\0' * 10
        nm = bytearray(nm[:10])
        # attribute bits in the top bit of name bytes: 0 R, 1 W, 2 L, 3 D
        attrs = e.get('attrs', 'RW' if not e.get('dir') else 'DL')
        for i, a in enumerate('RWLD'):
            if a in attrs and new_dirs:
                d[off + 25] |= 1 << i
            elif a in attrs:
                nm[i] |= 0x80
        d[off:off + 10] = nm
        struct.pack_into('<III', d, off + 10, e['load'], e['exec'], e['len'])
        put3(d, off + 22, e['sector'])
        if not new_dirs:
            d[off + 25] = 1
        off += 26
    if new_dirs:
        put3(d, 2010, parent)
        d[2013:2032] = (title.encode() + b'\r' + b'\0' * 19)[:19]
        d[2032:2042] = (name.encode() + b'\r' + b'\0' * 10)[:10]
        d[2042:2047] = d[:5]
        d[2047] = dir_check(d)
        store(sector, d)
        return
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
    s = alloc(len(data), True)
    store(s, data)
    if filetype is not None:
        load, exe = typed(filetype)
    return dict(name=name, load=load, exec=exe, len=len(data), sector=s)

def boot_block(cylinders, bad=(), record=b''):
    """The bad sectors, and how the disc is divided."""
    b = bytearray(512)
    for i, n in enumerate(list(bad) + [0x200000]):
        struct.pack_into('<I', b, 4 * i, n * SECT)
    b[0x1C0:0x1C0 + len(record)] = record
    b[0x1C0:0x1C4] = bytes([8, SPT, HEADS, 0])  # log2 sector size, sectors, heads
    struct.pack_into('<I', b, 0x1C0 + 16, cylinders * HEADS * SPT * SECT)
    s = 0
    for v in b[:511]:
        s = (s & 255) + (s >> 8) + v
    b[511] = (s & 255) + (s >> 8) & 255
    return b

def damage(path, bad):
    """The sectors bad of a hard disc, in order, become damaged ones, which its
    boot block lists; what was there moves up -> its cylinders, one more."""
    data = bytearray(read_image(path))
    b = data[12 * SECT:14 * SECT]
    for i, n in enumerate(bad + [0x200000]):
        struct.pack_into('<I', b, 4 * i, n * SECT)
    s = 0
    for v in b[:511]:
        s = (s & 255) + (s >> 8) + v
    b[511] = (s & 255) + (s >> 8) & 255
    data[12 * SECT:14 * SECT] = b
    for n in bad:
        data[n * SECT:n * SECT] = b'\xee' * SECT
    per = HEADS * SPT * SECT
    data += bytes(-len(data) % per)
    write_image(path, data)
    return len(data) // per

def zone_check(m):
    """The sum of all words but the byte itself, from the last on, with the carry
    of each going into the next, one byte."""
    s = carry = 0
    for i in range(len(m) - 4, -4, -4):
        s += int.from_bytes(m[i:i + 4], 'little') - (0 if i else m[0]) + carry
        s, carry = s & 0xFFFFFFFF, s >> 32
    return (s ^ s >> 8 ^ s >> 16 ^ s >> 24) & 255

def disc_record(disc='', option=0):
    """Of a disc with a new map: 60 bytes"""
    hard = shape.zones > 1
    root = 0x201 + (2 * shape.zones if hard else 2)
    r = bytes([shape.size.bit_length() - 1, *((SPT, HEADS, 0) if hard else (5, 2, 2)), shape.bits, shape.shift,
               0 if hard else 1, option, 0, shape.zones])
    r += struct.pack('<HII', shape.spare, root, shape.total) + b'\x34\x12' + disc.encode().ljust(10, b'\0')
    return r.ljust(60, b'\0')

def new_map(disc, option):
    """Writes both copies of the map."""
    m = bytearray(shape.zones * shape.size)
    bits = 0
    pieces = sorted((at, n, i) for i, o in objects.items() for at, n in o)
    for z in range(shape.zones):
        at, end = shape.place(shape.first(z)), shape.after(z)
        link = z * shape.zone + 8                           # where the way to the next free one is
        def fragment(at, n, i):
            nonlocal bits
            at = (at - shape.place(shape.first(z))) * shape.per + shape.first(z)
            bits |= i << at | 1 << at + n * shape.per - 1
            return at
        def free(at, n):
            nonlocal bits, link
            assert n >= shape.least
            here = fragment(at, n, 0)
            bits |= here - link << link
            link = here
        for b, n, i in pieces:
            if at <= b < end:
                if b > at:
                    free(at, b - at)
                fragment(b, n, i)
                at = b + n
        assert at <= end
        if at < end:
            free(at, end - at)
        bits |= 1 << z * shape.zone + 23
    m[:] = bits.to_bytes(len(m), 'little')
    m[4:64] = disc_record(disc, option)
    cross = 0xFF
    for z in range(shape.zones):
        i = z * shape.size
        m[i + 3] = cross if z == shape.zones - 1 else z * 37 & 255
        cross ^= m[i + 3]
        m[i] = zone_check(m[i:i + shape.size])
    img[shape.start:shape.start + 2 * len(m)] = m + m

README = b'This disc was made for the synthrom200 boot camp.\nSecond line.\n'

def build(path, programs=None, disc='BootCamp', cylinders=0, option=0, big=False, new=False,
          bits=15, shift=9, bad=()):
    """programs: extra Absolute files for the root directory, {name: bytes}, or
    (type, bytes), or a directory of such things.
    cylinders: of a hard disc.  big: an 800K floppy disc.
    new: with a new map; without cylinders, an 800K disc in E format.  bits, shift:
    of an id, and bytes for a bit, of that on a hard disc; bad: damaged sectors.
    option: what to do with !Boot, as *Opt 4."""
    global next_free, new_dirs, block, objects, holder, shape
    big = big or (new and not cylinders)
    objects, holder = {2: [(0, 4)]} if new else None, None
    shape = FLOPPY
    new_dirs = cylinders > 0 or big
    total = cylinders * HEADS * SPT or (BIG if big else TOTAL)
    block = 4 if big else 1
    img[:] = bytes(total * SECT)
    if new and cylinders:
        zones = -(-((total * SECT >> shift) + 480) // (2048 - 32))
        shape = Shape(SECT, bits, shift, zones, 32, total * SECT)
        u, end = shape.unit, shape.after(zones - 1)
        first = max(-(-14 * SECT // u), shape.least)        # the boot block
        objects = {2: [(shape.start // u, max(-(-(2 * zones + 8) * SECT // u), shape.least)), (0, first)],
                   1: [(n * SECT // u - n * SECT // u % shape.least, shape.least) for n in bad]}
        if end > shape.blocks:
            assert end - shape.blocks >= shape.least
            objects[1].append((shape.blocks, end - shape.blocks))
        img[12 * SECT:14 * SECT] = boot_block(cylinders, bad, disc_record())
        next_free = first * u // SECT
        root = 0x201 + 2 * zones
    elif new:
        next_free = 16
        root = 0x203
    elif big:
        next_free = 12
        root = 4
    elif new_dirs:
        img[12 * SECT:14 * SECT] = boot_block(cylinders)
        next_free = 14
        root = 4
    else:
        next_free = 2
        root = alloc(1280)
        assert root == 2
    # Hello: an Absolute program (load/run at &8000), hand-encoded:
    #   ADR r0,msg; SWI OS_Write0; SWI OS_NewLine; MOV r0,#'*'; SWI OS_WriteC;
    #   SWI OS_NewLine; SWI OS_Exit; msg: "Hello from a program",0
    hello = struct.pack('<7I', 0xE28F0014, 0xEF000002, 0xEF000003, 0xE3A0002A,
                        0xEF000000, 0xEF000003, 0xEF000011) + b'Hello from a program\0'
    hello += bytes(-len(hello) % 4)
    docs = alloc(dir_size())
    note = file_entry('Note', b'A note inside Docs.\n', filetype=0xFFF)
    holder = None
    make_dir(docs, root, 'Docs', 'Docs', [note])
    entries = [
        file_entry('ReadMe', README, filetype=0xFFF),
        file_entry('Data', bytes(range(256)) * 4, filetype=0xFFD),
        file_entry('Hello', hello, filetype=0xFF8),             # Absolute: load/run at &8000
        file_entry('Untyped', b'load and exec addresses\n', load=0x00009000, exe=0x00009000),
        dict(name='Docs', load=0, exec=0, len=dir_size(), sector=docs, dir=True, attrs='DL'),
    ]
    def add(entries, parent, contents):
        global holder
        for n, d in contents.items():
            if isinstance(d, dict):
                at, inside, holder = alloc(dir_size()), [], None
                add(inside, at, d)
                holder = None
                make_dir(at, parent, n, n, inside)
                entries.append(dict(name=n, load=0, exec=0, len=dir_size(), sector=at, dir=True, attrs='DL'))
            else:
                t, d = d if isinstance(d, tuple) else (0xFF8, d)
                entries.append(file_entry(n, d, filetype=t))
    add(entries, root, programs or {})
    make_dir(root, root, '$', disc, entries)

    if new:
        new_map(disc, option)
        write_image(path, img)
        return next_free

    # old free-space map: one free run from next_free to the end of the disc
    s0, s1 = bytearray(SECT), bytearray(SECT)
    put3(s0, 0, next_free)
    put3(s1, 0, total - next_free)
    disc = disc.encode().ljust(10, b'\0')      # its letters alternate
    s0[0xF7:0xFC], s1[0xF6:0xFB] = disc[::2], disc[1::2]
    put3(s0, 0xFC, total)
    s1[0xFB:0xFD] = b'\x34\x12'
    s1[0xFD] = option
    s1[0xFE] = 3
    s0[0xFF] = checksum(s0)
    s1[0xFF] = checksum(s1)
    img[0:SECT] = s0
    img[SECT:2 * SECT] = s1
    write_image(path, img)
    return next_free


# ---- reading images back ----
def get3(b, off):
    return int.from_bytes(b[off:off + 3], 'little')

def map_of(data):
    """The shape of a disc with a new map, or None"""
    if len(data) == BIG * SECT and data[3:6] == b'\xff\x0a\x05':
        return Shape.read(data[4:64])
    if len(data) not in (BIG * SECT, TOTAL * SECT) and data[0xDC4] and len(data) % (SECT * SPT) == 0:
        s = Shape.read(data[0xDC0:0xDFC])
        return Shape.read(data[s.start + 4:s.start + 64])
def is_new(data):
    return map_of(data) is not None

def read_new_map(data):
    """The objects of a disc with a new map, {id: [(block, count)]}, and what is free."""
    s = map_of(data)
    found, spaces = {}, []
    for z in range(s.zones):
        i = s.start + z * s.size
        bits = int.from_bytes(data[i:i + s.size], 'little')
        bit = lambda a, n: bits >> a & (1 << n) - 1
        free, at = [], 8
        while bit(at, s.bits):
            at += bit(at, s.bits)
            free.append(at)
        at, end, spare = s.first(z) - z * s.zone, 32 + s.use, 0
        while at < end:
            n = s.bits + 1
            while not bit(at + n - 1, 1):
                n += 1
            assert n % s.per == 0 and at + n <= end
            piece = s.place(at + z * s.zone), n // s.per
            if at in free:
                assert not spare                            # two in a row would be one
                spaces.append(piece)
            else:
                found.setdefault(bit(at, s.bits), []).append(piece)
            spare = at in free
            at += n
        assert len([p for p in spaces if s.place(s.first(z)) <= p[0] < s.after(z)]) == len(free)
    return {i: s.in_order(i, o) for i, o in found.items()}, spaces

def contents(data, sector, length):
    """What is at that address of any disc."""
    s = map_of(data)
    if s:
        if not length:
            return b''
        found = b''.join(data[at * s.unit:(at + n) * s.unit] for at, n in read_new_map(data)[0][sector >> 8])
        found = found[(max(sector & 255, 1) - 1) * s.size:][:length]
        assert len(found) == length
        return found
    return data[sector * SECT:sector * SECT + length]

def root_of(data):
    s = map_of(data)
    return get3(data, s.start + 4 + 12)

def dir_bytes(data, sector):
    """The directory at `sector`; 2 is any root."""
    if is_new(data):
        return contents(data, root_of(data) if sector == 2 else sector, 2048)
    if sector == 2 and data[0x201:0x205] not in (b'Hugo', b'Nick'):
        sector = 4
    d = data[sector * SECT:sector * SECT + 2048]
    return d[:1280] if d[:5] == d[1274:1279] else d

def list_dir(data, sector):
    """Entries of the directory at `sector`, in on-disc order."""
    d = dir_bytes(data, sector)
    new = len(d) == 2048
    out, off = [], 5
    while off < 5 + 26 * (77 if new else 47) and d[off]:
        raw = d[off:off + 10]
        bits = d[off + 25] if new else sum((c >> 7) << i for i, c in enumerate(raw))
        name = bytes(c & 0x7F for c in raw).split(b'\r')[0].split(b'\0')[0].decode('latin-1')
        attrs = ''.join(a for i, a in enumerate('RWLD') if bits >> i & 1)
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
    data = read_image(path)
    e = find_file(data, name)
    return contents(data, e['sector'], e['len'])

def file_type(path, name):
    return find_file(read_image(path), name)['load'] >> 8 & 0xFFF

def check_new(data):
    """check_disc for a disc with a new map; all in sectors of 256 bytes, as there."""
    s = map_of(data)
    objects, spaces = read_new_map(data)
    size = s.zones * s.size
    m, cross = data[s.start:s.start + size], 0
    broken = [] if m == data[s.start + size:s.start + 2 * size] else ['copy']
    for z in range(0, size, s.size):
        cross ^= m[z + 3]
        if m[z] != zone_check(m[z:z + s.size]):
            broken.append('zone')
    if cross != 0xFF:
        broken.append('map')
    bad, root = objects.pop(1, []), root_of(data)
    names, unsorted, users, shared = {}, [], {2: [(0, 1, '$', False)]}, []
    def use(e, path):
        if e['len']:
            i, k = e['sector'] >> 8, e['sector'] & 255
            users.setdefault(i, []).append((max(k, 1) - 1, -(-e['len'] // s.size), path, k > 0))
    def walk(sector, path, parent):
        d = dir_bytes(data, sector)
        name = d[2032:2042].split(b'\r')[0].split(b'\0')[0].decode('latin-1')
        if (d[:5] != d[-6:-1] or d[1:5] != b'Nick' or get3(d, 2010) != parent
                or (path != '$' and name.lower() != path.split('.')[-1].lower())   # any name will do for a root
                or d[-1] != dir_check(d)):
            broken.append(path)
        ents = list_dir(data, sector)
        names[path] = [e['name'] for e in ents]
        keys = [e['name'].upper() for e in ents]
        if keys != sorted(keys):
            unsorted.append(path)
        for e in ents:
            use(e, path + '.' + e['name'])
            if 'D' in e['attrs']:
                walk(e['sector'], path + '.' + e['name'], sector)
    walk(root, '$', root)
    for i, u in users.items():
        size = sum(n for _, n in objects.get(i, [])) * s.unit // s.size
        end = 0
        for at, n, path, share in sorted(u):
            if at < end or at + n > size or (len(u) > 1 and not share):
                shared.append(path)
            end = at + n
    count = lambda pieces: sum(n for _, n in pieces) * s.unit // SECT
    return dict(names=names, unsorted=unsorted, broken=broken, total=s.total // SECT, bad=bad, free=count(spaces),
                used=sum(count(objects.get(i, [])) for i in users), overlap=len(shared),
                lost=sum(count(o) for i, o in objects.items() if i not in users),
                pieces=max(len(o) for o in objects.values()), spaces=len(spaces),
                # those that would find room in one zone
                apart=len([1 for i, o in objects.items() if i != 2 and len(o) > 1 and sum(n for _, n in o) < 1000]))

def check_disc(path):
    """Directory order and free-space accounting for an image."""
    data = read_image(path)
    if is_new(data):
        return check_new(data)
    s0, s1 = data[0:SECT], data[SECT:2 * SECT]
    total = get3(s0, 0xFC)
    nfree = s1[0xFE] // 3
    free = sum(get3(s1, i * 3) for i in range(nfree))
    hard = data[0x201:0x205] not in (b'Hugo', b'Nick')
    unit = 4 if total == BIG else 1             # an 800K floppy disc
    owned, shared, unsorted, names, seen = set(range(12 if unit == 4 else 14 if hard else 2)), [], [], {}, set()
    broken = [] if s0[255] == checksum(s0) and s1[255] == checksum(s1) else ['map']
    def walk(sector, path, parent):
        if sector in seen:
            return
        seen.add(sector)
        d = dir_bytes(data, sector)
        up, name = (get3(d, 2010), d[2032:2042]) if hard else (get3(d, 1238), d[1228:1238])
        name = name.split(b'\r')[0].split(b'\0')[0].decode('latin-1')
        if (d[:5] != d[-6:-1] or d[1:5] not in (b'Hugo', b'Nick') or up != parent
                or name.lower() != path.split('.')[-1].lower()
                or d[-1] != (dir_check(d) if hard else 0)):
            broken.append(path)
        if sector > 2:
            owned.update(range(sector, sector + len(d) // SECT))
        elif not hard:
            owned.update(range(2, 7))
        sector = 4 if hard and sector == 2 else sector
        ents = list_dir(data, sector)
        names[path] = [e['name'] for e in ents]
        keys = [e['name'].upper() for e in ents]
        if keys != sorted(keys):
            unsorted.append(path)
        for e in ents:
            if 'D' in e['attrs']:
                walk(e['sector'], path + '.' + e['name'], sector)
            else:
                for n in range(e['sector'], e['sector'] + (e['len'] + unit * SECT - 1) // (unit * SECT) * unit):
                    shared.append(n) if n in owned else owned.add(n)
    walk(2, '$', 4 if hard else 2)
    freeset = set()
    for i in range(nfree):
        st = get3(s0, i * 3)
        freeset.update(range(st, st + get3(s1, i * 3)))
    return dict(names=names, unsorted=unsorted, broken=broken, total=total, free=len(freeset), used=len(owned),
                overlap=len(owned & freeset) + len(shared), lost=total - len(owned | freeset))

if __name__ == '__main__':
    print('used sectors', build(sys.argv[1] if len(sys.argv) > 1 else 'bootcamp.adl'), 'of', TOTAL)
