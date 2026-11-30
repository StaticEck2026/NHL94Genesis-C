#!/usr/bin/env python3
"""Each team's jerseys (uni/jerseys.json, read from nhluniforms.com) as the game's jersey palettes: colours.csv rows home, away and
alt1 ... (the select-sides screen's alternate jerseys), on the art team's palette (skin, stick, gloves kept). The cartridge's sprite
colours (found by painting each index): 3-5 pants (outline, shade, main), 8-9 the stripes (shade, main), 10 the second stripe,
11-13 the jersey (light, main, dark)."""
import os, sys; W = os.environ.get('ROSTERS_MODERN_WORK', 'out/rosters-modern'); sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))  # (the work folder: downloads, caches, the sets)
import json, csv, sys
J = json.load(open(W + '/uni/jerseys.json'))
SPECIALS = json.load(open(W + '/uni/specials.json')) if os.path.exists(W + '/uni/specials.json') else {}
ALTS = 8                                                 # (native/rosters.c's ALTS)
CART = {(r['team'], r['palette']): [int(w, 16) for w in r['colours'].split()] for r in csv.DictReader(open(W + '/cart/colours.csv'))}

def q(rgb):
    m = max(rgb)                                         # (a weak channel of a strong colour rounds down: red stays red, not orange)
    lv = [min(7, max(0, int(round(c / 255 * 7 - (0.4 if c < m * 0.5 else 0))))) * 2 for c in rgb]
    return lv[2] << 8 | lv[1] << 4 | lv[0]
def scale(rgb, k): return [min(255, c * k) for c in rgb]
def lum(c): return 0.299 * c[0] + 0.587 * c[1] + 0.114 * c[2]
def dist(a, b): return sum((x - y) ** 2 for x, y in zip(a, b)) ** 0.5
def white(c): return min(c) > 200
def black(c): return max(c) < 60

def body3(b):
    if white(b): return q(scale(b, .8)), 0xEEE, q(scale(b, .64))
    if black(b): return 0x444, 0x222, 0x000
    m = q(b); l = q(scale(b, .8)); d = q(scale(b, .6))      # (11 a step darker than the main, 13 darker still: the cartridge's own
    if l == m: l = q(scale(b, .7))                           #  jerseys, e.g. Detroit's red 0008 000A 0006; Abdul 2026-11-29)
    if d == l: d = q(scale(b, .45))
    if d == l: d = 0x000
    return l, m, d

def stripes_rgb(body, trim):
    """the two stripe colours (the first, the second) a jersey's trim gives"""
    def midgrey(t): return max(t) - min(t) < 25 and 50 < lum(t) < 200      # (anti-aliasing between the jersey and white or black)
    ok = [t for t in trim if dist(t, body) > 90 and not (abs(lum(t) - lum(body)) < 40 and dist(t, body) < 130)]
    ok = [t for t in ok if not midgrey(t)] + [t for t in ok if midgrey(t)]
    a = ok[0] if ok else ([0, 0, 0] if lum(body) > 128 else [255, 255, 255])
    rest = [t for t in ok[1:] if dist(t, a) > 90]
    return a, (rest[0] if rest else a)

def stripes(body, trim):
    a, b = stripes_rgb(body, trim)
    def two(c):
        if black(c): return 0x000, 0x222
        if white(c): return 0xCCC, 0xEEE
        return q(scale(c, .7)), q(c)
    s8, s9 = two(a)
    return s8, s9, (0x222 if black(b) else q(b))

def pants3(p):
    if black(p): return 0x000, 0x000, 0x222
    return 0x000, q(scale(p, .6)), q(p)

def palette(art, jersey, pants):
    c = list(CART[(art, 'home')])
    c[3], c[4], c[5] = pants3(pants)
    c[8], c[9], c[10] = stripes(jersey['body'], jersey['trim'])
    c[11], c[12], c[13] = body3(jersey['body'])
    return c

def jerseys(season, team):
    """home, away, then the alternates (the whitest is away; home the first of the others)"""
    js = J[season][team]['jerseys']
    away = max(range(len(js)), key=lambda i: (white(js[i]['body']), lum(js[i]['body']) - (max(js[i]['body']) - min(js[i]['body']))))
    rest = [i for i in range(len(js)) if i != away]
    return js[rest[0]], js[away], [js[i] for i in rest[1:]]

# teams whose main jerseys are the cartridge's 1993-94 ones (Abdul 2026-11-28): its away (dark) is now home, its home (white)
# away; the Islanders' waist stripes the other way round; Vancouver's black, yellow and red is its third now
SAME = {'BOS': 'BOS', 'BUF': 'BUF', 'CGY': 'CGY', 'CHI': 'CHI', 'DET': 'DET', 'EDM': 'EDM', 'LAK': 'LA', 'MTL': 'MTL', 'NJD': 'NJ',
        'NYI': 'NYI', 'NYR': 'NYR', 'OTT': 'OTW', 'PHI': 'PHI', 'TOR': 'TOR'}
def shade(w): return sum(min(14, int(round(((w >> s) & 15) * .7 / 2)) * 2) << s for s in (0, 4, 8))
def flip_stripes(c):
    c = list(c); c[9], c[10] = c[10], c[9]; c[8] = shade(c[9]); return c

def rows(season, team, art):
    """home, away, alt1 ... (the main picture's), then the season's special jerseys (specials.py), at most ALTS alternates"""
    out = main_rows(season, team, art)
    for j in SPECIALS.get(season, {}).get(team, []):
        pal = palette(art, j, j['pants'])
        if all(pal != o[2] for o in out) and len(out) - 2 < ALTS: out.append((team, f'alt{len(out) - 1}', pal))
    return out

def sources(season, team, art):
    """{a row's 16 colours (tuple): its jersey's body, stripes and pants in full colour, and where its picture is (row: of the main
    picture; file: a special's)} for the rows made from nhluniforms.com's pictures (pcjerseys.py: the PC's jerseys); a row from the
    cartridge's colours has none"""
    out = {}; p = J[season][team]['pants']
    for j, pants, at in [(x, x.get('pants', p), dict(row=i)) for i, x in enumerate(J[season][team]['jerseys'])] + [(x, x['pants'], dict(file=x['file'])) for x in SPECIALS.get(season, {}).get(team, []) if 'file' in x]:
        a, b = stripes_rgb(j['body'], j['trim'])
        out.setdefault(tuple(palette(art, j, pants)), dict(body=list(j['body']), s1=list(a), s2=list(b), pants=list(pants), **at))
    return out

def special_rows(season, team, art):
    """{altN: its special jersey (specials.json's: name, file, body, trim, pants)}"""
    out = main_rows(season, team, art); got = {}
    for j in SPECIALS.get(season, {}).get(team, []):
        pal = palette(art, j, j['pants'])
        if all(pal != o[2] for o in out) and len(out) - 2 < ALTS:
            out.append((team, f'alt{len(out) - 1}', pal)); got[out[-1][1]] = j
    return got

def names(season, team, art):
    """{altN: its name on the select-sides screen} for the special jerseys (the main picture's alternates have none: \"Alternate\")"""
    out = {k: j['name'] for k, j in special_rows(season, team, art).items()}
    last = None
    if season in REMIX:                                      # (the main picture's last row: that season's Hometown Remix jersey)
        import jerseys
        m = jerseys.main_img(season, jerseys.NICK[team]) if team in jerseys.NICK else None
        last = m.height // 225 - 1 if m is not None and m.height % 225 == 0 else None
    for _, k, pal in main_rows(season, team, art):          # (a main picture's alternate with a name of its own)
        r = (source(season, team, art, k, pal) or {}).get('row')
        if k.startswith('alt') and (season, team, r) in ALT_NAMES: out[k] = ALT_NAMES[(season, team, r)]
        elif k.startswith('alt') and k not in out and r is not None and r == last: out[k] = REMIX[season]
    return out

# the seasons whose main pictures end with the team's Hometown Remix jersey (all 32 teams in 2026-27, NHL.com; Abdul 2026-11-30)
REMIX = {'2026-27': 'Hometown Remix'}

# the main picture's alternates by name, (season, team, picture row from 0): Abdul 2026-11-29
ALT_NAMES = {('2026-27', 'FLA', 2): 'Hometown Remix', ('2026-27', 'VGK', 2): 'Hometown Remix'}

# a jersey made from a given row of the main picture (season, team): {jersey: row from 0}. Dallas 2026-27: its plain white away, its
# neon green Hometown Remix an alternate; Detroit 2026-27: its HOCKEYTOWN crest Remix an alternate, though coloured as its home (Abdul 2026-11-30)
ROW = {('2026-27', 'DAL'): {'away': 2, 'alt2': 3}, ('2026-27', 'DET'): {'alt2': 3}}

def source(season, team, art, name, pal):
    """the sources() entry of a jersey (by its row in ROW, else by its colours)"""
    r = ROW.get((season, team), {}).get(name)
    if r is None: return sources(season, team, art).get(tuple(pal))
    j = J[season][team]['jerseys'][r]; a, b = stripes_rgb(j['body'], j['trim'])
    return dict(body=list(j['body']), s1=list(a), s2=list(b), pants=list(j.get('pants', J[season][team]['pants'])), row=r)

def main_rows(season, team, art):
    out = main_rows0(season, team, art)
    for k, r in ROW.get((season, team), {}).items():
        j = J[season][team]['jerseys'][r]; pal = palette(art, j, j.get('pants', J[season][team]['pants']))
        out = [(t, n, pal if n == k else p) for t, n, p in out]
        if k not in [n for _, n, _ in out]: out.append((team, k, pal))
    return out

def main_rows0(season, team, art):
    home, away, alts = jerseys(season, team)
    if team in SAME:
        h, a = list(CART[(SAME[team], 'away')]), list(CART[(SAME[team], 'home')])
        if team == 'NYI': h, a = flip_stripes(h), flip_stripes(a)
        out = [(team, 'home', h), (team, 'away', a)]
        p = J[season][team]['pants']
        for x in alts:                                   # (its alternates: nhluniforms.com's, unless one is the old home or away)
            pal = palette(art, x, x.get('pants', p))
            if all(pal != o[2] for o in out) and dist(x['body'], home['body']) > 40 and len(out) < 5: out.append((team, f'alt{len(out) - 1}', pal))
        for x in alts:                                   # (then those the colour of its home, gold fringe or other trim: after, so the
            pal = palette(art, x, x.get('pants', p))                     #  alternates numbered before keep their numbers; Abdul 2026-11-29)
            if all(pal != o[2] for o in out) and len(out) - 2 < ALTS: out.append((team, f'alt{len(out) - 1}', pal))
        return out
    p = J[season][team]['pants']
    out = [(team, 'home', palette(art, home, home.get('pants', p))), (team, 'away', palette(art, away, away.get('pants', p)))]
    if team == 'VAN':                                    # (its black one: the cartridge's away)
        alts = [x for x in alts if not black(x['body'])]
        out.append((team, 'alt1', list(CART[('VAN', 'away')])))
    for a in alts:                                       # (an alternate that looks as home or away, or another alternate, is not one)
        pal = palette(art, a, a.get('pants', p))
        if all(pal != o[2] for o in out) and sum(1 for o in out if o[1].startswith('alt')) < 3: out.append((team, f'alt{sum(1 for o in out if o[1].startswith("alt")) + 1}', pal))
    return out

def fix_list(season, team):
    """Abdul's fixes (jerseyfixes.txt) for this team that season: [(jersey, {what: value})]"""
    out = []
    for line in open(os.path.join(os.path.dirname(os.path.abspath(__file__)), 'jerseyfixes.txt')):
        f = line.split()
        if line.startswith('#') or len(f) < 4 or f[0] != season or f[1] != team: continue
        out.append((f[2], dict(x.split('=', 1) if '=' in x else (x, '') for x in f[3:])))
    return out

def hexrgb(h): return [int(h[i:i + 2], 16) for i in (0, 2, 4)]
def cream_gen(w, c):
    """a cartridge colour, its white (or light grey) made the cream c, as light"""
    r, g, b = w & 15, (w >> 4) & 15, (w >> 8) & 15
    if min(r, g, b) < 10 or max(r, g, b) - min(r, g, b) > 2: return w
    return q(c) if max(r, g, b) >= 12 else q(scale(c, .8))

def fixed(season, team, rows):
    """the colours.csv rows (uniforms.rows) with Abdul's fixes (jerseyfixes.txt)"""
    out = []; fx = {}
    for n, f in fix_list(season, team): fx.setdefault(n, {}).update(f)   # (a jersey's lines, all of them)
    for t, n, pal in rows:
        f = fx.get(n)
        if f is None: out.append((t, n, pal)); continue
        if 'drop' in f: continue
        pal = list(pal)
        if 'like' in f:
            k, dark = f['like'].split(':')
            a, b = CART[(k, 'away')], CART[(k, 'home')]               # (the cartridge's dark one, its light one)
            if lum(g2(a[12])) > lum(g2(b[12])): a, b = b, a
            src = a if dark == 'dark' else b
            pal[3:6] = src[3:6]; pal[8:14] = src[8:14]
        if 'cream' in f: pal[3:6] = [cream_gen(w, hexrgb(f['cream'])) for w in pal[3:6]]; pal[8:14] = [cream_gen(w, hexrgb(f['cream'])) for w in pal[8:14]]
        if 'pants' in f: pal[3], pal[4], pal[5] = pants3(hexrgb(f['pants']))
        for k, v in f.items():
            if k.startswith('gen.'): pal[int(k[4:])] = q(hexrgb(v)) if len(v) == 6 else int(v, 16)   # (RRGGBB: the nearest)
        out.append((t, n, pal))
    return out
def g2(w): return [(w & 15) * 255 / 14, ((w >> 4) & 15) * 255 / 14, ((w >> 8) & 15) * 255 / 14]

if __name__ == '__main__':
    for t in sys.argv[2:]:
        for r in rows(sys.argv[1], t, 'TOR'): print(r[0], r[1], ' '.join('%04X' % w for w in r[2]))
