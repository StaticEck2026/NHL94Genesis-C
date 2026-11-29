#!/usr/bin/env python3
"""The 2026 Olympic men's teams (Milano Cortina, oly/rosters.csv from Wikipedia's team rosters page) added to a
built roster set (opening or deadline): after its 32 NHL teams, not for the cup. An NHL player's ratings are his
own from the set (or from another modern set when the set's games missed him); a player from elsewhere gets an
NHL player's ratings from the point of the set's spread his league's level sits at (a deterministic spread by
name around it). Photos: his NHL one when he has one, else the cartridge's stock picture. Logos: the flags."""
import os, sys; W = os.environ.get('ROSTERS_MODERN_WORK', 'out/rosters-modern'); sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))  # (the work folder: downloads, caches, the sets)
import csv, os, sys, shutil, hashlib, collections
import numpy as np, math
from build import ascii_name, SK, GK, CART
import uniforms

M = W + '/'
O = os.path.dirname(os.path.abspath(__file__)) + '/olympics/'
NATIONS = [  # abbr, name, art team (songs, banner colours), home body, home trim, away trim, pants
    ('CAN', 'Canada', 'MTL', [213, 43, 30], [[255, 255, 255], [0, 0, 0]], [[213, 43, 30], [0, 0, 0]], [0, 0, 0]),
    ('USA', 'United States', 'NYR', [10, 34, 80], [[255, 255, 255], [190, 30, 45]], [[10, 34, 80], [190, 30, 45]], [10, 34, 80]),
    ('SWE', 'Sweden', 'BUF', [0, 82, 147], [[254, 204, 0], [255, 255, 255]], [[0, 82, 147], [0, 82, 147]], [0, 82, 147]),
    ('FIN', 'Finland', 'TOR', [0, 47, 108], [[255, 255, 255], [0, 47, 108]], [[0, 47, 108], [0, 47, 108]], [0, 47, 108]),
    ('CZE', 'Czechia', 'WSH', [215, 20, 26], [[255, 255, 255], [17, 69, 126]], [[215, 20, 26], [17, 69, 126]], [17, 69, 126]),
    ('SUI', 'Switzerland', 'DET', [255, 0, 0], [[255, 255, 255], [0, 0, 0]], [[255, 0, 0], [0, 0, 0]], [0, 0, 0]),
    ('GER', 'Germany', 'CHI', [20, 20, 20], [[221, 0, 0], [255, 206, 0]], [[20, 20, 20], [221, 0, 0]], [20, 20, 20]),
    ('SVK', 'Slovakia', 'STL', [11, 78, 162], [[255, 255, 255], [238, 28, 37]], [[11, 78, 162], [238, 28, 37]], [11, 78, 162]),
    ('LAT', 'Latvia', 'PHI', [158, 48, 57], [[255, 255, 255], [158, 48, 57]], [[158, 48, 57], [158, 48, 57]], [158, 48, 57]),
    ('DEN', 'Denmark', 'CGY', [200, 16, 46], [[255, 255, 255], [200, 16, 46]], [[200, 16, 46], [200, 16, 46]], [0, 0, 0]),
    ('ITA', 'Italy', 'VAN', [0, 82, 165], [[255, 255, 255], [0, 146, 70]], [[0, 82, 165], [206, 43, 55]], [0, 82, 165]),
    ('FRA', 'France', 'NYR', [0, 35, 149], [[255, 255, 255], [237, 41, 57]], [[0, 35, 149], [237, 41, 57]], [0, 35, 149]),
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

def key_of(name): return ascii_name(name).lower().replace('.', '').replace(' ', '').replace('-', '')
def jitter(name, k=0.06): return (int(hashlib.md5(name.encode()).hexdigest()[:8], 16) / 0xFFFFFFFF - 0.5) * 2 * k

def read(d, f): return list(csv.DictReader(open(os.path.join(d, f))))

def add(dst, key):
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
    for abbr, name, art, body, htrim, atrim, pants in NATIONS:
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
        home = dict(body=body, trim=htrim); away = dict(body=[255, 255, 255], trim=atrim)
        colours.append([abbr, 'home', ' '.join('%04X' % w for w in uniforms.palette(art, home, pants))])
        colours.append([abbr, 'away', ' '.join('%04X' % w for w in uniforms.palette(art, away, pants))])
        second = next((t for t in htrim if not uniforms.white(t)), [255, 255, 255])   # (the banners: its colours, not its art team's)
        m = list(uniforms.CART[(art, 'matchup')]); m[1], m[2] = uniforms.q(body), uniforms.q(second)
        m2 = list(uniforms.CART[(art, 'matchup2')]); m2[3], m2[4] = m[1], m[2]
        colours.append([abbr, 'matchup', ' '.join('%04X' % w for w in m)])
        colours.append([abbr, 'matchup2', ' '.join('%04X' % w for w in m2)])
        shutil.copy(O + f'logos/{abbr}.png', os.path.join(dst, 'art', 'logos', f'{abbr}.png'))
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
    for key in sys.argv[1:]:
        print(key, add(M + 'sets/' + key, key))
