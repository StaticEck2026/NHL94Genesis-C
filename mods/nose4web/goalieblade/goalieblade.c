/* NOSE4Web's goalie blade (FIX_GOALIEBLADE; the ROM's nose4webgoalieblade mod): GetHot (logic.c). */
#include "game.h"
#include "rom.h"
#include "symbols_gen.h"

/* the bottom goalie's facing-up frames take their facing-down partner's stick spot, y turned (*up set): frame f's to read */
MOD_HOOK int n4w_goalie_blade(int f, int *up)
{
    static const int16_t fup[9] = { 407, 408, 409, 410, 411, 412, 428, 429, 430 }, fdn[9] = { 419, 421, 420, 416, 418, 417, 422, 424, 423 };
    for (int i = 0; i < 9; i++) if (f == fup[i]) { *up = 1; return fdn[i]; }
    return f;
}
