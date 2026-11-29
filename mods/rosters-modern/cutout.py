#!/usr/bin/env python3
"""Each nhluniforms.com jersey picture cut into its pieces (Abdul 2026-11-29: "cut out the individual pieces ... and let's get that
right"): the front jersey, the back jersey (drawn over the front's right side), the crest, the sock, the pants (drawn over the
back's sleeve: one shape in every picture, fitted to where it is) and the helmet. A piece hidden under another is filled from the
mirror of its side in view, then from the same spot on the other view (front and back are one jersey).

The main picture (480 wide; rows about 213 apart: design.row_top) and the special's (230 x 120) are laid out alike from team to
team. A row that draws no pants or helmet of its own wears the home row's.

    python3 cutout.py <season> <team> <out.png>     (a review sheet: each jersey's outlines and its pieces)"""
import os, sys; sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import numpy as np
from PIL import Image, ImageDraw
from scipy.ndimage import label, find_objects, binary_closing, binary_fill_holes, binary_dilation
import design, jerseys

def fg_of(a):
    fg = np.abs(a.astype(int) - a[:, 1:2].astype(int)).sum(2) >= 20
    return binary_fill_holes(binary_closing(fg, np.ones((3, 3))))

def blobs(fg):
    lab, n = label(fg); out = []
    for i, sl in enumerate(find_objects(lab)):
        out.append(dict(i=i + 1, x=sl[1].start, y=sl[0].start, w=sl[1].stop - sl[1].start, h=sl[0].stop - sl[0].start, sl=sl))
    return lab, out

def cluster(lab2, idx, gap):
    """the biggest piece and the pieces near it (a wordmark's letters, a logo's bits): not a sponsor's patch or a seam off to the side"""
    if not idx: return None
    sl = find_objects(lab2); size = {i: (lab2[sl[i - 1]] == i).sum() for i in idx}
    big = max(idx, key=size.get); b = sl[big - 1]; bh, bw = b[0].stop - b[0].start, b[1].stop - b[1].start
    idx = [i for i in idx if i == big or not (size[i] < .15 * size[big] and sl[i - 1][0].stop <= b[0].start + .4 * bh
           and sl[i - 1][1].stop <= b[1].start + .35 * bw)]   # (a sponsor's patch: small, up and to the left of the crest)
    y0, y1, x0, x1 = sl[big - 1][0].start, sl[big - 1][0].stop, sl[big - 1][1].start, sl[big - 1][1].stop
    got = {big}; more = True
    while more:
        more = False
        for i in idx:
            if i in got: continue
            s_ = sl[i - 1]
            if s_[0].start <= y1 + gap and s_[0].stop >= y0 - gap and s_[1].start <= x1 + gap and s_[1].stop >= x0 - gap:
                got.add(i); more = True; y0, y1 = min(y0, s_[0].start), max(y1, s_[0].stop); x0, x1 = min(x0, s_[1].start), max(x1, s_[1].stop)
    keep = np.isin(lab2, list(got))
    return keep

_PANTS = None
def pants_shape(bs, lab):
    """the pants' shape: every nhluniforms picture draws the same pants (81 x 125), so one drawn apart from everything is the template"""
    global _PANTS
    for b in bs:
        if 78 <= b['w'] <= 84 and 122 <= b['h'] <= 128: return binary_fill_holes(lab[b['sl']] == b['i'])
    if _PANTS is None:
        a = np.asarray(jerseys.main_img('2025-26', jerseys.NICK['COL']).convert('RGB')); l2, b2 = blobs(fg_of(a))
        b = next(b for b in b2 if 78 <= b['w'] <= 84 and 122 <= b['h'] <= 128); _PANTS = binary_fill_holes(l2[b['sl']] == b['i'])
    return _PANTS

def trim_stem(m, top, narrow):
    """the collar's lace hanging onto the crest: narrow rows from the box's top down, cut off"""
    if m is None: return m
    ys = np.nonzero(m.any(1))[0]
    if not len(ys) or ys[0] > top + 1: return m
    m = m.copy()
    for y in ys:
        xs = np.nonzero(m[y])[0]
        if len(xs) and xs.max() - xs.min() + 1 <= narrow: m[y] = False
        else: break
    from scipy.ndimage import binary_opening
    return m if m.sum() else None

def pieces_main(a, row):
    """{piece: mask over the whole picture}: helmet, pants, sock, front, back, crest box"""
    rh = 225; y0 = design.row_top(a, row, rh); y1 = min(a.shape[0], y0 + 213 + 12)
    fg = fg_of(a); lab, bs = blobs(fg); P = {}
    inrow = lambda b: y0 - 10 <= b['y'] + b['h'] // 2 < y1
    # the helmet: 45-62 wide, 50-65 high; the sock: 25-40 wide, 100-120 high; the pants: 70-95 wide, 105-135 high
    def pick(cond, bytop=False):
        c = [b for b in bs if cond(b) and (y0 - 12 <= b['y'] < y1 - 12 if bytop else inrow(b))]
        return (lab == c[0]['i']) if c else None
    P['helmet'] = pick(lambda b: 42 <= b['w'] <= 64 and 48 <= b['h'] <= 66)
    P['sock'] = pick(lambda b: 24 <= b['w'] <= 42 and 95 <= b['h'] <= 125)
    P['pants'] = pick(lambda b: 68 <= b['w'] <= 98 and 100 <= b['h'] <= 140, True)   # (a row's pants start in it)
    big = [b for b in bs if b['w'] * b['h'] > 20000 and abs(b['y'] - (y0 + 16)) < 30]
    jer = (lab == big[0]['i']) if big else fg & False
    from scipy.ndimage import binary_opening
    jer = binary_opening(jer, np.ones((3, 3))) | (jer & binary_dilation(binary_opening(jer, np.ones((3, 3))), np.ones((3, 3))))   # (not a stray 1-pixel line)
    if P['sock'] is None:                                         # (the sock drawn touching the jersey: its box)
        m = np.zeros(fg.shape, bool); m[y0 + 105:y0 + 220, 58:95] = True; P['sock'] = jer & m; jer = jer & ~m
    # front and back: nhluniforms draws one jersey cut twice, the back on top, each left-right symmetric. The front's left half
    # is all in view, so the front is it and its mirror; the back is that shape moved to where the back is (its right sleeve's
    # tip and its hem)
    ys, xs = np.nonzero(jer)
    if not len(ys): return y0, P
    top = ys.min(); band = xs[(ys <= top + 2) & (xs < 260)]; cf = int(round((band.min() + band.max()) / 2))
    xl = xs.min(); L = jer.copy(); L[:, cf + 1:] = False
    S = L | L[:, ::-1][:, (a.shape[1] - 1 - 2 * cf) % a.shape[1]:][:, :0] if False else L.copy()
    for x in range(cf + 1, min(a.shape[1], 2 * cf - xl + 1)):     # (the mirror of its left half)
        S[:, x] = L[:, 2 * cf - x]
    jb = jer.copy(); jb[:, 365:] = False                          # (the back's hem: the lowest of the jersey, its middle the back's)
    by, bx = np.nonzero(jb); low = by >= by.max() - 6; cb = int(round((bx[low].min() + bx[low].max()) / 2))
    colF = np.nonzero(jer[:, cf])[0]; colB = np.nonzero(jer[:, cb])[0]
    dy = (colB.max() - colF.max()) if len(colB) and len(colF) else 54
    back = np.zeros(fg.shape, bool); dx = cb - cf
    sy, sx = np.nonzero(S); ny, nx = sy + dy, sx + dx; ok = (ny >= 0) & (ny < a.shape[0]) & (nx >= 0) & (nx < a.shape[1])
    back[ny[ok], nx[ok]] = True
    bfull = binary_closing(back, np.ones((3, 3))); back = bfull & jer
    if P['pants'] is None:                                        # (the pants drawn over the back's sleeve: their usual shape, put
        m = np.zeros(fg.shape, bool); m[y0 + 120:y0 + 250, 360:470] = True   # where their right side and bottom are, which nothing covers)
        if (jer & m).sum() > 3000:
            T = pants_shape(bs, lab)
            ys, xs = np.nonzero(jer & m); xr = xs.max(); yb = ys.max(); th, tw = T.shape
            R = jer & m & ~bfull                              # (in the box and not the back: the pants, all of it)
            def place(py, px):
                pm = np.zeros(fg.shape, bool); y_, x_ = max(0, py), max(0, px)
                pm[y_:py + th, x_:px + tw] = T[y_ - py:, x_ - px:][:fg.shape[0] - y_, :fg.shape[1] - x_]; return pm
            best = None                                       # (where the shape fits: all of it on the picture, none of the backdrop)
            for dy in range(-10, 11):
                for dx in range(-10, 11):
                    pm = place(yb - th + 1 + dy, xr - tw + 1 + dx)
                    sc = (pm & fg).sum() - 4 * (pm & ~fg).sum() - 2 * (R & ~pm).sum()
                    if best is None or sc > best[0]: best = (sc, pm)
            pm = best[1] & fg; P['pants'] = pm; jer = jer & ~pm; back = back & ~pm
    P['back'] = back
    P['front'] = S & jer & ~back
    P['_full'] = dict(front=(S, cf), back=(bfull, cb)); P['_shift'] = (dy, cb - cf)
    # the crest: on the chest, what stands off the body colour, in one piece round the chest's middle
    cb = np.zeros(fg.shape, bool); cb[y0 + 42:y0 + 125, 108:202] = True; ch = P['front'] & cb
    if ch.any():
        px = a[ch].astype(int); q = px // 32; key = q[:, 0] * 64 + q[:, 1] * 8 + q[:, 2]; u, n = np.unique(key, return_counts=True)
        body = px[key == u[n.argmax()]].mean(0)
        cands = []
        for th in (130, 95, 70):                             # (a crest close to the body's colour, or fading into it: lower, while it stays a crest)
            off = ch & (np.abs(a.astype(int) - body).sum(2) > th)     # (not the body's darker panels and seams)
            lab2, n2 = label(binary_closing(off, np.ones((3, 3))))      # (its pieces: a logo, a wordmark's letters, a patch)
            idx = []
            for i, sl in enumerate(find_objects(lab2)):
                k = (lab2[sl] == i + 1).sum(); cx = (sl[1].start + sl[1].stop) / 2; cy = (sl[0].start + sl[0].stop) / 2 - y0
                h2, w2 = sl[0].stop - sl[0].start, sl[1].stop - sl[1].start
                if (sl[0].start - y0 <= 42 and w2 < 16) or sl[1].start <= 109 or (sl[1].stop >= 201 and sl[0].start - y0 < 48) or sl[0].stop - y0 >= 124 or k < 12 or min(h2, w2) <= 3: continue   # (seams, the collar, a sleeve or the waist at the side)
                if 128 <= sl[1].start and sl[1].stop <= 152 and sl[0].start - y0 >= 40 and sl[0].stop - y0 <= 64 and k <= 260: continue   # (the jersey's ad patch: its own spot)
                if k < .3 * h2 * w2 and w2 >= 20 and h2 <= 12: continue      # (a stripe or a seam line: thin, not a crest's part)
                if 112 <= cx <= 200 and 38 <= cy <= 112: idx.append(i + 1)
            if idx:                                         # (only the crest itself may reach the box's top: not the yoke beside it)
                sz = {i: (lab2 == i).sum() for i in idx}; bigi = max(idx, key=sz.get); fo = find_objects(lab2)
                idx = [i for i in idx if i == bigi or fo[i - 1][0].start - y0 > 43]
            keep = cluster(lab2, idx, 3)
            got = trim_stem(binary_fill_holes(keep), y0 + 42, 16) if keep is not None and keep.sum() >= 40 else None
            if got is None: continue
            gy, gx = np.nonzero(got)
            if gx.max() - gx.min() > 86 or gy.max() - gy.min() > 74 or abs((gx.min() + gx.max()) / 2 - cf) > 16: continue
            cands.append(got)
        P['crest'] = None
        for c_ in cands:                                     # (the first, grown by a lower one that holds it and is not much more)
            if P['crest'] is None: P['crest'] = c_
            elif (P['crest'] & ~c_).sum() <= .1 * P['crest'].sum() and (c_.sum() <= 1.8 * P['crest'].sum() or P['crest'].sum() < 500): P['crest'] = c_
    else: P['crest'] = None
    return y0, P

CREST_OVAL = {'Canadiens_CanadiensSpecial8.png': (70, 32, 92, 48)}   # (an oval crest inside the chest's band, outlined like the band's own lines: by hand)

def pieces_special(a, name=''):
    """the same for a special's picture (230 x 120: the pants at the left, the front, the back over it, the helmet and the sock at
    the right)"""
    fg = fg_of(a)
    # (thin straps join the helmets to the back's collar: label what is left after an opening, then give the rest back by nearness)
    from scipy.ndimage import binary_opening, distance_transform_edt
    lab0, _ = label(binary_opening(fg, np.ones((3, 3))))
    _, (iy, ix) = distance_transform_edt(lab0 == 0, return_indices=True)
    lab = np.where(fg, lab0[iy, ix], 0); bs = []
    for i, sl in enumerate(find_objects(lab)):
        if sl is None: continue
        bs.append(dict(i=i + 1, x=sl[1].start, y=sl[0].start, w=sl[1].stop - sl[1].start, h=sl[0].stop - sl[0].start, sl=sl))
    P = {}
    def pick(cond):
        c = sorted([b for b in bs if cond(b)], key=lambda b: -b['w'] * b['h'])
        return (lab == c[0]['i']) if c else None
    hs = [b for b in bs if 14 <= b['w'] <= 60 and 14 <= b['h'] <= 40 and b['x'] > 120 and b['y'] < 30]   # (a side view, often a front one)
    P['helmet'] = np.isin(lab, [b['i'] for b in hs]) if hs else None
    P['sock'] = pick(lambda b: 8 <= b['w'] <= 22 and 40 <= b['h'] <= 75)
    P['pants'] = pick(lambda b: 25 <= b['w'] <= 55 and 40 <= b['h'] <= 75 and b['x'] < 60)
    big = sorted([b for b in bs if b['w'] * b['h'] > 4000], key=lambda b: -b['w'] * b['h'])
    jer = (lab == big[0]['i']) if big else fg & False
    for k in ('helmet', 'sock', 'pants'):
        if P[k] is not None: jer &= ~P[k]
    jer &= fg
    ys, xs = np.nonzero(jer)
    if not len(ys): return 0, P
    top = ys.min(); band = xs[(ys <= top + 1) & (xs < 120)]; cf = int(round((band.min() + band.max()) / 2)); xl = xs[ys < top + 60].min()
    L = jer.copy(); L[:, cf + 1:] = False; S = L.copy()
    for x in range(cf + 1, min(a.shape[1], 2 * cf - xl + 1)): S[:, x] = L[:, 2 * cf - x]
    by, bx = np.nonzero(jer); low = by >= by.max() - 3; cb = int(round((bx[low].min() + bx[low].max()) / 2))
    colF = np.nonzero(jer[:, cf])[0]; colB = np.nonzero(jer[:, cb])[0]; dy = colB.max() - colF.max()
    back = np.zeros(fg.shape, bool); sy, sx = np.nonzero(S); ny, nx = sy + dy, sx + cb - cf
    ok = (ny >= 0) & (ny < a.shape[0]) & (nx >= 0) & (nx < a.shape[1]); back[ny[ok], nx[ok]] = True
    bfull = binary_closing(back, np.ones((3, 3))); back = bfull & jer
    P['back'] = back; P['front'] = S & jer & ~back; P['_full'] = dict(front=(S, cf), back=(bfull, cb))
    ch = P['front'].copy(); ch[:, :cf - 28] = False; ch[:, cf + 28:] = False; ch[:top + 8] = False; ch[top + 50:] = False
    if ch.any():
        px = a[ch].astype(int); q = px // 32; key = q[:, 0] * 64 + q[:, 1] * 8 + q[:, 2]; u, n = np.unique(key, return_counts=True)
        order = u[np.argsort(-n)]; P['crest'] = None
        from scipy.ndimage import binary_opening
        def no_long_runs(m, n):                             # (a stripe's edge lines: long straight runs, not a crest's)
            out = m.copy()
            for y in range(m.shape[0]):
                xs = np.nonzero(m[y])[0]
                if not len(xs): continue
                br = np.split(xs, np.nonzero(np.diff(xs) > 1)[0] + 1)
                for r in br:
                    if len(r) >= n: out[y, r] = False
            return out
        for bands, thin in ((1, 0), (2, 0), (2, 1), (1, 3)):        # (a crest on a stripe across the chest: off the stripe's colour too; then
            cols = [px[key == order[r]].mean(0) for r in range(min(bands, len(order)))]   # without one-pixel pinstripes)
            off = ch.copy()
            for c_ in cols: off &= np.abs(a.astype(int) - c_).sum(2) > 130
            if thin == 1: off = binary_opening(off, np.ones((2, 2)))
            if thin == 2: off = no_long_runs(off, 20)
            if thin == 3:                                   # (a crest on a band of stripes: off each row's own colour at the chest's sides)
                off = np.zeros(ch.shape, bool); A = a.astype(int)
                for y in range(top + 8, top + 50):
                    xs_ = np.nonzero(ch[y])[0]
                    if len(xs_) < 20: continue
                    L_, R_ = A[y, xs_[:3]].mean(0), A[y, xs_[-3:]].mean(0)
                    off[y, xs_] = (np.abs(A[y, xs_] - L_).sum(1) > 130) & (np.abs(A[y, xs_] - R_).sum(1) > 130)
                off = binary_opening(off, np.ones((2, 2)))
            lab2, n2 = label(binary_closing(off, np.ones((2, 2)))); idx = []
            for i, sl in enumerate(find_objects(lab2)):
                cx = (sl[1].start + sl[1].stop) / 2; cy = (sl[0].start + sl[0].stop) / 2
                if (lab2[sl] == i + 1).sum() < .3 * (sl[0].stop - sl[0].start) * (sl[1].stop - sl[1].start) and sl[1].stop - sl[1].start >= 10 and sl[0].stop - sl[0].start <= 13: continue   # (a stripe)
                if (lab2[sl] == i + 1).sum() >= 6 and min(sl[0].stop - sl[0].start, sl[1].stop - sl[1].start) > 2 \
                   and abs(cx - cf) <= 22 and top + 12 <= cy <= top + 44 and sl[0].stop < top + 50 and not (sl[0].start <= top + 8 and sl[0].stop - sl[0].start <= 12) \
                   and not ((sl[1].start <= cf - 27 or sl[1].stop >= cf + 27) and sl[0].start < top + 14): idx.append(i + 1)   # (not a side panel coming off the shoulder)   # (not the shoulder numbers, the collar, the waist)
            keep = cluster(lab2, idx, 3)
            P['crest'] = trim_stem(binary_fill_holes(keep), top + 8, 6) if keep is not None and keep.sum() >= 15 else None
            if P['crest'] is not None:
                xs_ = np.nonzero(P['crest'].any(0))[0]
                if abs((xs_.min() + xs_.max()) / 2 - cf) <= 8: break   # (centred on the chest: a crest; else try the next way)
                P['crest'] = None
    else: P['crest'] = None
    if name in CREST_OVAL:
        x0, y0_, x1, y1 = CREST_OVAL[name]; yy, xx = np.mgrid[:a.shape[0], :a.shape[1]]
        P['crest'] = (((xx - (x0 + x1) / 2) / ((x1 - x0) / 2)) ** 2 + ((yy - (y0_ + y1) / 2) / ((y1 - y0_) / 2)) ** 2 <= 1) & P['front']
    return 0, P



def filled(a, P, k):
    """(image, mask) of piece k with its hidden parts filled: front and back from their mirror, then from the other view"""
    m = P.get(k); src = a
    if m is None or not m.any(): return a, m
    if k in P.get('_full', {}):
        if k == 'front' and P.get('back') is not None: m = m & ~P['back']   # (exactly what the back covers, Abdul)
        if k == 'back' and P.get('pants') is not None: m = m & ~binary_dilation(P['pants'], np.ones((3, 3)))
        F, c0 = P['_full'][k]; H = F & ~m; hy, hx = np.nonzero(H); mx = 2 * c0 - hx
        ok = (mx >= 0) & (mx < a.shape[1]); hy, hx, mx = hy[ok], hx[ok], mx[ok]; ok = m[hy, mx]
        src = a.copy(); src[hy[ok], hx[ok]] = a[hy[ok], mx[ok]]; m = m.copy(); m[hy[ok], hx[ok]] = True
        if '_shift' in P:                               # (still hidden on both sides: the same spot on the other view, Abdul)
            dy_, dx_ = P['_shift']; sgn = 1 if k == 'front' else -1
            other = P.get('back' if k == 'front' else 'front')
            if other is not None:
                if P.get('pants') is not None: other = other & ~binary_dilation(P['pants'], np.ones((3, 3)))
                hy, hx = np.nonzero(F & ~m); oy, ox = hy + sgn * dy_, hx + sgn * dx_
                ok = (oy >= 0) & (oy < a.shape[0]) & (ox >= 0) & (ox < a.shape[1]); hy, hx, oy, ox = hy[ok], hx[ok], oy[ok], ox[ok]
                ok = other[oy, ox]; src[hy[ok], hx[ok]] = a[oy[ok], ox[ok]]; m[hy[ok], hx[ok]] = True
    return src, m

def pieces(img, kind='main', row=0, name=''):
    """{piece: mask over the picture} for a main picture's row or a special's picture (name: its file's); a main row with no pants
    or helmet of its own gets the home row's (then the nearest row's)"""
    a = np.asarray(img.convert('RGB'))
    if kind != 'main': return pieces_special(a, name)[1]
    y0, P = pieces_main(a, row)
    for k in ('helmet', 'pants'):
        if P.get(k) is not None and P[k].any(): continue
        for r in sorted(range(a.shape[0] // 213 + 1), key=lambda r: (r != 0, abs(r - row) + (r > row) * .5)):
            if r == row: continue
            try: _, Q = pieces_main(a, r)
            except Exception: continue
            if Q.get(k) is not None and Q[k].any(): P[k] = Q[k]; P['_shared_' + k] = r; break
    return P

def mode_of(a, m, top=None):
    """the commonest colour (steps of 32) of the pixels under mask m (top: only its top part, a fraction of its height)"""
    if m is None or not m.any(): return None
    if top:
        ys = np.nonzero(m.any(1))[0]; m = m.copy(); m[ys[0] + int((ys[-1] - ys[0] + 1) * top):] = False
    px = a[m].astype(int); q = px // 32; key = q[:, 0] * 64 + q[:, 1] * 8 + q[:, 2]; u, n = np.unique(key, return_counts=True)
    return tuple(int(v) for v in px[key == u[n.argmax()]].mean(0).round())

COL = dict(helmet=(255, 0, 255), pants=(0, 200, 0), sock=(255, 140, 0), front=(0, 160, 255), back=(255, 230, 0), crest=(255, 0, 0))

def tile(im, a, P, box, S):
    ov = im.copy(); d = ImageDraw.Draw(ov)
    for k, m in P.items():
        if k.startswith('_') or m is None or not m.any(): continue
        e = m & ~(np.pad(m, 1)[2:, 1:-1] & np.pad(m, 1)[:-2, 1:-1] & np.pad(m, 1)[1:-1, 2:] & np.pad(m, 1)[1:-1, :-2])
        for x, y in zip(*np.nonzero(e)[::-1]): d.point((int(x), int(y)), fill=COL[k])
    top = ov.crop(box); top = top.resize((top.width * S, top.height * S), Image.NEAREST)
    cuts = []
    for k in ('front', 'back', 'crest', 'sock', 'pants', 'helmet'):
        m = P.get(k)
        if m is None or not m.any(): cuts.append((k, None)); continue
        ys, xs = np.nonzero(m); sl = (slice(ys.min(), ys.max() + 1), slice(xs.min(), xs.max() + 1))
        src = a
        if k in P.get('_full', {}):                      # (a side hidden under another piece: the mirror of the side in view, Abdul)
            if k == 'front' and P.get('back') is not None: m = m & ~P['back']   # (exactly what the back covers, Abdul)
            if k == 'back' and P.get('pants') is not None: m = m & ~binary_dilation(P['pants'], np.ones((3, 3)))
            F, c0 = P['_full'][k]; H = F & ~m; hy, hx = np.nonzero(H); mx = 2 * c0 - hx
            ok = (mx >= 0) & (mx < a.shape[1]); hy, hx, mx = hy[ok], hx[ok], mx[ok]; ok = m[hy, mx]
            src = a.copy(); src[hy[ok], hx[ok]] = a[hy[ok], mx[ok]]; m = m.copy(); m[hy[ok], hx[ok]] = True
            if '_shift' in P:                           # (still hidden on both sides: the same spot on the other view, Abdul)
                dy_, dx_ = P['_shift']; sgn = 1 if k == 'front' else -1
                other = P.get('back' if k == 'front' else 'front')
                if other is not None:
                    other = other & ~(binary_dilation(P['pants'], np.ones((3, 3))) if P.get('pants') is not None else False)
                    hy, hx = np.nonzero(F & ~m); oy, ox = hy + sgn * dy_, hx + sgn * dx_
                    ok = (oy >= 0) & (oy < a.shape[0]) & (ox >= 0) & (ox < a.shape[1]); hy, hx, oy, ox = hy[ok], hx[ok], oy[ok], ox[ok]
                    ok = other[oy, ox]; src[hy[ok], hx[ok]] = a[oy[ok], ox[ok]]; m[hy[ok], hx[ok]] = True
            ys, xs = np.nonzero(m); sl = (slice(ys.min(), ys.max() + 1), slice(xs.min(), xs.max() + 1))
        c = np.zeros(src[sl].shape, np.uint8); c[...] = (186, 200, 186); c[m[sl]] = src[sl][m[sl]]
        cuts.append((k, Image.fromarray(c)))
    return top, cuts

def sheet(team, season, items, out):
    """items: (label, row) for the main picture's rows, (label, file) for a special's"""
    tiles = []
    for lab_, src in items:
        if isinstance(src, int):
            im = jerseys.main_img(season, jerseys.NICK[team]).convert('RGB'); a = np.asarray(im); y0, P = pieces_main(a, src)
            note = ''
            for k in ('helmet', 'pants'):                       # (not drawn again: the same as home's, else the nearest row's)
                if P.get(k) is not None and P[k].any(): continue
                for r in sorted(range(4), key=lambda r: (r != 0, abs(r - src) + (r > src) * .5)):   # (home's first: away and alternates share its pants)
                    if r == src: continue
                    try: _, Q = pieces_main(a, r)
                    except Exception: continue
                    if Q.get(k) is not None and Q[k].any(): P[k] = Q[k]; note += ', %s from row %d' % (k, r + 1); break
            tiles.append((lab_ + ' (main picture, row %d%s)' % (src + 1, note),) + tile(im, a, P, (0, max(0, y0 - 10), 480, min(a.shape[0], y0 + 250)), 2) + (2,))
        else:
            im = Image.open(os.path.join(design.W, 'uni', season, src)).convert('RGB'); a = np.asarray(im); _, P = pieces_special(a, src)
            if P.get('front') is None or P['front'].sum() < 2500:   # (a close-up, not the whole uniform: nothing to cut)
                P = {}; lab_ += ' - this picture is a close-up, not a whole uniform: nothing to cut'
            tiles.append((lab_ + ' (special: %s)' % src.split('_')[-1][:-4],) + tile(im, a, P, (0, 0, a.shape[1], a.shape[0]), 4) + (4,))
    W = 960 + 20 + 1760; H = sum(max(t.height, 500) + 34 for _, t, _, _ in tiles) + 34
    img = Image.new('RGB', (W, H), (230, 232, 236)); d = ImageDraw.Draw(img); y = 10
    d.text((10, y), '%s %s   outlines: blue front, yellow back, red crest, orange sock, green pants, magenta helmet. Then each piece cut out.' % (team, season), fill=(0, 0, 0)); y += 24
    for lab_, top, cuts, tscale in tiles:
        d.text((10, y), lab_, fill=(0, 0, 0))
        img.paste(top, (10, y + 14)); x = 960 + 20
        for k, c in cuts:
            d.text((x, y + 14), k if c is not None else k + ': not found', fill=(0, 0, 0) if c is not None else (200, 0, 0))
            w_ = 90
            if c is not None:                                # (all at one scale: each picture pixel 2 x 2, a special's 4 x 4, as nhluniforms' main pictures are twice its specials')
                f = tscale; c2 = c.resize((c.width * f, c.height * f), Image.NEAREST); img.paste(c2, (x, y + 30)); w_ = max(w_, c2.width)
            x += w_ + 16
        y += max(top.height, 500) + 34
    img.save(out); return img.size


if __name__ == '__main__':
    import uniforms
    se, t, out = sys.argv[1:4]
    items = [('row %d' % (r + 1), r) for r in range(len(uniforms.J[se][t]['jerseys']))]
    items += [(j['name'], j['file']) for j in uniforms.SPECIALS.get(se, {}).get(t, []) if 'file' in j]
    print(sheet(t, se, items, out))
