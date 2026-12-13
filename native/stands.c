/* Widescreen's sides of the pause and Start Game screens: the horizontal rink's backdrop
 * (IceRinkHor, plane B) carried on 32 pixels a side, as Abdul chose from the mock-ups (2026-11-25):
 *
 *   the roof          its edge column carried on; the stubbled beam (lines 56-63) tiled every 8
 *   the stands        the cartridge's own unit carried on: the stairs, then a block of seats with whole fans (below)
 *   the glass         its edge column carried on (square pixels' wider sides: the glass and boards' panels, 41 wide between
 *                     their stanchions, repeated; the lines past the cartridge's 224 black)
 *   the ice           plane B's own ice tiled every 16 (no plane A: the Start Game ticker band
 *                     stays in the middle)
 *   the sprites       drawn on top past the edges (the Zamboni comes in whole from the side)
 *
 * The right side is the left built from the mirrored backdrop. Made each frame from the VDP. */
#include "skintone.h"
#include "frame.h"
#include <string.h>
#include "stands.h"
#include "wide.h"
#include "game.h"
#include "layers.h"
#include "ext.h"
#include "rom.h"
#include "rosters.h"
#include "symbols_gen.h"
#include "rules.h"
#include "greenfan.h"

#define Y1 144          /* the glass's top: the block's end */
#define TOP 64          /* under the roof's beam: the crowd's first line */
#define BEAM 56         /* the beam's lines, 56 to 63 */
#define ICE 165         /* the ice's first line */
#define BOARDS 173      /* (square pixels) the boards' last line + 1: the glass and boards from Y1 */
#define POST_L 7        /* the stanchions past the penalty box, at 7 and 248: the glass panels beside them 41 wide */
#define POST_R 207      /* (the box's own post on the right: its panel 208 to 247) */
#define PANEL 41

static int empty(uint32_t c) { return (c & 0xFFFFFF) == 0; }

/* ---- the stands past the edges --------------------------------------------------------------------------------------------
 * The cartridge's stands are one unit over and over: the stairs (16 columns) and a block of seats (64) with two rows of fans in
 * it, the right half of the picture the left one mirrored. The sides carry that unit on as it is, so every fan there is a whole
 * one and sits where the cartridge would seat him (Abdul 2026-12-06: no cut-off fans; before, a 32 column piece of the block was
 * tiled, which cut the fans at its seams). What the unit needs before it can stand alone:
 *   - over its back row's heads the cartridge shows the legs of a third row, whose bodies its scoreboard hides (and beside the
 *     stairs a fan half hidden by its frame): taken out. They are the back row's own legs 16 columns right and 16 lines up (the
 *     rows are one strip of four fans, 48 columns, each row 16 right of the one below), which is how they are told from heads;
 *   - the front row's last three fans have their legs behind the penalty box's glass: given the legs of the same fans elsewhere
 *     in the block (the woman beside the stairs; the yellow jacket's and the red shirt's twins of the back row);
 *   - two more rows above: the unit's two again, 32 lines up, the nearer rows over them;
 *   - a fan the screen's edge would cut is left out.
 * The crowd moves in the sides as it does in the middle: the cartridge's crowd frames (src/video.c showcrowd, the frames of the
 * side-on rink: tiles drawn over fans of the middle's blocks) are put over the same fans of each copy, every copy a different
 * step of the cartridge's own frame table so that the copies do not move as one; its camera flashes (the frames of a loud
 * crowd) go off in the sides too, each copy with some of them. */
#define SW 96           /* a side's most columns */
#define UNIT 80         /* the stairs and a block of seats */
#define SEAT0 16        /* the block's first column */
#define B0 103          /* its first line: under the scoreboard frame's edge */
#define PAIR 32         /* two rows of seats, in lines */
#define GLASS_X 47      /* the penalty box's glass over the front row: from this column, */
#define GLASS_Y 136     /* this line */
#define COPIES 4        /* a side's copies of the block: two units, two pairs of rows */

/* the front row's heads among the back row's legs (lines 117 to 127) */
static int front_head(int x, int y)
{
    static const uint8_t box[][4] = { { 20, 26, 121, 124 }, { 18, 27, 125, 127 }, { 34, 41, 120, 125 }, { 32, 42, 126, 127 }, { 46, 53, 122, 127 },
        { 45, 53, 126, 127 }, { 58, 64, 120, 127 }, { 57, 65, 126, 127 }, { 68, 74, 121, 124 }, { 66, 75, 125, 127 } };
    for (size_t i = 0; i < sizeof box / sizeof box[0]; i++) if (x >= box[i][0] && x <= box[i][1] && y >= box[i][2] && y <= box[i][3]) return 1;
    return 0;
}
/* the first column of the fan the unit's (c, y) is of: -1 none */
static int fan_first(int c, int y)
{
    static const uint8_t front[][2] = { { 17, 30 }, { 31, 42 }, { 43, 53 }, { 54, 66 }, { 67, 79 } };
    static const uint8_t back[][2] = { { 16, 22 }, { 23, 32 }, { 33, 47 }, { 48, 58 }, { 59, 69 }, { 70, 79 } };
    if (y >= 128 || (y >= 117 && front_head(c, y))) {
        for (int i = 0; i < 5; i++) if (c >= front[i][0] && c <= front[i][1]) return front[i][0];
        return -1;
    }
    for (int i = 0; i < 6; i++) if (c >= back[i][0] && c <= back[i][1]) return back[i][0];
    return -1;
}
/* the unit that stands alone, lines TOP to Y1, from the backdrop s (the left half's; the right side's: mirrored) */
static void unit(uint32_t (*s)[256], uint32_t U[Y1 - TOP][UNIT])
{
    for (int y = TOP; y < Y1; y++) for (int c = 0; c < UNIT; c++) U[y - TOP][c] = (c < SEAT0 || y >= B0) ? s[y][c] : 0;
    for (int y = B0; y < 112; y++)                                                  /* the legs over the back row */
        for (int c = SEAT0; c < UNIT; c++) {
            uint32_t p = s[y][c];
            if (empty(p)) continue;
            int legs = !FIX(FIX_GREENFAN) && c <= 25;                                /* (the half-hidden fan's; fixed art needs no strip) */
            for (int k = 0; k < 2 && !legs; k++) {
                int sx = k ? c + 32 : c - 16;
                legs = sx >= SEAT0 && sx < UNIT && s[y + 16][sx] == p && !front_head(sx, y + 16);
            }
            if (legs) U[y - TOP][c] = 0;
        }
    for (int y = GLASS_Y; y < Y1; y++) {                                            /* the legs behind the glass */
        for (int c = GLASS_X; c < UNIT; c++) if (!(c == GLASS_X && y == Y1 - 1)) U[y - TOP][c] = 0;
        for (int c = 65; c < UNIT; c++) U[y - TOP][c] = s[y][c - 48];
        for (int c = GLASS_X; c < 54; c++) if (y - 16 <= 124 && !front_head(c + 16, y - 16)) U[y - TOP][c] = s[y - 16][c + 16];
        for (int c = 54; c < 65; c++) if (y - 16 <= 125 && !front_head(c - 32, y - 16)) U[y - TOP][c] = s[y - 16][c - 32];
        for (int c = 56; c < 59; c++) if (empty(U[y - TOP][c])) U[y - TOP][c] = U[y - TOP][c + 4];   /* (his other leg, behind a head there) */
    }
    U[142 - TOP][50] = s[142][45];                                                  /* (the yellow jacket's other shoe) */
    U[142 - TOP][51] = s[142][46];
    U[143 - TOP][52] = s[143][47];
}

/* the crowd frame f of the side-on rink (src/video.c crowd_frame) over the unit: what it changes there, -1 where nothing */
static void crowd_patch(const mdrt_vdp *v, uint32_t (*s)[256], int mirror, int f, int32_t P[Y1 - B0][UNIT])
{
    memset(P, 0xFF, sizeof(int32_t) * (Y1 - B0) * UNIT);
    if (f <= 0) return;
    const uint8_t *a1 = rom_ptr(ART(CrowdFrameList) + rd32(rom_ptr(ART(CrowdFrameList)) + 4));
    int n = (rd16(a1 + f * 2 + 2) - rd16(a1 + f * 2)) >> 3;
    const uint8_t *a0 = a1 + rd16(a1 + f * 2);
    for (int k = 0; k < n && k < 80; k++, a0 += 8) {
        int sx = (int16_t)rd16(a0), sy = (int16_t)rd16(a0 + 2), sz = a0[7];
        int tw8 = ((sz >> 2 & 3) + 1) * 8, th8 = ((sz & 3) + 1) * 8;
        if (greenfan_rect_hits(sx, sy, tw8, th8)) continue;
        unsigned attr = (rd16(a0 + 6) & 0xF800u) + rd16(a0 + 4) + g.crowdvrcset;
        int tw = (sz >> 2 & 3) + 1, th = (sz & 3) + 1, tile = attr & 0x7FF, pal = attr >> 13 & 3, hf = attr >> 11 & 1, vf = attr >> 12 & 1;
        for (int y = 0; y < th * 8; y++)
            for (int x = 0; x < tw * 8; x++) {
                int ux = hf ? tw * 8 - 1 - x : x, uy = vf ? th * 8 - 1 - y : y;
                int t = tile + (ux >> 3) * th + (uy >> 3);
                uint8_t b = v->s.vram[((t & 0x7FF) * 32 + (uy & 7) * 4 + (ux & 7) / 2) & 0xFFFF];
                int ix = ux & 1 ? b & 15 : b >> 4;
                int X = mirror ? 255 - (sx + x) : sx + x, Y = sy + y;
                if (!ix || X < SEAT0 || X >= UNIT || Y < B0 || Y >= Y1 || (X >= GLASS_X && Y >= GLASS_Y)) continue;
                uint32_t c = wide_rgb(v, (uint8_t)(pal * 16 + ix)) & 0xFFFFFF;
                if (c != (s[Y][X] & 0xFFFFFF)) P[Y - B0][X] = (int32_t)c;
            }
    }
}
/* the crowd frame copy k of the block shows: the cartridge's own table (src/hockey.c updatecrowdf's cd0) a few steps on */
static int copy_frame(int k)
{
    int f = (int8_t)g.Crowdframe;
    if (f <= 0 || f >= 0x13) return 0;
    unsigned d0 = g.Crowdlevel >> 1;
    if (d0 > 0x7F) d0 = 0x7F;
    f = rom_ptr(SYM_cd0)[(d0 & 0x60) + ((g.Crowdstep + 6 * (k + 1)) & 0x1E)];
    return f > 0 && f < 0x13 ? f + 0x1F : 0;
}
/* a loud crowd's camera flashes (the cartridge's frames 13h to 19h, 32h on on this rink): each one the picture shows over a block
 * of the middle goes off at the same seat of some of the side's copies. Found in the picture itself, not in the game's state or
 * the sprite table: the picture is a pass or two behind both, and a flash lasts one pass. */
static struct { int n, tw, th, pal; unsigned tile; int16_t x[32], y[32]; } fl;
static int flash_px(const mdrt_vdp *v, int x, int y)
{
    unsigned t = fl.tile + (unsigned)((x >> 3) * fl.th + (y >> 3));
    uint8_t b = v->s.vram[((t & 0x7FF) * 32 + (unsigned)((y & 7) * 4 + (x & 7) / 2)) & 0xFFFF];
    return x & 1 ? b & 15 : b >> 4;
}
/* pic: the picture's 256 columns (its line 0 the screen's) */
static void flashes_seen(const mdrt_vdp *v, const uint32_t *pic, int pitch)
{
    const uint8_t *a1 = rom_ptr(ART(CrowdFrameList) + rd32(rom_ptr(ART(CrowdFrameList)) + 4));
    fl.n = 0;
    for (int f = 0x32; f <= 0x38; f++) {
        int n = (rd16(a1 + f * 2 + 2) - rd16(a1 + f * 2)) >> 3;
        const uint8_t *a0 = a1 + rd16(a1 + f * 2);
        for (int i = 0; i < n && fl.n < 32; i++, a0 += 8) {
            int sx = (int16_t)rd16(a0), sy = (int16_t)rd16(a0 + 2), sz = a0[7], shown = 1, any = 0;
            unsigned attr = (rd16(a0 + 6) & 0xF800u) + rd16(a0 + 4) + g.crowdvrcset;
            fl.tw = (sz >> 2 & 3) + 1, fl.th = (sz & 3) + 1, fl.tile = attr & 0x7FF, fl.pal = attr >> 13 & 3;
            if (sx < 0 || sy < 0 || sx + fl.tw * 8 > 256 || sy + fl.th * 8 > Y1) continue;
            for (int y = 0; y < fl.th * 8 && shown; y++)
                for (int x = 0; x < fl.tw * 8 && shown; x++) {
                    int ix = flash_px(v, x, y);
                    if (!ix) continue;
                    any = 1;
                    shown = (pic[(long)(sy + y) * pitch + sx + x] & 0xFFFFFF) == (wide_rgb(v, (uint8_t)(fl.pal * 16 + ix)) & 0xFFFFFF);
                }
            if (shown && any) { fl.x[fl.n] = (int16_t)sx; fl.y[fl.n++] = (int16_t)sy; }
        }
    }
}
static void flashes(const mdrt_vdp *v, int right, int M, uint32_t out[Y1 - TOP][SW])
{
    for (int i = 0; i < fl.n; i++) {
        int sx = fl.x[i], sy = fl.y[i], tw = fl.tw, th = fl.th;
        int lc = sx >= 16 && sx < 80 ? sx - 16 : sx >= 96 && sx < 160 ? sx - 96 : sx >= 176 && sx < 240 ? 240 - sx - tw * 8 : -1;
        for (int k = 0; k < COPIES && lc >= 0 && lc + tw * 8 <= UNIT - SEAT0; k++) {
            if ((unsigned)(sx * 31 + sy * 17 + k * 5 + right * 7) % 3) continue;
            int c0 = SEAT0 + lc, y0 = sy - PAIR * (k & 1), s1 = (k >> 1) * UNIT + UNIT - 1 - c0;   /* (its first column: the side's s1) */
            if (s1 >= M || s1 - tw * 8 + 1 < 0 || y0 < TOP || y0 + th * 8 > Y1) continue;
            for (int y = 0; y < th * 8; y++)
                for (int x = 0; x < tw * 8; x++) {
                    int ix = flash_px(v, x, y);
                    if (ix) out[y0 + y - TOP][s1 - x] = wide_rgb(v, (uint8_t)(fl.pal * 16 + ix)) | 0xFF000000u;
                }
        }
    }
}

/* one side's stands (Y1 - TOP lines x M), column 0 beside the picture's edge. bg: the backdrop's 256 columns of lines 0 to Y1,
 * left as it is (the left side) or mirrored (the right) */
static void stack(const mdrt_vdp *v, uint32_t (*bg)[256], int left, int M, uint32_t out[Y1 - TOP][SW])
{
    static uint32_t s[Y1][256], U[Y1 - TOP][UNIT];
    static int32_t P[COPIES][Y1 - B0][UNIT];
    for (int y = 0; y < Y1; y++) for (int x = 0; x < 256; x++) s[y][x] = bg[y][left ? x : 255 - x] & 0xFFFFFF;
    unit(s, U);
    int copies = M > UNIT ? COPIES : 2;
    for (int k = 0; k < copies; k++) crowd_patch(v, s, !left, copy_frame(k), P[k]);
    memset(out, 0, sizeof(uint32_t) * (Y1 - TOP) * SW);
    for (int x = 0; x < M && x < SW; x++) {
        int n = x / UNIT, c = UNIT - 1 - x % UNIT;
        int cut = M - n * UNIT < UNIT ? UNIT - (M - n * UNIT) : 0;                  /* this unit's columns past the screen's edge */
        if (c < SEAT0) { for (int y = TOP; y < Y1; y++) out[y - TOP][x] = U[y - TOP][c]; continue; }
        for (int j = 1; j >= 0; j--)                                                /* the far rows first, the near ones over them */
            for (int y = B0; y < Y1; y++) {
                int32_t p = P[n * 2 + j][y - B0][c];
                uint32_t px = p >= 0 ? (uint32_t)p : U[y - TOP][c];
                if (empty(px) || fan_first(c, y) < cut) continue;
                out[y - PAIR * j - TOP][x] = px;
            }
    }
    flashes(v, !left, M, out);
}

int stands_frame(const mdrt_vdp *v, int M, int h, uint32_t *out, int opitch)
{
    int yo = mdrt_vdp_height(v) - 224;                    /* (square pixels: the screen drawn 8 lines lower, square.h) */
    yo /= 2;
    if (M < 32 || M > 96 || !frame_sideview() || h < ICE + yo) return 0;
    static uint8_t idx[WIDE_MAX_W];
    static uint32_t bg[240][256], side[240][2][96];
    int w = 256, vm = mdrt_vdp_width(v) == 320 ? M - 32 : M;   /* (the wide view's horizontal rink: 256 in the middle of 320, its sides there) */
    for (int y = 0; y < h && y < 240; y++) {
        wide_line(v, y, vm, WIDE_B, idx);
        for (int x = 0; x < w; x++) bg[y][x] = wide_rgb(v, idx[M + x]);
    }
    for (int y = 0; y < yo; y++) memcpy(bg[y], bg[yo], sizeof bg[y]);           /* (square pixels' lines past the cartridge's: square_render) */
    for (int y = 224 + yo; y < h && y < 240; y++) memcpy(bg[y], bg[y - 16], sizeof bg[y]);
    static uint32_t ls[Y1 - TOP][SW], rs[Y1 - TOP][SW];
    flashes_seen(v, out + (long)yo * opitch + M, opitch);
    stack(v, bg + yo, 1, M, ls);
    stack(v, bg + yo, 0, M, rs);
    static uint8_t ia[WIDE_MAX_W];
    static uint32_t a[256];
    for (int y = 0; y < h; y++) {
        int yy = y - yo;                                                            /* (the cartridge's line) */
        int past = y < yo || y >= 224 + yo;
        wide_line(v, y, vm, WIDE_A, ia);                                            /* the game's picture without its sprites */
        for (int x = 0; x < w; x++) a[x] = ia[M + x] && !past ? wide_rgb(v, ia[M + x]) : bg[y][x];   /* (the Zamboni at an edge is not carried on) */
        for (int x = 0; x < M; x++) {
            int xl = x - M, xr = w + x;                                             /* screen columns */
            uint32_t L, R;
            if (past) L = R = 0;                                                     /* (square pixels: black bars, square.h) */
            else if (M > 32 && yy >= Y1 && yy < BOARDS) { L = bg[y][POST_L + (((xl - POST_L) % PANEL) + PANEL) % PANEL]; R = bg[y][POST_R + (((xr - POST_R) % PANEL) + PANEL) % PANEL]; }   /* (plane B's
                                                                             * glass alone: plane A's boxes over it (the intermission's "Highlight from
                                                                             * game" and ticker boxes) were repeated into the sides, Abdul's "H"s 2026-12-06) */
            else if (yy >= BEAM && yy < TOP) { L = a[((xl % 8) + 8) % 8]; R = a[248 + (((xr - 248) % 8) + 8) % 8]; }
            else if (yy < TOP || (yy >= Y1 && yy < ICE)) { L = a[0]; R = a[w - 1]; }
            else if (yy >= ICE) { L = bg[y][176 + (((xl - 176) % 16) + 16) % 16]; R = bg[y][176 + (((xr - 176) % 16) + 16) % 16]; }
            else { L = ls[yy - TOP][M - 1 - x]; R = rs[yy - TOP][x]; }
            side[y][0][x] = L | 0xFF000000u;
            side[y][1][x] = R | 0xFF000000u;
        }
    }
    /* (the sprites without the cartridge's men an extension's pictures replace, and then its past the edges: the pause menu showed
     * the cartridge's skater in the sides beside the extension's, Abdul 2026-12-04) */
    const mdrt_vdp *sv = pclayers_sides_vdp() ? pclayers_sides_vdp() : pclayers_vdp() ? pclayers_vdp() : v;
    for (int y = 0; y < h; y++) {                                                   /* the sprites past the edges, on top */
        uint32_t *o = out + (long)y * opitch;
        wide_line(sv, y, vm, WIDE_S, idx);
        if (y < yo || y >= 224 + yo) memset(idx, 0, sizeof idx);
        for (int x = 0; x < M; x++) {
            o[x] = idx[x] ? wide_rgb(v, idx[x]) : side[y][0][x];
            o[w + M + x] = idx[w + M + x] ? wide_rgb(v, idx[w + M + x]) : side[y][1][x];
        }
    }
    ext_sides(0, v, out, opitch, M, w, h);                                          /* (an extension's layers past the edges: native/ext.h) */
    if (skintone_port_draws()) skintone_sides(v, out, opitch, M, mdrt_vdp_width(v) != 320 ? M : 0, w, h);   /* (the men's faces past the edges) */
    return 1;
}
