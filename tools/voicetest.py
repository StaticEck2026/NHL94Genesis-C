#!/usr/bin/env python3
"""The new voice clips (native/voiceclips.c, the Game page's "New voice clips"), from the outside: make voicetest.

No retail file and no audio of any game: everything is made up in out/voicetest. A clips.csv with tiny generated sines (each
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
OUT = os.path.join(ROOT, 'out', 'voicetest')
SET = os.path.join(ROOT, 'mods', 'rosters-modern', 'sets', 'opening')
COLS = ['clip', 'role', 'kind', 'set', 'team', 'slot', 'number', 'player', 'text said', 'length in seconds', 'game file', 'master file']
RETAIL_ART = ["ANA", "BOS", "BUF", "CGY", "CHI", "DAL", "DET", "EDM", "FLA", "HFD", "LA", "MTL", "NJ", "NYI",
         "NYR", "OTT", "PHI", "PIT", "QUE", "SJ", "STL", "TB", "TOR", "VAN", "WSH", "WPG", "ASE", "ASW"]
SCOUT_S = 3.0                                  # the new scouting clips' length (the made-up disc's are 2 s)


def wav(path, rate, seconds, channels=1, bits=16, cut=False, freq=440.0):
    n = int(rate * seconds)
    if bits == 16:
        data = b''.join(struct.pack('<h', int(8000 * math.sin(2 * math.pi * freq * i / rate))) * channels for i in range(n))
    else:
        data = bytes(128 + int(60 * math.sin(2 * math.pi * freq * i / rate)) for i in range(n * channels))
    hdr = b'RIFF' + struct.pack('<I', 36 + len(data)) + b'WAVEfmt ' + struct.pack('<IHHIIHH', 16, 1, channels, rate,
                                                                                 rate * channels * bits // 8, channels * bits // 8, bits)
    hdr += b'data' + struct.pack('<I', len(data))
    with open(path, 'wb') as f:
        f.write(hdr + (data[:len(data) // 2] if cut else data))


def csv_field(s):
    return '"%s"' % s.replace('"', '""') if any(c in s for c in ',"') else s


def teams_of(path):
    rows = [l.rstrip('\n').split(',') for l in open(path, encoding='utf-8') if l.strip() and not l.startswith('#')]
    head = rows[0]
    return [dict(zip(head, r)) for r in rows[1:]]


def make_clips(d, with_teams=True, with_players=True):
    """the folder: good rows for every team of the set (TEA, FRM, RNK, AWA, HOM, scouting welcome, write-up and every player),
    then the bad ones. with_teams False: only the rows of all sets (every team falls back to the retail clips)"""
    os.makedirs(os.path.join(d, 'g'), exist_ok=True)
    rows, bad = [], []
    wav(os.path.join(d, 'g', 'rink.wav'), 11025, 0.9, freq=660)
    wav(os.path.join(d, 'g', 'host.wav'), 11025, 0.8, freq=550)
    wav(os.path.join(d, 'g', 'scout.wav'), 16276, SCOUT_S, freq=330)

    def row(clip, role, kind, sett, team, file, text='Words.', number='', slot='', player=''):
        rows.append([clip, role, kind, sett, team, slot, number, player, text, '1.00', file, ''])
    row('FIGHTING.PEN', 'rink-announcer', 'PEN', 'all sets', '', 'g/rink.wav', 'for fighting.')
    row('INSTIGAT.PEN', 'rink-announcer', 'PEN', 'all sets', '', 'g/rink.wav', 'for instigating.')
    row('4MIN.COR', 'rink-announcer', 'COR', 'all sets', '', 'g/rink.wav', 'Four minutes.')
    teams = teams_of(os.path.join(SET, 'teams.csv'))
    players = teams_of(os.path.join(SET, 'players.csv')) + teams_of(os.path.join(SET, 'goalies.csv'))
    if with_teams:
        for t in teams:
            a = t['team']
            sett = '2026 Olympics' if len(a) == 3 and a in ('CAN', 'USA', 'SWE', 'FIN', 'CZE', 'SUI', 'GER', 'SVK', 'LAT', 'DEN', 'ITA', 'FRA') else 'modern sets'
            row(a + '.TEA', 'rink-announcer', 'TEA', sett, a, 'g/rink.wav', t['city'] + '.')
            row(a + '.FRM', 'rink-announcer', 'FRM', sett, a, 'g/rink.wav', 'from ' + t['city'] + ',')
            row(a + '.RNK', 'highlights-host', 'RNK', sett, a, 'g/host.wav', t['arena'] + ',')
            row(a + '.AWA', 'highlights-host', 'AWA', sett, a, 'g/host.wav', t['city'] + ',')
            row(a + '.HOM', 'highlights-host', 'HOM', sett, a, 'g/host.wav', t['city'] + '.')
            sset = '2026 Olympics' if sett == '2026 Olympics' else '2025-26 Opening Night'
            row('NOW/%s.PCM' % a, 'scouting-host', 'welcome', 'modern sets' if sett == 'modern sets' else sett, a, 'g/scout.wav',
                'Welcome to %s, the made-up welcome of %s.' % (t['arena'], a))
            row('OPE/%sT.PCM' % a, 'scouting-host', 'team', sset, a, 'g/scout.wav', 'The made-up write-up of team %s.' % a)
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
            row('OPE/%s%d.PCM' % (p['team'], i), 'scouting-host', 'player', sset, p['team'], 'g/scout.wav',
                'The made-up write-up of %s of %s.' % (name, p['team']), number='0', slot='G', player=name)
        row('OPE/FLADECOY.PCM', 'scouting-host', 'player', '2025-26 Opening Night', 'FLA', 'g/scout.wav',
            'No such player.', number='0', slot='C', player='Nobody Atall')
    # the bad rows: each refused, with its reason
    wav(os.path.join(d, 'g', 'rate.wav'), 22050, 0.5)
    wav(os.path.join(d, 'g', 'stereo.wav'), 11025, 0.5, channels=2)
    wav(os.path.join(d, 'g', 'eight.wav'), 11025, 0.5, bits=8)
    wav(os.path.join(d, 'g', 'cut.wav'), 11025, 0.5, cut=True)
    wav(os.path.join(d, 'g', 'long.wav'), 11025, 41.0)
    bad = [['BAD1.TEA', 'rink-announcer', 'TEA', 'all sets', '', '', '', '', 'x', '1', 'g/rate.wav', '', 'the wrong rate'],
           ['BAD2.TEA', 'rink-announcer', 'TEA', 'all sets', '', '', '', '', 'x', '1', 'g/stereo.wav', '', 'not mono'],
           ['BAD3.TEA', 'rink-announcer', 'TEA', 'all sets', '', '', '', '', 'x', '1', 'g/eight.wav', '', 'not 16 bit'],
           ['BAD4.TEA', 'rink-announcer', 'TEA', 'all sets', '', '', '', '', 'x', '1', 'g/cut.wav', '', 'cut short'],
           ['BAD5.TEA', 'rink-announcer', 'TEA', 'all sets', '', '', '', '', 'x', '1', 'g/long.wav', '', 'longer than 40 s'],
           ['BAD6.TEA', 'rink-announcer', 'TEA', 'all sets', '', '', '', '', 'x', '1', 'g/../g/rink.wav', '', 'a path outside the folder'],
           ['BAD7.TEA', 'rink-announcer', 'TEA', 'all sets', '', '', '', '', 'x', '1', 'g/none.wav', '', 'no file'],
           ['OPE/BAD8.PCM', 'scouting-host', 'team', 'all sets', 'BAD', '', '', '', 'Hit ^ now.', '1', 'g/scout.wav', '', 'control'],
           ['OPE/BAD9.PCM', 'scouting-host', 'team', 'all sets', 'BAD', '', '', '', 'Yes! Now.', '1', 'g/scout.wav', '', 'control']]
    with open(os.path.join(d, 'clips.csv'), 'w', encoding='utf-8', newline='') as f:
        f.write(','.join(COLS) + '\n')
        for r in rows:
            f.write(','.join(csv_field(x) for x in r) + '\n')
        for r in bad:
            f.write(','.join(csv_field(x) for x in r[:12]) + '\n')
        f.write('BADQ.TEA,rink-announcer,TEA,all sets,,,,,x"y,1,g/rink.wav,\n')                  # (a stray quote)
        f.write('BADL.TEA,rink-announcer,TEA,all sets,,,,,%s,1,g/rink.wav,\n' % ('x' * 5000))   # (a line too long)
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


def run(binary, cwd, args, env=None, frames=3000, script=None):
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


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--base', help='a build without the feature, for (f)')
    a = ap.parse_args()
    for p in (NHL94, ROM, SET):
        if not os.path.exists(p):
            sys.exit('missing %s' % p)
    shutil.rmtree(OUT, ignore_errors=True)
    os.makedirs(OUT)
    fails = 0

    def check(ok, what):
        nonlocal fails
        print('  %s %s' % ('ok  ' if ok else 'FAIL', what))
        fails += not ok

    clips = os.path.join(OUT, 'clips')
    nclips, reasons = make_clips(clips)
    none = os.path.join(OUT, 'clips-none')
    make_clips(none, with_teams=False)
    noplayers = os.path.join(OUT, 'clips-noplayers')
    make_clips(noplayers, with_players=False)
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
    print('voicetest: %s' % ('ok' if not fails else '%d failed' % fails))
    return 1 if fails else 0


if __name__ == '__main__':
    sys.exit(main())
