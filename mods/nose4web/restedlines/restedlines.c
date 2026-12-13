/* NOSE4Web's rested lines (RULE_N4W_RESTED_LINES; the ROM's nose4webrestedlines mod): CompLine (logic.c) at even strength. */
#include "game.h"
#include "rom.h"
#include "symbols_gen.h"

/* the computer's most rested of lines 0-2 (getlinee), on a tie the lower */
MOD_HOOK uint16_t n4w_rested_line(struct Team *a2)
{
    uint16_t best = 0, e = getlinee(0, a2);
    for (uint16_t k = 1; k < 3; k++) { uint16_t ek = getlinee(k, a2); if (ek > e) { e = ek; best = k; } }
    return best;
}
