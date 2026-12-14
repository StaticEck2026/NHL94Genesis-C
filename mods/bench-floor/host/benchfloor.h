/* Bench and box floors: the cartridge's benches and penalty boxes drawn with NHL 95 PC's grey floors (mods/bench-floor/host/benchfloor.c). */
#pragma once
#include <stdint.h>

struct mdrt_vdp;
void benchfloor_set(int pc);               /* the Game page: 0 the Genesis's (the ice's colour), 1 the PC's greys */
int benchfloor_on(void);
void benchfloor_present(const struct mdrt_vdp *vdp, uint32_t *pic, int w, int h, int pitch);   /* a whole picture, before white ice (only while a game's rink is up) */
/* the rink under a screen pixel, for an extension's bench players: plane B's pixel (palette << 4 | colour, 0 clear), its plane x and
 * its row from the red line; whether plane A covers it; the option's floor colour there (0: off, or no floor area) */
int benchfloor_view(void);                 /* a game's rink up in the normal view */
int benchfloor_view_any(void);             /* a game's rink up, the reverse angle's too */
int benchfloor_sprite(const struct mdrt_vdp *vdp, int sx, int sy);   /* a sprite's pixel shows there */
int benchfloor_rink(const struct mdrt_vdp *vdp, int sx, int sy, int *px, int *r);
int benchfloor_pri(void);   /* the last benchfloor_rink pixel's tile is high priority (the near boards, the gates) */
int benchfloor_front(const struct mdrt_vdp *vdp, int sx, int sy);
uint32_t benchfloor_floor(int px, int r);
/* the 16:9 sides (wide.c): columns x0..x1 of the screen, which may be past its edges (pic: the screen's column 0) */
void benchfloor_cols(const struct mdrt_vdp *vdp, uint32_t *pic, int pitch, int x0, int x1, int h, int front,
                     uint32_t (*want)(const struct mdrt_vdp *, int), uint32_t (*put)(uint32_t));
