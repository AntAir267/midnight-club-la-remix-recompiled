#!/usr/bin/env python3
"""Angel archive ("Dave"/"DAVE") and text tuning ("type: a") parsers, each with a writer so round trips can test them."""
import struct, zlib, re, collections
CS = "\0 #$()-./?0123456789_abcdefghijklmnopqrstuvwxyz~"
ALIGN = 0x800

def read_toc(f):
    f.seek(0); magic, count, noff, nsize = struct.unpack('<4sIII', f.read(16))
    if magic not in (b'Dave', b'DAVE'): raise ValueError('not an Angel archive: %r' % magic)
    f.seek(ALIGN); e = f.read(16 * count)
    f.seek(ALIGN + noff); nb = f.read(nsize)
    return magic, [struct.unpack_from('<IIII', e, i * 16) for i in range(count)], nb

def decode_names(magic, ents, nb):
    if magic == b'DAVE':
        return [nb[n:nb.index(b'\0', n)].decode('latin1') for n, *_ in ents]
    out = []; prev = ''
    for no, *_ in ents:
        o = no; b = n = 0; s = ''
        def nx():
            nonlocal o, b, n
            while n < 6: b |= nb[o] << n; o += 1; n += 8
            v = b & 63; b >>= 6; n -= 6; return v
        while True:
            v = nx()
            if not v: break
            if v >= 56: s += prev[:(v & 7) | (nx() & 31) << 3]
            else: s += CS[v] if v < len(CS) else '\1'     # code 48: seen 6 times, in MC3 only, meaning unknown
        out.append(s); prev = s
    return out

def encode_name(name, prefix):
    """Packed bytes for name, given how many leading characters come from the name before (0 = none)."""
    codes = []
    if prefix: codes += [56 | prefix & 7, 32 | prefix >> 3]
    for ch in name[prefix:]: codes.append(48 if ch == '\1' else CS.index(ch))
    codes.append(0)
    bits = n = 0; out = bytearray()
    for c in codes:
        bits |= c << n; n += 6
        while n >= 8: out.append(bits & 255); bits >>= 8; n -= 8
    if n: out.append(bits & 255)
    return bytes(out)

def unpack(f, ent):
    _, d, u, z = ent
    f.seek(d); b = f.read(z)
    return zlib.decompress(b, -15) if z != u else b

TUNE = re.compile(rb'^type: a\r?\n(\w+) \{')
def parse_tune(b):
    """Returns (class, [(raw line)]) for a text tuning file, or None. Lines are kept whole, split into key and values."""
    m = TUNE.match(b)
    if not m: return None
    eol = b'\r\n' if b'\r\n' in b[:40] else b'\n'
    lines = b.split(eol)
    rows = [re.match(rb'^(\s*)(\S+)(\s*)(.*)$', l, re.S).groups() if l.strip() else (l,) for l in lines]
    return m.group(1).decode(), eol, rows
def write_tune(p):
    _, eol, rows = p
    return eol.join(b''.join(r) for r in rows)

# ---- textures: 14-byte header {u16 w, h, format, levels, flags, 0, 0}, palette, then each level
TEXFMT = {1: (8, 1024), 14: (8, 1024), 15: (4, 64), 16: (4, 64), 18: (32, 0), 8: (8, 0), 22: ('dxt', 8), 24: ('dxt', 16), 26: ('dxt', 16)}
def tex_level_size(fmt, w, h):
    bits, x = TEXFMT[fmt]
    # DXT levels are whole 4x4 blocks in most files. Ten files, all with levels below 4x4, store those at the plain rate
    # instead: w * h * x / 16, 2 bytes at 2x2 for DXT1 [verified: file sizes]. Those are handled in parse_tex.
    if bits == 'dxt': return max(1, (w + 3) // 4) * max(1, (h + 3) // 4) * x
    return w * h * bits // 8
def parse_tex(b):
    w, h, fmt, lev = struct.unpack_from('<HHHH', b, 0)
    if fmt not in TEXFMT: raise ValueError('format %d' % fmt)
    o = 14; pal = TEXFMT[fmt][1] if TEXFMT[fmt][0] != 'dxt' else 0
    t = {'head': b[:14], 'w': w, 'h': h, 'fmt': fmt, 'pal': b[o:o + pal], 'levels': []}
    o += pal
    if w and h:
        for plain in (False, True):
            lw, lh = w, h; p = o; levels = []
            for _ in range(lev):
                n = tex_level_size(fmt, lw, lh)
                if plain and TEXFMT[fmt][0] == 'dxt': n = lw * lh * TEXFMT[fmt][1] // 16
                if p + n > len(b): levels = None; break
                levels.append(b[p:p + n]); p += n
                lw = max(1, lw // 2); lh = max(1, lh // 2)
            if levels is not None: break
        if levels is None: raise ValueError('short')
        t['levels'] = levels; o = p
    t['tail'] = b[o:]
    return t
def write_tex(t): return t['head'] + t['pal'] + b''.join(t['levels']) + t['tail']

# ---- text models (.xmod): counted header, then tagged rows of numbers
def parse_xmod(b):
    nl = b'\r\n' if b'\r\n' in b[:40] else b'\n'      # a few MC2 and MC3 files have Windows line ends [verified: chunk0-3.xmod]
    head, _, body = b.partition(nl + nl)
    counts = {}
    for l in head.split(nl)[1:]:
        k, v = l.split(b':'); counts[k.decode()] = int(v)
    return head, counts, [l.split(b'\t') for l in body.split(nl)], nl
def write_xmod(m): return m[0] + m[3] + m[3] + m[3].join(b'\t'.join(r) for r in m[2])

# ---- city packs (Remix .psppck): saved memory image; see CITY-STUDY.md
class Pack:
    def __init__(s, b):
        s.b = b; s.base = struct.unpack_from('<I', b, 0)[0]
    def off(s, p): return p - s.base + 0x80
    def ok(s, p): return s.base <= p < s.base + len(s.b) - 0x80
    def u(s, o, n=1): return struct.unpack_from('<%dI' % n, s.b, o)
def check_city(b):
    """Walks sections, objects, models, geoms, strips of a Remix city pack. Returns counts and a list of problems."""
    p = Pack(b); bad = []; c = collections.Counter()
    nsec = p.u(0x94)[0]; so = p.off(p.u(0x98)[0])
    pz = p.u(0x80 + 0x314)[0]; pool = 0
    if pz:
        pool = len(zlib.decompressobj().decompress(b[p.off(p.u(0x80 + 0x30c)[0]):]))
        if pool != pz: bad.append('pool %d != %d' % (pool, pz))
    seen = set()
    for i in range(nsec):
        name, nobj, objs, ninst, insts = p.u(so + i * 20, 5); c['sections'] += 1; c['objects'] += nobj; c['instances'] += ninst
        for arr, n, step in ((objs, nobj, 28), (insts, ninst, 112)):
            if n and not p.ok(arr): bad.append('array'); continue
            for k in range(n):
                m = p.u(p.off(arr) + k * step + 16)[0]
                if not p.ok(m): bad.append('model ptr'); continue
                if m in seen: continue
                seen.add(m); c['models'] += 1
                mo = p.off(m)
                for g in p.u(mo + 0x44, 5):
                    if not g: continue
                    if not p.ok(g): bad.append('geom ptr'); continue
                    f = p.u(p.off(g), 10); c['geoms'] += 1
                    nb = f[6] >> 24; cnt = f[9] & 0x3fff; st = f[8] & 0x1f
                    c['verts'] += cnt
                    if f[4] and not p.ok(f[4]): bad.append('vert ptr')
                    if not f[4] and f[5] + cnt * st > pool: bad.append('pool range')
                    if not p.ok(f[1]): bad.append('batch ptr'); continue
                    # with index bits in the vertex type, strips run over an index list, not the vertices [verified: 0x9010f, 8 vertices, strip of 10]
                    indexed = (f[7] >> 8) & 0x1800
                    if indexed: c['indexed geoms'] += 1
                    for q in range(nb):
                        lst, sc = p.u(p.off(f[1]) + q * 12, 2); sc &= 0x7fff
                        for j in range(sc):
                            a, n2 = struct.unpack_from('<HH', b, p.off(lst) + j * 4); c['strips'] += 1
                            if not indexed and a + n2 > cnt: bad.append('strip range')
    return c, bad
