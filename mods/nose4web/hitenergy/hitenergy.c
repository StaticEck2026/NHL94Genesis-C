/* NOSE4Web's energy lost to hits (RULE_N4W_HIT_ENERGY, RULE_N4W_HOLD_ENERGY; the ROM's nose4webhitenergy mod): collide.c's
 * hold and knockdown call it. Moved here from src/collide.c. */
#include "game.h"
#include "rom.h"
#include "symbols_gen.h"

/* NOSE4Web's energy lost to hits (RULE_N4W_HIT_ENERGY / _HOLD_ENERGY): a skater's energy less the cost, none below 0 */
void n4w_lose_energy(struct SortObj *o, int cost)
{
    if (!cost || o->position == 0) return;
    setpde(team_struct(o->pflags & (1 << pfteam)), (int16_t)((int8_t)o->pnum * 2), (int16_t)(getpde(o) - cost));
}
