/* NHL 95 PC's game overlays in place of the cartridge's boxes (the Game page's "Message board", "Clock and score" and
 * "Pop-up text"): its LED message board (DrawTextOverlay), its scoreboard's clock and score (DrawHudPanel) and its call
 * banners (DrawCallBanner), drawn from its own files on the player's NHL 95 PC disc image. Only the picture: the game is
 * not changed (native/pcled.c). */
#ifndef PCLED_H
#define PCLED_H
#include <stdint.h>

enum { PCLED_BOARD, PCLED_CLOCK, PCLED_POPUP, PCLED_SCORE, PCLED_N };
/* Clock and score's values past the cartridge's 0: NHL 95 PC's scoreboard, or the cartridge's boxes in the LED board's style (its EA logo
 * as the board draws its pictures, as green LEDs, as LEDs in the logo's colours, or a short box without it); Score box (PCLED_SCORE),
 * for the LED ones: 0 two lines, 1 one; and NHL 92's (with any Clock and score but NHL 95 PC's, no PC files needed): the cartridge's
 * own box with the teams' crests over their scores */
enum { PCLED_CLOCK_PC = 1, PCLED_CLOCK_LED, PCLED_CLOCK_LED_GREEN, PCLED_CLOCK_LED_COLOUR, PCLED_CLOCK_LED_SHORT };
enum { PCLED_SCORE_TWO, PCLED_SCORE_ONE, PCLED_SCORE_92 };

void pcled_start(void);                    /* look for NHL 95 PC's files on its disc image beside the program (a thread) */
void pcled_wait(void);                     /* (headless) until the search ends */
int pcled_searched(void);
int pcled_found(void);                     /* 1 when the files were read (after the search) */
void pcled_set(int what, int value);       /* PCLED_*: 0 the cartridge's, 1 NHL 95 PC's (Clock and score: PCLED_CLOCK_*) */
int pcled_active(void);                    /* any of them on, with the files (the NHL 92 score box: without) */
void pcled_tick(void);                     /* a game frame (the sprite pass's end, pcspr.c): the PC's overlay timers and the game's events */

struct mdrt_vdp;
/* the cartridge's boxes the options replace, taken out of the picture: the VDP to draw the rest of the layers from (vdp itself when
 * nothing is hidden; *px / *pitch_px then the picture without them, and pic has it too) */
const struct mdrt_vdp *pcled_hide(const struct mdrt_vdp *vdp, const uint16_t **px, int *pitch_px, uint32_t *pic, int w, int h, int pitch);
/* the PC's overlays over the picture (after the other layers) */
void pcled_draw(uint32_t *pic, int w, int h, int pitch);
#endif
