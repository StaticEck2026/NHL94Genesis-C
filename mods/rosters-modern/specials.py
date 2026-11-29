#!/usr/bin/env python3
"""Each team's special jerseys of a season (Abdul 2026-11-29: Stadium Series, Winter Classic, Heritage Classic, centennial,
anniversary throwbacks, St. Pats ...): nhluniforms.com's season page for the team (jerseys.py's download) shows them as
<Team>Special<N>.png, 230 x 120 (the front, the back, the pants, the helmet and a sock on a grey ground). Read here as
jerseys.py reads the main picture: the body, the trim colours, the pants. uni/specials.json: {season: {team: [{name, file,
body, trim, pants}]}}. A special whose picture is not a jersey (a close-up) is given by hand in HAND."""
import os, sys; W = os.environ.get('ROSTERS_MODERN_WORK', 'out/rosters-modern'); sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import re, json, glob, urllib.request
import numpy as np
from PIL import Image
from jerseys import NICK, cols

D = W + '/uni/'
# each special's name on the select-sides screen (at most 23 letters), by its picture
NAMES = {
    ('2025-26', 'COL'): 'Nordiques', ('2025-26', 'STL'): '1990s Throwback', ('2025-26', 'BOS'): 'Stadium Series',
    ('2025-26', 'CAR'): 'Whalers', ('2025-26', 'TBL'): 'Stadium Series', ('2025-26', 'TOR'): 'St. Pats',
    ('2025-26', 'FLA'): 'Winter Classic', ('2025-26', 'NYR'): 'Centennial', ('2025-26', 'SJS'): '35th Anniv.',
    ('2025-26', 'MIN'): '25th Anniv.',
    ('2026-27', 'CHI'): 'Centennial', ('2026-27', 'STL'): '1990s Throwback', ('2026-27', 'MTL'): 'Heritage Classic',
    ('2026-27', 'CGY'): 'C of Red', ('2026-27', 'VGK'): 'Original Grey', ('2026-27', 'CAR'): 'Whalers',
    ('2026-27', 'WPG'): 'Heritage Classic', ('2026-27', 'TOR'): 'St. Pats', ('2026-27', 'NYR'): 'Centennial'}
# specials with no jersey picture of their own: (season, team) -> extra jerseys, as {name, body, trim, pants} (the Rangers' 2026
# Winter Classic white, a vintage white of their centennial throwback: its colours as Abdul's handcrafted PC jersey has them)
HAND = {('2025-26', 'NYR'): [dict(name='Winter Classic', body=[255, 246, 218], trim=[[0, 125, 230], [222, 36, 0]], pants=[202, 32, 0])]}
# a picture that is a close-up, not a jersey: its colours by hand (the Blackhawks' centennial: red, white numbers trimmed gold)
CLOSE = {('2026-27', 'CHI'): dict(body=[200, 30, 30], trim=[[250, 250, 250], [210, 160, 40]], pants=[10, 10, 10])}

def specials_of(season, nick):
    h = open(f'{D}{season}/{nick}.html', encoding='latin1').read()
    return re.findall(r'src="(/%s/Images/%sSpecial\d+\.png)"' % (nick, nick), h)

def fetch(season, nick, url):
    f = f'{D}{season}/{nick}_{url.rsplit("/", 1)[1]}'
    if not os.path.exists(f):
        req = urllib.request.Request('https://www.nhluniforms.com' + url, headers={'User-Agent': 'Mozilla/5.0'})
        open(f, 'wb').write(urllib.request.urlopen(req, timeout=30).read())
    return f

def ground(a):
    """the grey ground: each row's colour at the right edge"""
    bg = a[:, -1:, :].astype(int)
    return np.abs(a.astype(int) - bg).sum(2) < 18

def analyse(f):
    a = np.asarray(Image.open(f).convert('RGB'))
    if a.shape[1] != 230: return None
    fg = ~ground(a)
    torso = np.zeros(fg.shape, bool); torso[8:45, 50:105] = True             # (the front's chest and belly, round the crest)
    body = cols(a, fg & torso)[0][0]
    jer = np.zeros(fg.shape, bool); jer[3:100, 22:205] = True; jer[50:, :55] = False; jer[:40, 160:] = False
    trims = [c for c, n in cols(a, fg & jer) if sum(abs(int(x) - int(y)) for x, y in zip(c, body)) > 60 and n > 25][:3]
    pm = np.zeros(fg.shape, bool); pm[62:112, 8:48] = True
    pants = cols(a, fg & pm)[0][0]
    return dict(body=body, trim=trims, pants=pants)

if __name__ == '__main__':
    out = {}
    for season in ('2025-26', '2026-27'):
        out[season] = {}
        for team, nick in NICK.items():
            got = []
            for url in specials_of(season, nick):
                f = fetch(season, nick, url)
                j = CLOSE.get((season, team)) or analyse(f)
                if j: got.append(dict(name=NAMES.get((season, team), 'Special'), file=os.path.basename(f), **j))
            got += HAND.get((season, team), [])
            if got: out[season][team] = got
    json.dump(out, open(D + 'specials.json', 'w'), indent=1, default=int)
    for s in out:
        for t, js in out[s].items(): print(s, t, [(j['name'], j['body'], j['trim'], j['pants']) for j in js])
