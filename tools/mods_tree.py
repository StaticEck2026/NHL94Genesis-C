#!/usr/bin/env python3
"""The Game page's tree follows the NHL 94 Genesis ROM's mods (one tree for the ROM, NHL9X Studio and this port).

NHL94Genesis' tools/catalog.js writes output/catalog.json: the menu tree (its sections), every mod with its title and
section, and the presets. A copy is kept here (native/mods_catalog.json) and made into native/mods_tree.h, which the Game
page builds its sections from; each Game row that is a ROM mod names it (native/frontend.c row_mods[]), and sits in that
mod's section.

  python3 -I tools/mods_tree.py --sync ../NHL94Genesis   copy the ROM's catalog here (runs its tools/catalog.js), make the header
  python3 -I tools/mods_tree.py                          make the header from the copy
  python3 -I tools/mods_tree.py --check                  CI: the header is the copy's, every row_mods[] row and mod is real,
                                                          and every mod of the ROM is a Game row or in NOT_HERE with the reason

A ROM mod that is three rows or more here (its settings) gets a page of its own in its section. To see the tree the Game
page builds: NHL94_GAME_TREE=1 build/nhl94 --rom ROM (a window; it prints each section and its rows, then carries on).
"""
import json
import os
import re
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
CATALOG = os.path.join(ROOT, 'native', 'mods_catalog.json')
HEADER = os.path.join(ROOT, 'native', 'mods_tree.h')

# the ROM's mods with no Game row here, and why
NOT_HERE = {
    'perf': 'a ROM overlay of the frame time (the port has its own on the Video page)',
    'perfprobe': 'a ROM probe for tools',
    'teamblock': 'ROM VRAM layout only',
    'speed': 'ROM code speed-ups (the port has no frame budget to save)',
    'packpics': 'ROM room only: the menu pictures packed with EA\'s packer (the port reads them as they are)',
    'loadmusic': 'ROM only: the 68000 builds screens with interrupts off, which stopped its music; here loading never holds the music',
    'segacd-rosters': 'a roster set here (the Rosters row\'s Sega CD set)',
    'segacd-script': 'not in the port yet (the disc\'s Ron Barr text)',
}


def c_str(s):
    return 'NULL' if s is None else '"' + s.replace('\\', '\\\\').replace('"', '\\"') + '"'


def header(cat):
    out = ['/* native/mods_tree.h: made by tools/mods_tree.py from native/mods_catalog.json (the NHL 94 Genesis ROM\'s',
           ' * tools/catalog.js): the mods\' menu tree and each mod\'s section. Do not edit: run the tool. */',
           '#ifndef MODS_TREE_H', '#define MODS_TREE_H', '',
           'typedef struct mt_section { const char *id, *title, *parent; } mt_section;',
           'typedef struct mt_mod { const char *name, *title, *section; int recommended; } mt_mod;', '',
           'static const mt_section mt_sections[] = {']
    for s in cat['sections']:
        out.append('    { %s, %s, %s },' % (c_str(s['id']), c_str(s['title']), c_str(s.get('parent'))))
    out += ['};', '#define MT_SECTIONS ((int)(sizeof mt_sections / sizeof mt_sections[0]))', '',
            'static const mt_mod mt_mods[] = {']
    for m in cat['mods']:
        out.append('    { %s, %s, %s, %d },' % (c_str(m['name']), c_str(m['title']), c_str(m['section']), 1 if m.get('recommended') else 0))
    out += ['};', '#define MT_MODS ((int)(sizeof mt_mods / sizeof mt_mods[0]))', '']
    # the Deluxe Edition title's credits (NHL94Genesis tools/credits.js table(): mods/deluxetitle/host/deluxetitle.c deluxe_credits): a page
    # (kind 0: shown when 'when' holds, or with when NULL when one of 'any' is on), or a group: its head (kind 1) then its
    # names (kind 2, each shown when one of its mods is on), put on pages 3 names a line, 2 lines a page under the head
    out += ['typedef struct mt_credit { int kind; const char *when; const char *text[4]; const char *const *any; } mt_credit;']
    lists, rows = [], []
    def anyof(mods):
        if not mods:
            return 'NULL'
        lists.append('static const char *const mt_credit_any%d[] = { %s, NULL };' % (len(lists), ', '.join(c_str(m) for m in mods)))
        return 'mt_credit_any%d' % (len(lists) - 1)
    for e in cat.get('credits', []):
        if 'lines' in e:
            t = (e['lines'] + [None] * 4)[:4]
            rows.append('    { 0, %s, { %s }, %s },' % (c_str(e.get('when')), ', '.join(c_str(x) for x in t), anyof(e.get('anyOf'))))
        else:
            rows.append('    { 1, NULL, { %s, NULL, NULL, NULL }, NULL },' % c_str(e['head']))
            for n in e['names']:
                rows.append('    { 2, NULL, { %s, NULL, NULL, NULL }, %s },' % (c_str(n['name']), anyof(n['anyOf'])))
    out += lists + ['static const mt_credit mt_credits[] = {'] + rows + ['};', '#define MT_CREDITS ((int)(sizeof mt_credits / sizeof mt_credits[0]))', '', '#endif', '']
    return '\n'.join(out)


def row_mods():
    """native/frontend.c's row_mods[]: (row key, mod name) pairs"""
    src = open(os.path.join(ROOT, 'native', 'frontend.c'), encoding='utf-8', errors='replace').read()
    m = re.search(r'row_mods\[\]\s*=\s*\{(.*?)\n\s*\};', src, re.S)
    return re.findall(r'\{\s*"([a-z0-9_]+)",\s*"([a-z0-9-]+)"\s*\}', m.group(1)) if m else []


def check(cat):
    bad = []
    want = header(cat)
    have = open(HEADER, encoding='utf-8').read() if os.path.exists(HEADER) else ''
    if have != want:
        bad.append('native/mods_tree.h is not native/mods_catalog.json\'s: run python3 -I tools/mods_tree.py')
    names = {m['name'] for m in cat['mods']}
    pairs = row_mods()
    if len(pairs) < 20:
        bad.append('found too few rows in native/frontend.c row_mods[] (the table moved: teach row_mods())')
    rows = set(re.findall(r'"([a-z0-9_]+)"', open(os.path.join(ROOT, 'native', 'frontend.c'), encoding='utf-8', errors='replace').read()))
    for key, mod in pairs:
        if mod not in names:
            bad.append('row_mods[]: %s names %s, not a mod of the ROM\'s catalog' % (key, mod))
        if key not in rows:
            bad.append('row_mods[]: %s is not a Game row' % key)
    shown = {mod for _, mod in pairs}
    for n in sorted(names - shown - set(NOT_HERE)):
        bad.append('the ROM\'s mod %s is neither a Game row (row_mods[] in native/frontend.c) nor in tools/mods_tree.py NOT_HERE' % n)
    for n in sorted(set(NOT_HERE) & shown):
        bad.append('%s is a Game row and in NOT_HERE: take it out of NOT_HERE' % n)
    for n in sorted(set(NOT_HERE) - names):
        bad.append('NOT_HERE names %s, no longer a mod of the ROM' % n)
    return bad


def main():
    args = sys.argv[1:]
    if '--sync' in args:
        rom = args[args.index('--sync') + 1]
        subprocess.run(['node', 'tools/catalog.js'], cwd=rom, check=True, stdout=subprocess.DEVNULL)
        cat = json.load(open(os.path.join(rom, 'output', 'catalog.json'), encoding='utf-8'))
        with open(CATALOG, 'w', encoding='utf-8') as f:
            json.dump(cat, f, indent=1, ensure_ascii=False)
            f.write('\n')
    cat = json.load(open(CATALOG, encoding='utf-8'))
    if '--check' in args:
        bad = check(cat)
        for b in bad:
            print(b)
        print('mods tree: %s' % ('%d problems' % len(bad) if bad else 'OK, %d mods, %d sections' % (len(cat['mods']), len(cat['sections']))))
        sys.exit(1 if bad else 0)
    with open(HEADER, 'w', encoding='utf-8') as f:
        f.write(header(cat))
    print('native/mods_tree.h: %d sections, %d mods' % (len(cat['sections']), len(cat['mods'])))


if __name__ == '__main__':
    main()
