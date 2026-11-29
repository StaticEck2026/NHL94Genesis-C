import os, sys; W = os.environ.get('ROSTERS_MODERN_WORK', 'out/rosters-modern'); sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))  # (the work folder: downloads, caches, the sets)
"""Each set's team stats (goals for and against a game, power play, penalty kill, points %: build.py's team ratings) as teamstats.json,
and today's standings (the teams' cities, nicknames and conferences) as cur_stand.json.
    teamstats.py [window ...]      (only those windows, kept beside the others)"""
import json, urllib.parse
from fetch import get, API
R = 'https://api.nhle.com/stats/rest/en/'
WIN = {'opening': 'seasonId=20242025 and gameTypeId=2',               # (each set's ratings: the season before, or the season so far)
       'deadline': 'gameDate>="2025-10-07" and gameDate<="2026-03-06" and gameTypeId=2',
       'opening27': 'seasonId=20252026 and gameTypeId=2',
       'current': 'gameDate>="2025-11-28" and gameDate<="2026-11-27" and gameTypeId=2'}
if __name__ == '__main__':
    stand = get(API + 'standings/2026-11-28')                # (the day fetch.py's Current set ends)
    tri = {x['teamName']['default']: x['teamAbbrev']['default'] for x in stand['standings']}   # (the reports name the franchise)
    out = json.load(open(W + '/teamstats.json')) if sys.argv[1:] and os.path.exists(W + '/teamstats.json') else {}
    for w in sys.argv[1:] or WIN:
        d = get(R + 'team/summary?isAggregate=true&isGame=false&limit=100&cayenneExp=' + urllib.parse.quote(WIN[w]))['data']
        out[w] = {tri[x['franchiseName']]: x for x in d if x['franchiseName'] in tri}
        print(w, len(out[w]), flush=True)
    json.dump(out, open(W + '/teamstats.json', 'w'))
    json.dump(stand, open(W + '/cur_stand.json', 'w'))
