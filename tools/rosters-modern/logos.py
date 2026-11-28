import os, sys; W = os.environ.get('ROSTERS_MODERN_WORK', 'out/rosters-modern'); sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))  # (the work folder: downloads, caches, the sets)
import json, subprocess, io, os, numpy as np, cairosvg
from PIL import Image
T="ANA BOS BUF CAR CBJ CGY CHI COL DAL DET EDM FLA LAK MIN MTL NJD NSH NYI NYR OTT PHI PIT SEA SJS STL TBL TOR UTA VAN VGK WPG WSH".split()
def dl(url,fn):
    if not os.path.exists(fn): subprocess.run(['curl','-sS','-m','30','-o',fn,url],check=True)
    return open(fn,'rb').read()
def gen(c): return np.round(np.asarray(c)/255*7)*255/7   # Genesis levels (approx)
def make(svg, S=48, up=6):
    png=cairosvg.svg2png(bytestring=svg, output_width=None)
    im=Image.open(io.BytesIO(png)).convert('RGBA')
    w,h=im.size; sc=S*up/max(w,h)
    im=im.resize((max(1,round(w*sc)),max(1,round(h*sc))),Image.LANCZOS)
    big=Image.new('RGBA',(S*up,S*up),(0,0,0,0)); big.paste(im,((S*up-im.width)//2,(S*up-im.height)//2),im)
    a=np.asarray(big).astype(float)
    op=a[...,3]>128
    rgb=gen(a[...,:3])
    # palette: most common opaque Genesis colours, at most 15
    cols,cnt=np.unique(rgb[op].reshape(-1,3),axis=0,return_counts=True)
    order=np.argsort(-cnt); pal=cols[order][:15]
    # assign
    flat=rgb.reshape(-1,3); d=((flat[:,None,:]-pal[None])**2).sum(-1); idx=d.argmin(1).reshape(rgb.shape[:2])+1
    idx[~op]=0
    # downscale by majority per block (transparent wins only if majority)
    b=idx.reshape(S,up,S,up).transpose(0,2,1,3).reshape(S,S,up*up)
    out=np.zeros((S,S),np.uint8)
    for y in range(S):
        for x in range(S):
            v=np.bincount(b[y,x],minlength=16)
            if v[0]>up*up/2: out[y,x]=0
            else: v[0]=0; out[y,x]=v.argmax()
    P=Image.fromarray(out,'P'); palette=[0,0,0]+[int(c) for p in pal for c in p]; palette+= [0]*(48-len(palette))
    P.putpalette(palette); P.info['transparency']=0
    return P
if __name__=='__main__':
    os.makedirs(W + '/logos/svg', exist_ok=True); os.chdir(W + '/logos')   # (logos/2025-26, logos/current)
    for season,q in (('2025-26','?season=20252026'),('current','')):
        os.makedirs(season,exist_ok=True)
        for t in T:
            nm='WSH' if t=='WSH' else t
            svg=dl(f'https://assets.nhle.com/logos/nhl/svg/{nm}_light.svg{q}',f'svg/{t}_{season}.svg')
            make(svg).save(f'{season}/{t}.png',transparency=0)
    print('ok')
