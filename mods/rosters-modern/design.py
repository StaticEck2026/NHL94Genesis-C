#!/usr/bin/env python3
"""A jersey's design read from nhluniforms.com's picture of it (Abdul 2026-11-29): the body, the shoulder yoke (or none), the
sleeve's stripes and its lower sleeve, the waist's bands top to bottom, the pants and their side stripes, the socks and their
bands, the helmet. Each is read along a line across the part in the picture (the hem's middle, the sleeve from the shoulder to
the cuff, the sock top to bottom), the colours in the order they come; the picture's grey backdrop (as its left edge has it on
that row) ends the line.

The main picture (480 wide, a jersey to a row of 225: front, back, the sock at the left, the helmet and, under the first row,
the pants) and the special jerseys' (230 x 120: front, back, the pants at the left, the helmet and the sock at the right) are
laid out alike from team to team, so the lines are fixed for each. A main picture's row has its own pants at its bottom right.

    python3 design.py <season> <team> ...     (prints each jersey's design)"""
import os, sys; W = os.environ.get('ROSTERS_MODERN_WORK', 'out/rosters-modern'); sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import numpy as np
from PIL import Image

def lum(c): return 0.299 * c[0] + 0.587 * c[1] + 0.114 * c[2]
def far(a, b, t=70): return sum(abs(int(x) - int(y)) for x, y in zip(a, b)) > t

# the lines, as (x0, y0, x1, y1) in the picture (a main picture's from its row's top), and the boxes (x0, y0, x1, y1)
MAIN = dict(hem=(135, 90, 135, 165), sleeve=(105, 45, 35, 85), sock=(75, 103, 75, 224), yoke=(88, 18, 112, 30),
            torso=(65, 25, 120, 80), helmet=(355, 10, 400, 60), pants=(385, 185, 470, 224), pants_line=(378, 212, 470, 212))
SPECIAL = dict(hem=(68, 40, 68, 80), sleeve=(48, 22, 18, 42), sock=(212, 2, 212, 60), yoke=(44, 8, 58, 14),
               torso=(44, 30, 56, 40), helmet=(172, 8, 200, 36), pants=(14, 58, 48, 110), pants_line=(8, 95, 52, 95))
OLD = dict(hem=(135, 85, 135, 165), sleeve=(95, 40, 0, 40), sock=(50, 68, 50, 200), yoke=(90, 12, 115, 24),
           torso=(60, 25, 130, 90), helmet=(345, 2, 400, 60))   # (the older pictures, 1990s: a jersey to a row of 220, the sleeves level)
MINRUN = dict(main=2, special=1)
def layout(h):
    """a main picture's lines and row height: rows of 225 (today's pictures) or 220 (the older ones)"""
    return (MAIN, 225) if h % 225 == 0 else (OLD, 220)

def is_bg(a, x, y): return sum(abs(int(p) - int(q)) for p, q in zip(a[y, x], a[y, 1])) < 20

def row_top(a, row, rh):
    """where row's jerseys start in a main picture: today's pictures set them about 213 apart in rows of 225 (Abdul 2026-11-29:
    the later rows' lines fell on the wrong parts), so each row is found by the front jersey's collar (y 20 in the first row)"""
    if rh != 225: return row * rh
    for y in range(max(0, row * 225 - 45), min(a.shape[0], row * 225 + 80)):
        if sum(not is_bg(a, x, y) for x in range(120, 151, 3)) >= 8: return max(0, y - 20)
    return row * rh

def helmet_of(a, y0, y1):
    """the helmet of the rows y0 ... y1 (a main picture's: at the right, at the top or, where the pants are, lower down): the
    blob of its size (30 to 70 across) there; its colour the commonest of its top part (the shell, above the cage and strap)"""
    from scipy.ndimage import label, find_objects
    x0 = 250; sub = a[y0:y1, x0:]
    if not sub.size: return None
    fg = np.abs(sub.astype(int) - sub[:, :1].astype(int) * 0 - a[y0:y1, 1:2].astype(int)).sum(2) >= 20
    lab, n = label(fg); best = None
    for i, sl in enumerate(find_objects(lab)):
        h, w = sl[0].stop - sl[0].start, sl[1].stop - sl[1].start
        if sl[0].start == 0 or sl[0].stop >= sub.shape[0]: continue      # (cut off by the row's edge: another row's pants)
        if 28 <= h <= 72 and 28 <= w <= 80 and (best is None or (lab[sl] == i + 1).sum() > best[1]): best = (sl, (lab[sl] == i + 1).sum(), i + 1)
    if best is None: return None
    sl, _, k = best; top = sl[0].start + (sl[0].stop - sl[0].start) * 2 // 5
    px = sub[sl[0].start:top, sl[1]][lab[sl[0].start:top, sl[1]] == k].astype(int)
    if len(px) < 8: return None
    q = px // 32; key = q[:, 0] * 64 + q[:, 1] * 8 + q[:, 2]; u, c = np.unique(key, return_counts=True)
    return tuple(int(v) for v in px[key == u[c.argmax()]].mean(0).round())

def runs(a, line, minrun):
    """the colours along the line, as [colour, pixels]: like neighbours merged, the picture's outlines and edges (shorter than
    minrun) left out; it starts at the first pixel off the backdrop and ends at the next on it"""
    x0, y0, x1, y1 = line; n = int(max(abs(x1 - x0), abs(y1 - y0))) + 1; out = []; started = False; gap = 0
    for i in range(n):
        x = int(round(x0 + (x1 - x0) * i / (n - 1))); y = int(round(y0 + (y1 - y0) * i / (n - 1)))
        if y >= a.shape[0] or x >= a.shape[1]: break
        if is_bg(a, x, y):
            gap += 1
            if started and gap >= 3: break                       # (an edge's pixel can be the backdrop's grey: 3 in a row end it)
            continue
        started = True; gap = 0; c = a[y, x].astype(int)
        if out and not far(out[-1][0], c): out[-1][1] += 1; out[-1][2] += c
        else: out.append([c, 1, c.copy()])
    out = [[tuple(int(v) for v in (s / k).round()), k] for _, k, s in out]
    def merge(rs):
        m = []
        for c, k in rs:
            if m and not far(m[-1][0], c): m[-1][1] += k
            else: m.append([c, k])
        return m
    longs = [i for i, r in enumerate(out) if r[1] >= minrun]
    def gap(i):                                                  # (a line a pixel thin between two bands of one colour, of a
        c = out[i][0]                                            #  colour the line has elsewhere: Nashville's gold, navy, gold)
        before = [j for j in longs if j < i]; after = [j for j in longs if j > i]
        if not before or not after: return False
        p, q = out[before[-1]][0], out[after[0]][0]
        return not far(p, q, 40) and far(c, p) and any(not far(c, out[j][0], 30) for j in longs)
    keep = merge([r for i, r in enumerate(out) if r[1] >= minrun or gap(i)])
    def between(c, p, q):                                        # (a blend of its neighbours: an edge drawn soft)
        d = np.array(q, float) - np.array(p, float); dd = float(d @ d)
        if dd < 1: return False
        t = min(1, max(0, float((np.array(c, float) - p) @ d) / dd))
        return float(np.abs(np.array(p, float) + t * d - c).sum()) < 40
    bg = tuple(int(v) for v in a[min(max(y0, y1), a.shape[0] - 1), 1])
    for i in range(len(keep) - 1, -1, -1):
        p = keep[i - 1][0] if i else None; q = keep[i + 1][0] if i + 1 < len(keep) else bg
        c = keep[i][0]
        if keep[i][1] <= 4 and p is not None and between(c, p, q) and far(c, p) and far(c, q): del keep[i]
        elif keep[i][1] <= 4 and p is not None and not far(p, q, 30) and max(c) - min(c) < 16 and not far(c, p, 250): del keep[i]   # (a seam: a grey line drawn over a band)
    return merge(keep)

def mode(a, box, minpx=8):
    """the commonest colour of the box off the backdrop (the colours a step of 32 apart)"""
    x0, y0, x1, y1 = box; px = []
    for y in range(y0, min(y1, a.shape[0])):
        for x in range(x0, min(x1, a.shape[1])):
            if not is_bg(a, x, y): px.append(a[y, x])
    if len(px) < minpx: return None
    px = np.array(px).astype(int); k = px // 32; key = k[:, 0] * 64 + k[:, 1] * 8 + k[:, 2]
    u, n = np.unique(key, return_counts=True); sel = key == u[n.argmax()]
    return tuple(int(v) for v in px[sel].mean(0).round())

def three(bands, pad):
    """3 bands from the list: a colour seen twice loses its thinner one, then the thinnest go; too few: pad after"""
    b = [list(x) for x in bands]
    while len(b) > 3:
        dup = [i for i in range(len(b)) if any(j != i and not far(b[j][0], b[i][0]) for j in range(len(b)))]
        pool = dup or range(len(b))
        del b[min(pool, key=lambda i: b[i][1])]
    out = [tuple(x[0]) for x in b]
    return out + [tuple(pad)] * (3 - len(out))

def pants_of(a, kind, row, m):
    """the pants and their side stripes (front last) of row row: a main picture's pants are drawn at its right edge (x 440: the
    pants, about 105 high, and helmets, about 45), each the row its top is in; a row with none has None (the first row's are worn)"""
    if kind == 'special':
        p = mode(a, SPECIAL['pants'], 150)
        pl = runs(a, SPECIAL['pants_line'], m) if p is not None else []
        return p, ([c for c, _ in pl if far(c, p)][:2] if p is not None else [])
    x = 440; spans = []; y = 0
    while y < a.shape[0]:
        if is_bg(a, x, y): y += 1; continue
        y0 = y
        while y < a.shape[0] and not all(is_bg(a, x, y + k) for k in range(3) if y + k < a.shape[0]): y += 1
        if y - y0 >= 70: spans.append((y0, y))
    rh = layout(a.shape[0])[1]; tops = [row_top(a, r, rh) for r in range(a.shape[0] // rh)] + [a.shape[0]]
    mine = [s for s in spans if tops[row] <= s[0] + 10 < tops[row + 1]]
    if not mine: return None, []
    y0, y1 = mine[0]
    p = mode(a, (400, y0, 475, y1), 150)
    yl = min(y1 - 4, y0 + (y1 - y0) * 3 // 4)
    pl = runs(a, (378, yl, 470, yl), m)
    return p, [c for c, _ in pl if far(c, p)][:2]

def palette_of(a, minpx=150):
    """the picture's own colours: those that fill a good part of it (each a step of 32 apart, 150 pixels or more off the backdrop)"""
    bg = np.abs(a.astype(int) - a[:, 1:2].astype(int)).sum(2) < 20
    px = a[~bg].astype(int); k = px // 32; key = k[:, 0] * 64 + k[:, 1] * 8 + k[:, 2]
    u, n = np.unique(key, return_counts=True)
    return [tuple(int(v) for v in px[key == x].mean(0).round()) for x, c in zip(u, n) if c >= minpx]

def snap(c, pal, t=170):
    """a thin stripe's colour (soft at its edges, so blended with what is round it) as the nearest of the picture's own (Abdul
    2026-11-29: the Rangers' sleeves read grey and dark red, not white and red)"""
    if not pal: return tuple(c)
    best = min(pal, key=lambda p: sum(abs(int(x) - int(y)) for x, y in zip(p, c)))
    return best if sum(abs(int(x) - int(y)) for x, y in zip(best, c)) < t else tuple(c)

def pattern(bands, ground, parted=False):
    """a stripe pattern as the PC's sprites draw it (trained on NHL 95 PC's own jerseys and Abdul's handcrafted ones): the bands
    less those of the ground colour between them (the jersey's body, the sock's), then its outer colour and its middle one"""
    g = []
    for i, c in enumerate(bands):
        if far(c, ground): g.append(c)
        elif parted and g and i + 1 < len(bands) and not far(bands[i + 1], g[-1]): g.append(c)   # (the waist's: it parts two bands of one colour, kept)
    if not g: return tuple(ground), tuple(ground)
    return tuple(g[0]), tuple(g[len(g) // 2])

def read(img, kind='main', row=0, body=None, name=''):
    """the design of the jersey in row row of the picture (kind main or special); body: its body colour when known (jerseys.py's,
    read round the crest); name: a special's file. The sock, the pants and the helmet are read from their own pieces (cutout.py:
    Abdul 2026-11-29, each piece cut out first), the fixed lines where a piece is not found"""
    a = full = np.asarray(img.convert('RGB')); m = MINRUN[kind]
    L, rh = layout(a.shape[0]) if kind == 'main' else (SPECIAL, 0)
    if kind == 'main': y0 = row_top(full, row, rh); a = a[y0:y0 + rh]
    body = tuple(body) if body is not None else mode(a, L['torso'])
    yoke = mode(a, L['yoke'], 4)
    if yoke is None or not far(yoke, body, 90): yoke = None
    pal = palette_of(a)
    sn = lambda rs: [[snap(c, pal), k] if k <= 4 else [c, k] for c, k in rs]
    hem = sn(runs(a, L['hem'], m))
    while hem and not far(hem[0][0], body): hem.pop(0)            # (the body above the bands)
    o, mid = pattern([c for c, _ in hem], body, True)
    waist = [o, mid, o]
    sl = sn(runs(a, L['sleeve'], m))
    u = max(range(max(1, len(sl) // 2)), key=lambda i: sl[i][1]) if sl else 0     # (the upper sleeve: the most of its first half)
    upper = sl[u][0] if sl else body
    rest = sl[u + 1:]
    total = sum(k for _, k in sl) or 1
    cuff = rest.pop()[0] if rest and rest[-1][1] >= total * 0.25 else upper
    o, mid = pattern([c for c, _ in rest], upper)
    sleeve = [o, mid, o]
    try:
        import cutout; P = cutout.pieces(img, kind, row, name)
    except Exception: P = {}
    def masked(k):                                                # (the picture with all but piece k the backdrop)
        q = P.get(k)
        return None if q is None or not q.any() else np.where(q[..., None], full, full[:, 1:2])
    ms = masked('sock')
    if ms is not None:
        ys, xs = np.nonzero(P['sock']); cx = int(np.median(xs))
        so = sn(runs(ms, (cx, ys.min(), cx, ys.max()), m))
    else: so = sn(runs(a, L['sock'], m))
    if so and so[0][1] < 4 and len(so) > 1: so.pop(0)              # (its top's edge)
    base = max(so[:max(1, len(so) // 2)], key=lambda r: r[1])[0] if so else body
    i = next((j for j, r in enumerate(so) if r[0] == base), 0)
    sock = list(pattern([r[0] for r in so[i + 1:]], base))
    mp = masked('pants')
    if mp is not None:
        import cutout; pants = cutout.mode_of(full, P['pants']); ys, xs = np.nonzero(P['pants'])
        yl = ys.min() + (ys.max() - ys.min()) * 3 // 4
        pstripes = [c for c, _ in runs(mp, (xs.min(), yl, xs.max(), yl), m) if far(c, pants) and not (max(c) - min(c) < 30 and 40 < lum(c) < 150)][:2]   # (not the pants' grey seams)
    else:
        pants, pstripes = pants_of(full, kind, row, m)
        if pants is None and kind == 'main': pants, pstripes = pants_of(full, kind, 0, m)   # (the home pants, worn with it)
    piping = None                                                 # (a line round the shoulder yoke: Nashville's gold on navy)
    if kind == 'main':
        pr = runs(a, (120, 8, 120, 75), 1); seen = False
        for c, k in pr:
            if not far(c, body, 40) and k >= 3: seen = True
            elif seen and k <= 3 and far(c, body, 120):
                q = snap(c, pal, 120)
                if q in pal and max(q) - min(q) >= 80 and abs(lum(q) - lum(body)) > 60: piping = q   # (not a drawn seam)
                break
    import cutout
    helmet = (cutout.mode_of(full, P.get('helmet'), .4) if P.get('helmet') is not None else None) \
        or (helmet_of(full, y0, y0 + rh) if kind == 'main' and rh == 225 else None) or mode(a, L['helmet'])   # (its shell: the top of it)
    return dict(piping=piping, body=body, yoke=yoke, sleeve=sleeve, upper=upper, cuff=cuff, waist=waist, pants=pants,
                pstripes=pstripes, sock_base=base, sock=sock, helmet=helmet)

if __name__ == '__main__':
    import jerseys
    for t in sys.argv[2:]:
        im = jerseys.main_img(sys.argv[1], jerseys.NICK[t])
        for r in range(im.height // layout(im.height)[1]): print(t, r, read(im, 'main', r))
