/* NOSE4Web's rocket pass fix (FIX_ROCKETPASS; the ROM's nose4webrocketpass mod): passtoa0 (logic.c) asks pass_time64.
 * Moved here from src/logic.c. */
#include "game.h"
#include "rom.h"
#include "symbols_gen.h"

/* (FIX_ROCKETPASS, the ROM's nose4webrocketpass, our own code) passtoa0's time to the receiver in 1/64 s, not in whole eighths cut
 * down (a pass due in 1.9 eighths went in 1, at nearly twice its speed): r the discriminant's square root, j, div = k / 4 (not 0).
 * The first root (+r, then -r) whose time is positive; 8 to 192 (1/8 s to 3 s, the cartridge's limits), 192 when neither is. */
int16_t pass_time64(int16_t r, int16_t j, int16_t div)
{
    for (int k = 0; k < 2; k++, r = (int16_t)-r) {
        int16_t d = (int16_t)(r - j);
        if (d == 0) return 8;
        if ((d ^ div) < 0) continue;                      /* (a negative time) */
        int32_t q = (int32_t)d * 8 / div;
        return (int16_t)(q < 8 ? 8 : q > 192 ? 192 : q);
    }
    return 192;
}
