#!/usr/bin/env python3
"""The Realistic centre red line, every team of every set: make redlinetest.

Abdul (2026-11-30): Buffalo's line went solid, then double, then dashed, with gaps; Columbus's had a big hole on the left, then a
pattern, then solid on the right; and the line went over the yellow at the bottom of the boards.

  1. Each line picture (the four modern sets' art/ice/line, the classic seasons' centre-ice/<season>/line): its edge rows whole, and
     its middle one even pattern from end to end (its centre dot left out): a hole of the same length every so many pixels, or
     solid, or open. mods/rosters-modern/centre.py makes them so (regular, outer_line).
  2. In the game (16:9, white ice, the Realistic centre ice and red line; the Current set, each team at home in turn, the frame of
     of the first minute's frames the one with most of the line in view): on the line's middle row the pattern runs from the boards to the boards with the picture's period
     (logocolor.c line_period: past the picture's 256 pixels it goes on, not held at its last pixel), and wherever the rows just
     above and below the line are the boards' yellow, none of the line is drawn (reddish: not the kickplate).
"""
import os
import subprocess
import sys

import numpy as np
from PIL import Image

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
EXE = '.exe' if os.name == 'nt' else ''
NHL94 = os.path.join(ROOT, 'build', 'nhl94' + EXE)
ROM = os.path.join(ROOT, 'NHL 94 (UE) [!].gen')
RM = os.path.join(ROOT, 'mods', 'rosters-modern')
SETS = ['current', 'opening27', 'opening', 'deadline']
OUT = os.path.join(ROOT, 'out', 'redlinetest')
PAD = os.path.join(ROOT, 'tools', 'oracle', 'scripts', 'full_game_30s.txt')
SHOTS = (2500, 3400, 10)                      # (the first minute: of these frames, the one with most of the line in view)
YELLOW = np.array([204, 170, 34])


def period(row, dot):
    """the fewest pixels row repeats in, the dot's columns left out (len(row): none)"""
    w = len(row)
    for p in range(1, w // 2):
        ok = True
        for i in range(w - p):
            if abs(i - dot) <= 4 or abs(i + p - dot) <= 4:
                continue
            if row[i] != row[i + p]:
                ok = False
                break
        if ok:
            return p
    return w


def pictures():
    """1: every line picture even"""
    paths = []
    for s in SETS:
        d = os.path.join(RM, 'sets', s, 'art', 'ice', 'line')
        paths += [os.path.join(d, f) for f in sorted(os.listdir(d))]
    ci = os.path.join(RM, 'centre-ice')
    for season in sorted(os.listdir(ci)):
        d = os.path.join(ci, season, 'line')
        if os.path.isdir(d):
            paths += [os.path.join(d, f) for f in sorted(os.listdir(d))]
    bad = []
    for p in paths:
        a = np.asarray(Image.open(p).convert('RGBA'))
        h, w = a.shape[:2]
        mid = [tuple(px) for px in a[h // 2]]
        edges_whole = (a[1, :, 3] > 0).all() and (a[h - 2, :, 3] > 0).all()
        dot = w // 2
        per = period([px[3] > 0 for px in mid], dot)
        holes = [i for i in range(w) if abs(i - dot) > 4 and a[h // 2, i, 3] == 0]
        even = per < w or not holes or len(holes) == w - 9
        if not edges_whole or not even:
            bad.append('%s: %s' % (os.path.relpath(p, ROOT), 'an edge row broken' if not edges_whole else 'no even pattern'))
    for b in bad[:10]:
        print('    ' + b)
    print('  %s %d line pictures: %s' % ('ok  ' if not bad else 'FAIL', len(paths), 'each one even pattern' if not bad else '%d not' % len(bad)))
    return len(bad)


def teams():
    return [l.split(',')[0] for l in open(os.path.join(RM, 'sets', 'current', 'teams.csv')).read().splitlines()[1:]][:32]


def in_game():
    """2: each Current team at home, the opening face off's frame"""
    os.makedirs(OUT, exist_ok=True)
    fails = 0
    procs = []
    for i, t in enumerate(teams()):
        d = os.path.join(OUT, t)
        os.makedirs(d, exist_ok=True)
        ini = os.path.join(d, 'setup.ini')
        with open(ini, 'w') as f:
            f.write('play_mode=0\nplayers=1\nteam1=%d\nteam2=%d\nperiod_length=0\ngoalies=0\nuser_records=1\npenalties=2\nline_changes=2\n'
                    % (i, 16 if i != 16 else 1))
        cmd = [NHL94, '--rom', ROM, '--headless', '--frames', str(SHOTS[1]), '--input', PAD, '--rosters', os.path.join(RM, 'sets', 'current'),
               '--setup-options', ini, '--sram', os.path.join(d, 'r.srm'), '--white-ice', '--full-logos', '--real-ice', '--ice-line',
               '--widescreen', '--shots', d, '--every', str(SHOTS[2])]
        procs.append((t, d, subprocess.Popen(cmd, cwd=d, env=dict(os.environ, NHL94_SHOTS_FROM=str(SHOTS[0])),
                                             stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)))
        if len([p for p in procs if p[2].poll() is None]) >= (os.cpu_count() or 4):
            procs[-1][2].wait()
    for t, d, p in procs:
        p.wait()
        line = np.asarray(Image.open(os.path.join(RM, 'sets', 'current', 'art', 'ice', 'line', t + '.png')).convert('RGBA'))
        per = period([px > 0 for px in line[line.shape[0] // 2, :, 3]], line.shape[1] // 2)
        lc = np.array(line[1, 0, :3], int)                         # (the line's red: its edge row)
        best = None
        for fr in range(SHOTS[0], SHOTS[1] + 1, SHOTS[2]):
            f = os.path.join(d, 'f%06d.ppm' % fr)
            if not os.path.exists(f):
                continue
            a = np.asarray(Image.open(f).convert('RGB')).astype(int)
            red = (np.abs(a - lc).sum(-1) < 30)
            rows = [y for y in range(4, a.shape[0] - 4) if red[y].sum() > 150]
            if rows and (best is None or red[rows[0]].sum() > best[0]):
                best = (red[rows[0]].sum(), a, red, rows)
        if best is None:
            print('    %s: the line not in view' % t)
            fails += 1
            continue
        _, a, red, rows = best
        y0, y1 = rows[0], rows[-1]
        msg = []
        yel = (np.abs(a - YELLOW).sum(-1) < 30)
        for x in range(a.shape[1]):                                 # (the kickplate: yellow above and below, none of the line)
            if yel[y0 - 2, x] and yel[y1 + 2, x] and red[y0:y1 + 1, x].any():
                msg.append('over the yellow at x %d' % x)
                break
        ym = (y0 + y1) // 2
        on = red[ym]
        xs = np.flatnonzero(red[y0])                                # (its ends: its edge row)
        if per < line.shape[1] and len(xs):
            seq = on[xs[0]:xs[-1] + 1]
            bad = [i for i in range(len(seq) - per) if seq[i] != seq[i + per]]
            if len(bad) > len(seq) // 4:                             # (sprites and the logo over it break it here and there)
                msg.append('the pattern not even (%d of %d)' % (len(bad), len(seq)))
        if msg:
            fails += 1
            print('    %s: %s' % (t, ', '.join(msg)))
    print('  %s %d teams in the game: %s' % ('ok  ' if not fails else 'FAIL', len(procs), 'the line even from boards to boards, off the yellow' if not fails else '%d failed' % fails))
    return fails


def main():
    for p in (NHL94, ROM):
        if not os.path.exists(p):
            sys.exit('missing %s' % p)
    fails = pictures() + in_game()
    print('redlinetest: %s' % ('ok' if not fails else 'FAIL'))
    return 1 if fails else 0


if __name__ == '__main__':
    sys.exit(main())
