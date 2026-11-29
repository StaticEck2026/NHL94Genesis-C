#!/usr/bin/env python3
"""The Game page's "In-game music timing" (native/pcsong.c): a headless run with a goal, a penalty and the whistles of the
full_game_30s script, with the PC crowd bed's NHL 95 PC cues as the organ, once at each timing, checked from the PCSONG_LOG and
SEGACD_LOG traces:
  Genesis: each of the cartridge's in-game songs (ChooseSong's moments) is not heard and the PC's cue of its SongIndex plays at
           its frame, and no other cue plays;
  NHL 95 PC: the same songs are not heard, and the cues are the PC's moments' (with --base BIN, a build without the row, whose
           cues are the PC's moments', the same cues at the same frames);
  the game's frame hashes are the same in every run.
The sound's loudness (dB) is printed for 4 s from each moment of both timings.

    tools/music_timing_check.py [--bin build/nhl94] [--base OLD_BIN] [--out DIR] [--all-sounds]

--all-sounds runs both timings with the Sound limit row's all sounds (native/sfxall.c, whose copy of the driver keeps the
songs not heard quiet as the game's chip does).

Needs the ROM ($NHL94_ROM) and build/NHL95.iso. Exit 1 on a difference."""
import argparse, math, os, re, struct, subprocess, sys

EXTRA = []

def run(binary, out, tag, extra):
    wav, hashes = os.path.join(out, tag + '.wav'), os.path.join(out, tag + '.hashes')
    env = dict(os.environ, HOLDTEST='pen:700,goal:1500', HOLDPEN='30', PCSONG_LOG='1', SEGACD_LOG='1')
    p = subprocess.run([binary, '--rom', os.environ['NHL94_ROM'], '--headless', '--input', 'tools/oracle/scripts/full_game_30s.txt',
                        '--frames', '12000', '--wav', wav, '--hashes', hashes, '--pc-crowd', '--segacd-music'] + EXTRA + extra,
                       env=env, capture_output=True, text=True)
    open(os.path.join(out, tag + '.log'), 'w').write(p.stderr)
    return wav, open(hashes).read(), p.stderr

def trace(log):
    cues = [(int(f), int(c)) for f, c in re.findall(r'pcsong: frame (\d+) cue (\d+) \(', log)]
    moments = [(int(f), int(i)) for f, i in re.findall(r"pcsong: frame (\d+) the cartridge's song \d+ \(SongIndex (\d+)\)", log)]
    unheard = [int(f) for f in re.findall(r'segacd: frame (\d+) song [0-9A-F]+ not heard', log)]
    return cues, moments, unheard

def samples(path):
    b = open(path, 'rb').read()
    n = (len(b) - 44) // 2
    return struct.unpack('<%dh' % n, b[44:44 + 2 * n])

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--bin', default='build/nhl94')
    ap.add_argument('--base')
    ap.add_argument('--out', default='out/music_timing')
    ap.add_argument('--all-sounds', action='store_true')
    a = ap.parse_args()
    if a.all_sounds: EXTRA.append('--all-sounds')
    os.makedirs(a.out, exist_ok=True)
    gw, gh, glog = run(a.bin, a.out, 'genesis', [])
    pw, ph, plog = run(a.bin, a.out, 'pc', ['--music-timing-pc'])
    bad = 0
    def fail(s):
        nonlocal bad
        bad += 1
        print(s)
    gc, gm, gu = trace(glog)
    pc, _, pu = trace(plog)
    if gh != ph: fail('the frame hashes differ between the timings')
    if not gm: fail('Genesis: no in-game song')
    if [f for f, _ in gm] != gu: fail('Genesis: the songs not heard %s are not the in-game songs %s' % (gu, [f for f, _ in gm]))
    for f, i in gm:
        if not any(cf == f and (c == i or (i < 6 and 6 <= c <= 8)) for cf, c in gc): fail('Genesis: frame %d SongIndex %d: no PC cue %d' % (f, i, i))
    extra = [x for x in gc if x[0] not in [f for f, _ in gm]]
    if extra: fail('Genesis: cues not at a cartridge moment: %s' % extra)
    if pu != gu: fail('NHL 95 PC: the songs not heard %s are not the in-game songs %s' % (pu, gu))
    print('Genesis:   %d in-game songs, each the PC cue of its SongIndex at its frame: %s' % (len(gm), gc))
    print('NHL 95 PC: the same %d songs not heard; the PC moments\' cues: %s' % (len(pu), pc))
    if a.base:
        bw, bh, blog = run(a.base, a.out, 'base', [])
        bc, _, _ = trace(blog)
        if bh != gh: fail('the base build\'s frame hashes differ')
        if bc != pc: fail('NHL 95 PC: cues %s, the base build\'s (the PC\'s moments) %s' % (pc, bc))
        else: print('NHL 95 PC: the cues are the base build\'s PC moments\' exactly')
    gs, ps = samples(gw), samples(pw)
    def db(x, f0, f1):
        d = x[f0 * 1600:f1 * 1600]
        return 10 * math.log10(sum(v * v for v in d) / max(1, len(d)) + 1e-9)
    for name, cl, x in (('Genesis', gc, gs), ('NHL 95 PC', pc, ps)):
        for f, c in cl:
            print('%s cue %d at frame %d, dB a second from 1 s before: %s' % (name, c, f, ' '.join('%.1f' % db(x, k, k + 60) for k in range(f - 60, f + 240, 60))))
    print('music_timing_check: %d differences' % bad)
    return 1 if bad else 0

if __name__ == '__main__':
    sys.exit(main())
