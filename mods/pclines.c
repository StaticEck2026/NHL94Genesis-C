/* RULE_PCLINES 1: NHL 95 PC's lines (Abdul 2026-11-28: "pc style lines (4 forward + 3 D) ... trace 95 pc and do it similarly").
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
 * Here the cartridge keeps its 7 line sets (SC1 SC2 CHK PP1 PP2 PK1 PK2, Team tmlines) and its line change box; with the rule:
 * forward line k (0-2) is the forwards of line set k, forward line 3 is the roster set's fourth line (lines.csv F4, or the three
 * best forwards on none of the others); pair d is the defence of line set d; the power play and penalty kill units are the
 * cartridge's line sets 3-6. A forward line on the ice is tmline 8 + k (the cartridge's own numbers stay for PP1 ... PK2); the
 * players on the ice are the line's forwards with the pair tmlcnt names (pclines_line, SetPlList's line). The box's A, B and C
 * at even strength are the three forward lines not last on the ice, in order (the PC takes any of the four by number: the pad
 * has three buttons). The line editor (the pause menu) edits the three line sets as it does: lines 1-3 and the pairs.
 *
 * The state (each side's pair, the line last on, the coach) is in every save and rollback: PCLINES_STATE_SIZE. */
#include <string.h>
#include "game.h"
#include "rom.h"
#include "rosters.h"
#include "rules.h"
#include "symbols_gen.h"

int (*pclines_f4_hook)(uint16_t team, uint8_t f4[3]);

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
} S[2];
static uint8_t period = 0xFF;       /* gsp the state was set up for */
static uint8_t marks;               /* the clock's coach updates done this period (bit per mark) */
static const uint16_t mark_at[5] = { 600, 300, 180, 120, 60 };

static int side_of(const struct Team *tm) { return tm == team_struct(1); }
static int cpu_side(int s) { return g.cont1team != s + 1 && g.cont2team != s + 1; }

/* the PC's line number (0-3 forward lines, 4-5 power play, 6-7 penalty kill) of a cartridge tmline, and back */
static int pc_of(uint16_t line) { return line >= 8 ? line - 8 : line <= 2 ? line : line + 1; }
static uint16_t cart_of(int pc) { return (uint16_t)(pc < 4 ? 8 + pc : pc - 1); }

/* the fourth line's forwards (roster slot + 1, as the line sets keep them) */
static void fourth(const struct Team *tm, uint8_t f4[3])
{
    if (pclines_f4_hook && pclines_f4_hook(tm->tmteam, f4)) return;
    const struct RosterTeam *T = rosters_team(tm->tmteam);
    {                                                     /* (the set's eighth line set's forwards, none of them on lines 1-3: the
                                                           *  1993-94 seasons' fourth line by points a game, the modern sets' F4) */
        const uint8_t *l8 = T->lines[7];
        int ok = 1;
        for (int k = 3; k <= 5 && ok; k++) {
            int s = l8[k];
            ok = s > T->goalies && s <= T->goalies + T->forwards;
            for (int l = 0; l < 3 && ok; l++)
                for (int j = 3; j <= 5; j++) ok &= tm->tmlines[l][j] != s;
            for (int j = 3; j < k; j++) ok &= l8[j] != s;
        }
        if (ok) { memcpy(f4, l8 + 3, 3); return; }
    }
    int best[3] = { -1, -1, -1 }, bv[3] = { -1, -1, -1 };
    for (int i = T->goalies; i < T->goalies + T->forwards && i < T->players; i++) {
        int used = 0;
        for (int l = 0; l < 3; l++)
            for (int k = 3; k <= 5; k++) used |= tm->tmlines[l][k] == i + 1;
        if (used) continue;
        const struct RosterPlayer *p = &T->player[i];
        int v = p->rating[LR_OFF_AWARENESS] + p->rating[LR_SPEED] + p->rating[LR_AGILITY] + p->rating[LR_SHOT_POWER]
                + p->rating[LR_DEF_AWARENESS] + p->rating[LR_CHECKING];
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

static void fourth(const struct Team *tm, uint8_t f4[3]);
/* a man's worth for a line (fourth's sum; a defenceman's own: defence, checking, then the rest) */
static int worth(const struct RosterPlayer *p, int d)
{
    const uint8_t *r = p->rating;
    if (d) return 2 * (r[LR_DEF_AWARENESS] + r[LR_CHECKING]) + r[LR_SPEED] + r[LR_AGILITY] + r[LR_OFF_AWARENESS] + r[LR_SHOT_POWER];
    return r[LR_OFF_AWARENESS] + r[LR_SPEED] + r[LR_AGILITY] + r[LR_SHOT_POWER] + r[LR_DEF_AWARENESS] + r[LR_CHECKING];
}

/* pclines_distinct (InitTeamLines, the rule on): the cartridge's and the Sega CD's own line sets share men (Boston's SC1 and SC2:
 * the same pair and centre), so its lines 1-3 and pairs would too. Each man is kept on the first set that has him; a later place
 * he holds goes to the best forward (or defenceman) on none of them, in that order. A roster set's own distinct lines (the modern
 * sets', the 1993-94 seasons') are left as they are. Abdul 2026-11-30: "create lines for this option for every roster" */
void pclines_distinct(struct Team *tm)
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
}

/* the line set of forward line k with pair d (G LD RD LW C RW X) */
static void compose(const struct Team *tm, int k, int d, uint8_t out[8])
{
    memcpy(out, tm->tmlines[k < 3 ? k : 0], 8);
    out[1] = tm->tmlines[d][1];
    out[2] = tm->tmlines[d][2];
    if (k == 3) fourth(tm, out + 3);
    else memcpy(out + 3, tm->tmlines[k] + 3, 3);
}

static uint16_t avg(const struct Team *tm, const uint8_t *slots, int n)
{
    uint32_t e = 0;
    for (int i = 0; i < n; i++) e += tm->tmpde[slots[i] - 1];
    return (uint16_t)(e / n);
}

/* getlinee: the PC's energy of its line pc */
static uint16_t energy(const struct Team *tm, int pc)
{
    uint8_t l[8];
    if (pc < 4) { compose(tm, pc, 0, l); return avg(tm, l + 3, 3); }
    const uint8_t *u = tm->tmlines[pc - 1];
    if (pc < 6) return avg(tm, u + 1, 5);
    uint8_t pk[4] = { u[1], u[2], u[4], u[3] };            /* (priolist's first four skaters: LD RD C LW) */
    return avg(tm, pk, 4);
}

/* SetCoachMode (the third period's start, and UpdateCoachModes): the coach of side s by the score */
static void set_coach_mode(int s)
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
static void init_period(void)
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
        if (g.OptLine == 0 && cpu_side(s)) {
            S[s].lcnt = 2;
            if (s == 1 && (tm->tmline <= 2 || tm->tmline >= 8)) { tm->tmline = 8 + 3; S[s].lastf = 3; }
        }
        S[s].last = (uint8_t)tm->tmline;
    }
}

/* UpdateCoachModes: at the clock's marks */
static void update_coach(void)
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

static void keep_up(void)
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
const uint8_t *pclines_line(struct Team *tm)
{
    static uint8_t out[2][8];
    int s = side_of(tm);
    if (g.OptLine != 0) return tm->tmlines[tm->tmline];  /* (line changes off: the cartridge's one line) */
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
uint16_t pclines_energy(uint16_t line, struct Team *tm) { return energy(tm, pc_of(line)); }

/* getlchoice2: choice 0-2 at even strength the forward lines but the last one on, in order; else the cartridge's */
int16_t pclines_choice(int16_t choice, int16_t d2, struct Team *tm, const uint8_t *tab)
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
void pclines_name(uint16_t line)
{
    if (line < 8) { Fprintsmall(SYM_linelist, line); return; }
    uint8_t s[6] = { 0, 6, 'L', 'n', (uint8_t)('1' + (line - 8)), 0 };
    printsmallz(s, sizeof s);
}

/* the line editor's line on opening (stats: SelectedPlayerIdx): a forward line's set, the third for the fourth */
uint16_t pclines_edit(const struct Team *tm) { return tm->tmline >= 8 ? (uint16_t)(tm->tmline - 8 > 2 ? 2 : tm->tmline - 8) : tm->tmline; }

/* CompLine: the computer's line for a2 (a1 the other team) */
void pclines_compline(struct Team *team, struct Team *o)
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

size_t pclines_state_save(uint8_t *out)
{
    uint8_t *o = out;
    *o++ = period; *o++ = marks;
    for (int s = 0; s < 2; s++) {
        *o++ = S[s].lcnt; *o++ = S[s].last; *o++ = S[s].lastf; *o++ = S[s].mode; *o++ = S[s].flags;
        *o++ = (uint8_t)(S[s].energy >> 8); *o++ = (uint8_t)S[s].energy;
    }
    return PCLINES_STATE_SIZE;
}

int pclines_state_check(const uint8_t *in)
{
    for (int s = 0; s < 2; s++) if (in[2 + 7 * s] > 2 || in[4 + 7 * s] > 3 || in[5 + 7 * s] > 10) return -1;
    return 0;
}

void pclines_state_load(const uint8_t *in)
{
    if (!in) { period = 0xFF; memset(S, 0, sizeof S); marks = 0; return; }
    period = in[0]; marks = in[1];
    for (int s = 0; s < 2; s++) {
        const uint8_t *i = in + 2 + 7 * s;
        S[s].lcnt = i[0]; S[s].last = i[1]; S[s].lastf = i[2]; S[s].mode = i[3]; S[s].flags = i[4];
        S[s].energy = (uint16_t)(i[5] << 8 | i[6]);
    }
}
