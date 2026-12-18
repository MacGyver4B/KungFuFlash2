#!/usr/bin/env python3
"""gendly.py C - dly.inc with a delay of C cycles (C >= 2; nops, odd with bit $00)."""
import sys
c = int(sys.argv[1]); assert c >= 2
out = []
if c % 2:
    out.append('        bit $00'); c -= 3
out += ['        nop'] * (c // 2)
open('dly.inc', 'w').write('\n'.join(out) + '\n')
