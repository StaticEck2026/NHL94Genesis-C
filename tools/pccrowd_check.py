#!/usr/bin/env python3
"""NHL 95 PC's crowd (native/pccrowd.c) against its code: a headless run with a goal, a penalty (the whistle, the box) and the
hits of the cs1 script, its PCCROWD_LOG trace checked frame by frame with this file's own copy of 95 PC's DecayCrowdLevel
(615A2), Crowd_Noise (594CD) and the crowd moments' amounts (FallDown, AddPenalty2, Goal ...), and its sound written as a wav.
With --base BIN (a build without it) the same run's PC crowd bed is written too, and the crowd's loudness (the run less the
same run without the PC crowd, in dB) is printed around the goal, a big hit and the stoppage, before and after.

    tools/pccrowd_check.py [--bin build/nhl94] [--base OLD_BIN] [--out DIR]

Needs the ROM ($NHL94_ROM) and build/NHL95.iso. Exit 1 on a difference."""
import argparse, math, os, re, struct, subprocess, sys

def decay(l):
    """DecayCrowdLevel: the level after one game frame; None when it went below 0 (then 0, or now and then 0-1Fh)"""
    if l > 0x2BC: l -= 2
    elif l > 0x15E: l -= 3
    l -= 1
    return None if l < 0 else l

def voices(s):
    """Crowd_Noise's volumes of voice 8 and voice 7 for crowdsmooth s (the Sound Blaster's)"""
    v = 0 if s < 0x200 else (s - 0x200) // 10 if s < 0x390 else ((s - 0x390) >> 2) + 0x28
    st = min(0x7F, max(0x0A, s // 12 + 0x0A))
    return min(v, 0x7F), st

def up(l, add, cap): return min(l + add, cap) if l <= cap else l

def expect(ev, arg, l):
    """the level after a crowd moment (95 PC's amounts; None: not checked)"""
    return {3: lambda: up(l, 0x1F4, 0x3E8), 4: lambda: l + 0x64, 6: lambda: up(l, 300, 1000), 7: lambda: up(l, 500, 1200),
            8: lambda: (min(max(l + 0x320, 0x708), 0x7D0) if arg == 0 else max(l, 0x320)), 9: lambda: up(l, 1200, 1500),
            10: lambda: up(l, 200, 1000), 12: lambda: up(l, 100, 1000), 13: lambda: up(l, 0x96, 0x4B0), 14: lambda: up(l, 400, 800),
            15: lambda: l + 0x64, 16: lambda: min(l, 0x190), 19: lambda: up(l, 0x1F4, 0x3E8)}.get(ev, lambda: None)()

def run(binary, out, tag, extra, env):
    wav = os.path.join(out, tag + '.wav')
    e = dict(os.environ, **env)
    p = subprocess.run([binary, '--rom', os.environ['NHL94_ROM'], '--headless', '--input', 'tools/oracle/scripts/full_game_30s.txt',
                        '--frames', '6000', '--wav', wav] + extra, env=e, capture_output=True, text=True)
    return wav, p.stderr

def samples(path):
    b = open(path, 'rb').read()
    n = (len(b) - 44) // 2
    return struct.unpack('<%dh' % n, b[44:44 + 2 * n])

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--bin', default='build/nhl94')
    ap.add_argument('--base')
    ap.add_argument('--out', default='out/pccrowd')
    a = ap.parse_args()
    os.makedirs(a.out, exist_ok=True)
    env = {'HOLDTEST': 'pen:700,goal:1500,away', 'HOLDPEN': '30', 'PCCROWD_LOG': '1', 'PCSONG_LOG': '1'}
    wav, log = run(a.bin, a.out, 'after', ['--pc-crowd', '--pc-crowd-react'], env)
    open(os.path.join(a.out, 'after.log'), 'w').write(log)
    bad = 0
    level = None
    ticks = events = 0
    moments = {}
    cheer = 0
    for line in log.splitlines():
        if re.match(r'pccrowd: frame \d+ sfx 7Dh', line):
            cheer += 500                                  # (sfx 7Dh: 95 PC's cheer, Crowdlevel +500)
            continue
        m = re.match(r'pccrowd: frame (\d+) n (\d+) clock -?\d+ level (\d+) smooth (\d+) v8 (\d+) v7 (\d+)$', line)
        if m:
            f, n, l, s, v8, v7 = map(int, m.groups())
            if level is not None:
                want = level
                for _ in range(n):
                    want = decay(want) if want is not None else None
                if want is None:
                    if l > 0x1F: bad += 1; print('frame %d: the level %d below 0 should be 0-1Fh' % (f, l))
                elif want != l: bad += 1; print('frame %d: level %d, DecayCrowdLevel gives %d' % (f, l, want))
            if (v8, v7) != voices(s): bad += 1; print('frame %d: voices %d %d, Crowd_Noise gives %s for %d' % (f, v8, v7, voices(s), s))
            level = l
            ticks += 1
            continue
        m = re.match(r'pccrowd: frame (\d+) event (\d+) \((\d+)\) level (-?\d+) -> (-?\d+)', line)
        if m:
            f, ev, arg, b, l = map(int, m.groups())
            want = expect(ev, arg, b)
            if want is not None: want += cheer
            elif cheer: want = b + cheer
            cheer = 0
            if level is not None and b != level: bad += 1; print('frame %d: event %d from %d, the level was %d' % (f, ev, b, level))
            if want is not None and want != l: bad += 1; print('frame %d: event %d: %d -> %d, 95 PC: %d' % (f, ev, b, l, want))
            moments.setdefault(ev, f)
            level = l
            events += 1
    print('pccrowd_check: %d frames, %d crowd moments checked against 95 PC\'s code, %d differences' % (ticks, events, bad))
    if a.base:
        plain, _ = run(a.base, a.out, 'plain', [], env)
        before, _ = run(a.base, a.out, 'before', ['--pc-crowd'], env)
        pl, be, af = samples(plain), samples(before), samples(wav)
        def db(x, f0, f1):
            d = [x[i] - pl[i] for i in range(f0 * 1600, min(f1 * 1600, len(pl), len(x)))]
            return 10 * math.log10(sum(v * v for v in d) / max(1, len(d)) + 1e-9)
        for name, ev in (('the goal (away)', 8), ('a big hit (a fall)', 3), ('the stoppage (penalty)', 14)):
            f = moments.get(ev)
            if f is None: continue
            print('%s at frame %d: the PC crowd in dB (before / after), each 10 frames' % (name, f))
            print('  ' + ' '.join('%5.1f/%5.1f' % (db(be, k, k + 10), db(af, k, k + 10)) for k in range(f - 10, f + 170, 10)))
    return 1 if bad else 0

if __name__ == '__main__':
    sys.exit(main())
