#!/usr/bin/env python3
"""Fades, frame by frame, with the host's pictures on (full-colour logos, the Realistic centre ice, NHL 95 PC's skaters when its
disc is beside build/nhl94): make fadetest.

Abdul (#297): with a modern roster set the logos flickered for a frame or a few as a fade in ended (the setup screen, the matchups,
the pregame), and the centre ice fell back to the game's 16-colour picture while the rink faded back from the pause menu. They
last a few frames, so this captures every frame of each fade, not one every few seconds.

A Utah at Anaheim game of the Current set (mods/rosters-modern), a pause and back. Every frame is cut into 8x8 blocks:
  1. no flicker: a picture never changes and then, within 6 frames, goes back to what it was before (the logos went dark for 4
     frames at the end of every fade in: pcspr.c's fade state took the fade's last frames for a fade down);
  2. back from the pause menu, each frame of the rink with the centre ice in it shows the full-colour picture, not the game's own
     (logocolor.c took the home team from the flags of play, which are clear until play goes on again).
"""
import os
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
EXE = '.exe' if os.name == 'nt' else ''
NHL94 = os.path.join(ROOT, 'build', 'nhl94' + EXE)
ROM = os.path.join(ROOT, 'NHL 94 (UE) [!].gen')
SET = os.path.join(ROOT, 'mods', 'rosters-modern', 'sets', 'current')
OUT = os.path.join(ROOT, 'out', 'fadetest')
# Start at the title, Start in the setup screen, Start+A+C past the matchups, Start past the intermission, a skate, the pause
# (Start) at 2900 and back (Start) at 3100
SCRIPT = '1200:START,1206:,1320:START,1326:,1800:START+A+C,1812:,2400:START,2406:,2600:UP+LEFT,2632:DOWN+LEFT,2654:,2900:START,2906:,3100:START,3106:,3200:UP,3260:\n'
WINDOWS = [(1200, 1300), (1330, 1420), (2380, 2620), (2880, 3200)]   # the setup screen's fade in, the matchups', the rink's, the pause
PAUSE = (3100, 3200)
LAST = 3200
BLOCK = 8


def run(name, extra, first, last=LAST):
    d = os.path.join(OUT, name)
    os.makedirs(d, exist_ok=True)
    for f in os.listdir(d):
        os.remove(os.path.join(d, f))
    with open(os.path.join(OUT, 'setup.ini'), 'w') as f:             # (Utah at Anaheim: the Current set's numbers)
        f.write('play_mode=0\nplayers=1\nteam1=0\nteam2=27\nperiod_length=0\ngoalies=0\nuser_records=1\npenalties=2\nline_changes=2\n')
    with open(os.path.join(OUT, 'pad.txt'), 'w') as f:
        f.write(SCRIPT)
    r = subprocess.run([NHL94, '--rom', ROM, '--headless', '--frames', str(last), '--input', os.path.join(OUT, 'pad.txt'),
                        '--rosters', SET, '--setup-options', os.path.join(OUT, 'setup.ini'), '--sram', os.path.join(OUT, name + '.srm'),
                        '--shots', d, '--every', '1'] + extra, cwd=OUT, env=dict(os.environ, NHL94_SHOTS_FROM=str(first)),
                       stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
    if r.returncode:
        sys.exit('nhl94 failed (%d):\n%s' % (r.returncode, r.stderr[-2000:]))
    return d, r.stderr


def blocks(path):
    """the frame's 8x8 blocks (their bytes), its width"""
    with open(path, 'rb') as f:
        d = f.read()
    parts = d.split(b'\n', 3)
    w, h = map(int, parts[1].split())
    px = parts[3]
    out = []
    for by in range(0, h, BLOCK):
        for bx in range(0, w, BLOCK):
            out.append(b''.join(px[(y * w + bx) * 3:(y * w + bx + BLOCK) * 3] for y in range(by, min(by + BLOCK, h))))
    return w, out, sum(px[::97]) / max(1, len(px[::97]))


def changed(a, b):
    """the blocks that look different (a component 24 or more apart somewhere: not a fade's last small step)"""
    if len(a[1]) != len(b[1]):
        return None
    return [i for i in range(len(a[1])) if a[1][i] != b[1][i] and max(abs(x - y) for x, y in zip(a[1][i], b[1][i])) >= 24]


def main():
    for p in (NHL94, ROM, SET):
        if not os.path.exists(p):
            sys.exit('missing %s' % p)
    os.makedirs(OUT, exist_ok=True)
    extra = ['--full-logos', '--real-ice']
    probe = subprocess.run([NHL94, '--rom', ROM, '--headless', '--frames', '1', '--pc-sprites'], cwd=OUT,
                           stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
    if 'PC sprites: NHL 95 PC sprites from' in probe.stderr:
        extra.append('--pc-sprites')
    else:
        print("  (no NHL 95 PC disc beside build/nhl94: without NHL 95 PC's skaters)")
    fails = 0

    def check(ok, what):
        nonlocal fails
        print('  %s %s' % ('ok  ' if ok else 'FAIL', what))
        fails += not ok

    flicker = None
    for lo, hi in WINDOWS:                                      # (a run a window: its frames only, every one)
        full, _ = run('full', extra, lo, hi)
        fr = {f: blocks(os.path.join(full, 'f%06d.ppm' % f)) for f in range(lo, hi + 1)}
        for f in range(lo + 1, hi - 1):
            first = changed(fr[f - 1], fr[f])
            if not first:
                continue
            for k in range(1, 7):                               # (back to the frame before within k frames: a flicker)
                if f + k > hi:
                    break
                back = changed(fr[f - 1], fr[f + k])
                if back is None:
                    break
                if set(first) - set(back) == set(first) and changed(fr[f + k - 1], fr[f + k]):
                    flicker = flicker or (f, k, len(first))
                    break
    check(not flicker, 'no picture flickers and comes back as a fade ends%s'
          % (' (frame %d: %d frames, %d blocks)' % flicker if flicker else ''))

    full, _ = run('full', extra, PAUSE[0], PAUSE[1])
    plain, _ = run('plain', [x for x in extra if x == '--pc-sprites'], PAUSE[0], PAUSE[1])
    fell = None
    for f in range(PAUSE[0], PAUSE[1] + 1):
        a = blocks(os.path.join(plain, 'f%06d.ppm' % f))
        b = blocks(os.path.join(full, 'f%06d.ppm' % f))
        if a[2] < 40 or len(a[1]) != len(b[1]):                 # (black, or another screen)
            continue
        if f > PAUSE[0] + 20 and a[1] == b[1]:                  # (the rink shows: so must the centre ice's picture)
            fell = fell or f
    check(not fell, "back from the pause menu, the centre ice stays in full colour%s"
          % (' (frame %d shows the game\'s own)' % fell if fell else ''))
    print('fadetest: %s' % ('ok' if not fails else '%d failed' % fails))
    return 1 if fails else 0


if __name__ == '__main__':
    sys.exit(main())
