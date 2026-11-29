#!/usr/bin/env python3
"""NHL 95 PC's sound effects (native/pcsfx.c, the Game page's "Sound effects" row) against its code: headless runs with the row
on, their PCSFX_LOG trace checked line by line with this file's own copy of 95 PC's choices (puckglue, puckstick, puckbody,
puckgoalie, checkgoal, wallcollb, wallcoll, newcheck, doshot, dopass, Stop4Pen, updatepentime_ut_chk, assfaceoffpl), each
cartridge effect the row plays in place of checked to be kept from the chips (and the others to be heard), and the programs
read from the disc image's PCFF001.PAT and .TIM printed (rate, transpose, priority). The run's sound is written as a wav and,
with --base BIN (a build without the row), the loudness of the effects (the run less the cartridge's, in dB) is printed.

    tools/pcsfx_check.py [--bin build/nhl94] [--base OLD_BIN] [--out DIR]

Needs the ROM ($NHL94_ROM) and build/NHL95.iso. Exit 1 on a difference."""
import argparse, math, os, re, struct, subprocess, sys

PCS = ['PUCKGET', 'STDEF', 'PUCKBODY', 'GOALIE', 'POST', 'GLASS', 'PUCKWALL', 'PLAYERWALL', 'IMPACT', 'CHECK', 'SHOT', 'WHIFF',
       'PASS', 'WHISTLE', 'BOXDOOR', 'BREAKAWAY', 'PUCKAIR', 'FACEOFF', 'RECORD', 'REPLAY', 'START']
FM = {0x90, 0x96, 0xAB, 0x92, 0x94, 0xA8, 0xA9, 0xB4}

def pcv(v): return int(v * 17 / 16)                       # (mods/pccoord.h cart_pc_speed, NTSC: C's division truncates)

def s16(v): v &= 0xFFFF; return v - 0x10000 if v & 0x8000 else v

def expect(site, cart, a, b, c, lastimpact):
    """95 PC's sound for a site: a set of the sounds it may be (its randomd0 draws) and whether the cartridge's is replaced"""
    n = PCS[site]
    if n == 'PUCKGET': return ({0x9B}, True) if cart == 7 else ({None}, False)
    if n == 'STDEF': return {0x99}, True
    if n == 'PUCKBODY':
        z, xv, yv = s16(a), pcv(s16(b)), pcv(s16(c))
        snd = 0xA3 if z <= 8 else (0xA2 if xv * xv + yv * yv > 0x895440 and z > 0xC else 0xA3)
        return ({None} if a >> 16 & 1 else {snd}), True
    if n == 'GOALIE': return {0x9D if abs(pcv(s16(a))) > 0xBB8 else 0xA3}, True
    if n == 'POST': return {0xAC}, True
    if n == 'GLASS': return {0xAE}, True
    if n == 'PUCKWALL':
        v = pcv(s16(a))
        if v > -0x400: return {None}, True
        t = max(0, s16(v >> 10) + 4)
        if (b & 0xFFFF) <= 0xA: return ({[0xAD, 0x7B, 0x95][t % 3]} if c else {None}), True
        return {0xAF, 0xA5, 0xA7}, True
    if n == 'PLAYERWALL': return ({0xB1} if c == 1 or (pcv(s16(a)) <= -0x1000 and s16(b) >= 0xA) else {None}), True
    if n == 'CHECK': return ({0x93, 0xB0, 0xB2} if a and lastimpact > 0x20 else {0xB0, 0xB2}), True
    if n == 'SHOT': return {0x9A if s16(3 - ((a & 0xFFFF) >> 4)) > 0 else 0xAA}, True
    if n == 'WHIFF': return {0x99}, True
    if n == 'PASS': return {0x99 if a >= 6 else 0x98}, True
    if n == 'WHISTLE': return {0xA4}, True
    if n == 'BOXDOOR': return {0x97}, True
    if n in ('BREAKAWAY', 'PUCKAIR'): return {None}, True
    if n == 'FACEOFF': return {0x9E + (c != 0)}, False
    return None, None

def run(binary, out, tag, extra, env, script, frames):
    wav = os.path.join(out, tag + '.wav')
    p = subprocess.run([binary, '--rom', os.environ['NHL94_ROM'], '--headless', '--input', script, '--frames', str(frames), '--wav', wav]
                       + extra, env=dict(os.environ, **env), capture_output=True, text=True)
    return wav, p.stderr

def check(log):
    bad = 0
    lastimpact = 0
    takes = {}
    seen = {}
    pend = None
    for line in log.splitlines():
        m = re.match(r'pcsfx: frame (\d+) site (\d+) cart (-?\d+) \((-?\d+) (-?\d+) (-?\d+)\) pc ([0-9A-F]+)( take)?$', line)
        if m:
            f, site, cart, a, b, c = map(int, m.groups()[:6])
            pc = int(m.group(7), 16) or None
            take = bool(m.group(8))
            want, wtake = expect(site, cart, a, b, c, lastimpact)
            name = PCS[site]
            if name == 'IMPACT': lastimpact = a
            seen[name] = seen.get(name, 0) + 1
            if want is not None and pc not in want:
                bad += 1; print('frame %d: %s cart %d (%d %d %d): sound %s, 95 PC\'s %s' % (f, name, cart, a, b, c, pc and hex(pc), sorted(x and hex(x) for x in want)))
            if wtake is not None and take != wtake:
                bad += 1; print('frame %d: %s: the cartridge\'s %s, 95 PC\'s %s' % (f, name, 'replaced' if take else 'kept', 'replaced' if wtake else 'kept'))
            if take and cart != -1: pend = (cart, take, f)
            continue
        m = re.match(r'pcsfx: frame (\d+) replay frame \d+ sfx [0-9A-F]+h cart (-?\d+)( muted)?$', line)
        if m:
            pend = (int(m.group(2)), True, int(m.group(1))) if m.group(3) else None
            continue
        m = re.match(r'pcsfx: frame (\d+) cart ([0-9A-F]+)h( muted)?$', line)
        if m:
            f, cid, muted = int(m.group(1)), int(m.group(2), 16), bool(m.group(3))
            if pend is not None and pend[2] != f: pend = None   # (a site's choice is for its own game frame: pcsfx_tick)
            want = pend is not None and (pend[0] == -2 or pend[0] == cid)
            if want: pend = None
            if muted != want:
                bad += 1; print('frame %d: the cartridge\'s %Xh %s, its site says %s' % (f, cid, 'muted' if muted else 'heard', 'muted' if want else 'heard'))
            takes[cid] = takes.get(cid, 0) + muted
            continue
        m = re.match(r'pcsfx: frame (\d+) sfx ([0-9A-F]+)h', line)
        if m and int(m.group(2), 16) in FM:
            bad += 1; print('frame %s: an FM program %sh played' % (m.group(1), m.group(2)))
    return bad, seen, takes

def iso_programs(iso):
    """PCFF001.PAT / .TIM / .DIG read from the disc image (ISO 9660): program -> (rate, transpose, priority, length)"""
    f = open(iso, 'rb')
    def sec(n, c=1): f.seek(n * 2048); return f.read(2048 * c)
    files = {}
    def walk(rec):
        ext, ln = struct.unpack('<I', rec[2:6])[0], struct.unpack('<I', rec[10:14])[0]
        d, i = sec(ext, (ln + 2047) // 2048), 0
        while i < ln:
            l = d[i]
            if l == 0: i = (i // 2048 + 1) * 2048; continue
            r = d[i:i + l]; name = r[33:33 + r[32]].decode('latin1').split(';')[0]
            if name not in ('\0', '\1'):
                if r[25] & 2: walk(r)
                elif name.startswith('PCFF001'):
                    f.seek(struct.unpack('<I', r[2:6])[0] * 2048); files[name] = f.read(struct.unpack('<I', r[10:14])[0])
            i += l
    walk(sec(16)[156:190])
    pat, tim, dig = files['PCFF001.PAT'], files['PCFF001.TIM'], files['PCFF001.DIG']
    def items(d):
        c = d[4] | d[5] << 8
        return {d[6 + 4 * i:10 + 4 * i]: 6 + 8 * c + struct.unpack('<I', d[6 + 4 * c + 4 * i:10 + 4 * c + 4 * i])[0] for i in range(c)}
    ti, di = items(tim), items(dig)
    out = {}
    for p in range(256):
        r = pat[0x102 + 20 * pat[2 + p]:0x116 + 20 * pat[2 + p]]
        if len(r) < 20 or r[0] != 1: continue
        t = ti.get(bytes([0x80, 1, 0, r[1]]))
        if t is None or tim[t + 2:t + 6] not in di: continue
        out[p] = (tim[t + 0x12] | tim[t + 0x13] << 8, s16(r[7] | (0xFF00 if r[7] & 0x80 else 0)), r[0xC], struct.unpack('<I', tim[t + 0x14:t + 0x18])[0])
    return out

def samples(path):
    b = open(path, 'rb').read()
    n = (len(b) - 44) // 2
    return struct.unpack('<%dh' % n, b[44:44 + 2 * n])

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--bin', default='build/nhl94')
    ap.add_argument('--base')
    ap.add_argument('--out', default='out/pcsfx')
    a = ap.parse_args()
    os.makedirs(a.out, exist_ok=True)
    progs = iso_programs('build/NHL95.iso')
    print('the programs (PCFF001.PAT, bank 1):', ', '.join('%Xh %d Hz %+d prio %X' % (p, r, t, pr) for p, (r, t, pr, _) in sorted(progs.items())))
    script = 'tools/oracle/scripts/full_game_30s.txt'
    env = {'PCSFX_LOG': '1', 'HOLDTEST': 'pen:700,goal:1500,away', 'HOLDPEN': '30'}
    total = 0
    allseen = {}
    for tag, extra in (('cart', []), ('pcfaceoff', ['--rule', 'faceoffs=1', '--rule', 'referee_in_play=1'])):
        wav, log = run(a.bin, a.out, tag, ['--pc-sound-effects'] + extra, env, script, 6000)
        open(os.path.join(a.out, tag + '.log'), 'w').write(log)
        if 'NHL 95 PC\'s' not in log: print('%s: the row found no disc image' % tag); return 1
        bad, seen, takes = check(log)
        total += bad
        for k, v in seen.items(): allseen[k] = allseen.get(k, 0) + v
        print('%s: %d sites, %d differences; the cartridge\'s kept from the chips: %s' % (tag, sum(seen.values()), bad, ' '.join('%Xh x%d' % kv for kv in sorted(takes.items()) if kv[1])))
    print('sites seen:', ' '.join('%s %d' % kv for kv in sorted(allseen.items())))
    if a.base:
        _, log = run(a.bin, a.out, 'pc', ['--pc-sound-effects'], {'PCSFX_LOG': '1'}, script, 6000)
        cwav, _ = run(a.base, a.out, 'base', [], {}, script, 6000)
        x, y = samples(os.path.join(a.out, 'pc.wav')), samples(cwav)
        n = min(len(x), len(y))
        rms = lambda s: math.sqrt(sum(v * v for v in s) / max(1, len(s)))
        db = lambda s: 20 * math.log10(max(1.0, rms(s)) / 32768)
        per = {}
        for m in re.finditer(r'pcsfx: frame (\d+) sfx ([0-9A-F]+)h\n', log):   # (the quarter second after each: 48000 Hz stereo, 800 samples a frame)
            i = int(m.group(1)) * 1600
            per.setdefault(m.group(2), []).append((db(x[i:i + 24000]), db(y[i:i + 24000])))
        for k, v in sorted(per.items()):
            print('  %sh x%d: %.1f dB with it, %.1f dB the cartridge\'s there' % (k, len(v), sum(p[0] for p in v) / len(v), sum(p[1] for p in v) / len(v)))
        print('the whole run: %.1f dB with the PC effects, %.1f dB with the cartridge\'s' % (20 * math.log10(max(1, rms(x[:n])) / 32768), 20 * math.log10(max(1, rms(y[:n])) / 32768)))
    print('pcsfx_check: %s' % ('ok' if total == 0 else '%d differences' % total))
    return 1 if total else 0

if __name__ == '__main__':
    sys.exit(main())
