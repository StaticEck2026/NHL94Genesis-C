/* NHL 95 PC's game overlays in place of the cartridge's boxes (the Game page's "Message board", "Clock and score" and
 * "Pop-up text"): its LED message board (DrawTextOverlay), its scoreboard's clock and score (DrawHudPanel) and its call
 * banners (DrawCallBanner), drawn from its own files on the player's NHL 95 PC disc image. Only the picture: the game is
 * not changed (native/pcled.c). */
#ifndef PCLED_H
#define PCLED_H
#include <stdint.h>

enum { PCLED_BOARD, PCLED_CLOCK, PCLED_POPUP, PCLED_N };
enum { PCLED_CLOCK_PC = 1, PCLED_CLOCK_LED };          /* (Clock and score's values past the cartridge's 0) */

void pcled_start(void);                    /* look for NHL 95 PC's files on its disc image beside the program (a thread) */
void pcled_wait(void);                     /* (headless) until the search ends */
int pcled_searched(void);
int pcled_found(void);                     /* 1 when the files were read (after the search) */
void pcled_set(int what, int value);       /* PCLED_*: 0 the cartridge's, 1 NHL 95 PC's (Clock and score: 2 the LED boxes) */
int pcled_active(void);                    /* any of them on, with the files */
void pcled_tick(void);                     /* a game frame (the sprite pass's end, pcspr.c): the PC's overlay timers and the game's events */

struct mdrt_vdp;
/* the cartridge's boxes the options replace, taken out of the picture: the VDP to draw the rest of the layers from (vdp itself when
 * nothing is hidden; *px / *pitch_px then the picture without them, and pic has it too) */
const struct mdrt_vdp *pcled_hide(const struct mdrt_vdp *vdp, const uint16_t **px, int *pitch_px, uint32_t *pic, int w, int h, int pitch);
/* the PC's overlays over the picture (after the other layers) */
void pcled_draw(uint32_t *pic, int w, int h, int pitch);
#endif
