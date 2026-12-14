/* The Sega CD's penalty-shot box (RULE_CD_PSBOX; the ROM's segacd-psbox mod): doinput (logic.c) while the box is up. */
#include "game.h"
#include "rom.h"
#include "symbols_gen.h"

/* the box takes the pad: A gone (bclr #6 on d0-d3), and a direction makes the box shorter and nothing else */
MOD_HOOK void cd_ps_box(uint16_t *d0, uint16_t *d1, uint16_t *d2, uint16_t *d3, struct SortObj *o)
{
    *d0 &= (uint16_t)~0x40;
    *d1 &= (uint16_t)~0x40;
    *d2 &= (uint16_t)~0x40;
    *d3 &= (uint16_t)~0x40;
    if ((uint8_t)*d0 != 8) {
        ShortenMsgTimer(o);
        *d0 = 8;
        *d1 = *d2 = *d3 = 0;
    }
}
