/* NOSE4Web's faceoff dots (FIX_FODOTS, a league rule; the ROM's nose4webfodots mod): Stop4Pen (penalty.c). */
#include "game.h"
#include "rom.h"
#include "symbols_gen.h"

/* the faceoff spot (d0, d1) on one of the nine dots: a penalty (pen $16-$2C) in the penalised player's own end (a0: Stop4Pen's
 * PenBuf entry + 2, the player before it), else the nearest of the neutral zone's and the end zone's; the dot on the puck's side */
MOD_HOOK void n4w_fo_dot(uint8_t pen, uint32_t a0, int16_t dot, int16_t *d0, int16_t *d1)
{
    if (pen >= 0x16 && pen <= 0x2C) {
        const struct SortObj *pl = sortobj((int8_t)m8(a0 - 1));
        *d1 = (pl->pflags & (1 << pfgoal)) ? -0xCE : 0xCE;
    } else {
        int16_t ay = *d1 < 0 ? (int16_t)-*d1 : *d1, nz = BL(0x41);
        int16_t y = ay < (int16_t)((nz + 0xCE) / 2) ? nz : 0xCE;
        *d1 = *d1 < 0 ? (int16_t)-y : y;
    }
    *d0 = *d0 < 0 ? (int16_t)-dot : dot;
}
