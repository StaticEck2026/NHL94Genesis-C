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

PCN = 'BOS BUF CGY CHI DET EDM HFD LA DAL MTL NJ NYI NYR OTW PHI PIT QUE STL SJ TB TOR VAN WSH WPG ANH FLA ASW ASE'.split()   # (95 PC's awards table's order)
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

def fixed(side, recs):
    """the records with Abdul's fixes to NHL 95 PC's jerseys (native/pcpalfix.c's table, the bytes he changed) over the disc's"""
    import re
    b = bytearray(recs)
    src = open(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'native', 'pcpalfix.c')).read()
    for s, t, at, v in re.findall(r'\{ (\d), +(\d+), +(\d+), 0x([0-9A-F]{2}) \}', src):
        if int(s) == side: b[int(t) * 448 + int(at)] = int(v, 16)
    return bytes(b)

class PC:
    def __init__(self, src):
        h, a, banks = pc_files(src)
        self.disc = [[B[t * 448:(t + 1) * 448] for t in range(28)] for B in (h, a)]
        h, a = fixed(0, h), fixed(1, a)                  # (Abdul's fixes over the disc's: native/pcpalfix.c)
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

# the sprites' colour numbers by the part of the uniform they paint and their shade (the PC's own records: the median of each
# number's lightness against its part's lightest, over the 28 teams' home and away), read off the anthem picture (frame 369) and
# the rest: the upper sleeve, its three stripes shoulder to cuff and the lower sleeve; the shoulders (yoke); the body; the waist's
# three bands top to bottom; the pants, their side stripes; the sock, its two bands top to bottom; the helmet
PARTS = {0x9C: ('upper', 1), 0x9D: ('upper', .87), 0x9E: ('upper', .7),
         0x99: ('sA', 1), 0x9A: ('sA', .85), 0x9B: ('sA', .7), 0x96: ('sB', .63), 0x97: ('sB', .8), 0x98: ('sB', 1),
         0x93: ('sC', 1), 0x94: ('sC', .87), 0x95: ('sC', .7), 0x90: ('cuff', .7), 0x91: ('cuff', .86), 0x92: ('cuff', 1),
         0x9F: ('yoke', .9), 0xA0: ('yoke', .8), 0xA1: ('yoke', .88), 0xA2: ('yoke', 1), 0xA3: ('yoke', .8),
         0xA4: ('body', .9), 0xA5: ('body', 1), 0xA6: ('body', .87), 0xA7: ('body', .7),
         0xA8: ('wA', 1), 0xA9: ('wA', .86), 0xAA: ('wA', .7), 0xAB: ('wB', 1), 0xAC: ('wB', .83), 0xAD: ('wB', .7),
         0xAE: ('wC', 1), 0xAF: ('wC', .87), 0xB0: ('wC', .7),
         0xB1: ('pants', .75), 0xB4: ('pants', 1), 0xB2: ('ps2', 1), 0xB3: ('ps1', 1),
         0xB5: ('sock', 1), 0xB6: ('sock', .86), 0xB7: ('sock', .7), 0xB8: ('kA', 1), 0xB9: ('kA', .85), 0xBA: ('kA', .7),
         0xBB: ('kB', 1), 0xBC: ('kB', .8), 0xBD: ('kB', .8), 0xBE: ('helmet', .83), 0xBF: ('helmet', 1)}

def shade(c, k):
    """c at shade k (1 its lightest): a dark colour lightened towards grey for its light shades, as the PC's own black (00, 24, 34)"""
    if lum(c) < 60: return [int(min(255, x + 52 * max(0, k - .7) / .3)) for x in c]
    return [int(min(255, round(x * k))) for x in c]

def painted(pc, art, side, d):
    """the 112 colours of a jersey whose design design.py read (d), part by part; numbers not a uniform's part as the art team's"""
    parts = dict(upper=d['upper'], sA=d['sleeve'][0], sB=d['sleeve'][1], sC=d['sleeve'][2], cuff=d['cuff'],
                 yoke=d['yoke'] or d['body'], body=d['body'], wA=d['waist'][0], wB=d['waist'][1], wC=d['waist'][2],
                 pants=d['pants'], ps1=(d['pstripes'] or [d['pants']])[-1], ps2=(d['pstripes'] or [d['pants']])[0],
                 sock=d['sock_base'], kA=d['sock'][0], kB=d['sock'][1], helmet=d['helmet'] or d['body'])
    out = own(pc, art, side)
    for v, (part, k) in PARTS.items(): out[v - FIRST] = shade(parts[part], k)
    if d.get('piping'): out[0xA0 - FIRST] = shade(d['piping'], .9)       # (the yoke's line, as Abdul's own jerseys draw it)
    return out

def design_of(season, team, src, pants):
    """the design design.py reads from src's picture (its main picture's row, or its special's file), the pants as given when
    the picture's row shows none; None for a picture it cannot read (a close-up)"""
    import design, jerseys
    from PIL import Image
    if 'row' in src: im, kind, row = jerseys.main_img(season, jerseys.NICK[team]), 'main', src['row']
    else:
        f = os.path.join(uniforms.W, 'uni', season, src['file'])
        if not os.path.exists(f): return None
        im, kind, row = Image.open(f), 'special', 0
        if im.size != (230, 120): return None
    d = design.read(im, kind, row, src.get('body'), src.get('file', ''))
    if d['body'] is None: return None
    if d['pants'] is None: d['pants'] = tuple(pants)
    return d

CREST = [[0xC0 + 16 * r + k for k in range(5)] for r in range(4)]   # (the chest's crest: 5 x 4, a colour number each; drawn slanted)

def bold(rgb, cw, ch):
    """each pixel's weight for averaging a crest cell: 1, up to 4 where it stands out from what is round it (a thin line, an
    outline, a letter's stroke: Abdul 2026-11-29, anti-aliased with the fine detail kept bold, as the centre ice text)"""
    from scipy.ndimage import uniform_filter
    r = max(3, (min(cw, ch) // 2) | 1)
    near = np.stack([uniform_filter(rgb[..., i], r, mode='nearest') for i in range(3)], -1)
    return 1 + 3 * np.clip(np.abs(rgb - near).sum(-1) / 120, 0, 1)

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
    h, w = rgb.shape[:2]; out = np.zeros((4, 5, 3)); wt = bold(rgb, w // 5, h // 4)
    for r in range(4):
        for k in range(5):
            sl = (slice(r * h // 4, max(r * h // 4 + 1, (r + 1) * h // 4)), slice(k * w // 5, max(k * w // 5 + 1, (k + 1) * w // 5)))
            cw = wt[sl].reshape(-1, 1); out[r, k] = (rgb[sl].reshape(-1, 3) * cw).sum(0) / cw.sum()   # (the weighted average)
    return out

CHEST = dict(main=(105, 30, 195, 120), special=(58, 18, 108, 56))   # (where the front jersey's crest is in a picture: x0 y0 x1 y1)

def crest_pic(season, team, src, body, frac=None):
    """the crest as the jersey's own picture shows it (an alternate's or a special's: a wordmark, an anniversary crest, not the
    team's logo, Abdul 2026-11-29): what of the chest is off the body colour, framed 5 by 4, as crest() averages it"""
    import design, jerseys
    from PIL import Image
    if 'row' in src:
        im = jerseys.main_img(season, jerseys.NICK[team]); a = np.asarray(im.convert('RGB')); L, rh = design.layout(a.shape[0])
        if rh != 225: return None
        y = design.row_top(a, src['row'], rh); a = a[y:y + rh]; box = CHEST['main']
    else:
        f = os.path.join(uniforms.W, 'uni', season, src['file'])
        if not os.path.exists(f): return None
        a = np.asarray(Image.open(f).convert('RGB'))
        if a.shape[:2] != (120, 230): return None
        box = CHEST['special']
    x0, y0, x1, y1 = box; c = a[y0:y1, x0:x1].astype(float)
    bg = np.abs(c - a[y0:y1, 1:2].astype(float)).sum(2) < 20
    c[bg] = body
    off = (np.abs(c - np.array(body, float)).sum(2) > 90) & ~bg
    try:                                                     # (the crest as cut out: cutout.py, Abdul's OK 2026-11-29)
        import cutout
        img = jerseys.main_img(season, jerseys.NICK[team]) if 'row' in src else Image.open(os.path.join(uniforms.W, 'uni', season, src['file']))
        cm = cutout.pieces(img, 'main' if 'row' in src else 'special', src.get('row', 0), src.get('file', '')).get('crest')
        if cm is not None and cm.any():
            full = np.asarray(img.convert('RGB')); yy = design.row_top(full, src['row'], 225) if 'row' in src else 0
            if 'row' in src: cm = cm[yy:yy + 225]
            ys_, xs_ = np.nonzero(cm)
            x0, y0, x1, y1 = xs_.min(), ys_.min(), xs_.max() + 1, ys_.max() + 1
            c = a[y0:y1, x0:x1].astype(float); off = cm[y0:y1, x0:x1].copy(); c[~off] = body
    except Exception: pass
    if frac:                                                 # (only part of it: x0, y0, x1, y1 of its box, 0 to 1; Abdul 2026-11-30)
        ys, xs = np.nonzero(off); h_, w_ = ys.max() + 1 - ys.min(), xs.max() + 1 - xs.min()
        keep = np.zeros(off.shape, bool)
        keep[ys.min() + int(frac[1] * h_):ys.min() + int(np.ceil(frac[3] * h_)), xs.min() + int(frac[0] * w_):xs.min() + int(np.ceil(frac[2] * w_))] = True
        c[off & ~keep] = body; off &= keep
    ys, xs = np.nonzero(off)
    if len(ys) < 12: return None
    ya, yb, xa, xb = ys.min(), ys.max() + 1, xs.min(), xs.max() + 1
    w, h = xb - xa, yb - ya                                  # (framed 5:4, centred on it)
    if w * 4 < h * 5: d = (h * 5 // 4 - w) // 2; xa, xb = xa - d, xb + d
    else: d = (w * 4 // 5 - h) // 2; ya, yb = ya - d, yb + d
    pad = np.pad(c, ((40, 40), (40, 40), (0, 0)), mode='edge')
    rgb = pad[ya + 40:yb + 40, xa + 40:xb + 40]
    hh, ww = rgb.shape[:2]; out = np.zeros((4, 5, 3)); wt = bold(rgb, max(1, ww // 5), max(1, hh // 4))
    for r in range(4):
        for k in range(5):
            sl = (slice(r * hh // 4, max(r * hh // 4 + 1, (r + 1) * hh // 4)), slice(k * ww // 5, max(k * ww // 5 + 1, (k + 1) * ww // 5)))
            cw = wt[sl].reshape(-1, 1); out[r, k] = (rgb[sl].reshape(-1, 3) * cw).sum(0) / cw.sum()
    return out

# Abdul's modern-era jerseys (2026-11-29), each made in one of the PC's slots (pcmodern.txt): which modern jersey each is.
# (team, jersey, PC slot team, side): jersey 'home' or 'away', or 'alt' for the team's alternate (special or not) whose body is
# nearest the slot's
MODERN = [('CAR', 'home', 'HFD', 0), ('LAK', 'home', 'LA', 0), ('LAK', 'away', 'LA', 1), ('DAL', 'alt', 'DAL', 0),
          ('NSH', 'home', 'MTL', 0), ('MIN', 'away', 'NJ', 0), ('NYI', 'home', 'NYI', 0), ('NYI', 'away', 'NYI', 1),
          ('NYR', 'alt', 'NYR', 0), ('NYR', 'Winter Classic', 'NYR', 1), ('GER', 'home', 'OTW', 0), ('UTA', 'home', 'QUE', 0),
          ('UTA', 'away', 'QUE', 1), ('SEA', 'home', 'STL', 0), ('SEA', 'away', 'STL', 1), ('TOR', 'home', 'TOR', 0),
          ('TOR', 'away', 'TOR', 1), ('VAN', 'alt', 'VAN', 0), ('VGK', 'home', 'WSH', 0), ('WPG', 'alt', 'WPG', 0),
          ('ANA', 'home', 'ANH', 0), ('ANA', 'away', 'ANH', 1), ('FLA', 'home', 'FLA', 0), ('FLA', 'away', 'FLA', 1)]

def modern_records(pc):
    """{(side, PC team): Abdul's record} from pcmodern.txt over the disc's"""
    out = {}
    for line in open(os.path.join(os.path.dirname(os.path.abspath(__file__)), 'pcmodern.txt')):
        if line.startswith('#') or not line.strip(): continue
        f = line.split(); side, t = int(f[0]), PCN.index(f[1]); rec = bytearray(pc.disc[side][t])
        for kv in f[2:]:
            k, v = kv.split(':'); rec[int(k, 16)] = int(v, 16)
        out[(side, t)] = bytes(rec)
    return out

def rec_colours(rec):
    """the 112 colours (0x90 ...) a record gives"""
    out = []
    for v in range(FIRST, 256):
        s = rec[192 + v]
        out.append([int(min(255, (x & 63) * 255 / 63)) for x in rec[(s - 128) * 3:(s - 128) * 3 + 3]] if s >= 128 else [0, 0, 0])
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
        src = uniforms.source(season, team, art, name, pal) or dict(body=g(12), s1=g(9), s2=g(10), pants=g(5))
        side = min((0, 1), key=lambda s: abs(light[s] - lum(src['body'])))
        d = design_of(season, team, src, uniforms.J[season][team]['pants']) if 'row' in src or 'file' in src else None
        cs = painted(pc, art, side, d) if d else recolour(pc, art, side, src)
        c = crest_pic(season, team, src, src['body']) if name not in ('home', 'away') and ('row' in src or 'file' in src) else None
        if c is None: c = crest(folder, team, name, src['body']) if folder else None
        if c is not None:
            for r in range(4):
                for k in range(5): cs[CREST[r][k] - FIRST] = [int(round(x)) for x in c[r, k]]
        out.append((name, side, cs))
    for k, (name, side, cs) in enumerate(out):                          # (a design on an old PC jersey's template, recoloured)
        tp = TEMPLATE.get((season, team, name))
        if not tp: continue
        rec, rs, cmap = tp; base = own(pc, rec, rs); new = [list(c) for c in cs]
        for v in PARTS:
            c = base[v - FIRST]; src = min(cmap, key=lambda a: sum(abs(int(x) - int(y)) for x, y in zip(a, c)))
            new[v - FIRST] = shade(cmap[src], PARTS[v][1]) if lum(cmap[src]) >= 60 else [int(round(x * (.6 + .4 * PARTS[v][1]))) for x in cmap[src]]   # (shaded as the PC's own jerseys are: Abdul, the inaugural record has none)
        out[k] = (name, rs, new)
    return modern(pc, team, out, {n: pal for _, n, pal in uniforms.rows(season, team, art)}, uniforms.names(season, team, art), season, art)

# alternates built on an old PC jersey's template (Abdul 2026-11-29: Florida's Hometown Remix is their inaugural jersey's
# template in other colours): (season, team, jersey): (PC team, side, {the record's colour: the alternate's})
TEMPLATE = {('2026-27', 'FLA', 'alt1'): ('FLA', 1, {(210, 36, 36): (255, 94, 141), (0, 36, 109): (0, 25, 56),
                                                    (255, 255, 255): (255, 163, 106), (255, 255, 0): (255, 209, 48),
                                                    (246, 230, 0): (255, 209, 48), (242, 250, 0): (255, 209, 48)})}

def modern(pc, team, out, pals, names={}, season='', art=None):
    """the rows with Abdul's modern jerseys (MODERN) in place of those built: home, away, the alternate nearest its body, or the
    special of that name and body colour (none that season: not used). Anaheim's away (his is 2025-26's) wears the orange helmet from 2026-27 on."""
    recs = getattr(pc, 'modern', None)
    if recs is None: recs = pc.modern = modern_records(pc)
    out = list(out); taken = set()
    for t, which, slot, side in MODERN:
        if t != team: continue
        rec = recs[(side, PCN.index(slot))]; cs = rec_colours(rec); body = cs[0xA5 - FIRST]
        if which in ('home', 'away'): k = next((i for i, r in enumerate(out) if r[0] == which), None)
        elif which != 'alt': k = next((i for i, r in enumerate(out) if names.get(r[0]) == which    # (and its colour: the Rangers'
                                      and sum(abs(a - b) for a, b in zip(g2rgb(pals[r[0]][12]), body)) < 150), None)   # centennial is cream in 2025-26)
        else:
            alts = [i for i, r in enumerate(out) if r[0].startswith('alt') and i not in taken]
            k = min(alts, key=lambda i: sum((a - b) ** 2 for a, b in zip(g2rgb(pals[out[i][0]][12]), body)), default=None)
        if k is None: continue
        if team == 'ANA' and side == 1 and season >= '2026-27':
            home = rec_colours(recs[(0, PCN.index(slot))])
            for v in (0xBE, 0xBF): cs[v - FIRST] = home[v - FIRST]
        taken.add(k); out[k] = (out[k][0], side, cs)
        if os.environ.get('PCJ_LOG'): print('modern:', team, out[k][0], 'from', slot, 'home' if side == 0 else 'away', file=sys.stderr)
    for line in open(os.path.join(os.path.dirname(os.path.abspath(__file__)), 'pcmockups.txt')):   # (his mockups, over all)
        f = line.split()
        if line.startswith('#') or len(f) < 3 or f[0] != team: continue
        k = next((i for i, r in enumerate(out) if r[0] == f[1]), None)
        if k is None: continue
        cs = [list(c) for c in out[k][2]]
        for kv in f[2:]:
            v, c = kv.split(':'); cs[int(v, 16) - FIRST] = [int(c[i:i + 2], 16) for i in (0, 2, 4)]
        out[k] = (out[k][0], 1 if lum(cs[0xA5 - FIRST]) > 128 else 0, cs)
        if os.environ.get('PCJ_LOG'): print('mockup:', team, f[1], file=sys.stderr)
    for k, r in enumerate(out):                         # (an alternate wearing the crest of a jersey he made: his crest, its
        src = CREST_FROM.get(team)                      #  ground the alternate's body; Abdul 2026-11-29, Vegas's black)
        if not src or not r[0].startswith('alt'): continue                  # (Vegas: every alternate wears the V)
        h = next((x for x in out if x[0] == src), None)
        if h is None: continue
        hb, ab = h[2][0xA5 - FIRST], r[2][0xA5 - FIRST]; cs = [list(c) for c in r[2]]
        for v in [c for row in CREST for c in row]:
            c = h[2][v - FIRST]; cs[v - FIRST] = list(ab) if sum(abs(int(x) - int(y)) for x, y in zip(c, hb)) < 60 else list(c)
        out[k] = (r[0], r[1], cs)
    return fixes(pc, season, team, out, art)

CREST_FROM = {'VGK': 'home'}

SUBPARTS = {'yoke_outer': {0x9F: .9, 0xA0: .8},          # (the yoke's outer line, at the shoulders' ends: the shoulder patch)
            'yoke_inner': {0xA1: .88, 0xA2: 1, 0xA3: .8},  # (the yoke but its ends)
            'yoke1': {0xA2: 1}, 'yoke2': {0xA3: .8, 0xA0: .8}, 'yoke3': {0xA1: .88, 0x9F: .9}}   # (its three lines, top to bottom)

def restyle(cs, pairs):
    """colours made others: each the pair's whose first is nearest, as much lighter or darker as it is than that first"""
    out = []
    for c in cs:
        a, b = min(pairs, key=lambda p: sum(abs(int(x) - y) for x, y in zip(c, p[0])))
        k = min(1.35, max(0.45, (lum(c) + 24) / (lum(a) + 24)))
        out.append([int(min(255, round(x * k))) for x in b])
    return out

def fixes(pc, season, team, out, art=None):
    """the rows with Abdul's fixes (jerseyfixes.txt, uniforms.fix_list) over them"""
    out = list(out); hx = uniforms.hexrgb
    def pairs_of(s_): return [(hx(a), hx(b)) for a, b in (p.split('>') for p in s_.split(','))] if s_ else []
    for name, f in uniforms.fix_list(season, team):
        k = next((i for i, r in enumerate(out) if r[0] == name), None)
        if k is None: continue
        if 'drop' in f: out[k] = None; continue
        side, cs = out[k][1], [list(c) for c in out[k][2]]
        if 'like' in f:                                  # (the PC's own 1994-95 jersey: its dark or light record, with Abdul's fixes)
            t, which = f['like'].split(':'); light = [lum(pc.body(s, PCN.index(uniforms.SAME.get(t, t)))) for s in (0, 1)]
            side = min((0, 1), key=lambda s: light[s]) if which == 'dark' else max((0, 1), key=lambda s: light[s])
            cs = own(pc, uniforms.SAME.get(t, t), side)
        if 'style' in f:                                 # (another of the team's jerseys, as Abdul made it, in these colours: Anaheim's)
            src, pairs = (f['style'] + ':').split(':')[:2]
            h = next((r for r in out if r and r[0] == src), None)
            if h:
                new = restyle(h[2], pairs_of(pairs))
                for v in PARTS: cs[v - FIRST] = new[v - FIRST]
                for v in [c for row in CREST for c in row]: cs[v - FIRST] = new[v - FIRST]
        if 'cream' in f:                                 # (its white: the cream, as light)
            c = hx(f['cream'])
            for v in PARTS:
                x = cs[v - FIRST]
                if min(x) > 150 and max(x) - min(x) < 20: cs[v - FIRST] = [int(min(255, round(y * max(x) / 255))) for y in c]
        if 'pants' in f:
            for v, (part, kk) in PARTS.items():
                if part in ('pants', 'ps1', 'ps2'): cs[v - FIRST] = shade(hx(f['pants']), kk)
        for key, val in f.items():
            if key.startswith('pc.'):
                for v, (part, kk) in list(PARTS.items()) + [(v, (p_, kk)) for p_, vs in SUBPARTS.items() for v, kk in vs.items()]:
                    if part == key[3:]: cs[v - FIRST] = shade(hx(val), kk)
        if 'crest' in f:                                 # (another jersey's crest: its colours made these, the nearest's; none given: as it
            src, pairs = (f['crest'] + ':').split(':')[:2]; pairs = pairs_of(pairs)   #  is, on this body)
            h = next((r for r in out if r and r[0] == src), None)
            if h:
                hb = h[2][0xA5 - FIRST]
                for v in [c for row in CREST for c in row]:
                    c = h[2][v - FIRST]
                    if pairs: a, b = min(pairs, key=lambda p: sum(abs(int(x) - y) for x, y in zip(c, p[0]))); cs[v - FIRST] = list(b)
                    else: cs[v - FIRST] = list(cs[0xA5 - FIRST]) if sum(abs(int(x) - int(y)) for x, y in zip(c, hb)) < 60 else list(c)
        if 'crestsrc' in f and art:                      # (the crest from part of its picture's: x0,y0,x1,y1 of the crest cut out, 0 to 1)
            name_pal = {n: pal for _, n, pal in uniforms.rows(season, team, art)}
            src = uniforms.source(season, team, art, name, name_pal.get(name, ())) if name in name_pal else None
            c = crest_pic(season, team, src, cs[0xA5 - FIRST], [float(x) for x in f['crestsrc'].split(',')]) if src else None
            if c is not None:
                for r in range(4):
                    for q in range(5): cs[CREST[r][q] - FIRST] = [int(round(x)) for x in c[r, q]]
        if 'crestcream' in f:                            # (the crest's white: the cream)
            c = hx(f['crestcream'])
            for v in [c_ for row in CREST for c_ in row]:
                x = cs[v - FIRST]
                if min(x) > 150 and max(x) - min(x) < 25: cs[v - FIRST] = [int(min(255, round(y * max(x) / 255))) for y in c]
        if 'bold' in f:                                  # (a crest less faded, Abdul 2026-11-30: each cell the jersey's own colour it is a
            a = float(f['bold'] or 1)                    #  blend of with the body, solid where it is at least 40% that colour; 0.5: halfway)
            b = np.array(cs[0xA5 - FIRST], float)
            pal = [np.array(cs[v - FIRST], float) for v in (0x99, 0x96, 0x93, 0xA8, 0xAB, 0xAE, 0x9C, 0xB4, 0xB8, 0xBB, 0x98, 0xAD)] + [np.zeros(3), np.full(3, 255.)]
            pal = [p_ for p_ in pal if np.abs(p_ - b).sum() > 60]
            for v in [c for row in CREST for c in row]:
                c = np.array(cs[v - FIRST], float); best = (np.abs(c - b).sum(), b)
                for p_ in pal:
                    d_ = p_ - b; t = np.clip(np.dot(c - b, d_) / max(1, np.dot(d_, d_)), 0, 1)
                    e = np.abs(c - (b + d_ * t)).sum()
                    if e < best[0] + 1e-6 and t >= .4: best = (e, p_)
                    elif e < best[0] and t < .4: best = (e, b)
                cs[v - FIRST] = [int(round(x)) for x in c + (best[1] - c) * a]
        if 'crestpx' in f:                               # (the crest drawn by hand, as pixel art (Abdul 2026-11-30): its 5 x 4 cells
            px = f['crestpx'].split(',')                 #  row by row, RRGGBB each, '-' the body's colour)
            for v, h in zip([c for row in CREST for c in row], px):
                cs[v - FIRST] = list(cs[0xA5 - FIRST]) if h == '-' else hx(h)
        for key, v in f.items():                         # (px.XX=RRGGBB: PC colour number XX exactly that, no shading; Abdul's hand
            if key.startswith('px.'):                    #  edits from the Studio's jersey editor, last so they win; '-' the body's)
                cs[int(key[3:], 16) - FIRST] = list(cs[0xA5 - FIRST]) if v == '-' else hx(v)
        out[k] = (out[k][0], side, cs)
    return [r for r in out if r]

if __name__ == '__main__':
    pc = PC(sys.argv[1]); folder, season = sys.argv[2], sys.argv[3]
    teams = list(csv.DictReader(open(os.path.join(folder, 'teams.csv'))))
    with open(os.path.join(folder, 'pcjerseys.csv'), 'w', newline='') as fh:
        w = csv.writer(fh); w.writerow(['team', 'jersey', 'record', 'colours'])
        for t in teams:
            if t['team'] not in uniforms.J[season]: continue
            for name, side, cs in rows(pc, season, t['team'], t['art'], folder):
                w.writerow([t['team'], name, 'home' if side == 0 else 'away', ' '.join('%02X%02X%02X' % tuple(c) for c in cs)])
