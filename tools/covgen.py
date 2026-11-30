#!/usr/bin/env python3
# Function coverage build: copies gen/ to <out>/gen with a call counter at the top of every guest function, for tools/covdiff.py.
# Usage: covgen.py <out>; then make -C <out> -j4 O=build, run <out>/build/mclr with MCLR_COV="vb,vb,..." and MCLR_WATCH=<dir>: g_cov goes to <dir>/cov_<vb>.bin at each.
import sys, os, re, shutil, glob
out = os.path.abspath(sys.argv[1]); root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
os.makedirs(out + '/gen', exist_ok=True)
for n in ('runtime', 'tools', 'Makefile', 'third_party'):
    p = os.path.join(out, n)
    if not os.path.lexists(p): os.symlink(os.path.join(root, n), p)
pat = re.compile(r'^void f_([0-9a-f]{8})\(CPU \*c\) \{$', re.M)
for f in glob.glob(root + '/gen/*'):
    d = os.path.join(out, 'gen', os.path.basename(f))
    if os.path.basename(f).startswith('f_') and f.endswith('.c'):
        s = open(f).read()
        s = pat.sub(lambda m: m.group(0) + ' g_cov[(0x%s - 0x08804000u) >> 2]++; g_cov_ra[(0x%s - 0x08804000u) >> 2] = c->r[31];' % (m.group(1), m.group(1)), s)
        s = s.replace('#include "funcs.h"', '#include "funcs.h"\nextern u32 g_cov[], g_cov_ra[];', 1)
        open(d, 'w').write(s)
    elif not os.path.exists(d) or os.path.getmtime(d) < os.path.getmtime(f):
        shutil.copy2(f, d)
