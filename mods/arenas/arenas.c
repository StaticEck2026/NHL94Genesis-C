/* RULE_ARENAS: the old arenas' shorter rinks, the NHL 94 Genesis ROM's arenas mod (mods/arenas, its maps written by
 * mods/rink-art/rinkArt.js arenaMaps) on the cartridge's rink.
 *
 * With the rule on and the home team's arena Boston Garden, Buffalo's Memorial Auditorium or Chicago Stadium, whole tile rows of the
 * rink's map are left out and the rest moved toward the red line, so no tile, line or game constant moves:
 *   Boston Garden, 191 ft: rows 34 (far end zone) and 57, 58 (near end zone), 24 pixels (8.2 ft); the side stands lose 29, 62, 63.
 *   Buffalo's Memorial Auditorium, 196 ft: rows 39 and 52 (the neutral zone), 16 pixels (5.4 ft); the side stands 29 and 62.
 *   Chicago Stadium, 188 ft: rows 38, 39 and 52, 53 (the neutral zone), 32 pixels (10.9 ft); the side stands 28, 29 and 62, 63.
 * The ice columns (6 to 41: the ice, the boards and the end stands) lose the ice rows, the side stands (outside them) the stands rows,
 * clear of the benches and the boxes; as many each side of the red line in both. The game plays the cartridge's rink with those
 * strips gone (src/rules.h rink_size's cut: src/logic.c rink_cut, src/view.h view_y) and updatescroll queues the rows from this map
 * (rink_map), served to the VDP's DMA at ARENAS_BUS (arenas_bus: native/main.c read68k). The reverse angle's picture is the rink
 * turned: its rows r and 91 - r are as far from the red line, and its far and near strips swap. Keyed on the arena's name, so a
 * roster set of today's teams (TD Garden, United Center, KeyBank Center) keeps the cartridge's rink. */
#include <string.h>
#include "game.h"
#include "rom.h"
#include "rules.h"
#include "rosters.h"

#define NI __attribute__((no_instrument_function))   /* (a question, not one of the game's routines: lockstep follows none) */

#define ARENAS_BUS 0xD00000u                          /* (on the 68k bus where nothing else is: NHL 93's fight frames sit at 0xD80000 (fight93.h), the season's data from 0xA00000 to 0xBFFFFF (mods/season/season_teams.c: its teams 0xB80000, banners 0xBA0000, calendar art 0xBB0000), which the VDP's DMA reads too) */
#define SLOT 0x10000u                                  /* (each map's room: 4 + 2 x 48 x 89 bytes at MID, and around it the bytes around
                                                        *  the cartridge's map: a free replay camera past the rink's ends has updatescroll
                                                        *  queue rows from before and after the map, as on the cartridge) */
#define MID 0x8000u
#define MAPN (4u + 2u * 48u * OUT_ROWS)
#define RINK_ROWS 87
#define OUT_ROWS (RINK_ROWS + 2)                        /* (updatescroll queues a row or two past the view) */
#define MID_ROW 45
#define ICE_C0 6
#define ICE_C1 41

static const struct arena {
    const char *name;
    int nice, nstands;
    signed char ice[4], stands[4];
} A[3] = {
    { "Boston Garden", 3, 3, { 34, 57, 58 }, { 29, 62, 63 } },
    { "Memorial Auditorium", 2, 2, { 39, 52 }, { 29, 62 } },
    { "Chicago Stadium", 4, 4, { 38, 39, 52, 53 }, { 28, 29, 62, 63 } },
};
static struct rink_size R[3];
static int R_done;

static int NI arena_now(void)                          /* the home team's arena's (0-2), -1 none */
{
    if (!RULE(RULE_ARENAS) || g.HomeTeam >= ROSTERS_MAX) return -1;
    const uint8_t *s = rosters_team(g.HomeTeam)->arena.s;
    int n = (s[0] << 8 | s[1]) - 2;
    if (n <= 0 || n > RS_TEXT - 2) return -1;
    for (int k = 0; k < 3; k++) {
        int l = (int)strlen(A[k].name);
        if (n >= l && n <= l + 1 && !memcmp(s + 2, A[k].name, (size_t)l) && (n == l || s[2 + l] == 0)) return k;
    }
    return -1;
}

const struct rink_size *NI arena_rink(void)
{
    if (!R_done) {
        R_done = 1;
        for (int k = 0; k < 3; k++) {
            int top = -1, stop = -1, kt = 0, kb = 0;
            for (int i = 0; i < A[k].nice; i++) {
                if (A[k].ice[i] < MID_ROW) { kt++; if (A[k].ice[i] > top) top = A[k].ice[i]; } else kb++;
                if (A[k].stands[i] < MID_ROW && A[k].stands[i] > stop) stop = A[k].stands[i];
            }
            /* (the cartridge's rink, side 0x88, dots 0x46, camera 0x3C; the strip from 361 - 8 x the far row, as arenas94.asm's records) */
            R[k] = (struct rink_size){ 0x88, 0x46, 0x3C, 0, 0, (int16_t)(361 - 8 * top), (int16_t)(8 * kt), (int16_t)(361 - 8 * stop), (int16_t)(8 * kb) };
        }
    }
    int k = arena_now();
    return k < 0 ? NULL : &R[k];
}

/* ---- the maps ---- */
static uint8_t M[6][MAPN];                             /* [arena * 2 + reverse] */
static uint32_t M_from[6];                             /* (the map each was made from: a roster set's own rink picture may stand in) */

static int NI build(int slot)                         /* 1: M[slot] is the shorter rink's map */
{
    int k = slot >> 1, rev = slot & 1;
    uint32_t src = rev ? ART(RevRinkTilelist) : ART(Rinktilelist);
    src += rd32(rom_ptr(src + 4));
    if (M_from[slot] == src) return M[slot][0] != 0 || M[slot][1] != 0;
    M_from[slot] = src;
    const uint8_t *m = rom_ptr(src);
    int w = m[0] << 8 | m[1], h = m[2] << 8 | m[3];
    if (w != 48 || h < RINK_ROWS) { memset(M[slot], 0, MAPN); return 0; }   /* (the cartridge's 48 columns: a roster set's own map of another width keeps its rows) */
    signed char ice[4], st[4];
    int far = 0, n = A[k].nice;
    for (int i = 0; i < n; i++) {
        ice[i] = (signed char)(rev ? 91 - A[k].ice[i] : A[k].ice[i]);
        st[i] = (signed char)(rev ? 91 - A[k].stands[i] : A[k].stands[i]);
        far += ice[i] < MID_ROW;
    }
    uint8_t *o = M[slot];
    o[0] = (uint8_t)(w >> 8); o[1] = (uint8_t)w; o[2] = 0; o[3] = OUT_ROWS;
    for (int c = 0; c < w; c++) {
        const signed char *gone = c >= ICE_C0 && c <= ICE_C1 ? ice : st;
        int kept[RINK_ROWS], nk = 0;
        for (int r = 0; r < RINK_ROWS; r++) {
            int out = 0;
            for (int i = 0; i < n; i++) out |= gone[i] == r;
            if (!out) kept[nk++] = r;
        }
        for (int r = 0; r < OUT_ROWS; r++) {
            int j = r - far, from = r >= RINK_ROWS ? (r < h ? r : h - 1) : kept[j < 0 ? 0 : j >= nk ? nk - 1 : j];
            const uint8_t *e = m + 4 + 2 * (from * w + c);
            o[4 + 2 * (r * w + c)] = e[0];
            o[5 + 2 * (r * w + c)] = e[1];
        }
    }
    return 1;
}

uint32_t NI rink_map(uint32_t map)
{
    const struct rink_size *r = rink_size();
    int k = arena_now();
    if (!r || k < 0 || r != &R[k]) return map;        /* (an extension's own rink: its own picture) */
    int slot = k * 2 + ((g.sflags4 & HI(4)) != 0);
    if (!build(slot)) return map;
    return ARENAS_BUS + (uint32_t)slot * SLOT + MID;
}

int NI arenas_bus(uint32_t addr, uint8_t *v)
{
    if (addr < ARENAS_BUS || addr >= ARENAS_BUS + 6 * SLOT) return 0;
    int slot = (int)((addr - ARENAS_BUS) / SLOT);
    build(slot);                                       /* (a state loaded with a transfer queued: made from the rink now) */
    int32_t off = (int32_t)((addr - ARENAS_BUS) % SLOT) - (int32_t)MID;
    if (off >= 0 && off < (int32_t)MAPN) { *v = M[slot][off]; return 1; }
    uint32_t a = M_from[slot] + (uint32_t)off;           /* (past the map: the cartridge's bytes there) */
    *v = M_from[slot] && a < rom_limit ? *rom_ptr(a) : 0;
    return 1;
}
