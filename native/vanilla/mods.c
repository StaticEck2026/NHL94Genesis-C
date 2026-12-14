/* The VANILLA=1 build's stand-ins for mods/ (make VANILLA=1 nhl94, docs/VANILLA.md): what the cartridge does at each
 * place src/ calls a customization. mods/ is left out of that build, so the game is src/ alone; these are the
 * cartridge's own behaviour there (the 94 cartridge's assfight, assfwatch and checkfight are a bare rts, it has no
 * fight input and no referee on the ice), checked by make lockstep-vanilla against the cartridge. mods/cartridge.c has the answers an extension may give
 * otherwise. */
#include <string.h>
#include "game.h"
#include "rom.h"
#include "rules.h"
#include "symbols_gen.h"
#include "score92color.h"
#include "../../mods/pcsprites/pcsprites.h"

/* mods/fight/fight.c: NHL 93's fights. The cartridge has none. */
void assfight(struct Team *tm, struct SortObj *o) { (void)tm; (void)o; }                    /* (rts) */
void assfwatch(struct Team *tm, struct SortObj *o) { (void)tm; (void)o; }                   /* (rts) */
void checkfight(struct SortObj *a2, struct SortObj *a3) { (void)a2; (void)a3; }             /* (rts) */
int (*fight_cheat_hook)(void);                                                              /* (no fights: never asked) */
void fightinput(uint16_t d0, uint16_t d1, struct SortObj *o) { (void)d0; (void)d1; (void)o; }
uint16_t fight_frame_shown(uint16_t fr, int facedir) { (void)facedir; return fr; }
uint8_t fight_rating(uint16_t team, uint16_t slot, uint8_t cart) { (void)team; (void)slot; return cart; }   /* (the cartridge's own) */
int (*fight_rating_hook)(const char *name, int cart);
const uint8_t *spa_table_of(const struct SortObj *o) { return rom_ptr(SYM_SPAlist + o->SPA); }   /* (updateanim) */
int fight_bleeding(const struct SortObj *o) { (void)o; return 0; }
void fight_game_injury(struct SortObj *o) { (void)o; }
const uint8_t *spa_table(uint16_t spa) { return rom_ptr(SYM_SPAlist + spa); }              /* (updateanim: SPAlist's entry) */

/* mods/moves/moves.c: NHL 95 Genesis's fake shot and drop pass. The cartridge has neither: a wind up goes on, A let go passes, A held changes
 * lines. */
void moves_frame(void) {}
int moves_fake_g(struct SortObj *o) { (void)o; return 0; }
int moves_fake_pending(void) { return 0; }
uint16_t moves_shot_spa(uint16_t spa) { return spa; }
int moves_fake_end(struct SortObj *o) { (void)o; return 0; }
int moves_drop_g(uint16_t d3, struct SortObj *o) { (void)d3; (void)o; return 0; }
int moves_dropping(void) { return 0; }
uint16_t moves_pass_spa(uint16_t spa) { return spa; }
int moves_drop_time(int16_t *t) { (void)t; return 0; }
void moves_drop_loose(void) {}

/* mods/ticker/ticker.c: the other games' periods before the pregame. The cartridge's InitScores plays 0-2 (randomd0(3)), so no highlight at the pregame. */
uint16_t ticker_init_periods(void) { return 3; }

/* mods/fadehold/fadehold.c: a face-off's fade held black until drawn. The cartridge starts it at once (palcount $18). */
void fadehold_start(void) { g.palcount = 0x18; }
void fadehold_vblank(void) {}
/* mods/penname/penname.c: the penalty line's name. The cartridge prints GetPlayerName's whole. */
uint32_t penname_fit(void) { return GetPlayerName(); }
/* the goal box's names: the cartridge prints FormatPlayerName's whole. */
uint32_t goalname_fit(uint16_t player, struct Team *tm, const uint8_t *count) { (void)count; return FormatPlayerName(player, tm); }
/* mods/matchupsync/matchupsync.c: the matchups' colours at once. The cartridge copies them in the next vblank (palcount $64). */
void matchupsync_now(void) { g.palcount = 0x64; }
void ticker_after_init(void) {}
/* mods/ticker/ticker.c: the season mod's real out-of-town games (no season in the cartridge: never MU_REAL). */
void season_ticker_score(struct Matchup *a0) { (void)a0; }
void season_ticker_real(struct Matchup *a0) { (void)a0; }
void season_ticker_hl_result(struct Matchup *a0, uint16_t ssb_before) { (void)a0; (void)ssb_before; }
const uint8_t *season_ticker_label(const struct Matchup *gs) { (void)gs; return NULL; }

/* mods/moves/anims.c: every frame is a cartridge frame. */
uint16_t mod_frame(uint16_t fr) { return fr; }
const uint8_t *mod_spa_table(uint16_t spa) { return rom_ptr(SYM_SPAlist + spa); }
int mod_frame_pc(uint16_t fr) { (void)fr; return -1; }
int anims_mf(int pc, int cart) { (void)pc; return cart; }
int anims_mf_of(int pc) { (void)pc; return -1; }
/* mods/moves/moves.c: NHL 95's shot blocks. The cartridge has none. */
int moves_block_hold(struct SortObj *o) { (void)o; return 0; }
int moves_block_cpu(struct SortObj *o) { (void)o; return 0; }
void moves_block_try(struct SortObj *o) { (void)o; }
int moves_blocking(const struct SortObj *o) { (void)o; return 0; }
int moves_block_now(struct SortObj *o) { (void)o; return 0; }



/* mods/extrabuttons/padx.c: the extra buttons. The cartridge's pad has A, B, C and Start only */
void padx_input(int16_t d4, struct SortObj *o) { (void)d4; (void)o; }
/* mods/season/season_hooks.c: season mode's places for an extension (native/main.c sets the hook). The cartridge has no season mode. */
void (*season_ext_hook)(uint32_t routine, int at_return);
int (*season_open_hook)(int mode);
void (*season_over_hook)(int phase);
void season_save_reread(void) {}
int season_game(void) { return 0; }
int season_running(void) { return 0; }                            /* (a season game: never) */
void season_league_power_on(void) {}
uint32_t season_save_bytes(void) { return 0x8000u; }
uint32_t season_linedata(void) { return 0x7EF6u; }
void crowd_ice_fix(const uint8_t *from, const uint8_t *to) { (void)from; (void)to; }   /* (the cartridge's line 2) */
void pcs_bench_rows(const uint8_t *from, const uint8_t *to) { (void)from; (void)to; }  /* (one bench copy, the cartridge's) */
void pcs_bench_anim(void) {}
int pcs_bench_men(void) { return 0; }
const uint8_t *ice_full_header(uint32_t *gfx) { (void)gfx; return NULL; }   /* (the cartridge's crest) */
uint16_t ice_full_load(const uint8_t *h, uint32_t gfx, uint16_t start) { (void)h; (void)gfx; return start; }
void ice_full_rows(const uint8_t *h, const uint8_t *from, const uint8_t *to) { (void)h; (void)from; (void)to; }
uint32_t pcs_home_nib(void) { return 0; }
void ice_full_icon(uint32_t map, uint16_t printx, uint16_t printy) { (void)map; (void)printx; (void)printy; }

/* mods/nose4web/overtime/overtime.c: the cartridge's overtime, 5 on 5 (no NOSE4Web row, no league rule) */
int n4w_ot_fewer(void) { return 0; }
uint16_t n4w_ot_target(const struct Team *tm) { (void)tm; return 6; }
/* (mods/arenas/arenas.c: the cartridge's rink) */
const struct rink_size *arena_rink(void) { return 0; }
int arenas_bus(uint32_t addr, uint8_t *v) { (void)addr; (void)v; return 0; }
/* mods/fourlines/lines4.c: the Lines row's 4 lines. The VANILLA build never asks (src/rules.h LINES_EXT 0). */
const struct lines_ext lines4_ext = { 0 };

/* (mods/cpu/cpu.c: the cartridge's computer players) */
const struct cpu_ext *const cpu_ext = 0;
int cpu_bench_team, cpu_bench_seed;
size_t cpu_state_save(uint8_t *out) { memset(out, 0, CPU_STATE_SIZE); return CPU_STATE_SIZE; }
void cpu_state_load(const uint8_t *in) { (void)in; }
/* (mods/scorebox92/scorebox92.c, mods/scorebox92/host/scorebox92.c: the cartridge's score box) */
uint16_t sb92_load(uint16_t c) { return c; }
void sb92_draw(void) {}
int score92_logo(uint16_t team, uint8_t rgb[16 * 16 * 3]) { (void)team; memset(rgb, 0, 16 * 16 * 3); return -1; }
void score92_full_set(int on) { (void)on; }
void score92_present(const mdrt_vdp *v, uint32_t *pic, int w, int h, int pitch) { (void)v; (void)pic; (void)w; (void)h; (void)pitch; }

/* mods/pcsprites/pcsprites.c (RULE_PCSPRITES): the NHL 94 Genesis ROM's pcsprites mod. The cartridge's sprites, colours and tiles. */
const char *(*pcs_dir_hook)(int k);
const uint8_t *pcs_frames(int sc, uint16_t fr, uint16_t art_fr, uint16_t *pfr) { (void)sc; (void)fr; (void)art_fr; (void)pfr; return NULL; }
uint32_t pcs_piece_src(int sc, const uint8_t *piece) { (void)sc; (void)piece; return 0; }
void pcs_colours(void) {}
uint16_t pcs_load_home(uint32_t gfx, uint16_t start) { return DecompressGraphicsPlain(gfx, start); }
uint16_t pcs_load_fo(uint32_t tiles, uint16_t start) { return DecompressGraphicsPlain(tiles, start); }
uint16_t pcs_fo_tile(int man, uint16_t tile) { (void)man; return tile; }
const uint32_t *pcs_fo_crest(uint16_t *start) { (void)start; return NULL; }
const uint8_t *pcs_fo_face(uint16_t *start) { (void)start; return NULL; }
void pcs_fo_men(struct Vid *v) { (void)v; }
void pcs_crowd_reloaded(void) {}
const uint8_t *pcs_crowd_frames(int16_t fr) { (void)fr; return NULL; }
const uint8_t *pcs_far(uint32_t addr) { (void)addr; return NULL; }
int pcs_jerseys(int team, int away, const char **names, int max) { (void)team; (void)away; (void)names; (void)max; return 0; }
int pcs_jersey_skater(int team, int away, int k, uint32_t *out, int ow, int oh, uint32_t (*rgb)(uint16_t)) { (void)team; (void)away; (void)k; (void)out; (void)ow; (void)oh; (void)rgb; return -1; }
void pcs_jersey_picked(int side, int team, int k) { (void)side; (void)team; (void)k; }
const char *pcs_status(void) { return "not in this build"; }

/* mods/difficulty/difficulty.c (RULE_DIFFICULTY and the RULE_DF_* rows): the NHL 94 Genesis ROM's difficulty mod. The cartridge's
 * ratings (AttributeCalc: rating * 5 + the hot / cold part), checkagr's range base ($28 - the checker's aggression), no steps
 * in save RAM and no step on the user records. */
int16_t df_add(int16_t d3, const struct SortObj *o) { (void)o; return d3; }
uint8_t df_ref_base(const struct SortObj *a3) { return (uint8_t)(0x28 - a3->aggress); }
void df_game_start(void) {}
void df_game_end(void) {}
void df_rec_step(uint8_t *rec, int saves) { (void)rec; (void)saves; }
void df_rec_text(const uint8_t *row, int goals, uint32_t buf) { (void)row; (void)goals; (void)buf; }
int df_step(void) { return 0; }
