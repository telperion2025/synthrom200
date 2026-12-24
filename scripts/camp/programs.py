#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Run programs from an ADFS floppy and check the SWI interface they use.

Unlike the other boot-camp tests this one must pass: CI runs it.  Every
program (see progs.py) calls SWIs the way real RISC OS software does.  The
disc must be byte-for-byte unchanged at the end, so it also proves that
booting and running programs never writes to the disc.
Exit status 1 if any check fails.  Needs Arculator built by
scripts/arculator-test.sh.
"""
import sys, camp, mkadfs, progs

DISC = f'{camp.OUT}/programs.adl'
HELLO = ['Hello from a program', '*']
# command, expected output lines (a trailing '…' matches any ending)
CHECKS = [
    ('Hello', HELLO),
    ('run Hello', HELLO),
    ('/Hello', HELLO),
    ('SwiTest one two', ['==', '== SWI tests passed SwiTest one two']),
    ('GenErr', ['Error from a program']),
    ('BadSwi', ['Unknown SWI']),
    ('Returns', ['returning']),
    ('run ReadMe', ['No run action for this file type']),
    ('run Nope', ['File not found']),
    ('Nope', ['Unknown command']),
    ('Fault', ['Abort on data transfer at …']),
    ('help', ['RESOURCES', 'MOUNTS', 'CAT', 'HELP']),   # the prompt still works
]

def output(rows, cmd):
    """Everything between '* cmd' and the final prompt line.  (camp.output_after
    stops at a line holding only '*', which Hello prints itself.)"""
    at = max((i for i, r in enumerate(rows) if r == '* ' + cmd), default=None)
    if at is None or rows[-1] != '*':
        return None
    return [r for r in rows[at + 1:-1] if r]

def matches(got, want):
    return got is not None and len(got) == len(want) and all(
        g.startswith(w[:-1]) if w.endswith('…') else g == w for g, w in zip(got, want))

def main():
    mkadfs.build(DISC, progs.build())
    before = open(DISC, 'rb').read()
    failed = 0
    s = camp.Session('a3000_1m', disc=DISC, tag='programs')
    res = []
    try:
        s.boot(wait=18)
        for cmd, want in CHECKS:
            rows, _, _ = s.run(cmd)
            got = output(rows, cmd)
            ok = matches(got, want)
            failed += not ok
            res.append(dict(cmd=cmd, ok=ok, out=got))
            print(f'{"PASS" if ok else "FAIL"}  {cmd}: {got if got is not None else rows}', flush=True)
    finally:
        s.close()
    same = open(DISC, 'rb').read() == before
    failed += not same
    print(f'{"PASS" if same else "FAIL"}  disc unchanged after boot and programs')
    camp.save('programs', res)
    print('PROGRAMS:', 'FAIL' if failed else 'PASS')
    return 1 if failed else 0

if __name__ == '__main__':
    sys.exit(main())
