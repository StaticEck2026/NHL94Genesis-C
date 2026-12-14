/* The game's own way where an extension may give another (native/ext.h, docs/EXTENSIONS.md): the cartridge's. These are
 * the game side's answers (src/ asks them); native/ext_game.c has the window's. An extension that gives its own lists this
 * file in its EXT_OUT and defines them all. The VANILLA=1 build has these too (native/vanilla/mods.c has the rest of mods/'s). */
#include "game.h"
#include "rom.h"
#include "rules.h"
#include "symbols_gen.h"

#define NI __attribute__((no_instrument_function))   /* (a question, not one of the game's routines: lockstep follows none) */

#include "lines4.h"
const struct lines_ext *const lines_ext = &lines4_ext;    /* (src/rules.h: the Lines row's 4 lines, mods/fourlines/lines4.c; on() 0 the cartridge's;
                                                           *  the VANILLA build's never asked, native/vanilla/mods.c) */
const struct anims_ext *const anims_ext = 0;              /* (src/rules.h: no animations but the game's, mods/moves/anims.c) */
const struct rink_size *NI rink_size(void) { return arena_rink(); }   /* (src/rules.h: the cartridge's rink, or an old arena's shorter one) */

/* the rules an extension may play by (src/rules.h): none here */
int NI referee_on(void) { return 0; }
int NI pass_on(void) { return 0; }
int NI onetimer_on(void) { return 0; }
int NI stars_rule_on(void) { return 0; }
int NI cup_rule_on(void) { return 0; }
int NI celebrate_on(void) { return 0; }
int NI benchfall_on(void) { return 0; }
int NI faceoff_on(void) { return 0; }
int NI hats_rule_on(void) { return 0; }
int NI arena_anims_ext(void) { return 0; }
int NI crowd_box_dx(void) { return 0; }
int NI anthem_rule(void) { return 0; }

/* the cartridge's timing of its animations (spa_table: none of another's) */
const uint8_t *NI pc_timing_table(uint16_t spa) { (void)spa; return NULL; }

/* NHL 95 PC's face off. The cartridge's own assfaceoffpl, faceoffinput and Endfaceoff. */
int faceoff_pc_pl(struct SortObj *o) { (void)o; return 0; }
int faceoff_pc_input(uint16_t d1, struct SortObj *o) { (void)d1; (void)o; return 0; }
int faceoff_pc_drop(struct SortObj *puck) { (void)puck; return 0; }

/* NHL 95 PC's bench fall. The cartridge's own updateanim. */
int benchfall_anim(struct SortObj *o) { (void)o; return 0; }
int benchfall_pc(const struct SortObj *o) { (void)o; return 0; }
const int16_t *benchfall_pc_list(int left, int d) { (void)left; (void)d; return NULL; }

/* NHL 95 PC's referee in play. The cartridge has no referee on the ice. */
void referee_update(void) {}
int pencall_ready(void) { return 0; }
int referee_call_made(void) { return 0; }
void referee_cx(int16_t x, int16_t y, struct SortObj *o) { (void)x; (void)y; (void)o; }
void referee_puck(struct SortObj *puck) { (void)puck; }
int referee_get(struct referee_view *v) { (void)v; return 0; }
void referee_skate_start(struct SortObj *o, int16_t x, int16_t y) { (void)o; (void)x; (void)y; }
void referee_follow(struct SortObj *o) { (void)o; }
int referee_glide(struct SortObj *o) { (void)o; return 0; }
int referee_drop_at_dot(void) { return 0; }

/* the between-play pause, the announcer's wait, the anthem and the skate to the spots. The cartridge goes
 * straight back to the face off. */
void hold_for(int frames) { (void)frames; }
void hold_speech(int ev, struct Team *tm, int player, int a, int b) { if (pa_hook) pa_hook(ev, tm, player, a, b); }   /* (the voice only: no wait) */
void hold_anthem(int frames) { (void)frames; }
int hold_anthem_pending(void) { return 0; }
int hold_anthem_frames(int set, int home_art) { (void)set; (void)home_art; return 0; }
int hold_anthem_song(void) { return 0; }
int hold_nofade(void) { return 0; }
int hold_hats_out(void) { return 0; }
int hold_anthem_time(void) { return -1; }
int hold_anthem_ref(int *x, int *y, int *dir, int *moving) { (void)x; (void)y; (void)dir; (void)moving; return 0; }
void hold_siren(void) {}
void hold_goal_after_song(int frames, struct Team *tm, int player, int a1, int a2) { (void)frames; (void)tm; (void)player; (void)a1; (void)a2; }
void hold_skate_begin(void) {}
void hold_skate_arm(void) {}
void hold_skate_place(void) {}
void hold_skate_puck(int *x, int *y, int *pickup) { *x = *y = 0; *pickup = 0; }
int hold_skate_pstart(void) { return 0; }
int hold_skating(void) { return 0; }
int hold_skate_ref(void) { return -1; }
int hold_skate_carry(int *x, int *y) { (void)x; (void)y; return 0; }
int hold_skate_ref_pose(int own, int sx, int sy, int vx, int vy, struct hold_refpose *p) { (void)own; (void)sx; (void)sy; (void)vx; (void)vy; (void)p; return 0; }
int hold_skate_pending(void) { return 0; }
void hold_tick(void) {}
int hold_wait(void) { return 0; }
int hold_skip(uint16_t d1) { (void)d1; return 0; }
unsigned hold_skips(void) { return 0; }
void hold_replay(int end) { (void)end; }
void hold_reset(void) {}

/* NHL 96 Genesis's double minors. The cartridge's penalties are its Penaltylist's minutes, and a power
 * play goal lets out the first player in the box who is not matched (PenGoalStuff). */
uint8_t pen_minutes(uint16_t pen, uint8_t mins) { (void)pen; return mins; }
int32_t pen_goal_keep(const struct Team *tm, uint8_t box, uint16_t st) { (void)tm; (void)box; (void)st; return -1; }

/* the PC's moves (an extension's: the cartridge has none) */
int moves_fake_pc(uint16_t d1, struct SortObj *o) { (void)d1; (void)o; return 0; }
int moves_scatter(struct SortObj *o, struct SortObj *rcv) { (void)o; (void)rcv; return 0; }
int moves_pass_lane(const struct SortObj *p, const struct SortObj *o) { (void)p; (void)o; return 0; }
void pass_cpu_drop(struct SortObj *q) { (void)q; }   /* (src/rules.h: no NHL 95 PC drop pass here) */
void moves_scatter_pass(struct SortObj *o, struct SortObj *rcv) { (void)o; (void)rcv; }

/* NHL 95 PC's three stars. The cartridge has its "Stars of the Game" box at the final horn and nothing after. */
void (*stars_view_hook)(const struct stars_view *v);
void stars_begin(void) {}
void stars_tick(void) {}
int stars_on(void) { return 0; }
/* NHL 95 PC's passing. The cartridge's dopass, passtoa0, chk4pass and asspassrec are its own; puckglue counts the
 * completed pass and the boards end nothing. */
int pass_speed(const struct SortObj *o) { (void)o; return 0; }
int pass_cpu_scatter(struct SortObj *o) { (void)o; return 0; }
int pass_goalie(struct SortObj *o, struct SortObj *to) { (void)o; (void)to; return 0; }
int16_t pass_sound(int16_t snd) { return snd; }
int pass_toa0(struct SortObj *p, struct SortObj *o) { (void)p; (void)o; return 0; }
int chk4pass_pc(struct SortObj *o) { (void)o; return -1; }
int asspassrec_pc(struct SortObj *o) { (void)o; return 0; }
int pass_glue(void) { return 0; }
void pass_wall(void) {}
/* NHL 95 PC's one-timer. The cartridge's doinput, doinput_onetimer, the carrier's A and doshot are its own. */
int onetimer_input(uint16_t d1, struct SortObj *o) { (void)d1; (void)o; return 0; }
int onetimer_noswitch(uint16_t d1, struct SortObj *o) { (void)d1; (void)o; return 0; }
int onetimer_carrier_a(uint16_t d1, struct SortObj *o) { (void)d1; (void)o; return 0; }
int onetimer_shot(const struct SortObj *o) { (void)o; return 0; }
void onetimer_off(void) {}

/* NHL 95 PC's Stanley Cup presentation. The cartridge's winner skates to the middle with the cup (its assstanley). */
void cup_begin(struct SortObj *a3) { (void)a3; }
void cup_tick(void) {}
int cup_camera(void) { return 0; }
void cup_stanley(struct Team *tm, struct SortObj *o) { (void)tm; (void)o; }
void cup_score_spot(struct SortObj *o) { (void)o; }
void celebrate_drop(struct SortObj *o) { (void)o; }
void cup_end(void) {}
int cup_on(void) { return 0; }
int cup_presenter_pc(void) { return -1; }

/* other games' goalie saves. The cartridge's goaliesave makes every save, the goalie hops the boards in
 * his own, and every frame is a cartridge frame. */
int goalie_save(const struct PuckCross *pc, int16_t goalline, struct SortObj *gk) { (void)pc; (void)goalline; (void)gk; return 0; }
void goalie_tick(struct SortObj *o) { (void)o; }
void goalie_busy(struct SortObj *o) { (void)o; }
int goalie_kneehold(struct SortObj *o) { (void)o; return 0; }
int goalie_poke(struct SortObj *o) { (void)o; return 0; }
uint16_t goalie_wall_spa(const struct SortObj *o, uint16_t spa) { (void)o; return spa; }
