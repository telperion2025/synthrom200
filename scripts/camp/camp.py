#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""synthrom200 boot camp harness.

Boots the ROM in a headless Arculator (built by scripts/arculator-test.sh),
types commands through the emulated keyboard and reads the screen back as
text by matching 8x8 cells against the console font taken from the built ROM.
Usage as a library: Session(cfg).boot(); .run(cmd).  See README.md.
"""
import os, re, subprocess, time, shutil, json, sys, mkadfs
from PIL import Image

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
ARC = os.environ.get('CAMP_ARCULATOR', f'{ROOT}/.arculator')
SRC = f'{ROOT}/rom/mksynthrom.c'
ROM = os.environ.get('CAMP_ROM', f'{ROOT}/roms/synthrom200')
OUT = os.environ.get('CAMP_OUT', f'{ROOT}/camp-out')
FONT_OFF = 0x74400  # R2_FONT_OFF in rom/mksynthrom.c: 224 glyphs x 8 bytes, bit 7 leftmost
# Characters 128 to 159, as in rom/latin1.h; from 160 on they are those of Latin1
HIGH = '€Ŵŵ\u25f0✗Ŷŷ\u2087⇦⇨⇩⇧…™‰•‘’‹›“”„–—−Œœ†‡ﬁﬂ'
os.makedirs(OUT, exist_ok=True)

# ---- font (for reading the screen), taken from the ROM image ----
def load_font():
    rom = open(ROM, 'rb').read()
    font = {}
    for c in (*range(0x20, 0x7F), *range(0x80, 0x100)):
        g = rom[FONT_OFF + (c - 0x20) * 8:FONT_OFF + (c - 0x20) * 8 + 8]
        cell = tuple(''.join('#' if b >> (7 - k) & 1 else '.' for k in range(8)) for b in g)
        font.setdefault(cell, HIGH[c - 0x80] if 0x80 <= c < 0xA0 else chr(c))
    return font
FONTMAP = load_font()

# ---- machine configurations ----
# name: (machine, cpu, memc, mem_kb, monitor, fdc, st506)
#   cpu: 0 ARM2, 1 ARM250, 3 ARM3/25, 4 ARM3/26; memc: 0 MEMC1, 1 MEMC1a/8, 2 MEMC1a/12
CFG = {
    'a305_512k_memc1':   ('a305',   0, 0, 512,   'standard', 0, 0),
    'a310_1m_memc1':     ('a310',   0, 0, 1024,  'standard', 0, 0),
    'a440_4m_memc1':     ('a440',   0, 0, 4096,  'standard', 0, 1),
    'a4101_1m':          ('a410/1', 0, 1, 1024,  'standard', 0, 1),
    'a4201_2m':          ('a420/1', 0, 1, 2048,  'standard', 0, 1),
    'a4401_4m':          ('a440/1', 0, 1, 4096,  'standard', 0, 1),
    'a3000_1m':          ('a3000',  0, 1, 1024,  'standard', 0, 0),
    'a3000_2m':          ('a3000',  0, 1, 2048,  'standard', 0, 0),
    'a3000_4m':          ('a3000',  0, 1, 4096,  'standard', 0, 0),
    'a3000_4m_arm3':     ('a3000',  4, 2, 4096,  'standard', 0, 0),
    'a540_4m_arm3':      ('a540',   4, 2, 4096,  'standard', 0, 0),
    'a540_8m_arm3':      ('a540',   4, 2, 8192,  'standard', 0, 0),
    'a540_16m_arm3':     ('a540',   4, 2, 16384, 'standard', 0, 0),
    'a3000_1m_multisync':('a3000',  0, 1, 1024,  'multisync',0, 0),
    'a3000_4m_multisync':('a3000',  0, 1, 4096,  'multisync',0, 0),
    'a3000_1m_vga':      ('a3000',  0, 1, 1024,  'vga',      0, 0),
    'a440_4m_mono':      ('a440/1', 0, 1, 4096,  'mono',     0, 1),
    'a3010_1m_arm250':   ('a3010',  1, 2, 1024,  'standard', 1, 0),
    'a5000_2m_arm3':     ('a5000',  3, 2, 2048,  'standard', 1, 0),
}

def write_cfg(name, disc=None, others=(), cards={}, hostfs=False):
    """others: more discs, as (drive, file, cylinders); from drive 4, hard discs.
    cards: expansion cards by slot, the file for the ROM of scripts/testcard.c or
    a card's name and its settings.
    hostfs: with Arculator's own extension ROM, which has the modules of HostFS."""
    machine, cpu, memc, mem, mon, fdc, st = CFG[name]
    txt = (f'machine = {machine}\ncpu_type = {cpu}\nmemc_type = {memc}\nmem_size = {mem}\n'
           f'rom_set = riscos200\nmonitor_type = {mon}\nfdc_type = {fdc}\nst506_present = {st}\n'
           f'support_rom_enabled = {int(hostfs)}\nrenderer_driver = software\n')
    if disc:
        txt += f'disc_name_0 = {disc}\n'
    for drive, file, cylinders in others:
        if drive < 4:
            txt += f'disc_name_{drive} = {file}\n'
        else:
            txt += (f'hd{drive}_fn = {file}\nhd{drive}_cylinders = {cylinders}\n'
                    f'hd{drive}_heads = {mkadfs.HEADS}\nhd{drive}_sectors = {mkadfs.SPT}\n')
    cards = {slot: ('testcard', dict(rom=card)) if isinstance(card, str) else card for slot, card in cards.items()}
    for slot, (card, _) in cards.items():
        txt += f'podule_{slot} = {card}\n'
    for slot, (card, settings) in cards.items():
        txt += f'[{card}.{slot}]\n' + ''.join(f'{k} = {v}\n' for k, v in settings.items())
    open(f'{ARC}/configs/camp_{name}.cfg', 'w').write(txt)
    return f'camp_{name}'

PROMPT = {185: 0, 11: 0x10}     # *Configure Language 0, NoCaps and Drive 0

def write_cmos(name, changes=PROMPT):
    """The battery-backed memory of a configuration: Arculator's own for RISC OS
    2, which starts the desktop, with some bytes (OS_Byte 161) changed."""
    cmos = bytearray(open(f'{ARC}/cmos/riscos2/cmos.bin', 'rb').read())
    for at, v in changes.items():
        cmos[at + 64 if at < 192 else at - 176] = v
    open(f'{ARC}/cmos/{name}.riscos2.cmos.bin', 'wb').write(cmos)

def save(name, obj):
    json.dump(obj, open(f'{OUT}/{name}.json', 'w'), indent=1)

def screen_text(png):
    """Decode a capture of 8x8 cells into text rows.  Each of their rows is two in
    the picture, as in mode 0 (640x256) and mode 23, but not at a height of 480."""
    im = Image.open(png).convert('L')
    w, h = im.size
    px = im.load()
    rows, tall = [], 1 if h == 480 else 2
    for cy in range(h // (8 * tall)):
        line = ''
        for cx in range(w // 8):
            cell = tuple(''.join('#' if px[cx * 8 + k, (cy * 8 + r) * tall] > 128 else '.'
                                 for k in range(8)) for r in range(8))
            if cell[7] == '########':
                cell = cell[:7] + ('........',)    # the text cursor
            line += FONTMAP.get(cell, '\x7f')
        rows.append(line.rstrip())
    while rows and not rows[-1]:
        rows.pop()
    return rows

def lit_pixels(png):
    im = Image.open(png).convert('L')
    return sum(1 for v in im.getdata() if v > 128)

# ---- keyboard: ROM key table -> physical keys -> X keysyms ----
KEYSYM = {0x00: 'Escape', 0x10: 'grave', 0x1B: 'minus', 0x1C: 'equal', 0x1E: 'BackSpace',
          0x26: 'Tab', 0x31: 'bracketleft', 0x32: 'bracketright', 0x33: 'backslash',
          0x34: 'Delete', 0x45: 'semicolon', 0x46: 'apostrophe', 0x47: 'Return',
          0x55: 'comma', 0x56: 'period', 0x57: 'slash', 0x5F: 'space'}
for i, d in enumerate('1234567890'):
    KEYSYM[0x11 + i] = d
for ch, kn in {'a': 0x3C, 'b': 0x52, 'c': 0x50, 'd': 0x3E, 'e': 0x29, 'f': 0x3F, 'g': 0x40,
               'h': 0x41, 'i': 0x2E, 'j': 0x42, 'k': 0x43, 'l': 0x44, 'm': 0x54, 'n': 0x53,
               'o': 0x2F, 'p': 0x30, 'q': 0x27, 'r': 0x2A, 's': 0x3D, 't': 0x2B, 'u': 0x2D,
               'v': 0x51, 'w': 0x28, 'x': 0x4F, 'y': 0x2C, 'z': 0x4E}.items():
    KEYSYM[kn] = ch

def rom_keymap():
    s = open(SRC).read()
    body = s[s.index('r2_keymap[] = {'):]
    body = body[:body.index('};')]
    m = {}
    for kn, lo, hi in re.findall(r"\{ *(0x[0-9A-Fa-f]+|\d+),('(?:\\.|[^'])'|\d+),('(?:\\.|[^'])'|\d+)\}", body):
        def val(t):
            if t.startswith("'"):
                t = t[1:-1]
                return ord(bytes(t, 'ascii').decode('unicode_escape'))
            return int(t)
        kn = int(kn, 0)
        for shift, ch in ((False, val(lo)), (True, val(hi))):
            m.setdefault(chr(ch), (kn, shift))
    return m
CHARKEY = rom_keymap()

class Hang(Exception):
    pass

class Session:
    def __init__(self, cfg='a3000_1m', disc=None, tag=None, display=None, extra_env=None, rom=None,
                 others=(), cmos=PROMPT, area='1280x1024', cards={}, hostfs=False):
        self.area = area            # a window takes at most 4/5 of it
        self.cfg, self.rom, self.disc, self.others = cfg, rom or ROM, disc, others
        self.cmos, self.cards, self.hostfs = cmos, cards, hostfs
        self.tag = tag or cfg
        self.display = display = display or os.environ.get('CAMP_DISPLAY', ':97')
        self.env = dict(os.environ, DISPLAY=display, SDL_AUDIODRIVER='dummy', ARC_TRACE='1')
        if extra_env:
            self.env.update(extra_env)
        self.log = f'{OUT}/{self.tag}.log'
        self.n = 0
        self.typed_unmapped = set()

    # -- process control --
    def boot(self, wait=15):
        for f in os.listdir(f'{ARC}/roms/riscos200'):
            if f != 'roms.txt':
                os.remove(f'{ARC}/roms/riscos200/{f}')
        shutil.copy(self.rom, f'{ARC}/roms/riscos200/rom')
        cfgname = write_cfg(self.cfg, self.disc, self.others, self.cards, self.hostfs)
        write_cmos(cfgname, self.cmos)
        self.xvfb = subprocess.Popen(['Xvfb', self.display, '-screen', '0', self.area + 'x24'],
                                     stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        time.sleep(1)
        self.logf = open(self.log, 'w')
        self.arc = subprocess.Popen(['./arculator', cfgname], cwd=ARC, env=self.env,
                                    stdout=subprocess.DEVNULL, stderr=self.logf)
        t0 = time.time()
        self.win = None
        while time.time() - t0 < 10 and not self.win:
            time.sleep(0.5)
            r = subprocess.run(['xdotool', 'search', '--name', 'Arculator v2'], env=self.env,
                               capture_output=True, text=True)
            if r.stdout.strip():
                self.win = r.stdout.split()[0]
        time.sleep(max(0, wait - (time.time() - t0)))
        if self.win:
            subprocess.run(['xdotool', 'windowfocus', '--sync', self.win], env=self.env)
        return self.snap('boot')

    def close(self):
        try:
            self.arc.kill(); self.arc.wait(5)
        except Exception:
            pass
        self.xvfb.terminate()
        try:
            self.xvfb.wait(5)
        except Exception:
            self.xvfb.kill()
        self.logf.close()

    def alive(self):
        return self.arc.poll() is None

    # -- screen --
    def snap(self, name=None):
        self.n += 1
        png = f'{OUT}/{self.tag}-{self.n:03d}{"-" + name if name else ""}.png'
        if not self.win:
            return None, []
        subprocess.run(['import', '-window', self.win, png], env=self.env,
                       stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        try:
            return png, screen_text(png)
        except Exception:
            return png, []

    def settle(self, timeout=8.0, quiet=1.2):
        """Wait until the screen stops changing; return (png, rows, settled)."""
        last, t0, t_change = None, time.time(), time.time()
        while time.time() - t0 < timeout:
            png, rows = self.snap()
            if rows != last:
                last, t_change = rows, time.time()
            elif time.time() - t_change >= quiet:
                return png, rows, True
            time.sleep(0.3)
        return png, last, False

    # -- keyboard --
    def _x(self, *args):
        subprocess.run(['xdotool', *args], env=self.env)

    def tap(self, keysym, hold=0.07):
        self._x('keydown', keysym); time.sleep(hold); self._x('keyup', keysym); time.sleep(0.06)

    def combo(self, mod, keysym):
        self._x('keydown', mod); time.sleep(0.06)
        self.tap(keysym)
        self._x('keyup', mod); time.sleep(0.06)

    def alt(self, keys):
        """With Alt held: the number of a character on the keypad, or a key,
        with S- before it for Shift."""
        self._x('keydown', 'Alt_L'); time.sleep(0.06)
        if keys.isdigit() and len(keys) > 1:
            for d in keys:                      # X key codes, for its Num Lock
                self.tap(str({'0': 90, '1': 87, '2': 88, '3': 89, '4': 83, '5': 84,
                              '6': 85, '7': 79, '8': 80, '9': 81}[d]))
        elif keys.startswith('S-'):
            self.combo('Shift_L', KEYSYM[CHARKEY[keys[2:]][0]])
        else:
            self.tap(KEYSYM[CHARKEY[keys][0]])
        self._x('keyup', 'Alt_L'); time.sleep(0.06)

    def type(self, text):
        for ch in text:
            if ch not in CHARKEY or CHARKEY[ch][0] not in KEYSYM:
                self.typed_unmapped.add(ch)
                continue
            kn, shift = CHARKEY[ch]
            if shift:
                self.combo('Shift_L', KEYSYM[kn])
            else:
                self.tap(KEYSYM[kn])

    def run(self, cmd, timeout=8.0):
        """Type a command + Return; return (output_rows, settled, png)."""
        before = self.snap()[1]
        self.type(cmd)
        self.tap('Return')
        png, rows, ok = self.settle(timeout)
        return rows or [], ok, png

    # -- log --
    def log_lines(self, prefix):
        self.logf.flush()
        return [l.rstrip('\n') for l in open(self.log, errors='replace') if l.startswith(prefix)]

def output_after(rows, cmd):
    """Lines printed after the last '* <cmd>' line, up to the next prompt."""
    idx = None
    for i, r in enumerate(rows):
        if r.startswith('*') and r[1:].strip() == cmd.strip():
            idx = i
    if idx is None:
        return None
    out = []
    for r in rows[idx + 1:]:
        if r.startswith('*') and r[1:].strip() == '':
            break
        out.append(r)
    return out
