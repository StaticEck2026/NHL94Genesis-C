#!/usr/bin/env python3
import os, sys; W = os.environ.get('ROSTERS_MODERN_WORK', 'out/rosters-modern'); sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))  # (the work folder: downloads, caches, the sets)
"""Each team's centre ice as the team paints it that season (Abdul 2026-11-28/29: our own, in its proper orientation, the faceoff
circle's ring in the season's colour over it, a disc reaching the ring, a logo painted outside the circle drawn there; the arena's
name and the season's own red line as options; thefaceoff.net's centre ice archive the reference).

The reference (tfo.py's download: tfo/<TEAM>_<season>.jpg, 1000 x 1000, the rink across, the main camera at the bottom, the
faceoff circle's ring 361 to 365 from the middle, the bare ice white) is cut into what is painted on the ice, in its layers:
  the logo   what is painted that is not lettering: the logo or logos, a disc (all of it, its white too: it is paint), a logo
             painted outside the circle; with the ring (the reference's own, its colour)
  the text   the lettering on the bare ice round it (the arena's name, inside the ring or outside it) and the small marks with it
  the line   the centre red line as that rink paints it (cut from a stretch of it clear of the logo and the lettering)
The bare ice is clear (the game's own ice shows there: blue or white). The reference's centre red line and dot are taken out of
the logo and the text (the game draws its own line; the Realistic red line option draws the line layer).

The game's rink runs up the screen with the benches on the left, so the reference is turned 90 degrees anticlockwise (its top to
the benches' side) and squashed as the game draws the faceoff circle (84 x 68 of its pixels at the ring's outside). Pictures:
  logos/<season>/ice/rgba/<TEAM>.png  116 x 94, the logo and ring, centred on the game's own centre ice (logocolor.c)
  logos/<season>/ice/text/<TEAM>.png  116 x 94, the lettering, the same place
  logos/<season>/ice/line/<TEAM>.png  256 x 6, the red line along the rink, centred on the centre dot (its top row the benches' side)
  logos/<season>/ice/<TEAM>.png       48 x 32, the game's own centre ice (the cartridge's centre ice palette, as rosters.c reads
                                      it): the logo's middle in the 16 colours, what the Cartridge centre ice shows, and what
                                      logocolor.c finds the full-colour pictures by
The cartridge's centre ice picture (its palette) comes from the cartridge's roster set exported (nhl94 --export-rosters
out/rosters/cartridge, from the user's own ROM): CART_ICE."""
import numpy as np
from PIL import Image
from scipy import ndimage
import logos

CART_ICE = os.environ.get('CART_ICE', 'out/rosters/cartridge/art/ice/ANH.png')
C = (499.5, 500.0)              # (the reference's centre dot)
RING = (352, 378)               # (its faceoff circle's ring, 361 to 365, with its soft edges)
HOLE = 230000                   # (a hole in a logo bigger than this: the bare ice inside a ring, not the logo's white)
R_MAX = 500                     # (as far out as anything is taken: the lettering outside the ring)
GW, GH = 116, 94                # (the pictures: the game's pixels round its centre ice)
SX, SY = 42 / 365, 34 / 365     # (the reference's pixels to the game's: across the rink, along it; the ring's outside to the game's)
IW, IH = 48, 32                 # (the game's own centre ice)
LINE = (476, 524)               # (the reference's red line, its edges with it)
LINE_H = 6                      # (the game's red line: 4 rows, and a dithered row each side of it)
LINE_W = 256                    # (the line's picture: as long as the rink is wide either side of the centre)
BAND = (480, 520)               # (the band of the reference squashed to them: the line's 25 to about 2.5 rows)
FADE = 0.85                     # (paint on ice, not a sticker: logocolor.c blends it this much over the ice; noted for the sheets)

# where the rules above go wrong for a centre ice (the reference's name, as tfo/): what closes a logo's white (close: how far
# apart its edges can be, the reference's pixels), and fill False where its holes are the ice (lettering's counters)
FIX = {'WSH_1992-93': dict(fill=False),                    # (the Capitals wordmark: its letters' holes the ice; Abdul 2026-11-29)
       'PIT_1992-93': dict(close=24), 'PIT_1993-94': dict(close=24),   # (the penguin's belly white, open on one side)
       'NYI_1992-93': dict(hull=True), 'NYI_1993-94': dict(hull=True),
       'TBL_current': dict(fill=False), 'TBL_2025-26': dict(fill=False)}   # (the bolt's circle: the ice inside it)   # (round logos: the NY's white, open at the disc's edge)

def hull(m):
    """each part of m filled out to its convex hull"""
    from scipy.spatial import ConvexHull
    from PIL import ImageDraw
    out = Image.new('L', (m.shape[1], m.shape[0]), 0); dr = ImageDraw.Draw(out)
    lab, n = ndimage.label(m)
    for i in range(1, n + 1):
        ys, xs = np.nonzero(lab == i)
        if len(xs) < 10: continue
        pts = np.c_[xs, ys]; h = ConvexHull(pts)
        dr.polygon([tuple(map(int, pts[k])) for k in h.vertices], fill=255)
    return (np.asarray(out) > 0) | m

def lin(a): a = a / 255; return np.where(a <= 0.04045, a / 12.92, ((a + 0.055) / 1.055) ** 2.4)

YY, XX = np.mgrid[:1000, :1000]
RR = np.hypot(XX - C[0], YY - C[1])
ANG = np.arctan2(YY - C[1], XX - C[0])

def load(path):
    return np.asarray(Image.open(path).convert('RGB')).astype(float)

def ice_of(a):
    return np.median(a[(RR > 369) & (RR < 377)], 0)   # (the bare ice just outside the ring)

def clean(a):
    """the reference without the centre red line and dot: each half of its columns the design beside it, mirrored (sharp, not a
    blur: Abdul 2026-11-29)"""
    a = a.copy()
    m = (LINE[0] + LINE[1]) // 2
    for x in range(LINE[0], m): a[:, x] = a[:, 2 * LINE[0] - 1 - x]
    for x in range(m, LINE[1]): a[:, x] = a[:, 2 * LINE[1] - 1 - x]
    return a

def disk(r):
    y, x = np.mgrid[-r:r + 1, -r:r + 1]
    return x * x + y * y <= r * r

def regular(solid, band, red, ice):
    """the line's pattern where it is even (holes alike, as far apart alike): the game's pixels it repeats in and the hole's length
    in it, (P, H); None where it is not (a solid line, or long stretches of each)"""
    d = np.sqrt(((band - ice) ** 2).sum(-1))
    t = np.clip((((band - ice) * (red - ice)).sum(-1)) / max(((red - ice) ** 2).sum(), 1), 0, 1)
    off = np.sqrt(((band - (ice + t[..., None] * (red - ice))) ** 2).sum(-1))
    known = (off < 80).all(1) & (np.abs(np.arange(1000) - C[1]) > 370)        # (the line alone: outside the circle and its lettering)
    holes, fills = [], []
    for part in (np.arange(0, 130), np.arange(870, 1000)):
        runs, y0 = [], None                                                     # (each run of rows alike: (from, to, solid, whole))
        for y in list(part) + [None]:
            if y is not None and known[y] and y0 is not None and solid[y] == solid[y0]: continue
            if y0 is not None: runs.append((y0, y, solid[y0]))
            y0 = y if y is not None and known[y] else None
        for i in range(1, len(runs) - 1):                                       # (the whole ones: another run each side, touching)
            r = runs[i]
            if runs[i - 1][1] == r[0] and runs[i + 1][0] == r[1]: (fills if r[2] else holes).append(r[1] - r[0])
    if len(holes) < 2 or len(fills) < 2: return None
    h, f = np.median(holes), np.median(fills)
    if np.std(holes) > 0.35 * h or np.std(fills) > 0.35 * f or h + f > 200: return None
    P = max(2, int(round((h + f) * SX)))
    H = int(np.clip(round(h / (h + f) * P), 1, P - 1))
    return P, H

CIRCLE_G = 365 * SX               # (the circle's edge, the game's pixels from the centre)
OUT_R = 139                     # (the reference's rows outside the face off circle at each end: 0-138, 861-999)

def outer_line(solid):
    """the line outside the face off circle, as the game's pixels: (P, H), a hole of H pixels every P (H 0: solid; H P: open). From
    the reference's stretch outside the circle (both ends, read from the circle out): its period and how much of it is solid, drawn
    evenly. Reflecting the reference past its ends instead ran its middle (inside the circle, under the logo) out to the boards, and
    a design finer than the game's pixels came out as stray runs: solid, then double, then dashed (Abdul 2026-11-30, Buffalo and
    Columbus)"""
    top, bot = solid[:OUT_R][::-1], solid[1000 - OUT_R:]                         # (each from the circle out)
    seg = top & bot if (top != bot).mean() < 0.2 else top                        # (the two ends alike: both; else the benches' side)
    if seg.mean() >= 0.9: return 1, 0
    if seg.mean() <= 0.1: return 1, 1
    best, per, dipped = 0.0, OUT_R, False
    for lag in range(4, OUT_R - 20):                                            # (the period: where the stretch is most like itself moved on,
        x, y = seg[:-lag].astype(float), seg[lag:].astype(float)                #  after it has first been unlike: long runs are alike to
        if x.std() == 0 or y.std() == 0: continue                               #  themselves a little way on, which is no period)
        c = np.corrcoef(x, y)[0, 1]
        dipped = dipped or c < 0
        if dipped and c > best + 0.02 and c >= 0.6: best, per = c, lag
    f = seg[OUT_R - per:].mean()                                                 # (solid, of one period)
    P = max(3, int(round(per * SX)))
    H = int(np.clip(round((1 - f) * P), 1, P - 1))
    return P, H

def line_tile(a, ice):
    """the red line along the game's rink as pixel art (Abdul 2026-11-29: crisp, solid or the traditional open design, never
    blurred): LINE_W of the game's pixels centred on the centre dot, LINE_H rows (the game's line and its dithered edges, all of
    it replaced): its edges clear, its 4 middle rows the line in the reference's red, one even pattern along all of it (Abdul
    2026-11-30: Buffalo's went solid, double, then dashed; Columbus's had a hole, then a pattern, then solid): solid where it is
    solid, holes (its outer rows only) as the reference's stretch of it outside the circle has them, by regular or outer_line"""
    band = a[:, BAND[0]:BAND[1]]
    d = np.sqrt(((band - ice) ** 2).sum(-1))
    outer = np.r_[0:100, 900:1000]
    paint = band[outer][d[outer] > 60]
    if len(paint) < 50: return None
    red = np.median(paint, 0)
    mid = band.shape[1] // 2
    solid = np.sqrt(((band[:, mid - 3:mid + 3].mean(1) - red) ** 2).sum(-1)) < 70   # (the line's middle red: solid; else open)
    n = LINE_W * 8
    ry = np.round(C[1] + ((np.arange(n) + 0.5) / 8 - LINE_W / 2) / SX).astype(int)   # (each eighth of a game pixel's reference row)
    P, H = regular(solid, band, red, ice) or outer_line(solid)                 # (the pattern: even where the reference's holes are alike,
    k = (np.arange(LINE_W) - LINE_W // 2) % P                                   #  else as its stretch outside the circle comes out)
    full = k >= H                                                                # (one pattern from the boards to the boards, under the logo too)
    out = np.zeros((LINE_H, LINE_W, 4), np.uint8)
    c = np.r_[np.round(red).clip(0, 255), 255].astype(np.uint8)
    out[1, :] = out[LINE_H - 2, :] = c                                           # (its edges: always)
    out[2:LINE_H - 2, full] = c                                                  # (its middle: where solid)
    return Image.fromarray(out[::-1].copy(), 'RGBA')

def layers(path, report=None):
    """the reference cut into the logo (with the ring) and the text: two 1000 x 1000 RGBA, and the line's tile"""
    fix = FIX.get(os.path.splitext(os.path.basename(path))[0], {})
    a0 = load(path); ice = ice_of(a0)
    line = line_tile(a0, ice)
    a = clean(a0)
    d = np.sqrt(((a - ice) ** 2).sum(-1))
    paint = (d > 40) & (RR < R_MAX)
    inner = RR < RING[0]
    ang = np.round((ANG + np.pi) / (2 * np.pi) * 720).astype(int) % 720
    rim = (RR > 330) & (RR < RING[0])
    reach = np.bincount(ang[rim], weights=paint[rim], minlength=720) / np.maximum(np.bincount(ang[rim], minlength=720), 1)
    disc = paint[inner].mean() > 0.55 and (reach > 0.5).mean() > 0.6   # (a disc: most of the circle paint, reaching the ring)
    if disc:                                                   # (a disc reaches the ring: stretched out to it where it stops short)
        edge = []
        for k in range(0, 720, 4):
            sel = (ang == k) & (RR > 250) & (RR < 359)
            r, p = RR[sel], paint[sel]
            o = np.argsort(r); r, p = r[o], p[o]
            out = np.nonzero(p)[0]
            edge.append(r[out[-1]] if len(out) else 250)
        e = float(np.median(edge))
        if e < 359:
            k = e / 361
            src = RR < 361
            sy, sx = C[1] + (YY - C[1]) * k, C[0] + (XX - C[0]) * k
            st = np.dstack([ndimage.map_coordinates(a[..., i], [sy, sx], order=1) for i in range(3)])
            a = np.where(src[..., None], st, a)
            d = np.sqrt(((a - ice) ** 2).sum(-1)); paint = (d > 40) & (RR < R_MAX)
        if report is not None: report['disc_edge'] = round(e, 1)
    # what crosses the ring (a logo over it, a disc reaching past it) keeps it; the ring itself parts what is inside from outside
    ang = np.round((ANG + np.pi) / (2 * np.pi) * 1440).astype(int) % 1440
    ring = (RR >= RING[0]) & (RR < RING[1])
    across = np.bincount(ang[ring], weights=paint[ring], minlength=1440) / np.maximum(np.bincount(ang[ring], minlength=1440), 1)
    crossing = ndimage.binary_opening(across > 0.95, np.ones(3, bool))
    parts = paint & ~(ring & ~crossing[ang])
    lab, n = ndimage.label(parts, np.ones((3, 3), bool))
    logo = np.zeros_like(paint); text = np.zeros_like(paint); big_logo = logo
    if n:
        sl = ndimage.find_objects(lab)
        rmin = ndimage.minimum(RR, lab, range(1, n + 1)); rmax = ndimage.maximum(RR, lab, range(1, n + 1))
        size = ndimage.sum(parts, lab, range(1, n + 1))
        is_logo = np.zeros(n + 1, bool); is_big = np.zeros(n + 1, bool)
        for i in range(n):
            big = max(sl[i][0].stop - sl[i][0].start, sl[i][1].stop - sl[i][1].start)
            is_big[i + 1] = big >= 150
            if rmin[i] >= RING[0] - 4:  is_logo[i + 1] = big >= 150 and size[i] > 4000      # (outside: a logo, or lettering)
            elif rmax[i] < RING[1]:     is_logo[i + 1] = rmin[i] < 230 or big >= 120             # (inside: the logo, or lettering round it)
            else:                       is_logo[i + 1] = True                                    # (across the ring: a logo)
            if size[i] < 30: is_logo[i + 1] = False
        logo = is_logo[lab] & parts
        big_logo = is_big[lab] & logo
        text = ~is_logo[lab] & (lab > 0) & ~(ring & ~crossing[ang])
    # the logo's own white (paint, not ice) kept: a big logo's holes filled (not a small mark's: its middle is the ice), not a hole
    # as big as the bare ice round a logo inside a ring; a solid disc all of it inside the ring
    fill = big_logo.copy()
    ang2 = np.round((ANG + np.pi) / (2 * np.pi) * 720).astype(int) % 720
    rim, gap = (RR > 338) & (RR < 358), (RR > 318) & (RR < 334)
    has = np.bincount(ang2[rim], weights=paint[rim], minlength=720) > 0
    clear = np.bincount(ang2[gap], weights=paint[gap], minlength=720) == 0
    if (has & clear).mean() > 0.25:                            # (a thin circle round the logo, inside the ring: an outline, not a disc)
        fill &= ~((RR > 334) & (RR < 362))
    closed = ndimage.binary_closing(fill, disk(fix.get('close', 6))) if fix.get('fill', True) else fill
    if fix.get('hull'): closed = hull(closed)
    holes, nh = ndimage.label(ndimage.binary_fill_holes(closed) & ~closed)
    if nh and fix.get("fill", True):                           # (not the bare ice a ring of lettering goes round: the circle's own)
        hs = ndimage.sum(holes > 0, holes, range(1, nh + 1))
        closed |= np.r_[False, hs < HOLE][holes] & (holes > 0)
    core = (closed | logo) & (RR < R_MAX)
    if disc and paint[inner].mean() > 0.85: core |= RR < 362
    soft = np.clip((d - 15) / 45, 0, 1)
    al_logo = np.where(core, 1.0, soft * ndimage.binary_dilation(logo, disk(3)))
    # the ring, the reference's own colour, as thick as the game's (1 to 2 of its pixels: about 13 of the reference's)
    rp = ring & ~crossing[ang] & (RR > 358) & (RR < 368) & paint
    if rp.sum() > 500:
        col = np.median(a[rp], 0)
        band = ~crossing[ang] & (RR > 353) & (RR < 368)
        edge = np.clip(np.minimum(RR - 353, 368 - RR), 0, 1)
        a = np.where(band[..., None], a * (1 - edge[..., None]) + col * edge[..., None], a)
        al_logo = np.where(band, np.maximum(al_logo, edge), al_logo)
    al_text = soft * ndimage.binary_dilation(text, disk(2)) * ~core
    if report is not None: report.update(disc=disc, logo=int(logo.sum()), text=int(text.sum()))
    mk = lambda c, al: np.dstack([c, al * 255]).clip(0, 255).astype(np.uint8)
    # the lettering solid (Abdul 2026-11-29, the second of four looks): each letter its own colour all through, its cover stronger
    tc = a.copy(); lab, n = ndimage.label(al_text > 0.3)
    for i, sl in enumerate(ndimage.find_objects(lab)):
        sel = (lab[sl] == i + 1) & (al_text[sl] > 0.8)
        if sel.any(): tc[sl][lab[sl] == i + 1] = np.median(a[sl][sel], 0)
    return mk(a, al_logo), mk(tc, np.minimum(1, al_text * 1.5)), line

def to_game(rgba):
    """the reference's picture as the game draws it: turned (top to the left), squashed as its circle is, GW x GH, averaged by cover"""
    im = Image.fromarray(rgba, 'RGBA').rotate(90, center=C, resample=Image.BICUBIC)
    hx, hy = GW / 2 / SX, GH / 2 / SY
    im = im.crop((round(C[0] - hx), round(C[1] - hy), round(C[0] + hx), round(C[1] + hy))).resize((GW * 8, GH * 8), Image.LANCZOS)
    return logos.average(im, GW, GH, 8)

def indexed(full, team):
    """the game's own centre ice: the middle IW x IH of the full-colour one in the cartridge's centre ice palette (its nearest colour
    by eye, the ice where it is mostly clear)"""
    pal = np.array(Image.open(CART_ICE).getpalette()[:48], float).reshape(16, 3)
    a = np.asarray(full).astype(float)
    yy, xx = np.mgrid[0:GH, 0:GW]
    e = ((xx - (GW - 1) / 2) / 42) ** 2 + ((yy - (GH - 1) / 2) / 34) ** 2
    inner = np.where((e < 0.78)[..., None], a, 0)                   # (inside the faceoff ring: the logo)
    ys, xs = np.nonzero(inner[..., 3] > 40)
    if len(ys) and (xs.max() - xs.min() + 1 > IW or ys.max() - ys.min() + 1 > IH):   # (bigger than the crest: all of it, smaller)
        box = inner[ys.min():ys.max() + 1, xs.min():xs.max() + 1]
        k = min(IW / box.shape[1], IH / box.shape[0])
        w, h = max(1, round(box.shape[1] * k)), max(1, round(box.shape[0] * k))
        pm = box.copy(); pm[..., :3] *= pm[..., 3:] / 255            # (premultiplied, so the clear edge adds no dark)
        sm = np.asarray(Image.fromarray(pm.astype(np.uint8), 'RGBA').resize((w, h), Image.LANCZOS)).astype(float)
        sm[..., :3] = np.where(sm[..., 3:] > 0, sm[..., :3] * 255 / np.maximum(sm[..., 3:], 1), 0)
        a = np.zeros((IH, IW, 4)); y0, x0 = (IH - h) // 2, (IW - w) // 2; a[y0:y0 + h, x0:x0 + w] = sm
    else:
        a = a[(GH - IH) // 2:(GH + IH) // 2, (GW - IW) // 2:(GW + IW) // 2]
    al = a[..., 3:] / 255; rgb = a[..., :3] * al + pal[0] * (1 - al)
    use = [i for i in range(1, 16) if i not in (1, 3, 4, 5)]        # (1, 3-5: the rink's own greys and black as the cartridge keeps them)
    d = ((lin(rgb)[..., None, :] - lin(pal[use])) ** 2).sum(-1)
    idx = np.array(use)[d.argmin(-1)]
    idx = np.where(al[..., 0] < 0.5, 0, idx).astype(np.uint8)
    # (no pixel nudged to tell teams' tiles apart any more: they showed as stray dots over the ice, Abdul 2026-11-29)
    ice = Image.fromarray(idx, 'P'); ice.putpalette(Image.open(CART_ICE).getpalette())
    return ice

def make(ref, dirs, name, team, report=None):
    """the reference's layers into dirs (the logo's, the text's, the line's: NAME.png in each), and the game's own centre ice"""
    logo, text, line = layers(ref, report)
    full = to_game(logo)
    # the centre dot, as pixel art (the reference's colour): on the logo, and on the red line (drawn over it)
    c0 = load(ref)[488:512, 488:512].reshape(-1, 3)
    blue = c0[(c0[:, 2] > c0[:, 0] + 40)]
    dot = tuple(int(v) for v in (np.median(blue, 0) if len(blue) > 20 else (40, 70, 190))) + (255,)
    full = full.copy(); line = line.copy() if line is not None else None
    px = full.load(); cx, cy = GW // 2, GH // 2
    for y in range(cy - 2, cy + 2):
        for x in range(cx - 2, cx + 2):
            if (x in (cx - 2, cx + 1)) and (y in (cy - 2, cy + 1)): continue    # (its corners: round)
            px[x, y] = dot
            if line is not None: line.load()[x - cx + LINE_W // 2, y - cy + LINE_H // 2] = dot
    for d in dirs: os.makedirs(d, exist_ok=True)
    full.save(f'{dirs[0]}/{name}.png'); to_game(text).save(f'{dirs[1]}/{name}.png')
    if line is not None: line.save(f'{dirs[2]}/{name}.png')
    elif os.path.exists(f'{dirs[2]}/{name}.png'): os.remove(f'{dirs[2]}/{name}.png')
    return indexed(full, team)

if __name__ == '__main__':
    for key in sys.argv[1:] or ('2025-26', 'current'):
        ice_dir = W + f'/logos/{key}/ice'
        for t in logos.T:
            rep = {}
            ice = make(W + f'/tfo/{t}_{key}.jpg', [ice_dir + '/rgba', ice_dir + '/text', ice_dir + '/line'], t, t + key, rep)
            ice.save(W + f'/logos/{key}/ice/{t}.png')
            print(key, t, rep)
        print(key, 'ok')
