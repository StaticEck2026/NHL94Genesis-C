#!/usr/bin/env python3
"""The Game page's presets against the NHL 94 Genesis ROM's (Abdul 2026-12-11, "One mod build flow": the same presets in the
ROM's menu, NHL9X Studio, the native port and NHL Classic).

The port's exe prints its Game page tree with each row's choice in Cartridge, Sega CD and Recommended (NHL94_GAME_TREE=presets,
no cartridge needed); native/mods_catalog.json has the ROM's presets (cartridge, recommended-classic, recommended-current, ...);
native/frontend.c row_mods[] says which ROM mod a row is. For every row that is a ROM mod:

  - Cartridge: an on/off row is off (or League's): the ROM's cartridge preset has no mods.
  - Recommended: the row is set away from the cartridge's choice when, and only when, the ROM's Recommended (either era) has
    the mod; League's rows follow the roster set and are not compared.

Differences kept on purpose are listed in KNOWN with why; the check fails on any other, and on a KNOWN one that has
gone (so the list stays true).

  python3 -I tools/mods_presets.py [--exe build/nhl94]     CI (smoke.yml) after building build/nhl94
"""
import json
import os
import re
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, 'tools'))
import mods_tree  # noqa: E402

# the choices that are the cartridge's own (a row in one of these is "off")
OFF = {'off', 'cartridge', '3 lines', 'original', 'genesis', 'upright'}   # (upright: ice_crest's first choice, the expansion's default crest)
# (row key, what differs): differences kept on purpose, with why
KNOWN = {
    ('difficulty', 'rec-off'): "the ROM's difficulty mod only adds the Difficulty menu lines, which start at Original / Off; the port's rows are those lines' values, Original / Off in every preset (native/frontend.c)",
    ('df_auto', 'rec-off'): "the ROM's difficulty mod only adds the Difficulty menu lines, which start at Original / Off; the port's rows are those lines' values, Original / Off in every preset (native/frontend.c)",
    ('df_catchup', 'rec-off'): "the ROM's difficulty mod only adds the Difficulty menu lines, which start at Original / Off; the port's rows are those lines' values, Original / Off in every preset (native/frontend.c)",
    ('df_ref', 'rec-off'): "the ROM's difficulty mod only adds the Difficulty menu lines, which start at Original / Off; the port's rows are those lines' values, Original / Off in every preset (native/frontend.c)",
    ('drop_pass', 'rec-on'): "the ROM's droppass conflicts with its rocket pass fix (both in Recommended), so only the port's Recommended has both (Abdul 2026-12-12: best of both)",
}


def dump(exe):
    with tempfile.TemporaryDirectory() as d:   # (an empty folder: no settings, no cartridge; the rows' defaults)
        env = dict(os.environ, NHL94_GAME_TREE='presets', SDL_VIDEODRIVER='dummy', SDL_AUDIODRIVER='dummy')
        r = subprocess.run([os.path.abspath(exe)], cwd=d, env=env, capture_output=True, text=True, encoding='latin1', timeout=60)
    return {m.group(1): [x.strip() for x in m.group(2).split('|')]
            for m in re.finditer(r'\(([a-z0-9_]+)\) = ([^\n|]*\|[^\n|]*\|[^\n]*)', r.stderr)}


def compare(vals, cat):
    P = {p['name']: set(p.get('mods', [])) for p in cat['presets']}
    rec = P.get('recommended-classic', set()) | P.get('recommended-current', set())
    found = {}
    for key, mod in mods_tree.row_mods():
        if key not in vals or mod in getattr(mods_tree, 'NOT_HERE', set()):
            continue
        cart, _segacd, recv = vals[key]
        off = lambda v: v.lower() in OFF
        league = lambda v: v.lower() == "league's"
        if not off(cart) and not league(cart) and not key.startswith('n4w_'):   # (NOSE4Web's numbers: the cartridge's number there)
            found[(key, 'cart-on')] = '%s (%s): Cartridge has %s' % (key, mod, cart)
        if league(recv):
            continue
        changed = recv != cart
        if changed and mod not in rec and not key.startswith('n4w_'):
            found[(key, 'rec-on')] = '%s (%s): Recommended has %s, no ROM Recommended has %s' % (key, mod, recv, mod)
        if not changed and mod in rec:
            if any(m == mod and k != key and k in vals and vals[k][2] != vals[k][0] for k, m in mods_tree.row_mods()):
                continue                                   # (another row of the same mod carries it)
            found[(key, 'rec-off')] = '%s (%s): Recommended keeps %s, a ROM Recommended has %s' % (key, mod, recv, mod)
    return found


def main():
    exe = sys.argv[sys.argv.index('--exe') + 1] if '--exe' in sys.argv else os.path.join(ROOT, 'build', 'nhl94')
    cat = json.load(open(os.path.join(ROOT, 'native', 'mods_catalog.json')))
    vals = dump(exe)
    if len(vals) < 50:
        print('mods presets: the exe printed %d rows (NHL94_GAME_TREE=presets): not the Game page' % len(vals))
        return 1
    found = compare(vals, cat)
    new = [t for k, t in sorted(found.items()) if k not in KNOWN]
    gone = [k for k in KNOWN if k not in found]
    for k, why in sorted(KNOWN.items()):
        if k in found:
            print('known: %s (%s)' % (found[k], why))
    for t in new:
        print('NEW: ' + t)
    for k in gone:
        print('GONE from KNOWN (take it out of tools/mods_presets.py): %s %s' % k)
    if new or gone:
        return 1
    print('mods presets: OK, %d rows, %d known differences' % (len(vals), len(KNOWN)))
    return 0


if __name__ == '__main__':
    sys.exit(main())
