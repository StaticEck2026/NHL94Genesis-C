/* The animations of mods/moves/moves.c, built in mods/moves/anims.c: each is SPA MOD_SPA + its number * MA_STRIDE (src/rules.h). The numbers
 * the game leaves out are an extension's (anims_ext), kept as they were so that states and replays read the same. */
#pragma once
#include "rules.h"

enum {
    MA_FAKEF_PC = 0, MA_FAKEB_PC = 1,     /* (an extension's: NHL 95 PC's fake shots, forehand and backhand) */
    MA_FAKEF_G = 2, MA_FAKEB_G,           /* NHL 95 Genesis's fake shots (frames95.asm SPAfakeshotf, SPAfakeshotb) */
    MA_DROP_G, MA_DROPB_G,                /* 95G's drop pass, forehand and backhand (SPAdroppass, SPApassb2) */
    MA_BLOCK_G = 6,                       /* 95G's shot block (SPAblock), in NHL 95 PC's pictures of a block (RULE_SHOTBLOCK 2) */
    MA_BLOCKL, MA_BLOCKR, MA_BLOCKF, MA_BLOCKK,   /* NHL 95 PC's slides left and right, the block in front, on a knee (RULE_SHOTBLOCK 1) */
    MA_PORT_END,                          /* (from here an extension's, as it numbers them) */
    MA_ONETIMEF = 22, MA_ONETIMEB,        /* (an extension's: NHL 95 PC's one-timer swings, and its fake one-timers, which a shot block counts as shots) */
    MA_FAKEOTF, MA_FAKEOTB,
    MA_COUNT = 31                         /* (0, 1 and 11 on: an extension's) */
};
static inline int ma_port(int n) { return n >= MA_FAKEF_G && n < MA_PORT_END; }
#define MA_STRIDE 0x200                       /* (the table bytes each: 95G's fake shots take 306) */
#define MA_SPA(n) ((uint16_t)(MOD_SPA + (n) * MA_STRIDE))
static inline int ma_of(uint16_t spa) { return spa >= MOD_SPA && spa < MOD_SPA + MA_COUNT * MA_STRIDE ? (int)((spa - MOD_SPA) / MA_STRIDE) : -1; }
