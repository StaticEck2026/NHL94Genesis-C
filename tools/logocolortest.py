#!/usr/bin/env python3
"""Full-colour logos and the Realistic centre ice (native/logocolor.c), from the outside: make logocolortest.

The same game (tools/oracle/scripts/full_game_30s.txt, mods/rosters-modern's 2025-26 set, Edmonton at the New York Rangers) runs
headless three times: as the cartridge draws it, with every sprite left out (NHL94_SHOT_SPRITELESS: which pixels are sprites),
and with --full-logos --real-ice. What the options changed must be:

  1. on the setup screen, no more than the two teams' crests (two patches of a crest's size at most): never a centre ice
     (the Avalanche's over the setup screen, #290);
  2. in the game, one patch at most, no bigger than a centre ice (the Avalanche's in the rink's corners, #290);
  3. never a sprite's pixel: the players stay in front of the centre ice (it was drawn over them, #290); with NHL 95 PC's skaters
     too (--pc-sprites) when its disc is found beside build/nhl94 (two more runs; else that part is skipped);
  4. while the rink fades in, no brighter against the rink than when it is up (it stayed at full brightness on a dark rink, #290);
  5. not a box of black (a fade's tint made the ice look like a line: the ice under the picture came out black, #290);
  6. every frame from the setup screen to the opening faceoff (two more runs, each frame kept, deleted after): the pictures as
     bright against the game's own logo and centre ice as in the frames round them. A glitch is often 1 to 3 frames, so the
     shots every 4 frames above can miss it (Abdul); the logos went black for 2 to 4 frames as the setup screen and the
     matchups came up, following the rink's fade instead of their own (#290).
"""
import os
import shutil
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
EXE = '.exe' if os.name == 'nt' else ''
NHL94 = os.path.join(ROOT, 'build', 'nhl94' + EXE)
ROM = os.path.join(ROOT, 'NHL 94 (UE) [!].gen')
SET = os.path.join(ROOT, 'mods', 'rosters-modern', 'sets', 'current')
SCRIPT = os.path.join(ROOT, 'tools', 'oracle', 'scripts', 'full_game_30s.txt')
OUT = os.path.join(ROOT, 'out', 'logocolortest')
SETUP = range(1240, 1324, 4)          # the setup screen (Start at 1320)
GAME = range(2440, 2900, 4)           # the rink fading in, the opening faceoff, play
LAST = 2900
EVERY = range(1236, 2520)             # each frame: the setup screen, the scouting report, the matchups, the rink fading in, the faceoff


def run(name, extra, env=None, log=None, last=LAST, every=4):
    d = os.path.join(OUT, name)
    os.makedirs(d, exist_ok=True)
    with open(os.path.join(OUT, name + '.ini'), 'w') as f:      # (the setup screen's: Edmonton at the Rangers, 2025-26's numbers)
        f.write('play_mode=0\nplayers=1\nteam1=16\nteam2=10\nperiod_length=0\ngoalies=0\nuser_records=1\npenalties=2\nline_changes=2\n')
    r = subprocess.run([NHL94, '--rom', ROM, '--headless', '--frames', str(last), '--input', SCRIPT, '--rosters', SET,
                        '--setup-options', os.path.join(OUT, name + '.ini'), '--sram', os.path.join(OUT, name + '.srm'),
                        '--shots', d, '--every', str(every)] + extra, cwd=OUT, env=dict(os.environ, **(env or {})),
                       stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
    if r.returncode:
        sys.exit('nhl94 failed (%d):\n%s' % (r.returncode, r.stderr[-2000:]))
    if log is not None:
        log.append(r.stderr)
    return d


def ppm(path):
    with open(path, 'rb') as f:
        d = f.read()
    parts = d.split(b'\n', 3)
    w, h = map(int, parts[1].split())
    px = parts[3]
    return w, h, [tuple(px[i:i + 3]) for i in range(0, w * h * 3, 3)]


def lum(c):
    return (c[0] * 299 + c[1] * 587 + c[2] * 114) // 1000


def patches(w, h, at):
    """the changed pixels' patches: pixels 8 apart or nearer are one patch -> their boxes (x0, y0, x1, y1)"""
    boxes = []
    for i in sorted(at):
        x, y = i % w, i // w
        for b in boxes:
            if b[0] - 8 <= x <= b[2] + 8 and b[1] - 8 <= y <= b[3] + 8:
                b[0], b[1], b[2], b[3] = min(b[0], x), min(b[1], y), max(b[2], x), max(b[3], y)
                break
        else:
            boxes.append([x, y, x, y])
    merged = True
    while merged:                                             # (boxes that grew into each other)
        merged = False
        for a in range(len(boxes)):
            for b in range(a + 1, len(boxes)):
                A, B = boxes[a], boxes[b]
                if A[0] - 8 <= B[2] and B[0] - 8 <= A[2] and A[1] - 8 <= B[3] and B[1] - 8 <= A[3]:
                    A[0], A[1], A[2], A[3] = min(A[0], B[0]), min(A[1], B[1]), max(A[2], B[2]), max(A[3], B[3])
                    del boxes[b]
                    merged = True
                    break
            if merged:
                break
    return boxes


def main():
    for p in (NHL94, ROM, SET, SCRIPT):
        if not os.path.exists(p):
            sys.exit('missing %s' % p)
    os.makedirs(OUT, exist_ok=True)
    plain = run('plain', [])
    bare = run('bare', [], {'NHL94_SHOT_SPRITELESS': '1'})
    full = run('full', ['--full-logos', '--real-ice'])
    fails = 0

    def check(ok, what):
        nonlocal fails
        print('  %s %s' % ('ok  ' if ok else 'FAIL', what))
        fails += not ok

    def frame(d, f):
        return ppm(os.path.join(d, 'f%06d.ppm' % f))

    worst = (0, None)
    for f in SETUP:
        w, h, a = frame(plain, f)
        _, _, b = frame(full, f)
        boxes = patches(w, h, [i for i in range(w * h) if a[i] != b[i]])
        big = [x for x in boxes if x[2] - x[0] >= 56 or x[3] - x[1] >= 56]
        if len(boxes) > 2 or big:
            worst = max(worst, (len(boxes) + len(big), (f, boxes)), key=lambda t: t[0])
    check(not worst[1], 'the setup screen: the two crests and nothing else%s' % (' (frame %d: %s)' % worst[1] if worst[1] else ''))

    steady, painted_frames, bad_patch, on_sprite, bright, black = None, 0, None, None, None, None
    shown = []
    for f in GAME:
        w, h, a = frame(plain, f)
        _, _, s = frame(bare, f)
        _, _, b = frame(full, f)
        at = [i for i in range(w * h) if a[i] != b[i]]
        if not at:
            continue
        painted_frames += 1
        boxes = patches(w, h, at)
        if not bad_patch and (len(boxes) > 1 or any(x[2] - x[0] >= 136 or x[3] - x[1] >= 136 for x in boxes)):
            bad_patch = (f, boxes)
        sprite = [i for i in at if a[i] != s[i]]                # (a pixel the plain picture has a sprite at)
        if not on_sprite and sprite:
            on_sprite = (f, len(sprite), (sprite[0] % w, sprite[0] // w))
        rest = [lum(a[i]) for i in range(w * h) if a[i] == b[i] and a[i] == s[i]]
        if not rest:
            continue
        ice, logo = sum(rest) / len(rest), sum(lum(b[i]) for i in at) / len(at)
        shown.append((f, ice, logo))
        dark = sum(1 for i in at if lum(b[i]) < 20)
        if not black and ice > 60 and dark * 4 > len(at):
            black = (f, dark, len(at))
    if shown:
        steady = max(shown, key=lambda t: t[1])               # (the rink at its brightest: up, no fade)
        ratio = steady[2] / steady[1] if steady[1] else 1
        for f, ice, logo in shown:
            if ice < steady[1] * 0.8 and logo > ice * ratio * 1.3 + 8:
                bright = (f, round(ice), round(logo), round(ice * ratio))
                break
    check(painted_frames > 0, 'the centre ice is painted in the game (%d frames of %d)' % (painted_frames, len(GAME)))
    check(not bad_patch, 'in the game: one patch, no bigger than the centre ice%s' % (' (frame %d: %s)' % bad_patch if bad_patch else ''))
    check(not on_sprite, 'never over a sprite%s' % (' (frame %d: %d pixels, the first at %s)' % on_sprite if on_sprite else ''))
    log = []
    pcplain = run('pcplain', ['--pc-sprites'], log=log)
    if 'PC sprites: NHL 95 PC sprites from' not in log[0]:
        print('  skip NHL 95 PC\'s skaters: no NHL 95 PC disc beside build/nhl94')
    else:
        pcfull = run('pcfull', ['--pc-sprites', '--full-logos', '--real-ice'])
        on_pc = None
        for f in GAME:
            w, h, a = frame(pcplain, f)
            _, _, b = frame(pcfull, f)
            _, _, s = frame(bare, f)
            hit = [i for i in range(w * h) if a[i] != b[i] and a[i] != s[i]]   # (what the picture shows in front of the rink: the PC's skaters, the cartridge's sprites they left)
            if hit:
                on_pc = (f, len(hit), (hit[0] % w, hit[0] // w))
                break
        check(not on_pc, "never over NHL 95 PC's skaters%s" % (' (frame %d: %d pixels, the first at %s)' % on_pc if on_pc else ''))
    check(not bright, 'while the rink fades in, no brighter than the rink%s'
          % (' (frame %d: the rink %d, the picture %d where %d)' % bright if bright else ''))
    check(not black, 'never a box of black%s' % (' (frame %d: %d of %d pixels)' % black if black else ''))

    each_plain = run('each-plain', [], last=EVERY[-1] + 5, every=1)
    each_full = run('each-full', ['--full-logos', '--real-ice'], last=EVERY[-1] + 5, every=1)

    def against(f):                                       # (the pictures' brightness against the game's own at their pixels)
        w, h, a = frame(each_plain, f)
        _, _, b = frame(each_full, f)
        at = [i for i in range(w * h) if a[i] != b[i]]
        own = sum(lum(a[i]) for i in at)
        return (len(at), sum(lum(b[i]) for i in at) / own if own else None, own / len(at) if at else 0)
    R = {f: against(f) for f in range(EVERY[0] - 4, EVERY[-1] + 5)}
    glitch = None
    for f in EVERY:
        n, r, own = R[f]
        if n < 100 or r is None or own < 20:              # (a picture's few pixels, or a screen faded near black)
            continue
        rs = sorted(R[g][1] for g in (f - 4, f - 3, f + 3, f + 4) if R[g][0] >= 100 and R[g][1] is not None and R[g][2] >= 20)
        if len(rs) >= 3 and abs(r - rs[len(rs) // 2]) > 0.4 * rs[len(rs) // 2]:
            glitch = (f, r, rs[len(rs) // 2])
            break
    check(not glitch, 'each frame from the setup screen to the faceoff: the pictures as bright as the game\'s own round them%s'
          % (' (frame %d: %.2f of the game\'s, around it %.2f)' % glitch if glitch else ''))
    for d in (each_plain, each_full):                     # (a frame each: 1,300 pictures a run)
        shutil.rmtree(d, ignore_errors=True)
    print('logocolortest: %s' % ('ok' if not fails else '%d failed' % fails))
    return 1 if fails else 0


if __name__ == '__main__':
    sys.exit(main())
