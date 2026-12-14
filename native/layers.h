/* The host's layers over the game's finished picture, through the game's fades (native/layers.c): white ice here, and an
 * extension's pictures (native/ext.h ext_layers_begin / ext_layers), drawn as if no fade ran and then faded as the cartridge's
 * colours are. */
#ifndef NHL94_LAYERS_H
#define NHL94_LAYERS_H
#include <stdint.h>
struct mdrt_vdp;

/* the window and the shots (compose.c): the layers over a finished picture (px: its VDP colours, pitch_px a line) */
void pclayers_present(const struct mdrt_vdp *vdp, const uint16_t *px, int pitch_px, uint32_t *pic, int w, int h, int pitch);
uint32_t pclayers_rgb(const struct mdrt_vdp *vdp, int i);   /* colour RAM entry i as the picture shows it (white ice, the fade): the 16:9 sides */
/* the game's fade as pclayers_present found it this frame: colour RAM entry i as it is without the fade (white ice too), and a colour
 * without the fade as the fade shows it now */
uint32_t pclayers_unfaded(const struct mdrt_vdp *vdp, int i);
uint32_t pclayers_faded(uint32_t c);
uint32_t pclayers_fade_level(uint32_t c);   /* (a fade running) c as the fade shows it */
/* Smooth fades (the Game page's row): a fade from or to black shown as the picture scaled in true colour, in the cartridge's 24 vblanks,
 * not the cartridge's one component a step. Drawn only */
void pclayers_smooth_set(int on);
int pclayers_smooth_on(void);
int pclayers_held(void);                     /* (after pclayers_present's start) a game's frame shown again: the game took longer than a frame */
int pclayers_game_shown(void);               /* a game's picture is shown (its frame, the pause's, a held one) */
/* the fade this frame (pclayers_present): on (a fade runs; 0 while the layers are drawn as without it), black (the colours are all
 * black), rink (a fade of a game's colours), from (on: the colours it comes from or goes to) */
struct pclayers_fade { int on, black, rink; uint16_t from[64]; };
extern struct pclayers_fade pclayers_fade_now;

/* after pclayers_present, for the layers drawn after it: the VDP as the picture shows it (without the cartridge sprites an
 * extension's pictures replaced; NULL: the VDP given), and the pixels (320 a row) of the pictures standing on the rink an
 * extension drew in their place (NULL: none). native/ext_game.c: none */
const struct mdrt_vdp *pclayers_vdp(void);
const struct mdrt_vdp *pclayers_sides_vdp(void);   /* (the VDP the 16:9 sides' sprites are drawn from, where an extension draws some of those itself in ext_sides: 0, pclayers_vdp's) */
const uint8_t *pclayers_sprites(void);
#endif
