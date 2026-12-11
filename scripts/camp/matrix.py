#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Hardware matrix: boot every machine configuration in camp.CFG and run *HELP."""
import json, sys, camp

def run(names):
    res = {}
    for name in names:
        s = camp.Session(name, tag='hw-' + name)
        try:
            png, rows = s.boot(wait=20)
            boot_rows = rows
            lit = camp.lit_pixels(png) if png else 0
            help_rows, ok, _ = s.run('help') if s.alive() else ([], False, None)
            out = camp.output_after(help_rows, 'help')
            pcs = [l.split()[2] for l in s.log_lines('trace')][-3:]
            res[name] = dict(alive=s.alive(), boot=boot_rows, lit=lit, help=out,
                             settled=ok, pcs=pcs, win=bool(s.win))
        finally:
            s.close()
        print(name, json.dumps(res[name]), flush=True)
    return res

if __name__ == '__main__':
    names = sys.argv[1:] or list(camp.CFG)
    camp.save('matrix', run(names))
