/* Team logos and centre ice in full colour (logocolor.h). Abdul 2026-11-28: the logos at the game's own resolution, in as many
 * colours as they need, blended into whatever they are on (the setup screen's white, the ice).
 *
 * The game draws the roster set's 16-colour logo and centre ice as it always has (the vanilla game is untouched). Each frame,
 * the characters in video RAM are matched against the tiles of every team's logo and centre ice the roster set has in full
 * colour (each of the 4 ways a tile can be flipped: the rink's map flips some of its centre ice tiles). Where a plane shows one
 * of those characters, the pixel the full-colour picture has at that place goes on the screen instead of the game's: when the
 * game's own pixel there is the colour index the tile has (so the picture is really there, in its own palette line), blended
 * over what is behind the picture (its clear pixels' colour as this frame shows it: white on the setup screen, the ice, white
 * ice too) and darkened as the background is darkened (the game's fades). */
#include <stdlib.h>
#include <string.h>
#include "native.h"
#include "logocolor.h"
#include "wide.h"
#include "pcspr.h"
#include "game.h"
#include "symbols_gen.h"

enum { KIND_LOGO, KIND_ICE };
struct tile { uint8_t kind, flip, cx, cy; uint16_t team; uint64_t key; };   /* one of a picture's tiles, flipped flip (1 h, 2 v) */

static struct tile *tiles;           /* every full-colour picture's tiles, each of its 4 flips, sorted by key */
static int ntiles;
static uint64_t known_gen = ~0ull;
static int known_any;
static int on;                       /* (the options: 1 the logos, logocolor_set; 2 the centre ice, logocolor_ice; 4 its arena text; 8 its red line) */

static void set_bit(int bit, int v) { if (v) __atomic_or_fetch(&on, bit, __ATOMIC_RELAXED); else __atomic_and_fetch(&on, ~bit, __ATOMIC_RELAXED); }
void logocolor_set(int v) { set_bit(1, v); }
void logocolor_ice(int v) { set_bit(2, v); }
void logocolor_ice_text(int v) { set_bit(4, v); }
void logocolor_ice_line(int v) { set_bit(8, v); }

static uint64_t key_of(const uint8_t b[32])
{
    uint64_t h = 1469598103934665603ull;
    for (int i = 0; i < 32; i++) h = (h ^ b[i]) * 1099511628211ull;
    return h;
}

/* the 4bpp tile (VRAM order) of cell cx, cy of px (w wide), flipped flip */
static void tile_of(const uint8_t *px, int w, int cx, int cy, int flip, uint8_t out[32])
{
    for (int y = 0; y < 8; y++)
        for (int x = 0; x < 8; x += 2) {
            int sx0 = flip & 1 ? 7 - x : x, sx1 = flip & 1 ? 6 - x : x + 1, sy = flip & 2 ? 7 - y : y;
            int a = px[(cy * 8 + sy) * w + cx * 8 + sx0] & 15, b = px[(cy * 8 + sy) * w + cx * 8 + sx1] & 15;
            out[y * 4 + x / 2] = (uint8_t)(a << 4 | b);
        }
}

static int by_key(const void *a, const void *b)
{
    uint64_t x = ((const struct tile *)a)->key, y = ((const struct tile *)b)->key;
    return x < y ? -1 : x > y;
}

static void add(int kind, int team, const uint8_t *px, int w, int h)
{
    for (int cy = 0; cy < h / 8; cy++)
        for (int cx = 0; cx < w / 8; cx++)
            for (int f = 0; f < 4; f++) {
                uint8_t b[32];
                tile_of(px, w, cx, cy, f, b);
                int uniform = 1;                             /* (a tile of one colour is everywhere: plain ice, plain white; never matched) */
                for (int i = 1; i < 32 && uniform; i++) uniform = b[i] == b[0];
                if (uniform && (b[0] >> 4) == (b[0] & 15)) continue;
                struct tile *t = &tiles[ntiles++];
                t->kind = (uint8_t)kind; t->flip = (uint8_t)f; t->cx = (uint8_t)cx; t->cy = (uint8_t)cy; t->team = (uint16_t)team;
                t->key = key_of(b);
            }
}

/* the roster set's pictures' tiles, again when the roster set changed */
static void learn(void)
{
    uint64_t gen;
    rosters_full_colour(0, &gen);
    if (gen == known_gen) return;
    known_gen = gen;
    free(tiles);
    tiles = NULL;
    ntiles = 0;
    known_any = 0;
    int n = 0;
    for (int t = 0; t < ROSTERS_MAX; t++) {
        const struct rosters_full *F = rosters_full_colour(t, NULL);
        if (!F) return;
        n += (F->has_logo ? 36 : 0) + (F->has_ice ? F->ice_w / 8 * (F->ice_h / 8) : 0);
    }
    if (!n || !(tiles = malloc(sizeof *tiles * (size_t)n * 4))) return;
    for (int t = 0; t < ROSTERS_MAX; t++) {
        const struct rosters_full *F = rosters_full_colour(t, NULL);
        if (F->has_logo) add(KIND_LOGO, t, F->logo_px, ART_LOGO, ART_LOGO);
        if (F->has_ice) add(KIND_ICE, t, F->ice_px, F->ice_w, F->ice_h);
    }
    qsort(tiles, (size_t)ntiles, sizeof *tiles, by_key);
    known_any = 1;
}

static const struct tile *find(uint64_t key)
{
    int lo = 0, hi = ntiles - 1;
    while (lo <= hi) {
        int m = (lo + hi) / 2;
        if (tiles[m].key == key) { while (m > 0 && tiles[m - 1].key == key) m--; return &tiles[m]; }
        if (tiles[m].key < key) lo = m + 1; else hi = m - 1;
    }
    return NULL;
}

static uint16_t vword(const mdrt_vdp *v, uint32_t a)
{
    a &= 0xFFFE;
    return (uint16_t)(v->s.vram[a] << 8 | v->s.vram[a + 1]);
}

static int lum(uint32_t c) { return (int)((c >> 16 & 0xFF) * 299 + (c >> 8 & 0xFF) * 587 + (c & 0xFF) * 114); }

/* the background each picture was last seen on, and the brightest it has been (its unfaded colour) */
static struct { uint32_t now, best; int seen; } bg[2][ROSTERS_MAX];

/* c (ARGB) over under, c darkened as under is from the brightest the background has been (the game's fades) */
static uint32_t blend(uint32_t c, uint32_t under, uint32_t best)
{
    uint32_t a = c >> 24, out = 0xFF000000u;
    int k = best && lum(best) ? (int)(256L * lum(under) / lum(best)) : 256;
    if (k > 256) k = 256;
    for (int s = 0; s < 24; s += 8) {
        int fg = (int)(c >> s & 0xFF) * k / 256, bk = (int)(under >> s & 0xFF);
        out |= (uint32_t)((fg * (int)a + bk * (255 - (int)a)) / 255) << s;
    }
    return out;
}

/* c (ARGB) over under, c darkened by k / 256 (the game's fades), its cover by fade / 256 (FADE: paint under the ice, not on it) */
#define FADE 218                        /* (of 256: Abdul 2026-11-29, the centre ice faded a little into the ice) */
static uint32_t over(uint32_t c, uint32_t under, int k, int fade)
{
    int a = (int)(c >> 24) * fade / 256;
    uint32_t out = 0xFF000000u;
    for (int s = 0; s < 24; s += 8) {
        int fg = (int)(c >> s & 0xFF) * k / 256, bk = (int)(under >> s & 0xFF);
        out |= (uint32_t)((fg * a + bk * (255 - a)) / 255) << s;
    }
    return out;
}

static int reddish(uint32_t c) { int r = c >> 16 & 0xFF, gr = c >> 8 & 0xFF, b = c & 0xFF; return r > gr + 24 && r > b + 24; }

/* a pixel of the rink that is a painted line (the red and blue lines, the circles), not the ice: what shows over the centre ice
 * picture, as the lines are painted over the logo on a real rink. The ice is grey or cyan (green and blue alike); the lines are not */
static int line_colour(uint32_t c)
{
    int r = c >> 16 & 0xFF, gr = c >> 8 & 0xFF, b = c & 0xFF, d = gr - b;
    return r > gr + 8 || d > 24 || d < -24;
}

/* the centre ice this frame: the votes of the pixels that showed its tiles, for which team's and where its corner is in the plane */
#define VOTES 256                       /* (stray tiles alike elsewhere on the screen vote too, once each) */
static struct vote { int team, ox, oy, plane, n; } votes[VOTES];
static int nvotes;

static void vote(int team, int ox, int oy, int plane)
{
    for (int i = 0; i < nvotes; i++)
        if (votes[i].team == team && votes[i].ox == ox && votes[i].oy == oy && votes[i].plane == plane) { votes[i].n++; return; }
    if (nvotes < VOTES) votes[nvotes++] = (struct vote){ team, ox, oy, plane, 1 };
}

void logocolor_present(const mdrt_vdp *v, uint32_t *pic, int w, int h, int pitch)
{
    int want = __atomic_load_n(&on, __ATOMIC_RELAXED);
    if (!want) return;
    learn();
    if (!known_any || !(v->s.reg[1] & 0x40)) return;
    static const struct tile *chr[2048];
    int any = 0;
    for (int c = 0; c < 2048; c++) {                    /* (each character in video RAM: one of the pictures' tiles, or none) */
        chr[c] = find(key_of(v->s.vram + 32 * c));
        if (chr[c] && !(want & (chr[c]->kind == KIND_LOGO ? 1 : 2))) chr[c] = NULL;   /* (a kind that is off: the game's own) */
        any |= chr[c] != NULL;
    }
    if (!any) return;
    static const int cells[4] = { 32, 64, 32, 128 };
    int pw = cells[v->s.reg[16] & 3], ph = cells[(v->s.reg[16] >> 4) & 3];
    uint32_t ta = (uint32_t)(v->s.reg[2] & 0x38) << 10, tb = (uint32_t)(v->s.reg[4] & 7) << 13;
    int width = mdrt_vdp_width(v);
    uint32_t tw = width == 320 ? (uint32_t)(v->s.reg[3] & 0x3C) << 10 : (uint32_t)(v->s.reg[3] & 0x3E) << 10;
    int ww = width == 320 ? 64 : 32;
    for (int k = 0; k < 2; k++) for (int t = 0; t < ROSTERS_MAX; t++) bg[k][t].seen = 0;
    /* the centre ice is drawn only on the rink in a game (the menus' screens have none, and stray tiles of a centre ice picture's
     * there must not paint one: the Avalanche's over the setup screen), and only the home team's */
    int home = g.demoflag && ((g.disflags & HI(dfok)) || (g.sflags & HI(sfpz))) ? (int)team_struct(0)->tmteam : -1;
    static struct { uint32_t now, best; int seen; } ice;    /* (the ice round the centre ice, as this frame shows it, and at its brightest) */
    ice.seen = 0;
    nvotes = 0;
    static uint8_t idx[WIDE_MAX_W];
    static uint32_t at[WIDE_MAX_W];
    if (w > WIDE_MAX_W) w = WIDE_MAX_W;
#define ENTRY(p, px, py) ((p) == WIDE_FROM_A ? vword(v, ta + (uint32_t)((((py) >> 3) % ph) * pw + ((px) >> 3) % pw) * 2) \
                        : (p) == WIDE_FROM_B ? vword(v, tb + (uint32_t)((((py) >> 3) % ph) * pw + ((px) >> 3) % pw) * 2) \
                        : vword(v, tw + (uint32_t)((((py) >> 3) & 31) * ww + (((px) >> 3) % ww)) * 2))
    for (int y = 0; y < h; y++) {
        wide_line_at(v, y, idx, at);
        for (int x = 0; x < w; x++) {
            int p = WIDE_AT_PLANE(at[x]);
            if (!p) continue;
            int px = WIDE_AT_X(at[x]), py = WIDE_AT_Y(at[x]);
            uint16_t e = ENTRY(p, px, py);
            const struct tile *T = chr[e & 0x7FF];
            if (!T) continue;
            int u = px & 7, vv = py & 7;                     /* (the character's own pixel: the map's flips undone) */
            if (e & 0x800) u = 7 - u;
            if (e & 0x1000) vv = 7 - vv;
            uint64_t key = T->key;
            for (; T < tiles + ntiles && T->key == key; T++) {   /* (the tile as each picture has it: the one whose pixel this is) */
                const struct rosters_full *F = rosters_full_colour(T->team, NULL);
                int sx = T->flip & 1 ? 7 - u : u, sy = T->flip & 2 ? 7 - vv : vv;
                int pwid = T->kind == KIND_LOGO ? ART_LOGO : F->ice_w;
                int at_px = (T->cy * 8 + sy) * pwid + T->cx * 8 + sx;
                const uint8_t *ipx = T->kind == KIND_LOGO ? F->logo_px : F->ice_px;
                uint32_t *o = &pic[y * pitch + x];
                int clear = (ipx[at_px] & 15) == 0;          /* (the tile's own clear pixel: what is behind shows there) */
                if (!clear && ((ipx[at_px] & 15) != (idx[x] & 15) || (idx[x] >> 4) != (e >> 13 & 3))) continue;
                if (T->kind == KIND_ICE) {                   /* (the centre ice: which team's and where, painted below) */
                    if (clear) { ice.now = *o; ice.seen = 1; }
                    else if (T->team == home) vote(T->team, px - (T->cx * 8 + sx), py - (T->cy * 8 + sy), p);   /* (only the home team's: its tiles alone are at centre ice) */
                    break;
                }
                uint32_t c = F->logo[at_px], a = c >> 24;
                typeof(bg[0][0]) *B = &bg[T->kind][T->team];
                if (a == 0 || clear) {                       /* (clear: the background, as this frame shows it) */
                    B->now = *o; B->seen = 1;
                    if (lum(*o) > lum(B->best)) B->best = *o;
                    if (a == 0) break;                       /* (an edge of the picture over a clear pixel: blended over it, below) */
                }
                *o = blend(c, B->seen ? B->now : (B->best ? B->best : *o), B->best);
                break;
            }
        }
    }
    /* the centre ice: the picture the most pixels voted for, centred on the game's own centre ice and as big as the roster set
     * made it (the faceoff circle and round it), over the rink's plane wherever the plane shows its own centre ice or the bare ice:
     * under the players and the lines. The picture has the faceoff circle's ring in the season's colour: the game's own ring is
     * painted over with it. With the arena text, its lettering over it; with the Realistic red line, the season's line over all
     * of it, from the boards to the boards, in place of the game's */
    const struct vote *V = NULL;
    for (int i = 0; i < nvotes; i++) if (!V || votes[i].n > V->n) V = &votes[i];
    if (!V || V->n < 64) return;                             /* (a few pixels alike are not the centre ice) */
    const struct rosters_full *F = rosters_full_colour(V->team, NULL);
    if (!F || !F->has_ice || !F->ice_rw) return;
    int text = (want & 4) && F->has_text, lined = (want & 8) && F->line_w;
    int PW = pw * 8, PH = ph * 8;
    int bx = V->ox + F->ice_w / 2 - F->ice_rw / 2, by = V->oy + F->ice_h / 2 - F->ice_rh / 2;
    int rx = F->ice_rw / 2 - F->ice_w / 2, ry = F->ice_rh / 2 - F->ice_h / 2;   /* (the game's own centre ice in the picture) */
    /* the ice: the commonest colour of the rink's plane round the game's own centre ice in the picture's box (not its lines or
     * the sparkles), this frame's, and the brightest it has been (the game's fades darken the picture with it); the red line's
     * ends on each of its rows (the boards) */
    struct { uint32_t c; int n; } hist[8];
    int nh = 0;
    static short lo[256], hi[256];
    if (h > 256) h = 256;
    for (int y = 0; y < h; y++) lo[y] = (short)w, hi[y] = -1;
    int k = 256;
    for (int pass = 0; pass < 2; pass++) {
        if (pass) {
            /* the fade: how far colour RAM is from the colours the game fades to (palfadenew), not the ice this frame shows (its
             * colours bunch up in a fade and the commonest jumps between them: the picture flickered); the ice under the picture
             * is the ice as last seen unfaded, faded as far */
            long now = 0, to = 0;
            for (int i = 0; i < 64; i++) {
                now += lum(0xFF000000u | mdrt_vdp_rgb(v->s.cram[i], MDRT_RGB_GPGX));
                to += lum(0xFF000000u | mdrt_vdp_rgb(g.palfadenew[i], MDRT_RGB_GPGX));
            }
            k = to ? (int)(256 * now / to) : 256;
            if (k > 256) k = 256;
            const int *best = NULL;
            uint32_t seen = 0;
            for (int i = 0; i < nh; i++) if (!best || hist[i].n > *best) best = &hist[i].n, seen = hist[i].c;
            if (best && k >= 248) ice.best = seen;          /* (unfaded: the ice as it is) */
            else if (!ice.best) ice.best = seen;
            if (!ice.best) return;
            ice.now = 0xFF000000u;
            for (int sh = 0; sh < 24; sh += 8) ice.now |= (uint32_t)((int)(ice.best >> sh & 0xFF) * k / 256) << sh;
        }
        int offx = 0, pyl = 0, known = 0;                  /* (the plane's place on this line: the bare ice is the backdrop, no plane's) */
        for (int y = 0; y < h; y++) {
            wide_line_at(v, y, idx, at);
            if (known) pyl++;
            for (int x = 0; x < w; x++)
                if (WIDE_AT_PLANE(at[x]) == V->plane) { offx = WIDE_AT_X(at[x]) - x; pyl = WIDE_AT_Y(at[x]); known = 1; break; }
            if (!known) continue;
            for (int x = 0; x < w; x++) {
                int p = WIDE_AT_PLANE(at[x]);
                int px, py, m = x < 320 && y < 240 ? pclayers_mask[y * 320 + x] : 0;
                if (m == 1) continue;                      /* (a PC sprite drawn there: over the centre ice) */
                if (m == 2) px = x + offx, py = pyl;       /* (a cartridge sprite taken off there: the rink, as the line's) */
                else if (p == V->plane) px = WIDE_AT_X(at[x]), py = WIDE_AT_Y(at[x]);
                else if (!p && (idx[x] & 0x3F) == (v->s.reg[7] & 0x3F)) px = x + offx, py = pyl;   /* (the backdrop: the bare ice) */
                else continue;
                int dx = ((px - bx) % PW + PW) % PW, dy = ((py - by) % PH + PH) % PH;
                int inside = dx < F->ice_rw && dy < F->ice_rh;
                int lrow = lined && dy >= F->ice_rh / 2 - ROSTERS_LINE_H / 2 && dy < F->ice_rh / 2 + ROSTERS_LINE_H / 2;   /* (the red line's 4 rows) */
                uint32_t *o = &pic[y * pitch + x];
                if (!pass) {
                    if (lrow && reddish(*o)) { if (x < lo[y]) lo[y] = (short)x; if (x > hi[y]) hi[y] = (short)x; }
                    if (!inside) continue;
                } else {
                    if (lrow) lrow = x >= lo[y] && x <= hi[y];
                    if (!inside && !lrow) continue;
                }
                int own = inside && dx >= rx && dx < rx + F->ice_w && dy >= ry && dy < ry + F->ice_h;   /* (the game's own centre ice: all ours) */
                float ex = (dx + 0.5f - F->ice_rw / 2.0f) / 42, ey = (dy + 0.5f - F->ice_rh / 2.0f) / 34, e = ex * ex + ey * ey;
                int ring = inside && e > 0.80f && e < 1.13f && line_colour(*o);   /* (the game's faceoff circle: ours over it) */
                if (!own && !ring && !lrow && line_colour(*o)) continue;   /* (a line: over the picture) */
                if (!pass) {
                    if (own || ring || lrow) continue;
                    int n = 0;
                    while (n < nh && hist[n].c != *o) n++;
                    if (n < nh) hist[n].n++; else if (nh < 8) hist[nh++] = (typeof(hist[0])){ *o, 1 };
                    continue;
                }
                uint32_t c = inside ? F->ice[dy * F->ice_rw + dx] : 0, t = inside && text ? F->text[dy * F->ice_rw + dx] : 0;
                if (!(c >> 24) && !(t >> 24) && !own && !ring && !lrow) continue;   /* (the game's own centre ice under the picture's clear: the ice) */
                uint32_t out = over(c, ice.now, k, FADE);
                if (t >> 24) out = over(t, out, k, 256);   /* (the lettering solid, not faded: Abdul 2026-11-29) */
                if (lrow) {
                    int off = ((px - bx - F->ice_rw / 2) % PW + PW) % PW;
                    if (off >= PW / 2) off -= PW;
                    int lx = off + F->line_w / 2;
                    lx = lx < 0 ? 0 : lx >= F->line_w ? F->line_w - 1 : lx;
                    out = over(F->line[(dy - (F->ice_rh / 2 - ROSTERS_LINE_H / 2)) * F->line_w + lx], out, k, 256);   /* (the line as the game's: not faded) */
                }
                *o = out;
            }
        }
    }
#undef ENTRY
}
