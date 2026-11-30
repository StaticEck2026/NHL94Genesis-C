#!/usr/bin/env python3
"""The 2027 NHL All-Star teams (Feb 5-6 2027, UBS Arena: Canada, the United States, Sweden, Finland and the World) added to a 2026-27
roster set, after its 32 NHL teams, not for the cup (Abdul 2026-11-29: "26-27 should get the NHL all star teams"). The rosters are
NHL.com's projected ones (allstar/rosters.csv, July 2026: 9 skaters and 2 goalies a team) until the real ones are named after the
December fan vote. The game wants at least 9 forwards and 6 defensemen, so each team is filled out with its country's best other NHL
players from the 2026 Olympic rosters (olympics/rosters.csv; the World from the other Olympic countries), by their ratings in the set.
A player's ratings and photo are his own from the set (or from the other modern sets when this one missed him). Logos: the flags, and
a globe for the World. Jerseys: the countries' colours (the All-Star jerseys are not out yet).

    allstar.py <NHL95.iso> <set folder> ...      (run again after the set is rebuilt: it replaces the teams it added before)"""
import os, sys; sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import csv, shutil, math, collections, unicodedata
import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
A = HERE + '/allstar/'
SETS = HERE + '/sets/'
ARENA = 'UBS Arena'
SK = 'weight agility speed off_awareness def_awareness shot_power checking handed_fighting stick_handling shot_accuracy endurance shoot_or_pass pass_accuracy aggressiveness'.split()
GK = 'weight agility speed off_awareness def_awareness puck_control unused1 glove_hand unused2 unused3 stick_right stick_left glove_right glove_left'.split()
W_, K = [255, 255, 255], [17, 17, 17]
GOLD, NAVY = [200, 162, 74], [11, 42, 92]
# abbr, name, art team (songs, the playoff tree's banner), home jersey (body, two trims), away jersey, pants, the setup banner's two
# colours, the Olympic countries it fills out from
TEAMS = [
    ('CAN', 'Canada', 'DET', ([213, 43, 30], [K, W_]), (W_, [[213, 43, 30], [213, 43, 30]]), K, ([213, 43, 30], K), ['CAN']),
    ('USA', 'United States', 'NYR', ([10, 34, 80], [W_, [190, 30, 45]]), (W_, [[10, 34, 80], [190, 30, 45]]), [10, 34, 80], ([10, 34, 80], [190, 30, 45]), ['USA']),
    ('SWE', 'Sweden', 'BUF', ([254, 204, 0], [[0, 82, 147], [0, 82, 147]]), ([0, 82, 147], [[254, 204, 0], [254, 204, 0]]), [0, 82, 147], ([0, 82, 147], [254, 204, 0]), ['SWE']),
    ('FIN', 'Finland', 'TOR', ([0, 47, 108], [W_, W_]), (W_, [[0, 47, 108], [0, 47, 108]]), [0, 47, 108], ([0, 47, 108], [0, 94, 184]), ['FIN']),
    ('WLD', 'World', 'PIT', (NAVY, [GOLD, W_]), (W_, [NAVY, GOLD]), NAVY, (NAVY, GOLD), ['CZE', 'SUI', 'GER', 'SVK', 'LAT', 'DEN', 'ITA', 'FRA']),
]
OURS = {t[0] for t in TEAMS}

def key_of(name):
    s = unicodedata.normalize('NFKD', name.replace('ł', 'l').replace('ø', 'o'))
    return ''.join(c for c in s if ord(c) < 128 and not unicodedata.combining(c)).lower().replace('.', '').replace(' ', '').replace('-', '')
def ascii_name(s):
    s = unicodedata.normalize('NFKD', s.replace('ł', 'l').replace('Ł', 'L').replace('ø', 'o').replace('Ø', 'O').replace('ß', 'ss'))
    return ''.join(c for c in s if ord(c) < 128 and not unicodedata.combining(c)).strip()
def read(d, f): return list(csv.DictReader(open(os.path.join(d, f))))
def overall(r, cols): return float(np.mean([int(r[c]) for c in cols if not c.startswith('unused')]))

def strip(dst):
    """the teams this script added before, out again"""
    for fn in ('teams.csv', 'players.csv', 'goalies.csv', 'pictures.csv', 'colours.csv', 'lines.csv', 'pcjerseys.csv'):
        path = os.path.join(dst, fn)
        if not os.path.exists(path): continue
        rows = list(csv.reader(open(path)))
        csv.writer(open(path, 'w', newline='')).writerows([rows[0]] + [r for r in rows[1:] if r and r[0] not in OURS])

def add(dst, pc):
    strip(dst)
    import oly                                            # (its jersey and banner rows: the work folder's cartridge export)
    others = [dst] + [SETS + k for k in ('current', 'deadline', 'opening') if os.path.abspath(SETS + k) != os.path.abspath(dst)]
    P, G = {}, {}                                         # (name -> row, picture, set: the set's own first)
    for d in others:
        pics = {(r['team'], r['number']): r['picture'] for r in read(d, 'pictures.csv')}
        for fn, to in (('players.csv', P), ('goalies.csv', G)):
            for r in read(d, fn):
                if len(r['team']) == 3 and r['team'] not in OURS and r['team'] not in oly.OLY:
                    to.setdefault(key_of(r['name']), (r, pics.get((r['team'], r['number'])), d))
    own = {key_of(r['name']) for r in read(dst, 'players.csv') + read(dst, 'goalies.csv')}
    olympians = collections.defaultdict(list)
    for r in read(HERE + '/olympics', 'rosters.csv'):
        if r['pos'] in ('F', 'D'): olympians[r['country_code']].append(r)
    picked = collections.defaultdict(list)
    for r in read(A, 'rosters.csv'): picked[r['team']].append(r)
    photos = os.path.join(dst, 'art', 'photos')
    nhl = [np.mean(sorted([overall(r, SK) for r in read(dst, 'players.csv') if r['team'] == t['team']], reverse=True)[:9])
           for t in read(dst, 'teams.csv') if t['team'] not in OURS]
    mu, sd = np.mean(nhl), np.std(nhl) or 1
    ct = {r['team']: r for r in csv.DictReader(open(oly.CART + 'teams.csv'))}
    teams, players, goalies, pictures, colours, pcj, report = [], [], [], [], [], [], {}
    for abbr, name, art, home, away, pants, ban, pool in TEAMS:
        used, numbers, overs, fills, missing = set(), set(), [], [], []
        def number(n):
            n = int(n)
            while n in numbers: n = n + 1 if n < 98 else 1
            numbers.add(n); return str(n)
        def photo(pic, d):
            if not pic or not pic.startswith('P'): return None
            if not os.path.exists(os.path.join(photos, pic + '.png')) and os.path.exists(os.path.join(d, 'art', 'photos', pic + '.png')):
                shutil.copy(os.path.join(d, 'art', 'photos', pic + '.png'), os.path.join(photos, pic + '.png'))
                s2 = os.path.join(d, 'art', 'photos', 'colour', pic + '.png')
                if os.path.exists(s2): os.makedirs(os.path.join(photos, 'colour'), exist_ok=True); shutil.copy(s2, os.path.join(photos, 'colour', pic + '.png'))
            return pic if os.path.exists(os.path.join(photos, pic + '.png')) else None
        filling = False
        def skater(row, pic, d, as_d):
            pos = 'D' if as_d else (row['pos'] if row['pos'] != 'D' else 'C')
            num = number(row['number'])
            players.append([abbr, pos, num, ascii_name(row['name'])[:24]] + [row[c] for c in SK])
            pictures.append([abbr, num, photo(pic, d) or 'NoPicSkater1'])
            used.add(key_of(row['name']))
            if not filling: overs.append(overall(row, SK))
        gl = []
        for r in picked[abbr]:                            # (NHL.com's picks)
            src = (G if r['pos'] == 'G' else P).get(key_of(r['name']))
            if not src: missing.append(r['name']); continue
            row, pic, d = src
            if r['pos'] == 'G':
                num = number(row['number'])
                gl.append([abbr, num, ascii_name(row['name'])[:24]] + [row[c] for c in GK] + ['0'])
                pictures.append([abbr, num, photo(pic, d) or 'NoPicGoalie1'])
                used.add(key_of(r['name']))
            else: skater(row, pic, d, r['pos'] == 'D')
        filling = True
        for want_d, need in ((False, 9), (True, 6)):      # (filled out: the country's best other Olympians in the NHL)
            have = sum(1 for p in players if p[0] == abbr and (p[1] == 'D') == want_d)
            cands = []
            for c in pool:
                for r in olympians[c]:
                    k = key_of(r['name'])
                    if (r['pos'] == 'D') != want_d or k in used or k not in P: continue
                    row, pic, d = P[k]
                    cands.append((-overall(row, SK) - (0.5 if k in own else 0), r['name'], row, pic, d))
            for _, nm, row, pic, d in sorted(cands, key=lambda x: (x[0], x[1]))[:max(0, need - have)]:
                skater(row, pic, d, want_d); fills.append(nm)
        gl.sort(key=lambda g: -np.mean([int(x) for x in g[3:3 + len(GK)]]))
        for g, s in zip(gl, (8, 8)): g[-1] = str(s)
        goalies += gl
        z = (np.mean(sorted(overs, reverse=True)[:9]) - mu) / sd   # (the best nine: an NHL team's best nine to measure by)
        c = lambda v, lo, hi: int(min(hi, max(lo, round(v))))
        q = 0.5 * (1 + math.erf(z / 1.6 / math.sqrt(2)))
        q = 0.75 + 0.25 * q                               # (all-stars: every team among the league's best, Canada's strongest)
        teams.append(dict(team=abbr, city=name, nickname=name, arena=ARENA, conference='allstar', art=art,
                          rating=c(40 + 52 * q, 35, 92), offense=c(7 * q, 0, 7), defense=c(7 * (1 - q), 0, 7),
                          pp=c(1 + 3 * q, 1, 4), pk=c(1 + 3 * (1 - q), 1, 4), home=2, away=2, songs=ct[art]['songs'], banner=''))
        colours += oly.style_rows(abbr, art, home, away, pants, ban)
        if pc is not None: pcj += [[abbr] + r for r in oly.pc_rows(pc, art, home, away, pants, abbr)]
        logo = A + f'logos/{abbr}.png' if abbr == 'WLD' else HERE + f'/olympics/logos/{abbr}.png'
        shutil.copy(logo, os.path.join(dst, 'art', 'logos', f'{abbr}.png'))
        if abbr != 'WLD':                                   # (the flag in full colour too: flagart.py)
            os.makedirs(os.path.join(dst, 'art', 'logos', 'rgba'), exist_ok=True)
            shutil.copy(HERE + f'/olympics/logos/rgba/{abbr}.png', os.path.join(dst, 'art', 'logos', 'rgba', f'{abbr}.png'))
        from PIL import Image                               # (a plain centre ice: no NHL team's)
        ice = Image.fromarray(np.zeros((32, 48), np.uint8), 'P'); ice.putpalette(Image.open(os.path.join(dst, 'art', 'ice', 'STL.png')).getpalette())
        ice.save(os.path.join(dst, 'art', 'ice', f'{abbr}.png'))
        report[abbr] = dict(rating=teams[-1]['rating'], missing=missing, filled=fills)
    def append(fn, rows, dict_rows=False):
        path = os.path.join(dst, fn); head = next(csv.reader(open(path)))
        with open(path, 'a', newline='') as fh:
            w = csv.writer(fh)
            for r in rows: w.writerow([r[h] for h in head] if dict_rows else (list(r) + [''] * (len(head) - len(r))))
    append('teams.csv', teams, True); append('players.csv', players); append('goalies.csv', goalies)
    append('pictures.csv', pictures); append('colours.csv', colours)
    if pcj and os.path.exists(os.path.join(dst, 'pcjerseys.csv')): append('pcjerseys.csv', pcj)
    return report

if __name__ == '__main__':
    import pcjerseys
    pc = pcjerseys.PC(sys.argv[1])
    for d in sys.argv[2:]:
        for t, r in add(d, pc).items(): print(d, t, r)
