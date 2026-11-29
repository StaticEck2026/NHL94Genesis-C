/* Team crests drawn by the host: a team's logo for the jersey it wears, and a logo shrunk for a small place on the screen.
 *
 * team_logo_for_jersey: the roster set's crest of the alternate jersey the team wears (art/logos/dark/ABBR_alt1.png ..., picked on the
 * select-sides screen), else its logo as the game has it (the roster set's, or the cartridge's: TeamLogoBitmaps, in its logo
 * colours). The logo box behind a logo (the colour at its corners, as far as it reaches in from the edges) is taken out.
 *
 * crest_shrink: full colour and anti-aliased, not the Genesis's colours (the picture is the host's): the logo fitted by its
 * outline into n x n, sampled 8 x 8 a pixel (bilinear, its alpha premultiplied, in linear light) and averaged, over black. A
 * logo whose edge is too dark to see on black gets a light rim (0.75 pixel, 55%), anti-aliased the same way; then a light unsharp
 * mask, as the area average is soft. */
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "native.h"
#include "rom.h"
#include "rosters.h"

#define LOGO 48
#define SS 8                                   /* samples a pixel, each way */

static float lin_of[256];
static void lin_init(void)
{
    if (lin_of[255] > 0.5f) return;
    for (int i = 0; i < 256; i++) {
        double c = i / 255.0;
        lin_of[i] = (float)(c <= 0.04045 ? c / 12.92 : pow((c + 0.055) / 1.055, 2.4));
    }
}
static int srgb8(float v)
{
    if (v <= 0) return 0;
    if (v >= 1) return 255;
    double c = v <= 0.0031308 ? v * 12.92 : 1.055 * pow(v, 1 / 2.4) - 0.055;
    return (int)(c * 255 + 0.5);
}

/* what of colour bg joins the picture's edges: clear */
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

int team_logo_for_jersey(int team, int side, uint32_t out[LOGO * LOGO], uint32_t *key)
{
    if (team < 0 || team >= ROSTERS_MAX) return -1;
    int k = native_jersey_alt(team, side);
    const uint32_t *alt = k ? rosters_alt_logo((uint16_t)team, k - 1) : NULL;
    if (!alt) alt = rosters_alt_logo((uint16_t)team, -1);   /* (the roster set's logo drawn for black, in full colour) */
    uint32_t h = 2166136261u;
#define MIX(v) (h = (h ^ (uint32_t)(v)) * 16777619u)
    MIX(team);
    if (alt) {
        memcpy(out, alt, sizeof(uint32_t) * LOGO * LOGO);
        for (int i = 0; i < LOGO * LOGO; i++) MIX(out[i]);
    } else {
        const struct RosterTeam *T = rosters_team((uint16_t)team);
        struct romsrc s;
        uint8_t px[LOGO * LOGO];
        romsrc_game(&s);
        if (art_logo_at(&s, T->logo, px) < 0) return -1;
        for (int i = 0; i < LOGO * LOGO; i++) {
            out[i] = px[i] ? 0xFF000000u | art_rgb(T->logo_colours[px[i] & 15]) : 0;
            MIX(out[i]);
        }
    }
#undef MIX
    clear_box(out, LOGO, LOGO);
    if (key) *key = h;
    return 0;
}

/* the premultiplied linear colour and alpha of src at (x, y), bilinear (pixel centres at .5) */
static void sample(const float *pm, int w, int h, float x, float y, float o[4])
{
    x -= 0.5f; y -= 0.5f;
    int x0 = (int)floorf(x), y0 = (int)floorf(y);
    float fx = x - (float)x0, fy = y - (float)y0;
    o[0] = o[1] = o[2] = o[3] = 0;
    for (int j = 0; j < 2; j++)
        for (int i = 0; i < 2; i++) {
            int xx = x0 + i, yy = y0 + j;
            if (xx < 0 || yy < 0 || xx >= w || yy >= h) continue;
            float wt = (i ? fx : 1 - fx) * (j ? fy : 1 - fy);
            const float *p = pm + 4 * (yy * w + xx);
            for (int c = 0; c < 4; c++) o[c] += wt * p[c];
        }
}

void crest_shrink(const uint32_t *argb, int w, int h, int n, uint32_t *out)
{
    lin_init();
    int G = n * SS;
    float *pm = malloc(sizeof *pm * 4 * (size_t)(w * h)), *g = malloc(sizeof *g * 4 * (size_t)(G * G)), *m = malloc(sizeof *m * 2 * (size_t)(G * G));
    if (!pm || !g || !m) { free(pm); free(g); free(m); for (int i = 0; i < n * n; i++) out[i] = 0xFF000000u; return; }
    int x0 = w, y0 = h, x1 = -1, y1 = -1;
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            uint32_t c = argb[y * w + x];
            float a = (float)(c >> 24) / 255;
            float *p = pm + 4 * (y * w + x);
            p[0] = lin_of[(c >> 16) & 255] * a; p[1] = lin_of[(c >> 8) & 255] * a; p[2] = lin_of[c & 255] * a; p[3] = a;
            if (a > 0) { if (x < x0) x0 = x; if (x > x1) x1 = x; if (y < y0) y0 = y; if (y > y1) y1 = y; }
        }
    if (x1 < 0) { x0 = y0 = 0; x1 = w - 1; y1 = h - 1; }
    float side = (float)((x1 - x0 > y1 - y0 ? x1 - x0 : y1 - y0) + 1), cx = (float)(x0 + x1 + 1) / 2, cy = (float)(y0 + y1 + 1) / 2;
    for (int y = 0; y < G; y++)                                  /* (the samples: the logo fitted by its outline) */
        for (int x = 0; x < G; x++)
            sample(pm, w, h, cx + ((float)x + 0.5f) / (float)G * side - side / 2, cy + ((float)y + 0.5f) / (float)G * side - side / 2, g + 4 * (y * G + x));
    /* its edge: the samples within 2 of a clear one; too dark (their median brightness, linear) and it gets a rim */
    int band = 0, dark = 0;
    for (int y = 0; y < G; y++)
        for (int x = 0; x < G; x++) {
            const float *p = g + 4 * (y * G + x);
            if (p[3] <= 0.5f) continue;
            int edge = 0;
            for (int dy = -2; dy <= 2 && !edge; dy++)
                for (int dx = -2; dx <= 2 && !edge; dx++) {
                    int xx = x + dx, yy = y + dy;
                    edge = xx < 0 || yy < 0 || xx >= G || yy >= G || g[4 * (yy * G + xx) + 3] < 0.5f;
                }
            if (!edge) continue;
            band++;
            dark += (0.2126f * p[0] + 0.7152f * p[1] + 0.0722f * p[2]) / p[3] < 0.06f;
        }
    if (band && dark * 2 > band) {                               /* (the rim: the alpha spread 0.75 pixel, a square's max, under the logo) */
        int r = (SS * 3 + 2) / 4;
        float rim = lin_of[190];
        for (int y = 0; y < G; y++)
            for (int x = 0; x < G; x++) {
                float a = 0;
                for (int dx = -r; dx <= r; dx++) { int xx = x + dx; if (xx >= 0 && xx < G && g[4 * (y * G + xx) + 3] > a) a = g[4 * (y * G + xx) + 3]; }
                m[y * G + x] = a;
            }
        for (int y = 0; y < G; y++)
            for (int x = 0; x < G; x++) {
                float a = 0;
                for (int dy = -r; dy <= r; dy++) { int yy = y + dy; if (yy >= 0 && yy < G && m[yy * G + x] > a) a = m[yy * G + x]; }
                m[G * G + y * G + x] = a;
            }
        for (int i = 0; i < G * G; i++) {
            float *p = g + 4 * i, ra = m[G * G + i] * 0.55f, k = (1 - p[3]) * ra;
            p[0] += k * rim; p[1] += k * rim; p[2] += k * rim; p[3] += k;
        }
    }
    int *rgb = malloc(sizeof *rgb * 3 * (size_t)(n * n));
    if (!rgb) { free(pm); free(g); free(m); for (int i = 0; i < n * n; i++) out[i] = 0xFF000000u; return; }
    for (int y = 0; y < n; y++)                                  /* (the area average, over black: the premultiplied colour) */
        for (int x = 0; x < n; x++) {
            float c[3] = { 0, 0, 0 };
            for (int j = 0; j < SS; j++)
                for (int i = 0; i < SS; i++) {
                    const float *p = g + 4 * ((y * SS + j) * G + x * SS + i);
                    c[0] += p[0]; c[1] += p[1]; c[2] += p[2];
                }
            for (int k = 0; k < 3; k++) rgb[3 * (y * n + x) + k] = srgb8(c[k] / (SS * SS));
        }
    for (int y = 0; y < n; y++)                                  /* (the unsharp mask: half the difference from a 1-2-1 blur) */
        for (int x = 0; x < n; x++) {
            int o[3];
            for (int k = 0; k < 3; k++) {
                int b = 0, wsum = 0;
                for (int dy = -1; dy <= 1; dy++)
                    for (int dx = -1; dx <= 1; dx++) {
                        int xx = x + dx < 0 ? 0 : x + dx >= n ? n - 1 : x + dx, yy = y + dy < 0 ? 0 : y + dy >= n ? n - 1 : y + dy;
                        int wt = (dx ? 1 : 2) * (dy ? 1 : 2);
                        b += wt * rgb[3 * (yy * n + xx) + k];
                        wsum += wt;
                    }
                int v = rgb[3 * (y * n + x) + k], s = v + (v - b / wsum) / 2;
                o[k] = s < 0 ? 0 : s > 255 ? 255 : s;
            }
            out[y * n + x] = 0xFF000000u | (uint32_t)o[0] << 16 | (uint32_t)o[1] << 8 | (uint32_t)o[2];
        }
    free(rgb); free(pm); free(g); free(m);
}
