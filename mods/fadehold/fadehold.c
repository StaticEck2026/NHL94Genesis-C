/* RULE_FADEHOLD: black until the face-off is drawn (the NHL 94 Genesis ROM's fadehold mod, mods/fadehold/fadehold94.asm).
 *
 * puckfaceoff2 starts the fade in (palcount $18) as it sets up a face-off, before the frame that shows it has been drawn. On the
 * cartridge cramfade's first steps light the frames still on screen: the last of the old picture, then the rink without its
 * players; then through the whole fade the camera pans about 50 pixels and a winger or two take their first pose. With the rule
 * the camera settles in the black and the fade waits, black, until the game has handed the vblank six whole frames (dfok, as
 * DumpSprites sees it), then starts as the cartridge's would ($1A: no step that vblank, the first the next), on a picture already
 * set. The wait is kept in palcount itself, $8xxx (negative: cramfade does nothing): bits 8-11 the frames still to come, bits
 * 0-7 a limit of 63 vblanks, after which the fade starts anyway. In this port's Smooth speed (one vblank a game loop pass) the
 * fade starts six frames later; with Original speed (the cartridge's slowdown) the setup's extra vblanks are held black too.
 * Off (0) is the cartridge's (native/vanilla/mods.c). palcount is game RAM, so states and netplay keep the wait. */
#include "game.h"
#include "rules.h"

#define FH_FRAMES 6u                           /* frames to hand over before the fade starts (1-15) */
#define FH_HOLD (0x8000u + (FH_FRAMES << 8) + 63u)   /* palcount while held: the frames (bits 8-11), at most 63 vblanks (0-7) */
#define FH_FADE 0x1Au                          /* the fade's start: no step this vblank, the first the next */

/* puckfaceoff2 (both its exits): the fade's start, held. The camera first: the cartridge settles it on the spot (101 checkwindows),
 * then sets yleader to $3C, so the picture pans about 50 pixels, a pixel a frame, through the whole fade in. Here checkwindow runs
 * on, in the black, until the camera stops (64 at most), so the fade in shows it where it would have stopped. Nobody carries the
 * puck, so checkwindow moves only the view (Vpos, Hpos, yc1, xc1). */
MOD_HOOK void fadehold_start(void)
{
    g.palcount = FH_HOLD;
    for (int i = 0; i < 64; i++) {
        uint16_t v = g.Vpos, h = g.Hpos;
        checkwindow();
        if (g.Vpos == v && g.Hpos == h) break;
    }
}

/* VBlank, before the dfok test (which still clears dfok and draws the frame): a frame handed over counts down the frames, a
 * vblank without one the limit */
MOD_HOOK void fadehold_vblank(void)
{
    uint16_t p = g.palcount;
    if ((p & 0xF000u) != 0x8000u) return;
    if (g.disflags & HI(dfok)) {
        p = (uint16_t)(p - 0x100u);
        if (p & 0xF00u) { g.palcount = p; return; }
    } else if (p & 0xFFu) {
        g.palcount = (uint16_t)(p - 1u);
        return;
    }
    g.palcount = FH_FADE;
}
