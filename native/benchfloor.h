/* Bench and box floors: the cartridge's benches and penalty boxes drawn with NHL 95 PC's grey floors (native/benchfloor.c). */
#pragma once
#include <stdint.h>

struct mdrt_vdp;
void benchfloor_set(int pc);               /* the Game page: 0 the Genesis's (the ice's colour), 1 the PC's greys */
int benchfloor_on(void);
void benchfloor_present(const struct mdrt_vdp *vdp, uint32_t *pic, int w, int h, int pitch);   /* a whole picture, before white ice (only while a game's rink is up) */
/* the rink under a screen pixel, for the PC's bench players (pcspr.c): plane B's pixel (palette << 4 | colour, 0 clear), its plane x and
 * its row from the red line; whether plane A covers it; the option's floor colour there (0: off, or no floor area) */
int benchfloor_view(void);                 /* a game's rink up in the normal view */
int benchfloor_rink(const struct mdrt_vdp *vdp, int sx, int sy, int *px, int *r);
int benchfloor_front(const struct mdrt_vdp *vdp, int sx, int sy);
uint32_t benchfloor_floor(int px, int r);
