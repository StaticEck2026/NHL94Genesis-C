/* Coach and backup goalie (RULE_BENCHSTAFF), the coach's half: the NHL 94 Genesis ROM's benchstaff mod (NHL94Genesis
 * mods/rink-art/rinkArt.js steps 0 and 3b, mods/benchstaff/src/benchstaff/coach94.asm). The ROM makes both benches one tile
 * deeper and stands a coach behind each, in a suit, shirt and tie, in the rink's crowd colours (palette line 1, the same
 * for every team and arena), each team's coach in one of 14 looks picked at random every game. The backup goalie: with
 * the PC player sprites mods/pcsprites/pcsprites.c's; with the cartridge's bench men here (rinkArt.js step 2c, GOALIE_GEN: the PC goalie through the approved PC-to-Genesis zone table).
 *
 * Done on the finished picture, as the bench floors and the rink lines are, so nothing in the game changes: frame hashes,
 * saved states, replays and online play are the same with it on or off. In the map rows of the benches' boxes (216-495,
 * the red line in map row 367, benchfloor.c's r 0; Abdul 2026-12-13: a row off put the floor over the bench's top line) the strip behind each bench is redrawn as the ROM's widened rink: the 24 pixels of stands and back
 * wall beside it show what the cartridge has 8 pixels nearer the ice (the stands' outermost 8 pixels go), and the 8 pixels
 * next to the bench (plane x 24-31) are the bench's floor with the coach on it, the tunnel's floor, or beside the caps, the
 * block between the benches and the railing a copy of the next 8 pixels. Only pixels where the picture shows plane B (no
 * plane A, no sprite) change. The reverse angle's rink picture is the same mirrored left to right (its rows the same). */
#include "frame.h"
#include "benchstaff.h"
#include "benchfloor.h"
#include "ext.h"
#include "layerorder.h"
#include "../src/game.h"
#include "../src/rules.h"
#include <mdrt/vdp.h>

/* the coach, facing the ice of the forward rink (as rinkArt.js COACH): one hex digit a pixel, its role. 0/1 the floor,
 * 2 hair, 3 hair shade, 4 temple, 5 skin, 6 skin shade, 7 eye, 8 shirt, 9 tie, A suit shade, B suit, C suit highlight,
 * D shoe, E shoe highlight; '.' the floor */
static const char *const COACH[34] = {
    "32223...", "322222..", "344655..", "365757..", "366565..", "..666...", ".ABBC8..", "ABBC9B..",
    "ABBCA9B.", "ABBCA9B.", "ABBCA9B.", "ABBCA9B.", "ABBCA9B.", "ABBCA9B.", "ABBCA9B.", "ABBCA9B.",
    "ABBCA9B.", "AB88ABB.", "AB56ABB.", "AAB6ABB.", ".ABBCB..", ".ABBCB..", ".ABBCB..", ".ABBCB..",
    ".ABBCB..", ".ABBCB..", ".ABBCB..", ".ABBCB..", ".ABBCB..", ".ABBCB..", ".ABBCB..", ".ABBCBE.",
    ".DDDDDD.", ".EDDDDD." };
/* the looks (rinkArt.js COACH_LOOKS through coachLook): the crowd line's slot for roles 2-14 (1 white, 2 grey, 3 dark grey,
 * 4 near black, 5 gold, 6 tan, 7 black, 8 navy, 9 dark blue, A olive, B dark green, C rust, D maroon, E skin, F brown) */
#define LOOKS 14
static const uint8_t LOOK[LOOKS][13] = {
    { 4, 7, 4, 14, 15, 7, 1, 13, 7, 7, 3, 4, 3 },     /* black, maroon tie, dark hair */
    { 2, 3, 1, 14, 15, 7, 1, 5, 7, 7, 3, 4, 3 },      /* black, gold, grey */
    { 4, 7, 4, 14, 15, 7, 1, 13, 4, 3, 2, 4, 3 },     /* charcoal, maroon, dark */
    { 2, 3, 1, 14, 15, 7, 1, 8, 4, 3, 2, 4, 3 },      /* charcoal, navy, grey */
    { 15, 4, 15, 14, 15, 7, 1, 8, 3, 2, 1, 4, 3 },    /* grey, navy, brown */
    { 4, 7, 4, 14, 15, 7, 1, 13, 3, 2, 1, 4, 3 },     /* grey, maroon, dark */
    { 4, 7, 4, 14, 15, 7, 1, 5, 9, 8, 8, 4, 3 },      /* navy, gold, dark */
    { 2, 3, 1, 14, 15, 7, 1, 1, 9, 8, 8, 4, 3 },      /* navy, white, grey */
    { 2, 3, 1, 14, 15, 7, 1, 5, 4, 15, 6, 4, 3 },     /* brown, gold, grey */
    { 15, 4, 15, 14, 15, 7, 1, 12, 4, 15, 6, 4, 3 },  /* brown, rust, brown */
    { 4, 7, 4, 14, 15, 7, 1, 1, 4, 13, 12, 4, 3 },    /* maroon, white, dark */
    { 2, 3, 1, 14, 15, 7, 1, 7, 4, 13, 12, 4, 3 },    /* maroon, black, grey */
    { 15, 4, 15, 14, 15, 7, 1, 5, 11, 10, 15, 4, 3 }, /* olive, gold, brown */
    { 4, 7, 4, 14, 15, 7, 1, 12, 11, 10, 15, 4, 3 },  /* olive, rust, dark */
};
/* the backup goalie over the cartridge's last bench man (rinkArt.js GOALIE_GEN): bench rows 8-11, 16 x 32, facing the ice of
 * the forward rink (x 0 the bench's back), a jersey palette slot a pixel ('.' the bench as it is). From his row 12 down the
 * cartridge's painted men are cleared first (their seat's slot 14 kept; the last cell's ice-side edge, the cartridge's last man's skate in front of the pad, goes too); his toe stays behind
 * the bench's end (the last row's back cell is the rink's own line) */
static const char *const GOALIE[32] = {
    "................", "................", "....AACCA.......", "....AACCC.......", "CCCBAAAAAAA.....", "CC9A222726......",
    "B9AA227676......", "C9AAA2777.......", "CB9AAAAA........", "CCB99AAAA.......", "CCCCB9999.......", "CCCBDBCCC22.....",
    "CCBDADCCB22.....", "CBDBDADB........", "ABACBDA.........", "AACCCCB.........", "33BCCCCD........", "4338A8CAC.......",
    "AA438CCACC......", "44A49CCCACC.....", "334C49CCCAC8....", "..44489CCC89....", ".....AA9C8C4....", ".....8CA8C49....",
    ".....CA88C48....", ".....8A8C49.....", ".....C88C88.....", ".....2AC48......", ".....228CC8.....", ".....222888.....",
    "................", "................" };
static const int GOALIE_R[2] = { -64, 72 };           /* his first row from the red line: upper bench (map y 304), lower (440) */
static const int COACH_R[2] = { -95, 41 };            /* the coach's first row from the red line: upper bench (map y 272), lower (408) */

static int look[2];                                    /* the upper bench's look, the lower's (forward rink) */
static int armed = 1, teams = -1;
/* a look for each team's coach, picked once a game: the first rink of a game (period 0) after a period past it or other teams,
 * from the game's seed then (only read) and the teams, so every machine of an online game picks the same */
static void pick(void)
{
    int t = g.HomeTeam << 8 | g.VisTeam;
    if (g.gsp != 0 || t != teams) armed = 1;
    if (!armed || g.gsp != 0) return;
    armed = 0; teams = t;
    uint32_t h = g.seed * 2654435761u ^ (uint32_t)t * 40503u;
    h ^= h >> 15;
    int home = (int)(h % LOOKS), vis = (int)((h / LOOKS) % LOOKS);
    look[0] = vis; look[1] = home;                      /* (the forward rink's upper bench is the visitors': the ROM's line 3) */
}

int benchstaff_on(void) { return RULE(RULE_BENCHSTAFF); }

static uint32_t colour(const mdrt_vdp *v, int i, uint32_t (*want_of)(const mdrt_vdp *, int))
{
    return want_of ? want_of(v, i) : 0xFF000000u | mdrt_vdp_rgb(v->s.cram[i & 0x3F], MDRT_RGB_GPGX);
}

void benchstaff_cols(const mdrt_vdp *v, uint32_t *pic, int pitch, int x0, int x1, int h, int fr,
                     uint32_t (*want_of)(const mdrt_vdp *, int), uint32_t (*put)(uint32_t))
{
    if (!benchstaff_on() || !v || !benchfloor_view_any() || ext_rink_drawn()) return;
    pick();
    int rev = frame_reverse();
    int backdrop = v->s.reg[7] & 0x3F;
    int men = pcs_bench_men();                         /* (the PC's men: mods/pcsprites/pcsprites.c draws the goalie) */
    for (int y = 0; y < h; y++)
        for (int x = x0; x < x1; x++) {
            int px, r;
            benchfloor_rink(v, x, y, &px, &r);
            int hi = benchfloor_pri(), shi = 0;        /* (the cartridge's pixel here is the near boards' or a gate's) */
            int fx = rev ? 383 - px : px, rr = r;          /* (the reverse picture is the rink mirrored left to right, its rows the same) */
            if (fx >= 32 && fx < 48 && !men) {            /* the backup goalie (the cartridge's men) */
                int gb = rr < 0 ? 0 : 1, gy = rr - GOALIE_R[gb], gx = fx - 32;
                int gk = !(gy < 0 || gy >= 32 || (gy >= 24 && gx < 8)), bench = (rr >= -127 && rr <= -32) || (rr >= 25 && rr <= 104);
                if (!gk && !bench) continue;
                if ((fr && benchfloor_front(v, x, y)) || benchfloor_sprite(v, x, y)) continue;
                int line = (rr < 0) != rev ? 3 : 2, b = benchfloor_rink(v, x, y, &px, &r), slot = b & 15;
                if ((b >> 4) != line && b) continue;       /* (not the bench's tile) */
                uint32_t c;
                uint32_t floor = benchfloor_on() ? benchfloor_floor(fx, rr) : 0;
                if (!floor) floor = colour(v, backdrop, want_of);
                char ch = gk ? GOALIE[gy][gx] : '.';
                if (ch != '.') c = colour(v, line << 4 | (ch <= '9' ? ch - '0' : ch - 'A' + 10), want_of);
                else if (b && slot == 15) c = floor;       /* (the men's light blue skate blades: not drawn with benchstaff, Abdul 2026-12-13) */
                else if (!gk) continue;
                else if (gy >= 12 && slot != 14) {
                    /* the men behind him where he is clear (man 7's legs and skates, man 6's skates): every man is the same
                     * picture 8 px apart, so the cartridge's pixel 8 rows lower (its last man, the men behind through him) is
                     * man 7 over man 6 here (Abdul 2026-12-13: man 7 had lost his skates) */
                    int bx2, br2, b2 = gy < 24 ? benchfloor_rink(v, x, y + 8, &bx2, &br2) : 0, s2 = b2 & 15;
                    c = (b2 >> 4) == line && s2 && s2 != 14 && s2 != 15 ? colour(v, b2, want_of) : floor;
                } else continue;
                pic[(long)y * pitch + x] = put ? put(c) : c;
                continue;
            }
            if (fx < 0 || fx >= 32 || rr < -151 || rr > 128 || (rr >= 121 && fx < 16)) continue;
            if ((fr && benchfloor_front(v, x, y)) || benchfloor_sprite(v, x, y)) continue;   /* (covered: the HUD, a sprite) */
            uint32_t c;
            int bench = (rr >= -127 && rr <= -32) || (rr >= 25 && rr <= 104), tunnel = (rr >= -31 && rr <= -16) || (rr >= 9 && rr <= 24);
            if (fx >= 24 && (bench || tunnel)) {
                uint32_t floor = benchfloor_on() ? benchfloor_floor(32, rr) : 0;   /* (the bench floor option's grey, else clear as the benches) */
                if (!floor) floor = colour(v, backdrop, want_of);
                c = floor;
                int b = rr < 0 ? 0 : 1, gy = rr - COACH_R[b];
                if (bench && gy >= 0 && gy < 34) {
                    char ch = COACH[gy][fx - 24];
                    if (ch != '.') {
                        int role = ch <= '9' ? ch - '0' : ch - 'A' + 10;
                        if (role >= 2) c = colour(v, 0x10 | LOOK[look[b]][role - 2], want_of);
                    }
                }
            } else {
                /* the cartridge's pixel 8 nearer the ice (the reverse angle: 8 to the left on the screen) */
                int sx = x + (rev ? -8 : 8), spx, sr;
                int b = benchfloor_rink(v, sx, y, &spx, &sr);
                shi = b && benchfloor_pri();
                int sfx = rev ? 383 - spx : spx;
                if (b) c = colour(v, b, want_of);
                else {
                    uint32_t floor = benchfloor_on() ? benchfloor_floor(sfx, rr) : 0;
                    c = floor ? floor : colour(v, backdrop, want_of);
                }
            }
            pic[(long)y * pitch + x] = put ? put(c) : c;
            if (fr && (hi || shi))                     /* (the bench widened as the ROM's map moves its cells: the boards and gates
                                                        *  move with their priority, so what shows here now is at their depth) */
                layerorder_uncover(x, y, shi ? LO_BOARDS : LO_ICE);
        }
}

void benchstaff_present(const mdrt_vdp *v, uint32_t *pic, int w, int h, int pitch) { benchstaff_cols(v, pic, pitch, 0, w, h, 1, NULL, NULL); }
