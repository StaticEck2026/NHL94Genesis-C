/* The host's layers over the game's finished picture, through the game's fades (layers.h): white ice (whiteice.c) and an
 * extension's pictures (native/ext.h ext_layers_begin / ext_layers). They look for the cartridge's colours (the ice, the red line,
 * the logo's), which a fade (cramfade) has changed: so while one runs they are put on the picture as it is without the fade (the
 * colours in pclayers_fade_now.from, each pixel's colour RAM entry found by drawing the VDP again with entry i as colour i), and what
 * they changed is then faded as the cartridge's colours are, a level (34) a step: toward black each component less by the steps
 * taken, from it at most the level reached. Where the picture drawn again is not the one shown (a raster effect), that pixel is left
 * as it is. Nothing is drawn on the black between screens (#215). */
#include "layerorder.h"
#include "vdpstack.h"
#include "layers.h"
#include <string.h>
#include "mdrt/vdp.h"
#include "frame.h"
#include "game.h"
#include "whiteice.h"
#include "benchfloor.h"
#include "skintone.h"
#include "benchstaff.h"
#include "rinklines.h"
#include "ext.h"
#include "native.h"   /* (pcs_fo_crest_on: mods/pcsprites/host) */

struct pclayers_fade pclayers_fade_now;
#define fade_on pclayers_fade_now.on
#define fade_black pclayers_fade_now.black
#define fade_rink pclayers_fade_now.rink
#define fade_u pclayers_fade_now.from


/* A fade (between plays, the pause, to and from the penalty screen): cramfade steps each colour's components toward palfadenew, one
 * step of 2 a time, red, green and blue in turn. Pictures not in colour RAM (an extension's) are dimmed the same way: toward black,
 * each component less by the steps taken so far (the most any colour has come down from the colours before the fade); from black, each
 * component at most as bright as the brightest the colours have come up to. Per component: fade_sub[k] / fade_cap[k], a level 34 (MDRT_RGB_GPGX). */
static int fade_sub[3], fade_cap[3] = { 255, 255, 255 };
/* a game's picture (the pause screen too: its rink strip has the skaters). dfok is set by each frame of play (setvideo), so a fade the
 * game waits through (back from the pause screen, the penalty screen) has it clear: fade_rink, the fade of a game's colours (the last
 * steady colours were a game's) */
static int game_drawn(void) { return g.demoflag && ((g.disflags & HI(dfok)) || frame_paused()); }
/* a frame the game took too long for (a goal's frame: the summary, the board) shows the last one again, dfok still clear: a game's
 * picture held, up to 3 frames, its colours unchanged (the overlays stayed; they went for one frame on a goal: Abdul 2026-11-30) */
static int lag_frames = -1;
int pclayers_held(void) { return lag_frames > 0; }
int pclayers_game_shown(void) { return game_drawn() || pclayers_held(); }
#define game_shown pclayers_game_shown
static int rink_seen;
static uint16_t game_pal[64];                               /* (rink_seen) the game's colours */
/* Smooth fades (the Game page's row, pclayers_smooth_set): the cartridge steps each colour one component at a time (the 3-bit
 * levels, red, green, blue in turn), so a fade's colours pass through other hues on the way. With this on, a fade from black or to
 * black is shown as the whole picture (the colours without the fade, every layer of ours on it) scaled toward or from black, in the
 * same 24 vblanks as the cartridge's (palcount $17 to 0, a step each); a fade between two lit sets (a menu's blinking line, a screen
 * brightened from dim) each colour on a straight way from one to the other (the host's layers there as the cartridge fades them).
 * Drawn only: colour RAM and the game are the cartridge's. */
static int sm_set;                                          /* (the row) */
static int sm_on;                                           /* (this frame: 1 a fade from or to black, 2 one between two lit sets) */
static int sm_b;                                            /* (its level: 0 black .. 256 the colours) */
static int sm_prev = -1;                                    /* (palcount the frame before) */
static uint16_t sm_from[64], sm_last[64];                   /* (the colours the fade comes from; the colour RAM the frame before) */
static uint32_t sm_lerp[64];                                /* (sm_on 2: each entry's colour this frame) */
void pclayers_smooth_set(int on) { sm_set = on != 0; }
int pclayers_smooth_on(void) { return sm_set; }
static uint32_t sm_scale(uint32_t c, int b)
{
    uint32_t o = 0xFF000000u;
    for (int k = 0; k < 3; k++) {
        int sh = 16 - 8 * k;
        o |= (uint32_t)(((int)(c >> sh & 255) * b + 128) >> 8) << sh;
    }
    return o;
}
static int sm_dark(const uint16_t *p) { for (int i = 0; i < 64; i++) if (p[i] & 0xEEE) return 0; return 1; }
static int sm_dark_target(void) { for (int i = 0; i < 64; i++) if (g.palfadenew[i] & 0xEEE) return 0; return 1; }
static void sm_update(const mdrt_vdp *vdp)
{
    int pc = (int16_t)g.palcount, stepping = pc >= 0 && pc < 0x18;
    if (!stepping) memcpy(sm_from, vdp->s.cram, sizeof sm_from);          /* (no step yet, or none: the colours shown) */
    else if (sm_prev >= 0 && sm_prev < 0x18 && pc > sm_prev) memcpy(sm_from, sm_last, sizeof sm_from);   /* (a fade started again) */
    sm_prev = pc;
    memcpy(sm_last, vdp->s.cram, sizeof sm_last);
    sm_on = 0;
    if (!sm_set || !stepping) return;
    int from_dark = sm_dark(sm_from), to_dark = sm_dark_target(), differ = 0;
    for (int i = 0; i < 64; i++) differ |= (sm_from[i] ^ g.palfadenew[i]) & 0xEEE;
    if (!differ) return;                                    /* (nothing to fade) */
    int t = 0x18 - pc;                                      /* (steps taken: 1 .. 24) */
    if (from_dark != to_dark) {                             /* (from or to black: the picture scaled) */
        sm_on = 1;
        sm_b = (from_dark ? t : 0x18 - t) * 256 / 0x18;
        for (int i = 0; i < 64; i++) fade_u[i] = from_dark ? g.palfadenew[i] : sm_from[i];   /* (the colours without the fade) */
        fade_on = 1;
        fade_black = 0;
        return;
    }
    sm_on = 2;                                              /* (between two lit sets: each colour on its way from one to the other) */
    for (int i = 0; i < 64; i++) {
        uint32_t f = whiteice_rgb(0xFF000000u | mdrt_vdp_rgb(sm_from[i], MDRT_RGB_GPGX)), o = 0xFF000000u;
        uint32_t w = whiteice_rgb(0xFF000000u | mdrt_vdp_rgb(g.palfadenew[i], MDRT_RGB_GPGX));
        for (int k = 0; k < 3; k++) {
            int sh = 16 - 8 * k, x = (int)(f >> sh & 255), y = (int)(w >> sh & 255);
            o |= (uint32_t)((x * (0x18 - t) + y * t + 12) / 0x18) << sh;
        }
        sm_lerp[i] = o;
    }
    if (!fade_on) {                                         /* (the cartridge's steps already there: its layers as they are) */
        fade_on = 1;
        fade_black = 0;
        for (int k = 0; k < 3; k++) { fade_sub[k] = 0; fade_cap[k] = 255; }
        for (int i = 0; i < 64; i++) fade_u[i] = g.palfadenew[i];
    }
}
uint32_t pclayers_fade_level(uint32_t c)
{
    if (sm_on == 1) return sm_scale(c, sm_b);
    uint32_t o = 0xFF000000u;
    for (int k = 0; k < 3; k++) {
        int sh = 16 - 8 * k, v = (int)(c >> sh & 255) - fade_sub[k];
        if (v < 0) v = 0;
        if (v > fade_cap[k]) v = fade_cap[k];
        o |= (uint32_t)v << sh;
    }
    return o;
}
uint32_t pclayers_faded(uint32_t c) { return fade_on ? pclayers_fade_level(c) : c; }
uint32_t pclayers_unfaded(const mdrt_vdp *vdp, int i)
{
    return whiteice_rgb(0xFF000000u | mdrt_vdp_rgb(fade_on ? fade_u[i & 63] : vdp->s.cram[i & 63], MDRT_RGB_GPGX));
}
static int lvl(unsigned c, int k) { return (int)(c >> (4 * k + 1) & 7); }   /* (component k, 0 red, of a bus format colour: 0..7) */
static void fade_update(const mdrt_vdp *vdp)
{
    static uint16_t steady[64];                             /* the colours the last time no fade ran and they were lit */
    static int have_steady;
    int lit_cur = 0, lit_tgt = 0, lit_st = 0;
    if (game_drawn()) lag_frames = 0;
    else if (lag_frames >= 0 && lag_frames < 3 && g.demoflag && !frame_sideview() && !memcmp(vdp->s.cram, game_pal, sizeof game_pal)) lag_frames++;
    else lag_frames = -1;
    for (int i = 0; i < 64; i++)
        for (int k = 0; k < 3; k++) { lit_cur += lvl(vdp->s.cram[i], k); lit_tgt += lvl(g.palfadenew[i], k); lit_st += have_steady ? lvl(steady[i], k) : 0; }
    /* (a fade whose colours have arrived, palcount not yet run out: steady, not a fade down from the colours before it, which
     * dimmed the pictures to black for its last frames after every fade up, #297) */
    int fading = (int16_t)g.palcount >= 0 && memcmp(vdp->s.cram, g.palfadenew, sizeof vdp->s.cram) != 0;
    int before = lit_st > 0 ? 1 : lit_tgt > 0 ? 2 : 0;      /* (the colours the fade comes from: the steady ones, else palfadenew) */
    if (!fading && !(before && lit_cur * 8 < (before == 1 ? lit_st : lit_tgt))) {   /* (no fade, and not left black by one: forceblack keeps palfadenew) */
        memcpy(steady, vdp->s.cram, sizeof steady);
        have_steady = lit_cur > 0;
        fade_on = 0; fade_black = lit_cur == 0;
        static int after;                                     /* (frames since a fade of a game's colours ended, the game not yet drawing: dfok clear) */
        after = fade_rink || after ? after + 1 : 0;
        fade_rink = !game_shown() && after > 0 && after <= 8 && !memcmp(vdp->s.cram, game_pal, sizeof game_pal);
        if (!fade_rink) after = 0;
        if (lit_cur && (rink_seen = game_shown() || fade_rink)) memcpy(game_pal, vdp->s.cram, sizeof game_pal);
        return;
    }
    fade_on = 1;
    fade_black = lit_cur == 0;
    fade_rink = rink_seen && (lit_tgt <= lit_cur || !memcmp(g.palfadenew, game_pal, sizeof game_pal));   /* (up from black: to the game's colours) */
    for (int k = 0; k < 3; k++) {
        int down = 0, up = 0;
        for (int i = 0; i < 64; i++) {
            int c = lvl(vdp->s.cram[i], k), b = before == 1 ? lvl(steady[i], k) : before == 2 ? lvl(g.palfadenew[i], k) : c;
            if (b - c > down) down = b - c;
            if (c > up) up = c;
        }
        int brighten = fading && lit_tgt > lit_cur;          /* (toward brighter colours: up from black) */
        fade_sub[k] = brighten ? 0 : down * 34;              /* (a level is 34 in the picture: MDRT_RGB_GPGX) */
        fade_cap[k] = brighten && up < 7 ? up * 34 : 255;
    }
    int brighten = fading && lit_tgt > lit_cur;
    memcpy(fade_u, brighten || before == 2 ? g.palfadenew : before == 1 ? steady : vdp->s.cram, sizeof fade_u);
}

/* the rink's lines (rinklines.c), then the benches' and boxes' floors (benchfloor.c): over an extension's men, under white ice; a 4:3
 * picture only (the 16:9 one's sides: wide.c) */
static void bench_floor(const mdrt_vdp *vdp, uint32_t *pic, int w, int h, int pitch)
{
    if (rinklines_on() && w <= 320 && h <= 240) {
        layerorder_begin("rink lines", LO_ICE | LO_RECOLOUR, pic, pitch);   /* (it recolours the cartridge's own rink pixels where they
                                                                          * show, the ice behind the end glass too: rinklines.c) */
        rinklines_present(vdp, pic, w, h, pitch);
        layerorder_end(pic, pitch, NULL);
    }
    if (w > 320 || h > 240) return;
    if (benchfloor_on()) {
        layerorder_begin("bench floor", LO_ICE, pic, pitch);
        benchfloor_present(vdp, pic, w, h, pitch);
        layerorder_end(pic, pitch, NULL);
    }
    if (benchstaff_on()) {                                   /* (the coach behind each bench, on its floor: benchstaff.c) */
        layerorder_begin("bench coach", LO_ICE, pic, pitch);
        benchstaff_present(vdp, pic, w, h, pitch);
        layerorder_end(pic, pitch, NULL);
    }
}

/* the face-off close-up's crest in the logo's own colours (RULE_FACEOFF_PC 2: mods/pcsprites/host/pcsprites.c) */
static void fo_crest(const mdrt_vdp *vdp, uint32_t *pic, int w, int h, int pitch)
{
    if (!pcs_fo_crest_on() || w > 320 || h > 240) return;
    layerorder_begin("face-off crest", LO_MEN | LO_RECOLOUR, pic, pitch);
    pcs_fo_crest_present(vdp, pic, w, h, pitch);
    layerorder_end(pic, pitch, NULL);
}

/* the face-off close-up's takers' faces in NHL 95 PC's shading (the Close-up faces row: mods/pcsprites/host/pcsprites.c), over the
 * skin tones and the crest */
static void fo_face(const mdrt_vdp *vdp, uint32_t *pic, int w, int h, int pitch)
{
    if (!pcs_fo_face_on() || w > 320 || h > 240) return;
    layerorder_begin("face-off faces", LO_MEN | LO_RECOLOUR, pic, pitch);
    pcs_fo_face_present(vdp, pic, w, h, pitch);
    layerorder_end(pic, pitch, NULL);
}

/* each man's face in his own skin tone (skintone.c), over an extension's men: the cartridge's men's own pixels, recoloured */
static void skin_tones(const mdrt_vdp *vdp, uint32_t *pic, int w, int h, int pitch)
{
    if (!skintone_on() || !skintone_port_draws() || w > 320 || h > 240) return;
    layerorder_begin("skin tones", LO_MEN | LO_RECOLOUR, pic, pitch);
    skintone_present(vdp, pic, w, h, pitch);
    layerorder_end(pic, pitch, NULL);
}

void pclayers_present(const mdrt_vdp *vdp, const uint16_t *px, int pitch_px, uint32_t *pic, int w, int h, int pitch)
{
    fade_update(vdp);
    sm_update(vdp);
    frame_set_fade_rink(fade_rink);
    int ext = ext_layers_begin(&vdp, &px, &pitch_px, pic, w, h, pitch);   /* (an extension's pictures this frame: native/ext.h) */
    int layers = ext || whiteice_on() || benchfloor_on() || rinklines_on() || benchstaff_on() || skintone_on() || pcs_fo_crest_on() || pcs_fo_face_on();
    if (!fade_on || !(layers || sm_on) || w > 320 || h > 240) {
        ext_layers(EXT_LAYERS_UNDER_WHITE, vdp, px, pitch_px, pic, w, h, pitch);
        skin_tones(vdp, pic, w, h, pitch);
        fo_crest(vdp, pic, w, h, pitch);
        fo_face(vdp, pic, w, h, pitch);
        bench_floor(vdp, pic, w, h, pitch);
        layerorder_begin("white ice", LO_ICE | LO_RECOLOUR, pic, pitch);
        whiteice_present(vdp, pic, w, h, pitch);
        layerorder_end(pic, pitch, NULL);
        ext_layers(EXT_LAYERS_OVER_WHITE, vdp, px, pitch_px, pic, w, h, pitch);
        return;
    }
    if (fade_black || !(vdp->s.reg[1] & 0x40)) return;
    static mdrt_vdp u;
    static uint16_t upx[320 * 240];
    static uint8_t ix[320 * 240], own[320 * 240];
    static uint32_t upic[320 * 240], base[320 * 240];
    u = *vdp;
    vdpstack_use(vdp);                                           /* (each pixel's colour entry: vdpstack.h, the VDP not drawn again) */
    vdpstack_draw(NULL, ix, NULL, NULL, 0, h);
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            uint16_t c = px[(long)y * pitch_px + x];
            int i = ix[y * 320 + x] ? ix[y * 320 + x] : vdp->s.reg[7] & 0x3F;
            own[y * 320 + x] = (vdp->s.cram[i] & 0xEEE) == (c & 0xEEE);   /* (the entry's colour: not a raster effect's) */
            upx[y * 320 + x] = own[y * 320 + x] ? fade_u[i] : c;
            upic[y * 320 + x] = base[y * 320 + x] = 0xFF000000u | mdrt_vdp_rgb(upx[y * 320 + x], MDRT_RGB_GPGX);
        }
    memcpy(u.s.cram, fade_u, sizeof fade_u);
    vdpstack_alias(&u);                                          /* (the same layers, the colours without the fade) */
    fade_on = 0;                                                 /* (the layers as without the fade) */
    ext_layers(EXT_LAYERS_UNDER_WHITE, &u, upx, 320, upic, w, h, 320);
    skin_tones(&u, upic, w, h, 320);
    fo_crest(&u, upic, w, h, 320);
    fo_face(&u, upic, w, h, 320);
    bench_floor(&u, upic, w, h, 320);
    layerorder_begin("white ice", LO_ICE | LO_RECOLOUR, upic, 320);
    whiteice_present(&u, upic, w, h, 320);
    layerorder_end(upic, 320, NULL);
    ext_layers(EXT_LAYERS_OVER_WHITE, &u, upx, 320, upic, w, h, 320);
    fade_on = 1;
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++)
            if (upic[y * 320 + x] != base[y * 320 + x] || (sm_on == 1 && own[y * 320 + x])) pic[(long)y * pitch + x] = pclayers_fade_level(upic[y * 320 + x]);
            else if (sm_on == 2 && own[y * 320 + x]) pic[(long)y * pitch + x] = sm_lerp[ix[y * 320 + x] ? ix[y * 320 + x] : vdp->s.reg[7] & 0x3F];
}

/* A colour RAM entry as the sides of the 16:9 picture show it (wide.c): white ice, through a fade as above. */
uint32_t pclayers_rgb(const mdrt_vdp *vdp, int i)
{
    uint32_t c = 0xFF000000u | mdrt_vdp_rgb(vdp->s.cram[i & 63], MDRT_RGB_GPGX);
    if (sm_on == 1) return sm_scale(whiteice_rgb(0xFF000000u | mdrt_vdp_rgb(fade_u[i & 63], MDRT_RGB_GPGX)), sm_b);
    if (sm_on == 2) return sm_lerp[i & 63];
    if (!fade_on) return whiteice_rgb(c);
    if (fade_black) return c;
    uint32_t b = 0xFF000000u | mdrt_vdp_rgb(fade_u[i & 63], MDRT_RGB_GPGX), wb = whiteice_rgb(b);
    return wb != b ? pclayers_fade_level(wb) : c;
}
