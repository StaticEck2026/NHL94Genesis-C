/* Bench and box floors option. The cartridge leaves the floors of its benches, its penalty boxes and the timekeeper's
 * stall clear (colour 0, the backdrop: the ice's pale cyan, white with White ice), and paints the seats' ends in the teams'
 * skin tone (204, 136, 68) with a rust edge (170, 68, 0). NHL 95 PC's are grey: the benches' floors mid grey (97, 97, 97)
 * with a darker band (65, 65, 65) along the rink's side, the boxes' dark (65, 65, 65); the gap between the benches and the way out
 * behind the gate are drawn dark too, so the two benches stand apart. PC draws them in NHL 95 PC's own greys (RINKPAL's 97, 65
 * and 32), not limited to the Genesis's colours, with anti-aliased edges: a floor pixel beside the painted walls, trims and seats
 * takes a quarter of their colour.
 *
 * Done on the finished picture, as White ice is, so nothing in the game changes: frame hashes, saved states, replays and
 * online play are the same with it on or off. A pixel is changed only where the picture shows the rink's plane B there
 * (the plane's pixel is the floor's or the seat's colour, plane A is clear and no sprite covers it), inside the benches'
 * and boxes' rectangles of the rink (plane x as the map has it, rows from the red line), while a game's rink is up. The
 * reverse angle's rink is another map, the same rink mirrored left to right: the rectangles are mirrored with it (they were
 * left out there, the floors the cartridge's colour again, Abdul 2026-12-04). */
#include "frame.h"
#include "benchfloor.h"
#include "ext.h"
#include <mdrt/vdp.h>

static volatile int on;

void benchfloor_set(int v) { on = v != 0; }
int benchfloor_on(void) { return on; }

#define GREY 0xFF616161u                   /* (97, 97, 97): NHL 95 PC's bench floor (RINKPAL's grey) */
#define DARK 0xFF414141u                   /* (65, 65, 65): its darker band along the boards and its box floor */
#define DEEP 0xFF202020u                   /* (32, 32, 32): its next grey down, the bench seat's edge */

enum { FLOOR, BAND, BOX, GAP };
static const struct { int16_t x0, x1, r0, r1; uint8_t kind; } area[] = {   /* plane x [x0, x1), rows [r0, r1] (the red line row 0, down +) */
    { 42, 48, -126, -34, BAND }, { 42, 48, 10, 103, BAND },              /* the benches' side by the boards (first: it wins) */
    { 30, 48, -128, 120, FLOOR },                                        /* the two benches */
    { 16, 48, -33, -12, GAP },                                           /* the gap between them (darker: the benches stand out) */
    { 16, 31, -12, 28, GAP },                                            /* the way out behind the gate */
    { 0, 16, -15, 3, GAP },                                              /* and on toward the dressing room (the picture's left edge) */
    { 336, 352, -64, -26, BOX }, { 336, 352, -13, 11, BOX }, { 336, 352, 24, 61, BOX },   /* the away box, the timekeeper, the home box */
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

static int rink_up(void) { return frame_rink(FRAME_RINK_OVERHEAD); }
/* (FRAME_RINK_OVERHEAD: through a fade too, as white ice: Abdul; not a highlight's set up, the screen before it still fading out) */

/* for an extension's bench players, drawn on the same plane B rink */
int benchfloor_view(void) { return rink_up() && !frame_reverse(); }
int benchfloor_view_any(void) { return rink_up(); }
int benchfloor_sprite(const mdrt_vdp *v, int sx, int sy) { return sprite_at(v, sx, sy); }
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
        if (px >= area[i].x0 && px < area[i].x1 && r >= area[i].r0 && r <= area[i].r1) return DARK;   /* (solid dark grey: Abdul 2026-12-12) */
    return 0;
}

/* the screen's columns [x0, x1) of a picture (pic: its column 0; x0 may be below 0 and x1 past the width: the 16:9 sides, wide.c). want:
 * the colour the picture shows for plane B's pixel b (NULL: its colour RAM entry, the backdrop for 0); put: what a colour drawn
 * becomes (NULL: itself). The sides have no plane A over the rink (front 0) */
/* (the anti-aliased edge: a floor pixel next to the painted rink, the walls and trims, takes a quarter of their colour) */
static uint32_t mix(uint32_t a, uint32_t b, int wa, int wb)
{
    uint32_t o = 0xFF000000u;
    for (int k = 0; k < 24; k += 8) o |= (uint32_t)((((a >> k) & 255) * (unsigned)wa + ((b >> k) & 255) * (unsigned)wb + (unsigned)(wa + wb) / 2) / (unsigned)(wa + wb)) << k;
    return o;
}
#define AA_W 400
void benchfloor_cols(const mdrt_vdp *v, uint32_t *pic, int pitch, int x0, int x1, int h, int fr,
                     uint32_t (*want_of)(const mdrt_vdp *, int), uint32_t (*put)(uint32_t))
{
    if (!on || !v || !rink_up() || x1 - x0 > AA_W || h > 240) return;
    if (ext_rink_drawn()) return;                        /* (an extension's own rink picture has its own benches and floors: the
                                                          *  cartridge's bench rectangles would be found on it, native/ext.h) */
    int rev = frame_reverse();                           /* (the reverse angle: the rink mirrored left to right, rows unchanged) */
    static uint8_t st[240][AA_W];                        /* 0 not the rink, 1 a floor pixel drawn (its colour in tgt), 2 the rink as painted */
    static uint32_t tgt[240][AA_W];
    uint32_t back = 0xFF000000u | mdrt_vdp_rgb(v->s.cram[v->s.reg[7] & 0x3F], MDRT_RGB_GPGX);
    static const int cells[4] = { 32, 64, 32, 128 };
    int pmask = cells[v->s.reg[16] & 3] * 8 - 1;
    for (int y = 0; y < h; y++) {
        /* (only the columns where plane B shows the benches' or the boxes' rows of the map, and the one beside them for the edge's
         *  blend: plane x 16-47 and 336-367, the reverse angle's mirror included; every other pixel of the line is not the floor) */
        uint32_t hsa = ((uint32_t)(v->s.reg[13] & 0x3F) << 10) + (uint32_t)((v->s.reg[11] & 3) == 3 ? y * 4 : (v->s.reg[11] & 3) == 2 ? (y & ~7) * 4 : 0) + 2u;
        int hscroll = (int16_t)(vword(v, hsa) << 6) >> 6;
        for (int x = x0; x < x1; x++) {
            st[y][x - x0] = 0;
            int qx = (x - hscroll) & pmask;
            if (!((qx >= 15 && qx < 49) || (qx >= 335 && qx < 369))) continue;
            int px, vs;
            int b = plane_pixel(v, 1, x, y, &px, &vs);
            uint32_t *d = &pic[(long)y * pitch + x];
            uint32_t want = want_of ? want_of(v, b ? b : v->s.reg[7] & 0x3F) : b ? 0xFF000000u | mdrt_vdp_rgb(v->s.cram[b], MDRT_RGB_GPGX) : back;
            if ((*d | 0xFF000000u) != (want | 0xFF000000u)) continue;   /* (the picture shows something else: a man, a skater) */
            if (b) st[y][x - x0] = 2;                       /* (the painted rink: walls, trims, seats; not the backdrop) */
            int seat = (b & 0xF) == 14 && (b >> 4) >= 2, edge = b == 0x1C;
            if (b && !seat && !edge) continue;
            int r = ((y + vs - REDLINE + 1024) & 2047) - 1024, k = -1;
            if (rev) px = 383 - px;                         /* (the reverse picture is the rink mirrored left to right, its rows the
                                                              *  same as the normal one's: turning the rows too left the tunnel's and the
                                                              *  gate's floors clear there, 2026-12-12) */
            for (unsigned i = 0; i < sizeof area / sizeof *area && k < 0; i++)
                if (px >= area[i].x0 && px < area[i].x1 && r >= area[i].r0 && r <= area[i].r1) k = area[i].kind;
            if (k < 0) continue;
            if ((fr && front(v, x, y)) || sprite_at(v, x, y)) { st[y][x - x0] = 0; continue; }   /* (covered: the HUD, a sprite of the same colour) */
            uint32_t c;
            if (!b) c = DARK;                                  /* (one solid dark grey, benches and boxes alike: Abdul 2026-12-12) */
            else if (seat) c = k == BOX ? GREY : DARK;
            else c = k == BOX ? DARK : DEEP;
            st[y][x - x0] = 1;
            tgt[y][x - x0] = c;
        }
    }
    static const int nb[4][2] = { { -1, 0 }, { 1, 0 }, { 0, -1 }, { 0, 1 } };
    for (int y = 0; y < h; y++)
        for (int x = x0; x < x1; x++) {
            if (st[y][x - x0] != 1) continue;
            uint32_t c = tgt[y][x - x0];
            unsigned sum[3] = { 0, 0, 0 }, n = 0;
            for (int i = 0; i < 4; i++) {                    /* (the painted rink beside it, inside these columns) */
                int xx = x + nb[i][0], yy = y + nb[i][1];
                if (xx < x0 || xx >= x1 || yy < 0 || yy >= h || st[yy][xx - x0] != 2) continue;
                uint32_t q = pic[(long)yy * pitch + xx];
                for (int k = 0; k < 3; k++) sum[k] += q >> (8 * k) & 255;
                n++;
            }
            if (n) c = mix(c, 0xFF000000u | (sum[2] / n) << 16 | (sum[1] / n) << 8 | sum[0] / n, 3, 1);
            pic[(long)y * pitch + x] = put ? put(c) : c;
        }
}

void benchfloor_present(const mdrt_vdp *v, uint32_t *pic, int w, int h, int pitch) { benchfloor_cols(v, pic, pitch, 0, w, h, 1, NULL, NULL); }
