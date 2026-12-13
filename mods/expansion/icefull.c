/* A whole-circle centre ice (RULE_ICECREST 2 and 3: Realistic, Realistic + text), as the NHL 94 Genesis ROM's expansion mod draws
 * it on a real cartridge (mods/expansion/src/expansion/league94.asm XLoadHomeTeamGfx, XIceFree, XIcePatch, XIcePut, XIcePatchRow,
 * XIceDma, XIceRows; the format in NHL94Genesis docs/CENTRE_ICE_ROM.md, made by native/art.c art_ice_make_full).
 *
 * The roster set's home team's TeamGfxList picture starts with byte 2 (ART_ICE_FULL) when the set was built with a whole-circle
 * crest: a header (flags, the tile counts and the map patches' count, little-endian), its tiles (nMain before EASNcset, past the
 * rink's own 24-tile hole, then up to 16 at char $6F0 and 32 at $7C0) and the plane B map patches that lay the circle out, for the
 * forward rink and then the reverse angle's. The rink tiles the crest overwrites past the hole are copied to char $69C first, and
 * every rink map row the scroll code copies afterwards is pointed at that copy and gets the crest's cells of that row again (plane B
 * holds 32 of the rink's rows: writing every patch after every copy would draw the crest over the end zones).
 *
 * The cartridge's own crests (byte 0, 1: the crowd's colours, mods/expansion/crowdice.c) are never touched. */
#include "game.h"
#include "hal.h"
#include "rom.h"
#include "rules.h"

#define NI __attribute__((no_instrument_function))
#define ICE_FULL 2
#define HOLD 0x69Cu                 /* (XIceHold: the copy of the rink chars the crest overwrites, between the box men and $6D8) */
#define HOLD_MAX 0x3Cu

static uint16_t NI le(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }

const uint8_t *NI ice_full_header(uint32_t *gfx)
{
    if (!RULE(RULE_ICECREST)) return NULL;
    uint32_t a = rosters_team(g.HomeTeam)->ice;
    if (!a) return NULL;
    const uint8_t *h = rom_ptr(a);
    if (h[0] != ICE_FULL) return NULL;
    if (gfx) *gfx = a;
    return h;
}

/* XIceFree: the rink chars past the 24-tile hole that the crest's main tiles take, copied to HOLD (at most HOLD_MAX); their first
 * char and their count (the ROM keeps them in RAM, XIceFirst / XIceExtra: here from the header and the load's char, base_now) */
static uint16_t NI extra_of(const uint8_t *h, uint16_t base, uint16_t *first)
{
    uint16_t n = le(h + 2);
    *first = (uint16_t)(base - n);
    if (n <= 0x18) return 0;
    n = (uint16_t)(n - 0x18);
    return n > HOLD_MAX ? (uint16_t)HOLD_MAX : n;
}

/* the char the crest was loaded below: the end of the rink tiles loaded now (the ROM keeps XIceFirst from the load. EASNcset is
 * not it in a reverse angle: ReloadRinkGraphics loads RevRinkTiles, 2 fewer, and LoadHomeTeamGfx right after them) */
static uint16_t NI base_now(void)
{
    uint32_t t = (g.sflags4 & HI(4)) ? ART(RevRinkTiles) : ART(Rinktiles);
    return (uint16_t)(g.rinkvrcset + (rd16(rom_ptr(t)) & 0x7FFF));   /* (bit 15: packed) */
}

/* XIceDma: a0 tiles, d0 words, d1 VRAM: through the home jersey's slot table with the PC sprites on (a crowd crest stays in line 1's
 * order), else a plain DMA */
static void NI ice_dma(const uint8_t *h, uint32_t src, uint16_t words, uint16_t vram, uint32_t nib)
{
    if (nib && !(h[1] & 1)) { remap(src, nib, words, vram); g.remapTablePtr = 0; }
    else DoDMApro(src, words, vram);
}

/* XIcePut: one patch (romleague's VRAM address in the rink map's row, the map word) */
static void NI ice_put(const uint8_t *h, uint16_t addr, uint16_t w)
{
    uint16_t line = (h[1] & 1) ? 0x2000 : 0x4000;        /* (XIceLine: line 2, the home jersey; line 1 a crowd crest) */
    if (!(h[1] & 2) || (w & 0x6000)) w = (uint16_t)((w & 0x9FFF) | line);   /* (header bit 1: line 0 cells are the rink's, kept) */
    uint16_t d = (uint16_t)(addr - g.maps[1].vram);
    if (!(d & 0x8000) && d >= 0x1000)                    /* (past plane B's 32 rows: map row y is plane row y & $1F) */
        addr = (uint16_t)(((d & 0x7F) | (((d >> 7) & 0x1F) << 7)) + g.maps[1].vram);
    Vmaddr(addr);
    vdp_data(w);
}

/* the patches of the forward rink (rev 0) or the reverse angle's: their first pair and their count */
static const uint8_t *NI patches(const uint8_t *h, int rev, uint16_t *n)
{
    const uint8_t *p = h + 10 + 32u * ((uint32_t)le(h + 2) + le(h + 4) + le(h + 6));
    *n = le(h + 8);
    if (rev) { p += 4u * *n; *n = le(p); p += 2; }
    return p;
}

uint16_t NI ice_full_load(const uint8_t *h, uint32_t gfx, uint16_t start)
{
    uint16_t nmain = le(h + 2), n6f0 = le(h + 4), n7c0 = le(h + 6);
    uint32_t t = gfx + 10;
    uint32_t nib = pcs_home_nib();                        /* (the full path never goes through PcsHomeGfx: its bench fix here) */
    uint16_t first, extra = extra_of(h, start, &first);
    if (extra)                                            /* (XIceFree: the tiles of the rink loaded, the reverse angle's its own) */
        DoDMApro(((g.sflags4 & HI(4)) ? ART(RevRinkTiles) : ART(Rinktiles)) + 2 + 32u * first, (uint16_t)(extra * 16), (uint16_t)(HOLD << 5));
    if (nmain) { ice_dma(h, t, (uint16_t)(nmain * 16), (uint16_t)((start - nmain) << 5), nib); t += 32u * nmain; }
    if (n6f0) { ice_dma(h, t, (uint16_t)(n6f0 * 16), (uint16_t)(0x6F0 << 5), nib); t += 32u * n6f0; }
    if (n7c0) {
        if (h[1] & 2) DoDMApro(t, (uint16_t)(n7c0 * 16), (uint16_t)(0x7C0 << 5));   /* (the rink line's tiles: line 0, never remapped) */
        else ice_dma(h, t, (uint16_t)(n7c0 * 16), (uint16_t)(0x7C0 << 5), nib);
    }
    uint16_t n;
    const uint8_t *p = patches(h, (g.sflags4 & HI(4)) != 0, &n);
    for (; n; n--, p += 4) ice_put(h, le(p), le(p + 2));
    return start;
}

/* XIceRows: each rink map row the DMA list copied from the ROM: its cells naming a rink char the crest overwrote pointed at the copy,
 * then that row's own patches written again (XIcePatchRow) */
static int NI map_of(uint32_t list, uint32_t *at, uint32_t *end, uint16_t *width)
{
    if (!list) return 0;
    uint32_t m = list + rd32(rom_ptr(list) + 4);
    *width = rd16(rom_ptr(m));
    *at = m + 4;
    *end = *at + 2u * rd16(rom_ptr(m)) * rd16(rom_ptr(m) + 2);
    return 1;
}

void NI ice_full_rows(const uint8_t *h, const uint8_t *from, const uint8_t *to)
{
    uint32_t a[2], e[2];
    uint16_t wd[2];
    if (!map_of(ART(Rinktilelist), &a[0], &e[0], &wd[0]) || !map_of(ART(RevRinkTilelist), &a[1], &e[1], &wd[1])) return;
    uint16_t first, extra = extra_of(h, base_now(), &first);
    for (const uint8_t *q = from; q != to; q += 8) {
        uint32_t src = rd32(q);
        uint16_t n = rd16(q + dmalen), vram = rd16(q + dmavram);
        int rev;
        if (src >= a[0] && src < e[0]) rev = 0;
        else if (src >= a[1] && src < e[1]) rev = 1;
        else continue;
        uint16_t row = (uint16_t)((src - a[rev]) / (2u * wd[rev]));
        if (extra) {
            const uint8_t *w = rom_ptr(src);
            for (uint16_t i = 0; i < n; i++) {
                uint16_t c = rd16(w + 2u * i);
                int16_t t = (int16_t)((c & 0x7FF) - first);
                if (t < 0 || (uint16_t)t >= extra) continue;
                Vmaddr((uint16_t)(vram + 2u * i));
                vdp_data((uint16_t)((c & 0xF800) | (uint16_t)(t + HOLD)));
            }
        }
        uint16_t np;
        const uint8_t *p = patches(h, rev, &np);
        for (; np; np--, p += 4) {
            uint16_t addr = le(p);
            if ((uint16_t)((uint16_t)(addr - g.maps[1].vram) >> 7) == row) ice_put(h, addr, le(p + 2));
        }
    }
}

/* ShowReplayIcon draws the replay icon from the rink's own map and tiles (8 x 4 cells at $20, $55), not through the DMA list: those
 * of its cells that name a rink char the crest took get the copy at HOLD, as XIceRows does for the rink's rows */
void NI ice_full_icon(uint32_t map, uint16_t printx, uint16_t printy)
{
    const uint8_t *h = ice_full_header(NULL);
    if (!h) return;
    uint16_t first, extra = extra_of(h, base_now(), &first);
    if (!extra) return;
    uint16_t px = g.printx, py = g.printy, attr = g.printa & 0xF800, width = m16(map);
    for (uint16_t r = 0; r < 4; r++) {
        g.printx = printx;
        g.printy = (uint16_t)(printy + r);
        for (uint16_t c = 0; c < 8; c++) {
            uint16_t w = (uint16_t)(m16(map + 4 + 2u * ((0x55u + r) * width + 0x20u + c)) + g.rinkvrcset);
            int16_t t = (int16_t)((w & 0x7FF) - first);
            if (t < 0 || (uint16_t)t >= extra) continue;
            g.printx = (uint16_t)(printx + c);
            xyVmMap();
            vdp_data((uint16_t)(((w & 0xF800) | (uint16_t)(t + HOLD)) ^ attr));
        }
    }
    g.printx = px;
    g.printy = py;
}
