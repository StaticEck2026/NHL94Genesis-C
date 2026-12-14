/* The Lines row's 4 lines (mods/fourlines/lines4.c, src/rules.h RULE_LINES): NHL 95 PC's four forward lines and three pairs. lines4_ext is the
 * game's lines hook (src/rules.h lines_ext) for the port and for an extension that keeps the row. The state: LINES4_STATE_SIZE bytes
 * (lines4_state_load(NULL): afresh, a state from before it). */
#ifndef MODS_LINES4_H
#define MODS_LINES4_H
#include <stddef.h>
#include <stdint.h>
#include "rules.h"
extern const struct lines_ext lines4_ext;
int lines4_on(void);
int rosters_fourth_line(uint16_t team, uint8_t f4[3]);   /* (native/rosters.c: the roster set's lines.csv F4, 1 when whole) */
#endif
