/* Season mode's pictures from NHL 95 (src/rules.h RULE_SEASON): the season ROM includes them from the player's NHL 95
 * ROM at its build (NHL94Genesis tools/extractSeasonAssets.js); here they are read from the NHL 95 ROM the same way,
 * at the addresses the season code reads them by (season_gen.c season_pics). None of them is in the repository.
 * GMCutoutMap is made from CreateBgMap at the first read, as tools/seasonGMCutout.js makes it. */
#include <stdlib.h>
#include <string.h>
#include "season_gen.h"
#include "season32_gen.h"
#include "season.h"

/* each picture's bytes in the NHL 95 ROM (US, the season ROM's NHL95_ROM): extractSeasonAssets.js's spans */
static const struct { const char *file; uint32_t start, end; } spans[] = {
    { "CreateFramerMap.map.jim", 0x14c148, 0x14c308 }, { "ControllerBgMap.map.jim", 0x164ac8, 0x165a36 },
    { "GamesTodayLogoMap.map.jim", 0x165a36, 0x167524 }, { "GamesTodayMap1.map.jim", 0x167524, 0x16767e },
    { "GamesTodayMap2.map.jim", 0x16767e, 0x16781e }, { "GamesTodayMap3.map.jim", 0x16781e, 0x167a44 },
    { "CalendarBgMap.map.jim", 0x167a44, 0x168e72 }, { "CalOpponentMap.map.jim", 0x168e72, 0x1696dc },
    { "CalDayMap.map.jim", 0x1696dc, 0x169ce6 }, { "CalMonthMap.map.jim", 0x169ce6, 0x16a814 },
    { "CalCheckMap.map.jim", 0x16a814, 0x16a8bc }, { "CalResultMap.map.jim", 0x16a8bc, 0x16cc82 },
    { "PlayerStatsBgMap.map.jim", 0x16b50a, 0x16c438 }, { "PlayerStatsTitleMap.map.jim", 0x16c438, 0x16c776 },
    { "HighlightsBgMap.map.jim", 0x16c9fc, 0x16cc82 }, { "CreateBgMap.map.jim", 0x1703fe, 0x172ccc },
    { "TradeBgMap.map.jim", 0x172ccc, 0x17409a }, { "GMDecisionMap.map.jim", 0x180d54, 0x181078 },
    { "FreeAgentMap2.map.jim", 0x181078, 0x181486 }, { "FreeAgentMap1.map.jim", 0x181486, 0x181b04 },
    { "TradeAdvantageMap2.map.jim", 0x181b04, 0x18277c }, { "TradeAdvantageMap1.map.jim", 0x18277c, 0x1834f4 },
    { "NameEntryBgMap.map.jim", 0x1834f4, 0x1835d6 }, { "ControllerTitleMap.map.jim", 0x16aa7c, 0x16ad5a },
    { "PadCursorMap.map.jim", 0x16ad5a, 0x16b0b2 }, { "PadIconMap1.map.jim", 0x16b0b2, 0x16b1c8 },
    { "PadIconMap2.map.jim", 0x16b1c8, 0x16b2de }, { "PadIconMap3.map.jim", 0x16b2de, 0x16b3f4 },
    { "PadIconMap4.map.jim", 0x16b3f4, 0x16b50a }, { "AwardsBgMap.map.jim", 0x17409a, 0x1787c8 },
    { "FinalistsPanelMap.map.jim", 0x1787c8, 0x178b12 }, { "WinnerPanelMap.map.jim", 0x178b12, 0x178ec6 },
    { "HartPic.map.jim", 0x178ec6, 0x179690 }, { "NorrisPic.map.jim", 0x179690, 0x17a94a },
    { "VezinaPic.map.jim", 0x17a94a, 0x17b2e8 }, { "ArtRossPic.map.jim", 0x17b2e8, 0x17bf00 },
    { "SelkePic.map.jim", 0x17bf00, 0x17e0d6 }, { "JenningsPic.map.jim", 0x17e0d6, 0x17ee8e },
    { "PresidentsPic.map.jim", 0x17ee8e, 0x17f76c }, { "ConnSmythePic.map.jim", 0x17f76c, 0x18022a },
    { "PearsonPic.map.jim", 0x18022a, 0x180b4e }, { "StanleyCupImg.map.jim", 0x196c4c, 0x19a0fa },
    { "CupSprites.map.jim", 0x19a0fa, 0x19a992 },
};

static const uint8_t *span(const char *file, uint32_t *size)
{
    for (size_t k = 0; k < sizeof spans / sizeof *spans; k++)
        if (!strcmp(spans[k].file, file)) {
            *size = spans[k].end - spans[k].start;
            return season_rom95_bytes(spans[k].start, *size);
        }
    return NULL;
}

static uint32_t rd32(const uint8_t *p) { return (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }
static uint16_t rd16(const uint8_t *p) { return (uint16_t)(p[0] << 8 | p[1]); }
static void wr16(uint8_t *p, unsigned v) { p[0] = (uint8_t)(v >> 8); p[1] = (uint8_t)v; }
static void wr32(uint8_t *p, uint32_t v) { wr16(p, v >> 16); wr16(p + 2, v); }

/* tools/seasonGMCutout.js: the GM at his desk cut out of his room (cells 12-39, rows 12-27 of CreateBgMap) */
static uint8_t *cut_gm(uint32_t *size)
{
    enum { X0 = 12, Y0 = 12, CW = 28, CH = 16 };
    static const uint8_t to94[16] = { 0, 2, 0xE, 0xC, 4, 8, 7, 7, 6, 4, 3, 2, 0xB, 0xB, 0xC, 0xE };
    uint32_t n0;
    const uint8_t *d = span("CreateBgMap.map.jim", &n0);
    if (!d) return NULL;
    uint32_t po = rd32(d), mo = rd32(d + 4);
    unsigned n = rd16(d + 8), w = rd16(d + mo), h = rd16(d + mo + 2), W = w * 8, H = h * 8;
    uint8_t *line = calloc(W * H, 1), *col = calloc(W * H, 1), *T = calloc(W * H, 1), *gap = calloc(W * H, 1), *out = calloc(W * H, 1);
    uint32_t *q = malloc(sizeof *q * W * H);
    for (unsigned ty = 0; ty < h; ty++)
        for (unsigned tx = 0; tx < w; tx++) {
            unsigned e = rd16(d + mo + 4 + (ty * w + tx) * 2), t = e & 0x7FF, l = (e >> 13) & 3, hf = e & 0x800, vf = e & 0x1000;
            for (unsigned y = 0; y < 8; y++)
                for (unsigned x = 0; x < 8; x++) {
                    unsigned sx = hf ? 7 - x : x, sy = vf ? 7 - y : y;
                    uint8_t b = t < n ? d[10 + t * 32 + sy * 4 + (sx >> 1)] : 0;
                    unsigned i = (ty * 8 + y) * W + tx * 8 + x;
                    line[i] = (uint8_t)l;
                    col[i] = sx & 1 ? b & 15 : b >> 4;
                }
        }
#define P(x, y) ((y) * W + (x))
#define TEAL(i) ((line[i] == 0 && col[i] >= 1 && col[i] <= 3) || (line[i] == 2 && (col[i] == 9 || col[i] == 15)))
#define BLACK(i) (col[i] == 0 || (line[i] == 0 && col[i] == 11) || (line[i] == 2 && (col[i] == 2 || col[i] == 4)) || (line[i] == 3 && col[i] == 10))
#define WALL(x, y) (line[P(x, y)] == 0 && (x) >= 296 && (y) < 208 && col[P(x, y)] >= 4 && col[P(x, y)] <= 10)
#define REM(i) (T[i] || gap[i] || (BLACK(i) && (line[i] == 0 || (line[i] == 2 && col[i] == 4))))
    for (unsigned y = 0; y < H; y++)
        for (unsigned x = 0; x < W; x++) T[P(x, y)] = TEAL(P(x, y)) || WALL(x, y);
    for (unsigned x = 0; x < W; x++)
        for (unsigned y = 0; y < H;) {
            if (!BLACK(P(x, y))) { y++; continue; }
            unsigned y0 = y;
            while (y < H && BLACK(P(x, y))) y++;
            if (y - y0 <= 3 && y0 > 0 && y < H && T[P(x, y0 - 1)] && T[P(x, y)])
                for (unsigned k = y0; k < y; k++) gap[P(x, k)] = 1;
        }
    size_t nq = 0;
#define SEED(x, y) do { unsigned i_ = P(x, y); if (REM(i_) && !out[i_]) { out[i_] = 1; q[nq++] = i_; } } while (0)
    for (unsigned y = 0; y < Y0 * 8; y++)
        for (unsigned x = 0; x < W; x++) SEED(x, y);
    for (unsigned y = 0; y < H; y++) { SEED(0, y); SEED(W - 1, y); }
    while (nq) {
        unsigned i = q[--nq], x = i % W, y = i / W;
        static const int dx[4] = { 1, -1, 0, 0 }, dy[4] = { 0, 0, 1, -1 };
        for (int k = 0; k < 4; k++) {
            int xx = (int)x + dx[k], yy = (int)y + dy[k];
            if (xx < 0 || yy < 0 || xx >= (int)W || yy >= (int)H) continue;
            unsigned j = P((unsigned)xx, (unsigned)yy);
            if (!out[j] && REM(j)) { out[j] = 1; q[nq++] = j; }
        }
    }
    uint8_t (*tiles)[32] = calloc(CW * CH + 1, 32);
    unsigned ntiles = 1;
    uint8_t map[4 + CW * CH * 2];
    wr16(map, CW); wr16(map + 2, CH);
    for (unsigned cy = 0; cy < CH; cy++)
        for (unsigned cx = 0; cx < CW; cx++) {
            uint8_t tile[32] = { 0 };
            unsigned l = line[((Y0 + cy) * 8) * W + (X0 + cx) * 8];
            for (unsigned y = 0; y < 8; y++)
                for (unsigned x = 0; x < 8; x++) {
                    unsigned i = ((Y0 + cy) * 8 + y) * W + (X0 + cx) * 8 + x, c = 0;
                    if (!out[i]) {
                        if (BLACK(i)) c = l == 3 ? 0xA : 2;
                        else c = l == 0 ? to94[col[i]] : col[i];
                    }
                    tile[y * 4 + (x >> 1)] |= (uint8_t)(x & 1 ? c : c << 4);
                }
            unsigned t;
            for (t = 0; t < ntiles && memcmp(tiles[t], tile, 32); t++) {}
            if (t == ntiles) memcpy(tiles[ntiles++], tile, 32);
            wr16(map + 4 + (cy * CW + cx) * 2, t == 0 ? 0 : (l << 13) | t);
        }
    uint32_t pal = 10 + ntiles * 32, total = pal + 128 + sizeof map;
    uint8_t *jim = malloc(total);
    wr32(jim, pal); wr32(jim + 4, pal + 128); wr16(jim + 8, ntiles);
    memcpy(jim + 10, tiles, ntiles * 32);
    memcpy(jim + pal, d + po, 128);
    memcpy(jim + pal + 128, map, sizeof map);
    free(line); free(col); free(T); free(gap); free(out); free(q); free(tiles);
    *size = total;
    return jim;
#undef P
#undef TEAL
#undef BLACK
#undef WALL
#undef REM
#undef SEED
}

const uint8_t *season_pic_bytes(uint32_t addr)
{
    static uint8_t *gm;
    static uint32_t gm_size;
    int l32 = addr >= SEASON32_LO && addr < SEASON32_HI;   /* (the LEAGUE=32 translation's pictures: the same files) */
    const struct season_pic *P = l32 ? season32_pics : season_pics;
    unsigned np = l32 ? season32_npics : season_npics;
    for (unsigned k = 0; k < np; k++) {
        const struct season_pic *p = &P[k];
        if (addr < p->addr || addr >= p->addr + p->size) continue;
        uint32_t size;
        const uint8_t *b;
        if (!strcmp(p->file, "GMCutoutMap.map.jim")) {
            if (!gm) gm = cut_gm(&gm_size);
            b = gm; size = gm_size;
        } else b = span(p->file, &size);
        if (!b || addr - p->addr >= size) return NULL;
        return b + (addr - p->addr);
    }
    return NULL;
}
