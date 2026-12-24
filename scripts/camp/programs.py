#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Run programs from an ADFS floppy and check the SWI interface they use.

Unlike the other boot-camp tests this one must pass: CI runs it.  Every
program (see progs.py) calls SWIs the way real RISC OS software does.  That
disc must be byte-for-byte unchanged at the end, so it also proves that
booting and running programs never writes to the disc.  A second session
gives *Rename, *CDir and *Remove names with paths and checks its disc.
Exit status 1 if any check fails.  Needs Arculator built by
scripts/arculator-test.sh.
"""
import sys, camp, mkadfs, progs

DISC, PDISC = f'{camp.OUT}/programs.adl', f'{camp.OUT}/paths.adl'
HELLO = ['Hello from a program', '*']
# command, expected output lines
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
    ('Fault', ['Abort on data transfer at &00008004']),
    ('Undef', ['Undefined instruction at &00008000']),
    ('help', ['RESOURCES', 'MOUNTS', 'CAT', 'HELP']),   # the prompt still works
]

# These change the disc.  *Rename and *Remove with a path used to write the
# wrong directory over the current one.
PATH_CHECKS = [
    ('rename Docs.Note Docs.Memo', []),
    ('rename Docs.Memo Memo', ['Bad rename']),          # another directory
    ('rename ReadMe Hello', ['Bad rename']),            # in use
    ('cdir Docs.Sub', []),
    ('cdir Docs.Sub.Deeper', []),
    ('cdir ReadMe.Sub', []),                            # not a directory
    ('remove Docs.Sub.Deeper', []),
    ('rename ReadMe About', []),
    ('remove Data', []),
    ('Hello', HELLO),
]
PATH_NAMES = {'$': ['About', 'Docs', 'Hello', 'Untyped'], '$.Docs': ['Memo', 'Sub'], '$.Docs.Sub': []}

def output(rows, cmd):
    """Everything between '* cmd' and the final prompt line.  (camp.output_after
    stops at a line holding only '*', which Hello prints itself.)"""
    at = max((i for i, r in enumerate(rows) if r == '* ' + cmd), default=None)
    if at is None or rows[-1] != '*':
        return None
    return [r for r in rows[at + 1:-1] if r]

def session(disc, tag, checks):
    s, res = camp.Session('a3000_1m', disc=disc, tag=tag), []
    try:
        s.boot(wait=18)
        for cmd, want in checks:
            rows, _, _ = s.run(cmd)
            got = output(rows, cmd)
            ok = got == want
            res.append(dict(cmd=cmd, ok=ok, out=got))
            print(f'{"PASS" if ok else "FAIL"}  {cmd}: {got if got is not None else rows}', flush=True)
    finally:
        s.close()
    return res

def main():
    mkadfs.build(DISC, progs.build())
    before = open(DISC, 'rb').read()
    res = session(DISC, 'programs', CHECKS)
    res.append(dict(cmd='disc unchanged after boot and programs', ok=open(DISC, 'rb').read() == before))
    print(f'{"PASS" if res[-1]["ok"] else "FAIL"}  {res[-1]["cmd"]}')

    mkadfs.build(PDISC)
    res += session(PDISC, 'paths', PATH_CHECKS)
    d = mkadfs.check_disc(PDISC)
    ok = d['names'] == PATH_NAMES and not d['unsorted'] and d['overlap'] == 0 and d['lost'] == 0
    res.append(dict(cmd='directories and free space after commands with paths', ok=ok, out=d))
    print(f'{"PASS" if ok else "FAIL"}  {res[-1]["cmd"]}: {d}')

    failed = any(not r['ok'] for r in res)
    camp.save('programs', res)
    print('PROGRAMS:', 'FAIL' if failed else 'PASS')
    return 1 if failed else 0

if __name__ == '__main__':
    sys.exit(main())
