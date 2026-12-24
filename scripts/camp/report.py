#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Turn the boot-camp JSON results into a findings report.

Each check is tied to a numbered finding from the December 2026 boot camp
write-up.  PASS means the failing behaviour is no longer seen; FAIL means it
still is; SKIP means the test that feeds the check was not run; MANUAL means
the harness cannot judge it (read the source or the PNGs).  The checks look
for the specific broken behaviour, so when output becomes real RISC OS output
some may need updating: the evidence column shows what was seen.
Writes camp-out/report.md and prints it; exit status 1 if any check FAILs.
"""
import json, os, sys, camp

def load(name):
    p = f'{camp.OUT}/{name}.json'
    return json.load(open(p)) if os.path.exists(p) else None

matrix, keys, vdu, disc, robust, programs = (
    load(n) for n in ('matrix', 'keys', 'vdu', 'disc', 'robust', 'programs'))
cmds = {}
for g in ('kernel', 'filing', 'apps'):
    for r in load('cmd-' + g) or []:
        cmds[r['cmd']] = r

def out(cmd):
    r = cmds.get(cmd)
    return None if r is None else (r['out'] or [])

def unknown(o):
    return o is not None and any('Unknown command' in l for l in o)

def short(v, n=90):
    s = v if isinstance(v, str) else json.dumps(v)
    return s if len(s) <= n else s[:n - 1] + '…'

checks = []
def check(n, what, need, fn):
    """need: the result set(s) the check reads; fn returns (passed, evidence)."""
    if any(x is None or x == {} for x in need):
        checks.append((n, what, 'SKIP', 'test not run')); return
    try:
        ok, ev = fn()
    except Exception as e:
        ok, ev = False, f'check error: {e!r}'
    checks.append((n, what, 'PASS' if ok else 'FAIL', short(ev)))

def manual(n, what, ev):
    checks.append((n, what, 'MANUAL', ev))

# 1 floppy written at boot
check(1, 'Booting with a disc in drive 0 leaves the disc unchanged', [disc],
      lambda: (not disc['boot_only']['changed'],
               disc['boot_only']['after']['names']['$']))
# 2/3 programs and SWI decoding
check(3, 'Running a program by name prints its message', [cmds, disc],
      lambda: (lambda o: (any('Hello from a program' in l for l in o), o))(
          next((r['out'] or [] for r in disc['s1'] if r['cmd'] == 'Hello'), [])))
check(3, '*Run Hello prints its message', [disc],
      lambda: (lambda o: (any('Hello from a program' in l for l in o), o))(
          next((r['out'] or [] for r in disc['s1'] if r['cmd'] == 'run Hello'), [])))
check(2, 'SWIs decoded from the instruction (Hello uses OS_Write0/NewLine/WriteC/Exit)', [disc],
      lambda: (lambda o: (any('Hello from a program' in l for l in o), o))(
          next((r['out'] or [] for r in disc['s1'] if r['cmd'] == 'Hello'), [])))
# 4 mode changes
check(4, 'After mode changes and a return to mode 0, *Help output is readable', [vdu],
      lambda: ('HELP' in ' '.join(vdu['back_to_mode0']['tail']), vdu['back_to_mode0']['tail']))
manual(4, 'Modes 1-15 show readable text in the right colours', 'look at camp-out/vdu-*.png')
manual(5, 'SWIs on their RISC OS numbers (OS_FSControl &29, OS_ReadUnsigned &21, ...)', 'source: the OS_* enum in rom/mksynthrom.c; SwiTest covers &10, &11, &21')
manual(6, 'OS_ReadLine and OS_Control present', 'source (OS_GetEnv and X SWIs: see programs.py)')
check(7, 'OS_WriteS and OS_Write0 behave differently (SwiTest)', [programs],
      lambda: (lambda r: (r['ok'], r['out']))(next(r for r in programs if r['cmd'].startswith('SwiTest'))))
# 8 filing listings
check(8, '*Cat lists the disc (ReadMe, Docs, Hello)', [disc],
      lambda: (lambda o: (any('ReadMe' in l for l in o) and not any('MESSAGES' in l for l in o), o))(
          disc['s1'][0]['out'] or []))
check(8, '*Ex, *Map, *Free do not just echo their names', [cmds],
      lambda: ((not any(l.strip() in ('ex', 'map', 'free') for c in ('ex', 'map', 'free') for l in out(c) or [])),
               {c: out(c) for c in ('ex', 'map', 'free')}))
# 9/10 directory integrity
check(9, 'Directories on the disc stay in alphabetical order', [disc],
      lambda: (lambda u: (not u, u))(
          {k: disc[k]['unsorted'] if k != 'boot_only' else disc[k]['after']['unsorted']
           for k in ('boot_only', 'after_s2') if (disc[k] if k != 'boot_only' else disc[k]['after'])['unsorted']}))
check(10, '*Remove Data (first entry) leaves the rest of $ visible (Docs, Hello)', [disc],
      lambda: (lambda n: ('Docs' in n and 'Hello' in n, n))(disc['after_s1']['names'].get('$', [])))
check(10, 'Guard: no sectors lost or double-allocated (disc after the second boot)', [disc],
      lambda: (disc['after_s2']['lost'] == 0 and disc['after_s2']['overlap'] == 0,
               {k: disc['after_s2'][k] for k in ('free', 'used', 'lost', 'overlap')}))
manual(11, 'ADFS D/E floppies, hard disc, RAMFS, NetFS', 'not tested: the harness only builds ADFS L images')
# 12 command coverage
check(12, 'No command line answers Unknown command', [cmds],
      lambda: (lambda u: (not u, f'{len(u)}/{len(cmds)} unknown or no prompt: ' + ', '.join(u)))(
          [c for c in cmds if unknown(out(c)) or out(c) is None and c != 'desktop']))
# 13/14 line editing
check(13, 'Backspace removes the character from the line (helpx<BS> runs *Help)', [keys],
      lambda: ('Unknown command' not in keys['backspace'][-2:], keys['backspace']))
check(13, 'Delete removes the character from the line', [keys],
      lambda: ('Unknown command' not in keys['delete'][-2:], keys['delete']))
check(13, 'Ctrl-U clears the line', [keys],
      lambda: (not any('xyz' in l for l in keys['ctrl_u']), keys['ctrl_u']))
check(14, 'A 300-character line is cut to the buffer limit (at most 255 accepted)', [keys],
      lambda: (lambda n: (n <= 255, f'{n} characters accepted'))(
          sum(l.count('a') for l in keys['long_line']['rows'] if set(l.lstrip('* ')) <= {'a'})))
# 15 interrupts
check(15, 'Keys typed while a command runs are kept (30 x help typed ahead)', [robust],
      lambda: (not any(l.startswith('* ') and l[2:] != 'help' and 'help'.endswith(l[2:])
                       for l in robust['30_back_to_back']['tail']), robust['30_back_to_back']['tail']))
check(15, 'Holding a key auto-repeats', [keys],
      lambda: (any('aaaa' in l for l in keys['autorepeat']), keys['autorepeat']))
# 16 CMOS / monitor
check(16, 'Mono monitor configuration shows a usable prompt', [matrix],
      lambda: (lambda r: (bool(r.get('help')) and 'HELP' in r['help'], r.get('help')))(
          matrix.get('a440_4m_mono', {})))
manual(16, 'Clock read from the real-time clock, not fixed at 1 Jan 2026', 'type *Time once it exists')
# 17 big pieces
check(17, '*BASIC starts BASIC', [cmds],
      lambda: (not unknown(out('basic')) and out('basic') is not None, out('basic')))
# 18 break
check(18, 'Ctrl-Break resets the machine (screen cleared, banner shown)', [robust],
      lambda: (not any(l.startswith('* ') for l in robust['ctrl_break']['rows']), robust['ctrl_break']['rows']))
# 19-22 command details
check(19, '*Error 42 custom error prints the message', [cmds],
      lambda: (any('custom error' in l for l in out('error 42 custom error') or []), out('error 42 custom error')))
check(20, '*Help <keyword> differs from plain *Help', [cmds],
      lambda: (out('help modules') != out('help'), out('help modules')))
check(20, '*FX 0 prints the OS version', [cmds],
      lambda: (bool(out('fx 0')), out('fx 0')))
check(21, 'F1 runs the string set with *Key 1', [keys],
      lambda: ('HELP' in keys['f1_key'] or 'Help' in ' '.join(keys['f1_key']), keys['f1_key']))
check(21, 'Left-arrow editing puts X in the line (abc, left, left, X)', [keys],
      lambda: (any('aXbc' in l for l in keys['cursor_left']), keys['cursor_left']))
check(22, '*Desktop does not print a stub banner or a Desk> prompt', [cmds],
      lambda: (lambda o: (not any('stub' in l.lower() or l.startswith('Desk>') for l in o), o))(
          out('desktop') or []))
check(23, 'Start-up screen is not the ROM200 M3 banner', [matrix],
      lambda: (lambda b: (not any('ROM200' in l for l in b), b))(
          matrix.get('a3000_1m', {}).get('boot', [])))
manual(24, 'docs/status.md and docs/rom200-gap-backlog.md match the results', 'read them')

# hardware matrix summary (not a finding, but the baseline)
hw = None
if matrix:
    good = [n for n, r in matrix.items() if r.get('help') and 'HELP' in r['help']]
    hw = f'{len(good)}/{len(matrix)} configurations boot and run *Help; failing: ' + \
         (', '.join(sorted(set(matrix) - set(good))) or 'none')

lines = ['# synthrom200 boot camp report', '']
if hw:
    lines += ['Hardware matrix: ' + hw, '']
counts = {k: sum(1 for c in checks if c[2] == k) for k in ('PASS', 'FAIL', 'SKIP', 'MANUAL')}
lines += [' · '.join(f'{v} {k}' for k, v in counts.items()), '',
          '| # | Check | Result | Evidence |', '|---|---|---|---|']
for n, what, res, ev in sorted(checks, key=lambda c: c[0]):
    lines.append(f'| {n} | {what} | {res} | {ev.replace("|", "/")} |')
text = '\n'.join(lines) + '\n'
open(f'{camp.OUT}/report.md', 'w').write(text)
print(text)
sys.exit(1 if counts['FAIL'] else 0)
