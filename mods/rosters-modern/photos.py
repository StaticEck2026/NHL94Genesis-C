#!/usr/bin/env python3
import os, sys; W = os.environ.get('ROSTERS_MODERN_WORK', 'out/rosters-modern'); sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))  # (the work folder: downloads, caches, the sets)
"""Player photos for the modern sets: the NHL's head shot of the season and team (goalies: the NHL's
action shot, cropped to his masked head, when it shows him), framed like the cartridge's cards, on the
cards' dark background; written as the game's 8-grey photo (art/photos/P<id>.png) and its colour face
(art/photos/colour/P<id>.png, the colour photos option's)."""
import json, os, sys, subprocess, csv, io
import numpy as np
from PIL import Image, ImageFilter
sys.path.insert(0, W + '/ph')
from fetch import get, API
import mediapipe as mp
from mediapipe.tasks import python as mpt
from mediapipe.tasks.python import vision

M = W + '/'; IMG = M + 'img/'
os.makedirs(IMG, exist_ok=True)
DET = vision.PoseLandmarker.create_from_options(vision.PoseLandmarkerOptions(
    base_options=mpt.BaseOptions(model_asset_path=M + 'ph/pose.task'), num_poses=3, min_pose_detection_confidence=0.3))
GREYS = np.array([0x0, 0x2, 0x4, 0x6, 0x8, 0xA, 0xC, 0xE]) / 14.0
BAYER = np.array([[0, 8, 2, 10], [12, 4, 14, 6], [3, 11, 1, 9], [15, 7, 13, 5]]) / 16 - 0.47
# the photos' palette (as the cartridge's photos come out): index of each grey, dark to light
IDX = [6, 12, 11, 10, 9, 8, 7, 5]
PAL = [(144, 255, 255)] * 5 + [(255, 255, 255), (0, 0, 0), (206, 206, 206), (172, 172, 172), (144, 144, 144), (116, 116, 116), (87, 87, 87), (52, 52, 52), (0, 0, 0), (0, 0, 0), (0, 0, 0)]

def dl(url, fn):
    if os.path.exists(fn) and os.path.getsize(fn) > 100: return fn
    r = subprocess.run(['curl', '-sS', '-m', '40', '-o', fn, '-w', '%{http_code}', url], capture_output=True, text=True)
    if r.stdout != '200':
        if os.path.exists(fn): os.remove(fn)
        return None
    return fn

def blur(a, r):
    lo, hi = a.min(), a.max(); n = (a - lo) / (hi - lo + 1e-9)
    o = np.asarray(Image.fromarray((n * 255).astype('uint8')).filter(ImageFilter.GaussianBlur(r)), float) / 255
    return o * (hi - lo) + lo

def background(seed, S):
    rs = np.random.RandomState(seed)
    noise = blur(rs.rand(S, S), 2.0 * S / 48); noise = (noise - noise.mean()) / (noise.std() + 1e-6)
    yy, xx = np.mgrid[0:S, 0:S] / S * 48
    halo = np.exp(-(((xx - 24) / 22) ** 2 + ((yy - 18) / 20) ** 2))
    Y = 0.17 + 0.09 * halo + 0.03 * noise
    # warm: Cb -0.016, Cr 0.022 (the cartridge's Robitaille card)
    R = Y + 1.403 * 0.022; B = Y + 1.773 * -0.016; G = (Y - 0.299 * R - 0.114 * B) / 0.587
    return np.clip(np.stack([R, G, B], -1), 0, 1)

def pose(rgb):
    r = DET.detect(mp.Image(image_format=mp.ImageFormat.SRGB, data=np.ascontiguousarray(rgb)))
    H, W = rgb.shape[:2]; best = None
    for lm in r.pose_landmarks:
        pts = np.array([[l.x * W, l.y * H, l.visibility] for l in lm])
        head = pts[0:11]; sh = pts[11:13]
        sw = np.linalg.norm(sh[0, :2] - sh[1, :2]); hw = np.ptp(head[:, 0])
        if best is None or max(sw, hw * 2) > best[0]: best = (max(sw, hw * 2), head[:, 0].mean(), head[:, 1].mean(), sw, hw)
    return best

def headshot_card(path, seed):
    im = Image.open(path).convert('RGBA'); a = np.asarray(im).astype(float) / 255
    rgb = (a[..., :3] * a[..., 3:] + 0.5 * (1 - a[..., 3:]))
    p = pose((rgb * 255).astype('uint8'))
    W = im.width
    if p: _, cx, cy, sw, hw = p; size = max(hw * 2.3, sw * 1.05, W * 0.45)
    else: cx, cy, size = W / 2, W * 0.38, W * 0.62
    x0, y0 = cx - size / 2, cy - size * 0.45
    crop = im.crop((int(x0), int(y0), int(x0 + size), int(y0 + size))).resize((192, 192), Image.LANCZOS)
    c = np.asarray(crop).astype(float) / 255
    bg = background(seed, 192)
    out = c[..., :3] * c[..., 3:] + bg * (1 - c[..., 3:])
    return Image.fromarray((out * 255).astype('uint8'))

def action_card(path):
    im = Image.open(path).convert('RGB'); a = np.asarray(im)
    p = pose(a)
    if not p: return None
    _, cx, cy, sw, hw = p
    size = max(hw * 3.6, sw * 1.9, 60)
    if size < 70: return None                                   # (too small to be him: a far shot, or the arena)
    x0, y0 = cx - size / 2, cy - size * 0.42
    return im.crop((int(x0), int(y0), int(x0 + size), int(y0 + size))).resize((192, 192), Image.LANCZOS)

def genesis(card):
    """192x192 RGB -> (48x48 grey index image, 48x48 colour face)"""
    a = np.asarray(card.resize((48, 48), Image.LANCZOS)).astype(float) / 255
    Y = a @ [0.299, 0.587, 0.114]
    lo, hi = np.percentile(Y, 1), np.percentile(Y, 99.5); Yn = np.clip((Y - lo) / (hi - lo + 1e-6), 0, 1)
    yy, xx = np.mgrid[0:48, 0:48]
    q = np.clip(np.round(Yn * 7 + BAYER[yy % 4, xx % 4] * 0.9), 0, 7).astype(int)
    G = GREYS[q]
    Cb = (a[..., 2] - Y) * 0.564; Cr = (a[..., 0] - Y) * 0.713
    R = G + 1.403 * Cr; B = G + 1.773 * Cb; Gg = (G - 0.299 * R - 0.114 * B) / 0.587
    colour = Image.fromarray((np.clip(np.stack([R, Gg, B], -1), 0, 1) * 255 + 0.5).astype('uint8'))
    idx = np.array(IDX, np.uint8)[q]
    grey = Image.fromarray(idx, 'P'); grey.putpalette([v for c in PAL for v in c])
    return grey, colour

SEASON = {'opening': 20252026, 'deadline': 20252026, 'opening27': 20262027, 'current': 20262027}

# goalies whose NHL action shot is not his masked head (a referee, a jersey, a blur): their head shot instead
NO_ACTION = {'Trent Miner', 'Joey Daccord', 'Kevin Lankinen', 'Ukko-Pekka Luukkonen', 'Dustin Wolf', 'John Gibson', 'Jakub Dobes',
             'David Rittich', 'Semyon Varlamov', 'Joonas Korpisalo', 'Samuel Ersson', 'Arturs Silovs', 'Andrei Vasilevskiy',
             'Logan Thompson', 'Connor Hellebuyck'}

def player_photo(key, team, pid, goalie):
    se = SEASON[key]
    L = get(f'{API}player/{pid}/landing')
    nm = f"{L['firstName']['default']} {L['lastName']['default']}"
    if goalie and nm not in NO_ACTION and L.get('heroImage') and L.get('currentTeamAbbrev') == team:
        f = dl(L['heroImage'], f'{IMG}a_{pid}.jpg')
        if f:
            c = action_card(f)
            if c is not None: return c, 'action'
    f = dl(f'https://assets.nhle.com/mugs/nhl/{se}/{team}/{pid}.png', f'{IMG}h_{se}_{team}_{pid}.png') or \
        (L.get('headshot') and dl(L['headshot'], f'{IMG}h_{pid}.png'))
    if not f: return None, 'none'
    return headshot_card(f, pid % 997), 'headshot'

if __name__ == '__main__':
    keys = sys.argv[1:] or list(SEASON)
    for key in keys:
        out = M + 'sets/' + key + '/art/photos/'; os.makedirs(out + 'colour', exist_ok=True); os.makedirs(M + 'cards/' + key, exist_ok=True)
        goalies = {(r['team'], r['name']) for r in csv.DictReader(open(M + f'sets/{key}/goalies.csv'))}
        rows = list(csv.DictReader(open(M + f'sets/{key}/pictures.csv')))
        names = {}
        for f in ('players.csv', 'goalies.csv'):
            for r in csv.DictReader(open(M + f'sets/{key}/{f}')): names[(r['team'], r['number'])] = r['name']; names[(r['team'], r['name'])] = r['name']
        kinds = {}
        for i, r in enumerate(rows):
            pid = int(r['picture'][1:]); t = r['team']
            nm = names.get((t, r['number']), '')
            card, kind = player_photo(key, t, pid, (t, nm) in goalies)
            kinds[kind] = kinds.get(kind, 0) + 1
            if card is None: continue
            card.save(M + f'cards/{key}/P{pid}.png')
            g, c = genesis(card)
            g.save(out + f'P{pid}.png'); c.save(out + f'colour/P{pid}.png')
            if i % 100 == 0: print(key, i, kinds, flush=True)
        print(key, 'done', kinds)
