/* A centre ice in the crowd's colours (the 2027 All-Star Game's in the all-star teams of a roster set: Abdul 2026-12-08).
 *
 * The rink's map draws its centre ice (its last 24 tiles, the home team's TeamGfxList picture) in palette line 2, the home
 * team's colours. A team's centre ice whose picture header's first byte is ICE_CROWD (native/rosters.c: an art/ice PNG whose
 * palette is the crowd's line) is drawn in line 1 instead, the crowd's, the same in every game: after the vblank's DMA list
 * (dodmalist) put rink map rows on plane B, each of their cells showing one of those 24 tiles is written again with line 1.
 * The cartridge's own (header 0) and every other picture: nothing is written. The real cartridge's mod does the same
 * (NHL94Genesis mods/expansion). */
#include "game.h"
#include "hal.h"
#include "rom.h"
#include "rules.h"

#define NI __attribute__((no_instrument_function))
#define ICE_CROWD 1

static int NI map_of(uint32_t list, uint32_t *at, uint32_t *end)
{
    if (!list) return 0;
    uint32_t m = list + rd32(rom_ptr(list) + 4);
    *at = m + 4;
    *end = *at + 2u * rd16(rom_ptr(m)) * rd16(rom_ptr(m) + 2);
    return 1;
}

void NI crowd_ice_fix(const uint8_t *from, const uint8_t *to)
{
    if (g.sflags & HI(sfhor)) return;
    const uint8_t *full = ice_full_header(NULL);
    if (full) { ice_full_rows(full, from, to); return; }  /* (a whole-circle crest: its cells, mods/expansion/icefull.c; the ROM's XCrowdIce the same) */
    uint32_t gfx = rosters_team(g.HomeTeam)->ice;
    if (!gfx || rom_ptr(gfx)[0] != ICE_CROWD) return;
    uint32_t a[2], e[2];
    if (!map_of(ART(Rinktilelist), &a[0], &e[0]) || !map_of(ART(RevRinkTilelist), &a[1], &e[1])) return;
    uint16_t first = (uint16_t)(g.EASNcset - 0x18), last = g.EASNcset;   /* (LoadHomeTeamGfx's 24, just before EASNcset) */
    for (const uint8_t *p = from; p != to; p += 8) {
        uint32_t src = rd32(p);
        uint16_t n = rd16(p + dmalen), vram = rd16(p + dmavram);
        if (!((src >= a[0] && src < e[0]) || (src >= a[1] && src < e[1]))) continue;
        const uint8_t *w = rom_ptr(src);
        for (uint16_t i = 0; i < n; i++) {
            uint16_t c = rd16(w + 2u * i), t = c & 0x7FF;
            if (t < first || t >= last) continue;
            Vmaddr((uint16_t)(vram + 2u * i));
            vdp_data((uint16_t)((c & ~0x6000u) | 0x2000u));   /* (line 1: the crowd's) */
        }
    }
}
