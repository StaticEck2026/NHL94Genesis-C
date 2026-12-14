/* RULE_MATCHUPSYNC: matchup pictures without colour flashes (the NHL 94 Genesis ROM's matchupsync mod,
 * mods/matchupsync/src/matchupsync/matchupsync94.asm).
 *
 * DrawMatchupPictures (src/scout.c, scout94.asm) writes the two new pictures' tiles and maps at once, then sets palcount $64,
 * so cramfade copies their colours in the next vblank. Here the video memory changes at once and the frame is made at the
 * vblank, so for one frame (the team logos to the first players: the players in the logos' colours) the new pictures show in
 * the old pictures' colours. With the rule the colours go to colour RAM as the pictures are drawn (CopyPaletteToCRAM, which
 * ends the fade as cramfade's copy does), so the first frame that shows them has their own colours. The ROM's mod gets the
 * same result its own way (the box black while the tiles go in, then map and colours in one vblank).
 * Off (0) is the cartridge's (native/vanilla/mods.c). */
#include "game.h"
#include "rules.h"

/* DrawMatchupPictures' end: the colours at once, in place of palcount $64 */
MOD_HOOK void matchupsync_now(void)
{
    CopyPaletteToCRAM();
}
