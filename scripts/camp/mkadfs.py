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

# An E disc has a new map: objects of blocks of 1024 bytes, in up to several
# fragments.  An address is then the id of an object << 8 and, if files share
# it, the block in it, from 1 on.
objects = None  # of an E disc: {id: [(first block, count), ...]}
holder = None   # [id, blocks in use] of the object that small files share now

def new_object(blocks):
    """Every third long one is in two pieces, with a free one between."""
    global next_free
    n = max(blocks, 2)
    i = len(objects) + 2        # 1 is for defects, 2 there from the start
    cut = [n // 2, n - n // 2] if n >= 6 and i % 3 == 0 else [n]
    objects[i] = []
    for c in cut:
        if objects[i]:
            next_free += 2 * 4
        objects[i].append((next_free // 4, c))
        next_free += c * 4
    return i

def blocks_of(address):
    """The blocks of the disc from that address to the end of the object."""
    found = [b for at, n in objects[address >> 8 & 0x7FFF] for b in range(at, at + n)]
    return found[max(address & 255, 1) - 1:]

def store(sector, data):
    if objects is None:
        img[sector * SECT:sector * SECT + len(data)] = data
        return
    for b, i in zip(blocks_of(sector) if data else [], range(0, len(data), 1024)):
        img[b * 1024:b * 1024 + len(data[i:i + 1024])] = data[i:i + 1024]

def alloc(nbytes, small=False):
    global next_free, holder
    if objects is not None:
        if small and 0 < nbytes <= 1024:
            if not holder or holder[1] == 8:
                holder = [new_object(8), 0]
            holder[1] += 1
            return holder[0] << 8 | holder[1]
        return new_object((nbytes + 1023) // 1024) << 8 if nbytes else 0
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

def boot_block(cylinders):
    """No defects, and how the disc is divided."""
    b = bytearray(512)
    struct.pack_into('<I', b, 0, 0x20000000)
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

BITS, FIRST_BIT, END_BIT = 15, 64 * 8, 64 * 8 + 800 * 8       # a bit: 128 bytes

def zone_check(m):
    """The sum of all words but the byte itself, from the last on, with the carry
    of each going into the next, one byte."""
    s = carry = 0
    for i in range(1020, -4, -4):
        s += int.from_bytes(m[i:i + 4], 'little') - (0 if i else m[0]) + carry
        s, carry = s & 0xFFFFFFFF, s >> 32
    return (s ^ s >> 8 ^ s >> 16 ^ s >> 24) & 255

def new_map(disc, option):
    """Writes both copies of the map of an E disc."""
    m = bytearray(1024)
    m[4:24] = bytes([10, 5, 2, 2, BITS, 7, 1, option, 0, 1]) + struct.pack('<HII', 1312, 0x203, BIG * SECT)
    m[24:26], m[26:36] = b'\x34\x12', disc.encode().ljust(10, b'\0')
    pieces = sorted((at, n, i) for i, o in objects.items() for at, n in o)
    at, free = 0, []
    for p in pieces + [(800, 0, 0)]:
        if p[0] > at:
            free.append((at, p[0] - at))
        at = p[0] + p[1]
    bits = 0
    def fragment(at, n, i):
        nonlocal bits
        at = FIRST_BIT + at * 8
        bits |= i << at | 1 << at + n * 8 - 1
    for at, n, i in pieces:
        fragment(at, n, i)
    for (at, n), (after, _) in zip(free, free[1:] + [(None, 0)]):
        fragment(at, n, (after - at) * 8 if after else 0)
    bits |= (FIRST_BIT + free[0][0] * 8 - 8 | 0x8000) << 8 if free else 0x800000
    for i, v in enumerate(bits.to_bytes(1024, 'little')):
        m[i] |= v
    m[3] = 0xFF
    m[0] = zone_check(m)
    img[0:1024] = img[1024:2048] = m

README = b'This disc was made for the synthrom200 boot camp.\nSecond line.\n'

def build(path, programs=None, disc='BootCamp', cylinders=0, option=0, big=False, new=False):
    """programs: extra Absolute files for the root directory, {name: bytes}, or
    (type, bytes), or a directory of such things.
    cylinders: of a hard disc.  big: an 800K floppy disc.
    new: that, in E format.  option: what to do with !Boot, as *Opt 4."""
    global next_free, new_dirs, block, objects, holder
    big = big or new
    objects, holder = {2: [(0, 4)]} if new else None, None
    new_dirs = cylinders > 0 or big
    total = cylinders * HEADS * SPT or (BIG if big else TOTAL)
    block = 4 if big else 1
    img[:] = bytes(total * SECT)
    if new:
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

def read_new_map(data):
    """An E disc -> its objects, {id: [(block, count)]}, and what is free."""
    m = data[:1024]
    bits = int.from_bytes(m, 'little')
    bit = lambda a, n: bits >> a & (1 << n) - 1
    free, at = [], 8
    while bit(at, BITS):
        at += bit(at, BITS)
        free.append(at)
    found, spaces, at = {}, [], FIRST_BIT
    while at < END_BIT:
        n = BITS + 1
        while not bit(at + n - 1, 1):
            n += 1
        assert at % 8 == n % 8 == 0 and at + n <= END_BIT
        piece = (at - FIRST_BIT) // 8, n // 8
        if at in free:
            spaces.append(piece)
        else:
            found.setdefault(bit(at, BITS), []).append(piece)
        at += n
    assert len(spaces) == len(free)
    return found, spaces

def is_new(data):
    return len(data) == BIG * SECT and data[3:6] == b'\xff\x0a\x05'

def contents(data, sector, length):
    """What is at that address of any disc."""
    if is_new(data):
        if not length:
            return b''
        found = [b for at, n in read_new_map(data)[0][sector >> 8] for b in range(at, at + n)]
        found = found[max(sector & 255, 1) - 1:][:(length + 1023) // 1024]
        assert len(found) == (length + 1023) // 1024
        return b''.join(data[b * 1024:b * 1024 + 1024] for b in found)[:length]
    return data[sector * SECT:sector * SECT + length]

def dir_bytes(data, sector):
    """The directory at `sector`; 2 is any root."""
    if is_new(data):
        return contents(data, 0x203 if sector == 2 else sector, 2048)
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
    """check_disc for an E disc; all in sectors of 256 bytes, as there."""
    objects, spaces = read_new_map(data)
    broken = [] if data[0] == zone_check(data[:1024]) and data[:1024] == data[1024:2048] else ['map']
    names, unsorted, users, shared = {}, [], {2: [(0, 4, '$', False)]}, []
    def use(e, path):
        if e['len']:
            i, k = e['sector'] >> 8, e['sector'] & 255
            users.setdefault(i, []).append((max(k, 1) - 1, (e['len'] + 1023) // 1024, path, k > 0))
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
    walk(0x203, '$', 0x203)
    for i, u in users.items():
        size = sum(n for _, n in objects.get(i, []))
        end = 0
        for at, n, path, share in sorted(u):
            if at < end or at + n > size or (len(u) > 1 and not share):
                shared.append(path)
            end = at + n
    count = lambda pieces: sum(n for _, n in pieces) * 4
    return dict(names=names, unsorted=unsorted, broken=broken, total=BIG, free=count(spaces),
                used=sum(count(objects.get(i, [])) for i in users), overlap=len(shared),
                lost=sum(count(o) for i, o in objects.items() if i not in users),
                pieces=max(len(o) for o in objects.values()), spaces=len(spaces))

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
