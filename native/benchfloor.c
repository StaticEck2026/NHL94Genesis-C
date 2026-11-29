/* Bench and box floors option. The cartridge leaves the floors of its benches, its penalty boxes and the timekeeper's
 * stall clear (colour 0, the backdrop: the ice's pale cyan, white with White ice), and paints the seats' ends in the teams'
 * skin tone (204, 136, 68) with a rust edge (170, 68, 0). NHL 95 PC's are grey: the benches' floors mid grey (97, 97, 97)
 * with a darker band (65, 65, 65) along the rink's side, the boxes' dark (65, 65, 65); the gap between the benches and the way out
 * behind the gate are drawn dark too, so the two benches stand apart. PC draws them in the cartridge's own
 * nearest greys (its rink colours 6 and 7: 102 and 68).
 *
 * Done on the finished picture, as White ice is, so nothing in the game changes: frame hashes, saved states, replays and
 * online play are the same with it on or off. A pixel is changed only where the picture shows the rink's plane B there
 * (the plane's pixel is the floor's or the seat's colour, plane A is clear and no sprite covers it), inside the benches'
 * and boxes' rectangles of the rink (plane x as the map has it, rows from the red line). Only in the normal view (the
 * reverse angle's rink is another map) while a game's rink is up. */
#include "benchfloor.h"
#include "../src/game.h"
#include <mdrt/vdp.h>

static volatile int on;

void benchfloor_set(int v) { on = v != 0; }
int benchfloor_on(void) { return on; }

#define GREY 0xFF666666u                   /* (102, 102, 102): the rink's colour 6, PC's bench floor (97) */
#define DARK 0xFF444444u                   /* (68, 68, 68): colour 7, PC's darker band and box floor (65) */
#define DEEP 0xFF222222u                   /* (34, 34, 34): the bench seat's edge */

enum { FLOOR, BAND, BOX, GAP };
static const struct { int16_t x0, x1, r0, r1; uint8_t kind; } area[] = {   /* plane x [x0, x1), rows [r0, r1] (the red line row 0, down +) */
    { 42, 48, -126, -34, BAND }, { 42, 48, 10, 103, BAND },              /* the benches' side by the boards (first: it wins) */
    { 30, 48, -128, 120, FLOOR },                                        /* the two benches */
    { 16, 48, -33, -12, GAP },                                           /* the gap between them (darker: the benches stand out) */
    { 16, 31, -12, 28, GAP },                                            /* the way out behind the gate */
    { 336, 352, -64, -26, BOX }, { 336, 352, -13, 11, BOX }, { 336, 352, 24, 58, BOX },   /* the away box, the timekeeper, the home box */
};
#define REDLINE 111                        /* the red line's row in the map as plane B's vertical scroll counts it */

static uint16_t vword(const mdrt_vdp *v, uint32_t a) { a &= 0xFFFE; return (uint16_t)(v->s.vram[a] << 8 | v->s.vram[a + 1]); }
static int tile_pixel(const mdrt_vdp *v, uint16_t e, int x, int y)
{
    if (e & 0x0800) x = 7 - x;
    if (e & 0x1000) y = 7 - y;
    uint8_t b = v->s.vram[((uint32_t)(e & 0x7FF) << 5) + (uint32_t)(y << 2) + (uint32_t)(x >> 1)];
    return (x & 1) ? (b & 0xF) : (b >> 4);
}
static int pp_pri;                         /* (plane_pixel: the last pixel's tile priority) */
/* a plane's pixel at a screen pixel: palette << 4 | colour (colour 0 clear); the plane's x through *px */
static int plane_pixel(const mdrt_vdp *v, int plane, int sx, int sy, int *px_out, int *vs_out)
{
    static const int cells[4] = { 32, 64, 32, 128 };
    if (!plane && sx >= 0 && sy >= 0) {                  /* (plane A's place inside the window: the window's own map, not scrolled) */
        int h40 = (v->s.reg[12] & 0x81) != 0, hp = (v->s.reg[17] & 0x1F) * 16, vp = (v->s.reg[18] & 0x1F) * 8;
        int inh = (v->s.reg[17] & 0x80) ? sx >= hp : sx < hp, inv = (v->s.reg[18] & 0x80) ? sy >= vp : sy < vp;
        if (inh || inv) {
            uint32_t wt = (uint32_t)(v->s.reg[3] & (h40 ? 0x3C : 0x3E)) << 10;
            uint16_t e = vword(v, wt + (uint32_t)(((sy >> 3) * (h40 ? 64 : 32) + (sx >> 3)) << 1));
            int c = tile_pixel(v, e, sx & 7, sy & 7);
            pp_pri = e >> 15;
            if (px_out) *px_out = sx;
            if (vs_out) *vs_out = 0;
            return c ? ((e >> 13) & 3) << 4 | c : 0;
        }
    }
    int w = cells[v->s.reg[16] & 3], h = cells[(v->s.reg[16] >> 4) & 3];
    uint32_t table = plane ? (uint32_t)(v->s.reg[4] & 7) << 13 : (uint32_t)(v->s.reg[2] & 0x38) << 10;
    uint32_t hs = (uint32_t)(v->s.reg[13] & 0x3F) << 10;
    int mode = v->s.reg[11] & 3;
    hs += (uint32_t)(mode == 3 ? sy * 4 : mode == 2 ? (sy & ~7) * 4 : 0) + (plane ? 2u : 0u);
    int hscroll = (int16_t)(vword(v, hs) << 6) >> 6;
    int vs = v->s.vsram[plane] & 0x7FF;
    int py = (sy + vs) & (h * 8 - 1), px = (sx - hscroll) & (w * 8 - 1);
    uint16_t e = vword(v, table + (uint32_t)(((py >> 3) * w + (px >> 3)) << 1));
    int c = tile_pixel(v, e, px & 7, py & 7);
    pp_pri = e >> 15;
    if (px_out) *px_out = px;
    if (vs_out) *vs_out = vs;
    return c ? ((e >> 13) & 3) << 4 | c : 0;
}
/* a sprite's pixel (not clear) at a screen pixel */
static int sprite_at(const mdrt_vdp *v, int sx, int sy)
{
    uint32_t sat = (uint32_t)(v->s.reg[5] & 0x7F) << 9;
    int link = 0;
    for (int n = 0; n < 80; n++) {
        uint32_t o = sat + (uint32_t)link * 8;
        int y = (vword(v, o) & 0x3FF) - 128, size = v->s.vram[(o + 2) & 0xFFFF], attr = vword(v, o + 4), x = (vword(v, o + 6) & 0x1FF) - 128;
        int cw = ((size >> 2) & 3) + 1, ch = (size & 3) + 1;
        if (sx >= x && sx < x + cw * 8 && sy >= y && sy < y + ch * 8) {
            int dx = sx - x, dy = sy - y;
            if (attr & 0x0800) dx = cw * 8 - 1 - dx;
            if (attr & 0x1000) dy = ch * 8 - 1 - dy;
            uint16_t t = (uint16_t)((attr & 0x7FF) + (dx >> 3) * ch + (dy >> 3));
            if (tile_pixel(v, t, dx & 7, dy & 7)) return 1;
        }
        link = v->s.vram[(o + 3) & 0xFFFF] & 0x7F;
        if (!link) break;
    }
    return 0;
}

static int rink_up(void) { return g.demoflag && ((g.disflags & HI(dfok)) || (g.sflags & HI(sfpz))) && (g.disflags & HI(df32c)) && !(g.sflags & HI(sfhor)); }

/* for the PC's bench players (pcspr.c), drawn on the same plane B rink */
int benchfloor_view(void) { return rink_up() && !(g.sflags4 & HI(4)); }
int benchfloor_rink(const mdrt_vdp *v, int sx, int sy, int *px, int *r)
{
    int vs, b = plane_pixel(v, 1, sx, sy, px, &vs);
    *r = ((sy + vs - REDLINE + 1024) & 2047) - 1024;
    return b;
}
/* plane A shows over plane B there: its pixel not clear, and its tile's priority at least B's */
static int front(const mdrt_vdp *v, int sx, int sy)
{
    plane_pixel(v, 1, sx, sy, NULL, NULL);
    int bp = pp_pri;
    return plane_pixel(v, 0, sx, sy, NULL, NULL) && pp_pri >= bp;
}
int benchfloor_front(const mdrt_vdp *v, int sx, int sy) { return front(v, sx, sy); }
uint32_t benchfloor_floor(int px, int r)
{
    if (!on) return 0;
    for (unsigned i = 0; i < sizeof area / sizeof *area; i++)
        if (px >= area[i].x0 && px < area[i].x1 && r >= area[i].r0 && r <= area[i].r1) return area[i].kind == FLOOR ? GREY : DARK;
    return 0;
}

/* the screen's columns [x0, x1) of a picture (pic: its column 0; x0 may be below 0 and x1 past the width: the 16:9 sides, wide.c). want:
 * the colour the picture shows for plane B's pixel b (NULL: its colour RAM entry, the backdrop for 0); put: what a colour drawn
 * becomes (NULL: itself). The sides have no plane A over the rink (front 0) */
void benchfloor_cols(const mdrt_vdp *v, uint32_t *pic, int pitch, int x0, int x1, int h, int fr,
                     uint32_t (*want_of)(const mdrt_vdp *, int), uint32_t (*put)(uint32_t))
{
    if (!on || !v || !benchfloor_view()) return;
    uint32_t back = 0xFF000000u | mdrt_vdp_rgb(v->s.cram[v->s.reg[7] & 0x3F], MDRT_RGB_GPGX);
    for (int y = 0; y < h; y++)
        for (int x = x0; x < x1; x++) {
            int px, vs;
            int b = plane_pixel(v, 1, x, y, &px, &vs);
            int seat = (b & 0xF) == 14 && (b >> 4) >= 2, edge = b == 0x1C;
            if (b && !seat && !edge) continue;
            int r = ((y + vs - REDLINE + 1024) & 2047) - 1024, k = -1;
            for (unsigned i = 0; i < sizeof area / sizeof *area && k < 0; i++)
                if (px >= area[i].x0 && px < area[i].x1 && r >= area[i].r0 && r <= area[i].r1) k = area[i].kind;
            if (k < 0) continue;
            uint32_t *d = &pic[(long)y * pitch + x];
            uint32_t want = want_of ? want_of(v, b ? b : v->s.reg[7] & 0x3F) : b ? 0xFF000000u | mdrt_vdp_rgb(v->s.cram[b], MDRT_RGB_GPGX) : back;
            if ((*d | 0xFF000000u) != (want | 0xFF000000u) || (fr && front(v, x, y)) || sprite_at(v, x, y)) continue;   /* (covered: the picture shows something else) */
            uint32_t c;
            if (!b) c = k == FLOOR ? GREY : DARK;
            else if (seat) c = k == BOX ? GREY : DARK;
            else c = k == BOX ? DARK : DEEP;
            *d = put ? put(c) : c;
        }
}

void benchfloor_present(const mdrt_vdp *v, uint32_t *pic, int w, int h, int pitch) { benchfloor_cols(v, pic, pitch, 0, w, h, 1, NULL, NULL); }
