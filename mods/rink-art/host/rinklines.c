/* Rink lines option: the NHL 94 Genesis ROM's rink-solid and rink-modern mods (NHL94Genesis mods/rink-art/rinkArt.js, which
 * redraws the cartridge's rink picture at build time). Solid: the cartridge's dithered markings drawn solid (the goal, blue and
 * red lines keep their shape and lose only their dithers; the face-off circles, the centre circle and the referee's crease a
 * clean ring with the cartridge's light red as its soft edge; the goal crease and the net's floor one blue). Today's: those, and
 * the markings of today: the goal crease cut off straight a foot outside each post, the trapezoid behind each net and the L
 * marks round each end zone face-off dot (the trapezoid to the boards: through the far boards' reflection, under the near glass).
 * Today's dotted: today's markings on the cartridge's own dithered lines and crease (rink-modern without rink-solid). Glimmer
 * streaks and starbursts run straight through every marking, as in the cartridge. The rink's size, its circles and every line's
 * place stay the cartridge's. (The ROM may stop the near trapezoid at the glass for VRAM room: rinkArt.js rinkLevel; here it
 * is always drawn whole.)
 *
 * The rink pictures (the normal one and the reverse angle's, from the roster set's art or the cartridge's) are redrawn here as
 * rinkArt.js redraws them, step for step, into a colour index for each pixel of the map (the ice's palette line). On the
 * finished picture, as White ice and the bench floors are, a pixel showing plane B's rink (no plane A over it, no sprite) takes
 * the redrawn picture's colour there: its own colour RAM entry, so a fade and White ice go on as before. Nothing in the game
 * changes: frame hashes, saved states, replays and online play are the same with it on or off. The pause's and the penalty
 * screen's side-on rink is another picture, which the ROM's mods leave as it is too. */
#include "frame.h"
#include "rinklines.h"
#include "ext.h"
#include "../src/game.h"
#include "../src/rom.h"
#include "../src/rosters.h"
#include <mdrt/vdp.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static volatile int on;                 /* 0 the cartridge's, 1 solid, 2 today's (solid), 3 today's on the cartridge's dotted lines */
void rinklines_set(int v) { on = v < 0 ? 0 : v > 3 ? 3 : v; }
int rinklines_on(void) { return on; }

#define RINK_ROWS 85                    /* map rows 0..84 are the rink (680 px) */
#define CX 191.5
#define MID 367.5                       /* the map y of the red line */
#define ICE 0xEE8
#define RED 0x64C
#define LRED 0x88E
#define CB1 0xEA8
#define CB2 0xEC8
#define BLUE 0xC86
#define GL1 0xEEC
#define GL2 0xEEE
#define PINK 0xAAC
#define LGREY 0xCCC
#define AAA 0xAAA                       /* the boards' reflection's darker grey */
#define OA 42.5                         /* the cartridge's face-off circle */
#define OB 33.5
#define NET 22.5                        /* the cartridge's net: its floor is 45 px wide */
#define KA 42.0                         /* the cartridge's goal crease: a little smaller than its circles (its ring fitted to its dark reds) */
#define KB 31.5
#define REDLINE 111                     /* the red line's row as plane B's vertical scroll counts it (benchfloor.c) */
#define MAP_RED 367                     /* that row in the map */

struct pic {                            /* one rink picture redrawn */
    int w, W, H;                        /* map columns; pixels */
    uint8_t *idx;                       /* W x H: the colour index (of the ice's palette line) the redrawn picture has, 0xFF unchanged */
    const uint8_t *map;                 /* the cartridge's map (its cells, w a row): a cell of the plane is the rink's only where it holds the
                                         * map's tile (rows the game has not streamed in yet, the near boards' tiles over it) */
};
static struct pic P[2][3];              /* [reverse][solid, today's, today's dotted] */
static int built[2][3];

/* ---- the drawing (rinkArt.js redraw, its rink-solid and rink-modern parts) ---- */
static struct {
    const uint8_t *jim;
    int w, nt, crest0, iceLine, keep_last;
    uint16_t pal[64];
    const uint8_t *tiles, *map;
    uint16_t *img, *src;
    uint8_t *changed;                   /* by cell */
    int W, H;
} D;

static uint16_t rd16b(const uint8_t *p) { return (uint16_t)(p[0] << 8 | p[1]); }
static uint32_t rd32b(const uint8_t *p) { return (uint32_t)rd16b(p) << 16 | rd16b(p + 2); }
static uint16_t mapw(int c) { return rd16b(D.map + 4 + 2 * c); }
static int cell_of(int x, int y) { return (y >> 3) * D.w + (x >> 3); }
static int keep(int t) { return (t >= 257 && t <= 263) || (t >= 267 && t <= 271) || t == D.keep_last; }
static int open_px(int x, int y)
{
    uint16_t v = mapw(cell_of(x, y));
    int t = v & 0x7FF;
    return ((v >> 13) & 3) == D.iceLine && t < D.crest0 && !keep(t);
}
static int tile_px(int t, int x, int y)
{
    uint8_t b = D.tiles[t * 32 + y * 4 + (x >> 1)];
    return (x & 1) ? (b & 15) : (b >> 4);
}
static int jsround(double v) { return (int)floor(v + 0.5); }
static int is_glint(uint16_t c) { return c == GL1 || c == GL2; }
/* (a marking drawn where the cartridge has a glimmer streak or starburst takes the cartridge's crossing colour, its light grey,
 * so the streak runs straight through the marking, as through the cartridge's own lines) */
static void set(double fx, double fy, uint16_t c)
{
    if (fx != floor(fx) || fy != floor(fy)) return;              /* (rinkArt's typed array takes no fractional index) */
    int x = (int)fx, y = (int)fy;
    if (x < 0 || y < 0 || x >= D.W || y >= D.H || !open_px(x, y)) return;
    if ((c == RED || c == LRED || c == PINK || c == BLUE || c == CB1) && is_glint(D.src[y * D.W + x])) c = LGREY;
    if (D.img[y * D.W + x] == c) return;
    D.img[y * D.W + x] = c;
    D.changed[cell_of(x, y)] = 1;
}
static uint16_t at(int x, int y) { return D.img[y * D.W + x]; }
static int is_ice(uint16_t c) { return c == ICE || c == GL1 || c == GL2; }
static int is_red(uint16_t c) { return c == RED || c == LRED || c == PINK || c == LGREY; }
static int is_blue(uint16_t c) { return c == BLUE || c == CB1 || c == CB2; }
static int is_linecol(uint16_t c) { return is_red(c) || is_blue(c); }

/* coverage of a shape on each pixel of a box, 4 x 4 samples a pixel (pixel centres at whole numbers) */
typedef int (*inside_fn)(double x, double y, const double *a);
typedef void (*put_fn)(int x, int y, double cov, const double *a);
static void cover(int x0, int y0, int x1, int y1, inside_fn in, const double *ia, put_fn put, const double *pa)
{
    for (int y = y0; y <= y1; y++)
        for (int x = x0; x <= x1; x++) {
            int n = 0;
            for (int j = 0; j < 4; j++) for (int i = 0; i < 4; i++) if (in(x + (i + 0.5) / 4 - 0.5, y + (j + 0.5) / 4 - 0.5, ia)) n++;
            if (n) put(x, y, n / 16.0, pa);
        }
}
static double sq(double v) { return v * v; }
/* ring(cx, cy, a, b, wd): a[0..4] */
static int ring(double x, double y, const double *r)
{
    double n1 = sq((x - r[0]) / r[2]) + sq((y - r[1]) / r[3]), n2 = sq((x - r[0]) / (r[2] - r[4])) + sq((y - r[1]) / (r[3] - r[4]));
    return n1 <= 1 && n2 > 1;
}
/* aa(col, lcol, ok): p[0] col, p[1] lcol, p[2] ok's kind, p[3..] its numbers */
enum { OK_NONE, OK_NOTMID, OK_ONICE, OK_REFBOX, OK_CENTRE };
static int ok_at(int x, int y, const double *p)
{
    switch ((int)p[2]) {
    case OK_NOTMID: return fabs(y - MID) > 2.6;
    case OK_ONICE: return is_ice(at(x, y));
    case OK_REFBOX: return x >= p[3] && x <= p[4] && (y < 365 || y > 370) && is_ice(at(x, y));
    default: return 1;
    }
}
static void aa(int x, int y, double cov, const double *p)
{
    if (!ok_at(x, y, p)) return;
    if (cov >= 0.5) set(x, y, (uint16_t)p[0]);
    else if (cov >= 0.18) set(x, y, (uint16_t)p[1]);
}
static void circle(double cx, double cy, double a, double b, uint16_t col, uint16_t lcol, int ok, double o1, double o2)
{
    double r[5] = { cx, cy, a, b, 1.15 }, p[5] = { col, lcol, ok, o1, o2 };
    cover((int)floor(cx - a - 2), (int)floor(cy - b - 2), (int)ceil(cx + a + 2), (int)ceil(cy + b + 2), ring, r, aa, p);
}
/* the hash marks start at the ring's outermost red pixel on their row, so they join the circle (as the cartridge's do) */
static void hashes(double dx, double dy, double a, double b)
{
    static const double ts[2] = { -8.5, 8.5 };
    for (int i = 0; i < 2; i++) {
        double e = a * sqrt(1 - sq(ts[i] / b));
        int y = (int)(dy + ts[i]);
        for (int sx = -1; sx <= 1; sx += 2) {
            int x = sx < 0 ? (int)floor(dx - e) + 2 : (int)ceil(dx + e) - 2;
            while (is_red(at(x + sx, y)) || is_red(at(x + 2 * sx, y))) x += sx;
            for (int k = 1; k <= 6; k++) set(x + sx * k, y, RED);
        }
    }
}
static int is_dot(double dx, double dy, int x, int y) { return fabs(x - dx) <= 6 && fabs(y - dy) <= 4; }
/* a rubbed-out marking's pixel: ice, or glimmer where a streak crossed it (so the streak stays whole) */
static int streak_at(int x, int y)
{
    return (y > 0 && x + 1 < D.W && is_glint(D.src[(y - 1) * D.W + x + 1])) || (y + 1 < D.H && x > 0 && is_glint(D.src[(y + 1) * D.W + x - 1]));
}
static uint16_t rubbed(int x, int y) { return D.src[y * D.W + x] == LGREY && streak_at(x, y) ? GL1 : ICE; }
/* rub: the family's colours of the stock picture back to ice in a box, but where keep says */
static void rub(int x0, int y0, int x1, int y1, int (*fam)(uint16_t), int kind, double k0, double k1)
{
    for (int y = y0; y <= y1; y++)
        for (int x = x0; x <= x1; x++) {
            if (!fam(D.src[y * D.W + x])) continue;
            int kept = kind == 1 ? is_dot(k0, k1, x, y)
                     : kind == 2 ? fabs(y - MID) <= 3
                     : kind == 3 ? (y >= 365 && y <= 370) || ((k0 > 0 ? x > 321 : x < 62) && D.src[y * D.W + x] == LGREY)
                     : 0;
            if (!kept) set(x, y, rubbed(x, y));
        }
}
/* the goal crease: the cartridge's arc, whole (hw 0) or cut off straight hw px each side of centre; one blue inside */
static void crease_sides(int sgn, double hw)
{
    double gy = MID + sgn * 262;
    for (int sx = -1; sx <= 1; sx += 2) {
        double x = CX + sx * hw;
        int d = jsround(KB * sqrt(1 - sq(hw / KA)));
        for (int k = 2; k <= d; k++) set(x, gy - sgn * (k - 0.5), RED);
    }
}
static int crease_fill(double x, double y, const double *c)
{
    double sgn = c[0], gy = c[1], hw = c[2];
    return (!hw || fabs(x - CX) < hw) && sgn * (gy - y) > 1 && sq((x - CX) / KA) + sq((y - gy) / KB) <= 1;
}
static void put_crease(int x, int y, double cov, const double *p) { if (cov >= 0.5) set(x, y, (uint16_t)p[0]); }
static int crease_ring(double x, double y, const double *c)
{
    double sgn = c[0], gy = c[1], hw = c[2], r[5] = { CX, gy, KA, KB, 1.15 };
    return (!hw || fabs(x - CX) <= hw + 0.5) && sgn * (gy - y) > 1 && ring(x, y, r);
}
static void crease(int sgn, double hw, uint16_t col)
{
    double gy = MID + sgn * 262;
    int b0 = (int)floor(CX - OA - 2), b1 = (int)floor(gy - OB - 2), b2 = (int)ceil(CX + OA + 2), b3 = (int)ceil(gy + OB + 2);
    for (int y = b1; y <= b3; y++)
        for (int x = b0; x <= b2; x++)
            if (sgn * (gy - y) > 1 && sq((x - CX) / (OA + 2)) + sq((y - gy) / (OB + 2)) <= 1 && (is_blue(at(x, y)) || is_red(at(x, y)))) set(x, y, ICE);
    double c[3] = { sgn, gy, hw }, pc[1] = { col }, pr[3] = { RED, LRED, OK_NONE };
    cover(b0, b1, b2, b3, crease_fill, c, put_crease, pc);
    cover(b0, b1, b2, b3, crease_ring, c, aa, pr);
    if (hw) crease_sides(sgn, hw);
}
static int is_glim(uint16_t c) { return c == GL1 || c == GL2 || c == LGREY; }
static int is_xgrey(uint16_t c) { return c == LGREY || c == AAA || c == GL1 || c == GL2; }
static int is_linec(uint16_t c) { return c == RED || c == LRED || c == PINK; }
static int is_next(uint16_t c) { return is_linec(c) || c == BLUE || c == CB1 || c == CB2; }
static void xput(int x, int y, uint16_t c)                        /* (set() would turn a mark on glimmer grey) */
{
    if (!open_px(x, y) || D.img[y * D.W + x] == c) return;
    D.img[y * D.W + x] = c;
    D.changed[cell_of(x, y)] = 1;
}
/* rinkArt.js lineCross: the streak crossings of a red line (rows y0-y1) */
static void line_cross(int y0, int y1)
{
    for (int y = y0; y <= y1; y++)
        for (int x = 8; x < D.W - 8; x++) {
            uint16_t c = at(x, y);
            int l = x - 1; while (l > x - 8 && is_xgrey(at(l, y))) l--;
            int r = x + 1; while (r < x + 8 && is_xgrey(at(r, y))) r++;
            int edge = y == y0 || y == y1;
            int in_line = edge ? is_next(at(l, y)) && is_next(at(r, y)) && (is_linec(at(l, y)) || is_linec(at(r, y)))
                               : is_linec(at(l, y)) || is_linec(at(r, y));
            if (!in_line) continue;
            int streak = is_glim(D.src[(y0 - 1) * D.W + x + (y - y0 + 1)]) && is_glim(D.src[(y1 + 1) * D.W + x - (y1 + 1 - y)]);
            if (streak) { if (is_linec(c)) xput(x, y, LGREY); }
            else if (is_xgrey(c)) xput(x, y, edge ? PINK : (is_linec(at(l, y)) ? RED : ICE));
            else if (!edge && c == PINK) xput(x, y, RED);
        }
}
/* a direct write (no glint rule, no open-pixel test): rinkArt.js img[...] = c */
static void dput(int x, int y, uint16_t c)
{
    if (D.img[y * D.W + x] == c) return;
    D.img[y * D.W + x] = c;
    D.changed[cell_of(x, y)] = 1;
}
/* rinkArt.js shoulders: one anti-alias pixel at each of a ring's four steep shoulders (Abdul's hand fix 12-14) */
static void shoulders(double cx, double cy, uint16_t c)
{
    for (int sx = -1; sx <= 1; sx += 2)
        for (int sy = -1; sy <= 1; sy += 2) {
            int x = (int)floor(cx + sx * 32.5 - 0.5 + 0.5), y = (int)floor(cy + sy * 19.5 - 0.5 + 0.5);
            if (at(x, y) == ICE) dput(x, y, c);
        }
}
/* rinkArt.js: the centre circle's diagonals, where two ring pixels only touch at a corner the inner pixel between goes blue */
static void ring_diagonals(void)
{
    static int fx[512], fy[512];
    int n = 0;
    for (int y = (int)floor(MID - OB - 2); y <= (int)ceil(MID + OB + 2); y++)
        for (int x = (int)floor(CX - OA - 2); x <= (int)ceil(CX + OA + 2); x++)
            for (int dx = -1; dx <= 1; dx += 2)
                if (at(x, y) == BLUE && at(x + dx, y + 1) == BLUE && at(x + dx, y) != BLUE && at(x, y + 1) != BLUE && n < 512) {
                    double a = sq((x + dx - CX) / OA) + sq((y - MID) / OB), b = sq((x - CX) / OA) + sq((y + 1 - MID) / OB);
                    if (a < b) { fx[n] = x + dx; fy[n] = y; } else { fx[n] = x; fy[n] = y + 1; }
                    n++;
                }
    for (int i = 0; i < n; i++) if (fabs(fy[i] - MID) > 2.6) set(fx[i], fy[i], BLUE);
}
/* the same cut on the cartridge's own (dotted) crease: what lies outside the cut goes, the rest stays the cartridge's */
static void crease_cut(int sgn, double hw)
{
    double gy = MID + sgn * 262;
    for (int y = (int)floor(gy - OB - 3); y <= (int)ceil(gy + OB + 3); y++)
        for (int x = (int)floor(CX - OA - 3); x <= (int)ceil(CX + OA + 3); x++)
            if (sgn * (gy - y) > 1 && fabs(x - CX) > hw + 0.5 && sq((x - CX) / (OA + 2)) + sq((y - gy) / (OB + 2)) <= 1
                && (is_blue(D.src[y * D.W + x]) || is_red(D.src[y * D.W + x]))) set(x, y, rubbed(x, y));
    crease_sides(sgn, hw);
    /* the corner where each post meets the cartridge's arc: the solid crease's step (the arc's red ran flat into the post with
     * its soft edge outside it: a right angle, then the arc) */
    double gy2 = MID + sgn * 262;
    for (int sx = -1; sx <= 1; sx += 2) {
        double x = CX + sx * hw;
        int d = jsround(KB * sqrt(1 - sq(hw / KA)));
        double yb = gy2 - sgn * (d - 0.5);
        int ix = -sx;
#define FILLAT(xx) D.src[(int)(yb + sgn * 2) * D.W + (int)(xx)]
        set(x + ix, yb, RED); set(x + 2 * ix, yb, FILLAT(x + 2 * ix)); set(x + 3 * ix, yb, FILLAT(x + 3 * ix));
#undef FILLAT
        set(x, yb - sgn, ICE);
        for (int i = 1; i <= 3; i++) set(x + i * ix, yb - sgn, RED);
        set(x + 4 * ix, yb - sgn, LRED);
        for (int i = 0; i <= 2; i++) set(x + i * ix, yb - 2 * sgn, ICE);
    }
}
/* where the cartridge's crease met the goal line, its reds run into the line's soft edge (a 2 x 1 dark red stub either side once
 * the crease is cut): that edge row takes the line's own pattern there (from 2 px further out; solid: the edge's pink) */
static void crease_stubs(int sgn, double hw, int solid)
{
    double gy = MID + sgn * 262;
    int y = (int)(gy - sgn * 0.5);
    for (int x = (int)floor(CX - OA - 4); x <= (int)ceil(CX + OA + 4); x++) {
        int sx = x < CX ? -1 : 1, k = 2;
        if (fabs(x - CX) < hw + 1 || D.src[y * D.W + x] != RED) continue;
        while (k < 12 && D.src[y * D.W + x + sx * k] == RED) k += 2;
        set(x, y, solid ? PINK : D.src[y * D.W + x + sx * k]);
    }
}
/* a line's distance */
static double seg_dist(double px, double py, double ax, double ay, double bx, double by)
{
    double dx = bx - ax, dy = by - ay, l = dx * dx + dy * dy, t = l ? ((px - ax) * dx + (py - ay) * dy) / l : 0;
    t = t < 0 ? 0 : t > 1 ? 1 : t;
    return hypot(px - ax - t * dx, py - ay - t * dy);
}
static int near_seg(double x, double y, const double *s) { return seg_dist(x, y, s[0], s[1], s[2], s[3]) <= 0.5; }
/* the trapezoid's pixels: at the far end on the ice and the boards' reflection (its soft edge on the ice only), at the near end
 * on the ice only (p[0]: far), so the glass's rim and angled design stay on top */
static void put_trap(int x, int y, double cov, const double *p)
{
    uint16_t c = D.src[y * D.W + x];
    int refl = !is_ice(c);
    if (p[0] ? !(is_ice(c) || c == LGREY || c == AAA) : c != ICE) return;
    if (cov >= 0.5) set(x, y, RED);
    else if (cov >= 0.18 && !refl) set(x, y, LRED);
}
static int undither_streaks = 1;   /* 0: a streak's grey on the line's soft edge goes too */
/* undither: where two colours alternate across a line, every pixel of the pair takes the one named */
static void undither(int y, uint16_t from1, uint16_t to1, uint16_t from2, uint16_t to2)
{
    for (int x = 0; x < D.W; x++) {
        long i = (long)y * D.W + x;
        uint16_t c = D.src[i];
        uint16_t to = c == from1 ? to1 : from2 && c == from2 ? to2 : 0;
        if (!to) continue;
        if (i - 1 < 0 || i + 1 >= (long)D.W * D.H) continue;
        if (!is_linecol(D.src[i - 1]) || !is_linecol(D.src[i + 1])) continue;
        if (undither_streaks && c == LGREY && (D.src[i - 1] == LGREY || D.src[i + 1] == LGREY)) continue;   /* (a streak crossing the line) */
        set(x, y, to);
    }
}

/* the picture at ROM address jim (a .map.jim: long palette offset, long map offset, word tile count, the tiles, four 16-colour
 * palettes, then the map: word columns, word rows, a word a cell) redrawn: today's or solid; 0 when it is not the cartridge's kind */
/* rinkArt.js NEAR_MISS (Abdul 12-14): stray cartridge pixels changed so a cell reuses a tile the rink already has (the
 * ROM's VRAM room); the same here so both draw the same picture: x, y, the cartridge's colour, the new colour */
static const uint16_t NEAR_N[][4] = {
    { 136, 79, 0xCCC, 0xEEE }, { 247, 79, 0x88E, 0xEEC }, { 216, 80, 0xEEC, 0x64C }, { 88, 88, 0xCCC, 0xEEC },
    { 264, 104, 0xAAC, 0xCCC }, { 321, 381, 0xEEC, 0xCCC }, { 135, 655, 0x64C, 0xEEC }, { 136, 656, 0x88E, 0xEEC },
    { 247, 656, 0x88E, 0xEEC }, { 189, 671, 0x444, 0x666 }, { 199, 675, 0x0, 0x222 }, { 264, 96, 0xEEE, 0xEEC },
    { 288, 96, 0xEEE, 0xEEC }, { 328, 176, 0xAAA, 0xCCC }, { 328, 464, 0xAAA, 0xCCC }, { 184, 399, 0xEA8, 0xEEC },
    { 199, 399, 0xEA8, 0xEEC }, { 184, 135, 0x88E, 0xEC8 }, { 199, 135, 0x88E, 0xEC8 }, { 184, 600, 0x88E, 0xEC8 },
    { 199, 600, 0x88E, 0xEC8 }, { 134, 669, 0x444, 0x666 }, { 135, 671, 0x0, 0x444 }, { 206, 669, 0x444, 0x666 },
    { 207, 671, 0x0, 0x444 }, { 160, 675, 0x222, 0x0 }, { 161, 675, 0x222, 0x0 }, { 232, 675, 0x222, 0x0 },
    { 233, 675, 0x222, 0x0 }, { 159, 3, 0x222, 0x0 }, { 159, 4, 0x444, 0x0 }, { 159, 11, 0x222, 0x0 },
    { 159, 12, 0x444, 0x0 }, { 159, 19, 0x222, 0x0 }, { 159, 20, 0x444, 0x0 }, { 159, 27, 0x222, 0x0 },
    { 159, 28, 0x444, 0x0 }, { 105, 673, 0x0, 0x222 }, { 111, 675, 0x222, 0x0 }, { 182, 673, 0x0, 0x222 },
    { 176, 675, 0x222, 0x0 }, { 254, 673, 0x0, 0x222 }, { 248, 675, 0x222, 0x0 }, { 278, 673, 0x0, 0x222 },
    { 272, 675, 0x222, 0x0 }, { 329, 190, 0xCCC, 0x2AC }, { 328, 191, 0xCCC, 0x2AC }, { 329, 222, 0xCCC, 0x2AC },
    { 328, 223, 0xCCC, 0x2AC }, { 329, 478, 0xCCC, 0x2AC }, { 328, 479, 0xCCC, 0x2AC }, { 329, 510, 0xCCC, 0x2AC },
    { 328, 511, 0xCCC, 0x2AC }, { 329, 574, 0xCCC, 0x2AC }, { 328, 575, 0xCCC, 0x2AC },
};
static const uint16_t NEAR_R[][4] = {
    { 136, 79, 0xCCC, 0xEEE }, { 247, 79, 0x88E, 0xEEC }, { 216, 80, 0xEEC, 0x64C }, { 88, 88, 0xCCC, 0xEEC },
    { 264, 104, 0xAAC, 0xCCC }, { 135, 655, 0x64C, 0xEEC }, { 136, 656, 0x88E, 0xEEC }, { 247, 656, 0x88E, 0xEEC },
    { 189, 671, 0x444, 0x666 }, { 264, 96, 0xEEE, 0xEEC }, { 288, 96, 0xEEE, 0xEEC }, { 328, 176, 0xAAA, 0xCCC },
    { 328, 464, 0xAAA, 0xCCC }, { 184, 399, 0xEA8, 0xEEC }, { 199, 399, 0xEA8, 0xEEC }, { 184, 135, 0x88E, 0xEC8 },
    { 199, 135, 0x88E, 0xEC8 }, { 184, 600, 0x88E, 0xEC8 }, { 199, 600, 0x88E, 0xEC8 }, { 134, 669, 0x444, 0x666 },
    { 135, 671, 0x0, 0x444 }, { 206, 669, 0x444, 0x666 }, { 207, 671, 0x0, 0x444 }, { 159, 3, 0x222, 0x0 },
    { 159, 4, 0x444, 0x0 }, { 159, 11, 0x222, 0x0 }, { 159, 12, 0x444, 0x0 }, { 159, 19, 0x222, 0x0 },
    { 159, 20, 0x444, 0x0 }, { 159, 27, 0x222, 0x0 }, { 159, 28, 0x444, 0x0 }, { 329, 190, 0xCCC, 0x2AC },
    { 328, 191, 0xCCC, 0x2AC }, { 329, 222, 0xCCC, 0x2AC }, { 328, 223, 0xCCC, 0x2AC }, { 329, 478, 0xCCC, 0x2AC },
    { 328, 479, 0xCCC, 0x2AC }, { 329, 510, 0xCCC, 0x2AC }, { 328, 511, 0xCCC, 0x2AC }, { 329, 574, 0xCCC, 0x2AC },
    { 328, 575, 0xCCC, 0x2AC },
};
static int redraw(uint32_t jim, int reverse, int modern, int solid, struct pic *out)
{
    const uint8_t *j = rom_ptr(jim);
    uint32_t po = rd32b(j), mo = rd32b(j + 4);
    D.jim = j;
    D.nt = rd16b(j + 8);
    D.tiles = j + 10;
    for (int i = 0; i < 64; i++) D.pal[i] = rd16b(j + po + 2 * i);
    D.map = j + mo;
    D.w = rd16b(D.map);
    if (D.w != 48 || rd16b(D.map + 2) < RINK_ROWS || D.nt < 300) return 0;
    D.W = D.w * 8; D.H = RINK_ROWS * 8;
    D.crest0 = D.nt - 24;
    D.keep_last = reverse ? 277 : 274;
    D.iceLine = (mapw(cell_of(192, 200)) >> 13) & 3;
    int lut[0x1000];
    for (int i = 0; i < 0x1000; i++) lut[i] = -1;
    for (int i = 15; i >= 0; i--) lut[D.pal[D.iceLine * 16 + i] & 0xFFF] = i;   /* (the first entry of a colour) */
    static const uint16_t need[6] = { ICE, RED, LRED, CB1, CB2, BLUE };
    for (int i = 0; i < 6; i++) if (lut[need[i]] < 0) return 0;
    long n = (long)D.W * D.H;
    D.img = malloc(sizeof *D.img * (size_t)n);
    D.src = malloc(sizeof *D.src * (size_t)n);
    D.changed = calloc((size_t)(RINK_ROWS * D.w), 1);
    for (int cy = 0; cy < RINK_ROWS; cy++)
        for (int cx = 0; cx < D.w; cx++) {
            uint16_t v = mapw(cy * D.w + cx);
            int t = v & 0x7FF, pl = (v >> 13) & 3;
            for (int i = 0; i < 64; i++) {
                int x = i & 7, y = i >> 3;
                int c = t < D.nt ? tile_px(t, (v & 0x800) ? 7 - x : x, (v & 0x1000) ? 7 - y : y) : 0;
                D.img[(cy * 8 + y) * D.W + cx * 8 + x] = D.pal[pl * 16 + c];
            }
        }
    memcpy(D.src, D.img, sizeof *D.img * (size_t)n);
    uint16_t CREASE = CB2;
    /* 1. the cartridge's own markings, solid instead of dithered (today's alone keeps the cartridge's dotted ones) */
    for (int m = 0; solid && m < 2; m++) {
        int mir = m ? 735 : 0;                                   /* (mirror: y to 2 MID - y) */
#define MY(y) (m ? mir - (y) : (y))
        undither(MY(105), LRED, RED, 0, 0);                      /* goal line: red / light red */
        undither_streaks = 0;                                    /* its soft edges: solid pink (Abdul 12-14) */
        undither(MY(104), LGREY, PINK, LRED, PINK);
        undither(MY(106), LGREY, PINK, LRED, PINK);
        undither_streaks = 1;
        for (int x = 1; x < D.W - 1; x++) {                      /* a lone 1 px streak crossing on the red row goes red */
            long i = (long)MY(105) * D.W + x;
            if ((D.src[i] == PINK || D.src[i] == LGREY) && D.src[i - 1] == RED && D.src[i + 1] == RED) set(x, MY(105), RED);
        }
        undither(MY(281), CB1, BLUE, 0, 0);                      /* blue line: blue / light blue */
        undither(MY(282), CB1, BLUE, 0, 0);
        undither(MY(283), CB1, BLUE, 0, 0);
    }
    if (solid) {
        undither(366, LRED, RED, 0, 0); undither(369, LRED, RED, 0, 0);   /* red line: its two solid rows */
        undither(367, LRED, RED, 0, 0); undither(368, LRED, RED, 0, 0);   /* the bars between its windows */
        undither(365, LGREY, PINK, 0, 0); undither(370, LGREY, PINK, 0, 0);   /* its soft edges */
    }
    /* a glimmer streak goes straight through a red line: on the line's rows it keeps the streak's own width (where the streak
     * above the line and the one below meet; '/' streaks); the other greys on the line take the line's colour */
    static const int XROWS[2][2] = { { 104, 106 }, { 629, 631 } };   /* (not the centre line: its starbursts stay the cartridge's) */
    for (int k = 0; solid && k < 2; k++) line_cross(XROWS[k][0], XROWS[k][1]);
    /* Abdul's hand fixes (12-14, his edit of the undithered today's rink): grey left on the centre red line's soft edge rows
     * where a ring or the penalty-box line meets it turns pink (red where the ring itself crosses); the blue lines' soft edges
     * take their light blue where a lone reflection grey broke them. Normal-angle pixels; reverse = x -> 383 - x, y -> 735 - y */
    static const int RED_FIX[12][3] = { { 152, 365, PINK }, { 231, 365, PINK }, { 295, 365, PINK }, { 319, 365, PINK },
        { 320, 365, PINK }, { 296, 365, RED }, { 231, 370, PINK }, { 295, 370, PINK }, { 319, 370, PINK }, { 320, 370, PINK },
        { 296, 370, RED }, { 0, 0, 0 } };
    for (int k = 0; solid && RED_FIX[k][1]; k++) {
        int x = reverse ? 383 - RED_FIX[k][0] : RED_FIX[k][0], y = reverse ? 735 - RED_FIX[k][1] : RED_FIX[k][1];
        if (at(x, y) == LGREY) dput(x, y, (uint16_t)RED_FIX[k][2]);
    }
    static const int BROWS[4] = { 280, 284, 451, 455 };
    for (int k = 0; solid && k < 4; k++)
        for (int x = 1; x < D.W - 1; x++)
            if (at(x, BROWS[k]) == 0xAAA && at(x - 1, BROWS[k]) == CB2 && at(x + 1, BROWS[k]) == CB2) dput(x, BROWS[k], CB2);
    for (int m = 0, mir = 735; solid && m < 2; m++)              /* crease and net floor: one blue */
        for (int y = 90; y <= 141; y++)
            for (int x = 140; x < 244; x++) { int yy = MY(y); if (at(x, yy) == CB1 || at(x, yy) == CB2) set(x, yy, CREASE); }
#undef MY
    static const double DOTX[2] = { 119.5, 263.5 }, DOTY[2] = { MID - 208, MID + 208 };
    if (solid) {
        for (int a = 0; a < 2; a++)
            for (int b = 0; b < 2; b++) {
                double dx = DOTX[b], dy = DOTY[a];
                rub((int)floor(dx - OA - 9), (int)floor(dy - OB - 2), (int)ceil(dx + OA + 9), (int)ceil(dy + OB + 2), is_red, 1, dx, dy);
                circle(dx, dy, OA, OB, RED, LRED, OK_NONE, 0, 0);
                hashes(dx, dy, OA, OB);
                shoulders(dx, dy, LRED);
            }
        if (!modern) { crease(-1, 0, CREASE); crease(1, 0, CREASE); }
        rub(140, (int)(MID - 36), 243, (int)(MID + 36), is_blue, 2, 0, 0);      /* the centre circle */
        circle(CX, MID, OA, OB, BLUE, CB1, OK_NOTMID, 0, 0);
        shoulders(CX, MID, CB1);
        ring_diagonals();
        int side = 0;                                            /* the referee's crease at the penalty boxes */
        for (int x = 280; x < 330; x++) if (D.src[345 * D.W + x] == RED) side = 1;
        for (int x = 54; x < 104; x++) if (D.src[345 * D.W + x] == RED) side = -1;
        if (side) {
            double ex = side > 0 ? 327 : 56;
            int x0 = side > 0 ? 292 : 59, x1 = side > 0 ? 324 : 91;
            rub(x0, 343, x1, 392, is_red, 3, side, 0);
            circle(ex, MID, 31.5, 23.5, RED, LRED, OK_REFBOX, x0, x1);
        }
    }
    /* 2. today's markings (the circles stay the cartridge's size); the trapezoid runs to the boards: at the far end through the
     * boards' reflection to the yellow kick plate, at the near end on the ice under the glass (rinkArt.js at its rinkLevel 0) */
    double reach_far[2] = { 0, 0 };
    if (modern)
        for (int sgn = -1; sgn <= 1; sgn += 2) {
            double gy = MID + sgn * 262, dy = MID + sgn * 208;
            for (int b = 0; b < 2; b++)
                for (int sx = -1; sx <= 1; sx += 2)
                    for (int sy = -1; sy <= 1; sy += 2) {             /* the L marks */
                        double x = DOTX[b] + sx * 7.5, y = dy + sy * 3.5;
                        for (int k = 0; k < 12; k++) set(x, y + sy * k, RED);
                        for (int k = 0; k < 9; k++) set(x + sx * k, y, RED);
                    }
            if (solid) crease(sgn, NET + 3, CREASE); else crease_cut(sgn, NET + 3);   /* a foot outside each post */
            crease_stubs(sgn, NET + 3, solid);
            double T0 = NET + 25.5, slope = 9.5 / 28;
            for (int sx = -1; sx <= 1; sx += 2) {                 /* the trapezoid */
#define LINEX(yy) (CX + sx * (T0 + slope * (sgn * ((yy) - gy) - 2)))
                double k;
                if (sgn < 0) {
                    int kk = 2;
                    for (; kk < 60; kk++) {
                        int y = jsround(gy + sgn * kk);
                        uint16_t c = D.src[y * D.W + jsround(LINEX(y))];
                        if (!(is_ice(c) || c == LGREY || c == AAA || is_red(c))) break;
                    }
                    k = reach_far[sx > 0] = kk - 1;
                } else k = reach_far[sx > 0];
                double yend = gy + sgn * (k + 0.5), y0 = gy + sgn * 2;
                double s[4] = { LINEX(y0), y0, LINEX(yend), yend }, p[1] = { sgn < 0 };
                double xlo = s[0] < s[2] ? s[0] : s[2], xhi = s[0] < s[2] ? s[2] : s[0];
                double ylo = gy < yend ? gy : yend, yhi = gy < yend ? yend : gy;
                cover((int)floor(xlo) - 2, (int)floor(ylo) - 1, (int)ceil(xhi) + 2, (int)ceil(yhi) + 1, near_seg, s, put_trap, p);
#undef LINEX
            }
        }
    {
        const uint16_t (*nm)[4] = reverse ? NEAR_R : NEAR_N;
        int nn = reverse ? (int)(sizeof NEAR_R / sizeof *NEAR_R) : (int)(sizeof NEAR_N / sizeof *NEAR_N);
        for (int i = 0; i < nn; i++) if (at(nm[i][0], nm[i][1]) == nm[i][2]) dput(nm[i][0], nm[i][1], nm[i][3]);
    }
    /* back to the picture: a redrawn cell's pixels (its glimmer streaks and starbursts kept: they run through the markings) */
    out->w = D.w; out->W = D.W; out->H = D.H; out->map = D.map;
    out->idx = malloc((size_t)n);
    memset(out->idx, 0xFF, (size_t)n);
    long cells = 0;
    for (int c = 0; c < RINK_ROWS * D.w; c++) {
        if (!D.changed[c]) continue;
        cells++;
        int x0 = (c % D.w) * 8, y0 = c / D.w * 8;
        for (int i = 0; i < 64; i++) {
            long q = (long)(y0 + (i >> 3)) * D.W + x0 + (i & 7);
            uint16_t col = D.img[q];
            if (col != D.src[q] && lut[col & 0xFFF] >= 0) out->idx[q] = (uint8_t)lut[col & 0xFFF];
        }
    }
    free(D.img); free(D.src); free(D.changed);
    if (getenv("RINKLINES_LOG")) fprintf(stderr, "rink lines: %s rink, %s: %ld cells redrawn\n", reverse ? "reverse" : "normal", modern ? (solid ? "today's" : "today's dotted") : "solid", cells);
    return 1;
}

static const struct pic *pic_now(void)
{
    int rev = frame_reverse() != 0, k = on - 1;                 /* (0 solid, 1 today's, 2 today's dotted) */
    if (!built[rev][k]) {
        built[rev][k] = 1;
        if (!redraw(rev ? ART(RevRinkTilelist) : ART(Rinktilelist), rev, k >= 1, k <= 1, &P[rev][k])) P[rev][k].idx = NULL;
    }
    return P[rev][k].idx ? &P[rev][k] : NULL;
}

/* ---- the picture ---- */
static uint16_t vword(const mdrt_vdp *v, uint32_t a) { a &= 0xFFFE; return (uint16_t)(v->s.vram[a] << 8 | v->s.vram[a + 1]); }
static int tpx(const mdrt_vdp *v, uint16_t e, int x, int y)
{
    if (e & 0x0800) x = 7 - x;
    if (e & 0x1000) y = 7 - y;
    uint8_t b = v->s.vram[((uint32_t)(e & 0x7FF) << 5) + (uint32_t)(y << 2) + (uint32_t)(x >> 1)];
    return (x & 1) ? (b & 0xF) : (b >> 4);
}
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
            if (tpx(v, (uint16_t)((attr & 0x7FF) + (dx >> 3) * ch + (dy >> 3)), dx & 7, dy & 7)) return 1;
        }
        link = v->s.vram[(o + 3) & 0xFFFF] & 0x7F;
        if (!link) break;
    }
    return 0;
}

void rinklines_cols(const mdrt_vdp *v, uint32_t *pic, int pitch, int x0, int x1, int h, int fr,
                    uint32_t (*want_of)(const mdrt_vdp *, int), uint32_t (*put)(uint32_t))
{
    if (!on || !v || !frame_rink(FRAME_RINK_OVERHEAD) || h > 240) return;
    if (ext_rink_drawn()) return;                        /* (an extension's own rink picture: native/ext.h) */
    const struct pic *P1 = pic_now();
    if (!P1) return;
    static const int cells[4] = { 32, 64, 32, 128 };
    int pw = cells[v->s.reg[16] & 3] * 8, ph = cells[(v->s.reg[16] >> 4) & 3] * 8;
    uint32_t table = (uint32_t)(v->s.reg[4] & 7) << 13;
    int h40 = (v->s.reg[12] & 0x81) != 0, hp = (v->s.reg[17] & 0x1F) * 16, vp = (v->s.reg[18] & 0x1F) * 8;
    uint32_t atab = (uint32_t)(v->s.reg[2] & 0x38) << 10, wt = (uint32_t)(v->s.reg[3] & (h40 ? 0x3C : 0x3E)) << 10;
    int vsb = v->s.vsram[1] & 0x7FF, vsa = v->s.vsram[0] & 0x7FF;
    for (int y = 0; y < h; y++) {
        int mode = v->s.reg[11] & 3;
        uint32_t hs = ((uint32_t)(v->s.reg[13] & 0x3F) << 10) + (uint32_t)(mode == 3 ? y * 4 : mode == 2 ? (y & ~7) * 4 : 0);
        int hsa = (int16_t)(vword(v, hs) << 6) >> 6, hsb = (int16_t)(vword(v, hs + 2) << 6) >> 6;
        int my = ((y + vsb - REDLINE + 1024) & 2047) - 1024 + MAP_RED;   /* (the map's row: the red line's row on, as benchfloor.c counts) */
        if (my < 0 || my >= P1->H) continue;
        int py = (y + vsb) & (ph - 1);
        for (int x = x0; x < x1; x++) {
            int px = (x - hsb) & (pw - 1);
            if (px >= P1->W) continue;
            uint8_t ni = P1->idx[(long)my * P1->W + px];
            if (ni == 0xFF) continue;
            uint16_t e = vword(v, table + (uint32_t)(((py >> 3) * (pw >> 3) + (px >> 3)) << 1));
            if ((e & 0x1FFF) != (rd16b(P1->map + 4 + 2 * ((my >> 3) * P1->w + (px >> 3))) & 0x1FFF)) continue;   /* (not the map's cell) */
            int c = tpx(v, e, px & 7, py & 7), b = c ? ((e >> 13) & 3) << 4 | c : 0, bpri = e >> 15;
            uint32_t *d = &pic[(long)y * pitch + x];
            uint32_t want = want_of ? want_of(v, b ? b : v->s.reg[7] & 0x3F) : 0xFF000000u | mdrt_vdp_rgb(v->s.cram[b ? b : v->s.reg[7] & 0x3F], MDRT_RGB_GPGX);
            if ((*d | 0xFF000000u) != (want | 0xFF000000u)) continue;   /* (the picture shows something else: a man, an overlay) */
            if (fr) {                                    /* (plane A over plane B there: the window's or the plane's own pixel) */
                int inh = (v->s.reg[17] & 0x80) ? x >= hp : x < hp, inv = (v->s.reg[18] & 0x80) ? y >= vp : y < vp, ca;
                uint16_t ea;
                if (x >= 0 && (inh || inv)) ea = vword(v, wt + (uint32_t)(((y >> 3) * (h40 ? 64 : 32) + (x >> 3)) << 1)), ca = tpx(v, ea, x & 7, y & 7);
                else {
                    int ax = (x - hsa) & (pw - 1), ay = (y + vsa) & (ph - 1);
                    ea = vword(v, atab + (uint32_t)(((ay >> 3) * (pw >> 3) + (ax >> 3)) << 1)); ca = tpx(v, ea, ax & 7, ay & 7);
                }
                if (ca && (ea >> 15) >= bpri) continue;
            }
            if (sprite_at(v, x, y)) continue;            /* (a sprite of the same colour over it) */
            int nb = (((e >> 13) & 3) << 4) | ni;
            uint32_t col = want_of ? want_of(v, nb) : 0xFF000000u | mdrt_vdp_rgb(v->s.cram[nb], MDRT_RGB_GPGX);
            *d = put ? put(col) : col;
        }
    }
}

/* (RINKLINES_CAL, testing: how many of the screen's plane B pixels match the cartridge's picture at each row offset) */
static void calibrate(const mdrt_vdp *v, int w, int h)
{
    static int done;
    if (done || !frame_rink(FRAME_RINK_OVERHEAD) || frame_reverse()) return;
    const uint8_t *j = rom_ptr(ART(Rinktilelist));
    uint32_t po = rd32b(j), mo = rd32b(j + 4);
    const uint8_t *map = j + mo, *tiles = j + 10;
    int mw = rd16b(map);
    static const int cells[4] = { 32, 64, 32, 128 };
    int pw = cells[v->s.reg[16] & 3] * 8, ph = cells[(v->s.reg[16] >> 4) & 3] * 8;
    uint32_t table = (uint32_t)(v->s.reg[4] & 7) << 13;
    int vsb = v->s.vsram[1] & 0x7FF;
    int hits[9] = { 0 }, tot = 0;
    for (int y = 0; y < h; y++) {
        uint32_t hs = ((uint32_t)(v->s.reg[13] & 0x3F) << 10) + 2;
        int hsb = (int16_t)(vword(v, hs) << 6) >> 6;
        int py = (y + vsb) & (ph - 1);
        for (int x = 0; x < w; x++) {
            int px = (x - hsb) & (pw - 1);
            if (px >= mw * 8) continue;
            uint16_t e = vword(v, table + (uint32_t)(((py >> 3) * (pw >> 3) + (px >> 3)) << 1));
            int c = tpx(v, e, px & 7, py & 7);
            uint16_t col = v->s.cram[((e >> 13) & 3) * 16 + c] & 0xEEE;
            tot++;
            for (int k = 0; k < 9; k++) {
                int my = ((y + vsb - REDLINE + 1024) & 2047) - 1024 + MAP_RED + k - 4;
                if (my < 0 || my >= RINK_ROWS * 8) continue;
                uint16_t mv = rd16b(map + 4 + 2 * ((my >> 3) * mw + (px >> 3)));
                int tx = px & 7, ty = my & 7;
                if (mv & 0x800) tx = 7 - tx;
                if (mv & 0x1000) ty = 7 - ty;
                uint8_t bb = tiles[(mv & 0x7FF) * 32 + ty * 4 + (tx >> 1)];
                int mc = (tx & 1) ? (bb & 15) : (bb >> 4);
                uint16_t mcol = rd16b(j + po + 2 * (((mv >> 13) & 3) * 16 + mc)) & 0xEEE;
                hits[k] += mcol == col;
            }
        }
    }
    if (tot < 1000) return;
    done = 1;
    fprintf(stderr, "rink lines: calibrate %d pixels:", tot);
    for (int k = 0; k < 9; k++) fprintf(stderr, " %+d:%d", k - 4, hits[k]);
    fprintf(stderr, "\n");
}

void rinklines_present(const mdrt_vdp *v, uint32_t *pic, int w, int h, int pitch)
{
    if (getenv("RINKLINES_CAL")) calibrate(v, w, h);
    rinklines_cols(v, pic, pitch, 0, w, h, 1, NULL, NULL);
}
