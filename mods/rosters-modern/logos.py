import os, sys; W = os.environ.get('ROSTERS_MODERN_WORK', 'out/rosters-modern'); sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))  # (the work folder: downloads, caches, the sets)
"""Each team's logo from nhl.com's SVG as the game's 48 x 48 logo (Abdul 2026-11-28: "Use anti aliasing, and more colors"):
drawn on white as the cartridge's own logos are, its trademark marks left out, averaged down in linear light (the
anti-aliasing), with white at 5 and black at 6 (the setup screen's banners share the logo's palette line: 1-4 their team's colours, 5 and 6
their letters'), then the 9 colours 7-15 that fit it best, in the Genesis's levels. The Olympic flags (olympics/svg) the same way, pixel aligned, in a grey frame."""
import subprocess
T="ANA BOS BUF CAR CBJ CGY CHI COL DAL DET EDM FLA LAK MIN MTL NJD NSH NYI NYR OTT PHI PIT SEA SJS STL TBL TOR UTA VAN VGK WPG WSH".split()
def dl(url,fn):
    if not os.path.exists(fn): subprocess.run(['curl','-sS','-m','30','-o',fn,url],check=True)
    return open(fn,'rb').read()
import io, numpy as np, cairosvg
from PIL import Image
L=np.array([0,52,87,116,144,172,206,255])
def snap(c): c=np.asarray(c,float); return L[np.abs(c[...,None]-L).argmin(-1)]
def lin(c): c=np.asarray(c,float)/255; return np.where(c<=0.04045,c/12.92,((c+0.055)/1.055)**2.4)
def solids(im, most=6):
    """the logo's own flat colours (the SVG's fills, the most used of its opaque pixels), not white or black: kept as they are
    so the small logo's colours stay the team's (a navy and a red, not the greys and pinks its anti-aliased edges average to)"""
    a=np.asarray(im); px=a[a[...,3]==255][:,:3]
    if not len(px): return []
    s=snap(px).astype(int); keys,cnt=np.unique(s[:,0]*65536+s[:,1]*256+s[:,2],return_counts=True)
    out=[]
    for k in keys[np.argsort(-cnt)]:
        c=np.array([k>>16,(k>>8)&255,k&255])
        if cnt[list(keys).index(k)]<0.01*len(px): break
        if (c==255).all() or (c==0).all(): continue
        out.append(c)
        if len(out)>=most: break
    return out
def indexed(rgb, first=5, n=9, keep=()):
    """rgb (48 x 48) as the logo's indexes: 5 white and 6 black (the setup screen's banners share the logo's palette line: 1-4
    their team's colours, 5 and 6 their letters', as the cartridge's own logos keep them), then the n colours 7-15 that fit it
    best (k-means in linear light, at the Genesis's levels)"""
    px=lin(rgb).reshape(-1,3); w=np.array([.3,.59,.11])
    fixed=lin(np.array([[255,255,255],[0,0,0]]))
    q=Image.fromarray(rgb.astype(np.uint8)).quantize(colors=n+2, method=Image.Quantize.MEDIANCUT, dither=Image.Dither.NONE)
    c=lin(np.array(q.getpalette()[:3*(n+2)]).reshape(-1,3))
    kp=[np.asarray(k,float) for k in keep][:n]; fixed=np.vstack([fixed]+[lin(k)[None] for k in kp]); n-=len(kp)
    c=c[np.argsort(((c[:,None]-fixed[None])**2*w).sum(-1).min(1))[::-1][:n]].copy()   # (the n furthest from those kept)
    for _ in range(12):
        a=((px[:,None]-np.vstack([fixed,c])[None])**2*w).sum(-1).argmin(1)
        for k in range(n):
            m=a==k+len(fixed)
            if m.any(): c[k]=px[m].mean(0)
    pal=snap(np.where(c<=0.0031308,c*12.92,1.055*np.clip(c,0,1)**(1/2.4)-0.055)*255)
    pal=np.vstack([[255,255,255],[0,0,0]]+[k[None] for k in kp]+[pal])
    d=((px[:,None]-lin(pal)[None])**2*w).sum(-1); idx=(d.argmin(1)+first).reshape(rgb.shape[:2])
    P=Image.fromarray(idx.astype(np.uint8),'P')
    full=[[0,0,0]]*first+pal.astype(int).tolist(); full+=[[0,0,0]]*(16-len(full))
    P.putpalette([int(v) for c in full for v in c]); return P
def drop_marks(im):
    """the trademark marks (small separate pieces, tiny beside the logo): cleared"""
    from collections import deque
    a=np.asarray(im)[...,3]>8; f=4; a=a[:a.shape[0]//f*f,:a.shape[1]//f*f]; H,W=a.shape
    sm=a.reshape(H//f,f,W//f,f).any((1,3)); h,w=sm.shape
    lab=np.zeros((h,w),int); sizes=[0]; n=0
    for y in range(h):
        for x in range(w):
            if sm[y,x] and not lab[y,x]:
                n+=1; q=deque([(y,x)]); lab[y,x]=n; c=0
                while q:
                    cy,cx=q.popleft(); c+=1
                    for dy in (-1,0,1):
                        for dx in (-1,0,1):
                            yy,xx=cy+dy,cx+dx
                            if 0<=yy<h and 0<=xx<w and sm[yy,xx] and not lab[yy,xx]: lab[yy,xx]=n; q.append((yy,xx))
                sizes.append(c)
    tot=sum(sizes); big=max(sizes)
    ys,xs=np.nonzero(lab); y0,y1,x0,x1=ys.min(),ys.max(),xs.min(),xs.max()
    def corner(i):
        yy,xx=np.nonzero(lab==i); return yy.mean()>y0+0.6*(y1-y0) and xx.mean()>x0+0.6*(x1-x0)
    kill=[i for i in range(1,n+1) if sizes[i] < 0.015*tot and sizes[i] < big and corner(i)]
    if not kill: return im
    m=np.zeros(np.asarray(im).shape[:2],bool); m[:H,:W]=np.isin(lab,kill).repeat(f,0).repeat(f,1)
    arr=np.asarray(im).copy(); arr[m]=0; return Image.fromarray(arr)
def make(svg, S=48, first=5, pad=1):
    png=cairosvg.svg2png(bytestring=svg, output_width=1024)
    im=Image.open(io.BytesIO(png)).convert('RGBA')
    im=drop_marks(im); keep=solids(im)
    bb=im.getbbox(); im=im.crop(bb)
    w,h=im.size; T=(S-2*pad)*8; sc=T/max(w,h)
    im=im.resize((max(1,round(w*sc)),max(1,round(h*sc))),Image.LANCZOS)
    big=Image.new('RGBA',(S*8,S*8),(255,255,255,255)); big.alpha_composite(im,((S*8-im.width)//2,(S*8-im.height)//2))
    # area average in linear light: the anti-aliasing
    a=lin(np.asarray(big)[...,:3]).reshape(S,8,S,8,3).mean((1,3))
    rgb=(np.where(a<=0.0031308,a*12.92,1.055*a**(1/2.4)-0.055)*255).clip(0,255)
    return indexed(rgb, first, keep=keep)

def unlin(a): return (np.where(a<=0.0031308,a*12.92,1.055*np.clip(a,0,1)**(1/2.4)-0.055)*255).clip(0,255)
def average(big, W, H, f=8):
    """big (W*f x H*f RGBA) averaged down to W x H in linear light, colour weighted by its cover (the anti-aliasing): RGBA"""
    a=np.asarray(big).astype(float); al=a[...,3:]/255; c=lin(a[...,:3])*al
    c=c.reshape(H,f,W,f,3).mean((1,3)); al=al.reshape(H,f,W,f,1).mean((1,3))
    rgb=unlin(np.where(al>0,c/np.maximum(al,1e-9),0))
    return Image.fromarray(np.dstack([rgb,al[...,0]*255]).round().astype(np.uint8),'RGBA')
def rgba(svg, W=48, H=48, pad=1, rotate=0):
    """the logo in full colour, W x H (the game's own pixels: no more), clear round it, its edges anti-aliased by their cover so
    it blends into whatever it is drawn on (logocolor.c blends it into the frame); rotate: degrees anticlockwise"""
    png=cairosvg.svg2png(bytestring=svg, output_width=1024)
    im=drop_marks(Image.open(io.BytesIO(png)).convert('RGBA'))
    if rotate: im=im.rotate(rotate, expand=True, resample=Image.BICUBIC)
    im=im.crop(im.getbbox())
    w,h=im.size; f=8; sc=min((W-2*pad)*f/w,(H-2*pad)*f/h)
    im=im.resize((max(1,round(w*sc)),max(1,round(h*sc))),Image.LANCZOS)
    big=Image.new('RGBA',(W*f,H*f),(0,0,0,0)); big.alpha_composite(im,((W*f-im.width)//2,(H*f-im.height)//2))
    return average(big, W, H, f)
def on(im, bg):
    """an RGBA logo shown on a background colour (to look at it as the game shows it)"""
    b=Image.new('RGBA',im.size,tuple(bg)+(255,)); b.alpha_composite(im); return b.convert('RGB')

def flag(svg, S=48, first=5):
    png=cairosvg.svg2png(bytestring=svg, output_width=1200); im=Image.open(io.BytesIO(png)).convert('RGB')
    fw=S-4; fh=round(fw*2/3)                                  # (every flag the same size, 3:2: Abdul 2026-11-29. One of another shape fits inside
    w,h=im.size; k=min(fw*8/w,fh*8/h)                         #  undistorted and its edges carry on to fill it: Canada's red bands taller,
    fit=np.asarray(im.resize((max(1,round(w*k)),max(1,round(h*k))),Image.LANCZOS))   #  Switzerland's red wider)
    py=fh*8-fit.shape[0]; px=fw*8-fit.shape[1]
    big=np.pad(fit,((py//2,py-py//2),(px//2,px-px//2),(0,0)),mode='edge')
    a=lin(big).reshape(fh,8,fw,8,3).mean((1,3))
    rgb=(np.where(a<=0.0031308,a*12.92,1.055*a**(1/2.4)-0.055)*255).clip(0,255)
    canvas=np.full((S,S,3),255.0); y0=(S-fh)//2; x0=(S-fw)//2
    canvas[y0-1:y0+fh+1,x0-1:x0+fw+1]=(116,116,116)          # (a grey frame: the flag's white apart from the logo's)
    canvas[y0:y0+fh,x0:x0+fw]=rgb
    return indexed(canvas, first)

if __name__=='__main__':
    here=os.path.dirname(os.path.abspath(__file__))
    import flagart                                          # (the Olympic flags: drawn for the game's pixels)
    for f in sorted(os.listdir(here+'/olympics/svg')):
        rgba, ix = flagart.flag(f[:3]); ix.save(here+'/olympics/logos/'+f[:3]+'.png'); rgba.save(here+'/olympics/logos/rgba/'+f[:3]+'.png')
    os.makedirs(W + '/logos/svg', exist_ok=True); os.chdir(W + '/logos')   # (logos/2025-26, logos/current)
    for season,q in (('2025-26','?season=20252026'),('current','')):
        os.makedirs(season,exist_ok=True)
        for t in T:
            svg=dl(f'https://assets.nhle.com/logos/nhl/svg/{t}_light.svg{q}',f'svg/{t}_{season}.svg')
            make(svg).save(f'{season}/{t}.png')
            os.makedirs(f'{season}/rgba',exist_ok=True); rgba(svg).save(f'{season}/rgba/{t}.png')   # (full colour, on white: art/logos/rgba)
            dk=dl(f'https://assets.nhle.com/logos/nhl/svg/{t}_dark.svg{q}',f'svg/{t}_{season}_dark.svg')
            os.makedirs(f'{season}/dark',exist_ok=True); rgba(dk).save(f'{season}/dark/{t}.png')      # (full colour, on black: art/logos/dark)
    print('ok')
