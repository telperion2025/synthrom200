#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""The virtual Econet of econet/: the card alone, two emulated machines with a
server, typed commands and the network's icon.  About a minute.

    python3 scripts/camp/network.py

It needs what scripts/arculator-test.sh makes, and the ports of the stations
254, 235 and 21 to 25 (econet/README.md).
"""
import glob, os, re, shutil, subprocess, sys, tempfile, threading, time, traceback
import camp
from PIL import Image

ROOT, TESTS = camp.ROOT, os.path.dirname(os.path.abspath(__file__))
results = []

def check(what, ok, seen=''):
    results.append(dict(cmd=what, ok=bool(ok), out=str(seen)))
    print(f'{"PASS" if ok else "FAIL"}  {what}{"" if ok else ": " + str(seen)}', flush=True)

def machine(cfg, tag, station, display):
    s = camp.Session(cfg, tag=tag, cards={0: ('econet', {'station': str(station)})}, display=display)
    s.boot(wait=8)
    end = time.time() + 30                      # keys typed before the prompt can be lost
    while [r.rstrip() for r in s.snap()[1]][-1:] != ['*']:
        if time.time() > end:
            s.close()
            raise RuntimeError(f'{tag}: no prompt after the start')
        time.sleep(0.5)
    return s

def command(s, line, limit=20, until=lambda rows: rows[-1] == '*'):
    """Types it and gives what it says"""
    s.type(line)
    s.tap('Return')
    end = time.time() + limit
    while True:
        time.sleep(0.25)
        rows = [r.rstrip() for r in s.snap()[1]]
        if rows and until(rows) or time.time() > end:
            return camp.output_after(rows, line) or []

# ---- the card, without an emulator ----

def card(folder):
    program = f'{folder}/cardtest'
    subprocess.run([os.environ.get('CC', 'cc'), '-O1', '-Wall', '-Wextra', f'-I{camp.ARC}/src', '-o', program,
                    f'{ROOT}/econet/cardtest.c', '-ldl'], check=True)
    r = subprocess.run([program, os.path.abspath(glob.glob(f'{camp.ARC}/podules/econet/econet.*')[0]), 'server'],
                       capture_output=True, text=True, timeout=60)
    check('the card', r.returncode == 0, r.stdout[-600:] + r.stderr)

# ---- two machines: fs/NetTest.c ----

def two():
    a, b = machine('a3000_2m', 'net-a', 21, ':71'), machine('a3000_4m', 'net-b', 22, ':72')
    try:
        for s in (a, b):
            command(s, 'i am test')
            command(s, 'dir Tests')
        command(b, 'NetTest wait', until=lambda rows: rows[-1] == 'Waiting')
        out = command(a, 'NetTest 22', 60)
        check('NetTest: calls, packets, events, files, printing', out[-1:] == ['Network: 190 right, 0 wrong'], out)
        out = command(b, '')
        rows = [r.rstrip() for r in b.snap()[1]]
        check('NetTest: the other machine', 'user call: yes, packet: yes, sent: yes, system call: yes' in rows
              and 'Written by the other: hey' in rows, rows)
        notify(a, b)
    finally:
        a.close()
        b.close()

def printed(prints):
    jobs = sorted(open(f, 'rb').read() for f in glob.glob(f'{prints}/*.txt'))
    check('what was printed', len(jobs) == 3 and b'Net\n' * 75 + b'The end' in jobs
          and sorted(map(len, jobs))[-2:] == [307, 3000], [len(p) for p in jobs])

# ---- commands ----

DATE = r'\d\d:\d\d:\d\d \d\d-[A-Z][a-z]{2}-\d{4}'
TOP = ['Dir. Net::Host.$  Option 00 (Off)', 'CSD  Net::Host.$', 'Lib. Net::Host.Library', 'URD  Net::Host.$']
COMMANDS = [
    ('station', ['Station 23']),
    ('fs', ['    254']),
    ('cat net:', ['Not logged on']),
    ('listfs', ['    254 :0 Host']),
    ('i am sam wrong', ['Incorrect password']),
    ('i am :Host sam pw', []),
    ('fs', ['    254 "Host"']),
    ('cat', TOP + ['A_long_n~1  DWR/r   Caf\xe9        WR/r    Library     DWR/r   pic/jpeg    WR/r',
                   'Tests       DWR/r   Text        WR/r']),
    ('type Text', ['From this computer']),
    ('info pic/jpeg', ['pic/jpeg    WR/r    Data     ' + DATE + r'        3 bytes']),
    ('cdir Work', []),
    ('dir Work', []),
    ('save Big 3800000 +12345', []),
    ('info Big', ['Big         WR/r    03800000 03800000    74565 bytes']),
    ('access Big LWR/r', []),
    ('delete Big', ['File is locked']),
    ('access Big WR/r', []),
    ('copy Big Big2 ~CV', ['File Big copied as Big2, 74565 bytes', '1 file copied, total 74565 bytes']),
    ('rename Big2 @.Moved', []),
    ('settype Moved Text', []),
    ('ex ^.Work', ['Dir. Net::Host.Work  Option 00 (Off)', 'CSD  Net::Host.Work'] + TOP[2:]
     + ['Big         WR/r    03800000 03800000    74565 bytes', 'Moved       WR/r    Text     ' + DATE + '    74565 bytes']),
    ('dir ^', []),
    ('info W*.B*', ['Big         WR/r    03800000 03800000    74565 bytes']),
    ('delete Work', ['Directory not empty']),
    ('wipe Work.M* ~C~V', []),
    ('spool Out', []),
    ('echo kept', ['kept']),
    ('spool', []),
    ('type net#254:Out', [r'\* echo kept', 'kept', r'\* spool']),
    ('free', [r'Disc name       Drive    Bytes free    Bytes used', r'Host                0 [ \d]{27}', r'User free space  [ \d]{18}']),
    ('bye', []),
    ('cat', ['Not logged on']),
]
SETTINGS = [
    ('i am 254 kim', []),
    ('pass "" new', []),
    ('sdisc Other', ['Disc not found']),
    ('setps 235', []),
    ('ps 77', ['Station not present']),
    ('configure fs 1.17', []),
    ('status fs', [r'FS +1\.0?17']),
    ('configure lib 1', []),
    ('status lib', ['Lib +1']),
    ('bye', []),
    ('i am 254 kim old', ['Incorrect password']),
    ('i am 77 kim', ['Station not present']),
    ('i am 254 kim new', []),
    ('show PrinterType$4', ['PrinterType$4 : NetPrint:']),
    ('fx 5 4', []),
    ('echo |BPrinted with VDU 2|M|C', ['Printed with VDU 2']),
    ('fx 5 0', []),
    (None, []),                                 # a soft reset
    ('configure fs 254', []),
    ('fs 0.254', []),
    ('cat net:', ['Not logged on']),
    ('i am kim new', []),
    ('type Text', ['From this computer']),
]
def same(got, want):
    return len(got) == len(want) and all(g == w or re.fullmatch(w, g) for g, w in zip(got, want))

def typed(cfg, tag, station, display, lines):
    s = machine(cfg, tag, station, display)
    try:
        for line, want in lines:
            if not line:
                s._x('keydown', 'Shift_L'); time.sleep(0.1)
                s._x('keydown', 'Pause'); time.sleep(0.3); s._x('keyup', 'Pause')
                time.sleep(8)
                s._x('keyup', 'Shift_L')
                continue
            got = [r for r in command(s, line) if r]
            check('*' + line, same(got, want), got)
    finally:
        s.close()

def commands(share):
    typed('a3000_1m', 'net-commands', 23, ':73', COMMANDS)
    with open(camp.ROM, 'rb') as f:
        rom = f.read(0x12345)
    files = glob.glob(f'{share}/Work/*')
    check('the file on this computer', [os.path.basename(f) for f in files] == ['Big,03800000-03800000']
          and open(files[0], 'rb').read() == rom, files)

# ---- the desktop ----

class Desk:
    """The desktop with a mouse: places are in pixels of the picture."""
    POINTER = (0, 255, 255)

    def __init__(self, s):
        self.s = s
        s.type('desktop')
        s.tap('Return')
        time.sleep(4)
        s._x('mousemove', '--window', s.win, '300', '300')
        s._x('click', '1')                      # Arculator takes the mouse
        time.sleep(0.5)
        im = self.picture()
        self.at = next((x, y) for y in range(im.height) for x in range(im.width) if im.getpixel((x, y)) == self.POINTER)

    def picture(self, name=None):
        return Image.open(self.s.snap(name)[0]).convert('RGB')

    def click(self, x, y, button=1, wait=1.0):
        while self.at != (x, y):
            d = [max(-12, min(12, b - a)) for a, b in zip(self.at, (x, y))]
            self.s._x('mousemove_relative', '--', *map(str, d))
            self.at = self.at[0] + d[0], self.at[1] + d[1]
            time.sleep(0.015)
        time.sleep(0.2)
        self.s._x('mousedown', str(button))
        time.sleep(0.08)
        self.s._x('mouseup', str(button))
        time.sleep(wait)

    def reads(self, text, name=None):
        """Is the text somewhere, in black?"""
        im = self.picture(name).convert('L')
        rows = [''.join('.#'[v < 60] for v in im.crop((0, y, im.width, y + 1)).tobytes()) for y in range(im.height)]
        shape = {ch: cell for cell, ch in camp.FONTMAP.items()}
        want = [''.join(shape[ch][line] for ch in text) for line in range(8)]
        for y in range(im.height - 15):
            x = rows[y].find(want[0])
            while x >= 0:
                if all(rows[y + 2 * i].startswith(w, x) for i, w in enumerate(want)):
                    return True
                x = rows[y].find(want[0], x + 1)
        return False

    def lit(self, box, colour):
        im = self.picture().crop(box).tobytes()
        return sum(im[i:i + 3] == bytes(colour) for i in range(0, len(im), 3))

BACK, WINDOW, FOLDER, YELLOW = (85, 85, 85), (212, 212, 212), (233, 233, 170), (233, 233, 170)
ICON, INSIDE = (74, 475), (40, 60, 420, 230)
def item(n):                                    # of the menu
    return 66, 326 + 22 * n

def desktop():
    s = machine('a3000_2m', 'net-desktop', 24, ':74')
    try:
        d = Desk(s)
        check("the network's icon", d.lit((58, 448, 90, 483), (170, 170, 170)) < 900, 'nothing is there')
        d.click(*ICON)
        check('the box to log on', d.lit((40, 290, 330, 440), WINDOW) > 5000, 'nothing is there')
        s.type('sam')
        s.tap('Return')
        s.type('pw')
        s.tap('Return')
        time.sleep(2.5)
        d.picture('files')
        check("the server's files", d.lit(INSIDE, FOLDER) > 300, 'no folders')
        d.click(*ICON, button=2)
        d.click(*item(1), wait=2.5)             # FS list
        check('the list of servers', d.lit((200, 195, 490, 260), WINDOW) > 5000, 'nothing is there')
        d.click(*ICON, button=2)
        d.click(*item(5), wait=2)               # Bye
        d.picture('bye')
        check('Bye closes the window', d.lit((40, 60, 190, 190), BACK) == 150 * 130, 'something is there')
        check('the emulator goes on', s.alive())
    finally:
        s.close()

def note(s, d, station, text, name):
    """Sends it with Notify in the menu"""
    d.click(*ICON, button=2)
    d.click(*item(3))
    check(f'{name}: the box of Notify', d.reads('Station') and d.reads('Message'), 'nothing is there')
    s.type(station)
    s.tap('Return')
    s.type(text)
    d.picture(f'{name}-box')
    s.tap('Return')
    time.sleep(4)

def notify(a, b):
    """Two machines with Notify: to a prompt, to the desktop and to nobody"""
    d = Desk(a)
    note(a, d, '22', 'hello there', 'notify-prompt')
    rows = [r.rstrip() for r in b.snap()[1]]
    check('Notify: at a prompt it is typed', '* -- 21: hello there --' in rows, rows)
    for _ in '-- 21: hello there --':
        b.tap('BackSpace')
    e = Desk(b)
    note(a, d, '22', 'Hello, this is a longer one: it has more than the box can show.', 'notify-desktop')
    check('Notify: in the desktop it is in a box', e.reads('Message from station 21', 'notify-arrived')
          and e.reads('Hello, this is') and e.reads('can show.') and not e.reads('--'), 'not that text')
    check('Notify: the sender has no error', not d.reads('OK'), 'a box is there')
    b.tap('Return')
    time.sleep(1)
    check('Notify: Return closes it', not e.reads('OK'), 'it is still there')
    note(b, e, '21', 'And back', 'notify-back')
    check('Notify: the other way', d.reads('Message from station 22', 'notify-answered') and d.reads('And back'),
          'not that text')
    a.tap('Return')
    time.sleep(1)
    note(a, d, '99', 'x', 'notify-nobody')
    time.sleep(4)
    check('Notify: to nobody is an error', d.reads('Station 99 not', 'notify-failed'), 'not that text')

def part(f, *args):
    """Runs it in a thread of its own, where an exception would only be printed"""
    try:
        f(*args)
    except Exception as e:
        traceback.print_exc()
        check(f'the part {f.__name__}{args[1:2]} came to its end', False, repr(e))

def main():
    subprocess.run(['sh', f'{ROOT}/scripts/econet-card.sh', camp.ARC], check=True)
    with tempfile.TemporaryDirectory() as folder:
        share, prints = f'{folder}/share', f'{folder}/prints'
        for name in ('Library', 'Tests', 'A long name of a folder'):
            os.makedirs(f'{share}/{name}')
        for name, text in {'Caf\xe9': 'x', 'Text': 'From this computer\n', 'pic.jpeg': 'abc'}.items():
            with open(f'{share}/{name}', 'w') as f:
                f.write(text)
        shutil.copy(f'{TESTS}/fs/bin/NetTest,ff8', f'{share}/Library')
        with open(f'{camp.OUT}/net-server.log', 'w') as log:
            server = subprocess.Popen([sys.executable, f'{ROOT}/econet/server.py', share, '--prints', prints,
                                       '--user', 'sam:pw', '--user', 'test', '--user', 'kim'], stdout=log, stderr=log)
        try:
            time.sleep(1)
            card(folder)
            parts = [threading.Thread(target=part, args=(f, *a)) for f, a in
                     ((desktop, ()), (commands, (share,)),
                     (typed, ('a3000_4m_arm3', 'net-settings', 25, ':75', SETTINGS)), (two, ()))]
            for t in parts:
                t.start()
                time.sleep(2)                   # they share the folder with the ROM
            for t in parts:
                t.join()
            printed(prints)
            check('the server goes on', server.poll() is None)
        finally:
            server.kill()
            server.wait()
    camp.save('network', results)
    failed = not results or any(not r['ok'] for r in results)
    print('NETWORK:', 'FAIL' if failed else 'PASS')
    return 1 if failed else 0

if __name__ == '__main__':
    sys.exit(main())
