/* Bench and box floors: the cartridge's benches and penalty boxes drawn with NHL 95 PC's grey floors (native/benchfloor.c). */
#pragma once
#include <stdint.h>

struct mdrt_vdp;
void benchfloor_set(int pc);               /* the Game page: 0 the Genesis's (the ice's colour), 1 the PC's greys */
int benchfloor_on(void);
void benchfloor_present(const struct mdrt_vdp *vdp, uint32_t *pic, int w, int h, int pitch);   /* a whole picture, before white ice (only while a game's rink is up) */
