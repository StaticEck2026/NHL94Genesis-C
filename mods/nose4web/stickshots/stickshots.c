/* NOSE4Web's stick shots (FIX_STICKSHOTS; the ROM's nose4webstickshots mod): checkpuckcoll (collide.c), the puck off a
 * goalie's stick after a shot. */
#include "game.h"
#include "rom.h"
#include "symbols_gen.h"

/* a shot off the goalie's stick counts as a shot: the stats only, the crowd left as it was (nor an extension's crowd) */
MOD_HOOK void n4w_stick_shot(void)
{
    uint16_t level = g.Crowdlevel, excite = g.CwdExciteLvl;
    void (*hook)(int, int) = pccrowd_hook;
    pccrowd_hook = NULL;
    ChkShotStat();
    pccrowd_hook = hook;
    g.Crowdlevel = level;
    g.CwdExciteLvl = excite;
}
