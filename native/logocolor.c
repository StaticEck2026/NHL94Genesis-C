/* Team logos and centre ice in full colour (logocolor.h). Abdul 2026-11-28: the logos at the game's own resolution, in as many
 * colours as they need, blended into whatever they are on (the setup screen's white, the ice).
 *
 * The game draws the roster set's 16-colour logo and centre ice as it always has (the vanilla game is untouched). Each frame,
 * the characters in video RAM are matched against the tiles of every team's logo and centre ice the roster set has in full
 * colour (each of the 4 ways a tile can be flipped: the rink's map flips some of its centre ice tiles). A picture counts as on
 * a plane only where the plane's map lays out the game's own 16-colour picture whole (placed()): three quarters of its cells,
 * and of those no other team's picture has, each at its place and the way it is flipped. A tile alike somewhere else (a
 * faceoff circle's, the rink's corner, a menu's) is never a picture (#290: another team's centre ice on the setup screen, in
 * the rink's corners, over the players). Where a plane shows a picture so placed, the pixel the full-colour picture has at
 * that place goes on the screen instead of the game's: when the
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
/* each picture's cells (kind, team): its size in cells, those not of one colour (which the game's own picture shows), and of
 * those the ones no other team's picture of its kind has (the cells that tell one team's picture from another's) */
#define CELLS 256                            /* (ROSTERS_FULL_ICE: 16 x 16 cells) */
static struct shape { uint8_t cols, rows; uint16_t used, own; uint8_t cell[CELLS]; } shape[2][ROSTERS_MAX];   /* (cell: 1 used, 3 own) */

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
                if (!f && cy * (w / 8) + cx < CELLS) shape[kind][team].cell[cy * (w / 8) + cx] = 1;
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
    memset(shape, 0, sizeof shape);
    for (int t = 0; t < ROSTERS_MAX; t++) {
        const struct rosters_full *F = rosters_full_colour(t, NULL);
        if (F->has_logo) { shape[KIND_LOGO][t].cols = shape[KIND_LOGO][t].rows = ART_LOGO / 8; add(KIND_LOGO, t, F->logo_px, ART_LOGO, ART_LOGO); }
        if (F->has_ice && F->ice_w / 8 * (F->ice_h / 8) <= CELLS) {
            shape[KIND_ICE][t].cols = (uint8_t)(F->ice_w / 8); shape[KIND_ICE][t].rows = (uint8_t)(F->ice_h / 8);
            add(KIND_ICE, t, F->ice_px, F->ice_w, F->ice_h);
        }
    }
    qsort(tiles, (size_t)ntiles, sizeof *tiles, by_key);
    for (int i = 0; i < ntiles; ) {                      /* (a cell is its team's own when no other team's picture of its kind has its tile) */
        int j = i, shared = 0;
        while (j < ntiles && tiles[j].key == tiles[i].key) j++;
        for (int k = i + 1; k < j && !shared; k++) shared = tiles[k].team != tiles[i].team || tiles[k].kind != tiles[i].kind;
        for (int k = i; k < j; k++) {
            struct shape *S = &shape[tiles[k].kind][tiles[k].team];
            int c = tiles[k].cy * S->cols + tiles[k].cx;
            if (!tiles[k].flip && c < CELLS && S->cell[c]) S->cell[c] = shared ? 1 : 3;
        }
        i = j;
    }
    for (int k = 0; k < 2; k++)
        for (int t = 0; t < ROSTERS_MAX; t++)
            for (int c = 0; c < CELLS; c++) { shape[k][t].used += shape[k][t].cell[c] != 0; shape[k][t].own += shape[k][t].cell[c] == 3; }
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

/* the background each picture's clear pixels show this frame and the last time they showed, without the game's fade */
static struct { uint32_t now, best; int seen; } bg[2][ROSTERS_MAX];

/* c (ARGB) over under (both without the game's fade: pclayers_faded fades the result as the game's colours are) */
/* c (ARGB) over under, its cover by fade / 256 (FADE: the centre ice painted a little into the ice, not on it); both without the
 * game's fade (pclayers_faded fades the result) */
#define FADE 218                        /* (of 256: Abdul 2026-11-29, the centre ice faded a little into the ice) */
static uint32_t over(uint32_t c, uint32_t under, int fade)
{
    int a = (int)(c >> 24) * fade / 256;
    uint32_t out = 0xFF000000u;
    for (int s = 0; s < 24; s += 8) {
        int fg = (int)(c >> s & 0xFF), bk = (int)(under >> s & 0xFF);
        out |= (uint32_t)((fg * a + bk * (255 - a)) / 255) << s;
    }
    return out;
}

/* (a red or pink, not the yellow of the boards' bottom (CC AA 22): its green and blue alike. The red line went over the kickplate, Abdul
 * 2026-11-30) */
static int reddish(uint32_t c) { int r = c >> 16 & 0xFF, gr = c >> 8 & 0xFF, b = c & 0xFF; return r > gr + 24 && r > b + 24 && abs(gr - b) < 64; }

/* the season's red line's period: the fewest pixels its pattern repeats in (its centre dot left out), so that past the picture's
 * ends (the rink is wider than its 256) the pattern goes on: held at its end pixel, a hole or a solid stretch ran to the boards
 * (Abdul 2026-11-30, Columbus: a hole on the left, solid on the right) */
static int line_period(const struct rosters_full *F)
{
    static const struct rosters_full *last;
    static uint32_t sum;
    static int per;
    int w = F->line_w, c = w / 2;
    uint32_t s = 0;
    for (int i = 0; i < w * ROSTERS_LINE_H; i++) s = s * 31 + F->line[i];
    if (F == last && s == sum) return per;
    last = F; sum = s; per = w;
    for (int p = 1; p < w / 2 && per == w; p++) {
        int ok = 1;
        for (int y = 0; y < ROSTERS_LINE_H && ok; y++)
            for (int i = 0; i + p < w && ok; i++) {
                if (abs(i - c) <= 4 || abs(i + p - c) <= 4) continue;
                if (F->line[y * w + i] != F->line[y * w + i + p]) ok = 0;
            }
        if (ok) per = p;
    }
    return per;
}

/* a logo's fade this frame, per component (0 .. 256): its colours on the screen (the palette line the game drew it in) against the
 * roster set's own for it (logo_colours: what the game loads there). The menus' fades and their palette loads are the game's own
 * (cramfade, TeamIcons' palcount), not the rink's that pclayers follows: by that the logos went black for 2 to 4 frames as the
 * setup screen and the matchups came up (#290, found frame by frame) */
static void logo_fade(const mdrt_vdp *v, int team, int line, int k[3])
{
    const uint16_t *L = rosters_team((uint16_t)team)->logo_colours;
    long cur[3] = { 0, 0, 0 }, unf[3] = { 0, 0, 0 };
    for (int i = 1; i < 16; i++) {
        uint32_t a = mdrt_vdp_rgb(v->s.cram[(line * 16 + i) & 63], MDRT_RGB_GPGX), b = mdrt_vdp_rgb(L[i], MDRT_RGB_GPGX);
        for (int s = 0; s < 3; s++) { cur[s] += a >> (16 - 8 * s) & 255; unf[s] += b >> (16 - 8 * s) & 255; }
    }
    long ct = cur[0] + cur[1] + cur[2], ut = unf[0] + unf[1] + unf[2];
    for (int s = 0; s < 3; s++) {
        long r = unf[s] ? cur[s] * 256 / unf[s] : ut ? ct * 256 / ut : 256;   /* (a component the logo has none of: as the others) */
        k[s] = r > 256 ? 256 : (int)r;
    }
}

static uint32_t dim(uint32_t c, const int k[3])
{
    uint32_t o = c & 0xFF000000u;
    for (int s = 0; s < 3; s++) o |= (uint32_t)((int)(c >> (16 - 8 * s) & 255) * k[s] / 256) << (16 - 8 * s);
    return o;
}

static uint32_t blend(uint32_t c, uint32_t under)
{
    uint32_t a = c >> 24, out = 0xFF000000u;
    for (int s = 0; s < 24; s += 8) {
        int fg = (int)(c >> s & 0xFF), bk = (int)(under >> s & 0xFF);
        out |= (uint32_t)((fg * (int)a + bk * (255 - (int)a)) / 255) << s;
    }
    return out;
}


/* the planes' maps: where each is in video RAM and its size in cells */
struct planes { uint32_t ta, tb, tw; int pw, ph, ww; };

/* the map entry of plane's cell (cx, cy), the plane's size wrapped round as the VDP does */
static uint16_t entry_at(const mdrt_vdp *v, const struct planes *P, int plane, int cx, int cy)
{
    int w = plane == WIDE_FROM_WINDOW ? P->ww : P->pw, h = plane == WIDE_FROM_WINDOW ? 32 : P->ph;
    uint32_t base = plane == WIDE_FROM_A ? P->ta : plane == WIDE_FROM_B ? P->tb : P->tw;
    cx = (cx % w + w) % w;
    cy = (cy % h + h) % h;
    return vword(v, base + (uint32_t)(cy * w + cx) * 2);
}

/* the colour index plane's pixel (px, py) has (0: clear), its map entry's tile, flips and palette line */
static int plane_index(const mdrt_vdp *v, const struct planes *P, int plane, int px, int py)
{
    uint16_t e = entry_at(v, P, plane, px >> 3, py >> 3);
    int u = px & 7, r = py & 7;
    if (e & 0x800) u = 7 - u;
    if (e & 0x1000) r = 7 - r;
    uint8_t b = v->s.vram[((e & 0x7FF) * 32 + r * 4 + u / 2) & 0xFFFF];
    int c = u & 1 ? b & 15 : b >> 4;
    return c ? (e >> 13 & 3) * 16 + c : 0;
}

/* the character the map shows at a cell is cell (cx, cy) of kind's picture of team's, flipped as the map flips it (the game's
 * own picture at its place): the 4 ways a tile flips, 1 h, 2 v, are the map entry's bits 11 and 12 */
static int shows(const struct tile *const *chr, uint16_t e, int kind, int team, int cx, int cy)
{
    const struct tile *T = chr[e & 0x7FF];
    if (!T) return 0;
    int f = e >> 11 & 3;
    for (uint64_t key = T->key; T < tiles + ntiles && T->key == key; T++)
        if (T->kind == kind && T->team == team && T->cx == cx && T->cy == cy && T->flip == f) return 1;
    return 0;
}

/* the planes' cells the screen shows this frame (a pixel of the plane's own drawn in it; a cell all behind the sprites or the other
 * plane is not one): the centre ice is told by the cells of it in view, as the rink scrolls the game lays the rows and columns
 * out of view over with the rest of the rink (Abdul: the centre ice went as it reached the screen's edge) */
#define SEEN_CELLS (128 * 128)
static uint8_t seen[3][SEEN_CELLS];

static int seen_at(const struct planes *P, int plane, int cx, int cy)
{
    int w = plane == WIDE_FROM_WINDOW ? P->ww : P->pw, h = plane == WIDE_FROM_WINDOW ? 32 : P->ph;
    cx = (cx % w + w) % w;
    cy = (cy % h + h) % h;
    return seen[plane - WIDE_FROM_A][cy * w + cx];
}

static void find_seen(const mdrt_vdp *v, const struct planes *P, int w, int h)
{
    static uint8_t idx[WIDE_MAX_W];
    static uint32_t at[WIDE_MAX_W];
    memset(seen, 0, sizeof seen);
    for (int y = 0; y < h + 3; y += 4) {               /* (each cell's row twice, and the last line) */
        wide_line_at(v, y < h ? y : h - 1, idx, at);
        for (int x = 0; x < w; x++) {
            int p = WIDE_AT_PLANE(at[x]);
            if (p < WIDE_FROM_A || p > WIDE_FROM_WINDOW) continue;
            int pw = p == WIDE_FROM_WINDOW ? P->ww : P->pw, ph = p == WIDE_FROM_WINDOW ? 32 : P->ph;
            int cx = (WIDE_AT_X(at[x]) >> 3) % pw, cy = (WIDE_AT_Y(at[x]) >> 3) % ph;
            if (cy * pw + cx < SEEN_CELLS) seen[p - WIDE_FROM_A][cy * pw + cx] = 1;
        }
    }
}

/* the centre ice drawn last frame: where in its plane (cont_*), its middle on the screen (last_xc, last_yc) */
static int cont_ok, cont_team, cont_plane, cont_ox, cont_oy, last_xc, last_yc;

/* kind's picture of team's is on plane with its first cell at (ox, oy): the map shows three quarters of its cells there, and of
 * the cells no other team's picture has, each where the picture has it -> the cells shown, else 0. A few tiles alike (a
 * faceoff circle's arc, the rink's corner, a menu's) are never enough. The centre ice partly off the screen: three quarters of
 * the cells in view, and 3 of them its own at least, or 1 where it was last frame (in_view: the picture's cells the screen
 * shows, 0 when none) */
static int placed(const mdrt_vdp *v, const struct planes *P, const struct tile *const *chr, int kind, int team, int plane, int ox, int oy, int *in_view)
{
    const struct shape *S = &shape[kind][team];
    int used = 0, own = 0, vused = 0, vown = 0, iused = 0, iown = 0;
    if (in_view) *in_view = 0;
    if (!S->used || !S->own) return 0;                   /* (a picture all of whose cells other teams' have: never told apart) */
    for (int cy = 0; cy < S->rows; cy++)
        for (int cx = 0; cx < S->cols; cx++) {
            int c = S->cell[cy * S->cols + cx];
            if (!c) continue;
            int in = kind == KIND_ICE && plane != WIDE_FROM_WINDOW && seen_at(P, plane, ox + cx, oy + cy);
            iused += in;
            iown += in && c == 3;
            if (!shows(chr, entry_at(v, P, plane, ox + cx, oy + cy), kind, team, cx, cy)) continue;
            used++;
            own += c == 3;
            vused += in;
            vown += in && c == 3;
        }
    if (in_view) *in_view = iused;
    if (used * 4 >= S->used * 3 && own * 4 >= S->own * 3) return used;
    int cont = cont_ok && team == cont_team && plane == cont_plane && ox == cont_ox && oy == cont_oy;
    if (kind == KIND_ICE && vown >= (cont ? 1 : 3) && vused * 4 >= iused * 3 && vown * 4 >= iown * 3) return used;
    return 0;
}

/* the pictures on the planes this frame: each cell of a map that shows a tile only one team's picture has proposes that picture
 * there, and placed() decides */
#define PLACES 64
static struct place { int kind, team, plane, ox, oy, n; } places[PLACES];
static int nplaces;

static int norm(int a, int m) { return (a % m + m) % m; }

static void find_places(const mdrt_vdp *v, const struct planes *P, const struct tile *const *chr, int want, int home)
{
    static struct { int kind, team, plane, ox, oy; } tried[1024];
    int ntried = 0;
    nplaces = 0;
    int window = (v->s.reg[17] & 0x9F) || (v->s.reg[18] & 0x9F);   /* (the window plane, when the screen has one) */
    for (int plane = WIDE_FROM_A; plane <= WIDE_FROM_WINDOW; plane++) {
        if (plane == WIDE_FROM_WINDOW && !window) continue;
        int w = plane == WIDE_FROM_WINDOW ? P->ww : P->pw, h = plane == WIDE_FROM_WINDOW ? 32 : P->ph;
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++) {
                uint16_t e = entry_at(v, P, plane, x, y);
                const struct tile *T = chr[e & 0x7FF];
                if (!T) continue;
                int f = e >> 11 & 3;
                for (uint64_t key = T->key; T < tiles + ntiles && T->key == key; T++) {
                    if (T->flip != f || !(want & (T->kind == KIND_LOGO ? 1 : 2))) continue;
                    if (T->kind == KIND_ICE && T->team != home) continue;   /* (the centre ice: the home team's, on the rink in a game: #291) */
                    const struct shape *S = &shape[T->kind][T->team];
                    if (S->cell[T->cy * S->cols + T->cx] != 3) continue;   /* (a tile other teams' pictures have too proposes nothing) */
                    int ox = norm(x - T->cx, w), oy = norm(y - T->cy, h), k = 0;
                    while (k < ntried && !(tried[k].kind == T->kind && tried[k].team == T->team && tried[k].plane == plane && tried[k].ox == ox && tried[k].oy == oy)) k++;
                    if (k < ntried) continue;
                    if (ntried < (int)(sizeof tried / sizeof tried[0])) { tried[ntried].kind = T->kind; tried[ntried].team = T->team; tried[ntried].plane = plane; tried[ntried].ox = ox; tried[ntried].oy = oy; ntried++; }
                    int n = placed(v, P, chr, T->kind, T->team, plane, ox, oy, NULL);
                    if (n && nplaces < PLACES) places[nplaces++] = (struct place){ T->kind, T->team, plane, ox, oy, n };
                }
            }
    }
}

/* the picture placed whose cell the map entry e at plane cell (x, y) is -> its tile, else NULL */
static const struct tile *placed_tile(const struct tile *const *chr, uint16_t e, int plane, int x, int y, const struct planes *P)
{
    const struct tile *T = chr[e & 0x7FF];
    if (!T) return NULL;
    int f = e >> 11 & 3, w = plane == WIDE_FROM_WINDOW ? P->ww : P->pw, h = plane == WIDE_FROM_WINDOW ? 32 : P->ph;
    for (uint64_t key = T->key; T < tiles + ntiles && T->key == key; T++) {
        if (T->flip != f) continue;
        for (int i = 0; i < nplaces; i++)
            if (places[i].kind == T->kind && places[i].team == T->team && places[i].plane == plane &&
                places[i].ox == norm(x - T->cx, w) && places[i].oy == norm(y - T->cy, h)) return T;
    }
    return NULL;
}

/* a cell of a placed logo whose tile is all one colour (the buffalo's white, #339: never learnt, as plain white is everywhere,
 * so the game's own white showed there, a square of another white): the map's character there all that colour too -> its tile */
static const struct tile *solid_tile(const mdrt_vdp *v, const struct planes *P, uint16_t e, int plane, int x, int y)
{
    static struct tile one;
    const uint8_t *b = v->s.vram + 32 * (e & 0x7FF);
    for (int i = 1; i < 32; i++) if (b[i] != b[0]) return NULL;
    if ((b[0] >> 4) != (b[0] & 15) || !(b[0] & 15)) return NULL;
    int w = plane == WIDE_FROM_WINDOW ? P->ww : P->pw, h = plane == WIDE_FROM_WINDOW ? 32 : P->ph;
    for (int i = 0; i < nplaces; i++) {
        if (places[i].kind != KIND_LOGO || places[i].plane != plane) continue;
        const struct shape *S = &shape[KIND_LOGO][places[i].team];
        int cx = norm(x - places[i].ox, w), cy = norm(y - places[i].oy, h);
        if (cx >= S->cols || cy >= S->rows) continue;
        const struct rosters_full *F = rosters_full_colour(places[i].team, NULL);
        if (!F || !F->has_logo) continue;
        int same = 1;
        for (int j = 0; j < 64 && same; j++) same = (F->logo_px[(cy * 8 + j / 8) * ART_LOGO + cx * 8 + j % 8] & 15) == (b[0] & 15);
        if (!same) continue;
        one = (struct tile){ KIND_LOGO, 0, (uint8_t)cx, (uint8_t)cy, (uint16_t)places[i].team, 0 };
        return &one;
    }
    return NULL;
}

void logocolor_present(const mdrt_vdp *v, uint32_t *pic, int w, int h, int pitch)
{
    int want = __atomic_load_n(&on, __ATOMIC_RELAXED);
    if (!want) return;
    learn();
    if (!known_any || !(v->s.reg[1] & 0x40)) return;
    const mdrt_vdp *shown = pclayers_vdp();              /* (the PC's skaters: the VDP without the cartridge's sprites they replace) */
    const uint8_t *drawn = pclayers_drawn();             /* (and the pixels they drew: theirs, never the picture's) */
    const mdrt_vdp *v0 = v;                              /* (its colours as shown: the copy pclayers gives has them without a fade) */
    if (shown) v = shown;
    static const struct tile *chr[2048];
    int any = 0;
    for (int c = 0; c < 2048; c++) {                    /* (each character in video RAM: one of the pictures' tiles, or none) */
        chr[c] = find(key_of(v->s.vram + 32 * c));
        any |= chr[c] != NULL;
    }
    if (!any) return;
    static const int cells[4] = { 32, 64, 32, 128 };
    struct planes P;
    P.pw = cells[v->s.reg[16] & 3]; P.ph = cells[(v->s.reg[16] >> 4) & 3];
    P.ta = (uint32_t)(v->s.reg[2] & 0x38) << 10; P.tb = (uint32_t)(v->s.reg[4] & 7) << 13;
    int width = mdrt_vdp_width(v);
    P.tw = width == 320 ? (uint32_t)(v->s.reg[3] & 0x3C) << 10 : (uint32_t)(v->s.reg[3] & 0x3E) << 10;
    P.ww = width == 320 ? 64 : 32;
    /* the centre ice: only the home team's (#291), wherever the game lays its picture out whole (placed): the rink, and the rink
     * again as it fades back from the pause menu, when the game's flags say neither play nor a stoppage yet (#297) */
    int home = (int)team_struct(0)->tmteam;
    if (home >= ROSTERS_MAX) home = -1;
    if (w > WIDE_MAX_W) w = WIDE_MAX_W;
    if (want & 2) find_seen(v, &P, w, h > 256 ? 256 : h);
    find_places(v, &P, chr, want, home);
    /* (the centre ice gone off the screen but for the edge of the picture round the game's own, a ring wider and taller than it:
     * where it was last frame, its middle followed on the screen, while it goes off the screen's edge) */
    int ice_now = 0, sticky = -1;
    for (int i = 0; i < nplaces; i++) ice_now |= places[i].kind == KIND_ICE;
    if (!ice_now && cont_ok && (want & 2) && cont_team == home && nplaces < PLACES) {
        sticky = nplaces;
        places[nplaces++] = (struct place){ KIND_ICE, cont_team, cont_plane, cont_ox, cont_oy, 1 };
    }
    cont_ok = 0;
    if (!nplaces) return;
    for (int k = 0; k < 2; k++) for (int t = 0; t < ROSTERS_MAX; t++) bg[k][t].seen = 0;
    static uint8_t idx[WIDE_MAX_W];
    static uint32_t at[WIDE_MAX_W];
    int logos = 0;
    int fade_team[4] = { -1, -1, -1, -1 }, fade_k[4][3];   /* (each palette line's logo fade this frame: logo_fade) */
    for (int i = 0; i < nplaces; i++) logos |= places[i].kind == KIND_LOGO;
    for (int y = 0; logos && y < h; y++) {               /* the logos placed, a pixel at a time */
        wide_line_at(v, y, idx, at);
        for (int x = 0; x < w; x++) {
            int p = WIDE_AT_PLANE(at[x]);
            if (!p || (drawn && drawn[y * 320 + x])) continue;
            int px = WIDE_AT_X(at[x]), py = WIDE_AT_Y(at[x]);
            uint16_t e = entry_at(v, &P, p, px >> 3, py >> 3);
            const struct tile *T = placed_tile(chr, e, p, px >> 3, py >> 3, &P);
            if (!T) T = solid_tile(v, &P, e, p, px >> 3, py >> 3);
            if (!T || T->kind != KIND_LOGO) continue;
            int u = px & 7, vv = py & 7;                     /* (the character's own pixel: the map's flips undone) */
            if (e & 0x800) u = 7 - u;
            if (e & 0x1000) vv = 7 - vv;
            const struct rosters_full *F = rosters_full_colour(T->team, NULL);
            int sx = T->flip & 1 ? 7 - u : u, sy = T->flip & 2 ? 7 - vv : vv;
            int at_px = (T->cy * 8 + sy) * ART_LOGO + T->cx * 8 + sx;
            uint32_t *o = &pic[y * pitch + x];
            int clear = (F->logo_px[at_px] & 15) == 0;      /* (the tile's own clear pixel: what is behind shows there) */
            if (!clear && ((F->logo_px[at_px] & 15) != (idx[x] & 15) || (idx[x] >> 4) != (e >> 13 & 3))) continue;
            uint32_t c = F->logo[at_px], a = c >> 24;
            typeof(bg[0][0]) *B = &bg[T->kind][T->team];
            if (a == 0 || clear) {                           /* (clear: the background, as this frame shows it, its fade too) */
                B->now = B->best = *o; B->seen = 1;
                if (a == 0) continue;                        /* (an edge of the picture over a clear pixel: blended over it, below) */
            }
            int line = e >> 13 & 3, team = T->team;
            if (fade_team[line] != team) { fade_team[line] = team; logo_fade(v0, team, line, fade_k[line]); }
            /* (the picture faded as the game's own logo is, over the background as this frame shows it: never brighter than the
             * picture round it while it fades, never black when the game's isn't, #290) */
            *o = blend(dim(c, fade_k[line]), B->seen ? B->now : B->best ? B->best : *o);
        }
    }
    /* the centre ice: the one placed with the most cells shown (the home team's, which the game draws), as big as the roster set
     * made it (the faceoff circle and round it) and centred on the game's own, over the rink's plane wherever the plane shows its
     * own centre ice or the bare ice: under the players (the cartridge's sprites, the PC's) and the lines. The picture has the
     * faceoff circle's ring in the season's colour: the game's own ring is painted over with it. With the arena text, its
     * lettering over it; with the Realistic red line, the season's line over all of it, from the boards to the boards, in place
     * of the game's */
    const struct place *V = NULL;
    for (int i = 0; i < nplaces; i++) if (places[i].kind == KIND_ICE && (!V || places[i].n > V->n)) V = &places[i];
    if (!V || V->plane == WIDE_FROM_WINDOW) return;
    const struct rosters_full *F = rosters_full_colour(V->team, NULL);
    if (!F || !F->has_ice || !F->ice_rw) return;
    int text = (want & 4) && F->has_text, lined = (want & 8) && F->line_w;
    int lp = lined ? line_period(F) : 0;             /* (the line's period: its pattern past the picture's ends) */
    int PW = P.pw * 8, PH = P.ph * 8;
    int bx = V->ox * 8 + F->ice_w / 2 - F->ice_rw / 2, by = V->oy * 8 + F->ice_h / 2 - F->ice_rh / 2;
    int rx = F->ice_rw / 2 - F->ice_w / 2, ry = F->ice_rh / 2 - F->ice_h / 2;   /* (the game's own centre ice in the picture) */
    /* (its middle on the screen this frame: the plane wraps round (256 rows, the screen 224, the rink taller), so of the places it
     * could be the one nearest last frame's, else the one in view; a picture kept where it was (sticky) only while it moves no
     * more than the camera does, with the game's own all off the screen and the ring round it not) */
    int mxc = 0, myc = 0, mid = 0;
    for (int y = 0; y < h && !mid; y++) {
        wide_line_at(v, y, idx, at);
        for (int x = 0; x < w; x++)
            if (WIDE_AT_PLANE(at[x]) == V->plane) {
                myc = ((by + F->ice_rh / 2 - (WIDE_AT_Y(at[x]) - y)) % PH + PH) % PH;
                mxc = ((bx + F->ice_rw / 2 - (WIDE_AT_X(at[x]) - x)) % PW + PW) % PW;
                mid = 1;
                break;
            }
    }
    if (!mid) return;
    int keep = V - places == sticky;
    int was = !keep && !(V->team == cont_team && V->plane == cont_plane && V->ox == cont_ox && V->oy == cont_oy) ? 0 : 1;
    if (!was && !keep) {                                /* (newly found: the one in view) */
        if (myc >= h + (PH - h) / 2) myc -= PH;
        if (mxc >= w + (PW - w) / 2) mxc -= PW;
    } else {
        int y0 = myc, x0 = mxc;
        if (myc - last_yc > PH / 2) myc -= PH; else if (last_yc - myc > PH / 2) myc += PH;
        if (mxc - last_xc > PW / 2) mxc -= PW; else if (last_xc - mxc > PW / 2) mxc += PW;
        /* (the game's own centre ice laid out this frame (not the sticky one) but followed to a place off the screen while the plane
         * shows it on the screen: there. The instant replay jumps the camera (rewind, the start again) further than the plane is
         * tall, so last frame's place was a wrap of the rink away and the game's own blocky picture showed with its dotted red
         * line, Abdul 2026-11-29) */
        if (!keep) {
            int vy = myc + F->ice_h / 2 > 0 && myc - F->ice_h / 2 < h, vx = mxc + F->ice_w / 2 > 0 && mxc - F->ice_w / 2 < w;
            for (int k = -1; k <= 1 && !vy; k++) { int c = y0 + k * PH; if (c + F->ice_h / 2 > 0 && c - F->ice_h / 2 < h) { myc = c; vy = 1; } }
            for (int k = -1; k <= 1 && !vx; k++) { int c = x0 + k * PW; if (c + F->ice_w / 2 > 0 && c - F->ice_w / 2 < w) { mxc = c; vx = 1; } }
        }
    }
    if (keep) {
        int moved = abs(myc - last_yc) > 24 || abs(mxc - last_xc) > 24;
        int ring_on = myc + F->ice_rh / 2 > 0 && myc - F->ice_rh / 2 < h && mxc + F->ice_rw / 2 > 0 && mxc - F->ice_rw / 2 < w;
        int edge = myc - F->ice_rh / 2 < 0 || myc + F->ice_rh / 2 > h || mxc - F->ice_rw / 2 < 0 || mxc + F->ice_rw / 2 > w;
        if (moved || !ring_on || !edge) return;
    }
    cont_ok = 1; cont_team = V->team; cont_plane = V->plane; cont_ox = V->ox; cont_oy = V->oy;
    last_xc = mxc; last_yc = myc;
    /* the ice: the commonest colour index of the rink round the game's own centre ice in the picture's box, its colour without the
     * game's fade (white ice too); the picture is blended over that and then faded as the game's colours are (never brighter than
     * the rink round it while it fades, #290). Any other index is a painted line (the red and blue lines, the circles), over the
     * picture as on a real rink: told by its index, which a fade leaves alone (a fade's tint made the ice look like a line by its
     * colour: a black box, #290) */
    static int count[64];
    memset(count, 0, sizeof count);
    int ice_idx = -1;
    uint32_t ice_u = 0;
    static short lo[256], hi[256], rxc[256];             /* (the red line's ends on each of its rows: the boards; the picture's middle there) */
    static uint8_t rmark[256][320];                     /* (its rows' pixels: 1 the rink's red, 0 something else of the rink, 2 not seen: a sprite over it) */
    if (h > 256) h = 256;
    if (w > 320) w = 320;
    for (int y = 0; y < h; y++) lo[y] = (short)w, hi[y] = -1, rxc[y] = -32768;
    memset(rmark, 2, sizeof rmark);
    for (int pass = 0; pass < 2; pass++) {
        if (pass == 1) {
            /* (the line's ends: the rink's red from the picture's edges outwards, a gap of more than 4 pixels of something else (the
             * boards' trim) its end; a sprite over it no gap. Not the reddish crowd or benches past the boards, Abdul: 'the red line is
             * being drawn in the crowd') */
            for (int y = 0; y < h; y++) {
                if (rxc[y] == -32768) continue;
                int l0 = rxc[y] - F->ice_rw / 2, r0 = rxc[y] + F->ice_rw / 2 - 1;
                lo[y] = (short)(l0 < 0 ? 0 : l0); hi[y] = (short)(r0 >= w ? w - 1 : r0);
                for (int x = l0 - 1, gap = 0; x >= 0; x--) {
                    if (x >= w) continue;
                    if (rmark[y][x] == 1) { gap = 0; lo[y] = (short)x; }
                    else if (rmark[y][x] == 0 && ++gap > 4) break;
                }
                for (int x = r0 + 1, gap = 0; x < w; x++) {
                    if (x < 0) continue;
                    if (rmark[y][x] == 1) { gap = 0; hi[y] = (short)x; }
                    else if (rmark[y][x] == 0 && ++gap > 4) break;
                }
            }
            /* (the line's rows share its ends: a row of the game's dashed line, its white checks a gap, stopped short and left the
             * game's own line showing past it, Abdul: 'i can see the old one') */
            for (int y = 0; y < h; y++) {
                if (rxc[y] == -32768) continue;
                int y1 = y, l = lo[y], r = hi[y];
                while (y1 + 1 < h && rxc[y1 + 1] != -32768) { y1++; if (lo[y1] < l) l = lo[y1]; if (hi[y1] > r) r = hi[y1]; }
                for (int k = y; k <= y1; k++) lo[k] = (short)l, hi[k] = (short)r;
                y = y1;
            }
            for (int i = 0; i < 64; i++) if (count[i] && (ice_idx < 0 || count[i] > count[ice_idx])) ice_idx = i;
            if (ice_idx < 0) return;
            ice_u = pclayers_unfaded(v, ice_idx);
        }
        int offx = 0, pyl = 0, known = 0;                  /* (the plane's place on this line: the bare ice is the backdrop, no plane's) */
        for (int y = 0; y < h; y++) {
            wide_line_at(v, y, idx, at);
            if (known) pyl++;
            for (int x = 0; x < w; x++)
                if (WIDE_AT_PLANE(at[x]) == V->plane) { offx = WIDE_AT_X(at[x]) - x; pyl = WIDE_AT_Y(at[x]); known = 1; break; }
            if (!known) continue;
            for (int x = 0; x < w; x++) {
                if (drawn && drawn[y * 320 + x]) continue;  /* (the PC's skaters, referee, bench: in front of the ice) */
                int p = WIDE_AT_PLANE(at[x]);
                int px, py;
                if (p == V->plane) px = WIDE_AT_X(at[x]), py = WIDE_AT_Y(at[x]);
                else if (!p && !idx[x]) px = x + offx, py = pyl;   /* (the backdrop, the bare ice: colour index 0, never a sprite's) */
                else continue;                              /* (a sprite, the other plane: in front of the ice) */
                /* (the picture's middle on the screen, from this pixel's place in the plane: the plane wraps round (256 rows, the
                 * screen 224), so a picture taller than the gap would show its far edge at the other side of the screen too, where the
                 * plane holds another part of the rink by now) */
                int yc = ((by + F->ice_rh / 2 - (py - y)) % PH + PH) % PH, xc = ((bx + F->ice_rw / 2 - (px - x)) % PW + PW) % PW;
                if (yc - myc > PH / 2) yc -= PH; else if (myc - yc > PH / 2) yc += PH;   /* (the place nearest the frame's: above) */
                if (xc - mxc > PW / 2) xc -= PW; else if (mxc - xc > PW / 2) xc += PW;
                int dx = x - xc + F->ice_rw / 2, dy = y - yc + F->ice_rh / 2;
                int inside = dx >= 0 && dx < F->ice_rw && dy >= 0 && dy < F->ice_rh;
                int lrow = lined && dy >= F->ice_rh / 2 - ROSTERS_LINE_H / 2 && dy < F->ice_rh / 2 + ROSTERS_LINE_H / 2;   /* (the red line's rows) */
                uint32_t *o = &pic[y * pitch + x];
                int ci = idx[x] ? idx[x] & 0x3F : v->s.reg[7] & 0x3F;   /* (its colour index: the backdrop's for the bare ice) */
                int own = inside && dx >= rx && dx < rx + F->ice_w && dy >= ry && dy < ry + F->ice_h;   /* (the game's own centre ice: all ours) */
                if (pass == 0) {
                    if (lrow) { rmark[y][x] = reddish(pclayers_unfaded(v, ci)) ? 1 : 0; rxc[y] = (short)xc; }   /* (by its colour without the fade) */
                    if (inside && !own) count[ci]++;
                    continue;
                }
                if (lrow) lrow = x >= lo[y] && x <= hi[y];
                if (inside && !lined && (own || ci == ice_idx)) {   /* (the game's red line on, through the picture: the game's own centre
                                                             * ice covers it, so the rink's line from beside the circle, its
                                                             * 8-pixel pattern, Abdul: 'the centre of the centre ice looks broken') */
                    int lc = plane_index(v, &P, V->plane, (V->ox - 7) * 8 + (px & 7), py);
                    if (lc && reddish(pclayers_unfaded(v, lc))) { *o = pclayers_faded(pclayers_unfaded(v, lc)); continue; }
                }
                if (!inside && !lrow) continue;
                float ex = (dx + 0.5f - F->ice_rw / 2.0f) / 42, ey = (dy + 0.5f - F->ice_rh / 2.0f) / 34, e = ex * ex + ey * ey;
                int ring = inside && e > 0.80f && e < 1.13f && ci != ice_idx;   /* (the game's faceoff circle: ours over it) */
                if (!own && !ring && !lrow && ci != ice_idx) continue;   /* (a line: over the picture) */
                uint32_t c = inside ? F->ice[dy * F->ice_rw + dx] : 0, t = inside && text ? F->text[dy * F->ice_rw + dx] : 0;
                if (!(c >> 24) && !(t >> 24) && !own && !ring && !lrow) continue;   /* (the game's own centre ice under the picture's clear: the ice) */
                uint32_t out = over(c, ice_u, FADE);
                if (t >> 24) out = over(t, out, 256);       /* (the lettering solid, not faded: Abdul 2026-11-29) */
                if (lrow) {
                    int lx = x - xc + F->line_w / 2;
                    if (lx < 0) lx = lp < F->line_w ? (lx % lp + lp) % lp : 0;
                    else if (lx >= F->line_w) lx = lp < F->line_w ? F->line_w - lp + (lx - (F->line_w - lp)) % lp : F->line_w - 1;
                    out = over(F->line[(dy - (F->ice_rh / 2 - ROSTERS_LINE_H / 2)) * F->line_w + lx], out, 256);   /* (the line as the game's: not faded) */
                }
                *o = pclayers_faded(out);
            }
        }
    }
}
