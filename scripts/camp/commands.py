#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Type RISC OS 2 star commands at the prompt and record what happens."""
import json, sys, camp

GROUPS = {
 'kernel': ['help', 'help modules', 'help commands', 'help set', 'modules', 'romodules',
            'show', 'set Test$Var hello', 'show Test$Var', 'echo <Test$Var>', 'unset Test$Var',
            'show Test$Var', 'setmacro M$X <Test$Var>!', 'seteval N 6*7', 'show N',
            'eval 6*7', 'echo plain text', 'error 42 custom error', 'fx 0', 'fx 200,0,0',
            'key 1 hello', 'show Key$1', 'time', 'status', 'configure', 'configure mode 12',
            'tv', 'shadow', 'gos', 'quit', 'ignore', 'opt 1,2', 'rmensure UtilityModule 0.00',
            'rmensure NoSuchModule 1.00', 'rmkill NoSuchModule', 'rmtidy', 'rmclear',
            'rmreinit FileSwitch', 'spool', 'if 1=1 then echo yes else echo no',
            'if 1=2 then echo yes else echo no'],
 'filing':  ['cat', 'ex', 'info $', 'fileinfo $', 'dir', 'dir $', 'up', 'back', 'lib $',
            'cdir NewDir', 'access $ wr', 'save File 8000 +100', 'load File', 'type !Boot',
            'list !Boot', 'dump !Boot', 'print !Boot', 'copy A B', 'rename A B', 'delete A',
            'wipe A', 'remove A', 'create Big 1000', 'settype File Text', 'stamp File',
            'count $', 'enumdir $ out', 'free', 'map', 'mount', 'dismount', 'drive 0',
            'compact', 'defect 0 0', 'adfs', 'resources', 'mounts', 'ram', 'net', 'urd', 'nodir',
            'run Nothing', 'exec Nothing', 'Nothing'],
 'apps':    ['basic', 'wimpslot 100k', 'wimpmode 12', 'wimppalette x',
            'fontcat', 'fontlist', 'audio on', 'speaker on', 'stereo 1 0', 'voices',
            'tuning 0', 'volume 127', 'channelvoice 1 1', 'pointer', 'palette',
            'desktop'],  # last: it switches the prompt to Desk>
}

def run(group):
    s = camp.Session('a3000_1m', tag='cmd-' + group)
    res = []
    try:
        s.boot(wait=18)
        for c in GROUPS[group]:
            if not s.alive():
                res.append(dict(cmd=c, out=None, note='emulator gone')); continue
            rows, ok, png = s.run(c, timeout=6)
            out = camp.output_after(rows, c)
            res.append(dict(cmd=c, out=out, settled=ok, png=png,
                            prompt_back=bool(rows) and rows[-1].strip() == '*'))
            print(json.dumps(res[-1]), flush=True)
    finally:
        s.close()
    camp.save('cmd-' + group, res)

if __name__ == '__main__':
    for g in sys.argv[1:] or list(GROUPS):
        run(g)
