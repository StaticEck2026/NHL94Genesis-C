import os, sys; W = os.environ.get('ROSTERS_MODERN_WORK', 'out/rosters-modern'); sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))  # (the work folder: downloads, caches, the sets)
import json, sys, urllib.parse
from fetch import get
R='https://api.nhle.com/stats/rest/en/'
WIN={'opening':'seasonId=20242025 and gameTypeId=2',
     'opening_fb':'gameDate>="2025-10-07" and gameDate<="2025-12-31" and gameTypeId=2',
     'deadline':'gameDate>="2025-10-07" and gameDate<="2026-03-06" and gameTypeId=2',
     'current':'gameDate>="2025-11-28" and gameDate<="2026-11-27" and gameTypeId=2'}
REP=['skater/summary','skater/realtime','skater/timeonice','skater/penalties','skater/percentages','skater/scoringpergame','goalie/summary','goalie/advanced']
def rep(r,w):
    agg='true' if w!='opening' else 'true'
    out=[]; st=0
    while True:
        q=f'{R}{r}?isAggregate={agg}&isGame=false&start={st}&limit=100&sort=playerId&cayenneExp='+urllib.parse.quote(WIN[w])
        d=get(q)['data']; out+=d; st+=100
        if len(d)<100: return out
if __name__=='__main__':
    out={}
    for w in WIN:
        out[w]={}
        for r in REP:
            d=rep(r,w); out[w][r]={x['playerId']:x for x in d}; print(w,r,len(d),flush=True)
    json.dump(out,open(W + '/stats.json','w'))
