#!/usr/bin/env python3
import os, sys; W = os.environ.get('ROSTERS_MODERN_WORK', 'out/rosters-modern'); sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))  # (the work folder: downloads, caches, the sets)
"""Each team's centre ice as the team paints it that season (Abdul 2026-11-28: our own, the logo alone, no text round the circle,
in its proper orientation; thefaceoff.net's centre ice archive as the reference for which logo, how big and which way up).

The reference (tfo.py's download: tfo/<TEAM>_<season>.jpg, 1000 x 1000, the rink across, the main camera at the bottom, the
faceoff circle's ring 365 from the middle) says which logo is painted, how big and turned how. Ours is drawn from nhl.com's own
SVG of that logo (logos.py's) where it has it, scaled to the logo's size in the reference; a design nhl.com has no SVG of (an
anniversary logo, a logo on a painted disc) is taken from the reference itself: the logo alone, inside the faceoff circle, the
centre red line and dot taken out, the bare ice clear.

The game's rink runs up the screen with the benches on the left, so the logo is turned 90 degrees anticlockwise (its top to the
benches' side, upright to the camera across from them), and the faceoff circle, 84 x 66 of the game's pixels, is squashed as the
game draws it. Two pictures:
  logos/<season>/ice/rgba/<TEAM>.png  80 x 64, full colour, clear round it: centred on the game's own centre ice (logocolor.c)
  logos/<season>/ice/<TEAM>.png       48 x 32, the game's own centre ice (the cartridge's centre ice palette, as rosters.c reads
                                      it): the same logo's middle in the 16 colours, what the Cartridge centre ice shows, and what
                                      logocolor.c finds the full-colour picture by
The cartridge's centre ice picture (its palette) comes from the cartridge's roster set exported (nhl94 --export-rosters
out/rosters/cartridge, from the user's own ROM): CART_ICE."""
import io, numpy as np, cairosvg
from PIL import Image, ImageDraw
import logos

CART_ICE = os.environ.get('CART_ICE', 'out/rosters/cartridge/art/ice/ANH.png')
C = (499.5, 500.0)              # (the reference's centre dot)
R_IN = 358                      # (inside its faceoff circle's ring)
GW, GH = 80, 64                 # (the full-colour picture: the game's faceoff circle, 84 x 66 at its ring's outside, inside it)
SX, SY = 41.5 / 365, 33 / 365   # (the reference's pixels to the game's: across the rink, along it)
IW, IH = 48, 32                 # (the game's own centre ice)

# what each season's centre ice has, where it is not the team's primary logo drawn from nhl.com's SVG:
#   ('ref', r)  the reference's own logo, inside radius r (a ring of text round it left out)
#   ('svg', r)  the primary logo, as big as the reference's inside radius r (its ring of text left out)
SEASON = {
    'current': {'CAR': ('ref', R_IN), 'CGY': ('ref', R_IN), 'DAL': ('ref', R_IN), 'DET': ('ref', R_IN), 'FLA': ('ref', R_IN),
                'LAK': ('svg', 215), 'MTL': ('svg', 262), 'NSH': ('ref', R_IN), 'NYR': ('svg', 200), 'PHI': ('ref', R_IN),
                'SJS': ('ref', R_IN), 'VGK': ('ref', R_IN)},
    '2025-26': {'CBJ': ('ref', R_IN), 'CGY': ('ref', R_IN), 'CHI': ('ref', R_IN), 'COL': ('ref', R_IN), 'DAL': ('ref', R_IN),
                'DET': ('ref', R_IN), 'FLA': ('ref', R_IN), 'LAK': ('ref', 228), 'MIN': ('ref', R_IN), 'MTL': ('svg', 262),
                'NSH': ('ref', R_IN), 'NYR': ('ref', 228), 'PHI': ('ref', R_IN), 'SJS': ('ref', R_IN), 'VGK': ('ref', R_IN),
                'WPG': ('ref', R_IN)},
}

def lin(a): a = a / 255; return np.where(a <= 0.04045, a / 12.92, ((a + 0.055) / 1.055) ** 2.4)

def clean(path):
    """the reference without the centre red line and dot (its columns filled from either side)"""
    a = np.asarray(Image.open(path).convert('RGB')).astype(float)
    l, r = a[:, 477:478], a[:, 522:523]; t = np.linspace(0, 1, 44)[None, :, None]
    a[:, 478:522] = l * (1 - t) + r * t
    return a

def fill_holes(m):
    """m with what the outside can't reach set"""
    im = Image.fromarray(np.pad(m, 1).astype(np.uint8) * 255, 'L').copy()   # (fromarray's shares the array: read only)
    ImageDraw.floodfill(im, (0, 0), 128)
    return (np.asarray(im) != 128)[1:-1, 1:-1]

def logo_of(a, r):
    """the reference's logo inside radius r: RGBA, the bare ice clear (the logo's own white inside it kept)"""
    H, Wd, _ = a.shape; yy, xx = np.mgrid[:H, :Wd]
    rr = (xx - C[0]) ** 2 + (yy - C[1]) ** 2
    inside = rr < (min(r, R_IN) - 4) ** 2
    ice = np.median(a[(rr > 369 ** 2) & (rr < 377 ** 2)], 0)   # (the bare ice just outside the ring, inside the arena's name)
    d = np.sqrt(((a - ice) ** 2).sum(-1))
    m = (rr < (min(r, R_IN) - 8) ** 2) & (d > 40)                 # (not the ring's own soft edge: it would close the logo in)
    al = np.where(fill_holes(m), 1.0, np.clip((d - 15) / 45, 0, 1)) * inside
    return np.dstack([a, al * 255]).astype(np.uint8), m

def svg_like(svg, m):
    """nhl.com's logo as big as the logo the reference has where m is, and where it is (a 1000 x 1000 RGBA like the reference)"""
    ys, xs = np.nonzero(m); x0, x1, y0, y1 = xs.min(), xs.max(), ys.min(), ys.max()
    png = cairosvg.svg2png(bytestring=svg, output_width=2048)
    im = logos.drop_marks(Image.open(io.BytesIO(png)).convert('RGBA')); im = im.crop(im.getbbox())
    sc = min((x1 - x0) / im.width, (y1 - y0) / im.height)
    im = im.resize((max(1, round(im.width * sc)), max(1, round(im.height * sc))), Image.LANCZOS)
    out = Image.new('RGBA', (1000, 1000), (0, 0, 0, 0))
    out.alpha_composite(im, (round((x0 + x1) / 2 - im.width / 2), round((y0 + y1) / 2 - im.height / 2)))
    return np.asarray(out)

def to_game(rgba):
    """the reference's picture as the game draws it: turned (top to the left), squashed as its circle is, GW x GH, averaged by cover"""
    im = Image.fromarray(rgba, 'RGBA').rotate(90, center=C, resample=Image.BICUBIC)
    hx, hy = GW / 2 / SX, GH / 2 / SY
    im = im.crop((round(C[0] - hx), round(C[1] - hy), round(C[0] + hx), round(C[1] + hy))).resize((GW * 8, GH * 8), Image.LANCZOS)
    return logos.average(im, GW, GH, 8)

def indexed(full, team):
    """the game's own centre ice: the middle IW x IH of the full-colour one in the cartridge's centre ice palette (its nearest colour
    by eye, the ice where it is mostly clear), each team's tiles its own (a pixel nudged where two teams' would match)"""
    pal = np.array(Image.open(CART_ICE).getpalette()[:48], float).reshape(16, 3)
    a = np.asarray(full).astype(float)[(GH - IH) // 2:(GH + IH) // 2, (GW - IW) // 2:(GW + IW) // 2]
    al = a[..., 3:] / 255; rgb = a[..., :3] * al + pal[0] * (1 - al)
    use = [i for i in range(1, 16) if i not in (1, 3, 4, 5)]        # (1, 3-5: the rink's own greys and black as the cartridge keeps them)
    d = ((lin(rgb)[..., None, :] - lin(pal[use])) ** 2).sum(-1)
    idx = np.array(use)[d.argmin(-1)]
    idx = np.where(al[..., 0] < 0.5, 0, idx).astype(np.uint8)
    rng = np.random.default_rng(int.from_bytes(team.encode(), 'big'))   # (a few pixels of each tile its own: no tile alike between teams)
    for ty in range(IH // 8):
        for tx in range(IW // 8):
            t = idx[ty * 8:ty * 8 + 8, tx * 8:tx * 8 + 8]
            if (t == 0).all(): continue
            ys, xs = np.nonzero(t)
            k = rng.integers(len(ys)); y, x = ys[k], xs[k]
            t[y, x] = 2 if t[y, x] != 2 else 13
    ice = Image.fromarray(idx, 'P'); ice.putpalette(Image.open(CART_ICE).getpalette())
    return ice

def centre(team, key, ref, svg):
    how, r = SEASON.get(key, {}).get(team, ('svg', R_IN))
    a = clean(ref)
    rgba, m = logo_of(a, r)
    if how == 'svg': rgba = svg_like(svg, m)
    full = to_game(rgba)
    return full, indexed(full, team + key)

if __name__ == '__main__':
    for key in sys.argv[1:] or ('2025-26', 'current'):
        os.makedirs(W + f'/logos/{key}/ice/rgba', exist_ok=True)
        for t in logos.T:
            full, ice = centre(t, key, W + f'/tfo/{t}_{key}.jpg', open(W + f'/logos/svg/{t}_{key}.svg', 'rb').read())
            full.save(W + f'/logos/{key}/ice/rgba/{t}.png'); ice.save(W + f'/logos/{key}/ice/{t}.png')
        print(key, 'ok')
