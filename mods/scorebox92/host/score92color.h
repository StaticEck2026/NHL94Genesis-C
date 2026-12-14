/* The NHL 92 score box's logos in full colour (the Game page's "Score box logos", mods/scorebox92/host/scorebox92.c): the game
 * draws its Genesis-colour logos as ever (mods/scorebox92/scorebox92.c); each frame, wherever the screen shows their tiles, the
 * full-colour 16 x 16 logo (score92_logo) goes there instead, at the game's own resolution and faded as the game's. Off: the
 * game's own picture. */
#pragma once
#include <stdint.h>
#include "mdrt/vdp.h"

void score92_full_set(int on);
int score92_full_on(void);
/* (score92_made, the mod's call when it makes the tiles: src/rules.h) */
/* the frame pic (w x h, ARGB, rows pitch apart) with the score box's logos in full colour; nothing to the game or the VDP */
void score92_present(const mdrt_vdp *v, uint32_t *pic, int w, int h, int pitch);
