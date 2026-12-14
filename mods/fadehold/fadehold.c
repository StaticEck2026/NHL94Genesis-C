/* RULE_FADEHOLD: black until the face-off is drawn (the NHL 94 Genesis ROM's fadehold mod, mods/fadehold/fadehold94.asm).
 *
 * puckfaceoff2 starts the fade in (palcount $18) as it sets up a face-off, before the frame that shows it has been drawn. On the
 * cartridge cramfade's first steps light the frames still on screen: the last of the old picture, then the rink without its
 * players. With the rule the fade waits, black, until the game has handed the vblank two whole frames (dfok, as DumpSprites sees
 * it), then starts as the cartridge's would ($1A: no step that vblank, the first the next). The wait is kept in palcount itself,
 * $80xx (negative: cramfade does nothing): bits 0-1 the frames still to come, bits 2-7 a limit of 63 vblanks, after which the
 * fade starts anyway. In this port's Smooth speed (one vblank a game loop pass) every vblank has a frame, so the fade starts two
 * frames later; with Original speed (the cartridge's slowdown) the setup's extra vblanks are held black, as on the cartridge.
 * Off (0) is the cartridge's (native/vanilla/mods.c). palcount is game RAM, so states and netplay keep the wait. */
#include "game.h"
#include "rules.h"

#define FH_HOLD (0x8000u + (63u << 2) + 2u)   /* palcount while held: two frames, at most 63 vblanks */
#define FH_FADE 0x1Au                          /* the fade's start: no step this vblank, the first the next */

/* puckfaceoff2 (both its exits): the fade's start, held */
MOD_HOOK void fadehold_start(void)
{
    g.palcount = FH_HOLD;
}

/* VBlank, before the dfok test (which still clears dfok and draws the frame): a frame handed over counts down the frames, a
 * vblank without one the limit */
MOD_HOOK void fadehold_vblank(void)
{
    uint16_t p = g.palcount;
    if ((p & 0xFF00u) != 0x8000u) return;
    if (g.disflags & HI(dfok)) {
        p--;
        if (p & 3u) { g.palcount = p; return; }
    } else if (p & 0xFCu) {
        g.palcount = (uint16_t)(p - 4u);
        return;
    }
    g.palcount = FH_FADE;
}
