/* NOSE4Web's referees (RULE_N4W_REFEREES; the ROM's nose4webreferees mod): collide.c's goalie interference asks it.
 * Moved here from src/collide.c. */
#include "game.h"
#include "rom.h"
#include "symbols_gen.h"

/* NOSE4Web's referees (RULE_N4W_REFEREES): goalie interference's threshold moves with the penalty roll's range */
int n4w_interference(void)
{
    static const uint8_t t[5] = { 4, 2, 3, 6, 10 };
    unsigned c = RULE(RULE_N4W_REFEREES);
    return t[c < 5 ? c : 0];
}
