# SPDX-License-Identifier: GPL-2.0-only
from aster import *
import select
with Canvas() as win:
    win.clear(0xeaf8ee)
    win.rect(32,24,416,224,0xffffff,18)
    win.circle(73,67,23,0x428567)
    win.text(113,58,"Evergreen",0x12213a,HEADING)
    win.text(56,125,"Press a key",0x12213a,MONO)
    win.present()
    select.select([win], [], [])
    e = win.next_event()
    print('key',e.key)
