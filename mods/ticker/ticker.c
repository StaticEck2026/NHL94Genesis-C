/* RULE_TICKER_HL: the score ticker's highlights from the pregame.
 *
 * The cartridge's InitScores (scoreboard94.asm, the same in NHLPA 93 and NHL 92) plays randomd0(3) = 0-2 periods of each other
 * game before the pregame, and PeriodOver_sp's UpdateScores one more, so at the pregame a game is at most in its 3rd period:
 * SetScore asks for a highlight only when it runs on a game already at period 3, so the first highlight can come at the first
 * intermission. With the rule (1) InitScores plays 0-3 periods: a game at period 3 meets the pregame's UpdateScores, which sends
 * it to overtime when it is within a goal (gsfhl), and DoHiLights plays it at the Start Game screen. 0 is the cartridge's
 * (native/vanilla/mods.c). The draw is still the game's randomd0, on the game's own seed, so netplay and states stay in step. */
#include "game.h"
#include "rules.h"

uint16_t ticker_init_periods(void)
{
    return RULE(RULE_TICKER_HL) ? 4 : 3;
}

/* With the rule, a pregame always has a highlight (Abdul: 'they didn't play any highlights in pregame'): when InitScores left no other
 * game in its 3rd period within a goal (1 time in 2 or so), one game the game's own random picks of those not over is played on to
 * its 3rd period, and when it is not within a goal the losing side's score is brought to one goal behind. A season game's ticker
 * (MU_REAL, today's real results): only a game that ended one goal apart and is this human game's (not MU_NOHL), its scores left
 * to season_ticker_score (tied at the end of its 3rd, the highlight decides it). */
void ticker_after_init(void)
{
    if (!RULE(RULE_TICKER_HL) || (int16_t)g.gamelevel > 1) return;
    int16_t n = (int16_t)GetShifter(NULL);
    int cand[64], nc = 0;
    for (int16_t d1 = n; d1 >= 0; d1--) {
        struct Matchup *a0 = &g.matchups[d1];
        if ((uint16_t)d1 == g.gamenum) continue;
        if (a0->gsflags & MU_NOHL) continue;              /* (a season game with no highlight in this game: SeasonTicker's GSNoHL) */
        if (a0->gsflags & MU_SERIES_OVER) continue;
        int16_t d = (int16_t)(a0->gss1 - a0->gss2);
        if (a0->gsper == 3 && d <= 1 && d >= -1) return;   /* (one will come) */
        if ((int16_t)a0->gsper > 3) continue;
        if (a0->gsflags & MU_REAL) {                      /* a season game's real result: only a game that ended one goal apart */
            int16_t r = (int16_t)(a0->gspotwins - a0->gspobwins);
            if (r != 1 && r != -1) continue;
        }
        if (nc < 64) cand[nc++] = d1;
    }
    if (!nc) return;
    struct Matchup *a0 = &g.matchups[cand[randomd0((uint16_t)nc)]];
    while (a0->gsper < 3) SetScore(a0);
    if (a0->gsflags & MU_REAL) return;                    /* (season_ticker_score keeps a real game's scores: tied at its 3rd) */
    if ((int16_t)(a0->gss1 - a0->gss2) > 1) a0->gss2 = (uint16_t)(a0->gss1 - 1);
    else if ((int16_t)(a0->gss2 - a0->gss1) > 1) a0->gss1 = (uint16_t)(a0->gss2 - 1);
}

/* The season mod's out-of-town games (NHL94Genesis mods/season ticker94.asm): a human season game's ticker holds
 * today's other games with their real results (SeasonTicker: gspotwins / gspobwins the real home / away goals,
 * gsflags bit 7). scoreboard94.asm's SetScore, the highlight's result and .ranres call these (TickerSetScore,
 * TickerHLResult, TickerFinal). */
static void real_target(const struct Matchup *a0, uint16_t *h, uint16_t *v, int16_t *d)
{
    *h = a0->gspotwins; *v = a0->gspobwins;
    *d = (int16_t)(*h - *v);
    if (*d == 1) (*h)--;                                 /* a one-goal game: the winner's last goal not in yet */
    if (*d == -1) (*v)--;
}
void season_ticker_score(struct Matchup *a0)
{
    if ((int16_t)a0->gsper >= 4) return;
    uint16_t h, v; int16_t d;
    if (a0->gsper == 3) {                                 /* the end of the 3rd */
        real_target(a0, &h, &v, &d);
        if (!(a0->gsflags & MU_NOHL) && (d == 1 || d == -1)) {
            a0->gss1 = h; a0->gss2 = v;
            a0->gsflags |= MU_HIGHLIGHT;                  /* tied in the 3rd: the highlight */
        } else {
            a0->gsper = 5;                                /* final: the real score (MU_NOHL: another human game's highlight, or none) */
            a0->gss1 = a0->gspotwins; a0->gss2 = a0->gspobwins;
        }
        return;
    }
    a0->gsper++;
    real_target(a0, &h, &v, &d);
    a0->gss1 = (uint16_t)(h * a0->gsper / 3);
    a0->gss2 = (uint16_t)(v * a0->gsper / 3);
}
void season_ticker_real(struct Matchup *a0)
{
    if (!(a0->gsflags & MU_REAL)) return;
    a0->gss1 = a0->gspotwins;
    a0->gss2 = a0->gspobwins;
}

/* TickerHLResult: after a highlight of a real game (a0's gss = the score it ended on). The side that scored in it wins: when that
 * is not the simulated winner the result is queued (HLQueue in the season block: home, away, the score, the scorer and his ScoreSum
 * flags byte) and SeasonHLApply (the season mod, after the human game) makes it the saved result. With no goal in it: tied, another
 * highlight (the cartridge's); else C or Start gave a random winner: the real result. */
enum { HLQ_COUNT = 0xFFE0C8, HLQ_BASE = 0xFFE0CA, HLQ_SIZE = 6, HLQ_MAX = 8 };
void season_ticker_hl_result(struct Matchup *a0, uint16_t ssb_before)
{
    if (!(a0->gsflags & MU_REAL)) return;
    int16_t hd = (int16_t)(a0->gss1 - a0->gss2);
    if (g.ScoreSumbytes > ssb_before) {
        if (hd == 0) return;                              /* (tied: another highlight) */
        int16_t rd = (int16_t)(a0->gspotwins - a0->gspobwins);
        if ((int16_t)(hd ^ rd) >= 0) return;              /* the simulated winner: the same score */
        uint8_t n = r8(ram_at(HLQ_COUNT), 0);
        if (n < HLQ_MAX) {
            w8(ram_at(HLQ_COUNT), 0, (uint8_t)(n + 1));
            rp q = ram_at(HLQ_BASE + (uint32_t)n * HLQ_SIZE);
            const uint8_t *e = g.ScoreSum + g.ScoreSumbytes - 6;
            w8(q, 0, (uint8_t)a0->gst1); w8(q, 1, (uint8_t)a0->gst2);
            w8(q, 2, (uint8_t)a0->gss1); w8(q, 3, (uint8_t)a0->gss2);
            w8(q, 4, e[3]); w8(q, 5, e[2]);
            return;
        }
    } else if (hd == 0) return;                           /* (tied: another highlight) */
    a0->gss1 = a0->gspotwins;
    a0->gss2 = a0->gspobwins;
}

/* TickerPerLabel: a real game's final that went to overtime reads F/OT, a shootout's F/SO (SeasonTicker copies the result's
 * GROT / GRSO into gsflags bits 4 / 5). NULL: the cartridge's PerLabels name */
const uint8_t *season_ticker_label(const struct Matchup *gs)
{
    static const uint8_t ot[6] = { 0, 6, 'F', '/', 'O', 'T' }, so[6] = { 0, 6, 'F', '/', 'S', 'O' };
    if (!(gs->gsflags & MU_REAL) || gs->gsper != 5) return NULL;
    if (gs->gsflags & MU_SO) return so;
    if (gs->gsflags & MU_OT) return ot;
    return NULL;
}
