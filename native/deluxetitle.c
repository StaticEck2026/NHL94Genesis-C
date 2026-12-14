/* The NHL 94 Deluxe Edition title (deluxetitle.h): the Title page row's Deluxe Edition, as the NHL 94 Genesis ROM's deluxetitle mod
 * shows it on a cartridge, here in full colour at square pixels (299 x 224 in 4:3, 398 x 224 in 16:9) while the cartridge's own
 * title runs (src/title.c TitleScreen: its song, credits, timing and Start are the game's, untouched; nothing here touches the game).
 *
 * The picture is three layers made from Abdul's master art (not in this repo: the deluxe-title folder beside the program, or
 * DELUXE_TITLE_DIR, with 1993-94/ and current/ in it, each native-<4x3|16x9>-{photo,top,lockup}.png): the photo, the top logos
 * and the lock-up, each logo layer with its own shadow in its alpha. The logos slide in as the cartridge brings in its shield,
 * NHLPA logo and title: after $50 frames, 20 game pixels a frame (scaled to the picture), the top logos from the left (each line
 * starting -640 - (line + 1) / 2 out), the lock-up from the right (256 + 4 a line below its top), at sub-pixel positions. The era
 * is the roster set's: the cartridge's (and any set of 28 teams or fewer) 1993-94, a set with more teams the current one.
 *
 * The credits are the cartridge's, read from plane A (its small font's tiles where the title put them), each character drawn at
 * its own pixels at its column's place, in white with a black shadow. The game's fades go through it (the colour RAM against
 * the fade's target). */
#include "deluxetitle.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <SDL.h>
#include "mdrt/vdp.h"
#include "mdrt/png.h"
#include "game.h"
#include "native.h"
#include "symbols_gen.h"
#include "rom.h"
#include "mods_tree.h"

static uint32_t credits_hook(int list);
uint32_t deluxetitle_credits(int list) { return credits_hook(list); }

enum { H = 224, MAXW = 398 };
typedef struct { int w, h; float *px; } layer;          /* premultiplied RGBA, 0-1 */
static struct { int loaded, era, wide; layer photo, top, lock; int lock_top; } A;
static int on;
static struct { int active; uint16_t v0; long full; int t; } T;

/* with the Deluxe Edition the attract mode's High Score Productions page is gone, as in the ROM's deluxetitle mod (its
 * HiScoreScreen only returns; the Deluxe credits name them): ui.c HiScoreScreen's host hook, as if the page ran to its end */
static int era_now(void);
static int strip_on(void) { return on && era_now() == 0; }   /* (the 1993-94 title's credits strip, title.c title_strip_credits) */
void deluxetitle_set(int v)
{
    on = v != 0;
    hiscore_skip_hook = on ? deluxetitle_on : NULL;
    title_credits_hook = on ? credits_hook : NULL;
    title_strip_hook = on ? strip_on : NULL;
}
int deluxetitle_on(void) { return on; }

static void layer_free(layer *l) { free(l->px); l->px = NULL; l->w = l->h = 0; }
static int layer_load(const char *dir, const char *name, layer *l)
{
    char path[1024];
    snprintf(path, sizeof path, "%s/%s", dir, name);
    mdrt_png p;
    if (art_load(path, &p, 0, H) != 1) return -1;
    l->w = p.width; l->h = p.height;
    l->px = malloc((size_t)l->w * l->h * 4 * sizeof(float));
    if (!l->px) { mdrt_png_free(&p); return -1; }
    for (long i = 0; i < (long)l->w * l->h; i++) {
        uint32_t c = p.rgba[i];
        float a = (float)(c >> 24) / 255.0f;
        l->px[i * 4] = (float)((c >> 16) & 255) / 255.0f * a;
        l->px[i * 4 + 1] = (float)((c >> 8) & 255) / 255.0f * a;
        l->px[i * 4 + 2] = (float)(c & 255) / 255.0f * a;
        l->px[i * 4 + 3] = a;
    }
    mdrt_png_free(&p);
    return 0;
}

/* the roster set's era: 1 current (a set of more than 28 teams), 0 1993-94 (the cartridge's) */
static int era_now(void)
{
    const char *d = rosters_dir();
    if (!d || !*d) return 0;
    char path[1024];
    snprintf(path, sizeof path, "%s/teams.csv", d);
    FILE *f = fopen(path, "r");
    if (!f) return 0;
    char line[512];
    int rows = 0;
    while (fgets(line, sizeof line, f)) if (line[0] != '#' && line[0] != '\n' && line[0] != '\r') rows++;
    fclose(f);
    return rows - 1 > 28;
}

/* The credits under the title: the NHL 94 Genesis ROM's (its tools/credits.js, as mods_tree.h mt_credits[]) for the mods on
 * in this game (frontend_mod_on: their Game rows away from Cartridge), the native pages, the era's (current: references and
 * trademarks), as the cartridge's Strings (word length, text, even) for title.c at TITLE_CREDITS_FAR: the first page, then the
 * rest ended as CreditsList is */
static uint8_t cred[16384];
static uint32_t cred_n, cred_list;
static int cred_line(const char *t)
{
    size_t n = strlen(t), len = 2 + n + (n & 1);
    if (n > 32 || cred_n + len + 16 > sizeof cred) return -1;
    cred[cred_n] = (uint8_t)(len >> 8); cred[cred_n + 1] = (uint8_t)len;
    memcpy(cred + cred_n + 2, t, n);
    if (n & 1) cred[cred_n + 2 + n] = 0;
    cred_n += (uint32_t)len;
    return 0;
}
static void cred_end(void) { cred[cred_n++] = 0; cred[cred_n++] = 4; cred[cred_n++] = 0xFF; cred[cred_n++] = 0; }   /* (String CC_PageEnd) */
static void cred_page(const char *const *l, int n)
{
    for (int i = 0; i < n; i++) if (l[i] && *l[i] && cred_line(l[i])) return;
    cred_end();
    if (cred_list == 0) cred_list = cred_n;                /* (the rest start after the first page) */
}
static int cred_any(const char *const *any) { for (; any && *any; any++) if (frontend_mod_on(*any)) return 1; return 0; }
static void credits_make(void)
{
    int modern = era_now();
    cred_n = cred_list = 0;
    for (int i = 0; i < MT_CREDITS; i++) {
        const mt_credit *c = &mt_credits[i];
        if (c->kind == 0) {
            int show = c->when ? (!strcmp(c->when, "always") || !strcmp(c->when, "native") || (!strcmp(c->when, "current") && modern)) : cred_any(c->any);
            if (show) cred_page(c->text, 4);
            continue;
        }
        if (c->kind != 1) continue;
        /* a group: the names whose mods are on, up to 3 a line (28 characters), 2 lines a page under the head (3 with none) */
        char lines[24][40];
        int nl = 0, names_in[24] = { 0 };
        for (int j = i + 1; j < MT_CREDITS && mt_credits[j].kind == 2; j++) {
            if (!cred_any(mt_credits[j].any)) continue;
            const char *nm = mt_credits[j].text[0];
            if (nl && names_in[nl - 1] < 3 && strlen(lines[nl - 1]) + 3 + strlen(nm) <= 28) {
                strcat(lines[nl - 1], "   "); strcat(lines[nl - 1], nm); names_in[nl - 1]++;
            } else if (nl < 24) { snprintf(lines[nl], sizeof lines[nl], "%s", nm); names_in[nl++] = 1; }
        }
        const char *head = c->text[0] && *c->text[0] ? c->text[0] : NULL;
        int per = head ? 2 : 3;
        for (int k = 0; k < nl; k += per) {
            const char *pg[4] = { head ? head : lines[k], NULL, NULL, NULL };
            int m = 1;
            for (int q = head ? k : k + 1; q < k + per && q < nl; q++) pg[m++] = lines[q];
            cred_page(pg, m);
        }
    }
    cred[cred_n++] = 0; cred[cred_n++] = 2;                /* (the end, as the cartridge's: dc.w 2, a page end, an empty page) */
    cred_end();
    cred_end();
    title_credits = cred;
    title_credits_len = cred_n;
}
static uint32_t credits_hook(int list)
{
    if (list == 0) credits_make();
    return TITLE_CREDITS_FAR + (list ? cred_list : 0);
}

static int load(int era, int wide)
{
    if (A.loaded && A.era == era && A.wide == wide) return A.loaded > 0;
    layer_free(&A.photo); layer_free(&A.top); layer_free(&A.lock);
    A.era = era; A.wide = wide; A.loaded = -1;
    char dir[1024];
    const char *env = getenv("DELUXE_TITLE_DIR");
    char *base = SDL_GetBasePath();
    if (env && *env) snprintf(dir, sizeof dir, "%s/%s", env, era ? "current" : "1993-94");
    else snprintf(dir, sizeof dir, "%sdeluxe-title/%s", base ? base : "", era ? "current" : "1993-94");
    SDL_free(base);
    const char *asp = wide ? "16x9" : "4x3";
    char n1[64], n2[64], n3[64];
    snprintf(n1, sizeof n1, "native-%s-photo.png", asp);
    snprintf(n2, sizeof n2, "native-%s-top.png", asp);
    snprintf(n3, sizeof n3, "native-%s-lockup.png", asp);
    if (layer_load(dir, n1, &A.photo) || layer_load(dir, n2, &A.top) || layer_load(dir, n3, &A.lock)
        || A.photo.w > MAXW || A.top.w != A.photo.w || A.lock.w != A.photo.w) {
        static int said;
        if (!said++) fprintf(stderr, "deluxetitle: no Deluxe Edition title art in %s (the cartridge's title instead)\n", dir);
        return 0;
    }
    A.lock_top = 0;                                         /* (the lock-up's first line: where its rows' steps start) */
    for (int y = 0; y < H && !A.lock_top; y++)
        for (int x = 0; x < A.lock.w; x++) if (A.lock.px[((long)y * A.lock.w + x) * 4 + 3] >= 2.0f / 255.0f) { A.lock_top = y ? y : 1; break; }
    A.loaded = 1;
    return 1;
}

int deluxetitle_ready(void) { return on && A.loaded > 0; }

/* a layer's line y moved right by s pixels (fractional: between two pixels), over dst */
static void line_over(const layer *l, int y, float s, float *dst)
{
    int w = l->w;
    const float *row = l->px + (long)y * w * 4;
    for (int x = 0; x < w; x++) {
        float sx = (float)x - s;
        int i0 = (int)SDL_floorf(sx);
        float f = sx - (float)i0;
        float c[4] = { 0, 0, 0, 0 };
        if (i0 >= 0 && i0 < w) for (int k = 0; k < 4; k++) c[k] += row[i0 * 4 + k] * (1 - f);
        if (i0 + 1 >= 0 && i0 + 1 < w) for (int k = 0; k < 4; k++) c[k] += row[(i0 + 1) * 4 + k] * f;
        if (c[3] <= 0) continue;
        float *d = dst + x * 3;
        for (int k = 0; k < 3; k++) d[k] = d[k] * (1 - c[3]) + c[k];
    }
}

/* the fade, 0-256: the colour RAM against the fade's target (a fade out's target is black: the brightest seen stands for full) */
static int fade_of(const mdrt_vdp *v)
{
    long now = 0, want = 0;
    for (int i = 0; i < 64; i++) {
        uint16_t c = v->s.cram[i], t = g.palfadenew[i];
        now += (c >> 1 & 7) + (c >> 5 & 7) + (c >> 9 & 7);
        want += (t >> 1 & 7) + (t >> 5 & 7) + (t >> 9 & 7);
    }
    if (want > T.full) T.full = want;
    if (T.full <= 0) return 256;
    long f = now * 256 / T.full;
    return f > 256 ? 256 : (int)f;
}

/* the credits: plane A's cells on the lines under the picture (the window covers lines 0-183), each character's tile at its own
 * pixels at its column's place: colour 13 (the face) white, 1 (its shadow) black */
static void credits(const mdrt_vdp *v, float *pic, int W)
{
    uint16_t base = 0xC000;                                 /* (title.c screen_layout: plane A at $C000, 128 cells a row) */
    int vs = (int16_t)g.Vscroll;
    float kx = A.wide ? (float)W / 320.0f : (float)W / 256.0f;   /* (4:3: the picture's 256 columns across W; 16:9: the middle 256 of 320) */
    float x0 = A.wide ? (float)W * 32.0f / 320.0f : 0.0f;
    for (int y = 184; y < H; y++) {
        int py = (y + vs) & 255, row = py >> 3, ty = py & 7;
        for (int col = 0; col < 32; col++) {
            uint32_t a = base + (uint32_t)(row * 128 + col) * 2;
            uint16_t e = (uint16_t)(v->s.vram[a & 0xFFFF] << 8 | v->s.vram[(a + 1) & 0xFFFF]);
            int tile = e & 0x7FF;
            if (!tile || tile == 0x7FF) continue;
            const uint8_t *t = &v->s.vram[tile * 32 + ty * 4];
            int cx = (int)(x0 + (float)col * 8.0f * kx + 0.5f);
            for (int k = 0; k < 8; k++) {
                int ix = t[k >> 1] >> (k & 1 ? 0 : 4) & 15, ox = cx + k;
                if ((ix != 13 && ix != 1) || ox < 0 || ox >= W) continue;
                float *d = pic + ((long)y * W + ox) * 3;
                d[0] = d[1] = d[2] = ix == 13 ? 1.0f : 0.0f;
            }
        }
    }
}

int deluxetitle_present(const mdrt_vdp *v, uint32_t *out, int opitch, int w, int h, int wide)
{
    if (!on || mdrt_vdp_width(v) != 256 || h != H || (g.VBint != SYM_VBlank_TitleScreen && !T.active)) { T.active = 0; return w; }
                                                          /* (once up it stays through the cartridge's fade out after Start, until the
                                                           * next screen's width) */
    if (!load(era_now(), wide)) return w;
    int title = g.VBint == SYM_VBlank_TitleScreen;
    if (!T.active) { T.active = 1; T.v0 = g.Vcount; T.full = 0; T.t = 0; }
    if (title) T.t = (uint16_t)(g.Vcount - T.v0);
    int steps = T.t - 0x50;                                 /* (the line scroll's first step after $50 frames, then one a frame) */
    if (steps < 0) steps = 0;
    int W = A.photo.w;
    static float pic[H * MAXW * 3];
    for (long i = 0; i < (long)W * H; i++) for (int k = 0; k < 3; k++) pic[i * 3 + k] = A.photo.px[i * 4 + k];
    float kx = (float)W / 256.0f;
    for (int y = 0; y < H; y++) {
        float vt = -(640.0f + (float)((y + 1) / 2)) * kx + 20.0f * kx * (float)steps;
        if (vt > 0) vt = 0;
        float vk = (256.0f + 4.0f * (float)(y > A.lock_top ? y - A.lock_top : 0)) * kx - 20.0f * kx * (float)steps;
        if (vk < 0) vk = 0;
        line_over(&A.top, y, vt, pic + (long)y * W * 3);
        line_over(&A.lock, y, vk, pic + (long)y * W * 3);
    }
    if (title_strip_y < H)                                /* the strip: the VDP's shadow, half each colour, under the credits */
        for (long i = (long)(title_strip_y < 0 ? 0 : title_strip_y) * W * 3; i < (long)W * H * 3; i++) pic[i] *= 0.5f;
    if (title) credits(v, pic, W);
    int fade = fade_of(v);
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) {
            const float *s = pic + ((long)y * W + x) * 3;
            uint32_t c = 0xFF000000u;
            for (int k = 0; k < 3; k++) {
                int b = (int)(s[k] * 255.0f + 0.5f) * fade / 256;
                c |= (uint32_t)(b < 0 ? 0 : b > 255 ? 255 : b) << (16 - 8 * k);
            }
            out[(long)y * opitch + x] = c;
        }
    return W;
}
