#!/usr/bin/env python3
# Summary of one tools/testrun.sh run: what the watchers flagged, biggest first. Usage: watchsum.py <run folder> [exit code]
import sys, os, re, collections
out = sys.argv[1]; rc = sys.argv[2] if len(sys.argv) > 2 else '?'
w = os.path.join(out, 'watch')
def lines(n):
    p = os.path.join(w, n)
    return open(p, errors='replace').read().splitlines() if os.path.exists(p) else []
print(f'run {os.path.basename(out)} exit {rc}')
log = open(os.path.join(out, 'run.log'), errors='replace').read().splitlines() if os.path.exists(os.path.join(out, 'run.log')) else []
for l in log:
    if 'signal' in l or 'unknown guest' in l or 'UNIMPL' in l or 'VUID' in l: print('  log:', l[:150])
ev = lines('events.log')
kinds = collections.Counter(l.split()[0] for l in ev if l)
print('events:', ', '.join(f'{k} {n}' for k, n in kinds.most_common()) or 'none')
for k in ('car_body', 'car_nan', 'cam_inside_car', 'vcache_refused'):
    got = [l for l in ev if l.startswith(k)]
    for l in got[:12]: print(' ', l[:170])
imp = [l for l in ev if l.startswith('impact')]
for l in imp[:10]: print(' ', l[:170])
if len(imp) > 10: print(f'  ... {len(imp)} impacts')
city = lines('city.log')
pat = re.compile(r'vb (\d+) (FLICKER|popin|popout) (\S+) (\S+) r ([\d.]+) d ([\d.]+) px ([\d.]+)(.*)')
rows = [m.groups() for m in map(pat.match, city) if m]
if rows:
    for kind in ('popin', 'popout', 'FLICKER'):
        got = [r for r in rows if r[1] == kind]
        if not got: continue
        hist = collections.Counter(min(int(float(r[5]) // 100) * 100, 3000) for r in got)
        print(f'{kind}: {len(got)} over 4 px, by distance: ' + ' '.join(f'{d}:{n}' for d, n in sorted(hist.items())))
        for r in sorted(got, key=lambda r: -float(r[6]))[:8]:
            print(f'  vb {r[0]} {r[2]} {r[3]} r {r[4]} d {r[5]} px {r[6]}{r[7][:60]}')
stat = [l for l in city if l.startswith('S ')]
if stat:
    print('city, last sample:', stat[-1][:200])
    m = [int(re.search(r'over3500 (\d+)', l).group(1)) for l in stat]
    x = [int(re.search(r'extra (\d+)', l).group(1)) for l in stat]
    nb = [int(re.search(r'lists \d+ (\d+)', l).group(1)) for l in stat]
    print(f'city: extra peak {max(x)}, list peak {max(nb)}, frames over the 3500 limit {max(m)}')
dr = [l for l in lines('draw.log') if ' px ' in l]
if dr:
    print(f'draw flicker: {len(dr)}')
    for l in sorted(dr, key=lambda l: -float(re.search(r'px ([\d.]+)', l).group(1)))[:8]: print(' ', l[:150])
im = lines('img.log')
if im:
    sp = [l for l in im if ' spike ' in l and 'whole' not in l]; st = [l for l in im if ' step ' in l and 'whole' not in l]
    print(f'image: {len(sp)} spikes, {len(st)} steps, {sum("whole" in l for l in im)} whole-screen')
    for l in sp[:6]: print(' ', l[:120])
pngs = [f for f in os.listdir(w) if f.endswith('.png')] if os.path.isdir(w) else []
print(f'{len(pngs)} PNGs in {w}')
