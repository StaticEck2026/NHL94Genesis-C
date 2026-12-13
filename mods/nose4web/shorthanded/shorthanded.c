/* NOSE4Web's shorthanded fix (FIX_SHORTHANDED; the ROM's nose4webshorthanded mod): setpersonel's search (collide.c);
 * releasepl's check is one line in penalty.c. */
#include "game.h"
#include "rom.h"
#include "symbols_gen.h"

/* the team's six objects from o: the first with no requested player and a position (else the last with none, NULL: none) */
MOD_HOOK struct SortObj *n4w_shorthanded_open(struct SortObj *o)
{
    struct SortObj *a0 = NULL;
    for (int k = 0; k < 6; k++) {
        if ((int8_t)o[k].newpnum >= 0)
            continue;
        a0 = &o[k];
        if (o[k].position >= 0)
            break;
    }
    return a0;
}
