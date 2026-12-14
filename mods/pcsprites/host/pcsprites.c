/* RULE_PCSPRITES's host side (mods/pcsprites/pcsprites.c draws): where its data is, and the bus window it serves to the VDP's DMA.
 *
 * The data is the NHL 94 Genesis ROM build's output/pcs folder (its mods/pcsprites, made by the jersey-templates scripts from
 * NHL 95 PC's pictures and the cartridge's sprites: never in this repository). It is looked for, in order:
 *   NHL94_PCS              a folder named in the environment;
 *   <roster set>/pcs       the roster set's own (a league's data is made for its teams: PcsNumTeams must be its team count);
 *   pcs beside the program (for the cartridge's rosters, or any set without its own). */
#include <SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <mdrt/vdp.h>
#include "native.h"
#include "vdpstack.h"
#include "rom.h"
#include "rules.h"
#include "skintone.h"
#include "layers.h"
#include "../pcsprites.h"

static const char *pcs_dir(int k)
{
    static char buf[3][700];
    if (k == 0) {
        const char *env = getenv("NHL94_PCS");
        snprintf(buf[0], sizeof buf[0], "%s", env && *env ? env : "");
        return buf[0];
    }
    if (k == 1) {
        const char *d = rosters_dir();
        if (!d || !*d) buf[1][0] = 0;
        else snprintf(buf[1], sizeof buf[1], "%s/pcs", d);
        return buf[1];
    }
    if (k == 2) {
        char *base = SDL_GetBasePath();
        snprintf(buf[2], sizeof buf[2], "%spcs", base ? base : "");
        if (base) SDL_free(base);
        return buf[2];
    }
    return NULL;
}

/* the first folder is the one a change of roster set changes (the cache's key): the environment's, then the set's */
static const char *pcs_dir_keyed(int k)
{
    static char key[1400];
    if (k == 0) {
        snprintf(key, sizeof key, "%s|%s", pcs_dir(0), pcs_dir(1));
        return key;
    }
    return pcs_dir(k - 1);
}

void pcsprites_start(void)
{
    pcs_dir_hook = pcs_dir_keyed;
    rom_far_hook2 = pcs_far;
}

/* RULE_FACEOFF_PC 2: the close-up's crest in the logo's own colours (pcs_fo_crest: per char of the close-up, the crest pixels the
 * front player's jersey gives them). Each sprite pixel of the picture is traced to its char and the pixel in it (the sprite table
 * entry's size, link order and flips, as the VDP draws it); a crest pixel there is blended over what the cartridge's crest drew.
 * A whole 4:3 picture, over the men (native/layers.c), so under a fade it fades with them */
int pcs_fo_crest_on(void)
{
    uint16_t start;
    return pcs_fo_crest(&start) != NULL;
}
void pcs_fo_crest_present(const mdrt_vdp *v, uint32_t *pic, int w, int h, int pitch)
{
    uint16_t start;
    const uint32_t *map = pcs_fo_crest(&start);
    if (!map || w > 320 || h > 240 || !(v->s.reg[1] & 0x40)) return;
    static uint8_t ent[320 * 240], idx[320 * 240];
    vdpstack_use(v);
    vdpstack_draw(NULL, idx, NULL, ent, 0, h);
    unsigned sat = (unsigned)(mdrt_vdp_reg(v, 5) & (mdrt_vdp_width(v) == 320 ? 0x7E : 0x7F)) << 9;
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            int e = ent[y * 320 + x];
            if (e == 0xFF || !idx[y * 320 + x]) continue;
            unsigned o = (sat + (unsigned)e * 8) & 0xFFFF;
            int sy = (v->sat[e * 8] << 8 | v->sat[e * 8 + 1]) & 0x3FF, sz = v->sat[e * 8 + 2];
            unsigned tw = (unsigned)v->s.vram[(o + 4) & 0xFFFF] << 8 | v->s.vram[(o + 5) & 0xFFFF];
            int sx = (v->s.vram[(o + 6) & 0xFFFF] << 8 | v->s.vram[(o + 7) & 0xFFFF]) & 0x1FF;
            int cw = ((sz >> 2) & 3) + 1, ch = (sz & 3) + 1, dx = x - (sx - 128), dy = y - (sy - 128);
            if (dx < 0 || dy < 0 || dx >= cw * 8 || dy >= ch * 8) continue;
            if (tw & 0x0800) dx = cw * 8 - 1 - dx;                       /* (h flip) */
            if (tw & 0x1000) dy = ch * 8 - 1 - dy;                       /* (v flip) */
            int t = (int)((tw & 0x7FF) + (unsigned)(dx / 8) * (unsigned)ch + (unsigned)(dy / 8)) - start;
            if (t < 0 || t >= 179) continue;
            uint32_t c = map[t * 64 + (dy & 7) * 8 + (dx & 7)];
            if (!c) continue;
            unsigned a = c >> 24, under = pic[(long)y * pitch + x];
            unsigned r = (((c >> 16) & 255) * a + ((under >> 16) & 255) * (255 - a)) / 255;
            unsigned g = (((c >> 8) & 255) * a + ((under >> 8) & 255) * (255 - a)) / 255;
            unsigned b = ((c & 255) * a + (under & 255) * (255 - a)) / 255;
            pic[(long)y * pitch + x] = 0xFF000000u | r << 16 | g << 8 | b;
        }
}

/* The Game page's Close-up faces (Abdul 2026-12-13): PC, the close-up's takers' faces in NHL 95 PC's shading (pcs_fo_face: per char
 * of the close-up, its face pixels, their shade and whose); cartridge, the cartridge's two shades (the picture without this layer).
 * Each shade through the taker's skin tone (the Skin tones row, skintone.c): his tone's NHL 95 PC colours, or with none the PC's own
 * pinks. Traced and drawn as the full-colour crest, after it and after the skin tones (native/layers.c) */
static SDL_atomic_t fo_face_row;
void pcs_fo_face_set(int on) { SDL_AtomicSet(&fo_face_row, on != 0); }
int pcs_fo_face_on(void)
{
    uint16_t start;
    return SDL_AtomicGet(&fo_face_row) && pcs_fo_face(&start) != NULL;
}
/* shade k (0 light, 1 cheek, 2 neck, 3 jaw, 4 eye) in tone t (0 none) */
static uint32_t fo_face_rgb(int t, int k)
{
    static const uint32_t own[5] = { 0xE3A2A2, 0xE38282, 0xC36161, 0xA26161, 0xA24141 };   /* (NHL 95 PC's men: 85h, 86h, 88h, 87h, 8Ch) */
    static const int v[4] = { 0x85, 0x86, 0x49, 0x87 };
    uint32_t c;
    if (!t || !skintone_pc(t, v[k < 4 ? k : 3], &c)) return 0xFF000000u | own[k];
    if (k < 4) return c;
    return 0xFF000000u | (((c >> 16) & 255) * 6 / 10) << 16 | (((c >> 8) & 255) * 6 / 10) << 8 | (c & 255) * 6 / 10;   /* (the eye: the shade, darker) */
}
void pcs_fo_face_present(const mdrt_vdp *v, uint32_t *pic, int w, int h, int pitch)
{
    uint16_t start;
    const uint8_t *map = pcs_fo_face(&start);
    if (!map || !SDL_AtomicGet(&fo_face_row) || w > 320 || h > 240 || !(v->s.reg[1] & 0x40)) return;
    uint32_t col[2][5];
    for (int s = 0; s < 2; s++) {
        int t = skintone_fo_tone(s);
        for (int k = 0; k < 5; k++) col[s][k] = pclayers_faded(fo_face_rgb(t, k));
    }
    static uint8_t ent[320 * 240], idx[320 * 240], wh[320 * 240];
    vdpstack_use(v);
    vdpstack_draw(NULL, idx, wh, ent, 0, h);
    unsigned sat = (unsigned)(mdrt_vdp_reg(v, 5) & (mdrt_vdp_width(v) == 320 ? 0x7E : 0x7F)) << 9;
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            int e = ent[y * 320 + x];
            if (e == 0xFF || !idx[y * 320 + x] || (wh[y * 320 + x] & 7) != VS_S) continue;
            unsigned o = (sat + (unsigned)e * 8) & 0xFFFF;
            int sy = (v->sat[e * 8] << 8 | v->sat[e * 8 + 1]) & 0x3FF, sz = v->sat[e * 8 + 2];
            unsigned tw = (unsigned)v->s.vram[(o + 4) & 0xFFFF] << 8 | v->s.vram[(o + 5) & 0xFFFF];
            int sx = (v->s.vram[(o + 6) & 0xFFFF] << 8 | v->s.vram[(o + 7) & 0xFFFF]) & 0x1FF;
            int cw = ((sz >> 2) & 3) + 1, ch = (sz & 3) + 1, dx = x - (sx - 128), dy = y - (sy - 128);
            if (dx < 0 || dy < 0 || dx >= cw * 8 || dy >= ch * 8) continue;
            if (tw & 0x0800) dx = cw * 8 - 1 - dx;                       /* (h flip) */
            if (tw & 0x1000) dy = ch * 8 - 1 - dy;                       /* (v flip) */
            int t = (int)((tw & 0x7FF) + (unsigned)(dx / 8) * (unsigned)ch + (unsigned)(dy / 8)) - start;
            if (t < 0 || t >= 179) continue;
            unsigned f = map[t * 64 + (dy & 7) * 8 + (dx & 7)];
            if (!f || (f & 15) > 5) continue;
            pic[(long)y * pitch + x] = col[f >> 4 & 1][(f & 15) - 1];
        }
}
