/* NHL 95 PC's text overlay for its three stars (native/pcstars.c; the stars themselves: mods/stars.c). */
#pragma once
#include <stdint.h>

void pcstars_start(void);                    /* look for NHL 95 PC's overlay fonts (a thread) and take the game's stars_view_hook */
void pcstars_wait(void);                     /* (headless) until the search ends */
int pcstars_found(void);                     /* 1 when the fonts and the palette were read */
void pcstars_present(uint32_t *pic, int w, int h, int pitch);   /* draw the overlay over a finished picture (the rink's, 256 or 320 wide) */
