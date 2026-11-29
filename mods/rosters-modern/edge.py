import os, sys; W = os.environ.get('ROSTERS_MODERN_WORK', 'out/rosters-modern'); sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))  # (the work folder: downloads, caches, the sets)
import json, sys
from fetch import get, API
s=json.load(open(W + '/dressed.json'))
need=set()
for k,v in s.items():
    if sys.argv[1:] and k not in sys.argv[1:]: continue      # (edge.py opening27: only that set's players, kept beside the others)
    for t,gs in v.items():
        for g in gs:
            for p in g['players']:
                if p['grp']!='goalies':
                    for se in {'opening':(20242025,20252026),'deadline':(20252026,),'opening27':(20252026,20262027),'current':(20262027,20252026)}[k]: need.add((p['id'],se))
print(len(need),flush=True)
out=json.load(open(W + '/edge.json')) if sys.argv[1:] and os.path.exists(W + '/edge.json') else {}
for i,(pid,se) in enumerate(sorted(need)):
    try: d=get(f'{API}edge/skater-detail/{pid}/{se}/2')
    except SystemExit as e: d=None
    if d: out[f'{pid}_{se}']={'spd':(d.get('skatingSpeed') or {}).get('speedMax',{}).get('imperial'),'b20':((d.get('skatingSpeed') or {}).get('burstsOver20') or {}).get('value'),'shot':(d.get('topShotSpeed') or {}).get('imperial'),'gp':d['player'].get('gamesPlayed')}
    if i%200==0: print(i,flush=True)
json.dump(out,open(W + '/edge.json','w'))
print('done')
