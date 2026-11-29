#!/usr/bin/env python3
"""The new voice clips (native/voiceclips.c, the Game page's "New voice clips"), from the outside: make voicetest.

No retail file and no audio of any game: everything is made up in out/voicetest (k reads the real folder of new clips when it is here). A clips.csv with tiny generated sines (each
role at its own rate), a made-up XBRUCE2.VIV and XRBARR2.VIV (rink clips and 47 FB speech clips of plain tones) and the made-up
Sega CD disc of tools/scouttest.py. nhl94 runs headless with --voice-clips, --voice-log and the announcer's and the disc's logs,
on the 2025-26 Opening Night roster set (mods/rosters-modern/sets/opening). Then:

  a. the loader keeps the good rows and refuses each bad one (wrong rate, stereo, 8 bit, cut short, longer than 40 s, a path
     with .., a missing file, a stray quote, a line too long, a text the text player would take as a control) with its reason;
  b. a goal: the scorer's team says its new TEA clip when clips.csv has it, the retail clip of the team it plays as when it has
     not, and nothing when the bank has neither; a fight's penalty says "for fighting" after its minutes;
  c. the highlight line: the retail host's fixed words around the new RNK / AWA / HOM clips, and nothing at all when a word is
     missing;
  d. the scouting report: a paragraph with a new clip waits that clip's length in game frames, and its words are the row's;
  e. the --wav capture with the voice is not silent and never at full scale;
  f. with the row off (no --voice-clips) the capture's PCM and the golden lines are those of the same run without the feature
     (--base BIN: a build without it, else this build), and with the row on the golden lines are the same as with it off.

a to f run twice, the made-up folder once in WAV and once in FLAC (a small FLAC writer here: no program needed), and the lines heard
(frame for frame, less the file names), the scouting waits and the captures must be the same. Then, FLAC only:

  g. the writer's FLACs (VERBATIM and FIXED order 2 subframes; ffmpeg's too when it is on the box) decode to their very sines;
  h. hostile files, each refused with its reason, the others kept: stereo, 8 bit, 24 bit, the wrong rate, no samples, over 40 s,
     cut short, a bad CRC, frames past the count, fLaC then junk, empty, not audio, over 4 MB, a path with .., a missing file;
     a WAV named .flac and a FLAC named .wav load (by their first bytes);
  i. a fuzz (seed 94): 200 single-byte changes of a good FLAC each load the same samples or are refused, no crash, no hang;
  j. a row's .flac not there tries .wav, and the reverse;
  k. the real folder (mods/voice-clips, when it is here): --voice-verify against its pcm_sha256.csv exits 0, the longest
     scouting clip's decode time, and a clip of each kind the headless runs reach said in a game.

    tools/voicetest.py [--base OLD_BIN]
"""
import argparse
import csv
import hashlib
import math
import os
import re
import shutil
import struct
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import scouttest  # noqa: E402  (its made-up disc)

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
EXE = '.exe' if os.name == 'nt' else ''
NHL94 = os.environ.get('NHL94_BIN') or os.path.join(ROOT, 'build', 'nhl94' + EXE)
ROM = os.path.join(ROOT, 'NHL 94 (UE) [!].gen')
TOP = os.path.join(ROOT, 'out', 'voicetest')
SET = os.path.join(ROOT, 'mods', 'rosters-modern', 'sets', 'opening')
COLS = ['clip', 'role', 'kind', 'set', 'team', 'slot', 'number', 'player', 'text said', 'length in seconds', 'game file', 'master file']
RETAIL_ART = ["ANA", "BOS", "BUF", "CGY", "CHI", "DAL", "DET", "EDM", "FLA", "HFD", "LA", "MTL", "NJ", "NYI",
         "NYR", "OTT", "PHI", "PIT", "QUE", "SJ", "STL", "TB", "TOR", "VAN", "WSH", "WPG", "ASE", "ASW"]
SCOUT_S = 3.0                                  # the new scouting clips' length (the made-up disc's are 2 s)



def crc8(data):
    c = 0
    for b in data:
        c ^= b
        for _ in range(8):
            c = ((c << 1) ^ 0x07) & 0xFF if c & 0x80 else (c << 1) & 0xFF
    return c

_T16 = []
for i in range(256):
    c = i << 8
    for _ in range(8):
        c = ((c << 1) ^ 0x8005) & 0xFFFF if c & 0x8000 else (c << 1) & 0xFFFF
    _T16.append(c)

def crc16(data):
    c = 0
    for b in data:
        c = ((c << 8) & 0xFFFF) ^ _T16[(c >> 8) ^ b]
    return c

class Bits:
    def __init__(self):
        self.out, self.acc, self.n = bytearray(), 0, 0
    def put(self, v, n):
        self.acc = (self.acc << n) | (v & ((1 << n) - 1))
        self.n += n
        while self.n >= 8:
            self.n -= 8
            self.out.append((self.acc >> self.n) & 0xFF)
        self.acc &= (1 << self.n) - 1
    def unary(self, q):
        while q >= 32:
            self.put(0, 32); q -= 32
        self.put(1, q + 1)
    def align(self):
        if self.n:
            self.put(0, 8 - self.n)

def utf8num(v):
    if v < 0x80: return bytes([v])
    s = []
    while True:
        s.insert(0, 0x80 | (v & 0x3F)); v >>= 6
        if v < (0x40 >> len(s)): break
    return bytes([((0xFF00 >> (len(s) + 1)) & 0xFF) | v] + s)

def flac_bytes(chans, rate, bits, mode='verbatim', total=None, block=4096):
    """FLAC of chans (a list of per-channel sample lists): STREAMINFO (total samples, MD5 zero), one frame per block, each
    subframe VERBATIM or FIXED order 2 with one Rice partition; CRC-8 of each header, CRC-16 of each frame"""
    n = len(chans[0])
    nch = len(chans)
    si = Bits()
    si.put(block, 16); si.put(block, 16); si.put(0, 24); si.put(0, 24)
    si.put(rate, 20); si.put(nch - 1, 3); si.put(bits - 1, 5); si.put(n if total is None else total, 36)
    si.put(0, 64); si.put(0, 64)
    out = bytearray(b'fLaC') + bytes([0x80]) + struct.pack('>I', 34)[1:] + si.out
    for fi, at in enumerate(range(0, n, block)):
        bs = min(block, n - at)
        h = bytearray(b'\xFF\xF8') + bytes([0x70, ((nch - 1) << 4) | 0]) + utf8num(fi) + struct.pack('>H', bs - 1)
        h.append(crc8(h))
        b = Bits()
        for ch in chans:
            x = ch[at:at + bs]
            if mode == 'fixed2' and bs > 2:
                b.put(0, 1); b.put(0b001010, 6); b.put(0, 1)
                b.put(x[0], bits); b.put(x[1], bits)
                res = [x[i] - 2 * x[i - 1] + x[i - 2] for i in range(2, bs)]
                u = [(e << 1) if e >= 0 else ((-e) << 1) - 1 for e in res]
                mean = sum(u) / len(u) if u else 0
                k = max(0, min(14, int(math.log2(mean)) if mean >= 1 else 0))
                b.put(0, 2); b.put(0, 4); b.put(k, 4)        # (Rice, partition order 0, its parameter)
                for v in u:
                    b.unary(v >> k)
                    if k: b.put(v, k)
            else:
                b.put(0, 1); b.put(0b000001, 6); b.put(0, 1)
                for v in x:
                    b.put(v, bits)
        b.align()
        fr = h + b.out
        out += fr + struct.pack('>H', crc16(fr))
    return bytes(out)


def tone(rate, seconds, channels=1, bits=16, freq=440.0):
    """a sine, per channel: 16 bit at 8000, else 8 bit (unsigned in a WAV) or 24 bit"""
    n = int(rate * seconds)
    if bits == 16:
        x = [int(8000 * math.sin(2 * math.pi * freq * i / rate)) for i in range(n)]
    elif bits == 8:
        x = [int(60 * math.sin(2 * math.pi * freq * i / rate)) for i in range(n)]
    else:
        x = [int(2000000 * math.sin(2 * math.pi * freq * i / rate)) for i in range(n)]
    return [x] * channels


def wav_bytes(chans, rate, bits):
    n, ch = len(chans[0]), len(chans)
    if bits == 16:
        data = b''.join(struct.pack('<' + 'h' * ch, *[c[i] for c in chans]) for i in range(n))
    elif bits == 8:
        data = bytes(128 + c[i] for i in range(n) for c in chans)
    else:
        data = b''.join(struct.pack('<i', c[i])[:3] for i in range(n) for c in chans)
    hdr = b'RIFF' + struct.pack('<I', 36 + len(data)) + b'WAVEfmt ' + struct.pack('<IHHIIHH', 16, 1, ch, rate,
                                                                                 rate * ch * bits // 8, ch * bits // 8, bits)
    return hdr + b'data' + struct.pack('<I', len(data)) + data


FLAC_MODE = 'verbatim'                          # (the writer's mode for the made-up folder: verbatim, fixed2)


def clip(d, name, fmt, rate, seconds, channels=1, bits=16, cut=False, freq=440.0):
    """a made-up clip d/name.fmt; its name in the folder (g/name.fmt). cut: the file cut at half"""
    chans = tone(rate, seconds, channels, bits, freq)
    b = wav_bytes(chans, rate, bits) if fmt == 'wav' else flac_bytes(chans, rate, bits, FLAC_MODE)
    with open(os.path.join(d, name + '.' + fmt), 'wb') as f:
        f.write(b[:len(b) // 2] if cut else b)
    return 'g/%s.%s' % (name, fmt)


def csv_field(s):
    return '"%s"' % s.replace('"', '""') if any(c in s for c in ',"') else s


def teams_of(path):
    rows = [l.rstrip('\n').split(',') for l in open(path, encoding='utf-8') if l.strip() and not l.startswith('#')]
    head = rows[0]
    return [dict(zip(head, r)) for r in rows[1:]]


def make_clips(d, with_teams=True, with_players=True, fmt='wav'):
    """the folder: good rows for every team of the set (TEA, FRM, RNK, AWA, HOM, scouting welcome, write-up and every player),
    then the bad ones. with_teams False: only the rows of all sets (every team falls back to the retail clips)"""
    g = os.path.join(d, 'g')
    os.makedirs(g, exist_ok=True)
    rows, bad = [], []
    RINK = clip(g, 'rink', fmt, 11025, 0.9, freq=660)
    HOST = clip(g, 'host', fmt, 11025, 0.8, freq=550)
    SCOUT = clip(g, 'scout', fmt, 16276, SCOUT_S, freq=330)

    def row(clip, role, kind, sett, team, file, text='Words.', number='', slot='', player=''):
        rows.append([clip, role, kind, sett, team, slot, number, player, text, '1.00', file, ''])
    row('FIGHTING.PEN', 'rink-announcer', 'PEN', 'all sets', '', RINK, 'for fighting.')
    row('INSTIGAT.PEN', 'rink-announcer', 'PEN', 'all sets', '', RINK, 'for instigating.')
    row('4MIN.COR', 'rink-announcer', 'COR', 'all sets', '', RINK, 'Four minutes.')
    teams = teams_of(os.path.join(SET, 'teams.csv'))
    players = teams_of(os.path.join(SET, 'players.csv')) + teams_of(os.path.join(SET, 'goalies.csv'))
    if with_teams:
        for t in teams:
            a = t['team']
            sett = '2026 Olympics' if len(a) == 3 and a in ('CAN', 'USA', 'SWE', 'FIN', 'CZE', 'SUI', 'GER', 'SVK', 'LAT', 'DEN', 'ITA', 'FRA') else 'modern sets'
            row(a + '.TEA', 'rink-announcer', 'TEA', sett, a, RINK, t['city'] + '.')
            row(a + '.FRM', 'rink-announcer', 'FRM', sett, a, RINK, 'from ' + t['city'] + ',')
            row(a + '.RNK', 'highlights-host', 'RNK', sett, a, HOST, t['arena'] + ',')
            row(a + '.AWA', 'highlights-host', 'AWA', sett, a, HOST, t['city'] + ',')
            row(a + '.HOM', 'highlights-host', 'HOM', sett, a, HOST, t['city'] + '.')
            sset = '2026 Olympics' if sett == '2026 Olympics' else '2025-26 Opening Night'
            row('NOW/%s.PCM' % a, 'scouting-host', 'welcome', 'modern sets' if sett == 'modern sets' else sett, a, SCOUT,
                'Welcome to %s, the made-up welcome of %s.' % (t['arena'], a))
            row('OPE/%sT.PCM' % a, 'scouting-host', 'team', sset, a, SCOUT, 'The made-up write-up of team %s.' % a)
        seen = set()
        for i, p in enumerate(players if with_players else []):
            key = (p.get('team'), p.get('name'))
            if not p.get('team') or not p.get('name') or key in seen:
                continue
            seen.add(key)
            sset = '2026 Olympics' if p['team'] in ('CAN', 'USA', 'SWE', 'FIN', 'CZE', 'SUI', 'GER', 'SVK', 'LAT', 'DEN', 'ITA', 'FRA') else '2025-26 Opening Night'
            # (a player's clip is found by his name: the number and slot columns are wrong on purpose, and FLA's names are spelt
            #  longer than the roster's, as the clips spell the names the cartridge cuts down)
            name = p['name'] + p['name'][-1] if p['team'] == 'FLA' else p['name']
            row('OPE/%s%d.PCM' % (p['team'], i), 'scouting-host', 'player', sset, p['team'], SCOUT,
                'The made-up write-up of %s of %s.' % (name, p['team']), number='0', slot='G', player=name)
        row('OPE/FLADECOY.PCM', 'scouting-host', 'player', '2025-26 Opening Night', 'FLA', SCOUT,
            'No such player.', number='0', slot='C', player='Nobody Atall')
    # the bad rows: each refused, with its reason
    rate = clip(g, 'rate', fmt, 22050, 0.5)
    stereo = clip(g, 'stereo', fmt, 11025, 0.5, channels=2)
    eight = clip(g, 'eight', fmt, 11025, 0.5, bits=8)
    cut = clip(g, 'cut', fmt, 11025, 0.5, cut=True)
    long_ = clip(g, 'long', fmt, 11025, 41.0)
    cutwhy = 'cut short' if fmt == 'wav' else 'unreadable'
    bad = [['BAD1.TEA', 'rink-announcer', 'TEA', 'all sets', '', '', '', '', 'x', '1', rate, '', 'the wrong rate'],
           ['BAD2.TEA', 'rink-announcer', 'TEA', 'all sets', '', '', '', '', 'x', '1', stereo, '', 'not mono'],
           ['BAD3.TEA', 'rink-announcer', 'TEA', 'all sets', '', '', '', '', 'x', '1', eight, '', 'not 16 bit'],
           ['BAD4.TEA', 'rink-announcer', 'TEA', 'all sets', '', '', '', '', 'x', '1', cut, '', cutwhy],
           ['BAD5.TEA', 'rink-announcer', 'TEA', 'all sets', '', '', '', '', 'x', '1', long_, '', 'longer than 40 s'],
           ['BAD6.TEA', 'rink-announcer', 'TEA', 'all sets', '', '', '', '', 'x', '1', 'g/../' + RINK, '', 'a path outside the folder'],
           ['BAD7.TEA', 'rink-announcer', 'TEA', 'all sets', '', '', '', '', 'x', '1', 'g/none.' + fmt, '', 'no file'],
           ['OPE/BAD8.PCM', 'scouting-host', 'team', 'all sets', 'BAD', '', '', '', 'Hit ^ now.', '1', SCOUT, '', 'control'],
           ['OPE/BAD9.PCM', 'scouting-host', 'team', 'all sets', 'BAD', '', '', '', 'Yes! Now.', '1', SCOUT, '', 'control']]
    with open(os.path.join(d, 'clips.csv'), 'w', encoding='utf-8', newline='') as f:
        f.write(','.join(COLS) + '\n')
        for r in rows:
            f.write(','.join(csv_field(x) for x in r) + '\n')
        for r in bad:
            f.write(','.join(csv_field(x) for x in r[:12]) + '\n')
        f.write('BADQ.TEA,rink-announcer,TEA,all sets,,,,,x"y,1,%s,\n' % RINK)                  # (a stray quote)
        f.write('BADL.TEA,rink-announcer,TEA,all sets,,,,,%s,1,%s,\n' % ('x' * 5000, RINK))   # (a line too long)
    return len(rows), [r[12] for r in bad] + ['a bad line', 'too long']


def viv(path, rink, speech):
    """a made-up bank: C0 FB, the count, then a 24-bit offset, a 24-bit size and the name of each clip; rink clips are 4-bit
    deltas (any bytes), speech clips 47 FB with no byte pairs (a 5 byte header, then the bytes as they are)"""
    clips = [(n.encode(), bytes([0x9A, 0x56]) * 2756) for n in rink]      # (deltas +3 +2 -2 -3: a quiet tone, no drift)
    for n in speech:
        body = bytes([1, 2, 3, 0xFD, 0xFE, 0xFF]) * 1838                     # (deltas summing to 0; $80 the escape, never in it)
        clips.append((n.encode(), b'\x47\xFB\0\0\0' + struct.pack('>I', len(body) + 5)[1:] + b'\x80\0' + b'\0' * 5 + body))
    head = 6 + sum(7 + len(n) for n, _ in clips)
    d, at = bytearray(b'\xC0\xFB\0\0' + struct.pack('>H', len(clips))), head
    for n, c in clips:
        d += struct.pack('>I', at)[1:] + struct.pack('>I', len(c))[1:] + n + b'\0'
        at += len(c)
    for _, c in clips:
        d += c
    with open(path, 'wb') as f:
        f.write(d)


def bank(d, skip_team=None):
    rink = ['GOALNUM.COR', 'PAUSE.COR', 'ASSTNUM.COR', 'ANDNUM.COR', 'PENNUM.COR', 'PENSNUM.COR', '2MIN.COR', '5MIN.COR', 'MINUTES.COR',
            'AT.COR', '1MINUTE.COR', '1SECOND.COR', 'SECONDS.COR', 'PENSHOT.COR', 'ONELEFT.COR', '1STSTAR.COR', '2NDSTAR.COR',
            '3RDSTAR.COR', 'NUMBER.COR', 'HOOKING.PEN', 'ROUGHING.PEN']
    rink += ['%d.NUM' % i for i in range(100)] + ['%02d.NUM' % i for i in range(10)]
    speech = ['TAKEYNOW.BAR', 'HIGHLITE.BAR', 'OF.BAR', 'GAMEBTWN.BAR', 'AND.BAR']
    for a in RETAIL_ART:
        if a != skip_team:
            rink += [a + '.TEA', a + '.FRM']
            speech += [a + '.RNK', a + '.AWA', a + '.HOM']
    os.makedirs(d, exist_ok=True)
    viv(os.path.join(d, 'XBRUCE2.VIV'), sorted(set(rink)), [])
    viv(os.path.join(d, 'XRBARR2.VIV'), [], speech)
    return os.path.join(d, 'XBRUCE2.VIV')


def run_(binary, cwd, args, env=None, frames=3000, script=None):
    e = dict(os.environ, **(env or {}))
    cmd = [binary, '--rom', ROM, '--headless', '--frames', str(frames)] + args
    if script:
        with open(os.path.join(cwd, 'input.txt'), 'w') as f:
            f.write(script + '\n')
        cmd += ['--input', 'input.txt']
    r = subprocess.run(cmd, cwd=cwd, env=e, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True, timeout=900)
    if r.returncode:
        sys.exit('nhl94 failed (%d): %s\n%s' % (r.returncode, ' '.join(cmd), r.stderr[-3000:]))
    return r.stderr


def pcm(path):
    b = open(path, 'rb').read()
    return b[44:]


def heard(log, out):
    """a run's voice, announcer and disc lines as both formats must give them: no file names, no folder, no LOADED lines (and no
    REFUSED ones: a file cut short is "cut short" as a WAV, "unreadable" as a FLAC; (a) checks each reason)"""
    keep = []
    for l in log.splitlines():
        if l.startswith(('voice: frame', 'announcer:', 'segacd: frame')) and ' LOADED ' not in l and ' REFUSED ' not in l:
            keep.append(re.sub(r'\S*\.(?:wav|flac)\b', 'FILE', l.replace(out, 'OUT')))
    return keep


def suite(fmt, a, check):
    """checks a to f with the made-up folder in fmt; what both formats must give the same (the lines heard, the captures)"""
    OUT = os.path.join(TOP, fmt)
    os.makedirs(OUT)
    seen = []

    def run(*args, **kw):
        log = run_(*args, **kw)
        seen.append(heard(log, OUT))
        return log

    clips = os.path.join(OUT, 'clips')
    nclips, reasons = make_clips(clips, fmt=fmt)
    none = os.path.join(OUT, 'clips-none')
    make_clips(none, with_teams=False, fmt=fmt)
    noplayers = os.path.join(OUT, 'clips-noplayers')
    make_clips(noplayers, with_players=False, fmt=fmt)
    viv_all = bank(os.path.join(OUT, 'bank'))
    viv_less = {}
    rost = ['--rosters', SET]
    game = '1200:START,1206:,1320:START,1326:,1400:START,1406:'   # (the setup screens to the face off, as tools/scouttest.py's)
    common = rost + ['--voice-log']
    env = {'ANNOUNCER_LOG': '1', 'HOLDTEST': 'goal:300', 'VOICE_LOG': '1'}
    sink = ['--wav', os.path.join(OUT, 'sink.wav')]       # (the announcer's voice is mixed, and its clips played, only into a --wav)

    # (a) the loader
    log = run(NHL94, OUT, common + ['--voice-clips', clips], frames=60)
    got = re.search(r'New voice clips: .*clips \((\d+) clips', log)
    check(got and int(got.group(1)) == nclips, 'the loader keeps the %d good rows (%s)' % (nclips, got.group(1) if got else None))
    refused = re.findall(r'voice: frame -?\d+ REFUSED line \d+ ?([^:]*): (.*)', log)
    for why in reasons:
        check(any(why in r for _, r in refused), 'a bad row is refused: %s' % why)

    # (b) a goal, with the new clip, the retail one, none
    def goal(clipdir, vivpath, extra_env=None):
        e = dict(env, **(extra_env or {}))
        return run(NHL94, OUT, common + sink + ['--voice-clips', clipdir, '--announcer', vivpath, '--input', 'full.txt'], e, frames=4000)
    shutil.copy(os.path.join(ROOT, 'tools', 'oracle', 'scripts', 'full_game_30s.txt'), os.path.join(OUT, 'full.txt'))
    log = goal(clips, viv_all)
    said = re.findall(r'announcer: (\S+)(?: \(new voice clip\))?$', log, re.M)
    new = re.findall(r'voice: frame \d+ rink-announcer (\S+\.TEA) ', log)
    check(new, 'a goal: the scorer\'s team says its new clip (%s)' % (new[:1] or None))
    tea = new[0][:-4] if new else None
    log = goal(none, viv_all)
    retail = re.findall(r'voice: frame \d+ MISSING rink-announcer (\S+\.TEA) \(the retail (\S+)\)', log)
    played = [s for s in re.findall(r'announcer: (\S+\.tea)$', log, re.M)]
    check(retail and played and retail[0][1] == played[0], 'a team without one says the retail clip (%s)' % (retail[:1] or None))
    art = played[0][:-4].upper() if played else None
    if art:
        viv_less = bank(os.path.join(OUT, 'bank-less'), skip_team=art)
        log = goal(none, viv_less)
        check(re.search(r'announcer: %s\.tea \(not in the bank\)' % art, log, re.I) and not re.search(r'^announcer: %s\.tea$' % art, log, re.M | re.I),
              'no team clip anywhere: nothing said for the team (%s)' % art)
    log = run(NHL94, OUT, common + sink + ['--voice-clips', clips, '--announcer', viv_all, '--input', 'full.txt'],
              dict(env, HOLDTEST='pen:200', HOLDPEN=str(0x26)), frames=6000)
    lines = re.findall(r'^announcer: (\S+)', log, re.M)
    i = lines.index('FIGHTING.PEN') if 'FIGHTING.PEN' in lines else -1
    check(i > 0 and lines[i - 1] in ('2min.cor', '5min.cor'), 'a fight: "<minutes>, for fighting" (%s)' % lines[max(i - 1, 0):i + 1])

    # (c) the highlight line
    hl = {'ANNOUNCER_HLTEST': '11,30', 'ANNOUNCER_LOG': '1', 'VOICE_LOG': '1'}   # (team 11: a modern club, 30: another)
    log = run(NHL94, OUT, common + sink + ['--voice-clips', clips, '--announcer', viv_all], hl, frames=1000)
    seq = re.findall(r'announcer: [\d.]+ s plays (\S+)', log)
    ours = re.findall(r'voice: frame \d+ highlights-host (\S+) ', log)
    check(len(seq) == 8 and seq[0] == 'TAKEYNOW.BAR' and seq[1].endswith('.RNK') and seq[2] == 'HIGHLITE.BAR' and seq[3] == 'OF.BAR'
          and seq[4] == 'GAMEBTWN.BAR' and seq[5].endswith('.AWA') and seq[6] == 'AND.BAR' and seq[7].endswith('.HOM'),
          'the highlight line: the retail words around the new team clips (%s)' % ' '.join(seq))
    check(len(ours) == 3 and [x[-3:] for x in ours] == ['RNK', 'AWA', 'HOM'], 'and those are the new ones (%s)' % ' '.join(ours))
    log = run(NHL94, OUT, common + sink + ['--voice-clips', none, '--announcer', viv_all], hl, frames=1000)
    seq = re.findall(r'announcer: [\d.]+ s plays (\S+)', log)
    retail = re.findall(r'MISSING highlights-host \S+ \(the retail (\S+)\)', log)
    check(len(seq) == 8 and len(retail) == 3 and [seq[1], seq[5], seq[7]] == [r.upper() for r in retail],
          'a team without them: the retail host team clips (%s)' % ' '.join(retail))
    less = bank(os.path.join(OUT, 'bank-noof'))
    open(less, 'rb').close()
    # a bank without "of": nothing at all
    d = os.path.join(OUT, 'bank-noof')
    viv(os.path.join(d, 'XRBARR2.VIV'), [], ['TAKEYNOW.BAR', 'HIGHLITE.BAR', 'GAMEBTWN.BAR', 'AND.BAR'] + [x + y for x in RETAIL_ART for y in ('.RNK', '.AWA', '.HOM')])
    log = run(NHL94, OUT, common + sink + ['--voice-clips', clips, '--announcer', less], hl, frames=1000)
    seq = re.findall(r'announcer: [\d.]+ s plays (\S+)', log)
    check(not seq and 'MISSING highlights-host of.bar' in log, 'a word missing: no highlight line at all (%s)' % ' '.join(seq))

    # (d) the scouting report on the made-up disc
    disc = os.path.join(OUT, 'disc')
    os.makedirs(disc)
    scouttest.make_disc(os.path.join(disc, 'scout.iso'))
    e = {'SEGACD_LOG': '1', 'VOICE_LOG': '1'}
    log = run(NHL94, disc, common + ['--voice-clips', clips, '--segacd-voice', '1', '--sram', 'scout.srm'], e, frames=2600,
              script='1200:START,1206:,1320:START,1326:')
    ev = [(int(m.group(1)), int(m.group(2), 16)) for m in re.finditer(r'segacd: frame (\d+) paragraph ([0-9A-F]+)', log)]
    new = [(int(m.group(1)), m.group(2)) for m in re.finditer(r'voice: frame (\d+) scouting-host (\S+\.PCM) ', log)]
    texts = re.findall(r'voice: frame \d+ scouting-host text (.*)', log)
    frames = int((int(16276 * SCOUT_S) * 60 + 16275) // 16276)
    check(len(new) >= 3, 'the report says new clips (%d: %s)' % (len(new), ' '.join(c for _, c in new[:4])))
    voiced = [f for f, n in ev if n != 0x1D]
    gaps = []
    for f, c in new:
        nxt = [v for v in voiced if v > f]
        if nxt:
            gaps.append(nxt[0] - f)
    check(gaps and all(frames <= g <= frames + 60 for g in gaps[:3]),
          'a new clip\'s paragraph waits its length, %d frames: %s' % (frames, gaps[:3]))
    want = {}
    with open(os.path.join(clips, 'clips.csv'), encoding='utf-8', newline='') as f:
        for r in csv.reader(f):
            if len(r) >= 9 and r[1] == 'scouting-host':
                want[r[0]] = r[8]
    check(texts and len(texts) == len(new) and all(t == want.get(c) for t, (_, c) in zip(texts, new)),
          'its words are the row\'s (%s)' % (texts[:1] or None))

    # (d1) a modern set's player with no clip of his own: nothing said, no words, his matchup on screen two seconds (Abdul: not
    #      the disc's paragraph, which is about a 1993-94 player)
    log = run(NHL94, disc, common + ['--voice-clips', noplayers, '--segacd-voice', '1', '--sram', 'scout.srm'], e, frames=3600,
              script='1200:START,1206:,1320:START,1326:')
    quiet = [int(m.group(1)) for m in re.finditer(r'voice: frame (\d+) scouting-host paragraph [0-9A-F]+: no clip, nothing said', log)]
    ev = [(int(m.group(1)), int(m.group(2), 16)) for m in re.finditer(r'segacd: frame (\d+) paragraph ([0-9A-F]+)', log)]
    after = [min([f for f, n in ev if f > q and n != 0x1D] or [0]) - q for q in quiet]   # (the blank line after it does not wait)
    check(quiet and all(120 <= a <= 180 for a in after if a > 0),
          'a modern player with no clip: nothing said, two seconds on screen (%d paragraphs, waits %s)' % (len(quiet), after[:3]))

    # (d2) every matchup player of the set has his own clip, found by his name (FLA's spelt longer), and the clip of no player is
    #      no one's
    cov = subprocess.run([NHL94, '--rom', ROM, '--headless', '--frames', '2500', '--input', 'full.txt'] + common + ['--voice-clips', clips],
                         cwd=OUT, env=dict(os.environ, VOICE_COVERAGE='1'), stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, text=True).stdout
    lines = re.findall(r'voice coverage (2025-26 Opening Night|2026 Olympics) (\S+) (.+): (\S+)$', cov, re.M)
    names = {}
    with open(os.path.join(clips, 'clips.csv'), encoding='utf-8', newline='') as f:
        for r in csv.reader(f):
            if len(r) >= 8 and r[2] == 'player':
                names[r[0]] = r[7]
    none = [l for l in lines if l[3] == 'none']
    wrong = [l for l in lines if l[3] != 'none' and names.get(l[3]) not in (l[2], l[2] + l[2][-1])]
    fla = [l for l in lines if l[1] == 'FLA' and l[3] != 'none']
    check(lines and not none and not wrong, 'every matchup player says his own clip, by name (%d players, %d none, %d not his)'
          % (len(lines), len(none), len(wrong)))
    check(len(fla) == 6, "FLA's, spelt longer in the folder, are still his (%d of 6)" % len(fla))
    check(re.search(r'voice coverage orphan .* FLA OPE/FLADECOY.PCM', cov) and 'FLADECOY' not in ''.join(l[3] for l in lines),
          'a clip of no player on the team is no one\'s')

    # (e) the capture with the voice
    w = os.path.join(OUT, 'goal.wav')
    run(NHL94, OUT, common + ['--voice-clips', clips, '--announcer', viv_all, '--input', 'full.txt', '--wav', w], env, frames=4000)
    s = struct.unpack('<%dh' % ((os.path.getsize(w) - 44) // 2), open(w, 'rb').read()[44:44 + 2 * ((os.path.getsize(w) - 44) // 2)])
    peak = max(abs(x) for x in s) if s else 0
    seen.append(['capture %s' % hashlib.sha1(pcm(w)).hexdigest()])
    check(0 < peak < 32767, 'the capture with the voice is not silent and below full scale (peak %d)' % peak)

    # (f) off: as without the feature; on: the game's lines as off
    base = a.base or NHL94
    h = {}
    for tag, binary, extra in (('base', base, []), ('off', NHL94, []), ('on', NHL94, ['--voice-clips', clips, '--voice-log'])):
        w = os.path.join(OUT, 'f_%s.wav' % tag)
        g = os.path.join(OUT, 'f_%s.golden' % tag)
        run(binary, OUT, rost + extra + ['--announcer', viv_all, '--input', 'full.txt', '--wav', w, '--golden', g], env, frames=4000)
        h[tag] = (hashlib.sha1(pcm(w)).hexdigest(), hashlib.sha1(open(g, 'rb').read()).hexdigest())
    check(h['base'] == h['off'], 'row off: the capture and the golden lines are the build without it\'s (%s)' % ('same' if h['base'] == h['off'] else h))
    check(h['on'][1] == h['off'][1], 'row on: the golden lines (the game) are the same as off')
    check(h['on'][0] != h['off'][0], 'row on: the capture differs (the new voice is heard)')
    seen.append(['f %s %s' % (t, h[t]) for t in ('off', 'on')])
    return seen


def verify(folder, rows, timeout=600):
    """nhl94 --voice-verify on rows (file, rate, frames, sha256 of the samples) of the folder; its VOICE VERIFY lines"""
    vcsv = os.path.join(folder, 'verify.csv')
    with open(vcsv, 'w', newline='') as f:
        f.write('file,rate,frames,pcm sha256,wav bytes,flac bytes\n')
        for r in rows:
            f.write('%s,%d,%d,%s,0,0\n' % r)
    p = subprocess.run([NHL94, '--rom', ROM, '--headless', '--voice-clips', folder, '--voice-verify', vcsv], stdout=subprocess.PIPE,
                       stderr=subprocess.PIPE, text=True, timeout=timeout)
    return p.returncode, p.stdout


def samples_sha(chans):
    return hashlib.sha256(struct.pack('<%dh' % len(chans[0]), *chans[0])).hexdigest()


def one_row_csv(d, rows):
    """a clips.csv of rink-announcer rows (clip, file): each read when loaded, so each refusal shows there"""
    with open(os.path.join(d, 'clips.csv'), 'w', encoding='utf-8', newline='') as f:
        f.write(','.join(COLS) + '\n')
        for c, file in rows:
            f.write('%s,rink-announcer,TEA,all sets,,,,,x,1,%s,\n' % (c, file))


def refusals(log):
    return dict(re.findall(r'voice: frame -?\d+ REFUSED line \d+ (\S+): (.*)', log))


def flac_only(check):
    """what only FLAC has: the fixtures decode to their sines, hostile files, a fuzz, the fallback by name, the real folder"""
    out = os.path.join(TOP, 'flac-only')
    g = os.path.join(out, 'g')
    os.makedirs(g)
    global FLAC_MODE

    # (g) the fixtures: both writer modes (and ffmpeg's, when it is on the box) decode to the very sines they came from
    rows, ref = [], {}
    for mode in ('verbatim', 'fixed2'):
        FLAC_MODE = mode
        for rate, sec, freq in ((11025, 0.9, 660), (16276, SCOUT_S, 330), (11025, 2.37, 1234.5)):
            name = '%s_%d_%d' % (mode, rate, int(freq))
            clip(g, name, 'flac', rate, sec, freq=freq)
            ch = tone(rate, sec, freq=freq)
            ref[name] = ch
            rows.append(('g/%s.flac' % name, rate, len(ch[0]), samples_sha(ch)))
            clip(g, name, 'wav', rate, sec, freq=freq)
            rows.append(('g/%s.wav' % name, rate, len(ch[0]), samples_sha(ch)))
    FLAC_MODE = 'verbatim'
    ff = shutil.which('ffmpeg')
    if ff:
        bad = 0
        for name, ch in ref.items():
            dec = subprocess.run([ff, '-v', 'error', '-i', os.path.join(g, name + '.flac'), '-f', 's16le', '-'], stdout=subprocess.PIPE).stdout
            bad += dec != struct.pack('<%dh' % len(ch[0]), *ch[0])
            subprocess.run([ff, '-v', 'error', '-y', '-i', os.path.join(g, name + '.wav'), '-c:a', 'flac', '-compression_level', '12',
                            os.path.join(g, 'ff_' + name + '.flac')], check=True)
            rows.append(('g/ff_%s.flac' % name, int(name.split('_')[1]), len(ch[0]), samples_sha(ch)))
        check(not bad, 'ffmpeg decodes the test\'s FLACs to their sines (%d of %d differ)' % (bad, len(ref)))
    else:
        print('  skip ffmpeg is not on this box: its fixtures are not made (the test does not need it)')
    one_row_csv(out, [('GOOD.TEA', rows[0][0])])
    rc, so = verify(out, rows)
    mism = re.findall(r'VOICE VERIFY MISMATCH .*', so)
    check(rc == 0 and not mism, 'nhl94 decodes every fixture (%d: verbatim, fixed order 2%s, and the WAVs) to its sine (%s)'
          % (len(rows), ', ffmpeg' if ff else '', mism[:2] or 'all equal'))

    # (h) hostile files: each refused with its reason, the good rows kept, no crash
    h = os.path.join(out, 'hostile')
    hg = os.path.join(h, 'g')
    os.makedirs(hg)
    good = tone(11025, 0.5)
    big = tone(11025, 1.2)

    def put(name, b):
        with open(os.path.join(hg, name), 'wb') as f:
            f.write(b)
        return 'g/' + name
    ok = flac_bytes(good, 11025, 16)
    flip = bytearray(ok)
    flip[len(ok) // 2] ^= 0x10
    cases = [
        ('H01.TEA', put('stereo.flac', flac_bytes(tone(11025, 0.5, channels=2), 11025, 16)), 'not mono'),
        ('H02.TEA', put('eight.flac', flac_bytes(tone(11025, 0.5, bits=8), 11025, 8)), 'not 16 bit'),
        ('H03.TEA', put('t24.flac', flac_bytes(tone(11025, 0.5, bits=24), 11025, 24)), 'not 16 bit'),
        ('H04.TEA', put('rate.flac', flac_bytes(tone(22050, 0.5), 22050, 16)), 'the wrong rate'),
        ('H05.TEA', put('zero.flac', flac_bytes([[]], 11025, 16)), 'empty'),
        ('H06.TEA', put('over40.flac', flac_bytes(good, 11025, 16, total=11025 * 41)), 'longer than 40 s'),
        ('H07.TEA', put('trunc.flac', ok[:len(ok) * 2 // 3]), 'unreadable'),
        ('H08.TEA', put('crc.flac', bytes(flip)), 'unreadable'),
        ('H09.TEA', put('past.flac', flac_bytes(big, 11025, 16, total=len(big[0]) - 4096)), 'unreadable'),
        ('H10.TEA', put('junk.flac', b'fLaC' + bytes(range(256)) * 8), 'a bad FLAC header'),
        ('H11.TEA', put('empty.flac', b''), 'empty'),
        ('H12.TEA', put('notaudio.flac', b'MThd' + bytes(200)), 'not a FLAC or WAV file'),
        ('H13.TEA', put('huge.flac', ok + bytes(4 << 20)), 'bigger than 4 MB'),
        ('H14.TEA', 'g/../g/stereo.flac', 'a path outside the folder'),
        ('H15.TEA', 'g/missing.flac', 'no file'),
    ]
    accepted = [('A01.TEA', put('wav_named.flac', wav_bytes(good, 11025, 16))),     # (by content, not by name)
                ('A02.TEA', put('flac_named.wav', ok)),
                ('A03.TEA', put('good.flac', ok)),
                ('A04.TEA', put('fixed2.flac', flac_bytes(big, 11025, 16, 'fixed2')))]
    one_row_csv(h, [(c, f) for c, f, _ in cases] + accepted)
    log = run_(NHL94, h, ['--voice-clips', h, '--voice-log'], {'VOICE_LOG': '1'}, frames=30)
    got = refusals(log)
    for c, f, why in cases:
        check(got.get(c) == why, 'hostile %s: refused, %s (%s)' % (f.split('/')[-1], why, got.get(c)))
    n = re.search(r'New voice clips: \S+ \((\d+) clips', log)
    check(n and int(n.group(1)) == len(accepted) and not any(c in got for c, _ in accepted),
          'and the others load: a WAV named .flac, a FLAC named .wav, FLAC verbatim and order 2 (%s)' % (n.group(1) if n else None))
    rc, so = verify(h, [('g/wav_named.flac', 11025, len(good[0]), samples_sha(good)), ('g/flac_named.wav', 11025, len(good[0]), samples_sha(good)),
                        ('g/fixed2.flac', 11025, len(big[0]), samples_sha(big))])
    check(not re.search('MISMATCH', so), 'with their samples (%s)' % re.findall(r'VOICE VERIFY (?:MISMATCH )?\S+ .*', so)[:3])
    tail = put('tail.flac', ok + b'\0' * 37)
    one_row_csv(h, [('T01.TEA', tail)])
    log = run_(NHL94, h, ['--voice-clips', h, '--voice-log'], {'VOICE_LOG': '1'}, frames=30)
    print('  note bytes after the last frame (not a frame): %s' % (refusals(log).get('T01.TEA') or 'loaded, the samples as declared'))

    # (i) a fuzz: 200 single-byte changes of a good FLAC (order 2), each loads the same samples or is refused; no crash, no hang
    import random
    rnd = random.Random(94)
    z = os.path.join(out, 'fuzz')
    zg = os.path.join(z, 'g')
    os.makedirs(zg)
    src = flac_bytes(good, 11025, 16, 'fixed2')
    zrows = []
    for i in range(200):
        b = bytearray(src)
        at = rnd.randrange(len(b))
        b[at] = (b[at] + rnd.randrange(1, 256)) & 0xFF
        with open(os.path.join(zg, 'z%03d.flac' % i), 'wb') as f:
            f.write(b)
        zrows.append(('g/z%03d.flac' % i, 11025, len(good[0]), samples_sha(good)))
    one_row_csv(z, [('Z%03d.TEA' % i, r[0]) for i, r in enumerate(zrows)])
    try:
        log = run_(NHL94, z, ['--voice-clips', z, '--voice-log'], {'VOICE_LOG': '1'}, frames=30)
        same = re.findall(r'MISMATCH line \d+ \S+: (?:different samples|a different length)', verify(z, zrows, timeout=300)[1])
        refused = len(refusals(log))
        check(not same, 'a fuzz of 200 single-byte changes: %d refused, %d load the same samples, %d load other samples'
              % (refused, 200 - refused, len(same)))
    except subprocess.TimeoutExpired:
        check(False, 'a fuzz of 200 single-byte changes: nhl94 hung')

    # (j) the fallback by name: x.flac named, only x.wav there, plays the WAV; the reverse; neither, refused
    fb = os.path.join(out, 'fallback')
    fg = os.path.join(fb, 'g')
    os.makedirs(fg)
    with open(os.path.join(fg, 'onlywav.wav'), 'wb') as f:
        f.write(wav_bytes(good, 11025, 16))
    with open(os.path.join(fg, 'onlyflac.flac'), 'wb') as f:
        f.write(ok)
    one_row_csv(fb, [('F01.TEA', 'g/onlywav.flac'), ('F02.TEA', 'g/onlyflac.wav'), ('F03.TEA', 'g/neither.flac')])
    log = run_(NHL94, fb, ['--voice-clips', fb, '--voice-log'], {'VOICE_LOG': '1'}, frames=30)
    check(re.search(r'LOADED line 2 F01.TEA: wav \S+onlywav\.wav for \S+onlywav\.flac', log)
          and re.search(r'LOADED line 3 F02.TEA: flac \S+onlyflac\.flac for \S+onlyflac\.wav', log)
          and refusals(log).get('F03.TEA') == 'no file', 'the other extension is tried: .flac finds .wav, .wav finds .flac, neither refused')

    # (k) the real folder, when it is here
    real = os.path.join(ROOT, 'mods', 'voice-clips')
    sha = os.path.join(real, 'pcm_sha256.csv')
    if not os.path.exists(os.path.join(real, 'clips.csv')) or not os.path.exists(sha):
        print('  skip the real folder (mods/voice-clips) is not here')
        return
    t = __import__('time').time()
    p = subprocess.run([NHL94, '--rom', ROM, '--headless', '--voice-clips', real, '--voice-log', '--voice-verify', sha],
                       stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True, timeout=1800)
    t = __import__('time').time() - t
    summ = re.search(r'voice verify: .*', p.stdout)
    check(p.returncode == 0 and summ and ', 0 mismatched; ' in summ.group(0) and summ.group(0).endswith(' 0 refused'),
          'the real folder: --voice-verify exits 0 (%s, %.1f s)' % (summ.group(0) if summ else p.stdout[-300:], t))
    print('  note the real folder: %s' % ', '.join(sorted(set(re.findall(r' (flac|wav)$', p.stdout, re.M)))))
    # the decode time of its longest scouting clip: 21 decodes less 1, by 20
    longest = max((l.split(',') for l in open(sha, encoding='utf-8').read().splitlines()[1:] if l.split(',')[1] == '16276'),
                  key=lambda r: int(r[2]))
    tm = []
    for k in (1, 21):
        vcsv = os.path.join(out, 'one%d.csv' % k)
        with open(vcsv, 'w') as f:
            f.write('file,rate,frames,pcm sha256,wav bytes,flac bytes\n' + ('%s,%s,%s,%s,0,0\n' % tuple(longest[:4])) * k)
        best = 1e9
        for _ in range(3):
            t = __import__('time').time()
            subprocess.run([NHL94, '--rom', ROM, '--headless', '--voice-clips', real, '--voice-verify', vcsv], stdout=subprocess.DEVNULL,
                           stderr=subprocess.DEVNULL)
            best = min(best, __import__('time').time() - t)
        tm.append(best)
    ms = (tm[1] - tm[0]) / 20 * 1000
    print('  note the longest scouting clip, %s (%.1f s): decoded and hashed in %.1f ms (a frame is 16.7 ms)'
          % (longest[0], int(longest[2]) / 16276, ms))
    # a clip of every kind the headless runs reach, said from the real folder (the made-up bank and disc around it)
    viv_all = bank(os.path.join(out, 'bank'))
    shutil.copy(os.path.join(ROOT, 'tools', 'oracle', 'scripts', 'full_game_30s.txt'), os.path.join(out, 'full.txt'))
    common = ['--rosters', SET, '--voice-log', '--voice-clips', real, '--wav', os.path.join(out, 'sink.wav')]
    env = {'ANNOUNCER_LOG': '1', 'VOICE_LOG': '1'}
    # (a fight's five minutes, then a double minor, on the home team: Anaheim, which has a new TEA; Colorado's arena and Seattle
    #  at Colorado, which have new RNK, AWA and HOM)
    logs = run_(NHL94, out, common + ['--announcer', viv_all], dict(env, ANNOUNCER_PENTEST='%d,5' % 0x26), frames=3000)
    logs += run_(NHL94, out, common + ['--announcer', viv_all], dict(env, ANNOUNCER_PENTEST='%d,4' % 0x12), frames=3000)
    logs += run_(NHL94, out, common + ['--announcer', viv_all], dict(env, ANNOUNCER_HLTEST='6,23'), frames=1000)
    disc = os.path.join(out, 'disc')
    os.makedirs(disc)
    scouttest.make_disc(os.path.join(disc, 'scout.iso'))
    logs += run_(NHL94, disc, common[:-2] + ['--segacd-voice', '1', '--sram', 'scout.srm'], {'SEGACD_LOG': '1', 'VOICE_LOG': '1'},
                 frames=4000, script='1200:START,1206:,1320:START,1326:')
    kinds = {}
    with open(os.path.join(real, 'clips.csv'), encoding='utf-8', newline='') as f:
        for r in csv.DictReader(f):
            kinds[(r['role'], r['clip'])] = r['kind']
    said = {}
    for role, c in re.findall(r'voice: frame \d+ (rink-announcer|highlights-host|scouting-host) (\S+\.(?:TEA|FRM|PEN|COR|RNK|AWA|HOM|PCM)) ', logs):
        said.setdefault('%s %s' % (role, kinds.get((role, c), '?')), c)
    need = ['rink-announcer TEA', 'rink-announcer PEN', 'rink-announcer COR', 'highlights-host RNK', 'highlights-host AWA', 'highlights-host HOM',
            'scouting-host welcome', 'scouting-host team', 'scouting-host player']
    check(all(k in said for k in need), 'the real folder in a game: %s' % ', '.join('%s (%s)' % (k, said[k]) for k in sorted(said)))
    left = sorted(set('%s %s' % k for k in {(r, kd) for (r, _), kd in kinds.items()}) - set(said))
    if left:
        print('  note not reached by these headless runs: %s' % ', '.join(left))
    return real


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--base', help='a build without the feature, for (f)')
    a = ap.parse_args()
    for p in (NHL94, ROM, SET):
        if not os.path.exists(p):
            sys.exit('missing %s' % p)
    shutil.rmtree(TOP, ignore_errors=True)
    os.makedirs(TOP)
    fails = 0

    def check(ok, what):
        nonlocal fails
        print('  %s %s' % ('ok  ' if ok else 'FAIL', what))
        fails += not ok

    heard_by = {}
    for fmt in ('wav', 'flac'):
        print('the made-up folder in %s:' % fmt.upper())
        heard_by[fmt] = suite(fmt, a, check)
    w, f = heard_by['wav'], heard_by['flac']
    diff = next(((i, x, y) for i, (x, y) in enumerate(zip(w, f)) if x != y), None)
    nl = sum(len(x) for x in w)
    check(len(w) == len(f) and not diff, 'WAV and FLAC: the same lines heard, frame for frame, and the same captures (%d runs, %d lines%s)'
          % (len(w), nl, '' if not diff else '; run %d differs: %s' % (diff[0], next((p for p in zip(diff[1], diff[2]) if p[0] != p[1]), None))))
    print('FLAC only:')
    flac_only(check)
    print('voicetest: %s' % ('ok' if not fails else '%d failed' % fails))
    return 1 if fails else 0

if __name__ == '__main__':
    sys.exit(main())
