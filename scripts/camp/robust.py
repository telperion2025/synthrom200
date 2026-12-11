#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Robustness: long idle, back-to-back commands, burst typing, Break/reset."""
import json, time, camp

s = camp.Session('a3000_1m', tag='robust')
res = {}
try:
    s.boot(wait=18)
    # 1. idle for 3 minutes, then check the prompt still answers
    time.sleep(180)
    rows, ok, png = s.run('help')
    res['after_3min_idle'] = dict(out=camp.output_after(rows, 'help'), settled=ok)
    # 2. 30 commands typed back-to-back without waiting for output
    for i in range(30):
        s.type('help'); s.tap('Return')
    png, rows, ok = s.settle(20)
    res['30_back_to_back'] = dict(settled=ok, tail=rows[-8:], count_help_lines=sum(1 for r in rows if r == '* help'))
    # 3. burst: 60 keys with minimal gaps (still slower than Arculator's 10 ms poll)
    for ch in 'abcdefghij' * 6:
        s._x('keydown', ch); time.sleep(0.025); s._x('keyup', ch); time.sleep(0.025)
    s.tap('Return')
    png, rows, ok = s.settle(8)
    typed = [r for r in rows if r.startswith('* abc')]
    res['burst_60_keys'] = dict(settled=ok, line=typed[-1] if typed else None,
                               length=len(typed[-1]) - 2 if typed else 0)
    # 4. Ctrl-Break (Arculator: Ctrl+Pause) then wait for the prompt
    s._x('keydown', 'Control_L'); time.sleep(0.1); s.tap('Pause', hold=0.3); s._x('keyup', 'Control_L')
    time.sleep(20)
    png, rows = s.snap('after-break')
    res['ctrl_break'] = dict(rows=rows[:4])
    rows, ok, png = s.run('help')
    res['help_after_break'] = dict(out=camp.output_after(rows, 'help'), settled=ok)
    res['emulator_alive'] = s.alive()
finally:
    s.close()
camp.save('robust', res)
for k, v in res.items():
    print(k, json.dumps(v)[:400])
