/* RULE_SCORE92: NHL 92's score box, as the NHL 94 Genesis ROM's scorebox92 mod has it. The cartridge's squared frame stays (8 x 5
 * at x $17, y $17); inside it the two teams' logos take the place of their names, the visitors' at columns $18-$19, the home
 * team's at $1C-$1D, rows $18-$19, each team's score under its logo on row $1A.
 *
 * Each logo is 4 tiles (16 x 16) in the cartridge's colours: the team's full-colour logo made 16 x 16 (mods/scorebox92/host/scorebox92.c
 * score92_logo), then each 8 x 8 tile takes the palette line that draws it best: the team's own (line 2 for the home team's home
 * colours, line 3 for the visitors' away colours; greys never take the skin colours 6, 7 and 14), the crowd's line 1 or the
 * rink's line 0 (not its glimmer colour 2, which white ice changes). Each pixel the nearest colour of that line ("redmean"), the
 * tile's line the one with the least summed error: the ROM's scoreBox92.js snapTiles. No palette changes, nothing per frame.
 *
 * setupice: the two logos' 8 tiles go into VRAM right after the team blocks and ExtraChars (the screen's free tiles from there:
 * referees, the face off's close-up, the replay) starts 8 tiles later, so the logos' first tile is ExtraChars - 8 while the rink
 * is up. printscores1: after the score box's frame, sb92_draw writes the logos' map cells and the scores. */
#include <math.h>
#include <string.h>
#include "game.h"
#include "hal.h"
#include "rom.h"
#include "rules.h"
#include "rosters.h"
#include "symbols_gen.h"
#include "score92color.h"

static const int level[8] = { 0, 52, 87, 116, 144, 172, 206, 255 };
static void rgb_of(uint16_t w, int o[3]) { o[0] = level[w >> 1 & 7]; o[1] = level[w >> 5 & 7]; o[2] = level[w >> 9 & 7]; }
static double redmean(const int a[3], const int b[3])
{
    double rm = (a[0] + b[0]) / 2.0, dr = a[0] - b[0], dg = a[1] - b[1], db = a[2] - b[2];
    return (2 + rm / 256) * dr * dr + 4 * dg * dg + (2 + (255 - rm) / 256) * db * db;
}

/* the logo (16 x 16 RGB) as 4 tiles (128 bytes) and their 4 map attribute words: team colours team[16] in line team_line */
static void snap(const uint8_t *rgb, const uint16_t team[16], const uint16_t *rink, const uint16_t *crowd, int team_line,
                 uint8_t tiles[128], uint16_t attrs[4], uint8_t shown[16 * 16 * 3])
{
    static const uint8_t use_team[] = { 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14 };
    static const uint8_t use_crowd[] = { 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15 };
    static const uint8_t use_rink[] = { 1, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15 };
    const struct { int line; const uint16_t *pal; const uint8_t *use; int n, team; } L[3] = {
        { team_line, team, use_team, sizeof use_team, 1 }, { 1, crowd, use_crowd, sizeof use_crowd, 0 }, { 0, rink, use_rink, sizeof use_rink, 0 },
    };
    memset(tiles, 0, 128);
    for (int t = 0; t < 4; t++) {
        int tx = (t & 1) * 8, ty = (t >> 1) * 8, best = -1;
        double best_err = 0;
        uint8_t best_idx[64], best_rgb[64 * 3];
        for (int l = 0; l < 3; l++) {
            double err = 0;
            uint8_t idx[64], got[64 * 3];
            for (int i = 0; i < 64; i++) {
                const uint8_t *q = rgb + ((ty + (i >> 3)) * 16 + tx + (i & 7)) * 3;
                int p[3] = { q[0], q[1], q[2] };
                int hi = p[0] > p[1] ? (p[0] > p[2] ? p[0] : p[2]) : (p[1] > p[2] ? p[1] : p[2]);
                int lo = p[0] < p[1] ? (p[0] < p[2] ? p[0] : p[2]) : (p[1] < p[2] ? p[1] : p[2]);
                int grey = hi - lo < 40, k = -1, c[3], kc[3] = { 0, 0, 0 };
                double d = 1e300;
                for (int u = 0; u < L[l].n; u++) {
                    int v = L[l].use[u];
                    if (L[l].team && grey && (v == 6 || v == 7 || v == 14)) continue;
                    rgb_of(L[l].pal[v], c);
                    double e = redmean(p, c);
                    if (e < d) { d = e; k = v; kc[0] = c[0]; kc[1] = c[1]; kc[2] = c[2]; }
                }
                idx[i] = (uint8_t)k;
                got[i * 3] = (uint8_t)kc[0]; got[i * 3 + 1] = (uint8_t)kc[1]; got[i * 3 + 2] = (uint8_t)kc[2];
                err += sqrt((double)(kc[0] - p[0]) * (kc[0] - p[0]) + (double)(kc[1] - p[1]) * (kc[1] - p[1]) + (double)(kc[2] - p[2]) * (kc[2] - p[2]));
            }
            if (best < 0 || err < best_err) { best = l; best_err = err; memcpy(best_idx, idx, sizeof idx); memcpy(best_rgb, got, sizeof got); }
        }
        attrs[t] = (uint16_t)(0x8000 | L[best].line << 13);
        for (int i = 0; i < 64; i++) tiles[t * 32 + (i >> 1)] |= (uint8_t)(best_idx[i] << (i & 1 ? 0 : 4));
        for (int i = 0; i < 64; i++) memcpy(shown + ((ty + (i >> 3)) * 16 + tx + (i & 7)) * 3, best_rgb + i * 3, 3);
    }
}

/* team t's jersey colours on side away, as setplayercolors loads them */
static void team_colours(uint16_t team, int away, uint16_t c[16])
{
    memcpy(c, rosters_team(team)->colours[away], 16 * sizeof *c);
    if (RULE(RULE_CD_COLOURS)) cd_colours(rosters_art(team), away, c);
    if (jersey_colours_hook) jersey_colours_hook(team, away, c);
}

static uint16_t attr_home[4], attr_away[4];             /* (the map words sb92_draw writes: kept in no state, so made again whenever the
                                                         *  teams or their colours are not those they were made for, as after a state is loaded) */
static uint32_t made_key;
static uint32_t key_now(void)
{
    uint32_t h = 2166136261u;
    uint16_t c[16];
    for (int away = 0; away < 2; away++) {
        uint16_t team = away ? g.VisTeam : g.HomeTeam;
        team_colours(team, away, c);
        h = (h ^ team) * 16777619u;
        for (int i = 0; i < 16; i++) h = (h ^ c[i]) * 16777619u;
    }
    return h | 1;
}

/* the two logos' tiles and attributes; load: put the tiles at VRAM tile first (home) and first + 4 (visitors) */
static void make(uint16_t first, int load)
{
    uint32_t pal = ART(Rinktilelist) + rd32(rom_ptr(ART(Rinktilelist)));
    uint16_t rink[16], crowd[16], c[16];
    for (int i = 0; i < 16; i++) { rink[i] = rd16(rom_ptr(pal) + 2 * i); crowd[i] = rd16(rom_ptr(pal) + 32 + 2 * i); }
    for (int away = 0; away < 2; away++) {
        uint16_t team = away ? g.VisTeam : g.HomeTeam;
        uint8_t rgb[16 * 16 * 3], tiles[128], shown[16 * 16 * 3];
        score92_logo(team, rgb);
        team_colours(team, away, c);
        snap(rgb, c, rink, crowd, 2 + away, tiles, away ? attr_away : attr_home, shown);
        score92_made(away, first + 4 * away, rgb, tiles, away ? attr_away : attr_home, shown);   /* (the host's full-colour logo over it: score92color.h) */
        if (!load) continue;
        Vmaddr((uint16_t)((first + 4 * away) << 5));
        for (int i = 0; i < 128; i += 2) vdp_data(rd16(tiles + i));
    }
    made_key = key_now();
}

uint16_t sb92_load(uint16_t c)
{
    make(c, 1);
    return (uint16_t)(c + 8);
}

static void logo(uint16_t col, uint16_t tile, const uint16_t a[4])
{
    for (int row = 0; row < 2; row++) {
        g.printx = col;
        g.printy = (uint16_t)(0x18 + row);
        xyVmMap();
        for (int k = 0; k < 2; k++) vdp_data((uint16_t)(a[row * 2 + k] | (tile + row * 2 + k)));
    }
}

void sb92_draw(void)
{
    if (made_key != key_now()) make((uint16_t)(g.ExtraChars - 8), 0);               /* (a state loaded: its VRAM has the tiles, the map words made again) */
    uint16_t saved = g.disflags, first = (uint16_t)(g.ExtraChars - 8);
    g.disflags |= HI(dfng);
    g.printm = 0;
    logo(0x18, (uint16_t)(first + 4), attr_away);        /* (visitors on the left: their away logo) */
    logo(0x1C, first, attr_home);
    g.disflags = saved;
    g.printa = 0x8000;                                    /* (as String CC_Font1Pri: palette 0, priority) */
    g.printy = 0x1A; g.printx = 0x18;
    print(PushNumberWidth(team_struct(1)->tmscore, 2));
    g.printy = 0x1A; g.printx = 0x1C;
    print(PushNumberWidth(team_struct(0)->tmscore, 2));
}
