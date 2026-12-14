/* RULE_PCSPRITES: the players in NHL 95 PC's pictures, as the NHL 94 Genesis ROM's pcsprites mod draws them (NHL94Genesis
 * mods/pcsprites, src/pcsprites/pcs94.asm): the same data, the same choices, here in C.
 *
 * The ROM's data (its build's output/pcs/ files, made by the jersey-templates scripts from NHL 95 PC's pictures and the cartridge's
 * own sprites) is never in this repository: it is read at run time from a folder the host names (pcs_dir_hook: mods/pcsprites/host/pcsprites.c,
 * the roster set's pcs/ folder, then pcs/ beside the program). Its files and their layout are the ROM's (its docs/README.md):
 *
 *   pcsnum.inc     PcsNumBase (base templates: the 4 MB cartridge's), PcsNumTeams
 *   pcsgeom.bin    the base templates' one frame table (the cartridge's format); tile word 16 x the piece's place, $C000 + a crest map
 *   pcslst.bin     per base template a pool tile number per piece;  pcspool.bin the pool's tiles
 *   pcsbanks.bin   the SSF2 templates, 512 KB each: 'PCSB', bank word, 8, a full frame table, tiles counted from the bank's start
 *   pcsteams.bin   per jersey (teams x home, away, then every team's alternates) 68 bytes: SSF2 template (-1 none), 16 colours,
 *                  base template, 16 colours
 *   pcsalts.bin, pcsjname.bin   the jersey selector's alternates and names
 *   pcsanthem.bin  the selector's skater per template (NHL 95 PC's anthem frame drawn through the template, 480 bytes: template slots)
 *   pcsalut.bin    per jersey two words: the skater's template for its SSF2 half, for its base half
 *   pcsacrest.bin  the skater's crest pixels (optional): nibble number word, crest cell + 1, 0; $FFFF ends. Coloured per jersey (pcsclut)
 *   pcstpl.bin     per template its bank (0 base);  pcslut.bin per jersey stock slot -> template slot (SSF2 16, base 16)
 *   pcsilut.bin    the centre ice crest's own slot tables (optional): jersey word, SSF2 16, base 16 for each jersey whose crest table differs
 *                  from pcslut (the worn jersey's colours, or the league's pick in art/ice/jersey/maps.csv); $FFFF ends
 *   pcsfolut.bin   home x visitors x 4: the face off's (and the benches') joint 8 byte nibble table
 *   pcsclut.bin, pcscrest.bin   crest cell tables (SSF2 32, base 32 a jersey) and 8 x 8 crest maps
 *   pcsbox.bin, pcsboxc.bin, pcscrowd.bin   the penalty box men (14 chars a template), the front view's crest map, their frame table
 *   pcsfocrf.bin   (optional, RULE_FACEOFF_PC 2) per jersey a long (its list), each list: word nibble number in frames 1-3's block,
 *                  r, g, b, coverage; $FFFF ends: the crest in the logo's own colours, drawn over the picture (pcs_fo_crest)
 *   pcsfoface.bin  (optional, RULE_FACEOFF_PC 1 or 2 with the Game page's Close-up faces at PC) one list for every jersey: word nibble
 *                  number in frames 1-6's block, byte k (0 light, 1 cheek, 2 neck, 3 jaw, 4 eye), 0; $FFFF ends: NHL 95 PC's face
 *                  shading over the takers' faces, drawn over the picture through each taker's skin tone (pcs_fo_face)
 *   pcsfomap.bin, pcsfo.bin, pcsfocr.bin, pcsfopak.bin   (optional, RULE_FACEOFF_PC) the face off's close-up: each cartridge tile's place in a
 *                  template's block (255 the referee's), per template its 151 tiles (frames 1-3, then 4-6) in NHL 95 PC's jersey parts,
 *                  per jersey two longs (its SSF2 half's, its base half's crest list): word nibble number in the block, byte slot, 0; $FFFF ends;
 *                  per cartridge tile starting a piece, the char its piece goes to when both takers are of one hand
 *                  (pcsfo.bin has the base templates' blocks; an SSF2 template's is in its bank of pcsbanks.bin at $7E000)
 *
 * The cartridge pages a template's bank into its SSF2 window ($300000 home, $380000 visitors); here each side has a window on the
 * 68k bus the VDP's DMA reads (PCS_WIN, pcs_far: rom.c's far bytes): the SSF2 bank's 512 KB, or the base template's pool tiles laid
 * out once at load. The rule is off/on: on, each jersey is in its own (SSF2) template
 * where the data has one, else its nearest base template, as the ROM finds them on its largest cartridge.
 *
 * Hooks (src/): addframe2 (pcs_frames, pcs_piece_src: PcsFrameTable, PcsTileFix), setplayercolors (pcs_colours: PcsSetColors and
 * PcsBoxLoad), LoadHomeTeamGfx (pcs_load_home: PcsHomeGfx, PcsBenchFix), the face off's tiles (pcs_load_fo: PcsFoLoad),
 * ReloadCrowdTiles (pcs_crowd_reloaded), showcrowd (pcs_crowd_frames: PcsCrowdFr, PcsCrowdTile). The jersey choice is the
 * select-sides screen's (the ROM's controller setup selector: pcs_jerseys). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "game.h"
#include "hal.h"
#include "rom.h"
#include "rosters.h"
#include "rules.h"
#include "symbols_gen.h"
#include "pcsprites.h"
#include "anim_gen.h"

#define PCS_WIN 0xC00000u          /* the two sides' windows, 512 KB each (home, visitors): nothing else is there on the bus (the season's
                                    * images end below 0xC00000, mods/arenas/arenas.c's maps are 0xD00000-0xD5FFFF, NHL 93's fight frames 0xD80000 up) */
#define PCS_WIN_SIZE 0x80000u
#define PCS_SKIP 32u               /* a base template's tiles start one tile into its window: a DMA from 0xC00000-0xC0001F reads the VDP's
                                    * ports, not the bus (Abdul 2026-12-14: a block on a home man's back at the face off, his jersey a base
                                    * template's; the SSF2 banks' first tile is their 'PCSB' header, never sent) */
#define PCS_MISC 0xD70000u         /* each player's crest tile (12 x 32 bytes), then the remap tables */
#define MISC_NIB 0x200u            /* the home jersey's nibble table (centre ice) */
#define MISC_PAIR 0x208u           /* the pair's joint table (face off, box doors) */
#define MISC_FO 0x400u             /* RULE_FACEOFF_PC: three blocks of 76 tiles (home's set, visitors' set, the visitor's packed frame) */
#define JREC 68
#define NEXTRA 12                  /* the SSF2 templates (PcsNumExtra) */

const char *(*pcs_dir_hook)(int k);

static struct {
    int tried, ok;
    char dir[600], why[200];
    int nbase, nteams, njerseys, npieces, ntpl, nbanks;   /* nbanks: SSF2 banks found in pcsbanks.bin */
    uint8_t *teams, *alts, *jname, *alut, *anthem, *acrest, *tpl, *lut, *ilut, *folut, *clut, *crest, *box, *boxc, *crowd, *geom, *lst, *pool, *banks;
    uint8_t *fo, *fomap, *focr, *fopak;    /* (optional: the face off's close-up per template, RULE_FACEOFF_PC) */
    uint8_t *folog, *fojt;                 /* (optional: its logical colours and each jersey's table, used in place of pcsfo.bin's) */
    uint8_t *focrf;                        /* (optional: each jersey's full-colour crest, RULE_FACEOFF_PC 2: pcs_fo_crest) */
    uint8_t *foface;                       /* (optional: NHL 95 PC's face shading on the close-up's takers: pcs_fo_face) */
    size_t nteams_b, nalts_b, njname_b, nalut_b, nanthem_b, nacrest_b, ntpl_b, nlut_b, nilut_b, nfolut_b, nclut_b, ncrest_b, nbox_b, nboxc_b, ncrowd_b,
           ngeom_b, nlst_b, npool_b, nbanks_b, nfo_b, nfomap_b, nfocr_b, nfopak_b, nfolog_b, nfojt_b, nfocrf_b, nfoface_b;
    uint8_t **img;                 /* per base template: its tiles laid out (the window), and per piece where its tiles start */
    uint32_t *imgn, **off;
} D;

static uint8_t misc[0x2400];                   /* (0x400 on: the face off's tiles on their way to VRAM, MISC_FO) */
static const uint8_t zero[4];

static unsigned be16(const uint8_t *p) { return (unsigned)(p[0] << 8 | p[1]); }

/* ---- the data ---- */

static uint8_t *slurp(const char *dir, const char *name, size_t *n)
{
    char p[800];
    snprintf(p, sizeof p, "%s/%s", dir, name);
    FILE *f = fopen(p, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long len = ftell(f);
    fseek(f, 0, SEEK_SET);
    uint8_t *b = len > 0 ? malloc((size_t)len) : NULL;
    if (b && fread(b, 1, (size_t)len, f) != (size_t)len) { free(b); b = NULL; }
    fclose(f);
    *n = b ? (size_t)len : 0;
    return b;
}

static int inc_value(const char *dir, const char *name)
{
    size_t n;
    char *t = (char *)slurp(dir, "pcsnum.inc", &n);
    if (!t) return -1;
    char *s = realloc(t, n + 1);
    if (!s) { free(t); return -1; }
    s[n] = 0;
    int v = -1;
    for (char *p = strstr(s, name); p; p = strstr(p + 1, name)) {
        char *q = p + strlen(name);
        while (*q == ' ' || *q == '\t') q++;
        if (strncmp(q, "equ", 3)) continue;
        v = atoi(q + 3);
        break;
    }
    free(s);
    return v;
}

static void unload(void)
{
    uint8_t **all[] = { &D.teams, &D.alts, &D.jname, &D.alut, &D.anthem, &D.acrest, &D.tpl, &D.lut, &D.ilut, &D.folut, &D.clut, &D.crest, &D.box, &D.boxc,
                        &D.crowd, &D.geom, &D.lst, &D.pool, &D.banks, &D.fo, &D.fomap, &D.focr, &D.fopak, &D.folog, &D.fojt, &D.focrf, &D.foface };
    for (unsigned i = 0; i < sizeof all / sizeof all[0]; i++) { free(*all[i]); *all[i] = NULL; }
    if (D.img) for (int t = 0; t < D.nbase; t++) { free(D.img[t]); free(D.off[t]); }
    free(D.img); free(D.off); free(D.imgn);
    D.img = NULL; D.off = NULL; D.imgn = NULL;
    D.ok = 0;
}

static int fail(const char *dir, const char *why)
{
    snprintf(D.why, sizeof D.why, "%s: %s", dir, why);
    unload();
    return 0;
}

/* a piece's tiles (the cartridge's sizetab: its size byte) */
static unsigned piece_tiles(const uint8_t *p) { return rom_ptr(SYM_sizetab)[p[7]]; }

static int load(const char *dir)
{
    unload();
    D.nbase = inc_value(dir, "PcsNumBase");
    D.nteams = inc_value(dir, "PcsNumTeams");
    if (D.nbase <= 0 || D.nteams <= 0) return fail(dir, "no pcsnum.inc (PcsNumBase, PcsNumTeams)");
    struct { const char *name; uint8_t **b; size_t *n; int need; } f[] = {
        { "pcsteams.bin", &D.teams, &D.nteams_b, 1 }, { "pcsalts.bin", &D.alts, &D.nalts_b, 1 }, { "pcsjname.bin", &D.jname, &D.njname_b, 1 },
        { "pcsalut.bin", &D.alut, &D.nalut_b, 1 }, { "pcsanthem.bin", &D.anthem, &D.nanthem_b, 1 }, { "pcstpl.bin", &D.tpl, &D.ntpl_b, 1 },
        { "pcslut.bin", &D.lut, &D.nlut_b, 1 }, { "pcsfolut.bin", &D.folut, &D.nfolut_b, 1 }, { "pcsclut.bin", &D.clut, &D.nclut_b, 1 },
        { "pcscrest.bin", &D.crest, &D.ncrest_b, 1 }, { "pcsbox.bin", &D.box, &D.nbox_b, 1 }, { "pcsboxc.bin", &D.boxc, &D.nboxc_b, 1 },
        { "pcscrowd.bin", &D.crowd, &D.ncrowd_b, 1 }, { "pcsgeom.bin", &D.geom, &D.ngeom_b, 1 }, { "pcslst.bin", &D.lst, &D.nlst_b, 1 },
        { "pcspool.bin", &D.pool, &D.npool_b, 1 }, { "pcsbanks.bin", &D.banks, &D.nbanks_b, 0 }, { "pcsacrest.bin", &D.acrest, &D.nacrest_b, 0 },
        { "pcsfo.bin", &D.fo, &D.nfo_b, 0 }, { "pcsfomap.bin", &D.fomap, &D.nfomap_b, 0 }, { "pcsfocr.bin", &D.focr, &D.nfocr_b, 0 }, { "pcsfopak.bin", &D.fopak, &D.nfopak_b, 0 },
        { "pcsfolog.bin", &D.folog, &D.nfolog_b, 0 }, { "pcsfojt.bin", &D.fojt, &D.nfojt_b, 0 },
        { "pcsfocrf.bin", &D.focrf, &D.nfocrf_b, 0 }, { "pcsfoface.bin", &D.foface, &D.nfoface_b, 0 },
        { "pcsilut.bin", &D.ilut, &D.nilut_b, 0 },
    };
    for (unsigned i = 0; i < sizeof f / sizeof f[0]; i++) {
        *f[i].b = slurp(dir, f[i].name, f[i].n);
        if (!*f[i].b && f[i].need) { char w[80]; snprintf(w, sizeof w, "no %s", f[i].name); return fail(dir, w); }
    }
    /* every size checked against the others before anything is read through it */
    D.njerseys = (int)(D.nteams_b / JREC);
    D.ntpl = (int)(D.ntpl_b / 2);
    if (D.nteams_b % JREC || D.njerseys < 2 * D.nteams) return fail(dir, "pcsteams.bin is not 68 bytes a jersey");
    if (D.nalts_b < (size_t)D.nteams * 4) return fail(dir, "pcsalts.bin is short");
    if (D.njname_b < (size_t)D.njerseys * 16 || D.nalut_b < (size_t)D.njerseys * 4 || D.nlut_b < (size_t)D.njerseys * 32 ||
        D.nclut_b < (size_t)D.njerseys * 64) return fail(dir, "a jersey table is short");
    if (D.nfolut_b < (size_t)D.nteams * D.nteams * 32) return fail(dir, "pcsfolut.bin is short");
    if (D.nboxc_b < 6 * 64 || D.ntpl < D.nbase || D.nbox_b < (size_t)D.ntpl * 14 * 32) return fail(dir, "a table is short");
    if (D.ngeom_b < 4 || be16(D.geom) < 4 || be16(D.geom) > D.ngeom_b || (D.ngeom_b - be16(D.geom)) % 8) return fail(dir, "pcsgeom.bin is not a frame table");
    D.npieces = (int)((D.ngeom_b - be16(D.geom)) / 8);
    if (D.nlst_b < (size_t)D.npieces * 2 * D.nbase) return fail(dir, "pcslst.bin is short");
    for (unsigned fr = 0; fr + 1 < be16(D.geom) / 2; fr++)   /* (each frame's pieces inside the table) */
        if (be16(D.geom + 2 * fr) > be16(D.geom + 2 * fr + 2) || be16(D.geom + 2 * fr + 2) > D.ngeom_b) return fail(dir, "pcsgeom.bin's offsets");
    if (D.ncrowd_b < 0x40 * 2 + 2) return fail(dir, "pcscrowd.bin is short");
    for (int j = 0; j < D.njerseys; j++) {
        const uint8_t *r = D.teams + j * JREC;
        int s = (int16_t)be16(r), b = (int)be16(r + 34);
        if (s >= D.ntpl || s < -1 || b >= D.nbase) return fail(dir, "pcsteams.bin names a template it has not");
    }
    for (int t = 0; t < D.nteams; t++)
        if ((int)be16(D.alts + 4 * t) + (int)be16(D.alts + 4 * t + 2) > D.njerseys) return fail(dir, "pcsalts.bin names a jersey it has not");
    /* the SSF2 banks in order: 'PCSB' and its number from 8 */
    D.nbanks = 0;
    while (D.banks && (size_t)(D.nbanks + 1) * PCS_WIN_SIZE <= D.nbanks_b) {
        const uint8_t *k = D.banks + (size_t)D.nbanks * PCS_WIN_SIZE;
        if (memcmp(k, "PCSB", 4) || (int)be16(k + 4) != 8 + D.nbanks || be16(k + 8) < 4) break;
        D.nbanks++;
    }
    /* each base template's window: its pool tiles, a piece's run once (as the pool shares it) */
    D.img = calloc((size_t)D.nbase, sizeof *D.img);
    D.off = calloc((size_t)D.nbase, sizeof *D.off);
    D.imgn = calloc((size_t)D.nbase, sizeof *D.imgn);
    if (!D.img || !D.off || !D.imgn) return fail(dir, "out of memory");
    const uint8_t *pieces = D.geom + be16(D.geom);
    uint32_t *seen = malloc(D.npool_b / 32 * sizeof *seen + 4);
    if (!seen) return fail(dir, "out of memory");
    for (int t = 0; t < D.nbase; t++) {
        D.img[t] = malloc(PCS_WIN_SIZE);
        D.off[t] = calloc((size_t)D.npieces, sizeof **D.off);
        if (!D.img[t] || !D.off[t]) { free(seen); return fail(dir, "out of memory"); }
        memset(seen, 0xFF, D.npool_b / 32 * sizeof *seen);
        memset(D.img[t], 0, PCS_SKIP);
        uint32_t at = PCS_SKIP;                          /* (the home window's first bytes are the VDP's ports to a DMA: no tile there) */
        const uint8_t *lst = D.lst + (size_t)t * D.npieces * 2;
        for (int i = 0; i < D.npieces; i++) {
            unsigned tile = be16(lst + 2 * i), n = piece_tiles(pieces + 8 * i);
            if (be16(pieces + 8 * i + 4) >= 0xC000) continue;      /* (a crest: built per player) */
            if ((size_t)(tile + n) * 32 > D.npool_b) { free(seen); return fail(dir, "pcslst.bin points past the pool"); }
            if (seen[tile] != 0xFFFFFFFFu) { D.off[t][i] = seen[tile]; continue; }
            if (at + n * 32 > PCS_WIN_SIZE) { free(seen); return fail(dir, "a base template's tiles pass 512 KB"); }
            memcpy(D.img[t] + at, D.pool + (size_t)tile * 32, n * 32);
            seen[tile] = D.off[t][i] = at;
            at += n * 32;
        }
        D.imgn[t] = at;
    }
    free(seen);
    snprintf(D.dir, sizeof D.dir, "%s", dir);
    snprintf(D.why, sizeof D.why, "%s: %d teams, %d base templates, %d SSF2 templates", dir, D.nteams, D.nbase, D.nbanks < NEXTRA ? D.nbanks : NEXTRA);
    D.ok = 1;
    return 1;
}

/* the data for the roster set in use (looked for once a set; the host's folders in order) */
static int have(void)
{
    static char for_set[600];                             /* (the first folder asked: the roster set's) */
    const char *first = pcs_dir_hook ? pcs_dir_hook(0) : NULL;
    if (!first) first = "";
    if (D.tried && !strcmp(for_set, first)) return D.ok && D.nteams == rosters.teams;
    D.tried = 1;
    snprintf(for_set, sizeof for_set, "%s", first);
    snprintf(D.why, sizeof D.why, "no data (the ROM build's output/pcs files) in the roster set's pcs folder or in pcs beside the program");
    for (int k = 0; pcs_dir_hook; k++) {
        const char *d = pcs_dir_hook(k);
        if (!d) break;
        if (!*d) continue;
        char t[800];
        snprintf(t, sizeof t, "%s/pcsnum.inc", d);
        FILE *f = fopen(t, "rb");
        if (!f) continue;
        fclose(f);
        if (load(d)) break;
    }
    if (D.ok) fprintf(stderr, "PC player sprites: %s\n", D.why);
    else fprintf(stderr, "PC player sprites: %s\n", D.why);
    if (D.ok && D.nteams != rosters.teams) fprintf(stderr, "PC player sprites: the data has %d teams, the roster set %d: off\n", D.nteams, rosters.teams);
    return D.ok && D.nteams == rosters.teams;
}

const char *pcs_status(void) { have(); return D.why; }

static int on(void) { return RULE(RULE_PCSPRITES) && have(); }

/* ---- a team's jersey (PcsJersey, PcsPick) ---- */

static volatile int pick_team[2], pick_sel[2];      /* (the select-sides screen's choice: team + 1, 0 home / 1 away / 2 + n alternate n) */

static int jersey_of(int team, int side)
{
    int j = team * 2 + side;
    {   /* (test aid: NHL94_TEST_JERSEY=SIDE:TEAM:SEL, the select-sides screen's choice made without it: 0 home / 1 away / 2 + n alternate n) */
        static int tried;
        const char *e = tried ? NULL : getenv("NHL94_TEST_JERSEY");
        int a, b, c;
        tried = 1;
        if (e && sscanf(e, "%d:%d:%d", &a, &b, &c) == 3 && (a == 0 || a == 1)) { pick_sel[a] = c; pick_team[a] = b + 1; }
    }
    if (pick_team[side] != team + 1) return j;
    int sel = pick_sel[side];
    if (sel < 2) return team * 2 + sel;
    int k = sel - 2;
    if (k >= (int)be16(D.alts + 4 * team + 2)) return j;   /* (past its alternates: its own jersey) */
    return (int)be16(D.alts + 4 * team) + k;
}

struct side { int team, jersey, bank, tpl; const uint8_t *colours, *table, *lst, *clut, *lut; };

static int banks_reached(void) { return RULE(RULE_PCSPRITES) ? D.nbanks : 0; }

static void pick_of(int team, int side, int j, struct side *s)
{
    const uint8_t *r = D.teams + j * JREC;
    s->team = team;
    s->jersey = j;
    int t = (int16_t)be16(r), bank = t >= 0 ? (int)be16(D.tpl + 2 * t) : 0;
    if (t >= 0 && bank >= 8 && bank - 8 < banks_reached()) {
        s->bank = bank;
        s->tpl = t;
        s->colours = r + 2;
        s->table = D.banks + (size_t)(bank - 8) * PCS_WIN_SIZE + 8;
        s->lst = NULL;
        s->clut = D.clut + j * 64;
        s->lut = D.lut + j * 32;
    } else {
        s->bank = 0;
        s->tpl = (int)be16(r + 34);
        s->colours = r + 36;
        s->table = D.geom;
        s->lst = D.lst + (size_t)s->tpl * D.npieces * 2;
        s->clut = D.clut + j * 64 + 32;
        s->lut = D.lut + j * 32 + 16;
    }
    (void)side;
}

/* side 0 home, 1 visitors as the game has them now: 0 when that team has no jersey in the data */
static int side_now(int side, struct side *s)
{
    int team = side ? g.VisTeam : g.HomeTeam;
    if (team < 0 || team >= D.nteams) return 0;
    pick_of(team, side, jersey_of(team, side), s);
    return 1;
}

/* ---- the bus (rom.c rom_far): the windows, the crest tiles, the remap tables ---- */

const uint8_t *pcs_far(uint32_t addr)
{
    if (addr >= PCS_MISC && addr < PCS_MISC + sizeof misc) return misc + (addr - PCS_MISC);
    if (addr < PCS_WIN || addr >= PCS_WIN + 2 * PCS_WIN_SIZE) return NULL;
    if (!D.ok) return zero;
    struct side s;
    if (!side_now((int)((addr - PCS_WIN) / PCS_WIN_SIZE), &s)) return zero;
    uint32_t o = (addr - PCS_WIN) % PCS_WIN_SIZE;
    if (s.bank) return D.banks + (size_t)(s.bank - 8) * PCS_WIN_SIZE + o;
    return o < D.imgn[s.tpl] ? D.img[s.tpl] + o : zero;
}

/* ---- addframe2 ---- */

const uint8_t *pcs_frames(int sc, uint16_t fr, uint16_t art_fr, uint16_t *pfr)
{
    if ((sc < 0 && sc != PCS_SC_GLOVES) || sc >= 12 || !on()) return NULL;
    struct side s;
    if (!side_now(sc >= 6, &s)) return NULL;          /* (PCS_SC_GLOVES: the home side, as the ROM's PcsFrameTable) */
    if (art_fr >= FIGHT_BLEED_ART && art_fr < FIGHT_BLEED_ART + 12) *pfr = (uint16_t)(845 + art_fr - FIGHT_BLEED_ART);   /* (NHLPA 93's bleeding) */
    else if (is_mod_frame(fr)) {
        int pc = mod_frame_pc(fr);
        *pfr = pc >= 1072 && pc <= 1127 ? (uint16_t)(857 + pc - 1072) : mod_frame(fr);   /* (NHL 95 PC's shot blocks; another: its cartridge frame) */
    } else *pfr = fr;                                     /* (the cartridge's 1-844, the fights' 353-376 in the PC's style: 353 the gloves on the ice) */
    return s.table;
}

uint32_t pcs_piece_src(int sc, const uint8_t *piece)
{
    struct side s;
    int side = sc >= 6;
    unsigned tile = be16(piece + 4);
    if (!side_now(side, &s)) return PCS_MISC;
    if (tile >= 0xC000) {                                 /* a crest: the frame's crest map through the jersey's cell table */
        unsigned map = tile & 0x3FFF;
        uint8_t *out = misc + sc * 32;
        if ((size_t)(map + 1) * 64 > D.ncrest_b) { memset(out, 0, 32); return PCS_MISC + (uint32_t)sc * 32; }
        const uint8_t *m = D.crest + map * 64;
        for (int i = 0; i < 32; i++) {
            uint8_t a = m[2 * i] < 32 ? s.clut[m[2 * i]] : 0, b = m[2 * i + 1] < 32 ? s.clut[m[2 * i + 1]] : 0;
            out[i] = (uint8_t)((a & 15) << 4 | (b & 15));
        }
        return PCS_MISC + (uint32_t)sc * 32;
    }
    uint32_t win = PCS_WIN + (uint32_t)side * PCS_WIN_SIZE;
    if (s.bank) return win + (uint32_t)tile * 32;
    long i = (piece - (D.geom + be16(D.geom))) / 8;
    if (i < 0 || i >= D.npieces) return win;
    return win + D.off[s.tpl][i];
}

/* ---- colours, box men, the rink's team tiles ---- */

/* the penalty box men in both templates at PCS_BOX_VRAM (PcsBoxLoad): home first, the visitors 14 chars later */
static void box_load(void)
{
    uint16_t saved = g.disflags;
    g.disflags |= HI(dfng);
    Vmaddr(PCS_BOX_VRAM * 32);
    for (int side = 0; side < 2; side++) {
        struct side s;
        if (!side_now(side, &s)) {                        /* (a team with no jersey here: clear) */
            for (int i = 0; i < 14 * 16; i++) vdp_data(0);
            continue;
        }
        const uint8_t *b = D.box + (size_t)s.tpl * 14 * 32;
        for (int i = 0; i < 8 * 16; i++) vdp_data((uint16_t)be16(b + 2 * i));   /* side view: 8 chars as they are */
        b += 8 * 32;
        const uint8_t *c = D.boxc;
        for (int i = 0; i < 6 * 16; i++) {                /* front view: the crest's pixels through the jersey's table */
            uint16_t w = (uint16_t)be16(b + 2 * i), out = 0;
            for (int p = 0; p < 4; p++) {
                int v = (w >> (12 - 4 * p)) & 15, m = *c++;
                if (m && m < 32) v = s.clut[m] & 15;
                out = (uint16_t)(out | v << (12 - 4 * p));
            }
            vdp_data(out);
        }
    }
    g.disflags = saved;
}

void pcs_colours(void)
{
    if (!on()) return;
    for (int side = 0; side < 2; side++) {
        struct side s;
        if (!side_now(side, &s)) continue;
        uint16_t c[16];
        for (int i = 0; i < 16; i++) c[i] = (uint16_t)be16(s.colours + 2 * i);
        pal_load_w(0x20 + 0x10 * side, c, 16);
    }
    box_load();
}

void pcs_crowd_reloaded(void) { if (on()) box_load(); }

/* the pair's joint table (PcsFoTab): home x visitors x (visitors on base: bit 0, home on base: bit 1) */
static int pair_table(void)
{
    struct side h, v;
    if (!side_now(0, &h) || !side_now(1, &v)) return 0;
    size_t at = (((size_t)h.team * D.nteams + v.team) * 4 + (v.bank ? 0 : 1) + (h.bank ? 0 : 2)) * 8;
    memcpy(misc + MISC_PAIR, D.folut + at, 8);
    return 1;
}

/* the benches: NHL 95 PC's seated men, as the ROM's mod (rink-art's pcsprites step + PcsBenchFix) and NHL 95 PC's own: the box man's
 * side view picture (pcsbox.bin, the template's first 8 chars, facing left) in each team's own template, nine of them 8 rows apart
 * down each bench (the cartridge's spacing), the lower one in front, mirrored on the forward rink to face the ice. The cartridge draws
 * both benches from one set of rink tiles (home in line 2, visitors in line 3) whose middle rows repeat one pair; each bench cell by
 * its row class (rows 0-4, the middle 5-7, 8, 9, 10, 11: man k's head is in row k, so the men who move have rows of their own) and
 * column gets a char of its own per bench: the home bench the cartridge's tiles in place where one class has them, the rest at
 * PCS_BENCH_VRAM. pcs_bench_rows points the cells at them after each DMA list (the plane row tells the bench row). A char is built at
 * rink load: a man's pixel, else the cartridge's tile with its painted men cleared (its seat's tan end and the boards' edge kept)
 * through the team's slot table (the lut). The box doors (267, wood only) stay one copy through the pair's joint table.
 * pcs_bench_anim (setvideo, as the ROM's PcsBenchAnim): the men move as NHL 95 PC's: a head turned back or lowered, a drink. */
enum { BN_CLS = 19 };
static const uint16_t bench_t[2][BN_CLS] = {      /* the cartridge's tile of each class (left, right): rows 0-4, middle, 8, 9, 10; 11 */
    { 257, 258, 259, 260, 261, 262, 261, 263, 261, 263, 261, 263, 261, 263, 268, 269, 270, 271, 274 },
    { 257, 258, 259, 260, 261, 262, 263, 262, 263, 262, 263, 262, 263, 262, 268, 269, 270, 271, 277 },
};
static const uint8_t bench_y[BN_CLS] = { 0, 0, 8, 8, 16, 16, 24, 24, 32, 32, 40, 40, 64, 64, 72, 72, 80, 80, 88 };
static uint8_t bench_x(int rev, int k) { return k < BN_CLS - 1 ? (uint8_t)((k & 1) * 8) : (uint8_t)(rev ? 0 : 8); }
static uint16_t bench_ch[2][BN_CLS];             /* each class's char, by bench (0 home) */
static struct { int on, rev; uint32_t rnd; struct { int timer, live, step, len, kind, man; } s[2]; unsigned tick, step; } BN;

static void bench_chars(int rev)
{
    unsigned n = 0;
    for (int k = 0; k < BN_CLS; k++) {                /* home: the first class with a cartridge tile keeps it */
        int first = 1;
        for (int j = 0; j < k; j++) if (bench_t[rev][j] == bench_t[rev][k]) first = 0;
        bench_ch[0][k] = first ? (uint16_t)(g.rinkvrcset + bench_t[rev][k]) : (uint16_t)(PCS_BENCH_VRAM + n++);
    }
    for (int k = 0; k < BN_CLS; k++) bench_ch[1][k] = (uint16_t)(PCS_BENCH_VRAM + n++);
}

static int bench_bottle(int mx, int my)          /* the PC's 103: the bottle at the last man's mouth (his picture's column, row) */
{
    static const uint8_t b[][2] = { {13,3},{14,3},{11,4},{12,4},{13,4},{14,4},{8,5},{11,5},{12,5},{14,5},{8,6},{9,6},{9,7},{10,7} };
    for (unsigned i = 0; i < sizeof b / sizeof b[0]; i++) if (15 - b[i][0] == mx && b[i][1] == my) return 1;
    return 0;
}

/* RULE_BENCHSTAFF (the ROM's benchstaff mod): the last man of each bench is the team's backup goalie: AdamCatalyst's (his NHL 94 2024
 * Edition rink: cap on, pads on, legs out in front, no stick), pixel for pixel, in NHL 95 PC's sprite colours as the seated man wears
 * them. Both pictures are the ROM mod's (NHL94Genesis mods/benchstaff/benchGoalie.js GOALIE and MAN: PC colours, 0xFF clear, facing
 * left as the box man is stored). Every colour the goalie has the man has too, so a goalie pixel takes the palette slot the man's
 * pixel of that PC colour has in the template (bench_goalie); a template whose box man is another picture gets no goalie. */
static const uint8_t bench_man_pc[32 * 16] = {
    0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,
    0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,
    0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xBF,0xBF,0xBE,0xFF,0xFF,0xFF,0xFF,
    0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xBF,0xBF,0xBF,0xBE,0xBE,0xFF,0xFF,0xFF,
    0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xBF,0xBE,0xBE,0xBE,0xBE,0xFF,0xFF,0xFF,
    0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0x87,0x87,0xBF,0xBE,0xBF,0xFF,0xFF,0xFF,
    0xFF,0xFF,0x88,0xFF,0xFF,0xFF,0xFF,0xFF,0x85,0x00,0x87,0xBF,0xBF,0x87,0xA2,0xFF,
    0xFF,0xFF,0x88,0xFF,0xFF,0xFF,0xFF,0xFF,0x85,0x87,0x87,0x87,0x87,0x87,0xA2,0xA3,
    0xFF,0xFF,0xFF,0x88,0xFF,0xFF,0xFF,0xFF,0xFF,0x87,0x87,0x87,0xA3,0xA2,0xA2,0xA1,
    0xFF,0xFF,0xFF,0x88,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0x87,0xA3,0xA2,0xA2,0xA2,0xA1,
    0xFF,0xFF,0xFF,0x88,0xFF,0xFF,0xFF,0xFF,0xFF,0xA3,0xA3,0xA3,0xA2,0xA2,0xA3,0xA1,
    0xFF,0xFF,0xFF,0x88,0xFF,0xFF,0xFF,0xFF,0xFF,0xA1,0xA1,0x9F,0xA3,0xA3,0xA3,0xA1,
    0xFF,0xFF,0xFF,0xFF,0x88,0xFF,0xFF,0xFF,0xFF,0xA5,0x9C,0x9C,0x9C,0xA5,0xA1,0xA6,
    0xFF,0xFF,0xFF,0xFF,0x88,0xFF,0xFF,0xFF,0xFF,0xA6,0x9C,0x9C,0x9C,0xA5,0xA6,0xA5,
    0xFF,0xFF,0xFF,0xFF,0x88,0xFF,0xFF,0xFF,0xFF,0xA6,0x9A,0x9C,0x9C,0xA6,0xA5,0xA6,
    0xFF,0xFF,0xFF,0xFF,0x88,0xFF,0xFF,0xFF,0xFF,0xA6,0x97,0x9A,0x9B,0xA6,0xA7,0x91,
    0xFF,0xFF,0xFF,0xFF,0x88,0xFF,0xFF,0xFF,0xA6,0xA6,0x94,0x97,0x97,0xA7,0xAA,0xFF,
    0xFF,0xFF,0xFF,0xFF,0xFF,0x88,0x00,0x00,0x92,0x92,0xAC,0x9B,0xB3,0x90,0xAF,0xB0,
    0xFF,0xFF,0xFF,0xFF,0xFF,0x00,0x00,0x00,0x00,0xA7,0xA7,0x90,0xB3,0xAF,0xB3,0xB4,
    0xFF,0xFF,0xFF,0xFF,0xFF,0x00,0x00,0x00,0x00,0xB4,0xBA,0xB3,0xB2,0xB4,0xB4,0xB4,
    0xFF,0xFF,0xFF,0xFF,0xFF,0x00,0x00,0xB4,0xB3,0xB3,0xB2,0xB4,0xB4,0xB4,0xB4,0xB4,
    0xFF,0xFF,0xFF,0xFF,0xB4,0xB4,0xB3,0xB3,0xB2,0xB4,0xB4,0xB4,0xB4,0xB1,0xB4,0xFF,
    0xFF,0xFF,0xFF,0xFF,0xB4,0xBA,0xB2,0xB4,0xB4,0xB4,0xB4,0xB1,0xB1,0xFF,0xFF,0xFF,
    0xFF,0xFF,0xFF,0xFF,0xB5,0xB2,0xB4,0xB4,0xB4,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,
    0xFF,0xFF,0xFF,0xFF,0xBC,0xBA,0xB9,0xBA,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,
    0xFF,0xFF,0xFF,0xFF,0xFF,0xBC,0xBC,0xBC,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,
    0xFF,0xFF,0xFF,0xFF,0xFF,0x00,0x00,0x00,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,
    0xFF,0xFF,0xFF,0x00,0x00,0x00,0x00,0x00,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,
    0xFF,0xFF,0x00,0x00,0x00,0x00,0x00,0x00,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,
    0xFF,0xFF,0x08,0x08,0x08,0x08,0x08,0x08,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,
    0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,
    0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,
};
static const uint8_t bench_goal_pc[32 * 16] = {
    0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,
    0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,
    0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xB2,0x92,0x92,0xB2,0xB2,0xFF,0xFF,0xFF,0xFF,
    0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0x92,0x92,0x92,0xB2,0xB2,0xFF,0xFF,0xFF,0xFF,
    0xFF,0xFF,0xFF,0xFF,0xFF,0xB2,0xB2,0xB2,0xB2,0xB2,0xB2,0xB2,0xA6,0xA5,0xA5,0xA5,
    0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0x85,0x00,0x87,0x00,0x00,0x00,0xA3,0xA1,0xA5,0xA5,
    0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0x85,0x87,0x85,0x87,0x00,0x00,0xA3,0xA3,0xA1,0xA6,
    0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0x87,0x87,0x87,0x00,0xA3,0xA3,0xA3,0xA1,0xA5,
    0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xA3,0xA3,0xA3,0xA3,0xA3,0xA1,0xA6,0xA5,
    0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xA3,0xA3,0xA3,0xA3,0xA1,0xA1,0xA6,0xA5,0xA5,
    0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xA1,0xA1,0xA1,0xA1,0xA6,0xA5,0xA5,0xA5,0xA5,
    0xFF,0xFF,0xFF,0xFF,0xFF,0x00,0x00,0xA5,0xA5,0xA5,0xA6,0xA7,0xA6,0xA5,0xA5,0xA5,
    0xFF,0xFF,0xFF,0xFF,0xFF,0x00,0x00,0xA6,0xA5,0xA5,0xA7,0xA3,0xA7,0xA6,0xA5,0xA5,
    0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xA6,0xA7,0xA3,0xA7,0xA6,0xA7,0xA6,0xA5,
    0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xA3,0xA7,0xA6,0xA5,0xB2,0xA6,0xB2,
    0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xA6,0xA5,0xA5,0xA5,0xA5,0xB2,0xB2,
    0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xA7,0xA5,0xA5,0xA5,0xA5,0xA6,0xB1,0xB1,
    0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0x9C,0x97,0x9C,0x9B,0x97,0x9B,0xB1,0xB1,0xB4,
    0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0x9C,0x92,0x97,0x92,0x9C,0x9B,0xB1,0xB4,0xB2,0xB2,
    0xFF,0xFF,0xFF,0xFF,0xFF,0x9C,0x92,0x97,0x92,0x92,0x9C,0x9A,0xB4,0xB2,0xB4,0xB4,
    0xFF,0xFF,0xFF,0xFF,0x9B,0x9C,0x97,0x92,0x92,0x9C,0x9A,0xB4,0x92,0xB4,0xB1,0xB1,
    0xFF,0xFF,0xFF,0xFF,0x9A,0x9B,0x9C,0x92,0x9C,0x9A,0x9B,0xB4,0xB4,0xB4,0xFF,0xFF,
    0xFF,0xFF,0xFF,0xFF,0xB4,0x92,0x9B,0x9C,0x9A,0x97,0x97,0xFF,0xFF,0xFF,0xFF,0xFF,
    0xFF,0xFF,0xFF,0xFF,0x9A,0xB4,0x92,0x9B,0x97,0x92,0x9B,0xFF,0xFF,0xFF,0xFF,0xFF,
    0xFF,0xFF,0xFF,0xFF,0x9B,0xB4,0x92,0x9B,0x9B,0x97,0x92,0xFF,0xFF,0xFF,0xFF,0xFF,
    0xFF,0xFF,0xFF,0xFF,0xFF,0x9A,0xB4,0x92,0x9B,0x97,0x9B,0xFF,0xFF,0xFF,0xFF,0xFF,
    0xFF,0xFF,0xFF,0xFF,0xFF,0x9B,0x9B,0x92,0x9B,0x9B,0x92,0xFF,0xFF,0xFF,0xFF,0xFF,
    0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0x9B,0xB4,0x92,0x97,0x00,0xFF,0xFF,0xFF,0xFF,0xFF,
    0xFF,0xFF,0xFF,0xFF,0xFF,0x9B,0x92,0x92,0x9B,0x00,0x00,0xFF,0xFF,0xFF,0xFF,0xFF,
    0xFF,0xFF,0xFF,0xFF,0xFF,0x9B,0x9B,0x9B,0x00,0x00,0x00,0xFF,0xFF,0xFF,0xFF,0xFF,
    0xFF,0xFF,0xFF,0xFF,0xFF,0x08,0x08,0x08,0x08,0x08,0x08,0xFF,0xFF,0xFF,0xFF,0xFF,
    0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,
};
static const uint8_t *bench_goal;                 /* the goalie's chars (as the man's 8: down, then across) for the bench being built; NULL none */
static int gk_pose, gk_fr, gk_tk;                  /* his pads: pose 0 / 1 (B), AdamCatalyst's cycle of 10 frames of 5 PC ticks */
static const uint8_t gk_poses[10] = { 0, 1, 1, 0, 1, 1, 1, 1, 0, 1 };

/* pose B (the ROM's benchGoalie.js POSE_B): the pads (from row 17) and everything from row 22 moved 2 toward the ice, 1 down */
static int gk_moves(int x, int y)
{
    int v = bench_goal_pc[y * 16 + x];
    if (v == 0xFF) return 0;
    if (y >= 22) return 1;
    return y >= 17 && (v == 0x97 || v == 0x9B || v == 0x9A || v == 0x9C || v == 0x92);
}

static int gk_pc(int x, int y, int pose)
{
    if (!pose) return bench_goal_pc[y * 16 + x];
    if (y >= 1 && x + 2 < 16 && gk_moves(x + 2, y - 1)) return bench_goal_pc[(y - 1) * 16 + x + 2];
    return gk_moves(x, y) ? 0xFF : bench_goal_pc[y * 16 + x];
}

static const uint8_t *bench_goalie(const uint8_t *man)
{
    static uint8_t px[8 * 32];
    int slot[256];
    if (!RULE(RULE_BENCHSTAFF)) return NULL;
    for (int i = 0; i < 256; i++) slot[i] = -1;
    slot[0xFF] = 0;
    for (int y = 0; y < 32; y++) for (int x = 0; x < 16; x++) {
        uint8_t b = man[(x >> 3) * 128 + y * 4 + ((x & 7) >> 1)];
        int s = (x & 1) ? b & 15 : b >> 4, v = bench_man_pc[y * 16 + x];
        if (v == 0x88 && !s) continue;                    /* (data made before the men got their sticks) */
        if ((v == 0xFF) != (s == 0) || (slot[v] >= 0 && slot[v] != s)) return NULL;
        slot[v] = s;
    }
    slot[0x08] = 0;                                        /* (the skate blade: not drawn, as the men's aren't with benchstaff: Abdul 2026-12-13) */
    memset(px, 0, sizeof px);
    for (int y = 0; y < 32; y++) for (int x = 0; x < 16; x++) {
        int s = slot[gk_pc(x, y, gk_pose)];
        if (s < 0) return NULL;
        px[(x >> 3) * 128 + y * 4 + ((x & 7) >> 1)] |= (uint8_t)((x & 1) ? s : s << 4);
    }
    return px;
}

/* man k's pixel at his picture's column mx, row my; the moving man (kind 1 drink, 2 head back, 3 head down) drawn so */
static int bench_px(const uint8_t *man, int k, int mx, int my, int mk, int kind, int light)
{
    if (k == mk && kind == 1 && bench_bottle(mx, my)) return light;
    if (k == 8 && bench_goal) man = bench_goal;          /* (RULE_BENCHSTAFF: the backup goalie) */
    else if (my == 30 && RULE(RULE_BENCHSTAFF)) return 0; /* (benchstaff: the men's light blue skate blades, their row 30, not drawn: Abdul 2026-12-13) */
    if (k == mk && my >= 2 && my <= 7 && mx >= 8 && mx <= 12) {
        if (kind == 2) mx = 20 - mx;
        else if (kind == 3) { if (my > 2) my--; else if (k) return 0; }
    }
    uint8_t b = man[(mx >> 3) * 128 + my * 4 + ((mx & 7) >> 1)];
    return (mx & 1) ? b & 15 : b >> 4;
}

static int bench_light(const struct side *s)
{
    int best = 1, bl = -1;
    for (int i = 1; i < 16; i++) { unsigned c = be16(s->colours + 2 * i); int l = (c & 14) + (c >> 4 & 14) + (c >> 8 & 14); if (l > bl) { bl = l; best = i; } }
    return best;
}

static void bench_comp(const uint8_t *bg, int by0, int bx, int rev, const uint8_t *man, const uint8_t *lut, uint16_t ch, int mk, int kind, int light)
{
    int ice = rev ? 0 : 1, col = bx >> 3;
    Vmaddr((uint16_t)(ch << 5));
    for (int y = 0; y < 8; y++) {
        int by = by0 + y;
        uint16_t w = 0;
        for (int x = 0; x < 8; x++) {
            int lx = bx + x, mx = rev ? lx : 15 - lx, p = 0;
            for (int k = by >> 3 > 8 ? 8 : by >> 3; k >= 0 && by - 8 * k < 32; k--)
                if ((p = bench_px(man, k, mx, by - 8 * k, mk, kind, light)) != 0) break;
            if (!p) {
                uint8_t b = bg[y * 4 + (x >> 1)];
                int q = (x & 1) ? b & 15 : b >> 4, edge = col == ice && (ice ? x >= 4 : x < 4) && !(by >= 88 && bench_goal);
                if (!(q == 0xE || (edge && (q == 1 || q == 2 || q == 3 || (q == 0xF && !RULE(RULE_BENCHSTAFF)))))) q = 0;   /* (benchstaff: no light blue blade dots, Abdul 2026-12-13) */
                p = lut[q] & 15;
            }
            w = (uint16_t)(w << 4 | p);
            if ((x & 3) == 3) { vdp_data(w); w = 0; }
        }
    }
}

/* one class's char of one bench, with man mk moving (kind; 0 = still) */
static void bench_one(int side, int k, int mk, int kind)
{
    struct side sd;
    int rev = BN.rev;
    uint32_t tiles = rev ? ART(RevRinkTiles) : ART(Rinktiles);
    if (!side_now(side, &sd) || bench_t[rev][k] >= m16(tiles)) return;
    bench_goal = bench_goalie(D.box + (size_t)sd.tpl * 14 * 32);
    bench_comp(rom_ptr(tiles + 2 + (uint32_t)bench_t[rev][k] * 32), bench_y[k], bench_x(rev, k), rev, D.box + (size_t)sd.tpl * 14 * 32,
               sd.lut, bench_ch[side][k], mk, kind, bench_light(&sd));
}

static void bench_fix(void)
{
    int rev = (g.sflags4 & HI(4)) != 0;
    uint32_t tiles = rev ? ART(RevRinkTiles) : ART(Rinktiles);
    unsigned n = m16(tiles);
    if (n & 0x8000) return;                               /* (packed: not the cartridge's plain tiles) */
    BN.rev = rev;
    bench_chars(rev);
    gk_pose = 0;
    for (int side = 0; side < 2; side++) for (int k = 0; k < BN_CLS; k++) bench_one(side, k, -1, 0);
    BN.on = 1; BN.s[0].live = BN.s[1].live = 0; BN.s[0].timer = 50; BN.s[1].timer = 80;
    gk_fr = gk_tk = 0;
    if (pair_table() && 267 < n) remap(tiles + 2 + 267u * 32, PCS_MISC + MISC_PAIR, 16, (uint16_t)((g.rinkvrcset + 267) << 5));
}

void pcs_bench_rows(const uint8_t *from, const uint8_t *to)
{
    if (!on() || !BN.on || (g.sflags & HI(sfhor))) return;
    int rev = BN.rev;
    uint16_t lo = g.maps[1].vram, base = g.rinkvrcset;
    for (const uint8_t *q = from; q != to; q += 8) {
        uint16_t nw = rd16(q + dmalen), vram = rd16(q + dmavram);
        if ((uint16_t)(vram - lo) >= 0x1000u) continue;  /* (the rink's plane only) */
        const uint8_t *w = rom_ptr(rd32(q));
        int prow = (vram - lo) >> 7;
        for (uint16_t i = 0; i < nw; i++) {
            uint16_t c = rd16(w + 2u * i), line = (uint16_t)((c >> 13) & 3);
            if (line < 2) continue;
            uint16_t t = (uint16_t)((c & 0x7FF) - base);
            int side = line == 3 ? !rev : rev;            /* (the upper bench: map rows 30-41; the lower 47-58) */
            int top = (line == 3) != rev ? 30 : 47, row = (prow - top) & 31;
            (void)side;
            int cls = row < 5 ? row : row < 8 ? 5 : row - 2;
            for (int col = 0; col < 2; col++) {
                int k = cls < 9 ? cls * 2 + col : BN_CLS - 1;
                if (k >= BN_CLS || t != bench_t[rev][k]) continue;
                uint16_t ch = bench_ch[line == 3][k];
                if (ch != (c & 0x7FF)) { Vmaddr((uint16_t)(vram + 2u * i)); vdp_data((uint16_t)((c & 0xF800) | ch)); }
                break;
            }
        }
    }
}

static int bn_rand(int n)
{
    if (!BN.rnd) BN.rnd = 0x5EEDBE7Cu;
    BN.rnd ^= BN.rnd << 13; BN.rnd ^= BN.rnd >> 17; BN.rnd ^= BN.rnd << 5;
    return (int)(((BN.rnd >> 16) * (uint32_t)n) >> 16);
}

/* the man's tile (his head's row, the column away from the ice; the drink: the ice's column) */
static int bn_class(int man, int kind) { int col = BN.rev ? 1 : 0; if (kind == 1) col ^= 1; return (man < 5 ? man : 6) * 2 + col; }

int pcs_bench_men(void) { return on() && BN.on; }

void pcs_bench_anim(void)
{
    static const uint8_t men[7] = { 1, 1, 2, 3, 4, 8, 2 };
    if (!on() || !BN.on || (g.sflags & HI(sfhor))) return;
    if (g.sflags2 & HI(sf2replay)) return;                  /* (an instant replay holds still: one held at its end counts as playing, Abdul 2026-12-13) */
    if (!(++BN.tick & 1)) return;                          /* (a PC tick every two frames) */
    if (RULE(RULE_BENCHSTAFF) && ++gk_tk >= 5) {           /* the backup goalies' pads shuffle (the ROM's PcsGkAnim) */
        gk_tk = 0;
        if (++gk_fr >= 10) gk_fr = 0;
        if (gk_poses[gk_fr] != gk_pose) {
            gk_pose = gk_poses[gk_fr];
            for (int side = 0; side < 2; side++) for (int k = 0; k < BN_CLS; k++) if (bench_y[k] >= 80) bench_one(side, k, -1, 0);
        }
    }
    if (++BN.step >= 5) { BN.step = 0; return; }           /* (the men: the PC's 24 steps a second, 4 of every 5 ticks; the pads keep 30) */
    for (int k = 0; k < 2; k++) {
        if (--BN.s[k].timer >= 0) continue;
        if (!BN.s[k].live) {
            int id = bn_rand(0x11), len = 6, kind = 0, man = -1;
            if (id == 1) { kind = 1; man = 8; }
            else if (id == 16) len = 4, kind = 1, man = 8;
            else if (id >= 2) { len = 3; kind = id < 9 ? 2 : 3; man = men[(id - 2) % 7]; }
            if (man == 8 && kind != 1 && RULE(RULE_BENCHSTAFF)) man = 3;   /* (the goalie's head, under its cap, stays: man 3 turns for him) */
            BN.s[k].live = 1; BN.s[k].step = 1; BN.s[k].len = len; BN.s[k].kind = kind; BN.s[k].man = man; BN.s[k].timer = 0xC;
            if (kind) bench_one(k, bn_class(man, kind), man, kind);
            continue;
        }
        if (BN.s[k].step < BN.s[k].len) { BN.s[k].step++; BN.s[k].timer = 0xC; continue; }
        BN.s[k].live = 0; BN.s[k].timer = bn_rand(0x7D);
        if (BN.s[k].kind) bench_one(k, bn_class(BN.s[k].man, BN.s[k].kind), -1, 0);
    }
}

/* the centre ice crest's slot table for a side (the ROM's PcsILutOf): its entry in pcsilut.bin, else the jersey's (PcsLutOf) */
static const uint8_t *ice_lut(const struct side *s)
{
    for (size_t at = 0; D.ilut && at + 2 <= D.nilut_b; at += 34) {
        unsigned j = be16(D.ilut + at);
        if (j == 0xFFFF || at + 34 > D.nilut_b) break;
        if ((int)j == s->jersey) return D.ilut + at + 2 + (s->bank ? 0 : 16);
    }
    return s->lut;
}

static void home_nib(const struct side *h)
{
    const uint8_t *l = ice_lut(h);
    for (int i = 0; i < 8; i++) misc[MISC_NIB + i] = (uint8_t)((l[2 * i] & 15) << 4 | (l[2 * i + 1] & 15));
}

uint16_t pcs_load_home(uint32_t gfx, uint16_t start)
{
    struct side h;
    if (!on() || !side_now(0, &h)) return DecompressGraphicsPlain(gfx, start);
    bench_fix();
    home_nib(&h);
    uint16_t c = DecompressGraphicsWithRemap(gfx, start, PCS_MISC + MISC_NIB);
    g.remapTablePtr = 0;
    return c;
}

/* a whole-circle centre ice's load (mods/expansion/icefull.c, the ROM's XLoadHomeTeamGfx): the bench tiles through the pair's table as
 * pcs_load_home does (PcsBenchFix), and the home jersey's nibble table (PcsNib) -> its bus address, 0 when the row is off */
uint32_t pcs_home_nib(void)
{
    struct side h;
    if (!on() || !side_now(0, &h)) return 0;
    bench_fix();
    home_nib(&h);
    return PCS_MISC + MISC_NIB;
}

/* RULE_FACEOFF_PC (the ROM's pcsfaceoff mod, PcsFoPC): the close-up's two players each in his own jersey. The cartridge's 179 tiles hold
 * frames 1-3 (a left-handed centre: 75 tiles, the one whose chest shows), 4-6 (right-handed: 76) and the referee's 7-10 (28); each
 * taker draws the frames of his hand (assfaceoffpl: fomen[0] home, [1] visitors), in his team's palette line. The data has both sets
 * drawn through every template (pcsfo.bin). As checkfo draws them (pcs_fo_men: the takers can change with a line change after the
 * tiles are loaded) each taker's set is put in his own template, his jersey's crest on frames 1-3. When both are of one hand, the
 * visitor's frame of the moment is put in the other hand's chars, which no one shows (pcsfopak.bin: each frame's pieces packed
 * there), and checkfo moves his pieces to it (pcs_fo_tile). No VRAM past the cartridge's tiles is used: plane B's map starts there.
 * The referee keeps the pair's table. */
enum { FO_TILES = 179, FO_A = 75, FO_B = 76, FO_BLOCK = FO_A + FO_B, FO_BANK_AT = 0x7E000 };
static struct { uint16_t start; int8_t set[2], copy; int16_t copied; } FO;   /* (set[k]: the set side k's template is in, in place,
                                                                         * -1 none; copy: the visitor drawn packed, copied his frame there) */
static uint32_t fo_rgb[FO_TILES][64];   /* (RULE_FACEOFF_PC 2: pcs_fo_crest) */
static uint8_t fo_face[FO_TILES][64];    /* (the Close-up faces row: pcs_fo_face) */

/* the close-up in each jersey's own colours (Abdul 2026-12-12: a template's slots hold no yoke, upper arm or pants of their own) */
static int fo_logical(void) { return D.folog && D.fojt && D.nfolog_b >= (size_t)FO_BLOCK * 64 && D.nfojt_b >= (size_t)D.njerseys * 128; }

static int fo_have(void)
{
    return RULE(RULE_FACEOFF_PC) && D.fomap && D.focr && D.fopak && D.nfomap_b >= FO_TILES && D.nfopak_b >= 2 * FO_TILES &&
           (fo_logical() || (D.fo && D.nfo_b >= (size_t)D.nbase * FO_BLOCK * 32)) && D.nfocr_b >= (size_t)D.njerseys * 8;
}

/* side s's set in its template, its crest on frames 1-3 -> b (the block's tiles from place p0) */
static void fo_tiles(const struct side *s, int set, uint8_t *b)
{
    int p0 = set ? FO_A : 0, n = set ? FO_B : FO_A;
    if (fo_logical()) {                                  /* (each pixel's part through the jersey's own table: pcsfolog.bin, pcsfojt.bin) */
        const uint8_t *jt = D.fojt + (size_t)s->jersey * 128 + (s->bank ? 0 : 64), *lg = D.folog + (size_t)p0 * 64;
        for (int i = 0; i < n * 32; i++) b[i] = (uint8_t)((jt[lg[2 * i] & 63] & 15) << 4 | (jt[lg[2 * i + 1] & 63] & 15));
    } else {
        const uint8_t *blk = s->bank ? D.banks + (size_t)(s->bank - 8) * PCS_WIN_SIZE + FO_BANK_AT   /* (an SSF2 template's: in its bank) */
                                     : D.fo + (size_t)s->tpl * FO_BLOCK * 32;
        memcpy(b, blk + (size_t)p0 * 32, (size_t)n * 32);
    }
    if (set) return;
    const uint8_t *e = D.focr + s->jersey * 8 + (s->bank ? 0 : 4);
    uint32_t at = (uint32_t)be16(e) << 16 | be16(e + 2);
    for (; at + 4 <= D.nfocr_b && be16(D.focr + at) != 0xFFFF; at += 4) {
        unsigned nib = be16(D.focr + at), slot = D.focr[at + 2] & 15;
        if (nib >= (unsigned)FO_A * 64) continue;
        uint8_t *q = b + nib / 2;
        *q = nib & 1 ? (uint8_t)((*q & 0xF0) | slot) : (uint8_t)((*q & 0x0F) | slot << 4);
    }
}

/* decompress94.asm DecompressBytecode into b (at most n bytes): the close-up's tiles as the cartridge has them -> bytes made */
static size_t fo_unpack(const uint8_t *src, uint8_t *b, size_t n)
{
    uint8_t ring[256] = { 0 };
    unsigned i = 0;
    size_t o = 0;
#define PUT(x) do { ring[i] = (uint8_t)(x); i = (i + 1) & 255; if (!i) { size_t k_ = n - o < 256 ? n - o : 256; memcpy(b + o, ring, k_); o += k_; if (o >= n) return o; } } while (0)
#define RUN(c, d, rev) do { unsigned f_ = (i - (d)) & 255; for (unsigned r_ = 0; r_ <= (unsigned)(c); r_++) { PUT(ring[f_]); f_ = (f_ + ((rev) ? 255u : 1u)) & 255; } } while (0)
    for (;;) {
        unsigned op = *src++, h = op >> 4;
        if (h < 2) for (unsigned k = 0; k <= (op & 31); k++) PUT(*src++);
        else if (h == 2) for (unsigned k = 0; k <= (op & 15); k++) PUT(0);
        else if (h == 3) { unsigned v = *src++; for (unsigned k = 0; k < (op & 15) + 3; k++) PUT(v); }
        else if (h < 8) RUN((op & 7) + 1, ((op >> 3) & 7) + 1, 0);
        else if (h == 8) { unsigned d = *src++; RUN((op & 15) + 2, d, 0); }
        else if (h == 9 || h == 15) { unsigned x = *src++; RUN(((op << 1 | x >> 7) & 31) + 2, (x & 127) + 1, h == 15); }
        else if (h == 10) { unsigned x = *src++; RUN((((op << 8 | x) >> 6) & 63) + 2, (x & 63) + 1, 0); }
        else if (h == 11) { unsigned x = *src++; RUN((((op << 8 | x) >> 5) & 127) + 2, (x & 31) + 1, 0); }
        else if (h == 12 || h == 13) RUN((op & 3) + 1, ((op >> 2) & 7) + 1, 1);
        else {
            unsigned c = (op & 15) + 2, d = *src++;
            if (d) RUN(c, d, 1);
            else { size_t k_ = n - o < i ? n - o : i; memcpy(b + o, ring, k_); return o + k_; }
        }
    }
#undef PUT
#undef RUN
}

/* the referee's tiles (frames 7-10) put back as the cartridge has them after the pair's table went over all 179: he is drawn in
 * line 1 (the rink's), where the pair's slots are not his colours (Abdul 2026-12-12: his face came out dark) */
static void fo_referee(uint16_t start)
{
    const uint8_t *a = rom_ptr(ART(FaceOffSprites));
    unsigned nt = rd16(a + 8) & 0x7FFF;
    if (nt != FO_TILES) return;
    static uint8_t t[FO_TILES * 32];
    if (rd16(a + 8) & 0x8000) { if (fo_unpack(a + 10, t, sizeof t) < sizeof t) return; }
    else memcpy(t, a + 10, sizeof t);
    const uint8_t *a2 = a + rd32(a + 4);
    uint8_t ref[FO_TILES] = { 0 };
    for (unsigned f = 7; f <= 10; f++)
        for (unsigned o = rd16(a2 + 2 * f); o + 8 <= rd16(a2 + 2 * f + 2); o += 8) {
            const uint8_t *pc = a2 + o;
            unsigned t0 = rd16(pc + 4) & 0x7FF, n = (((pc[7] >> 2) & 3) + 1) * ((pc[7] & 3) + 1);
            for (unsigned k = 0; k < n && t0 + k < FO_TILES; k++) ref[t0 + k] = 1;
        }
    uint16_t saved = g.disflags;
    g.disflags |= HI(dfng);
    for (int k = 0; k < FO_TILES; k++) {
        if (!ref[k]) continue;
        Vmaddr((uint16_t)((start + k) * 32));
        for (int i = 0; i < 16; i++) vdp_data((uint16_t)be16(t + k * 32 + 2 * i));
    }
    g.disflags = saved;
}

uint16_t pcs_load_fo(uint32_t tiles, uint16_t start)
{
    FO.start = start;
    memset(fo_rgb, 0, sizeof fo_rgb);
    memset(fo_face, 0, sizeof fo_face);
    FO.set[0] = FO.set[1] = FO.copy = -1;
    FO.copied = 0;
    if (!on() || !pair_table()) return DecompressGraphicsPlain(tiles, start);
    uint16_t c = DecompressGraphicsWithRemap(tiles, start, PCS_MISC + MISC_PAIR);
    g.remapTablePtr = 0;
    fo_referee(start);
    return c;
}

/* one DMA list entry (video94.asm's a5 list: sent in the vblank with the sprite table, so the tiles change with the frame that shows them) */
static void fo_dma(struct Vid *v, uint32_t off, int tiles, uint16_t ch)
{
    if (v->dma + 8 > g.DMAList + sizeof g.DMAList) return;
    wr32(v->dma, PCS_MISC + off);
    wr16(v->dma + dmalen, (uint16_t)(tiles * 16));
    wr16(v->dma + dmavram, (uint16_t)(ch * 32));
    v->dma += 8;
}

/* RULE_FACEOFF_PC 2 (Abdul 2026-12-13: "native = full colour"): the front player's crest in the logo's own colours. The cartridge's
 * crest pixels stay in the tiles (the picture without this layer: 1); for each of the close-up's chars, which pixels the full-colour
 * crest covers and with what (0 none; else coverage << 24 | RGB), set as the chars are given a jersey's tiles, read by the picture
 * (mods/pcsprites/host/pcsprites.c pcs_fo_crest_present) through each sprite pixel's char */
static int fo_full(void) { return RULE(RULE_FACEOFF_PC) == 2 && D.focrf && D.nfocrf_b >= (size_t)D.njerseys * 4; }
/* chars t of the close-up (FO.start + t) now hold place pl's tiles of the jersey j's set w (-1: another's, none) */
static void fo_rgb_set(int t, int pl, int j, int w)
{
    memset(fo_rgb[t], 0, sizeof fo_rgb[t]);
    if (w != 0 || j < 0 || !fo_full() || pl < 0 || pl >= FO_A) return;
    uint32_t at = (uint32_t)be16(D.focrf + j * 4) << 16 | be16(D.focrf + j * 4 + 2);
    for (; at + 6 <= D.nfocrf_b && be16(D.focrf + at) != 0xFFFF; at += 6) {
        unsigned nib = be16(D.focrf + at);
        if ((int)(nib / 64) != pl) continue;
        const uint8_t *e = D.focrf + at + 2;
        fo_rgb[t][nib & 63] = (uint32_t)e[3] << 24 | (uint32_t)e[0] << 16 | (uint32_t)e[1] << 8 | e[2];
    }
}
const uint32_t *pcs_fo_crest(uint16_t *start)
{
    if (!on() || !fo_have() || !fo_full()) return NULL;
    *start = FO.start;
    return &fo_rgb[0][0];
}

/* The Game page's Close-up faces at PC (Abdul 2026-12-13): the takers' faces in NHL 95 PC's shading (a light front, a cheek, a
 * redder neck behind the jaw, the darkest jaw, a soft dark red eye in place of the black dot) in place of the cartridge's two
 * shades, which stay in the tiles (the picture without this layer). One list for every jersey (pcsfoface.bin); for each of the
 * close-up's chars, which pixels are face and whose: 0 none, else (k + 1) | side << 4 (0 home, 1 visitors), set as the chars are
 * given a set's tiles, read by the picture (mods/pcsprites/host/pcsprites.c pcs_fo_face_present) through each taker's skin tone */
static int fo_face_have(void) { return D.foface && D.nfoface_b >= 2; }
/* chars t now hold block place pl (frames 1-6's, from 0) of side s's set (s -1: none) */
static void fo_face_set(int t, int pl, int s)
{
    memset(fo_face[t], 0, sizeof fo_face[t]);
    if (s < 0 || !fo_face_have() || pl < 0 || pl >= FO_BLOCK) return;
    for (size_t at = 0; at + 4 <= D.nfoface_b && be16(D.foface + at) != 0xFFFF; at += 4) {
        unsigned nib = be16(D.foface + at), k = D.foface[at + 2];
        if ((int)(nib / 64) == pl && k <= 4) fo_face[t][nib & 63] = (uint8_t)((k + 1) | s << 4);
    }
}
const uint8_t *pcs_fo_face(uint16_t *start)
{
    if (!on() || !fo_have() || !fo_face_have()) return NULL;
    *start = FO.start;
    return &fo_face[0][0];
}

/* checkfo, before it draws: each taker's set in his own template (once a change), the visitor's frame packed when both are of one hand */
void pcs_fo_men(struct Vid *v)
{
    if (!on() || !fo_have()) return;
    struct side sd[2];
    if (!side_now(0, &sd[0]) || !side_now(1, &sd[1])) return;
    int fr[2], want[2];
    for (int k = 0; k < 2; k++) {
        fr[k] = (int16_t)g.fomen[k].frame;
        want[k] = fr[k] >= 1 && fr[k] <= 3 ? 0 : fr[k] >= 4 && fr[k] <= 6 ? 1 : -1;
    }
    for (int k = 0; k < 2; k++) {
        int w = want[k];
        if (w < 0 || (k == 1 && w == want[0])) continue;
        if (FO.set[k] == w) continue;
        uint32_t off = MISC_FO + (uint32_t)k * FO_B * 32;
        fo_tiles(&sd[k], w, misc + off);
        int p0 = w ? FO_A : 0, n = w ? FO_B : FO_A;
        for (int t = 0; t < FO_TILES; t++) {               /* (the set's runs of chars: places follow the chars in a run) */
            if (D.fomap[t] < p0 || D.fomap[t] >= p0 + n || (t && D.fomap[t - 1] >= p0 && D.fomap[t - 1] < p0 + n)) continue;
            int e = t;
            while (e + 1 < FO_TILES && D.fomap[e + 1] >= p0 && D.fomap[e + 1] < p0 + n) e++;
            fo_dma(v, off + (uint32_t)(D.fomap[t] - p0) * 32, e - t + 1, (uint16_t)(FO.start + t));
            for (int u = t; u <= e; u++) { fo_rgb_set(u, D.fomap[u] - p0, sd[k].jersey, w); fo_face_set(u, D.fomap[u], k); }
        }
        FO.set[k] = (int8_t)w;
        for (int o = 0; o < 2; o++) if (o != k && FO.set[o] == w) FO.set[o] = -1;   /* (written over) */
        if (FO.copy >= 0 && FO.copy != w) FO.copy = -1;                            /* (the packed frame was in those chars) */
    }
    if (want[1] >= 0 && want[1] == want[0]) {           /* (one hand: the visitor's frame in the other hand's chars) */
        int w = want[1];
        if (FO.copy != w || FO.copied != fr[1]) {
            for (int o = 0; o < 2; o++) if (FO.set[o] == !w) FO.set[o] = -1;
            uint32_t off = MISC_FO + 2u * FO_B * 32;
            static uint8_t b[FO_B * 32];
            fo_tiles(&sd[1], w, b);
            int p0 = w ? FO_A : 0, used = 0;
            const uint8_t *a2 = rom_ptr(ART(FaceOffSprites) + rd32(rom_ptr(ART(FaceOffSprites)) + 4));
            unsigned idx = (unsigned)fr[1] * 2;
            int np = (int)((rd16(a2 + idx + 2) - rd16(a2 + idx)) >> 3);
            const uint8_t *pc = a2 + rd16(a2 + idx);
            for (int k = 0; k < np; k++, pc += 8) {
                int t = rd16(pc + 4) & 0x7FF, nt = (((pc[7] >> 2) & 3) + 1) * ((pc[7] & 3) + 1);
                if (t + nt > FO_TILES || be16(D.fopak + 2 * t) == 0xFFFF || used + nt > FO_B) continue;
                for (int i = 0; i < nt; i++) memcpy(misc + off + (uint32_t)(used + i) * 32, b + (D.fomap[t + i] - p0) * 32, 32);
                fo_dma(v, off + (uint32_t)used * 32, nt, (uint16_t)(FO.start + be16(D.fopak + 2 * t)));
                for (int i = 0; i < nt && be16(D.fopak + 2 * t) + i < FO_TILES; i++) {
                    fo_rgb_set(be16(D.fopak + 2 * t) + i, D.fomap[t + i] - p0, sd[1].jersey, w);
                    fo_face_set(be16(D.fopak + 2 * t) + i, D.fomap[t + i], 1);
                }
                used += nt;
            }
            FO.copy = (int8_t)w;
            FO.copied = (int16_t)fr[1];
        }
    } else FO.copy = -1;
}

uint16_t pcs_fo_tile(int man, uint16_t tile)
{
    if (man != 1 || FO.copy < 0 || !on() || !fo_have()) return tile;
    int t = tile & 0x7FF;
    if (t >= FO_TILES || be16(D.fopak + 2 * t) == 0xFFFF) return tile;
    return (uint16_t)((tile & 0xF800) | be16(D.fopak + 2 * t));
}

/* showcrowd: the box men's frames (1Ah-1Fh, 39h-3Eh) from the data's table, whose pieces' tile words with bit 15 are box chars */
const uint8_t *pcs_crowd_frames(int16_t fr)
{
    if (!((fr >= 0x1A && fr <= 0x1F) || (fr >= 0x39 && fr <= 0x3E)) || !on()) return NULL;
    if ((size_t)fr * 2 + 4 > D.ncrowd_b || be16(D.crowd + fr * 2 + 2) > D.ncrowd_b) return NULL;
    return D.crowd;
}

/* ---- the jersey selector (the ROM's controller setup PcsJsStart / PcsJsStep, here the select-sides screen) ---- */

/* choice k of a side -> the jersey: its own, its alternates, the other one (NHL Classic's order, as the ROM's) */
static int choice_jersey(int team, int away, int k, int *sel)
{
    int nalt = (int)be16(D.alts + 4 * team + 2);
    if (k <= 0 || k > nalt + 1) { *sel = away; return team * 2 + away; }
    if (k == nalt + 1) { *sel = !away; return team * 2 + !away; }
    *sel = 2 + k - 1;
    return (int)be16(D.alts + 4 * team) + k - 1;
}

int pcs_jerseys(int team, int away, const char **names, int max)
{
    static char nm[2][16][16];
    if (!on() || team < 0 || team >= D.nteams) return 0;
    int n = (int)be16(D.alts + 4 * team + 2) + 2;
    if (n > max) n = max;
    if (n > 16) n = 16;
    for (int k = 0; k < n; k++) {
        int sel, j = choice_jersey(team, away, k, &sel);
        const uint8_t *s = D.jname + j * 16;
        int len = s[0] > 15 ? 15 : s[0];
        char *o = nm[away & 1][k];
        for (int i = 0; i < len; i++) o[i] = (char)s[1 + i];
        o[len] = 0;
        names[k] = o;
    }
    return n;
}

int pcs_jersey_skater(int team, int away, int k, uint32_t *out, int ow, int oh, uint32_t (*rgb)(uint16_t))
{
    if (!on() || team < 0 || team >= D.nteams || ow < 24 || oh < 40) return -1;
    int sel, j = choice_jersey(team, away, k, &sel);
    struct side s;
    pick_of(team, away, j, &s);
    const uint8_t *an = D.alut + j * 4 + (s.bank ? 0 : 2);   /* (the template whose skater this half draws: pixels are its slots) */
    unsigned tp = be16(an);
    if ((int)tp >= D.ntpl || (tp + 1) * 480u > D.nanthem_b) return -1;   /* (a folder made before the skater was drawn per template: the cartridge's skater) */
    const uint8_t *pic = D.anthem + tp * 480;
    uint8_t cell[960] = { 0 };                             /* (per nibble: its crest cell + 1, 0 = the template's pixel) */
    for (size_t i = 0; D.acrest && i + 4 <= D.nacrest_b; i += 4) {
        unsigned n = be16(D.acrest + i);
        if (n >= 960) break;
        cell[n] = D.acrest[i + 2];
    }
    memset(out, 0, sizeof(uint32_t) * (size_t)ow * (size_t)oh);
    int bx = (ow - 24) / 2, by = oh - 40;
    for (int y = 0; y < 40; y++)
        for (int x = 0; x < 24; x++) {
            int col = x >> 3, tile = y < 32 ? col * 4 + (y >> 3) : 12 + col;   /* (3 x 4 tiles, then 3 x 1: column order) */
            const uint8_t *t = pic + tile * 32 + (y & 7) * 4 + ((x & 7) >> 1);
            int v = x & 1 ? *t & 15 : *t >> 4, c = cell[(t - pic) * 2 + (x & 1)];
            if (c && c < 32) v = s.clut[c] & 15;               /* (the crest in the jersey's colours, as the ROM's selector) */
            if (!v) continue;
            int slot = v;
            out[(by + y) * ow + bx + x] = 0xFF000000u | rgb((uint16_t)be16(s.colours + 2 * slot));
        }
    return 0;
}

void pcs_jersey_picked(int side, int team, int k)
{
    side &= 1;
    if (team < 0 || !D.ok || team >= D.nteams) { pick_team[side] = 0; return; }
    int sel;
    choice_jersey(team, side, k, &sel);
    pick_sel[side] = sel;
    pick_team[side] = team + 1;
}
