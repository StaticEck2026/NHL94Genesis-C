/* NOSE4Web's organ fix (FIX_ORGAN; the ROM's nose4weborgan mod). hockey.c's Pausemode calls organ_keep and organ_back.
 * Moved here from src/sound.c. */
#include "game.h"
#include "rom.h"
#include "symbols_gen.h"
#include <string.h>
#include "hal.h"

/* (FIX_ORGAN, the ROM's nose4weborgan, our own code) the organ carries on after a pause: Pausemode's p_turnoff frees every
 * track slot and nothing started the song again. organ_keep, before it, keeps the song's slot (its stream and delay) and its
 * track's 8 voices at PALflag+$A00 (as the ROM: the 68000 stack's far end, free); organ_back, as the pause ends, puts them
 * back in the same slot, or the first free one, and the driver carries on from the song's next event. */
#define ORGAN_SAVE 0xA00
void organ_keep(void)
{
    uint8_t *s = g.PALflag + ORGAN_SAVE;
    int16_t none = -1;
    memcpy(s, &none, 2);
    uint16_t sr = cpu_get_sr();
    cpu_set_sr(0x2700);
    int32_t first = (int32_t)rd32(rom_ptr(SYM_SongPointerTable));
    for (int16_t i = 0; i < 8; i++) {
        if (first > (int32_t)g.fm_slots[i].stream) continue;
        memcpy(s, &i, 2);
        memcpy(s + 2, &g.fm_slots[i], sizeof g.fm_slots[i]);
        for (int m = 0; m < 8; m++) memcpy(s + 8 + 8 * m, &g.fm_voices[8 * m + i], 8);
        break;
    }
    cpu_set_sr(sr);
}
void organ_back(void)
{
    uint8_t *s = g.PALflag + ORGAN_SAVE;
    int16_t i;
    memcpy(&i, s, 2);
    if (i >= 0 && i < 8) {
        uint16_t sr = cpu_get_sr();
        cpu_set_sr(0x2700);
        if ((int32_t)g.fm_slots[i].stream >= 0)          /* (its slot taken: the first free one) */
            for (i = 0; i < 8 && (int32_t)g.fm_slots[i].stream >= 0; i++) {}
        if (i < 8) {
            memcpy(&g.fm_slots[i], s + 2, sizeof g.fm_slots[i]);
            for (int m = 0; m < 8; m++) memcpy(&g.fm_voices[8 * m + i], s + 8 + 8 * m, 8);
        }
        cpu_set_sr(sr);
    }
    i = -1;
    memcpy(s, &i, 2);
}
