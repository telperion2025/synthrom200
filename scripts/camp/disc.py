#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Filing-system tests with a freshly built ADFS L disc in drive 0.

1. boot only, no commands: the disc must not change;
2. a session of filing commands;
3. a second boot to see what persisted.
After each session the image is checked for directory order and free space.
"""
import json, os, shutil, hashlib, camp, mkadfs

DISC = f'{camp.OUT}/camp-disc.adl'
md5 = lambda: hashlib.md5(open(DISC, 'rb').read()).hexdigest()

CMDS1 = ['cat', 'ex', 'info ReadMe', 'dir Docs', 'cat', 'dir $', 'cat Docs', 'type ReadMe',
         'load Data', 'Hello', 'run Hello', '/Hello', 'free', 'map', 'cdir NewDir', 'cat',
         'rename ReadMe Renamed', 'cat', 'remove Data', 'cat', 'save Saved 8000 +100', 'cat']
CMDS2 = ['cat', 'cat Docs']

def session(tag, cmds):
    s = camp.Session('a3000_1m', disc=DISC, tag=tag)
    out = []
    try:
        s.boot(wait=18)
        for c in cmds:
            rows, ok, png = s.run(c, timeout=10)
            o = camp.output_after(rows, c)
            out.append(dict(cmd=c, out=o, settled=ok, png=png, alive=s.alive()))
            print('%-24s %s %s' % (c, '' if ok else '[NOT SETTLED]',
                                   '|'.join(o) if o is not None else '<line not found>'), flush=True)
    finally:
        s.close()
    return out

res = {}
mkadfs.build(DISC)
fresh = mkadfs.check_disc(DISC)
before = md5()
session('disc-bootonly', [])
shutil.copy(DISC, f'{camp.OUT}/disc-after-bootonly.adl')
res['boot_only'] = dict(changed=md5() != before, before=fresh, after=mkadfs.check_disc(DISC))
print('boot only changed disc:', res['boot_only']['changed'])

mkadfs.build(DISC)
res['s1'] = session('disc1', CMDS1)
shutil.copy(DISC, f'{camp.OUT}/disc-after-s1.adl')
res['after_s1'] = mkadfs.check_disc(DISC)
res['s2'] = session('disc2', CMDS2)
shutil.copy(DISC, f'{camp.OUT}/disc-after-s2.adl')
res['after_s2'] = mkadfs.check_disc(DISC)
camp.save('disc', res)
for k in ('after_s1', 'after_s2'):
    print(k, json.dumps({x: y for x, y in res[k].items() if x != 'names'}))
