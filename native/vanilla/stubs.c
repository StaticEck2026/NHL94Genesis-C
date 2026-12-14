/* The VANILLA=1 build (make VANILLA=1 nhl94: build/nhl94-vanilla): the game as the cartridge plays
 * it, with the host extras left out: game rules, roster sets (and the team art and banners they
 * make), save states and rewind, and online play (native/rules.c, rosters.c, romsrc.c, art.c,
 * banner.c, ratings.c, state.c, net.c). src/ is the same code as the default build's, with the
 * Classic rules and the cartridge's teams it plays by default (docs/VANILLA.md). These stand-ins
 * give the rest of the host what those files gave it: no pages, no options, the original's rules
 * and teams, and a plain "not in this build" for the command line's options that need them. */
#include <stdio.h>
#include <string.h>
#include "game.h"
#include "native.h"
#include "rosters.h"
#include "rom.h"
#include "leaguefmt.h"

static const char not_here[] = "not in the vanilla build (make VANILLA=1): build the default one for it";

/* game rules: always the original's */
const char *rules_arg(const char *arg) { (void)arg; return not_here; }
int rules_classic(void) { return 1; }
void rules_power_on(void) { memcpy(rules, rule_classic, sizeof rules); }
volatile int rules_season_no_rom;                             /* (season mode's NHL 95 image: not asked) */
const mdrt_sdl_option *rules_page(int *count) { *count = 0; return NULL; }
void rules_widescreen(int on) { (void)on; }
int rules_widescreen_on(void) { return 0; }
void rules_page_use(const int *values, void *user) { (void)values; (void)user; }
int rules_page_changed(int which, int *values, void *user) { (void)which; (void)values; (void)user; return 0; }
int rules_page_session(int *values, void *user) { (void)values; (void)user; return 0; }

/* roster sets: always the cartridge's teams (src/rosters.c's from power on) */
const char *rosters_error(void) { return not_here; }
void rosters_next(const char *dir) { (void)dir; }
int rosters_next_is_cartridge(void) { return 1; }
void rosters_power_on(void) { rom_art = NULL; rom_limit = ROM_SIZE; rosters_retail(); }   /* (the teams' tables read from the cartridge) */
const char *rosters_sram(const char *base) { return base; }
const char *rosters_dir(void) { return ""; }                                                 /* (the cartridge's: skintone.c) */
int rosters_check(const char *dir, int describe) { (void)dir; (void)describe; return -1; }
int rosters_export(const char *dir) { (void)dir; return -1; }
int rosters_export_from(const char *from, const char *dir) { (void)from; (void)dir; return -1; }
int rosters_banners_always;
int rosters_pack(const char *dir, const char *zip_path) { (void)dir; (void)zip_path; return -1; }
int rosters_extract(const struct romsrc *s, const char *dir, const char *name) { (void)s; (void)dir; (void)name; return -1; }
int romsrc_hack(struct romsrc *s, const uint8_t *rom, uint32_t size, const uint8_t *cart, char *why, size_t why_size)
{ (void)s; (void)rom; (void)size; (void)cart; snprintf(why, why_size, "%s", not_here); return -1; }

uint32_t *rosters_picture(const char *name, int *w, int *h, int clear0) { (void)name; (void)clear0; *w = *h = 0; return NULL; }
int rosters_banner(int team, uint32_t out[88 * 16]) { (void)team; (void)out; return -1; }
int rosters_jerseys(uint16_t team) { (void)team; return 0; }
int rosters_jersey(uint16_t team, int k, uint16_t c[16]) { (void)team; (void)k; (void)c; return -1; }
const char *rosters_jersey_name(uint16_t team, int k) { (void)team; (void)k; return NULL; }
int rosters_pc_jersey(uint16_t team, int which, uint8_t rgb[112][3]) { (void)team; (void)which; (void)rgb; return -1; }
const uint8_t *rosters_colour_photo(uint32_t pic, int kind) { (void)pic; (void)kind; return NULL; }
const uint32_t *rosters_alt_logo(uint16_t team, int k) { (void)team; (void)k; return NULL; }
const struct rosters_full *rosters_full_colour(int team, uint64_t *gen) { (void)team; if (gen) *gen = 0; return NULL; }
void romsrc_game(struct romsrc *s) { memset(s, 0, sizeof *s); }

/* the art map (texture packs): none */
const struct art_piece *art_map(int *n) { *n = 0; return NULL; }
const struct art_piece *art_piece_at(uint32_t number) { (void)number; return NULL; }
const char *art_piece_name(const struct art_piece *p, char *out, size_t size) { (void)p; if (size) *out = 0; return out; }
int art_tiles(const struct romsrc *s, uint32_t a, uint8_t *out, int max) { (void)s; (void)a; (void)out; (void)max; return -1; }
int art_logo_at(const struct romsrc *s, uint32_t bmp, uint8_t px[ART_LOGO * ART_LOGO]) { (void)s; (void)bmp; (void)px; return -1; }   /* (no roster sets) */
uint32_t art_rgb(uint16_t word) { (void)word; return 0; }
int art_map_overlaps(void) { return 0; }
void art_map_report(void) { printf("art map: not in the vanilla build\n"); }

/* save states and rewind: none */
void native_states_init(mdrt *m, const char *path, int rewind) { (void)m; (void)path; (void)rewind; }
int native_load_state_file(const char *path) { fprintf(stderr, "%s: save states are %s\n", path, not_here); return -1; }
void native_save_state_at(long frame, const char *path) { (void)frame; fprintf(stderr, "%s: save states are %s\n", path, not_here); }
const char *native_state_check(const void *state, size_t size, void *user) { (void)state; (void)size; (void)user; return not_here; }
void native_states_wait(void) {}

/* online play: none */
const char *native_net_identity(const char *setup) { (void)setup; return ""; }
int native_net_open(const mdrt_net_options *o, const char *setup, const void *settings, size_t settings_size, native_input_fn input,
                    char *err, size_t errsize)
{ (void)o; (void)setup; (void)settings; (void)settings_size; (void)input; snprintf(err, errsize, "online play is %s", not_here); return -1; }
int native_net_connect(void) { return 0; }
int native_net_four_way(void) { return 0; }
void native_net_start(mdrt *m) { (void)m; }
void native_net_stop_at(long frame) { (void)frame; }
void native_net_wait(void) {}
int native_net_window_start(const mdrt_net_options *o, native_input_fn input, char *msg, size_t size)
{
    (void)o; (void)input;
    snprintf(msg, size, "online play is not in this build");
    return -1;
}
int native_net_window_poll(void) { return 0; }
int native_net_window_session(void) { return 0; }
void native_net_window_leave(void) {}
int native_net_window_status(char *line, size_t size) { if (size) line[0] = 0; return 0; }
int native_net_on(void) { return 0; }
const void *native_net_settings(size_t *size) { *size = 0; return NULL; }
void native_net_load_at(long frame, const char *path) { (void)frame; (void)path; }
void native_net_power_on(mdrt *m) { (void)m; }
void native_net_close(void) {}

/* the setup screen's options: the cartridge's at every power on, as it has them */
void menuopts_use(const char *file, int all) { (void)file; (void)all; }
void menuopts_power_on(void) { setup_options_hook = NULL; }
void menuopts_rosters_line(int want, const char *(*word)(void), void (*change)(int)) { (void)want; (void)word; (void)change; }   /* (the cartridge's menu) */
void menuopts_setup_fast(int on) { (void)on; }
int rosters_list(const char *const **names, const char *const **labels) { static const char *const n[1] = { "cartridge" }; *names = n; *labels = n; return 1; }
const char *rosters_list_dir(int i, char *out, size_t size) { (void)i; (void)out; (void)size; return NULL; }
const char *rosters_next_dir(void) { return NULL; }
void league_rules(const char *dir, int *dots, int *hybrid) { (void)dir; *dots = *hybrid = 0; }   /* (no league rules: the original's) */
void league_rules_more(const char *dir, int *rink, int *arenas, int *lines) { (void)dir; *rink = *arenas = *lines = -1; }
int league_rules_ot(const char *dir) { (void)dir; return 0; }   /* (5 on 5: the original's) */
void rosters_set_base(const char *base) { (void)base; }
const char *rosters_root(void) { return "rosters"; }
int rosters_classic_teams(void) { return 1; }

/* mods/fight/host/fightrate.c (RULE_FIGHT_RATINGS): not in this build; the cartridge's fighting values */
#include "fightrate.h"
void fightrate_start(void) {}
int fightrate_found93(void) { return 0; }
int fightrate_found96(void) { return 0; }
int fightrate_value(const char *name, int cart, const char **how) { (void)name; if (how) *how = "cart"; return cart & 0xE; }
uint8_t *fightrate_pack(size_t *size) { *size = 0; return NULL; }
const char *fightrate_session_use(const uint8_t *b, size_t size) { (void)b; (void)size; return "no fight ratings in this build"; }
void fightrate_session_clear(void) {}
void fightrate_report(FILE *out) { (void)out; }
#include "rules.h"
void rules_next_get(uint8_t *v) { memset(v, 0, RULE_COUNT); }   /* (the next game's rules: the original's) */


/* (#476's season menu hooks: the vanilla build has no mods/ and no menu options) */
int (*season_call_hook)(uint32_t *addr);
void menuopts_link_line(int want, const char *(*word)(void), void (*change)(int)) { (void)want; (void)word; (void)change; }

/* mods/pcsprites/host/pcsprites.c (RULE_PCSPRITES): not in this build */
void pcsprites_start(void) {}
int pcs_fo_crest_on(void) { return 0; }
void pcs_fo_crest_present(const struct mdrt_vdp *v, uint32_t *pic, int w, int h, int pitch) { (void)v; (void)pic; (void)w; (void)h; (void)pitch; }
void pcs_fo_face_set(int on) { (void)on; }
int pcs_fo_face_on(void) { return 0; }
void pcs_fo_face_present(const struct mdrt_vdp *v, uint32_t *pic, int w, int h, int pitch) { (void)v; (void)pic; (void)w; (void)h; (void)pitch; }

/* mods/deluxetitle/host/deluxetitle.c (the Title page's Deluxe Edition): not in this build */
#include "deluxetitle.h"
void deluxetitle_set(int on) { (void)on; }
int deluxetitle_on(void) { return 0; }
int deluxetitle_ready(void) { return 0; }
uint32_t deluxetitle_credits(int list) { (void)list; return 0; }
int deluxetitle_present(const struct mdrt_vdp *v, uint32_t *out, int opitch, int w, int h, int wide) { (void)v; (void)out; (void)opitch; (void)h; (void)wide; return w; }
