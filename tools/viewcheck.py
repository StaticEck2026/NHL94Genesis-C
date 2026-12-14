#!/usr/bin/env python3
"""make viewcheck: every picture option, in every view of the game (docs/RENDERING.md).

The bugs this stops (Abdul, 2026-12-04 and 05) are one kind: an option that is drawn in the view its author looked at and
not in another (drawn in the middle and not in the 16:9 sides of the instant replay, not in the reverse angle, cut at the
4:3 edge on the penalty screen, gone through a fade). Each was found by Abdul, not by a test, because every test picked its
own few options and its own few views.

So this takes the options from one table (FEATURES, and an extension's with --features) and the views from the game itself,
and fills the whole grid. One scripted game (with a roster set, ROSTER_SET): play, a penalty (the penalty screen, its fades), the pause
menu (its side view, its fades), the instant replay played to its end and the camera then moved over the rink, then its
reverse angle the same; in 4:3 and in 16:9. It runs once with every option on, and once more for each option with that
option alone off. Where the two pictures differ is where the option draws. The game says which view each frame is (f*.txt).
Then, for each option:

  seen      it draws in every view (or its entry says why it has nothing to draw there: "not": {view: reason}; a key
            "view 4:3" or "view 16:9" says it for that shape of picture alone; "small": {view: reason} for a view where it
            draws so few pixels that whether it reaches the count depends on the sprites in use);
  fades     while a view fades in or out it still draws (a frame part way: at least FADE of its steady amount), and what of
            it stands out from the picture beside it still does (something see-through simply not drawn still "differs"
            from the cartridge's solid one, so differing is not enough);
  reverse   the reverse angle shows as much of it as the normal angle (at least REV of it over the same camera places);
  16:9      the 16:9 picture's middle shows what the 4:3 picture does (at least WIDE of it);
  sides     in the views with 16:9 sides it goes on past the 4:3 edge: of what it draws just inside the edge, at least SEAM
            just outside.

An option's run must not change the game (the same scroll and state every frame as with everything on), or it could not be
compared: that fails too. And every row of the Game page (native/frontend.c, and an extension's rows) must be in the options
or in the not-picture list, so a new option cannot be left out: that is checked first, without the ROM (--rows).

  python3 -I tools/viewcheck.py                    everything
  python3 -I tools/viewcheck.py --only ice         the options whose name has it
  python3 -I tools/viewcheck.py --features F.json  an extension's options too (more_features() below says what F.json holds)
  python3 -I tools/viewcheck.py --rows             only the rows against the lists
  python3 -I tools/viewcheck.py --keep             keep the shots (out/viewcheck/)
  python3 -I tools/viewcheck.py --square=FLAG     every run with an extension's square pixels flag (native/square.h): its shapes

Needs the ROM as make nhl94 does, numpy and Pillow. ROSTER_SET: a roster set folder to play the game with (docs/ROSTERS.md;
without it, the cartridge's own teams). NHL94: the program to run (an extension's build);
VIEWCHECK_OUT: where the report goes. Writes out/viewcheck/report.txt and a picture of each failure
(out/viewcheck/<option>-<aspect>-<view>.png: all on, the option off, the difference). Exit status 1 when anything fails.
"""
import argparse
import json
import os
import re
import shutil
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor

try:
    import numpy as np
    from PIL import Image
except ImportError:      # (--rows needs neither)
    np = Image = None

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
EXE = '.exe' if os.name == 'nt' else ''
NHL94 = os.environ.get('NHL94') or os.path.join(ROOT, 'build', 'nhl94' + EXE)   # (NHL94: another build of the game, an extension's)
ROM = os.path.join(ROOT, 'NHL 94 (UE) [!].gen')
GAME = os.path.join(ROOT, 'tools', 'oracle', 'scripts', 'full_game_30s.txt')
ROSTERS = os.environ.get('ROSTER_SET')                                         # (a roster set folder; none: the cartridge's teams)
OUT = os.environ.get('VIEWCHECK_OUT') or os.path.join(ROOT, 'out', 'viewcheck')
INI = 'play_mode=0\nplayers=1\nteam1=26\nteam2=16\nperiod_length=0\ngoalies=0\nuser_records=1\npenalties=2\nline_changes=2\n'

# ---- the options -------------------------------------------------------------------------------------------------------------
# name, the headless flags that turn it on, the Game page rows it stands for (native/frontend.c's keys), and the views it has
# nothing to draw in, each with the reason (printed in the table). Abdul's look is all of them on at once.
# 'slides': it is not fixed to the rink (the reflections move over it with the camera): the sides rule cannot pair two frames.
SIDE = 'the rink side on has none'
FEATURES = [
    {'name': 'white ice', 'on': ['--white-ice'], 'keys': ['white_ice']},
    {'name': 'bench floor', 'on': ['--pc-bench-floor'], 'keys': ['bench_floor'], 'not': {'pause': SIDE, 'penalty': SIDE}},
    {'name': 'rink lines', 'on': ['--rink-lines', '2'], 'keys': ['rink_lines'], 'not': {'pause': SIDE, 'penalty': SIDE}},
    {'name': 'score box 92', 'on': ['--rule', 'score_box=1'], 'keys': ['score_box'],   # (the game's own tiles, in its score box)
     'not': {v: "the cartridge shows no score box there (it comes back with play)" for v in ('penalty', 'pause', 'replay', 'reverse')}},
    {'name': 'score box logos', 'on': ['--score-box-full'], 'keys': ['score_box_logos'],   # (the full-colour logos over the game's own, with
     'not': {v: "the cartridge shows no score box there (it comes back with play)" for v in ('penalty', 'pause', 'replay', 'reverse')}},   #  score box 92 on: mods/scorebox92/host)
    {'name': 'pc sprites', 'on': ['--rule', 'pc_sprites=1'], 'keys': ['pc_sprites']},
    {'name': 'bench goalie', 'on': ['--rule', 'bench_staff=1'], 'keys': ['bench_staff'],   # (the last bench man
     'not': {'pause': SIDE, 'penalty': SIDE, 'play 4:3': 'no bench in view in the 4:3 play frames',
             'reverse fades': "the widened bench's dark stairs at the screen's foot: black on the cartridge too mid-fade"}, 'edge': True},                                              #  as the backup goalie: needs the pcs data)
    {'name': 'face-off close-up', 'on': ['--rule', 'faceoff_pc=2'], 'keys': ['faceoff_pc'],   # (the big (2: with the full-colour crest)
     'not': {v: 'no face-off close-up there (only in play, at a face off)' for v in ('penalty', 'pause', 'replay', 'reverse')}},   #  players in their jerseys: needs the pcs data)
    {'name': 'close-up faces', 'on': ['--closeup-faces'], 'keys': ['closeup_faces'],   # (the close-up's takers' faces in NHL 95 PC's
     'not': {v: 'no face-off close-up there (only in play, at a face off)' for v in ('penalty', 'pause', 'replay', 'reverse')}},   #  shading: needs the pcs data)
    {'name': 'skin tones', 'on': ['--skin-tones-test', '3'], 'keys': ['skin_tones'],   # (every man's face in tone 3: native/skintone.c)
     'not': {'pause': "a face is a few pixels and this check's pause screen has no man on its side-on rink (the Zamboni)",
            },
     'small': {'penalty': "drawn: the penalty screen's one fallen man, 12 pixels of face with the cartridge's sprites, 28 with PC sprites"}},
    {'name': 'centre ice crest', 'on': ['--rule', 'ice_crest=3'], 'keys': ['ice_crest'],   # (a roster set's whole circle: needs ROSTER_SET
     'not': {'pause': SIDE, 'penalty': SIDE}},                                              #  with art/ice/full, mods/expansion/icefull.c)
    {'name': 'green fan', 'on': ['--rule', 'fixes_3=16'], 'keys': ['fix_greenfan'],
     'not': {v: SIDE for v in ('play', 'pause', 'replay', 'reverse')}},
    {'name': 'button icons', 'on': ['--button-icons', '2'], 'keys': ['button_icons'],   # (the instant replay's panel and its options
     'not': {v: 'no button named on the rink there (the line box shows only with line changes on, at a change)'   # box; the line
             for v in ('play', 'penalty', 'pause')}},                                    # box and the menus' texts: btnicons_test)   # (the players, box men and benches in the
    #  ROM's jersey templates: needs the ROM build's pcs data, NHL94_PCS or a pcs folder in ROSTER_SET / beside the program)
]
# the Game page's other rows, each with why it is not here (no layer over the rink's picture, or its own check)
SOUND, MOVIE, MENU = 'sound only', "the Sega CD's movie and screens, not the rink", 'a menu, a choice or a debug aid, not a layer'
NOT_PICTURE = {
    'widescreen': 'the aspect itself: every option here is run in both',
    'pc_photos': 'the player cards, not the rink',
    'box_intro': 'its own screen before the game (Overbar box), not the rink',
    'nose4web': 'game rules (the NOSE4Web fixes, RULE_FIXES_1-3): play only, none draws; its fix rows are hidden rows of it',
    'smooth_fades': 'no layer: how a fade shows the whole picture (native/layers.c, every layer scaled with the colours as the cartridge\'s fade has them)',
    'pen_name': 'no layer: the penalty line\'s text (RULE_PENNAME, mods/penname); a shorter name in the same message row',
    'fade_hold': 'no layer: when a face-off\'s fade in starts (RULE_FADEHOLD, mods/fadehold); every layer fades with the palette as it is',
    'matchup_sync': 'no layer: when the scouting matchups\' colours reach colour RAM (RULE_MATCHUPSYNC, mods/matchupsync); no rink view',
    'difficulty': 'game rules (the difficulty ladder, RULE_DIFFICULTY, mods/difficulty): the players\' ratings, none draws',
    'df_catchup': 'game rules (RULE_DF_CATCHUP, mods/difficulty): ratings only', 'df_auto': 'game rules (RULE_DF_AUTO, mods/difficulty): the save RAM\'s steps',
    'df_ref': 'game rules (RULE_DF_REF, mods/difficulty): penalty calls only',
    'rosters': MENU, 'rosters_menu': MENU,
    'debug_fight_cheat': MENU, 'debug_period_lengths': MENU,
    'cd_music': SOUND, 'crowd_cart': SOUND, 'crowd_cart_vol': SOUND, 'crowd_cd': SOUND, 'crowd_cd_vol': SOUND,
    'rink_organ': SOUND, 'cd_voice': SOUND, 'cd_sfx': SOUND, 'sound_limit': SOUND,
    'cd_screens': MOVIE, 'cd_title': MOVIE, 'cd_intro': MOVIE, 'cd_dedither': MOVIE, 'cd_smooth': MOVIE, 'cd_colour': MOVIE,
    'cd_movie_split': MOVIE, 'movie_scaling': MOVIE, 'cd_photos': MOVIE, 'cd_career': MOVIE,
}
NOT_PICTURE.update({k: 'game rules (the difficulty ladder\'s Custom rows, mods/difficulty): ratings only' for k in
                    ['df_custom_%s_%s' % (w, g) for w in ('cpu', 'your') for g in ('offence', 'defence', 'goalie', 'speed')]
                    + ['df_custom_cpu_%s' % g for g in ('shoots', 'hits', 'reacts', 'stars')]
                    + ['df_rate_%s_%s' % (w, r) for w in ('cpu', 'your') for r in ('agility', 'speed', 'off_aware', 'def_aware', 'shot_power',
                       'checking', 'stickhandling', 'shot_accuracy', 'endurance', 'shoot_pass', 'passing')]})

# ---- the game ---------------------------------------------------------------------------------------------------------------
PEN = 300                        # HOLDTEST pen: a penalty this many vblanks into play (the penalty screen, then play again)
T = 3420                         # the pause (the pause menu's side view), then its Instant Replay, stopped
HOLD = 8                         # frames at each camera place
CAMS = [(x, y) for k, y in enumerate(range(-208, 265, 59)) for x in ((-64, -32, 0, 32, 64) if k % 2 == 0 else (64, 32, 0, -32, -64))]
PLAYED = 200                     # replay passes before the camera is moved: the replay played to its end by then
SWEEP = HOLD * len(CAMS)         # replay passes of a sweep
M = 32                           # the 16:9 sides of a 256 screen
BAND = M                         # the columns each side of the 4:3 edge the sides rule compares: a whole side, and as much inside
SQUARE = []                      # --square FLAG: every run with that flag, square pixels (native/square.h): the pictures 240 tall,
SQUARE_169 = 426                 # the 4:3 one 320 wide (a 256 screen with its sides), the 16:9 one 426
MID = M                          # the 16:9 picture's columns each side of what the 4:3 one shows (53 with square pixels)
                                 # (the camera's places are M apart: what one shows inside the edge the next shows outside it)
VIEWS = ['play', 'penalty', 'pause', 'replay', 'reverse']
SIDES = ('penalty', 'pause', 'replay', 'reverse')
MIN = 24                         # pixels: fewer and there is nothing to judge by
FADE, REV, WIDE, SEAM = 0.3, 0.3, 0.6, 0.3
LOST = 0.3                       # of an option's pixels that stand out in the steady frame: more than this lost in a fade fails


def events():
    with open(GAME) as f:
        ev = [e for e in f.read().split('\n')[1].split(',') if e and int(e.split(':')[0]) < T]
    ev += ['%d:' % T, '%d:START' % (T + 20), '%d:' % (T + 26), '%d:DOWN' % (T + 110), '%d:' % (T + 116), '%d:C' % (T + 134), '%d:' % (T + 140)]
    ev += ['%d:C' % (T + 170), '%d:' % (T + 176)]   # the replay played to its end (it opens stopped at its start, a face off:
    #                                                 the men and the referee all at the middle; at its end they are spread out)
    r = T + 140 + PLAYED + SWEEP + HOLD            # the reverse angle: the replay's banner (Start), then C
    ev += ['%d:START' % r, '%d:' % (r + 6), '%d:C' % (r + 14), '%d:' % (r + 20)]
    e = r + 40 + SWEEP + 2 * HOLD                  # and out of the replay: its banner (Start), B: it fades out to the pause menu
    ev += ['%d:START' % e, '%d:' % (e + 6), '%d:B' % (e + 60), '%d:' % (e + 66)]
    return ev, e + 160


def cams():
    spec, p = [], PLAYED
    for x, y in CAMS:
        spec.append('%d=%d,%d' % (p, x, y))
        p += HOLD
    p += HOLD + 60               # (the reverse angle comes up: frames with no place asked)
    for x, y in CAMS:
        spec.append('%d=%d,%d' % (p, x, y))
        p += HOLD
    return ' '.join(spec)


def flags_of(features, without=None):
    out = []
    for f in features:
        if f is not without:
            out += f['on']
    return out


def run(tag, wide, flags):
    d = os.path.join(OUT, '%s-%s' % (tag, '169' if wide else '43'))
    shutil.rmtree(d, ignore_errors=True)
    os.makedirs(d)
    ev, last = events()
    with open(os.path.join(d, 'in.txt'), 'w') as f:
        f.write('# viewcheck\n%s\n' % ','.join(ev))
    with open(os.path.join(d, 's.ini'), 'w') as f:
        f.write(INI)
    env = dict(os.environ, NHL94_TEST_HV='steady', NHL94_TEST_REPLAYCAM=cams(),   # (steady: the HV counter of the game these views were found in, hal_native.c)
                NHL94_SHOTS_FROM='2400', NHL94_SHOTS_STATE='1', NHL94_TEST_OLDSPR='1', NHL94_TEST_LAYERS='1', HOLDTEST='pen:%d' % PEN, HOLDPEN='30')
    r = subprocess.run([NHL94, '--rom', ROM, '--headless', '--frames', str(last), '--input', os.path.join(d, 'in.txt'),
                        '--shots', d, '--every', '1', '--setup-options', os.path.join(d, 's.ini'),
                        '--sram', os.path.join(d, 's.srm')] + (['--rosters', ROSTERS] if ROSTERS else []) + flags + SQUARE + (['--widescreen'] if wide else []),
                       env=env, cwd=d, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
    if r.returncode:
        raise RuntimeError('nhl94 failed (%d) for %s: %s' % (r.returncode, tag, r.stderr[-800:]))
    with open(os.path.join(d, 'err.txt'), 'w') as f:
        f.write(r.stderr)
    settled = set()
    passes = [int(m.group(1)) for m in re.finditer(r'TEST replaycam pass \d+ frame (\d+)', r.stderr)]
    for f in passes:
        settled.add(f + HOLD - 1)
    return d, settled


def state(d, f):
    try:
        t = open('%s/f%06d.txt' % (d, f)).read().split()
    except OSError:
        return None
    st, k = {}, 0
    names = ('pz', 'hor', 'demo', 'gmode', 'replay', 'rev', 'pb', 'fade')
    while k < len(t):
        if t[k] == 'scroll':
            st['scroll'] = ' '.join(t[k + 1:k + 5]); k += 5
        elif t[k] == 'arrows':
            k += 5
        elif t[k] in names:
            st[t[k]] = t[k + 1]; k += 2
        else:
            k += 2
    return st


def view_of(st):
    if st is None or st.get('demo') != '1':
        return None
    if st.get('replay') == '1':
        return 'reverse' if st.get('rev') == '1' else 'replay'
    if st.get('hor') == '1':
        return 'pause' if st.get('pz') == '1' else 'penalty'
    return 'play'


def pic(d, f):
    return np.asarray(Image.open('%s/f%06d.ppm' % (d, f)).convert('RGB')).astype(np.int16)


def frames_of(d):
    return sorted(int(n[1:7]) for n in os.listdir(d) if n.endswith('.ppm'))


def plan(d, settled):
    """the base run's frames -> {frame: (view, kind, ref)}: kind 'steady', or 'fade' (part way to or from black, as the game
    says: the middle frames of each fade, each with ref, the steady frame of the same view nearest it)"""
    out, runs, cur = {}, [], None
    views, steady = {}, {}
    for f in frames_of(d):
        st = state(d, f)
        w = view_of(st)
        fd = st.get('fade') if st else None
        views[f] = w
        if w and fd == '1':
            if cur and cur[0] == w and cur[-1] == f - 1:
                cur.append(f)
            else:
                cur = [w, f]
                runs.append(cur)
            continue
        cur = None
        if not w or fd != '0':
            continue
        steady.setdefault(w, []).append(f)
        if w in ('replay', 'reverse') and f not in settled:
            continue                                      # (the camera on its way: not a place asked for)
        if w in ('play', 'penalty', 'pause') and f % 4:
            continue                                      # (a steady frame in four is enough)
        out[f] = (w, 'steady', None)
    for r in runs:
        w, fs = r[0], r[1:]
        if len(fs) < 8 or w not in steady:
            continue                                      # (a frame or two as a view changes: the flags ahead of the picture)
        near = min(steady[w], key=lambda q: min(abs(q - fs[0]), abs(q - fs[-1])))
        if min(abs(near - fs[0]), abs(near - fs[-1])) > 12:
            continue                                      # (the fade is to or from another view)
        # (to black: the middle frames. Up from black every colour is held under a rising cap, the light colours all one until
        #  it has risen, white ice the cartridge's ice: only the last frames can show an option)
        for f in (fs[len(fs) // 3:len(fs) - len(fs) // 3] if near < fs[0] else fs[-2:]):
            out[f] = (w, 'fade', near)
    return out


def fade_error(steady, faded, where):
    """Does the option still show in a fade's frame? Each of its pixels (where) that stands out from the pixel beside it in the
    steady frame (the nearest to its left that is not the option's, clearly darker or brighter) must stand out the same way
    in the faded frame, as long as that neighbour is not yet near black. A see-through shadow that is simply not drawn in the
    fade is the ice's colour there: it no longer stands out. -> (pairs that lost it, pairs judged), or None"""
    if where.sum() < MIN:
        return None
    ls = steady.sum(2).astype(np.int32)
    lf = faded.sum(2).astype(np.int32)
    todo = where.copy()
    lost = judged = 0
    for k in range(1, 9):
        nb = np.zeros_like(where)
        nb[:, k:] = ~where[:, :-k]
        take = todo & nb
        if take.any():
            ys, xs = np.nonzero(take)
            a, b = ls[ys, xs], ls[ys, xs - k]
            fa, fb = lf[ys, xs], lf[ys, xs - k]
            ok = (np.abs(a - b) * 6 > np.maximum(a, b)) & (np.maximum(fa, fb) > 96)   # (stands out by a sixth; the fade not near black there)
            keep = np.where(a < b, fa < fb, fa > fb)
            judged += int(ok.sum())
            lost += int((ok & ~keep).sum())
            todo &= ~take
    return (lost, judged) if judged >= MIN // 2 else None


def measure(base, d, frames, wide):
    """-> stats {(view, kind): [n frames, pixels, middle pixels, inside the edge, outside it, the most in a frame, the fades'
    steady frames' pixels]}, the frame the game changed at, the frame of each that shows the most"""
    st = {}
    changed = None
    best = {}
    cache = {}
    moved = {}

    def diff(f):
        if f not in cache:
            cache[f] = (pic(base, f) != pic(d, f)).any(2)
        return cache[f]
    for f, (w, kind, ref) in sorted(frames.items()):
        try:
            df = diff(f)
        except OSError:
            changed = changed or f
            continue
        if state(base, f) != state(d, f) and changed is None:
            changed = f
        n = int(df.sum())
        s = st.setdefault((w, kind), [0, 0, 0, 0, 0, 0, 0, 0, 0.0, 0.0])
        s[0] += 1
        s[1] += n
        s[5] = max(s[5], n)
        if ref is not None:
            s[6] += int(diff(ref).sum())
            # (a fade to black takes the same from every colour, so what stood out still does; a fade up from black holds
            #  every colour under a rising cap, and the light colours are one until it has risen: nothing to go by. And
            #  only where the picture held still from the steady frame to this one)
            both = diff(ref) & df                         # (its pixels in both frames: a man who moved through the fade is not judged)
            still = ref < f and state(base, ref)['scroll'] == state(base, f)['scroll'] and both.sum() * 10 >= diff(ref).sum() * 6
            e = fade_error(pic(base, ref), pic(base, f), both) if still else None
            if e:
                s[7] += 1
                s[8] += e[0]
                s[9] += e[1]
        W = df.shape[1]
        if wide and w in SIDES and W == (SQUARE_169 if SQUARE else 320):
            E = (W - 256) // 2                            # (the 256 screen's edge: its sides past it)
            s[2] += int(df[:, MID:-MID].sum())
            if w in ('replay', 'reverse') and kind == 'steady':
                moved.setdefault(w, []).append(f)
            elif kind == 'steady':                        # (the side view: no camera to move; what crosses the edge as it plays)
                s[3] += int(df[:, E:E + BAND].sum()) + int(df[:, W - E - BAND:W - E].sum())
                s[4] += int(df[:, E - BAND:E].sum()) + int(df[:, W - E:W - E + BAND].sum())
        else:
            s[2] += n
        k = (w, kind)
        worth = n if kind == 'steady' else -n             # (a fade's picture: the frame that shows the least)
        if k not in best or worth > best[k][0]:
            best[k] = (worth, f)
    # the replay's sides: two camera places M apart show the same strip of the rink, one inside the 4:3 edge and one outside it
    # (in the side). What the option draws on that strip inside the edge it must draw outside it too.
    for w, fs in moved.items():
        s = st[w, 'steady']
        sc = {}
        for f in fs:
            t = state(base, f)['scroll'].split()
            sc[f] = (int(t[2]), int(t[3]))                # (plane B: the rink)
        for fa in fs:
            for fb in fs:
                if sc[fa][1] != sc[fb][1]:
                    continue
                dx = (sc[fb][0] - sc[fa][0] + 512) % 1024 - 512     # (fb's picture is dx to the right of fa's)
                W = diff(fa).shape[1]
                E = (W - 256) // 2                        # (the 256 screen's edge in the picture)
                if dx == -M:
                    ins, outs = slice(E, E + M), slice(E - M, E)
                elif dx == M:
                    ins, outs = slice(W - E - M, W - E), slice(W - E, W - E + M)
                else:
                    continue
                ni, no = int(diff(fa)[:, ins].sum()), int(diff(fb)[:, outs].sum())
                s[3] += ni
                s[4] += no
                if ni > 3 * no + MIN and ((w, 'sides') not in best or ni - no > best[w, 'sides'][0]):
                    best[w, 'sides'] = (ni - no, fb)
    return st, changed, best


def sheet(base, d, f, path):
    a, b = pic(base, f), pic(d, f)
    df = (a != b).any(2)
    c = (a // 3).astype(np.uint8)
    c[df] = (255, 0, 255)
    Image.fromarray(np.hstack([a.astype(np.uint8), b.astype(np.uint8), c])).resize((a.shape[1] * 6, a.shape[0] * 2), Image.NEAREST).save(path)


def judge(feat, s43, s169):
    """-> {(aspect, column): (status, note)} for the table; status OK / FAIL / n/a"""
    out = {}
    no = feat.get('not', {})

    def per(s, w, kind):
        v = s.get((w, kind))
        return (v[1] / v[0]) if v and v[0] else None

    def most(s, w):
        v = s.get((w, 'steady'))
        return v[5] if v else None

    for asp, s in (('4:3', s43), ('16:9', s169)):
        for w in VIEWS:
            n, top = per(s, w, 'steady'), most(s, w)
            k = w + ' ' + asp if w + ' ' + asp in no else w   # (a reason for one shape of picture alone: "play 4:3")
            sm = feat.get('small', {})
            if k in sm and top is not None:   # (drawn, but so few pixels that the count depends on the sprites in use: either is right)
                out[asp, w] = ('OK' if top >= MIN else 'n/a', sm[k] + ' (%d px)' % top)
                continue
            if k in no:
                out[asp, w] = ('n/a', no[k]) if not top or top < MIN else ('FAIL', 'drawn (%d px in a frame) where FEATURES says it has nothing to draw: take the "not" out' % top)
                continue
            if top is None:
                out[asp, w] = ('FAIL', 'the scripted game never shows this view')
                continue
            if top < MIN:
                out[asp, w] = ('FAIL', 'not drawn (at most %d px of a frame differ with it on)' % top)
                continue
            out[asp, w] = ('OK', '%d px a frame, %d at most' % (n, top))
            fd = s.get((w, 'fade'))
            if w + ' fades' in no:             # (a reason the fade can't tell: the picture there fades to black on the cartridge too)
                out[asp, w + ' fades'] = ('n/a', no[w + ' fades'])
            elif not fd or not fd[0] or fd[6] < MIN * fd[0]:
                out[asp, w + ' fades'] = ('n/a', 'nothing of it on the screen where this view fades')
            elif fd[9] and fd[8] > LOST * fd[9]:
                out[asp, w + ' fades'] = ('FAIL', 'not seen in the fade: %d of its %d pixels that stand out from the picture beside them no longer do' % (fd[8], fd[9]))
            elif fd[1] < FADE * fd[6]:
                out[asp, w + ' fades'] = ('FAIL', 'gone in the fade: %d px a frame part way, %d with the fade over' % (fd[1] / fd[0], fd[6] / fd[0]))
            else:
                out[asp, w + ' fades'] = ('OK', '%d px a frame part way, %d with the fade over' % (fd[1] / fd[0], fd[6] / fd[0]))
        a, b = per(s, 'replay', 'steady'), per(s, 'reverse', 'steady')
        if 'reverse' not in no and a and b is not None and out[asp, 'reverse'][0] == 'OK' and b < REV * a:
            out[asp, 'reverse'] = ('FAIL', 'the reverse angle shows %d px a frame, the normal angle %d' % (b, a))
    for w in VIEWS:
        if w in no:
            continue
        a, v = per(s43, w, 'steady'), s169.get((w, 'steady'))
        if feat.get('edge'):               # (it sits at the rink's left edge, the benches: 16:9 shows it in the side, its sides row checks it)
            pass
        elif a and v and v[0] and out['16:9', w][0] == 'OK' and out['4:3', w][0] == 'OK' and v[2] / v[0] < WIDE * a:
            out['16:9', w] = ('FAIL', 'the 16:9 middle shows %d px a frame, 4:3 shows %d' % (v[2] / v[0], a))
        if w in SIDES and v and v[0]:
            ins, outs = v[3], v[4]
            if feat.get('slides') and w in ('replay', 'reverse'):
                out['16:9', w + ' sides'] = ('n/a', 'it slides over the rink as the camera moves: two camera places do not show the same of it')
            elif ins < MIN:
                out['16:9', w + ' sides'] = ('n/a', 'nothing of it at the 4:3 edge in these frames')
            elif outs < SEAM * ins:
                out['16:9', w + ' sides'] = ('FAIL', 'cut at the 4:3 edge: %d px inside it, %d outside' % (ins, outs))
            else:
                out['16:9', w + ' sides'] = ('OK', '%d px inside the edge, %d outside' % (ins, outs))
    return out


def doubled(d, frames):
    """One man, drawn twice: the cartridge's man still in the picture where the PC's picture replaces him (the penalty
    screen's 16:9 side showed the man in the box twice, Abdul 2026-12-05). The game reports, for each frame, how many pixels
    of the men the PC draws over still show the cartridge's colour (NHL94_TEST_OLDSPR): about a tenth by chance, nearly
    all when he is left in. Every frame of every view, the fades too (the game leaves those out itself where the colours
    near black)."""
    worst = {}
    try:
        err = open(os.path.join(d, 'err.txt')).read()
    except OSError:
        return worst
    for m in re.finditer(r'TEST oldspr \S*f(\d+)\.ppm: (unmatched|(\d+) of (\d+))', err):
        f = int(m.group(1))
        w = view_of(state(d, f))
        if w is None:
            continue
        if m.group(2) == 'unmatched':      # (a man the game set up this frame and has not put on the screen yet: nothing drawn twice)
            continue
        old, all_ = int(m.group(3)), int(m.group(4))
        n, bad, f0, o0, a0 = worst.get(w, (0, 0, None, 0, 0))
        hit = old > 24 and old * 3 > all_
        if hit and old > o0:
            f0, o0, a0 = f, old, all_
        worst[w] = (n + 1, bad + hit, f0, o0, a0)
    return worst


def layer_faults(d):
    """Each layer kept to its depth (port/native/layerorder.h, NHL94_TEST_LAYERS): no layer of ours draws over a nearer layer of
    ours (the ice effects over the anthem's flag, Abdul 2026-12-06) or over something the cartridge shows nearer than it (the rink
    through the score box). -> {view: (frames, frames with a fault, {fault: (pixels at most, frame, (x0, y0, x1, y1) or None)})}"""
    out = {}
    try:
        err = open(os.path.join(d, 'err.txt')).read()
    except OSError:
        return out
    for m in re.finditer(r'TEST layers \S*f(\d+)\.ppm: (.*)', err):
        f = int(m.group(1))
        w = view_of(state(d, f))
        if w is None:
            continue
        n, bad, kinds = out.get(w, (0, 0, {}))
        if m.group(2) != 'ok':
            bad += 1
            for part in m.group(2).split(';'):
                part, box = part.strip(), None
                b = re.search(r' @(-?\d+),(-?\d+)-(-?\d+),(-?\d+)$', part)
                if b:
                    part, box = part[:b.start()], tuple(int(g) for g in b.groups())
                what, px = part.rsplit(' ', 1)
                if int(px) > kinds.get(what, (0, 0))[0]:
                    kinds[what] = (int(px), f, box)
        out[w] = (n + 1, bad, kinds)
    return out


def page_rows(extra=()):
    """the Game page's own rows (not the game rules' rows) from native/frontend.c: their keys. extra: an extension's rows,
    each (file, pattern): the keys the pattern finds in the file"""
    src = open(os.path.join(ROOT, 'native', 'frontend.c'), encoding='utf-8', errors='replace').read()
    rows = re.findall(r'cd_opts\[CD_[A-Z0-9_]+\]\s*=\s*\(ob_game_opt\)\s*\{\s*"([a-z0-9_]+)"', src)
    for path, pattern in extra:
        rows += re.findall(pattern, open(path, encoding='utf-8', errors='replace').read())
    return rows


def rows_check(features, not_picture, extra=()):
    known = set(not_picture)
    for f in features:
        known.update(f.get('keys', []))
    rows = page_rows(extra)
    if len(rows) < 10 or any(not re.findall(pt, open(ph, encoding='utf-8', errors='replace').read()) for ph, pt in extra):
        return ["viewcheck: found too few of the Game page's rows (the table moved: teach page_rows(), or the --features file's rows)"]
    return ["the Game page's row %s is in neither the options nor the not-picture list of viewcheck (tools/viewcheck.py, or the "
            "--features file): add it to the options so it is checked in every view, or to the other list with the reason it "
            'draws nothing on the rink' % k for k in rows if k not in known]


LAYERS_KNOWN = {}                              # (more_features: {fault: (pixels at most, why)})


def more_features(path):
    """--features F.json: an extension's options. A list of options as FEATURES, or {"features": [...], "not_picture":
    {key: reason}, "rows": [{"file": path from F.json's folder, "pattern": regex with the key in group 1}], "base": [flags],
    "extends": "G.json", "layers_known": [{"fault": "<layer> <rule> <what>", "px": n, "why": reason}]}. base: flags every run has,
    all on and each option off alike (a rule of play the pictures are judged with: it changes the game, so it cannot be an option
    here). extends: G.json's options, lists and base first. layers_known: a layer order fault being fixed, printed as KNOWN with its
    reason while it stays at most px pixels a frame (more fails: it got worse)."""
    with open(path) as f:
        j = json.load(f)
    for k in j.get('layers_known', []):
        LAYERS_KNOWN[k['fault']] = (k['px'], k['why'])
    if isinstance(j, list):
        j = {'features': j}
    here = os.path.dirname(os.path.abspath(path))
    feats, nots, rows, base = [], {}, [], []
    if 'extends' in j:                         # (another such file's options first: an entry here of the same name replaces one)
        feats, nots, rows, base = more_features(os.path.join(here, j['extends']))
    mine = j.get('features', [])
    names = set(f['name'] for f in mine)
    feats = [f for f in feats if f['name'] not in names] + mine
    nots = dict(nots, **j.get('not_picture', {}))
    for k in j.get('not_picture', {}):         # (a key moved to the not-picture list leaves the options it came from)
        feats = [f for f in feats if k not in f.get('keys', []) or f['name'] in names]
    rows = rows + [(os.path.join(here, r['file']), r['pattern']) for r in j.get('rows', [])]
    return feats, nots, rows, base + j.get('base', [])


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--only')
    ap.add_argument('--features')
    ap.add_argument('--keep', action='store_true')
    ap.add_argument('--rows', action='store_true', help="only the Game page's rows against FEATURES (no ROM needed)")
    ap.add_argument('--jobs', type=int, default=os.cpu_count() or 2)
    ap.add_argument('--layers', action='store_true', help='only the layer order, with every option on (no option off runs)')
    ap.add_argument('--square', help="an extension's flag that turns square pixels on: every run with it (native/square.h)")
    a = ap.parse_args()
    global MID, OUT
    if a.square:
        SQUARE.append(a.square)
        MID = (SQUARE_169 - 320) // 2
        if not os.environ.get('VIEWCHECK_OUT'):
            OUT = OUT + '-square'
    features, not_picture, extra, base = list(FEATURES), dict(NOT_PICTURE), [], []
    if a.features:
        more, nots, extra, base = more_features(a.features)
        names = set(f['name'] for f in more)              # (an extension's option of the same name replaces the port's: its own "not")
        features = [f for f in features if f['name'] not in names and not any(k in nots for k in f.get('keys', []))] + more   # (or a key it lists as no picture in its setup: its own rink's floors)
        not_picture.update(nots)
    missing = rows_check(features, not_picture, extra)
    for m in missing:
        print('FAIL ' + m)
    if a.rows:
        print('viewcheck rows: %s' % ('FAIL' if missing else 'ok'))
        return 1 if missing else 0
    if np is None:
        sys.exit('viewcheck: needs numpy and Pillow (pip install numpy pillow)')
    todo = [f for f in features if not a.only or any(o in f['name'] for o in a.only.split(','))]
    if a.layers:
        todo = []
    os.makedirs(OUT, exist_ok=True)
    allon = base + flags_of(features)
    with ThreadPoolExecutor(a.jobs) as ex:
        bases = {wide: ex.submit(run, 'all', wide, allon) for wide in (0, 1)}
        runs = {(f['name'], wide): ex.submit(run, f['name'].replace(' ', '-'), wide, base + flags_of(features, f)) for f in todo for wide in (0, 1)}
        base = {w: bases[w].result() for w in bases}
        frames = {w: plan(base[w][0], base[w][1]) for w in base}

        def one(f, wide):
            d, _ = runs[f['name'], wide].result()
            r = measure(base[wide][0], d, frames[wide], wide)
            return d, r
        res = {k: ex.submit(one, f, k[1]) for f in todo for k in ((f['name'], 0), (f['name'], 1))}
        res = {k: v.result() for k, v in res.items()}
    cols = []
    for w in VIEWS:
        cols += [w, w + ' fades'] + ([w + ' sides'] if w in SIDES else [])
    lines, bad = [], len(missing)
    for wide in (0, 1):
        seen = {}
        for f, (w, kind, _) in frames[wide].items():
            seen[w, kind] = seen.get((w, kind), 0) + 1
        lines.append('%s frames judged: %s' % ('16:9' if wide else '4:3', ', '.join('%s %s %d' % (w, k, n) for (w, k), n in sorted(seen.items()))))
    for f in todo:
        (d43, (s43, ch43, best43)), (d169, (s169, ch169, best169)) = res[f['name'], 0], res[f['name'], 1]
        j = judge(f, s43, s169)
        for asp, ch in (('4:3', ch43), ('16:9', ch169)):
            if ch is not None:
                j[asp, 'play'] = ('FAIL', 'turning it off changes the game itself from frame %d: not a picture-only option as run here' % ch)
        lines.append('')
        lines.append(f['name'])
        for asp, d, best, wide in (('4:3', d43, best43, 0), ('16:9', d169, best169, 1)):
            for c in cols:
                if (asp, c) not in j:
                    continue
                stt, note = j[asp, c]
                lines.append('  %-5s %-16s %-5s %s' % (asp, c, stt, note))
                if stt == 'FAIL':
                    bad += 1
                    w = c.replace(' fades', '').replace(' sides', '')
                    k = (w, 'fade' if c.endswith('fades') else 'sides' if c.endswith('sides') else 'steady')
                    fr = best.get(k, best.get((w, 'steady')))
                    if fr:
                        p = os.path.join(OUT, '%s-%s-%s.png' % (f['name'].replace(' ', '-'), asp.replace(':', 'x'), c.replace(' ', '-')))
                        try:
                            sheet(base[wide][0], d, fr[1], p)
                        except OSError:
                            pass
    if any('--pc-sprites' in f['on'] for f in features):
        lines.append('')
        lines.append('no man drawn twice (the cartridge\'s man left in under or beside the PC\'s)')
        for asp, wide in (('4:3', 0), ('16:9', 1)):
            got = doubled(base[wide][0], frames[wide])
            for w in VIEWS:
                n, hit, f0, o0, a0 = got.get(w, (0, 0, None, 0, 0))
                if not n:
                    lines.append('  %-5s %-16s %-5s %s' % (asp, w, 'FAIL', 'no frame of this view reported its men'))
                    bad += 1
                elif hit:
                    lines.append('  %-5s %-16s %-5s %s' % (asp, w, 'FAIL', "%d of %d frames show the cartridge's man too, most at frame %d "
                                                           '(%d of %d pixels)' % (hit, n, f0, o0, a0)))
                    bad += 1
                    try:
                        im = Image.open('%s/f%06d.ppm' % (base[wide][0], f0))
                        im.resize((im.width * 2, im.height * 2), Image.NEAREST).save(os.path.join(OUT, 'doubled-%s-%s.png' % (asp.replace(':', 'x'), w)))
                    except OSError:
                        pass
                else:
                    lines.append('  %-5s %-16s %-5s %s' % (asp, w, 'OK', '%d frames' % n))
    lines.append('')
    lines.append('each layer kept to its depth (port/native/layerorder.h; every option on)')
    for asp, wide in (('4:3', 0), ('16:9', 1)):
        got = layer_faults(base[wide][0])
        for w in VIEWS:
            n, hit, kinds = got.get(w, (0, 0, {}))
            if not n:
                lines.append('  %-5s %-16s %-5s %s' % (asp, w, 'FAIL', 'no frame of this view was checked'))
                bad += 1
            known = {k: v for k, v in kinds.items() if k in LAYERS_KNOWN and v[0] <= LAYERS_KNOWN[k][0]}
            for k in known:
                lines.append('  %-5s %-16s %-5s %s' % (asp, w, 'KNOWN', '%s (%d px, frame %d): %s' % (k, known[k][0], known[k][1], LAYERS_KNOWN[k][1])))
            kinds = {k: v for k, v in kinds.items() if k not in known}
            if hit and not kinds:
                lines.append('  %-5s %-16s %-5s %s' % (asp, w, 'OK', '%d frames, but for the known above' % n))
            elif hit:
                lines.append('  %-5s %-16s %-5s %s' % (asp, w, 'FAIL', '%d of %d frames: %s' % (hit, n, '; '.join(
                    '%s (%d px, frame %d%s)' % (k, px, f, ' at %d,%d-%d,%d' % box if box else '') for k, (px, f, box) in sorted(kinds.items(), key=lambda t: -t[1][0])))))
                bad += 1
                for k, (px, f, box) in kinds.items():          # (the frame, the faults' box in red: where to look)
                    try:
                        im = Image.open('%s/f%06d.ppm' % (base[wide][0], f)).convert('RGB')
                        if box:
                            from PIL import ImageDraw
                            ox = (im.width - 320) // 2 if wide and im.width > 320 else 0
                            ImageDraw.Draw(im).rectangle((box[0] + ox - 2, box[1] - 2, box[2] + ox + 2, box[3] + 2), outline=(255, 0, 0))
                        im.resize((im.width * 2, im.height * 2), Image.NEAREST).save(os.path.join(OUT, 'layers-%s-%s-%s.png' % (asp.replace(':', 'x'), w, re.sub(r'[^a-z0-9]+', '-', k.lower()))))
                    except OSError:
                        pass
            else:
                lines.append('  %-5s %-16s %-5s %s' % (asp, w, 'OK', '%d frames' % n))
    lines.append('')
    lines.append('viewcheck: %s' % ('%d FAIL' % bad if bad else 'every option drawn in every view'))
    text = '\n'.join(lines)
    print(text)
    with open(os.path.join(OUT, 'report.txt'), 'w') as f:
        f.write(text + '\n')
    if not a.keep:
        for n in os.listdir(OUT):
            if os.path.isdir(os.path.join(OUT, n)):
                shutil.rmtree(os.path.join(OUT, n), ignore_errors=True)
    return 1 if bad else 0


if __name__ == '__main__':
    sys.exit(main())
