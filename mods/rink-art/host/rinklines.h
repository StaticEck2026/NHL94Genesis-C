/* Rink lines: the cartridge's rink markings, solid, or today's (mods/rink-art/host/rinklines.c: the NHL 94 Genesis ROM's rink-solid and
 * rink-modern mods, on the finished picture). */
#pragma once
#include <stdint.h>

struct mdrt_vdp;
void rinklines_set(int v);                 /* the Game page: 0 the cartridge's, 1 solid, 2 today's, 3 today's dotted */
int rinklines_on(void);
void rinklines_present(const struct mdrt_vdp *vdp, uint32_t *pic, int w, int h, int pitch);   /* a whole picture, before the bench floors */
/* the 16:9 sides (wide.c): columns x0..x1 of the screen, which may be past its edges (pic: the screen's column 0); front: plane A
 * may cover the rink there; want: the colour the picture shows for a colour RAM entry, put: what a colour drawn becomes */
void rinklines_cols(const struct mdrt_vdp *vdp, uint32_t *pic, int pitch, int x0, int x1, int h, int front,
                    uint32_t (*want)(const struct mdrt_vdp *, int), uint32_t (*put)(uint32_t));
