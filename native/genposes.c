/* NHL 95 PC's poses in the cartridge's style: the frames NHL 94 Genesis never had (the anthem's line-up, the PC's face off stances,
 * the referee's skating, signals and falls, the goalie's PC saves, the blocks, the Cup's presenter ...), redrawn by Abdul in the
 * cartridge's palette and style (EA-NHL-Tools NHL-exclusive-sprites-PC-colors/pc_to_genesis_backport). With the cartridge's
 * sprites (the Game page's PC player sprites off), native/pcspr.c draws these where the PC game shows a pose the cartridge has
 * no art for; the game itself is not touched.
 *
 * The folder is read as it is in that repository, beside the program (or in the EA-NHL-Tools checkout next to this one, or
 * NHL94_PCPOSES): frame_table.csv names each 95 PC frame (counted from 0) and its files: pack/pc_N_tiles.bin, the 8 x 8 tiles of 4
 * bits a pixel (32 bytes each), and frames/pc_N_sprites_org.bin, its pieces as the cartridge stores its own (8 bytes: x, y from the
 * frame's origin, the first tile, the attribute's high byte with the palette line in bits 5-6 and the flips in bits 3-4, the size
 * (w - 1) * 4 + (h - 1) in tiles, the tiles of a piece column by column). ../docs/coverage/map_pc_frame_to_genesis.csv adds the
 * PC frames that are only a redraw of one of the cartridge's ("94G native": its frame, mirrored or not). A team's frames use
 * palette line 2 (the visitors' sprites line 3), a referee's or an item's lines 0 and 1, as the cartridge's sprites do. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "game.h"
#include "rom.h"
#include "rosters.h"
#include "genposes.h"

#define GP_N 1150
static struct {
    int have;
    char dir[700];
    genpic f[GP_N];                          /* (the backport's frames, by PC frame) */
    int16_t nat[GP_N];                       /* (a PC frame drawn by one of the cartridge's: its frame, 0 none) */
    uint8_t natflip[GP_N];
} GP;
static genpic cart[1024];                    /* (the cartridge's frames, decoded once when asked for) */

static uint8_t *slurp(const char *path, long *n)
{
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    uint8_t *b = sz > 0 ? malloc((size_t)sz + 1) : NULL;
    if (b && fread(b, 1, (size_t)sz, f) != (size_t)sz) { free(b); b = NULL; }
    fclose(f);
    if (b) b[sz] = 0;
    *n = b ? sz : 0;
    return b;
}

static int rd16s(const uint8_t *p) { return (int16_t)(p[0] << 8 | p[1]); }

/* pieces (8 bytes each) and their tiles into a picture: px 0 clear, else the palette line * 16 + the colour */
static int decode(const uint8_t *pc, int n, const uint8_t *tiles, long tbytes, genpic *out)
{
    int x0 = 1 << 30, y0 = 1 << 30, x1 = -(1 << 30), y1 = -(1 << 30);
    for (int i = 0; i < n; i++) {
        const uint8_t *p = pc + 8 * i;
        int x = rd16s(p), y = rd16s(p + 2), w = ((p[7] >> 2) & 3) + 1, h = (p[7] & 3) + 1;
        if (x < x0) x0 = x;
        if (y < y0) y0 = y;
        if (x + 8 * w > x1) x1 = x + 8 * w;
        if (y + 8 * h > y1) y1 = y + 8 * h;
    }
    if (n <= 0 || x1 <= x0 || y1 <= y0 || x1 - x0 > 256 || y1 - y0 > 256) return 0;
    out->w = x1 - x0;
    out->h = y1 - y0;
    out->xo = -x0;
    out->yo = -y0;
    out->px = calloc((size_t)out->w * out->h, 1);
    if (!out->px) return 0;
    for (int i = 0; i < n; i++) {
        const uint8_t *p = pc + 8 * i;
        int x = rd16s(p) - x0, y = rd16s(p + 2) - y0, w = ((p[7] >> 2) & 3) + 1, h = (p[7] & 3) + 1;
        int tile = p[4] << 8 | p[5], line = (p[6] >> 5) & 3, hf = (p[6] >> 3) & 1, vf = (p[6] >> 4) & 1;
        for (int c = 0; c < w; c++)
            for (int r = 0; r < h; r++) {
                long t = (long)(tile + c * h + r) * 32;
                if (t < 0 || t + 32 > tbytes) continue;
                int tx = hf ? w - 1 - c : c, ty = vf ? h - 1 - r : r;
                for (int yy = 0; yy < 8; yy++)
                    for (int xx = 0; xx < 8; xx++) {
                        int v = tiles[t + yy * 4 + xx / 2];
                        v = xx & 1 ? v & 15 : v >> 4;
                        if (!v) continue;
                        int px = x + tx * 8 + (hf ? 7 - xx : xx), py = y + ty * 8 + (vf ? 7 - yy : yy);
                        out->px[py * out->w + px] = (uint8_t)(line * 16 + v);
                    }
            }
    }
    return 1;
}

/* a CSV line's fields (in place; a field in quotes may hold commas) */
static int fields(char *s, char **f, int max)
{
    int n = 0;
    s[strcspn(s, "\r\n")] = 0;
    while (n < max) {
        if (*s == '"') {
            f[n++] = ++s;
            char *q = strchr(s, '"');
            if (!q) break;
            *q = 0;
            s = q + 1;
        } else {
            f[n++] = s;
        }
        char *c = strchr(s, ',');
        if (!c) break;
        *c = 0;
        s = c + 1;
    }
    return n;
}
static int col(char **h, int n, const char *name) { for (int i = 0; i < n; i++) if (!strcmp(h[i], name)) return i; return -1; }

static int load_dir(const char *dir)
{
    char path[800];
    long n;
    if (snprintf(path, sizeof path, "%s/frame_table.csv", dir) >= (int)sizeof path) return 0;
    char *t = (char *)slurp(path, &n);
    if (!t) return 0;
    char *h[32], *f[32], *line = t, *next;
    int got = 0, nh = 0, cpc = -1, ctl = -1, cpi = -1;
    for (int first = 1; line && *line; line = next, first = 0) {
        next = strchr(line, '\n');
        if (next) *next++ = 0;
        if (first) { nh = fields(line, h, 32); cpc = col(h, nh, "pc_frame"); ctl = col(h, nh, "tiles_file"); cpi = col(h, nh, "pieces_file"); continue; }
        if (cpc < 0 || ctl < 0 || cpi < 0) break;
        if (fields(line, f, 32) < nh) continue;
        int pc = atoi(f[cpc]);
        if (pc < 0 || pc >= GP_N || GP.f[pc].px) continue;
        long tn = 0, pn = 0;
        uint8_t *tiles = snprintf(path, sizeof path, "%s/%s", dir, f[ctl]) < (int)sizeof path ? slurp(path, &tn) : NULL;
        uint8_t *pcs = snprintf(path, sizeof path, "%s/%s", dir, f[cpi]) < (int)sizeof path ? slurp(path, &pn) : NULL;
        if (tiles && pcs && pn >= 8 && decode(pcs, (int)(pn / 8), tiles, tn, &GP.f[pc])) got++;
        free(tiles);
        free(pcs);
    }
    free(t);
    if (!got) return 0;
    t = snprintf(path, sizeof path, "%s/../docs/coverage/map_pc_frame_to_genesis.csv", dir) < (int)sizeof path ? (char *)slurp(path, &n) : NULL;   /* (optional: the PC's redraws of the cartridge's frames) */
    if (t) {
        int cs = -1, cg = -1, cm = -1;
        cpc = -1;
        line = t;
        for (int first = 1; line && *line; line = next, first = 0) {
            next = strchr(line, '\n');
            if (next) *next++ = 0;
            if (first) { nh = fields(line, h, 32); cpc = col(h, nh, "pc_frame"); cs = col(h, nh, "genesis_source"); cg = col(h, nh, "g94_frame"); cm = col(h, nh, "g94_mirrored"); continue; }
            if (cpc < 0 || cs < 0 || cg < 0 || cm < 0) break;
            if (fields(line, f, 32) < nh || strncmp(f[cs], "94G native", 10)) continue;
            int pc = atoi(f[cpc]), g94 = atoi(f[cg]);
            if (pc < 0 || pc >= GP_N || g94 <= 0 || g94 >= 1024) continue;
            GP.nat[pc] = (int16_t)g94;
            GP.natflip[pc] = f[cm][0] == 'T';
        }
        free(t);
    }
    return got;
}

int genposes_load(const char *base)
{
    const char *e = getenv("NHL94_PCPOSES");
    char cand[8][700];
    int nc = 0;
    if (e) snprintf(cand[nc++], sizeof cand[0], "%s", e);
    static const char *const sub[3] = { "pc_to_genesis_backport", "NHL-exclusive-sprites-PC-colors/pc_to_genesis_backport",
                                        "../../EA-NHL-Tools/NHL-exclusive-sprites-PC-colors/pc_to_genesis_backport" };
    for (int i = 0; i < 3; i++) snprintf(cand[nc++], sizeof cand[0], "%s/%s", base, sub[i]);
    for (int i = 0; i < 3; i++) snprintf(cand[nc++], sizeof cand[0], "./%s", sub[i]);
    for (int i = 0; i < nc && !GP.have; i++) {
        int got = load_dir(cand[i]);
        if (got) {
            GP.have = 1;
            memcpy(GP.dir, cand[i], sizeof GP.dir);
            fprintf(stderr, "PC poses: %d of NHL 95 PC's frames in the cartridge's style from %s\n", got, cand[i]);
        }
    }
    return GP.have;
}

int genposes_have(void) { return GP.have; }
const char *genposes_dir(void) { return GP.have ? GP.dir : NULL; }
const genpic *genposes_pc(int pc) { return GP.have && pc >= 0 && pc < GP_N && GP.f[pc].px ? &GP.f[pc] : NULL; }
int genposes_native(int pc, int *flip)
{
    if (!GP.have || pc < 0 || pc >= GP_N || !GP.nat[pc]) return 0;
    if (flip) *flip = GP.natflip[pc];
    return GP.nat[pc];
}

/* the cartridge's frame fr (as addframe2 reads it: Sprites' frame table, Spritetiles' tiles), decoded once (the game thread only) */
const genpic *genposes_cart(int fr)
{
    if (fr <= 0 || fr >= 1024) return NULL;
    if (cart[fr].px) return &cart[fr];
    const uint8_t *a2 = rom_ptr(ART(Sprites) + rd32(rom_ptr(ART(Sprites)) + 4));
    unsigned idx = (unsigned)fr * 2;
    if (!((int16_t)idx < (int16_t)rd16(a2 + 2))) return NULL;
    int n = (rd16(a2 + idx + 2) - rd16(a2 + idx)) >> 3;
    if (n <= 0 || n > 16) return NULL;
    const uint8_t *pcs = a2 + rd16(a2 + idx);
    int maxt = 0;
    for (int i = 0; i < n; i++) {
        const uint8_t *p = pcs + 8 * i;
        int t = (p[4] << 8 | p[5]) + (((p[7] >> 2) & 3) + 1) * ((p[7] & 3) + 1);
        if (t > maxt) maxt = t;
    }
    if (!decode(pcs, n, rom_ptr(ART(Spritetiles)), (long)maxt * 32, &cart[fr])) return NULL;
    return &cart[fr];
}
