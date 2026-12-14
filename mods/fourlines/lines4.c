/* The Lines row (src/rules.h RULE_LINES): 3 lines, the cartridge's, or 4 lines, NHL 95 PC's (Abdul 2026-11-28: "pc style lines
 * (4 forward + 3 D) ... trace 95 pc and do it similarly"; 2026-12-08: a row of the game, the fourth line and the pairs edited in the
 * line editor). Line changes Off plays the cartridge's lines whatever the row says (one line all game).
 *
 * NHL 95 PC (src/engine in NHL95PC) keeps a team's lines in one table (hmlinetab / awlinetab): four forward lines of three
 * (+0, the line's LW C RW), three defence pairs (+0Ch), two power play units of five (+12h), two penalty kill units of four
 * (+1Ch), the goalies (+24h) and the extra attacker (+26h). Its lines are numbered 0-3 the forward lines, 4-5 the power play,
 * 6-7 the penalty kill (Team tmline).
 *
 *  - SetPlList (5BBFA): the defence on the ice comes from the pair tmlcnt names while the line is below 4, the rest by the line.
 *  - lcselect / lcfound (PC input): a new line becomes tmline; a forward line (below 4) also steps tmlcnt, mod 3. So the pairs
 *    turn over on their own, one each change, whichever forward line goes on.
 *  - getlinee (5A30C): a line's energy is its players' average: lines 0-3 the three forwards, 4-5 five, 6-7 four.
 *  - InitCoachModes (each period's start): line 0, tmlcnt 0; a computer-run home team starts with tmlcnt 2, a computer-run away
 *    team with line 3 and tmlcnt 2. The coach's mode, its flags and its energy limit by the period (SetCoachMode in the third).
 *  - UpdateCoachModes (ClockTick: the second period at 10:00; the third at 10:00, 5:00, 3:00, 2:00, 1:00): the coach's mode by the
 *    score and the clock (pushing the top lines when behind late, the four lines evenly when ahead).
 *  - CompLine (the computer's line): with the strengths unequal the first power play or penalty kill unit, the second when the
 *    first is below F33h and the second has more energy. Else from the coach's table (coachlinetab by mode: four 4-byte rows, the
 *    lines to try after each line): the first line on the row whose energy is over the coach's limit, else the most rested.
 *
 * Here the cartridge keeps its 7 line sets (SC1 SC2 CHK PP1 PP2 PK1 PK2, Team tmlines) and its line change box; with 4 lines:
 * forward line k (0-2) is the forwards of line set k, forward line 3 is the roster set's fourth line (lines.csv F4, else the three
 * best forwards on none of the others), kept here per side so the line editor can change it; pair d is the defence of line set d;
 * the power play and penalty kill units are the cartridge's line sets 3-6. A forward line on the ice is tmline 8 + k (the
 * cartridge's own numbers stay for PP1 ... PK2); the players on the ice are the line's forwards with the pair tmlcnt names
 * (lines4_line, SetPlList's line). The box's A, B and C at even strength are the three forward lines not last on the ice, in order
 * (the PC takes any of the four by number: the pad has three buttons), and it names the pair that goes on next.
 *
 * The line editor (the pause menu's Edit Lines, src/stats.c) with 4 lines: the forward lines Ln1 to Ln4 (LW C RW), the pairs D1 to
 * D3 (LD RD), then the power play and penalty kill units as the cartridge has them; Ln1-Ln3 and D1-D3 are the line sets' own
 * places, Ln4 this file's. Save Team Line keeps the cartridge's line sets (its save RAM holds those only).
 *
 * The state (each side's pair, the line last on, the coach, the fourth line) is in every save and rollback: LINES4_STATE_SIZE. */
#include <string.h>
#include "game.h"
#include "rom.h"
#include "rosters.h"
#include "rules.h"
#include "symbols_gen.h"
#include "lines4.h"

#define NI __attribute__((no_instrument_function))   /* (a question, not one of the game's routines: lockstep follows none) */

/* coachlinetab (the PC's, game_state.asm): per mode, four rows (eight for mode 1) of the lines to try next after each line */
static const int8_t rotate_four[16] = { 2, 1, 0, 3, 0, 3, 2, 1, 3, 2, 1, 0, 1, 0, 3, 2 };
static const int8_t rotate_three[32] = { 1, 2, 3, -1, 2, 0, 3, -1, 0, 1, 3, -1, 0, 1, 2, -1,
                                         1, 2, 3, -1, 2, 0, 3, -1, 3, 0, 1, -1, 0, 1, 2, -1 };
static const int8_t rotate_three_top[16] = { 2, 1, 0, -1, 0, 2, 1, -1, 1, 2, 0, -1, 1, 0, 2, -1 };
static const int8_t rotate_four_even[16] = { 2, 1, 0, 3, 0, 1, 2, 3, 3, 2, 1, 0, 1, 0, 3, 2 };
static const int8_t rotate_four_mixed[16] = { 2, 1, 0, 3, 0, 1, 3, 2, 3, 2, 1, 0, 1, 0, 3, 2 };
static const int8_t rotate_three_even[16] = { 2, 1, 0, -1, 0, 1, 2, -1, 2, 1, 0, -1, 1, 0, 2, -1 };
static const int8_t special_units[16] = { 5, 4, -1, -1, 4, 5, -1, -1, 4, 5, -1, -1, 4, 5, -1, -1 };
static const int8_t rotate_two[16] = { 1, 0, -1, -1, 0, 1, -1, -1, 0, 1, -1, -1, 0, 1, -1, -1 };
static const int8_t rotate_two_deep[16] = { 1, 2, -1, -1, 2, 0, -1, -1, 0, 1, -1, -1, 0, 1, 2, -1 };
static const int8_t rotate_four_short[16] = { 1, 2, 3, -1, 2, 3, 0, -1, 3, 0, 1, -1, 0, 1, 2, -1 };
static const int8_t rotate_three_short[16] = { 1, 2, -1, -1, 0, 2, -1, -1, 0, 1, -1, -1, 0, 1, 2, -1 };
static const int8_t *const coachlinetab[11] = { rotate_four, rotate_three, rotate_three_top, rotate_four_even, rotate_four_mixed,
    rotate_three_even, special_units, rotate_two, rotate_two_deep, rotate_four_short, rotate_three_short };

/* the state: per side (0 home, 1 away) */
static struct {
    uint8_t lcnt;                   /* tmlcnt: the pair on with a forward line (0-2) */
    uint8_t last;                   /* the cartridge tmline last seen (SetPlList), 0xFF none */
    uint8_t lastf;                  /* the forward line last on (0-3) */
    uint8_t mode, flags;            /* the coach's: tmcoachmode (D5h), its flags (D4h) */
    uint16_t energy;                /* the coach's energy limit (D6h) */
    uint8_t f4[3];                  /* the fourth line's LW C RW (roster slot + 1; 0: not made yet) */
} S[2];
static uint8_t period = 0xFF;       /* gsp the state was set up for */
static uint8_t marks;               /* the clock's coach updates done this period (bit per mark) */
static const uint16_t mark_at[5] = { 600, 300, 180, 120, 60 };

static int NI side_of(const struct Team *tm) { return tm == team_struct(1); }
static int NI cpu_side(int s) { return g.cont1team != s + 1 && g.cont2team != s + 1; }

/* the rule: 4 lines, with line changes on (or auto: on for the computer) */
int NI lines4_on(void) { return RULE(RULE_LINES) == 1 && g.OptLine == 0; }

/* the PC's line number (0-3 forward lines, 4-5 power play, 6-7 penalty kill) of a cartridge tmline, and back */
static int NI pc_of(uint16_t line) { return line >= 8 ? line - 8 : line <= 2 ? line : line + 1; }
static uint16_t NI cart_of(int pc) { return (uint16_t)(pc < 4 ? 8 + pc : pc - 1); }

/* a man's worth for a line (a forward's: attack and defence; a defenceman's: defence and checking first) */
static int NI worth(const struct RosterPlayer *p, int d)
{
    const uint8_t *r = p->rating;
    if (d) return 2 * (r[LR_DEF_AWARENESS] + r[LR_CHECKING]) + r[LR_SPEED] + r[LR_AGILITY] + r[LR_OFF_AWARENESS] + r[LR_SHOT_POWER];
    return r[LR_OFF_AWARENESS] + r[LR_SPEED] + r[LR_AGILITY] + r[LR_SHOT_POWER] + r[LR_DEF_AWARENESS] + r[LR_CHECKING];
}

/* the fourth line's forwards (roster slot + 1, as the line sets keep them): the roster set's (lines.csv F4), else the three best
 * forwards on none of lines 1-3, the best at centre */
static void NI make_fourth(const struct Team *tm, uint8_t f4[3])
{
    if (rosters_fourth_line(tm->tmteam, f4)) return;
    const struct RosterTeam *T = rosters_team(tm->tmteam);
    int best[3] = { -1, -1, -1 }, bv[3] = { -1, -1, -1 };
    for (int i = T->goalies; i < T->goalies + T->forwards && i < T->players; i++) {
        int used = 0;
        for (int l = 0; l < 3; l++)
            for (int k = 3; k <= 5; k++) used |= tm->tmlines[l][k] == i + 1;
        if (used) continue;
        int v = worth(&T->player[i], 0);
        for (int k = 0; k < 3; k++)
            if (v > bv[k]) {
                for (int j = 2; j > k; j--) { bv[j] = bv[j - 1]; best[j] = best[j - 1]; }
                bv[k] = v; best[k] = i;
                break;
            }
    }
    static const int order[3] = { 1, 0, 2 };              /* (the best at centre, then left and right wing) */
    for (int k = 0; k < 3; k++) f4[order[k]] = (uint8_t)(best[k] >= 0 ? best[k] + 1 : tm->tmlines[2][3 + order[k]]);
}

static const uint8_t *NI fourth(const struct Team *tm)
{
    int s = side_of(tm);
    if (!S[s].f4[0] || !S[s].f4[1] || !S[s].f4[2]) make_fourth(tm, S[s].f4);
    return S[s].f4;
}

/* InitTeamLines (the rule on): the cartridge's and the Sega CD's own line sets share men (Boston's SC1 and SC2: the same pair and
 * centre), so its lines 1-3 and pairs would too. Each man is kept on the first set that has him; a later place he holds goes to the
 * best forward (or defenceman) on none of them, in that order. A roster set's own distinct lines (the modern sets', the 1993-94
 * seasons') are left as they are. Then the fourth line afresh (Set Original lines too). Abdul 2026-11-30: "create lines for this
 * option for every roster" */
static void NI lines4_distinct(struct Team *tm)
{
    const struct RosterTeam *T = rosters_team(tm->tmteam);
    int f0 = T->goalies, f1 = T->goalies + T->forwards, n = T->players;
    uint8_t used[64] = { 0 };
    for (int l = 0; l < 3; l++)
        for (int k = 1; k <= 5; k++) {
            int d = k <= 2, s = tm->tmlines[l][k];
            int ok = s >= 1 && s <= n && s <= 64 && !used[s - 1] && (d ? s - 1 >= f1 : s - 1 >= f0 && s - 1 < f1);
            if (!ok) {
                int best = -1, bv = -1;
                for (int i = d ? f1 : f0; i < (d ? n : f1) && i < 64; i++) {
                    if (used[i]) continue;
                    int v = worth(&T->player[i], d);
                    if (v > bv) { bv = v; best = i; }
                }
                if (best < 0) continue;                   /* (none left: the set keeps him) */
                tm->tmlines[l][k] = (uint8_t)(best + 1);
                s = best + 1;
            }
            used[s - 1] = 1;
        }
    make_fourth(tm, S[side_of(tm)].f4);
}

/* the line set of forward line k with pair d (G LD RD LW C RW X) */
static void NI compose(const struct Team *tm, int k, int d, uint8_t out[8])
{
    memcpy(out, tm->tmlines[k < 3 ? k : 0], 8);
    out[1] = tm->tmlines[d][1];
    out[2] = tm->tmlines[d][2];
    memcpy(out + 3, k == 3 ? fourth(tm) : tm->tmlines[k] + 3, 3);
}

static uint16_t NI avg(const struct Team *tm, const uint8_t *slots, int n)
{
    uint32_t e = 0;
    for (int i = 0; i < n; i++) e += tm->tmpde[slots[i] - 1];
    return (uint16_t)(e / n);
}

/* getlinee: the PC's energy of its line pc */
static uint16_t NI energy(const struct Team *tm, int pc)
{
    uint8_t l[8];
    if (pc < 4) { compose(tm, pc, 0, l); return avg(tm, l + 3, 3); }
    const uint8_t *u = tm->tmlines[pc - 1];
    if (pc < 6) return avg(tm, u + 1, 5);
    uint8_t pk[4] = { u[1], u[2], u[4], u[3] };            /* (priolist's first four skaters: LD RD C LW) */
    return avg(tm, pk, 4);
}

/* SetCoachMode (the third period's start, and UpdateCoachModes): the coach of side s by the score */
static void NI set_coach_mode(int s)
{
    int d = (int16_t)team_struct(0)->tmscore - (int16_t)team_struct(1)->tmscore;
    if (s == 0) {
        S[0].flags &= 0xFE;
        if (d < -1) { S[0].mode = 5; return; }
        if (d > 3) { S[0].energy = 0xD9A; S[0].mode = 4; return; }
        S[0].energy = 0xCCC; S[0].mode = 0;
        return;
    }
    S[1].flags |= 1;
    if (d > 1) { S[1].mode = 8; return; }
    S[1].energy = d < -3 ? 0xD9A : 0xCCC;
    S[1].mode = 1;
}

/* InitCoachModes: a period's start */
static void NI init_period(void)
{
    period = (uint8_t)g.gsp;
    int per = g.gsp + 1;                                  /* (the PC's curperiod) */
    for (int s = 0; s < 2; s++) S[s].flags = 0;
    if (per > 3) {
        S[0].energy = S[1].energy = 0xD9A;
        S[0].mode = 2; S[1].flags = 1; S[1].mode = 8;
    } else if (per == 3) {
        set_coach_mode(0); set_coach_mode(1);
    } else {
        S[0].energy = S[1].energy = 0xCCC;
        S[0].mode = 0; S[1].flags = 0x81; S[1].mode = 1;
    }
    marks = 0;
    for (int m = 0; m < 5; m++) if ((int16_t)g.gameclock <= (int16_t)mark_at[m]) marks |= (uint8_t)(1 << m);   /* (a mark is a tick onto it) */
    for (int s = 0; s < 2; s++) {
        struct Team *tm = team_struct(s);
        S[s].lcnt = 0;
        S[s].lastf = 0;
        if (tm->tmline <= 2 || tm->tmline >= 8) tm->tmline = 8;
        if (cpu_side(s)) {
            S[s].lcnt = 2;
            if (s == 1 && (tm->tmline <= 2 || tm->tmline >= 8)) { tm->tmline = 8 + 3; S[s].lastf = 3; }
        }
        S[s].last = (uint8_t)tm->tmline;
    }
}

/* UpdateCoachModes: at the clock's marks */
static void NI update_coach(void)
{
    int per = g.gsp + 1, clk = (int16_t)g.gameclock;
    int diff = (int16_t)team_struct(0)->tmscore - (int16_t)team_struct(1)->tmscore;
    if (per == 2) {
        for (int s = 0; s < 2; s++) { uint8_t prev = S[s].mode; set_coach_mode(s); if (prev != S[s].mode) S[s].flags |= 0x40; }
        return;
    }
    if (per != 3) return;
    for (int s = 0; s < 2; s++) {
        int d = s ? -diff : diff;                         /* (the side's own lead) */
        uint8_t prev = S[s].mode;
        int late = (clk <= 0x3C && d <= -1) || (clk <= 0x78 && d < -1);
        int mid = (clk <= 0xB4 && d <= -1) || (clk <= 0x12C && d < -1);
        if (late || mid) {
            S[s].energy = 0xB33; S[s].flags |= 1; S[s].mode = late ? 6 : 7;
        } else if (clk <= 0x258) {
            if (d < -1) { S[s].energy = 0xB33; S[s].flags |= 1; S[s].mode = 0x0A; }
            else if (s == 0) { S[s].energy = d > 2 ? 0xCCC : 0xD9A; S[s].flags &= 0xFE; S[s].mode = 3; }
            else { S[s].energy = d > 2 ? 0xCCC : 0xD9A; S[s].mode = d > 2 ? 9 : 8; S[s].flags |= 1; }
        } else
            set_coach_mode(s);
        if (prev != S[s].mode) S[s].flags |= 0x40;
    }
}

static void NI keep_up(void)
{
    if (period != (uint8_t)g.gsp) init_period();
    int due = 0;
    for (int m = 0; m < 5; m++)
        if (!(marks & 1 << m) && (int16_t)g.gameclock <= (int16_t)mark_at[m]) {
            marks |= (uint8_t)(1 << m);
            if (g.gsp == 2 || (g.gsp == 1 && m == 0)) due = 1;   /* (ClockTick: the third period's marks, the second's 10:00) */
        }
    if (due) update_coach();
}

/* SetPlList's line set: a forward line with the pair on, or the cartridge's set */
static const uint8_t *NI lines4_line(struct Team *tm)
{
    static uint8_t out[2][8];
    int s = side_of(tm);
    keep_up();
    if (tm->tmline <= 2) tm->tmline = (uint16_t)(8 + tm->tmline);   /* (the cartridge's even strength line: the forward line) */
    if (tm->tmline != S[s].last) {                        /* (lcselect / CompLine: a new forward line steps the pair) */
        if (tm->tmline >= 8) {
            if (++S[s].lcnt >= 3) S[s].lcnt = 0;
            S[s].lastf = (uint8_t)(tm->tmline - 8);
        }
        S[s].last = (uint8_t)tm->tmline;
    }
    if (tm->tmline < 8) return tm->tmlines[tm->tmline];
    compose(tm, tm->tmline - 8, S[s].lcnt, out[s]);
    return out[s];
}

/* getlinee of a forward line (8 + k) */
static uint16_t NI lines4_energy(uint16_t line, struct Team *tm) { return energy(tm, pc_of(line)); }

/* getlchoice2: choice 0-2 at even strength the forward lines but the last one on, in order; else the cartridge's */
static int16_t NI lines4_choice(int16_t choice, int16_t d2, struct Team *tm, const uint8_t *tab)
{
    d2 = (int16_t)(d2 - (int16_t)tm->tmap);
    if (d2 == 0) {
        int last = S[side_of(tm)].lastf;
        if (period != (uint8_t)g.gsp) last = 0;
        int k = choice >= last ? choice + 1 : choice;
        return k < 4 ? (int16_t)(8 + k) : -1;
    }
    int16_t d0 = choice;
    d0 = (int16_t)(d0 + 0x15);
    if (d2 >= 0) d0 = (int16_t)(d0 + 0x15);
    int16_t d1 = (int16_t)(tm->tmline >= 8 ? 0 : tm->tmline);
    return (int8_t)tab[d0 + 3 * d1];
}

/* the line's name in the box and the face off's (Fprintsmall linelist): a forward line Ln1-Ln4 */
static void NI lines4_name(uint16_t line)
{
    if (line < 8) { Fprintsmall(SYM_linelist, line); return; }
    uint8_t s[6] = { 0, 6, 'L', 'n', (uint8_t)('1' + (line - 8)), 0 };
    printsmallz(s, sizeof s);
}

/* the line change box, after the team's name: the pair that goes on with the next forward line (D1-D3), at even strength */
static void NI lines4_box(struct Team *tm)
{
    if (tm->tmap != team_struct(tm == team_struct(0))->tmap) return;
    int s = side_of(tm), next = S[s].lcnt + 1 >= 3 ? 0 : S[s].lcnt + 1;
    if (period != (uint8_t)g.gsp) next = 0;
    uint8_t t[6] = { 0, 6, ' ', 'D', (uint8_t)('1' + next), 0 };
    printsmallz(t, sizeof t);
}

/* the roster screen's line on opening (stats: SelectedPlayerIdx): a forward line's set, the third for the fourth */
static uint16_t NI lines4_edit(const struct Team *tm) { return tm->tmline >= 8 ? (uint16_t)(tm->tmline - 8 > 2 ? 2 : tm->tmline - 8) : tm->tmline; }

/* CompLine: the computer's line for a2 (a1 the other team) */
static void NI lines4_compline(struct Team *team, struct Team *o)
{
    int s = side_of(team);
    keep_up();
    int diff = (int16_t)team->tmap - (int16_t)o->tmap;
    int line;
    if (diff != 0) {
        line = diff < 0 ? 6 : 4;
        uint16_t e1 = energy(team, line);
        if (e1 < 0xF33 && e1 < energy(team, line + 1)) line++;
        team->tmline = cart_of(line);
        return;
    }
    if (S[s].flags & 1) {
        line = pc_of(team->tmline);
        if ((g.gmode & (1 << gmclock)) && line < 4 && !(S[s].flags & 0x40)) {
            unsigned lim = team->tmap == o->tmap ? S[s].energy : 0xF33;
            if (AvgCline(team) > lim) return;
        }
        if (line > 3) line = 3;
    } else {
        line = pc_of(o->tmline);
        if (line >= 6) line -= 6;
        else if (line >= 4) line -= 4;
    }
    if (S[s].mode == 1 && (S[s].flags & 0x80)) line += 4;
    const int8_t *p = coachlinetab[S[s].mode < 11 ? S[s].mode : 0] + line * 4;
    int saved = pc_of(team->tmline), b = -1;
    uint16_t best = energy(team, saved);
    for (int i = 0; i < 4; i++) {
        b = *p++;
        if (b < 0) break;
        uint16_t e = energy(team, b);
        if (e > S[s].energy) break;
        if (e > best) { best = e; saved = b; }
        b = -1;
    }
    line = b < 0 ? saved : b;
    if (cart_of(line) != team->tmline) {
        team->tmline = cart_of(line);
        if (S[s].mode == 1 && line == 2) S[s].flags ^= 0x80;
    }
    S[s].flags &= (uint8_t)~0x40;
}

/* ---- the line editor with 4 lines (src/stats.c: its cursor's slot is line << 3 | place, place 1 to the line's count) ---------- */

enum { ED_LN1, ED_LN4 = 3, ED_D1, ED_PP1 = 7, ED_LINES = 11 };
/* each line: its x, its places (1 LD, 2 RD, 3 LW, 4 C, 5 RW, as the cartridge's slots), its group (the lines shown together) */
static const struct { uint8_t x, n, first, group; } ed[ED_LINES] = {
    { 4, 3, 3, 0 }, { 0x10, 3, 3, 0 }, { 0x1C, 3, 3, 0 },         /* Ln1-Ln3: LW C RW of line sets 1-3 */
    { 4, 3, 3, 1 },                                               /* Ln4: this file's */
    { 4, 2, 1, 2 }, { 0x10, 2, 1, 2 }, { 0x1C, 2, 1, 2 },         /* D1-D3: LD RD of line sets 1-3 */
    { 4, 5, 1, 3 }, { 0x10, 5, 1, 3 },                            /* PP1, PP2: the cartridge's (LineIconPosTable) */
    { 4, 4, 1, 4 }, { 0x10, 4, 1, 4 },                            /* PK1, PK2 */
};

static int NI ed_line(uint8_t slot) { int l = slot >> 3; return l < ED_LINES ? l : 0; }
static int NI ed_place(uint8_t slot) { int l = ed_line(slot), k = slot & 7; return k < 1 ? 1 : k > ed[l].n ? ed[l].n : k; }

/* the man in place k (1 based) of editor line l: where he is kept */
static uint8_t *NI ed_at(struct Team *tm, int l, int k)
{
    int c = ed[l].first + k - 1;                          /* (the cartridge's slot in a line set: 1 LD ... 5 RW) */
    if (l < ED_LN4) return &tm->tmlines[l][c];
    if (l == ED_LN4) { fourth(tm); return &S[side_of(tm)].f4[k - 1]; }
    if (l < ED_PP1) return &tm->tmlines[l - ED_D1][c];
    return &tm->tmlines[3 + l - ED_PP1][c];
}

/* the cursor moved by (src/stats.c LineEditorMenu: 1 down, -1 up, 8 right, -8 left): the slot it moves to, or -1 none */
static int NI lines4_ed_move(uint8_t slot, int by)
{
    int l = ed_line(slot), k = ed_place(slot);
    if (by == 1 || by == -1) { k += by; if (k < 1 || k > ed[l].n) return -1; }
    else { l += by > 0 ? 1 : -1; if (l < 0 || l >= ED_LINES) return -1; if (k > ed[l].n) k = ed[l].n; }
    return l << 3 | k;
}

/* the place at slot holds a defenceman (SelectLinePlayer lists the defence) */
static int NI lines4_ed_defence(uint8_t slot) { return ed[ed_line(slot)].first + ed_place(slot) - 1 <= 2; }

/* SetLineSlot: player (1 based) to the slot; when he is in another place of that line already, that place gets the slot's man */
static void NI lines4_ed_set(uint8_t player, uint8_t slot, struct Team *tm)
{
    int l = ed_line(slot), k = ed_place(slot);
    uint8_t *at = ed_at(tm, l, k);
    for (int i = 1; i <= ed[l].n; i++)
        if (i != k && *ed_at(tm, l, i) == player) { *ed_at(tm, l, i) = *at; break; }
    *at = player;
}

/* the group the slot's line is in changed: the area cleared (ClearLineArea's) and the places' names down the left */
static void NI ed_header(int group)
{
    static const uint8_t clear[8] = { 0, 8, 255, 2, 253, 0, 252, 10 };   /* (ClearLineArea's: map 2, x 0, y 10) */
    printsmallz(clear, sizeof clear);
    eraser(0x28, 0x12, 0x7FF);
    g.printy = rd16(rom_ptr(SYM_LineIconPosTable + 2));
    g.printx = 4;
    static const char *const pos[6] = { "", "LD", "RD", "LW", "C ", "RW" };
    uint8_t s[64] = { 0, 0, 254, 4 }, n = 4;
    int l = 0;
    while (ed[l].group != group) l++;
    for (int k = 0; k < ed[l].n; k++) {
        const char *p = pos[ed[l].first + k];
        s[n++] = 251; s[n++] = (uint8_t)(k ? 0xFE : 0xFD); s[n++] = 250; s[n++] = 2;   /* (CC_AddX, CC_AddY: down a row, as the cartridge's) */
        s[n++] = (uint8_t)p[0]; s[n++] = (uint8_t)p[1];
    }
    s[1] = n;
    printsmallz(s, n);
}

/* DrawLineIcons with 4 lines: the lines of the cursor's group, the cursor's place in the bold font; its man and his colour out */
static void NI lines4_ed_draw(struct Team *tm, uint8_t slot, uint8_t *redrawn, uint16_t *player, uint16_t *attr)
{
    int cur = ed_line(slot), group = ed[cur].group;
    if (*redrawn != (uint8_t)(0x80 | group)) { *redrawn = (uint8_t)(0x80 | group); ed_header(group); }   /* (the cartridge's masks are below $80) */
    for (int l = ED_LINES - 1; l >= 0; l--) {
        if (ed[l].group != group) continue;
        g.printx = ed[l].x;
        g.printy = rd16(rom_ptr(SYM_LineIconPosTable + 2));
        g.printa = 0x8000;
        uint8_t nm[16] = { 0, 0 }, n = 2;
        const char *word = l < ED_D1 ? " Line" : l < ED_PP1 ? " Pair" : " Line";
        if (l < ED_D1) { nm[n++] = 'L'; nm[n++] = 'n'; nm[n++] = (uint8_t)('1' + l); }
        else if (l < ED_PP1) { nm[n++] = 'D'; nm[n++] = (uint8_t)('1' + l - ED_D1); }
        if (l < ED_PP1) { for (const char *w = word; *w; w++) nm[n++] = (uint8_t)*w; nm[1] = n; printsmallz(nm, n); }
        else { Fprintsmall(SYM_linelist, (uint16_t)(3 + l - ED_PP1)); static const uint8_t ln[8] = { 0, 8, ' ', 'L', 'i', 'n', 'e', 0 }; printsmallz(ln, sizeof ln); }
        for (int k = 1; k <= ed[l].n; k++) {
            static const uint8_t down[8] = { 0, 8, 251, 255, 250, 2, 254, 6 };   /* (DrawLineIcon's: a row down, colour 6) */
            g.printx = ed[l].x;
            printsmallz(down, sizeof down);
            uint16_t who = (uint16_t)(*ed_at(tm, l, k) - 1);
            uint32_t name = FormatPlayerNameShort(who, tm);
            if (l == cur && k == ed_place(slot)) {
                *player = who;
                *attr = g.printa;
                g.printfontset = 2;
            }
            printsmall(name);
            g.printfontset = 0;
        }
    }
}

/* ---- the state --------------------------------------------------------------------------------------------------------------- */

size_t lines4_state_save(uint8_t *out)
{
    uint8_t *o = out;
    *o++ = period; *o++ = marks;
    for (int s = 0; s < 2; s++) {
        *o++ = S[s].lcnt; *o++ = S[s].last; *o++ = S[s].lastf; *o++ = S[s].mode; *o++ = S[s].flags;
        *o++ = (uint8_t)(S[s].energy >> 8); *o++ = (uint8_t)S[s].energy;
        memcpy(o, S[s].f4, 3); o += 3;
    }
    return LINES4_STATE_SIZE;
}

int lines4_state_load(const uint8_t *in)
{
    if (!in) { period = 0xFF; memset(S, 0, sizeof S); marks = 0; return 0; }
    for (int s = 0; s < 2; s++) {
        const uint8_t *i = in + 2 + 10 * s;
        if (i[0] > 2 || i[2] > 3 || i[3] > 10) return -1;
        for (int k = 0; k < 3; k++) if (i[7 + k] > 26) return -1;
    }
    period = in[0]; marks = in[1];
    for (int s = 0; s < 2; s++) {
        const uint8_t *i = in + 2 + 10 * s;
        S[s].lcnt = i[0]; S[s].last = i[1]; S[s].lastf = i[2]; S[s].mode = i[3]; S[s].flags = i[4];
        S[s].energy = (uint16_t)(i[5] << 8 | i[6]);
        memcpy(S[s].f4, i + 7, 3);
    }
    return 0;
}

const struct lines_ext lines4_ext = { lines4_on, lines4_line, lines4_energy, lines4_choice, lines4_name, lines4_edit,
                                      lines4_compline, lines4_distinct, lines4_box, lines4_ed_draw, lines4_ed_move, lines4_ed_defence,
                                      lines4_ed_set };
