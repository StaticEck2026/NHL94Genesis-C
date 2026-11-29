import os, sys; W = os.environ.get('ROSTERS_MODERN_WORK', 'out/rosters-modern'); sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))  # (the work folder: downloads, caches, the sets)
import json, os, sys, time, subprocess, datetime
C=W + '/cache/'
def get(url):
    fn=C+url.split('://')[1].replace('/','_').replace('?','_')
    if os.path.exists(fn) and os.path.getsize(fn)>=4:
        try: return json.load(open(fn))
        except ValueError: pass
    for a in range(4):
        r=subprocess.run(['curl','-sS','-m','30','-o',fn,'-w','%{http_code}',url],capture_output=True,text=True)
        if r.stdout=='200': time.sleep(0.1); return json.load(open(fn))
        if r.stdout=='404': open(fn,'w').write('null'); return None
        time.sleep(2*(a+1))
    raise SystemExit(f'fail {url} {r.stdout} {r.stderr}')
TEAMS="ANA BOS BUF CAR CBJ CGY CHI COL DAL DET EDM FLA LAK MIN MTL NJD NSH NYI NYR OTT PHI PIT SEA SJS STL TBL TOR UTA VAN VGK WPG WSH".split()
API='https://api-web.nhle.com/v1/'
def games(team,season):
    return [g for g in get(f'{API}club-schedule-season/{team}/{season}')['games'] if g['gameType']==2]
def dressed(gid,team):
    b=get(f'{API}gamecenter/{gid}/boxscore')
    side='homeTeam' if b['homeTeam']['abbrev']==team else 'awayTeam'
    pb=b['playerByGameStats'][side]; out=[]
    for grp in ('forwards','defense','goalies'):
        for p in pb[grp]: out.append(dict(id=p['playerId'],name=p['name']['default'],pos=p['position'],num=p.get('sweaterNumber'),toi=p.get('toi','0:00'),grp=grp,starter=p.get('starter')))
    return out
if __name__=='__main__':
    today=datetime.date(2026,11,28).isoformat()
    sets={'opening':{},'deadline':{},'opening27':{},'current':{}}
    for t in TEAMS:
        g=[x for x in games(t,20252026) if x['gameState'] in ('OFF','FINAL')]
        op=g[:3]; dl=[x for x in g if x['gameDate']>='2026-03-07'][:3]
        g2=[x for x in games(t,20262027) if x['gameState'] in ('OFF','FINAL') and x['gameDate']<today]
        cu=g2[-3:]; o27=g2[:3]                            # (2026-27 Opening Night: the season's first three games)
        for k,gs in (('opening',op),('deadline',dl),('opening27',o27),('current',cu)):
            sets[k][t]=[dict(game=x['id'],date=x['gameDate'],players=dressed(x['id'],t)) for x in gs]
        print(t,len(op),len(dl),len(o27),len(cu),cu[-1]['gameDate'] if cu else '-',flush=True)
    json.dump(sets,open(W + '/dressed.json','w'))
