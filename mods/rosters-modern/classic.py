#!/usr/bin/env python3
import os, sys; W = os.environ.get('ROSTERS_MODERN_WORK', 'out/rosters-modern'); sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))  # (the work folder: downloads, caches, the sets)
"""The classic seasons' centre ice (Abdul 2026-11-28: realistic centre ice for 92-93 and 93-94 too): for the cartridge's roster set
and the Sega CD's (1992-93) and the built-in 1993-94 ones, each team's centre ice as it painted it that season, made as centre.py
makes the modern sets' (thefaceoff.net's archive the reference, the game's turn and squash; its layers cut from it):
  centre-ice/<season>/<ABBR>.png        the logo and ring, 116 x 94, full colour, ABBR the cartridge's team
  centre-ice/<season>/text/<ABBR>.png   the arena's name round it (Centre ice arena text)
  centre-ice/<season>/line/<ABBR>.png   the season's centre red line, 256 x 6 (Centre red line: Realistic)
The game reads them from rosters/centre-ice/ next to it (rosters.c classic_ice): NHL's art, so never in the repository.
A team with no centre ice that season (Anaheim and Florida before 1993-94) takes the next season's; Dallas in 1992-93 is the
Minnesota North Stars. Needs tfo.py's list (tfo/list.json) and pictures."""
import json
import centre, logos

# the cartridge's teams (rosters.c cart_abbr): thefaceoff.net's name and nhl.com's, each season
TEAMS = {'ANH': ('Mighty Ducks of Anaheim', 'ANA'), 'BOS': ('Boston Bruins', 'BOS'), 'BUF': ('Buffalo Sabres', 'BUF'),
         'CGY': ('Calgary Flames', 'CGY'), 'CHI': ('Chicago Blackhawks', 'CHI'), 'DAL': ('Dallas Stars', 'DAL'),
         'DET': ('Detroit Red Wings', 'DET'), 'EDM': ('Edmonton Oilers', 'EDM'), 'FLA': ('Florida Panthers', 'FLA'),
         'HFD': ('Hartford Whalers', 'HFD'), 'LA': ('Los Angeles Kings', 'LAK'), 'MTL': ('Montreal Canadiens', 'MTL'),
         'NJ': ('New Jersey Devils', 'NJD'), 'NYI': ('New York Islanders', 'NYI'), 'NYR': ('New York Rangers', 'NYR'),
         'OTW': ('Ottawa Senators', 'OTT'), 'PHI': ('Philadelphia Flyers', 'PHI'), 'PIT': ('Pittsburgh Penguins', 'PIT'),
         'QUE': ('Quebec Nordiques', 'QUE'), 'SJ': ('San Jose Sharks', 'SJS'), 'STL': ('St. Louis Blues', 'STL'),
         'TB': ('Tampa Bay Lightning', 'TBL'), 'TOR': ('Toronto Maple Leafs', 'TOR'), 'VAN': ('Vancouver Canucks', 'VAN'),
         'WSH': ('Washington Capitals', 'WSH'), 'WPG': ('Winnipeg Jets', 'WIN')}
SEASONS = {'1992-93': ('1993', '1993-03-01'), '1993-94': ('1994', '1994-03-01')}
OLD = {('DAL', '1992-93'): ('Minnesota North Stars', 'MNS')}
def svg_logos(date):
    """nhl.com's logo of each team that season, by its code"""
    d = json.loads(logos.dl(f'https://api-web.nhle.com/v1/standings/{date}', W + f'/standings_{date}.json'))
    return {s['teamAbbrev']['default']: s['teamLogo'] for s in d['standings']}

def reference(lst, name, year):
    """the season's regular centre ice on thefaceoff.net: its list entry (of a season painted twice or more, the last: the
    trade deadline's, as the cartridge's rosters are), or None"""
    hits = [x for x in lst if x['title'] == f'{name} {year}' or x['title'].startswith(f'{name} {year} (')]
    return max(hits, key=lambda x: x['title']) if hits else None

if __name__ == '__main__':
    lst = json.load(open(W + '/tfo/list.json'))
    for season, (year, date) in SEASONS.items():
        svgs = svg_logos(date)
        later = svg_logos('1994-03-01')
        os.makedirs(W + f'/centre-ice/{season}', exist_ok=True)
        for abbr, (name, code) in TEAMS.items():
            name, code = OLD.get((abbr, season), (name, code))
            y, url = year, svgs.get(code)
            ref = reference(lst, name, y)
            if ref is None or url is None:                # (not in the league yet: the next season's)
                y, url = '1994', later.get(code); ref = reference(lst, name, y)
            if ref is None or url is None: print(season, abbr, 'none'); continue
            jpg = W + f'/tfo/{abbr}_{season}.' + ref['media'].split('.')[-1]
            if not os.path.exists(jpg): logos.dl('https://static.wixstatic.com/media/' + ref['media'], jpg)
            out = W + f'/centre-ice/{season}'
            centre.make(jpg, [out, out + '/text', out + '/line'], abbr, abbr + season)
            print(season, abbr, ref['title'])
