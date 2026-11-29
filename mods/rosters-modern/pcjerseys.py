#!/usr/bin/env python3
"""Each team's jerseys for NHL 95 PC's sprites (the Game page's "PC sprites"): pcjerseys.csv, a row for each colours.csv jersey
(home, away, alt1 ...). The PC paints a skater with colour numbers 0x90 ... 0xFF, each a part of the uniform in one shade (the
sleeves' bands, the body, the pants, the crest ...), which its team record (HOMEPALS.BIN / AWAYPALS.BIN) colours. A modern jersey
is the record of its art team (teams.csv's art) whose body is as light, each number recoloured: its part on that record (PANTS the
pants, BODY's colour family the body, the other families by how much of the sprites they paint the first and second stripe) in
the modern jersey's colour (nhluniforms.com's, uniforms.sources), as much lighter or darker as the PC's shade is than its family's
main colour. Numbers the same on every team (skin, skates, sticks) stay. A team that wears the cartridge's 1993-94 jerseys
(uniforms.SAME) wears the PC's own records for its home and away (the dark one home now, the white away).

    python3 pcjerseys.py <NHL95.iso, or a folder with HOMEPALS.BIN, AWAYPALS.BIN and the .PPV banks> <set folder> <season>

The colours are written, not the PC's records (the player's own files, never shipped): the game takes the remap from its record."""
import os, sys; W = os.environ.get('ROSTERS_MODERN_WORK', 'out/rosters-modern'); sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import csv, io
import numpy as np
import uniforms

PCN = 'BOS BUF CGY CHI DET EDM HFD LA DAL MTL NJ NYI NYR OTW PHI PIT QUE STL SJ TB TOR VAN WSH WPG ASE ASW FLA ANH'.split()
FIRST = 0x90                                             # (the uniform's colour numbers: 0x90 ... 0xFF)
PANTS = (0xB1, 0xB4)                                     # (the pants' colour numbers: the most of the legs)
BODY = 0xA5                                              # (the jersey's body, its most used shade)

def pc_files(src):
    """HOMEPALS.BIN, AWAYPALS.BIN, then the sprite banks (000_049.PPV ...)"""
    if src.lower().endswith('.iso'):
        import pycdlib
        iso = pycdlib.PyCdlib(); iso.open(src); out = []
        def get(n):
            b = io.BytesIO(); iso.get_file_from_iso_fp(b, iso_path='/' + n + ';1'); return b.getvalue()
        names = [f.split(';')[0] for _, _, fs in iso.walk(iso_path='/') for f in fs if f.endswith('.PPV;1') and f[0].isdigit()]
        return get('HOMEPALS.BIN'), get('AWAYPALS.BIN'), [get(n) for n in names]
    names = [n for n in os.listdir(src) if n.upper().endswith('.PPV') and n[0].isdigit()]
    return (open(os.path.join(src, 'HOMEPALS.BIN'), 'rb').read(), open(os.path.join(src, 'AWAYPALS.BIN'), 'rb').read(),
            [open(os.path.join(src, n), 'rb').read() for n in names])

def counts(banks):
    """how many of the sprites' pixels each colour number paints (SHPI banks of SPIT shapes, PackBits-like runs)"""
    n = np.zeros(256, int)
    for b in banks:
        if b[:4] != b'SHPI': continue
        for i in range(int.from_bytes(b[8:12], 'little')):
            off = int.from_bytes(b[20 + 8 * i:24 + 8 * i], 'little')
            if b[16 + 8 * i:17 + 8 * i] == b'!' or off + 16 > len(b): continue
            w, h = int.from_bytes(b[off + 4:off + 6], 'little'), int.from_bytes(b[off + 6:off + 8], 'little')
            j, got = off + 16, 0
            while got < w * h and j < len(b):
                c = b[j]; j += 1
                if c == 0: break
                if c >= 128:
                    for x in b[j:j + 256 - c]: n[x] += 1
                    got += 256 - c; j += 256 - c
                else: n[b[j]] += c; got += c; j += 1
    n[255] = 0
    return n

def g2rgb(w): return np.array([(w & 15) / 14, ((w >> 4) & 15) / 14, ((w >> 8) & 15) / 14]) * 255
def lum(c): return 0.299 * c[0] + 0.587 * c[1] + 0.114 * c[2]
def kind(c):
    """black, white, grey, or (for a colour) its hue in degrees"""
    import colorsys
    mx, mn = max(c), min(c)
    if mx < 70: return 'black'
    if (mx - mn) / mx < 0.22: return 'white' if mx > 165 else 'grey'
    return colorsys.rgb_to_hsv(*(x / 255 for x in c))[0] * 360

def families(cs, n):
    """{v: its family}: colours of one kind together, a colour's shades (hues within 28 degrees of the family's first, the
    most used) one family"""
    fam, firsts = {}, []
    for v in sorted(cs, key=lambda v: -n[v]):
        k = kind(cs[v])
        for i, f in enumerate(firsts):
            if (isinstance(k, str) and k == f) or (not isinstance(k, str) and not isinstance(f, str) and min(abs(k - f), 360 - abs(k - f)) < 28):
                fam[v] = i; break
        else: fam[v] = len(firsts); firsts.append(k)
    return fam

class PC:
    def __init__(self, src):
        h, a, banks = pc_files(src)
        self.recs = [[B[t * 448:(t + 1) * 448] for t in range(28)] for B in (h, a)]
        self.n = counts(banks)
        real = [t for t in range(28) if PCN[t] not in ('ASE', 'ASW')]
        self.const = set()                               # (numbers coloured alike on every team)
        for v in range(FIRST, 256):
            cs = [self.colour(s, t, v) for s in (0, 1) for t in real]
            if any(c is None for c in cs) or np.ptp(np.array(cs), 0).max() < 12: self.const.add(v)
    def colour(self, side, t, v):
        rec = self.recs[side][t]; s = rec[192 + v]
        if s < 128: return None
        return np.array([min(255, (x & 63) * 255 / 63) for x in rec[(s - 128) * 3:(s - 128) * 3 + 3]])
    def roles(self, side, t):
        """{v: (role, its family's main colour)}: the pants (PANTS), the body (BODY's family), then by how much of the sprites each
        other family paints the first stripe, the second (and the rest the second's)"""
        cs = {v: self.colour(side, t, v) for v in range(FIRST, 256) if v not in self.const and self.colour(side, t, v) is not None}
        fam = families(cs, self.n)
        area = {}
        for v, f in fam.items():
            if v not in PANTS: area[f] = area.get(f, 0) + self.n[v]
        order = sorted(area, key=lambda f: (f != fam.get(BODY, -1), -area[f]))   # (the body's first: BODY's family)
        def main(vs):
            vs = [v for v in vs if self.n[v]]
            return cs[max(vs, key=lambda v: self.n[v])] if vs else cs[vs[0]] if vs else np.array([128, 128, 128])
        out = {}
        for v, f in fam.items():
            if v in PANTS: role, ref = 'pants', main([u for u in PANTS if u in cs])
            else:
                k = order.index(f); role = ('body', 's1', 's2')[min(k, 2)]
                ref = main([u for u in fam if fam[u] == f and u not in PANTS])
            out[v] = (role, ref)
        return out
    def body(self, side, t):
        r = self.roles(side, t)
        return next((ref for role, ref in r.values() if role == 'body'), np.array([128, 128, 128]))

def recolour(pc, art, side, src):
    """the 112 colours (0x90 ... 0xFF) of the art team's record for side, its parts in src's colours ({body, s1, s2, pants})"""
    t = PCN.index(art); roles = pc.roles(side, t); out = []
    for v in range(FIRST, 256):
        c = pc.colour(side, t, v)
        if c is None: out.append([0, 0, 0]); continue
        if v not in roles: out.append([int(x) for x in c]); continue
        part, ref = roles[v]
        k = min(1.35, max(0.45, (lum(c) + 24) / (lum(ref) + 24)))
        out.append([int(min(255, round(x * k))) for x in src[part]])
    return out

CREST = [[0xC0 + 16 * r + k for k in range(5)] for r in range(4)]   # (the chest's crest: 5 x 4, a colour number each; drawn slanted)

def crest(folder, team, name, body):
    """the jersey's crest as 4 rows of 5 colours on its body: its alternate's own (art/logos/dark/TEAM_altN.png), else the team's
    logo (dark/ on a dark jersey, rgba/ on a light one)"""
    d = os.path.join(folder, 'art', 'logos')
    f = os.path.join(d, 'dark', f'{team}_{name}.png')
    if not (name.startswith('alt') and os.path.exists(f)): f = os.path.join(d, 'dark' if lum(body) < 128 else 'rgba', f'{team}.png')
    if not os.path.exists(f): return None
    from PIL import Image
    a = np.asarray(Image.open(f).convert('RGBA')).astype(float)
    ys, xs = np.nonzero(a[..., 3] > 20)
    if not len(ys): return None
    a = a[ys.min():ys.max() + 1, xs.min():xs.max() + 1]
    al = a[..., 3:] / 255; rgb = a[..., :3] * al + np.array(body, float) * (1 - al)      # (on the jersey)
    h, w = rgb.shape[:2]; out = np.zeros((4, 5, 3))
    for r in range(4):
        for k in range(5):
            cell = rgb[r * h // 4:max(r * h // 4 + 1, (r + 1) * h // 4), k * w // 5:max(k * w // 5 + 1, (k + 1) * w // 5)]
            out[r, k] = cell.reshape(-1, 3).mean(0)
    return out

def own(pc, art, side):
    t = PCN.index(art)
    return [[int(x) for x in (pc.colour(side, t, v) if pc.colour(side, t, v) is not None else (0, 0, 0))] for v in range(FIRST, 256)]

def rows(pc, season, team, art, folder=None):
    srcs = uniforms.sources(season, team, art); out = []
    t = PCN.index(art); light = [lum(pc.body(s, t)) for s in (0, 1)]
    for _, name, pal in uniforms.rows(season, team, art):
        if team in uniforms.SAME and name in ('home', 'away'):          # (the PC's own 1994-95 jerseys: the dark one home now)
            dark = min((0, 1), key=lambda s: light[s])
            out.append((name, dark if name == 'home' else 1 - dark, own(pc, art, dark if name == 'home' else 1 - dark))); continue
        if team == 'VAN' and pal == list(uniforms.CART[('VAN', 'away')]):  # (Vancouver's black, yellow and red: the PC's own)
            dark = min((0, 1), key=lambda s: light[s])
            out.append((name, dark, own(pc, 'VAN', dark))); continue
        g = lambda i: list(g2rgb(pal[i]))
        src = srcs.get(tuple(pal)) or dict(body=g(12), s1=g(9), s2=g(10), pants=g(5))
        side = min((0, 1), key=lambda s: abs(light[s] - lum(src['body'])))
        cs = recolour(pc, art, side, src)
        c = crest(folder, team, name, src['body']) if folder else None
        if c is not None:
            for r in range(4):
                for k in range(5): cs[CREST[r][k] - FIRST] = [int(round(x)) for x in c[r, k]]
        out.append((name, side, cs))
    return out

if __name__ == '__main__':
    pc = PC(sys.argv[1]); folder, season = sys.argv[2], sys.argv[3]
    teams = list(csv.DictReader(open(os.path.join(folder, 'teams.csv'))))
    with open(os.path.join(folder, 'pcjerseys.csv'), 'w', newline='') as fh:
        w = csv.writer(fh); w.writerow(['team', 'jersey', 'record', 'colours'])
        for t in teams:
            if t['team'] not in uniforms.J[season]: continue
            for name, side, cs in rows(pc, season, t['team'], t['art'], folder):
                w.writerow([t['team'], name, 'home' if side == 0 else 'away', ' '.join('%02X%02X%02X' % tuple(c) for c in cs)])
