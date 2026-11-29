#!/usr/bin/env python3
import os, sys; W = os.environ.get('ROSTERS_MODERN_WORK', 'out/rosters-modern'); sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))  # (the work folder: downloads, caches, the sets)
"""Today's line combinations from DailyFaceoff (dailyfaceoff.com/teams/<team>/line-combinations):
the Current set's lines. Each team's page carries its lines as JSON (__NEXT_DATA__); this keeps,
for each team, its players' name, number, position (lw c rw ld rd g1 g2 sk1..5) and group (f1-f4,
d1-d3, pp1 pp2, pk1 pk2, g, ir) in W/dfo.json. DailyFaceoff keeps no past lines, so the Opening
and Deadline sets' lines come from the NHL's shift charts instead (shifts.py)."""
import json, re, subprocess, time

SLUG = {'ANA': 'anaheim-ducks', 'BOS': 'boston-bruins', 'BUF': 'buffalo-sabres', 'CGY': 'calgary-flames',
        'CAR': 'carolina-hurricanes', 'CHI': 'chicago-blackhawks', 'COL': 'colorado-avalanche',
        'CBJ': 'columbus-blue-jackets', 'DAL': 'dallas-stars', 'DET': 'detroit-red-wings', 'EDM': 'edmonton-oilers',
        'FLA': 'florida-panthers', 'LAK': 'los-angeles-kings', 'MIN': 'minnesota-wild', 'MTL': 'montreal-canadiens',
        'NSH': 'nashville-predators', 'NJD': 'new-jersey-devils', 'NYI': 'new-york-islanders', 'NYR': 'new-york-rangers',
        'OTT': 'ottawa-senators', 'PHI': 'philadelphia-flyers', 'PIT': 'pittsburgh-penguins', 'SJS': 'san-jose-sharks',
        'SEA': 'seattle-kraken', 'STL': 'st-louis-blues', 'TBL': 'tampa-bay-lightning', 'TOR': 'toronto-maple-leafs',
        'UTA': 'utah-mammoth', 'VAN': 'vancouver-canucks', 'VGK': 'vegas-golden-knights', 'WSH': 'washington-capitals',
        'WPG': 'winnipeg-jets'}

def page(slug):
    url = f'https://www.dailyfaceoff.com/teams/{slug}/line-combinations'
    for a in range(4):
        r = subprocess.run(['curl', '-sS', '-m', '30', '-A', 'Mozilla/5.0', url], capture_output=True, text=True)
        m = re.search(r'<script id="__NEXT_DATA__" type="application/json">(.*?)</script>', r.stdout, re.S)
        if m: return json.loads(m.group(1))['props']['pageProps']['combinations']
        time.sleep(3 * (a + 1))
    raise SystemExit(f'fail {url}')

if __name__ == '__main__':
    out = {}
    for t, slug in SLUG.items():
        c = page(slug)
        out[t] = dict(updated=c.get('updatedAt'), source=c.get('sourceName'),
                      players=[dict(name=p['name'], num=p.get('jerseyNumber'), pos=p['positionIdentifier'],
                                    group=p['groupIdentifier']) for p in c['players']])
        print(t, out[t]['updated'], len(out[t]['players']), flush=True); time.sleep(1)
    json.dump(out, open(W + '/dfo.json', 'w'), indent=1)
