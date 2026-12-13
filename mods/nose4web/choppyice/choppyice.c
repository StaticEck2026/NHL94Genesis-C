/* NOSE4Web's choppy ice (RULE_N4W_CHOPPY_ICE; the ROM's nose4webchoppyice mod): logic.c's glide calls it for the puck.
 * Moved here from src/logic.c. */
#include "game.h"
#include "rom.h"
#include "symbols_gen.h"

/* NOSE4Web's choppy ice (RULE_N4W_CHOPPY_ICE; the ROM's nose4webchoppyice N4WChoppyIce): the puck on the ice loses
 * (its speed >> d2) x L / 16 more, L the quarters of the period gone (0-4), rounded by its x position's fraction */
void n4w_choppy(struct SortObj *o, int d2)
{
    uint16_t total = g.PerTimeTotal;
    if (!total || g.gameclock >= total) return;
    uint16_t l = (uint16_t)(((uint32_t)(total - g.gameclock) * 4) / total);
    if (!l) return;
    int r = (uint16_t)o->Xfrac & 0xF;
    int16_t vx = (int16_t)((int16_t)(o->Xvel >> d2) * (int16_t)l), vy = (int16_t)((int16_t)(o->Yvel >> d2) * (int16_t)l);
    o->Xvel = (int16_t)(o->Xvel - ((vx + (vx < 0 ? -r : r)) >> 4));
    o->Yvel = (int16_t)(o->Yvel - ((vy + (vy < 0 ? -r : r)) >> 4));
}
