#!/usr/bin/env python3
"""The 2026 Olympic men's teams (Milano Cortina, oly/rosters.csv from Wikipedia's team rosters page) added to a
built roster set (opening or deadline): after its 32 NHL teams, not for the cup. An NHL player's ratings are his
own from the set (or from another modern set when the set's games missed him); a player from elsewhere gets an
NHL player's ratings from the point of the set's spread his league's level sits at (a deterministic spread by
name around it). Photos: his NHL one when he has one, else the cartridge's stock picture. Logos: the flags."""
import os, sys; W = os.environ.get('ROSTERS_MODERN_WORK', 'out/rosters-modern'); sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))  # (the work folder: downloads, caches, the sets)
import csv, os, sys, shutil, hashlib, collections
import numpy as np, math
CART = W + '/cart/'                                       # (build.py's; it is imported where a set is built: add)
import uniforms

M = W + '/'
O = os.path.dirname(os.path.abspath(__file__)) + '/olympics/'
# abbr, name, art team (songs; the playoff tree's banner, whose two bands are the cartridge's: the nearest to the country's colours),
# home (dark) jersey (body, two trims), away jersey (body, two trims), pants, the setup banner's two colours (darker first). The 2026
# Olympic jerseys (NHL.com, Dec 11 2025: each team's colours; Sweden's yellow, Germany's yellow away), Abdul 2026-11-29
R, K, W_, N_ = [200, 16, 46], [17, 17, 17], [255, 255, 255], [10, 34, 80]
NATIONS = [
    ('CAN', 'Canada', 'DET', ([213, 43, 30], [K, W_]), (W_, [[213, 43, 30], [213, 43, 30]]), K, ([213, 43, 30], K)),
    ('USA', 'United States', 'NYR', (N_, [W_, [190, 30, 45]]), (W_, [N_, [190, 30, 45]]), N_, (N_, [190, 30, 45])),
    ('SWE', 'Sweden', 'BUF', ([254, 204, 0], [[0, 82, 147], [0, 82, 147]]), ([0, 82, 147], [[254, 204, 0], [254, 204, 0]]), [0, 82, 147], ([0, 82, 147], [254, 204, 0])),
    ('FIN', 'Finland', 'TOR', ([0, 47, 108], [W_, W_]), (W_, [[0, 47, 108], [0, 47, 108]]), [0, 47, 108], ([0, 47, 108], [0, 94, 184])),
    ('CZE', 'Czechia', 'WSH', ([215, 20, 26], [W_, [17, 69, 126]]), (W_, [[17, 69, 126], [215, 20, 26]]), [17, 69, 126], ([17, 69, 126], [215, 20, 26])),
    ('SUI', 'Switzerland', 'DET', ([218, 41, 28], [W_, W_]), (W_, [[218, 41, 28], [218, 41, 28]]), [218, 41, 28], ([218, 41, 28], [218, 41, 28])),
    ('GER', 'Germany', 'BOS', ([20, 20, 20], [[255, 206, 0], [221, 0, 0]]), ([255, 206, 0], [[20, 20, 20], [221, 0, 0]]), [20, 20, 20], ([20, 20, 20], [255, 206, 0])),
    ('SVK', 'Slovakia', 'QUE', ([11, 78, 162], [W_, [238, 28, 37]]), (W_, [[11, 78, 162], [238, 28, 37]]), [11, 78, 162], ([11, 78, 162], [238, 28, 37])),
    ('LAT', 'Latvia', 'DET', ([158, 48, 57], [W_, W_]), (W_, [[158, 48, 57], [158, 48, 57]]), [158, 48, 57], ([158, 48, 57], [158, 48, 57])),
    ('DEN', 'Denmark', 'DET', ([200, 16, 46], [W_, W_]), (W_, [[200, 16, 46], [200, 16, 46]]), [200, 16, 46], ([200, 16, 46], [200, 16, 46])),
    ('ITA', 'Italy', 'TOR', ([0, 82, 165], [W_, [0, 146, 70]]), (W_, [[0, 82, 165], [0, 146, 70]]), [0, 82, 165], ([0, 82, 165], [0, 146, 70])),
    ('FRA', 'France', 'MTL', ([0, 35, 149], [W_, [237, 41, 57]]), (W_, [[0, 35, 149], [237, 41, 57]]), [0, 35, 149], ([0, 35, 149], [237, 41, 57])),
]
OLY = {n[0] for n in NATIONS}
ARENA = 'Milano Santagiulia Arena'
# a league's level: the point of the set's spread (0 its lowest, 1 its best) its players sit at
TIER = [
    (0.35, 'Anaheim Boston Buffalo Calgary Carolina Chicago Colorado Columbus Dallas Detroit Edmonton Florida Los Montreal Nashville '
           'New Ottawa Philadelphia Pittsburgh San Seattle St. Tampa Toronto Utah Vancouver Vegas Washington Winnipeg Minnesota Wild'),
    (0.30, 'Spartak Severstal Lokomotiv Avtomobilist'),
    (0.25, 'Iowa Syracuse Bakersfield Abbotsford Providence Grand Coachella Belleville Duluth ZSC Davos Lausanne Zug Genève Fribourg '
           'Lugano Ambrì Kloten Rapperswil Brynäs Färjestad Skellefteå Leksands HV71'),
    (0.18, 'Kärpät Jukurit JYP TPS KalPa Tappara Pelicans Vaasan Ässät Pardubice Sparta Kometa Tygři Třinec Mountfield Litvínov '
           'Olomouc Vítkovice Karlovy Plzeň Kladno Budějovice Eisbären München Mannheim Kölner Fischtown Iserlohn Schwenninger SCL'),
]
def tier(club):
    w = club.replace('-', ' ').split()
    if club.startswith('Minnesota Duluth'): return 0.25
    for p, names in TIER:
        if any(x in w for x in names.split()): return p
    return 0.08

def key_of(name):
    from build import ascii_name
    return ascii_name(name).lower().replace('.', '').replace(' ', '').replace('-', '')
def jitter(name, k=0.06): return (int(hashlib.md5(name.encode()).hexdigest()[:8], 16) / 0xFFFFFFFF - 0.5) * 2 * k

def read(d, f): return list(csv.DictReader(open(os.path.join(d, f))))

def style_rows(abbr, art, home, away, pants, ban):
    """the nation's colours.csv rows: its home and away jerseys on its art team's palette, and the banners' two colours"""
    out = []
    for name, (b, t) in (('home', home), ('away', away)):
        out.append([abbr, name, ' '.join('%04X' % w for w in uniforms.palette(art, dict(body=b, trim=t), pants))])
    m = list(uniforms.CART[(art, 'matchup')]); m[1], m[2] = uniforms.q(ban[0]), uniforms.q(ban[1])
    m2 = list(uniforms.CART[(art, 'matchup2')]); m2[3], m2[4] = m[1], m[2]
    out.append([abbr, 'matchup', ' '.join('%04X' % w for w in m)])
    out.append([abbr, 'matchup2', ' '.join('%04X' % w for w in m2)])
    return out

# the parts the trims do not give (the 2026 Olympic jerseys: NHL.com, olympic.ca, Daily Faceoff; Abdul 2026-11-30): a jersey's
# shoulders (yoke) where they are not its body's colour
YOKE = {('CZE', 'home'): [17, 69, 126], ('CZE', 'away'): [215, 20, 26]}

def design(abbr, name, body, trim, pants):
    """a nation's jersey as pcjerseys.painted draws it: the body, its shoulders, the sleeves' and the waist's stripes in its two trims
    (the first, the second, the first), the pants, the socks in the body's colour with the jersey's stripes, the helmet the pants'"""
    t1, t2 = trim
    st = [t1, t2, t1]
    return dict(upper=body, sleeve=st, cuff=body, yoke=YOKE.get((abbr, name)), body=body, waist=st, pants=pants, pstripes=None,
                sock_base=body, sock=[t1, t2], helmet=pants, piping=None)

def pc_rows(pc, art, home, away, pants, abbr=None):
    """the nation's pcjerseys.csv rows (NHL 95 PC's sprites): each part painted in the nation's colours (not the art team's design,
    whose yoke and crest made Czechia's a Washington jersey: Abdul 2026-11-30), on the art team's record nearest its lightness,
    the flag for the crest"""
    import pcjerseys as P
    t = P.PCN.index(art); light = [P.lum(pc.body(s, t)) for s in (0, 1)]; out = []
    for name, (b, tr) in (('home', home), ('away', away)):
        side = min((0, 1), key=lambda s: abs(light[s] - P.lum(b)))
        cs = P.painted(pc, art, side, design(abbr, name, b, tr, pants))
        c = flag_crest(abbr, b) if abbr else None
        if c is not None:
            for r in range(4):
                for k in range(5): cs[P.CREST[r][k] - P.FIRST] = [int(round(x)) for x in c[r, k]]
        out.append([name, 'home' if side == 0 else 'away', ' '.join('%02X%02X%02X' % tuple(c) for c in cs)])
    return out

def flag_crest(abbr, body):
    """the chest's 5 x 4 crest from the nation's flag (olympics/logos), as pcjerseys.crest averages a logo"""
    import pcjerseys as P, tempfile
    f = O + 'logos/' + abbr + '.png'
    if not os.path.exists(f): return None
    with tempfile.TemporaryDirectory() as d:
        for sub in ('dark', 'rgba'):
            os.makedirs(os.path.join(d, 'art', 'logos', sub)); shutil.copy(f, os.path.join(d, 'art', 'logos', sub, abbr + '.png'))
        return P.crest(d, abbr, 'home', body)

def restyle(dst, pc=None):
    """an existing set's nations (teams.csv's art and songs, colours.csv's rows, pcjerseys.csv's rows with pc) from NATIONS, in place"""
    ct = {r['team']: r for r in csv.DictReader(open(CART + 'teams.csv'))}
    N = {n[0]: n for n in NATIONS}
    path = os.path.join(dst, 'teams.csv'); rows = list(csv.reader(open(path))); h = rows[0]
    for r in rows[1:]:
        if r and r[0] in N:
            r[h.index('art')] = N[r[0]][2]; r[h.index('songs')] = ct[N[r[0]][2]]['songs']
    csv.writer(open(path, 'w', newline='')).writerows(rows)
    path = os.path.join(dst, 'colours.csv'); rows = list(csv.reader(open(path))); h = rows[0]
    keep = [r for r in rows[1:] if r and r[0] not in N]
    for a, n in N.items():
        keep += [r + [''] * (len(h) - len(r)) for r in style_rows(a, n[2], n[3], n[4], n[5], n[6])]
    csv.writer(open(path, 'w', newline='')).writerows([h] + keep)
    if pc is not None:
        path = os.path.join(dst, 'pcjerseys.csv'); rows = list(csv.reader(open(path))); h = rows[0]
        keep = [r for r in rows[1:] if r and r[0] not in N]
        for a, n in N.items():
            keep += [[a] + r for r in pc_rows(pc, n[2], n[3], n[4], n[5], a)]
        csv.writer(open(path, 'w', newline='')).writerows([h] + keep)


def add(dst, key):
    from build import ascii_name, SK, GK                  # (needs the work folder's downloads: dressed.json ...)
    sets = [M + 'sets/' + k for k in ([key] + [k for k in ('deadline', 'opening', 'current') if k != key])]
    # the NHL players' rows (and pictures) in the sets, the set's own first
    P, G, PIC = {}, {}, {}
    for d in sets:
        pics = {(r['team'], r['number']): r['picture'] for r in read(d, 'pictures.csv')}
        for r in read(d, 'players.csv'):
            if r['team'] in OLY: continue
            P.setdefault(key_of(r['name']), (r, pics.get((r['team'], r['number'])), d))
        for r in read(d, 'goalies.csv'):
            if r['team'] in OLY: continue
            G.setdefault(key_of(r['name']), (r, pics.get((r['team'], r['number'])), d))
    own_p, own_g = [r for r in read(dst, 'players.csv') if r['team'] not in OLY], [r for r in read(dst, 'goalies.csv') if r['team'] not in OLY]
    def overall(r, cols): return np.mean([int(r[c]) for c in cols if not c.startswith('unused')])
    spread = {pos: sorted(([r for r in own_p if (r['pos'] == 'D') == (pos == 'D')] if pos != 'G' else own_g),
                          key=lambda r: overall(r, SK if pos != 'G' else GK)) for pos in ('F', 'D', 'G')}
    def template(pos, p):
        s = spread[pos]; return s[int(round(min(1, max(0, p)) * (len(s) - 1)))]
    roster = collections.defaultdict(list)
    for r in csv.DictReader(open(O + 'rosters.csv')):
        if r['pos'] != 'COACH': roster[r['country_code']].append(r)
    teams, players, goalies, pictures, colours, report = [], [], [], [], [], {}
    nhl_over = [np.mean(sorted([overall(r, SK) for r in own_p if r['team'] == t['team']], reverse=True)[:18]) for t in read(dst, 'teams.csv')]
    mu, sd = np.mean(nhl_over), np.std(nhl_over) or 1
    photos_dir = os.path.join(dst, 'art', 'photos')
    for abbr, name, art, (body, htrim), (abody, atrim), pants, ban in NATIONS:
        found = 0; overs = []; cycle = ['C', 'LW', 'RW']; ci = 0
        for r in roster[abbr]:
            nm = ascii_name(r['name'])[:24]; k = key_of(r['name']); num = r['number']
            src = (G if r['pos'] == 'G' else P).get(k)
            if src:
                row, pic, d = src; found += 1
                if pic and pic.startswith('P') and not os.path.exists(os.path.join(photos_dir, pic + '.png')) and os.path.exists(os.path.join(d, 'art', 'photos', pic + '.png')):
                    shutil.copy(os.path.join(d, 'art', 'photos', pic + '.png'), os.path.join(photos_dir, pic + '.png'))
                    for sub in ('colour',):
                        s2 = os.path.join(d, 'art', 'photos', sub, pic + '.png')
                        if os.path.exists(s2): os.makedirs(os.path.join(photos_dir, sub), exist_ok=True); shutil.copy(s2, os.path.join(photos_dir, sub, pic + '.png'))
                pic = pic if pic and os.path.exists(os.path.join(photos_dir, pic + '.png')) else None
            else:
                row = template(r['pos'] if r['pos'] != 'F' else 'F', tier(r['club']) + jitter(nm)); pic = None
            if r['pos'] == 'G':
                goalies.append([abbr, num, nm] + [row[c] for c in GK] + ['0'])
                pictures.append([abbr, num, pic or 'NoPicGoalie1'])
            else:
                pos = row['pos'] if src else ('D' if r['pos'] == 'D' else cycle[ci % 3])
                if not src and r['pos'] != 'D': ci += 1
                if r['pos'] == 'D': pos = 'D'
                elif pos == 'D': pos = 'C'
                players.append([abbr, pos, num, nm] + [row[c] for c in SK])
                pictures.append([abbr, num, pic or 'NoPicSkater1'])
                overs.append(overall(row, SK))
        gl = [g for g in goalies if g[0] == abbr]           # (starts: the best most)
        gl.sort(key=lambda g: -np.mean([int(x) for x in g[3:3 + len(GK)]]))
        for g, s in zip(gl, (12, 3, 1, 1)): g[-1] = str(s)
        z = (np.mean(sorted(overs, reverse=True)[:18]) - mu) / sd
        c = lambda v, lo, hi: int(min(hi, max(lo, round(v))))
        q = 0.5 * (1 + math.erf(z / 1.6 / math.sqrt(2)))       # (its place among NHL teams, the best past them all)
        ct = {r['team']: r for r in csv.DictReader(open(CART + 'teams.csv'))}[art]
        teams.append(dict(team=abbr, city=name, nickname=name, arena=ARENA, conference='olympic', art=art,
                          rating=c(40 + 52 * q, 35, 92), offense=c(7 * q, 0, 7), defense=c(7 * (1 - q), 0, 7),
                          pp=c(1 + 3 * q, 1, 4), pk=c(1 + 3 * (1 - q), 1, 4), home=2, away=2, songs=ct['songs'], banner=''))
        colours += style_rows(abbr, art, (body, htrim), (abody, atrim), pants, ban)
        shutil.copy(O + f'logos/{abbr}.png', os.path.join(dst, 'art', 'logos', f'{abbr}.png'))
        from PIL import Image                               # (a plain centre ice: no NHL team's, Abdul 2026-11-29)
        ice = Image.fromarray(np.zeros((32, 48), np.uint8), 'P'); ice.putpalette(Image.open(os.path.join(dst, 'art', 'ice', 'STL.png')).getpalette())
        ice.save(os.path.join(dst, 'art', 'ice', f'{abbr}.png'))
        report[abbr] = (found, len(roster[abbr]), teams[-1]['rating'], round(float(z), 2))
    def append(fn, rows, dict_rows=False):
        path = os.path.join(dst, fn); head = next(csv.reader(open(path)))
        with open(path, 'a', newline='') as fh:
            w = csv.writer(fh)
            for r in rows: w.writerow([r[h] for h in head] if dict_rows else r)
    append('teams.csv', teams, True); append('players.csv', players); append('goalies.csv', goalies)
    append('pictures.csv', pictures); append('colours.csv', colours)
    return report

if __name__ == '__main__':
    if sys.argv[1:2] == ['--restyle']:                    # (--restyle <NHL95.iso> <set folder> ...: the nations' jerseys and banners again)
        import pcjerseys
        pc = pcjerseys.PC(sys.argv[2])
        for d in sys.argv[3:]: restyle(d, pc); print('restyled', d)
    else:
        for key in sys.argv[1:]:
            print(key, add(M + 'sets/' + key, key))
