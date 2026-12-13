/* NOSE4Web's hybrid icing (FIX_HYBRIDICING, a league rule; the ROM's nose4webhybridicing mod): logic.c's icing check calls
 * it. Moved here from src/logic.c. */
#include "game.h"
#include "rom.h"
#include "symbols_gen.h"

/* (FIX_HYBRIDICING, the ROM's nose4webhybridicing, our own code) hybrid icing: as the iced puck crosses the goal line, a
 * skater of the team that iced it nearer the end zone dot on the puck's side than every skater of the other team waves it
 * off; else (a tie too) it is called. Goalies and players off the ice are not in the race. Either way it is decided (ifok off). */
void hybrid_icing(void)
{
    int16_t dx = (int16_t)g.puckx[0] < 0 ? (int16_t)-RINK_DOT : RINK_DOT, dy = (int16_t)g.pucky < 0 ? -0xCE : 0xCE;
    const struct SortObj *iced = sortobj(g.icingPlayer);
    uint32_t mine = 0xFFFFFFFFu, theirs = 0xFFFFFFFFu;
    for (int i = 0; i < 12; i++) {
        const struct SortObj *p = sortobj(i);
        if (p->position <= 0) continue;
        int32_t x = (int16_t)(p->Xpos - dx), y = (int16_t)(p->Ypos - dy);
        uint32_t d = (uint32_t)(x * x + y * y);
        if (!((p->pflags ^ iced->pflags) & (1 << pfteam))) { if (d < mine) mine = d; }
        else if (d < theirs) theirs = d;
    }
    if (mine >= theirs)
        AddPenalty(0xC, sortobj(g.icingPlayer));          /* PenIcing on the player who shot it */
    g.iflags &= (uint8_t)~4;
}
