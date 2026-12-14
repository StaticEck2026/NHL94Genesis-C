/* NOSE4Web's overtime skaters (RULE_N4W_OT_SKATERS, and the league's RULE_LEAGUE_OT; the ROM's nose4webovertime mod):
 * penalty.c and hockey.c ask these. Moved here from src/penalty.c. */
#include "game.h"
#include "rom.h"
#include "symbols_gen.h"

/* the overtime's skaters fewer (the ROM's nose4webovertime N4WOtFewer): the Overtime skaters row's in every overtime; else the
 * league's (RULE_LEAGUE_OT, format.ini overtime_skaters) only in the regular season and exhibitions: none in Playoff mode
 * (OptPlayMode 1-3) or a season playoff game (5 on 5 until a goal) */
int n4w_ot_fewer(void)
{
    if (RULE(RULE_N4W_OT_SKATERS)) return RULE(RULE_N4W_OT_SKATERS);
    if (!RULE(RULE_LEAGUE_OT) || g.OptPlayMode != 0) return 0;
    if (RULE(RULE_SEASON) && season_playoff_ot()) return 0;
    return RULE(RULE_LEAGUE_OT);
}

/* RULE_N4W_OT_SKATERS (the ROM's nose4webovertime N4WOtTarget): team tm's players on the ice in overtime, goalie too: 6 - the
 * rule's choice - its players in the box (as InProgress_ap counts them), at least 4 */
uint16_t n4w_ot_target(const struct Team *tm)
{
    int d1 = 6 - n4w_ot_fewer();
    for (int i = 0; i <= 0x19; i++) {
        uint16_t st = tm->tmpdst[i];
        if ((int16_t)st <= 0 || (st & 0x4000) || (st & 0x1000)) continue;
        d1--;
    }
    return (uint16_t)(d1 < 4 ? 4 : d1);
}
