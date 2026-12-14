/* The game's picture with our layers over it, one way for the window and the tests (compose.h). */
#include "compose.h"
#include <string.h>
#include "mdrt/vdp.h"
#include "native.h"
#include "wide.h"
#include "layers.h"
#include "logocolor.h"
#include "cardcolor.h"
#include "score92color.h"
#include "btnicons.h"
#include "ext.h"
#include "layerorder.h"
#include "vdpstack.h"

static void compose_layers_(const mdrt_vdp *v, const uint16_t *px, int stride, uint32_t *pic, int w, int h);
const mdrt_vdp *compose_windows(const mdrt_vdp *v, const uint16_t **px, int *pitch, int w, int h)
{
    static uint16_t moved[320 * 240];
    int from, to;
    const mdrt_vdp *mv = wide_windows(v, &from, &to);
    if (mv == v || w > 320 || h > 240) return v;
    if (*px != moved)
        for (int y = 0; y < h; y++) memcpy(moved + y * 320, *px + (long)y * *pitch, (size_t)w * 2);
    if (from < to) mdrt_vdp_render_lines(mv, moved, 320, from, to);
    *px = moved;
    *pitch = 320;
    return mv;
}

void compose_layers(const mdrt_vdp *v, const uint16_t *px, int stride, uint32_t *pic, int w, int h)
{
    layerorder_time_begin("(compose all)");
    compose_layers_(v, px, stride, pic, w, h);
    layerorder_time_end();
}
static void compose_layers_(const mdrt_vdp *v, const uint16_t *px, int stride, uint32_t *pic, int w, int h)
{
    for (int y = 0; y < h && y < 240; y++)
        for (int x = 0; x < w && x < 320; x++) pic[y * 320 + x] = 0xFF000000u | mdrt_vdp_rgb(px[(long)y * stride + x], MDRT_RGB_GPGX);
    vdpstack_next();                                    /* (the VDP's layers apart, once, for the layers that ask: vdpstack.h) */
    if (w <= 320 && h <= 240) vdpstack_test(v);
    layerorder_frame(v, w, h);                          /* (a test's: each pixel's depth, each layer's kept to it: layerorder.h) */
    ext_compose(EXT_COMPOSE_BEGIN, v, px, stride, pic, w, h, 320);   /* (an extension's layers at each stage: native/ext.h) */
    if (w > 320 || h > 240) return;
    ext_compose(EXT_COMPOSE_FIRST, v, px, stride, pic, w, h, 320);
    pclayers_present(v, px, stride, pic, w, h, 320);     /* (white ice and an extension's layers, through the fades: layers.c) */
    layerorder_begin("logocolor", LO_ICE | LO_RECOLOUR, pic, 320);
    logocolor_present(v, pic, w, h, 320);               /* (full-colour logos and centre ice: under an extension's men) */
    layerorder_end(pic, 320, NULL);
    ext_compose(EXT_COMPOSE_UNDER_MEN, v, px, stride, pic, w, h, 320);
    ext_compose(EXT_COMPOSE_SHADOWS, v, px, stride, pic, w, h, 320);
    ext_compose(EXT_COMPOSE_OVER_MEN, v, px, stride, pic, w, h, 320);
    layerorder_begin("score box logos", LO_OVER | LO_RECOLOUR, pic, 320);
    score92_present(v, pic, w, h, 320);                 /* (the NHL 92 score box's logos in full colour, when on: mods/scorebox92/host) */
    layerorder_end(pic, 320, NULL);
    layerorder_begin("photos", LO_OVER | LO_RECOLOUR, pic, 320);
    cardcolor_present(v, pic, w, h, 320);               /* (the players' photos in colour, when on) */
    layerorder_end(pic, 320, NULL);
    layerorder_begin("button icons", LO_OVER | LO_RECOLOUR, pic, 320);
    btnicons_present(v, pic, w, h, 320);                /* (the buttons the screens name, as a PlayStation's or an Xbox's, when on) */
    layerorder_end(pic, 320, NULL);
    ext_compose(EXT_COMPOSE_LAST, v, px, stride, pic, w, h, 320);
}
