/* NOSE4Web's injured sit out of the shootout (RULE_N4W_SHOOTOUT_INJ; the ROM's nose4webshootoutinj mod, N4WSoHealthy):
 * the shooter list (shootout.c). */
#include "game.h"
#include "rom.h"
#include "symbols_gen.h"

/* shooter i's player d1 (a1: his place on the first line set): him, else the same place on a later line set, healthy and not
 * on the list (list, written from the end) yet; d1 when none is */
MOD_HOOK int16_t n4w_shootout_healthy(const uint8_t *a1, const uint8_t *list, int i, int16_t d1)
{
    const struct Team *tm = team_struct(g.shootoutteam != 0);
    for (int k = 0; k <= 5; k++) {
        int16_t c = k ? (int16_t)(a1[8 * k] - 1) : d1;
        if (c < 0) continue;
        if ((int16_t)tm->tmpdst[c] < 0) continue;      /* out injured */
        int dup = 0;
        for (int j = i + 1; j <= 5; j++) if ((int16_t)rd16(list + 2 * j) == c) dup = 1;
        if (dup) continue;
        return c;
    }
    return d1;
}
