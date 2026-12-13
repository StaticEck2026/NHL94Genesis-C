/* Widescreen (wide.h): the game's frame with sides. The middle is always the game's own picture,
 * line for line; the sides are drawn here from the VDP as it stands at the frame's end:
 *
 *   the rink in the wide view (rules.view, 320 columns)   as it is: already wide
 *   the pause and Start Game screens (256, the rink seen   the stands carried on (stands.c)
 *     from the side)
 *   the title picture, the main menu, a 256 rink           black bars
 *   the blue SPORTS screens (320)                          the SPORTS backdrop carried on, tile for
 *                                                           tile (its map repeats every 20 columns a
 *                                                           row down, and 10 columns 4 rows down)
 *   the player cards (320)                                 the same backdrop, in the colours the
 *                                                           picture's own edges have on each line
 *   the Sega CD's screens (drawn by the port)             their edges carried on
 *   any other screen                                       the planes and sprites past the edges
 *
 * Sprites are drawn past the screen's edges too (the Zamboni comes in from the side). */
#include "frame.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "wide.h"
#include "whiteice.h"
#include "benchfloor.h"
#include "skintone.h"
#include "benchstaff.h"
#include "rinklines.h"
#include "btnicons.h"
#include "layers.h"
#include "logocolor.h"
#include "ext.h"
#include "game.h"
#include "view.h"
#include "rom.h"
#include "rosters.h"
#include "symbols_gen.h"
#include "stands.h"

static uint16_t vword(const mdrt_vdp *v, uint32_t a)
{
    a &= 0xFFFE;
    return (uint16_t)(v->s.vram[a] << 8 | v->s.vram[a + 1]);
}

static int tile_pixel(const mdrt_vdp *v, uint16_t e, int x, int y)
{
    if (e & 0x0800) x = 7 - x;
    if (e & 0x1000) y = 7 - y;
    uint8_t b = v->s.vram[(uint32_t)((e & 0x7FF) << 5) + (uint32_t)(y << 2) + (uint32_t)(x >> 1)];
    return (x & 1) ? (b & 0xF) : (b >> 4);
}

/* a layer's line, M pixels of side first: colour (palette << 4 | index, 0 clear), priority, and where
 * in its plane the pixel is (WIDE_AT) */
struct layer { uint8_t col[WIDE_MAX_W], pri[WIDE_MAX_W]; uint32_t at[WIDE_MAX_W]; };

static void plane_line(const mdrt_vdp *v, int line, uint32_t table, int hscroll, int plane, int width, int M, struct layer *out)
{
    static const int cells[4] = { 32, 64, 32, 128 };
    int w = cells[v->s.reg[16] & 3], h = cells[(v->s.reg[16] >> 4) & 3];
    int fine = hscroll & 15;
    for (int sx = -M; sx < width + M; sx++) {
        int vs = v->s.vsram[plane];
        if ((v->s.reg[11] & 4) && sx >= fine && sx < width) vs = v->s.vsram[(((sx - fine) >> 4) * 2 + plane) % 40];
        int py = (line + vs) & (h * 8 - 1);
        int px = (sx - hscroll) & (w * 8 - 1);
        uint16_t e = vword(v, table + (uint32_t)(((py >> 3) * w + (px >> 3)) << 1));
        int c = tile_pixel(v, e, px & 7, py & 7);
        out->col[sx + M] = (uint8_t)(c ? (((e >> 13) & 3) << 4) | c : 0);
        out->pri[sx + M] = (uint8_t)(e >> 15);
        out->at[sx + M] = WIDE_AT(plane ? WIDE_FROM_B : WIDE_FROM_A, px, py);
    }
}

/* the sprites on a line, as the VDP takes them, the line's dot budget M a side larger */
static void sprite_line(const mdrt_vdp *v, int line, int width, int M, struct layer *out)
{
    int h40 = width == 320;
    uint32_t base = h40 ? (uint32_t)(v->s.reg[5] & 0x7E) << 9 : (uint32_t)(v->s.reg[5] & 0x7F) << 9;
    int total = h40 ? 80 : 64, per_line = h40 ? 20 : 16, dots = (h40 ? 320 : 256) + 2 * M;
    memset(out->col, 0, sizeof out->col);
    int link = 0, seen = 0, shown = 0, masked = 0;
    while (seen++ < total) {
        const uint8_t *c = v->sat + link * 8;
        int y = ((c[0] << 8 | c[1]) & 0x3FF) - 128;
        int sh = (c[2] & 3) + 1, sw = ((c[2] >> 2) & 3) + 1;
        int next = c[3] & 0x7F;
        if (line >= y && line < y + sh * 8) {
            if (++shown > per_line) break;
            uint32_t s = base + (uint32_t)(link << 3);
            uint16_t e = vword(v, s + 4);
            int rawx = vword(v, s + 6) & 0x1FF, x = rawx - 128;
            if (rawx == 0 && shown > 1) masked = 1;
            int row = line - y;
            if (e & 0x1000) row = sh * 8 - 1 - row;
            for (int cx = 0; cx < sw * 8; cx++) {
                if (dots-- <= 0) break;
                int sx = x + cx;
                if (masked || sx < -M || sx >= width + M || out->col[sx + M]) continue;
                int tx = (e & 0x0800) ? sw * 8 - 1 - cx : cx;
                uint16_t t = (uint16_t)((e & 0x7FF) + (tx >> 3) * sh + (row >> 3));
                int p = tile_pixel(v, (uint16_t)(t & 0x7FF), tx & 7, row & 7);
                if (!p) continue;
                out->col[sx + M] = (uint8_t)((((e >> 13) & 3) << 4) | p);
                out->pri[sx + M] = (uint8_t)(e >> 15);
            }
            if (masked || dots <= 0) break;
        }
        if (!next || next >= total) break;
        link = next;
    }
}

/* one line, M pixels a side past the screen: colour indices (0 the backdrop) into idx, and (at, when
 * given) where each came from. what: WIDE_ALL, WIDE_B (plane B alone) or WIDE_BS (plane B and the sprites) */
static void compose(const mdrt_vdp *v, int line, int M, int what, uint8_t *idx, uint32_t *at)
{
    int width = mdrt_vdp_width(v), ow = width + 2 * M;
    if (!(v->s.reg[1] & 0x40)) { memset(idx, 0, (size_t)ow); return; }
    uint32_t ta = (uint32_t)(v->s.reg[2] & 0x38) << 10, tb = (uint32_t)(v->s.reg[4] & 7) << 13;
    uint32_t tw = width == 320 ? (uint32_t)(v->s.reg[3] & 0x3C) << 10 : (uint32_t)(v->s.reg[3] & 0x3E) << 10;
    uint32_t hs = (uint32_t)(v->s.reg[13] & 0x3F) << 10;
    int wcells = width == 320 ? 64 : 32;
    static struct layer a, b, s;
    int hl = 0;
    if ((v->s.reg[11] & 3) == 2) hl = line & ~7;
    else if ((v->s.reg[11] & 3) == 3) hl = line;
    int hsa = vword(v, hs + (uint32_t)(hl << 2)) & 0x3FF, hsb = vword(v, hs + (uint32_t)(hl << 2) + 2) & 0x3FF;
    plane_line(v, line, tb, hsb, 1, width, M, &b);
    if (what == WIDE_ALL || what == WIDE_A) {
        int wy = (v->s.reg[18] & 0x1F) * 8, w0, w1;
        if ((v->s.reg[18] & 0x80) ? line >= wy : line < wy) { w0 = 0; w1 = width; }
        else {
            int wx = (v->s.reg[17] & 0x1F) * 16;
            if (wx > width) wx = width;
            if (v->s.reg[17] & 0x80) { w0 = wx; w1 = width; } else { w0 = 0; w1 = wx; }
        }
        plane_line(v, line, ta, hsa, 0, width, M, &a);
        for (int x = w0; x < w1; x++) {
            uint16_t e = vword(v, tw + (uint32_t)(((line >> 3) * wcells + (x >> 3)) << 1));
            int c = tile_pixel(v, e, x & 7, line & 7);
            a.col[x + M] = (uint8_t)(c ? (((e >> 13) & 3) << 4) | c : 0);
            a.pri[x + M] = (uint8_t)(e >> 15);
            a.at[x + M] = WIDE_AT(WIDE_FROM_WINDOW, x, line);
        }
    } else memset(a.col, 0, sizeof a.col);
    if (what == WIDE_A) { memcpy(idx, a.col, (size_t)ow); if (at) memcpy(at, a.at, (size_t)ow * sizeof *at); return; }
    if (what == WIDE_S) { sprite_line(v, line, width, M, &s); memcpy(idx, s.col, (size_t)ow); return; }
    if (what != WIDE_B) sprite_line(v, line, width, M, &s);
    else memset(s.col, 0, sizeof s.col);
    for (int x = 0; x < ow; x++) {
        uint8_t c = 0;
        uint32_t from = 0;
        if (s.col[x] && s.pri[x]) c = s.col[x];
        else if (a.col[x] && a.pri[x]) c = a.col[x], from = a.at[x];
        else if (b.col[x] && b.pri[x]) c = b.col[x], from = b.at[x];
        else if (s.col[x]) c = s.col[x];
        else if (a.col[x]) c = a.col[x], from = a.at[x];
        else if (b.col[x]) c = b.col[x], from = b.at[x];
        idx[x] = c;
        if (at) at[x] = from;
    }
}

void wide_line(const mdrt_vdp *v, int line, int M, int what, uint8_t *idx) { compose(v, line, M, what, idx, NULL); }
/* the screen's line (no sides): where plane A (or the window) or plane B shows a high priority pixel, hi[x] = 1 (0 elsewhere), and
 * whether the line shows at all (the display on): what is in front of a low priority sprite there (an extension's layer masks) */
int wide_hi_line(const mdrt_vdp *v, int line, uint8_t *hi)
{
    int width = mdrt_vdp_width(v);
    memset(hi, 0, (size_t)width);
    if (!(v->s.reg[1] & 0x40)) return 0;
    uint32_t ta = (uint32_t)(v->s.reg[2] & 0x38) << 10, tb = (uint32_t)(v->s.reg[4] & 7) << 13;
    uint32_t tw = width == 320 ? (uint32_t)(v->s.reg[3] & 0x3C) << 10 : (uint32_t)(v->s.reg[3] & 0x3E) << 10;
    uint32_t hs = (uint32_t)(v->s.reg[13] & 0x3F) << 10;
    int wcells = width == 320 ? 64 : 32;
    static struct layer a, b;
    int hl = 0;
    if ((v->s.reg[11] & 3) == 2) hl = line & ~7;
    else if ((v->s.reg[11] & 3) == 3) hl = line;
    int hsa = vword(v, hs + (uint32_t)(hl << 2)) & 0x3FF, hsb = vword(v, hs + (uint32_t)(hl << 2) + 2) & 0x3FF;
    plane_line(v, line, tb, hsb, 1, width, 0, &b);
    plane_line(v, line, ta, hsa, 0, width, 0, &a);
    int wy = (v->s.reg[18] & 0x1F) * 8, w0, w1;
    if ((v->s.reg[18] & 0x80) ? line >= wy : line < wy) { w0 = 0; w1 = width; }
    else {
        int wx = (v->s.reg[17] & 0x1F) * 16;
        if (wx > width) wx = width;
        if (v->s.reg[17] & 0x80) { w0 = wx; w1 = width; } else { w0 = 0; w1 = wx; }
    }
    for (int x = w0; x < w1; x++) {
        uint16_t e = vword(v, tw + (uint32_t)(((line >> 3) * wcells + (x >> 3)) << 1));
        int c = tile_pixel(v, e, x & 7, line & 7);
        a.col[x] = (uint8_t)(c ? (((e >> 13) & 3) << 4) | c : 0);
        a.pri[x] = (uint8_t)(e >> 15);
    }
    for (int x = 0; x < width; x++) hi[x] = (uint8_t)((a.col[x] && a.pri[x]) || (b.col[x] && b.pri[x]));
    return 1;
}

void wide_line_at(const mdrt_vdp *v, int line, uint8_t *idx, uint32_t *at) { compose(v, line, 0, WIDE_ALL, idx, at); }
void wide_line_at_m(const mdrt_vdp *v, int line, int M, uint8_t *idx, uint32_t *at) { compose(v, line, M, WIDE_ALL, idx, at); }

uint32_t wide_rgb(const mdrt_vdp *v, uint8_t c)
{
    return pclayers_rgb(v, c ? c : v->s.reg[7] & 0x3F);   /* (white ice, through a fade: layers.c) */
}

/* ---- the SPORTS backdrop ---------------------------------------------------------------- */

/* ScoutMap's map (40 x 28): column c of row r is column c - 20 of row r + 1, and column c + 10 of
 * row r + 4. Map row mr, column c (-8 to 47) -> the same place inside the map, in its rows below
 * rmax (28, or 4 for the player cards' picture, whose first 4 rows are ScoutMap's) */
static int lattice_cell(int c, int mr, int top4, int *c2, int *r2)
{
    static signed char t[2][28][56][2];
    static int made;
    if (!made) {
        made = 1;
        for (int k = 0; k < 2; k++)
            for (int r = 0; r < 28; r++)
                for (int cc = -8; cc < 48; cc++) {
                    int best = 1 << 30, bc = -1, br = -1, rmax = k ? 4 : 28;
                    for (int a = -40; a <= 40; a++)
                        for (int b = -12; b <= 12; b++) {
                            int x = cc - 20 * a + 10 * b, y = r + a + 4 * b, d = (a < 0 ? -a : a) + (b < 0 ? -b : b);
                            if (x >= 0 && x < 40 && y >= 0 && y < rmax && d < best) { best = d; bc = x; br = y; }
                        }
                    t[k][r][cc + 8][0] = (signed char)bc;
                    t[k][r][cc + 8][1] = (signed char)br;
                }
    }
    if (c < -8 || c >= 48 || mr < 0 || mr >= 28) return 0;
    *c2 = t[top4][mr][c + 8][0];
    *r2 = t[top4][mr][c + 8][1];
    return *c2 >= 0;
}

static uint32_t map_of(uint32_t img) { return img + rd32(rom_ptr(img + 4)); }
static uint16_t map_entry(uint32_t map, int c, int r) { return rd16(rom_ptr(map + 4 + 2 * (uint32_t)(r * rd16(rom_ptr(map)) + c))); }

/* a full-width picture of map's on plane row pr, still on screen there (its first or last column) */
static const struct view_row *backdrop_row(const mdrt_vdp *v, int pr)
{
    const struct view_row *r = &view_rows[pr & 31];
    if (!r->map || (r->colshift != 6 && r->colshift != 7)) return NULL;   /* (64 or 128 columns: the playoff tree's plane B is 128) */
    if (r->colshift == 7) {                                /* (then only unscrolled across: its column 0 at the screen's left edge) */
        uint32_t hs = (uint32_t)(v->s.reg[13] & 0x3F) << 10, tb = (uint32_t)(v->s.reg[4] & 7) << 13;
        if ((v->s.reg[11] & 3) || r->vram != tb || (vword(v, hs + 2) & 0x3FF)) return NULL;
    }
    for (int c = 0; c < 40; c += 39) {
        uint16_t want = (uint16_t)((map_entry(r->map, c, r->maprow) + r->start) ^ r->attr);
        if (vword(v, (uint32_t)r->vram + (uint32_t)((pr << r->colshift) + c) * 2) == want) return r;
    }
    return NULL;
}

/* the backdrop's colour index at screen x of plane row pr (pixel row py), x past the edges */
static uint32_t map_of(uint32_t img);
static uint8_t lattice_pixel(const mdrt_vdp *v, const struct view_row *r, int x, int py)
{
    int c2, r2;
    if (!lattice_cell(x >> 3, r->maprow, 0, &c2, &r2)) return 0;
    uint16_t e = (uint16_t)((map_entry(map_of(ART(ScoutMap)), c2, r2) + r->start) ^ r->attr);
    int p = tile_pixel(v, e, x & 7, py & 7);
    return (uint8_t)(p ? (((e >> 13) & 3) << 4) | p : 0);
}

/* is plane row pr's backdrop the SPORTS one (ScoutMap or the player cards' picture)? */
static int sports_row(const struct view_row *r)
{
    return r && (r->map == map_of(ART(ScoutMap)) || r->map == map_of(ART(PlayerCardsScreenPic)));
}

/* which plane the backdrop is on, for its vertical scroll: 0 A, 1 B, 2 the window (no scroll) */
static int backdrop_plane(const mdrt_vdp *v, const struct view_row *r)
{
    uint32_t ta = (uint32_t)(v->s.reg[2] & 0x38) << 10, tb = (uint32_t)(v->s.reg[4] & 7) << 13;
    return r->vram == ta ? 0 : r->vram == tb ? 1 : 2;
}

/* the sides of a SPORTS screen's line y: the backdrop's tiles; on the player cards, in the colours
 * the picture's own 16 columns at each edge have on that line (its lighter header band, the
 * band's lines) */
/* ScoutMap's tiles, unpacked from the cartridge (the player cards have their own picture's tiles in
 * VRAM): decompress94.asm's byte code into a buffer instead of VRAM */
static uint8_t scout_tiles[0x800 * 32];
static int scout_n;
static void unpack_scout(void)
{
    if (scout_n) return;
    uint32_t t = ART(ScoutMap) + 8;
    uint16_t n = rd16(rom_ptr(t));
    const uint8_t *s = rom_ptr(t + 2);
    long pos = 0, cap = (long)(n & 0x7FFF) * 32;
    if (cap > (long)sizeof scout_tiles) cap = sizeof scout_tiles;
    if (!(n & 0x8000)) { memcpy(scout_tiles, s, (size_t)cap); scout_n = n & 0x7FFF; return; }
#define PUT(b) do { if (pos < cap) scout_tiles[pos] = (uint8_t)(b); pos++; } while (0)
#define AT(i) ((i) >= 0 && (i) < cap ? scout_tiles[i] : 0)
    for (int guard = 0; guard < 1 << 20 && pos < cap; guard++) {
        uint8_t op = *s++, hi = op >> 4;
        int count = 0, dist = 0, rev = 0;
        if (hi <= 1) { for (int k = (op & 0x1F) + 1; k; k--) PUT(*s++); continue; }
        if (hi == 2) { for (int k = (op & 0xF) + 1; k; k--) PUT(0); continue; }
        if (hi == 3) { int k = (op & 0xF) + 3; uint8_t b = *s++; for (; k; k--) PUT(b); continue; }
        if (hi <= 7) { count = (op & 7) + 1; dist = ((op >> 3) & 7) + 1; }
        else if (hi == 8) { count = (op & 0xF) + 2; dist = *s++; }
        else if (hi == 9 || hi == 0xF) { count = (((op << 1) | (s[0] >> 7)) & 0x1F) + 2; dist = (*s++ & 0x7F) + 1; rev = hi == 0xF; }
        else if (hi == 0xA) { uint16_t w = (uint16_t)(op << 8 | s[0]); count = ((w >> 6) & 0x3F) + 2; dist = (*s++ & 0x3F) + 1; }
        else if (hi == 0xB) { uint16_t w = (uint16_t)(op << 8 | s[0]); count = ((w >> 5) & 0x7F) + 2; dist = (*s++ & 0x1F) + 1; }
        else if (hi <= 0xD) { count = (op & 3) + 1; dist = ((op >> 2) & 7) + 1; rev = 1; }
        else { count = (op & 0xF) + 2; dist = *s++; rev = 1; if (!dist) break; }
        long from = pos - dist;
        for (int k = 0; k <= count; k++) { PUT(AT(from)); from += rev ? -1 : 1; }
    }
#undef PUT
#undef AT
    scout_n = (int)(cap / 32);
}

/* the backdrop's colour index at x, line py of plane row pr, from ScoutMap's own tiles */
static uint8_t scout_pixel(const struct view_row *r, int x, int py)
{
    int c2, r2;
    unpack_scout();
    if (!lattice_cell(x >> 3, r->maprow, 0, &c2, &r2)) return 0;
    uint16_t e = map_entry(map_of(ART(ScoutMap)), c2, r2);
    int tx = x & 7, ty = py & 7;
    if (e & 0x0800) tx = 7 - tx;
    if (e & 0x1000) ty = 7 - ty;
    int t = e & 0x7FF;
    if (t >= scout_n) return 0;
    uint8_t b = scout_tiles[t * 32 + ty * 4 + (tx >> 1)];
    int p = (tx & 1) ? (b & 0xF) : (b >> 4);
    return (uint8_t)(p ? (((e >> 13) & 3) << 4) | p : 0);
}

static int sports_line(const mdrt_vdp *v, int y, int M, const uint32_t *mid, int w, uint32_t *o, const uint32_t *pic, int pitch, int h)
{
    int pl = -1;
    const struct view_row *r = NULL;
    for (int k = 0; k < 3 && !r; k++) {
        int vs = k < 2 ? v->s.vsram[k] : 0, pr = ((y + vs) >> 3) & 31;
        const struct view_row *t = backdrop_row(v, pr);
        if (t && backdrop_plane(v, t) == k) { r = t; pl = k; }
    }
    if (!sports_row(r)) return 0;
    int py = (y + (pl < 2 ? v->s.vsram[pl] : 0)) & 255;
    int cards = r->map == map_of(ART(PlayerCardsScreenPic));
    uint32_t lat[WIDE_MAX_W];
    for (int x = -M; x < w + M; x++)
        if (!cards) lat[x + M] = wide_rgb(v, lattice_pixel(v, r, x, py));
        else if (x < 16 || x >= w - 16) lat[x + M] = wide_rgb(v, scout_pixel(r, x, py));
    if (!cards) {
        for (int x = 0; x < M; x++) { o[x] = lat[x]; o[w + M + x] = lat[w + M + x]; }
        if (g.VBint == SYM_VBlank_Playoff) {              /* the playoff tree: plane A's on past the edges (the tree's sides, its own */
            static uint8_t ai[WIDE_MAX_W];                /* 128 columns scrolled: what of it is there; Abdul 2026-11-30) */
            wide_line(v, y, M, WIDE_A, ai);
            for (int x = 0; x < M; x++) {
                if (ai[x]) o[x] = wide_rgb(v, ai[x]);
                if (ai[w + M + x]) o[w + M + x] = wide_rgb(v, ai[w + M + x]);
            }
        }
        return 1;
    }
    /* the player cards: below its header plain; in the header (lines 0-59, the lighter band and its
     * lines) the colours the picture's own 8 columns at each edge have, against the backdrop's,
     * over the 12 lines either side */
    if (y >= 60) {
        for (int x = 0; x < M; x++) { o[x] = lat[x]; o[w + M + x] = lat[w + M + x]; }
        return 1;
    }
    static const int edge[16] = { 0, 1, 2, 3, 4, 5, 6, 7, 312, 313, 314, 315, 316, 317, 318, 319 };
    int same = 0, solid = 1;
    for (int k = 0; k < 16; k++) {
        uint32_t f = mid[edge[k]];
        if (f == wide_rgb(v, scout_pixel(r, edge[k], py))) same++;
        if (f != mid[0]) solid = 0;
    }
    if (solid) { for (int x = 0; x < M; x++) o[x] = o[w + M + x] = mid[0]; return 1; }
    if (same * 10 >= 16 * 6) { for (int x = 0; x < M; x++) { o[x] = lat[x]; o[w + M + x] = lat[w + M + x]; } return 1; }
    uint32_t from[32], to[32];
    int cnt[32], n = 0;
    for (int yy = y - 12; yy <= y + 12; yy++) {
        if (yy < 0 || yy >= 60 || yy >= h) continue;
        const struct view_row *q = backdrop_row(v, yy >> 3);
        if (!q) continue;
        for (int k = 0; k < 16; k++) {
            uint32_t a = wide_rgb(v, scout_pixel(q, edge[k], yy)), b = pic[(long)yy * pitch + edge[k]];
            int i2 = 0;
            while (i2 < n && !(from[i2] == a && to[i2] == b)) i2++;
            if (i2 == n) { if (n == 32) continue; from[n] = a; to[n] = b; cnt[n++] = 0; }
            cnt[i2]++;
        }
    }
    for (int x = 0; x < 2 * M; x++) {
        int ox = x < M ? x : w + x;
        uint32_t a = lat[ox], c = a;
        int best = 0;
        for (int i2 = 0; i2 < n; i2++) if (from[i2] == a && cnt[i2] > best) { best = cnt[i2]; c = to[i2]; }
        o[ox] = c;
    }
    return 1;
}

/* ---- the frame ---------------------------------------------------------------------------- */

/* the wide view's horizontal rink (the penalty screen; SetHor): 256 in the middle of a 320 line, nothing beside it */
int wide_hor_frame(int w) { return frame_wide_hor(w); }

int wide_rink_frame(int w) { return frame_wide_rink(w); }

/* the main menu (the game setup screen): bars */
static int bars_screen(const mdrt_vdp *v)
{
    for (int pr = 0; pr < 28; pr++) {
        const struct view_row *r = backdrop_row(v, pr);
        if (r && r->map == map_of(ART(GameSetUpMap))) return 1;
    }
    return 0;
}

/* ---- the instant replay's icon and banner on the 16:9 screen ------------------------------------------
 * The instant replay stays in the cartridge's 32 columns, the 16:9 sides drawn round them (wide_frame), and its icon and its banner
 * (Options, Reverse Angle, Start = return to game) are on the window plane, which covers its whole screen and cannot scroll. So on a
 * 16:9 screen they stood 32 pixels further from the screen's left edge than on the 4:3 one. Here, in the picture only, each of them
 * (a run of the window plane's cells) nearer one side than the other is taken off the window plane (wide_windows: the 256 drawn again
 * without it) and drawn 32 pixels out to that side, into the sides (wide_frame), so it keeps its 4:3 gap (Abdul 2026-12-03) */
static mdrt_vdp W;                                        /* (the VDP with the windows taken off or moved: wide_windows) */
static struct { int on; uint16_t e[28][32]; int8_t dir[28][32]; } RW;   /* (the replay's moved cells: their map words, the way they go) */
static int rw_screen(const mdrt_vdp *v)
{
    return mdrt_vdp_height(v) == 224 && frame_replay_sides(mdrt_vdp_width(v))
        && (v->s.reg[1] & 0x40) && !(v->s.reg[18] & 0x80) && (v->s.reg[18] & 0x1F) >= 28;   /* (the window plane over the whole screen) */
}
static const mdrt_vdp *rw_windows(const mdrt_vdp *v, int *from, int *to)
{
    uint32_t tw = (uint32_t)(v->s.reg[3] & 0x3E) << 10;
    static uint8_t occ[28][32];
    static int8_t lab[28][32];
    static int stack[28 * 32];
    for (int r = 0; r < 28; r++)
        for (int x = 0; x < 32; x++) {
            uint16_t e = vword(v, tw + (uint32_t)((r * 32 + x) << 1));
            const uint8_t *t = v->s.vram + ((uint32_t)(e & 0x7FF) << 5);
            occ[r][x] = 0;
            lab[r][x] = -1;
            for (int k = 0; k < 32 && !occ[r][x]; k++) occ[r][x] = t[k] != 0;
        }
    int dirs[64], n = 0, moved = 0;
    for (int r = 0; r < 28; r++)
        for (int x = 0; x < 32; x++) {
            if (!occ[r][x] || lab[r][x] >= 0 || n >= 64) continue;
            int x0 = x, x1 = x, sp = 0;
            stack[sp++] = r * 32 + x;
            lab[r][x] = (int8_t)n;
            while (sp) {
                int c = stack[--sp], cr = c / 32, cx = c % 32;
                if (cx < x0) x0 = cx;
                if (cx > x1) x1 = cx;
                static const int d[4][2] = { { 1, 0 }, { -1, 0 }, { 0, 1 }, { 0, -1 } };
                for (int k = 0; k < 4; k++) {
                    int nr = cr + d[k][1], nx = cx + d[k][0];
                    if (nr < 0 || nr >= 28 || nx < 0 || nx >= 32 || !occ[nr][nx] || lab[nr][nx] >= 0) continue;
                    lab[nr][nx] = (int8_t)n;
                    stack[sp++] = nr * 32 + nx;
                }
            }
            int left = x0, right = 31 - x1;
            dirs[n] = left + 2 < right ? -1 : right + 2 < left ? 1 : 0;
            if (dirs[n]) moved = 1;
            n++;
        }
    if (!moved) return v;
    W = *v;
    RW.on = 1;
    btnicons_rw_find(v);                                  /* (Button icons: its targets where the game put them) */
    for (int r = 0; r < 28; r++)
        for (int x = 0; x < 32; x++) {
            RW.e[r][x] = 0;
            RW.dir[r][x] = 0;
            if (lab[r][x] < 0 || !dirs[lab[r][x]]) continue;
            uint32_t a = tw + (uint32_t)((r * 32 + x) << 1);
            RW.e[r][x] = vword(v, a);
            RW.dir[r][x] = (int8_t)dirs[lab[r][x]];
            W.s.vram[a & 0xFFFF] = 0x07; W.s.vram[(a + 1) & 0xFFFF] = 0xFF;   /* (the blank the replay fills its window plane with) */
            if (r * 8 < *from) *from = r * 8;
            if (r * 8 + 8 > *to) *to = r * 8 + 8;
        }
    return &W;
}
/* draw the moved cells, 32 pixels out: out is the 16:9 picture, M its sides */
static uint8_t rw_mask[240][WIDE_MAX_W];                 /* (the pixels rw_draw drew this frame: wide_moved_at) */
int wide_moved_at(int x, int y) { return y >= 0 && y < 240 && x >= 0 && x < WIDE_MAX_W && rw_mask[y][x]; }
static void rw_draw(const mdrt_vdp *v, uint32_t *out, int opitch, int M, int w, int h)
{
    memset(rw_mask, 0, sizeof rw_mask);
    for (int y = 0; y < h && y < 224; y++)
        for (int x = 0; x < 32; x++) {
            uint16_t e = RW.e[y >> 3][x];
            if (!RW.dir[y >> 3][x]) continue;
            for (int px = 0; px < 8; px++) {
                int c = tile_pixel(v, e, px, y & 7), ox = M + x * 8 + px + 32 * RW.dir[y >> 3][x];
                uint32_t rgb;
                int b = btnicons_rw_px(y >> 3, x, px, y & 7, &rgb);   /* (Button icons: a PlayStation's or an Xbox's) */
                if (b == 1) continue;
                if (b == 2 && ox >= 0 && ox < w + 2 * M) { out[(long)y * opitch + ox] = rgb; rw_mask[y][ox] = 1; continue; }
                if (c && ox >= 0 && ox < w + 2 * M) out[(long)y * opitch + ox] = wide_rgb(v, (uint8_t)((((e >> 13) & 3) << 4) | c)), rw_mask[y][ox] = 1;
            }
        }
}

static int sq_target;                                     /* (wide_frame_to: the width a square pixels frame is drawn at) */
int wide_frame_to(const mdrt_vdp *v, const uint32_t *pic, int w, int h, int pitch, uint32_t *out, int opitch, int target)
{
    sq_target = target;
    int r = wide_frame(v, pic, w, h, pitch, out, opitch, 0);
    sq_target = 0;
    return r;
}

int wide_frame(const mdrt_vdp *v, const uint32_t *pic, int w, int h, int pitch, uint32_t *out, int opitch, int sega_cd)
{
    int kind = frame_sides(w, sega_cd);                   /* (what goes beside this screen: frame.h) */
    if (sq_target && kind == FRAME_SIDES_NONE) kind = FRAME_SIDES_REPLAY;   /* (square pixels' 426 rink: its sides as the replay's) */
    int M = kind == FRAME_SIDES_NONE ? 0 : w == 256 ? 32 : 40;
    if (sq_target) M = (sq_target - w) / 2;
    if (kind == FRAME_SIDES_HOR) {                        /* its sides as the pause screen's (stands.c), in the 320 (square pixels: wider) */
        int S = sq_target ? (sq_target - 256) / 2 : 32;
        for (int y = 0; y < h; y++) memcpy(out + (long)y * opitch + S - 32, pic + (long)y * pitch, (size_t)w * 4);
        stands_frame(v, S, h, out, opitch);
        return 256 + 2 * S;
    }
    int ow = w + 2 * M;
    for (int y = 0; y < h; y++) memcpy(out + (long)y * opitch + M, pic + (long)y * pitch, (size_t)w * 4);
    if (M <= 0) return w;
    if (kind == FRAME_SIDES_SEGACD) {                     /* its edges' two columns on to the screen's edges, when */
        int plain = 1;                                    /* both are one colour top to bottom (the EA SPORTS white): */
        for (int y = 0; y < h && plain; y++) {            /* else bars (the licence page's goalie at its edge) */
            const uint32_t *p = pic + (long)y * pitch;
            plain = p[0] == pic[0] && p[1] == pic[0] && p[w - 1] == pic[w - 1] && p[w - 2] == pic[w - 1];
        }
        for (int y = 0; y < h; y++) {
            uint32_t *o = out + (long)y * opitch;
            const uint32_t *p = pic + (long)y * pitch;
            for (int x = 0; x < M; x++) { o[x] = plain ? p[0] : 0xFF000000u; o[w + M + x] = plain ? p[w - 1] : 0xFF000000u; }
        }
        return ow;
    }
    int replay = kind == FRAME_SIDES_REPLAY;
    int bars = kind == FRAME_SIDES_BARS || (kind == FRAME_SIDES_SCREEN && bars_screen(v));
    if (bars) {
        for (int y = 0; y < h; y++)
            for (int x = 0; x < M; x++) out[(long)y * opitch + x] = out[(long)y * opitch + w + M + x] = 0xFF000000u;
        return ow;
    }
    if (kind == FRAME_SIDES_SIDEVIEW && stands_frame(v, M, h, out, opitch)) return ow;
    static uint8_t idx[WIDE_MAX_W];
    for (int y = 0; y < h; y++) {
        uint32_t *o = out + (long)y * opitch;
        if (w == 320 && sports_line(v, y, M, pic + (long)y * pitch, w, o, pic, pitch, h)) continue;
        wide_line(replay && pclayers_sides_vdp() ? pclayers_sides_vdp() : replay && pclayers_vdp() ? pclayers_vdp() : v, y, M, replay ? WIDE_BS : WIDE_ALL, idx);   /* (the instant replay's rink: plane A holds its icons;
                                                                 * without the cartridge sprites an extension's pictures replace: it draws those) */
        for (int x = 0; x < M; x++) { o[x] = wide_rgb(v, idx[x]); o[w + M + x] = wide_rgb(v, idx[w + M + x]); }
    }
    whiteice_sides(v, out, ow, h, opitch, M);                /* (white ice's starbursts in the sides as in the middle) */
    if (replay) logocolor_sides(v, out, opitch, M, w, h);   /* (the full-colour centre ice and its red line past the edges: logocolor.c) */
    if (replay) {                                            /* (the rink's lines past the edges, before an extension's layers, as in the
                                                              *  middle: its ice effects and shadows go over the lines) */
        rinklines_cols(v, out + M, opitch, -M, 0, h, 0, pclayers_rgb, pclayers_faded);
        rinklines_cols(v, out + M, opitch, w, w + M, h, 0, pclayers_rgb, pclayers_faded);
    }
    if (replay) ext_sides(1, v, out, opitch, M, w, h);     /* (an extension's layers past the edges: native/ext.h) */
    if (replay && skintone_port_draws()) skintone_sides(v, out, opitch, M, M, w, h);   /* (the men's faces past the edges: skintone.c) */
    if (replay) {                                            /* (the benches' and boxes' floors past the edges too, over an extension's men:
                                                              *  the reverse angle's as well, benchfloor.c turns its rectangles) */
        benchfloor_cols(v, out + M, opitch, -M, 0, h, 0, pclayers_rgb, pclayers_faded);
        benchfloor_cols(v, out + M, opitch, w, w + M, h, 0, pclayers_rgb, pclayers_faded);
        benchstaff_cols(v, out + M, opitch, -M, 0, h, 0, pclayers_rgb, pclayers_faded);   /* (the coach behind the bench: benchstaff.c) */
        benchstaff_cols(v, out + M, opitch, w, w + M, h, 0, pclayers_rgb, pclayers_faded);
    }
    if (replay && RW.on && v == &W) rw_draw(v, out, opitch, M, w, h);
    else memset(rw_mask, 0, sizeof rw_mask);   /* (its icon and banner at their 4:3 gaps, over all) */
    return ow;
}

/* ---- the overlay windows on the 16:9 rink ------------------------------------------------------------
 * The wide view places plane A's overlays for 256 and shifts them VIEW_SHIFT to the middle of the 320, so a window drawn
 * near a side of the 4:3 picture (the face off window, the referee's window and its call under it, the goal box, the
 * injury box, the line change box at the top) stands 32 pixels further from that side. The clock and score boxes keep
 * their gaps in the game itself (view_box_col); these move here, in the picture only: each window (a run of plane A's
 * cells above the boxes' rows, joined side by side or one above the other) nearer one side of the 256 than the other
 * moves 32 pixels out to that side, so it keeps the gap it has on the 4:3 screen. One about as far from both stays in
 * the middle. The high priority sprites wholly inside a moved window (the face off window's two men and the referee)
 * move with it. Nothing of the game changes: a 4:3 screen of the same game (wide_crop) shows the windows where the
 * cartridge has them, and every machine plays the same frames. */
#define WW_ROWS VIEW_BOX_ROW
#define WW_COLS 32
#define WW_NEAR 2                                         /* (a window this much nearer one side than the other stays put) */
struct ww_win { int x0, x1, y0, y1, dir; };
static int ww_scan(const mdrt_vdp *v, struct ww_win *wins, int max, int8_t lab[WW_ROWS][WW_COLS], int pc_of[WW_ROWS][WW_COLS], uint32_t *tbl)
{
    if (mdrt_vdp_width(v) != 320 || !wide_rink_frame(320) || !view_shift() || !(v->s.reg[1] & 0x40)) return 0;
    if ((v->s.reg[11] & 3) != 2 || (v->s.reg[11] & 4) || (v->s.reg[17] & 0x1F) || (v->s.reg[18] & 0x1F)) return 0;   /* (the wide view's: a scroll by 8 lines, no window plane) */
    static const int cells[4] = { 32, 64, 32, 128 };
    int pw = cells[v->s.reg[16] & 3], ph = cells[(v->s.reg[16] >> 4) & 3];
    int vs = v->s.vsram[0] & 0x3FF;
    if (vs & 7) return 0;
    uint32_t ta = (uint32_t)(v->s.reg[2] & 0x38) << 10, hs = (uint32_t)(v->s.reg[13] & 0x3F) << 10;
    *tbl = ta;
    static uint8_t occ[WW_ROWS][WW_COLS];
    for (int r = 0; r < WW_ROWS; r++) {
        int sh = vword(v, hs + (uint32_t)(r * 8 * 4)) & 0x3FF;
        for (int x = 0; x < WW_COLS; x++) {
            lab[r][x] = -1;
            occ[r][x] = 0;
            if (sh & 7) continue;
            int pc = (x + 4 - sh / 8) & (pw - 1), pr = (r + vs / 8) & (ph - 1);
            pc_of[r][x] = pr * pw + pc;
            uint16_t e = vword(v, ta + (uint32_t)(pc_of[r][x] << 1));
            const uint8_t *t = v->s.vram + ((uint32_t)(e & 0x7FF) << 5);
            for (int k = 0; k < 32 && !occ[r][x]; k++) occ[r][x] = t[k] != 0;
        }
    }
    int n = 0;
    static int stack[WW_ROWS * WW_COLS];
    for (int r = 0; r < WW_ROWS; r++)
        for (int x = 0; x < WW_COLS; x++) {
            if (!occ[r][x] || lab[r][x] >= 0) continue;
            if (n >= max) return n;
            struct ww_win *w = &wins[n];
            *w = (struct ww_win){ x, x, r, r, 0 };
            int sp = 0;
            stack[sp++] = r * WW_COLS + x;
            lab[r][x] = (int8_t)n;
            while (sp) {
                int c = stack[--sp], cr = c / WW_COLS, cx = c % WW_COLS;
                if (cx < w->x0) w->x0 = cx;
                if (cx > w->x1) w->x1 = cx;
                if (cr < w->y0) w->y0 = cr;
                if (cr > w->y1) w->y1 = cr;
                static const int d[4][2] = { { 1, 0 }, { -1, 0 }, { 0, 1 }, { 0, -1 } };
                for (int k = 0; k < 4; k++) {
                    int nr = cr + d[k][1], nx = cx + d[k][0];
                    if (nr < 0 || nr >= WW_ROWS || nx < 0 || nx >= WW_COLS || !occ[nr][nx] || lab[nr][nx] >= 0) continue;
                    lab[nr][nx] = (int8_t)n;
                    stack[sp++] = nr * WW_COLS + nx;
                }
            }
            int left = w->x0, right = WW_COLS - 1 - w->x1;
            w->dir = left + WW_NEAR < right ? -1 : right + WW_NEAR < left ? 1 : 0;
            n++;
        }
    return n;
}

const mdrt_vdp *wide_windows(const mdrt_vdp *v, int *from, int *to)
{
    static struct ww_win wins[64];
    static int8_t lab[WW_ROWS][WW_COLS];
    static int pc_of[WW_ROWS][WW_COLS];
    uint32_t ta = 0;
    *from = 240; *to = 0;
    RW.on = 0;
    if (rw_screen(v)) return rw_windows(v, from, to);     /* (the instant replay's icon and banner) */
    int n = ww_scan(v, wins, 64, lab, pc_of, &ta), moved = 0;
    for (int i = 0; i < n; i++) {
        if (!wins[i].dir) continue;
        if (!moved) W = *v;
        moved = 1;
        if (wins[i].y0 * 8 < *from) *from = wins[i].y0 * 8;
        if (wins[i].y1 * 8 + 8 > *to) *to = wins[i].y1 * 8 + 8;
    }
    if (getenv("WIDE_WIN_LOG"))
        for (int i = 0; i < n; i++) fprintf(stderr, "window %d: cols %d-%d rows %d-%d -> %d\n", i, wins[i].x0, wins[i].x1, wins[i].y0, wins[i].y1, wins[i].dir);
    if (!moved) return v;
    static const int cells[4] = { 32, 64, 32, 128 };
    int pw = cells[v->s.reg[16] & 3];
    for (int r = 0; r < WW_ROWS; r++)                    /* (all of a moved window's cells out first: one may land where another was) */
        for (int x = 0; x < WW_COLS; x++)
            if (lab[r][x] >= 0 && wins[lab[r][x]].dir) {
                uint32_t a = ta + (uint32_t)(pc_of[r][x] << 1);
                W.s.vram[a & 0xFFFF] = 0x07; W.s.vram[(a + 1) & 0xFFFF] = 0xFF;   /* (the blank the game's eraser writes) */
            }
    for (int r = 0; r < WW_ROWS; r++)
        for (int x = 0; x < WW_COLS; x++)
            if (lab[r][x] >= 0 && wins[lab[r][x]].dir) {
                int dir = wins[lab[r][x]].dir, pc = pc_of[r][x] % pw, row = pc_of[r][x] - pc;
                uint32_t a = ta + (uint32_t)(pc_of[r][x] << 1), b = ta + (uint32_t)((row + ((pc + 4 * dir) & (pw - 1))) << 1);
                W.s.vram[b & 0xFFFF] = v->s.vram[a & 0xFFFF];
                W.s.vram[(b + 1) & 0xFFFF] = v->s.vram[(a + 1) & 0xFFFF];
            }
    uint32_t sat = (uint32_t)(v->s.reg[5] & 0x7E) << 9;
    for (int e = 0, k = 0; k < 80; k++) {                 /* (the sprites, as the VDP walks them) */
        const uint8_t *c = v->sat + e * 8;
        uint32_t s = sat + (uint32_t)e * 8;
        int y = ((c[0] << 8 | c[1]) & 0x3FF) - 128, sh = ((c[2] & 3) + 1) * 8, sw = (((c[2] >> 2) & 3) + 1) * 8;
        int rawx = vword(v, s + 6) & 0x1FF, x = rawx - 128;
        if (v->s.vram[(s + 4) & 0xFFFF] & 0x80)
            for (int i = 0; i < n; i++) {
                const struct ww_win *w = &wins[i];
                if (!w->dir || x < (w->x0 + 4) * 8 || x + sw > (w->x1 + 5) * 8 || y < w->y0 * 8 || y + sh > (w->y1 + 1) * 8) continue;
                int nx = (rawx + 32 * w->dir) & 0x1FF;
                W.s.vram[(s + 6) & 0xFFFF] = (uint8_t)(nx >> 8);
                W.s.vram[(s + 7) & 0xFFFF] = (uint8_t)nx;
                if (y < *from) *from = y;
                if (y + sh > *to) *to = y + sh;
                break;
            }
        e = c[3] & 0x7F;
        if (!e || e >= 80) break;
    }
    if (*from < 0) *from = 0;
    if (*to > mdrt_vdp_height(v)) *to = mdrt_vdp_height(v);
    return &W;
}

/* ---- the wide rink on a 4:3 screen (a session's, drawn wide for a 16:9 player) -------------------------
 * The middle 256 of the 320. The wide picture leaves the game's camera the cartridge's, so the 256 shown is the
 * cartridge's own view: Hpos, which is never more than $3C - VIEW_HPOS from the picture's camera (view_cam).
 * Plane A (the overlays and the boxes, which the wide view places for 256 and shifts) is put back where the
 * cartridge has it: 32 in, and the boxes' rows from the screen's edges. Only the picture: every machine plays
 * the same game */
int wide_crop(const mdrt_vdp *v, const uint32_t *pic, int h, int pitch, uint32_t *out, int opitch)
{
    if (wide_hor_frame(320)) {                            /* the horizontal rink: the 256 in the middle as it is */
        for (int y = 0; y < h; y++) memcpy(out + (long)y * opitch, pic + (long)y * pitch + 32, 256 * 4);
        return 256;
    }
    int hp = view_cam();                                  /* (the wide picture's middle) */
    int x0 = 32 + (int16_t)g.Hpos - hp, boxes = view_boxes();
    static uint8_t idx[WIDE_MAX_W], am[WIDE_MAX_W];
    const uint8_t *spr = pclayers_sprites();
    const mdrt_vdp *rv = spr && pclayers_vdp() ? pclayers_vdp() : v;   /* (without the cartridge sprites an extension's replaced) */
    for (int y = 0; y < h; y++) {
        const uint32_t *p = pic + (long)y * pitch;
        uint32_t *o = out + (long)y * opitch;
        wide_line(rv, y, 0, WIDE_BS, idx);                 /* the rink: plane B and the sprites */
        wide_line(v, y, 0, WIDE_A, am);                   /* plane A (and the window): the overlays */
        int boxrow = boxes && y >= VIEW_BOX_ROW * 8;
        for (int x = 0; x < 256; x++) {
            int ax = boxrow ? (x < 128 ? x : x + 64) : x + 32;
            o[x] = am[ax] ? p[ax]                                  /* (an overlay with what is drawn over it: the faceoff box's players) */
                 : !am[x0 + x] ? p[x0 + x]                          /* (the rink as the 16:9 picture has it, every layer of ours on it: the
                                                                          * full-colour centre ice, the ice effects, the shadows, the PC's
                                                                          * skaters; a 4:3 machine in a mixed session shows the sprites it
                                                                          * chose, Abdul 2026-12-02) */
                 : wide_rgb(rv, idx[x0 + x]);                       /* (under an overlay of the 16:9 picture's: the rink drawn again, the
                                                                          * cartridge's sprites the PC's did not replace) */
        }
    }
    return 256;
}
