#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""A file server and a printer server for the virtual Econet: shares a folder of
this computer with emulated machines.

    python3 econet/server.py <folder>

It is station 254, and the printer server is station 235 too.  README.md here
tells the rest.  Written from the public descriptions of the protocols: AUN over
UDP, the file servers' functions on port &99 and the printer servers' on &D1.
"""
import argparse, os, re, select, shutil, socket, struct, sys, time, unicodedata

BROADCAST, DATA, ACK, REJECT, IMMEDIATE, REPLY = range(1, 7)
FS_PORT, STREAM, ENQUIRY_REPLY, ENQUIRY, PRINT_REPLY, PRINT = 0x99, 0x97, 0x9E, 0x9F, 0xD0, 0xD1
AUN_PORT, FIRST_PORT, SERVER = 32768, 10000, 254
BLOCK, RETRY, TRIES, PATIENCE = 4096, 0.2, 25, 10
TEXT, OTHER = 0xFFF, 0xFFD                      # file types
CENTURY = 2208988800                            # seconds from 1900 to 1970
MOST = 0xFFFFFF                                 # the largest file in the protocol


class Refused(Exception):
    def __init__(self, number, words):
        self.number, self.words = number, words


def not_found():
    return Refused(0xD6, 'Not found')


# ---- files: what a name on this computer is to the emulated machine ----

def untyped(name):
    """The type of a file whose name does not tell it."""
    return TEXT if os.path.splitext(name)[1].lower() in ('', '.txt') else OTHER


def split_name(name):
    """name,xxx has a file type, name,load-exec addresses -> name, type, (load, exec)"""
    m = re.fullmatch(r'(.+),(?:([0-9a-fA-F]{3})|([0-9a-fA-F]{1,8})-([0-9a-fA-F]{1,8}))', name)
    if not m:
        return name, None, None
    if m[2]:
        return m[1], int(m[2], 16), None
    return m[1], None, (int(m[3], 16), int(m[4], 16))


def foreign(name):
    """The name as RISC OS has it: . and / change places, and only Latin1"""
    name = unicodedata.normalize('NFC', name).replace('/', '.').replace('.', '/')
    return ''.join(c if '!' <= c <= '~' and c not in '#*:$&@%^"\\|' or '\xa1' <= c <= '\xff' else '_' for c in name)


class Share:
    def __init__(self, folder):
        self.root = os.path.realpath(folder)

    def names(self, folder):
        """{name in RISC OS: name here}, in order.  Longer names than 10 are cut."""
        inside, found = [], {}
        for n in sorted(os.listdir(folder), key=str.lower):
            real = os.path.realpath(os.path.join(folder, n))
            # not what is hidden, and nothing outside of the folder
            if n[0] != '.' and (real + os.sep).startswith(self.root.rstrip(os.sep) + os.sep) and os.path.exists(real):
                inside.append(n)
        # those that are right as they are come first, so that nothing changes them
        seen, cut = set(), []
        for n in inside:
            shown = foreign(n if os.path.isdir(os.path.join(folder, n)) else split_name(n)[0])
            if len(shown) <= 10 and shown.lower() not in seen:
                seen.add(shown.lower())
                found[shown] = n
            else:
                cut.append((shown, n))
        for shown, n in cut:
            i = 1
            while True:
                tail = f'~{i}'
                short = shown[:10 - len(tail)] + tail
                if short.lower() not in seen:
                    break
                i += 1
            seen.add(short.lower())
            found[short] = n
        return dict(sorted(found.items(), key=lambda x: x[0].lower()))

    def child(self, folder, name):
        """The path of what is called name in folder, or None"""
        if os.path.isdir(folder):
            for shown, n in self.names(folder).items():
                if shown.lower() == name.lower():
                    return os.path.join(folder, n)
        return None

    def leaf(self, path):
        folder, n = os.path.split(path)
        return '$' if path == self.root else next((s for s, m in self.names(folder).items() if m == n), n[:10])

    @staticmethod
    def addresses(path):
        """-> load and execution address"""
        if os.path.isdir(path):
            kind, given = OTHER, None
        else:
            name, kind, given = split_name(os.path.basename(path))
            if kind is None:
                kind = untyped(name)
        if given:
            return given
        t = max(0, os.stat(path).st_mtime_ns // 10000000 + CENTURY * 100)
        return 0xFFF00000 | kind << 8 | t >> 32 & 0xFF, t & 0xFFFFFFFF

    @staticmethod
    def set_addresses(path, load, execute):
        """Changes the name and the date to those -> the new path"""
        folder, n = os.path.split(path)
        if not os.path.isdir(path):
            name = split_name(n)[0]
            if load >> 20 != 0xFFF:
                name += f',{load:08x}-{execute:08x}'
            elif (load >> 8 & 0xFFF) != untyped(name):
                name += f',{load >> 8 & 0xFFF:03x}'
            new = os.path.join(folder, name)
            if new != path:
                os.rename(path, new)
                path = new
        if load >> 20 == 0xFFF:
            t = ((load & 0xFF) << 32 | execute) - CENTURY * 100
            os.utime(path, ns=(t * 10000000,) * 2)
        return path

    @staticmethod
    def access(path):
        """Bits of a file server: 0-1 others r w, 2-3 owner r w, 4 locked, 5 directory"""
        writes = os.stat(path).st_mode & 0o200
        return 0x05 | (0x08 if writes else 0) | (0x20 if os.path.isdir(path) else 0)


def host_name(name):
    if not name or len(name) > 10 or name[0] == '/' or re.search(r'[\x00- #*:$&@%^"\\|,\x7f]', name):
        raise Refused(0xCC, 'Bad name')
    return name.replace('/', '\0').replace('.', '/').replace('\0', '.')


# ---- one emulated machine that is logged on ----

class Handle:
    def __init__(self, path, file=None, writes=False):
        self.path, self.file, self.writes, self.at = path, file, writes, 0


class Client:
    def __init__(self, server, address):
        self.server, self.address = server, address
        self.user, self.handles, self.option = None, {}, 0
        self.last = self.job = None             # what it does now, and what waits for that
        self.waits = self.packet = self.received = None
        self.until = self.again = self.tries = 0
        self.print = None

    # -- names --
    def new_handle(self, *a):
        n = next((i for i in range(1, 256) if i not in self.handles), None)
        if not n:
            raise Refused(0xC0, 'Too many open files')
        self.handles[n] = Handle(*a)
        return n

    def handle(self, n):
        if n not in self.handles:
            raise Refused(0xDE, 'Channel')
        return self.handles[n]

    def close(self, n):
        h = self.handles.pop(n, None)
        if h and h.file:
            h.file.close()

    def folder(self, n):
        h = self.handles.get(n)
        return h.path if h and not h.file and os.path.isdir(h.path) else self.server.share.root

    def find(self, name, head):
        """-> the folder, the leaf, and the path, None if that is not there"""
        share = self.server.share
        at, name = self.folder(head[3]), name.strip()
        if name[:1] == ':':
            disc, _, name = name[1:].partition('.')
            if disc.lower() != self.server.disc.lower():
                raise Refused(0xD6, 'Disc not found')
            at = share.root
        parts = [p for p in name.split('.') if p]
        if parts and parts[0] in ('$', '&', '%', '@'):
            at = {'$': share.root, '&': self.folder(head[2]), '%': self.folder(head[4]), '@': at}[parts.pop(0)]
        path, folder, leaf = at, os.path.dirname(at), ''
        for i, p in enumerate(parts):
            if path is None:
                raise not_found()
            if p == '^':
                path = path if path == share.root else os.path.dirname(path)
                folder, leaf = os.path.dirname(path), ''
                continue
            folder, leaf = path, p
            path = share.child(folder, p)
        return folder, leaf, path

    def there(self, name, head):
        path = self.find(name, head)[2]
        if path is None:
            raise not_found()
        return path

    def in_use(self, path):
        return any(h.file and h.path == path for h in self.server.all_handles())

    def new_file(self, name, head, load=None, execute=0, data=b''):
        """Writes the file, over one that is there -> its path"""
        share = self.server.share
        folder, leaf, path = self.find(name, head)
        if path is None:
            path = os.path.join(folder, host_name(leaf))
        elif os.path.isdir(path):
            raise Refused(0xB5, 'Is a directory')
        elif self.in_use(path):
            raise Refused(0xC3, 'File already open')
        elif not share.access(path) & 8:
            raise Refused(0xC3, 'File is locked')
        with open(path, 'wb') as f:
            f.write(data)
        return path if load is None else share.set_addresses(path, load, execute)

    # -- packets.  A function is a generator: it yields what to wait for. --
    def send(self, port, data, control=0x80):
        yield 'sent', port, bytes(data), control

    def receive(self, port):
        yield 'packet', port
        return self.received

    def reply(self, head, data=b'', kind=0):
        yield from self.send(head[0], bytes((kind, 0)) + bytes(data))

    def stream(self, port, f, n):
        sent = 0
        while sent < n:
            block = f.read(min(BLOCK, n - sent))
            if not block:
                break
            yield from self.send(port, block)
            sent += len(block)
        return sent

    def collect(self, head, n, ack, kind=0):
        """n bytes from the client, after a reply that tells where to send them"""
        yield from self.reply(head, struct.pack('<BH', STREAM, BLOCK), kind)
        got = bytearray()
        while len(got) < n:
            got += yield from self.receive(STREAM)
            if len(got) < n:
                yield from self.send(ack, b'\0')
        return bytes(got[:n])

    # -- functions --
    def log_on(self, words):
        user = words[0].upper() if words else ''
        users = self.server.users
        if users and (user not in users or users[user] != (words[1] if len(words) > 1 else '')):
            raise Refused(0xBB, 'Incorrect password')
        for n in list(self.handles):
            self.close(n)
        self.user = user or 'ANYONE'
        print(f'{self.user} has logged on at {self.server.station_name(self.address)}', flush=True)
        return self.places()

    def places(self):
        root = self.server.share.root
        library = self.server.share.child(root, 'Library')
        return bytes((self.new_handle(root), self.new_handle(root),
                      self.new_handle(library if library and os.path.isdir(library) else root)))

    def command(self, head, body):
        words = body.split(b'\r')[0].decode('latin-1').split()
        name = words.pop(0).upper() if words else ''
        if name == 'I' and words and words[0].upper() == 'AM':
            name = 'I AM'
            words.pop(0)
        words = ['' if w == '""' else w for w in words]
        if name in ('I AM', 'LOGON'):
            yield from self.reply(head, self.log_on(words) + bytes((self.option,)), 5)
            return
        self.logged_on()
        if name in ('BYE', 'LOGOFF'):
            yield from self.bye(head, b'')
        elif name in ('DIR', 'LIB'):
            path = self.there(words[0] if words else '&', head)
            if not os.path.isdir(path):
                raise Refused(0xBE, 'Not a directory')
            self.close(head[3 if name == 'DIR' else 4])
            yield from self.reply(head, (self.new_handle(path),), 7 if name == 'DIR' else 9)
        elif name == 'SDISC':
            if words and words[0].lstrip(':').lower() != self.server.disc.lower():
                raise Refused(0xD6, 'Disc not found')
            yield from self.reply(head, self.places(), 6)
        elif name == 'PASS':
            users = self.server.users
            if not users:
                raise Refused(0xBB, 'This server has no passwords')
            words += [''] * 2
            if users[self.user] != words[0]:
                raise Refused(0xBB, 'Incorrect password')
            users[self.user] = words[1]         # until the server stops
            yield from self.reply(head)
        else:
            raise Refused(0xFE, 'Bad command')

    def logged_on(self):
        if not self.user:
            raise Refused(0xBF, 'Who are you?')

    def save(self, head, body):
        load, execute, n = *struct.unpack_from('<II', body), int.from_bytes(body[8:11], 'little')
        name = text(body[11:])
        folder, leaf, path = self.find(name, head[:2] + self.places_of(head))
        if path is None:
            host_name(leaf)                     # an error comes before the data
        data = yield from self.collect(head, n, head[2], 1)
        path = self.new_file(name, head[:2] + self.places_of(head), load, execute, data)
        yield from self.reply(head, bytes((self.server.share.access(path),)) + day(path))

    def places_of(self, head):
        """The three handles of a request that has a port in place of the first"""
        return bytes((head[3],)) + head[3:]

    def load(self, head, body):
        path = self.there(text(body), head[:2] + self.places_of(head))
        about = self.about(path)
        if os.path.isdir(path):
            raise Refused(0xB5, 'Is a directory')
        yield from self.reply(head, about, 2)
        with open(path, 'rb') as f:
            yield from self.stream(head[2], f, int.from_bytes(about[8:11], 'little'))
        yield from self.reply(head)

    def about(self, path):
        folder = os.path.isdir(path)
        n = 0 if folder else os.path.getsize(path)
        return (struct.pack('<II', *self.server.share.addresses(path)) + min(n, MOST).to_bytes(3, 'little')
                + bytes((self.server.share.access(path),)) + day(path))

    def examine(self, head, body):
        if body[0] not in (0, 2):
            raise Refused(0x8E, 'Not supported')
        folder = self.folder(head[3])
        some = list(self.server.share.names(folder).items())[body[1]:body[1] + body[2]]
        out = b''
        for shown, n in some:
            name = shown.encode('latin-1').ljust(10)
            if body[0]:
                out += b'\n' + name
            else:
                a = self.about(os.path.join(folder, n))
                out += name + b' ' + a[:8] + a[11:12] + a[12:14] + bytes(3) + a[8:11]
        yield from self.reply(head, bytes((len(some), 0)) + out + b'\x80', 3)

    def open(self, head, body):
        must, reads, name = body[0], body[1], text(body[2:])
        folder, leaf, path = self.find(name, head)
        if path is None:
            if must or reads:
                raise not_found()
            path = self.new_file(name, head)
        if os.path.isdir(path):
            yield from self.reply(head, (self.new_handle(path),))
            return
        if os.path.getsize(path) > MOST:
            raise Refused(0xC6, 'File too large')
        if any(h.file and h.path == path and not (reads and not h.writes) for h in self.server.all_handles()):
            raise Refused(0xC3, 'File already open')
        if not reads and not self.server.share.access(path) & 8:
            raise Refused(0xC3, 'File is locked')
        n = self.new_handle(path, open(path, 'rb' if reads else 'r+b'), not reads)
        yield from self.reply(head, (n,))

    def shut(self, head, body):
        if body[0]:
            self.handle(body[0])
            self.close(body[0])
        else:
            for n in [n for n, h in self.handles.items() if h.file]:
                self.close(n)
        yield from self.reply(head)

    def opened(self, n, writes=False):
        h = self.handle(n)
        if not h.file:
            raise Refused(0xB5, 'Is a directory')
        if writes and not h.writes:
            raise Refused(0xC1, 'File not open for writing')
        return h

    def get_byte(self, head, body):
        h = self.opened(head[2] if not body else body[0])
        h.file.seek(h.at)
        b = h.file.read(1)
        h.at += len(b)
        yield from self.reply(head, (b[0] if b else 0xFE, 0 if b else 0xC0))

    def put_byte(self, head, body):
        h = self.opened(body[0], True)
        h.file.seek(h.at)
        h.file.write(body[1:2])
        h.at += 1
        yield from self.reply(head)

    def get_bytes(self, head, body):
        h, n, at = self.opened(body[0]), *threes(body[2:8])
        if body[1]:
            h.at = at
        yield from self.reply(head)
        h.file.seek(h.at)
        got = yield from self.stream(head[2], h.file, n)
        h.at += got
        end = h.at >= size(h.file)
        yield from self.reply(head, bytes((0x80 if end else 0,)) + got.to_bytes(3, 'little'))

    def put_bytes(self, head, body):
        h, n, at = self.opened(body[0], True), *threes(body[2:8])
        if body[1]:
            h.at = at
        data = yield from self.collect(head, n, head[0])
        h.file.seek(h.at)                       # what is between is 0 then
        h.file.write(data)
        h.file.flush()
        h.at += n
        yield from self.reply(head, b'\0' + n.to_bytes(3, 'little'))

    def get_arguments(self, head, body):
        h = self.opened(body[0])
        yield from self.reply(head, (h.at if body[1] == 0 else size(h.file)).to_bytes(3, 'little'))

    def set_arguments(self, head, body):
        h, v = self.opened(body[0], body[1] != 0), int.from_bytes(body[2:5], 'little')
        if body[1]:
            h.file.truncate(v)
        else:
            h.at = v
        yield from self.reply(head)

    def at_end(self, head, body):
        h = self.opened(body[0])
        yield from self.reply(head, (0xFF if h.at >= size(h.file) else 0,))

    def discs(self, head, body):
        yield from self.reply(head, b'\x01\0' + self.server.disc.encode('latin-1').ljust(16)
                              if body[0] == 0 and body[1] else b'\0', 10)

    def users(self, head, body):
        on = [(c.address, c.user) for c in self.server.clients.values() if c.user][body[0]:body[0] + body[1]]
        out = b''
        for address, user in on:
            station = self.server.station(address)
            out += bytes((station[1], station[0])) + user.encode('latin-1')[:10] + b'\r\0'
        yield from self.reply(head, bytes((len(on),)) + out)

    def clock(self, head, body):
        t = time.localtime()
        yield from self.reply(head, date(t) + bytes((t.tm_hour, t.tm_min, t.tm_sec)))

    def info(self, head, body):
        path = self.find(text(body[1:]), head)[2]
        if path is None:
            yield from self.reply(head, b'\0', 4)
            return
        a = self.about(path)
        part = {1: a[:4], 2: a[4:8], 3: a[8:11], 4: a[11:12], 5: a}.get(body[0])
        if part is None:
            raise Refused(0x8E, 'Bad INFO argument')
        yield from self.reply(head, bytes((2 if os.path.isdir(path) else 1,)) + part, 4)

    def set_info(self, head, body):
        share, which = self.server.share, body[0]
        lengths = {1: 9, 2: 4, 3: 4, 4: 1}
        if which not in lengths:
            raise Refused(0x8E, 'Bad INFO argument')
        values, path = body[1:1 + lengths[which]], self.there(text(body[1 + lengths[which]:]), head)
        load, execute = share.addresses(path)
        if which < 3:
            load = int.from_bytes(values[:4], 'little')
        if which in (1, 3):
            execute = int.from_bytes(values[-4:] if which == 3 else values[4:8], 'little')
        was = path
        if which < 4 and not os.path.isdir(path):
            path = share.set_addresses(path, load, execute)
        if which in (1, 4) and not os.path.isdir(path):
            mode = os.stat(path).st_mode
            writes = values[-1] & 8 and not values[-1] & 16
            os.chmod(path, mode | 0o200 if writes else mode & ~0o222)
        for h in self.server.all_handles():
            if h.path == was:
                h.path = path
        yield from self.reply(head)

    def delete(self, head, body):
        path = self.there(text(body), head)
        if path == self.server.share.root:
            raise Refused(0xCC, 'Bad name')
        if self.in_use(path):
            raise Refused(0xC3, 'File already open')
        about = self.about(path)
        if os.path.isdir(path):
            if os.path.exists(os.path.join(path, '.DS_Store')) and os.listdir(path) == ['.DS_Store']:
                os.remove(os.path.join(path, '.DS_Store'))      # the Finder's, about its window
            if os.listdir(path):
                raise Refused(0xB4, 'Directory not empty')
            os.rmdir(path)
        elif not about[11] & 8:
            raise Refused(0xC3, 'File is locked')
        else:
            os.remove(path)
        yield from self.reply(head, about[:11])

    def make_directory(self, head, body):
        folder, leaf, path = self.find(text(body[1:]), head)
        if path is None:
            os.mkdir(os.path.join(folder, host_name(leaf)))
        elif not os.path.isdir(path):
            raise Refused(0xFF, 'There is a file with that name')
        yield from self.reply(head)

    def rename(self, head, body):
        first, rest = body[1:].split(b'\r', 1)
        a = head[:3] + body[:1] + head[4:]
        b = head[:3] + rest[:1] + head[4:]
        old = self.there(text(first), a)
        folder, leaf, there = self.find(text(rest[1:]), b)
        if there not in (None, old):
            raise Refused(0xC4, 'Already exists')
        if self.in_use(old):
            raise Refused(0xC3, 'File already open')
        n = os.path.basename(old)
        name = host_name(leaf)
        if not os.path.isdir(old):
            load, execute = self.server.share.addresses(old)
            new = os.path.join(folder, name + n[len(split_name(n)[0]):])
            os.rename(old, new)
            self.server.share.set_addresses(new, load, execute)
        else:
            new = os.path.join(folder, name)
            if (new + os.sep).startswith(old + os.sep) and new != old:
                raise Refused(0xB0, 'A directory cannot go into itself')
            os.rename(old, new)
            for h in self.server.all_handles():
                if (h.path + os.sep).startswith(old + os.sep):
                    h.path = new + h.path[len(old):]
        yield from self.reply(head)

    def environment(self, head, body):
        leaf = lambda n: self.server.share.leaf(self.folder(n)).encode('latin-1', 'replace').ljust(10)
        yield from self.reply(head, b'\x10' + self.server.disc.encode('latin-1').ljust(16) + leaf(head[3]) + leaf(head[4]))

    def set_option(self, head, body):
        self.option = body[0] & 3
        yield from self.reply(head)

    def bye(self, head, body):
        print(f'{self.user} has logged off', flush=True)
        self.forget()
        yield from self.reply(head)

    def forget(self):
        self.user = None
        for n in list(self.handles):
            self.close(n)

    def free(self, head, body):
        d = shutil.disk_usage(self.server.share.root)
        used = min(d.total - d.free >> 8, MOST // 2)    # there is only room for 4G
        free = min(d.free >> 8, MOST - used)
        yield from self.reply(head, free.to_bytes(3, 'little') + (free + used).to_bytes(3, 'little'))

    def user_free(self, head, body):
        n = shutil.disk_usage(self.server.share.root).free
        yield from self.reply(head, struct.pack('<I', min(n, 0xFFFFFFFF)))

    FUNCTIONS = {0: command, 1: save, 2: load, 3: examine, 5: load, 6: open, 7: shut, 8: get_byte, 9: put_byte,
                 10: get_bytes, 11: put_bytes, 12: get_arguments, 13: set_arguments, 14: discs, 15: users,
                 16: clock, 17: at_end, 18: info, 19: set_info, 20: delete, 21: environment, 22: set_option,
                 23: bye, 26: free, 27: make_directory, 28: rename, 30: user_free}
    ANYONE = (0, 14)                            # before logging on

    def function(self, request):
        head, body = request[:5], request[5:]
        try:
            try:
                f = self.FUNCTIONS.get(head[1])
                if not f:
                    raise Refused(0xFD, 'This server does not have that function')
                if head[1] not in self.ANYONE:
                    self.logged_on()
                yield from f(self, head, body)
            except OSError as e:
                raise Refused(0xBD if isinstance(e, PermissionError) else 0xC7, e.strerror or 'Disc error') from e
            except (IndexError, struct.error, ValueError) as e:
                raise Refused(0xFF, 'Bad request') from e
        except Refused as e:
            yield from self.send(head[0], bytes((0, e.number)) + e.words.encode('latin-1', 'replace') + b'\r')

    # -- what the job waits for --
    def start(self, job):
        if self.job:
            self.job.close()                    # the client has given up on that
        self.job = job
        self.go_on(None)

    def go_on(self, value):
        self.received = value
        try:
            wants = next(self.job)
        except StopIteration:
            self.job = self.waits = None
            return
        t = time.monotonic()
        self.until = t + PATIENCE
        if wants[0] == 'sent':
            _, port, data, control = wants
            self.packet = self.server.packet(DATA, port, control, data)
            self.waits, self.again, self.tries = 'ack', t + RETRY, TRIES
            self.server.transmit(self.packet, self.address)
        else:
            self.waits, self.again = wants[1], self.until

    def tick(self, t):
        if not self.job or t < self.again:
            return
        self.tries -= 1
        if self.waits == 'ack' and self.tries > 0:
            self.again = t + RETRY
            self.server.transmit(self.packet, self.address)
        else:
            self.job.close()
            self.job = self.waits = None

    def acknowledged(self, sequence):
        if self.waits == 'ack' and self.packet[4:8] == sequence:
            self.go_on(None)

    def arrived(self, port, control, data, ack):
        """A packet: is it for something here?"""
        # A client that goes on has had what was sent to it.
        if port == STREAM and self.waits == 'ack':
            self.go_on(None)
        if port == STREAM and self.waits == STREAM:
            ack()
            self.go_on(data)
        elif port == FS_PORT and len(data) >= 5 and self.address[2] is self.server.sockets[0]:
            ack()
            self.start(self.function(data))
        elif port == ENQUIRY and self.server.prints and self.address[2] is self.server.sockets[-1]:
            ack()
            self.start(self.send(ENQUIRY_REPLY, b'\0\0'))
        elif port == PRINT and self.server.prints:
            ack()
            self.start(self.printing(control, data))

    def printing(self, control, data):
        if control & 6 == 2 or (data == b'\0' and not self.print):
            self.print = bytearray()
        elif self.print is not None:
            last = control & 6 == 6 or (not control & 6 and data[-1:] == b'\x03' and len(data) < 80)
            self.print += data[:-1] if last and data[-1:] == b'\x03' else data
            if last:
                self.server.printed(bytes(self.print))
                self.print = None
        yield from self.send(PRINT_REPLY, b'\0', control & 1 | 0x80)


def text(b):
    return bytes(b).split(b'\r')[0].decode('latin-1')


def threes(b):
    return int.from_bytes(b[:3], 'little'), int.from_bytes(b[3:6], 'little')


def size(f):
    return os.fstat(f.fileno()).st_size


def date(t):
    """2 bytes; from 1996 on the year needs the top bits of the day"""
    year = min(max(t.tm_year - 1980, 0), 127)
    return bytes((t.tm_mday | (year >> 4) << 5, (year & 15) << 4 | t.tm_mon))


def day(path):
    return date(time.localtime(os.stat(path).st_mtime))


# ---- the network ----

class Server:
    def __init__(self, folder, disc='Host', users=None, prints=None, station=SERVER, printer=235, listen='127.0.0.1'):
        self.share, self.disc, self.users, self.prints = Share(folder), disc, users or {}, prints
        self.clients, self.sequence, self.seen = {}, int(time.time()) * 4 & 0xFFFFFFFC, {}
        self.sockets, self.main = [], None
        for n in (station, printer if prints else None):
            if n is None:
                continue
            s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
            s.setsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF, 1 << 18)
            s.bind((listen, AUN_PORT if n == SERVER else FIRST_PORT + n))
            self.sockets.append(s)

    @staticmethod
    def station(address):
        n = address[1] - FIRST_PORT
        return (0, n) if 0 < n < SERVER else (0, SERVER)

    def station_name(self, address):
        n = address[1] - FIRST_PORT
        return f'station {n}' if address[0] == '127.0.0.1' and 0 < n < SERVER else '%s:%d' % address[:2]

    def all_handles(self):
        return [h for c in self.clients.values() for h in c.handles.values()]

    def packet(self, kind, port, control, data):
        self.sequence = self.sequence + 4 & 0xFFFFFFFF
        return struct.pack('<BBBBI', kind, port, control & 0x7F, 0, self.sequence) + data

    def transmit(self, packet, address):
        try:
            address[2].sendto(packet, address[:2])
        except OSError:
            pass                                # it is tried again

    def printed(self, data):
        os.makedirs(self.prints, exist_ok=True)
        n = 1
        while True:
            path = os.path.join(self.prints, time.strftime('%Y-%m-%d %H.%M.%S') + (f' {n}' if n > 1 else '') + '.txt')
            try:
                with open(path, 'xb') as f:
                    f.write(data)
                break
            except FileExistsError:
                n += 1
        print(f'Printed: {path}', flush=True)

    def hear(self, s):
        try:
            data, address = s.recvfrom(65536)
        except OSError:                         # nobody is at a port that was sent to
            return
        if len(data) < 8:
            return
        kind, port, control = data[:3]
        sequence, body = data[4:8], data[8:]
        key = (*address[:2], s)
        if kind == IMMEDIATE and control & 0x7F == 8:           # which machine is it?
            s.sendto(struct.pack('<BBBB', REPLY, port, control, 0) + sequence + b'\x01\x00\x00\x01', address)
            return
        if kind == ACK:
            if key in self.clients:
                self.clients[key].acknowledged(sequence)
            return
        if kind not in (DATA, BROADCAST):
            return
        ack = lambda: kind == DATA and s.sendto(struct.pack('<BBBB', ACK, port, control, 0) + sequence, address)
        if self.seen.get(key) == sequence:
            ack()                               # the answer was lost
            return
        if kind == BROADCAST and (port not in (FS_PORT, ENQUIRY) or port == FS_PORT and body[1:2] != b'\x0e'):
            return

        def taken():
            self.seen[key] = sequence
            ack()
        self.clients.setdefault(key, Client(self, key)).arrived(port, control, body, taken)

    def run(self):
        while True:
            for s in select.select(self.sockets, [], [], RETRY / 4)[0]:
                self.hear(s)
            t = time.monotonic()
            for c in self.clients.values():
                c.tick(t)


def main():
    a = argparse.ArgumentParser(description='A file server and a printer server for the virtual Econet.')
    a.add_argument('folder', help='what it shares')
    a.add_argument('--disc', default='Host', help='the name of the disc (Host)')
    a.add_argument('--user', action='append', default=[], metavar='NAME[:PASSWORD]',
                   help='who may log on; without this all may, with any password')
    a.add_argument('--prints', metavar='FOLDER', help='where printed files go (the folder Printed in the first one)')
    a.add_argument('--no-printer', action='store_true', help='be only a file server')
    a.add_argument('--listen', default='127.0.0.1', metavar='ADDRESS',
                   help='of this computer in a network, to let other computers in; they can then change the folder')
    a = a.parse_args()
    if not os.path.isdir(a.folder):
        sys.exit(f'{a.folder} is not a folder')
    if not re.fullmatch(r'[A-Za-z0-9_-]{1,16}', a.disc) or a.disc[0].isdigit():
        sys.exit('The name of the disc has up to 16 letters and digits, and begins with a letter')
    users = {u.partition(':')[0].upper(): u.partition(':')[2] for u in a.user}
    prints = None if a.no_printer else a.prints or os.path.join(a.folder, 'Printed')
    try:
        server = Server(a.folder, a.disc, users, prints, listen=a.listen)
    except OSError as e:
        sys.exit(f'Cannot be station 254: {e.strerror}. Is another server running?')
    print(f'Station 254 shares {server.share.root} as {a.disc}. In RISC OS: *I am 254 <your name>', flush=True)
    try:
        server.run()
    except KeyboardInterrupt:
        print()


if __name__ == '__main__':
    main()
