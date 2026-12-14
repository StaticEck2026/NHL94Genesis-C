/* Skin tones (skintone.h). How the faces are found:
 *
 *  - The cartridge's skaters (sort objects 0-11) each have characters of their own in video memory (setup94.asm:defaultsprites:
 *    VRchar, the size from dslist), so a sprite table entry's first character says whose it is. The faces are colours 6 and 7 of
 *    the team palettes (lines 2 and 3); the only other picture of a man's that uses them is the Stanley Cup held overhead (frames
 *    217-224, the cup's gold): in those frames only the rows below the cup are his face. The frame is told from the man's sprite
 *    table entries themselves (their sizes and places), not from the game's RAM, which runs ahead of the picture shown.
 *  - The face-off close-up (video94.asm:checkfo): its entries' characters are the face-off set's (faceoffvrcset, 179 of them);
 *    an entry's palette line says whose (fomen[0]'s home, fomen[1]'s visitors'), and the man is that side's taker (the skater
 *    whose assignment is afaceoffpl; the last one seen while the close-up stays up after the drop).
 *  - In the picture: each pixel's colour entry, layer and sprite table entry (vdpstack.h); a face pixel of a man with a tone of his
 *    own, still showing his colour (nothing of ours drawn over it), gets the tone's colour. Through a fade layers.c gives the
 *    picture as it is without the fade and fades what changed.
 *  - In the 16:9 sides: the VDP's sprite line (wide.c) against a copy with the face colours of the men of each tone cleared.
 *
 * The tones: 0 the cartridge's own (most players), 1 medium, 2 brown, 3 dark brown, 4 light tan (between 0 and 1: many East Asian,
 * South Asian and Arab players). Two Genesis colours each (light, shade), as the cartridge's own pair. */
#include "skintone.h"
#include "frame.h"
#include "../src/game.h"
#include "../src/rosters.h"
#include "../src/rom.h"
#include "native.h"
#include "layers.h"
#include "wide.h"
#include "vdpstack.h"
#include <mdrt/vdp.h>
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define TONES 5
static volatile int on, test_tone;
void skintone_set(int v) { __atomic_store_n(&on, v != 0, __ATOMIC_RELAXED); }
int skintone_on(void) { return __atomic_load_n(&on, __ATOMIC_RELAXED); }
void skintone_test(int t) { __atomic_store_n(&test_tone, t > 0 && t < TONES ? t : 0, __ATOMIC_RELAXED); }

/* the cartridge's sprites: colour 6 (light) and 7 (shade) in each tone, as the console's colour words (0BGR) */
static const uint16_t GEN[TONES][2] = { { 0x088C, 0x066A }, { 0x048A, 0x0268 }, { 0x0248, 0x0026 }, { 0x0226, 0x0024 }, { 0x068C, 0x046A } };
/* NHL 95 PC's: its highlight (85h), main (86h, 48h), second shade (49h) and shade (87h): the close-up's PC faces (the Game page's
 * Close-up faces, mods/pcsprites/host/pcsprites.c) */
static const uint32_t PC[TONES][4] = {
    { 0, 0, 0, 0 },
    { 0xDEA878, 0xC89060, 0xAA7046, 0x925E3A },
    { 0xAA704C, 0x925C3C, 0x76462C, 0x643A24 },
    { 0x764E38, 0x64402E, 0x4E3022, 0x40281C },
    { 0xEABC90, 0xD8A478, 0xBC8A60, 0xA4744C },
};
int skintone_pc(int t, int v, uint32_t *c)
{
    if (t <= 0 || t >= TONES) return 0;
    int k = v == 0x85 ? 0 : v == 0x86 || v == 0x48 ? 1 : v == 0x49 ? 2 : v == 0x87 ? 3 : -1;
    if (k < 0) return 0;
    *c = 0xFF000000u | PC[t][k];
    return 1;
}
/* ---- the players' tones -------------------------------------------------------------------------------------------------- */
/* the 1993-94 rosters' (the cartridge's, the Sega CD's, opening night's, the trade deadline's): their own players, by name. From the
 * NHL's photos where it has one (a modern roster set's skin.csv carries its own) */
static const struct { const char *name; int tone; } OLD[] = {
    { "Fred Brathwaite", 3 }, { "Grant Fuhr", 2 }, { "Donald Brashear", 2 }, { "Claude Vilgrain", 2 }, { "Darren Banks", 2 },
    { "Graeme Townshend", 1 }, { "Eldon Reddick", 2 }, { "Sandy McCarthy", 1 },
    { "Dirk Graham", 1 }, { "Reggie Savage", 3 }, { "Jim Paek", 4 },
};
static uint8_t tone_now[2][ROSTERS_MAX][RS_ROSTER];             /* (two, the one in use swapped in whole) */
static volatile int cur;

static void text(const struct RosterText *t, char *out, int room)
{
    int n = rd16(t->s) - 2, k = 0;
    if (n > RS_TEXT - 2) n = RS_TEXT - 2;
    for (int i = 0; i < n && k < room - 1 && t->s[2 + i]; i++) out[k++] = (char)t->s[2 + i];
    while (k && out[k - 1] == ' ') k--;
    out[k] = 0;
}
static int same(const char *a, const char *b)
{
    for (; *a && *b; a++, b++) if (tolower((unsigned char)*a) != tolower((unsigned char)*b)) return 0;
    return !*a && !*b;
}
/* skin.csv: team,number,name,tone (a header line first) */
struct row { char team[8], name[40]; int tone; };
static int read_csv(const char *dir, struct row **out)
{
    *out = NULL;
    if (!dir || !dir[0]) return 0;
    char path[1200];
    snprintf(path, sizeof path, "%s/skin.csv", dir);
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    char line[256];
    int n = 0, room = 0;
    while (fgets(line, sizeof line, f)) {
        char *c[4] = { line, NULL, NULL, NULL };
        int k = 1;
        for (char *p = line; *p && k < 4; p++) if (*p == ',') { *p = 0; c[k++] = p + 1; }
        if (k < 4 || !strcmp(c[0], "team")) continue;
        if (n == room) { room = room ? 2 * room : 64; struct row *r = realloc(*out, (size_t)room * sizeof **out); if (!r) break; *out = r; }
        struct row *r = &(*out)[n];
        snprintf(r->team, sizeof r->team, "%.7s", c[0]);
        snprintf(r->name, sizeof r->name, "%.39s", c[2]);
        r->tone = atoi(c[3]);
        if (r->tone > 0 && r->tone < TONES) n++;
    }
    fclose(f);
    return n;
}
void skintone_rosters(void)
{
    int next = !__atomic_load_n(&cur, __ATOMIC_ACQUIRE);
    memset(tone_now[next], 0, sizeof tone_now[next]);
    struct row *R = NULL;
    int n = read_csv(rosters_dir(), &R);
    for (int t = 0; t < ROSTERS_MAX; t++) {
        const struct RosterTeam *rt = &roster_team[t];
        char abbr[8];
        text(&rt->abbr, abbr, sizeof abbr);
        for (int p = 0; p < rt->players && p < RS_ROSTER; p++) {
            char name[RS_TEXT];
            text(&rt->player[p].name, name, sizeof name);
            if (!name[0]) continue;
            int tone = 0, by_name = 0;
            for (int i = 0; i < n; i++)
                if (same(R[i].name, name)) {
                    if (same(R[i].team, abbr)) { tone = R[i].tone; by_name = 0; break; }
                    if (!by_name) tone = R[i].tone, by_name = 1;     /* (the same name on another team: a national team's, an all-star's) */
                }
            if (!n) for (size_t i = 0; i < sizeof OLD / sizeof OLD[0]; i++) if (same(OLD[i].name, name)) tone = OLD[i].tone;
            tone_now[next][t][p] = (uint8_t)tone;
        }
    }
    free(R);
    __atomic_store_n(&cur, next, __ATOMIC_RELEASE);
}

int skintone_of(int sc)
{
    if (sc < 0 || sc > 11 || !skintone_on()) return 0;
    int tt = __atomic_load_n(&test_tone, __ATOMIC_RELAXED);
    if (tt) return tt;
    const struct SortObj *o = sortobj((uint16_t)sc);
    if (o->pnum >= RS_ROSTER) return 0;
    const struct Team *tm = loadTeamStruct(o, NULL);
    if (!tm || tm->tmteam >= ROSTERS_MAX) return 0;
    return tone_now[__atomic_load_n(&cur, __ATOMIC_ACQUIRE)][tm->tmteam][o->pnum];
}

static uint32_t gen_rgb(int t, int k) { return 0xFF000000u | mdrt_vdp_rgb(GEN[t][k], MDRT_RGB_GPGX); }
int skintone_port_draws(void) { return 1; }

/* ---- the cartridge's men in the VDP ------------------------------------------------------------------------------------ */
#define CUP0 217
#define CUPS 8
/* the rows of each cup frame (from its top piece's place) from which the 6 and 7 pixels are his face, not the cup: 217 shows none */
static const int8_t CUP_FACE[CUPS] = { 127, -29, -30, -31, -31, -32, -32, -28 };
static struct { int n; int16_t x[8], y[8]; uint8_t sz[8]; } cupf[CUPS];
static int cup_read;
static void cup_load(void)
{
    if (cup_read) return;
    cup_read = 1;
    const uint8_t *s = rom_ptr(ART(Sprites));
    const uint8_t *a2 = rom_ptr(ART(Sprites) + (uint32_t)(s[4] << 24 | s[5] << 16 | s[6] << 8 | s[7]));
    for (int f = 0; f < CUPS; f++) {
        int o = rd16(a2 + (CUP0 + f) * 2), e = rd16(a2 + (CUP0 + f) * 2 + 2), n = (e - o) / 8;
        if (n <= 0 || n > 8) continue;
        cupf[f].n = n;
        for (int k = 0; k < n; k++) {
            const uint8_t *p = a2 + o + 8 * k;
            cupf[f].x[k] = (int16_t)rd16(p); cupf[f].y[k] = (int16_t)rd16(p + 2); cupf[f].sz[k] = p[7] & 15;
        }
    }
}

#define MEN 14                         /* (0-11 the sort objects, 12 and 13 the face-off close-up's home and visiting takers) */
#define ENTS 24
#define FO_CHARS 179                   /* (FaceOff.anim's characters, from faceoffvrcset) */
typedef struct {
    int tone[MEN];
    int any;
    int8_t owner[80];                  /* each sprite table entry's man (-1: none of theirs) */
    int top[MEN];                      /* the first screen row of his face pixels (a cup frame: below the cup) */
    int count[MEN];                    /* his entries, in the table's order */
    uint8_t ents[MEN][ENTS];
} men;
static unsigned sat_of(const mdrt_vdp *v) { return (unsigned)(mdrt_vdp_reg(v, 5) & (mdrt_vdp_width(v) == 320 ? 0x7E : 0x7F)) << 9; }
static int ent_tile(const mdrt_vdp *v, unsigned sat, int e) { unsigned o = (sat + (unsigned)e * 8) & 0xFFFF; return (v->s.vram[(o + 4) & 0xFFFF] << 8 | v->s.vram[(o + 5) & 0xFFFF]) & 0x7FF; }
static int ent_x(const mdrt_vdp *v, unsigned sat, int e) { unsigned o = (sat + (unsigned)e * 8) & 0xFFFF; return (v->s.vram[(o + 6) & 0xFFFF] << 8 | v->s.vram[(o + 7) & 0xFFFF]) & 0x1FF; }
static int ent_y(const mdrt_vdp *v, int e) { return (v->sat[e * 8] << 8 | v->sat[e * 8 + 1]) & 0x3FF; }
static int ent_flip(const mdrt_vdp *v, unsigned sat, int e) { unsigned o = (sat + (unsigned)e * 8) & 0xFFFF; return v->s.vram[(o + 4) & 0xFFFF] >> 3 & 1; }

/* the cup frame man k shows (-1 none), and the screen row his face starts at */
static int cup_top(const mdrt_vdp *v, unsigned sat, const men *M, int k)
{
    int n = M->count[k];
    for (int f = 0; f < CUPS; f++) {
        if (cupf[f].n != n) continue;
        int e0 = M->ents[k][0], fl = ent_flip(v, sat, e0), ok = 1;
        for (int j = 0; j < n && ok; j++) {
            int e = M->ents[k][j], sz = v->sat[e * 8 + 2] & 15;
            if (sz != cupf[f].sz[j]) { ok = 0; break; }
            int xx0 = fl ? -((((cupf[f].sz[0] & 0xC) + 4) << 1)) - cupf[f].x[0] : cupf[f].x[0];
            int xxj = fl ? -((((cupf[f].sz[j] & 0xC) + 4) << 1)) - cupf[f].x[j] : cupf[f].x[j];
            if (((ent_x(v, sat, e) - ent_x(v, sat, e0)) & 0x1FF) != ((xxj - xx0) & 0x1FF)) ok = 0;
            if (((ent_y(v, e) - ent_y(v, e0)) & 0x3FF) != ((cupf[f].y[j] - cupf[f].y[0]) & 0x3FF)) ok = 0;
        }
        if (ok) return ent_y(v, e0) - 128 - cupf[f].y[0] + CUP_FACE[f];
    }
    return -10000;
}
/* the face-off close-up's takers (sort objects, -1 none): the skater of each side whose assignment is the face off's; kept while the
 * close-up stays up after the drop (they have new assignments by then) */
static int fo_taker[2] = { -1, -1 };
static void takers(void)
{
    int now[2] = { -1, -1 };
    for (int k = 0; k < 12; k++) {
        const struct SortObj *o = sortobj((uint16_t)k);
        if (o->asslist[o->assnum & 7] == afaceoffpl) now[o->pflags & (1 << pfteam) ? 1 : 0] = k;
    }
    for (int s = 0; s < 2; s++) if (now[s] >= 0) fo_taker[s] = now[s];
}
int skintone_fo_tone(int side)
{
    if (side < 0 || side > 1 || !skintone_on()) return 0;
    takers();
    return fo_taker[side] >= 0 ? skintone_of(fo_taker[side]) : 0;
}
/* the men with a tone on the screen of VDP v: 0 none */
static int men_find(const mdrt_vdp *v, men *M)
{
    M->any = 0;
    for (int k = 0; k < 12; k++) M->any |= (M->tone[k] = skintone_of(k)) != 0;
    takers();
    for (int s = 0; s < 2; s++) M->any |= (M->tone[12 + s] = fo_taker[s] >= 0 ? skintone_of(fo_taker[s]) : 0) != 0;
    if (!M->any) return 0;
    cup_load();
    /* each man's characters: from his VRchar up to the next object's (the screen objects', the pads', the 16 sort objects') */
    uint16_t starts[27];
    int ns = 0;
    for (int i = 0; i < 4; i++) starts[ns++] = g.sso[i].VRchar;
    for (int i = 0; i < 7; i++) starts[ns++] = g.pads[i].VRchar;
    for (int i = 0; i < 16; i++) starts[ns++] = sortobj((uint16_t)i)->VRchar;
    int lo[12], hi[12];
    for (int k = 0; k < 12; k++) {
        lo[k] = sortobj((uint16_t)k)->VRchar; hi[k] = 0x800;
        for (int i = 0; i < ns; i++) if (starts[i] > lo[k] && starts[i] < hi[k]) hi[k] = starts[i];
    }
    for (int k = 0; k < MEN; k++) { M->count[k] = 0; M->top[k] = -10000; }
    /* the close-up: its characters, and each side's palette line (FaceOff.anim's men are line 2's; checkfo xors fomen's attribute
     * into the tile word: the visitors' turns it to line 3) */
    int fo0 = g.faceoffvrcset & 0x7FF, foline[2];
    for (int s = 0; s < 2; s++) foline[s] = (int16_t)g.fomen[s].frame > 0 ? 2 ^ (g.fomen[s].attribute >> 13 & 3) : -1;
    if (foline[0] == foline[1]) foline[0] = foline[1] = -1;     /* (not told apart) */
    memset(M->owner, -1, sizeof M->owner);
    unsigned sat = sat_of(v);
    int e = 0;
    for (int n = 0; n < 80; n++) {
        int t = ent_tile(v, sat, e), k = -1;
        if (t >= fo0 && t < fo0 + FO_CHARS) {                    /* (the close-up's: before the men's, the last man's reach runs to the end) */
            unsigned o = (sat + (unsigned)e * 8) & 0xFFFF;
            int line = v->s.vram[(o + 4) & 0xFFFF] >> 5 & 3;
            k = line == foline[0] ? 12 : line == foline[1] ? 13 : -1;
        } else
            for (int j = 0; j < 12; j++) if (t >= lo[j] && t < hi[j]) { k = j; break; }
        if (k >= 0) { M->owner[e] = (int8_t)k; if (M->count[k] < ENTS) M->ents[k][M->count[k]++] = (uint8_t)e; }
        int link = v->sat[e * 8 + 3] & 0x7F;
        if (!link || link >= 80) break;
        e = link;
    }
    for (int k = 0; k < 12; k++) if (M->tone[k] && M->count[k] && M->count[k] <= 8) M->top[k] = cup_top(v, sat, M, k);
    return 1;
}
static int face_entry(int i) { return i >= 32 && i < 64 && ((i & 15) == 6 || (i & 15) == 7); }
static int in_game(void) { return pclayers_game_shown() || pclayers_fade_now.rink; }

void skintone_present(const mdrt_vdp *v, uint32_t *pic, int w, int h, int pitch)
{
    if (!skintone_on() || w > 320 || h > 240 || !in_game() || !(v->s.reg[1] & 0x40) || pclayers_fade_now.black) return;
    static men M;
    if (!men_find(v, &M)) return;
    static uint8_t ix[320 * 240], wh[320 * 240], en[320 * 240];
    vdpstack_use(v);
    vdpstack_view vw = { 0, NULL, NULL };
    vdpstack_draw(&vw, ix, wh, en, 0, h);
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            int i = ix[y * 320 + x];
            if ((wh[y * 320 + x] & 7) != VS_S || !face_entry(i) || en[y * 320 + x] >= 80) continue;
            int k = M.owner[en[y * 320 + x]];
            if (k < 0 || !M.tone[k] || y < M.top[k]) continue;
            uint32_t *p = &pic[(long)y * pitch + x];
            if ((*p & 0xFFFFFF) != (mdrt_vdp_rgb(v->s.cram[i], MDRT_RGB_GPGX) & 0xFFFFFF)) continue;   /* (something of ours over him) */
            *p = pclayers_faded(gen_rgb(M.tone[k], (i & 15) - 6));
        }
}

/* clear colours 6 and 7 of man k's characters in d (rows from his face's top) */
static void clear_face(mdrt_vdp *d, const mdrt_vdp *v, unsigned sat, const men *M, int k)
{
    for (int j = 0; j < M->count[k]; j++) {
        int e = M->ents[k][j], sz = v->sat[e * 8 + 2] & 15, cw = ((sz >> 2) & 3) + 1, chh = (sz & 3) + 1;
        int t0 = ent_tile(v, sat, e), y0 = ent_y(v, e) - 128;
        unsigned o = (sat + (unsigned)e * 8) & 0xFFFF;
        int vf = v->s.vram[(o + 4) & 0xFFFF] >> 4 & 1;
        for (int cx = 0; cx < cw; cx++)
            for (int cy = 0; cy < chh; cy++) {
                unsigned base = (unsigned)((t0 + cx * chh + cy) & 0x7FF) << 5;
                for (int py = 0; py < 8; py++) {
                    int row = y0 + (vf ? (chh - 1 - cy) * 8 + 7 - py : cy * 8 + py);
                    if (row < M->top[k]) continue;
                    for (int b = 0; b < 4; b++) {
                        uint8_t *p = &d->s.vram[(base + (unsigned)(py * 4 + b)) & 0xFFFF];
                        if ((*p >> 4) == 6 || (*p >> 4) == 7) *p &= 0x0F;
                        if ((*p & 15) == 6 || (*p & 15) == 7) *p &= 0xF0;
                    }
                }
            }
    }
}
void skintone_sides(const mdrt_vdp *vdp, uint32_t *out, int opitch, int M_, int vm, int w, int h)
{
    if (!skintone_on() || M_ <= 0 || M_ > 64 || !in_game() || !(vdp->s.reg[1] & 0x40) || pclayers_fade_now.black) return;
    const mdrt_vdp *v0 = pclayers_vdp();
    if (!v0) v0 = vdp;
    static men M;
    if (!men_find(v0, &M)) return;
    unsigned sat = sat_of(v0);
    static mdrt_vdp cl[TONES];
    int have[TONES] = { 0 };
    for (int k = 0; k < MEN; k++) {
        int t = M.tone[k];
        if (!t || !M.count[k]) continue;
        if (!have[t]) { cl[t] = *v0; have[t] = 1; }
        clear_face(&cl[t], v0, sat, &M, k);
    }
    static uint8_t ia[WIDE_MAX_W], iu[WIDE_MAX_W];
    for (int y = 0; y < h; y++) {
        wide_line(v0, y, vm, WIDE_S, ia);
        uint32_t *o = out + (long)y * opitch;
        for (int t = 1; t < TONES; t++) {
            if (!have[t]) continue;
            wide_line(&cl[t], y, vm, WIDE_S, iu);
            for (int kk = 0; kk < 2 * M_; kk++) {
                int x = kk < M_ ? kk : w + kk;
                int i = ia[x];
                if (!face_entry(i) || iu[x] == i) continue;              /* (not a face pixel of this tone's men) */
                if (o[x] != pclayers_rgb(vdp, i)) continue;              /* (a plane or something of ours in front of him) */
                o[x] = pclayers_faded(gen_rgb(t, (i & 15) - 6));
            }
        }
    }
}
