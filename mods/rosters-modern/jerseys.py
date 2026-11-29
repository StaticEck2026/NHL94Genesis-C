import os, sys; W = os.environ.get('ROSTERS_MODERN_WORK', 'out/rosters-modern'); sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))  # (the work folder: downloads, caches, the sets)
import numpy as np, glob, json, os
import design
from PIL import Image, ImageDraw
NICK={'ANA':'Ducks','BOS':'Bruins','BUF':'Sabres','CAR':'Hurricanes','CBJ':'BlueJackets','CGY':'Flames','CHI':'Blackhawks','COL':'Avalanche','DAL':'Stars','DET':'RedWings','EDM':'Oilers','FLA':'Panthers','LAK':'Kings','MIN':'Wild','MTL':'Canadiens','NJD':'Devils','NSH':'Predators','NYI':'Islanders','NYR':'Rangers','OTT':'Senators','PHI':'Flyers','PIT':'Penguins','SEA':'Kraken','SJS':'Sharks','STL':'Blues','TBL':'Lightning','TOR':'MapleLeafs','UTA':'Mammoth','VAN':'Canucks','VGK':'GoldenKnights','WPG':'Jets','WSH':'Capitals'}
D=W + '/uni/'
def main_img(se,nick):
    fs=sorted(glob.glob(f'{D}{se}/{nick}_*.png'))
    for f in fs[::-1]:
        im=Image.open(f)
        if im.size[0]==480: return im.convert('RGB')
def q(c): return tuple(int(round(x/255*7)) for x in c)   # Genesis levels
def cols(a,mask):
    px=a[mask]; qq=np.round(px/255*7).astype(int); keys=qq[:,0]*64+qq[:,1]*8+qq[:,2]
    k,n=np.unique(keys,return_counts=True); o=np.argsort(-n)
    out=[]
    for i in o:
        sel=keys==k[i]; out.append((tuple(int(v) for v in px[sel].mean(0).round()),int(n[i])))
    return out
def bgmask(a):
    r,g,b=a[...,0].astype(int),a[...,1].astype(int),a[...,2].astype(int)
    grey=(abs(r-g)<10)&(abs(g-b)<10)&(r>110)&(r<225)
    return ~grey
def analyse(im):
    a=np.asarray(im); H=a.shape[0]; rows=H//225; js=[]
    for r in range(rows):
        y0=r*225
        crop=a[y0+10:y0+190, 10:250]; m=bgmask(crop)
        # body: torso sides (avoid crest): two boxes
        torso=np.zeros_like(m); torso[15:160,55:160]=True
        body=cols(crop,m&torso)[0][0]
        y1=design.row_top(a,r,225) if H%225==0 else y0                 # (the belly, under the crest: a jersey as grey as the
        bp=a[y1+96:y1+112,105:185].reshape(-1,3).astype(int)            #  backdrop reads as its trim round the crest, Columbus's
        k=bp//32; key=k[:,0]*64+k[:,1]*8+k[:,2]; u,c=np.unique(key,return_counts=True)   # 2026-27 grey, Abdul 2026-11-29)
        belly=tuple(int(v) for v in bp[key==u[c.argmax()]].mean(0).round())
        if sum(abs(int(p)-int(q)) for p,q in zip(belly,body))>150: body=belly
        al=cols(crop,m)
        def far(c,ref,t=60): return sum(abs(int(x)-int(y)) for x,y in zip(c,ref))>t
        trims=[c for c,n in al if far(c,body) and n>40]
        trims=[c for c in trims if sum(c)>40 or True]
        j=dict(body=body,trim=trims[:3])
        own=design.pants_of(a,'main',r,2)[0]                # (its own pants, when its row has them: design.py)
        if own is not None and r: j['pants']=own
        js.append(j)
    pants=design.pants_of(a,'main',0,2)[0]                  # (the first row's: the home pants, worn with the rest)
    if pants is None: pants=(0,0,0)
    return js,pants
if __name__=='__main__':
    out={}
    for se in ('2025-26','2026-27'):
        out[se]={}
        for t,n in NICK.items():
            im=main_img(se,n)
            js,p=analyse(im); out[se][t]=dict(jerseys=js,pants=p,rows=len(js))
    json.dump(out,open(D+'jerseys.json','w'),default=int)
    # sheet
    for se in ('2025-26','2026-27'):
        c=Image.new('RGB',(8*240,4*330),'white'); d=ImageDraw.Draw(c)
        for i,(t,n) in enumerate(NICK.items()):
            im=main_img(se,n); th=im.resize((120,int(im.height/4)))
            x=(i%8)*240; y=(i//8)*330; c.paste(th,(x,y))
            info=out[se][t]
            for r,j in enumerate(info['jerseys']):
                yy=y+r*56
                d.rectangle([x+125,yy,x+150,yy+25],fill=tuple(j['body']))
                for k,tc in enumerate(j['trim']): d.rectangle([x+155+k*25,yy,x+178+k*25,yy+25],fill=tuple(tc))
            d.rectangle([x+125,y+240,x+150,y+265],fill=tuple(info['pants'])); d.text((x+155,y+245),t+' pants',fill='black')
        c.save(D+f'sheet_{se}.png')
