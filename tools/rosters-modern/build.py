#!/usr/bin/env python3
import os, sys; W = os.environ.get('ROSTERS_MODERN_WORK', 'out/rosters-modern'); sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))  # (the work folder: downloads, caches, the sets)
"""Modern roster sets (2025-26 Opening Night, 2025-26 Trade Deadline, Current) as roster folders
(native/rosters.c's format), from the NHL's own data (api-web.nhle.com, api.nhle.com) gathered by
fetch.py, stats.py, edge.py. Ratings: each skill a score from the stats, ranked among the set's
players of that position, then given the cartridge's own spread of that rating (so the game plays
as balanced as the cartridge does)."""
import json, os, sys, csv, unicodedata, math, collections
import numpy as np
from fetch import get, API

M = W + '/'
CART = M + 'cart/'
SETS = {'opening': ('2025-26 Opening Night', 'opening', '2025-26', 20252026),
        'deadline': ('2025-26 Trade Deadline', 'deadline', '2025-26', 20252026),
        'current': ('Current (Nov 2026)', 'current', '2026-27', 20262027)}
EDGE_SEASONS = {'opening': (20242025, 20252026), 'deadline': (20252026,), 'current': (20262027, 20252026)}
# the cartridge team whose songs, matchup colours and banner art a team borrows
ART = {'ANA': 'ANH', 'BOS': 'BOS', 'BUF': 'BUF', 'CAR': 'HFD', 'CBJ': 'NYR', 'CGY': 'CGY', 'CHI': 'CHI', 'COL': 'QUE',
       'DAL': 'DAL', 'DET': 'DET', 'EDM': 'EDM', 'FLA': 'FLA', 'LAK': 'LA', 'MIN': 'DAL', 'MTL': 'MTL', 'NJD': 'NJ',
       'NSH': 'BUF', 'NYI': 'NYI', 'NYR': 'NYR', 'OTT': 'OTW', 'PHI': 'PHI', 'PIT': 'PIT', 'SEA': 'SJ', 'SJS': 'SJ',
       'STL': 'STL', 'TBL': 'TB', 'TOR': 'TOR', 'UTA': 'WPG', 'VAN': 'VAN', 'VGK': 'LA', 'WPG': 'WPG', 'WSH': 'WSH'}

def ascii_name(s):
    s = unicodedata.normalize('NFKD', s.replace('ł', 'l').replace('Ł', 'L').replace('ø', 'o').replace('Ø', 'O').replace('ß', 'ss'))
    return ''.join(c for c in s if ord(c) < 128 and not unicodedata.combining(c)).strip()

def toi(s):
    try: m, x = s.split(':'); return int(m) * 60 + int(x)
    except Exception: return 0

# ---- the cartridge's spreads -------------------------------------------------------------------------
def cart_rows(f):
    return [r for r in csv.DictReader(open(CART + f)) if r['team'] not in ('ASE', 'ASW')]
SK = 'weight agility speed off_awareness def_awareness shot_power checking handed_fighting stick_handling shot_accuracy endurance shoot_or_pass pass_accuracy aggressiveness'.split()
GK = 'weight agility speed off_awareness def_awareness puck_control unused1 glove_hand unused2 unused3 stick_right stick_left glove_right glove_left'.split()
cartP = cart_rows('players.csv'); cartG = cart_rows('goalies.csv')
def spread(rows, col, pos=None):
    v = sorted(int(r[col]) for r in rows if pos is None or r['pos'] == pos)
    return np.array(v)
def qmap(scores, dist):
    """scores (array, nan = unknown) -> ratings with dist's spread, by rank; unknown -> dist's median"""
    s = np.asarray(scores, float); out = np.full(len(s), int(np.median(dist)))
    ok = ~np.isnan(s)
    if ok.sum() == 0: return out
    r = s[ok].argsort().argsort() / max(1, ok.sum() - 1)
    out[ok] = [int(dist[min(len(dist) - 1, int(round(x * (len(dist) - 1))))]) for x in r]
    return out

def z(a):
    a = np.asarray(a, float); m = np.nanmean(a); sd = np.nanstd(a) or 1
    return (a - m) / sd
def nz(a): a = z(a); return np.where(np.isnan(a), 0.0, a)

# ---- data --------------------------------------------------------------------------------------------
dressed = json.load(open(M + 'dressed.json'))
stats = json.load(open(M + 'stats.json'))
edge = json.load(open(M + 'edge.json')) if os.path.exists(M + 'edge.json') else {}
teamstats = json.load(open(M + 'teamstats.json'))
def landing(pid): return get(f'{API}player/{pid}/landing')

def st(win, rep, pid):
    return stats[win][rep].get(str(pid))

def stat_windows(key):
    return ('opening', 'opening_fb') if key == 'opening' else (key,)

def pick(key, rep, pid):
    """the window's row of a report; for opening, last season's, else the first months of this one"""
    best = None
    for w in stat_windows(key):
        r = st(w, rep, pid)
        if r and (best is None or (r.get('gamesPlayed') or 0) >= 15): best = r
        if best and (best.get('gamesPlayed') or 0) >= 15: break
    return best

def edge_of(key, pid):
    for se in EDGE_SEASONS[key]:
        e = edge.get(f'{pid}_{se}')
        if e and e.get('spd'): return e
    return None

# ---- who plays ---------------------------------------------------------------------------------------
def roster(key, team):
    games = dressed[key][team]
    seen = collections.OrderedDict()
    for g in games:
        for p in g['players']:
            q = seen.setdefault(p['id'], dict(p, games=0, toi=0, starts=0, nums=[]))
            q['games'] += 1; q['toi'] += toi(p['toi']); q['nums'].append(p['num'])
            if p['grp'] == 'goalies' and p.get('starter'): q['starts'] += 1
    pl = list(seen.values())
    for p in pl: p['toi'] /= max(1, p['games'])
    G = sorted([p for p in pl if p['grp'] == 'goalies'], key=lambda p: (-p['starts'], -p['games']))[:4]
    D = sorted([p for p in pl if p['grp'] == 'defense'], key=lambda p: (-p['games'], -p['toi']))[:10]
    F = sorted([p for p in pl if p['grp'] == 'forwards'], key=lambda p: (-p['games'], -p['toi']))[:14]
    return G, F, D

# ---- ratings -----------------------------------------------------------------------------------------
def skater_scores(key, P):
    f = collections.defaultdict(list)
    for p in P:
        L = landing(p['id']); sm = pick(key, 'skater/summary', p['id']) or {}; rt = pick(key, 'skater/realtime', p['id']) or {}
        ti = pick(key, 'skater/timeonice', p['id']) or {}; pe = pick(key, 'skater/penalties', p['id']) or {}
        pc = pick(key, 'skater/percentages', p['id']) or {}; sp = pick(key, 'skater/scoringpergame', p['id']) or {}
        gp = sm.get('gamesPlayed') or 0; tsec = (ti.get('timeOnIce') or 0) or (gp * (sm.get('timeOnIcePerGame') or 0))
        h60 = (tsec / 3600) or np.nan
        shrink = gp / (gp + 15.0)
        def rate(x): return np.nan if not gp or not h60 or h60 != h60 else (x or 0) / h60
        e = edge_of(key, p['id'])
        f['weight'].append(L.get('weightInPounds') or np.nan)
        f['speed'].append(e['spd'] + 0.004 * ((e.get('b20') or 0) / max(1, e.get('gp') or 1)) if e else np.nan)
        f['shot_power'].append(e['shot'] if e and e.get('shot') else np.nan)
        evp = (sm.get('evPoints') or 0); evt = (ti.get('evTimeOnIce') or 0) / 3600
        f['pts60'].append(shrink * (evp / evt) if gp and evt else np.nan)
        f['ppts60'].append(rate(sm.get('points')))
        f['satrel'].append(shrink * (pc.get('satRelative') or 0) if pc else np.nan)
        f['usatrel'].append(shrink * (pc.get('usatRelative') or 0) if pc else np.nan)
        f['tk60'].append(rate(rt.get('takeaways')))
        f['gv60'].append(rate(rt.get('giveaways')))
        f['hit60'].append(rate(rt.get('hits')))
        f['blk60'].append(rate(rt.get('blockedShots')))
        f['shtoi'].append(ti.get('shTimeOnIcePerGame') or 0 if gp else np.nan)
        f['pptoi'].append(ti.get('ppTimeOnIcePerGame') or 0 if gp else np.nan)
        f['toi'].append(ti.get('timeOnIcePerGame') or p['toi'])
        f['pim60'].append(rate(pe.get('penaltyMinutes')))
        f['fights'].append((pe.get('majorPenalties') or 0) / max(gp, 20) * 82 if gp else np.nan)
        G_, S_ = sm.get('goals') or 0, sm.get('shots') or 0
        f['shpct'].append((G_ + 0.10 * 40) / (S_ + 40) if gp else np.nan)
        f['g60'].append(rate(G_))
        f['a1_60'].append(rate(sp.get('totalPrimaryAssists')))
        f['a60'].append(rate(sm.get('assists')))
        f['shootsR'].append(1 if (L.get('shootsCatches') or 'L') == 'R' else 0)
        f['sop'].append(S_ / (S_ + 3 * (sm.get('assists') or 0)) if (S_ + (sm.get('assists') or 0)) else np.nan)
    return {k: np.array(v, float) for k, v in f.items()}

def skater_ratings(key, P, pos):
    f = skater_scores(key, P); n = len(P)
    D = pos == 'D'
    spd = f['speed']; spd_z = nz(spd)
    score = {
        'weight': f['weight'],
        'speed': np.where(np.isnan(spd), np.nan, spd),
        'agility': 0.6 * spd_z + 0.25 * nz(f['tk60']) + 0.15 * nz(f['pts60']),
        'off_awareness': 0.6 * nz(f['pts60']) + 0.25 * nz(f['satrel']) + 0.15 * nz(f['pptoi']),
        'def_awareness': (0.35 * nz(f['toi']) + 0.25 * nz(f['shtoi']) + 0.2 * nz(f['usatrel']) + 0.2 * nz(f['blk60'])) if D else
                         (0.35 * nz(f['shtoi']) + 0.3 * nz(f['tk60']) + 0.2 * nz(f['usatrel']) + 0.15 * -nz(f['gv60'])),
        'shot_power': np.where(np.isnan(f['shot_power']), np.nanmean(f['shot_power']) if not np.all(np.isnan(f['shot_power'])) else 0, f['shot_power']) + 0.1 * nz(f['g60']),
        'checking': 0.8 * nz(f['hit60']) + 0.2 * nz(f['weight']),
        'stick_handling': 0.55 * nz(f['pts60']) + 0.25 * nz(f['pptoi']) + 0.2 * spd_z,
        'shot_accuracy': 0.6 * nz(f['shpct']) + 0.4 * nz(f['g60']),
        'endurance': f['toi'],
        'shoot_or_pass': f['sop'],
        'pass_accuracy': 0.6 * nz(f['a1_60']) + 0.4 * nz(f['a60']),
        'aggressiveness': 0.6 * nz(f['hit60']) + 0.4 * nz(f['pim60']),
    }
    out = np.zeros((n, 14), int)
    for i, k in enumerate(SK):
        if k == 'handed_fighting':
            fight = qmap(np.nan_to_num(f['fights']) + 0.02 * nz(f['pim60']), spread(cartP, k, pos) // 2)
            out[:, i] = fight * 2 + f['shootsR'].astype(int)
        else:
            out[:, i] = qmap(score[k], spread(cartP, k, pos))
    return out

def goalie_ratings(key, G, team_starts):
    n = len(G); f = collections.defaultdict(list)
    for p in G:
        L = landing(p['id']); sm = pick(key, 'goalie/summary', p['id']) or {}; ad = pick(key, 'goalie/advanced', p['id']) or {}
        sa = sm.get('shotsAgainst') or 0; sv = sm.get('saves') or 0
        f['sv'].append((sv + 0.895 * 600) / (sa + 600))
        f['qs'].append(((ad.get('qualityStart') or 0) + 0.5 * 10) / ((ad.get('gamesStarted') or 0) + 10))
        f['gaa'].append(-(sm.get('goalsAgainstAverage') or 3.0) if sm else -3.0)
        f['weight'].append(L.get('weightInPounds') or np.nan)
        f['age'].append(-(2026 - int((L.get('birthDate') or '1995')[:4])))
        f['pucks'].append(((sm.get('assists') or 0) + 0.5) / ((sm.get('gamesPlayed') or 0) + 10))
        f['R'].append(1 if (L.get('shootsCatches') or 'L') == 'R' else 0)
    f = {k: np.array(v, float) for k, v in f.items()}
    good = 0.7 * nz(f['sv']) + 0.3 * nz(f['qs'])
    score = {'weight': f['weight'], 'agility': good + 0.2 * nz(f['age']), 'speed': 0.5 * good + 0.5 * nz(f['age']),
             'off_awareness': good, 'def_awareness': good, 'puck_control': 0.5 * nz(f['pucks']) + 0.5 * good,
             'stick_right': good + 0.15 * nz(f['gaa']), 'stick_left': good + 0.15 * nz(f['gaa']),
             'glove_right': good + 0.2 * nz(f['qs']), 'glove_left': good + 0.2 * nz(f['qs'])}
    pool = cartG
    out = np.zeros((n, 15), int)
    for i, k in enumerate(GK):
        if k.startswith('unused'): out[:, i] = 0
        elif k == 'glove_hand': out[:, i] = f['R'].astype(int)
        else: out[:, i] = qmap(score[k], spread(pool, k))
    # starts: 1-15, how often he starts
    for i, p in enumerate(G):
        own, tot = team_starts.get(p['id'], (0, 1)); share = own / max(1, tot)
        out[i, 14] = max(1, min(15, round(3 + 12 * share ** 0.8))) if share else 2
    return out

# ---- the team's ratings ------------------------------------------------------------------------------
def team_ratings(key, abbr):
    ts = (teamstats['opening'] if key == 'opening' else teamstats[key])[abbr]
    allt = list((teamstats['opening'] if key == 'opening' else teamstats[key]).values())
    def pct(v, arr): arr = sorted(arr); return sum(1 for a in arr if a <= v) / len(arr)
    gf = pct(ts['goalsForPerGame'], [t['goalsForPerGame'] for t in allt])
    ga = pct(-ts['goalsAgainstPerGame'], [-t['goalsAgainstPerGame'] for t in allt])
    pp = pct(ts['powerPlayPct'], [t['powerPlayPct'] for t in allt])
    pk = pct(ts['penaltyKillPct'], [t['penaltyKillPct'] for t in allt])
    pt = pct(ts['pointPct'], [t['pointPct'] for t in allt])
    rating = int(round(40 + 50 * pt))
    return dict(rating=rating, offense=int(round(7 * gf)), defense=int(round(7 * (1 - ga))), pp=int(round(1 + 3 * pp)),
                pk=int(round(1 + 3 * (1 - pk))), home=2, away=2)

# ---- lines -------------------------------------------------------------------------------------------
def make_lines(G, F, D, key):
    def ti(p, k): return (pick(key, 'skater/timeonice', p['id']) or {}).get(k) or 0
    pos = {p['id']: (landing(p['id']).get('position') or 'C') for p in F}
    Fs = sorted(F, key=lambda p: -p['toi']); Ds = sorted(D, key=lambda p: -p['toi'])
    shootsL = {p['id']: (landing(p['id']).get('shootsCatches') or 'L') == 'L' for p in D}
    def trio(fw):
        fw = list(fw); out = {}
        for slot, want in (('C', 'C'), ('LW', 'L'), ('RW', 'R')):
            c = [p for p in fw if pos[p['id']] == want] or fw
            if c: out[slot] = c[0]; fw.remove(c[0])
        return out
    def pair(ds):
        ds = list(ds)
        if len(ds) < 2: return {'LD': ds[0] if ds else None, 'RD': None}
        a, b = ds[0], ds[1]
        if not shootsL[a['id']] and shootsL[b['id']]: a, b = b, a
        return {'LD': a, 'RD': b}
    fl = [Fs[i:i + 3] for i in range(0, 12, 3)]
    dp = [Ds[i:i + 2] for i in range(0, 6, 2)]
    def extra(used, pool):
        for p in pool:
            if p not in used: return p
    rows = {}
    def line(name, ds, fs, xpool):
        L = dict(pair(ds)); L.update(trio(fs)); used = [v for v in L.values() if v]
        L['X'] = extra(used, xpool); rows[name] = L
    line('SC1', dp[0], fl[0], Fs); line('SC2', dp[1], fl[1], Fs)
    line('CHK', dp[2] if len(dp) > 2 and len(dp[2]) == 2 else dp[1], fl[2], Fs[6:] + Fs)
    ppF = sorted(F, key=lambda p: -ti(p, 'ppTimeOnIcePerGame')); ppD = sorted(D, key=lambda p: -ti(p, 'ppTimeOnIcePerGame'))
    line('PP1', ppD[0:2], ppF[0:3], ppF); line('PP2', ppD[1:3] if len(ppD) > 2 else ppD[0:2], ppF[3:6], ppF[3:] + ppF)
    pkF = sorted(F, key=lambda p: -ti(p, 'shTimeOnIcePerGame')); pkD = sorted(D, key=lambda p: -ti(p, 'shTimeOnIcePerGame'))
    line('PK1', pkD[0:2], pkF[0:3], pkF); line('PK2', pkD[2:4] if len(pkD) > 3 else pkD[0:2], pkF[3:6], pkF[3:] + pkF)
    line('L8', dp[1], fl[3] if len(fl) > 3 and len(fl[3]) == 3 else fl[2], Fs)
    return rows

# ---- writing a set -----------------------------------------------------------------------------------
def team_info():
    st = json.load(open(M + 'cur_stand.json'))['standings']
    info = {}
    for x in st:
        a = x['teamAbbrev']['default']
        info[a] = dict(city=ascii_name(x['placeName']['default']), nick=ascii_name(x['teamCommonName']['default']),
                       conf='east' if x['conferenceAbbrev'] == 'E' else 'west')
    return info

def arena(team, season):
    for g in get(f'{API}club-schedule-season/{team}/{season}')['games']:
        if g['gameType'] == 2 and g['homeTeam']['abbrev'] == team:
            return ascii_name(g['venue']['default'])
    return ''

def unique_numbers(rows):
    """a number two wear: lines name them"""
    c = collections.Counter(r['num'] for r in rows); return c

def build(key, out):
    title, _, uni_season, season = SETS[key]
    os.makedirs(out, exist_ok=True)
    info = team_info()
    cart_teams = {r['team']: r for r in csv.DictReader(open(CART + 'teams.csv'))}
    teams = sorted(dressed[key], key=lambda t: (info[t]['city'], info[t]['nick']))
    T, P, Gs, Ls, Pics = [], [], [], [], []
    report = {}
    R = {t: roster(key, t) for t in teams}
    allG = [(t, p) for t in teams for p in R[t][0]]
    allF = [(t, p) for t in teams for p in R[t][1]]
    allD = [(t, p) for t in teams for p in R[t][2]]
    rat = {}
    for grp, pos in ((allF, 'F'), (allD, 'D')):
        rr = skater_ratings(key, [p for _, p in grp], pos)
        for (t, p), r in zip(grp, rr): rat[(t, p['id'])] = r
    starts = {}
    for t in teams:
        tot = {p['id']: p['starts'] for p in R[t][0]}
        for p in R[t][0]: starts[p['id']] = (tot[p['id']], sum(tot.values()))
    gr = goalie_ratings(key, [p for _, p in allG], starts)
    for (t, p), r in zip(allG, gr): rat[(t, p['id'])] = r
    def num(p):
        L = landing(p['id'])
        n = collections.Counter([x for x in p['nums'] if x]).most_common(1)
        return n[0][0] if n else (L.get('sweaterNumber') or 0)
    def nm(p):
        L = landing(p['id']); return ascii_name(f"{L['firstName']['default']} {L['lastName']['default']}")[:24]
    for t in teams:
        G, F, D = R[t]
        tr = team_ratings(key, t); ct = cart_teams[ART[t]]
        T.append(dict(team=t, city=info[t]['city'], nickname=info[t]['nick'], arena=arena(t, season)[:26], conference=info[t]['conf'],
                      art=ART[t], songs=ct['songs'], banner='', **tr))
        for p in G: Gs.append([t, num(p), nm(p)] + [int(x) for x in rat[(t, p['id'])]])
        for grp, pos in ((F, 'F'), (D, 'D')):
            for p in grp:
                L = landing(p['id']); ps = {'C': 'C', 'L': 'LW', 'R': 'RW'}.get(L.get('position'), 'F')
                P.append([t, ps if pos == 'F' else 'D', num(p), nm(p)] + [int(x) for x in rat[(t, p['id'])]])
        allp = G + F + D
        nums = collections.Counter(num(p) for p in allp)
        def ref(p): return nm(p) if nums[num(p)] > 1 else num(p)
        lines = make_lines(G, F, D, key)
        g0 = G[0]
        for ln, L in lines.items():
            Ls.append([t, ln, ref(g0)] + [ref(L[s]) if L.get(s) else '' for s in ('LD', 'RD', 'LW', 'C', 'RW', 'X')])
        for i, p in enumerate(allp):                        # (no photo of him: the cartridge's stock picture)
            have = os.path.exists(os.path.join(out, 'art', 'photos', f"P{p['id']}.png"))
            Pics.append([t, ref(p), f"P{p['id']}" if have else ('NoPicGoalie1' if p in G else 'NoPicSkater1')])
        report[t] = dict(G=len(G), F=len(F), D=len(D))
    def w(fn, head, rows):
        with open(os.path.join(out, fn), 'w', newline='') as fh:
            c = csv.writer(fh); c.writerow(head); c.writerows(rows)
    w('teams.csv', 'team,city,nickname,arena,conference,art,rating,offense,defense,pp,pk,home,away,songs,banner'.split(','),
      [[x[k] for k in 'team city nickname arena conference art rating offense defense pp pk home away songs banner'.split()] for x in T])
    w('players.csv', ['team', 'pos', 'number', 'name'] + SK, P)
    w('goalies.csv', ['team', 'number', 'name'] + GK + ['start'], Gs)
    w('lines.csv', 'team,line,G,LD,RD,LW,C,RW,X'.split(','), Ls)
    w('pictures.csv', ['team', 'number', 'picture'], Pics)
    import uniforms, shutil                               # (the jerseys, nhluniforms.com's; the logos, nhl.com's)
    w('colours.csv', ['team', 'palette', 'colours'], [[t, n, ' '.join('%04X' % c for c in pal)] for t in teams for (_, n, pal) in uniforms.rows(uni_season, t, ART[t])])
    os.makedirs(os.path.join(out, 'art', 'logos'), exist_ok=True)
    for t in teams: shutil.copy(M + 'logos/' + ('current' if key == 'current' else '2025-26') + f'/{t}.png', os.path.join(out, 'art', 'logos', f'{t}.png'))
    open(os.path.join(out, 'rosters.ini'), 'w').write(f"# {title}: the NHL's own rosters and stats (api-web.nhle.com), made by tools/rosters-modern\nname = {title}\nplayoff_teams = 32\n")
    return report

if __name__ == '__main__':
    for key in sys.argv[1:] or SETS:
        r = build(key, M + 'sets/' + SETS[key][1])
        print(key, sum(v['G'] + v['F'] + v['D'] for v in r.values()), 'players')
