/* Coach and backup goalie (RULE_BENCHSTAFF): the coach behind each bench, on the finished picture (mods/benchstaff/host/benchstaff.c). */
#pragma once
#include <stdint.h>

struct mdrt_vdp;
int benchstaff_on(void);
void benchstaff_present(const struct mdrt_vdp *vdp, uint32_t *pic, int w, int h, int pitch);   /* a whole 4:3 picture, after the bench floors */
/* the 16:9 sides (wide.c): columns x0..x1 of the screen, which may be past its edges (pic: the screen's column 0) */
void benchstaff_cols(const struct mdrt_vdp *vdp, uint32_t *pic, int pitch, int x0, int x1, int h, int front,
                     uint32_t (*want)(const struct mdrt_vdp *, int), uint32_t (*put)(uint32_t));
