#!/usr/bin/env python3
"""Translate the season code of the SEASON=1 ROM (NHL94Genesis src/season) to C, instruction by instruction.

Inputs: the season build's listing and image (output/obj/'nhl94 .lst', output/nhl94-season.bin) and the retail
build's listing (the cartridge's addresses, which the port reads its data by). Output: mods/season/season_gen.c and
mods/season/season_gen.h.

Each 68000 instruction becomes C on a register file (season_cpu S: d0-d7, a0-a7, X N Z V C) and the machine's
memory (s_r8 ... s_w32: work RAM, save RAM, the VDP, the cartridge, the season's own data). Routines joined by
falling through or branching are one C function with an entry switch; jsr / bsr call it with a return address
pushed on the 68000 stack in work RAM, as the cartridge does. A call to a cartridge routine goes to its C
(mods/season/season_rt.c R_<name>), with the inline data after the call (String ...) passed by its address.

Addresses: the season's labels move from $100000+ to SEASON_DELTA above (past the roster sets' art), the
cartridge's labels to the retail cartridge's (the port's ROM), work RAM and save RAM stay.

A 6th argument, 32, translates the LEAGUE=32 build (the season with a roster set's 32 teams) beside the first:
mods/season/season32_gen.c/.h, its routines sg32_*, its addresses SEASON32_DELTA above (apart from the first's), the places
an extension acts by the first's SA_ names, and season32_sx: each of its routines by the first's SX_ address."""
import re, sys, struct, bisect, os
sys.path.insert(0, os.path.dirname(__file__))
import lst, m68k, scan

DELTA = 0x800000
LO = 0x100000
# the places an extension built on the game may act (native/ext.h ext_season_at): (routine, 0) its first instruction,
# (routine, 1) its first rts, the routine's own registers as it returns
EXT_AT = [('PickSeasonStartDay', 0), ('ReadDayGames', 1), ('SeasonGameStart', 0),
          # the season's screens as each is set up and drawn, and each wait for a pad (an extension that draws them its own way
          # follows them: which screen is up and what it shows, the registers as the cartridge's code has them there)
          ('SeasonSetup', 0), ('DrawSeasonSetup', 0), ('SeasonOptions', 0), ('SeasonOptionsGfx', 0), ('DrawSeasonMenu', 0), ('ReadSeasonMenuPad', 0),
          ('MenuPlayUntil', 0), ('PrintAutoplayDay', 0), ('AutoplayCancel', 0), ('AutoplayMessage', 0),
          ('StandingsScreen', 0), ('DrawStandings', 0), ('ReadStandingsPad', 0),
          ('CalendarScreen', 0), ('DrawCalendar', 0), ('ReadCalendarPad', 0),
          ('GamesToday', 0), ('DrawGamesToday', 0), ('ReadGamesTodayPad', 0),
          ('HighlightsScreen', 0), ('DrawHighlightPage', 0), ('ReadHighlightsPad', 0),
          ('SeasonHLApply', 0), ('SeasonHLApply', 1),   # (the highlights' changed results being saved: a league copy keeps them)
          ('LeagueLeadersScreen', 0), ('DrawLeaderRows', 0), ('ReadLeadersPad', 0),
          ('SeasonTeamStatsRun', 0), ('PrintSeasonTeamStats', 0),
          ('SeasonStatsList', 0), ('DrawSeasonStatsList', 0), ('SeasonStatsListScroll', 0)]
# data of the season's an extension reads (its address in the port: SD_<name>)
SUBST = ['Teamblocksmap', 'CalOpponentMap', 'CalMonthMap']   # (0 1 2: season_subst's)
SUBST_ALIAS = {'SeasonTeamblocks': 'Teamblocksmap'}
NATIVE = {'SeasonSetupMenu': 'GameSetUpMenu'}   # (season labels the port runs natively: a call goes to R_<the port's name>)
SKIP_RANGE = ('BootInfo', 'ModsRomEnd')   # (not translated: the bootinfo mod's boot pages, the cartridge's start; the port has its own)
NATIVE_RANGE = ('SeasonSetupMenu', 'SeasonTicker')   # (not translated: setupmenu94.asm, the menu with each Play Mode's lines; src/optsetup.c hides them)   # (the season mod's own names for the same art: equ Teamblocksmap)
EXT_DATA = ['SeasonSchedule', 'SeasonScheduleEndAt', 'StandingsGroup0', 'StandingsGroup1', 'StandingsGroup2', 'StandingsGroup3', 'SeasonFormat',
            'SeasonDayBase', 'CalendarFirstXTbl', 'CalendarFirstDayTbl', 'CalMonthFrames', 'CalMonthMap', 'CalOpponentMap']   # (SeasonScheduleEndAt: LEAGUE=32 only)

V = ''                                      # ('' the season; '32' the LEAGUE=32 build, beside it)

def main(season_lst, season_bin, retail_lst, out_c, out_h, variant=''):
    global DELTA, V
    V = variant
    if V: DELTA = 0xA00000
    canon = set()
    if V:                                     # (the first translation's names: SX_ and R_ already declared there)
        for l in open(os.path.join(os.path.dirname(out_h), 'season_gen.h')):
            m = re.match(r'#define SX_(\w+) ', l) or re.match(r'void (R_\w+)\(', l)
            if m: canon.add(m.group(1))
    L = lst.parse(season_lst)
    rom = open(season_bin, 'rb').read()
    hi = max(a for a, t, m, v in L if v is None) + 2
    hi = min(hi, len(rom))
    lab, equ = lst.symbols(L)
    rlab, requ = lst.symbols(lst.parse(retail_lst))
    C = scan.code_lines(L, LO, hi)
    if all(n in lab for n in NATIVE_RANGE):                  # (the season mod's own setup menu: the port has its own, run natively)
        s0, e0 = (lab[n] for n in NATIVE_RANGE)
        C = [c for c in C if not s0 <= c[0] < e0]
    if all(n in lab for n in SKIP_RANGE):                    # (the bootinfo mod's boot pages, past the season's code: never called from it)
        s0, e0 = (lab[n] for n in SKIP_RANGE)
        C = [c for c in C if not s0 <= c[0] < e0]
    INS = {a: m68k.decode(rom, a) for a, _, _ in C}
    TEXT = {a: t for a, t, _ in C}
    CODE = sorted(INS)
    byaddr = {}
    for n, a in sorted(lab.items()):
        byaddr.setdefault(a, []).append(n)
    season_labels = {n for n, a in lab.items() if a >= LO}

    def nextcode(a):
        j = bisect.bisect_right(CODE, a)
        return CODE[j] if j < len(CODE) else None

    def name_at(a):
        ns = byaddr.get(a)
        return ns[0] if ns else None

    # ---- relocation of the operands' numbers ----
    def split_ops(text):
        t = text.split(';')[0].strip()
        parts = t.split(None, 1)
        MN = {'move', 'movea', 'movem', 'moveq', 'clr', 'lea', 'pea', 'jsr', 'jmp', 'bsr', 'bra', 'rts', 'rte', 'addq', 'subq', 'add', 'adda',
              'addi', 'sub', 'suba', 'subi', 'cmp', 'cmpa', 'cmpi', 'tst', 'btst', 'bset', 'bclr', 'bchg', 'and', 'andi', 'or', 'ori', 'eor',
              'eori', 'not', 'neg', 'ext', 'swap', 'exg', 'asl', 'asr', 'lsl', 'lsr', 'rol', 'ror', 'mulu', 'muls', 'divu', 'divs', 'nop',
              'dbf', 'dbra', 'st', 'sf', 'slt', 'sgt', 'seq', 'sne', 'dc'}
        if parts and parts[0].split('.')[0].lower() not in MN and not re.match(r'(?i)^(b|db|s)(hi|ls|cc|cs|ne|eq|vc|vs|pl|mi|ge|lt|gt|le|lo|hs)$', parts[0].split('.')[0]):
            parts = parts[1].split(None, 1) if len(parts) > 1 else []
        if len(parts) < 2: return []
        s = parts[1]
        out, cur, depth, q = [], '', 0, False
        for ch in s:
            if ch == "'": q = not q
            if not q and ch == '(': depth += 1
            if not q and ch == ')': depth -= 1
            if ch == ',' and depth == 0 and not q:
                out.append(cur.strip()); cur = ''
            else:
                cur += ch
        if cur.strip(): out.append(cur.strip())
        return out

    unrel = []
    lowref = []
    def reloc(val, optext, where):
        """the port's number for an absolute operand: labels named in its text moved"""
        for a, b in SUBST_ALIAS.items(): optext = re.sub(r'\b%s\b' % a, b, optext or '')   # (an equ of a label: the label's)
        ids = re.findall(r'(?<![\w.$%])([A-Za-z_][\w]*)', optext or '')
        labs = [i for i in ids if i in lab and i not in equ]
        if not labs:
            if LO <= val < hi and re.search(r'(?<![\w])\.[A-Za-z_]\w*', optext or ''):
                return (val + DELTA) & 0xFFFFFFFF            # (a local label)
            if LO <= val < hi: unrel.append((where, optext, val))
            elif 0x200 <= val < LO and (optext or '').startswith('#') is False and re.search(r'[A-Za-z_]', optext or ''): lowref.append((where, optext, val))
            return val
        if len(labs) == 2 and re.search(r'\b%s\s*-\s*%s\b' % (labs[0], labs[1]), optext) or len(labs) == 2 and re.search(r'\b%s\s*-\s*%s\b' % (labs[1], labs[0]), optext):
            return val                                    # (a difference of two labels)
        if len(labs) != 1:
            raise ValueError('%X: labels %s in %s' % (where, labs, optext))
        n = labs[0]
        if lab[n] >= LO:
            return (val + DELTA) & 0xFFFFFFFF
        if n not in rlab:
            raise ValueError('%X: %s not in the retail build' % (where, n))
        return (val + rlab[n] - lab[n]) & 0xFFFFFFFF

    # ---- groups: routines joined by falling through or branches ----
    par = {a: a for a in CODE}
    def find(x):
        while par[x] != x:
            par[x] = par[par[x]]; x = par[x]
        return x
    def target(i):
        if i.op in ('jsr', 'jmp'):
            e = i.ops[0]
            return e.val if e.mode in ('absl', 'absw', 'pcd') else None
        return getattr(i, 'target', None)
    for a in CODE:
        i = INS[a]
        t = target(i)
        if i.op not in ('rts', 'rte', 'bra', 'jmp'):
            nc = nextcode(a)
            if nc is not None: par[find(a)] = find(nc)
        if i.op not in ('jsr', 'bsr') and t is not None and LO <= t < hi and t in par:
            par[find(a)] = find(t)
    groups = {}
    for a in CODE:
        groups.setdefault(find(a), []).append(a)
    gid = {}
    gname = {}
    for k, (root, addrs) in enumerate(sorted(groups.items(), key=lambda x: x[1][0])):
        for a in addrs: gid[a] = k
        gname[k] = 'sg%s_%s' % (V, name_at(addrs[0]) or '%X' % addrs[0])
    # entries: every labelled code address, and every call target
    entries = {}
    for a in CODE:
        if name_at(a) and not name_at(a).startswith('.'): entries.setdefault(gid[a], []).append(a)
    for a in CODE:
        t = target(INS[a])
        if INS[a].op in ('jsr', 'bsr', 'jmp') and t is not None and LO <= t < hi and t in INS:
            if t not in entries.setdefault(gid[t], []): entries[gid[t]].append(t)
    # jump tables: a code address in a dc.l (dc.l .goalie,.defense,... called through a register) is an entry too
    for addr, text, macro, val in L:
        if not (LO <= addr < hi): continue
        m = re.match(r'^(?:[A-Za-z_.@][\w.@]*:?)?\s+dc\.l\s+(.*)$', text.split(';')[0], re.I)
        if not m: continue
        for n2 in range(len(m.group(1).split(','))):
            t = struct.unpack('>I', rom[addr + 4 * n2:addr + 4 * n2 + 4])[0]
            if t in INS and t not in entries.setdefault(gid[t], []): entries[gid[t]].append(t)
    for k in entries: entries[k].sort()
    entry_no = {}
    for k, es in entries.items():
        for n, a in enumerate(es): entry_no[a] = n
    # branch targets within a group need C labels
    labels_needed = set(entry_no)
    for a in CODE:
        t = target(INS[a])
        if t is not None and LO <= t < hi: labels_needed.add(t)

    # busy loops polling what a vblank changes (Vcount, a fade's flags): the port waits for the next vblank there
    WRITERS = {'move', 'clr', 'add', 'sub', 'and', 'or', 'eor', 'addi', 'subi', 'andi', 'ori', 'eori', 'addq', 'subq', 'neg',
               'not', 'bset', 'bclr', 'bchg', 'st', 'sf', 'asl', 'asr', 'lsl', 'lsr', 'movem', 'pea'}
    POLL = set()
    for a in CODE:
        i = INS[a]
        t = getattr(i, 'target', None)
        if t is None or t > a or i.op in ('bsr',) or i.op.startswith('db') or t not in INS: continue
        body = [c for c in CODE if t <= c <= a]
        if len(body) > 6: continue
        if any(INS[c].op in ('jsr', 'bsr', 'jmp', 'rts', 'rte') for c in body): continue
        memw = any(INS[c].op in WRITERS and INS[c].ops and INS[c].ops[-1].mode not in ('d', 'a') for c in body)
        if memw: continue
        if any(e.mode in ('absw', 'absl') and ((e.val & 0xFFFFFF) >= 0xFF0000 or 0xC00000 <= (e.val & 0xFFFFFF) < 0xC00010)
               for c in body for e in INS[c].ops):
            POLL.add(a)

    retail_called = {}
    out = []
    w = out.append

    def sz_of(i): return i.size or 4
    MASK = {1: '0xFFu', 2: '0xFFFFu', 4: '0xFFFFFFFFu'}

    def ea_addr(e, sz, ops_text, k, pc):
        """(statements, C address) for a memory operand; side effects of (An)+ / -(An) in the statements"""
        step = 2 if (sz == 1 and e.reg == 7) else sz
        if e.mode == 'ind': return [], 'S.a[%d]' % e.reg
        if e.mode == 'post': return ['ea%d = S.a[%d]; S.a[%d] += %d;' % (k, e.reg, e.reg, step)], 'ea%d' % k
        if e.mode == 'pre': return ['S.a[%d] -= %d; ea%d = S.a[%d];' % (e.reg, step, k, e.reg)], 'ea%d' % k
        if e.mode == 'disp': return [], '(S.a[%d] + (uint32_t)%d)' % (e.reg, e.val)
        if e.mode in ('idx', 'pcx'):
            xr = 'S.%s[%d]' % e.xreg
            x = xr if e.xlong else '(uint32_t)(int16_t)%s' % xr
            base = 'S.a[%d] + (uint32_t)%d' % (e.reg, e.val) if e.mode == 'idx' else '0x%Xu' % ((e.val + DELTA) & 0xFFFFFFFF)
            return [], '(%s + %s)' % (base, x)
        if e.mode in ('absw', 'absl'):
            v = reloc(e.val, ops_text[k] if k < len(ops_text) else '', pc)
            return [], '0x%Xu' % (v & 0xFFFFFFFF)
        if e.mode == 'pcd':
            return [], '0x%Xu' % ((e.val + DELTA) & 0xFFFFFFFF)
        raise ValueError(e.mode)

    def rd(e, sz, ops_text, k, pc, pre):
        if e.mode == 'd': return '(S.d[%d] & %s)' % (e.reg, MASK[sz])
        if e.mode == 'a': return '(S.a[%d] & %s)' % (e.reg, MASK[sz])
        if e.mode == 'imm':
            v = reloc(e.val, ops_text[k] if k < len(ops_text) else '', pc) if sz == 4 else e.val
            m = re.match(r'#\s*(\w+)(?:\+(\$[0-9A-Fa-f]+|\d+))?\s*$', ops_text[k] if k < len(ops_text) else '')
            name = SUBST_ALIAS.get(m.group(1), m.group(1)) if m else None
            if sz == 4 and name in SUBST:   # (art the port makes for a roster set: mods/season/season_teams.c season_subst)
                off = int(m.group(2)[1:], 16) if m.group(2) and m.group(2)[0] == '$' else int(m.group(2) or 0)
                return 'season_subst(%d, 0x%Xu, %du)' % (SUBST.index(name), (v - off) & 0xFFFFFFFF, off)
            return '0x%Xu' % (v & int(MASK[sz][:-1], 16))
        st, ad = ea_addr(e, sz, ops_text, k, pc)
        pre += st
        if ad.startswith('ea'): return 's_r%d(%s)' % (sz * 8, ad)
        pre.append('ea%d = %s;' % (k, ad))
        return 's_r%d(ea%d)' % (sz * 8, k)

    def wr(e, sz, val, pre_addr_known=False, k=1):
        if e.mode == 'd':
            if sz == 4: return 'S.d[%d] = %s;' % (e.reg, val)
            return 'S.d[%d] = (S.d[%d] & ~%s) | ((%s) & %s);' % (e.reg, e.reg, MASK[sz], val, MASK[sz])
        if e.mode == 'a': return 'S.a[%d] = %s;' % (e.reg, val)
        return 's_w%d(ea%d, %s);' % (sz * 8, k, val)

    def addr_for_write(e, sz, ops_text, k, pc, pre):
        if e.mode in ('d', 'a'): return
        st, ad = ea_addr(e, sz, ops_text, k, pc)
        pre += st
        if not ad.startswith('ea'): pre.append('ea%d = %s;' % (k, ad))

    def cond(c):
        return {'t': '1', 'f': '0', 'hi': '(!S.c && !S.z)', 'ls': '(S.c || S.z)', 'cc': '!S.c', 'cs': 'S.c', 'ne': '!S.z', 'eq': 'S.z',
                'vc': '!S.v', 'vs': 'S.v', 'pl': '!S.n', 'mi': 'S.n', 'ge': '(S.n == S.v)', 'lt': '(S.n != S.v)',
                'gt': '(!S.z && S.n == S.v)', 'le': '(S.z || S.n != S.v)'}[c]

    def goto(t, cur_g):
        if t in INS and gid[t] == cur_g: return 'goto L_%X;' % t
        raise ValueError('branch out of group %X' % t)

    def call_season(t, ret):
        return ('{ uint32_t sp0 = S.a[7]; S.a[7] -= 4; s_w32(S.a[7], 0x%Xu); %s(%d); if (S.a[7] != sp0) season_stack_fault(0x%Xu); }'
                % ((ret + DELTA) & 0xFFFFFFFF, gname[gid[t]], entry_no[t], ret))

    def retail_name(t):
        n = name_at(t)
        n = NATIVE.get(n, n)
        if n is None: raise ValueError('no retail name at %X' % t)
        return n

    def emit(a, g):
        i = INS[a]
        txt = TEXT[a]
        ot = split_ops(txt)
        sz = sz_of(i)
        op = i.op
        pre = []
        body = []
        S = body.append
        nxt = a + i.length
        if op in ('move', 'movea'):
            src = rd(i.ops[0], sz, ot, 0, a, pre)
            d = i.ops[1]
            if op == 'movea':
                v = '(uint32_t)(int16_t)%s' % src if sz == 2 else src
                pre.append('S.a[%d] = %s;' % (d.reg, v))
            else:
                pre.append('s = %s;' % src)
                addr_for_write(d, sz, ot, 1, a, pre)
                pre.append(wr(d, sz, 's'))
                pre.append('f_logic(%d, s);' % sz)
        elif op == 'moveq':
            pre.append('S.d[%d] = 0x%Xu; f_logic(4, S.d[%d]);' % (i.ops[1].reg, i.ops[0].val, i.ops[1].reg))
        elif op == 'clr':
            d = i.ops[0]
            addr_for_write(d, sz, ot, 0 if False else 1, a, pre) if False else None
            if d.mode in ('d', 'a'):
                pre.append(wr(d, sz, '0'))
            else:
                st, ad = ea_addr(d, sz, ot, 0, a); pre += st
                if not ad.startswith('ea'): pre.append('ea0 = %s;' % ad)
                pre.append('s_w%d(ea0, 0);' % (sz * 8))
            pre.append('S.n = 0; S.z = 1; S.v = 0; S.c = 0;')
        elif op in ('tst',):
            pre.append('s = %s; f_logic(%d, s);' % (rd(i.ops[0], sz, ot, 0, a, pre), sz))
        elif op in ('add', 'sub', 'and', 'or', 'eor', 'cmp', 'addi', 'subi', 'andi', 'ori', 'eori', 'cmpi', 'addq', 'subq',
                    'adda', 'suba', 'cmpa'):
            base = op.rstrip('iq') if op not in ('ori', 'eori', 'andi', 'cmpi', 'addi', 'subi') else op[:-1]
            if op in ('adda', 'suba', 'cmpa'): base = op
            d = i.ops[1]
            if d.mode in ('ccr', 'sr'):
                v = i.ops[0].val
                fn = {'ori': '|', 'andi': '&', 'eori': '^'}[op]
                pre.append('season_ccr_op(\'%s\', 0x%Xu, %d);' % (fn, v, 1 if d.mode == 'sr' else 0))
            else:
                src = rd(i.ops[0], sz, ot, 0, a, pre)
                pre.append('s = %s;' % src)
                if base in ('adda', 'suba', 'cmpa'):
                    sv = '(uint32_t)(int16_t)s' if sz == 2 else 's'
                    if base == 'adda': pre.append('S.a[%d] += %s;' % (d.reg, sv))
                    elif base == 'suba': pre.append('S.a[%d] -= %s;' % (d.reg, sv))
                    else: pre.append('f_cmp(4, %s, S.a[%d]);' % (sv, d.reg))
                elif d.mode == 'a':                        # (addq / subq to An: all 32 bits, no flags)
                    pre.append('S.a[%d] %s= s;' % (d.reg, '+' if base == 'add' else '-'))
                else:
                    if d.mode == 'd':
                        dv = '(S.d[%d] & %s)' % (d.reg, MASK[sz])
                    else:
                        st, ad = ea_addr(d, sz, ot, 1, a); pre += st
                        if not ad.startswith('ea'): pre.append('ea1 = %s;' % ad)
                        dv = 's_r%d(ea1)' % (sz * 8)
                    pre.append('d = %s;' % dv)
                    if base == 'cmp':
                        pre.append('f_cmp(%d, s, d);' % sz)
                    else:
                        if base == 'add': pre.append('r = f_add(%d, s, d);' % sz)
                        elif base == 'sub': pre.append('r = f_sub(%d, s, d);' % sz)
                        else:
                            pre.append('r = d %s s; f_logic(%d, r);' % ({'and': '&', 'or': '|', 'eor': '^'}[base], sz))
                        pre.append(wr(d, sz, 'r'))
        elif op in ('neg', 'not'):
            d = i.ops[0]
            if d.mode == 'd': dv = '(S.d[%d] & %s)' % (d.reg, MASK[sz])
            else:
                st, ad = ea_addr(d, sz, ot, 1, a); pre += st
                if not ad.startswith('ea'): pre.append('ea1 = %s;' % ad)
                dv = 's_r%d(ea1)' % (sz * 8)
            pre.append('d = %s;' % dv)
            pre.append('r = f_sub(%d, d, 0);' % sz if op == 'neg' else 'r = ~d; f_logic(%d, r);' % sz)
            pre.append(wr(d, sz, 'r'))
        elif op in ('btst', 'bset', 'bclr', 'bchg'):
            b = i.ops[0]
            d = i.ops[1]
            bits = 32 if d.mode == 'd' else 8
            bit = ('%d' % (b.val % bits)) if b.mode == 'imm' else '(S.d[%d] %% %d)' % (b.reg, bits)
            if d.mode == 'd':
                dv = 'S.d[%d]' % d.reg
            elif d.mode == 'imm':
                dv = '0x%Xu' % d.val
            else:
                st, ad = ea_addr(d, 1, ot, 1, a); pre += st
                if not ad.startswith('ea'): pre.append('ea1 = %s;' % ad)
                dv = 's_r8(ea1)'
            pre.append('d = %s; s = 1u << %s; S.z = !(d & s);' % (dv, bit))
            if op != 'btst':
                expr = {'bset': 'd | s', 'bclr': 'd & ~s', 'bchg': 'd ^ s'}[op]
                pre.append('S.d[%d] = %s;' % (d.reg, expr) if d.mode == 'd' else 's_w8(ea1, %s);' % expr)
        elif op in ('asl', 'asr', 'lsl', 'lsr', 'rol', 'ror', 'roxl', 'roxr'):
            c, d = i.ops
            cnt = '%du' % c.val if c.mode == 'imm' else '(S.d[%d] & 63)' % c.reg
            if d.mode == 'd':
                pre.append('r = s_%s(%d, %s, S.d[%d] & %s);' % (op, sz, cnt, d.reg, MASK[sz]))
                pre.append(wr(d, sz, 'r'))
            else:
                st, ad = ea_addr(d, 2, ot, 1, a); pre += st
                if not ad.startswith('ea'): pre.append('ea1 = %s;' % ad)
                pre.append('r = s_%s(2, 1u, s_r16(ea1)); s_w16(ea1, r);' % op)
        elif op in ('mulu', 'muls', 'divu', 'divs'):
            src = rd(i.ops[0], 2, ot, 0, a, pre)
            pre.append('s = %s;' % src)
            n = i.ops[1].reg
            if op == 'mulu': pre.append('S.d[%d] = (S.d[%d] & 0xFFFFu) * s; f_logic(4, S.d[%d]);' % (n, n, n))
            elif op == 'muls': pre.append('S.d[%d] = (uint32_t)((int32_t)(int16_t)S.d[%d] * (int32_t)(int16_t)s); f_logic(4, S.d[%d]);' % (n, n, n))
            else: pre.append('s_%s(%d, s, 0x%Xu);' % (op, n, a))
        elif op == 'ext':
            n = i.ops[0].reg
            if sz == 2: pre.append('S.d[%d] = (S.d[%d] & 0xFFFF0000u) | ((uint32_t)(int16_t)(int8_t)S.d[%d] & 0xFFFFu); f_logic(2, S.d[%d]);' % (n, n, n, n))
            else: pre.append('S.d[%d] = (uint32_t)(int32_t)(int16_t)S.d[%d]; f_logic(4, S.d[%d]);' % (n, n, n))
        elif op == 'swap':
            n = i.ops[0].reg
            pre.append('S.d[%d] = S.d[%d] << 16 | S.d[%d] >> 16; f_logic(4, S.d[%d]);' % (n, n, n, n))
        elif op == 'exg':
            x, y = i.ops
            pre.append('s = S.%s[%d]; S.%s[%d] = S.%s[%d]; S.%s[%d] = s;' % (x.mode, x.reg, x.mode, x.reg, y.mode, y.reg, y.mode, y.reg))
        elif op == 'lea':
            st, ad = ea_addr(i.ops[0], 4, ot, 0, a); pre += st
            pre.append('S.a[%d] = %s;' % (i.ops[1].reg, ad))
        elif op == 'pea':
            st, ad = ea_addr(i.ops[0], 4, ot, 0, a); pre += st
            pre.append('s = %s; S.a[7] -= 4; s_w32(S.a[7], s);' % ad)
        elif op == 'movem':
            e = i.ops[0]
            regs = [('d', r) for r in range(8)] + [('a', r) for r in range(8)]
            m = i.mask
            if i.tomem and e.mode == 'pre':
                pre.append('ea0 = S.a[%d];' % e.reg)
                for b in range(16):
                    if m & (1 << b):
                        rk, rn = regs[15 - b]
                        pre.append('ea0 -= %d; s_w%d(ea0, S.%s[%d]);' % (sz, sz * 8, rk, rn))
                pre.append('S.a[%d] = ea0;' % e.reg)
            else:
                if e.mode == 'post': pre.append('ea0 = S.a[%d];' % e.reg)
                else:
                    st, ad = ea_addr(e, sz, ot, 1, a); pre += st
                    pre.append('ea0 = %s;' % ad)
                for b in range(16):
                    if m & (1 << b):
                        rk, rn = regs[b]
                        if i.tomem: pre.append('s_w%d(ea0, S.%s[%d]); ea0 += %d;' % (sz * 8, rk, rn, sz))
                        elif sz == 2: pre.append('S.%s[%d] = (uint32_t)(int16_t)s_r16(ea0); ea0 += 2;' % (rk, rn))
                        else: pre.append('S.%s[%d] = s_r32(ea0); ea0 += 4;' % (rk, rn))
                if e.mode == 'post': pre.append('S.a[%d] = ea0;' % e.reg)
        elif op.startswith('s') and op[1:] in ('t', 'f', 'hi', 'ls', 'cc', 'cs', 'ne', 'eq', 'vc', 'vs', 'pl', 'mi', 'ge', 'lt', 'gt', 'le') and op not in ('swap', 'sub', 'subi', 'subq', 'suba'):
            d = i.ops[0]
            v = '(%s ? 0xFFu : 0u)' % cond(op[1:])
            if d.mode == 'd': pre.append(wr(d, 1, v))
            else:
                st, ad = ea_addr(d, 1, ot, 1, a); pre += st
                if not ad.startswith('ea'): pre.append('ea1 = %s;' % ad)
                pre.append('s_w8(ea1, %s);' % v)
        elif op == 'movetoccr':
            pre.append('s = %s; S.x = (s >> 4) & 1; S.n = (s >> 3) & 1; S.z = (s >> 2) & 1; S.v = (s >> 1) & 1; S.c = s & 1;' % rd(i.ops[0], 2, ot, 0, a, pre))
        elif op == 'movetosr':
            pre.append('season_set_sr(%s);' % rd(i.ops[0], 2, ot, 0, a, pre))
        elif op == 'movefromsr':
            d = i.ops[0]
            if d.mode == 'd': pre.append(wr(d, 2, 'season_get_sr()'))
            else:
                st, ad = ea_addr(d, 2, ot, 1, a); pre += st
                if not ad.startswith('ea'): pre.append('ea1 = %s;' % ad)
                pre.append('s_w16(ea1, season_get_sr());')
        elif op in ('bra',) or (op.startswith('b') and hasattr(i, 'target') and op != 'bsr'):
            t = i.target
            go = goto(t, g) if a not in POLL else '{ season_poll_wait(); %s }' % goto(t, g)
            if op == 'bra': pre.append(go)
            else: pre.append('if (%s) %s' % (cond(op[1:]), go))
        elif op.startswith('db'):
            n = i.ops[0].reg
            c = op[2:]
            pre.append('if (!%s) { S.d[%d] = (S.d[%d] & 0xFFFF0000u) | ((S.d[%d] - 1) & 0xFFFFu); if ((S.d[%d] & 0xFFFFu) != 0xFFFFu) %s }'
                       % (cond(c) if c != 'f' else '0', n, n, n, n, goto(i.target, g)))
        elif op in ('jsr', 'bsr', 'jmp'):
            t = target(i)
            cont = nextcode(a) if op != 'jmp' else None
            if t is None:                                  # (computed)
                e = i.ops[0]
                st, ad = ea_addr(e, 4, ot, 0, a); pre += st
                if op == 'jsr': pre.append('season_call(%s, 0x%Xu);' % (ad, (nxt + DELTA) & 0xFFFFFFFF))
                else: pre.append('season_jump(%s); return;' % ad)
            elif LO <= t < hi and name_at(t) not in NATIVE:
                if op == 'jmp': pre.append('%s(%d); return;' % (gname[gid[t]], entry_no[t]))
                else: pre.append(call_season(t, nxt))
            else:
                n = retail_name(t)
                retail_called[n] = retail_called.get(n, 0) + 1
                inline = cont is not None and cont != nxt
                arg = ('0x%Xu' % ((nxt + DELTA) & 0xFFFFFFFF)) if inline else ''
                if inline: retail_called['@inline:' + n] = cont - nxt
                if op == 'jmp': pre.append('R_%s(%s); S.a[7] += 4; return;' % (n, arg))
                else:
                    pre.append('R_%s(%s);' % (n, arg))
                    if inline: pre.append('goto L_%X;' % cont); labels_needed.add(cont)
        elif op == 'rts':
            pre.append('S.a[7] += 4; return;')
        elif op == 'rte':
            pre.append('S.a[7] += 6; return;')
        elif op == 'nop':
            pass
        else:
            raise ValueError('%X: %s not translated' % (a, op))
        return pre

    ext_at = {}
    for n, ret in EXT_AT:
        a0 = lab[n]
        a = a0 if not ret else next(c for c in CODE if c >= a0 and INS[c].op == 'rts')
        ext_at[a] = ('season_ext_at(SA_%s, %d);' % (n, ret)) if V else 'season_ext_at(0x%Xu, %d);' % ((a0 + DELTA) & 0xFFFFFFFF, ret)
    funcs = []
    for k in sorted(set(gid.values())):
        addrs = [a for a in CODE if gid[a] == k]
        lines = []
        es = entries.get(k, [])
        for a in addrs:
            code = emit(a, k)
            if a in ext_at: code = [ext_at[a]] + code
            lab_here = '' if a not in labels_needed else 'L_%X: ' % a
            nm = name_at(a)
            cmt = TEXT[a].split(';')[0].strip().replace('\t', ' ')
            cmt = re.sub(r'\s+', ' ', cmt).replace('*/', '* /')
            if nm and not nm.startswith('.'):
                lines.append('    /* %s */' % nm)
            lines.append('%s    %s   /* %06X %s */' % (lab_here, ' '.join(code) if code else ';', a, cmt))
        funcs.append((k, addrs, es, lines))

    # labels used only after the bodies were written (inline continuation): recompute
    H = []
    H.append('/* Generated by tools/season_xlat.py from the SEASON=1 build of NHL94Genesis (src/season). Do not edit. */')
    H.append('#pragma once')
    H.append('#include "season_cpu.h"')
    if V: H.append('#include "season_gen.h"')
    for n in sorted(k for k in retail_called if not k.startswith('@')):
        if 'R_' + n in canon: continue
        inl = '@inline:' + n in retail_called
        H.append('void R_%s(%s);%s' % (n, 'uint32_t data' if inl else 'void', '   /* (inline data after the call) */' if inl else ''))
    for k, addrs, es, lines in funcs:
        H.append('void %s(int entry);' % gname[k])
    H.append('/* the season\'s routines by name: a jsr to each (a return address pushed, popped by its rts) */')
    names = []
    for k, addrs, es, lines in funcs:
        for a in es:
            n = name_at(a) or 'X%X' % a
            if n.startswith('.'): n = 'X%X' % a
            names.append((n, k, entry_no[a], a))
            H.append('#define SX%s_%s 0x%Xu' % (V, n, (a + DELTA) & 0xFFFFFFFF))
    if not V:
        H.append('/* the places an extension may act (native/ext.h ext_season_at: the routine it names) and data it may read */')
        for n in dict.fromkeys(n for n, ret in EXT_AT):   # (a place hooked at its start and its return: one name)
            H.append('#define SA_%s 0x%Xu' % (n, (lab[n] + DELTA) & 0xFFFFFFFF))
    for n in EXT_DATA:
        if n in lab: H.append('#define SD%s_%s 0x%Xu' % (V, n, (lab[n] + DELTA) & 0xFFFFFFFF))
    if V:                                     # (its save RAM map and sizes: SQ32_ beside mods/season/season_equ_gen.h's SQ_)
        for n in sorted(equ):
            if re.match(r'(SR[A-Z]\w*|Save\w+|Season\w*Bytes|SeasonSaveEnd|SeasonHeaderSaveClear|League\w+|FreeAgent\w*Team)$', n) \
                    and isinstance(equ[n], int) and 0 <= equ[n] < 0x100000:
                H.append('#define SQ%s_%s 0x%Xu' % (V, n, equ[n]))
    H.append('#define SEASON%s_DELTA 0x%Xu' % (V, DELTA))
    H.append('#define SEASON%s_LO 0x%Xu' % (V, LO + DELTA))
    H.append('#define SEASON%s_HI 0x%Xu' % (V, hi + DELTA))
    Cc = []
    Cc.append('/* Generated by tools/season_xlat.py from the SEASON=1 build of NHL94Genesis (src/season). Do not edit. */')
    Cc.append('#include "season%s_gen.h"' % V)
    Cc.append('#pragma GCC diagnostic ignored "-Wunused-label"')
    Cc.append('#pragma GCC diagnostic ignored "-Wunused-but-set-variable"')
    Cc.append('#pragma GCC diagnostic ignored "-Wunused-variable"')
    for k, addrs, es, lines in funcs:
        Cc.append('')
        Cc.append('void %s(int entry)' % gname[k])
        Cc.append('{')
        Cc.append('    uint32_t ea0 = 0, ea1 = 0, s = 0, d = 0, r = 0;')
        Cc.append('    switch (entry) {')
        for a in es:
            Cc.append('    case %d: goto L_%X;' % (entry_no[a], a))
        Cc.append('    default: season_bad_entry(%d, entry); return;' % k)
        Cc.append('    }')
        for l in lines:
            m = re.match(r'L_([0-9A-F]+): ', l)
            if not m:
                # a label needed later (inline continuation)
                m2 = re.search(r'/\* ([0-9A-F]{6}) ', l)
                if m2 and int(m2.group(1), 16) in labels_needed and not l.lstrip().startswith('/*'):
                    l = 'L_%s: %s' % (m2.group(1).lstrip('0') or '0', l.lstrip())
                    l = re.sub(r'^L_([0-9A-F]+)', lambda mm: 'L_%X' % int(m2.group(1), 16), l)
            Cc.append(l)
        Cc.append('    season_fell_off(0x%Xu);' % addrs[-1])
        Cc.append('}')
    # the call table: address -> group, entry
    Cc.append('')
    Cc.append('const struct season_entry season%s_entries[] = {' % V)
    for n, k, e, a in sorted(names, key=lambda x: x[3]):
        Cc.append('    { 0x%Xu, %s, %d },   /* %s */' % ((a + DELTA) & 0xFFFFFFFF, gname[k], e, n))
    Cc.append('};')
    Cc.append('const unsigned season%s_nentries = %d;' % (V, len(names)))
    if V:                                     # (its routines by the first translation's addresses: SX_ -> SX32_)
        both = sorted(n for n, k, e, a in names if n in canon)
        Cc.append('const struct season_sx season%s_sx[] = {' % V)
        for n in both: Cc.append('    { SX_%s, SX%s_%s },' % (n, V, n))
        Cc.append('};')
        Cc.append('const unsigned season%s_nsx = %d;' % (V, len(both)))
    # the data: every byte of the season region that is not code nor a picture from NHL 95
    code_bytes = set()
    for a in CODE:
        code_bytes.update(range(a, a + INS[a].length))
    incbins = []
    for idx, (addr, text, macro, val) in enumerate(L):
        if LO <= addr < hi and re.match(r'\s+incbin\b', text.split(';')[0], re.I):
            # its end: the next line's address greater than addr
            j = idx + 1
            while j < len(L) and L[j][0] == addr: j += 1
            end = L[j][0] if j < len(L) else hi
            fn = re.search(r'([\w.]+)\s*$', text.split(';')[0].strip()).group(1)
            incbins.append((addr, end, fn))
    inc_bytes = set()
    for s0, e0, fn in incbins: inc_bytes.update(range(s0, e0))
    # data relocations: dc.l lines naming labels
    data = bytearray(rom[LO:hi])
    for idx, (addr, text, macro, val) in enumerate(L):
        if not (LO <= addr < hi): continue
        t = text.split(';')[0]
        m = re.match(r'^(?:[A-Za-z_.@][\w.@]*:?)?\s+dc\.l\s+(.*)$', t, re.I)
        if not m: continue
        for n2, item in enumerate(split_ops('x ' + m.group(1)) if False else [x.strip() for x in m.group(1).split(',')]):
            at = addr + 4 * n2
            v = struct.unpack('>I', rom[at:at + 4])[0]
            nv = reloc(v, item, at)
            data[at - LO:at - LO + 4] = struct.pack('>I', nv & 0xFFFFFFFF)
    chunks = []
    cur = None
    for o in range(LO, hi):
        keep = o not in code_bytes and o not in inc_bytes
        if keep:
            if cur is None: cur = [o, bytearray()]
            cur[1].append(data[o - LO])
        elif cur is not None:
            chunks.append(cur); cur = None
    if cur: chunks.append(cur)
    # merge chunks with small gaps (zeros between)
    merged = []
    for c in chunks:
        if merged and c[0] - (merged[-1][0] + len(merged[-1][1])) < 16:
            gap = c[0] - (merged[-1][0] + len(merged[-1][1]))
            merged[-1][1] += bytes(gap) + c[1]
        else: merged.append(c)
    Cc.append('')
    Cc.append('/* the season\'s data (strings, tables): its bytes at their addresses (+SEASON_DELTA); the code\'s bytes are not kept */')
    for n2, (s0, b) in enumerate(merged):
        Cc.append('static const uint8_t sd_%X[%d] = {' % (s0, len(b)))
        for o in range(0, len(b), 24):
            Cc.append('    ' + ', '.join('0x%02X' % x for x in b[o:o + 24]) + ',')
        Cc.append('};')
    Cc.append('const struct season_data season%s_data[] = {' % V)
    for s0, b in merged:
        Cc.append('    { 0x%Xu, %d, sd_%X },' % (s0 + DELTA, len(b), s0))
    Cc.append('};')
    Cc.append('const unsigned season%s_ndata = %d;' % (V, len(merged)))
    Cc.append('/* the pictures from NHL 95 (src/season incbin): at their addresses, from the NHL 95 ROM (tools/extractSeasonAssets.js spans) */')
    Cc.append('const struct season_pic season%s_pics[] = {' % V)
    for s0, e0, fn in incbins:
        Cc.append('    { 0x%Xu, %d, "%s" },' % (s0 + DELTA, e0 - s0, fn))
    Cc.append('};')
    Cc.append('const unsigned season%s_npics = %d;' % (V, len(incbins)))
    if not V:
        H.append('struct season_entry { uint32_t addr; void (*fn)(int); int entry; };')
        H.append('struct season_data { uint32_t addr; uint32_t size; const uint8_t *bytes; };')
        H.append('struct season_pic { uint32_t addr; uint32_t size; const char *file; };')
        H.append('struct season_sx { uint32_t sx, at; };   /* (a routine of the LEAGUE=32 translation by the first\'s SX_ address) */')
    H.append('extern const struct season_entry season%s_entries[]; extern const unsigned season%s_nentries;' % (V, V))
    H.append('extern const struct season_data season%s_data[]; extern const unsigned season%s_ndata;' % (V, V))
    H.append('extern const struct season_pic season%s_pics[]; extern const unsigned season%s_npics;' % (V, V))
    if V: H.append('extern const struct season_sx season%s_sx[]; extern const unsigned season%s_nsx;' % (V, V))
    open(out_c, 'w').write('\n'.join(Cc) + '\n')
    open(out_h, 'w').write('\n'.join(H) + '\n')
    print('%d busy loops wait for a vblank' % len(POLL))
    print('%d instructions, %d functions, %d entries, %d retail routines, %d data chunks (%d bytes), %d pictures'
          % (len(CODE), len(funcs), len(names), len([k for k in retail_called if not k.startswith('@')]), len(merged),
             sum(len(b) for s0, b in merged), len(incbins)))
    for u in unrel[:40]:
        print('unrelocated season-range number: %X %s %X' % u)
    print('unrelocated', len(unrel))
    import collections
    for o in sorted(collections.Counter(re.sub(r'\(\w+\)', '', x[1]) for x in lowref).items()): print('low', o)

if __name__ == '__main__':
    main(*sys.argv[1:7])
