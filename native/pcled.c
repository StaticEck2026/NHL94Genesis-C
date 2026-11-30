/* NHL 95 PC's game overlays in place of the cartridge's boxes: three Game page rows, each the cartridge's look or the PC's.
 *
 *   Message board: its LED board in the top left of the rink (DrawTextOverlay 665AD), with its pictures (LoadTeamPPV 66497:
 *     GOAL, SIREN, FANOM, CLAP, RUFF, HOOK, CROSS, GUILT .PPV) and its text lines (BuildEventLines 61E99, FormatPlayerName
 *     61D48), sliding in and out on its timer (UpdateTextOverlay 66E06, CloseTextOverlay 66DDA), in place of the goal box, the
 *     injury box and the penalty shot box.
 *   Clock and score: its scoreboard's clock (DrawPanelClock), period, scores (DrawPanelScore), crests, line and line energy
 *     (DrawHudPanel, DrawEnergyBar) in place of the clock box and the score box.
 *   Score box, NHL 92: not the PC's, NHL 92's look in the cartridge's own score box (asked for by the repository's owner): each
 *     team's crest (crest.c: its logo for the jersey it wears, shrunk in full colour) over its score, the away team's on the left,
 *     as NHL 92's printscores1 lays it out. It needs no PC files.
 *   Pop-up text: its call banners (DrawCallBanner 66FE2: OFFSIDE, ICING, PENALTY, FACE-OFF ...) in place of the referee
 *     window's text box (prefmes).
 *
 * Each is the PC's code over the cartridge's game: the PC's routines (above, and PostGoalEvent 62343, PostPenaltyEvent 624B9,
 * PostInjuryEvent 62764, CrowdOnStoppage, AddPenalty2 62D80, assrefgoalpa 4ED7C, assrefwhistle 4E8EF, puckfaceoff2,
 * chkprogress 63C0C, checkfornewpen, PenGoalStuff, DrawRinkOverlays 5CE12) run on the cartridge's events, read from its RAM
 * once a game frame (pcled_tick). Their random numbers are this file's own, never the game's.
 *
 * The art, the fonts (SCOR2B / SCOR3B.VFN) and the palette (RINKPAL.QFS, HOMEPALS / AWAYPALS.BIN) are read from the player's
 * NHL 95 PC disc image at run time, never shipped. Nothing here writes to the game: its state, its hashes and online play are
 * the same with the rows on or off. */
#include <SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include "pcpalfix.h"
#include "game.h"
#include "rosters.h"
#include "rules.h"
#include "symbols_gen.h"
#include "pcled.h"
#include "native.h"
#include "pcspr.h"
#include "pccrowd.h"
#include "wide.h"
#include "cardcolor_xfer.h"
#include "overbar/cdimage.h"
#include "mdrt/vdp.h"

#define NTEAMS 28
#define NSEQ 11

/* ---- the PC's art ---------------------------------------------------------------------------- */

typedef struct { char name[5]; int w, h, x, y; int16_t *px; } shape;   /* px: the colour, -1 clear */
typedef struct { int n; shape *s; } bank;
typedef struct { int first, last, cw, ch, sp; const uint8_t *wt; const uint8_t *b; long n; } font;

static struct {
    SDL_atomic_t on[PCLED_N], found, searched;
    uint8_t pal[256][3];                      /* RINKPAL */
    uint8_t team[2][NTEAMS][448];             /* HOMEPALS, AWAYPALS: 64 colours, then the remap of the 256 */
    font f2, f3;                              /* SCOR2B (the lit dots), SCOR3B (the unlit) */
    bank scr1, scr2, crests, ovl[NSEQ];
} A;

static uint32_t le32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static int le16s(const uint8_t *p) { return (int16_t)(p[0] | p[1] << 8); }

/* a SHPI bank of SPIT pictures: a 16 byte header (w at 4, h at 6, its own place at 12, 14), then the runs VgaBlitKeyed draws: n > 0
 * a run of n of the next byte (FFh: left clear), n < 0 -n bytes as they are (FFh drawn too), 0 the end; rows follow on */
static int load_bank(const uint8_t *file, long n, bank *out)
{
    uint8_t *un = NULL;
    long un_n = 0;
    const uint8_t *b = file;
    if (n < 16 || memcmp(b, "SHPI", 4)) {
        un = cc_refpack(file, n, &un_n);
        if (!un || un_n < 16 || memcmp(un, "SHPI", 4)) { free(un); return 0; }
        b = un; n = un_n;
    }
    int count = (int)le32(b + 8);
    if (count <= 0 || count > 400 || 16 + 8L * count > n) { free(un); return 0; }
    out->s = calloc((size_t)count, sizeof *out->s);
    out->n = 0;
    for (int i = 0; i < count && out->s; i++) {
        const uint8_t *e = b + 16 + 8 * i;
        long o = (long)le32(e + 4);
        if (e[0] == '!' || o + 16 > n) continue;
        shape *s = &out->s[out->n];
        memcpy(s->name, e, 4);
        s->name[4] = 0;
        s->w = le16s(b + o + 4); s->h = le16s(b + o + 6); s->x = le16s(b + o + 12); s->y = le16s(b + o + 14);
        if (s->w <= 0 || s->h <= 0 || s->w > 1024 || s->h > 512) continue;
        long total = (long)s->w * s->h, at = 0, p = o + 16;
        s->px = malloc((size_t)total * sizeof *s->px);
        if (!s->px) continue;
        for (long k = 0; k < total; k++) s->px[k] = -1;
        while (at < total && p < n) {
            int c = (int8_t)b[p++];
            if (c == 0) break;
            if (c > 0) {
                if (p >= n) break;
                int v = b[p++];
                for (int k = 0; k < c && at < total; k++) s->px[at++] = v == 0xFF ? -1 : (int16_t)v;
            } else {
                for (int k = 0; k < -c && at < total && p < n; k++) s->px[at++] = b[p++];
            }
        }
        out->n++;
    }
    free(un);
    return out->n > 0;
}

static const shape *find_shape(const bank *k, const char *name)
{
    for (int i = 0; i < k->n; i++)
        if (!strncmp(k->s[i].name, name, 4)) return &k->s[i];
    return NULL;
}

/* a VFN font (FPC1): +4 the first character, +5 the last, +6 the width, +7 the height, +8 the spacing, +10h a width table (its
 * offset in the high word), +20h a dword offset of each character's picture: 1 bit a pixel (the "1" in the tag), (w + 7) / 8
 * bytes a row, the height rows (PrintStringAtCursor 91580) */
static int load_font(uint8_t *b, long n, font *f)
{
    if (n < 0x20 || memcmp(b, "FPC1", 4)) return 0;
    f->b = b; f->n = n;
    f->first = b[4]; f->last = b[5]; f->cw = b[6]; f->ch = b[7]; f->sp = b[8];
    uint32_t wt = le32(b + 0x10) >> 16;
    f->wt = wt && wt + 256 <= (uint32_t)n ? b + wt : NULL;
    return 0x20 + 4L * (f->last - f->first + 1) <= n;
}

/* a period label (PerLabels' or PerLabels2's entry pd) as text: the small font's 12h-14h its ST, ND, RD */
static void per_label(uint32_t list, int pd, char *out, int size)
{
    const uint8_t *lb = rom_ptr(AdvanceStringPtr(list, (uint16_t)pd));
    int n = rd16(lb) - 2, k = 0;
    for (int i = 0; i < n && k < size - 3; i++) {
        uint8_t c = lb[2 + i];
        if (c >= 0x12 && c <= 0x14) { out[k++] = "SNR"[c - 0x12]; out[k++] = "TDD"[c - 0x12]; }
        else if (c > ' ' && c < 0x7F) out[k++] = (char)c;
    }
    out[k] = 0;
}

static int glyph_w(const font *f, int k) { return f->wt ? f->wt[k] : f->cw; }

/* fputchar: a string's width in the font (each character's width and the spacing) */
static int text_width(const font *f, const char *s)
{
    int t = 0;
    for (; *s; s++) {
        int k = (uint8_t)*s - f->first;
        if (k < 0 || k > f->last - f->first) continue;
        t += f->sp + glyph_w(f, k);
    }
    return t;
}

static void palette(const uint8_t *file, long n)
{
    long rn = 0;
    uint8_t *b = cc_refpack(file, n, &rn);
    if (b && rn > 16 && !memcmp(b, "SHPI", 4)) {
        int count = (int)le32(b + 8);
        for (int i = 0; i < count && 16 + 8 * i + 8 <= rn; i++) {
            if (memcmp(b + 16 + 8 * i, "!pal", 4)) continue;
            long o = (long)le32(b + 20 + 8 * i);
            if (o + 16 + 768 > rn) break;
            for (int c = 0; c < 256; c++)
                for (int k = 0; k < 3; k++) { int v = b[o + 16 + c * 3 + k] & 63; A.pal[c][k] = (uint8_t)(v << 2 | v >> 4); }
        }
    }
    free(b);
}

/* LoadTeamPPV's banks, by sequence (ovlartnames) */
static const char *const ovl_files[NSEQ] = { "FANOM.PPV", "GOAL.PPV", "CLAP.PPV", "UFLAG.PPV", "CFLAG.PPV", "SIREN.PPV",
                                             "RUFF.PPV", "HOOK.PPV", "SAVED.PPV", "CROSS.PPV", "GUILT.PPV" };

static int load(ob_cd *cd)
{
    uint8_t *b = NULL;
    long n;
    int ok = 1;
    n = ob_cd_read_file(cd, "RINKPAL.QFS", &b);
    if (b && n > 0) palette(b, n); else ok = 0;
    free(b);
    static const char *const tn[2] = { "HOMEPALS.BIN", "AWAYPALS.BIN" };
    for (int s = 0; s < 2; s++) {
        b = NULL;
        n = ob_cd_read_file(cd, tn[s], &b);
        if (b && n >= NTEAMS * 448) { memcpy(A.team[s], b, NTEAMS * 448); pcpal_fix(s, &A.team[s][0][0], NTEAMS); } else ok = 0;   /* (Abdul's fixes over the disc's) */
        free(b);
    }
    static const char *const fn[2] = { "SCOR2B.VFN", "SCOR3B.VFN" };
    for (int s = 0; s < 2; s++) {
        b = NULL;
        n = ob_cd_read_file(cd, fn[s], &b);
        if (!b || n <= 0 || !load_font(b, n, s ? &A.f3 : &A.f2)) { free(b); ok = 0; }   /* (kept: the font's pictures) */
    }
    struct { const char *name; bank *k; } banks[3] = { { "SCRBRD1.PPV", &A.scr1 }, { "SCRBRD2.PPV", &A.scr2 }, { "CRESTS4.PPV", &A.crests } };
    for (int s = 0; s < 3; s++) {
        b = NULL;
        n = ob_cd_read_file(cd, banks[s].name, &b);
        if (!b || n <= 0 || !load_bank(b, n, banks[s].k)) ok = 0;
        free(b);
    }
    for (int s = 0; s < NSEQ; s++) {                     /* (a missing one: LoadTeamPPV finds no memory for it, the text alone shows) */
        b = NULL;
        n = ob_cd_read_file(cd, ovl_files[s], &b);
        if (b && n > 0) load_bank(b, n, &A.ovl[s]);
        free(b);
    }
    return ok;
}

static int finder(void *arg)
{
    char *base = arg;
    static const char *const need[2] = { "SCOR2B.VFN", "SCRBRD2.PPV" };
    ob_cd *cd = ob_cd_find(base, need, 2, NULL, 0);
    if (!cd) cd = ob_cd_find(".", need, 2, NULL, 0);
    int ok = 0;
    if (cd) {
        ok = load(cd);
        if (ok) fprintf(stderr, "PC overlays: NHL 95 PC's board, scoreboard and banners from %s\n", ob_cd_path(cd));
        ob_cd_close(cd);
    }
    if (!ok) fprintf(stderr, "PC overlays: no NHL 95 PC disc image found beside the program\n");
    SDL_MemoryBarrierRelease();
    SDL_AtomicSet(&A.found, ok);
    SDL_AtomicSet(&A.searched, 1);
    SDL_free(arg);
    return 0;
}

static int hl_hold(void);

void pcled_start(void)
{
    static int started;
    if (started) return;
    started = 1;
    hl_hold_hook = hl_hold;
    pcspr_start();                                       /* (its sprite pass hook calls pcled_tick each game frame) */
    char *base = SDL_GetBasePath();
    SDL_Thread *t = SDL_CreateThread(finder, "pcled", base ? SDL_strdup(base) : SDL_strdup("."));
    if (base) SDL_free(base);
    if (t) SDL_DetachThread(t);
}
void pcled_wait(void) { while (!SDL_AtomicGet(&A.searched)) SDL_Delay(5); }
int pcled_searched(void) { return SDL_AtomicGet(&A.searched); }
int pcled_found(void) { return SDL_AtomicGet(&A.searched) && SDL_AtomicGet(&A.found); }
void pcled_set(int what, int value) { if (what >= 0 && what < PCLED_N) SDL_AtomicSet(&A.on[what], value < 0 ? 0 : value); }
static int opt(int what) { return SDL_AtomicGet(&A.on[what]); }
static int score92(void) { return opt(PCLED_SCORE) == PCLED_SCORE_92 && opt(PCLED_CLOCK) != PCLED_CLOCK_PC; }   /* (NHL 95 PC's scoreboard has its own score) */
int pcled_active(void) { return (pcled_found() && (opt(PCLED_BOARD) || opt(PCLED_CLOCK) || opt(PCLED_POPUP))) || score92(); }

/* ---- the PC's data --------------------------------------------------------------------------- */

/* the step scripts (OvlScript*: the last step's index, then the steps), ovlseqtimed, ovlsteptime */
static const uint8_t sc_fanom[] = { 0x1E, 0, 1, 2, 2, 2, 2, 3, 4, 3, 4, 3, 2, 2, 2, 2, 3, 4, 3, 4, 3, 2, 2, 2, 2, 2, 2, 5, 6, 7, 8 };
static const uint8_t sc_goal[] = { 7, 0, 2, 1, 3, 1, 3, 1 };
static const uint8_t sc_clap[] = { 0x13, 0, 0, 1, 2, 3, 0, 1, 2, 3, 0, 1, 2, 3, 0, 1, 2, 3, 0, 0 };
static const uint8_t sc_uflag[] = { 0x28, 0, 0, 1, 1, 2, 2, 3, 3, 0, 0, 1, 1, 2, 2, 3, 3, 0, 0, 1, 1, 2, 2, 3, 3, 0, 0, 1, 1, 2, 2, 3, 3,
                                    0, 0, 1, 1, 2, 2, 3, 3 };
static const uint8_t sc_cflag[] = { 0x24, 0, 0, 1, 1, 2, 2, 0, 0, 1, 1, 2, 2, 0, 0, 1, 1, 2, 2, 0, 0, 1, 1, 2, 2, 0, 0, 1, 1, 2, 2, 0,
                                    0, 1, 1, 2, 2 };
static const uint8_t sc_siren[] = { 0x10, 0, 1, 2, 3, 0, 1, 2, 3, 0, 1, 2, 3, 0, 1, 2, 3 };
static const uint8_t sc_ruff[] = { 0x12, 0, 0, 1, 2, 3, 4, 0, 1, 2, 3, 4, 0, 1, 2, 3, 4, 0, 0 };
static const uint8_t sc_hook[] = { 0x19, 0, 0, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 0xA, 0xB, 0xC, 0xD, 0xE, 0xD, 0xE, 0xD, 0xE, 0xD, 0xE, 0xE, 0xE };
static const uint8_t sc_saved[] = { 0x27, 0, 0, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 0xA, 0xB, 0xC, 0xD, 0xE, 0xF, 0x10, 0x11, 0x12, 0x13, 0x14,
                                    0x15, 0x16, 0x16, 0x16, 0x17, 0x18, 0x19, 0x17, 0x18, 0x19, 0x17, 0x18, 0x19, 0x19, 0x19, 0x19 };
static const uint8_t sc_cross[] = { 0xE, 9, 9, 9, 0, 1, 2, 3, 4, 5, 6, 7, 8, 8, 8 };
static const uint8_t sc_guilt[] = { 0x22, 0, 0, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 0xA, 0xB, 0xC, 0xD, 0xE, 0xF, 0x10, 0x11, 0x12, 0x13, 0x14,
                                    0x15, 0x16, 0x17, 0x18, 0x19, 0x1A, 0x1B, 0x1C, 0x1D, 0x1D, 0x1D };
static const uint8_t *const ovlscripts[NSEQ] = { sc_fanom, sc_goal, sc_clap, sc_uflag, sc_cflag, sc_siren, sc_ruff, sc_hook, sc_saved, sc_cross, sc_guilt };
static const uint8_t ovlseqtimed[NSEQ] = { 1, 0, 1, 1, 1, 0, 0, 0, 1, 0, 0 };
static const int ovlsteptime[NSEQ] = { 0xC, 8, 0xC, 0xC, 0xC, 8, 8, 8, 8, 8, 8 };

/* penaltynames (BuildEventLines), by the PC's penalty number less 9 */
static const char *const penaltynames[18] = { "Roughing", "", "Charging", "Slashing", "Roughing", "CrossChecking", "Hooking", "Tripping",
                                              "Interference", "Holding", "HighSticking", "Boarding", "Elbowing", "Abuse of Official",
                                              "Checking from Behind", "Boarding", "Elbowing", "Penalty Shot" };
/* penbannertab (AddPenalty2): the banner of each PC penalty number, -1 none; bannerstrs (DrawCallBanner) */
static const int8_t penbannertab[31] = { -1, -1, -1, 2, 2, 2, 5, -1, 4, 6, -1, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 7, -1, 6, 3, 2 };
static const char *const bannerstrs[8] = { "RETURN GOALIE", "PULL GOALIE", "FACE-OFF", "2 LINE PASS", "OFFSIDE", "ICING", "PENALTY", "PENALTY SHOT" };

/* the cartridge's teams in its art's order (ANA BOS ... WSH WPG ASE ASW): the PC's palette record (pcspr.c's pc_team) and crest */
static const uint8_t pc_team[NTEAMS] = { 24, 0, 1, 2, 3, 8, 4, 5, 25, 6, 7, 9, 10, 11, 12, 13, 14, 15, 16, 18, 17, 19, 20, 21, 22, 23, 27, 26 };
static const char *const crest_of[NTEAMS] = { "ANA ", "BOS ", "BUF ", "CGY ", "CHI ", "DAL ", "DET ", "EDM ", "FLA ", "HFD ", "LA  ", "MTL ",
                                              "NJ  ", "NYI ", "NYR ", "OTT ", "PHI ", "PIT ", "QUE ", "SJ  ", "STL ", "TB  ", "TOR ", "VAN ",
                                              "WSH ", "WPG ", "ASE ", "ASW " };
/* the line sprites (linesprites: lin1-4, PP1, PP2, PK1, PK2) of the cartridge's lines SC1 SC2 CHK PP1 PP2 PK1 PK2 */
static const char *const line_shape[7] = { "lin1", "lin2", "lin3", "PP1 ", "PP2 ", "PK1 ", "PK2 " };

/* ---- the PC's overlay state (pcled_tick: the game thread) ------------------------------------ */

typedef struct {
    int16_t ovltimer, ovlseq, ovlstep, ovlstepidx, ovlsteptimer;
    int16_t bannermsg, bannertimer;
    char line[5][64];                       /* textline3, textline1, textline2, textline4, textline5 */
    int crowdlevel;                         /* the PC's Crowdlevel the cartridge's crowd meter makes (pcsfx.c's mapping) */
    /* the scoreboard (DrawHudPanel / UpdateHudPanel) */
    int score[2], art[2], line_on[2], energy[2], period, min, sec, hund;
    /* the cartridge's own clock and score boxes, for the LED choice: their period label, clock and abbreviations (printscores1, showclock) */
    char cper[8], cclock[8], abbr[2][8];
    uint32_t crest[2][16 * 16];             /* the NHL 92 score box's: each team's crest for its jersey (crest.c), 0 its key */
    uint32_t crest_key[2];
    int crest_ok[2];
    int hor;                                /* the horizontal rink (sfhor): the penalty screen */
    int shown;                              /* a game's rink: the overlays are up */
    int held;                               /* paused (the pause menu): the clock and score boxes kept for the fade in after it (Abdul 2026-11-30:
                                             * the NHL 92 score box flipped to the cartridge's at each unpause), while the clock is where it was */
    uint16_t held_clock, held_gsp;
} state;

static struct {
    SDL_SpinLock lock;
    state s, snap;
    int seen;                               /* the last tick saw a game: the cartridge's values below are the last frame's */
    uint16_t vcount, scorebytes, pensum, injcnt, gmode2;
    uint8_t gmode, sfhor, puckass, penbuf[0x42];
    int goal_pending, goal_wait, goalevent, goal_ref;
    uint8_t saved[12];                       /* (puckgoalie's big save flag, SortCords +63h, by object) */
    int16_t carrier, pvx, pvy;               /* (the puck's carrier and its speed the frame before) */
    int fanlevel;                            /* the fan-o-meter's Crowdlevel (pccrowd_fanometer), 0 none */
    int hl, hlclock;                         /* (a highlight: gmode gmhl; its clock stopped the last frame) */
    int s3flag, periodend, period_gsp;       /* (CrowdOnStoppage's sflags3 bit 7 and periodendtime, per period) */
    uint32_t rnd;
} T;

/* the PC board's message still to come or still coming up (ovltimer below 100h; a goal's, until the referee's call). NHL 95 PC's
 * referee holds after a goal while it does (assrefgoalpa), and in a highlight (gmode 10h) the goal call then ends it (exitgame), so
 * the highlight lasts until the message is fully up. Abdul 2026-11-30: the LED board's highlights as the PC's, the cartridge's
 * board keeps its 180 frames after the clock stops (StartHL2, puckfaceoff: hl_hold_hook) */
static int hl_hold(void)
{
    return pcled_found() && opt(PCLED_BOARD) && ((T.s.ovltimer >= 0 && T.s.ovltimer < 0x100) || T.goal_pending);
}

/* pc_randomd0(n): 0 .. n-1, from a sequence of this file's own (the game's generator is never read or moved) */
static int pc_randomd0(int n)
{
    T.rnd = T.rnd * 1103515245u + 12345u + g.Vcount;
    return n > 0 ? (int)((T.rnd >> 16) % (uint32_t)n) : 0;
}

/* LoadTeamPPV (66497): start sequence seq (a bank the disc did not have: as the PC's when there is not memory for it, nothing) */
static void pc_LoadTeamPPV(int seq)
{
    if (seq < 0 || seq >= NSEQ || !A.ovl[seq].n) return;
    T.s.ovlseq = (int16_t)seq;
    T.s.ovlsteptimer = (int16_t)ovlsteptime[seq];
    T.s.ovlstepidx = 1;
    T.s.ovlstep = ovlscripts[seq][1];
}

/* CloseTextOverlay (66DDA): fully shown (100h) slides out from 10h, else in from 0 */
static void pc_CloseTextOverlay(void) { T.s.ovltimer = T.s.ovltimer == 0x100 ? 0x10 : 0; }
/* (assrefwhistle, assrefgoalpa: a board fully shown slides out) */
static void close_shown(void) { if (T.s.ovltimer == 0x100) T.s.ovltimer = 0x258; }

static void clear_lines(void) { memset(T.s.line, 0, sizeof T.s.line); }

/* UpdateTextOverlay (66E06), from chkprogress while play is stopped (gmode bit 0, the cartridge's gmclock) */
static void pc_UpdateTextOverlay(void)
{
    state *s = &T.s;
    if (s->ovltimer < 0) return;
    if ((int16_t)g.PenCntDwn >= 0x100 && (int16_t)g.PenCntDwn <= 0x140 && !(g.gmode & 0x40)) return;
    if (s->ovlseq == 0 && s->ovlstep < 5)                 /* (overlay 0, the fan-o-meter, raises Crowdlevel in its first steps:
                                                           *  the crowd's swell, pccrowd.c's bed; the meter drawn from it) */
        T.fanlevel = pccrowd_fanometer(s->ovlstepidx);
    if (s->ovltimer == 0x10 && s->ovlseq != -1) {
        if (--s->ovlsteptimer >= 0) return;
        const uint8_t *sc = ovlscripts[s->ovlseq];
        if (sc[0] == s->ovlstepidx) {
            if (ovlseqtimed[s->ovlseq]) s->ovltimer = 0x258;
            s->ovlseq = s->ovlstep = -1;
            return;
        }
        s->ovlstepidx++;
        s->ovlstep = sc[s->ovlstepidx];
        s->ovlsteptimer = (int16_t)ovlsteptime[s->ovlseq];
        return;
    }
    if (s->ovltimer < 0x100 || s->ovltimer >= 0x258) s->ovltimer++;
    if (s->ovltimer > 0x268) {
        s->ovltimer = -1;
        clear_lines();
    }
}

/* ---- BuildEventLines (61E99) ----------------------------------------------------------------- */

static void text_of(const struct RosterText *t, char *out, int room)
{
    int n = rd16(t->s) - 2, k = 0;
    if (n > RS_TEXT - 2) n = RS_TEXT - 2;
    for (int i = 0; i < n && k < room - 1; i++) {
        char c = (char)t->s[2 + i];
        if (!c) break;
        out[k++] = c;
    }
    out[k] = 0;
}
static int bcd(uint8_t v) { return (v >> 4) * 10 + (v & 15); }

/* FormatPlayerName (61D48): "<prefix>#<num> <first> <last><suffix>" in the SCOR2 font, shortened to 124 pixels */
static void pc_FormatPlayerName(char *out, const char *prefix, int num, const char *first, const char *last, const char *suffix)
{
    const font *f = &A.f2;
    snprintf(out, 64, "%s#%d %s %s%s", prefix, num, first, last, suffix);
    if (text_width(f, out) <= 124) return;
    snprintf(out, 64, "%s#%d %c. %s%s", prefix, num, *first, last, suffix);
    if (text_width(f, out) <= 124) return;
    snprintf(out, 64, "%s#%d %s%s", prefix, num, last, suffix);
    if (text_width(f, out) <= 124) return;
    snprintf(out, 64, "%s#%d %s", prefix, num, suffix);
    int room = 124 - text_width(f, out);
    char buf[64];
    snprintf(buf, sizeof buf, "%s", last);
    int len = (int)strlen(buf);
    while (len > 0 && text_width(f, buf) > room) buf[--len] = 0;
    snprintf(out, 64, "%s#%d %s%s", prefix, num, buf, suffix);
}

/* a player of side's roster slot pl as the PC's hmroster has him: the jersey, the first and the last name */
static void player_name(char *out, int side, int pl, const char *suffix)
{
    const struct Team *tm = team_struct(side);
    const struct RosterTeam *rt = rosters_team(tm->tmteam);
    if (pl < 0 || pl >= RS_ROSTER) { out[0] = 0; return; }
    char nm[RS_TEXT], first[RS_TEXT] = "", *last = nm;
    text_of(&rt->player[pl].name, nm, sizeof nm);
    char *sp = strchr(nm, ' ');
    if (sp) { *sp = 0; snprintf(first, sizeof first, "%s", nm); last = sp + 1; }
    pc_FormatPlayerName(out, "", bcd(rt->player[pl].number), first, last, suffix);
}

static void team_text(int side, int city, char *out, int room)
{
    const struct RosterTeam *rt = rosters_team(team_struct(side)->tmteam);
    text_of(city ? &rt->city : &rt->abbr, out, room);
}

/* (the time of an event: the time played in the period, less a second when the clock shows tenths and has some, as the PC's) */
static void event_time(int t, int *min, int *sec)
{
    if (g.gameclock < 0x3C && g.gamejiffy) t--;
    if (t < 0) t = 0;
    *min = t / 60; *sec = t % 60;
}

/* ---- the events: PostGoalEvent, PostPenaltyEvent, PostInjuryEvent, CrowdOnStoppage ------------- */

static void pc_PostGoalEvent(const uint8_t *e)
{
    int side = (e[2] & 0x80) != 0, v = e[2] & 0x7F, min, sec;
    int scorer = e[3], a1 = e[4] & 0x80 ? 0xFF : e[4], a2 = e[5] & 0x80 ? 0xFF : e[5];
    event_time(rd16(e) & 0x3FFF, &min, &sec);
    if (side == 0) pc_LoadTeamPPV(pc_randomd0(0x14) < 10 ? 1 : 5);
    clear_lines();
    char city[RS_TEXT], buf[16];
    team_text(side, 1, city, sizeof city);
    snprintf(T.s.line[0], 64, "%02d:%02d %s", min, sec, city);
    int n = snprintf(buf, sizeof buf, "%s", v < 2 ? " SH" : v > 2 ? " PP" : "");   /* (GoalState: short-handed 2, power play 4) */
    if (g.OptPlayMode != 0 && scorer < 0x19 && scorer < 26)
        snprintf(buf + n, sizeof buf - (size_t)n, " (%d)", team_struct(side)->tmgoals[scorer]);
    player_name(T.s.line[1], side, scorer, buf);
    if (a1 == 0xFF) snprintf(T.s.line[2], 64, "Unassisted");
    else {
        snprintf(T.s.line[2], 64, "Assists:");
        player_name(T.s.line[3], side, a1, "");
    }
    if (a2 != 0xFF) player_name(T.s.line[4], side, a2, "");
    pc_CloseTextOverlay();
    if (getenv("PCLED_LOG")) fprintf(stderr, "pcled: goal %s / %s / %s seq %d\n", T.s.line[0], T.s.line[1], T.s.line[2], T.s.ovlseq);
    T.goalevent = 1;
    T.goal_ref = 1;
}

/* type: the PC's penalty number less 9 (11h a penalty shot); mins FFh a game misconduct; name: the cartridge's own when the PC has none */
static void pc_PostPenaltyEvent(int side, int pl, int type, int mins, int t, const char *own_name)
{
    int min, sec;
    event_time(t, &min, &sec);
    if (T.s.ovltimer == -1 && type != 0x11 && !(g.gmode & (1 << gmhl))) {   /* (gmode 10h: no animation in a highlight) */
        if (side != 0 && pc_randomd0(4) == 0) pc_LoadTeamPPV(0xA);
        else if (type == 4) { if (pc_randomd0(3) == 0) pc_LoadTeamPPV(6); }
        else if (type == 6) { if (pc_randomd0(3) == 0) pc_LoadTeamPPV(7); }
        else if (type == 5) { if (pc_randomd0(3) == 0) pc_LoadTeamPPV(9); }
    }
    clear_lines();
    char ab[RS_TEXT];
    team_text(side, 0, ab, sizeof ab);
    if (type == 0x11) {
        snprintf(T.s.line[0], 64, "%02d:%02d %s", min, sec, ab);
        snprintf(T.s.line[1], 64, "Penalty shot");
        snprintf(T.s.line[2], 64, "to be taken by");
        player_name(T.s.line[3], side, pl, "");
    } else {
        snprintf(T.s.line[0], 64, "%02d:%02d %s Penalty", min, sec, ab);
        player_name(T.s.line[1], side, pl, "");
        const char *nm = type >= 0 && type < 18 && penaltynames[type][0] ? penaltynames[type] : own_name;
        snprintf(T.s.line[2], 64, "%s", nm);
        if (mins == 0xFF) snprintf(T.s.line[3], 64, "game misconduct");
        else snprintf(T.s.line[3], 64, "%d minutes", mins);
    }
    pc_CloseTextOverlay();
    if (getenv("PCLED_LOG")) fprintf(stderr, "pcled: penalty %s / %s / %s / %s seq %d\n", T.s.line[0], T.s.line[1], T.s.line[2], T.s.line[3], T.s.ovlseq);
}

static void pc_PostInjuryEvent(int side, int pl, int game, int t)
{
    int min, sec;
    event_time(t, &min, &sec);
    clear_lines();
    char ab[RS_TEXT];
    team_text(side, 0, ab, sizeof ab);
    snprintf(T.s.line[0], 64, "%02d:%02d %s Injury", min, sec, ab);
    player_name(T.s.line[1], side, pl, "");
    snprintf(T.s.line[2], 64, game ? "gone for the game" : "gone for 1 period");
    pc_CloseTextOverlay();
}

/* CrowdOnStoppage: refpen the PC's RefPen (the cartridge's stoppage less half). The PC's sounds are not played here; a sound
 * that the PC plays in place of an overlay still takes the overlay's place. Speech and music on, a sound card: the PC's defaults */
static int pc_CrowdOnStoppage(int refpen)
{
    if ((g.gmode & (1 << gmhl)) || T.s.ovltimer != -1) return 0;   /* (gmode 10h: not in a highlight) */
    if (refpen != 0x1D && refpen != 0x1E && refpen != 3 && refpen != 4 && refpen != 8 && refpen != 6) return 0;
    if (g.PerTimeTotal >> 1 > g.gameclock && g.gameclock >= 0x3C && T.s3flag) { T.s3flag = 0; return 0; }
    if (g.gsp == 2 && (int)g.gameclock <= T.periodend) { T.periodend = -1; return 0; }
    int diff = (int)team_struct(1)->tmap - (int)team_struct(0)->tmap;
    if (diff != 0 && !pc_randomd0(4)) return 0;
    int r = pc_randomd0(8);
    if (r == 0) {
        if (T.s.crowdlevel > 700) return 0;
        pc_LoadTeamPPV(0);
        if (T.s.ovlseq == -1) return 0;
        pc_CloseTextOverlay();
        return 1;
    }
    if (r == 1) {
        pc_LoadTeamPPV(2);
        if (T.s.ovlseq == -1) return 0;
        pc_CloseTextOverlay();
        return 1;
    }
    return 0;
}

/* the cartridge's Penaltylist entry of a stoppage (delay, minutes, then the name String) */
static const uint8_t *pen_entry(int pen)
{
    const uint8_t *list = rom_ptr(SYM_Penaltylist);
    return rom_ptr(SYM_Penaltylist + (uint32_t)(int16_t)rd16(list + (pen & 0x7E)));
}
static void pen_name(int pen, char *out, int room)
{
    const uint8_t *a = pen_entry(pen) + penname;
    int n = rd16(a) - 2, k = 0;
    for (int i = 0; i < n && k < room - 1 && a[2 + i]; i++) out[k++] = (char)a[2 + i];
    out[k] = 0;
}
static int pen_has_minutes(int pen) { return (int8_t)pen_entry(pen)[penmins] > 0; }

/* AddPenalty2 (62D80): a call raises the banner its penalty has, for 50h frames unless it is PENALTY (6), which stays */
static void pc_AddPenalty2(int pcpen)
{
    if (g.BA_PS_flags & HI(2)) return;                    /* (penshotstart: the cartridge's penalty shot under way) */
    int b = pcpen >= 0 && pcpen < 31 ? penbannertab[pcpen] : -1;
    if (T.s.bannermsg < b) {
        T.s.bannermsg = (int16_t)b;
        if (b != -1 && b != 6) T.s.bannertimer = 0x50;
    }
}

/* the PC's overlays as at a face off (puckfaceoff2) */
static void reset_all(void)
{
    T.s.ovltimer = T.s.ovlseq = T.s.ovlstep = T.s.bannermsg = -1;
    T.s.bannertimer = 0;
    clear_lines();
    T.goal_ref = 0;
    T.goalevent = 0;
}

static int in_rink(void) { return g.demoflag && ((g.disflags & HI(dfok)) || pclayers_held()) && !(g.sflags & HI(sfpz)); }   /* (the picture: a game's frame, not the pause) */
static int in_play(void) { return g.demoflag && !(g.sflags & HI(sfpz)); }   /* (setvideo's sprite pass: a game's frame being made, dfok still clear) */

static int crowd_pc(void)                                 /* the PC's Crowdlevel of the cartridge's crowd (pcsfx.c's crowd bed) */
{
    int32_t lv = (int16_t)g.CwdExciteLvl;
    if (lv < 0) lv = 0;
    int meter = (int)Sroot((uint32_t)(lv << 2)) + 0x41;
    return 0x200 + (meter - 0x41) * 0x3DC / 60;
}

static void read_board(void)
{
    state *s = &T.s;
    for (int i = 0; i < 2; i++) {
        const struct Team *tm = team_struct(i);
        s->score[i] = tm->tmscore;
        s->art[i] = rosters_art(tm->tmteam);
        s->line_on[i] = tm->tmline < 7 ? tm->tmline : 0;
        int e = ((int)getlinee((uint16_t)s->line_on[i], (struct Team *)tm) - 0x60) / 500;   /* (GetLineEnergies, pc_DrawEnergyBar(energy / 500)) */
        s->energy[i] = e < 0 ? 0 : e > 8 ? 8 : e;
    }
    s->period = g.gsp + 1;                                /* (curperiod: 1-3, 4 overtime) */
    s->min = g.gameclock / 60;
    s->sec = g.gameclock % 60;
    s->hund = (int)(((uint32_t)g.gamejiffy * 100) >> 16);
    s->crowdlevel = s->ovlseq == 0 && T.fanlevel ? T.fanlevel : crowd_pc();
    s->hor = (g.sflags & HI(sfhor)) != 0;
    /* printscores1: the period label (PerLabels, PerLabels2's 5th in a penalty shot or shootout), the small font's 12h-14h
     * being its ST, ND, RD; showclock: the game clock (the shootout's in a penalty shot or shootout), its minutes' tens
     * blank when 0, not changed after the game (gsp 4); printscores1_ps: each team's abbreviation and its score */
    int pd = g.gsp;
    uint32_t list = SYM_PerLabels;
    if (g.gmode2 & HI(1)) { pd = 4; list = SYM_PerLabels2; }
    per_label(list, pd, s->cper, sizeof s->cper);
    if (g.gsp != 4) {
        int t = (int16_t)((g.gmode2 & HI(1)) ? g.shootoutclock : g.gameclock);
        if (t < 0) t = 0;
        snprintf(s->cclock, sizeof s->cclock, "%d:%02d", t / 60 % 100, t % 60);
    }
    for (int i = 0; i < 2; i++) text_of(&rosters_team(team_struct(i)->tmteam)->abbr, s->abbr[i], sizeof s->abbr[i]);
    if (score92() && (!(g.Vcount & 31) || !s->crest_ok[0] || !s->crest_ok[1]))   /* (the crests: again when the team, its jersey or the roster set changes) */
        for (int i = 0; i < 2; i++) {
            static uint32_t logo[48 * 48];
            uint32_t key;
            if (team_logo_for_jersey(team_struct(i)->tmteam, i, logo, &key) < 0) { s->crest_ok[i] = 0; continue; }
            if (s->crest_ok[i] && key == s->crest_key[i]) continue;
            crest_shrink(logo, 48, 48, 16, s->crest[i]);
            s->crest_key[i] = key;
            s->crest_ok[i] = 1;
        }
}

void pcled_tick(void)
{
    if (!pcled_active() || !in_play() || (g.sflags2 & HI(sf2replay))) {
        if (!in_play() || (g.sflags2 & HI(sf2replay))) {
            SDL_AtomicLock(&T.lock);
            T.snap.held = T.snap.held || T.snap.shown;
            if (!g.demoflag || (g.sflags2 & HI(sf2replay))) T.snap.held = 0;
            T.snap.shown = 0;
            SDL_AtomicUnlock(&T.lock);
        }
        if (!g.demoflag) T.seen = 0;
        return;
    }
    int hl = (g.gmode & (1 << gmhl)) != 0, hlclock = (g.gmode & (1 << gmclock)) != 0;
    if (T.seen && (hl != T.hl || (hl && T.hlclock && !hlclock))) T.seen = 0;   /* (StartHL2's ovltimer -1: a highlight's start or end,
                                                           *  the next highlight's clock started, clears the board) */
    T.hl = hl; T.hlclock = hlclock;
    const struct SortObj *puck = sortobj(puckscnum);
    uint8_t puckass = puck->assnum >= 0 && puck->assnum < 8 ? puck->asslist[puck->assnum] : 0;
    uint8_t gmode = g.gmode, hor = (g.sflags & HI(sfhor)) != 0;
    int steps = 1;
    if (!T.seen) {                                        /* (a game's first frame: what is there is not news) */
        T.seen = 1;
        T.s.ovltimer = T.s.ovlseq = T.s.ovlstep = T.s.bannermsg = -1;
        T.s.bannertimer = 0;
        clear_lines();
        T.scorebytes = g.ScoreSumbytes; T.pensum = g.PenSumLength; T.injcnt = g.InjCntDown; T.gmode2 = g.gmode2;
        T.gmode = gmode; T.sfhor = hor; T.puckass = puckass;
        memcpy(T.penbuf, g.PenBuf, sizeof T.penbuf);
        T.goal_pending = T.goal_ref = T.goalevent = 0;
        T.period_gsp = -1;
        T.fanlevel = 0;
        memset(T.saved, 0, sizeof T.saved); T.carrier = -1;
        T.rnd = 0x5EED0000u ^ g.Vcount;
    } else {
        int d = (uint16_t)(g.Vcount - T.vcount);
        steps = d < 1 ? 1 : d > 8 ? 8 : d;
    }
    T.vcount = g.Vcount;
    {                                                     /* (RULE_SKIP: puckfaceoff2's skip frees the overlay and clears the banner and the lines) */
        static unsigned skips_seen;
        if (hold_skips() != skips_seen) {
            skips_seen = hold_skips();
            T.s.ovltimer = T.s.ovlseq = T.s.ovlstep = T.s.bannermsg = -1;
            T.s.bannertimer = 0;
            clear_lines();
        }
    }
    if (T.period_gsp != g.gsp) {                          /* (ResetClock and the period's start: CrowdOnStoppage's two one-time sounds) */
        T.period_gsp = g.gsp;
        T.s3flag = g.gsp < 2;
        T.periodend = (int)g.PerTimeTotal - pc_randomd0(g.PerTimeTotal >> 1);
    }

    /* the game's events, as the PC's routines would see them */
    if (g.ScoreSumbytes > T.scorebytes) {                 /* a goal (the summary's new entry) */
        T.goal_pending = 1; T.goal_wait = 0;
        int pens = 0;                                     /* (PenGoalStuff: no penalty left to call, the PENALTY banner goes) */
        for (int i = 0; i < 0x40 && g.PenBuf[i]; i += 2) pens += g.PenBuf[i] != 0xE;
        if (!pens && T.s.bannermsg == 6) T.s.bannermsg = -1;
    }
    if (T.goal_pending && (g.RefPen == 0xE || ++T.goal_wait > 600)) {   /* (the referee's goal call, SetPA: the PC's assrefsignal posts it then) */
        T.goal_pending = 0;
        if (g.ScoreSumbytes >= 6 && !(g.gmode2 & HI(0))) pc_PostGoalEvent(g.ScoreSum + g.ScoreSumbytes - 6);
    }
    if (g.PenSumLength > T.pensum) {                      /* a penalty called (InProgress) */
        for (int at = T.pensum; at + 4 <= g.PenSumLength && at + 4 <= (int)sizeof g.PenSum; at += 4) {
            const uint8_t *e = g.PenSum + at;
            int pen = e[2] & 0x7F, side = (e[2] & 0x80) != 0;
            uint8_t m = pen_minutes((uint16_t)pen, pen_entry(pen)[penmins]);
            char own[32];
            pen_name(pen, own, sizeof own);
            pc_PostPenaltyEvent(side, e[3], pen / 2 - 9, m, rd16(e) & 0x3FFF, own);
        }
    }
    if ((g.gmode2 & HI(7)) && !(T.gmode2 & HI(7)) && !(g.gmode2 & HI(0))) {   /* a penalty shot (InProgress 1Ah: StartPenaltyShot) */
        int side = g.BA_Team != 0;
        pc_PostPenaltyEvent(side, sortobj((int16_t)g.BA_Sktr_SCnum)->pnum, 0x11, 0, (int)g.PerTimeTotal - g.gameclock, "");
    }
    if (T.injcnt == 1 && g.InjCntDown == 0) {             /* an injury (the cartridge's injury box) */
        int side = (g.TempPlOffset & 0x8000) != 0, game = (g.sflags7 & 0x20) || (sortobj(puckscnum)->pflags2 & (1 << pf2fight));
        pc_PostInjuryEvent(side, g.TempPlOffset & 0xFF, game, (int)g.PerTimeTotal - g.gameclock);
    }
    for (int i = 0; i < 0x40; i += 2) {                   /* the calls (AddPenalty2: each new PenBuf entry) */
        if (!g.PenBuf[i]) break;
        if (g.PenBuf[i] == T.penbuf[i] && (g.PenBuf[i + 1] & 0x7F) == (T.penbuf[i + 1] & 0x7F)) continue;
        pc_AddPenalty2(g.PenBuf[i] / 2);
    }
    if ((gmode & (1 << gmclock)) && !(T.gmode & (1 << gmclock))) {   /* the whistle (Stop4Pen) */
        int pen = g.PenBuf[0], minutes = 0;
        for (int i = 0; i < 0x40 && g.PenBuf[i]; i += 2) minutes |= pen_has_minutes(g.PenBuf[i]);
        if (minutes && T.s.bannermsg != -1) T.s.bannertimer = 0x50;   /* (checkfornewpen: the referee's signal) */
        int16_t c = (int16_t)puck_carrier();
        if (pen / 2 == 4 && c >= 0 && c < 12 && T.saved[c] && T.s.ovltimer == -1) {   /* (assrefgoalpa, RefPen 4: the goalie covers
                                                           *  after a big save, the SAVED animation; else CrowdOnStoppage's) */
            T.saved[c] = 0;
            pc_LoadTeamPPV(8);
            if (T.s.ovlseq != -1) pc_CloseTextOverlay();
        } else if (pen && pen != 0xE && !pc_CrowdOnStoppage(pen / 2)) close_shown();   /* (assrefwhistle) */
    }
    {                                                     /* puckgoalie (57096): a goalie who catches a shot from the other team's
                                                           * man (shotplayer) past 58h on the goalie's own end, the puck's |vx| + |vy|
                                                           * over 4268h, not in a highlight (the PC's fall-back saves, slower, are not
                                                           * the cartridge's); assgoalie clears it when he no longer has the puck */
        int16_t c = (int16_t)puck_carrier();
        if (c != T.carrier && c >= 0 && c < 12 && sortobj(c)->position == 0 && T.carrier < 0 && !(gmode & (1 << gmhl))) {
            const struct SortObj *gl = sortobj(c), *sh = (int16_t)g.shotplayer >= 0 && g.shotplayer < 12 ? sortobj(g.shotplayer) : NULL;
            T.saved[c] = sh && ((c < 6) ^ (g.shotplayer < 6)) && (sh->Ypos < 0 ? -sh->Ypos : sh->Ypos) > 0x58
                         && ((sh->Ypos > 0) ^ ((gl->pflags & 0x80) != 0))
                         && (T.pvx < 0 ? -T.pvx : T.pvx) + (T.pvy < 0 ? -T.pvy : T.pvy) > 0x4268;
        }
        for (int i = 0; i < 12; i++) if (i != c) T.saved[i] = 0;
        T.carrier = c; T.pvx = puck->Xvel; T.pvy = puck->Yvel;
    }
    if (hor && !T.sfhor && T.s.bannertimer == 0) T.s.bannermsg = -1;   /* (chkprogress: play stopped for the penalty) */
    if (puckass != T.puckass) {
        if (puckass == pfaceoff) close_shown();           /* (the face off: the PC waits for the board here, the cartridge does not) */
        if (puckass == pfaceoff2) reset_all();            /* (puckfaceoff2: behind the cartridge's fade to black) */
    }
    T.scorebytes = g.ScoreSumbytes; T.pensum = g.PenSumLength; T.injcnt = g.InjCntDown; T.gmode2 = g.gmode2;
    T.gmode = gmode; T.sfhor = hor; T.puckass = puckass;
    memcpy(T.penbuf, g.PenBuf, sizeof T.penbuf);

    for (int k = 0; k < steps; k++) {
        if (gmode & (1 << gmclock)) pc_UpdateTextOverlay();  /* (chkprogress) */
        if (T.goal_ref) {                                 /* (assrefgoalpa: the referee after the goal call) */
            int16_t t = T.s.ovltimer;
            if (T.s.ovlseq != 2 && T.s.ovlseq != 0 && t >= 0 && t < 0x100) {
                if (t >= 0xEC && T.goalevent == 1) {
                    T.goalevent = 0;
                    if (g.gsp >= 3) T.s.ovltimer = 0x38;
                }
            } else {
                int pens = 0;
                for (int i = 0; i < 0x40 && g.PenBuf[i]; i += 2) pens += g.PenBuf[i] != 0xE;
                if (!pens) { close_shown(); T.goal_ref = 0; }
            }
        }
        if (opt(PCLED_BOARD) && T.s.ovltimer >= 0) { T.s.bannermsg = -1; T.s.bannertimer = 0; }   /* (DrawTextOverlay) */
        if (T.s.bannermsg != -1 && T.s.bannertimer > 0) {   /* (DrawRinkOverlays) */
            if (--T.s.bannertimer <= 0) { T.s.bannertimer = 0; T.s.bannermsg = -1; }
        }
    }
    read_board();
    if (getenv("PCLED_LOG") && (T.s.ovltimer >= 0 || T.s.bannermsg >= 0)) fprintf(stderr, "pcled: %u timer %d seq %d step %d banner %d/%d clk %d\n", g.Vcount, T.s.ovltimer, T.s.ovlseq, T.s.ovlstep, T.s.bannermsg, T.s.bannertimer, !!(gmode & 1));
    T.s.shown = 1;
    T.s.held = (g.disflags & HI(dfok)) ? 0 : T.snap.held;   /* (kept until the game's own frames are up again: Pausemode's setvideo, then its fade in) */
    T.s.held_clock = g.gameclock;
    T.s.held_gsp = g.gsp;
    SDL_AtomicLock(&T.lock);
    T.snap = T.s;
    SDL_AtomicUnlock(&T.lock);
}

/* ---- the cartridge's boxes ------------------------------------------------------------------- */

enum { BX_CLOCK, BX_SCORE, BX_GOAL, BX_INJURY, BX_PSHOT, BX_PREFMES, BX_KINDS };
typedef struct { int kind, plane, cx, cy, w, h, pw, ph; int x0, y0, x1, y1; } obox;
static obox boxes[16];
static int nboxes;
static uint16_t clockpic[40][72];                            /* the cartridge's clock box as shown (for the LED choice's logo), by the box's own pixels */
static int clockpic_set;
static uint16_t scorepic[40][64];                            /* the score box as shown (the NHL 92 one is made of it), its pixels seen */
static uint8_t scorepic_seen[40][64];
static int prefmes_cx = -1, prefmes_w;
#define PREFMES_CX 44                                         /* (columns 1 to 9, under the referee's window at 2 to 8: 4:3 and 16:9 alike) */                                  /* the centre of the cartridge's last frame under the referee (the vertical rink) */

static uint16_t vword(const mdrt_vdp *v, uint32_t a) { a &= 0xFFFE; return (uint16_t)(v->s.vram[a] << 8 | v->s.vram[a + 1]); }

/* Framer's boxes (print.c: the FramerMap's 3 x 3 entries from framercset) on a plane's table (at base, pw x ph cells) */
static void find_boxes(const mdrt_vdp *v, int plane, uint32_t base, int pw, int ph)
{
    const uint8_t *map = rom_ptr(ART(FramerMap));
    map += rd32(map + 4) + 4;
    uint16_t t[9];
    for (int k = 0; k < 9; k++) t[k] = (uint16_t)((rd16(map + 2 * k) + g.framercset) & 0x7FF);
#define CELL(c, r) (vword(v, base + (uint32_t)(((r) % ph) * pw + ((c) % pw)) * 2) & 0x7FF)
    for (int r = 0; r < ph; r++)
        for (int c = 0; c < pw; c++) {
            if (CELL(c, r) != t[0]) continue;
            int w = 1, h = 1;
            while (w < pw && CELL(c + w, r) == t[1]) w++;
            if (w < 2 || CELL(c + w, r) != t[2]) continue;
            w++;
            while (h < ph && CELL(c, r + h) == t[3]) h++;
            if (h < 2 || CELL(c, r + h) != t[6] || CELL(c + w - 1, r + h) != t[8]) continue;
            h++;
            int kind = -1;
            if (r == 23 && w == 9 && h == 5) kind = BX_CLOCK;
            else if (r == 23 && w == 8 && h == 5) kind = BX_SCORE;
            else if (r == 2 && w == 0x13 && h >= 5 && h <= 8) kind = BX_GOAL;
            else if (r == 3 && w == 0x12 && h == 5) kind = BX_INJURY;
            else if (r == 2 && w == 0x1B && h == 8) kind = BX_PSHOT;
            else if (r == 10 && h == 3) kind = BX_PREFMES;
            if (getenv("PCLED_LOG")) fprintf(stderr, "pcled: frame box plane %d at %d,%d %dx%d kind %d\n", plane, c, r, w, h, kind);
            if (kind < 0 || nboxes >= 16) continue;
            obox *b = &boxes[nboxes++];
            *b = (obox){ kind, plane, c, r, w, h, pw, ph, 9999, 9999, -1, -1 };
        }
#undef CELL
}

static int wanted(int kind)
{
    if (kind == BX_CLOCK) return opt(PCLED_CLOCK);
    if (kind == BX_SCORE) return opt(PCLED_CLOCK) || score92();
    if (kind == BX_PREFMES) return opt(PCLED_POPUP);
    return opt(PCLED_BOARD);
}

/* 2: the overlays are up; 1: only the clock and score boxes, held from before the pause for its fade in (the game's clock and period as
 * they were, or a second or two on); 0: none */
static int held_ok(const state *s) { return s->held && g.demoflag && !(g.sflags2 & HI(sf2replay)) && (uint16_t)(s->held_clock - g.gameclock) <= 2 && g.gsp == s->held_gsp; }   /* (the clock runs again in the fade in) */
static int frame_on(void)
{
    SDL_AtomicLock(&T.lock);
    int on = T.snap.shown && in_rink() ? 2 : held_ok(&T.snap) ? 1 : 0;
    SDL_AtomicUnlock(&T.lock);
    return on;
}
static int held_kind(int on, int kind) { return on == 2 || kind == BX_CLOCK || kind == BX_SCORE; }

const mdrt_vdp *pcled_hide(const mdrt_vdp *vdp, const uint16_t **px, int *pitch_px, uint32_t *pic, int w, int h, int pitch)
{
    nboxes = 0;
    clockpic_set = 0;
    memset(scorepic_seen, 0, sizeof scorepic_seen);
    int on = frame_on();
    if (!pcled_active() || !on || w > 320 || h > 240) return vdp;   /* (held: the pause's fades, the boxes found or not) */
    int cells[4] = { 32, 64, 32, 128 };
    int pw = cells[vdp->s.reg[16] & 3], ph = cells[(vdp->s.reg[16] >> 4) & 3];
    int width = mdrt_vdp_width(vdp);
    find_boxes(vdp, WIDE_FROM_A, (uint32_t)(vdp->s.reg[2] & 0x38) << 10, pw, ph);
    find_boxes(vdp, WIDE_FROM_WINDOW, width == 320 ? (uint32_t)(vdp->s.reg[3] & 0x3C) << 10 : (uint32_t)(vdp->s.reg[3] & 0x3E) << 10, width == 320 ? 64 : 32, 32);
    int any = 0;
    for (int i = 0; i < nboxes; i++) any |= wanted(boxes[i].kind) && held_kind(on, boxes[i].kind);
    if (!any) return vdp;
    static mdrt_vdp hid;
    hid = *vdp;
    for (int i = 0; i < nboxes; i++) {
        const obox *b = &boxes[i];
        if (!wanted(b->kind) || !held_kind(on, b->kind)) continue;
        uint32_t base = b->plane == WIDE_FROM_A ? (uint32_t)(vdp->s.reg[2] & 0x38) << 10
                      : width == 320 ? (uint32_t)(vdp->s.reg[3] & 0x3C) << 10 : (uint32_t)(vdp->s.reg[3] & 0x3E) << 10;
        int bw = b->w;
        if (b->kind == BX_INJURY)                               /* (a long name runs on past the box's right side, "#93 R. Nugent-Hopkins": */
            for (int more = 1; bw < b->w + 16 && more; ) {     /*  that goes with it, up to the first column blank on its rows) */
                more = 0;
                for (int r = 1; r < b->h - 1; r++)
                    if ((vword(vdp, base + (uint32_t)(((b->cy + r) % b->ph) * b->pw + (b->cx + bw) % b->pw) * 2) & 0x7FF) != 0x7FF) more = 1;
                if (more) bw++;
            }
        for (int r = 0; r < b->h; r++)
            for (int c = 0; c < bw; c++) {
                uint32_t a = (base + (uint32_t)(((b->cy + r) % b->ph) * b->pw + (b->cx + c) % b->pw) * 2) & 0xFFFE;
                hid.s.vram[a] = 0x07; hid.s.vram[a + 1] = 0xFF;   /* (the cartridge's blank entry, eraser's 7FFh) */
            }
    }
    static uint16_t orig[320 * 240], gone[320 * 240], out[320 * 240];
    mdrt_vdp_render(vdp, orig, 320);
    mdrt_vdp_render(&hid, gone, 320);
    static uint8_t idx[WIDE_MAX_W];
    static uint32_t at[WIDE_MAX_W];
    for (int y = 0; y < h; y++) {
        wide_line_at(vdp, y, idx, at);
        for (int x = 0; x < w; x++) {
            uint16_t c = (*px)[(long)y * *pitch_px + x];
            int i = y * 320 + x;
            out[i] = c;
            int p = WIDE_AT_PLANE(at[x]);
            if (p == WIDE_FROM_A || p == WIDE_FROM_WINDOW) {
                int cx = WIDE_AT_X(at[x]) >> 3, cy = WIDE_AT_Y(at[x]) >> 3;
                for (int k = 0; k < nboxes; k++) {
                    obox *b = &boxes[k];
                    if (b->plane != p || (cx - b->cx + b->pw) % b->pw >= b->w || (cy - b->cy + b->ph) % b->ph >= b->h) continue;
                    if (x < b->x0) b->x0 = x;
                    if (y < b->y0) b->y0 = y;
                    if (x > b->x1) b->x1 = x;
                    if (y > b->y1) b->y1 = y;
                    if (b->kind == BX_CLOCK) {
                        int lx = ((cx - b->cx + b->pw) % b->pw) * 8 + (WIDE_AT_X(at[x]) & 7), ly = ((cy - b->cy + b->ph) % b->ph) * 8 + (WIDE_AT_Y(at[x]) & 7);
                        if (lx < 72 && ly < 40) { clockpic[ly][lx] = c; clockpic_set = 1; }
                    }
                    if (b->kind == BX_SCORE) {
                        int lx = ((cx - b->cx + b->pw) % b->pw) * 8 + (WIDE_AT_X(at[x]) & 7), ly = ((cy - b->cy + b->ph) % b->ph) * 8 + (WIDE_AT_Y(at[x]) & 7);
                        if (lx < 64 && ly < 40) { scorepic[ly][lx] = c; scorepic_seen[ly][lx] = 1; }
                    }
                    break;
                }
            }
            if (orig[i] != gone[i] && orig[i] == c) {     /* (where the box was, what is under it: a raster effect's own pixel stays) */
                out[i] = gone[i];
                pic[(long)y * pitch + x] = 0xFF000000u | mdrt_vdp_rgb(gone[i], MDRT_RGB_GPGX);
            }
        }
    }
    *px = out;
    *pitch_px = 320;
    return &hid;
}

/* ---- drawing (the PC's graphics library: FillRect, DitherRect, VgaBlitKeyed, PrintString) ---- */

static uint32_t *D_pic;
static int D_pitch, D_w, D_h, D_cx0, D_cy0, D_cx1, D_cy1;   /* the picture and the clip window ([x0, x1) x [y0, y1)) */
static uint32_t gp[256];                                    /* the game's palette: the rink's, the home team's at 80h, the away team's at C0h */

static void clip(int x0, int x1, int y0, int y1)
{
    D_cx0 = x0 < 0 ? 0 : x0; D_cx1 = x1 > D_w ? D_w : x1;
    D_cy0 = y0 < 0 ? 0 : y0; D_cy1 = y1 > D_h ? D_h : y1;
}
static void put(int x, int y, uint32_t c)
{
    if (x < D_cx0 || x >= D_cx1 || y < D_cy0 || y >= D_cy1) return;
    D_pic[(long)y * D_pitch + x] = c;
}
static void pc_FillRect(int x, int y, int w, int h, int c)
{
    for (int j = 0; j < h; j++)
        for (int i = 0; i < w; i++) put(x + i, y + j, gp[c & 255]);
}
/* DitherRect (65CA8): every second pixel of every second row, from the row below the top */
static void pc_DitherRect(int x, int y, int w, int h, int c)
{
    for (int j = y + 1; j < y + h; j += 2)
        for (int i = x; i < x + w; i += 2) put(i, j, gp[c & 255]);
}
static void blit(const shape *s, int x, int y, const uint8_t *remap)
{
    if (!s) return;
    for (int j = 0; j < s->h; j++)
        for (int i = 0; i < s->w; i++) {
            int v = s->px[j * s->w + i];
            if (v < 0) continue;
            put(x + i, y + j, gp[remap ? remap[v] : v]);
        }
}
static void pc_PrintString(const font *f, const char *s, int x, int y, int colour)
{
    for (; *s; s++) {
        int k = (uint8_t)*s - f->first;
        if (k < 0 || k > f->last - f->first) continue;
        int gw = glyph_w(f, k), bpr = (gw + 7) / 8;
        long o = (long)le32(f->b + 0x20 + 4 * k);
        if (o && o + (long)bpr * f->ch <= f->n)
            for (int r = 0; r < f->ch; r++)
                for (int c = 0; c < gw; c++)
                    if (f->b[o + r * bpr + c / 8] & (0x80 >> (c & 7))) put(x + c, y + r, gp[colour]);
        x += f->sp + gw;
    }
}
static uint32_t rgb(const uint8_t c[3]) { return 0xFF000000u | (uint32_t)c[0] << 16 | (uint32_t)c[1] << 8 | c[2]; }

/* DrawTextOverlay (665AD), the view's corner at ox, oy */
static void pc_DrawTextOverlay(const state *s, int ox, int oy)
{
    int d = 0, w = 0, x, y, x2, y2;
    if (s->ovltimer < 0x10) d = s->ovltimer - 0x10;
    else if (s->ovltimer <= 0x100) d = 0;
    else if (s->ovltimer >= 0x258) d = 0x258 - s->ovltimer;
    if (d < 0) {
        int k = d + 0x10, hh;
        w = k * 0x42 / 16;
        hh = k * 0x2A / 16;
        x = ox + 0x4A - w;
        y = oy + 0x32 - hh;
        clip(x, x + 2 * w, y, y + 2 * hh);
    }
    x = ox + 0xC; y = oy + 0xC; x2 = x + 0x7B; y2 = oy + 0x57;
    if (d < 0 || s->ovlseq == -1 || s->ovlstep == -1) {
        pc_FillRect(x, y, x2 - x, y2 - y, 0x10);
        pc_DitherRect(x, y, x2 - x, y2 - y, 9);
    }
    if (d == 0 || w >= 0x3E) {
        pc_FillRect(x - 4, y - 4, 0x83, 4, 0);
        pc_FillRect(x - 4, y, 4, 0x4B, 0);
        pc_FillRect(x2, y, 4, 0x4B, 0);
        pc_FillRect(x - 4, y2, 0x83, 4, 0);
    }
    if (d < 0) {
        clip(0, D_w, 0, D_h);
    } else if (s->ovlseq != -1 && s->ovlstep != -1) {
        const bank *k = &A.ovl[s->ovlseq];
        char nm[16];
#define STEP(n) (snprintf(nm, sizeof nm, "%04d", (n) & 0xFFF), find_shape(k, nm))
        if (s->ovlseq == 0xA && s->ovlstep > 0x10) {
            blit(STEP(30), x, y, NULL);
            blit(STEP(s->ovlstep), x + 0x11, y + 0x1F, NULL);
        } else if (s->ovlseq == 8 && s->ovlstep >= 0x12 && s->ovlstep <= 0x14) {
            blit(STEP(21), x, y, NULL);
            blit(STEP(s->ovlstep), x, y + 0x3C, NULL);
        } else {
            blit(STEP(s->ovlstep), x, y, NULL);
        }
#undef STEP
        if (s->ovlseq == 0 && s->ovlstep == 2) {          /* the crowd meter */
            int c = s->crowdlevel;
            y += 0x23;
            if (c > 0x2EE) { w = (c - 0x2EE < 0xC8 ? c - 0x2EE : 0xC8) / 5; pc_DitherRect(x, y, w, y2 - y, 0x30); }
            if (c > 0x3B6) { x += 0x28; w = (c - 0x3B6 < 0xC8 ? c - 0x3B6 : 0xC8) / 5; pc_DitherRect(x, y, w, y2 - y, 0x27); }
            if (c > 0x47E) { x += 0x28; w = (c - 0x47E < 0xD7 ? c - 0x47E : 0xD7) / 5; pc_DitherRect(x, y, w, y2 - y, 0x60); }
        }
    } else {
        int h;
        if (s->line[4][0]) { h = 0xD; y += 8; }
        else if (s->line[3][0]) { h = 0xF; y += 0xB; }
        else { h = 0x12; y += 0xF; }
        x += 0x3E;
        for (int pass = 0; pass < 2; pass++) {             /* (the unlit dots in 25h, then the lit in 27h) */
            const font *f = pass ? &A.f2 : &A.f3;
            int col = pass ? 0x27 : 0x25, at = y;
            if (s->line[0][0]) pc_PrintString(f, s->line[0], x - text_width(f, s->line[0]) / 2, y, col);
            for (int i = 1; i < 5; i++)
                if (s->line[i][0]) { at += h; pc_PrintString(f, s->line[i], x - text_width(f, s->line[i]) / 2, at, col); }
        }
    }
}

/* DrawCallBanner (66FE2): the PC's at its view's 0Ch, 95h; here its left edge is cx less half its width (the cartridge's place
 * for the text: see pcled_draw), its top y */
static void pc_DrawCallBanner(int n, int cx, int y)
{
    if (n < 0 || n > 7) return;
    int w = text_width(&A.f3, bannerstrs[n]) + 4, x = cx - w / 2, x2 = x + w, y2 = y + 9;
    w += 8;
    pc_FillRect(x, y, x2 - x, y2 - y, 0x10);
    pc_DitherRect(x, y, x2 - x, y2 - y, 9);
    pc_FillRect(x - 4, y - 4, w, 4, 0);
    pc_FillRect(x - 4, y, 4, 9, 0);
    pc_FillRect(x2, y, 4, 9, 0);
    pc_FillRect(x - 4, y2, w, 4, 0);
    pc_PrintString(&A.f3, bannerstrs[n], x + 2, y + 1, 0x25);
    pc_PrintString(&A.f2, bannerstrs[n], x + 2, y + 1, 0x27);
}

/* DrawEnergyBar: level 0-8 of the line's energy, at x (2Bh the home side, FCh the away), y 1Ah */
static void pc_DrawEnergyBar(int level, int x)
{
    pc_FillRect(x + 9 - level, 0x1A, level, 3, 0x67);
    pc_FillRect(x + 0x10, 0x1A, level, 3, 0x67);
    pc_FillRect(x + 1, 0x1A, 8 - level, 3, 0);
    pc_FillRect(x + 0x10 + level, 0x1A, 8 - level, 3, 0);
}

/* the PC's scoreboard (DrawHudPanel, DrawPanelScore, DrawPanelClock, DrawEnergyBar), 320 x 32 */
static uint32_t panel[320 * 32];
static void draw_panel(const state *s)
{
    uint32_t *sp = D_pic; int spitch = D_pitch, sw = D_w, sh = D_h, c0 = D_cx0, c1 = D_cx1, r0 = D_cy0, r1 = D_cy1;
    D_pic = panel; D_pitch = 320; D_w = 320; D_h = 32;
    clip(0, 320, 0, 32);
    for (int i = 0; i < 320 * 32; i++) panel[i] = 0;
    blit(find_shape(&A.scr2, "srb3"), 0, 0, NULL);
    for (int side = 0; side < 2; side++) {
        int sc = s->score[side] % 100;
        char tens[16], units[16];
        if (sc < 10) snprintf(tens, sizeof tens, "000 "); else snprintf(tens, sizeof tens, "%04d", sc / 10);
        snprintf(units, sizeof units, "%04d", sc % 10);
        blit(find_shape(&A.scr1, tens), side ? 0xFF : 0x2E, 4, NULL);
        blit(find_shape(&A.scr1, units), side ? 0x109 : 0x38, 4, NULL);
    }
    char nm[16];
#define CLK(v) (snprintf(nm, sizeof nm, "%04d", 1000 + (v)), find_shape(&A.scr1, nm))
    const shape *colon = find_shape(&A.scr1, "100 ");
    if (s->min == 0) {
        blit(colon, 0xAA, 3, NULL);
        blit(s->sec < 10 ? colon : CLK(s->sec / 10), 0x8C, 3, NULL);
        blit(CLK(s->sec % 10), 0x95, 3, NULL);
        blit(CLK(s->hund / 10), 0xA1, 3, NULL);
    } else {
        blit(s->min < 10 ? colon : CLK(s->min / 10 % 10), 0x8C, 3, NULL);
        blit(CLK(s->min % 10), 0x95, 3, NULL);
        blit(CLK(s->sec / 10), 0xA1, 3, NULL);
        blit(CLK(s->sec % 10), 0xAA, 3, NULL);
    }
#undef CLK
    if (s->period == 0) blit(find_shape(&A.scr2, "OT  "), 0x98, 0x16, NULL);
    else {
        int p = s->period % 100;
        snprintf(nm, sizeof nm, "%04d", 3000 + p / 10); blit(find_shape(&A.scr2, nm), 0x98, 0x16, NULL);
        snprintf(nm, sizeof nm, "%04d", 3000 + p % 10); blit(find_shape(&A.scr2, nm), 0xA0, 0x16, NULL);
    }
    for (int side = 0; side < 2; side++) {                /* the crests, through the team's remap with 43h white (67h) */
        int art = s->art[side] >= 0 && s->art[side] < NTEAMS ? s->art[side] : 0;
        const uint8_t *rec = A.team[side][pc_team[art]];
        uint8_t remap[256];
        for (int v = 0; v < 256; v++) {
            int r = rec[192 + v];
            if (side && r >= 0x90) r += 0x40;
            remap[v] = (uint8_t)(r > 255 ? 255 : r);
        }
        remap[0x43] = 0x67;
        blit(find_shape(&A.crests, crest_of[art]), side ? 0x11C : 4, 4, remap);
    }
    blit(find_shape(&A.scr1, line_shape[s->line_on[0]]), 0x2A, 0x14, NULL);
    blit(find_shape(&A.scr1, line_shape[s->line_on[1]]), 0xFB, 0x14, NULL);
    pc_DrawEnergyBar(s->energy[0], 0x2B);
    pc_DrawEnergyBar(s->energy[1], 0xFC);
    D_pic = sp; D_pitch = spitch; D_w = sw; D_h = sh; D_cx0 = c0; D_cx1 = c1; D_cy0 = r0; D_cy1 = r1;
}
/* a part of the scoreboard ([sx0, sx1) of its width) at x, y */
static void panel_part(int sx0, int sx1, int x, int y)
{
    for (int j = 0; j < 32; j++)
        for (int i = sx0; i < sx1; i++) put(x + i - sx0, y + j, panel[j * 320 + i]);
}

/* the LED choice of Clock and score: the cartridge's own clock box and score box, where and as big as they are, with what
 * they show (printscores1: the period label and the clock on the clock box's second row, the EASN logo under them; the away
 * team's abbreviation and score on the score box's second row, the home team's on its fourth, the score's two digits at its
 * column 5), drawn as NHL 95 PC's LED board draws (DrawTextOverlay: its 4 pixel black frame, the dotted dark face, the
 * SCOR3B / SCOR2B font's unlit then lit dots). The logo is the cartridge's own: in the board's two yellows (LED), or as LEDs, green
 * or in its own orange and browns (LED green, LED colour); LED short leaves it out for a box as tall as the call banner. Score box's
 * one line is such a box too */
static void led_text(const char *t, int x, int y)
{
    pc_PrintString(&A.f3, t, x, y, 0x25);
    pc_PrintString(&A.f2, t, x, y, 0x27);
}
/* a short box as the PC's call banner is (DrawCallBanner: the text and 2 either side, 9 high, a 4 pixel black frame): its text's
 * own lines at x, y the face's top left */
static void led_short_in(const char *const *t, int n, int x, int y, int minw)
{
    int w = 0;
    for (int i = 0; i < n; i++) w += text_width(&A.f2, t[i]) + (i ? 6 : 0);
    int tw = w;
    if (w < minw) w = minw;                               /* (a fixed width: the text in its middle) */
    int x2 = x + w + 4;
    pc_FillRect(x - 4, y - 4, x2 - x + 8, 9 + 8, 0);
    pc_FillRect(x, y, x2 - x, 9, 0x10);
    pc_DitherRect(x, y, x2 - x, 9, 9);
    for (int i = 0, at = x + 2 + (w - tw) / 2; i < n; at += text_width(&A.f2, t[i]) + 6, i++) led_text(t[i], at, y + 1);
}
static void led_short(const char *const *t, int n, int x, int y) { led_short_in(t, n, x, y, 0); }
/* the short clock's text at its widest (Abdul: the box keeps one width): the widest period label, then the clock with the
 * widest digit in each place, its minutes' tens when the period is 10 minutes or more */
static int clock_max_w(void)
{
    char l[8];
    int lw = 0, dw = 0;
    for (int pd = 0; pd <= 4; pd++) {
        per_label(SYM_PerLabels, pd, l, sizeof l);
        if (text_width(&A.f2, l) > lw) lw = text_width(&A.f2, l);
    }
    per_label(SYM_PerLabels2, 4, l, sizeof l);
    if (text_width(&A.f2, l) > lw) lw = text_width(&A.f2, l);
    for (char d = '0'; d <= '9'; d++) { char c[2] = { d, 0 }; if (text_width(&A.f2, c) > dw) dw = text_width(&A.f2, c); }
    int total = (int16_t)g.PerTimeTotal, now = (int16_t)g.gameclock;
    int digits = (total >= 600 || now >= 600) ? 4 : 3;
    return lw + text_width(&A.f2, " ") + text_width(&A.f2, ":") + digits * dw;
}
static int led_short_w(const char *const *t, int n)
{
    int w = 0;
    for (int i = 0; i < n; i++) w += text_width(&A.f2, t[i]) + (i ? 6 : 0);
    return w + 4 + 8;
}

static void led_box(const obox *b, const state *s)
{
    int W = b->w * 8, H = b->h * 8, bx = b->x1 + 1 - W, by = b->y1 + 1 - H;   /* (from its right and bottom: the screen's edge clips its left) */
    if (b->x0 > bx && b->x0 > 0) bx = b->x0;
    int style = opt(PCLED_CLOCK);
    char t[24];
    snprintf(t, sizeof t, "%s %s", s->cper, s->cclock);
    if (style == PCLED_CLOCK_LED_SHORT && b->kind == BX_CLOCK) {        /* (the short one: as tall as the banner, its bottom the box's, in the box's middle) */
        const char *l[1] = { t };
        int mw = clock_max_w(), bw = mw + 4 + 8;
        led_short_in(l, 1, bx + (W - bw) / 2 + 4, by + H - 4 - 9, mw);
        return;
    }
    if (b->kind == BX_SCORE && opt(PCLED_SCORE) == PCLED_SCORE_ONE) {           /* (Score box: one line, as tall as the banner: the away team's then the home team's) */
        char a[16], h[16];
        snprintf(a, sizeof a, "%s %d", s->abbr[1], s->score[1] % 100);
        snprintf(h, sizeof h, "%s %d", s->abbr[0], s->score[0] % 100);
        const char *l[2] = { a, h };
        led_short(l, 2, bx + W - led_short_w(l, 2) + 4, by + H - 4 - 9);   /* (its right edge the box's) */
        return;
    }
    if (b->kind == BX_SCORE) { by += 4; H -= 4; }      /* (two lines: one row of unlit dots under the home team, as over the away team, the bottom where it was: Abdul) */
    pc_FillRect(bx, by, W, H, 0);
    pc_FillRect(bx + 4, by + 4, W - 8, H - 8, 0x10);
    pc_DitherRect(bx + 4, by + 4, W - 8, H - 8, 9);
    if (b->kind == BX_SCORE) {
        for (int r = 0; r < 2; r++) {
            int side = r ? 0 : 1, y = by + (r ? 24 : 8) - 1;
            char sc[8];
            snprintf(sc, sizeof sc, "%d", s->score[side] % 100);
            led_text(s->abbr[side], bx + 8, y);
            led_text(sc, bx + W - 8 - text_width(&A.f2, sc), y);
        }
        return;
    }
    int logo = 0;
    if (clockpic_set && style != PCLED_CLOCK_LED_SHORT) {              /* (the logo: rows 2 and 3 of the box, columns 1 to 7: its fill, the most common colour that is
                                                              not a grey; the rest of it, its outline and stripes) */
        uint16_t col[32]; int cnt[32], nc = 0, fill = -1;
        for (int y = 16; y < 32; y++)
            for (int x = 8; x < 64; x++) {
                uint16_t c = clockpic[y][x] & 0xEEE;
                int r = c >> 1 & 7, gr = c >> 5 & 7, bl = c >> 9 & 7, hi = r > gr ? (r > bl ? r : bl) : (gr > bl ? gr : bl), lo = r < gr ? (r < bl ? r : bl) : (gr < bl ? gr : bl);
                if (!c || hi - lo < 2) continue;
                int k = 0;
                while (k < nc && col[k] != c) k++;
                if (k == nc) { if (nc == 32) continue; col[nc] = c; cnt[nc++] = 0; }
                if (++cnt[k] > (fill < 0 ? 0 : cnt[fill])) fill = k;
            }
        if (style == PCLED_CLOCK_LED) {
            for (int y = 16; y < 32; y++)
                for (int x = 8; x < 64; x++) {
                    uint16_t c = clockpic[y][x] & 0xEEE;
                    if (!c) continue;
                    put(bx + x, by + y, gp[fill >= 0 && c == col[fill] ? 0x27 : 0x25]);
                    logo = 1;
                }
        } else {                                            /* (LED dots: the cartridge's own logo, pixel for pixel, as LEDs at every other pixel (a
                                                              checker), the pixels between them the same LED's glow: its face (the fill) bright, its
                                                              bevel (the light greys) mid, its stripes and shadow (the dark colours) dim with no glow; green, or the
                                                              logo's orange and browns) */
            static const uint32_t green[4] = { 0, 0x0A3214, 0x1E8C3C, 0x5AFF78 }, orange[4] = { 0, 0x501000, 0x96460F, 0xFFA028 };
            const uint32_t *tone = style == PCLED_CLOCK_LED_GREEN ? green : orange;
            for (int y = 16; y < 32; y++)
                for (int x = 8; x < 64; x++) {
                    uint16_t c = clockpic[y][x] & 0xEEE;
                    if (!c) continue;
                    int r = c >> 1 & 7, gr = c >> 5 & 7, bl = c >> 9 & 7, hi = r > gr ? (r > bl ? r : bl) : (gr > bl ? gr : bl);
                    int k = fill >= 0 && c == col[fill] ? 3 : hi <= 3 ? 1 : 2;
                    uint32_t v = tone[k];
                    if ((x + y) & 1) {                             /* (between the LEDs: the glow; none beside a stripe's, so the stripes are gaps) */
                        if (k == 1) continue;
                        v = (((v >> 16 & 255) * 55 / 100) << 16) | (((v >> 8 & 255) * 55 / 100) << 8) | ((v & 255) * 55 / 100);
                    }
                    put(bx + x, by + y, 0xFF000000u | v);
                    logo = 1;
                }
        }
    }
    led_text(t, bx + (W - text_width(&A.f2, t)) / 2, logo ? by + 7 : by + (H - 9) / 2);   /* (no logo, as in a power play: the line in the middle) */
}

/* the NHL 92 score box (penalty.asm printscores1, its 8 x 5 frame at column 24, row 23 as the cartridge's): the cartridge's box as
 * it was, its inside cleared to its own colour, the away team's crest in columns 1-2 and the home team's in 5-6 of rows 1-2 (16 x 16,
 * NHL 92's small logos' place: DoSmallLogo), each score under its crest on row 3, in the cartridge's own big digits (its score's
 * two cells, moved: the away team's from row 1, the home team's from row 3) */
static void box92(const obox *b, const state *s)
{
    int bx = b->x0, by = b->y0;
    if (!scorepic_seen[20][12]) return;
    uint32_t inside = 0xFF000000u | mdrt_vdp_rgb(scorepic[20][12], MDRT_RGB_GPGX);
#define PIC(x, y) (0xFF000000u | mdrt_vdp_rgb(scorepic[y][x], MDRT_RGB_GPGX))
    for (int y = 0; y < 40; y++)
        for (int x = 0; x < 64; x++) {
            if (!scorepic_seen[y][x]) continue;
            int in = x >= 8 && x < 56 && y >= 8 && y < 32;
            uint32_t c = in ? inside : PIC(x, y);
            if (y >= 24 && y < 32 && ((x >= 8 && x < 24) || (x >= 40 && x < 56))) {   /* (the scores) */
                int sx = 40 + x - (x < 40 ? 8 : 40), sy = x < 40 ? y - 16 : y;
                if (scorepic_seen[sy][sx]) c = PIC(sx, sy);
            }
            put(bx + x, by + y, c);
        }
#undef PIC
    for (int side = 0; side < 2; side++) {
        if (!s->crest_ok[side]) continue;
        int cx = bx + (side ? 8 : 40);                    /* (side 1 the visitors: the left) */
        for (int y = 0; y < 16; y++)
            for (int x = 0; x < 16; x++) put(cx + x, by + 8 + y, s->crest[side][y * 16 + x]);
    }
}

void pcled_draw(uint32_t *pic, int w, int h, int pitch)
{
    if (!pcled_active()) return;
    state s;
    SDL_AtomicLock(&T.lock);
    s = T.snap;
    SDL_AtomicUnlock(&T.lock);
    int only_boxes = !(s.shown && in_rink());              /* (the pause's fades: the clock and score boxes alone, as before it) */
    if (only_boxes && !held_ok(&s)) return;
    D_pic = pic; D_pitch = pitch; D_w = w; D_h = h;
    clip(0, w, 0, h);
    for (int c = 0; c < 256; c++) gp[c] = rgb(A.pal[c]);  /* (the PC's game palette: LoadTeamPalette) */
    for (int side = 0; side < 2; side++) {
        int art = s.art[side] >= 0 && s.art[side] < NTEAMS ? s.art[side] : 0;
        const uint8_t *rec = A.team[side][pc_team[art]];
        for (int c = 0; c < (side ? 0x3B : 0x40); c++) {
            uint8_t v[3];
            for (int k = 0; k < 3; k++) { int q = rec[c * 3 + k] & 63; v[k] = (uint8_t)(q << 2 | q >> 4); }
            gp[(side ? 0xC0 : 0x80) + c] = rgb(v);
        }
    }
    int ox = wide_hor_frame(w) ? 32 : 0, oy = 0;          /* (the view: the 16:9 horizontal rink is the 256 in the middle) */
    if (opt(PCLED_CLOCK) || score92()) {
        int drawn = 0;
        for (int i = 0; i < nboxes; i++) {
            const obox *b = &boxes[i];
            if ((b->kind != BX_CLOCK && b->kind != BX_SCORE) || b->x1 < 0) continue;
            if (b->kind == BX_SCORE && score92()) { box92(b, &s); continue; }
            if (!opt(PCLED_CLOCK)) continue;
            if (opt(PCLED_CLOCK) >= PCLED_CLOCK_LED) { led_box(b, &s); continue; }
            if (!drawn++) draw_panel(&s);
            int y = (b->y0 + b->y1 + 1) / 2 - 16;
            if (b->kind == BX_CLOCK) panel_part(131, 188, (b->x0 + b->x1 + 1) / 2 - 28, y);   /* (the clock and PERIOD) */
            else { panel_part(0, 70, b->x1 + 1 - 140, y); panel_part(250, 320, b->x1 + 1 - 70, y); }   /* (home, then away) */
        }
    }
    if (only_boxes) return;
    for (int i = 0; i < nboxes; i++)
        if (boxes[i].kind == BX_PREFMES && boxes[i].x1 >= 0) {
            prefmes_cx = (boxes[i].x0 + boxes[i].x1 + 1) / 2; prefmes_w = w;
            if (getenv("PCLED_LOG")) fprintf(stderr, "pcled: prefmes box x %d-%d y %d-%d (w %d)\n", boxes[i].x0, boxes[i].x1, boxes[i].y0, boxes[i].y1, w);
        }
    if (prefmes_w != w) prefmes_cx = -1;
    if (opt(PCLED_BOARD) && s.ovltimer >= 0 && !s.hor) pc_DrawTextOverlay(&s, ox, oy);   /* (not on the penalty screen's horizontal rink: the cartridge's own board is up there, Abdul) */
    else if (opt(PCLED_POPUP) && s.bannermsg != -1) {
        /* in the cartridge's place for its text (penalty94.asm prefmes): on the vertical rink framed under the referee's window
         * (RefsMap at plane A's 2, 2: str_prefmes_2 at column 5, row 10, the frame 3 rows), on the horizontal rink its line at
         * row 11, centred on column 17 (str_prefmes_3). The banner's text on the text's row 11; its middle where the cartridge's
         * frame was last seen, else the middle of the referee's window */
        int cx = s.hor ? ox + 17 * 8 : prefmes_cx >= 0 ? prefmes_cx : PREFMES_CX;
        pc_DrawCallBanner(s.bannermsg, cx, 11 * 8 - 1);
    }
}
