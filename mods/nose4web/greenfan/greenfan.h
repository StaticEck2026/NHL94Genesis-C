/* NOSE4Web N80: the fan in green on the penalty screen's horizontal rink (IceRinkHor). */
#ifndef GREENFAN_H
#define GREENFAN_H
#include <stdint.h>
int greenfan_rect_hits(int16_t sx, int16_t sy, int wpx, int hpx);
void greenfan_patch_hor_rink(uint32_t map);
#endif