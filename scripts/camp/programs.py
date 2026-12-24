#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Run programs from an ADFS floppy and check the SWI interface they use.

Unlike the other boot-camp tests this one must pass: CI runs it.  Every
program (see progs.py) calls SWIs the way real RISC OS software does.

The first session's disc must be byte-for-byte unchanged at the end, so it
also proves that booting and running programs never writes to the disc.  The
second session (4 MB) runs the calls and commands that do write, on a disc of its own,
and then checks that disc's directories and free space.
Exit status 1 if any check fails.  Needs Arculator built by
scripts/arculator-test.sh.
"""
import sys, time, camp, mkadfs, progs

DISC, WDISC = f'{camp.OUT}/programs.adl', f'{camp.OUT}/writing.adl'
HELLO = ['Hello from a program', '*']
# command (or the lines to type), expected output lines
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
    ('FileTest', ['Files passed']),
    ('VarTest', ['Variables passed']),
    (['LineTest', 'abcdefghijk'], ['Name? abcdefgh', 'Read [abcdefgh]']),
    ('CtrlTest', ['Handler passed', 'Caught error']),
    ('ExitTest', ['Exit handler passed']),
    ('MemTest', ['Memory passed']),
    ('set Who SwiTest', []),
    ('<Who> with <Who>', ['==', '== SWI tests passed SwiTest with SwiTest']),
    ('help', ['RESOURCES', 'MOUNTS', 'CAT', 'HELP']),   # the prompt still works
]

# These change the disc.  *Rename and *Remove with a path used to write the
# wrong directory over the current one.
WRITE_CHECKS = [
    ('MemTest', ['Memory passed']),
    ('WriteTest', ['Writing passed']),
    ('cdir NewDir.Sub', []),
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

def output(rows, cmd):
    """Everything between '* cmd' and the final prompt line.  (camp.output_after
    stops at a line holding only '*', which Hello prints itself.)"""
    at = max((i for i, r in enumerate(rows) if r == '* ' + cmd), default=None)
    if at is None or rows[-1] != '*':
        return None
    return [r for r in rows[at + 1:-1] if r]

def session(cfg, disc, tag, checks):
    """Runs the checks; returns the results."""
    s, res = camp.Session(cfg, disc=disc, tag=tag), []
    try:
        s.boot(wait=18)
        for cmd, want in checks:
            lines = [cmd] if isinstance(cmd, str) else cmd
            end = time.time() + 90      # a long program takes a while to load
            for line in lines:
                rows, _, _ = s.run(line)
                while (not rows or rows[-1] == '* ' + line) and time.time() < end:
                    _, rows, _ = s.settle()
            while (not rows or rows[-1] != '*') and time.time() < end:
                _, rows, _ = s.settle()
            got = output(rows or [''], lines[0])
            ok = got == want
            res.append(dict(cmd=' / '.join(lines), ok=ok, out=got))
            print(f'{"PASS" if ok else "FAIL"}  {res[-1]["cmd"]}: {got if got is not None else rows}',
                  flush=True)
    finally:
        s.close()
    return res

def main():
    mkadfs.build(DISC, progs.build())
    before = open(DISC, 'rb').read()
    res = session('a3000_1m', DISC, 'programs', CHECKS)
    res.append(dict(cmd='disc unchanged after boot and programs', ok=open(DISC, 'rb').read() == before))
    print(f'{"PASS" if res[-1]["ok"] else "FAIL"}  {res[-1]["cmd"]}')

    mkadfs.build(WDISC, progs.build())
    res += session('a3000_4m', WDISC, 'writing', WRITE_CHECKS)
    d = mkadfs.check_disc(WDISC)
    ok = (not d['unsorted'] and d['overlap'] == 0 and d['lost'] == 0 and d['names'].get('$.Docs') == ['Memo', 'Sub']
          and d['names'].get('$.NewDir') == ['Sub', 'Two'] and d['names'].get('$.Docs.Sub') == []
          and 'About' in d['names']['$'] and not {'One', 'Data', 'ReadMe'} & set(d['names']['$']))
    res.append(dict(cmd='directories and free space after writing', ok=ok, out=d))
    print(f'{"PASS" if ok else "FAIL"}  {res[-1]["cmd"]}: {d}')

    failed = any(not r['ok'] for r in res)
    camp.save('programs', res)
    print('PROGRAMS:', 'FAIL' if failed else 'PASS')
    return 1 if failed else 0

if __name__ == '__main__':
    sys.exit(main())
