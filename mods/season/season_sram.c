/* The season mod's save RAM (RULE_SEASON; the ROM's season mod, its SeasonClearSRAM / season MakeSRAMChecksum): the season's
 * save is $8000 bytes (or 64 KB), its copy in work RAM. sram.c's ClearSRAM and MakeSRAMChecksum call these at one line. */
#include "game.h"
#include "hal.h"
#include "rom.h"
#include "symbols_gen.h"

/* ClearSRAM: all $8000 zero, the default rosters, lines and no created players (a 64 KB save: past the copy, zero too) */
MOD_HOOK void season_clear_sram(void)
{
    rp ram = ram_at(RAM_BASE);
    for (uint32_t o = SEASON_MIRROR; o < SEASON_SAVE; o++) sram_write16(o * 2, 0);
    ram_fill(ram, 0, SEASON_MIRROR);
    season_clear_save();
    WriteSRAM(0, SEASON_MIRROR, RAM_BASE);
    MakeSRAMChecksum();
}

/* MakeSRAMChecksum: summed in the save RAM itself, not read to work RAM; none in a batch */
MOD_HOOK void season_sram_checksum(void)
{
    if (season_batch_sum()) return;
    uint8_t sum = 0;
    for (uint32_t o = 0; o < SEASON_SAVE - 2; o++) sum = (uint8_t)(sum + sram_read8(o * 2 + 1));
    if (SEASON_SAVE > SEASON_MIRROR) {                    /* (a 64 KB save: its last bytes are past work RAM's copy) */
        sram_write16((SEASON_SAVE - 1) * 2, sum);
        sram_write16((SEASON_SAVE - 2) * 2, (uint8_t)~sum);
        return;
    }
    rp ram = ram_at(RAM_BASE);
    w8(ram, SEASON_SAVE - 1, sum);
    w8(ram, SEASON_SAVE - 2, (uint8_t)~sum);
    WriteSRAM(SEASON_SAVE - 2, 2, RAM_BASE + SEASON_SAVE - 2);
}
