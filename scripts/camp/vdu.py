#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Screen and VDU tests driven by control codes typed at the prompt."""
import json, subprocess, time, camp

s = camp.Session('a3000_1m', tag='vdu')
res = {}
def size(png):
    return subprocess.run(['identify', '-format', '%wx%h', png], capture_output=True, text=True).stdout
def ctrl(letter):
    s.combo('Control_L', letter)
try:
    s.boot(wait=18)
    # colour: VDU 17,1 (text colour 1) in mode 0 then help
    ctrl('q'); ctrl('a'); s.tap('Return'); s.run('help')
    png, rows, ok = s.settle(5); res['colour1_mode0'] = dict(png=png, size=size(png), tail=rows[-5:])
    ctrl('q'); ctrl('o')  # back towards white-ish (colour 15)
    s.tap('Return')
    for n, letter in ((1, 'a'), (2, 'b'), (8, 'h'), (9, 'i'), (12, 'l'), (15, 'o')):
        ctrl('v'); ctrl(letter); s.tap('Return')
        time.sleep(1.5)
        s.type('help'); s.tap('Return')
        png, rows, ok = s.settle(6)
        res[f'mode{n}'] = dict(png=png, size=size(png), alive=s.alive())
        # VDU 17 colour 1 then 2 then text
        ctrl('q'); ctrl('a'); s.type('red'); s.tap('Return')
        ctrl('q'); ctrl('b'); s.type('green'); s.tap('Return')
        png, rows, ok = s.settle(5)
        res[f'mode{n}_colours'] = dict(png=png)
    # VDU 28 text window then VDU 12 clear: ctrl-\ is VDU 28 (window) -- skip; test VDU 12 + VDU 31
    ctrl('v'); s.combo('Control_L', '2')  # VDU 22,0 via Ctrl-@ (Ctrl+2 on X)
    s.tap('Return'); time.sleep(1.5); s.run('help')
    png, rows, ok = s.settle(5); res['back_to_mode0'] = dict(png=png, size=size(png), tail=rows[-6:])
finally:
    s.close()
camp.save('vdu', res)
for k, v in res.items():
    print(k, json.dumps(v)[:300])
