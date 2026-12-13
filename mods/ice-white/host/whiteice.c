/* White ice option. The cartridge draws the rink in one pale cyan ($EE8) with a lighter sheen ($EEC);
 * the PC games' ice is white. Done on the finished picture, so nothing in the game changes: frame
 * hashes, saved states, replays and online play are the same with it on or off. Only while a game's
 * rink is on the screen (the same colour in a menu is left alone). */
#include "frame.h"
#include "whiteice.h"
#include "../src/game.h"
#include "layers.h"
#include "wide.h"

static volatile int on;

void whiteice_set(int v) { on = v != 0; }
int whiteice_on(void) { return on; }

#define ICE  0xFF88EEEEu                   /* the cartridge's ice (136, 238, 238) */
#define SHEEN 0xFFCCEEEEu                  /* the glass's sheen over it (204, 238, 238) */
#define BRIGHT 0xFFEEEEEEu                 /* the starbursts' centres (238, 238, 238) */
#define WHITE_ICE 0xFFDAE1E8u              /* (218, 225, 232): white ice with the faintest cool tone */
#define WHITE_SHEEN 0xFFEEF3F8u            /* (238, 243, 248): the lighter shade of the glare */
#define WHITE_BRIGHT 0xFFFFFFFFu           /* (255, 255, 255): the lighter still, as the blue ice has its two */

/* (frame.h: a game's rink, its colours wherever they show: the 32 column mode, the pause's side view, a held frame, a fade) */
static int rink_up(void) { return frame_rink(FRAME_RINK_COLOURS); }

uint32_t whiteice_rgb(uint32_t c)
{
    if (!on || !rink_up()) return c;
    if ((c | 0xFF000000u) == ICE) return WHITE_ICE;
    if ((c | 0xFF000000u) == SHEEN) return WHITE_SHEEN;
    return c;                                          /* (BRIGHT needs its neighbours: whiteice_present only) */
}

/* the colour of the screen's pixel x, y as the VDP draws it, for x, y one past the picture's edge (its ring): what the neighbour
 * rule below sees past the edge, as it sees it in the middle (a starburst's centre on the screen's last row stayed grey) */
static int ring_sheen(const mdrt_vdp *v, int x, int y, int w, int h)
{
    static uint8_t idx[WIDE_MAX_W + 2];
    if (!v || w != mdrt_vdp_width(v) || w + 2 > WIDE_MAX_W) return 0;
    wide_line(v, y, 1, WIDE_BS, idx);                   /* (the rink and the sprites: past the screen, plane A is not the window's (the replay's covers the screen)) */
    uint32_t c = wide_rgb(v, idx[x + 1]);
    return c == SHEEN || c == WHITE_SHEEN;
}

/* plane B's own colour at a screen pixel (the rink, whatever covers it; one pixel past the edges too): a starburst's centre is told
 * by the rink's sheen beside it, and the sheen may be under the replay's icon or a box at one camera place and not at the next
 * (tools/rendercheck.py's reverse angle) */
static int rb_at[3];                       /* (rink_b's lines: their rows; whiteice_present starts them afresh) */
static uint32_t rink_b(const mdrt_vdp *v, int x, int y, int w)
{
    static uint8_t idx[3][WIDE_MAX_W + 2];
    if (!v || w != mdrt_vdp_width(v) || w + 2 > WIDE_MAX_W || x < -1 || x > w) return 0;
    int k = ((y % 3) + 3) % 3;
    if (rb_at[k] != y) { wide_line(v, y, 1, WIDE_B, idx[k]); rb_at[k] = y; }
    uint32_t c = wide_rgb(v, idx[k][x + 1]) | 0xFF000000u;
    return c == WHITE_SHEEN ? SHEEN : c == WHITE_BRIGHT ? BRIGHT : c;
}

void whiteice_present(const mdrt_vdp *v, uint32_t *pic, int w, int h, int pitch)
{
    if (!on || !rink_up()) return;
    rb_at[0] = rb_at[1] = rb_at[2] = -9999;
    for (int y = 0; y < h; y++)                          /* (a bright pixel next to the sheen is a starburst's centre; elsewhere it is a box or text) */
        for (int x = 0; x < w; x++) {
            uint32_t c = pic[(long)y * pitch + x];
            if (c != BRIGHT) continue;
            int near_sheen = 0;
            for (int dy = -1; dy <= 1 && !near_sheen; dy++)
                for (int dx = -1; dx <= 1; dx++) {
                    int xx = x + dx, yy = y + dy;
                    if (xx >= 0 && xx < w && yy >= 0 && yy < h) { if (pic[(long)yy * pitch + xx] == SHEEN) { near_sheen = 1; break; } }
                    else if (ring_sheen(v, xx, yy, w, h)) { near_sheen = 1; break; }   /* (past the edge: the VDP's own pixel there) */
                }
            if (!near_sheen && rink_b(v, x, y, w) == BRIGHT)     /* (the rink's own pixel, its sheen under something: the replay's icon, a HUD box) */
                for (int dy = -1; dy <= 1 && !near_sheen; dy++)
                    for (int dx = -1; dx <= 1; dx++) {
                        uint32_t n = rink_b(v, x + dx, y + dy, w);
                        if (n == SHEEN) { near_sheen = 1; break; }
                    }
            if (near_sheen) pic[(long)y * pitch + x] = WHITE_BRIGHT;
        }
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            uint32_t c = pic[(long)y * pitch + x];
            if (c == ICE) pic[(long)y * pitch + x] = WHITE_ICE;
            else if (c == SHEEN) pic[(long)y * pitch + x] = WHITE_SHEEN;
        }
}

/* the 16:9 sides (wide.c), drawn colour by colour through whiteice_rgb: their starbursts' centres, as whiteice_present does the
 * screen's. A bright pixel by the sheen (the cartridge's, or the sheen already made white) is a starburst's centre, so it is white
 * wherever it is: at the screen's edge it was left the cartridge's grey, and the glass's white edge with it (tools/rendercheck.py) */
void whiteice_sides(const mdrt_vdp *v, uint32_t *pic, int ow, int h, int pitch, int M)
{
    if (!on || !rink_up() || M <= 0) return;
    for (int y = 0; y < h; y++)
        for (int x = 0; x < ow; x++) {
            if (x == M) x = ow - M;                      /* (the middle is whiteice_present's) */
            if (pic[(long)y * pitch + x] != BRIGHT) continue;
            int near_sheen = 0;
            for (int dy = -1; dy <= 1 && !near_sheen; dy++)
                for (int dx = -1; dx <= 1; dx++) {
                    int xx = x + dx, yy = y + dy;
                    uint32_t c;
                    if (xx < 0 || xx >= ow || yy < 0 || yy >= h) {   /* (past the picture: the VDP's own pixel there) */
                        static uint8_t idx[WIDE_MAX_W + 2];
                        if (!v || ow + 2 > WIDE_MAX_W + 2) continue;
                        wide_line(v, yy, M + 1, WIDE_BS, idx);
                        c = wide_rgb(v, idx[xx + 1]);
                    } else c = pic[(long)yy * pitch + xx];
                    if (c == SHEEN || c == WHITE_SHEEN) { near_sheen = 1; break; }
                }
            if (near_sheen) pic[(long)y * pitch + x] = WHITE_BRIGHT;
        }
}
