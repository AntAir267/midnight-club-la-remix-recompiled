#!/usr/bin/env python3
"""test_roundtrip.py: real archives from all three games. Name table re-encoded byte for byte, every entry unpacked to its stated size, tuning files rewritten."""
import os, sys, collections, re
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from angelfmt import *
H = os.path.expanduser
# --mc2 DIR, --mc3 DIR: the player's Midnight Club 2 folder (assets_p.dat, streams_pc.dat) and MC3 game folder (assets_x.dat*, banks.dat);
# a game without its folder is skipped. Remix's pack is the port's own install.
import argparse
_ap = argparse.ArgumentParser(); _ap.add_argument('--mc2'); _ap.add_argument('--mc3'); _args, _extra = _ap.parse_known_args()
SETS = {'Remix': [H('~/.local/share/mclr-native/game/PSP_GAME/USRDIR/PSPASSET.DAT')]}
if _args.mc2: SETS['MC2'] = [os.path.join(_args.mc2, 'assets_p.dat'), os.path.join(_args.mc2, 'streams_pc.dat')]
if _args.mc3: SETS['MC3'] = [os.path.join(_args.mc3, 'assets_x.dat')] + [os.path.join(_args.mc3, 'assets_x.dat_%d' % i) for i in range(1, 6)] + [os.path.join(_args.mc3, 'banks.dat')]
bad = 0
for game, paths in SETS.items():
    for p in paths:
        f = open(p, 'rb'); size = os.path.getsize(p)
        magic, ents, nb = read_toc(f)
        names = decode_names(magic, ents, nb)
        namefail = 0
        if magic == b'Dave':
            for i, (no, *_rest) in enumerate(ents):
                prev = names[i - 1] if i else ''
                k = 0
                # the prefix actually used is read from the stored name
                c0 = nb[no] & 63
                if c0 >= 56: k = (c0 & 7) | ((nb[no] >> 6 | nb[no + 1] << 2) & 31) << 3
                e = encode_name(names[i], k)
                if nb[no:no + len(e)] != e: namefail += 1
        dataerr = oob = tok = tbad = texok = texbad = xok = xbad = 0; cc = collections.Counter(); cbad = collections.Counter(); ncity = 0; fails = collections.Counter(); seen = set()
        for ent, nm in zip(ents, names):
            if ent[1] + ent[3] > size: oob += 1; continue
            if nm.endswith('/') or not ent[2]: continue
            try: b = unpack(f, ent)
            except Exception: dataerr += 1; continue
            if len(b) != ent[2]: dataerr += 1; continue
            if nm.endswith('.tex'):
                try:
                    if write_tex(parse_tex(b)) == b and not parse_tex(b)['tail']: texok += 1
                    else: texbad += 1; fails['tail fmt %d' % b[4]] += 1
                except Exception as x: texbad += 1; fails[str(x)] += 1
            elif nm.endswith('.xmod'):
                try:
                    m = parse_xmod(b)
                    if write_xmod(m) == b and sum(1 for r in m[2] if r[0] == b'v') == m[1]['verts']: xok += 1
                    else: xbad += 1
                except Exception: xbad += 1
            elif nm.endswith('.psppck') and nm.startswith('resources/city/') and ent[1] not in seen and re.search(r'/(la|tokyo)_\w+_(clear|cloudy|rainy)\.psppck$', nm):
                seen.add(ent[1]); ncity += 1
                try:
                    k, pr = check_city(b); cc.update(k); cbad.update(pr)
                except Exception as x: cbad[repr(x)[:50]] += 1
            t = parse_tune(b)
            if t:
                if write_tune(t) == b: tok += 1
                else: tbad += 1
        bad += namefail + dataerr + tbad + texbad + xbad + sum(cbad.values())
        print('%-6s %-16s %s entries %6d names_bad %d data_bad %d past_end %d tune_ok %d tune_bad %d' % (game, os.path.basename(p), magic.decode(), len(ents), namefail, dataerr, oob, tok, tbad))
        if texok + texbad or xok + xbad: print('       tex ok %d bad %d %s  xmod ok %d bad %d' % (texok, texbad, dict(fails.most_common(6)), xok, xbad))
        if ncity: print('       city packs %d %s problems %s' % (ncity, dict(cc), dict(cbad)))
print('FAILURES', bad); sys.exit(1 if bad else 0)
