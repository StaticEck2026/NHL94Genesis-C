"""The sets' lines: who plays with whom.
  Current:          DailyFaceoff's line combinations of today (dfo.py, W/dfo.json).
  Opening/Deadline: the NHL's shift charts of the set's games (api.nhle.com/stats/rest/en/shiftcharts):
                    forwards who share the most 5-on-5 ice make a line, likewise the D pairs; the
                    five (four) most often on the ice together on the power play (penalty kill) a unit.
Both give 4 forward lines, 3 D pairs, 2 PP units, 2 PK units. The rows written to lines.csv:
SC1/SC2/CHK = F1+D1, F2+D2, F3+D3 (so the cartridge's three lines are the real top three, and
NHL 95 PC lines mode gets its 3 D pairs and first 3 forward lines from them), F4 = the fourth
forward line, PP1 PP2 PK1 PK2, and L8 (the cartridge's spare) = F4+D3. A player the source names
who is not on the set's roster is replaced by the best one left (by time on ice)."""
import collections, itertools, json, os, re, unicodedata
from fetch import get, API

def _norm(s):
    s = unicodedata.normalize('NFKD', s)
    return re.sub(r'[^a-z]', '', ''.join(c for c in s if not unicodedata.combining(c)).lower())

def _sec(s):
    m, x = s.split(':'); return int(m) * 60 + int(x)

# ---- shift charts ------------------------------------------------------------------------------------
def _game(gid, team):
    """per second of the game: our skaters on the ice, and the other side's count"""
    b = get(f'{API}gamecenter/{gid}/boxscore')
    goalies = {p['playerId'] for side in ('homeTeam', 'awayTeam') for p in b['playerByGameStats'][side]['goalies']}
    sh = get(f'https://api.nhle.com/stats/rest/en/shiftcharts?cayenneExp=gameId={gid}')['data']
    n = 5 * 1200
    ours = [set() for _ in range(n)]; theirs = [0] * n
    for s in sh:
        if s.get('typeCode') != 517 or not s.get('startTime') or not s.get('endTime') or s['playerId'] in goalies: continue
        base = (s['period'] - 1) * 1200
        a, e = base + _sec(s['startTime']), base + _sec(s['endTime'])
        for i in range(max(0, a), min(n, e)):
            if s['teamAbbrev'] == team: ours[i].add(s['playerId'])
            else: theirs[i] += 1
    return ours, theirs

def from_shifts(key, team, games, F, D):
    fid = {p['id'] for p in F}; did = {p['id'] for p in D}
    pair = collections.Counter(); es = collections.Counter(); pp = collections.Counter(); pk = collections.Counter()
    for g in games:
        ours, theirs = _game(g['game'], team)
        for on, th in zip(ours, theirs):
            k = len(on)
            if k == 5 and th == 5:
                for p in on: es[p] += 1
                for a, b in itertools.combinations(sorted(on), 2): pair[a, b] += 1
            elif k == 5 and 3 <= th < 5: pp[frozenset(on)] += 1
            elif k == 4 and th == 5: pk[frozenset(on)] += 1
    def together(grp): return sum(pair[a, b] for a, b in itertools.combinations(sorted(grp), 2))
    def groups(ids, size, count):
        left = set(ids); out = []
        for _ in range(count):
            if len(left) < size: break
            best = max(itertools.combinations(sorted(left), size), key=lambda c: (together(c), sum(es[p] for p in c)))
            out.append(list(best)); left -= set(best)
        return sorted(out, key=lambda c: -sum(es[p] for p in c))
    def units(cnt, size):
        top = [set(u) for u, _ in cnt.most_common()]
        u1 = top[0] if top else set()
        u2 = next((u for u in top[1:] if len(u & u1) <= size // 2), top[1] if len(top) > 1 else set())
        return [list(u1), list(u2)]
    fl = groups(fid, 3, 4); dp = groups(did, 2, 3)
    return dict(F=fl, D=dp, PP=units(pp, 5), PK=units(pk, 4), G=None)

# ---- DailyFaceoff ------------------------------------------------------------------------------------
_dfo = None
def from_dfo(team, G, F, D, name_of, num_of):
    global _dfo
    if _dfo is None: _dfo = json.load(open(os.environ.get('ROSTERS_MODERN_WORK', 'out/rosters-modern') + '/dfo.json'))
    allp = G + F + D
    full = {_norm(name_of(p)): p['id'] for p in allp}
    last = collections.defaultdict(list)
    for p in allp: last[_norm(name_of(p).split()[-1])].append(p)
    missing = []; hurt = set()
    def find(x):
        if _norm(x['name']) in full: return full[_norm(x['name'])]
        c = last.get(_norm(x['name'].split()[-1]), [])
        c2 = [p for p in c if num_of(p) == x['num']] or (c if len(c) == 1 else [])
        if c2: return c2[0]['id']
        if x['group'] != 'ir' and x['name'] not in missing: missing.append(x['name'])
    grp = collections.defaultdict(list)
    order = {'lw': 0, 'c': 1, 'rw': 2, 'ld': 0, 'rd': 1}
    for x in sorted(_dfo[team]['players'], key=lambda x: order.get(x['pos'], 9)):
        pid = find(x)
        if x['group'] == 'ir':
            if pid: hurt.add(pid)
            continue
        grp[x['group']].append(pid)
    g1 = next((find(x) for x in _dfo[team]['players'] if x['pos'] == 'g1'), None)
    return dict(F=[grp[f'f{i}'] for i in range(1, 5)], D=[grp[f'd{i}'] for i in range(1, 4)],
                PP=[grp['pp1'], grp['pp2']], PK=[grp['pk1'], grp['pk2']], G=g1, missing=missing, hurt=hurt,
                ordered=True)

# ---- the rows ----------------------------------------------------------------------------------------
def rows(src, G, F, D, pos_of, shoots_left, toi_of):
    """src's groups (lists of player ids, None where the source's player is not on the roster) as
    lines.csv rows of players: {line: {G, LD, RD, LW, C, RW, X}}"""
    by = {p['id']: p for p in G + F + D}
    isD = {p['id'] for p in D}
    hurt = src.get('hurt', set())                           # (the injured: the last to fill a gap)
    byToi = sorted(F + D, key=lambda p: (p['id'] in hurt, -toi_of(p)))
    Fs = [p for p in byToi if p['id'] not in isD]; Ds = [p for p in byToi if p['id'] in isD]
    # fill the gaps (a player the source names who isn't on the roster): the best left of that kind
    def fill(groups, size, pool):
        used = {i for g in groups for i in g if i}
        out = []
        for g in groups:
            g = [i for i in g if i and i in by][:size]
            for p in pool:
                if len(g) >= size: break
                if p['id'] not in used and p['id'] not in g: g.append(p['id']); used.add(p['id'])
            out.append(g)
        return out
    fl = fill(src['F'] + [[]] * (4 - len(src['F'])), 3, Fs)
    dp = fill(src['D'] + [[]] * (3 - len(src['D'])), 2, Ds)
    def unit(ids, size, pool):
        ids = [i for i in ids if i and i in by][:size]
        for p in pool:
            if len(ids) >= size: break
            if p['id'] not in ids: ids.append(p['id'])
        return ids
    def two(us, size):                                      # (a gap: first one who isn't on the other unit)
        return [unit(u, size, [p for p in Fs if p['id'] not in us[1 - k]] + Fs) for k, u in enumerate(us)]
    pp = two(src['PP'], 5); pk = two(src['PK'], 4)
    out = {}
    def slots(ids, ordered=False):
        ps = [by[i] for i in ids]
        ds = [p for p in ps if p['id'] in isD]; fs = [p for p in ps if p['id'] not in isD]
        L = {}
        if len(ds) >= 2:
            a, b = ds[0], ds[1]
            if not ordered and not shoots_left(a) and shoots_left(b): a, b = b, a
            L['LD'], L['RD'] = a, b; fs += ds[2:]
        elif ds:
            L['LD'] = ds[0]
        if ordered and len(fs) == 3: L['LW'], L['C'], L['RW'] = fs
        else:
            fs = list(fs)
            for slot, want in (('C', 'C'), ('LW', 'L'), ('RW', 'R')):
                c = [p for p in fs if pos_of(p) == want] or fs
                if c: L[slot] = c[0]; fs.remove(c[0])
            for slot in ('RD', 'LW', 'C', 'RW'):            # (a forward on the point, a PK unit's two)
                if slot not in L and fs: L[slot] = fs.pop(0)
        return L
    def extra(L, pool):
        used = {p['id'] for p in L.values() if p}
        return next((p for p in pool if p['id'] not in used), None)
    def line(name, ids, pool, ordered=False, fillpool=None):
        L = slots(ids, ordered)
        for slot in ('LW', 'C', 'RW', 'LD', 'RD'):          # (a PK unit has 4: its fifth is a spare)
            if slot not in L:
                L[slot] = extra(L, fillpool or Fs)
        L['X'] = extra(L, pool); out[name] = L
    o = src.get('ordered', False)
    line('SC1', dp[0] + fl[0], Fs, o); line('SC2', dp[1] + fl[1], Fs, o); line('CHK', dp[2] + fl[2], Fs, o)
    line('PP1', pp[0], Fs); line('PP2', pp[1], Fs)
    line('PK1', pk[0], Fs, fillpool=[by[i] for i in pk[1]] + Fs); line('PK2', pk[1], Fs, fillpool=[by[i] for i in pk[0]] + Fs)
    line('L8', dp[2] + fl[3], Fs, o)
    out['F4'] = {s: p for s, p in slots(fl[3], o).items() if s in ('LW', 'C', 'RW')}
    g = by.get(src.get('G')) if src.get('G') else None
    return out, (g or G[0])
