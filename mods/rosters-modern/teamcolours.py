#!/usr/bin/env python3
"""Each team's own two colours for the screens that show a team by its colours: the setup screen's banners, the matchups' crest
frames (TeamPalettes' colours 1 and 2 of `matchup`, 3 and 4 of `matchup2`, setup.c's TeamIcons, cards.c). Without them a team
showed its art team's (Utah: Winnipeg's navy and red; Anaheim: the Mighty Ducks' green; Vancouver: the 1994 black and gold),
Abdul. The teams' official colours, the darker first as the cartridge's are (white letters cross both); the rest of the two
palettes stays the art team's.

    python3 teamcolours.py            the sets' colours.csv: their matchup rows put in (build.py writes them too)
"""
import csv, os, sys

# (the first: the banner's upper half, the second: its lower)
COLOURS = {
    'ANA': ((0x11, 0x11, 0x11), (0xF4, 0x7A, 0x38)),   # black, orange
    'BOS': ((0x11, 0x11, 0x11), (0xFF, 0xB8, 0x1C)),   # black, gold
    'BUF': ((0x00, 0x30, 0x87), (0xFF, 0xB8, 0x1C)),   # royal blue, gold
    'CAR': ((0xCE, 0x11, 0x26), (0x11, 0x11, 0x11)),   # red, black
    'CBJ': ((0x00, 0x26, 0x54), (0xCE, 0x11, 0x26)),   # union blue, goal red
    'CGY': ((0xC8, 0x10, 0x2E), (0xF1, 0xBE, 0x48)),   # red, gold
    'CHI': ((0xCF, 0x0A, 0x2C), (0x11, 0x11, 0x11)),   # red, black
    'COL': ((0x6F, 0x26, 0x3D), (0x23, 0x61, 0x92)),   # burgundy, blue
    'DAL': ((0x00, 0x68, 0x47), (0x11, 0x11, 0x11)),   # victory green, black
    'DET': ((0xCE, 0x11, 0x26), (0xCE, 0x11, 0x26)),   # red (and white: the letters)
    'EDM': ((0x04, 0x1E, 0x42), (0xFF, 0x4C, 0x00)),   # royal blue, orange
    'FLA': ((0xC8, 0x10, 0x2E), (0x04, 0x1E, 0x42)),   # red, navy
    'LAK': ((0x11, 0x11, 0x11), (0x6F, 0x76, 0x79)),   # black, silver
    'MIN': ((0x15, 0x47, 0x34), (0xA6, 0x19, 0x2E)),   # forest green, iron range red
    'MTL': ((0x19, 0x21, 0x68), (0xAF, 0x1E, 0x2D)),   # blue, red
    'NJD': ((0xCE, 0x11, 0x26), (0x11, 0x11, 0x11)),   # red, black
    'NSH': ((0x04, 0x1E, 0x42), (0xFF, 0xB8, 0x1C)),   # navy, gold
    'NYI': ((0x00, 0x53, 0x9B), (0xF4, 0x7D, 0x30)),   # royal blue, orange
    'NYR': ((0x00, 0x38, 0xA8), (0xCE, 0x11, 0x26)),   # blue, red
    'OTT': ((0xC5, 0x20, 0x32), (0x11, 0x11, 0x11)),   # red, black
    'PHI': ((0x11, 0x11, 0x11), (0xF7, 0x49, 0x02)),   # black, orange
    'PIT': ((0x11, 0x11, 0x11), (0xFC, 0xB5, 0x14)),   # black, gold
    'SEA': ((0x00, 0x16, 0x28), (0x35, 0x5F, 0x76)),   # deep sea blue, boundless blue
    'SJS': ((0x11, 0x11, 0x11), (0x00, 0x6D, 0x75)),   # black, deep pacific teal
    'STL': ((0x00, 0x2F, 0x87), (0xFC, 0xB5, 0x14)),   # blue, gold
    'TBL': ((0x00, 0x28, 0x68), (0x00, 0x28, 0x68)),   # blue (and white: the letters)
    'TOR': ((0x00, 0x20, 0x5B), (0x00, 0x20, 0x5B)),   # blue (and white: the letters)
    'UTA': ((0x11, 0x11, 0x11), (0x4A, 0x87, 0xC0)),   # rock black, mountain blue
    'VAN': ((0x00, 0x20, 0x5B), (0x00, 0x84, 0x3D)),   # blue, green
    'VGK': ((0x33, 0x3F, 0x42), (0xB4, 0x97, 0x5A)),   # steel grey, gold
    'WPG': ((0x04, 0x1E, 0x42), (0x00, 0x4C, 0x97)),   # navy, aviator blue
    'WSH': ((0xC8, 0x10, 0x2E), (0x04, 0x1E, 0x42)),   # red, navy
}


_CART = None
def cart(art, palette):
    """the cartridge's palette (the work folder's cart/colours.csv: main.c --export-rosters)"""
    global _CART
    if _CART is None:
        w = os.environ.get('ROSTERS_MODERN_WORK', 'out/rosters-modern')
        _CART = {(r['team'], r['palette']): [int(x, 16) for x in r['colours'].split()] for r in csv.DictReader(open(w + '/cart/colours.csv'))}
    return list(_CART[(art, palette)])


def q(rgb):
    """an RGB colour as a Genesis word (uniforms.py's rounding)"""
    m = max(rgb)
    lv = [min(7, max(0, int(round(c / 255 * 7 - (0.4 if c < m * 0.5 else 0))))) * 2 for c in rgb]
    return lv[2] << 8 | lv[1] << 4 | lv[0]


def rows(team, art):
    """the team's matchup and matchup2 rows of colours.csv ([team, palette, colours, '']), [] for a team not in COLOURS"""
    if team not in COLOURS:
        return []
    a, b = (q(c) for c in COLOURS[team])
    m = cart(art, 'matchup'); m[1], m[2] = a, b
    m2 = cart(art, 'matchup2'); m2[3], m2[4] = a, b
    return [[team, 'matchup', ' '.join('%04X' % w for w in m), ''], [team, 'matchup2', ' '.join('%04X' % w for w in m2), '']]


def patch(folder):
    """folder's colours.csv with each team's matchup rows (in place of any it had; a team not in COLOURS keeps its own), after its other rows"""
    path = os.path.join(folder, 'colours.csv')
    art = {r['team']: r['art'] for r in csv.DictReader(open(os.path.join(folder, 'teams.csv')))}
    old = list(csv.reader(open(path)))
    keep = [r for r in old[1:] if r[0] not in COLOURS or r[1] not in ('matchup', 'matchup2')]
    out = []
    for t in art:                                       # (each team's rows together, the teams in the folder's order)
        out += [r for r in keep if r[0] == t] + rows(t, art[t])
    out += [r for r in keep if r[0] not in art]
    with open(path, 'w', newline='') as fh:
        c = csv.writer(fh); c.writerow(old[0]); c.writerows(out)


if __name__ == '__main__':
    here = os.path.dirname(os.path.abspath(__file__))
    for s in sys.argv[1:] or [os.path.join(here, 'sets', d) for d in sorted(os.listdir(os.path.join(here, 'sets')))]:
        patch(s)
        print('matchup colours:', s)
