/* NOSE4Web's clutch time (RULE_N4W_CLUTCH; the ROM's nose4webclutch mod): AttributeCalc (crowd.c). */
#include "game.h"
#include "rom.h"
#include "symbols_gen.h"

/* the last 2:00 of the 3rd with the score within a goal: +3 to a working rating (d3, 0-$1E) but Aggression (TempWord2 $F) */
MOD_HOOK int n4w_clutch(int d3)
{
    if (g.gsp == 2 && g.gameclock <= 0x78 && g.TempWord2 != 0xF) {
        int16_t diff = (int16_t)(g.teams[0].tmscore - g.teams[1].tmscore);
        if (diff >= -1 && diff <= 1 && (d3 += 3) > 0x1E) d3 = 0x1E;
    }
    return d3;
}
