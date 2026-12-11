#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Keyboard and line-editing tests."""
import json, time, camp

s = camp.Session('a3000_1m', tag='keys')
res = {}
def last(n=4):
    png, rows, ok = s.settle(5)
    return rows[-n:]
try:
    s.boot(wait=18)
    # 1 backspace
    s.type('helpx'); s.tap('BackSpace'); s.tap('Return'); res['backspace'] = last()
    # 2 delete key
    s.type('helpx'); s.tap('Delete'); s.tap('Return'); res['delete'] = last()
    # 3 ctrl-U clears the line
    s.type('xyz'); s.combo('Control_L', 'u'); s.type('help'); s.tap('Return'); res['ctrl_u'] = last(6)
    # 4 caps lock
    s.tap('Caps_Lock'); s.type('help'); s.tap('Return'); res['caps_lock'] = last(6); s.tap('Caps_Lock')
    # 5 shifted symbols
    s.type('!"$%^&*()_+{}:@~<>?|'); s.tap('Return'); res['symbols'] = last(3)
    # 6 long line: 300 characters
    s.type('a' * 300); s.tap('Return'); png, rows, ok = s.settle(8); res['long_line'] = dict(rows=rows[-10:], settled=ok)
    # 7 cursor keys then type
    s.type('abc'); s.tap('Left'); s.tap('Left'); s.type('X'); s.tap('Return'); res['cursor_left'] = last()
    s.tap('Up'); s.tap('Return'); res['cursor_up_copy'] = last()
    # 8 function key after *KEY
    s.run('key 1 help|M'); s.tap('F1'); res['f1_key'] = last(6)
    # 9 tab
    s.type('he'); s.tap('Tab'); s.type('lp'); s.tap('Return'); res['tab'] = last()
    # 10 auto-repeat: hold 'a' for 2 s
    s._x('keydown', 'a'); time.sleep(2.0); s._x('keyup', 'a'); s.tap('Return'); res['autorepeat'] = last(4)
    # 11 ctrl-G (bell) and ctrl-L (clear screen) typed at the prompt
    s.combo('Control_L', 'l'); res['ctrl_l'] = last(4)
    s.combo('Control_L', 'g'); s.tap('Return'); res['ctrl_g'] = last(3)
    # 12 keypad digits and Enter
    s.tap('KP_1'); s.tap('KP_2'); s.tap('KP_Enter'); res['keypad'] = last(3)
    # 13 Break (F12 in Arculator)
    res['alive_before_break'] = s.alive()
finally:
    s.close()
camp.save('keys', res)
for k, v in res.items():
    print('==', k); print(json.dumps(v)[:600])
