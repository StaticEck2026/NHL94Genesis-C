#!/usr/bin/env python3
import os, sys; W = os.environ.get('ROSTERS_MODERN_WORK', 'out/rosters-modern'); sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))  # (the work folder: downloads, caches, the sets)
"""thefaceoff.net's NHL centre ice archive (Abdul 2026-11-28: the reference for each team's centre ice, every season): its list
(tfo/list.json: each entry's title, as "Boston Bruins 2027", the season's second year, and its picture) and the pictures of the
modern sets' seasons (tfo/<TEAM>_current.jpg for 2026-27, tfo/<TEAM>_2025-26.jpg). A reference only: centre.py and classic.py make
our own from it. The site is www.thefaceoff.net, its pictures static.wixstatic.com."""
import re, html, json, time, urllib.request
import logos

LIST = 'https://www.thefaceoff.net/ice-nhl?comp-mb1jb5iy_page={}'
NAME = {'ANA': 'Anaheim Ducks', 'BOS': 'Boston Bruins', 'BUF': 'Buffalo Sabres', 'CGY': 'Calgary Flames', 'CAR': 'Carolina Hurricanes',
        'CHI': 'Chicago Blackhawks', 'COL': 'Colorado Avalanche', 'CBJ': 'Columbus Blue Jackets', 'DAL': 'Dallas Stars',
        'DET': 'Detroit Red Wings', 'EDM': 'Edmonton Oilers', 'FLA': 'Florida Panthers', 'LAK': 'Los Angeles Kings', 'MIN': 'Minnesota Wild',
        'MTL': 'Montreal Canadiens', 'NSH': 'Nashville Predators', 'NJD': 'New Jersey Devils', 'NYI': 'New York Islanders',
        'NYR': 'New York Rangers', 'OTT': 'Ottawa Senators', 'PHI': 'Philadelphia Flyers', 'PIT': 'Pittsburgh Penguins',
        'SJS': 'San Jose Sharks', 'SEA': 'Seattle Kraken', 'STL': 'St. Louis Blues', 'TBL': 'Tampa Bay Lightning',
        'TOR': 'Toronto Maple Leafs', 'UTA': 'Utah Mammoth', 'VAN': 'Vancouver Canucks', 'VGK': 'Vegas Golden Knights',
        'WSH': 'Washington Capitals', 'WPG': 'Winnipeg Jets'}
SEASON = {'current': '2027', '2025-26': '2026'}

def page(p):
    s = urllib.request.urlopen(LIST.format(p), timeout=60).read().decode('utf8', 'ignore')
    return [dict(title=html.unescape(t), id=i, media=m) for t, i, m in re.findall(
        r'wixui-image[^"]*" title="([^"]+)"><a data-testid="linkElement" href="https://www.thefaceoff.net/center-ice/([0-9a-f-]+)".*?'
        r'static.wixstatic.com/media/([0-9a-f_]+~mv2\.\w+)', s)]

if __name__ == '__main__':
    os.makedirs(W + '/tfo', exist_ok=True)
    fn = W + '/tfo/list.json'
    if not os.path.exists(fn):
        out, p, miss = [], 1, 0
        while miss < 3:                                   # (an empty page now and then: tried again)
            items = page(p)
            if not items: miss += 1; time.sleep(5); continue
            out += items; miss = 0; p += 1; time.sleep(1)
        json.dump(out, open(fn, 'w'))
    lst = json.load(open(fn))
    for key, year in SEASON.items():
        for t, name in NAME.items():
            x = next((x for x in lst if x['title'] == f'{name} {year}'), None)
            if x is None: print(key, t, 'none'); continue
            logos.dl('https://static.wixstatic.com/media/' + x['media'], W + f'/tfo/{t}_{key}.jpg')
    print('ok')
