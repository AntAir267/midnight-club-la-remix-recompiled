#!/usr/bin/env python3
# Which guest functions ran differently between two windows of a coverage run. Usage: covdiff.py a0.bin a1.bin b0.bin b1.bin [frames-a frames-b]
# Prints calls per window for functions that differ most: those called in one window and not the other first.
import sys, array
def load(p):
    a = array.array('I'); a.frombytes(open(p, 'rb').read()); return a
a0, a1, b0, b1 = map(load, sys.argv[1:5])
fa = float(sys.argv[5]) if len(sys.argv) > 5 else 1; fb = float(sys.argv[6]) if len(sys.argv) > 6 else 1
rows = []
for i in range(len(a0)):
    x, y = (a1[i] - a0[i]) & 0xffffffff, (b1[i] - b0[i]) & 0xffffffff
    if x == y or (x == 0 and y == 0): continue
    x /= fa; y /= fb
    if abs(x - y) < 0.2 * max(x, y) + 1e-6: continue
    rows.append((0 if x == 0 or y == 0 else 1, -abs(x - y), 0x08804000 + i * 4, x, y))
rows.sort()
for r in rows: print('f_%08x  %10.2f  %10.2f%s' % (r[2], r[3], r[4], '  only one window' if r[0] == 0 else ''))
print(len(rows), 'differ')
