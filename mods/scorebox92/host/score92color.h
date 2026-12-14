/* The NHL 92 score box's logos in full colour (the Game page's "Score box logos", mods/scorebox92/host/scorebox92.c): the game
 * draws its Genesis-colour logos as ever (mods/scorebox92/scorebox92.c); each frame, wherever the screen shows their tiles, the
 * full-colour 16 x 16 logo (score92_logo) goes there instead, at the game's own resolution and faded as the game's. Off: the
 * game's own picture. */
#pragma once
#include <stdint.h>
#include "mdrt/vdp.h"

void score92_full_set(int on);
int score92_full_on(void);
/* mods/scorebox92/scorebox92.c: side's (0 home, 1 visitors) logo made: its full-colour picture, its 4 tiles as the game puts them in
 * VRAM at tile first (first < 0: not known yet, sb92_draw's), their palette lines, and the Genesis colour each pixel was given */
void score92_made(int side, int first, const uint8_t rgb[16 * 16 * 3], const uint8_t tiles[128], const uint16_t attrs[4],
                  const uint8_t shown[16 * 16 * 3]);
/* the frame pic (w x h, ARGB, rows pitch apart) with the score box's logos in full colour; nothing to the game or the VDP */
void score92_present(const mdrt_vdp *v, uint32_t *pic, int w, int h, int pitch);
