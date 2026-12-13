#!/usr/bin/env python3
"""The hook gate (docs/VANILLA.md "Hooks"): src/ is the cartridge's game, and a mod's code lives in mods/<name>/.

src/ reaches a mod at one line: `if (FIX(FIX_X)) n4w_x(...);`, `d = RULE(RULE_Y) ? mod_y(d) : d;`. This fails when a
branch taken only with a rule on (an `if` on RULE() or FIX(), not negated) opens a block of more than MAX lines in
src/*.c: that is a mod's body sitting in the game; move it to its mod folder and call it (src/rules.h MOD_HOOK).
The season mod's RULE_SEASON places are left to it (mods/season/)."""
import glob, re, sys

MAX = 3
bad = 0
for f in sorted(glob.glob('src/*.c')):
    lines = open(f).read().split('\n')
    for i, l in enumerate(lines):
        code = l.split('/*')[0]
        m = re.search(r'\bif \((.*)\{\s*$', code)
        if not m or 'RULE_SEASON' in code:
            continue
        cond = m.group(1)
        on = [x for x in re.finditer(r'(!?)\b(FIX|RULE)\(', cond)
              if not x.group(1) and not re.match(r'[^)]*\)\s*(!=|\?)', cond[x.end():])]
        if not on:
            continue
        depth, j = 0, i
        while True:
            s = lines[j].split('/*')[0]
            depth += s.count('{') - s.count('}')
            if depth <= 0 and j > i:
                break
            j += 1
        body = j - i - 1
        if body > MAX:
            print(f'{f}:{i + 1}: a rule\'s branch of {body} lines in src/: move it to its mod (mods/<name>/) and call it')
            bad = 1
sys.exit(bad)
