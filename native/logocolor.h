/* Team logos and centre ice in full colour (a roster set's art/logos/rgba and art/ice/rgba: rosters.c): the game draws its own
 * 16-colour logo and centre ice as ever; each frame, wherever the screen shows their tiles, the full-colour picture's pixel goes
 * there instead, at the game's own resolution, blended into what is behind it (native/logocolor.c). An option: off, nothing changes. */
#pragma once
#include <stdint.h>
#include "mdrt/vdp.h"

/* the Game page's "Full-colour logos": the roster set's logos in full colour (art/logos/rgba); off, the game's own 16-colour logos as ever (frontend.c, --full-logos) */
void logocolor_set(int on);
/* the Game page's "Centre ice logo" Realistic: the roster set's centre ice in full colour (art/ice/rgba) */
void logocolor_ice(int on);
/* the Game page's "Centre ice arena text": with it, the arena's name round the centre ice (art/ice/text) */
void logocolor_ice_text(int on);
/* the Game page's "Centre red line" Realistic: with it, the season's own centre red line (art/ice/line) in place of the game's */
void logocolor_ice_line(int on);

/* the frame pic (w x h, ARGB, rows pitch apart) with the roster set's full-colour logos and centre ice; nothing to the game */
void logocolor_present(const mdrt_vdp *v, uint32_t *pic, int w, int h, int pitch);
