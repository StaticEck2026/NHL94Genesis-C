/* A roster set as a cartridge's league: its teams' tables and art in the cartridge's own formats, for a ROM built
 * from the 68000 source with more teams than the cartridge's 28 (the disassembly's expansion build):
 *
 *   romleague [--photos cart] [--ice KIND] ROM SET OUT_DIR   (--photos cart: art/photos/cart/NAME.png in colour, for the
 *   cartridge's colourcards mod, in league-photos.bin at LgPhotoBase, which the ROM build moves to where it lays them)
 *       KIND turned: art/ice/turned crests where the set has them, art/ice/ elsewhere
 *       KIND full: art/ice/full/ split full-circle crests (ART_ICE_FULL; NHL94Genesis docs/CENTRE_ICE_ROM.md)
 *       KIND realistic: art/ice/realistic/ (the logo alone in the stock ring, packed the same way as full)
 *   romleague --export ROM WHAT DIR       (a roster set to start from: nhl94 --export-rosters DIR --from WHAT, docs/ROSTERS.md)
 *
 * ROM is the cartridge (as for make nhl94), SET a roster set's folder. The roster set is built as the game builds it
 * (native/rosters.c: its own art past the cartridge's 1 MB, at the addresses the game reads it by), then the tables the
 * cartridge's code reads each team by are written after that art, in the cartridge's formats (src/rosters.c rosters_read
 * reads the same): OUT_DIR/league.bin holds everything from $100000 on, to be placed there, and OUT_DIR/league.inc names
 * each table's address and the counts (Lg...), for the assembler. The cartridge's first 1 MB must be the cartridge's:
 * the tables point into it for every picture the roster set keeps of the cartridge's. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native.h"
#include "ext.h"
#include "rosters.h"
#include "rom.h"
#include "symbols_gen.h"
#include "leaguefmt.h"

uint16_t (*overall_shown_hook)(uint16_t v, int team);          /* (src/scout.c's: none here) */
void ext_rosters_used(void) {}                                  /* (an extension's: none here) */
int (*anthem_skip_hook)(uint16_t home, uint16_t away);         /* (the game's: none here) */
int (*scout_city_skip)(uint16_t team);

static uint8_t *img;
/* the longs that hold a cartridge address (below its 1 MB): a build whose first 1 MB is not the cartridge's moves them
 * (league.rel: "abs OFFSET" the address itself, "rel OFFSET" one counted from the long's own place); "own OFFSET": a long
 * that holds an address in the league itself (NHL94Genesis tools/league/multi.js lays several rosters out alike) */
static uint32_t rel_at[4096];
static char rel_kind[4096];
static int rels;
static void reloc(char kind, uint32_t at) { if (rels < 4096) { rel_kind[rels] = kind; rel_at[rels++] = at; } }
static uint32_t n, cap;

static void need(uint32_t more)
{
    if (n + more <= cap) return;
    while (n + more > cap) cap = cap ? 2 * cap : 0x100000;
    img = realloc(img, cap);
    if (!img) { fprintf(stderr, "out of memory\n"); exit(1); }
}
static uint32_t here(void) { return ROM_SIZE + n; }
static void put8(unsigned v) { need(1); img[n++] = (uint8_t)v; }
static void put16(unsigned v) { put8(v >> 8); put8(v); }
static void put32(uint32_t v) { put16(v >> 16); put16(v & 0xFFFF); }
static void put_addr(uint32_t v) { if (v && (v < ROM_SIZE || (v >= ROSTERS_PHOTO_BASE && v < ROSTERS_PHOTO_BASE + 0x200000u))) reloc('a', n); else if (v >= ROM_SIZE) reloc('o', n); put32(v); }   /* (a pointer: moved with the cartridge's, or to where the build lays the photos) */
static void even(void) { if (n & 1) put8(0); }
static void set16(uint32_t a, unsigned v) { img[a - ROM_SIZE] = (uint8_t)(v >> 8); img[a - ROM_SIZE + 1] = (uint8_t)v; }
static void set32(uint32_t a, uint32_t v) { set16(a, v >> 16); set16(a + 2, v & 0xFFFF); }
static void set_own(uint32_t a, uint32_t v) { reloc('o', a - ROM_SIZE); set32(a, v); }   /* (a long of the league's: an address in it) */
static void text(const struct RosterText *t)                    /* (a String: its length word, its bytes) */
{
    unsigned k = (unsigned)t->s[0] << 8 | t->s[1];
    if (k < 2) { put16(2); return; }
    if (k > RS_TEXT) k = RS_TEXT;
    for (unsigned i = 0; i < k; i++) put8(t->s[i]);
}

/* a team's record (teamdata94.asm's format): six word offsets from its start, then its players (a String, his number,
 * 7 rating bytes; a word 2 after the last), palettes, names, line sets, scouting bytes and goalie starts */
static void record(const struct RosterTeam *T)
{
    uint32_t b = here();
    for (int k = 0; k < 6; k++) put16(0);
    set16(b, here() - b);
    for (unsigned k = 0; k < T->players && k < RS_ROSTER; k++) {
        const struct RosterPlayer *P = &T->player[k];
        text(&P->name);
        for (int i = 0; i < 8; i++) put8(roster_attr(P, i));
    }
    put16(2);
    set16(b + 2, here() - b);
    for (int j = 0; j < 2; j++) for (int k = 0; k < 16; k++) put16(T->colours[j][k]);
    set16(b + 4, here() - b);
    text(&T->city); text(&T->abbr); text(&T->nickname); text(&T->arena);
    set16(b + 6, here() - b);
    for (int j = 0; j < 8; j++) for (int k = 0; k < 8; k++) put8(T->lines[j][k]);
    set16(b + 8, here() - b);
    put8((unsigned)(T->offense << 4 | (T->defense & 15)));
    put8((unsigned)(T->pk << 4 | (T->pp & 15)));
    put8((unsigned)(T->home << 4 | (T->away & 15)));
    put8((unsigned)(T->forwards << 4 | (T->defensemen & 15)));
    set16(b + 10, here() - b);
    put16(T->starts);
    even();
}

static const char *const asset_name[ART_ASSETS] = {
    "GameSetUpMap", "GameSetUpMap2", "TitleScreenImg", "NHLShieldImg", "PAlogoImg", "TitleImg", "ScoutMap", "FramerMap",
    "FaceOffMap", "Rinktilelist", "Rinktiles", "RefsMap", "RefMap2", "Sprites", "Spritetiles", "CrowdFrameList",
    "FaceOffSprites", "ZamFrameList", "BigFontMap", "SmallFontMap", "EnergyBarMap", "EASNmap", "Arrowsmap", "RonBarrMap",
    "ScoresMap", "EASportsMap", "RevRinkTilelist", "RevRinkTiles", "ReplayMap", "HorRinkMap", "HorRinkTiles",
    "PrintFont2Map", "SetupMenuMap", "SetupFramerMap", "LogoBoxMap", "PicturePalette", "NoPicSkater1", "NoPicSkater2",
    "NoPicGoalie1", "NoPicGoalie2", "PlayerCardsScreenPic", "CornerLogoMap", "ArenaGfxBank", "PlayoffSprite",
    "HiScoreImg", "HotIconMap", "ColdIconMap", "TeamBitmaps" };

/* ---- the season's tables (the expansion build with SEASON=1 and LEAGUE=32: src/season), as the port's season makes them
 * (mods/season/season_teams.c): the schedule, the calendar, the divisions and the banners by team ---------------------------- */
#define SEASON_TEAMS 34                                         /* (LeagueTeams: 32 and the two all-star numbers) */
static int team_of(const char *ab)
{
    for (unsigned t = 0; t < rosters.teams && t < ROSTERS_MAX; t++) {
        const struct RosterText *a = &roster_team[t].abbr;
        unsigned k = ((unsigned)a->s[0] << 8 | a->s[1]) - 2;
        if (strlen(ab) == k && !memcmp(ab, a->s + 2, k)) return (int)t;
        if (k && a->s[2 + k - 1] == 0 && strlen(ab) == k - 1 && !memcmp(ab, a->s + 2, k - 1)) return (int)t;
    }
    return -1;
}
static long day_no(int y, int m, int d)
{
    if (m < 3) { y--; m += 12; }
    return 365L * y + y / 4 - y / 100 + y / 400 + (153 * (m - 3) + 2) / 5 + d;
}
static unsigned rd16(const uint8_t *p) { return (unsigned)p[0] << 8 | p[1]; }
static uint32_t rd32(const uint8_t *p) { return (uint32_t)rd16(p) << 16 | rd16(p + 2); }
static uint32_t at_sched, at_sched_end, at_cal, at_cal_x, at_cal_d, at_groups, at_format, at_blocks;
static int first_y, first_m, first_d;                          /* (the season's first day: the league directory's) */
static int season(void)                                         /* (0 written; -1 the roster set has no season) */
{
    char path[1200];
    snprintf(path, sizeof path, "%s/schedule.csv", rosters_dir());
    FILE *f = fopen(path, "r");
    if (!f) return -1;
    static struct { long day; uint8_t h, a; } gm[2048];
    int k = 0, ng = 0, y0 = 0;
    char line[200];
    while (fgets(line, sizeof line, f) && ng < 2048) {
        int y, mo, d;
        char a[16], h[16];
        if (sscanf(line, "%d-%d-%d,%15[^,],%15[^,\r\n]", &y, &mo, &d, a, h) != 5) continue;
        int ta = team_of(a), th = team_of(h);
        if (ta < 0 || th < 0 || ta >= rosters.playoff_teams || th >= rosters.playoff_teams) { fprintf(stderr, "%s: %s or %s is not one of the %d teams in the season\n", path, a, h, rosters.playoff_teams); fclose(f); return -2; }
        if (!ng) { y0 = y; first_y = y; first_m = mo; first_d = d; }
        gm[ng].day = day_no(y, mo, d); gm[ng].h = (uint8_t)th; gm[ng].a = (uint8_t)ta; ng++;
    }
    fclose(f);
    if (!ng) return -1;
    long first = gm[0].day, last = gm[ng - 1].day;
    if (last - first + 1 > 255) { fprintf(stderr, "%s: more than 255 days\n", path); return -2; }
    at_sched = here();                                          /* (schedule94.asm: a day count, then each day's games, home and away) */
    put8((unsigned)(last - first + 1));
    for (long day = first; day <= last; day++) {
        uint32_t c = here();
        put8(0);
        uint8_t m = 0;
        for (; k < ng && gm[k].day == day; k++, m++) { put8(gm[k].h); put8(gm[k].a); }
        img[c - ROM_SIZE] = m;
    }
    if (here() - at_sched > 0x1000) { fprintf(stderr, "%s: the schedule takes more than the season's 4 KB\n", path); return -2; }
    at_sched_end = here();
    even();
    long sep1 = day_no(y0, 9, 1);                               /* (season94.asm SeasonCalendar: September through June) */
    int y = y0;
    if (first < sep1) sep1 = day_no(--y, 9, 1);
    long base = first - sep1;
    if (base > 255) return -2;
    at_cal = here();
    uint8_t cal[14], fm = 0;
    for (int m = 0; m < 10; m++) {
        int mm = 9 + m, yy = y;
        if (mm > 12) { mm -= 12; yy++; }
        long start = day_no(yy, mm, 1), next = mm == 12 ? day_no(yy + 1, 1, 1) : day_no(yy, mm + 1, 1);
        cal[2 + m] = (uint8_t)(next - start - 1);
        if (first >= start) fm = (uint8_t)m;
    }
    cal[0] = (uint8_t)base; cal[1] = fm; cal[12] = 0xFF; cal[13] = 0;
    for (int i = 0; i < 14; i++) put8(cal[i]);
    at_cal_x = here();                                          /* (seasonstandcal94.asm: each month's 1st, its column, its day) */
    for (int m = 0; m < 10; m++) {
        int mm = 9 + m, yy = y;
        if (mm > 12) { mm -= 12; yy++; }
        put16(0xA + 3 * (unsigned)((day_no(yy, mm, 1) + 2) % 7));
    }
    at_cal_d = here();
    for (int m = 0; m < 10; m++) {
        int mm = 9 + m, yy = y;
        if (mm > 12) { mm -= 12; yy++; }
        put16((unsigned)(uint16_t)(int16_t)(day_no(yy, mm, 1) - sep1 - base));
    }
    /* the league's format (mods/season/leaguefmt.c: format.ini and divisions.csv) as the season's SeasonFormat: its teams, divisions,
     * standings titles and playoff format (LgSeasonFormat; LgStandingsGroups its divisions, as the directory has them) */
    uint8_t sf[SF_BYTES];
    char why[300];
    int r = league_format(rosters_dir(), rosters.playoff_teams, team_of, sf, why, sizeof why);
    if (r == 0) { fprintf(stderr, "%s/divisions.csv: none (each team's division)\n", rosters_dir()); return -2; }
    if (r < 0) { fprintf(stderr, "%s: %s\n", rosters_dir(), why); return -2; }
    at_format = here();
    for (int i = 0; i < SF_BYTES; i++) put8(sf[i]);
    at_groups = at_format + SF_GROUPS;
    even();
    /* the season screens draw team t's banner as frame t of their Teamblocksmap and load all its tiles: the roster set's
     * map's tiles, then those of its own teams past the playoff screen's room, a row pair a team */
    uint32_t src = rosters.table[RS_Teamblocksmap];
    const uint8_t *sp = rom_ptr(src);
    uint32_t map = src + rd32(sp + 4);
    unsigned count = rd16(sp + 8), w = rd16(rom_ptr(map)), h = rd16(rom_ptr(map + 2)), extra = 0;
    if (w != 11 || count > 2048) { fprintf(stderr, "the roster set's banners are not the game's shape\n"); return -2; }
    static uint8_t words[SEASON_TEAMS][44], more[SEASON_TEAMS * 22 * 32];
    for (unsigned t = 0; t < SEASON_TEAMS; t++) {
        unsigned b = t < rosters.teams ? rosters_block((uint16_t)t) : rosters_block(0);
        if (2 * b + 1 >= h) b = 0;
        const uint8_t *m = rom_ptr(map + 4 + 2u * 22 * b);
        int missing = 0;
        for (int i = 0; i < 22; i++) missing |= (rd16(m + 2 * i) & 0x7FF) >= count;
        if (missing && t < rosters.teams && rosters.block_tiles[t]) {
            memcpy(more + 32u * extra, rom_ptr(rosters.block_tiles[t]), 22 * 32);
            for (int i = 0; i < 22; i++) { unsigned v = (rd16(m + 2 * i) & 0xF800) | (count + extra + (unsigned)i); words[t][2 * i] = (uint8_t)(v >> 8); words[t][2 * i + 1] = (uint8_t)v; }
            extra += 22;
        } else memcpy(words[t], m, 44);
    }
    while ((here() + 10) & 0x1F) put8(0);                       /* (its tiles DMA'd whole: none across 128 KB) */
    if (((here() + 10) >> 17) != ((here() + 10 + 32u * (count + extra)) >> 17)) while ((here() + 10) & 0x1FFFF) put8(0);
    at_blocks = here();
    reloc('r', at_blocks - ROM_SIZE);                           /* (its palette: the set's, or the cartridge's) */
    put32((src + rd32(sp)) - at_blocks);
    put32(0);
    put16(count + extra);
    for (unsigned i = 0; i < 32u * count; i++) put8(sp[10 + i]);
    for (unsigned i = 0; i < 32u * extra; i++) put8(more[i]);
    even();
    uint32_t mo = here();
    img[at_blocks + 4 - ROM_SIZE] = (uint8_t)((mo - at_blocks) >> 24); img[at_blocks + 5 - ROM_SIZE] = (uint8_t)((mo - at_blocks) >> 16);
    img[at_blocks + 6 - ROM_SIZE] = (uint8_t)((mo - at_blocks) >> 8); img[at_blocks + 7 - ROM_SIZE] = (uint8_t)(mo - at_blocks);
    put16(11); put16(2 * SEASON_TEAMS);
    for (unsigned t = 0; t < SEASON_TEAMS; t++) for (int i = 0; i < 44; i++) put8(words[t][i]);
    return 0;
}

int main(int argc, char **argv)
{
    if (argc == 5 && !strcmp(argv[1], "--export")) {        /* (romleague --export ROM WHAT DIR: nhl94 --export-rosters DIR --from WHAT,
                                                              * with no window to build: the disassembly's npm run league:new) */
        if (!rom_load(argv[2])) { fprintf(stderr, "cannot load %s\n", argv[2]); return 1; }
        if (rosters_export_from(argv[3], argv[4]) < 0) { fprintf(stderr, "%s: %s\n", argv[3], rosters_error()); return 1; }
        printf("the roster set from %s is in %s\n", argv[3], argv[4]);
        return 0;
    }
    rosters_banners_always = 1;                                 /* (the expansion's setup screen takes every team's banner from the league) */
    if (argc >= 3 && !strcmp(argv[1], "--photos") && !strcmp(argv[2], "cart")) {   /* (romleague --photos cart ...: art/photos/cart in colour, league-photos.bin) */
        rosters_rom_photos_cart = 1;
        argv += 2; argc -= 2;
    }
    if (argc >= 2 && !strcmp(argv[1], "--starters")) {         /* (romleague --starters ...: photos for each team's first line only) */
        rosters_rom_photos_starters = 1;
        argv += 1; argc -= 1;
    }
    if (argc >= 3 && !strcmp(argv[1], "--ice")) {             /* (romleague --ice turned ROM SET OUT_DIR: the set's art/ice/turned crests) */
        static char kind[64];
        snprintf(kind, sizeof kind, "ice/%s", argv[2]);
        rosters_ice_kind = kind;
        argv += 2; argc -= 2;
    }
    if (argc != 4) { fprintf(stderr, "usage: %s ROM SET OUT_DIR\n       %s --export ROM WHAT DIR (WHAT: cartridge, sega-cd, 1993-94-opening, 1993-94-deadline, a ROM)\n", argv[0], argv[0]); return 2; }
    if (!rom_load(argv[1])) { fprintf(stderr, "cannot load %s\n", argv[1]); return 1; }
    if (rosters_check(argv[2], 0) < 0) { fprintf(stderr, "%s: %s\n", argv[2], rosters_error()); return 1; }
    rosters_next(argv[2]);
    rosters_power_on();
    if (!rosters_hash()) { fprintf(stderr, "%s: not built\n", argv[2]); return 1; }
    int teams = rosters.teams;
    if (rom_limit > ROM_SIZE) { need(rom_limit - ROM_SIZE); memcpy(img, rom_art, rom_limit - ROM_SIZE); n = rom_limit - ROM_SIZE; }
    even();
    if (rosters.table[RS_Teamblocksmap] >= ROM_SIZE) reloc('r', rosters.table[RS_Teamblocksmap] - ROM_SIZE);   /* (its palette's: the cartridge's) */
    uint32_t tl = here(), rec[ROSTERS_MAX];
    int listed = teams < SEASON_TEAMS ? SEASON_TEAMS : teams;     /* (the season reads LeagueTeams' records: a smaller league's
                                                                     last team stands in for the numbers past it) */
    for (int t = 0; t < listed; t++) put32(0);
    for (int t = 0; t < teams; t++) { rec[t] = here(); record(&roster_team[t]); set_own(tl + 4u * (uint32_t)t, rec[t]); }
    for (int t = teams; t < listed; t++) set_own(tl + 4u * (uint32_t)t, rec[teams - 1]);
    uint32_t pals = here();
    for (int t = 0; t < teams; t++) for (int j = 0; j < 2; j++) for (int k = 0; k < 16; k++) put16(roster_team[t].matchup[j][k]);
    uint32_t logos = here();
    for (int t = 0; t < teams; t++) put_addr(roster_team[t].logo);
    uint32_t ice = here();
    for (int t = 0; t < teams; t++) put_addr(roster_team[t].ice);
    uint32_t songs = here();
    for (int t = 0; t < teams; t++) for (int k = 0; k < 6; k++) put8(roster_team[t].songs[k]);
    uint32_t ratings = here();
    for (int t = 0; t < teams; t++) put8(roster_team[t].rating);
    even();
    uint32_t logopals = here();
    for (int t = 0; t < teams; t++) for (int k = 0; k < 16; k++) put16(roster_team[t].logo_colours[k]);
    uint32_t feat = here();
    for (int t = 0; t < teams; t++) put32(0);
    for (int t = 0; t < teams; t++) {
        set_own(feat + 4u * (uint32_t)t, here());
        for (int k = 0; k < roster_team[t].pictures; k++) { put_addr(roster_team[t].picture[k].pic); put16(roster_team[t].picture[k].slot); }
        put32(0);
    }
    uint32_t seats = here();
    for (int r = 0; r < rosters.playoff_rows; r++) for (int k = 0; k < 16; k++) put8(roster_seats[r][k]);
    uint32_t recs = here();
    for (int t = 0; t < teams; t++) put16(roster_team[t].records);
    uint32_t names = here();                                     /* (the setup screen's Team lines: its own, else the city) */
    for (int t = 0; t < teams; t++) put32(0);
    for (int t = 0; t < teams; t++) {
        set_own(names + 4u * (uint32_t)t, here());
        const struct RosterText *s = roster_team[t].option_name.s[0] | roster_team[t].option_name.s[1] ? &roster_team[t].option_name : &roster_team[t].city;
        text(s);
    }
    uint32_t blockrow = here();                                  /* (each team's row pair in Teamblocksmap's map) */
    for (int t = 0; t < teams; t++) put8(rosters_block((uint16_t)t));
    even();
    uint32_t artteam = here();                                   /* (the cartridge's team whose art and write-ups each shows) */
    for (int t = 0; t < teams; t++) put8(rosters_art((uint16_t)t));
    even();
    uint32_t blocktiles = here();                                /* (its own 22 tiles of the top bar's banner, 0: its art team's) */
    for (int t = 0; t < teams; t++) put_addr(rosters.block_tiles[t]);
    uint32_t bannertiles = here();                               /* (its setup screen banner's 22 tiles, 0: the cartridge's set) */
    for (int t = 0; t < teams; t++) put_addr(rosters.banner_tiles[t]);
    int has_season = rosters.playoff_teams <= 32 && rosters.teams >= rosters.playoff_teams + 2 ? season() : -1;   /* (the two all-star numbers after the season's) */
    if (has_season == -2) return 1;
    /* the league directory (docs/ROSTERS.md "A league in a ROM"): where everything above is, so that a tool can find the
     * league in a built ROM and read it back as a folder (rosters_export_from, native/romsrc.c romsrc_league). Its
     * addresses below $100000 are moved with the cartridge's like the others; LEAGUE_DIR_VERSION goes up whenever what is
     * here changes, and a reader takes every version up to its own */
    even();
    uint32_t dir = here();
    for (const char *m = LEAGUE_DIR_MAGIC; *m; m++) put8((uint8_t)*m);
    put16(LEAGUE_DIR_VERSION);
    uint32_t dir_len = here();
    put16(0);
    put16((unsigned)teams); put16((unsigned)rosters.playoff_teams); put16((unsigned)rosters.playoff_rows);
    put16(has_season == 0 ? 1 : 0);
    put8(rosters.first_team[0]); put8(rosters.first_team[1]);
    for (int k = 0; k < 2; k++) { put8(rosters.hiscore_at[k][0]); put8(rosters.hiscore_at[k][1]); }
    put16(has_season == 0 ? (unsigned)first_y : 0); put8(has_season == 0 ? (unsigned)first_m : 0); put8(has_season == 0 ? (unsigned)first_d : 0);
    const uint32_t tabs[] = { tl, pals, logos, ice, songs, ratings, logopals, feat, seats, recs, rosters.table[RS_Teamblocksmap],
                              rosters.table[RS_BannerSlotMap], names, blockrow, artteam, blocktiles, bannertiles };
    for (size_t k = 0; k < sizeof tabs / sizeof tabs[0]; k++) put_addr(tabs[k]);
    const uint32_t sea[] = { at_sched, at_sched_end, at_cal, at_cal_x, at_cal_d, at_groups, at_blocks };
    for (size_t k = 0; k < sizeof sea / sizeof sea[0]; k++) put_addr(has_season == 0 ? sea[k] : 0);
    put16(ART_ASSETS);
    for (int k = 0; k < ART_ASSETS; k++) put_addr(rosters.asset[k]);   /* (every shared picture's, the cartridge's too: a reader finds them moved) */
    const char *lname = rosters_name();                          /* (the roster set's name: a 0-ended string) */
    for (size_t k = 0; lname[k] && k < 63; k++) put8((uint8_t)lname[k]);
    put8(0);
    even();
    set16(dir_len, here() - dir);
    /* read back as the game reads a roster set's tables (rosters_read): the same teams, field for field */
    static struct RosterTeam was[ROSTERS_MAX];
    static uint8_t seats_was[32][16];
    memcpy(was, roster_team, sizeof was);
    memcpy(seats_was, roster_seats, sizeof seats_was);
    rom_art = img;
    rom_limit = here();
    const uint32_t at[RS_TABLES] = { tl, pals, logos, ice, songs, ratings, logopals, feat, seats, recs, rosters.table[RS_Teamblocksmap],
                                     rosters.table[RS_BannerSlotMap], names };
    memcpy(rosters.table, at, sizeof at);
    rosters_read();
    int bad = 0;
    for (int t = 0; t < teams; t++) {
        struct RosterTeam *A = &was[t], *B = &roster_team[t];
        int same = !memcmp(A->colours, B->colours, sizeof A->colours) && !memcmp(A->matchup, B->matchup, sizeof A->matchup) &&
                   A->offense == B->offense && A->defense == B->defense && A->pp == B->pp && A->pk == B->pk && A->home == B->home &&
                   A->away == B->away && A->forwards == B->forwards && A->defensemen == B->defensemen && A->starts == B->starts &&
                   !memcmp(A->lines, B->lines, sizeof A->lines) && A->players == B->players && A->rating == B->rating &&
                   !memcmp(A->songs, B->songs, sizeof A->songs) && A->records == B->records && A->pictures == B->pictures &&
                   A->logo == B->logo && A->ice == B->ice && !memcmp(A->logo_colours, B->logo_colours, sizeof A->logo_colours);
        for (int k = 0; same && k < A->players; k++)
            same = !memcmp(A->player[k].name.s, B->player[k].name.s, RS_TEXT) && A->player[k].number == B->player[k].number &&
                   !memcmp(A->player[k].rating, B->player[k].rating, sizeof A->player[k].rating);
        for (int k = 0; same && k < A->pictures; k++) same = A->picture[k].pic == B->picture[k].pic && A->picture[k].slot == B->picture[k].slot;
        const struct RosterText *x[4] = { &A->city, &A->abbr, &A->nickname, &A->arena }, *y[4] = { &B->city, &B->abbr, &B->nickname, &B->arena };
        for (int k = 0; same && k < 4; k++) same = !memcmp(x[k]->s, y[k]->s, RS_TEXT);
        if (!same) { fprintf(stderr, "team %d does not read back as it was built\n", t); bad = 1; }
    }
    if (memcmp(seats_was, roster_seats, 16u * rosters.playoff_rows)) { fprintf(stderr, "the playoff draws do not read back\n"); bad = 1; }
    if (bad) return 1;
    char path[1024];
    snprintf(path, sizeof path, "%s/league.bin", argv[3]);
    FILE *f = fopen(path, "wb");
    if (!f || fwrite(img, 1, n, f) != n || fclose(f)) { fprintf(stderr, "cannot write %s\n", path); return 1; }
    snprintf(path, sizeof path, "%s/league-photos.bin", argv[3]);   /* (--photos cart: the photos, laid by the ROM build; else empty) */
    f = fopen(path, "wb");
    if (!f || (rosters_cphotos_n && fwrite(rosters_cphotos, 1, rosters_cphotos_n, f) != rosters_cphotos_n) || fclose(f)) { fprintf(stderr, "cannot write %s\n", path); return 1; }
    snprintf(path, sizeof path, "%s/league.rel", argv[3]);
    f = fopen(path, "w");
    if (!f) { fprintf(stderr, "cannot write %s\n", path); return 1; }
    for (int k = 0; k < rels; k++) fprintf(f, "%s %X\n", rel_kind[k] == 'a' ? "abs" : rel_kind[k] == 'o' ? "own" : "rel", rel_at[k]);
    if (rels == 4096 || fclose(f)) { fprintf(stderr, "cannot write %s\n", path); return 1; }
    snprintf(path, sizeof path, "%s/league.inc", argv[3]);
    f = fopen(path, "w");
    if (!f) { fprintf(stderr, "cannot write %s\n", path); return 1; }
    fprintf(f, ";\tThe league of the roster set %s (%s), written by the port's tools/romleague.c: league.bin goes at $%06X.\n",
            rosters_name(), argv[2], ROM_SIZE);
    fprintf(f, "LgPhotoBase equ $%06X\nLgPhotoBytes equ $%X\n", ROSTERS_PHOTO_BASE, (unsigned)rosters_cphotos_n);
    fprintf(f, "LgBytes equ $%X\nLgEnd equ $%06X\nLgTeams equ %d\nLgPlayoffTeams equ %d\nLgPlayoffRows equ %d\n", n, here(), teams,
            rosters.playoff_teams, rosters.playoff_rows);
    fprintf(f, "LgTeamList equ $%06X\nLgTeamPalettes equ $%06X\nLgTeamLogoBitmaps equ $%06X\nLgTeamGfxList equ $%06X\n", tl, pals, logos, ice);
    fprintf(f, "LgTeamSongs equ $%06X\nLgTeamRatings equ $%06X\nLgTeamLogoPalettes equ $%06X\nLgFeaturedPictures equ $%06X\n", songs,
            ratings, logopals, feat);
    fprintf(f, "Lgplayoffseats equ $%06X\nLgPlayerRecordOffsets equ $%06X\nLgOptionTeamNames equ $%06X\n", seats, recs, names);
    fprintf(f, "LgTeamblocksmap equ $%06X\nLgBannerSlotMap equ $%06X\nLgBlockRow equ $%06X\nLgArtTeam equ $%06X\nLgBlockTiles equ $%06X\nLgBannerTiles equ $%06X\n",
            rosters.table[RS_Teamblocksmap], rosters.table[RS_BannerSlotMap], blockrow, artteam, blocktiles, bannertiles);
    fprintf(f, "LgSeason equ %d\nLgDirectory equ $%06X\n", has_season == 0, dir);
    if (has_season == 0)
        fprintf(f, "LgSeasonSchedule equ $%06X\nLgSeasonScheduleEnd equ $%06X\nLgSeasonCalendar equ $%06X\nLgCalendarFirstX equ $%06X\n"
                   "LgCalendarFirstDay equ $%06X\nLgStandingsGroups equ $%06X\nLgSeasonFormat equ $%06X\nLgSeasonBlocks equ $%06X\n", at_sched, at_sched_end, at_cal,
                at_cal_x, at_cal_d, at_groups, at_format, at_blocks);
    fprintf(f, "LgFirstTeam1 equ %d\nLgFirstTeam2 equ %d\n", rosters.first_team[0], rosters.first_team[1]);
    fprintf(f, "LgHiScoreLogoX equ %d\nLgHiScoreLogoY equ %d\nLgHiScoreImgX equ %d\nLgHiScoreImgY equ %d\n", rosters.hiscore_at[0][0],
            rosters.hiscore_at[0][1], rosters.hiscore_at[1][0], rosters.hiscore_at[1][1]);
    for (int k = 0; k < ART_ASSETS; k++)                         /* (the shared art the roster set has of its own: 0 the cartridge's) */
        fprintf(f, "LgArt%s equ $%06X\n", asset_name[k], rosters.asset[k] != rosters_cartridge.asset[k] ? rosters.asset[k] : 0);
    for (int t = 0; t < teams; t++) {
        const struct RosterText *a = &roster_team[t].abbr;
        fprintf(f, ";\tteam %2d %.*s: record $%06X, art team %d, banner row %d%s\n", t, (int)(((unsigned)a->s[0] << 8 | a->s[1]) - 2),
                (const char *)a->s + 2, rec[t], rosters_art((uint16_t)t), rosters_block((uint16_t)t), rosters.block_tiles[t] ? " (its own)" : "");
    }
    if (fclose(f)) { fprintf(stderr, "cannot write %s\n", path); return 1; }
    printf("%s: %d teams (%d playoff), %u KB from $%06X to $%06X -> %s/league.bin, league.inc\n", rosters_name(), teams,
           rosters.playoff_teams, n >> 10, ROM_SIZE, here(), argv[3]);
    return 0;
}

/* rosters.c asks skintone.c for each player's skin tone after loading a set: the league tool draws nothing, so nothing to do */
#include "skintone.h"
void skintone_rosters(void) { }
