/* The game rules (src/rules.h) on the game's own routines, with RAM set up by hand and a hardware
 * layer that does nothing (hal_null.c): Classic plays as the original, and each rule changes only
 * what it says. make rulestest (the ROM: NHL94_ROM, or the repository's). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "game.h"
#include "rom.h"
#include "rules.h"
#include "symbols_gen.h"
#include "anim_gen.h"
#include "native.h"
#include "view.h"
#include "anims.h"

static int checks, fails;
#define CHECK(c) do { checks++; if (!(c)) { fails++; printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

static void classic_rules(void) { memcpy(rules, rule_classic, sizeof rules); }

/* the weights in a check: the original's byte wraps when a light pad player (base $F0) checks a
 * heavy skater; in full, the heavier the checked player the better his odds, always */
static void weights(void)
{
    struct SortObj a2, a3;
    memset(&a2, 0, sizeof a2);
    memset(&a3, 0, sizeof a3);
    a3.weight = 0;
    a2.weight = 120;
    CHECK(CheckWeightOdds(0xF0, &a2, &a3) == (uint8_t)(0xF0 + 120));   /* 104: wrapped */
    rules[RULE_WEIGHT_FIX] = 1;
    CHECK(CheckWeightOdds(0xF0, &a2, &a3) == 0xF0 + 120);
    int up = 1, wraps = 0;
    for (int w = 1; w < 16; w++) {
        struct SortObj lo = a2, hi = a2;
        lo.weight = (uint8_t)(8 * (w - 1));
        hi.weight = (uint8_t)(8 * w);
        rules[RULE_WEIGHT_FIX] = 1;
        up &= CheckWeightOdds(0xF0, &hi, &a3) > CheckWeightOdds(0xF0, &lo, &a3);
        rules[RULE_WEIGHT_FIX] = 0;
        wraps |= CheckWeightOdds(0xF0, &hi, &a3) < CheckWeightOdds(0xF0, &lo, &a3);
    }
    CHECK(up && wraps);
    a3.weight = 60; a2.weight = 60;                       /* (a computer's check, base $78: no wrap, the same) */
    rules[RULE_WEIGHT_FIX] = 0;
    uint16_t c = CheckWeightOdds(0x78, &a2, &a3);
    rules[RULE_WEIGHT_FIX] = 1;
    CHECK(CheckWeightOdds(0x78, &a2, &a3) == c && c == 0x78);
    classic_rules();
}

/* the NOSE4Web fixes (src/rules.h FIX_x): a bit each in RULE_FIXES_1-3; the touch list's (touch_list) give and go and puck won back */
static void touches(struct Team *tm, const int *who, int n) { for (int k = 0; k < n; k++) touch_list(tm, (uint16_t)who[k]); }
static void nose4web(void)
{
    classic_rules();
    for (int f = 0; f < FIX_COUNT; f++) CHECK(!FIX(f));
    rules[RULE_FIXES_3] = 1 << (FIX_INSTIGATOR - 16);
    CHECK(FIX(FIX_INSTIGATOR) && !FIX(FIX_HYBRIDICING) && !FIX(FIX_COMEBACK));
    rules[RULE_FIXES_3] = (uint8_t)(1 << (FIX_GREENFAN - 16));
    CHECK(FIX(FIX_GREENFAN) && !FIX(FIX_INSTIGATOR));
    rules[RULE_FIXES_3] = (uint8_t)(1 << (FIX_OFFLINESC1 - 16));
    CHECK(FIX(FIX_OFFLINESC1) && !FIX(FIX_NOICING));
    rules[RULE_FIXES_3] = 0;
    rules[RULE_FIXES_4] = (uint8_t)(1 << (FIX_GOALIEBLADE - 24));   /* (the fourth byte) */
    CHECK(FIX(FIX_GOALIEBLADE) && !FIX(FIX_SNIPING) && !FIX(FIX_CROWD) && !FIX(FIX_OFFLINESC1));
    rules[RULE_FIXES_4] = (uint8_t)(1 << (FIX_CROWD - 24));
    CHECK(FIX(FIX_CROWD) && !FIX(FIX_GOALIEBLADE));
    classic_rules();
    CHECK(N4W(RULE_N4W_PENALTY_SECONDS, 0x3C) == 0x3C && N4W(RULE_N4W_GOALIE_HOLD, 0x8C) == 0x8C);   /* (NOSE4Web's numbers: the cartridge's at 0) */
    rules[RULE_N4W_PENALTY_SECONDS] = 3; rules[RULE_N4W_GOALIE_HOLD] = 3; rules[RULE_N4W_HOT_COLD] = 3; rules[RULE_N4W_BURST_PUSH] = 1;
    CHECK(N4W(RULE_N4W_PENALTY_SECONDS, 0x3C) == 30 && N4W(RULE_N4W_GOALIE_HOLD, 0x8C) == 300 && N4W(RULE_N4W_HOT_COLD, 9) == 1
          && N4W(RULE_N4W_BURST_PUSH, 0) == 32);
    for (int r = RULE_N4W_GOALIE_HOLD; r <= RULE_N4W_LAST; r++)   /* (every choice a number, and as many numbers as choices) */
        for (int c = 1; c < rule_options[r].count; c++) CHECK(n4w_number(r, c) > 0 || (r == RULE_N4W_BURST_COST && c == 2));
    classic_rules();
    {                                                      /* (overtime skaters: 6 less the choice less the box, at least 4) */
        struct Team ot;
        memset(&ot, 0, sizeof ot);
        rules[RULE_N4W_OT_SKATERS] = 1;
        CHECK(n4w_ot_target(&ot) == 5);
        rules[RULE_N4W_OT_SKATERS] = 2;
        CHECK(n4w_ot_target(&ot) == 4);
        rules[RULE_N4W_OT_SKATERS] = 1;
        ot.tmpdst[3] = 0x2000 | 120;                       /* one in the box */
        ot.tmpdst[4] = 0x4000 | 300;                       /* a coincidental major: not counted */
        CHECK(n4w_ot_target(&ot) == 4);
        ot.tmpdst[5] = 0x2000 | 60;
        CHECK(n4w_ot_target(&ot) == 4);                    /* never below 4 */
        rules[RULE_N4W_OT_SKATERS] = 0;
        CHECK(pen_addr(0x12) < 0x100000 && rom_ptr(pen_addr(0x12))[0] == 0x0A);   /* (injury penalty names: Roughing's data, */
        const uint8_t *k = rom_ptr(pen_addr(0x40));        /*  the port's own Kneeing at $40) */
        CHECK(k[0] == 0x0A && k[1] == 0x02 && k[3] == 0x0A && memcmp(k + 4, "Kneeing", 7) == 0 && k[12] == 0 && k[13] == 4);
        CHECK(memcmp(rom_ptr(pen_addr(0x42)) + 4, "Boarding", 8) == 0 && memcmp(rom_ptr(pen_addr(0x3E)) + 4, "Elbowing", 8) == 0);
    }
    classic_rules();
    struct Team tm;
    static const int gg[] = { 3, 2, 1, 2, 1 };             /* C to B to A to B to A */
    memset(&tm, 0, sizeof tm);
    tm.tmtouch1 = tm.tmtouch2 = tm.tmtouch3 = 0xFFFF;
    touches(&tm, gg, 5);
    CHECK(tm.tmtouch1 == 1 && tm.tmtouch2 == 2 && (int16_t)tm.tmtouch3 < 0);   /* the cartridge: C's assist lost (st: the high byte) */
    rules[RULE_FIXES_2] = 1 << (FIX_ASSIST2 - 8);
    memset(&tm, 0, sizeof tm);
    tm.tmtouch1 = tm.tmtouch2 = tm.tmtouch3 = 0xFFFF;
    touches(&tm, gg, 5);
    CHECK(tm.tmtouch1 == 1 && tm.tmtouch2 == 2 && tm.tmtouch3 == 3);
    classic_rules();
    for (int fix = 0; fix < 2; fix++) {                    /* 5 wins the puck back (the last touch already), passes to 6 */
        rules[RULE_FIXES_2] = (uint8_t)(fix << (FIX_REGAINASSIST - 8));
        memset(&tm, 0, sizeof tm);
        tm.tmtouch1 = 5; tm.tmtouch2 = 7; tm.tmtouch3 = 0xFFFF; tm.tmflags = 8;
        touch_list(&tm, 5);
        touch_list(&tm, 6);
        CHECK(tm.tmtouch1 == 6 && tm.tmtouch2 == (fix ? 5 : 7));
    }
    classic_rules();
}

/* the Rosters page's overall ratings (native/ratings.c, reckoned without the game's RAM) as the
 * cards show them (CalcAttrib with the overall weights, no streak, x 100 / its divisor,
 * AttribAdjust): every player of the cartridge */
static void overall_ratings(void)
{
    int players = 0, same = 0;
    for (int t = 0; t < (int)SYM_NumTeams; t++) {
        memset(&g, 0, sizeof g);
        struct Team *tm = team_struct(0);
        memset(tm->tmHotCold, 0, sizeof tm->tmHotCold);               /* (no streaks) */
        tm->tmteam = (uint16_t)t;                           /* (as InitTeamStructure makes it) */
        tm->tmdata = rosters_team((uint16_t)t)->data;
        uint16_t count = GetPlayerCount(tm), goalies = GetGoalieCount(tm);
        for (uint16_t p = 0; p < count; p++) {
            const struct RosterPlayer *P = &rosters_team((uint16_t)t)->player[p];   /* his number, then his 14 ratings */
            const uint8_t *nib = P->rating;
            int goalie = p < goalies, number = (P->number >> 4) * 10 + (P->number & 15);
            uint16_t div, v = CalcAttrib(p, tm, rd32(rom_ptr(goalie ? SYM_GAttribOverallMask : SYM_PAttribOverallMask)), &div);
            int want = AttribAdjust((uint16_t)m68k_divu((uint32_t)v * 100u, div));
            players++;
            same += rating_overall(rom_cart, nib, number, goalie, NULL) == want;
        }
    }
    printf("  overall ratings: %d of %d players as their cards'\n", same, players);
    CHECK(players > 600 && same == players);
}

/* the Rosters page's other ratings (native/ratings.c's rating_column) as the roster screen shows
 * them (GetNameandAttrib: CalcAttrib with the column's mask, no streak; AttribRating's x 100 / its
 * divisor, AttribAdjust; AttribWeight's pounds): every player of the cartridge, every column of
 * PAttribColumns (skaters) or GAttribColumns (goalies) those show, the overall ratings aside */
static void column_ratings(void)
{
    int checked = 0, same = 0, columns = 0;
    for (int t = 0; t < (int)SYM_NumTeams; t++) {
        memset(&g, 0, sizeof g);
        struct Team *tm = team_struct(0);                 /* (no streaks) */
        tm->tmteam = (uint16_t)t;
        tm->tmdata = rosters_team((uint16_t)t)->data;
        uint16_t count = GetPlayerCount(tm), goalies = GetGoalieCount(tm);
        for (uint16_t p = 0; p < count; p++) {
            const struct RosterPlayer *P = &rosters_team((uint16_t)t)->player[p];
            int goalie = p < goalies, number = (P->number >> 4) * 10 + (P->number & 15), cols = 0;
            uint32_t overall = rd32(rom_ptr(goalie ? SYM_GAttribOverallMask : SYM_PAttribOverallMask));
            for (uint32_t a = goalie ? SYM_GAttribColumns : SYM_PAttribColumns; (int16_t)rd16(rom_ptr(a)) >= 0; a += rd16(rom_ptr(a)) + 4u) {
                uint32_t sel = rd32(rom_ptr(a + rd16(rom_ptr(a))));
                uint32_t handler = SYM_attribjmp + (uint32_t)(int16_t)rd16(rom_ptr(SYM_attribjmp + (int16_t)(uint16_t)sel));
                if ((handler != SYM_AttribRating && handler != SYM_AttribWeight) || sel == overall || (uint16_t)sel <= 2) continue;
                uint16_t div, v = CalcAttrib(p, tm, sel, &div);
                int weight = handler == SYM_AttribWeight;
                int want = weight ? 140 + 8 * v : AttribAdjust((uint16_t)m68k_divu((uint32_t)v * 100u, div));
                int got = weight ? 140 + 8 * P->rating[LR_WEIGHT] : rating_column(rom_cart, P->rating, number, sel >> 16);
                checked++;
                cols++;
                same += got == want;
            }
            if (cols > columns) columns = cols;
        }
    }
    printf("  roster screen ratings: %d of %d as the screen shows them (up to %d columns a player)\n", same, checked, columns);
    CHECK(checked > 6000 && same == checked);
}

/* the Sega CD's changes (RULE_CD_*): its uniforms' colours, and ClearShotData's length */
static void sega_cd(void)
{
    uint16_t hfd[16], otw[16];
    memcpy(hfd, rosters_team(9)->colours[0], sizeof hfd);
    memcpy(otw, rosters_team(15)->colours[1], sizeof otw);
    CHECK(hfd[9] == 0x042 && otw[4] == 0x002 && otw[12] == 0x444);   /* (the cartridge's) */
    cd_colours(9, 0, hfd);
    cd_colours(15, 1, otw);
    CHECK(hfd[9] == 0x264 && otw[4] == 0x200 && otw[5] == 0x200 && otw[8] == 0x006 && otw[10] == 0 && otw[11] == 0 && otw[12] == 0);
    uint16_t same[16];
    memcpy(same, rosters_team(9)->colours[1], sizeof same);   /* (HFD away: the same on the disc) */
    cd_colours(9, 1, same);
    CHECK(!memcmp(same, rosters_team(9)->colours[1], sizeof same));
    for (int cd = 0; cd < 2; cd++) {
        classic_rules();
        rules[RULE_CD_CLEARSHOT] = (uint8_t)cd;
        ram_fill(RAM(outputbuffer), 0xAA, 0xE4 * 2);
        ClearShotData();
        CHECK(r16(RAM(outputbuffer), 0x71 * 2) == 0);     /* (the last word the disc clears) */
        CHECK(r16(RAM(outputbuffer), 0x72 * 2) == (cd ? 0xAAAA : 0));
    }
    classic_rules();
}









/* RULE_FIGHT_RATINGS (mods/fight/fight.c fight_rating): the cartridge's value unless both it and RULE_FIGHT are on and the host has ratings;
 * never for a goalie; the host's value, made even and kept in 0-14 */
static int fake_rating(const char *name, int cart) { return !strcmp(name, "Bob Probert") ? 14 : !strncmp(name, "Wayne", 5) ? 15 : cart; }
static void fight_ratings(void)
{
    int det = -1, s = -1, la = -1, w = -1;
    for (int t = 0; t < rosters.teams; t++) {
        const struct RosterTeam *T = rosters_team((uint16_t)t);
        for (int k = 0; k < T->players; k++) {
            const uint8_t *n = T->player[k].name.s + 2;
            if (!memcmp(n, "Bob Probert", 11)) { det = t; s = k; }
            if (!memcmp(n, "Wayne Gretzky", 13) && la < 0) { la = t; w = k; }
        }
    }
    CHECK(det >= 0 && la >= 0);
    if (det < 0 || la < 0) return;
    uint8_t cart = rosters_team((uint16_t)det)->player[s].rating[LR_HANDED_FIGHTING] & 0xE;
    fight_rating_hook = fake_rating;
    CHECK(fight_rating((uint16_t)det, (uint16_t)s, cart) == cart);          /* (both off) */
    rules[RULE_FIGHT_RATINGS] = 1;
    CHECK(fight_rating((uint16_t)det, (uint16_t)s, cart) == cart);          /* (Fighting off: nothing changes) */
    rules[RULE_FIGHT] = 1;
    CHECK(fight_rating((uint16_t)det, (uint16_t)s, cart) == 14);
    CHECK(fight_rating((uint16_t)la, (uint16_t)w, 2) == 2);                 /* (15: out of range, the cartridge's) */
    CHECK(fight_rating((uint16_t)det, 0, 6) == 6);                          /* (a goalie) */
    rules[RULE_FIGHT_RATINGS] = 0;
    CHECK(fight_rating((uint16_t)det, (uint16_t)s, cart) == cart);
    fight_rating_hook = NULL;
    classic_rules();
}


/* mods/fight/fight.c checkfight: no fight with a player out of play (pf2unav: injured, or kept off a penalty shot), nor from a
 * penalty shot's call (BA_PS_flags bit 3) through its attempt (bit 2), nor in a shootout (gmode2 bit 0): a fight there took the
 * puck off its penalty shot job and play never came back (Abdul 2026-12-14). NHL 92's roll, two hard hits: always a fight */
static void fight_stops(void)
{
    classic_rules();
    rules[RULE_FIGHT] = 1;
    fight_opt_set(3);                                      /* (NHL 92's) */
    struct SortObj *a2 = sortobj(2), *a3 = sortobj(8), *pk = sortobj(puckscnum);
    for (int c = 0; c < 5; c++) {
        memset(a2, 0, sizeof *a2); memset(a3, 0, sizeof *a3);
        a2->SCnum = 2; a3->SCnum = 8; a2->position = a3->position = 3;
        a2->Xpos = 0x60; a3->Xpos = 0x6C; a2->Ypos = a3->Ypos = 0x200;
        a2->impact = a3->impact = 0x7FFF;
        pk->pflags2 = 0; g.gmode = 0; g.gmode2 = 0; g.BA_PS_flags = 0;
        if (c == 0) a2->pflags2 = 1 << 2;                 /* (pf2unav: injured, or kept off a penalty shot) */
        if (c == 1) g.BA_PS_flags = HI(3);                 /* (a penalty shot called) */
        if (c == 2) g.BA_PS_flags = HI(2);                 /* (its attempt) */
        if (c == 3) g.gmode2 = HI(0);                      /* (a shootout) */
        checkfight(a2, a3);
        CHECK(((a3->pflags2 & (1 << pf2fight)) != 0) == (c == 4));
    }
    g.BA_PS_flags = 0; g.gmode2 = 0;
    fight_opt_set(0);
    classic_rules();
}

/* RULE_TICKER_HL (mods/ticker/ticker.c): the cartridge's InitScores leaves the other games at periods 0-2, so the pregame's UpdateScores
 * never asks for a highlight; with the rule a game can be at period 3 then, and a close one goes to overtime with gsfhl */
static void ticker(void)
{
    for (int rule = 0; rule <= 1; rule++) {
        int most = 0, hl = 0;
        for (uint32_t seed = 1; seed <= 200; seed++) {
            classic_rules();
            rules[RULE_TICKER_HL] = (uint8_t)rule;
            memset(&g, 0, sizeof g);
            g.seed = seed * 0x9E3779B9u;
            g.gamelevel = 0;                                 /* (the first round: 8 games) */
            g.gamenum = 0;
            for (int k = 0; k < 8; k++) { g.matchups[k].gst1 = (uint16_t)(2 * k); g.matchups[k].gst2 = (uint16_t)(2 * k + 1); }
            InitScores();
            for (int k = 1; k < 8; k++) if ((int)g.matchups[k].gsper > most) most = g.matchups[k].gsper;
            UpdateScores();                                  /* (the pregame's, PeriodOver_sp) */
            for (int k = 1; k < 8; k++) if (g.matchups[k].gsflags & MU_HIGHLIGHT) { hl++; CHECK(g.matchups[k].gsper == 3); }
            CHECK(!(g.matchups[0].gsflags & MU_HIGHLIGHT) && g.matchups[0].gsper == 0);   /* (not the game being played) */
        }
        CHECK(most == (rule ? 3 : 2));
        CHECK(rule ? hl > 0 : hl == 0);
    }
    classic_rules();
    CHECK(ticker_init_periods() == 3);
}


/* NHL 95 Genesis's moves (mods/moves/moves.c): their animations end and use the cartridge's frames; the fake shot (A let go in the attacking
 * zone, the wind up of a shot that does not go) and the drop pass (A with the pad back, a quarter speed on the ice), each 1 of its rule,
 * over once someone else has the puck; the state's bytes go and come back. The other numbers of mods/moves/anims.h are an extension's */
static void moves(void)
{
    classic_rules();
    moves_state_load(NULL);
    int bad = 0;
    for (int n = 0; n < MA_COUNT; n++) {
        if (!ma_port(n)) continue;
        const uint8_t *t = spa_table(MA_SPA(n));
        for (int d = 0; d < 8; d++) {
            const uint8_t *l = t + (int16_t)rd16(t + d * 2);
            int k = 0;
            for (; k < 12; k++) {
                uint16_t fr = rd16(l + 4 * k);
                if (fr < 1 || fr >= 0x2D0 || is_mod_frame(fr)) bad++;
                if ((int16_t)rd16(l + 4 * k + 2) < 0) break;
            }
            if (k == 12) bad++;
        }
    }
    CHECK(!bad);
    CHECK(mod_frame(0x3FF) == 0x3FF && mod_frame_pc(0x3FF) < 0 && mod_frame(SPFGoalie) == SPFGoalie);   /* (no extension: no mod frames) */
    CHECK(spa_table(SPAshotf) == rom_ptr(SYM_SPAlist + SPAshotf) && spa_table(SPAHold2) == rom_ptr(SYM_SPAlist + SPAHold2));
    struct SortObj *o = sortobj(1);
    for (int i = 0; i < 12; i++) { struct SortObj *q = sortobj(i); memset(q, 0, sizeof *q); q->SCnum = (int16_t)i; q->position = 3; q->Xpos = 0x60; q->Ypos = 0x200; }
    o->pflags = 1 << pfgoal; o->SPA = 0; g.sflags = 0; g.BA_PS_flags = 0; g.puckx[0] = 0; g.pucky = 0x60;
    CHECK(!moves_fake_g(o) && !moves_fake_pending());     /* (the rule off) */
    rules[RULE_FAKESHOT] = 1;
    g.pucky = 0x40;
    CHECK(!moves_fake_g(o));                               /* (outside the zone: a pass) */
    g.pucky = 0x60;
    CHECK(moves_fake_g(o) && (g.sflags & HI(sfssdir)) && (o->SPA == MA_SPA(MA_FAKEF_G) || o->SPA == MA_SPA(MA_FAKEB_G)));
    CHECK(moves_fake_end(o) && !(g.sflags & HI(sfssdir)) && o->SPA == SPAglide && !moves_fake_pending());
    CHECK(!moves_fake_pc(0x40, o) && !moves_scatter(o, sortobj(2)) && !moves_block_hold(o) && !moves_blocking(o));   /* (an extension's: none) */
    rules[RULE_DROPPASS] = 1;
    struct SortObj *pk = sortobj(puckscnum);
    pk->newpos = 0; pk->newpnum = 1;                       /* (player 1 has the puck) */
    moves_frame();
    CHECK(!moves_drop_g(1, o) && moves_drop_g(2, o) && moves_dropping() && (g.sflags & HI(sfspdir)));
    CHECK(moves_pass_spa(SPApassf) == MA_SPA(MA_DROP_G) && moves_pass_spa(SPApassb) == MA_SPA(MA_DROPB_G) && moves_pass_spa(SPAgswing) == SPAgswing);
    int16_t t = 5;
    CHECK(moves_drop_time(&t) && t == 20);
    g.puckvx = 0x1000; g.puckvy = (uint16_t)-0x800; g.puckvz[0] = 0x300;
    moves_drop_loose();
    CHECK(g.puckvx == 0x400 && (int16_t)g.puckvy == -0x200 && g.puckvz[0] == 0);
    uint8_t a[MOVES_STATE_SIZE], b[MOVES_STATE_SIZE];
    CHECK(moves_state_save(a) == MOVES_STATE_SIZE && moves_state_load(a) == 0 && moves_state_save(b) && !memcmp(a, b, sizeof a));
    CHECK(moves_shared()->flags == a[0]);
    pk->newpos = 0xFF; pk->newpnum = 0xFF;
    moves_frame();
    CHECK(!moves_dropping());
    memcpy(b, a, sizeof b); b[0] = 8; CHECK(moves_state_load(b) < 0);
    pk->newpos = 0; pk->newpnum = 0;
    g.sflags = 0;
    moves_state_load(NULL);
    classic_rules();
}

/* the host's side of the rules (native/rules.c, linked in): the menus' defaults, the Widescreen setting and the state's part. Its
 * host calls stand in here: no netplay session unless net_on, the cartridge's roster set */
static int net_on;
int native_net_on(void) { return net_on; }
int native_net_session(uint8_t *v, int *sent, int *host) { (void)v; (void)sent; (void)host; return 0; }
const char *native_net_identity(const char *setup) { (void)setup; return ""; }
void clock_set_original(int on) { (void)on; }
int rosters_list(const char *const **names, const char *const **labels) { static const char *const n[1] = { "cartridge" }; *names = n; *labels = n; return 1; }
const char *rosters_list_dir(int i, char *out, size_t size) { (void)i; (void)out; (void)size; return NULL; }
void rosters_next(const char *dir) { (void)dir; }
int rosters_session_entry(void) { return 0; }
uint64_t rosters_hash(void) { return 0; }
const char *rosters_dir(void) { return ""; }
int rosters_use(const char *dir, uint64_t hash) { (void)dir; (void)hash; return 0; }
int (*rosters_ice_rule)(void);
int rosters_fourth_line(uint16_t team, uint8_t f4[3]) { (void)team; (void)f4; return 0; }   /* (mods/fourlines/lines4.c: no roster set here) */
int score92_logo(uint16_t team, uint8_t rgb[16 * 16 * 3]) { (void)team; memset(rgb, 0, 16 * 16 * 3); return -1; }   /* (mods/scorebox92/scorebox92.c: no roster set here) */
void score92_made(int side, int first, const uint8_t rgb[16 * 16 * 3], const uint8_t tiles[128], const uint16_t attrs[4], const uint8_t shown[16 * 16 * 3]) { (void)side; (void)first; (void)rgb; (void)tiles; (void)attrs; (void)shown; }   /* (score92color.h: no host here) */
const char *rosters_error(void) { return ""; }

/* every rule's default is the original's: a new install (settings.ini and the menus at their defaults) plays the cartridge's game,
 * the rink announcer's timing ("talks over the face off") among them; Recommended and the other presets pick their own */
static void defaults(void)
{
    for (int i = 0; i < RULE_COUNT; i++) {
        if (rule_options[i].def != rule_classic[i]) printf("  %s defaults to %d\n", rule_options[i].key, rule_options[i].def);
        CHECK(rule_options[i].def == rule_classic[i]);
    }
    int v[RULE_COUNT];
    for (int i = 0; i < RULE_COUNT; i++) v[i] = rule_options[i].def;
    rules_next(v, NULL);
    CHECK(rules_classic());
    rules_power_on();
    CHECK(!memcmp(rules, rule_classic, sizeof rules));
}

/* a state of an older version v made from st (version 23): the parts it had then (zeros: an extension's now, which this build
 * skips) with the moves' where it had them; its size */
static size_t old_state(uint8_t *out, const uint8_t *st, int v)
{
    size_t dir = 2 + RULE_COUNT + 9 + st[2 + RULE_COUNT + 8], at = dir;
    if (v == 22) {                                         /* (no extra buttons' part) */
        memcpy(out, st, dir + MOVES_STATE_SIZE);
        out[0] = 22;
        at = dir + MOVES_STATE_SIZE;
        out[at++] = 0; out[at++] = 0;
        return at;
    }
    size_t ref = v >= 17 ? 43 : v >= 12 ? 38 : v == 11 ? 33 : v == 10 ? 29 : v >= 6 ? 22 : 0, walk = v >= 16 ? 10 : v >= 13 ? 9 : 0;
    size_t before = ref + (v >= 7 ? 372 : 0) + (v >= 8 ? 3 : 0), after = walk + (v >= 15 ? 4 : 0) + (v >= 18 ? 1 : 0) + (v == 19 || v == 20 ? 16 : 0);
    memcpy(out, st, dir);
    out[0] = (uint8_t)v;
    memset(out + at, 0, before); at += before;
    if (v >= 9) { memcpy(out + at, st + dir, MOVES_STATE_SIZE); at += MOVES_STATE_SIZE; }
    memset(out + at, 0, after); at += after;
    if (v >= 20) { out[at++] = 0; out[at++] = 0; }
    return at;
}

/* the wide view (src/view.h): 16:9 makes the picture wide (RULE_VIEW 1) and nothing of the play. The game's camera keeps the
 * cartridge's reach ($3C) and a pad's goalie is off screen where the cartridge's is; the picture's camera (view_cam) stays within
 * the wide picture. Wide play (2), taken out on 2026-12-04, is not a value the rule takes: a state with it loads as the wide
 * picture */
static void wide_view(void)
{
    int v[RULE_COUNT] = { 0 };
    net_on = 0;
    rules_next(v, NULL);
    rules_widescreen(1);
    rules_power_on();
    CHECK(rules[RULE_VIEW] == 1 && view_wide());
    uint8_t sent[RULE_COUNT];
    rules_next_send(sent);
    CHECK(sent[RULE_VIEW] == 1);
    v[RULE_VIEW] = 2;                                      /* (wide play, taken out: Classic, then 16:9's wide picture) */
    rules_next(v, NULL);
    rules_power_on();
    CHECK(rules[RULE_VIEW] == 1);
    v[RULE_VIEW] = 0;
    rules_next(v, NULL);
    net_on = 1;                                            /* (a session: the host's settings say it) */
    rules_power_on();
    CHECK(rules[RULE_VIEW] == 0);
    net_on = 0;
    rules_widescreen(0);
    rules_power_on();
    CHECK(rules[RULE_VIEW] == 0);
    CHECK(rules_arg("view=wide play") != NULL && rules_arg("view=wide") == NULL && rules_arg("view=2") != NULL && rules_arg("view=0") == NULL);

    /* the game's camera: the target far to the right, the view followed until it stops */
    static const int reach[2] = { 0x3C, 0x3C }, pic[2] = { 0x3C, VIEW_HPOS };
    for (int view = 0; view < 2; view++) {
        classic_rules();
        rules[RULE_VIEW] = (uint8_t)view;
        g.sflags |= HI(sfslock);
        g.xc1 = 0x100; g.yc1 = 0; g.Hpos = 0; g.Vpos = 0;
        for (int k = 0; k < 200; k++) checkwindow();
        CHECK((int16_t)g.Hpos == reach[view] && view_cam() == pic[view]);
        g.xc1 = (uint16_t)-0x100;
        for (int k = 0; k < 400; k++) checkwindow();
        CHECK((int16_t)g.Hpos == -reach[view] && view_cam() == -pic[view]);
        g.sflags &= (uint16_t)~HI(sfslock);
    }

    /* a pad's goalie $80 right of the view's middle: off screen on the cartridge's 256 (the computer takes him over), with the
     * wide picture too */
    for (int view = 0; view < 2; view++) {
        classic_rules();
        rules[RULE_VIEW] = (uint8_t)view;
        struct SortObj *gk = sortobj(0);
        memset(gk, 0, sizeof *gk);
        gk->pflags = 1 << pfjoycon | 1 << pfalock;          /* (pfalock: no further than the test) */
        gk->Xpos = 0x80; gk->Ypos = 0x100;                    /* (not in front of his net: no stoppage) */
        g.Hpos = 0; g.Vpos = 0x100;
        assgoaliectrl(&g.teams[0], gk);
        CHECK(gk->pflags3 & (1 << pf3gctrl));
    }
    rules[RULE_VIEW] = 1;
    CHECK(view_more() == VIEW_SHIFT);
    rules[RULE_VIEW] = 0;
    CHECK(view_more() == 0);

    /* the state's part (version 25): the rules, the roster set, the moves' part, the extra buttons', the lines', the CPU opponent's and an extension's (none here: its two length bytes
     * 0). Older versions (old_state) had more parts, an extension's now (ext_state_old: this build skips them), and their Fake shot and
     * Drop pass had NHL 95 Genesis's as 2 (loaded as 1); version 13's 1 loads as 1, and a 2 (wide play, taken out) as 1 */
    classic_rules();
    moves_state_load(NULL);
    static uint8_t st[4096], ost[4096];
    for (int view = 0; view < 2; view++) {
        classic_rules();
        rules[RULE_VIEW] = (uint8_t)view;
        rules[RULE_FAKESHOT] = 1;
        size_t n = rules_state_save(NULL, NULL);
        CHECK(n <= sizeof st && rules_state_save(NULL, st) == n && st[0] == 25 && st[n - 2] == 0 && st[n - 1] == 0);
        CHECK(n == (size_t)(2 + RULE_COUNT + 9 + st[2 + RULE_COUNT + 8] + MOVES_STATE_SIZE + PADX_STATE_SIZE + LINES4_STATE_SIZE + CPU_STATE_SIZE + 2));
        {   /* (the extra buttons' part: a pad's last extra kept; one out of range is not this game's) */
            size_t px = 2 + RULE_COUNT + 9 + st[2 + RULE_COUNT + 8] + MOVES_STATE_SIZE;
            st[px + 1] = PADX_LINE_B;
            uint8_t back[PADX_STATE_SIZE];
            CHECK(rules_state_load(NULL, st, n) == 0 && padx_state_save(back) == PADX_STATE_SIZE && back[1] == PADX_LINE_B);
            st[px + 1] = PADX_COUNT;
            CHECK(rules_state_load(NULL, st, n) < 0);
            st[px + 1] = 0;
            padx_state_load(NULL);
        }
        classic_rules();
        CHECK(rules_state_load(NULL, st, n) == 0 && rules[RULE_VIEW] == view && rules[RULE_FAKESHOT] == 1);
        st[n - 1] = 1;                                     /* (an extension's part this build has none of: not this game's) */
        CHECK(rules_state_load(NULL, st, n) < 0 && rules_state_load(NULL, st, n + 1) < 0);
        st[n - 1] = 0;
        {   size_t on = old_state(ost, st, 22);           /* (version 22: no extra buttons' part, none pressed) */
            classic_rules();
            CHECK(rules_state_load(NULL, ost, on) == 0 && rules[RULE_VIEW] == view && rules[RULE_FAKESHOT] == 1);
            CHECK(rules_state_load(NULL, ost, on + 1) < 0 && rules_state_load(NULL, ost, on - 1) < 0);
        }
        for (int ver = 5; ver <= 21; ver++) {
            size_t on = old_state(ost, st, ver);
            ost[2 + RULE_FAKESHOT] = 2;                    /* (then NHL 95 Genesis's) */
            classic_rules();
            CHECK(rules_state_load(NULL, ost, on) == 0 && rules[RULE_VIEW] == view && rules[RULE_FAKESHOT] == 1);
            CHECK(rules_state_load(NULL, ost, on + 1) < 0 && rules_state_load(NULL, ost, on - 1) < 0);
            ost[2 + RULE_FAKESHOT] = 1;                    /* (then NHL 95 PC's: an extension's choice now, none here) */
            CHECK(rules_state_load(NULL, ost, on) < 0);
            if (ver == 13) {
                ost[2 + RULE_FAKESHOT] = 0;
                ost[2 + RULE_VIEW] = 2;                    /* (wide play, taken out: the wide picture) */
                classic_rules();
                CHECK(rules_state_load(NULL, ost, on) == 0 && rules[RULE_VIEW] == 1);
            }
        }
    }
    st[0] = 26;                                          /* (a newer version: not this build's) */
    CHECK(rules_state_load(NULL, st, rules_state_save(NULL, NULL)) < 0);
    classic_rules();
}





/* the extra buttons (mods/extrabuttons/padx.c): a press does its extra once, however long it is held; each pad its own (pads 3 and 4 by the four
 * way play's joypuckcarrier); Manual / auto goalie toggles the pad's own goalie mode, as the pause menu's item does */
extern uint8_t test_pad_extra[4];
static void extra_buttons(void)
{
    classic_rules();
    padx_state_load(NULL);
    struct SortObj *o = sortobj(1);
    g.OptNOP = 1; g.cont1team = 1; g.cont2team = 2; g.goaliemode1 = g.goaliemode2 = 0;
    g.joypuckcarrier = 0xFFFF;
    test_pad_extra[0] = PADX_GOALIE_MODE;
    padx_input(0, o);
    CHECK(g.goaliemode1 == 1 && g.goaliemode2 == 0);
    padx_input(0, o);                                      /* (still held: nothing more) */
    CHECK(g.goaliemode1 == 1);
    test_pad_extra[0] = 0;
    padx_input(0, o);
    test_pad_extra[0] = PADX_GOALIE_MODE;
    padx_input(0, o);
    CHECK(g.goaliemode1 == 0);
    test_pad_extra[1] = PADX_GOALIE_MODE;                  /* (pad 2) */
    padx_input(2, o);
    CHECK(g.goaliemode2 == 1 && g.goaliemode1 == 0);
    g.joypuckcarrier = 0;                                  /* (pad 3, in pad 1's place) */
    test_pad_extra[2] = PADX_GOALIE_MODE;
    padx_input(0, o);
    CHECK(g.goaliemode1 == 1);
    uint8_t st[PADX_STATE_SIZE];
    CHECK(padx_state_save(st) == PADX_STATE_SIZE && st[0] == PADX_GOALIE_MODE && st[1] == PADX_GOALIE_MODE && st[2] == PADX_GOALIE_MODE && st[3] == 0);
    padx_state_load(NULL);                                 /* (a state from before: none pressed, so the held one counts again) */
    padx_input(0, o);
    CHECK(g.goaliemode1 == 0);
    g.OptNOP = 0;                                          /* (the demo: the menu's item does nothing) */
    test_pad_extra[2] = 0;
    padx_input(0, o);
    test_pad_extra[2] = PADX_GOALIE_MODE;
    padx_input(0, o);
    CHECK(g.goaliemode1 == 0);
    memset(test_pad_extra, 0, sizeof test_pad_extra);
    padx_state_load(NULL);
    g.joypuckcarrier = 0xFFFF;
}

/* the difficulty ladder (mods/difficulty): Original changes nothing; a step adds its values to the computer team's ratings and
 * takes from the pad team's; Catch-up, the referee's lean, Custom; Auto level's steps in the save RAM (the cartridge's layout) */
extern uint8_t test_sram[0x2000];
static void difficulty(void)
{
    struct SortObj home, away;
    memset(&home, 0, sizeof home);
    memset(&away, 0, sizeof away);
    home.position = away.position = 4;
    away.pflags = 1 << pfteam;
    home.aggress = away.aggress = 5;
    classic_rules();
    memset(test_sram, 0, sizeof test_sram);
    g.cont1team = 1, g.cont2team = g.cont3team = g.cont4team = 0;   /* (the home team a pad's, the visitors the computer's) */
    g.teams[0].tmscore = g.teams[1].tmscore = 0;
    g.OptPlayMode = 0;
    CHECK(!DF_ON() && df_step() == 0);
    rules[RULE_DIFFICULTY] = 1;                           /* (1 Human-like: the ratings the cartridge's) */
    g.TempWord2 = 7;
    CHECK(df_add(50, &away) == 50 && df_add(50, &home) == 50);
    rules[RULE_DIFFICULTY] = 6;                           /* (6 Pro, the blend: a forward of the computer's 20 -> 26, yours 20 -> 14, a goalie 20 -> 27; leans Shoots 2, Hits 3, Reacts 2) */
    g.TempWord2 = 7;                                      /* (shot power: Offence) */
    CHECK(df_add(20, &away) == 26 && df_add(20, &home) == 14);
    g.TempWord2 = 8;                                      /* (checking: Defence, Hits) */
    CHECK(df_add(20, &away) == 29 && df_add(20, &home) == 14);
    g.TempWord2 = 5;                                      /* (offensive awareness: Offence, Reacts) */
    CHECK(df_add(20, &away) == 28);
    g.TempWord2 = 0xD;                                    /* (shoot / pass odds: no group, Shoots) */
    CHECK(df_add(20, &away) == 22 && df_add(20, &home) == 20);
    g.TempWord2 = 0xF;                                    /* (aggression, and a number past the table: none) */
    CHECK(df_add(50, &away) == 50);
    g.TempWord2 = 0x10;
    CHECK(df_add(50, &away) == 50);
    away.position = 0, g.TempWord2 = 0xD;                 /* (a goalie: every rating the Goalie group's) */
    CHECK(df_add(20, &away) == 27);
    away.position = 4;
    g.TempWord2 = 7;
    g.cont2team = 2;                                      /* (two pad teams: nothing changes) */
    CHECK(df_add(50, &away) == 50 && df_add(50, &home) == 50);
    g.cont1team = g.cont2team = 0;                        /* (no pad: nothing either) */
    CHECK(df_add(50, &away) == 50);
    g.cont1team = 1;
    rules[RULE_DF_CATCHUP] = 1;                           /* (Catch-up: the computer two down, +2 to its group ratings) */
    g.teams[0].tmscore = 2;
    CHECK(df_add(20, &away) == 28 && df_add(20, &home) == 14);
    g.teams[0].tmscore = 1;
    CHECK(df_add(20, &away) == 26);
    g.teams[0].tmscore = 0;
    rules[RULE_DF_CATCHUP] = 0;
    CHECK(df_ref_base(&away) == 0x23 + 8 && df_ref_base(&home) == 0x23 - 4);   /* (the referee's lean: $28 - Agr, +8 the computer's checker) */
    rules[RULE_DIFFICULTY] = 11;                          /* (Custom: CPU offence +3, your offence -6, the computer's shot power +2) */
    rules[RULE_DF_CUSTOM0 + 0] = 3, rules[RULE_DF_CUSTOM0 + 4] = 15, rules[RULE_DF_RATE0 + 4] = 2;
    rules[RULE_DF_CUSTOM0 + 9] = 20;                      /* (CPU hits more -1) */
    g.TempWord2 = 7;                                      /* (Custom scaling Blended: +3 lifts as the curve's row 3, -6 cuts as row 6) */
    CHECK(df_step() == 11 && df_add(20, &away) == 25 && df_add(20, &home) == 14);
    rules[RULE_DF_SCALE] = 1;                             /* (Flat: plain adds) */
    CHECK(df_add(50, &away) == 55 && df_add(50, &home) == 44);
    g.TempWord2 = 8;
    CHECK(df_add(50, &away) == 49);
    classic_rules();
    /* Auto level: each play mode's step in the save RAM (LineDataBase + $100), a 3 goal win up one, a 3 goal loss down one */
    rules[RULE_DIFFICULTY] = 4, rules[RULE_DF_AUTO] = 1;
    df_game_start();
    const uint8_t *at = test_sram + SYM_LineDataBase + 0x100;
    CHECK(at[0] == 4 && at[1] == 4 && at[2] == 2 && at[3] == 4 && df_step() == 4);
    g.gsp = 4, g.teams[0].tmscore = 5, g.teams[1].tmscore = 2;
    df_game_end();
    CHECK(at[0] == 5 && at[1] == 4 && df_step() == 5);
    g.OptPlayMode = 1;                                    /* (the playoffs: their own step) */
    CHECK(df_step() == 4);
    g.teams[0].tmscore = 0, g.teams[1].tmscore = 3;
    df_game_end();
    CHECK(at[0] == 5 && at[1] == 3);
    g.OptPlayMode = 4;                                    /* (a Shootout: no change) */
    df_game_end();
    CHECK(at[0] == 5 && at[1] == 3);
    g.OptPlayMode = 0, g.teams[1].tmscore = 4;            /* (a 1 goal win: no change) */
    g.teams[0].tmscore = 5;
    df_game_end();
    CHECK(at[0] == 5);
    rules[RULE_DIFFICULTY] = 7;                           /* (the row changed: every mode starts again at it) */
    CHECK(df_step() == 7);
    df_game_start();
    CHECK(at[0] == 7 && at[1] == 7 && at[3] == 7);
    uint8_t rec[16] = { 0 };
    df_rec_step(rec, 0);
    rules[RULE_DIFFICULTY] = 11;
    df_rec_step(rec, 1);
    CHECK(rec[0xE] == 0x7B);                              /* (the goals record's step high, the saves record's low) */
    classic_rules();
    memset(test_sram, 0, sizeof test_sram);
    g.gsp = 0, g.teams[0].tmscore = g.teams[1].tmscore = 0, g.cont1team = 0;
}

int main(void)
{
    const char *rom = getenv("NHL94_ROM");
    if (!rom_load(rom ? rom : "NHL 94 (UE) [!].gen")) { fprintf(stderr, "cannot load ROM (set NHL94_ROM)\n"); return 2; }
    rosters_retail();                                      /* (the roster set's tables, the cartridge's) */
    weights();
    overall_ratings();
    column_ratings();
    sega_cd();
    fight_ratings();
    fight_stops();
    moves();
    ticker();
    defaults();
    wide_view();
    extra_buttons();
    nose4web();
    difficulty();
    printf("rulestest: %d checks, %d failed\n", checks, fails);
    return fails != 0;
}
