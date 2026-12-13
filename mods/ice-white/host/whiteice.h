/* White ice: the cartridge's pale cyan rink drawn white, as on the PC games (mods/ice-white/host/whiteice.c). */
#pragma once
#include <stdint.h>

void whiteice_set(int on);                 /* the Game page: 0 the cartridge's ice, 1 white */
int whiteice_on(void);
uint32_t whiteice_rgb(uint32_t argb);      /* one pixel of the rink's picture (anything not ice stays as it is) */
struct mdrt_vdp;
void whiteice_present(const struct mdrt_vdp *v, uint32_t *pic, int w, int h, int pitch);   /* a whole picture (only while a game's rink is up); v: the VDP it shows, for the pixels past its edges (NULL: none) */
/* the 16:9 sides of a wide picture ow wide (M a side): the starbursts' centres white, as whiteice_present makes the screen's */
void whiteice_sides(const struct mdrt_vdp *v, uint32_t *pic, int ow, int h, int pitch, int M);
