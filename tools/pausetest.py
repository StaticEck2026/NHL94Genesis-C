#!/usr/bin/env python3
"""Pauses and their fades with every host overlay on, frame by frame: make pausetest.

Abdul (2026-11-30): things popped in or vanished as the picture faded: the NHL 92 score box turned back into the cartridge's for
a frame or more as the pause faded out, the old GOAL box showed when he paused, and in 16:9 the face off window and the line box
under it jumped back to their 4:3 places. The cause was one: the overlays took "the pause flag is set" (sfpz) for "the pause screen
is up", but the flag is set as the fade out starts, with the rink still on the screen for its 26 frames. Every overlay now goes by
one test (pcspr.c pclayers_rink, src/view.h view_shift); this checks it from the outside.

Then the end of a period (a 30 second game, the cartridge's own pad script): the game counts the period (gsp) and fades the rink to
black on the fades-only interrupt (forceblack), where the 16:9 windows (the referee's) had gone back to their 4:3 places too, and the
men in the box with them.

A game of the Current set with the overlays on (NHL 95 PC's skaters, board, clock, popups; the NHL 92 score box; the bench floor;
white ice; full-colour logos; the Realistic centre ice; the anthems; the PC between-play pause; the 16:9 picture), paused right
after the anthem with the face off window up, and again later in play. Each frame of each fade:

  the cartridge fades every colour component by the same levels (cramfade), so in a fade down each component of each pixel is the
  one before the fade less the same amount (0 at most), and in a fade up each is the one after it held to the same level. A pixel
  that does not follow is an overlay that stayed lit, went away, or let the game's own box show; a window that moved shows the same.
"""
import os
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
EXE = '.exe' if os.name == 'nt' else ''
NHL94 = os.path.join(ROOT, 'build', 'nhl94' + EXE)
ROM = os.path.join(ROOT, 'NHL 94 (UE) [!].gen')
SET = os.path.join(ROOT, 'mods', 'rosters-modern', 'sets', 'current')
OUT = os.path.join(ROOT, 'out', 'pausetest')
BASE = os.path.join(ROOT, 'tools', 'oracle', 'scripts', 'full_game_30s.txt')
PAUSES = [(3510, 150), (4300, 120)]           # (console frame of Start, frames paused): after the anthem with the face off window up; in play
SHOTS = [(3490, 3740), (4280, 4500)]          # the frames looked at (each fade out and back)
OVERLAYS = ['--pc-sprites', '--pc-board', '--pc-clock', '--pc-score-92', '--pc-popups', '--pc-bench-floor', '--white-ice',
            '--full-logos', '--real-ice', '--pc-anthems', '--widescreen', '--rule', 'rules.hold_play=1']
TOL = 50                                      # (a component this far from the fade's: not the fade's)
MIN_PX = 30                                   # (more pixels than this in one frame: something popped)


def script():
    """full_game_30s's pad with the pauses put in (its presses round them taken out, so the pause menu sees none)"""
    src = [l for l in open(BASE).read().splitlines() if not l.startswith('#')]
    ev = [(int(e.split(':')[0]), e.split(':')[1]) for e in ','.join(src).split(',') if e]
    out = [(f, b) for f, b in ev if not any(a - 60 <= f <= a + n + 10 for a, n in PAUSES)]
    for a, n in PAUSES:
        out += [(a, 'START'), (a + 6, ''), (a + n, 'START'), (a + n + 6, '')]
    return ','.join('%d:%s' % fb for fb in sorted(out)) + '\n'


def ppm(path):
    with open(path, 'rb') as f:
        d = f.read()
    parts = d.split(b'\n', 3)
    w, h = map(int, parts[1].split())
    px = parts[3]
    return w, h, px


def lum(fr):
    return sum(fr[2][::31]) / max(1, len(fr[2][::31]))


def odd_pixels(ref, fr, down, level):
    """pixels of fr not following a fade from (down) / to (not down) ref by level (one per component: cramfade steps red, green and
    blue in turn): count, box"""
    w, h, a = ref
    b = fr[2]
    n, box = 0, [w, h, -1, -1]
    for i in range(0, w * h * 3, 3):
        bad = False
        for k in range(3):
            r, c = a[i + k], b[i + k]
            want = max(0, r - level[k]) if down else min(r, level[k])
            if abs(c - want) > TOL:
                bad = True
                break
        if bad:
            n += 1
            x, y = (i // 3) % w, (i // 3) // w
            box = [min(box[0], x), min(box[1], y), max(box[2], x), max(box[3], y)]
    return n, box


def paused(d, f):
    """the game was paused (sfpz) at shot f (NHL94_SHOTS_STATE)"""
    try:
        return open(os.path.join(d, 'f%06d.txt' % f)).read().split()[1] == '1'
    except (OSError, IndexError):
        return False


def median(v):
    v = sorted(v)
    return v[len(v) // 2] if v else 0


def fade_level(ref, fr, down):
    """the fade's level this frame, each component: down, the median drop of those bright before; up, the brightest reached"""
    a, b = ref[2], fr[2]
    out = []
    for k in range(3):
        if down:
            out.append(median([a[i] - b[i] for i in range(k, len(a), 21) if a[i] > 130]))
        else:
            v = sorted(b[i] for i in range(k, len(a), 21) if a[i] - b[i] > 20)
            out.append(v[int(len(v) * 0.9)] if v else 255)
    return out


def period_end():
    """the first period's end (full_game_30s as it is, 30 second periods): from the frame the period is counted in, each frame of the fade
    to black follows it (a fade down)"""
    lo, hi = 6000, 6700
    d = os.path.join(OUT, 'period')
    os.makedirs(d, exist_ok=True)
    for f in os.listdir(d):
        os.remove(os.path.join(d, f))
    r = subprocess.run([NHL94, '--rom', ROM, '--headless', '--frames', str(hi), '--input', BASE, '--rosters', SET,
                        '--sram', os.path.join(OUT, 'pe.srm'), '--shots', d, '--every', '1'] + OVERLAYS, cwd=OUT,
                       env=dict(os.environ, NHL94_SHOTS_FROM=str(lo), NHL94_SHOTS_STATE='1'), stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
    if r.returncode:
        sys.exit('nhl94 failed (%d):\n%s' % (r.returncode, r.stderr[-2000:]))
    gsp = []
    for f in range(lo, hi + 1):
        try:
            gsp.append(open(os.path.join(d, 'f%06d.txt' % f)).read().split()[-1])
        except (OSError, IndexError):
            gsp.append('')
    k = next((i for i in range(1, len(gsp)) if gsp[i] != gsp[i - 1] and gsp[i - 1] == '0'), None)
    if k is None:
        print('  FAIL period end: not reached by frame %d' % hi)
        return 1
    ref = ppm(os.path.join(d, 'f%06d.ppm' % (lo + k)))          # (the first frame counted: the game's last sprite pass is in it)
    bad, n_fr = [], 0
    for i in range(k + 1, len(gsp)):
        fr = ppm(os.path.join(d, 'f%06d.ppm' % (lo + i)))
        if lum(fr) < 1:
            break
        n_fr += 1
        n, box = odd_pixels(ref, fr, True, fade_level(ref, fr, True))
        if n > MIN_PX:
            bad.append((lo + i, n, box))
    for b in bad[:6]:
        print('    frame %d (fade down): %d pixels off the fade, x %d-%d y %d-%d' % (b[0], b[1], b[2][0], b[2][2], b[2][1], b[2][3]))
    ok = n_fr > 0 and not bad
    print('  %s period end, frames %d-%d: %s' % ('ok  ' if ok else 'FAIL', lo + k, lo + k + n_fr - 1,
                                                'every pixel follows the fade' if not bad else '%d frames with something off' % len(bad)))
    return 0 if ok else 1


def main():
    for p in (NHL94, ROM):
        if not os.path.exists(p):
            sys.exit('missing %s' % p)
    os.makedirs(OUT, exist_ok=True)
    with open(os.path.join(OUT, 'pad.txt'), 'w') as f:
        f.write(script())
    with open(os.path.join(OUT, 'setup.ini'), 'w') as f:             # (Buffalo at the Rangers: the Current set's numbers)
        f.write('play_mode=0\nplayers=1\nteam1=2\nteam2=16\nperiod_length=0\ngoalies=0\nuser_records=1\npenalties=2\nline_changes=2\n')
    fails = 0
    for lo, hi in SHOTS:
        d = os.path.join(OUT, '%d' % lo)
        os.makedirs(d, exist_ok=True)
        for f in os.listdir(d):
            os.remove(os.path.join(d, f))
        r = subprocess.run([NHL94, '--rom', ROM, '--headless', '--frames', str(hi), '--input', os.path.join(OUT, 'pad.txt'),
                            '--rosters', SET, '--setup-options', os.path.join(OUT, 'setup.ini'), '--sram', os.path.join(OUT, 'p.srm'),
                            '--shots', d, '--every', '1'] + OVERLAYS, cwd=OUT, env=dict(os.environ, NHL94_SHOTS_FROM=str(lo), NHL94_SHOTS_STATE='1'),
                           stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
        if r.returncode:
            sys.exit('nhl94 failed (%d):\n%s' % (r.returncode, r.stderr[-2000:]))
        frames = [ppm(os.path.join(d, 'f%06d.ppm' % f)) for f in range(lo, hi + 1)]
        L = [lum(fr) for fr in frames]
        bad, fades, i = [], 0, 1
        while i < len(frames):
            if abs(L[i] - L[i - 1]) < 2:
                i += 1
                continue
            down, j = L[i] < L[i - 1], i
            while j < len(frames) and abs(L[j] - L[j - 1]) >= 2 and (L[j] < L[j - 1]) == down:
                j += 1
            ref = frames[i - 1] if down else frames[j] if j < len(frames) else None
            at, first = lo + i, i                                  # (the rink's fades: out as Start is pressed, back in after the second
            rink = [a for a, p in PAUSES if ((a <= at <= a + 40) if down else (a + p <= at <= a + p + 60))]   #  Start; not the pause screen's)
            if down and rink:                                      # (from the first frame paused, the game still: a box can flip
                first = next((k for k in range(rink[0] - lo, i) if paused(d, lo + k)), i)   #  before the colours start to go down, #329's)
                ref = frames[first]
                first += 1
            if ref is not None and rink and lum(ref) > 60:
                fades += 1
                for k in range(first, j):
                    n, box = odd_pixels(ref, frames[k], down, fade_level(ref, frames[k], down))
                    if n > MIN_PX:
                        bad.append((lo + k, 'down' if down else 'up', n, box))
            i = j
        for b in bad[:6]:
            print('    frame %d (fade %s): %d pixels off the fade, x %d-%d y %d-%d' % (b[0], b[1], b[2], b[3][0], b[3][2], b[3][1], b[3][3]))
        ok = fades > 0 and not bad
        print('  %s frames %d-%d: %d fades, %s' % ('ok  ' if ok else 'FAIL', lo, hi, fades,
                                                   'every pixel follows them' if not bad else '%d frames with something off' % len(bad)))
        fails += not ok
    fails += period_end()
    print('pausetest: %s' % ('ok' if not fails else '%d failed' % fails))
    return 1 if fails else 0


if __name__ == '__main__':
    sys.exit(main())
