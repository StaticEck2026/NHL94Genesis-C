/* The NHL 92 score box's logos (RULE_SCORE92, mods/scorebox92/scorebox92.c draws them): a team's logo made 16 x 16, full colour over black,
 * as the NHL 94 Genesis ROM's scorebox92 mod makes it at build (its scoreBox92.js crestShrink, the same sums here).
 *
 * Where the logo comes from, as the ROM's build takes it:
 *   the roster set's logo for black (art/logos/dark/ABBR.png), else its full-colour logo (art/logos/rgba), else its own logo
 *   (art/logos/ABBR.png, in its logo colours), else the cartridge team's (its art team's): the NHL's 1993-94 logos, already made
 *   16 x 16 (mods/scorebox92/host/score92_logos.inc), or for the all-star teams the cartridge's own logo, made small here.
 *
 * crestShrink: the logo fitted by its outline into 15 of the 16 pixels, sampled 8 x 8 a pixel (bilinear, its alpha
 * premultiplied, in linear light) and averaged, over black. A logo whose edge is mostly near black gets a grey rim, and is then
 * fitted into 14, so the rim stays round. Then a light sharpening. */
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "native.h"
#include "rom.h"
#include "rosters.h"
#include "rules.h"

#include "score92_logos.inc"

#define PAR_H32 (8.0 / 7.0)   /* the 256-wide mode's pixel aspect, width / height (scoreBox92.js PAR_H32) */

static double lin(int c) { double v = c / 255.0; return v <= 0.04045 ? v / 12.92 : pow((v + 0.055) / 1.055, 2.4); }
static int srgb(double v)
{
    if (v < 0) v = 0;
    if (v > 1) v = 1;
    long r = lround((v <= 0.0031308 ? v * 12.92 : 1.055 * pow(v, 1 / 2.4) - 0.055) * 255);
    return r < 0 ? 0 : r > 255 ? 255 : (int)r;
}

/* the logo (argb, w x h) fitted into inner of n x n pixels; *rim: whether it got the rim (rim_ok 0: never). out: n*n RGB */
static void shrink_at(const uint32_t *argb, int w, int h, int n, int inner, int rim_ok, uint8_t *out, int *rim)
{
    enum { SS = 8 };
    int G = n * SS;
    double *pm = calloc((size_t)w * h * 4, sizeof *pm), *g = calloc((size_t)G * G * 4, sizeof *g);
    double *m = calloc((size_t)G * G, sizeof *m), *tmp = calloc((size_t)G * G, sizeof *tmp);
    int *rgb = calloc((size_t)n * n * 3, sizeof *rgb);
    *rim = 0;
    if (!pm || !g || !m || !tmp || !rgb) { memset(out, 0, (size_t)n * n * 3); goto done; }
    int x0 = w, x1 = -1, y0 = h, y1 = -1;
    for (int i = 0; i < w * h; i++) {
        double a = (double)(argb[i] >> 24) / 255;
        pm[i * 4] = lin(argb[i] >> 16 & 255) * a;
        pm[i * 4 + 1] = lin(argb[i] >> 8 & 255) * a;
        pm[i * 4 + 2] = lin(argb[i] & 255) * a;
        pm[i * 4 + 3] = a;
        if (a > 0) {
            int x = i % w, y = i / w;
            if (x < x0) x0 = x;
            if (x > x1) x1 = x;
            if (y < y0) y0 = y;
            if (y > y1) y1 = y;
        }
    }
    if (x1 < 0) { x0 = 0; x1 = w - 1; y0 = 0; y1 = h - 1; }
    /* side: logo pixels down the n rows; sidex = side * PAR_H32 across the n columns (the score box shows in the game's
     * 256-wide mode, whose pixels are 8:7 wide on a 4:3 screen: the logo is drawn narrower and looks round) */
    double lw = (x1 - x0 + 1) / PAR_H32, lh = y1 - y0 + 1;
    double side = (lw > lh ? lw : lh) * n / inner, sidex = side * PAR_H32, cx = (x0 + x1 + 1) / 2.0, cy = (y0 + y1 + 1) / 2.0;
    for (int j = 0; j < G; j++) {
        double Y = cy + ((j + 0.5) / G * side - side / 2) - 0.5, yi = floor(Y), fy = Y - yi;
        for (int i = 0; i < G; i++) {
            double X = cx + ((i + 0.5) / G * sidex - sidex / 2) - 0.5, xi = floor(X), fx = X - xi;
            double *o = g + (j * G + i) * 4;
            for (int dy = 0; dy < 2; dy++)
                for (int dx = 0; dx < 2; dx++) {
                    int xx = (int)xi + dx, yy = (int)yi + dy;
                    if (xx < 0 || yy < 0 || xx >= w || yy >= h) continue;
                    double wt = (dx ? fx : 1 - fx) * (dy ? fy : 1 - fy);
                    for (int k = 0; k < 4; k++) o[k] += wt * pm[(yy * w + xx) * 4 + k];
                }
        }
    }
#define A(x, y) ((x) < 0 || (y) < 0 || (x) >= G || (y) >= G ? 0.0 : g[((y) * G + (x)) * 4 + 3])
    int band = 0, dark = 0;                               /* (the rim: when most of its edge, opaque samples within 2 of a clear one, is near black) */
    for (int y = 0; y < G; y++)
        for (int x = 0; x < G; x++) {
            if (!(A(x, y) > 0.5)) continue;
            int near = 0;
            for (int dy = -2; dy <= 2 && !near; dy++)
                for (int dx = -2; dx <= 2; dx++) if (A(x + dx, y + dy) < 0.5) { near = 1; break; }
            if (!near) continue;
            band++;
            const double *o = g + (y * G + x) * 4;
            double a = o[3] > 1e-6 ? o[3] : 1e-6;
            if ((0.2126 * o[0] + 0.7152 * o[1] + 0.0722 * o[2]) / a < 0.06) dark++;
        }
    *rim = rim_ok && band && dark * 2 > band;
    if (*rim) {
        int r = (SS * 3 + 2) / 4;
        double grey = lin(190);
        for (int y = 0; y < G; y++)
            for (int x = 0; x < G; x++) {
                double v = 0;
                for (int d = -r; d <= r; d++) if (A(x + d, y) > v) v = A(x + d, y);
                tmp[y * G + x] = v;
            }
        for (int y = 0; y < G; y++)
            for (int x = 0; x < G; x++) {
                double v = 0;
                for (int d = -r; d <= r; d++) if (y + d >= 0 && y + d < G && tmp[(y + d) * G + x] > v) v = tmp[(y + d) * G + x];
                m[y * G + x] = v;
            }
        for (int i = 0; i < G * G; i++) {
            double k = (1 - g[i * 4 + 3]) * m[i] * 0.55;
            for (int c = 0; c < 3; c++) g[i * 4 + c] += k * grey;
            g[i * 4 + 3] += k;
        }
    }
#undef A
    for (int y = 0; y < n; y++)
        for (int x = 0; x < n; x++)
            for (int c = 0; c < 3; c++) {
                double s = 0;
                for (int j = 0; j < SS; j++) for (int i = 0; i < SS; i++) s += g[((y * SS + j) * G + x * SS + i) * 4 + c];
                rgb[(y * n + x) * 3 + c] = srgb(s / (SS * SS));
            }
#define AT(x, y, c) rgb[(((y) < 0 ? 0 : (y) >= n ? n - 1 : (y)) * n + ((x) < 0 ? 0 : (x) >= n ? n - 1 : (x))) * 3 + (c)]
    for (int y = 0; y < n; y++)                           /* (a little sharper: v + (v - its 3 x 3 blur) / 2, floored as the build's) */
        for (int x = 0; x < n; x++)
            for (int c = 0; c < 3; c++) {
                int b = 0;
                for (int dy = -1; dy <= 1; dy++) for (int dx = -1; dx <= 1; dx++) b += (dx ? 1 : 2) * (dy ? 1 : 2) * AT(x + dx, y + dy, c);
                int v = AT(x, y, c), d = v - (int)floor(b / 16.0), r = v + (int)floor(d / 2.0);
                out[(y * n + x) * 3 + c] = (uint8_t)(r < 0 ? 0 : r > 255 ? 255 : r);
            }
#undef AT
done:
    free(pm); free(g); free(m); free(tmp); free(rgb);
}

/* crestShrink: 15 of 16 pixels, 14 when it gets the rim; inner > 0: that size, rim_ok as given */
static void crest16(const uint32_t *argb, int w, int h, int inner, int rim_ok, uint8_t out[16 * 16 * 3])
{
    int rim;
    if (inner > 0) { shrink_at(argb, w, h, 16, inner, rim_ok, out, &rim); return; }
    shrink_at(argb, w, h, 16, 15, 1, out, &rim);
    if (rim) shrink_at(argb, w, h, 16, 14, 1, out, &rim);
}

/* what of colour bg joins the picture's edges: clear (the logo box behind a logo) */
static void clear_box(uint32_t *px, int w, int h)
{
    uint32_t bg = px[0];
    if (!(bg >> 24)) return;
    int *st = malloc(sizeof *st * (size_t)(w * h * 4 + 8)), n = 0;
    if (!st) return;
    for (int x = 0; x < w; x++) { st[n++] = x; st[n++] = (h - 1) * w + x; }
    for (int y = 0; y < h; y++) { st[n++] = y * w; st[n++] = y * w + w - 1; }
    while (n) {
        int i = st[--n];
        if (px[i] != bg) continue;
        px[i] = 0;
        int x = i % w, y = i / w;
        if (x > 0) st[n++] = i - 1;
        if (x < w - 1) st[n++] = i + 1;
        if (y > 0) st[n++] = i - w;
        if (y < h - 1) st[n++] = i + w;
    }
    free(st);
}

/* a logo bitmap of the game's (the cartridge's or the roster set's art) in team t's logo colours, its box cleared */
static int game_logo(uint16_t t, uint32_t out[ART_LOGO * ART_LOGO])
{
    const struct RosterTeam *T = rosters_team(t);
    struct romsrc s;
    uint8_t px[ART_LOGO * ART_LOGO];
    romsrc_game(&s);
    if (art_logo_at(&s, T->logo, px) < 0) return -1;
    for (int i = 0; i < ART_LOGO * ART_LOGO; i++) out[i] = px[i] ? 0xFF000000u | art_rgb(T->logo_colours[px[i] & 15]) : 0;
    clear_box(out, ART_LOGO, ART_LOGO);
    return 0;
}

int score92_logo(uint16_t team, uint8_t rgb[16 * 16 * 3])
{
    if (team >= ROSTERS_MAX) team = 0;
    const struct RosterTeam *T = rosters_team(team);
    uint16_t art = rosters_art(team);
    const uint32_t *dark = rosters_alt_logo(team, -1);   /* (the roster set's logo for black) */
    if (dark) { crest16(dark, ART_LOGO, ART_LOGO, 0, 1, rgb); return 0; }
    uint64_t gen;
    const struct rosters_full *F = rosters_full_colour(team, &gen);
    if (F && F->has_logo) { crest16(F->logo, ART_LOGO, ART_LOGO, 0, 1, rgb); return 0; }
    static uint32_t px[ART_LOGO * ART_LOGO];
    if (T->logo >= ROM_SIZE && game_logo(team, px) == 0) { crest16(px, ART_LOGO, ART_LOGO, 0, 1, rgb); return 0; }   /* (its own, art/logos) */
    if (art < SCORE92_BUNDLED) { memcpy(rgb, score92_bundled[art], 16 * 16 * 3); return 0; }
    if (game_logo(art, px) == 0) { crest16(px, ART_LOGO, ART_LOGO, 15, 0, rgb); return 0; }   /* (the all-star teams' boxy shields: no rim) */
    memset(rgb, 0, 16 * 16 * 3);
    return -1;
}

/* ---- the logos in full colour (score92color.h) --------------------------------------------------------------------------------
 * Abdul 2026-12-14 ("why isn't native using native scorebox logo"): the game's logo is the full-colour one snapped to the
 * Genesis's palette lines, a line for each 8 x 8 tile, so a colour no line has is lost (Florida's navy and tan). Here the game's
 * tiles are found where the screen shows them (their own place in VRAM, and the same bytes there as made) and the full-colour
 * picture's pixel goes there instead. Its fade: the game's colours on the screen against the ones the tiles were given. */
#include "score92color.h"
#include "wide.h"

static int full_on;
void score92_full_set(int on) { __atomic_store_n(&full_on, on, __ATOMIC_RELAXED); }
int score92_full_on(void) { return __atomic_load_n(&full_on, __ATOMIC_RELAXED); }

static struct made { int ok, first; uint8_t tiles[128]; uint16_t attrs[4]; uint8_t rgb[16 * 16 * 3], shown[16 * 16 * 3]; } made_now[2];
static char made_lock;
static void lock(void) { while (__atomic_test_and_set(&made_lock, __ATOMIC_ACQUIRE)) {} }
static void unlock(void) { __atomic_clear(&made_lock, __ATOMIC_RELEASE); }

void score92_made(int side, int first, const uint8_t rgb[16 * 16 * 3], const uint8_t tiles[128], const uint16_t attrs[4],
                  const uint8_t shown[16 * 16 * 3])
{
    if (side < 0 || side > 1) return;
    lock();
    struct made *M = &made_now[side];
    if (first >= 0) M->first = first;
    else if (!M->ok) M->first = -1;
    memcpy(M->rgb, rgb, sizeof M->rgb);
    memcpy(M->tiles, tiles, sizeof M->tiles);
    memcpy(M->attrs, attrs, sizeof M->attrs);
    memcpy(M->shown, shown, sizeof M->shown);
    M->ok = 1;
    unlock();
}

static uint16_t vword(const mdrt_vdp *v, uint32_t a) { a &= 0xFFFE; return (uint16_t)(v->s.vram[a] << 8 | v->s.vram[a + 1]); }

/* plane's map entry at its cell (cx, cy) */
static uint16_t entry(const mdrt_vdp *v, int plane, int cx, int cy)
{
    static const int cells[4] = { 32, 64, 32, 128 };
    int pw = cells[v->s.reg[16] & 3], ph = cells[(v->s.reg[16] >> 4) & 3], w = pw, h = ph;
    uint32_t base;
    if (plane == WIDE_FROM_A) base = (uint32_t)(v->s.reg[2] & 0x38) << 10;
    else if (plane == WIDE_FROM_B) base = (uint32_t)(v->s.reg[4] & 7) << 13;
    else {
        int wide = mdrt_vdp_width(v) == 320;
        base = wide ? (uint32_t)(v->s.reg[3] & 0x3C) << 10 : (uint32_t)(v->s.reg[3] & 0x3E) << 10;
        w = wide ? 64 : 32; h = 32;
    }
    cx = (cx % w + w) % w;
    cy = (cy % h + h) % h;
    return vword(v, base + (uint32_t)(cy * w + cx) * 2);
}

void score92_present(const mdrt_vdp *v, uint32_t *pic, int w, int h, int pitch)
{
    if (!score92_full_on() || rules[RULE_SCORE92] != 1 || !(v->s.reg[1] & 0x40)) return;
    static struct made M[2];
    lock();
    memcpy(M, made_now, sizeof M);
    unlock();
    int any = 0;
    for (int s = 0; s < 2; s++) {                         /* (its tiles where it put them, and still as it made them) */
        if (!M[s].ok || M[s].first < 0 || (M[s].first + 4) * 32 > 0x10000 || memcmp(v->s.vram + 32 * M[s].first, M[s].tiles, 128)) M[s].ok = 0;
        any |= M[s].ok;
    }
    if (!any) return;
    if (w > 320) w = 320;
    if (h > 240) h = 240;
    enum { MAXPX = 2 * 16 * 16 * 2 };
    static struct { uint32_t *o; int s, at; } hit[MAXPX];
    int n = 0;
    long cur[2][3] = { { 0 } }, was[2][3] = { { 0 } };
    static uint8_t idx[WIDE_MAX_W];
    static uint32_t at[WIDE_MAX_W];
    for (int y = 0; y < h; y++) {
        wide_line_at(v, y, idx, at);
        for (int x = 0; x < w && n < MAXPX; x++) {
            int p = WIDE_AT_PLANE(at[x]);
            if (!p) continue;                             /* (a sprite or the backdrop: not the logo) */
            int px = WIDE_AT_X(at[x]), py = WIDE_AT_Y(at[x]);
            uint16_t e = entry(v, p, px >> 3, py >> 3);
            int c = e & 0x7FF;
            for (int s = 0; s < 2; s++) {
                int t = c - M[s].first;
                if (!M[s].ok || t < 0 || t > 3 || (e & 0x6000) != (M[s].attrs[t] & 0x6000)) continue;
                int u = px & 7, r = py & 7;
                if (e & 0x800) u = 7 - u;
                if (e & 0x1000) r = 7 - r;
                int a = ((t >> 1) * 8 + r) * 16 + (t & 1) * 8 + u;
                uint32_t *o = &pic[y * pitch + x];
                for (int k = 0; k < 3; k++) { cur[s][k] += (int)(*o >> (16 - 8 * k) & 255); was[s][k] += M[s].shown[a * 3 + k]; }
                hit[n].o = o; hit[n].s = s; hit[n].at = a; n++;
                break;
            }
        }
    }
    int f[2][3];                                          /* (the game's fade: its colours now against those the tiles were given) */
    for (int s = 0; s < 2; s++) {
        long ct = cur[s][0] + cur[s][1] + cur[s][2], wt = was[s][0] + was[s][1] + was[s][2];
        for (int k = 0; k < 3; k++) {
            long q = was[s][k] ? cur[s][k] * 256 / was[s][k] : wt ? ct * 256 / wt : 256;
            f[s][k] = q > 256 ? 256 : (int)q;
        }
    }
    for (int i = 0; i < n; i++) {
        const uint8_t *q = M[hit[i].s].rgb + hit[i].at * 3;
        const int *k = f[hit[i].s];
        *hit[i].o = 0xFF000000u | (uint32_t)(q[0] * k[0] / 256) << 16 | (uint32_t)(q[1] * k[1] / 256) << 8 | (uint32_t)(q[2] * k[2] / 256);
    }
}
