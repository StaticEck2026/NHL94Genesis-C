/* The difficulty ladder (RULE_DIFFICULTY and the RULE_DF_* rows; the NHL 94 Genesis ROM's difficulty mod,
 * mods/difficulty/src/engine/difficulty94.asm there).
 *
 * The Difficulty row: Original (the cartridge's computer), 1 Human-like (the cpu mod's computer), then steps 2 to 10 (6 Pro,
 * 10 All-Star), and Custom. As each player comes on the ice setplayer copies his ratings through AttributeCalc (rating * 5 +
 * his hot / cold form / 3, kept to 0 ... $1E, the rating's number in TempWord2); df_add puts this team's value for the
 * rating's group on before that clamp, as the ROM's DfAdd: the computer's team gets the step's group value and its leans, the
 * pad team the step's own (a take). A goalie's every rating is the Goalie group's. A change shows at the next line change.
 * Step 1 and up (and Custom) play the cpu mod's Human-like computer while the CPU opponent row is Original (mods/cpu/cpu.c).
 *
 * Which team is the computer's (df_side, the ROM's DfSide): a team with a pad on it against one with none: the padless team
 * is the computer's, the other yours. Two pad teams, or none: nothing changes. The bench (--cpu-bench T, cpu_bench_team):
 * team T is the computer's, the other yours, as the ROM's CpuBench.
 *
 * The add-ons: Catch-up (RULE_DF_CATCHUP) +2 to the computer's group ratings while its team is two goals or more behind; Ref
 * leans (RULE_DF_REF) checkagr's penalty range base +8 for the computer's checker, -4 for yours (higher: fewer calls); Auto level
 * (RULE_DF_AUTO) each play mode keeps its own step in save RAM, and at a game's end (not a Shootout, a pad against the
 * computer) a pad team's win by 3 or more moves it up one, a loss by 3 or more down one (0 ... 10). Custom (11) plays the
 * Custom rows' values and takes no Auto level.
 *
 * Save RAM, the cartridge's ReadSRAM / WriteSRAM layout (a byte on each odd address), its checksum made again after a write:
 *   DfSave = LineDataBase + $100 (SRLineData + $100 with the season mode): +0 the exhibition step (Regular Season, Shootout),
 *   +1 the playoffs' (Play Mode 1 ... 3), +2 the add-ons' bits (Catch-up 1, Auto level 2, Ref leans 4, Custom scaling Flat 8), as the ROM keeps them;
 *   +3 (a byte the ROM leaves free) the Difficulty row's value the steps were last set from: when the row differs from it as a
 *   game starts, every play mode's step starts again at the row.
 *   DfSeaSave = SRSeasonMark + 2 (the season mode): +0 the season's step, +1 the lowest step a human season game was played on
 *   ($F none yet).
 * Nothing is written while the Difficulty, Catch-up and Auto level rows are all off (the hooks in src/ are under DF_ON()).
 * The user records keep the step a goals or saves record was set on (their 16-byte block's byte $E: the goals record's in the
 * high nibble, the saves record's in the low) and the Record Holders screen adds " S6" after the opponent. */
#include "game.h"
#include "hal.h"
#include "rules.h"
#include "symbols_gen.h"
#include "season.h"
#include "season_gen.h"
#include "difficulty.h"

#define DF_TOP 10                                         /* the highest step (10 All-Star) */
#define DF_CUSTOM 11                                      /* the Difficulty row's Custom */

/* ======== the steps: retune here ========
 * Each step's 16 values, as the ROM's DfTable (the blend, Abdul 2026-12-14: 10 hard, McDavid still McDavid): the computer's
 * lift for forwards, for defencemen and goalies; your share cut for forwards, for defencemen and goalies (all / 64); its leans
 * (Shoots: shoot / pass odds, Hits: checking, Reacts: offensive and defensive awareness, Stars: endurance, so its best lines
 * stay on longer; plain adds, AttributeCalc units, the 0 ... $1E scale); your curve k; 7 spare. A lift g takes a rating g / 64
 * of the way up to $1E (the low ratings rise most, the stars stay the best); yours first drop k * (5 - v / 10) / 16 (k 8: about
 * a quarter off the lowest, a tenth off the top), then lose c / 64 of what is left. See df_curve. The Custom rows
 * (RULE_DF_CUSTOM0 + 0 ... 11: the computer's four, yours, its leans) are a step of their own (df_col), plain adds by group. */
static const int8_t df_table[DF_TOP + 1][16] = {
    {  0,  0,  0,  0,   0, 0, 0, 0,   0, 0, 0, 0,   0, 0, 0, 0 },   /* 0 Original */
    {  0,  0,  0,  0,   0, 0, 0, 0,   0, 0, 0, 0,   0, 0, 0, 0 },   /* 1 Human-like */
    { 14, 17,  1,  3,   0, 0, 0, 0,   3, 0, 0, 0,   0, 0, 0, 0 },   /* 2 */
    { 21, 25,  2,  4,   2, 0, 0, 0,   5, 0, 0, 0,   0, 0, 0, 0 },   /* 3 shoots a little more */
    { 28, 33,  3,  5,   2, 0, 0, 0,   6, 0, 0, 0,   0, 0, 0, 0 },   /* 4 */
    { 35, 42,  3,  6,   2, 0, 2, 0,   8, 0, 0, 0,   0, 0, 0, 0 },   /* 5 reacts quicker */
    { 38, 45,  4,  8,   2, 3, 2, 0,   8, 0, 0, 0,   0, 0, 0, 0 },   /* 6 Pro: hits more */
    { 42, 48,  6, 10,   4, 3, 2, 0,   8, 0, 0, 0,   0, 0, 0, 0 },   /* 7 shoots more */
    { 45, 51,  7, 12,   4, 3, 3, 0,   8, 0, 0, 0,   0, 0, 0, 0 },   /* 8 */
    { 48, 54,  8, 14,   4, 4, 3, 2,   8, 0, 0, 0,   0, 0, 0, 0 },   /* 9 pulls its goalie earlier (df_pull_time) */
    { 51, 58, 10, 16,   8, 5, 6, 4,   8, 0, 0, 0,   0, 0, 0, 0 },   /* 10 All-Star: a gunner, instant reactions, rides its stars */
};
/* the Custom page's Blended values 1 ... 10 (the ROM's DfCusCurve), as df_table rows (df_curve reads g, c and k): +v lifts a
 * rating as row v, -v cuts it as row v. Rows 2 ... 10 are the steps' own, 1 half of 2 */
static const int8_t df_cus_curve[10][16] = {
    {  7,  9,  0,  1,   0, 0, 0, 0,   1, 0, 0, 0,   0, 0, 0, 0 },
    { 14, 17,  1,  3,   0, 0, 0, 0,   3, 0, 0, 0,   0, 0, 0, 0 },
    { 21, 25,  2,  4,   0, 0, 0, 0,   5, 0, 0, 0,   0, 0, 0, 0 },
    { 28, 33,  3,  5,   0, 0, 0, 0,   6, 0, 0, 0,   0, 0, 0, 0 },
    { 35, 42,  3,  6,   0, 0, 0, 0,   8, 0, 0, 0,   0, 0, 0, 0 },
    { 38, 45,  4,  8,   0, 0, 0, 0,   8, 0, 0, 0,   0, 0, 0, 0 },
    { 42, 48,  6, 10,   0, 0, 0, 0,   8, 0, 0, 0,   0, 0, 0, 0 },
    { 45, 51,  7, 12,   0, 0, 0, 0,   8, 0, 0, 0,   0, 0, 0, 0 },
    { 48, 54,  8, 14,   0, 0, 0, 0,   8, 0, 0, 0,   0, 0, 0, 0 },
    { 51, 58, 10, 16,   0, 0, 0, 0,   8, 0, 0, 0,   0, 0, 0, 0 },
};
/* each rating's group, by TempWord2 3 ... $F (the ROM's DfGroup): low nibble its group + 1 (1 Offence, 2 Defence, 3 Goalie,
 * 4 Speed, 0 none), high nibble the computer's lean + 1 (1 Shoots, 2 Hits, 3 Reacts, 4 Stars). A goalie's every rating: $03 */
static const uint8_t df_group[13] = {
    0x02,   /* 3 leg power (agility): Defence */
    0x04,   /* 4 speed: Speed */
    0x31,   /* 5 offensive awareness: Offence, Reacts */
    0x32,   /* 6 defensive awareness: Defence, Reacts */
    0x01,   /* 7 shot power: Offence */
    0x22,   /* 8 checking: Defence, Hits */
    0x00,   /* 9 (none: setplayer reads no rating 9) */
    0x01,   /* $A stickhandling: Offence */
    0x01,   /* $B shot accuracy: Offence */
    0x44,   /* $C endurance: Speed, Stars */
    0x10,   /* $D shoot / pass odds: Shoots */
    0x01,   /* $E passing: Offence */
    0x00,   /* $F aggression: none */
};
/* ======== end of the steps ======== */

/* the Custom every-rating rows (RULE_DF_RATE0 + k: the computer's, then yours at + DF_RATES): the ratings' TempWord2 numbers.
 * Aggression ($F) is left out: the cartridge keeps only its low 4 bits (setplayer's and.b #$F), so more would wrap round to less */
static const uint8_t df_rate_ids[DF_RATES] = { 3, 4, 5, 6, 7, 8, 0xA, 0xB, 0xC, 0xD, 0xE };

/* a Custom row's value: its choice 0 is 0, 1 ... 10 are +1 ... +10, 11 ... 20 are -10 ... -1 (left from 0 is -1) */
static int custom_value(int rule)
{
    int c = RULE(rule);
    return c <= 10 ? c : c - 21;
}
/* column c (0 ... 11) of step s's values (Custom: the rows are the computer's four, yours, then its leans) */
static int df_col(int s, int c)
{
    static const uint8_t row_of[12] = { 0, 1, 2, 3, 8, 9, 10, 11, 4, 5, 6, 7 };
    if (s == DF_CUSTOM) return custom_value(RULE_DF_CUSTOM0 + row_of[c]);
    return s >= 0 && s <= DF_TOP ? df_table[s][c] : 0;
}

/* ---- which team is the computer's ---- */

static int pad_on(int t) { return t == (int)g.cont1team || t == (int)g.cont2team || t == (int)g.cont3team || t == (int)g.cont4team; }
/* o's team: 0 the computer's, 1 yours, -1 neither (both or no team with a pad) */
static int df_side(const struct SortObj *o)
{
    int t = o->pflags & (1 << pfteam) ? 2 : 1;
    if (cpu_bench_team) return cpu_bench_team & t ? 0 : 1;
    int mine = pad_on(t), theirs = pad_on(3 - t);
    if (mine == theirs) return -1;
    return theirs ? 0 : 1;
}

/* ---- the steps in save RAM ---- */

struct dfs { uint8_t exh, po, bits, row, sea, low; };
static uint32_t df_save(void) { return (RULE(RULE_SEASON) ? season_linedata() : SYM_LineDataBase) + 0x100; }
static uint32_t df_sea_save(void) { return season_mark() + 2; }
static uint8_t sr(uint32_t at) { return sram_read8(at * 2 + 1); }             /* (ReadSRAM's byte: the odd half of word at) */
static void sw(uint32_t at, uint8_t v) { sram_write16(at * 2, v); }          /* (WriteSRAM's) */
static uint8_t step_ok(uint8_t v) { return v <= DF_TOP ? v : 0; }            /* (a step past 10: a save from before, Original) */

static void df_read(struct dfs *s)
{
    uint32_t a = df_save();
    s->exh = step_ok(sr(a));
    s->po = step_ok(sr(a + 1));
    s->bits = sr(a + 2);
    s->row = sr(a + 3);
    s->sea = 0, s->low = 0xF;
    if (RULE(RULE_SEASON)) {
        uint32_t b = df_sea_save();
        s->sea = step_ok(sr(b));
        s->low = sr(b + 1) <= 0xF ? sr(b + 1) : 0xF;
    }
}
static void df_write(const struct dfs *s)
{
    uint32_t a = df_save();
    sw(a, s->exh);
    sw(a + 1, s->po);
    sw(a + 2, (uint8_t)((RULE(RULE_DF_CATCHUP) ? 1 : 0) | (RULE(RULE_DF_AUTO) ? 2 : 0) | (RULE(RULE_DF_REF) ? 4 : 0) | (RULE(RULE_DF_SCALE) ? 8 : 0)));
    sw(a + 3, s->row);
    if (RULE(RULE_SEASON)) {
        uint32_t b = df_sea_save();
        sw(b, s->sea);
        sw(b + 1, s->low);
    }
    MakeSRAMChecksum();
}
/* Auto level: the row changed since the steps were set from it: every play mode's step starts again at the row. 1: changed */
static int df_sync(struct dfs *s)
{
    int row = RULE(RULE_DIFFICULTY);
    if (!RULE(RULE_DF_AUTO) || row > DF_TOP || s->row == row) return 0;
    s->exh = s->po = s->sea = (uint8_t)row;
    s->row = (uint8_t)row;
    return 1;
}
/* this game's play mode's step in s: a season game's, the playoffs' (Play Mode 1 ... 3), else the exhibition one */
static uint8_t *df_slot(struct dfs *s)
{
    if (RULE(RULE_SEASON) && season_game()) return &s->sea;
    if (g.OptPlayMode >= 1 && g.OptPlayMode <= 3) return &s->po;
    return &s->exh;
}
static int step_in(struct dfs *s)
{
    int row = RULE(RULE_DIFFICULTY);
    if (row > DF_TOP) return DF_CUSTOM;
    if (!RULE(RULE_DF_AUTO) || s->row != row) return row;
    return *df_slot(s);
}

/* the step this game plays at: the row's, or with Auto level this play mode's (11: Custom) */
int df_step(void)
{
    int row = RULE(RULE_DIFFICULTY);
    if (row > DF_TOP) return DF_CUSTOM;
    if (!RULE(RULE_DF_AUTO)) return row;
    struct dfs s;
    df_read(&s);
    return step_in(&s);
}

/* step s's change of rating d3 (the ROM's DfCurve): the computer's lift, d3 + (($1E - d3) * g + 32) / 64 (at the top or over:
 * as it is); yours d3 - (k * ($96 - 3 * d3) + $50) / $A0 (68000 divs: rounds toward 0), then (not below 0) minus
 * (d3 * c + 32) / 64. g and c: the forwards' (position 3 ... 5) or the defencemen's and goalies' (0 ... 2) */
static int16_t df_curve(int16_t d3, const int8_t *row, int side, const struct SortObj *o)
{
    int dg = o->position <= 2;
    if (!side) {
        int up = 0x1E - d3;
        return up > 0 ? (int16_t)(d3 + ((int16_t)(up * (uint8_t)row[dg] + 32) >> 6)) : d3;
    }
    int m = 0x96 - 3 * d3;
    if (m < 0) m = 0;
    d3 = (int16_t)(d3 - (int16_t)((m * (uint8_t)row[8] + 0x50) / 0xA0));
    if (d3 < 0) return d3;
    return (int16_t)(d3 - (int16_t)((d3 * (uint8_t)row[2 + dg] + 32) >> 6));
}

/* ---- the hooks ---- */

/* AttributeCalc, before its clamp (the ROM's DfAdd): d3 = rating * 5 + the hot / cold part, plus this team's value for the
 * rating TempWord2 (its group's, the computer's lean, Catch-up's +2; Custom: and the rating's own row) */
MOD_HOOK int16_t df_add(int16_t d3, const struct SortObj *o)
{
    int step = df_step();
    if (step < 2 && !RULE(RULE_DF_CATCHUP)) return d3;    /* (Original and Human-like without Catch-up: the cartridge's ratings) */
    int side = df_side(o);
    if (side < 0) return d3;
    uint8_t gb = 0x03;                                    /* (a goalie: every rating the Goalie group's) */
    if (o->position != 0) {
        unsigned i = (unsigned)(uint16_t)(g.TempWord2 - 3);
        if (i > 0xC) return d3;
        gb = df_group[i];
        if (step == DF_CUSTOM)
            for (int k = 0; k < DF_RATES; k++)
                if (df_rate_ids[k] == g.TempWord2) d3 = (int16_t)(d3 + custom_value(RULE_DF_RATE0 + side * DF_RATES + k));
    }
    int grp = gb & 0xF, lean = gb >> 4;
    if (grp) {
        if (step != DF_CUSTOM) d3 = df_curve(d3, df_table[step], side, o);
        else {
            int v = df_col(step, side ? 8 + grp - 1 : grp - 1);
            if (RULE(RULE_DF_SCALE)) d3 = (int16_t)(d3 + v);                       /* (Flat: as it is) */
            else if (v) d3 = df_curve(d3, df_cus_curve[(v > 0 ? v : -v) - 1], v < 0, o);   /* (Blended: +v lifts, -v cuts, as row v) */
        }
        if (side) return d3;                              /* (yours: no leans, no Catch-up) */
        if (RULE(RULE_DF_CATCHUP)) {
            int16_t behind = (int16_t)(g.teams[0].tmscore - g.teams[1].tmscore);   /* (the home lead: the visitors behind by) */
            if (!(o->pflags & (1 << pfteam))) behind = (int16_t)-behind;
            if (behind >= 2) d3 = (int16_t)(d3 + 2);
        }
    } else if (side) return d3;
    if (lean) d3 = (int16_t)(d3 + df_col(step, 4 + lean - 1));
    return d3;
}

/* checkagr's range base (the ROM's DfRefAgr): $28 - the checker's aggression, +8 for the computer's checker, -4 for yours (the
 * range is 25 or more: aggression is 0 ... $F here) */
MOD_HOOK uint8_t df_ref_base(const struct SortObj *a3)
{
    uint8_t d0 = (uint8_t)(0x28 - a3->aggress);
    int side = df_side(a3);
    if (side == 0) d0 = (uint8_t)(d0 + 8);
    else if (side == 1) d0 = (uint8_t)(d0 - 4);
    return d0;
}

/* StartGame: with Auto level, the steps set from the row when it changed; a human season game's step the lowest played yet */
MOD_HOOK void df_game_start(void)
{
    struct dfs s;
    df_read(&s);
    int dirty = df_sync(&s);
    if (RULE(RULE_SEASON) && season_game() && !(g.gmode2 & HI(0))) {   /* (not a season game's shootout) */
        int st = step_in(&s);
        if (st <= DF_TOP && st < s.low) { s.low = (uint8_t)st; dirty = 1; }
    }
    if (dirty) df_write(&s);
}

/* PeriodOver_sp after Intermission, Auto level on (the ROM's DfGameEnd): at the game's end, a pad team's win by 3 or more moves
 * this play mode's step up one, a loss by 3 or more down one (not in a Shootout, only a pad against the computer) */
MOD_HOOK void df_game_end(void)
{
    if (g.gsp != 4 || RULE(RULE_DIFFICULTY) > DF_TOP || g.OptPlayMode == 4) return;
    int home = pad_on(1), away = pad_on(2);
    if (home == away) return;
    int margin = (int16_t)(g.teams[0].tmscore - g.teams[1].tmscore);
    if (!home) margin = -margin;                          /* (the pad's the visitors: theirs) */
    int d = margin >= 3 ? 1 : margin <= -3 ? -1 : 0;
    if (!d) return;
    struct dfs s;
    df_read(&s);
    df_sync(&s);
    uint8_t *p = df_slot(&s);
    int v = *p + d;
    if (v < 0 || v > DF_TOP) return;
    *p = (uint8_t)v;
    df_write(&s);
}

/* cpu mod's goalie pull: the clock (seconds left) it pulls at, step 9 and up 30 seconds earlier (the ROM's DfPullTime) */
int df_pull_time(int seconds)
{
    int s = df_step();
    return s >= 9 && s <= DF_TOP ? seconds + 30 : seconds;
}

/* UpdateTeamRecord, a new goals (saves 0) or saves record: the step it was set on, in the record's byte $E */
MOD_HOOK void df_rec_step(uint8_t *rec, int saves)
{
    uint8_t st = (uint8_t)df_step();
    rec[0xE] = saves ? (uint8_t)((rec[0xE] & 0xF0) | st) : (uint8_t)((rec[0xE] & 0x0F) | st << 4);
}

/* PrintPlayerRecords, after the opponent's name (the ROM's DfRecOpp): " S" and the step the record was set on (row: the record's
 * goals or saves bytes); nothing for Original. Custom: " SC" */
MOD_HOOK void df_rec_text(const uint8_t *row, int goals, uint32_t buf)
{
    uint8_t b = (row - (goals ? 0 : 4))[0xE];
    int st = goals ? b >> 4 : b & 0xF;
    if (st == 0 || st > DF_CUSTOM) return;
    uint8_t t[8] = { 0, 0, ' ', 'S' };
    int n = 4;
    if (st == DF_CUSTOM) t[n++] = 'C';
    else if (st == 10) { t[n++] = '1'; t[n++] = '0'; }
    else t[n++] = (uint8_t)('0' + st);
    t[n++] = 0;
    t[1] = (uint8_t)n;                                    /* (String: its length, 2 + the letters + the 0) */
    appstring_p((struct Text){ t, 0 }, buf);
}

/* ---- the season (mods/season/season_hooks.c season_ext_at) ---- */

/* "Difficulty 6   Lowest played 4" under NHL STANDINGS' title (the ROM's DfStandText; the lowest once a human game was played) */
static int put_step(char *p, int st)
{
    const char *w = st == DF_CUSTOM ? "Custom" : st == 0 ? "Original" : NULL;
    int n = 0;
    if (w) { while (*w) p[n++] = *w++; return n; }
    if (st >= 10) p[n++] = '1', st -= 10;
    p[n++] = (char)('0' + st);
    return n;
}
static void df_standings(void)
{
    struct dfs s;
    df_read(&s);
    int row = RULE(RULE_DIFFICULTY);
    int st = row > DF_TOP ? DF_CUSTOM : !RULE(RULE_DF_AUTO) || s.row != row ? row : s.sea;
    uint8_t t[64];
    int n = 2;
    t[n++] = (uint8_t)-(0x40 + (season_league == 32 ? 3 : 1));   /* (-(TXPRI+StandHead): the window's map with 32 teams) */
    t[n++] = 3, t[n++] = 5;
    for (const char *w = "Difficulty "; *w; ) t[n++] = (uint8_t)*w++;
    n += put_step((char *)t + n, st);
    if (s.low <= DF_TOP) {
        for (const char *w = "   Lowest played "; *w; ) t[n++] = (uint8_t)*w++;
        n += put_step((char *)t + n, s.low);
    }
    t[n++] = 0;
    t[0] = 0, t[1] = (uint8_t)n;
    printz(t, (unsigned)n);
}

void df_season_at(uint32_t routine)
{
    if (routine == SA_PickSeasonStartDay) {               /* (a new season, after ClearSeasonData: the ROM's DfSeasonNew) */
        struct dfs s;
        df_read(&s);
        df_sync(&s);
        int row = RULE(RULE_DIFFICULTY);
        s.sea = row > DF_TOP ? s.exh : !RULE(RULE_DF_AUTO) ? (uint8_t)row : s.exh;   /* (the exhibition step: the row's, or Auto level's) */
        s.low = 0xF;
        df_write(&s);
    } else if (routine == SA_DrawStandings) {
        df_standings();
    }
}
