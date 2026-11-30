/* NHL 95 PC's skater sprites in place of the cartridge's (the Game page's "PC sprites").
 *
 * The PC game keeps its sprites in banks of 50 frames (000_049.PPV ... 1100_1149.PPV, SHPI banks of SPIT
 * images: a 16 byte header with the size and the hotspot, then PackBits-like runs of 8-bit pixels). Its frame
 * numbers are the cartridge's less one up to the Genesis' goalie ready frames, then less nine (frames95.asm /
 * frames94.asm: the same groups of frames in the same order, the cartridge's 24 goalie ready frames against
 * the PC's 16). The skaters' and goalies' pixels are colour numbers that the team's record in HOMEPALS.BIN /
 * AWAYPALS.BIN turns into the team's colours (64 colours placed at 0x80 in RINKPAL's palette, then a remap of
 * all 256 numbers). Where the PC has no such frame the cartridge's sprite stays.
 *
 * The files are the player's own (beside the program, or on NHL 95 PC's disc image), never shipped. The game
 * is not touched but for the sprite table (the hook skips a replaced sprite): its state is the same with the
 * option on or off. */
#include <SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <sys/stat.h>
#include "game.h"
#include "view.h"
#include <math.h>
#include "rosters.h"
#include "native.h"
#include "pcspr.h"
#include "pcpalfix.h"
#include "whiteice.h"
#include "benchfloor.h"
#include "fight93.h"
#include "anim_gen.h"
#include "pcsong.h"
#include "rules.h"
#include "cardcolor_xfer.h"
#include "overbar/cdimage.h"
#include "pcled.h"
#include "genposes.h"
#include "classicjersey.h"

#define NFRAMES 1150
#define NTEAMS 28

typedef struct { int w, h, xo, yo; uint8_t *px; } spr;

#define NSHOW 24                            /* (14 objects and the 6 men in the boxes) */
typedef struct { int16_t pc, x, y, flip, away, sc, first, count; uint8_t sig[8]; const genpic *gp; const spr *ps; } shown;   /* (gp: the cartridge's style, genposes.c; ps: a Genesis-only frame in the PC's colours, its picture) */   /* a sprite the PC draws: its sprite table entries and what they held */

static struct {
    SDL_atomic_t on, found, searched;
    spr f[NFRAMES];
    uint8_t pal[256][3];                    /* RINKPAL, 8 bits */
    uint8_t team[2][NTEAMS][448];           /* HOMEPALS, AWAYPALS */
    int have_team[2];
    SDL_SpinLock lock;
    shown show[NSHOW];                       /* what the game wrote */
    struct { int n; shown l[NSHOW]; int pres[3]; } ring[4];  /* the last frames the game wrote (newest first): the picture draws the one its sprite table is */
    int nshow;
    int pushed, box;                         /* (SPR_END put this frame's in ring[0]; SPR_BOX's man waits for his SPR_MARK) */
    int pres[3];                            /* the Stanley Cup's presenter (RULE_CUP, mods/cup.c): his PC picture (-1 none), x, y */
} P;

/* NHL 95 PC's poses in the cartridge's style (the Game page's "PC poses (Genesis sprites)", genposes.c): with the cartridge's sprites,
 * where the PC game shows a pose the cartridge has no art for, Abdul's redraw of the PC's frame in its place */
static int gen_ref_num(int fr);
static int gen_mode(void) { return genposes_have() && !(SDL_AtomicGet(&P.on) && SDL_AtomicGet(&P.found)); }

/* the centre ice logos of NHL 95 PC (<ABBR>.MAP / .TIL on the disc and RINK.PAL: tiles of 8 x 8 pixels of 256 colours, colour 255 clear) */
#define NLOGOS 26
struct lset { int have; uint8_t pal[256][3]; struct { int w, h; uint8_t *idx; } t[NLOGOS]; };
static struct {
    SDL_atomic_t on;                         /* 0 the cartridge's, 1 NHL 95 PC's, 2 NHL 94 PC's (95's where 94 has none) */
    struct lset L[2];
    int crest;                               /* the first of the cartridge's 24 crest tiles in the VDP's memory (-1: not found yet) */
    int seen;
} LGO = { .crest = -1 };
static const char *const logo_name[NLOGOS] = { "ANH", "BOS", "BUF", "CGY", "CHI", "DET", "EDM", "FLO", "HFD", "LA", "MIN", "MTL", "NJ",
    "NYI", "NYR", "OTT", "PHI", "PIT", "QUE", "SJ", "STL", "TB", "TOR", "VAN", "WPG", "WSH" };
/* the cartridge's art number of a team (ANA BOS BUF CGY CHI DAL DET EDM FLA HFD LA MTL NJ NYI NYR OTT PHI PIT QUE SJ STL TB TOR VAN WSH WPG ASE ASW)
 * as the index of logo_name (-1: none, the All-Star teams) */
static const signed char logo_of_art[28] = { 0, 1, 2, 3, 4, 10, 5, 6, 7, 8, 9, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 25, 24, -1, -1 };

/* the referee: not in the cartridge's game, only in this picture (a visual one: nothing in the game knows of it), unless
 * RULE_REFEREE puts him in play (mods/referee.c): then, in play, he is drawn where the game has him */
static struct {
    SDL_atomic_t on, phys;                  /* phys: skaters bump him (ref_bump), the picture's alone */
    int init, x, y, vx, vy;                 /* the rink position and velocity in 1/256 pixels */
    int dir, t, wasfo, drop, fall;          /* fall: the frames into his fall (RULE_REFEREE), -1 standing; t: the frames into his picture */
    int anim;                               /* his picture: REF_GLIDE, REF_SKATE, REF_STOP, REF_TURNL / R, REF_SIGNAL (src/rules.h) */
    int armup;                              /* a delayed penalty with the clock running: the arm up pictures (SPAarmupglide ...) */
    int sig;                                /* REF_SIGNAL: the call (REF_SIG_ROUGH ...) */
    int sx, sy, valid;                      /* the sprite table position of the last frame */
} R;

static long file_len(const char *p) { struct stat st; return stat(p, &st) == 0 ? (long)st.st_size : -1; }
static uint8_t *slurp(const char *path, long *size)
{
    long n = file_len(path);
    FILE *f = n > 0 ? fopen(path, "rb") : NULL;
    if (!f) return NULL;
    uint8_t *b = malloc((size_t)n);
    if (b && fread(b, 1, (size_t)n, f) != (size_t)n) { free(b); b = NULL; }
    fclose(f);
    if (b) *size = n;
    return b;
}

static uint8_t *loose(const char *dir, const char *name, long *n)
{
    char path[1100], low[64];
    size_t k = 0;
    for (; name[k] && k < sizeof low - 1; k++) low[k] = (char)tolower((unsigned char)name[k]);
    low[k] = 0;
    const char *names[2] = { name, low };
    for (int i = 0; i < 2; i++) {
        snprintf(path, sizeof path, "%s%s%s", dir, dir[0] && dir[strlen(dir) - 1] != '/' && dir[strlen(dir) - 1] != '\\' ? "/" : "", names[i]);
        uint8_t *b = slurp(path, n);
        if (b) return b;
    }
    return NULL;
}

static uint32_t le32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static int s16(const uint8_t *p) { return (int16_t)(p[0] | p[1] << 8); }

/* one SPIT shape at b + o (n bytes in all) */
static int shape(const uint8_t *b, long n, long o, spr *out)
{
    if (o + 16 > n) return 0;
    int w = s16(b + o + 4), h = s16(b + o + 6);
    if (w <= 0 || h <= 0 || w > 512 || h > 512) return 0;
    long need = (long)w * h, got = 0, i = o + 16;
    uint8_t *px = malloc((size_t)need);
    if (!px) return 0;
    while (got < need && i < n) {
        int c = b[i++];
        if (c == 0) break;
        if (c >= 128) {
            int k = 256 - c;
            if (i + k > n) break;
            for (int j = 0; j < k && got < need; j++) px[got++] = b[i + j];
            i += k;
        } else {
            if (i >= n) break;
            for (int j = 0; j < c && got < need; j++) px[got++] = b[i];
            i++;
        }
    }
    if (got != need) { free(px); return 0; }
    out->w = w; out->h = h; out->xo = s16(b + o + 8); out->yo = s16(b + o + 10); out->px = px;
    return 1;
}

static int bank(const uint8_t *b, long n)
{
    if (n < 12 || memcmp(b, "SHPI", 4)) return 0;
    int count = (int)le32(b + 8), got = 0;
    for (int i = 0; i < count && 16 + 8 * i + 8 <= n; i++) {
        int num = atoi((const char[]){ (char)b[16 + 8 * i], (char)b[17 + 8 * i], (char)b[18 + 8 * i], (char)b[19 + 8 * i], 0 });
        uint32_t off = le32(b + 20 + 8 * i);
        if (b[16 + 8 * i] == '!' || num < 0 || num >= NFRAMES) continue;
        if (shape(b, n, off, &P.f[num])) got++;
    }
    return got;
}

/* The cartridge's frames NHL 95 PC never had, in the PC's colours (Abdul's, EA-NHL-Tools NHL-exclusive-sprites-PC-colors/ppv_banks):
 * X94G.PPV, NHL 94 Genesis's own frames (its goalie's highlight saves and stick and slam saves, its injury fall ...), tagged by the
 * cartridge's frame number; X93G.PPV, NHL 93's fight frames (353-376), tagged by the same numbers the fights here draw them by.
 * With the PC's sprites, a frame the PC has none of is drawn from these where they have it (the cartridge's sprite otherwise). */
static spr X94[1024], X93[400];
static int have_x;
static int xbank(const char *path, spr *to, int lo, int hi)
{
    long n = 0;
    uint8_t *b = slurp(path, &n);
    int got = 0;
    if (b && n > 16 && !memcmp(b, "SHPI", 4)) {
        int count = (int)le32(b + 8);
        for (int i = 0; i < count && 16 + 8 * i + 8 <= n; i++) {
            int num = atoi((const char[]){ (char)b[16 + 8 * i], (char)b[17 + 8 * i], (char)b[18 + 8 * i], (char)b[19 + 8 * i], 0 });
            if (num >= lo && num <= hi && !to[num].px && shape(b, n, le32(b + 20 + 8 * i), &to[num])) got++;
        }
    }
    free(b);
    return got;
}
/* The last gaps (mods/pc-sprite-gaps, README.md there): XGAP.PPV, the cartridge frames whose PC frame of that number is another pose
 * (the goalie's ready stance 539-562, his saves and stick slams 658-709, the wall jump 381-383, the board and bench hits 746-802),
 * tagged by the cartridge's frame number; XBOX.PPV, the penalty box men, tagged by their crowd frame (26-28: 1Ah-1Ch, the side view of
 * the box; 57-59: 39h-3Bh, the penalty screen's, facing the camera). Looked for beside X94G.PPV, in EA-NHL-Tools' pc_sprite_gaps, and
 * in this repository's mods/pc-sprite-gaps from the program's folder or the working one; none found, nothing changes. */
static spr XG[1024], XB[0x40];
static int have_gap, have_xbox;
static int gap_bank(const char *base, const char *file, spr *to, int lo, int hi)
{
    char path[900];
    const char *d = genposes_dir();
    const char *const at[] = { "%s/../ppv_banks/%s", "%s/../pc_sprite_gaps/%s" };
    for (int k = 0; d && k < 2; k++) {
        snprintf(path, sizeof path, at[k], d, file);
        int n = xbank(path, to, lo, hi);
        if (n) return n;
    }
    const char *const rel[] = { "%s/../mods/pc-sprite-gaps/%s", "%s/mods/pc-sprite-gaps/%s", "%s/../../mods/pc-sprite-gaps/%s" };
    const char *const bases[] = { base ? base : ".", "." };
    for (int b = 0; b < 2; b++)
        for (int k = 0; k < 3; k++) {
            snprintf(path, sizeof path, rel[k], bases[b], file);
            int n = xbank(path, to, lo, hi);
            if (n) return n;
        }
    return 0;
}
static void load_gaps(const char *base)
{
    int a = gap_bank(base, "XGAP.PPV", XG, 1, 1023), b = gap_bank(base, "XBOX.PPV", XB, 0x1A, 0x3B);
    have_gap = a > 0;
    have_xbox = XB[0x1A].px && XB[0x1B].px && XB[0x1C].px && XB[0x39].px && XB[0x3A].px && XB[0x3B].px;
    if (a + b) fprintf(stderr, "PC sprites: %d of the cartridge's last frames and %d penalty box men drawn for the PC's style (pc-sprite-gaps)\n", a, b);
}
/* the XGAP picture for cartridge frame fr (*mirror: drawn mirrored), NULL none. The drawings it reuses: 757 and 789 are 773, 745 is
 * 777, 753 is 785, 788 is 756; 786 and 787 are 754 and 755 mirrored, 816 is 802 mirrored */
static const spr *gap_pic(int fr, int *mirror)
{
    *mirror = 0;
    if (!have_gap || fr < 1 || fr >= 1024) return NULL;
    switch (fr) {
    case 757: case 789: fr = 773; break;
    case 745: fr = 777; break;
    case 753: fr = 785; break;
    case 788: fr = 756; break;
    case 786: fr = 754; *mirror = 1; break;
    case 787: fr = 755; *mirror = 1; break;
    case 816: fr = 802; *mirror = 1; break;
    }
    return XG[fr].px ? &XG[fr] : NULL;
}

static void load_x(void)
{
    const char *d = genposes_dir();
    if (!d) return;
    char path[900];
    snprintf(path, sizeof path, "%.700s/../ppv_banks/X94G.PPV", d);
    int a = xbank(path, X94, 1, 1023);
    snprintf(path, sizeof path, "%.700s/../ppv_banks/X93G.PPV", d);
    int c = xbank(path, X93, SPFgloves, SPFPen - 1);
    have_x = a + c > 0;
    if (have_x) fprintf(stderr, "PC sprites: %d of NHL 94 Genesis's and %d of NHL 93's own frames in the PC's colours\n", a, c);
}

/* NHL 95 PC's flags of the anthems (UFLAG.PPV, CFLAG.PPV: four pictures each, waving) */
static spr FLG[2][4];
static int have_flag, nflag[2];
static void load_flags(const char *dir, ob_cd *cd)
{
    static const char *const nm[2] = { "UFLAG.PPV", "CFLAG.PPV" };
    int got = 0;
    nflag[0] = nflag[1] = 0;
    for (int k = 0; k < 2; k++) {
        long n = 0;
        uint8_t *b = NULL;
        if (cd) n = ob_cd_read_file(cd, nm[k], &b); else b = loose(dir, nm[k], &n);
        if (b && n > 16 && !memcmp(b, "SHPI", 4)) {
            int count = (int)le32(b + 8);
            for (int i = 0; i < count && i < 4 && 16 + 8 * i + 8 <= n; i++)
                if (shape(b, n, le32(b + 20 + 8 * i), &FLG[k][nflag[k]])) { nflag[k]++; got++; }
        }
        free(b);
    }
    have_flag = nflag[0] > 0 && nflag[1] > 0;
    if (getenv("PCSPR_LOG")) fprintf(stderr, "pcspr: flags %d of 8\n", got);
}

/* NHL 95 PC's bench objects (bench_draw, below) */
static spr BOB[2];                                           /* F000_149.PPV's 103 (a man drinking: the green bottle) and 104 (squirting) */
static int have_bob;
static void load_bench(const char *dir, ob_cd *cd)
{
    long n = 0;
    uint8_t *b = NULL;
    if (cd) n = ob_cd_read_file(cd, "F000_149.PPV", &b); else b = loose(dir, "F000_149.PPV", &n);
    if (b && n > 16 && !memcmp(b, "SHPI", 4)) {
        int count = (int)le32(b + 8);
        for (int i = 0; i < count && 16 + 8 * i + 8 <= n; i++) {
            int num = atoi((const char[]){ (char)b[16 + 8 * i], (char)b[17 + 8 * i], (char)b[18 + 8 * i], (char)b[19 + 8 * i], 0 });
            if ((num == 103 || num == 104) && !BOB[num - 103].px) shape(b, n, le32(b + 20 + 8 * i), &BOB[num - 103]);
        }
    }
    free(b);
    have_bob = BOB[0].px && BOB[1].px;
    if (getenv("PCSPR_LOG")) fprintf(stderr, "pcspr: bench objects %d\n", have_bob);
}

static const char *bank_name(int k, char *buf)
{
    if (k < 20) snprintf(buf, 16, "%03d_%03d.PPV", k * 50, k * 50 + 49);
    else snprintf(buf, 16, "%04d%04d.PPV", k * 50, k * 50 + 49);
    return buf;
}

static int palette(const uint8_t *file, long n)
{
    long rn = 0;
    uint8_t *b = cc_refpack(file, n, &rn);
    int ok = 0;
    if (b && rn > 12 && !memcmp(b, "SHPI", 4)) {
        int count = (int)le32(b + 8);
        for (int i = 0; i < count; i++) {
            if (memcmp(b + 16 + 8 * i, "!pal", 4)) continue;
            long o = le32(b + 20 + 8 * i);
            if (o + 16 + 768 > rn) break;
            for (int c = 0; c < 256; c++)
                for (int k = 0; k < 3; k++) { int v = b[o + 16 + c * 3 + k] & 63; P.pal[c][k] = (uint8_t)(v << 2 | v >> 4); }
            ok = 1;
        }
    }
    free(b);
    return ok;
}


/* NHL 94 PC's EA Huffman + run-length packing (30FB / 31FB / 32FB; QPP94-To-PNG's unhuff): the palette bank is packed this way */
struct bits { const uint8_t *d; long n, p; uint32_t buf; int cnt; };
static uint32_t bget(struct bits *b, int n)
{
    if (n > 16) { uint32_t hi = bget(b, n - 16); return hi * 0x10000u + bget(b, 16); }
    uint32_t v = n ? b->buf >> (32 - n) : 0;
    b->buf = n == 32 ? 0 : b->buf << n;
    b->cnt -= n;
    while (b->cnt < 16) {
        uint32_t c = b->p < b->n ? b->d[b->p] : 0;
        b->p++;
        b->buf |= c << (24 - b->cnt);
        b->cnt += 8;
    }
    return v;
}
static int bvnum(struct bits *b)
{
    int v = 2, n = 1;
    do { v *= 2; n++; } while (bget(b, 1) == 0 && n < 30);
    return (int)bget(b, n) + v - 4;
}
static uint8_t *unhuff94(const uint8_t *d, long dn, long *out_n)
{
    if (dn < 8 || d[1] != 0xFB || d[0] < 0x30 || d[0] > 0x32) return NULL;
    struct bits b = { d, dn, 2 + (d[0] == 0x31 ? 3 : 0), 0, 0 };
    bget(&b, 0);
    long size = (long)bget(&b, 24);
    unsigned clue = bget(&b, 8);
    if (size <= 0 || size > 1L << 24) return NULL;
    int base[40] = { 0 }, maxlen;
    uint32_t lim[40] = { 0 };
    int num = 0, len = 1;
    uint32_t code = 0;
    for (;;) {
        if (len >= 17) return NULL;
        code = (code << 1) & 0xFFFF;
        base[len] = (int)code - num;
        int n = bvnum(&b);
        num += n; code += (uint32_t)n;
        uint32_t limit = n ? (code << (16 - len)) & 0xFFFF : 0;
        lim[len] = limit;
        len++;
        if (n != 0 && limit == 0) break;
    }
    maxlen = len - 1;
    if (num > 256) return NULL;
    uint8_t used[256] = { 0 }, sym[256];
    int cur = -1;
    for (int i = 0; i < num; i++) {
        int skip = bvnum(&b) + 1;
        if (skip > 100000) return NULL;
        while (skip) { cur = (cur + 1) & 0xFF; if (!used[cur]) skip--; }
        used[cur] = 1; sym[i] = (uint8_t)cur;
    }
    uint8_t *out = calloc(1, (size_t)size);
    if (!out) return NULL;
    long o = 0;
    for (;;) {
        uint32_t pk = b.buf >> 16;
        int l = 1;
        while (lim[l] <= pk && l < maxlen) l++;
        int si = (int)((bget(&b, l) - (uint32_t)base[l]) & 0xFFFF);
        if (si >= num) break;
        unsigned sy = sym[si];
        if (sy != clue) { if (o < size) out[o] = (uint8_t)sy; o++; continue; }
        int n = bvnum(&b);
        if (n) { uint8_t pv = o > 0 && o <= size ? out[o - 1] : 0; for (int i = 0; i < n; i++) { if (o < size) out[o] = pv; o++; } continue; }
        if (bget(&b, 1) == 0) { uint8_t v = (uint8_t)bget(&b, 8); if (o < size) out[o] = v; o++; continue; }
        break;
    }
    if (d[0] == 0x32) { uint8_t acc = 0; for (long i = 0; i < size; i++) { acc = (uint8_t)(acc + out[i]); out[i] = acc; } }
    *out_n = size;
    return out;
}

#define ICE(c) (kind ? ((c) == 106 || (c) == 107 || (c) == 105 || (c) == 104 || (c) == 23 || (c) == 91 || (c) == 90) : ((c) == 102 || (c) == 103))   /* (95: the ice's two whites; its 96 is the centre line's red and 23 / 91 the blue centre dot, which stay) */
static void load_logo_set(struct lset *S, const char *dir, ob_cd *cd, int kind)
{
    long pn = 0;
        uint8_t *pb = NULL;
        if (kind == 0) { if (cd) pn = ob_cd_read_file(cd, "RINK.PAL", &pb); else pb = loose(dir, "RINK.PAL", &pn); }
        else {                                                       /* (NHL 94 PC: RINKPAL.QPP, a SHPI with a !pal of 6 bit colours) */
            uint8_t *qb = NULL;
            long qn = 0;
            if (cd) qn = ob_cd_read_file(cd, "RINKPAL.QPP", &qb); else qb = loose(dir, "RINKPAL.QPP", &qn);
            long rn = 0;
            uint8_t *rb = qb && qn > 0 ? unhuff94(qb, qn, &rn) : NULL;
            if (rb && rn > 6) {                                       /* (the bank: u32 size, u16 count, 4 byte names, u32 offsets from 6 + 8 count) */
                int cnt = rb[4] | rb[5] << 8;
                for (int i = 0; i < cnt && 6 + 8 * cnt <= rn; i++)
                    if (!memcmp(rb + 6 + 4 * i, "!pal", 4)) {
                        long o = 6 + 8 * cnt + (long)le32(rb + 6 + 4 * cnt + 4 * i);
                        if (o + 16 + 768 <= rn) {
                            pb = malloc(512);
                            if (pb) for (int c = 0; c < 256; c++) {
                                int r6 = rb[o + 16 + c * 3] & 63, g6 = rb[o + 16 + c * 3 + 1] & 63, b6 = rb[o + 16 + c * 3 + 2] & 63;
                                int v = (r6 >> 1) | (g6 >> 1) << 5 | (b6 >> 1) << 10;
                                pb[c * 2] = (uint8_t)v; pb[c * 2 + 1] = (uint8_t)(v >> 8);
                            }
                            pn = 512;
                        }
                        break;
                    }
            }
            if (getenv("PCSPR_LOG") && cd == NULL) fprintf(stderr, "94 pal: file %ld unpacked %ld magic %.4s\n", qn, rn, rb ? (char *)rb : "-");
            free(rb); free(qb);
        }
        int got = 0;
        if (pb && pn >= 512) {
            for (int c = 0; c < 256; c++) {
                int v = pb[c * 2] | pb[c * 2 + 1] << 8;
                S->pal[c][0] = (uint8_t)((v & 31) * 255 / 31); S->pal[c][1] = (uint8_t)((v >> 5 & 31) * 255 / 31); S->pal[c][2] = (uint8_t)((v >> 10 & 31) * 255 / 31);
            }
            for (int k = 0; k < NLOGOS; k++) {
                char fm[16], ft[16];
                snprintf(fm, sizeof fm, "%s.MAP", logo_name[k]);
                snprintf(ft, sizeof ft, "%s.TIL", logo_name[k]);
                long mn = 0, tln = 0;
                uint8_t *mb = NULL, *tb = NULL;
                if (cd) { mn = ob_cd_read_file(cd, fm, &mb); tln = ob_cd_read_file(cd, ft, &tb); } else { mb = loose(dir, fm, &mn); tb = loose(dir, ft, &tln); }
                if (mb && tb && mn >= 6) {
                    int lw = mb[0] | mb[1] << 8, lh = mb[2] | mb[3] << 8;
                    if (lw > 0 && lh > 0 && lw <= 12 && lh <= 12 && mn >= 6 + 2 * lw * lh) {
                        uint8_t *ix = malloc((size_t)(lw * 8 * lh * 8));
                        if (ix) {
                            for (int ty = 0; ty < lh; ty++)
                                for (int tx = 0; tx < lw; tx++) {
                                    int wd = mb[6 + 2 * (ty * lw + tx)] | mb[7 + 2 * (ty * lw + tx)] << 8;
                                    int ti = kind ? wd & 0x7FF : wd & 0x3FF, hfl = wd & (kind ? 0x0800 : 0x2000), vfl = wd & (kind ? 0x1000 : 0x4000);
                                    for (int y = 0; y < 8; y++)
                                        for (int x = 0; x < 8; x++) {
                                            int sx = hfl ? 7 - x : x, sy = vfl ? 7 - y : y;
                                            long at = (long)ti * (kind ? 16 : 64) + (kind ? (sx & 3) * (tln / 4) + sy * 2 + (sx >> 2) : sy * 8 + sx);   /* (94: the whole file is four Mode X planes, a tile 16 bytes of each) */
                                            ix[(ty * 8 + y) * lw * 8 + tx * 8 + x] = at < tln ? tb[at] : 255;
                                        }
                                }
                            {                                          /* (the ice, its lines and the centre line the tiles bake in round the crest: clear, found from the edge in) */
                                int fw = lw * 8, fh = lh * 8, *q = malloc(sizeof(int) * (size_t)(fw * fh));
                                int qn = 0;
                                if (q) {
                                    qn = 0;
                                    for (int y = 0; y < fh; y++)
                                        for (int x = 0; x < fw; x++)
                                            if ((x == 0 || y == 0 || x == fw - 1 || y == fh - 1)) { int c = ix[y * fw + x]; if (ICE(c)) { q[qn++] = y * fw + x; ix[y * fw + x] = 254; } }
                                    for (int i = 0; i < qn; i++) {
                                        int x = q[i] % fw, y = q[i] / fw;
                                        static const int d[4][2] = { { 1, 0 }, { -1, 0 }, { 0, 1 }, { 0, -1 } };
                                        for (int j = 0; j < 4; j++) {
                                            int nx2 = x + d[j][0], ny2 = y + d[j][1];
                                            if (nx2 < 0 || ny2 < 0 || nx2 >= fw || ny2 >= fh) continue;
                                            int c = ix[ny2 * fw + nx2];
                                            if (ICE(c)) { ix[ny2 * fw + nx2] = 254; q[qn++] = ny2 * fw + nx2; }
                                        }
                                    }
                                    free(q);
                                    for (int i = 0; i < fw * fh; i++) if (ix[i] == 254) ix[i] = 255;
                                }
                            }
                            S->t[k].w = lw * 8; S->t[k].h = lh * 8; S->t[k].idx = ix;
                            got++;
                        }
                    }
                }
                free(mb); free(tb);
            }
        }
        free(pb);
        S->have = got >= 20;
        if (getenv("PCSPR_LOG")) fprintf(stderr, "pcspr: %d centre ice logos (%s)\n", got, kind ? "NHL 94 PC" : "NHL 95 PC");
    }

static int load(const char *dir, ob_cd *cd)
{
    char nm[16];
    long n;
    uint8_t *b;
    int banks = 0, pal = 0;
    for (int k = 0; k < 23; k++) {
        bank_name(k, nm);
        n = 0;
        b = NULL;
        if (cd) n = ob_cd_read_file(cd, nm, &b);
        else b = loose(dir, nm, &n);
        int gb = b && n > 0 ? bank(b, n) : -1;
        if (getenv("PCSPR_LOG") && cd) fprintf(stderr, "pcspr: %s n=%ld got %d\n", nm, n, gb);
        if (gb > 0) banks++;
        free(b);
    }
    n = 0; b = NULL;
    if (cd) n = ob_cd_read_file(cd, "RINKPAL.QFS", &b); else b = loose(dir, "RINKPAL.QFS", &n);
    if (b && n > 0) pal = palette(b, n);
    free(b);
    static const char *const tn[2] = { "HOMEPALS.BIN", "AWAYPALS.BIN" };
    for (int s = 0; s < 2; s++) {
        n = 0; b = NULL;
        if (cd) n = ob_cd_read_file(cd, tn[s], &b); else b = loose(dir, tn[s], &n);
        if (b && n >= NTEAMS * 448) { memcpy(P.team[s], b, NTEAMS * 448); pcpal_fix(s, &P.team[s][0][0], NTEAMS); P.have_team[s] = 1; }   /* (Abdul's fixes over the disc's) */
        free(b);
    }
    if (getenv("PCSPR_SHEET") && pal && P.have_team[0]) {          /* (a contact sheet of the frames FIRST..FIRST+99, for reading the art) */
        int first = atoi(getenv("PCSPR_SHEET")), cw = 64, ch = 80;
        static uint8_t im[10 * 64 * 10 * 80 * 3];
        const uint8_t *rec = P.team[0][9];
        for (int i = 0; i < 100; i++) {
            const spr *f = first + i < NFRAMES ? &P.f[first + i] : NULL;
            if (!f || !f->px) continue;
            for (int y = 0; y < f->h && y < ch - 2; y++)
                for (int x = 0; x < f->w && x < cw - 2; x++) {
                    int v = f->px[y * f->w + x];
                    if (v == 255) continue;
                    int r = v < 0x80 ? rec[192 + v] : rec[320 + v - 0x80];
                    uint8_t *d = im + (((i / 10) * ch + y + 1) * 10 * cw + (i % 10) * cw + x + 1) * 3;
                    d[0] = P.pal[r][0]; d[1] = P.pal[r][1]; d[2] = P.pal[r][2];
                }
        }
        FILE *o = fopen("/tmp/pcsheet.ppm", "wb");
        if (o) { fprintf(o, "P6\n%d %d\n255\n", 10 * cw, 10 * ch); fwrite(im, 1, sizeof im, o); fclose(o); }
    }

    if (!have_flag) load_flags(dir, cd);
    if (!have_bob) load_bench(dir, cd);
    if (!LGO.L[0].have) load_logo_set(&LGO.L[0], dir, cd, 0);                           /* (the centre ice logos: optional) */
    if (getenv("PCSPR_LOG")) fprintf(stderr, "pcspr: banks %d pal %d team %d %d\n", banks, pal, P.have_team[0], P.have_team[1]);
    return banks >= 20 && pal && P.have_team[0] && P.have_team[1];
}

static int finder(void *arg)
{
    char *base = arg;
    if (!genposes_load(base)) genposes_load(".");               /* (NHL 95 PC's poses in the cartridge's style: Abdul's backport, genposes.c) */
    load_x();                                                    /* (and the cartridge's own in the PC's colours) */
    load_gaps(base);                                             /* (and the last gaps: mods/pc-sprite-gaps) */
    int ok = load(base, NULL) || load(".", NULL);
    if (!ok) {
        static const char *const need[1] = { "000_049.PPV" };
        ob_cd *cd = ob_cd_find(base, need, 1, NULL, 0);
        if (!cd) cd = ob_cd_find(".", need, 1, NULL, 0);
        if (cd) {
            ok = load(NULL, cd);
            if (ok) fprintf(stderr, "PC sprites: NHL 95 PC sprites from %s\n", ob_cd_path(cd));
            ob_cd_close(cd);
        }
    }
    if (ok) {                                                    /* NHL 94 PC's logos: its folder beside the program, or NHL94PC_DIR */
        const char *e = getenv("NHL94PC_DIR");
        char cand[5][600];
        int nc = 0;
        if (e) snprintf(cand[nc++], 600, "%s", e);
        static const char *const sub[4] = { "NHL94PC", "nhl94pc", "NHL94.PC", "." };
        for (int i = 0; i < 4; i++) snprintf(cand[nc++], 600, "%s/%s", base, sub[i]);
        for (int i = 0; i < nc && !LGO.L[1].have; i++) load_logo_set(&LGO.L[1], cand[i], NULL, 1);
        if (LGO.L[1].have) fprintf(stderr, "PC sprites: NHL 94 PC centre logos found\n");
    }
    if (!ok) fprintf(stderr, "PC sprites: no NHL 95 PC sprite files found beside the program\n");
    SDL_MemoryBarrierRelease();
    SDL_AtomicSet(&P.found, ok);
    SDL_AtomicSet(&P.searched, 1);
    SDL_free(arg);
    return 0;
}

/* the PC's palette record of each of the cartridge's teams (the art's order: ANA BOS BUF ... WSH WPG ASE ASW). The records are in the
 * PC's own team order (95 PC's awards table): BOS BUF CGY CHI DET EDM HFD LA DAL MTL NJ NYI NYR OTT PHI PIT QUE STL SJ TB TOR VAN
 * WSH WPG ANH FLA, then the All-Stars West and East */
static const uint8_t pc_team[NTEAMS] = {
    24, 0, 1, 2, 3, 8, 4, 5, 25, 6, 7, 9, 10, 11, 12, 13, 14, 15, 16, 18, 17, 19, 20, 21, 22, 23, 27, 26,
};

/* side's team's record (0 the home team, 1 the visitors) and its colours in pal (P.pal with the team's 64 at 0x80). A roster set's
 * jersey (pcjerseys.csv: the one the team wears, alternates too) recolours its art team's record: the uniform's colour numbers
 * (0x90 ... 0xFF) get the set's colours, in slots of their own (one for each colour), the rest as the record has them. */
static const uint8_t *jersey_colours_pc(int tm, int which, int side, int slot, uint8_t pal[256][3]);
static const uint8_t *team_colours(int side, uint8_t pal[256][3])
{
    int tm = team_struct(side)->tmteam;
    return jersey_colours_pc(tm, native_jersey_worn(tm, side), side, side & 1, pal);
}
/* team tm's jersey which (0 home, 1 away, 2 + k alternate k) on side (the record the art team's colours come from without one);
 * slot: which of three records of our own it may make (0, 1 the two sides in play, 2 the select-sides screen's) */
static const uint8_t *jersey_colours_pc(int tm, int which, int side, int slot, uint8_t pal[256][3])
{
    int art = (int)rosters_art((uint16_t)tm);
    if (art < 0 || art >= NTEAMS) art = 0;
    const uint8_t *rec = P.team[side & 1][pc_team[art]];
    uint8_t rgb[112][3];
    int rs = rosters_pc_jersey((uint16_t)tm, which, rgb);
    int cj = rs < 0 && classicjersey_pc_has(tm, which);     /* (a classic set's jersey Abdul has edited: its own record, edited) */
    if (cj) rs = which;
    if (rs >= 0) rec = P.team[rs][pc_team[art]];
    memcpy(pal, P.pal, 256 * 3);
    for (int c = 0; c < 64; c++)
        for (int k = 0; k < 3; k++) { int v = rec[c * 3 + k] & 63; pal[0x80 + c][k] = (uint8_t)(v << 2 | v >> 4); }
    if (cj) {
        for (int v = 0x90; v < 256; v++) memcpy(rgb[v - 0x90], rec[192 + v] >= 0x80 ? pal[rec[192 + v]] : pal[0], 3);
        classicjersey_pc(tm, which, rgb);
    }
    if (rs < 0) return rec;
    static uint8_t mine[3][448];
    uint8_t *m = mine[slot], used[64] = { 0 };
    memcpy(m, rec, 448);
    for (int v = 0; v < 0x90; v++) if (rec[192 + v] >= 0x80) used[rec[192 + v] - 0x80] = 1;   /* (the record's own, kept) */
    for (int v = 0x90; v < 256; v++) {
        if (rec[192 + v] < 0x80) continue;
        const uint8_t *c = rgb[v - 0x90];
        int j = -1, best = 1 << 30;
        for (int i = 0; i < 64 && j < 0; i++)
            if (used[i] == 2 && !memcmp(pal[0x80 + i], c, 3)) j = i;
        for (int i = 0; i < 64 && j < 0; i++)
            if (!used[i]) { j = i; used[i] = 2; memcpy(pal[0x80 + i], c, 3); }
        if (j < 0)                                                  /* (no slot free: the nearest colour) */
            for (int i = 0; i < 64; i++) {
                int d = 0;
                for (int k = 0; k < 3; k++) d += (pal[0x80 + i][k] - c[k]) * (pal[0x80 + i][k] - c[k]);
                if (d < best) { best = d; j = i; }
            }
        m[192 + v] = (uint8_t)(0x80 + j);
    }
    return m;
}

/* A sequence of NHL 95 PC's frames.asm: frame / time pairs, the last time negative. updateanim (5CAEF) takes 1 off SPAcnt a game
 * frame (60 a second) and moves on once it is below 0, so a pair shows for its time + 1 ticks; SetSPA leaves SPAcnt at -1, which
 * updateanim's first pass loads with the first time, so the first pair has one tick more. seq_len is the whole sequence's ticks,
 * seq_at the frame dt ticks in (its last frame after the end). */
static int seq_len(const int16_t *s)
{
    int n = 1;
    for (;; s += 2) { n += abs(s[1]) + 1; if (s[1] < 0) return n; }
}
static int seq_at(const int16_t *s, int dt)
{
    dt -= 1;
    for (;; s += 2) { dt -= abs(s[1]) + 1; if (dt < 0 || s[1] < 0) return s[0]; }
}

/* The anthem's idle animations. NHL 95 PC's assintrostand (4842A, a skater on his line) and assintroline (484DA, the referee at the
 * end of his) do, each game frame while no animation is on (pflags2 bit 1 clear: updateanim clears it at the end of one), 1 in 80
 * (randomd0(50h) == 0): SetSPA and set the bit. assintrostand takes introstandanims_m2[randomd0(9) % 5]: SPAanthem3, SPAanthem4,
 * SPAanthem2, SPAanthem5, SPAanthem1, so the first four 2 times in 9 and anthem1 1 in 9 (the table's dw 023Ah puts each SPA in the
 * high word of the dword it loads); assintroline SPArefanthem1 or SPArefanthem2, 1 in 2. Both stand in their first frame (369, 649)
 * otherwise. Here only the picture: the draw is a hash of who and when (each frame of the anthem's song, hold_anthem_time), so no game
 * state is touched and every machine shows the same. IDL keeps where the last call got to (a time before it starts over from 0). */
static const int16_t SEQ_anthem1[] = { 369, 30, 370, 30, 371, 30, 370, 30, 369, -60 };
static const int16_t SEQ_anthem2[] = { 369, 30, 370, 30, 371, 30, 369, -60 };
static const int16_t SEQ_anthem3[] = { 369, 30, 370, 30, 371, 30, 370, 30, 371, 30, 369, -60 };
static const int16_t SEQ_anthem4[] = { 369, 30, 380, 45, 369, -60 };              /* (SPFPen+4: the PC's 380, a man standing face on) */
static const int16_t SEQ_anthem5[] = { 369, 30, 381, 45, 369, -60 };              /* (SPFPen+5) */
static const int16_t SEQ_refanthem1[] = { 649, 30, 705, 30, 706, 30, 707, 30, 706, 30, 707, 30, 705, 30, 649, -30 };
static const int16_t SEQ_refanthem2[] = { 649, 30, 690, 30, 705, 30, 649, -30 };
static const int16_t *const introstand[5] = { SEQ_anthem3, SEQ_anthem4, SEQ_anthem2, SEQ_anthem5, SEQ_anthem1 };   /* (introstandanims_m2) */
static unsigned idle_hash(int who, int t) { unsigned h = (unsigned)who * 2654435761u + (unsigned)t * 40503u + 12345u; h ^= h >> 13; h *= 1274126177u; return h ^ (h >> 16); }
static struct { int next, on, start; const int16_t *seq; } IDL[13];                 /* (next: the first frame not yet drawn for) */
static int idle_run(int k, int who, int t, int base)
{
    if (t < IDL[k].next - 1) IDL[k].next = 0, IDL[k].on = 0;
    for (int u = IDL[k].next; u <= t; u++) {
        if (IDL[k].on && u - IDL[k].start >= seq_len(IDL[k].seq)) IDL[k].on = 0;              /* (the animation is over: the bit clear) */
        if (IDL[k].on) continue;
        unsigned h = idle_hash(who, u);
        if (h % 80) continue;                                                                   /* (randomd0(50h)) */
        IDL[k].on = 1;
        IDL[k].start = u;
        IDL[k].seq = who == 99 ? ((h / 80) & 1 ? SEQ_refanthem1 : SEQ_refanthem2) : introstand[h / 80 % 9 % 5];   /* (randomd0(2) / randomd0(9) % 5) */
    }
    if (t >= IDL[k].next) IDL[k].next = t + 1;
    return IDL[k].on ? seq_at(IDL[k].seq, t - IDL[k].start) : base;
}
static int idle_skater(int who, int t) { return idle_run(who % 12, who, t, 369); }
static int idle_ref(int t) { return idle_run(12, 99, t, 649); }

/* A fade (between plays, the pause, to and from the penalty screen): cramfade steps each colour's components toward palfadenew, one
 * step of 2 a time, red, green and blue in turn. The PC's pictures, which are not in colour RAM, are dimmed the same way: toward black,
 * each component less by the steps taken so far (the most any colour has come down from the colours before the fade); from black, each
 * component at most as bright as the brightest the colours have come up to. Per component: fade_sub[k] / fade_cap[k], a level 34 (MDRT_RGB_GPGX). */
static int fade_on, fade_black, fade_sub[3], fade_cap[3] = { 255, 255, 255 };
static uint16_t fade_u[64];                                 /* (while fade_on) the colours the fade comes from (toward black) or goes to (from it) */
/* a game's picture (the pause screen too: its rink strip has the skaters). dfok is set by each frame of play (setvideo), so a fade the
 * game waits through (back from the pause screen, the penalty screen) has it clear: fade_rink, the fade of a game's colours (the last
 * steady colours were a game's) */
static int game_drawn(void) { return g.demoflag && ((g.disflags & HI(dfok)) || (g.sflags & HI(sfpz))); }
/* a frame the game took too long for (a goal's frame: the summary, the board) shows the last one again, dfok still clear: a game's
 * picture held, up to 3 frames, its colours unchanged (the overlays stayed; they went for one frame on a goal: Abdul 2026-11-30) */
static int lag_frames = -1;
int pclayers_held(void) { return lag_frames > 0; }
static int game_shown(void) { return game_drawn() || pclayers_held(); }
static int rink_seen, fade_rink;
static uint16_t game_pal[64];                               /* (rink_seen) the game's colours */
static uint32_t fade_level(uint32_t c)
{
    uint32_t o = 0xFF000000u;
    for (int k = 0; k < 3; k++) {
        int sh = 16 - 8 * k, v = (int)(c >> sh & 255) - fade_sub[k];
        if (v < 0) v = 0;
        if (v > fade_cap[k]) v = fade_cap[k];
        o |= (uint32_t)v << sh;
    }
    return o;
}
static uint32_t fadec(uint32_t c) { return fade_on ? fade_level(c) : c; }
uint32_t pclayers_faded(uint32_t c) { return fadec(c); }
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
    else if (lag_frames >= 0 && lag_frames < 3 && g.demoflag && !(g.sflags & HI(sfhor)) && !memcmp(vdp->s.cram, game_pal, sizeof game_pal)) lag_frames++;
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

/* The wall jump frames, SPFPen 377-383 (the PC's SPFPen 376-382, frames.asm). The cartridge's 377-380 (SPAwallright / SPAwallleft
 * in directions 1-7: the bench gates) are the PC's 376-379, the same four pictures (up, leaning, over, down). Its 381-383 (direction
 * 0, the penalty box in the side view, sfhor: facing away to jump, over the boards, sitting) are not: the PC's 380 and 381 are a man
 * standing face on (its anthem's SPAanthem4 / 5 use them too) and only its 382 is one sitting in the box. So 381 and 382 keep the
 * cartridge's sprite and 383 is the PC's 382.
 *
 * The fight frames, SPFgloves 353 to SPFfinjury+5 376 (NHL 93's fights: mods/fight.c), have no PC frames: NHL 95 PC has no fights and
 * gave those numbers (352-375) to other pictures (frames.asm: the face off stances 360-368, the anthem's standing 369-371, the goalie's
 * wall jump 372-375, the cup 357-358), so a fighter was drawn as a face off or anthem man. The hook takes a fighter's frame through
 * fight_frame_shown first (the cartridge frame he is drawn with: holding, hooking, falling), whose PC frame is the real one.
 *
 * The goalie's ready frames, SPFgready 539-562: the cartridge has three a direction (539 + 3d + k, SPAgready's twitches k 0, 1, 2), the
 * PC two (SPFgready 538 + 2d: its SPAgready, which goalieacc (5F8B2) sets at rest and assgoalie (4B774) in the crease without the puck,
 * plays 538 + 2d and 539 + 2d in turn). So k 1 is the PC's second and k 0 and 2 its first; the frames after them are 9 less. */
static int board_frame(int fr);
static int pc_frame(int fr)
{
    if (is_mod_frame((unsigned)fr)) return mod_frame_pc((uint16_t)fr);   /* (the PC's pictures of NHL 95's moves and goalie, mods/anims.c) */
    if (fr >= 738 && fr < 838) return board_frame(fr);   /* (the cartridge's board falls, bench falls and crosscheck stop, below) */
    if (fr < 1 || fr > 657) return -1;
    if (fr >= SPFgloves && fr < SPFPen) return -1;      /* (the fight frames: fight_frame_shown leaves only the gloves, 353) */
    if (fr == SPFPen + 4 || fr == SPFPen + 5) return -1; /* (the box's wall jump seen from the side, below) */
    if (fr < SPFgready) return fr - 1;
    if (fr < SPFSiren) return 538 + (fr - SPFgready) / 3 * 2 + ((fr - SPFgready) % 3 == 1);   /* (the goalie's ready frames) */
    return fr - 9;
}

int pcspr_pc_frame(int fr) { return pc_frame(fr); }

/* The board falls, the bench falls and the crosscheck stop: the cartridge's own 94 frames, 738-837 (frames94.asm SPAboardfront ...
 * SPAcrosscheck), which have no PC frames of those numbers. NHL 95 PC plays its own sequences for the same SPAs (frames.asm, PC frames
 * 876-973): FallDown (562DB) sets SPAboard* from FallList by the side of the rink and SPAbenchcheckr / l near the benches,
 * NetCollide (5601D) SPAboard* against the net, checkcheck (5382C) SPAcrosscheck on the checker after a board hit. While the
 * cartridge plays one of those SPAs, the picture is the PC sequence's frame at the same part of it: the ticks since the cartridge's
 * animation started, scaled from its length to the PC's. The direction is the one the cartridge's updateanim reads its frame list by
 * (facedir; 2 less in the side view; mirrored, 8 less), which the PC's updateanim takes the same way.
 *
 * The PC's sequence for each of the eight directions (its direction offsets resolved): most are B5, the hit, against the boards
 * (held 65), sliding off and down; F6 ones fall back onto the ice and get up (SPFfallback+k ..., SPFduck). The bench falls end over
 * the bench boards (879, 883 ... held 40): the PC's updateanim then puts him at x -A0h behind the bench, facing 2, and sets
 * SPAwallright. The cartridge keeps him on the ice, lying (SPFfallback+11 / +27, 80) and getting up (SPFduck+2 / +6). A bench fall
 * is RULE_BENCHFALL's (board_live): NHL 95 PC's plays the PC's list (mods/benchfall.c), the cartridge's keeps its own sprite. A
 * replay (frames only) shows the PC's fall over the cartridge's flip into the boards (its first nine pairs, to the 761 / 769 one),
 * then his own lying and getting up (pc_frame), but with the cartridge's bench fall the frames only it has stay its own. */
#define B5(a, b) { a, 10, b, 10, b + 1, 65, b + 2, 10, b + 3, -10 }
#define F6(a, b, k) { a, 10, b, 10, 272 + (k), 10, 273 + (k), 55, 274 + (k), 10, 336 + ((k) - 1) / 4, -10 }
static const int16_t board_seq[28][12] = {
    B5(904, 905), B5(914, 915), B5(949, 915), F6(950, 925, 17), B5(955, 940), B5(939, 940),               /* 0-5 */
    B5(944, 940), F6(947, 910, 9), B5(951, 930), B5(929, 930), B5(934, 935),                              /* 6-10 */
    F6(945, 905, 1), B5(948, 920), B5(919, 920), B5(924, 925), B5(954, 930),                              /* 11-15 */
    B5(946, 915), B5(909, 910), B5(952, 920), F6(953, 935, 25),                                           /* 16-19 */
    { 944, 10, 876, 10, 877, 10, 878, 10, 879, -40 }, { 947, 10, 968, 10, 969, 10, 970, -40 },            /* 20-23 SPAbenchcheckr */
    { 951, 10, 960, 10, 961, 10, 962, 10, 963, -40 }, { 955, 10, 956, 10, 957, 10, 958, 10, 959, -40 },
    { 946, 10, 880, 10, 881, 10, 882, 10, 883, -40 }, { 949, 10, 884, 10, 885, 10, 886, 10, 887, -40 },   /* 24-27 SPAbenchcheckl */
    { 952, 10, 964, 10, 965, 10, 966, 10, 967, -40 }, { 953, 10, 971, 10, 972, 10, 973, -40 },
};
#undef B5
#undef F6
static const uint16_t board_spa[7] = { SPAboardfront, SPAboardright, SPAboardback, SPAboardleft, SPAbenchcheckr, SPAbenchcheckl, SPAcrosscheck };
static const uint8_t board_dir[6][8] = {
    { 0, 1, 2, 3, 3, 3, 4, 5 },             /* SPAboardfront: .0 .1 .2 .3 .3 .3 .6 .7 */
    { 6, 7, 7, 7, 8, 9, 10, 5 },            /* SPAboardright: .0 .1 .1 .1 .4 .5 .6 .7 */
    { 11, 11, 12, 13, 14, 9, 15, 15 },      /* SPAboardback: .0 .0 .2 .3 .4 .5 .6 .6 */
    { 16, 1, 17, 13, 18, 19, 19, 19 },      /* SPAboardleft: .0 .1 .2 .3 .4 .5 .5 .5 */
    { 20, 20, 21, 21, 22, 22, 23, 23 },     /* SPAbenchcheckr: .0 .0 .2 .2 .4 .4 .6 .6 */
    { 24, 24, 25, 25, 26, 26, 27, 27 },     /* SPAbenchcheckl */
};
static int board_kind(uint16_t spa) { for (int i = 0; i < 7; i++) if (board_spa[i] == spa) return i; return -1; }
/* the PC sequence of kind k (board_spa) in direction d; SPAcrosscheck is 888 + 2d / 5, 889 + 2d / 10, 888 + 2d / -6 */
static const int16_t *board_pc(int k, int d, int16_t buf[6])
{
    if (k < 6) return board_seq[board_dir[k][d & 7]];
    buf[0] = buf[4] = (int16_t)(888 + 2 * (d & 7)); buf[1] = 5; buf[2] = (int16_t)(889 + 2 * (d & 7)); buf[3] = 10; buf[5] = -6;
    return buf;
}
/* a cartridge frame list (spa_table's, the direction's): pair i's frame and time, as updateanim reads them */
static int cart_fr(const uint8_t *l, int i) { return rd16(l + 4 * i); }
static int cart_t(const uint8_t *l, int i) { return (int16_t)rd16(l + 4 * i + 2); }
static const uint8_t *cart_list(uint16_t spa, int d) { const uint8_t *a0 = spa_table(spa); return a0 + (int16_t)rd16(a0 + (d & 7) * 2); }
/* the cartridge's pairs to show the PC's sequence over: all of them, but for a bench fall those before its lying on the ice */
static int cart_pairs(int k, const uint8_t *l)
{
    int n = 0;
    while (n < 32 && cart_t(l, n) >= 0) n++;
    n++;
    if (k == 4 || k == 5)
        for (int i = 0; i < n; i++) if (cart_fr(l, i) >= SPFfallback && cart_fr(l, i) < SPFduck + 8) return i;
    return n;
}
/* the ticks the cartridge's pairs 0 .. n-1 take (as seq_len), and those into them at pair i with SPAcnt c (counting down from the
 * pair's time; -1: just set) */
static int cart_len(const uint8_t *l, int n) { int len = 1; for (int j = 0; j < n; j++) len += abs(cart_t(l, j)) + 1; return len; }
static int cart_el(const uint8_t *l, int i, int c) { return cart_len(l, i) + (c < 0 ? 0 : abs(cart_t(l, i)) - c); }
/* the PC's frame at the same part of its sequence */
static int board_at(int k, int d, const uint8_t *l, int n, int i, int c)
{
    int16_t buf[6];
    const int16_t *s = board_pc(k, d, buf);
    return seq_at(s, (int)((long)cart_el(l, i, c) * seq_len(s) / cart_len(l, n)));
}
/* the frame a 738-837 frame stands for when the SPA is not there to time it (a replay keeps only the frames): the PC's frame at the
 * middle of the first pair that shows it. With the cartridge's bench fall (RULE_BENCHFALL 0) a frame only its bench falls have keeps
 * the cartridge's sprite (-1), as in play */
static int board_frame(int fr)
{
    static int16_t map[100];
    static uint8_t other[100];
    static int made;
    if (!made) {
        made = 1;
        for (int k = 0; k < 7; k++)
            for (int d = 0; d < 8; d++) {
                const uint8_t *l = cart_list(board_spa[k], d);
                int n = cart_pairs(k, l);
                for (int i = 0; i < n; i++) {
                    int f = cart_fr(l, i);
                    if (f < 738 || f >= 838) continue;
                    if (k != 4 && k != 5) other[f - 738] = 1;
                    if (!map[f - 738]) map[f - 738] = (int16_t)(board_at(k, d, l, n, i, abs(cart_t(l, i)) / 2) + 1);
                }
            }
    }
    if (!RULE(RULE_BENCHFALL) && !other[fr - 738]) return -1;
    return map[fr - 738] - 1;
}

/* the direction a cartridge object's frame list is read by (logic.c updateanim) */
static int anim_dir(const struct SortObj *q)
{
    int d = q->facedir;
    if ((g.sflags & HI(sfhor)) && q->SCnum < 0xC) d = (d - 2) & 7;
    if (q->attribute & HI(3)) d = (-d + 8) & 7;
    return d & 7;
}
/* A bench fall (RULE_BENCHFALL, mods/benchfall.c): NHL 95 PC's plays the PC's list itself, so its picture is the list's entry
 * (SPAnum / 4); the cartridge's keeps the cartridge's sprite through the fall, lying and getting up (-2). */
static int board_live(const struct SortObj *q)
{
    int k = board_kind(q->SPA);
    if (k < 0) return -1;
    int d = anim_dir(q);
    if (k == 4 || k == 5) {
        if (!benchfall_pc(q)) return -2;
        const int16_t *s = benchfall_pc_list(k == 5, d);
        if (!s) return -1;
        int i = q->SPAnum / 4, j = 0;
        while (j < i && s[2 * j + 1] >= 0) j++;
        return j == i ? s[2 * i] : -1;
    }
    const uint8_t *l = cart_list(q->SPA, d);
    int n = cart_pairs(k, l), i = q->SPAnum / 4;
    if (i >= n) return -1;                                  /* (a bench fall's lying and getting up: his own frames) */
    return board_at(k, d, l, n, i, (int16_t)q->SPAcnt);
}

/* The face off. NHL 95 PC's assfaceoffpl (4D528), the centre at the dot: on taking the assignment (pflags bit 1) it sets frame 167h (359)
 * or, facing 0, 16Ch (364) and SetSPA 0, so he stands in that stance; then (a computer player, while no animation is on) it counts temp5
 * down and plays SPAfaceoffr (360 / 365, 5), and swings with SPAfaceoff (361-363 / 366-368, 6 8 8) once the puck's temp1, the drop's
 * countdown, is 10h or less (unsigned), or 1 in 8 earlier; a swing that starts with temp1 11h or more is SPAfaceoffpoke (361 / 366, 6;
 * 362 / 367, 8: the stick only half way). faceoffinput (4FF0D) does the same for a player's man: SPAfaceoffr when temp5 runs out,
 * the swing or the poke on button 10h by the same temp1 test. The PC's tables give direction 0 (.0) the 364-368 set and every other
 * the 359-363 one. The cartridge has the same assignment (afaceoffpl) and the same SPAs with skating frames for pictures (its stance is
 * the glide, SPFskatewp); the PC's are drawn in their place: the stance while he is in the assignment and not skating to the dot
 * (hold_skating), SPAfaceoffr and SPAfaceoff by the PC's frames (SPAfaceoff by the pair, SPAnum >> 2), until they end. Whether a swing
 * is a poke: the puck's temp1 when it started (the ticks it has run added back), kept for the rest of it (fo_poke) once the drop
 * has gone. The cartridge's computer man plays SPAfaceoffr from the first frame (its assfaceoffpl has no temp5), where the PC's
 * stands in the stance for temp5's count first: assfaceoffpl's 28h, or 14h + randomd0(0Ah) for team 1 (pflags bit 6, pfteam), before
 * its first SPAfaceoffr. So the stance is also drawn for that long from when he was first seen in the assignment (fo_t0; a hash for the
 * random part), unless he swings before. */
static int8_t fo_poke[12], fo_on[12];
static uint16_t fo_t0[12], fo_last[12];
static int faceoff_frame(int sc, const struct SortObj *q)
{
    int infaceoff = q->asslist[q->assnum] == afaceoffpl && !hold_skating();
    if (!infaceoff) fo_on[sc] = 0;
    else if (!fo_on[sc] || (int16_t)(g.Vcount - fo_last[sc]) < 0 || (int16_t)(g.Vcount - fo_last[sc]) > 4) fo_on[sc] = 1, fo_t0[sc] = g.Vcount;
    fo_last[sc] = g.Vcount;
    if (is_mod_frame(q->frame)) return -1;   /* (RULE_FACEOFF: the PC's own face off, its pictures his frames: mods/faceoff.c) */
    if (!infaceoff && q->SPA != SPAfaceoff && q->SPA != SPAfaceoffr) return -1;
    int stance = (int16_t)(g.Vcount - fo_t0[sc]) <= ((q->pflags & (1 << pfteam)) ? 0x14 + (int)(idle_hash(sc, fo_t0[sc]) % 10) : 0x28);
    if (q->SPA == 0) return (q->facedir == 0 ? 364 : 359) + !stance;   /* (after a SPAfaceoffr the PC's SPA is 0 too, its frame left at 360) */
    if (q->SPA != SPAfaceoff && q->SPA != SPAfaceoffr) return -1;      /* (another animation: a check, a fall) */
    int base = anim_dir(q) == 0 ? 364 : 359;
    if (q->SPA == SPAfaceoffr) return base + !(infaceoff && stance);
    const uint8_t *l = cart_list(q->SPA, anim_dir(q));
    int i = q->SPAnum / 4, el = cart_el(l, i, (int16_t)q->SPAcnt);
    const struct SortObj *pk = sortobj(puckscnum);
    if (pk->asslist[pk->assnum & 7] == pfaceoff2) fo_poke[sc] = pk->temp1 + el - 1 >= 0x11;
    if (fo_poke[sc]) {
        static const int16_t poke[] = { 361, 6, 362, -8 };
        return seq_at(poke, (int)((long)el * seq_len(poke) / cart_len(l, 3))) + base - 359;
    }
    return base + 2 + (i > 2 ? 2 : i);
}

/* the referee is drawn with the Game page's row, or whenever he is in play (RULE_REFEREE: play must not have an unseen man in it) */
static int ref_on(void) { return SDL_AtomicGet(&R.on) || rules[RULE_REFEREE]; }

static int in_game(void) { return game_shown() || fade_rink; }
/* the rink is the picture on the screen: a game's frame, one held, the pause's fade out (sfpz set, the rink still shown) or a fade
 * of the rink's colours, never the side view (the pause screen, the penalty screen: sfhor). Every overlay goes by this one test, so
 * none hides (and lets the cartridge's own box show) or jumps for a fade while the others stay (Abdul 2026-11-30) */
int pclayers_rink(void) { return in_game() && !(g.sflags & HI(sfhor)); }


/* NHL 95 PC's referee is SortCords 10h, one of the objects checkplcoll / checkcx collide: a skater (or goalie) within 10h on
 * both axes and 100h squared, closing on him, trades velocity with him weighted by weight + 8Ch (checkcoll then keeps both where
 * they were that frame). Here only the referee's side of it, and since the skater does not bounce back the referee is set 12 off
 * him instead of held: the skaters, the puck and the game are not touched (the PC's puck also
 * bounces off him, puckbody, and a checker can knock him down, FallDown, every third time for a penalty 16h: all of that is play,
 * and this referee is only the picture's). 1 when a skater ran into him */
#define REF_WEIGHT 8                            /* (the PC's object 10h; a skater's weight is 0-15 against the 8Ch both get) */
static int ref_bump(void)
{
    int hit = 0;
    for (int i = 0; i < 12; i++) {
        const struct SortObj *q = sortobj(i);
        if (q->pflags & 4) continue;                                     /* (out of play: no collisions) */
        int dx = R.x / 256 - q->Xpos, dy = R.y / 256 - q->Ypos;
        if (dx > 16 || dx < -16 || dy > 16 || dy < -16 || dx * dx + dy * dy > 0x100) continue;
        int dvx = q->Xvel - R.vx, dvy = q->Yvel - R.vy;
        int c = dy * dvy + dx * dvx;                                    /* (closing: the gap times the speed between them) */
        if (c < 0) continue;
        c >>= 4;
        int wq = q->weight + 0x8C, wr = REF_WEIGHT + 0x8C;
        int k = c * wq / (wq + wr);
        R.vx += dx * k >> 4;
        R.vy += dy * k >> 4;
        hit = 1;
        int d2 = dx * dx + dy * dy;                                     /* (the skater goes on: the referee is put out of his way, 12 off) */
        if (d2 < 144) {
            double dl = sqrt((double)d2);
            double ux = dl > 0.5 ? dx / dl : 0, uy = dl > 0.5 ? dy / dl : 1;
            R.x = (int)((q->Xpos + ux * 12) * 256);
            R.y = (int)((q->Ypos + uy * 12) * 256);
        }
        if (getenv("PCREF_LOG")) fprintf(stderr, "ref: bumped by %d at %d,%d gap %d,%d vel %d,%d\n", i, R.x / 256, R.y / 256, dx, dy, R.vx, R.vy);
    }
    int l = 4 * 256;                                                    /* (at most 4 a frame) */
    if (R.vx > l) R.vx = l;
    if (R.vx < -l) R.vx = -l;
    if (R.vy > l) R.vy = l;
    if (R.vy < -l) R.vy = -l;
    return hit;
}

/* doplayeracc's turn for the picture's referee where the game does not turn him (the walk to the dot, mods/hold.c): toward want, a
 * step of 45 degrees when 16 x 300h (from rest; 180h at speed) a frame has made 10000h, 95 PC's facedir as a 16.16 (pad_34). rate: the
 * share a frame, 10000h / rate frames a step (assrefdrop's and assrefwhistle's turn at the dot is a step every 8 ticks: 2000h).
 * Before, the walk's way snapped him round at once, by as much as half a turn */
static void ref_turn(int want, unsigned rate)
{
    static unsigned acc;
    int t = (want - R.dir) & 7;
    if (!t) { acc = 0; return; }
    acc += rate;
    if (acc < 0x10000) return;
    acc -= 0x10000;
    R.dir = (R.dir + (t <= 4 ? 1 : -1)) & 7;
}

/* the picture's own referee (the Visual only one, RULE_REFEREE off): NHL 95 PC's skating on a SortObj of his own (mods/referee.c:
 * referee_follow, referee_glide), which reads the game and changes nothing of it */
static struct SortObj VO;
static int vo_live;                                      /* (VO moved him last frame) */
static void vo_to_r(void)
{
    int K = g.PalMode ? 0x16 : 0x11;
    R.x = POS32(VO.Xpos, VO.Xfrac) >> 8; R.y = POS32(VO.Ypos, VO.Yfrac) >> 8;
    R.vx = VO.Xvel * K / 256; R.vy = VO.Yvel * K / 256;
    R.dir = VO.facedir & 7; R.anim = VO.SPA; R.t = VO.SPAcnt;
}

/* where the referee stands: NHL 95 PC's assreffollow (in play: mods/referee.c, the game's referee's or the picture's own), the walk
 * to the dot (mods/hold.c) and assrefatdot (at the face off spot, facing the dot) */
static void ref_live(void)
{
    struct referee_view gv;
    R.valid = 0;
    R.fall = -1;
    R.armup = (g.gmode & (1 << gmpendel)) && !(g.gmode & (1 << gmclock));   /* (95 PC: refsignal, or the clock running and a delayed penalty (gmpendel);
                                                                         * the cartridge has no delayed offside, the PC's gmode2 bit 7) */
    if (getenv("PCREF_LOG") && !(g.Vcount & 255)) fprintf(stderr, "ref? on %d found %d ingame %d hor %d gm2 %d\n", SDL_AtomicGet(&R.on), SDL_AtomicGet(&P.found), in_game(), !!(g.sflags & HI(sfhor)), g.gmode2 & 1);
    if (!ref_on() || !SDL_AtomicGet(&P.found) || !g.demoflag || (g.sflags & HI(sfhor)) || (g.gmode2 & 1) || stars_on()) { R.init = 0; return; }   /* (the three stars: he is off the ice, mods/stars.c) */
    const struct SortObj *pk = sortobj(puckscnum);
    int asn = pk->asslist[pk->assnum & 7];
    int fo = asn == pfaceoff || asn == pfaceoff2;
    int fx = (int16_t)g.fox, fy = (int16_t)g.foy;
    int px = pk->Xpos, py = pk->Ypos, cy = (int16_t)g.Vpos;
    int ax_, ay_, ad_, am_, vis = 0;
    if (hold_anthem_ref(&ax_, &ay_, &ad_, &am_)) {                           /* (the anthem: at the side with the players in their lines) */
        R.x = ax_ * 256; R.y = ay_ * 256; R.vx = R.vy = 0;
        R.dir = ad_; R.t = am_ ? (R.anim == am_ ? R.t + 1 : 0) : 0; R.anim = am_ ? am_ : REF_GLIDE; R.wasfo = 1; R.drop = 0; R.init = 1;   /* (skating, or braking: SPArefstop) */
    } else if (fo) {
        int ox = R.x, oy = R.y, walk = hold_skate_ref() >= 0, put = 0, posed = 0, full = referee_get(&gv);
        static int was_walk, ws_x, ws_y, ws_vx, ws_vy;                       /* (where the picture's own referee set off on the walk, his speed) */
        struct hold_refpose wp;
        if (walk && !was_walk) {
            if (R.init) { ws_x = R.x / 256; ws_y = R.y / 256; ws_vx = VO.Xvel; ws_vy = VO.Yvel; }   /* (as play left him: VO's last speed) */
            else { int pick; hold_skate_puck(&ws_x, &ws_y, &pick); ws_vx = ws_vy = 0; }   /* (not seen till now, the penalty screen: at the puck) */
        }
        was_walk = walk;
        if (walk) posed = hold_skate_ref_pose(!full, ws_x, ws_y, ws_vx, ws_vy, &wp);   /* (the between-play walk, mods/hold.c: 95 PC's skating, on the game's time) */
        if (posed) {
            R.x = wp.x; R.y = wp.y;
            if ((wp.anim == REF_SKATE || wp.anim == REF_STOP) && R.init) ref_turn(wp.dir, 0x1800);   /* (turning to his way at speed, as doplayeracc does) */
            else R.dir = wp.dir;                                              /* (where he stands: the walk's own steps, every 8 ticks or doplayeracc's from rest) */
            R.anim = wp.anim; R.t = wp.at;
        } else {
            if (full) { R.x = gv.x / 256; R.y = gv.y / 256; put = !hold_skate_pending(); }   /* (RULE_REFEREE: where the game has him) */
            else if (R.init && hold_skate_pending()) {
                /* (the face off is set up a frame before the walk is: he stays where he is. Put at the dot that frame, the walk then
                 * started from the dot (PR #167's walk) or from where the period's start had left him (the fx0 it kept): gone from
                 * the view, or a jump) */
            } else { R.x = (fx > 0 ? fx + 15 : fx - 15) * 256; R.y = fy * 256; put = 1; }
            double ddx = R.x - ox, ddy = R.y - oy;
            int want = fx > 0 ? 6 : 2;
            if ((put && ddx * ddx + ddy * ddy > 2048.0 * 2048.0) || !R.init) R.dir = want;   /* (put at the dot: assrefatdot's facing) */
            else if (put) ref_turn(want, 0x2000);                            /* (there: a step every 8, assrefdrop's) */
            R.anim = REF_GLIDE; R.t = 0;
        }
        R.vx = R.vy = 0;
        R.wasfo = 1; R.drop = referee_drop_at_dot(); R.init = 1;              /* (SPArefdrop from the countdown at 11h: puckfaceoff2) */
    } else if (referee_get(&gv)) {                                          /* (RULE_REFEREE: in play, where the game has him) */
        R.x = gv.x / 256; R.y = gv.y / 256; R.vx = gv.vx / 256; R.vy = gv.vy / 256;
        R.wasfo = 0; R.drop = gv.drop; R.init = 1;
        R.dir = gv.dir; R.anim = gv.anim; R.t = gv.at; R.sig = gv.sig;
        if (gv.fall >= 0) { R.fall = gv.fall; R.dir = gv.fall_dir; }
    } else {
        vis = 1;
        if (!R.init) { referee_skate_start(&VO, (int16_t)(px > 0 ? 0x7A : -0x7A), (int16_t)cy); vo_to_r(); R.init = 1; }
        else if (!vo_live || R.wasfo) {                                      /* (from the walk, the dot or the game's referee: he goes on from where he is) */
            referee_skate_start(&VO, (int16_t)(R.x / 256), (int16_t)(R.y / 256));
            VO.facedir = (int16_t)R.dir;
        }
        if (R.wasfo) { R.wasfo = 0; R.drop = 7; }                            /* (the puck is dropped: the last 7 ticks of the referee's drop, then he skates from there) */
        if (R.drop > 0) { R.drop -= elapsed; if (R.drop < 0) R.drop = 0; VO.Xvel = VO.Yvel = 0; }   /* (vblanks: the PC's ticks, whatever the game's passes) */
        else referee_follow(&VO);
        if (SDL_AtomicGet(&R.phys) && !rules[RULE_REFEREE] && (VO.temp5 < 0x10 || VO.temp5 > 0x13)) {   /* (not on his way to his place at a
                                                                             * penalty shot: mods/referee.c assrefpenshot) */
            int K = g.PalMode ? 0x16 : 0x11;
            vo_to_r();
            if (ref_bump()) {
                VO.Xpos = (int16_t)(R.x >> 8); VO.Xfrac = (uint16_t)(R.x << 8); VO.Ypos = (int16_t)(R.y >> 8); VO.Yfrac = (uint16_t)(R.y << 8);
                VO.Xvel = (int16_t)(R.vx * 256 / K); VO.Yvel = (int16_t)(R.vy * 256 / K);
            }
        }
        referee_glide(&VO);
        vo_to_r();
    }
    vo_live = vis;
    int16_t x = (int16_t)(R.x / 256), y = (int16_t)(R.y / 256);
    find3d(&x, &y, 0);
    if (y == 0x4E20) return;
    R.sx = x + view_shift();
    if (getenv("PCREF_AT")) { int ax, ay; if (sscanf(getenv("PCREF_AT"), "%d,%d", &ax, &ay) == 2) { R.sx = ax; R.sy = ay; } }   /* (a test: the referee put there) */
    R.sy = y;
    R.valid = 1;
    if (getenv("PCREF_LOG") && (!(g.Vcount & 63) || getenv("PCREF_ALL"))) fprintf(stderr, "ref: rink %d,%d screen %d,%d dir %d t %d fo %d puck %d,%d view %d,%d vblank %u anim %d\n", R.x / 256, R.y / 256, R.sx, R.sy, R.dir, R.t, fo, px, py, (int16_t)g.Hpos, (int16_t)g.Vpos, (unsigned)g.Vcount, R.anim);
}

/* The instant replay: the cartridge has no referee in its recorded frames, so the picture keeps its own beside them. Each tick of the game
 * puts the referee as he is into the slot of the frame being recorded (g.recbpr, one of the game's replay frames); in the replay the frame
 * on show is found by its skaters' places (RestoreReplayFrame put them there from it) and its referee drawn, turned with the reverse angle.
 * Paused, the same frame shows: he stands still. A frame recorded without him has none. Leaving, he is back as he was at the record point. */
#define REP_FRAME 0x62
#define REP_END 0xFFFFAF54u
#define REP_N ((REP_END - RAM_BASE) / REP_FRAME)
static struct { int8_t have, fo; int8_t dir, anim, armup; int16_t fall, drop; int32_t x, y, t; } REP[REP_N];
static struct { int on, slot, fo; } RPL = { 0, -1, 0 };
static __typeof__(R) R_before;                                   /* (the referee at the record point, while the replay is on) */

static int rep_slot(uint32_t a) { return a >= RAM_BASE && a < REP_END && (a - RAM_BASE) % REP_FRAME == 0 ? (int)((a - RAM_BASE) / REP_FRAME) : -1; }
static int rep_matches(int slot, int rev)
{
    const struct ReplayFrame *f = RAM_AT(struct ReplayFrame, ram_at(RAM_BASE + (uint32_t)slot * REP_FRAME));
    for (int i = 0; i < 12; i++) {
        uint32_t l = f->obj[i];
        int x = (int)(l & 0x3FF), y = (int)((l >> 10) & 0x3FF);
        if (x & 0x200) x -= 0x400;
        if (y & 0x200) y -= 0x400;
        if (rev) { x = -x; y = -y; }
        if (sortobj(i)->Xpos != x || sortobj(i)->Ypos != y) return 0;
    }
    return 1;
}
static void ref_tick(void)
{
    if (!(g.sflags2 & HI(sf2replay))) {
        if (RPL.on) { R = R_before; RPL.on = 0; RPL.slot = -1; }
        ref_live();
        int k = rep_slot(g.recbpr);
        if (k >= 0) {
            const struct SortObj *pk = sortobj(puckscnum);
            int asn = pk->asslist[pk->assnum & 7];
            REP[k].have = (int8_t)R.valid; REP[k].x = R.x; REP[k].y = R.y; REP[k].dir = (int8_t)R.dir; REP[k].anim = (int8_t)R.anim; REP[k].armup = (int8_t)R.armup; REP[k].t = R.t;
            REP[k].fall = (int16_t)R.fall; REP[k].drop = (int16_t)R.drop; REP[k].fo = (int8_t)(asn == pfaceoff || asn == pfaceoff2);
        }
        return;
    }
    if (!RPL.on) { R_before = R; RPL.on = 1; RPL.slot = -1; }
    R.valid = 0;
    if (!ref_on() || !SDL_AtomicGet(&P.found)) return;
    int rev = (g.sflags4 & HI(4)) != 0, k = -1;
    if (RPL.slot >= 0) for (int d = 0; d <= 8 && k < 0; d++)          /* (near the last one first: the replay steps a frame or a few) */
        for (int sg = -1; sg <= 1 && k < 0; sg += 2) { int j = ((RPL.slot + sg * d) % (int)REP_N + (int)REP_N) % (int)REP_N; if (rep_matches(j, rev)) k = j; }
    for (int j = 0; j < (int)REP_N && k < 0; j++) if (rep_matches(j, rev)) k = j;
    if (k < 0 || !REP[k].have) { RPL.slot = k; return; }
    RPL.slot = k;
    R.x = rev ? -REP[k].x : REP[k].x; R.y = rev ? -REP[k].y : REP[k].y;
    R.dir = rev ? (REP[k].dir + 4) & 7 : REP[k].dir; R.t = REP[k].t; R.anim = REP[k].anim; R.armup = REP[k].armup; R.fall = REP[k].fall; R.drop = REP[k].drop; RPL.fo = REP[k].fo;
    int16_t x = (int16_t)(R.x / 256), y = (int16_t)(R.y / 256);
    find3d(&x, &y, 0);
    if (y == 0x4E20) return;
    R.sx = x + view_shift();
    R.sy = y;
    R.valid = 1;
    if (getenv("PCREF_REPLAY")) fprintf(stderr, "replay ref: slot %d at %d,%d screen %d,%d dir %d t %d\n", k, R.x / 256, R.y / 256, R.sx, R.sy, R.dir, R.t);
}

/* the frame the referee shows */
static int ref_frame(void)
{
    const struct SortObj *pk = sortobj(puckscnum);
    int asn = pk->asslist[pk->assnum & 7];
    int d = R.dir & 7;
    int fo = RPL.on ? RPL.fo : asn == pfaceoff || asn == pfaceoff2;   /* (the replay: as he was in the frame on show) */
    if (hold_anthem_time() >= 0 && !RPL.on) return idle_ref(hold_anthem_time());                                  /* (the anthem: the referee's standing picture) */
    if (R.fall >= 0) return 787 + 3 * d + (R.fall < 10 ? 0 : R.fall < 38 ? 1 : 2);     /* (SPAreffallback: 10, 28, 10 ticks) */
    if (R.drop > 0) {                                                                    /* (SPArefdrop: 8 ticks each) */
        int k = (24 - R.drop) / 8;
        if (d >= 3 && d <= 6) return k == 0 ? 845 : k == 1 ? 846 : 711;
        return k == 0 ? 843 : k == 1 ? 844 : 703;
    }
    if (fo && R.t == 0 && R.anim == REF_GLIDE) return (d >= 3 && d <= 6) ? 711 : 703;   /* (still: skating to the dot, he is not) */   /* (SPAreffowait) */
    int b = 5 * ((8 - d) & 7);
    static const int o[4] = { 2, 3, 0, 1 };
    if (R.anim == REF_SIGNAL) {                                                          /* (RULE_PENCALL: refsigspa_m2's signal, frames.asm) */
        static const int16_t sp[REF_SIGS][16] = {
            { 847, 12, 859, 12, 860, 24, 847, 0 },                                       /* (SPArefrough) */
            { 847, 12, 863, 12, 864, 12, 865, 12, 863, 12, 864, 12, 865, 12, 847, 0 },   /* (SPArefcharge) */
            { 847, 12, 852, 12, 853, 24, 847, 0 },                                       /* (SPArefslash) */
            { 847, 12, 854, 12, 855, 24, 847, 0 },                                       /* (SPArefxcheck) */
            { 847, 12, 850, 12, 851, 24, 847, 0 },                                       /* (SPArefhook) */
            { 847, 12, 861, 12, 862, 24, 847, 0 },                                       /* (SPAreftrip) */
            { 847, 12, 857, 48, 847, 0 },                                                /* (SPArefinterfer) */
            { 847, 12, 856, 48, 847, 0 },                                                /* (SPArefhold) */
            { 847, 12, 711, 12, 712, 24, 711, 8, 847, 0 },                               /* (SPArefpenshot) */
            { 847, 12, 858, 48, 847, 0 } };                                              /* (SPArefabuseoff) */
        const int16_t *l = sp[R.sig >= 0 && R.sig < REF_SIGS ? R.sig : 0];
        int t = R.t;
        for (; l[1] && t >= l[1]; l += 2) t -= l[1];
        return l[0];
    }
    if (R.armup) {                                                                       /* (doplayeracc / noturn0 / dostop: SPAarmup..., frames.asm) */
        static const int16_t ag[8] = { 715, 750, 745, 740, 737, 730, 725, 720 };
        static const int16_t as[8][4] = { { 718, 719, 716, 717 }, { 753, 754, 752, 751 }, { 748, 749, 746, 747 }, { 743, 744, 741, 742 },
                                          { 738, 735, 736, 739 }, { 733, 734, 731, 732 }, { 728, 729, 726, 727 }, { 723, 724, 721, 722 } };
        switch (R.anim) {
        case REF_SKATE: return as[d][(R.t / 10) & 3];                                    /* (SPAarmupskate: 10 ticks a frame) */
        case REF_STOP: return 827 + 2 * d + ((R.t / 4) & 1);                             /* (SPAarmupstop) */
        case REF_TURNL: return 811 + d;                                                  /* (SPAarmupturnl) */
        case REF_TURNR: return 819 + d;                                                  /* (SPAarmupturnr) */
        case REF_GLIDE: return ag[d];                                                    /* (SPAarmupglide) */
        default: break;
        }
    }
    switch (R.anim) {                                                                    /* (95 PC's frames.asm) */
    case REF_SKATE: return 651 + b + o[(R.t / 10) & 3];                                  /* (SPArefskate: 10 ticks a frame) */
    case REF_STOP: return 771 + 2 * d + ((R.t / 4) & 1);                                 /* (SPArefstop: 4 ticks a frame, looping) */
    case REF_TURNL: return 755 + d;                                                      /* (SPArefturnl) */
    case REF_TURNR: return 763 + d;                                                      /* (SPArefturnr) */
    case REF_PICKUP: return 691 + ((8 - d) & 7);                                         /* (SPArefpickup: one picture, 12 ticks) */
    case REF_POINT: if (R.t >= 34) return 650 + b;                                       /* (SPArefpointgoa: 8 ticks, then the point held 24; then the glide */
        return 699 + 2 * d + (R.t >= 9);                                                 /*  assrefgoalpa holds) */
    default: return 650 + b;                                                             /* (SPArefglide) */
    }
}

/* A mirrored skater's jersey crest. The PC's frames draw the crest (and the numbers' stripes) with colour numbers C0h-C4h, D0h-D4h,
 * E0h-E4h and F0h-F4h, one number per column of the crest, which the team's remap turns into its colours. Mirroring a frame would
 * mirror the crest. NHL 95 PC's DrawSprite (1CD73, src/front/screen_util/DrawSprite.c) stops that: drawing mirrored, it swaps
 * entries 0 and 4, and 1 and 3, of each of those four groups of 16 in the remap (homeremap_eC0 / awayremap_eC0) around the
 * SetColorRemap, so the crest's columns are mirrored back. The same here, on the colour number. */
static int crest_flip(int v)
{
    if (v < 0xC0 || v > 0xFF) return v;
    int k = v & 0xF;
    return k == 0 || k == 1 || k == 3 || k == 4 ? (v & 0xF0) | (4 - k) : v;
}

/* A man in a penalty box: NHL 95 PC's DrawRinkOverlays (5CE12) draws picture 17Eh (382) for each, up to three a side (PBnum[0],
 * the home team's, in its colours; PBnum[1], the away team's, in theirs; not mirrored), in place of crowd frame 1Dh + i (the home
 * team's, PBnum's high nibble) or 1Ah + i (the away team's), which the cartridge draws for the same men. The PC puts them at x B3h,
 * y (i + 3) x -0Bh / 0Bh on its own rink, where its boxes are; the cartridge's boxes are painted elsewhere (that place, mods/pccoord.h,
 * falls on their walls), so each is centred where the cartridge's own frame for him is. The PC tests its camera for the boxes being
 * in view; here the picture is drawn where find3d puts it, clipped to the screen, and in the cartridge frame's layer (behind the
 * skaters; the PC draws them over its rink layer). Not in the side view (the penalty screens), which the PC does not have: the
 * cartridge's frames stay. Unless pc-sprite-gaps' box men are had: box_man_x. */
static int box_push(shown b)
{
    int ok = 0;
    SDL_AtomicLock(&P.lock);
    if (P.ring[0].n < NSHOW) { P.ring[0].l[P.ring[0].n++] = b; ok = 1; }
    SDL_AtomicUnlock(&P.lock);
    P.box = ok;
    return ok;
}
/* the box of crowd frame fr's pieces (its own coordinates), 0 none */
static int crowd_box(int fr, int *x0, int *y0, int *x1, int *y1)
{
    const uint8_t *a1 = rom_ptr(ART(CrowdFrameList) + rd32(rom_ptr(ART(CrowdFrameList)) + 4));
    const uint8_t *a0 = a1 + rd16(a1 + fr * 2);
    int n = (rd16(a1 + fr * 2 + 2) - rd16(a1 + fr * 2)) >> 3;
    *x0 = *y0 = 0x7FFF; *x1 = *y1 = -0x7FFF;
    for (int k = 0; k < n; k++, a0 += 8) {
        int sx = (int16_t)rd16(a0), sy = (int16_t)rd16(a0 + 2), w = ((a0[7] >> 2) & 3) * 8 + 8, h = (a0[7] & 3) * 8 + 8;
        if (sx < *x0) *x0 = sx;
        if (sy < *y0) *y0 = sy;
        if (sx + w > *x1) *x1 = sx + w;
        if (sy + h > *y1) *y1 = sy + h;
    }
    return n > 0;
}
/* With pc-sprite-gaps' XBOX.PPV (README.md there): the cartridge's own box men drawn in the PC's style, in both views. Each picture
 * has the pixel footprint of the cartridge frame it stands for (its origin at its bottom centre), so it is put where that frame's
 * pieces are: crowd_frame's (video.c) place for them, the penalty screen's frame 1Fh later (39h-3Eh, facing the camera, with the
 * crest), the home team's men (1Dh-1Fh) the same drawings as the away team's (1Ah-1Ch) in the home colours. */
static int box_man_x(int fr)
{
    int hor = (g.sflags & HI(sfhor)) != 0, cf = hor ? fr + 0x1F : fr, x0, y0, x1, y1;
    if (!crowd_box(cf, &x0, &y0, &x1, &y1)) return 0;
    const spr *s = &XB[(hor ? 0x39 : 0x1A) + (fr - 0x1A) % 3];
    int16_t d4 = hor ? -0x40 : view_cam(), d5 = hor ? 0x100 : (int16_t)g.Vpos;
    int bx = x0 + 0x70 - (d4 + 0xC0 - 0x90), by = y0 + 0x70 - (0x170 - d5 - 0x80);   /* (the frame's top left in the sprite table's terms) */
    int sw = x1 - x0, sh = y1 - y0;
    shown b = { .pc = 0, .ps = s, .x = (int16_t)(bx + view_shift() + sw / 2 - s->w / 2 + s->xo), .y = (int16_t)(by + sh - s->h + s->yo),
                .flip = 0, .away = fr < 0x1D, .sc = -1, .first = 0, .count = 0 };
    if (getenv("PCPOSES_LOG")) fprintf(stderr, "PC poses: box man crowd frame %02Xh from pc-sprite-gaps at %d,%d\n", cf, b.x, b.y);
    return box_push(b);
}
static int box_man(int fr)
{
    if (!SDL_AtomicGet(&P.on) || !SDL_AtomicGet(&P.found) || !g.demoflag || !P.pushed || fr < 0x1A || fr > 0x1F) return 0;
    if (have_xbox) return box_man_x(fr);
    if ((g.sflags & HI(sfhor)) || !P.f[382].px) return 0;
    int x0, y0, x1, y1;
    if (!crowd_box(fr, &x0, &y0, &x1, &y1)) return 0;     /* (the cartridge's frame: its pieces' box) */
    const spr *s = &P.f[382];                             /* (the PC's picture centred there: its hot spot that far from its middle) */
    int16_t x = (int16_t)((x0 + x1) / 2 - 0xC0 + s->xo - s->w / 2), y = (int16_t)(0x170 - (y0 + y1) / 2 + s->h / 2 - s->yo);
    find3d(&x, &y, 0);
    shown b = { .pc = 382, .x = (int16_t)(x + view_shift()), .y = y, .flip = 0, .away = fr < 0x1D, .sc = -1, .first = 0, .count = 0 };
    if (y == 0x4E20) b.pc = -1;                           /* (off the screen: the cartridge's frame is only taken out) */
    return box_push(b);
}

/* The cartridge's style (gen_mode): a skater or goalie whose pose the PC game shows (pf, as the PC's sprites would) is not the one his
 * cartridge frame (fr) draws: the PC's frame redrawn in the cartridge's style (genposes.c), or the cartridge frame the PC's is a
 * redraw of, drawn by pcspr_present in his sprite's place. Where the cartridge's frame is that pose, or no picture of it is had,
 * the cartridge's sprite stays (and gen_missing counts the PC frame for the log). */
static int gen_missing[NFRAMES];
static int gen_pic(int pf, int fr, const genpic **out, int *flip)
{
    *flip = 0;
    if (pf < 0 || pf >= NFRAMES) return 0;
    if (!is_mod_frame((unsigned)fr) && pc_frame(fr) == pf) return 0;   /* (the cartridge's own frame of that pose) */
    const genpic *p = genposes_pc(pf);
    if (!p) {
        int nf = genposes_native(pf, flip);
        if (nf == fr && !*flip) return 0;
        p = nf ? genposes_cart(nf) : NULL;
    }
    if (!p) { if (!gen_missing[pf]++ && getenv("PCPOSES_LOG")) fprintf(stderr, "PC poses: no picture for NHL 95 PC frame %d (cartridge frame %d shown)\n", pf, fr); return 0; }
    *out = p;
    return 1;
}
static int gen_take(int sc, int16_t x, int16_t y, const struct SpriteHead *o, int fr, int pf)
{
    const genpic *p;
    int nflip;
    if (!gen_pic(pf, is_mod_frame((unsigned)fr) ? fr : fr, &p, &nflip)) return 0;
    if (getenv("PCPOSES_LOG")) fprintf(stderr, "PC poses: object %d frame %d shows NHL 95 PC frame %d\n", sc, fr, pf);
    shown *e = &P.show[P.nshow++];
    memset(e, 0, sizeof *e);
    e->gp = p;
    e->pc = (int16_t)pf;
    e->x = x;
    e->y = y;
    e->flip = (int16_t)(((o->attribute & HI(3)) != 0) ^ nflip);
    e->away = (o->attribute & 1) != 0;                          /* (team 2's colours: palette line 3, addframe2) */
    e->sc = (int16_t)sc;
    return 1;
}

/* the sprite table entries of the last sprite the hook took */
static int hook(int ev, int sc, int16_t x, int16_t y, const struct SpriteHead *o)
{
    if (ev == SPR_BEGIN) { P.nshow = 0; P.pushed = P.box = 0; P.pres[0] = -1; return 0; }
    if (ev == SPR_BOX) return box_man(sc);
    if (ev == SPR_END) {
        ref_tick();
        pcled_tick();                                                      /* (NHL 95 PC's board, scoreboard and banners: their timers, pcled.c) */
        if (!P.nshow && (g.sflags & HI(sfpz))) return 0;                   /* (the pause: a pass that took none keeps the last ones) */
        P.pushed = 1;
        SDL_AtomicLock(&P.lock);
        memmove(&P.ring[1], &P.ring[0], sizeof P.ring - sizeof P.ring[0]);
        memcpy(P.ring[0].l, P.show, sizeof P.show);
        P.ring[0].n = P.nshow;
        memcpy(P.ring[0].pres, P.pres, sizeof P.pres);
        SDL_AtomicUnlock(&P.lock);
        return 0;
    }
    if (ev == SPR_MARK) {                                 /* sc = the first entry, x = how many */
        if (P.box) {                                      /* (a man in a box: his entry went on ring[0] after SPR_END) */
            SDL_AtomicLock(&P.lock);
            shown *b = &P.ring[0].l[P.ring[0].n - 1];
            b->first = (int16_t)sc; b->count = x;
            if (o) memcpy(b->sig, o, 8);
            SDL_AtomicUnlock(&P.lock);
            P.box = 0;
            return 0;
        }
        if (P.nshow > 0) {
            P.show[P.nshow - 1].first = (int16_t)sc; P.show[P.nshow - 1].count = x;
            if (o) memcpy(P.show[P.nshow - 1].sig, o, 8);
        }
        return 0;
    }
    int gm = gen_mode();
    if (sc == 15 && o && o->frame == CUP_PRES_FRAME) {        /* (the Stanley Cup's presenter: no cartridge sprite, drawn by pres_draw) */
        if (((SDL_AtomicGet(&P.on) && SDL_AtomicGet(&P.found)) || gm) && g.demoflag) { P.pres[0] = cup_presenter_pc(); P.pres[1] = x; P.pres[2] = y; }
        return 0;
    }
    if ((!gm && (!SDL_AtomicGet(&P.on) || !SDL_AtomicGet(&P.found))) || !g.demoflag || sc > 13 || P.nshow >= NSHOW) return 0;
    if (gm && sc >= 12) return 0;                               /* (the nets: the cartridge's own) */
    const spr *xs = NULL;                                       /* (PC sprites: a frame the PC never had, in its colours: X94 / X93) */
    if (sc < 12 && fight93_have(o->frame & 0x7FF)) {            /* (a fighter in NHL 93's own fight frames: the PC has none) */
        unsigned ff = o->frame & 0x7FF;
        if (gm || ff >= 400 || !X93[ff].px) return 0;            /* (his sprite stays, but for NHL 93's frame in the PC's colours) */
        xs = &X93[ff];
    }
    int shownfr = sc < 12 ? fight_frame_shown(o->frame & 0x7FF, sortobj(sc)->facedir) : (o->frame & 0x7FF);   /* (a fighter: the cartridge frame his is drawn with, fight.c) */
    int pf = pc_frame(shownfr);
    if (sc < 12 && !(g.sflags2 & HI(sf2replay))) {              /* (a replay keeps only the frames: pc_frame's for them) */
        int a = faceoff_frame(sc, sortobj(sc));
        if (gm && !rules[RULE_FACEOFF]) a = -1;                 /* (the cartridge's style: its own face off, but for NHL 95 PC's, RULE_FACEOFF) */
        if (a < 0) a = board_live(sortobj(sc));
        if (a == -2) { int m_; if (gm || !gap_pic(shownfr, &m_)) return 0; a = -1; }   /* (the cartridge's bench fall: its own sprite, or its pose drawn for the PC's style) */
        if (gm && a >= 0 && board_kind(sortobj(sc)->SPA) >= 0 && board_kind(sortobj(sc)->SPA) != 4 && board_kind(sortobj(sc)->SPA) != 5) a = -1;   /* (the cartridge's style: its own falls into the boards) */
        if (a >= 0) pf = a;
    }
    if (hold_anthem_time() >= 0 && sc < 12 && sortobj(sc)->position > 0) pf = idle_skater(sc, hold_anthem_time());      /* (the anthem: the PC's standing picture, number 369) */
    if (gm) return gen_take(sc, x, y, o, shownfr, pf);
    int gmir = 0;
    if (!xs && sc < 12 && !(hold_anthem_time() >= 0 && sortobj(sc)->position > 0)) {   /* (the cartridge's pose drawn for the PC's style: XGAP, over a PC frame of another pose) */
        const struct SortObj *q = sortobj(sc);
        int k = board_kind(q->SPA);
        int pcfall = (k == 4 || k == 5) && !(g.sflags2 & HI(sf2replay)) && benchfall_pc(q);   /* (NHL 95 PC's bench fall plays the PC's own frames) */
        if (!pcfall) xs = gap_pic(shownfr, &gmir);
        if (xs && getenv("PCPOSES_LOG")) fprintf(stderr, "PC poses: object %d frame %d from pc-sprite-gaps%s (vblank %u)\n", sc, shownfr, gmir ? " (mirrored)" : "", (unsigned)g.Vcount);
    }
    if (!xs && (pf < 0 || pf >= NFRAMES || !P.f[pf].px) && sc < 12 && shownfr > 0 && shownfr < 1024 && X94[shownfr].px) xs = &X94[shownfr];   /* (the cartridge's own frame in the PC's colours) */
    if (xs && getenv("PCPOSES_LOG")) fprintf(stderr, "PC poses: object %d frame %d in the PC's colours\n", sc, shownfr);
    if (xs) pf = 0;
    else if (pf < 0 || pf >= NFRAMES || !P.f[pf].px) return 0;   /* (no such PC frame: the cartridge's sprite stays) */
    P.show[P.nshow].gp = NULL;
    P.show[P.nshow].ps = xs;
    P.show[P.nshow].pc = (int16_t)pf;
    P.show[P.nshow].x = x;
    P.show[P.nshow].y = y;
    P.show[P.nshow].flip = ((o->attribute & HI(3)) != 0) ^ gmir;
    P.show[P.nshow].away = (sc >= 6 && sc != 12) ? 1 : 0;
    P.show[P.nshow].sc = (int16_t)sc;
    P.show[P.nshow].first = 0;
    P.show[P.nshow].count = 0;
    P.nshow++;
    return 1;
}

void pcspr_start(void)
{
    static int started;
    if (started) return;
    started = 1;
    spr_hook = hook;
    char *base = SDL_GetBasePath();
    SDL_Thread *t = SDL_CreateThread(finder, "pcspr", base ? SDL_strdup(base) : SDL_strdup("."));
    if (base) SDL_free(base);
    if (t) SDL_DetachThread(t);
}
void pcspr_wait(void) { while (!SDL_AtomicGet(&P.searched)) SDL_Delay(5); }
int pcspr_searched(void) { return SDL_AtomicGet(&P.searched); }
int pcspr_found(void) { return SDL_AtomicGet(&P.searched) && SDL_AtomicGet(&P.found); }
void pcspr_set(int on) { SDL_AtomicSet(&P.on, on ? 1 : 0); }
/* PCPOSES_REPORT: every NHL 95 PC frame the port can show where the cartridge has no frame of its own (the PC's moves, goalie and Cup
 * animations, mods/anims.c; the face off's stances; the anthem's; the referee's; the presenter's; the PC's bench falls), and the
 * picture each gets in the cartridge's style: the backport's, a cartridge frame the PC's redraws, or none */
void pcspr_gen_report(void)
{
    static const struct { const char *what; int lo, hi; } fixed[] = {
        { "face off stances", 359, 368 }, { "anthem skaters", 369, 371 }, { "anthem skaters", 380, 381 },
        { "referee", 649, 865 }, { "Cup presenter", 866, 871 },
    };
    int seen[NFRAMES] = { 0 }, nb = 0, nn = 0, nm = 0;
    char what[NFRAMES][24];
    for (unsigned fr = MODF_BASE2; fr < 0x400; fr++) {
        int pc = is_mod_frame(fr) ? mod_frame_pc((uint16_t)fr) : -1;
        if (pc >= 0 && pc < NFRAMES && !seen[pc]) { seen[pc] = 1; snprintf(what[pc], 24, "PC move/goalie/cup"); }
    }
    for (size_t k = 0; k < sizeof fixed / sizeof *fixed; k++)
        for (int pc = fixed[k].lo; pc <= fixed[k].hi; pc++) if (!seen[pc]) { seen[pc] = 1; snprintf(what[pc], 24, "%s", fixed[k].what); }
    for (int left = 0; left < 2; left++)
        for (int d = 0; d < 8; d++) {
            const int16_t *l = benchfall_pc_list(left, d);
            for (int i = 0; l && i < 16; i++) {
                int pc = l[2 * i];
                if (pc >= 0 && pc < NFRAMES && !seen[pc]) { seen[pc] = 1; snprintf(what[pc], 24, "PC bench fall"); }
                if (l[2 * i + 1] < 0) break;
            }
        }
    for (int pc = 0; pc < NFRAMES; pc++) {
        if (!seen[pc]) continue;
        int fl = 0, nf = genposes_native(pc, &fl);
        if (!strcmp(what[pc], "referee") && !genposes_pc(pc)) {   /* (his: never a skater's frame, the nearest of his own) */
            int k = gen_ref_num(pc);
            fprintf(stderr, "PC poses: frame %d (referee): no redraw; his frame %d in its place\n", pc, k);
            if (k >= 0) nn++; else nm++;
            continue;
        }
        const char *how = genposes_pc(pc) ? "backport" : nf ? "cartridge frame" : "NONE";
        if (genposes_pc(pc)) nb++; else if (nf) nn++; else nm++;
        if (!genposes_pc(pc)) fprintf(stderr, "PC poses: frame %d (%s): %s", pc, what[pc], how), nf ? fprintf(stderr, " %d%s\n", nf, fl ? " mirrored" : "") : fprintf(stderr, "\n");
    }
    fprintf(stderr, "PC poses: %d frames: %d backport, %d another frame in its place, %d none\n", nb + nn + nm, nb, nn, nm);
}

/* (PCSPR_CLIPCHECK) the sprite pictures cut off where they were made (Abdul 2026-11-30: "make sure sprites don't get cut off"): each
 * picture drawn in place of another of the same pose against that one, both put by their origins: the pixels of the source a picture
 * leaves out. The last gaps and NHL 94 Genesis's frames in the PC's colours (XGAP, X94G: the same footprint as the cartridge's frame
 * they replace) against the cartridge's frame; the PC's poses in the cartridge's style (GEN) against the PC's frame. One line a
 * picture that leaves out more than a few: "clip SET frame: N of M pixels left out (rows y0-y1)". -> the pictures cut */
static int left_out(const char *set, int num, int aw, int ah, int axo, int ayo, const uint8_t *apx, int aclear,
                    int bw, int bh, int bxo, int byo, const uint8_t *bpx, int bclear)
{
    int miss = 0, all = 0, y0 = 1 << 30, y1 = -1;
    for (int y = 0; y < bh; y++)
        for (int x = 0; x < bw; x++) {
            if (bpx[y * bw + x] == bclear) continue;
            all++;
            int ax = x - bxo + axo, ay = y - byo + ayo, hit = 0;
            for (int dy = -1; dy <= 1 && !hit; dy++)          /* (a pixel's worth of give: a redraw may move a line by one) */
                for (int dx = -1; dx <= 1 && !hit; dx++) {
                    int qx = ax + dx, qy = ay + dy;
                    hit = qx >= 0 && qy >= 0 && qx < aw && qy < ah && apx[qy * aw + qx] != aclear;
                }
            if (!hit) { miss++; if (ay < y0) y0 = ay; if (ay > y1) y1 = ay; }
        }
    if (miss <= 3) return 0;
    printf("clip %s %d: %d of %d pixels left out (rows %d to %d of %d)\n", set, num, miss, all, y0, y1, ah);
    return 1;
}
int pcspr_clip_report(void)
{
    int cut = 0, seen = 0;
    for (int fr = 1; fr < 1024; fr++) {
        const genpic *c = genposes_cart(fr);
        if (!c || !c->px) continue;
        if (XG[fr].px) { seen++; cut += left_out("XGAP", fr, XG[fr].w, XG[fr].h, XG[fr].xo, XG[fr].yo, XG[fr].px, 255, c->w, c->h, c->xo, c->yo, c->px, 0); }
        if (X94[fr].px) { seen++; cut += left_out("X94G", fr, X94[fr].w, X94[fr].h, X94[fr].xo, X94[fr].yo, X94[fr].px, 255, c->w, c->h, c->xo, c->yo, c->px, 0); }
    }
    for (int i = 0; genposes_have() && i < NFRAMES; i++) {
        const genpic *gp = genposes_pc(i);
        if (!gp || !gp->px || !P.f[i].px) continue;
        seen++;
        cut += left_out("GEN", i, gp->w, gp->h, gp->xo, gp->yo, gp->px, 0, P.f[i].w, P.f[i].h, P.f[i].xo, P.f[i].yo, P.f[i].px, 255);
    }
    printf("clip: %d of %d pictures leave out part of the frame they are drawn for\n", cut, seen);
    return cut;
}

int pcspr_gen_found(void) { return SDL_AtomicGet(&P.searched) && genposes_have(); }
void pcspr_ref_set(int on) { SDL_AtomicSet(&R.on, on ? 1 : 0); }
void pcspr_ref_phys_set(int on) { SDL_AtomicSet(&R.phys, on ? 1 : 0); }
void pcspr_logo_set(int on) { SDL_AtomicSet(&LGO.on, on < 0 ? 0 : on > 2 ? 2 : on); }
int pcspr_logos(void) { return LGO.L[0].have || LGO.L[1].have ? 1 + LGO.L[1].have : 0; }


/* ---- The layers (docs/PC_LAYERS.md) ----------------------------------------------------------------------------------------------
 * The cartridge's picture is the VDP's, back to front: the backdrop, plane B's low tiles (the rink: its ice, lines and crest), plane
 * A's low tiles, the low sprites (the last in the link order at the back), plane B's high tiles, plane A's high tiles (the near boards,
 * the face off and penalty windows, the PK / PP banner, the clock and score boxes; the window plane in its area), the high sprites.
 * Each of the PC's pictures goes in at the place the cartridge's own would have (the flag after the benches' men and the floors):
 *   the centre ice logo and line   plane B, the crest's cells: under every sprite and every high tile;
 *   a skater, goalie or net        his own sprite's place in the link order, at its priority;
 *   the referee                    a low sprite, in the link order by his depth among the PC's skaters;
 *   the anthem's flag box          over everything (the PC's text overlay).
 * Where a picture shows is the VDP's own answer: solid pieces covering the picture's whole box are put into a copy of the sprite table at
 * its place (the cartridge's sprites the PC's replace taken out), the lines drawn twice with the pieces in two colours, and where the two
 * differ the piece shows. Nothing of the PC's picture is cut to the shape of the cartridge's sprite: only what is in front of it covers it. */
static int free_tiles(const mdrt_vdp *v, uint16_t *out, int max);
static struct {
    const mdrt_vdp *src;
    mdrt_vdp v;                             /* the frame's VDP, palette 0's colours 14 and 15 the marks */
    uint8_t order[80];                      /* the sprite chain in link order */
    int n, total, cw, ch, ok;
    unsigned sat, tile;                     /* tile: cw x ch free tiles in a row, a piece's */
} LM;
static uint16_t lm_a[320 * 240], lm_b[320 * 240];

static void layer_begin(const mdrt_vdp *vdp)
{
    static uint16_t fr[2048];
    int h40 = mdrt_vdp_width(vdp) == 320;
    LM.ok = 0;
    LM.src = vdp;
    LM.sat = (unsigned)(mdrt_vdp_reg(vdp, 5) & (h40 ? 0x7E : 0x7F)) << 9;
    LM.total = h40 ? 80 : 64;
    LM.n = 0;
    for (int e = 0, k = 0; k < LM.total; k++) {          /* (as the VDP walks it) */
        LM.order[LM.n++] = (uint8_t)e;
        e = vdp->sat[e * 8 + 3] & 0x7F;
        if (!e || e >= LM.total) break;
    }
    int nf = free_tiles(vdp, fr, 2048);
    static const int shapes[4][2] = { { 4, 4 }, { 2, 4 }, { 1, 4 }, { 1, 1 } };   /* (the biggest piece the free tiles allow) */
    for (int s = 0; s < 4 && !LM.ok; s++) {
        int need = shapes[s][0] * shapes[s][1];
        for (int i = 0, run = 0; i < nf && !LM.ok; i++) {
            run = i && fr[i] == fr[i - 1] + 1 ? run + 1 : 1;
            if (run >= need) { LM.tile = fr[i - need + 1]; LM.cw = shapes[s][0]; LM.ch = shapes[s][1]; LM.ok = 1; }
        }
    }
    if (!LM.ok) { if (getenv("PCSPR_LOG")) fprintf(stderr, "pcspr: no free tiles for the layer masks\n"); return; }
    LM.v = *vdp;
    LM.v.s.cram[15] = 0x0E0E;
    LM.v.s.cram[14] = 0x00E0;
}

/* where a picture in the box x0, y0, w x h (screen pixels) shows when it is a sprite put into the link order just before entry `before`
 * (-1: after the last), at priority pri, with the entries drop[e] taken out: out[y * 320 + x] = 1 there, 0 elsewhere in the box (only
 * the box is written). 0 when it cannot be told (no free tiles, no room in the sprite table). */
static int layer_mask(const uint8_t *drop, int before, int pri, int x0, int y0, int w, int h, int sw, int sh, uint8_t *out)
{
    if (!LM.ok) return 0;
    int bx0 = x0 < 0 ? 0 : x0, by0 = y0 < 0 ? 0 : y0, bx1 = x0 + w > sw ? sw : x0 + w, by1 = y0 + h > sh ? sh : y0 + h;
    if (bx0 >= bx1 || by0 >= by1) return 0;
    const mdrt_vdp *v = LM.src;
    uint8_t ent[80][8];
    int m = 0, placed = 0, pw = LM.cw * 8, ph = LM.ch * 8;
    for (int k = 0; k <= LM.n; k++) {
        int e = k < LM.n ? LM.order[k] : -1;
        if (!placed && (e == before || e < 0)) {          /* the pieces: from the box's on screen corner, so no piece is at X 0 (the VDP's line mask) */
            placed = 1;
            for (int y = by0; y < by1; y += ph)
                for (int x = bx0; x < bx1; x += pw) {
                    if (m >= LM.total) return 0;
                    uint8_t *a = ent[m++];
                    a[0] = (uint8_t)((y + 128) >> 8); a[1] = (uint8_t)(y + 128); a[2] = (uint8_t)((LM.cw - 1) << 2 | (LM.ch - 1)); a[3] = 0;
                    a[4] = (uint8_t)((pri ? 0x80 : 0) | LM.tile >> 8); a[5] = (uint8_t)LM.tile;
                    a[6] = (uint8_t)((x + 128) >> 8); a[7] = (uint8_t)(x + 128);
                }
        }
        if (e < 0) break;
        if (drop && drop[e]) continue;
        if (m >= LM.total) return 0;
        memcpy(ent[m], v->sat + e * 8, 4);
        memcpy(ent[m] + 4, v->s.vram + ((LM.sat + (unsigned)e * 8 + 4) & 0xFFFF), 4);
        m++;
    }
    for (int j = 0; j < m; j++) {
        ent[j][3] = (uint8_t)(j + 1 < m ? j + 1 : 0);
        for (int b = 0; b < 8; b++) LM.v.s.vram[(LM.sat + (unsigned)j * 8 + (unsigned)b) & 0xFFFF] = ent[j][b];
        memcpy(LM.v.sat + j * 8, ent[j], 4);
    }
    size_t tb = (size_t)LM.cw * (size_t)LM.ch * 32;
    memset(LM.v.s.vram + LM.tile * 32, 0xFF, tb);
    mdrt_vdp_render_lines(&LM.v, lm_a, 320, by0, by1);
    memset(LM.v.s.vram + LM.tile * 32, 0xEE, tb);
    mdrt_vdp_render_lines(&LM.v, lm_b, 320, by0, by1);
    for (int y = by0; y < by1; y++)
        for (int x = bx0; x < bx1; x++) out[y * 320 + x] = lm_a[y * 320 + x] != lm_b[y * 320 + x];
    return 1;
}

/* the entry after the last of a listed sprite's in the link order (-1: none) */
static int entry_after(const shown *s)
{
    int last = s->first + s->count - 1;
    for (int k = 0; k + 1 < LM.n; k++) if (LM.order[k] == last) return LM.order[k + 1];
    return -1;
}

/* the referee, a low sprite at `before` in the link order (the cartridge's sprites drop[] taken out: the PC's skaters, which are drawn
 * after him where they are nearer). A dither of the cartridge's high tiles over the ice (the boards' corners) would speckle him: a pixel
 * with most of its neighbours showing shows. */
/* a picture in the cartridge's style (genposes.c) at (x0, y0), its colours colour RAM's as the picture shows them (the fade, white ice),
 * a team's line 2 the visitors' line 3; only where mask (320 a row) lets it show */
static const mdrt_vdp *gen_vdp;
static uint8_t layers_mask[320 * 240];                     /* (pclayers_drawn's: below) */
static int layers_masked;
static void gen_blit(const genpic *gp, int x0, int y0, int flip, int away, const uint8_t *mask, uint32_t *pic, int w, int h, int pitch)
{
    if (!gen_vdp) return;
    for (int y = 0; y < gp->h; y++)
        for (int x = 0; x < gp->w; x++) {
            int v = gp->px[y * gp->w + (flip ? gp->w - 1 - x : x)];
            if (!v) continue;
            int px_ = x0 + x, py = y0 + y;
            if (px_ < 0 || px_ >= w || py < 0 || py >= h || (mask && !mask[py * 320 + px_])) continue;
            if (away && v >= 32 && v < 48) v += 16;
            pic[(long)py * pitch + px_] = pclayers_rgb(gen_vdp, v);
            if (w <= 320) layers_mask[py * 320 + px_] = 1, layers_masked = 1;
        }
}
/* the referee's picture in the cartridge's style: his PC frame's redraw, or (the few the backport left to a cartridge look-alike, a
 * skater's) the nearest of his own frames of the same direction: the 5 of a glide / skate (650 ...), the 3 of a fall (787 ...) */
static int gen_ref_num(int fr)
{
    if (genposes_pc(fr)) return fr;
    int lo = fr, hi = fr;
    if (fr >= 650 && fr < 690) lo = 650 + (fr - 650) / 5 * 5, hi = lo + 4;
    else if (fr >= 787 && fr < 811) lo = 787 + (fr - 787) / 3 * 3, hi = lo + 2;
    for (int d = 1; d <= 4; d++) {
        if (fr - d >= lo && genposes_pc(fr - d)) return fr - d;
        if (fr + d <= hi && genposes_pc(fr + d)) return fr + d;
    }
    return -1;
}
static const genpic *gen_ref(int fr)
{
    int k = gen_ref_num(fr);
    if (k < 0 && !gen_missing[fr]++ && getenv("PCPOSES_LOG")) fprintf(stderr, "PC poses: no picture for the referee's NHL 95 PC frame %d\n", fr);
    return k >= 0 ? genposes_pc(k) : NULL;
}

static void ref_draw(uint32_t *pic, int w, int h, int pitch, const uint8_t *drop, int before)
{
    if (!ref_on() || !R.valid) return;
    int fr = ref_frame();
    if (gen_mode() && fr >= 0 && fr < NFRAMES) {                 /* (the cartridge's style: his redrawn frames, genposes.c) */
        const genpic *gp = gen_ref(fr);
        if (gp) {
            int x0 = R.sx - 128 - gp->xo, y0 = R.sy - 128 - gp->yo;
            static uint8_t gm_[320 * 240];
            if (!layer_mask(drop, before, 0, x0, y0, gp->w, gp->h, w, h, gm_)) return;
            gen_blit(gp, x0, y0, 0, 0, gm_, pic, w, h, pitch);
            return;
        }
    }
    if (fr < 0 || fr >= NFRAMES || !P.f[fr].px) return;
    const spr *s = &P.f[fr];
    const uint8_t *rec = P.team[0][9];
    int x0 = R.sx - 128 - s->xo, y0 = R.sy - 128 - s->yo;
    static uint8_t m[320 * 240];
    if (!layer_mask(drop, before, 0, x0, y0, s->w, s->h, w, h, m)) return;
    if (getenv("PCREF_LOG")) fprintf(stderr, "refdraw: frame %d at %d,%d size %dx%d before %d\n", fr, x0, y0, s->w, s->h, before);
    for (int y = 0; y < s->h; y++)
        for (int x = 0; x < s->w; x++) {
            int v = s->px[y * s->w + x];
            if (v == 255) continue;
            int px_ = x0 + x, py = y0 + y;
            if (px_ < 0 || px_ >= w || py < 0 || py >= h) continue;
            if (!m[py * 320 + px_]) {
                int near = 0;
                for (int dy = -1; dy <= 1; dy++)
                    for (int dx = -1; dx <= 1; dx++) {
                        int qx = px_ + dx, qy = py + dy;
                        if ((dx || dy) && qx >= x0 && qx < x0 + s->w && qx >= 0 && qx < w && qy >= y0 && qy < y0 + s->h && qy >= 0 && qy < h) near += m[qy * 320 + qx];
                    }
                if (near < 4) continue;                              /* (a straight edge has 3 over it at most) */
            }
            int r = v < 0x80 ? rec[192 + v] : rec[320 + v - 0x80];
            pic[(long)py * pitch + px_] = fadec(0xFF000000u | (uint32_t)P.pal[r][0] << 16 | (uint32_t)P.pal[r][1] << 8 | P.pal[r][2]);
        }
}

/* NHL 95 PC's Stanley Cup presenter (RULE_CUP, mods/cup.c): DrawRinkObjects (61862) draws him with the rink's objects, under every
 * sprite, unmirrored, in the home team's remap (DrawFrameSprite's 0) */
static void pres_draw(const int *pres, uint32_t *pic, int w, int h, int pitch, const uint8_t *drop)
{
    int fr = pres[0];
    if (gen_mode() && fr >= 0 && fr < NFRAMES && genposes_pc(fr)) {   /* (the cartridge's style: his redrawn frames, genposes.c) */
        const genpic *gp = genposes_pc(fr);
        int x0 = pres[1] - 128 - gp->xo, y0 = pres[2] - 128 - gp->yo;
        static uint8_t gm_[320 * 240];
        if (!layer_mask(drop, -1, 0, x0, y0, gp->w, gp->h, w, h, gm_)) return;
        gen_blit(gp, x0, y0, 0, 0, gm_, pic, w, h, pitch);
        return;
    }
    if (fr < 0 || fr >= NFRAMES || !P.f[fr].px) return;
    const spr *s = &P.f[fr];
    uint8_t pal[256][3];
    const uint8_t *rec = team_colours(0, pal);
    int x0 = pres[1] - 128 - s->xo, y0 = pres[2] - 128 - s->yo;
    static uint8_t m[320 * 240];
    if (!layer_mask(drop, -1, 0, x0, y0, s->w, s->h, w, h, m)) return;
    for (int y = 0; y < s->h; y++)
        for (int x = 0; x < s->w; x++) {
            int v = s->px[y * s->w + x];
            if (v == 255) continue;
            int px_ = x0 + x, py = y0 + y;
            if (px_ < 0 || px_ >= w || py < 0 || py >= h || !m[py * 320 + px_]) continue;
            int r = rec[192 + v];
            pic[(long)py * pitch + px_] = fadec(0xFF000000u | (uint32_t)pal[r][0] << 16 | (uint32_t)pal[r][1] << 8 | pal[r][2]);
        }
}

/* the first of the 24 crest tiles the cartridge draws at centre ice for team t: found in the VDP's memory by their pixels (the 24 tiles
 * LoadHomeTeamGfx puts there: the team's centre ice by its roster table, the cartridge's or a roster set's own; a roster set has no
 * TeamGfxList in team order, so not through RS(TeamGfxList)) */
static int find_crest(const mdrt_vdp *v, int team)
{
    static uint8_t tiles[24 * 32];
    struct romsrc rs;
    romsrc_game(&rs);
    if (team < 0 || team >= ROSTERS_MAX || art_tiles(&rs, rosters_team((uint16_t)team)->ice + 8, tiles, 24) != 24) return -1;
    for (unsigned a = 0; a + 24 * 32 <= 0x10000; a += 32)
        if (!memcmp(v->s.vram + a, tiles, 24 * 32)) return (int)(a / 32);
    return -1;
}

static int find3d_visible(void) { int16_t x = 0, y = 0; find3d(&x, &y, 0); return y != 0x4E20; }

static void logo_why(int why, const char *text)
{
    static int said;
    if (said & (1 << why)) return;
    said |= 1 << why;
    fprintf(stderr, "Centre ice logo: %s\n", text);
}

/* a pixel of the tile of plane map entry e: its colour number (0 clear) */
static int tile_px(const mdrt_vdp *v, uint16_t e, int x, int y)
{
    if (e & 0x0800) x = 7 - x;
    if (e & 0x1000) y = 7 - y;
    uint8_t b = v->s.vram[((uint32_t)(e & 0x7FF) << 5) + (uint32_t)(y << 2) + (uint32_t)(x >> 1)];
    return (x & 1) ? (b & 0xF) : (b >> 4);
}

/* where the crest is in the planes: the cells of plane A (0) or B (1) whose tile is one of the crest's, in plane pixels (x0, y0 the top
 * left, x1, y1 past the bottom right; past the plane's right or bottom edge when the crest runs round it); 0 when no cell has one.
 * The cartridge streams the rink's rows into a plane shorter than the rink as it scrolls: near the screen's top or bottom edge the
 * crest's rows off the screen are the far end of the rink's, and only part of the crest is in the plane. Once the whole crest has
 * been seen (with a row of the rink in view past each of its edges, so none of its rows can be one the cartridge has written over), its
 * layout is kept (LC: the cell of each of its 24 tiles, and the centre line's rows in it), and from then on the crest's place is the
 * one the cells still in the plane give by that layout: full is the whole crest's, c only the part still in the plane. Returns 2 when
 * part of the crest is gone (full by the layout kept), else 1 (c and full the same). Only the VDP's state and the frames shown before
 * go in: the picture only, nothing of the game's */
struct crest_at { int plane, x0, y0, x1, y1, pw, ph; uint32_t table; };
static struct {
    int ok, crest, plane, pw, ph, cw, ch, n; uint32_t table;
    signed char dx[24], dy[24];              /* (each tile's cell from the crest's top left; -1: not in it, or in it twice) */
    int line, ly0, ly1, bl, b0, b1;           /* (the centre line's rows, from the crest's top: the red at 5 cells left of it, and its edges) */
    int at, ox, oy;                           /* (where the crest was last seen in the plane, by its layout: its top left in plane pixels) */
    int sy_ok, sy; uint16_t sy_at;            /* (its middle's row on the screen then, and the frame (Vcount)) */
} LC;
static int crest_cells(const mdrt_vdp *v, int crest, struct crest_at *c, struct crest_at *full)
{
    static const int cells[4] = { 32, 64, 32, 128 };
    int w = cells[v->s.reg[16] & 3], h = cells[(v->s.reg[16] >> 4) & 3];
    if (LC.ok && LC.crest != crest) LC.ok = 0;
    for (int plane = 1; plane >= 0; plane--) {
        uint32_t table = plane ? (uint32_t)(v->s.reg[4] & 7) << 13 : (uint32_t)(v->s.reg[2] & 0x38) << 10;
        int cx0 = 1 << 20, cy0 = 1 << 20, cx1 = -1, cy1 = -1, cn = 0;
        static short ck[512], cr[512], ct[512];
        for (int r = 0; r < h; r++)
            for (int k = 0; k < w; k++) {
                uint32_t a = (table + (uint32_t)((r * w + k) << 1)) & 0xFFFE;
                int t = (v->s.vram[a] << 8 | v->s.vram[a + 1]) & 0x7FF;
                if (t < crest || t >= crest + 24) continue;
                if (cn < 512) { ck[cn] = (short)k; cr[cn] = (short)r; ct[cn] = (short)(t - crest); }
                cn++;
                if (k < cx0) cx0 = k;
                if (k > cx1) cx1 = k;
                if (r < cy0) cy0 = r;
                if (r > cy1) cy1 = r;
            }
        if (!cn) continue;
        if (LC.ok && LC.plane == plane && LC.table == table && LC.pw == w * 8 && LC.ph == h * 8 && cn <= 512) {
            int bo = -1, bv = 0;                                       /* (the crest's top left the most cells give by the layout) */
            for (int i = 0; i < cn; i++) {
                if (LC.dx[ct[i]] < 0) continue;
                int o = ((cr[i] - LC.dy[ct[i]]) & (h - 1)) * w + ((ck[i] - LC.dx[ct[i]]) & (w - 1)), n = 0;
                if (o == bo) continue;
                for (int j = 0; j < cn; j++)
                    n += LC.dx[ct[j]] >= 0 && (((cr[j] - LC.dy[ct[j]]) & (h - 1)) * w + ((ck[j] - LC.dx[ct[j]]) & (w - 1))) == o;
                if (n > bv) { bv = n; bo = o; }
            }
            if (bv) {
                int ox = bo % w, oy = bo / w, x0 = 1 << 20, y0 = 1 << 20, x1 = -1, y1 = -1, in = 0;
                for (int i = 0; i < cn; i++) {                         /* (the cells of this crest: in its layout's box from there) */
                    int dx = (ck[i] - ox) & (w - 1), dy = (cr[i] - oy) & (h - 1);
                    if (dx >= LC.cw || dy >= LC.ch) continue;
                    in++;
                    if (dx < x0) x0 = dx;
                    if (dx > x1) x1 = dx;
                    if (dy < y0) y0 = dy;
                    if (dy > y1) y1 = dy;
                }
                *full = (struct crest_at){ plane, ox * 8, oy * 8, (ox + LC.cw) * 8, (oy + LC.ch) * 8, w * 8, h * 8, table };
                *c = (struct crest_at){ plane, (ox + x0) * 8, (oy + y0) * 8, (ox + x1 + 1) * 8, (oy + y1 + 1) * 8, w * 8, h * 8, table };
                return in == LC.n && x0 == 0 && y0 == 0 && x1 == LC.cw - 1 && y1 == LC.ch - 1 ? 1 : 2;
            }
        }
        if (cn < 12 || cx1 - cx0 >= w / 2 || cy1 - cy0 >= h / 2) continue;   /* (none, a stray tile of another screen, or not one crest: wrapped round the plane) */
        *c = *full = (struct crest_at){ plane, cx0 * 8, cy0 * 8, (cx1 + 1) * 8, (cy1 + 1) * 8, w * 8, h * 8, table };
        return 1;
    }
    return 0;
}

/* the crest's layout kept (LC) from the whole crest c in the plane, seen with a row of the rink past each of its edges on the screen
 * (vs, hsv the plane's scroll there; w, h the screen's): its tiles' cells. 1 when kept (logo_draw then keeps the line's rows) */
static int crest_keep(const mdrt_vdp *v, int crest, const struct crest_at *c, int vs, int hsv, int w, int h)
{
    int top = ((c->y0 - 8 - vs) & (c->ph - 1)), left = ((c->x0 - 8 + hsv) & (c->pw - 1));
    if (top >= h / 2 + c->ph / 2) top -= c->ph;
    if (left >= w / 2 + c->pw / 2) left -= c->pw;
    if (top < 0 || top + c->y1 - c->y0 + 16 > h || left < 0 || left + c->x1 - c->x0 + 16 > w) return 0;
    int cw = c->pw / 8, ch = c->ph / 8, n = 0;
    memset(LC.dx, -1, sizeof LC.dx);
    memset(LC.dy, -1, sizeof LC.dy);
    static unsigned char seen[24];
    memset(seen, 0, sizeof seen);
    for (int r = c->y0 / 8; r < c->y1 / 8; r++)
        for (int q = c->x0 / 8; q < c->x1 / 8; q++) {
            uint32_t a = (c->table + (uint32_t)(((r & (ch - 1)) * cw + (q & (cw - 1))) << 1)) & 0xFFFE;
            int t = ((v->s.vram[a] << 8 | v->s.vram[a + 1]) & 0x7FF) - crest;
            if (t < 0 || t >= 24) continue;
            n++;
            if (seen[t]++) { LC.dx[t] = LC.dy[t] = -1; continue; }   /* (a tile the crest has twice says nothing of where it is) */
            LC.dx[t] = (signed char)(q - c->x0 / 8);
            LC.dy[t] = (signed char)(r - c->y0 / 8);
        }
    LC.ok = 1; LC.crest = crest; LC.plane = c->plane; LC.table = c->table; LC.pw = c->pw; LC.ph = c->ph;
    LC.cw = (c->x1 - c->x0) / 8; LC.ch = (c->y1 - c->y0) / 8; LC.n = n;
    return 1;
}

/* pixel x, y of the tile of plane map entry e: the centre line's red (is_red), or its pink edge rows (is_pink: red over green and blue, not white) */
static unsigned px_colour(const mdrt_vdp *v, uint16_t e, int x, int y, int *c) { *c = tile_px(v, e, x, y); return *c ? v->s.cram[((e >> 13) & 3) * 16 + *c] : 0; }
static int is_red(const mdrt_vdp *v, uint16_t e, int x, int y)
{
    int c;
    unsigned u = px_colour(v, e, x, y, &c);
    return c && (u & 0xE) >= 0xA && (u >> 4 & 0xE) <= 6 && (u >> 8 & 0xE) <= 6;
}
static int is_pink(const mdrt_vdp *v, uint16_t e, int x, int y)
{
    int c;
    unsigned u = px_colour(v, e, x, y, &c);
    return c && (u & 0xE) >= 0x8 && (u & 0xE) > (u >> 4 & 0xE) + 2 && (u & 0xE) > (u >> 8 & 0xE) + 2;
}

/* tiles of the VDP's memory nothing shows: no plane, window or sprite uses them and no table is over them (at most max, into out) */
static int free_tiles(const mdrt_vdp *v, uint16_t *out, int max)
{
    static uint8_t used[2048];
    memset(used, 0, sizeof used);
    static const int cells[4] = { 32, 64, 32, 128 };
    int w = cells[v->s.reg[16] & 3], h = cells[(v->s.reg[16] >> 4) & 3], h40 = mdrt_vdp_width(v) == 320;
    uint32_t tab[3] = { (uint32_t)(v->s.reg[2] & 0x38) << 10, (uint32_t)(v->s.reg[4] & 7) << 13, (uint32_t)(v->s.reg[3] & (h40 ? 0x3C : 0x3E)) << 10 };
    int tn[3] = { w * h, w * h, h40 ? 64 * 32 : 32 * 32 };
    for (int t = 0; t < 3; t++) {
        for (int i = 0; i < tn[t]; i++) {
            uint32_t a = (tab[t] + (uint32_t)(i << 1)) & 0xFFFE;
            used[(v->s.vram[a] << 8 | v->s.vram[a + 1]) & 0x7FF] = 1;
        }
        for (uint32_t a = tab[t]; a < tab[t] + (uint32_t)tn[t] * 2 && a < 0x10000; a += 32) used[a >> 5] = 1;
    }
    uint32_t sat = (uint32_t)(v->s.reg[5] & (h40 ? 0x7E : 0x7F)) << 9, hs = (uint32_t)(v->s.reg[13] & 0x3F) << 10;
    for (uint32_t a = sat; a < sat + 640 && a < 0x10000; a += 32) used[a >> 5] = 1;
    for (uint32_t a = hs; a < hs + 1024 && a < 0x10000; a += 32) used[a >> 5] = 1;
    for (int k = 0, e = 0; k < 80; k++) {
        const uint8_t *q = v->s.vram + ((sat + (uint32_t)e * 8) & 0xFFFF);
        int t0 = (q[4] << 8 | q[5]) & 0x7FF, n = (((q[2] >> 2) & 3) + 1) * ((q[2] & 3) + 1);
        for (int i = 0; i < n; i++) used[(t0 + i) & 0x7FF] = 1;
        e = q[3] & 0x7F;
        if (!e) break;
    }
    int n = 0;
    for (int t = 1; t < 2048 && n < max; t++) if (!used[t]) out[n++] = (uint16_t)t;
    return n;
}

/* the rows of logo k's own centre line: the rows red at both its edges (a0..a1; -1 with none) */
static void logo_line_rows(const struct lset *LS, int k, const uint8_t (*lp)[3], int *a0, int *a1)
{
    int lw = LS->t[k].w, lh = LS->t[k].h;
    *a0 = *a1 = -1;
    for (int y = 0; y < lh; y++) {
        int c0 = LS->t[k].idx[y * lw], c1 = LS->t[k].idx[y * lw + lw - 1];
        if (c0 != 255 && c1 != 255 && lp[c0][0] > 150 && lp[c0][1] < 120 && lp[c1][0] > 150 && lp[c1][1] < 120) { if (*a0 < 0) *a0 = y; *a1 = y; }
    }
}

/* how many of logo k's columns from one edge (side 0 the left) are its line and only its line, up to 8: in the line's rows (a0..a1)
 * not all clear, the rows just over and under clear (its rounded end, the edge's column, may be clear in some). b, n: the columns of
 * it red its whole height, next to each other (b the one nearest the edge) */
static int logo_line_run(const struct lset *LS, int k, const uint8_t (*lp)[3], int side, int a0, int a1, int *b, int *n)
{
    int lw = LS->t[k].w, lh = LS->t[k].h, run = 0, done = 0, rows = a1 - a0 + 1;
    const uint8_t *ix = LS->t[k].idx;
    *b = -1; *n = 0;
    for (; run < lw && run < 8; run++) {
        int x = side ? lw - 1 - run : run, set = 0, red = 0;
        for (int y = a0; y <= a1; y++) {
            int c = ix[y * lw + x];
            set += c != 255;
            red += c != 255 && lp[c][0] > 150 && lp[c][1] < 120;
        }
        int over = a0 > 0 && ix[(a0 - 1) * lw + x] != 255, under = a1 + 1 < lh && ix[(a1 + 1) * lw + x] != 255;
        if (!set || over || under || (set < rows && run > 0)) break;   /* (past the line: a gap, the picture over or under it, its other end) */
        if (red == rows && !done) { if (*b < 0) *b = x; ++*n; }
        else if (*n) done = 1;                                          /* (the picture's edge pixels on the line: the red ends) */
    }
    return run;
}

/* the cartridge's crest at centre ice taken out of the picture and NHL 95 PC's logo of the home team put in its place, over only the
 * rink: under the windows, the scoreboard and the players as the crest was. vdp: the VDP as it drew the picture, less the cartridge
 * sprites the PC's skaters replace; px its picture (pitch_px apart). Everything is from that VDP state, the same scroll and plane
 * map the picture was drawn with, so the logo moves with the rink to the pixel: the crest's cells in the plane map, put on the
 * screen by the plane's scroll. The crest's cells are given the tile left of them in their row (the ice, or the red centre line,
 * which the crest's tiles bake in) and the picture drawn again: the line runs on under the logo, drawn by the VDP itself. Called
 * before the PC's players are drawn. */
static void logo_draw(const mdrt_vdp *vdp, const uint16_t *px, int pitch_px, uint32_t *pic, int w, int h, int pitch, const uint8_t *drop)
{
    int mode = SDL_AtomicGet(&LGO.on);
    if (!mode) return;
    if (!LGO.L[0].have && !LGO.L[1].have) { logo_why(0, "no NHL 95 PC logos (RINK.PAL, <team>.MAP / .TIL) on the disc image or beside the program"); return; }
    if (mode == 2 && !LGO.L[1].have) logo_why(1, "no NHL 94 PC files (RINKPAL.QPP, <team>.MAP / .TIL) in NHL94PC beside the program or NHL94PC_DIR: NHL 95 PC's shown");
    int team = team_struct(0)->tmteam, art = rosters_art((uint16_t)team);
    if (art < 0 || art >= 28 || logo_of_art[art] < 0) { logo_why(2, "the home team has no PC logo (an All-Star team): the cartridge's crest shown"); return; }
    int k = logo_of_art[art];
    const struct lset *LS = (mode == 2 || !LGO.L[0].have) && LGO.L[1].have && LGO.L[1].t[k].idx ? &LGO.L[1] : &LGO.L[0];   /* (94 falls back to 95 where it has no such logo) */
    if (!LS->t[k].idx) { logo_why(3, "the PC files have no logo of the home team: the cartridge's crest shown"); return; }
    if (LGO.seen != team) LC.ok = LC.sy_ok = 0;                          /* (another team's crest: its layout seen again) */
    if (LGO.crest < 0 || !(g.Vcount & 63) || LGO.seen != team) { LGO.crest = find_crest(vdp, team); LGO.seen = team; }
    int log = getenv("PCLOGO_LOG") && (!(g.Vcount & 63) || getenv("PCLOGO_LOG")[0] == '2');
    if (log) fprintf(stderr, "logo? frame %u team %d art %d crest %d\n", (unsigned)g.Vcount, team, art, LGO.crest);
    if (LGO.crest < 0) { if (find3d_visible()) logo_why(4, "the cartridge's crest was not found in the VDP's memory: the cartridge's crest shown"); return; }
    struct crest_at C, F;
    int got = crest_cells(vdp, LGO.crest, &C, &F);
    if (!got && LC.ok && LC.at) {                                    /* (none of its cells left: its rows all written over, off the screen,
                                                                      * while the logo, taller than the crest, still shows: where it was) */
        static const int cells[4] = { 32, 64, 32, 128 };
        int pw = cells[vdp->s.reg[16] & 3] * 8, ph = cells[(vdp->s.reg[16] >> 4) & 3] * 8, vs0 = vdp->s.vsram[LC.plane] & 0x7FF, off = 1;
        uint32_t table = LC.plane ? (uint32_t)(vdp->s.reg[4] & 7) << 13 : (uint32_t)(vdp->s.reg[2] & 0x38) << 10;
        for (int y = LC.oy; y < LC.oy + LC.ch * 8 && off; y++) off = ((y - vs0) & (ph - 1)) >= h;
        if (off && pw == LC.pw && ph == LC.ph && table == LC.table) {
            F = (struct crest_at){ LC.plane, LC.ox, LC.oy, LC.ox + LC.cw * 8, LC.oy + LC.ch * 8, pw, ph, table };
            C = F; C.y1 = C.y0; got = 2;                             /* (none of its rows the crest's: none changed) */
        }
    }
    LC.at = got && LC.ok && F.plane == LC.plane && F.table == LC.table;
    if (!got) return;                                                /* (the crest is in no plane's map: not on the rink in view) */
    /* the crest's middle on the screen, by the plane's scroll as the VDP draws it (vertical: the whole screen's; horizontal: the
     * line's, the crest's middle line): the whole crest's, by its layout when part of it is gone, so the logo stays on the rink to
     * the pixel as the crest scrolls off the screen */
    int vs = vdp->s.vsram[F.plane] & 0x7FF;
    int sy = ((F.y0 + F.y1) / 2 - vs) & (F.ph - 1);
    /* (the plane is 256 high and the screen 224: a crest off the screen is as far off its top as off its bottom in the plane. Which:
     * the side of it the cartridge has written over is the one away from the screen (its top gone: above the screen, its bottom
     * gone: below); all of it there or none, the side nearer where it was the frame before (the camera moves a few pixels a
     * frame); with none, the nearer edge) */
    if (got == 2 && C.y1 > C.y0 && C.y0 > F.y0 && C.y1 == F.y1) { if (sy >= h / 2) sy -= F.ph; }
    else if (got == 2 && C.y1 > C.y0 && C.y0 == F.y0 && C.y1 < F.y1) { if (sy < h / 2) sy += F.ph; }
    else if (LC.sy_ok && (uint16_t)(g.Vcount - LC.sy_at) <= 2) { if (abs(sy - F.ph - LC.sy) < abs(sy - LC.sy)) sy -= F.ph; }
    else if (sy >= h / 2 + F.ph / 2) sy -= F.ph;
    LC.sy = sy; LC.sy_at = (uint16_t)g.Vcount; LC.sy_ok = 1;
    int hl = sy < 0 ? 0 : sy >= h ? h - 1 : sy;
    if ((vdp->s.reg[11] & 3) == 2) hl &= ~7;
    else if ((vdp->s.reg[11] & 3) != 3) hl = 0;
    uint32_t hs = ((uint32_t)(vdp->s.reg[13] & 0x3F) << 10) + (uint32_t)(hl << 2) + (F.plane ? 2u : 0u);
    int hsv = (vdp->s.vram[hs & 0xFFFE] << 8 | vdp->s.vram[(hs & 0xFFFE) + 1]) & 0x3FF;
    if (hsv & 0x200) hsv -= 0x400;
    int sx = ((F.x0 + F.x1) / 2 + hsv) & (F.pw - 1);
    if (sx >= w / 2 + F.pw / 2) sx -= F.pw;
    int keep = got == 1 && crest_keep(vdp, LGO.crest, &F, vs, hsv, w, h), part = got == 2;
    if (part) { C.x0 = F.x0; C.x1 = F.x1; }                         /* (C: the crest's rows still in the plane, the only ones changed below;
                                                                      * the others are the rink past the screen's edge now, some of them in view) */
    int ch = C.ph / 8;
#define ROW_OURS(y) (!part || ((y) >= C.y0 && (y) < C.y1))          /* (a row of the plane still the crest's: not one written over) */
    static mdrt_vdp sc;
    static uint16_t blank[320 * 240];
    static uint8_t shows[320 * 240];
    sc = *vdp;
    int cw = C.pw / 8;
    for (int r = C.y0 / 8; r < C.y1 / 8; r++)                        /* (each crest cell: the first cell left of it in the row that is not the crest's) */
        for (int q = C.x0 / 8; q < C.x1 / 8; q++) {
            uint32_t a = (C.table + (uint32_t)(((r & (ch - 1)) * cw + (q & (cw - 1))) << 1)) & 0xFFFE;
            int t = (vdp->s.vram[a] << 8 | vdp->s.vram[a + 1]) & 0x7FF;
            if (t < LGO.crest || t >= LGO.crest + 24) continue;
            uint32_t from = a;
            for (int l = 1; l <= cw; l++) {
                uint32_t b2 = (C.table + (uint32_t)(((r & (ch - 1)) * cw + ((q - l) & (cw - 1))) << 1)) & 0xFFFE;
                int t2 = (vdp->s.vram[b2] << 8 | vdp->s.vram[b2 + 1]) & 0x7FF;
                if (t2 < LGO.crest || t2 >= LGO.crest + 24) { from = b2; break; }
            }
            sc.s.vram[a] = vdp->s.vram[from];
            sc.s.vram[a + 1] = vdp->s.vram[from + 1];
        }
    /* the red centre line: the cartridge's stops short of its crest (the crest is over it), the PC's logo is narrower. A row of cells
     * whose cell 5 left of the crest has the line's red runs it on to 5 right of it, over the cells with no red (the ice and the
     * crest's); the cells the line has (where the circle crosses it) stay. Under the PC's logo itself (its columns, its rows) the
     * cells are plain ice: the logo brings its own centre line and dot, as on the PC, and none of the cartridge's line, its pink
     * edge rows or its dot shows through the logo's clear pixels */
    int lw = LS->t[k].w, lh = LS->t[k].h;
    int ly0 = 1 << 20, ly1 = -1;                                       /* (the line's rows in the plane: its red and its pink edges) */
    for (int r = C.y0 / 8; r < C.y1 / 8; r++) {
        uint32_t a = (C.table + (uint32_t)(((r & (ch - 1)) * cw + ((C.x0 / 8 - 5) & (cw - 1))) << 1)) & 0xFFFE;
        uint16_t e = (uint16_t)(sc.s.vram[a] << 8 | sc.s.vram[a + 1]);
        int red = 0;
        for (int i = 0; i < 64; i++) red += is_red(&sc, e, i & 7, i >> 3);
        if (red < 4) continue;
        for (int y = 0; y < 8; y++) {
            int n = 0, pink = 0;
            for (int x = 0; x < 8; x++) { n += is_red(&sc, e, x, y); pink += is_pink(&sc, e, x, y); }
            if (n >= 2 || pink >= 2) { if (r * 8 + y < ly0) ly0 = r * 8 + y; if (r * 8 + y > ly1) ly1 = r * 8 + y; }
        }
    }
    if (keep || LC.at) { LC.ox = F.x0; LC.oy = F.y0; LC.at = LC.ok; }
    if (keep) { LC.line = ly1 >= 0; LC.ly0 = ly0 - C.y0; LC.ly1 = ly1 - C.y0; }
    if (part) { ly0 = LC.line ? F.y0 + LC.ly0 : 1 << 20; ly1 = LC.line ? F.y0 + LC.ly1 : -1; }   /* (the line's rows as the whole crest had them) */
    const uint8_t (*lp)[3] = LS == &LGO.L[0] && SDL_AtomicGet(&P.found) ? P.pal : LS->pal;
    int a0, a1;                                                        /* (the logo's own centre line: the rows red at both its edges) */
    logo_line_rows(LS, k, lp, &a0, &a1);
    /* the columns of the logo's line repeated out from its edges (patk: the logo they are from, pat0 the first, patn how many): its own
     * 8 at each edge when the line runs that far clear of the rest of it. A logo whose picture comes closer to its edge than that
     * (NHL 94 PC's Rangers, Islanders, Maple Leafs, Lightning ...: a short stub of line, or none clear) has the set's line: the 8 at
     * that edge of the first logo of the set that has them, the same line in every NHL 94 PC logo (red, a light dash); with none, its
     * stub's red columns */
    int patk[2] = { k, k }, pat0[2] = { 0, lw - 8 }, patn[2] = { 8, 8 };
    for (int side = 0; side < 2 && a0 >= 0; side++) {
        int b, n;
        if (logo_line_run(LS, k, lp, side, a0, a1, &b, &n) >= 8) continue;
        int k2 = 0, r0 = 0, r1 = 0;
        for (; k2 < NLOGOS; k2++)
            if (LS->t[k2].idx && (logo_line_rows(LS, k2, lp, &r0, &r1), r0 >= 0) && r1 - r0 == a1 - a0) {
                int b2, n2;
                if (logo_line_run(LS, k2, lp, side, r0, r1, &b2, &n2) >= 8) break;
            }
        if (k2 < NLOGOS) { patk[side] = k2; pat0[side] = side ? LS->t[k2].w - 8 : 0; continue; }
        if (n) { patn[side] = n; pat0[side] = side ? b - n + 1 : b; }   /* (no logo of the set has it: the stub's red) */
    }
    int pa0[2] = { a0, a0 };                                           /* (the line's first row in each side's logo) */
    for (int side = 0; side < 2; side++) if (patk[side] != k) { int r1; logo_line_rows(LS, patk[side], lp, &pa0[side], &r1); }
    /* the logo in the plane: its middle column the crest's, its line on the cartridge's line (else its middle the crest's) */
    int pmx = (F.x0 + F.x1) / 2, px0 = pmx - lw / 2, py0 = ly1 >= 0 && a0 >= 0 ? (ly0 + ly1 + 1) / 2 - (a0 + a1 + 1) / 2 : (F.y0 + F.y1) / 2 - lh / 2;
    uint16_t ice = 0;                                                  /* (a cell of plain ice: one colour, the crest's neighbours give one) */
    int have_ice = 0;
    for (int r = C.y0 / 8; r < C.y1 / 8 && !have_ice; r++)
        for (int q = C.x0 / 8 - 1; q >= C.x0 / 8 - 3 && !have_ice; q--) {
            uint32_t a = (C.table + (uint32_t)(((r & (ch - 1)) * cw + (q & (cw - 1))) << 1)) & 0xFFFE;
            uint16_t e = (uint16_t)(sc.s.vram[a] << 8 | sc.s.vram[a + 1]);
            int c0 = tile_px(&sc, e, 0, 0), same = 1;
            for (int i = 1; i < 64 && same; i++) same = tile_px(&sc, e, i & 7, i >> 3) == c0;
            if (same) { ice = e; have_ice = 1; }
        }
    for (int r = C.y0 / 8; r < C.y1 / 8; r++) {
        uint16_t run = 0;
        for (int q = C.x0 / 8 - 5; q <= C.x1 / 8 + 4; q++) {
            uint32_t a = (C.table + (uint32_t)(((r & (ch - 1)) * cw + (q & (cw - 1))) << 1)) & 0xFFFE;
            uint16_t e = (uint16_t)(sc.s.vram[a] << 8 | sc.s.vram[a + 1]);
            int t = (vdp->s.vram[a] << 8 | vdp->s.vram[a + 1]) & 0x7FF, red = 0;
            int crest = t >= LGO.crest && t < LGO.crest + 24;
            for (int i = 0; i < 64 && !crest; i++) red += is_red(&sc, e, i & 7, i >> 3);
            if (red >= 4) run = e;
            else if (q == C.x0 / 8 - 5) break;                          /* (not a row of the line) */
            else { sc.s.vram[a] = (uint8_t)(run >> 8); sc.s.vram[a + 1] = (uint8_t)run; }
        }
    }
    /* the PC's centre line across the whole rink, not only the logo's width (NHL 94 / 95 PC: one line, red with light dashes, the
     * logo's own line its middle part). The cartridge's line is taken out of its cells (its colours, in the rows it has at a cell
     * left of the crest, become the ice: new tiles in the crest's, which the plane no longer shows), and a second picture, with the
     * rows of the PC's line marked in those tiles, says where it shows (not under a window, a sprite or a priority tile): there the
     * logo's own line rows are drawn, their 8 pixel pattern repeated out from the logo's edges */
    static mdrt_vdp mk;
    static uint16_t mark[320 * 240];
    int pl_top = -1, pl_n = 0;                                         /* (the PC line's rows in the plane, when it is drawn) */
    int b0 = 1 << 20, b1 = -1, nS = 0;
    unsigned S[16], ice_c = have_ice ? sc.s.cram[((ice >> 13) & 3) * 16 + tile_px(&sc, ice, 0, 0)] : 0;
    int drop_ice = have_ice && (sc.s.cram[sc.s.reg[7] & 0x3F] & 0xEEE) == (ice_c & 0xEEE);   /* (the backdrop the ice: a tile's clear pixels show ice) */
    if (have_ice && ly1 >= 0 && a0 >= 0 && lw >= 16) {
        int mid = (ly0 + ly1 + 1) / 2;
        for (int y = mid - 6; y <= mid + 6; y++) {                     /* (the cartridge's line: the rows most cells left of the crest have, their colours) */
            if (!ROW_OURS(y)) continue;                                 /* (its colours from the crest's rows still in the plane) */
            int r = (y >> 3) & (C.ph / 8 - 1), cells = 0;
            for (int q = C.x0 / 8 - 12; q < C.x0 / 8; q++) {
                uint32_t a = (C.table + (uint32_t)((r * cw + (q & (cw - 1))) << 1)) & 0xFFFE;
                uint16_t e = (uint16_t)(sc.s.vram[a] << 8 | sc.s.vram[a + 1]);
                int n = 0;
                for (int x = 0; x < 8; x++) { int c; n += px_colour(&sc, e, x, y & 7, &c) != ice_c && c; }
                cells += n >= 4;
            }
            if (cells < 8) continue;                                    /* (a row of the ice, its sparkles, or the circle) */
            if (y < b0) b0 = y;
            if (y > b1) b1 = y;
            for (int q = C.x0 / 8 - 12; q < C.x0 / 8; q++) {
                uint32_t a = (C.table + (uint32_t)((r * cw + (q & (cw - 1))) << 1)) & 0xFFFE;
                uint16_t e = (uint16_t)(sc.s.vram[a] << 8 | sc.s.vram[a + 1]);
                for (int x = 0; x < 8; x++) {
                    int c;
                    unsigned u = px_colour(&sc, e, x, y & 7, &c);
                    if (!c || u == ice_c) continue;
                    int k2 = 0;
                    while (k2 < nS && S[k2] != u) k2++;
                    if (k2 == nS && nS < 16) S[nS++] = u;
                }
            }
        }
    }
    if (b1 >= b0 && b1 - b0 > 10) b1 = -1;
    if (keep) { LC.bl = b1 >= b0; LC.b0 = b0 - C.y0; LC.b1 = b1 - C.y0; }
    if (part) { b0 = LC.bl ? F.y0 + LC.b0 : 1 << 20; b1 = LC.bl ? F.y0 + LC.b1 : -1; }   /* (the cartridge's line's rows as the whole crest had them) */
    if (b1 >= b0) py0 = (b0 + b1 + 1) / 2 - (a0 + a1 + 1) / 2;          /* (the logo's line on the middle of the cartridge's, edges and all) */
    if (have_ice)                                                      /* (under the logo, in the crest's rows: the ice; the circle stays) */
        for (int r = (py0 > C.y0 ? py0 : C.y0) >> 3; r <= (py0 + lh < C.y1 ? py0 + lh - 1 : C.y1 - 1) >> 3; r++)
            for (int q = px0 >> 3; q <= (px0 + lw - 1) >> 3; q++) {
                uint32_t a = (C.table + (uint32_t)(((r & (C.ph / 8 - 1)) * cw + (q & (cw - 1))) << 1)) & 0xFFFE;
                sc.s.vram[a] = (uint8_t)(ice >> 8);
                sc.s.vram[a + 1] = (uint8_t)ice;
            }
    {
        if (b1 >= b0) {
            mk = sc;
            pl_top = py0 + a0; pl_n = a1 - a0 + 1;
            uint32_t key[160];
            uint16_t slots[160];
            int nslot = free_tiles(&sc, slots, 160), nk = 0, full = 0;
            /* how far the cartridge's line runs out from the crest: the cells next to each other that have its red or pink in its
             * rows. It stops at the boards; the boards, the benches and the crowd past them have the line's light colours (its
             * dashes', its edges') too, and a test by those colours alone ran the PC's line through them to the screen's edges */
            int q0 = C.x0 / 8 - 5, nearn = C.x1 / 8 + 4 - q0, run_l = 0, run_r = 0;
            for (int side = 0; side < 2; side++)
                for (int *run = side ? &run_r : &run_l; nearn + run_l + run_r + 1 < cw; ++*run) {
                    int q = side ? q0 + nearn + 1 + *run : q0 - 1 - *run, red = 0;
                    for (int y = b0; y <= b1; y++) {
                        if (!ROW_OURS(y)) continue;
                        uint32_t a = (C.table + (uint32_t)((((y >> 3) & (C.ph / 8 - 1)) * cw + (q & (cw - 1))) << 1)) & 0xFFFE;
                        uint16_t e = (uint16_t)(sc.s.vram[a] << 8 | sc.s.vram[a + 1]);
                        for (int x = 0; x < 8; x++) red += is_red(&sc, e, x, y & 7) || is_pink(&sc, e, x, y & 7);
                    }
                    if (red < 2) break;
                }
            for (int r = b0 >> 3; r <= b1 >> 3; r++) if (ROW_OURS(r * 8))
                for (int q = 0; q < cw; q++) {
                    int off = (q - q0) & (cw - 1);
                    if (off > nearn + run_r && off < cw - run_l) continue;   /* (past the boards) */
                    int rr = r & (C.ph / 8 - 1);
                    uint32_t a = (C.table + (uint32_t)((rr * cw + q) << 1)) & 0xFFFE;
                    uint16_t e = (uint16_t)(sc.s.vram[a] << 8 | sc.s.vram[a + 1]);
                    int n = 0;
                    for (int y = 0; y < 8; y++) {
                        if (r * 8 + y < b0 || r * 8 + y > b1) continue;
                        for (int x = 0; x < 8; x++) {
                            int c;
                            unsigned u = px_colour(&sc, e, x, y, &c);
                            for (int i = 0; c && i < nS; i++) n += u == S[i];
                        }
                    }
                    int span = (q - (px0 >> 3)) & (cw - 1), near = (q - (C.x0 / 8 - 5)) & (cw - 1);
                    if (span <= ((px0 + lw - 1) >> 3) - (px0 >> 3)) continue;   /* (the logo's own) */
                    near = near <= C.x1 / 8 + 4 - (C.x0 / 8 - 5);      /* (where the cartridge's line stops short of its crest: the line goes on) */
                    if (n < 4 && !near) continue;                       /* (no line here: the boards, the crowd) */
                    int inner = !near && off != nearn + run_r && off != cw - run_l;   /* (a cell of the line short of its last before the boards: the
                                                                         * PC's line whole over it, over the cartridge's gaps and the sparkles) */
                    int slot = 0;
                    uint32_t kk = (uint32_t)near << 31 | (uint32_t)inner << 30 | (uint32_t)r << 16 | e;
                    while (slot < nk && key[slot] != kk) slot++;
                    if (slot == nk) {
                        if (nk == nslot) { full++; continue; }
                        key[nk++] = kk;
                        int pal = (e >> 13) & 3, ic = 1, bc = 1, bd = -1, id = 1 << 30;
                        for (int i = 1; i < 16 - !pal; i++) {           /* (the palette's ice, and the colour furthest from it: the mark; not
                                                                           * colour 15 of palette 0, which sprite_masks makes its own) */
                            unsigned u = sc.s.cram[pal * 16 + i];
                            int dr = (int)(u & 0xE) - (int)(ice_c & 0xE), dg = (int)(u >> 4 & 0xE) - (int)(ice_c >> 4 & 0xE), db = (int)(u >> 8 & 0xE) - (int)(ice_c >> 8 & 0xE);
                            int d = dr * dr + dg * dg + db * db;
                            if (d < id) { id = d; ic = i; }
                            if (d > bd) { bd = d; bc = i; }
                        }
                        uint8_t *t = sc.s.vram + (uint32_t)slots[slot] * 32, *tm = mk.s.vram + (uint32_t)slots[slot] * 32;
                        int cols = 0;                           /* (the columns with the line's red or pink: in the last cell before the
                                                                   * boards, not the boards' own pixels of the line's light colours) */
                        for (int y = 0; y < 8; y++)
                            for (int x = 0; x < 8 && r * 8 + y >= b0 && r * 8 + y <= b1; x++)
                                if (is_red(&sc, e, x, y) || is_pink(&sc, e, x, y)) cols |= 1 << x;
                        for (int y = 0; y < 8; y++)
                            for (int x = 0; x < 8; x++) {
                                int c, py = r * 8 + y, line = 0;
                                unsigned u = px_colour(&sc, e, x, y, &c);
                                int pcrow = py >= pl_top && py < pl_top + pl_n;
                                if (py >= b0 && py <= b1 && (near || cols >> x & 1)) for (int i = 0; c && i < nS; i++) line |= u == S[i];
                                line |= (near || inner) && pcrow;       /* (the PC's line over the circle, as on the PC) */
                                int v = line ? ic : c, vm = line || (pcrow && (c ? u == ice_c : drop_ice)) ? bc : v;   /* (the ice under the PC's line rows: the
                                                                   * tile's ice colour, or its clear pixels over the backdrop's ice, the gaps
                                                                   * in the cartridge's line out past the circle) */
                                uint8_t *d = t + y * 4 + (x >> 1), *dm = tm + y * 4 + (x >> 1);
                                *d = (uint8_t)(x & 1 ? (*d & 0xF0) | v : (*d & 0x0F) | v << 4);
                                *dm = (uint8_t)(x & 1 ? (*dm & 0xF0) | vm : (*dm & 0x0F) | vm << 4);
                            }
                    }
                    uint16_t ne = (uint16_t)((e & 0xE000) | slots[slot]);
                    sc.s.vram[a] = mk.s.vram[a] = (uint8_t)(ne >> 8);
                    sc.s.vram[a + 1] = mk.s.vram[a + 1] = (uint8_t)ne;
                }
            if (log) fprintf(stderr, "logo: PC line rows %d-%d over the cartridge's %d-%d (%d colours, %d tiles of %d free, %d cells left)\n", pl_top, pl_top + pl_n - 1, b0, b1, nS, nk, nslot, full);
            mdrt_vdp_render(&mk, mark, 320);
        }
    }
    mdrt_vdp_render(&sc, blank, 320);
    for (int y = 0; y < h; y++)                                      /* (the crest's pixels: where the picture changes) */
        for (int x = 0; x < w; x++)
            if (blank[y * 320 + x] != px[y * pitch_px + x]) pic[(long)y * pitch + x] = 0xFF000000u | mdrt_vdp_rgb(blank[y * 320 + x], MDRT_RGB_GPGX);
    int lx = sx - lw / 2, ly = sy + py0 - (F.y0 + F.y1) / 2;         /* (its rows as in the plane: the line's on the cartridge's) */
    uint32_t ice_rgb = 0xFF000000u | mdrt_vdp_rgb((uint16_t)ice_c, MDRT_RGB_GPGX);
    if (pl_n > 0)                                                      /* (the PC's line out from the logo's edges, where it shows; the ice where the cartridge's was) */
        for (int y = 0; y < h && y < 240; y++)
            for (int x = 0; x < w && x < 320; x++) {
                if (blank[y * 320 + x] == mark[y * 320 + x]) continue;
                int row = y - ly, d = (((x - hsv) & (C.pw - 1)) - pmx) & (C.pw - 1), col;
                if (d >= C.pw / 2) d -= C.pw;
                d += lw / 2;                                           /* (the logo's column) */
                int sd = d >= lw;
                if (d < 0) col = pat0[0] + (((d - pat0[0]) % patn[0]) + patn[0]) % patn[0];   /* (its columns repeated out, the edge's last next to it) */
                else if (sd) col = pat0[1] + (d - (patk[1] == k ? pat0[1] : lw - 8)) % patn[1];
                else continue;                                         /* (the logo draws its own) */
                int pw = LS->t[patk[sd]].w;
                int c = row >= a0 && row <= a1 ? LS->t[patk[sd]].idx[(row - a0 + pa0[sd]) * pw + col] : 255;
                pic[(long)y * pitch + x] = c == 255 ? ice_rgb : fadec(0xFF000000u | (uint32_t)lp[c][0] << 16 | (uint32_t)lp[c][1] << 8 | lp[c][2]);
            }
    if (log) fprintf(stderr, "logo: line plane rows %d-%d, art rows %d-%d (line out from logo %d columns %d+%d, logo %d %d+%d), plane top %d, ice %d, screen %d,%d\n", ly0, ly1, a0, a1, patk[0], pat0[0], patn[0], patk[1], pat0[1], patn[1], py0, have_ice, lx, ly);
    if (log) fprintf(stderr, "logo: art %d crest tile %d plane %c cells %d,%d-%d,%d scroll %d,%d middle %d,%d%s%s\n", art, LGO.crest, C.plane ? 'B' : 'A', C.x0, C.y0, C.x1, C.y1, hsv, vs, sx, sy, part ? " (part gone: by the layout kept)" : "", keep ? " (layout kept)" : "");
#undef ROW_OURS
    if (lx >= w || ly >= h || lx + lw <= 0 || ly + lh <= 0) return;
    if (!layer_mask(drop, -1, 0, lx, ly, lw, lh, w, h, shows)) { if (getenv("PCLOGO_LOG")) fprintf(stderr, "logo: no mask (%dx%d)\n", lw, lh); return; }   /* (plane B's: behind the last sprite, under every high tile) */
    for (int y = 0; y < lh; y++)
        for (int x = 0; x < lw; x++) {
            int c = LS->t[k].idx[y * lw + x];
            if (c == 255) continue;                                                    /* (clear) */
            int ppx = lx + x, ppy = ly + y;
            if (ppx < 0 || ppx >= w || ppy < 0 || ppy >= h || !shows[ppy * 320 + ppx]) continue;
            const uint8_t *pc = LS == &LGO.L[0] && SDL_AtomicGet(&P.found) ? P.pal[c] : LS->pal[c];   /* (the PC's own rink palette: RINK.PAL is a rougher 5 bit copy of it) */
            pic[(long)ppy * pitch + ppx] = fadec(0xFF000000u | (uint32_t)pc[0] << 16 | (uint32_t)pc[1] << 8 | pc[2]);
        }
}

/* the flag is up: the anthem on the rink, as pcspr_present draws (its files found, a game's screen, the display on, not paused) */
static int flag_now(const mdrt_vdp *v)
{
    return hold_anthem_time() >= 0 && SDL_AtomicGet(&P.found) && pclayers_rink() && (v->s.reg[1] & 0x40) && !fade_black;   /* (not over the pause screen, Abdul 2026-11-29: the side view) */
}

/* the anthem's flag over the middle of the ice, between the two lines of players, waving (the PC's four pictures, each shown for two steps of 12/100 s) */
static void flag_draw(uint32_t *pic, int w, int h, int pitch)
{
    int t = hold_anthem_time();
    if (getenv("PCFLAG_LOG")) fprintf(stderr, "flag: t %d have %d flag %d\n", t, have_flag, t < 0 ? -9 : pcsong_flag_at(t));
    if (t < 0 || !have_flag) return;
    int k = pcsong_flag_at(t);
    if (k < 0) return;
    const spr *f = &FLG[k][(t * 100 / 60 / 12 / 2) % nflag[k]];
    if (!f->px) return;
    /* the PC's overlay box (DrawTextOverlay): top left at 12,12, 123 x 75, a 4 pixel black frame; it grows from its middle
     * (74,50) over the first 16 steps; the picture is drawn at the box's corner */
    int bx = 12, by = 12, bw = 0x7B, bh = 0x4B;
    int k16 = t < 16 ? t : 16;
    int gx0 = bx, gx1 = bx + bw, gy0 = by, gy1 = by + bh;
    if (k16 < 16) {
        int hw = k16 * 0x42 / 16, hh = k16 * 0x2A / 16;
        gx0 = 74 - hw; gx1 = 74 + hw; gy0 = 50 - hh; gy1 = 50 + hh;
    }
    for (int y = gy0 - 4; y < gy1 + 4; y++)
        for (int x = gx0 - 4; x < gx1 + 4; x++) {
            if (x < 0 || x >= w || y < 0 || y >= h) continue;
            int in = x >= gx0 && x < gx1 && y >= gy0 && y < gy1;
            if (in && k16 < 16) { uint32_t c = pic[(long)y * pitch + x]; pic[(long)y * pitch + x] = 0xFF000000u | ((c >> 1) & 0x7F7F7Fu); }
            else if (!in) pic[(long)y * pitch + x] = 0xFF000000u;
        }
    for (int y = 0; y < f->h && k16 >= 16; y++)
        for (int x = 0; x < f->w; x++) {
            int v = f->px[y * f->w + x];
            int px_ = bx + x, py = by + y;
            if (v == 255 || px_ < 0 || px_ >= w || py < 0 || py >= h) continue;
            pic[(long)py * pitch + px_] = fadec(0xFF000000u | (uint32_t)P.pal[v][0] << 16 | (uint32_t)P.pal[v][1] << 8 | P.pal[v][2]);
        }
}

/* The benches' players. The cartridge paints eleven men on each bench into its rink (plane B: the away team's in its palette line 3,
 * the upper bench; the home team's in line 2, the lower), still. NHL 95 PC's benches are rink objects (SetRinkObject, DrawRinkObjects:
 * slot 12h the home bench, 13h the away): a seated row of men whose heads turn, who drink from a bottle and squirt it, and who stand and
 * cheer (SetBoxDoorObject: a goal, a big check, the game won; bn_tick). Here, with the PC sprites on, the painted men are cleared to
 * the bench's floor and eight of the PC's seated men (picture 382, mirrored to face the ice, as its penalty boxes seat him: his back on
 * the bench's back wall at plane x 32, his knees at the boards) are drawn about 10 rows apart (BENCH), the eighth on the bench's end;
 * standing, the PC's 380 / 381 to the skates. In the 4:3 rink and the wide view's 320 (16:9), and in the 16:9 sides of the instant
 * replay's 256 (pclayers_sides). The PC's bench logic runs on the host's own random numbers (DecayCrowdLevel: a free slot waits a random time, then picks
 * one of 17 objects: a head turn of one man, a drink, a squirt; its frames every 0Ch ticks, the PC's 30 a second). Drawn only, so
 * nothing in the game changes: frame hashes, replays and online play are the same with it on or off. Only on the normal view's rink,
 * where the picture shows plane B (plane A clear, no sprite over it). */
enum { BN_MEN = 8, BN_XOFF = 27, BN_X0 = 26, BN_X1 = 48, BN_R0 = -140, BN_ROWS = 260 };
/* The two benches are painted alike, 136 rows apart: the back's trim, the painted men from the row after it (9, -127), the seat's tan
 * end (91 ... 96, -45 ... -40), its edge and the black of its front (97 ... 102, -39 ... -34), then the floor. Below the home bench
 * its gate's hatch starts at row 105; below the away bench the floor goes on into the gap. So the men fill rows 9 ... 104 (-127 ...
 * -32): the first man's head right under the trim, the eighth man's hips on the seat's tan end and his skates on the floor above
 * the gate. Seated (27 rows) they are 10 rows apart but one 9; standing (to the skates: 30 rows, the second frame 2 rows up) a
 * little closer, 9 or 10. */
static const struct { int16_t top, bottom, clr0, clr1; uint8_t line; } BENCH[2] = {   /* [0] the home bench (lower), [1] the away (upper) */
    { 9, 104, 9, 102, 2 }, { -127, -23, -127, -34, 3 },      /* (the first man's top, the last row drawn; the painted men's rows) */
};
static const uint8_t bn_seat_at[BN_MEN] = { 0, 10, 20, 30, 39, 49, 59, 69 }, bn_stand_at[BN_MEN] = { 0, 9, 18, 27, 37, 46, 55, 64 };
static const uint8_t bn_cheer[] = { 97, 97, 98, 98, 97, 97, 98, 98, 99, 99 };   /* (the PC's animations 210 ... 243: frame numbers) */
static const uint8_t bn_still[] = { 99, 99, 99, 99, 99, 99 };
static const uint8_t bn_drink[] = { 103, 103, 103, 103, 104, 104 };
static const uint8_t bn_back[] = { 101, 101, 101 }, bn_down[] = { 102, 102, 102 }, bn_sip[] = { 103, 103, 103, 103 };
static const uint8_t bn_turn_man[7] = { 1, 1, 3, 4, 5, 6, 7 };   /* (the PC's 7 head turn objects, by their row on its bench, on the 8 men) */
static struct {
    int seen, acc;
    uint16_t vcount, score[2], spa[12];
    int ended, drawn, cup;
    uint32_t rnd;
    struct { int live, step, timer, len, man; const uint8_t *seq; } s[2];
} BN;
static int bn_random(int n) { BN.rnd ^= BN.rnd << 13; BN.rnd ^= BN.rnd >> 17; BN.rnd ^= BN.rnd << 5; return (int)(BN.rnd % (unsigned)n); }
static void bn_set(int k, const uint8_t *seq, int len, int man) { BN.s[k].live = 1; BN.s[k].seq = seq; BN.s[k].len = len; BN.s[k].man = man; BN.s[k].step = 1; BN.s[k].timer = 0xC; }
static void bn_spawn(int k)
{
    int id = bn_random(0x11);                                    /* (the PC's 89h + randomd0(11h), 9Ah + for the away bench) */
    if (id == 0) bn_set(k, bn_still, 6, -1);
    else if (id == 1) bn_set(k, bn_drink, 6, -1);
    else if (id < 9) bn_set(k, bn_back, 3, bn_turn_man[id - 2]);
    else if (id < 16) bn_set(k, bn_down, 3, bn_turn_man[id - 9]);
    else bn_set(k, bn_sip, 4, -1);
}
/* NHL 95 PC stands a bench (SetBoxDoorObject: object 87h on the home bench, 88h on the away) at three moments, each seen here in the
 * game's state as the picture is drawn (the game is not told of it):
 *   a goal (findpc's goal routine, SetBoxDoorObject(the scorer's side)): the team's score up;
 *   a big check (FallDown: the victim not facing sideways, the hitter a skater checking hard: SPA 993h, the PC's flip, and
 *     SetBoxDoorObject(the hitter's side)): a skater's animation turned to the cartridge's flip (SPAflip, picked by its FallDown at
 *     the same place), so the hitter's bench, the other team's;
 *   the game's end (clockcont_0, a decided game: SetBoxDoorObject(the away team leads)): the game over (gmode bit 6) with a winner;
 *   the Stanley Cup handed over (assboxenter, 49D3A: the presenter's temp1 C8h, SPAgvcup / SPAgetcup, assexit, then
 *     SetBoxDoorObject(the skater's pflags 40h)): with RULE_CUP, the presenter's temp1 turned to C8h (mods/cup.c), so the bench of
 *     the skater given the cup (his temp2). */
static void bn_tick(void)
{
    if (!g.demoflag) { BN.seen = 0; return; }
    int replay = (g.sflags2 & HI(sf2replay)) != 0;              /* (the instant replay's flips are the past's) */
    for (int i = 0; i < 2; i++) {                                /* a goal: the scorers' bench stands */
        uint16_t sc = team_struct(i)->tmscore;
        if (BN.seen && sc > BN.score[i]) { bn_set(i, bn_cheer, 10, -1); if (getenv("PCSPR_LOG")) fprintf(stderr, "pcspr: bench %d stands: a goal\n", i); }
        BN.score[i] = sc;
    }
    for (int i = 0; i < 12; i++) {                               /* a big check: the hitter's bench */
        const struct SortObj *o = sortobj(i);
        if (BN.seen && !replay && o->SPA == SPAflip && BN.spa[i] != SPAflip) {
            bn_set((o->pflags & (1 << pfteam)) ? 0 : 1, bn_cheer, 10, -1);
            if (getenv("PCSPR_LOG")) fprintf(stderr, "pcspr: bench %d stands: a big check (frame %u)\n", (o->pflags & (1 << pfteam)) ? 0 : 1, (unsigned)g.Vcount);
        }
        BN.spa[i] = o->SPA;
    }
    int ended = (g.gmode & 0x40) != 0;                           /* the game's end: the winners' bench */
    if (BN.seen && ended && !BN.ended && team_struct(0)->tmscore != team_struct(1)->tmscore) {
        bn_set(team_struct(1)->tmscore > team_struct(0)->tmscore, bn_cheer, 10, -1);
        if (getenv("PCSPR_LOG")) fprintf(stderr, "pcspr: bench %d stands: the game won\n", team_struct(1)->tmscore > team_struct(0)->tmscore);
    }
    BN.ended = ended;
    int given = cup_on() && sortobj(15)->temp1 == 0xC8;          /* the cup handed over: the winners' bench once more */
    if (BN.seen && given && !BN.cup && sortobj(15)->temp2 >= 0 && sortobj(15)->temp2 < 12) {
        int k = (sortobj(sortobj(15)->temp2)->pflags & (1 << pfteam)) != 0;
        bn_set(k, bn_cheer, 10, -1);
        if (getenv("PCSPR_LOG")) fprintf(stderr, "pcspr: bench %d stands: the cup given (frame %u)\n", k, (unsigned)g.Vcount);
    }
    BN.cup = given;
    int d = (uint16_t)(g.Vcount - BN.vcount);
    if (!BN.seen || d > 600) {                                   /* (a new game, or the clock went back: quiet benches) */
        BN.seen = 1; BN.acc = 0;
        if (!BN.rnd) BN.rnd = 0x5EEDBE7Cu;
        for (int k = 0; k < 2; k++) { BN.s[k].live = 0; BN.s[k].timer = bn_random(0x64); }
        d = 0;
    }
    BN.vcount = g.Vcount;
    for (BN.acc += d; BN.acc >= 2; BN.acc -= 2)                  /* (a PC tick each two of the game's frames) */
        for (int k = 0; k < 2; k++) {
            if (--BN.s[k].timer >= 0) continue;
            if (!BN.s[k].live) { bn_spawn(k); continue; }
            if (BN.s[k].step < BN.s[k].len) { BN.s[k].step++; BN.s[k].timer = 0xC; continue; }
            BN.s[k].live = 0; BN.s[k].timer = bn_random(0x3E8 / 8);   /* (Crowdlevel's delay: (3E8h - the crowd) / 8, at least 64h) */
        }
}

static uint32_t bn_rgb(const uint8_t *rec, const uint8_t (*pal)[3], int v) { int r = rec[192 + v]; return 0xFF000000u | (uint32_t)pal[r][0] << 16 | (uint32_t)pal[r][1] << 8 | pal[r][2]; }
static void bn_put(uint32_t (*ov)[BN_X1 - BN_X0], int x, int r, int rmax, int xmin, uint32_t c)
{
    if (x >= xmin && x < BN_X1 && r <= rmax && r - BN_R0 >= 0 && r - BN_R0 < BN_ROWS) ov[r - BN_R0][x - BN_X0] = c;
}
/* the seated man's (382, mirrored) colour number at row j, column i, his head turned back (101) or lowered (102) */
static int bn_seat_px(const spr *s, int j, int i, int turn)
{
    if (turn && j < 7 && i >= 7 && i < 17) {
        if (turn == 101) i = 23 - i;
        else if (j-- == 0) return 255;
    }
    return crest_flip(s->px[j * s->w + (s->w - 1 - i)]);
}
static uint32_t bn_ov[BN_ROWS][BN_X1 - BN_X0];                  /* the men in rink coordinates: plane x BN_X0.., rows BN_R0.. */
/* the screen's columns [x0, x1) (pic: its column 0; past its edges for the 16:9 sides): the men from bn_ov, the painted men cleared.
 * want / put as benchfloor_cols's */
static void bench_cols(const mdrt_vdp *vdp, uint32_t *pic, int pitch, int x0, int x1, int h, int front,
                       uint32_t (*want_of)(const mdrt_vdp *, int), uint32_t (*put)(uint32_t))
{
    uint32_t back = 0xFF000000u | mdrt_vdp_rgb(vdp->s.cram[vdp->s.reg[7] & 0x3F], MDRT_RGB_GPGX);
    for (int y = 0; y < h; y++)
        for (int x = x0; x < x1; x++) {
            int px, r, b = benchfloor_rink(vdp, x, y, &px, &r);
            if (px < BN_X0 || px >= BN_X1 || r < BN_R0 || r >= BN_R0 + BN_ROWS) continue;
            uint32_t c = bn_ov[r - BN_R0][px - BN_X0];
            if (!c) {                                            /* (no man here: a painted man's pixel goes to the floor) */
                int k = (b >> 4) == BENCH[1].line ? 1 : (b >> 4) == BENCH[0].line ? 0 : -1;
                if (k < 0 || (b & 15) == 0 || (b & 15) == 14 || px < 32 || r < BENCH[k].clr0 || r > BENCH[k].clr1) continue;
                c = benchfloor_floor(px, r);
                if (!c) c = want_of ? want_of(vdp, vdp->s.reg[7] & 0x3F) : back;
                else if (put) c = put(c);
            } else if (put) c = put(c);
            uint32_t *d = &pic[(long)y * pitch + x];
            uint32_t want = want_of ? want_of(vdp, b ? b : vdp->s.reg[7] & 0x3F) : b ? 0xFF000000u | mdrt_vdp_rgb(vdp->s.cram[b], MDRT_RGB_GPGX) : back;
            if ((*d | 0xFF000000u) != (want | 0xFF000000u) || (front && benchfloor_front(vdp, x, y))) continue;   /* (covered: a skater, the HUD) */
            *d = c;
        }
}
static void bench_draw(const mdrt_vdp *vdp, uint32_t *pic, int w, int h, int pitch)
{
    bn_tick();
    BN.drawn = 0;
    if (!SDL_AtomicGet(&P.on) || !SDL_AtomicGet(&P.found) || !benchfloor_view() || w > 320 || h > 240) return;
    if (!(vdp->s.reg[1] & 0x40) || fade_black || !P.f[380].px || !P.f[381].px || !P.f[382].px) return;
    uint32_t (*ov)[BN_X1 - BN_X0] = bn_ov;
    memset(bn_ov, 0, sizeof bn_ov);
    const char *force = getenv("PCBENCH_FRAME");                 /* (a test: both benches on one frame, 97 ... 104) */
    for (int k = 0; k < 2; k++) {
        uint8_t pal[256][3];
        const uint8_t *rec = team_colours(k, pal);
        int fr = BN.s[k].live ? BN.s[k].seq[BN.s[k].step - 1] : 0, man = BN.s[k].man;
        if (force) { fr = atoi(force); man = 4; }
        if ((fr == 103 || fr == 104) && !have_bob) fr = 0;
        int top = BENCH[k].top, bot = BENCH[k].bottom;
        if (fr == 97 || fr == 98) {                              /* standing: to the skates (the rows below are the ice's spray) */
            /* The PC's 97 and 98 are its whole bench on its feet, sticks and arms up (F000_149.PPV), drawn for its own taller bench.
             * Its skaters' face-on celebration (193: the stick up, 192: both arms up) are those men one at a time, so each man
             * cheers with them, his skates where the standing man's (380) are; 380 / 381 (the anthem's stance) only without them.
             * Abdul 2026-11-30: the winners' bench stood as for the anthem. */
            const spr *st = &P.f[380], *s = &P.f[fr == 97 ? 193 : 192];
            int up = s->px && st->px && s->h > 30 ? s->h - (st->h - 30) - 30 : 0;   /* (how much taller: the raised stick) */
            if (!s->px || s->h <= 30) { s = &P.f[fr == 97 ? 380 : 381]; up = 0; }
            int rows = 30 + up, dx = (st->w - s->w) / 2 - 2;
            for (int m = 0; m < BN_MEN; m++)
                for (int j = 0; j < rows && j < s->h; j++)
                    for (int i = 0; i < s->w; i++) {
                        int v = s->px[j * s->w + i], r = top + bn_stand_at[m] + (fr == 97 ? 2 : 0) + j - up;
                        if (v != 255 && r >= top - 6) bn_put(ov, BN_XOFF + dx + i, r, bot, BN_X0, bn_rgb(rec, pal, v));
                    }
            continue;
        }
        const spr *s = &P.f[382];
        for (int m = 0; m < BN_MEN; m++)
            for (int j = 0; j < s->h; j++)
                for (int i = 0; i < s->w; i++) {
                    int v = bn_seat_px(s, j, i, (fr == 101 || fr == 102) && m == man ? fr : 0);
                    if (v != 255) bn_put(ov, BN_XOFF + i, top + bn_seat_at[m] + j, bot, 30, bn_rgb(rec, pal, v));
                }
        if (fr == 103 || fr == 104) {                            /* the last man drinks: the PC's bottle, then its stream */
            const spr *b = &BOB[fr - 103];
            int t = top + bn_seat_at[BN_MEN - 1] - 1;
            for (int j = 0; j < b->h; j++)
                for (int i = fr == 104 ? 18 : 0; i < b->w; i++) {
                    int v = b->px[j * b->w + i];
                    if (v == 255) continue;
                    uint32_t c = bn_rgb(rec, pal, v);
                    int R_ = c >> 16 & 255, G_ = c >> 8 & 255, B_ = c & 255;
                    if (fr == 103 && !(G_ > R_ + 20 && G_ > B_)) continue;   /* (103: only the bottle, on the seated man's hand) */
                    bn_put(ov, BN_XOFF + i + (fr == 103 ? 4 : -2), t + j, bot, 30, c);
                }
        }
    }
    BN.drawn = 1;
    bench_cols(vdp, pic, pitch, 0, w, h, 1, NULL, NULL);
}

/* Over the picture the game drew (px: its colours, pic: the same as RGB). The cartridge's own sprites of the objects the PC draws are
 * still in it: the picture is drawn again from a copy of the VDP with those sprite table entries taken out, and where the two differ
 * the cartridge's sprite was visible: there its background is given back. Then each picture of the PC's in its layer (above), back to
 * front: the logo, the skaters in the sprite table's order from its last (the first is on top), the referee among them by his depth,
 * the anthem's flag. Nothing is drawn while the display is off or the colours are faded to black (the switch to and from the penalty
 * screen: the PC's pictures follow the cartridge's fade). */
/* this frame's (pclayers_present): the VDP the picture shows (the cartridge sprites the PC's replace hidden), the colour put back
 * where a cartridge sprite was hidden (0 none), and the pixels the layers drew (pclayers_drawn) */
static const mdrt_vdp *layers_vdp;
static uint32_t layers_restored[320 * 240];
static uint8_t layers_mask[320 * 240];
static int layers_masked;
static uint32_t layers_before[320 * 240];
static shown side_list[NSHOW];                                    /* (this frame's PC pictures: the 16:9 replay's sides, pcspr_sides) */
static int side_n;
void pcspr_present(const mdrt_vdp *vdp, const uint16_t *px, int pitch_px, uint32_t *pic, int w, int h, int pitch)
{
    side_n = 0;
    int gm = gen_mode();
    if ((!SDL_AtomicGet(&P.on) && !ref_on() && !SDL_AtomicGet(&LGO.on) && hold_anthem_time() < 0 && !gm) || (!SDL_AtomicGet(&P.found) && !gm) || !in_game()) return;
    gen_vdp = vdp;
    shown list[NSHOW];
    int n = 0, pres[3] = { -1, 0, 0 };
    unsigned sat0 = (unsigned)(mdrt_vdp_reg(vdp, 5) & (mdrt_vdp_width(vdp) == 320 ? 0x7E : 0x7F)) << 9;
    SDL_AtomicLock(&P.lock);
    for (int r = 0; r < 4; r++) {                                /* the newest frame whose sprites are the ones in the sprite table now */
        int ok = P.ring[r].n > 0;
        for (int i = 0; ok && i < P.ring[r].n; i++) {
            unsigned e = (unsigned)P.ring[r].l[i].first;
            if (!P.ring[r].l[i].count) continue;               /* (a man in a box whose frame the cartridge left off the screen) */
            if (e >= 80 || memcmp(vdp->s.vram + ((sat0 + e * 8) & 0xFFFF), P.ring[r].l[i].sig, 8)) ok = 0;
        }
        if (ok) { memcpy(list, P.ring[r].l, sizeof list); n = P.ring[r].n; memcpy(pres, P.ring[r].pres, sizeof pres); if (getenv("PCSPR_LOG") && r) fprintf(stderr, "pcspr: frame %d old\n", r); break; }
    }
    SDL_AtomicUnlock(&P.lock);
    if (!n && getenv("PCSPR_LOG") && P.ring[0].n > 0) {
        fprintf(stderr, "pcspr: no match (%d, sat %04X, first %d)", P.ring[0].n, sat0, P.ring[0].l[0].first);
        for (int k = 0; k < 8; k++) fprintf(stderr, " %02X/%02X", P.ring[0].l[0].sig[k], vdp->s.vram[(sat0 + (unsigned)P.ring[0].l[0].first * 8 + (unsigned)k) & 0xFFFF]);
        fprintf(stderr, "\n");
    }
    if (w > 320 || h > 240) return;
    if (!(vdp->s.reg[1] & 0x40) || fade_black) return;        /* (nothing of the cartridge's picture shows: black) */
    layer_begin(vdp);
    if (!SDL_AtomicGet(&P.on)) {                                 /* (the cartridge's sprites: only those drawn in its style, gen_take) */
        int k = 0;
        for (int i = 0; i < n; i++) if (list[i].gp && gm) list[k++] = list[i];
        n = k;
    }
    static uint8_t drop[80];
    memset(drop, 0, sizeof drop);
    for (int i = 0; i < n; i++)
        for (int k = 0; k < list[i].count; k++) if (list[i].first + k < 80) drop[list[i].first + k] = 1;
    int rk = 0;                                                  /* the referee: in front of the listed ones from rk on (farther up the screen) */
    while (rk < n && list[rk].y >= R.sy) rk++;
    int ref_before = rk < n ? list[rk].first : n ? entry_after(&list[n - 1]) : -1;
    if (!n) memcpy(pres, P.ring[0].pres, sizeof pres);           /* (no PC skater shown: the newest frame's presenter) */
    if (n <= 0) { logo_draw(vdp, px, pitch_px, pic, w, h, pitch, drop); pres_draw(pres, pic, w, h, pitch, drop); ref_draw(pic, w, h, pitch, drop, ref_before); return; }
    memcpy(side_list, list, sizeof side_list); side_n = n;   /* (the 16:9 replay's sides draw them too: pcspr_sides) */
    static mdrt_vdp hidden;
    static uint16_t clean[320 * 240];
    hidden = *vdp;                                               /* (the VDP without the cartridge sprites the PC's replace: the logo goes under the PC's, on the rink they uncover) */
    unsigned sat = sat0;
    for (int i = 0; i < n; i++)
        for (int k = 0; k < list[i].count; k++) {
            unsigned e = (unsigned)(list[i].first + k);
            if (e >= 80) continue;
            hidden.s.vram[(sat + e * 8) & 0xFFFF] = 0;           /* y = 0: off the top */
            hidden.s.vram[(sat + e * 8 + 1) & 0xFFFF] = 0;
            hidden.sat[e * 8] = hidden.sat[e * 8 + 1] = 0;
        }
    mdrt_vdp_render(&hidden, clean, 320);
    layers_vdp = &hidden;
    static uint8_t vis[320 * 240];                               /* (the cartridge sprite's own pixels: the fallback when no mask can be had) */
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            vis[y * 320 + x] = px[y * pitch_px + x] != clean[y * 320 + x];
            if (vis[y * 320 + x]) pic[(long)y * pitch + x] = layers_restored[y * 320 + x] = 0xFF000000u | mdrt_vdp_rgb(clean[y * 320 + x], MDRT_RGB_GPGX);
        }
    logo_draw(&hidden, clean, 320, pic, w, h, pitch, drop);
    pres_draw(pres, pic, w, h, pitch, drop);
    if (rk == n) ref_draw(pic, w, h, pitch, drop, ref_before);
    static uint8_t m[320 * 240];
    for (int i = n - 1; i >= 0; i--) {                           /* (the sprite table's first is on top: drawn last) */
        if (list[i].gp) {                                        /* (a PC pose in the cartridge's style: its colours from colour RAM, genposes.c) */
            const genpic *gp = list[i].gp;
            int x0 = list[i].x - 128 - (list[i].flip ? gp->w - 1 - gp->xo : gp->xo), y0 = list[i].y - 128 - gp->yo;
            unsigned e0 = (unsigned)list[i].first;
            int pri = e0 < 80 && (vdp->s.vram[(sat + e0 * 8 + 4) & 0xFFFF] & 0x80);
            const uint8_t *mask = layer_mask(drop, list[i].first, pri, x0, y0, gp->w, gp->h, w, h, m) ? m : vis;
            gen_blit(gp, x0, y0, list[i].flip, list[i].away, mask, pic, w, h, pitch);
            if (i == rk) ref_draw(pic, w, h, pitch, drop, ref_before);
            continue;
        }
        if (list[i].pc < 0) { if (i == rk) ref_draw(pic, w, h, pitch, drop, ref_before); continue; }
        const spr *s = list[i].ps ? list[i].ps : &P.f[list[i].pc];
        uint8_t pal[256][3];
        const uint8_t *rec = team_colours(list[i].away, pal);
        int x0 = list[i].x - 128 - (list[i].flip ? s->w - 1 - s->xo : s->xo), y0 = list[i].y - 128 - s->yo;
        unsigned e0 = (unsigned)list[i].first;
        int pri = e0 < 80 && (vdp->s.vram[(sat + e0 * 8 + 4) & 0xFFFF] & 0x80);
        const uint8_t *mask = layer_mask(drop, list[i].first, pri, x0, y0, s->w, s->h, w, h, m) ? m : vis;
        for (int y = 0; y < s->h; y++)
            for (int x = 0; x < s->w; x++) {
                int v = s->px[y * s->w + (list[i].flip ? s->w - 1 - x : x)];
                if (v == 255) continue;
                int px_ = x0 + x, py = y0 + y;
                if (px_ < 0 || px_ >= w || py < 0 || py >= h || !mask[py * 320 + px_]) continue;   /* (something in front of him there) */
                if (list[i].flip) v = crest_flip(v);
                int r = rec[192 + v];
                pic[(long)py * pitch + px_] = fadec(0xFF000000u | (uint32_t)pal[r][0] << 16 | (uint32_t)pal[r][1] << 8 | pal[r][2]);
                if (w <= 320) layers_mask[py * 320 + px_] = 1, layers_masked = 1;   /* (his, whatever its colour: pclayers_drawn) */
            }
        if (i == rk) ref_draw(pic, w, h, pitch, drop, ref_before);
    }
}

/* The host's layers over a finished picture: the PC's pictures (pcspr_present), the PC's bench players (bench_draw), the PC's bench floors (benchfloor.c), then white ice (whiteice.c). Both look for the
 * cartridge's colours (the ice, the red line, the logo's), which a fade (cramfade) has changed: so while one runs they are put on
 * the picture as it is without the fade (the colours in fade_u, each pixel's colour RAM entry found by drawing the VDP again with
 * entry i as colour i), and what they changed is then faded as the cartridge's colours are, a level (34) a step: toward black each
 * component less by the steps taken, from it at most the level reached. Where the picture drawn again is not the one shown (a raster
 * effect), that pixel is left as it is. Nothing is drawn on the black between screens (#215). */
static uint16_t idx_colour(int i) { return (uint16_t)((i & 7) << 1 | (i >> 3 & 7) << 5); }   /* (64 distinct bus format colours) */
/* the pixels a layer draws (pclayers_drawn): the picture before it, then what it changed, but for the rink a hidden cartridge sprite uncovered */
static void mark_begin(const uint32_t *pic, int w, int h, int pitch)
{
    for (int y = 0; y < h; y++) memcpy(layers_before + y * 320, pic + (long)y * pitch, (size_t)w * sizeof *pic);
}
static void mark_end(const uint32_t *pic, int w, int h, int pitch)
{
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            uint32_t c = pic[(long)y * pitch + x];
            if (c != layers_before[y * 320 + x] && c != layers_restored[y * 320 + x]) layers_mask[y * 320 + x] = 1, layers_masked = 1;
        }
}
const mdrt_vdp *pclayers_vdp(void) { return layers_vdp; }
const uint8_t *pclayers_drawn(void) { return layers_masked ? layers_mask : NULL; }
void pclayers_present(const mdrt_vdp *vdp, const uint16_t *px, int pitch_px, uint32_t *pic, int w, int h, int pitch)
{
    layers_vdp = NULL;
    if (layers_masked) memset(layers_mask, 0, sizeof layers_mask);
    layers_masked = 0;
    memset(layers_restored, 0, sizeof layers_restored);
    fade_update(vdp);
    whiteice_fade_rink(fade_rink);
    benchfloor_fade_rink(fade_rink);
    int led = pcled_active() && !fade_black && (vdp->s.reg[1] & 0x40) && w <= 320 && h <= 240;
    if (led) vdp = pcled_hide(vdp, &px, &pitch_px, pic, w, h, pitch);   /* (the cartridge's boxes the PC's overlays replace: pcled.c) */
    int layers = led || whiteice_on() || benchfloor_on() || ((SDL_AtomicGet(&P.on) || ref_on() || SDL_AtomicGet(&LGO.on) || hold_anthem_time() >= 0) && SDL_AtomicGet(&P.found));
    if (!fade_on || !layers || w > 320 || h > 240) {
        int mark = w <= 320 && h <= 240;
        if (mark) mark_begin(pic, w, h, pitch);
        pcspr_present(vdp, px, pitch_px, pic, w, h, pitch);
        bench_draw(vdp, pic, w, h, pitch);
        if (mark) mark_end(pic, w, h, pitch);
        if (w <= 320 && h <= 240) benchfloor_present(vdp, pic, w, h, pitch);
        whiteice_present(pic, w, h, pitch);
        if (w <= 320 && h <= 240 && flag_now(vdp)) { mark_begin(pic, w, h, pitch); flag_draw(pic, w, h, pitch); mark_end(pic, w, h, pitch); }   /* (over the benches' men too: Abdul) */
        if (led) { mark_begin(pic, w, h, pitch); pcled_draw(pic, w, h, pitch); mark_end(pic, w, h, pitch); }
        return;
    }
    if (fade_black || !(vdp->s.reg[1] & 0x40)) return;
    static mdrt_vdp u;
    static uint16_t ix[320 * 240], upx[320 * 240];
    static uint32_t upic[320 * 240], base[320 * 240];
    u = *vdp;
    for (int i = 0; i < 64; i++) u.s.cram[i] = idx_colour(i);
    mdrt_vdp_render(&u, ix, 320);
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            uint16_t c = px[(long)y * pitch_px + x], e = ix[y * 320 + x];
            int i = (e >> 1 & 7) | (e >> 5 & 7) << 3;
            upx[y * 320 + x] = e == idx_colour(i) && (vdp->s.cram[i] & 0xEEE) == (c & 0xEEE) ? fade_u[i] : c;
            upic[y * 320 + x] = base[y * 320 + x] = 0xFF000000u | mdrt_vdp_rgb(upx[y * 320 + x], MDRT_RGB_GPGX);
        }
    memcpy(u.s.cram, fade_u, sizeof fade_u);
    fade_on = 0;                                                 /* (the layers as without the fade) */
    mark_begin(upic, w, h, 320);
    pcspr_present(&u, upx, 320, upic, w, h, 320);
    bench_draw(&u, upic, w, h, 320);
    mark_end(upic, w, h, 320);
    benchfloor_present(&u, upic, w, h, 320);
    whiteice_present(upic, w, h, 320);
    if (flag_now(vdp)) { mark_begin(upic, w, h, 320); flag_draw(upic, w, h, 320); mark_end(upic, w, h, 320); }
    if (led) { mark_begin(upic, w, h, 320); pcled_draw(upic, w, h, 320); mark_end(upic, w, h, 320); }
    fade_on = 1;
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++)
            if (upic[y * 320 + x] != base[y * 320 + x]) pic[(long)y * pitch + x] = fade_level(upic[y * 320 + x]);
}

/* The 16:9 picture's sides drawn from the VDP past the screen's edges (wide.c: the instant replay's 256 rink in the wide view): the
 * bench players and the bench floors there too, as in the middle (the men bench_draw placed this frame). The sides show the planes'
 * colours through pclayers_rgb, and no plane A. */
static uint32_t side_put(uint32_t c) { return fadec(c); }
/* the PC's pictures of this frame (pcspr_present's, not those in the cartridge's style) in columns x0..x1 of the screen, past its
 * edges (pic: its column 0): the 16:9 instant replay's sides, which wide.c draws from the VDP without the cartridge sprites they
 * replace (pclayers_vdp). A man in a penalty box going past the 256's edge showed as the PC's picture on one side of it and the
 * cartridge's sprite on the other, both at once, Abdul 2026-11-29 */
static void pcspr_sides(uint32_t *pic, int pitch, int x0, int x1, int h)
{
    for (int i = side_n - 1; i >= 0; i--) {
        if (side_list[i].gp || side_list[i].pc < 0) continue;
        const spr *s = side_list[i].ps ? side_list[i].ps : &P.f[side_list[i].pc];
        if (!s->px) continue;
        uint8_t pal[256][3];
        const uint8_t *rec = team_colours(side_list[i].away, pal);
        int sx0 = side_list[i].x - 128 - (side_list[i].flip ? s->w - 1 - s->xo : s->xo), sy0 = side_list[i].y - 128 - s->yo;
        if (sx0 + s->w <= x0 || sx0 >= x1) continue;
        for (int y = 0; y < s->h; y++)
            for (int x = 0; x < s->w; x++) {
                int v = s->px[y * s->w + (side_list[i].flip ? s->w - 1 - x : x)], X = sx0 + x, Y = sy0 + y;
                if (v == 255 || X < x0 || X >= x1 || Y < 0 || Y >= h) continue;
                if (side_list[i].flip) v = crest_flip(v);
                int r = rec[192 + v];
                pic[(long)Y * pitch + X] = fadec(0xFF000000u | (uint32_t)pal[r][0] << 16 | (uint32_t)pal[r][1] << 8 | pal[r][2]);
            }
    }
}
void pclayers_sides(const mdrt_vdp *vdp, uint32_t *out, int opitch, int M, int w, int h)
{
    if (!vdp || M <= 0 || fade_black || !(vdp->s.reg[1] & 0x40)) return;
    uint32_t *pic = out + M;                                     /* (the screen's column 0) */
    pcspr_sides(pic, opitch, -M, 0, h);
    pcspr_sides(pic, opitch, w, w + M, h);
    if (!benchfloor_view()) return;
    if (BN.drawn) { bench_cols(vdp, pic, opitch, -M, 0, h, 0, pclayers_rgb, side_put); bench_cols(vdp, pic, opitch, w, w + M, h, 0, pclayers_rgb, side_put); }
    benchfloor_cols(vdp, pic, opitch, -M, 0, h, 0, pclayers_rgb, side_put);
    benchfloor_cols(vdp, pic, opitch, w, w + M, h, 0, pclayers_rgb, side_put);
}

/* A colour RAM entry as the sides of the 16:9 picture show it (wide.c): white ice, through a fade as above. */
uint32_t pclayers_rgb(const mdrt_vdp *vdp, int i)
{
    uint32_t c = 0xFF000000u | mdrt_vdp_rgb(vdp->s.cram[i & 63], MDRT_RGB_GPGX);
    if (!fade_on) return whiteice_rgb(c);
    if (fade_black) return c;
    uint32_t b = 0xFF000000u | mdrt_vdp_rgb(fade_u[i & 63], MDRT_RGB_GPGX), wb = whiteice_rgb(b);
    return wb != b ? fade_level(wb) : c;
}

/* the select-sides screen's skater (frontend.c): NHL 95 PC's anthem frame 369 (standing on his line facing the camera, his crest showing) in team tm's
 * jersey which, side's colours otherwise, into out (ow x oh, 0xAARRGGBB, clear round him; his feet on the bottom row): 0, -1 none */
int pcspr_skater(int tm, int which, int side, uint32_t *out, int ow, int oh)
{
    if (!SDL_AtomicGet(&P.on) || !SDL_AtomicGet(&P.found) || !P.f[369].px) return -1;
    const spr *f = &P.f[369];
    uint8_t pal[256][3];
    const uint8_t *rec = jersey_colours_pc(tm, which, side & 1, 2, pal);
    memset(out, 0, sizeof(uint32_t) * (size_t)ow * (size_t)oh);
    int x0 = (ow - f->w) / 2, y0 = oh - f->h;
    for (int y = 0; y < f->h; y++)
        for (int x = 0; x < f->w; x++) {
            int v = f->px[y * f->w + x], X = x0 + x, Y = y0 + y;
            if (v == 255 || X < 0 || Y < 0 || X >= ow || Y >= oh) continue;
            int r = rec[192 + v];
            out[Y * ow + X] = 0xFF000000u | (uint32_t)pal[r][0] << 16 | (uint32_t)pal[r][1] << 8 | pal[r][2];
        }
    return 0;
}
