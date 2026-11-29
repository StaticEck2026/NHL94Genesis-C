#!/usr/bin/env python3
import os, sys; W = os.environ.get('ROSTERS_MODERN_WORK', 'out/rosters-modern'); sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))  # (the work folder: downloads, caches, the sets)
"""Each alternate jersey's crest as a 48 x 48 logo (Abdul 2026-11-29: a team in its alternate jersey shows that jersey's logo):
logos/<season>/<TEAM>_alt1.png ... for the colours.csv rows alt1-3 (uniforms.py). Where nhl.com has the crest's own SVG (NOWN), it
is drawn as logos.py draws the primary logos; otherwise the crest is cut from nhluniforms.com's jersey picture (jerseys.py's
download): on the chest, the pieces that differ from the jersey's body, holes filled (the body colour inside the crest kept),
everything outside it white, then averaged down and coloured as logos.py does. A jersey whose crest is the primary logo gets none
(the game falls back to the primary)."""
import json, numpy as np
from collections import deque
from PIL import Image
import logos, uniforms, jerseys
from build import ART

SEASONS = {'2025-26': '?season=20252026', '2026-27': ''}
# nhl.com's own SVG of an alternate crest: (team, the jersey's body colour family) -> the asset's name
NOWN = {('CGY', 'black'): 'CGY_secondary_light', ('TBL', 'black'): 'TBL_third_light'}

# crests the cut can't get whole (a diagonal wordmark, light letters on a dark brown): the primary logo stands in
SKIP = {('NYR', '2025-26'), ('NYR', 'current'), ('BOS', 'current')}

def alt_rows(season, team):
    """{altN: the jersey's row in its nhluniforms picture}"""
    js = uniforms.J[season][team]['jerseys']; p = uniforms.J[season][team]['pants']
    pal = {i: uniforms.palette(ART[team], j, p) for i, j in enumerate(js)}
    out = {}
    for _, name, c in uniforms.rows(season, team, ART[team]):
        if not name.startswith('alt'): continue
        hit = [i for i, x in pal.items() if x == c]
        if not hit and team == 'VAN':                    # (its black one: the cartridge's away colours)
            hit = [i for i, j in enumerate(js) if uniforms.black(j['body'])]
        if hit: out[name] = hit[0]
    return out

def components(m):
    H, Wd = m.shape; lab = np.zeros((H, Wd), int); boxes = [None]
    for y in range(H):
        for x in range(Wd):
            if m[y, x] and not lab[y, x]:
                n = len(boxes); q = deque([(y, x)]); lab[y, x] = n; pts = []
                while q:
                    cy, cx = q.popleft(); pts.append((cy, cx))
                    for dy, dx in ((1, 0), (-1, 0), (0, 1), (0, -1)):
                        yy, xx = cy + dy, cx + dx
                        if 0 <= yy < H and 0 <= xx < Wd and m[yy, xx] and not lab[yy, xx]: lab[yy, xx] = n; q.append((yy, xx))
                p = np.array(pts); boxes.append((len(p), p[:, 0].min(), p[:, 0].max(), p[:, 1].min(), p[:, 1].max()))
    return lab, boxes

def fill_holes(m):
    """m with every region not reachable from the edge set"""
    H, Wd = m.shape; out = np.zeros((H + 2, Wd + 2), bool); src = np.pad(m, 1)
    q = deque([(0, 0)]); out[0, 0] = True
    while q:
        y, x = q.popleft()
        for dy, dx in ((1, 0), (-1, 0), (0, 1), (0, -1)):
            yy, xx = y + dy, x + dx
            if 0 <= yy < H + 2 and 0 <= xx < Wd + 2 and not out[yy, xx] and not src[yy, xx]: out[yy, xx] = True; q.append((yy, xx))
    return ~out[1:-1, 1:-1]

def cut(im, row, body):
    """the crest on the chest of the jersey in that row (x 95-215, y 15-115 of the row's 225), on white"""
    a = np.asarray(im).astype(int)
    y0, x0 = row * 225 + 15, 95
    box = a[y0:y0 + 100, x0:x0 + 120]; H, Wd = box.shape[:2]
    m = np.abs(box - np.array(body)).sum(-1) > 75
    lab, boxes = components(m)
    def edge(b): return b[3] == 0 or b[4] == Wd - 1 or b[2] == H - 1       # (sleeves, stripes, the background: off the chest)
    cy, cx = 45, 60                                      # (the crest: the big piece nearest the chest's middle, and what lies by it)
    best = None
    for i, b in enumerate(boxes[1:], 1):
        n, ya, yb, xa, xb = b
        if n < 25 or edge(b) or n > 0.45 * H * Wd: continue
        d = abs((ya + yb) / 2 - cy) + abs((xa + xb) / 2 - cx) - 1.5 * n ** 0.5
        if best is None or d < best[0]: best = (d, i)
    if best is None: return None
    keep = {best[1]}; _, ya, yb, xa, xb = boxes[best[1]]
    for _ in range(3):
        for i, b in enumerate(boxes[1:], 1):
            n, a1, b1, c1, d1 = b
            if i in keep or edge(b) or b1 < ya - 1: continue   # (a patch or the collar above it: not the crest)
            if a1 <= yb + 4 and b1 >= ya - 4 and c1 <= xb + 4 and d1 >= xa - 4 and (b1 - a1) < 1.5 * (yb - ya + 6) and (d1 - c1) < 1.5 * (xb - xa + 6):
                keep.add(i); ya, yb, xa, xb = min(ya, a1), max(yb, b1), min(xa, c1), max(xb, d1)
    n0, my0, my1, mx0, mx1 = boxes[best[1]]                # (a small patch up in a corner beside the crest: not the crest)
    def patch(b):
        cyb, cxb = (b[1] + b[2]) / 2, (b[3] + b[4]) / 2; w = mx1 - mx0
        return b[0] < 0.5 * n0 and (b[2] < my0 + 2 or cyb < my0 + 0.25 * (my1 - my0) and not mx0 <= cxb <= mx1) or \
               b[0] < 0.15 * n0 and cyb < my0 + 0.3 * (my1 - my0) and (cxb < mx0 + 0.25 * w or cxb > mx1 - 0.25 * w)
    keep = {i for i in keep if i == best[1] or not patch(boxes[i])}
    ya = min(boxes[i][1] for i in keep); yb = max(boxes[i][2] for i in keep); xa = min(boxes[i][3] for i in keep); xb = max(boxes[i][4] for i in keep)
    mask = fill_holes(np.isin(lab, list(keep)))
    rgb = np.where(mask[..., None], box, 255)[ya:yb + 1, xa:xb + 1]
    return rgb.astype(np.uint8)

def small(rgb, S=48, pad=1):
    """a crest cut from the picture as the game's logo: scaled to fit, averaged in linear light, coloured as logos.py"""
    im = Image.fromarray(rgb); w, h = im.size; T = S - 2 * pad; sc = T / max(w, h)
    big = im.resize((max(1, round(w * sc)) * 8, max(1, round(h * sc)) * 8), Image.LANCZOS)
    canvas = Image.new('RGB', (S * 8, S * 8), 'white'); canvas.paste(big, ((S * 8 - big.width) // 2 // 8 * 8, (S * 8 - big.height) // 2 // 8 * 8))
    a = logos.lin(np.asarray(canvas)).reshape(S, 8, S, 8, 3).mean((1, 3))
    out = (np.where(a <= 0.0031308, a * 12.92, 1.055 * a ** (1 / 2.4) - 0.055) * 255).clip(0, 255)
    keep = logos.solids(Image.fromarray(np.dstack([rgb, np.full(rgb.shape[:2], 255, np.uint8)]), 'RGBA'))
    return logos.indexed(out, keep=keep)

def family(body): return 'black' if uniforms.black(body) else 'white' if uniforms.white(body) else 'colour'

if __name__ == '__main__':
    for season, q in SEASONS.items():
        key = 'current' if season == '2026-27' else '2025-26'
        os.makedirs(W + f'/logos/{key}', exist_ok=True)
        for t, nick in jerseys.NICK.items():
            im = jerseys.main_img(season, nick); js = uniforms.J[season][t]['jerseys']
            for name, row in alt_rows(season, t).items():
                fn = W + f'/logos/{key}/{t}_{name}.png'
                if (t, key) in SKIP: print(t, season, name, 'skipped'); continue
                own = NOWN.get((t, family(js[row]['body'])))
                if own:
                    svg = logos.dl(f'https://assets.nhle.com/logos/nhl/svg/{own}.svg{q}', W + f'/logos/svg/{own}_{key}.svg')
                    logos.make(svg).save(fn); print(t, season, name, own); continue
                rgb = cut(im, row, js[row]['body'])
                if rgb is None: print(t, season, name, 'no crest'); continue
                small(rgb).save(fn); print(t, season, name, 'row', row, rgb.shape[:2])
