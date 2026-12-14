/* Game rules on the native side (src/rules.h): the catalogue the menu's Game rules page and the
 * command line work from, the rules of the next game, and the state part that keeps a game's
 * session (its rules, and its roster set: rosters.c). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native.h"
#include "rules.h"
#include "ext.h"

static const char *const off_on[2] = { "off", "on" };
static const char *const df_scale_names[2] = { "blended", "flat" };
static const char *const weight_names[3] = { "off", "on", "NOSE4Web" };   /* (RULE_WEIGHT_FIX: summed in full, or NOSE4Web's every check from 120) */
static const char *const weight_labels[3] = { "Off", "Sum in full", "From 120 (NOSE4Web)" };
static const char *const fight_names[4] = { "off", "NHLPA 93", "NHL 92", "hybrid" };   /* (fighting: mods/fight/fight.c) */
static const char *const view_names[2] = { "classic", "wide" };   /* (src/view.h: wide the picture alone, which 16:9 gives) */
static const char *const view_labels[2] = { "256 wide", "320 wide (the picture)" };
static const char *const fight_rating_names[2] = { "cartridge", "NHLPA 93 + NHL 96" };   /* (RULE_FIGHT_RATINGS: mods/fight/host/fightrate.c) */
static const char *const move95_names[2] = { "off", "NHL 95 Genesis" };   /* (NHL 95 Genesis's moves: mods/moves/moves.c; an extension may add choices) */
static const char *const shotblock_names[3] = { "off", "NHL 95 PC", "NHL 95 Genesis" };   /* (NHL 95's shot blocks: mods/moves/moves.c) */
static const char *const lines_names[2] = { "3 lines", "4 lines" };   /* (RULE_LINES: mods/fourlines/lines4.c) */
static const char *const score92_names[2] = { "cartridge", "NHL 92" };   /* (RULE_SCORE92: mods/scorebox92/scorebox92.c) */
static const char *const icecrest_names[4] = { "Upright", "Turned as arena", "Realistic", "Realistic + text" };   /* (RULE_ICECREST: mods/expansion/icefull.c) */
static const char *const pcsprites_names[2] = { "off", "on" };   /* (RULE_PCSPRITES: mods/pcsprites/pcsprites.c) */
static const char *const faceoff_pc_names[3] = { "cartridge", "PC jerseys", "PC jerseys, full-colour crest" };   /* (RULE_FACEOFF_PC: mods/pcsprites/pcsprites.c pcs_load_fo) */
static const char *const cpu_names[3] = { "Original", "Sharp", "Human-like" };   /* (RULE_CPU: mods/cpu/cpu.c; an extension may add a choice) */
/* NOSE4Web's number settings (src/rules.h RULE_N4W_*, src/rules.c n4w_number): choice 0 the cartridge's */
static const char *const n4w_hold[4] = { "2.3 s", "1.5 s", "3 s", "5 s" }, *const n4w_dive[3] = { "at once", "1 s", "2 s" };
static const char *const n4w_width[3] = { "36", "24", "48" }, *const n4w_out[4] = { "231", "245", "215", "200" }, *const n4w_line[3] = { "170", "200", "140" };
static const char *const n4w_drain[4] = { "33", "24", "48", "16" }, *const n4w_rest[3] = { "9", "6", "14" };
static const char *const n4w_cost[3] = { "5%", "2.5%", "nothing" }, *const n4w_push[2] = { "by energy", "same for all" };
static const char *const n4w_turn[3] = { "150", "225", "100" }, *const n4w_pen[5] = { "60 s", "45 s", "40 s", "30 s", "20 s" };
static const char *const n4w_box[4] = { "home 10 s, visitors 6 s", "6 s each", "8 s each", "10 s each" };
static const char *const n4w_hot[4] = { "-9 to 8", "-6 to 5", "-3 to 2", "-1 to 0" };
static const char *const n4w_delay[5] = { "17", "8 (sooner)", "12", "24", "34 (later)" }, *const n4w_drainyn[2] = { "yes", "no" };
static const char *const n4w_fric[4] = { "as the cartridge", "less far", "farther", "much farther" };
static const char *const n4w_weight[4] = { "140 lb", "150 lb", "160 lb", "170 lb" };
static const char *const n4w_ref[5] = { "as the cartridge", "very lenient", "lenient", "strict", "very strict" };
static const char *const n4w_delayed[2] = { "never", "as at any time" };
static const char *const n4w_inj[5] = { "as the cartridge", "never", "for the period", "for the game", "penalty, no injury" };
static const char *const n4w_hit[4] = { "nothing", "5% of full", "10%", "a third" }, *const n4w_holde[4] = { "nothing", "2.5% of full", "5%", "a sixth" };
static const char *const n4w_inst[3] = { "sometimes", "every fight", "never" }, *const n4w_flimit[4] = { "no limit", "one", "two", "three" };
static const char *const n4w_finj[4] = { "by checking", "twice as often", "always", "never" }, *const n4w_fsec[4] = { "5 minutes", "3 minutes", "2 minutes", "1 minute" };
static const char *const n4w_fmom[3] = { "as before", "+1 agility, speed", "+2 agility, speed" };
static const char *const n4w_ots[3] = { "5 on 5", "4 on 4", "3 on 3" }, *const n4w_otl[4] = { "10:00", "5:00", "3:00", "20:00" };
static const char *const ticker_names[2] = { "cartridge", "from the pregame" };   /* (RULE_TICKER_HL: mods/ticker/ticker.c) */
/* the difficulty ladder (RULE_DIFFICULTY, RULE_DF_*: mods/difficulty/difficulty.c) */
static const char *const df_names[12] = { "Original", "1 Human-like", "2", "3", "4", "5", "6 Pro", "7", "8", "9", "10 All-Star", "Custom" };
/* a Custom row: 0, +1 ... +10, then -10 ... -1 (left from 0 is -1) */
static const char *const df_values[21] = { "0", "+1", "+2", "+3", "+4", "+5", "+6", "+7", "+8", "+9", "+10",
                                            "-10", "-9", "-8", "-7", "-6", "-5", "-4", "-3", "-2", "-1" };

/* the rules (the numbers src/rules.h leaves free: an extension's, native/ext.h ext_rules) */
mdrt_sdl_option rule_options[RULE_COUNT] = {
    [RULE_WEIGHT_FIX] = { "rules.weight_fix", "Weight bug fix", 3, weight_names, weight_labels, 0, 0, 0, 0, NULL, NULL, NULL },
    [RULE_VIEW] = { "rules.view", "Rink view", 2, view_names, view_labels, 0, 0, 0, 0, NULL, NULL, NULL },
    /* the Sega CD's changes (the overlay's Game page: native/frontend.c) */
    [RULE_CD_SKATING] = { "rules.cd_skating", "Sega CD skating", 2, off_on, NULL, 0, 0, 0, 0, NULL, NULL, NULL },
    [RULE_CD_CORNERS] = { "rules.cd_corners", "Sega CD corner bounce", 2, off_on, NULL, 0, 0, 0, 0, NULL, NULL, NULL },
    [RULE_CD_PSBOX] = { "rules.cd_penalty_shot_box", "Sega CD penalty shot box", 2, off_on, NULL, 0, 0, 0, 0, NULL, NULL, NULL },
    [RULE_CD_PASSWORD] = { "rules.cd_password", "Sega CD playoff password", 2, off_on, NULL, 0, 0, 0, 0, NULL, NULL, NULL },
    [RULE_CD_CLEARSHOT] = { "rules.cd_clear_shots", "Sega CD shot data fix", 2, off_on, NULL, 0, 0, 0, 0, NULL, NULL, NULL },
    [RULE_CD_COLOURS] = { "rules.cd_colours", "Sega CD uniforms", 2, off_on, NULL, 0, 0, 0, 0, NULL, NULL, NULL },
    [RULE_CD_SOUNDS] = { "rules.cd_sounds", "Sega CD sound choices", 2, off_on, NULL, 0, 0, 0, 0, NULL, NULL, NULL },
    [RULE_CD_SONGS] = { "rules.cd_songs", "Sega CD song timing", 2, off_on, NULL, 0, 0, 0, 0, NULL, NULL, NULL },
    [RULE_CD_PERIOD_END] = { "rules.cd_period_end", "Sega CD period end", 2, off_on, NULL, 0, 0, 0, 0, NULL, NULL, NULL },
    [RULE_FIGHT] = { "rules.fighting", "Fighting", 4, fight_names, NULL, 0, 0, 0, 0, NULL, NULL, NULL },
    [RULE_FIGHT_RATINGS] = { "rules.fight_ratings", "Fight ratings", 2, fight_rating_names, NULL, 0, 0, 0, 0, NULL, NULL, NULL },
    [RULE_FAKESHOT] = { "rules.fake_shot", "Fake shot", 2, move95_names, NULL, 0, 0, 0, 0, NULL, NULL, NULL },
    [RULE_DROPPASS] = { "rules.drop_pass", "Drop pass", 2, move95_names, NULL, 0, 0, 0, 0, NULL, NULL, NULL },
    [RULE_SHOTBLOCK] = { "rules.shot_block", "Shot blocking", 3, shotblock_names, NULL, 0, 0, 0, 0, NULL, NULL, NULL },
    [RULE_LINES] = { "rules.lines", "Lines", 2, lines_names, NULL, 0, 0, 0, 0, NULL, NULL, NULL },
    [RULE_TICKER_HL] = { "rules.ticker_highlights", "Ticker highlights", 2, ticker_names, NULL, 0, 0, 0, 0, NULL, NULL, NULL },
    [RULE_PAD_EXTRA] = { "rules.extra_buttons", "Extra buttons", 2, off_on, NULL, 0, 0, 0, 0, NULL, NULL, NULL },
    [RULE_SEASON] = { "rules.season_mode", "Season mode", 2, off_on, NULL, 0, 0, 0, 0, NULL, NULL, NULL },
    [RULE_SCORE92] = { "rules.score_box", "Score box", 2, score92_names, NULL, 0, 0, 0, 0, NULL, NULL, NULL },
    [RULE_PCSPRITES] = { "rules.pc_sprites", "PC player sprites", 2, pcsprites_names, NULL, 0, 0, 0, 0, NULL, NULL, NULL },
    [RULE_BENCHSTAFF] = { "rules.bench_staff", "Coach and backup goalie", 2, off_on, NULL, 0, 0, 0, 0, NULL, NULL, NULL },
    [RULE_FACEOFF_PC] = { "rules.faceoff_pc", "Face-off close-up", 3, faceoff_pc_names, NULL, 0, 0, 0, 0, NULL, NULL, NULL },
    [RULE_PENNAME] = { "rules.pen_name", "Long names fit the penalty line and goal box", 2, off_on, NULL, 0, 0, 0, 0, NULL, NULL, NULL },
    [RULE_FADEHOLD] = { "rules.fade_hold", "Black until the face-off is drawn", 2, off_on, NULL, 0, 0, 0, 0, NULL, NULL, NULL },
    [RULE_MATCHUPSYNC] = { "rules.matchup_sync", "Matchup pictures without colour flashes", 2, off_on, NULL, 0, 0, 0, 0, NULL, NULL, NULL },
    [RULE_ICECREST] = { "rules.ice_crest", "Centre ice crest", 4, icecrest_names, NULL, 0, 0, 0, 0, NULL, NULL, NULL },
    [RULE_CPU] = { "rules.cpu_opponent", "CPU opponent", 3, cpu_names, NULL, 0, 0, 0, 0, NULL, NULL, NULL },
    /* the difficulty ladder (mods/difficulty/difficulty.c): the Custom rows count only while Difficulty is Custom */
    [RULE_DIFFICULTY] = { "rules.difficulty", "Difficulty", 12, df_names, NULL, 0, 0, 0, 0, NULL, NULL, NULL },
    [RULE_DF_CATCHUP] = { "rules.df_catchup", "Catch-up", 2, off_on, NULL, 0, 0, 0, 0, NULL, NULL, NULL },
    [RULE_DF_AUTO] = { "rules.df_auto", "Auto level", 2, off_on, NULL, 0, 0, 0, 0, NULL, NULL, NULL },
    [RULE_DF_REF] = { "rules.df_ref", "Referee leans", 2, off_on, NULL, 0, 0, 0, 0, NULL, NULL, NULL },
    [RULE_DF_SCALE] = { "rules.df_scale", "Custom scaling", 2, df_scale_names, NULL, 0, 0, 0, 0, NULL, NULL, NULL },
    [RULE_DF_CUSTOM0 + 0] = { "rules.df_custom_cpu_offence", "CPU offence", 21, df_values, NULL, 0, 0, 0, 0, NULL, NULL, NULL },
    [RULE_DF_CUSTOM0 + 1] = { "rules.df_custom_cpu_defence", "CPU defence", 21, df_values, NULL, 0, 0, 0, 0, NULL, NULL, NULL },
    [RULE_DF_CUSTOM0 + 2] = { "rules.df_custom_cpu_goalie", "CPU goalie", 21, df_values, NULL, 0, 0, 0, 0, NULL, NULL, NULL },
    [RULE_DF_CUSTOM0 + 3] = { "rules.df_custom_cpu_speed", "CPU speed", 21, df_values, NULL, 0, 0, 0, 0, NULL, NULL, NULL },
    [RULE_DF_CUSTOM0 + 4] = { "rules.df_custom_your_offence", "Your offence", 21, df_values, NULL, 0, 0, 0, 0, NULL, NULL, NULL },
    [RULE_DF_CUSTOM0 + 5] = { "rules.df_custom_your_defence", "Your defence", 21, df_values, NULL, 0, 0, 0, 0, NULL, NULL, NULL },
    [RULE_DF_CUSTOM0 + 6] = { "rules.df_custom_your_goalie", "Your goalie", 21, df_values, NULL, 0, 0, 0, 0, NULL, NULL, NULL },
    [RULE_DF_CUSTOM0 + 7] = { "rules.df_custom_your_speed", "Your speed", 21, df_values, NULL, 0, 0, 0, 0, NULL, NULL, NULL },
    [RULE_DF_CUSTOM0 + 8] = { "rules.df_custom_cpu_shoots", "CPU shoots more", 21, df_values, NULL, 0, 0, 0, 0, NULL, NULL, NULL },
    [RULE_DF_CUSTOM0 + 9] = { "rules.df_custom_cpu_hits", "CPU hits more", 21, df_values, NULL, 0, 0, 0, 0, NULL, NULL, NULL },
    [RULE_DF_CUSTOM0 + 10] = { "rules.df_custom_cpu_reacts", "CPU reacts quicker", 21, df_values, NULL, 0, 0, 0, 0, NULL, NULL, NULL },
    [RULE_DF_CUSTOM0 + 11] = { "rules.df_custom_cpu_stars", "CPU rides its stars", 21, df_values, NULL, 0, 0, 0, 0, NULL, NULL, NULL },
    [RULE_DF_RATE0 + 0] = { "rules.df_rate_cpu_agility", "CPU agility", 21, df_values, NULL, 0, 0, 0, 0, NULL, NULL, NULL },
    [RULE_DF_RATE0 + 1] = { "rules.df_rate_cpu_speed", "CPU speed", 21, df_values, NULL, 0, 0, 0, 0, NULL, NULL, NULL },
    [RULE_DF_RATE0 + 2] = { "rules.df_rate_cpu_off_aware", "CPU offensive awareness", 21, df_values, NULL, 0, 0, 0, 0, NULL, NULL, NULL },
    [RULE_DF_RATE0 + 3] = { "rules.df_rate_cpu_def_aware", "CPU defensive awareness", 21, df_values, NULL, 0, 0, 0, 0, NULL, NULL, NULL },
    [RULE_DF_RATE0 + 4] = { "rules.df_rate_cpu_shot_power", "CPU shot power", 21, df_values, NULL, 0, 0, 0, 0, NULL, NULL, NULL },
    [RULE_DF_RATE0 + 5] = { "rules.df_rate_cpu_checking", "CPU checking", 21, df_values, NULL, 0, 0, 0, 0, NULL, NULL, NULL },
    [RULE_DF_RATE0 + 6] = { "rules.df_rate_cpu_stickhandling", "CPU stickhandling", 21, df_values, NULL, 0, 0, 0, 0, NULL, NULL, NULL },
    [RULE_DF_RATE0 + 7] = { "rules.df_rate_cpu_shot_accuracy", "CPU shot accuracy", 21, df_values, NULL, 0, 0, 0, 0, NULL, NULL, NULL },
    [RULE_DF_RATE0 + 8] = { "rules.df_rate_cpu_endurance", "CPU endurance", 21, df_values, NULL, 0, 0, 0, 0, NULL, NULL, NULL },
    [RULE_DF_RATE0 + 9] = { "rules.df_rate_cpu_shoot_pass", "CPU shoot / pass", 21, df_values, NULL, 0, 0, 0, 0, NULL, NULL, NULL },
    [RULE_DF_RATE0 + 10] = { "rules.df_rate_cpu_passing", "CPU passing", 21, df_values, NULL, 0, 0, 0, 0, NULL, NULL, NULL },
    [RULE_DF_RATE0 + 11] = { "rules.df_rate_your_agility", "Your agility", 21, df_values, NULL, 0, 0, 0, 0, NULL, NULL, NULL },
    [RULE_DF_RATE0 + 12] = { "rules.df_rate_your_speed", "Your speed", 21, df_values, NULL, 0, 0, 0, 0, NULL, NULL, NULL },
    [RULE_DF_RATE0 + 13] = { "rules.df_rate_your_off_aware", "Your offensive awareness", 21, df_values, NULL, 0, 0, 0, 0, NULL, NULL, NULL },
    [RULE_DF_RATE0 + 14] = { "rules.df_rate_your_def_aware", "Your defensive awareness", 21, df_values, NULL, 0, 0, 0, 0, NULL, NULL, NULL },
    [RULE_DF_RATE0 + 15] = { "rules.df_rate_your_shot_power", "Your shot power", 21, df_values, NULL, 0, 0, 0, 0, NULL, NULL, NULL },
    [RULE_DF_RATE0 + 16] = { "rules.df_rate_your_checking", "Your checking", 21, df_values, NULL, 0, 0, 0, 0, NULL, NULL, NULL },
    [RULE_DF_RATE0 + 17] = { "rules.df_rate_your_stickhandling", "Your stickhandling", 21, df_values, NULL, 0, 0, 0, 0, NULL, NULL, NULL },
    [RULE_DF_RATE0 + 18] = { "rules.df_rate_your_shot_accuracy", "Your shot accuracy", 21, df_values, NULL, 0, 0, 0, 0, NULL, NULL, NULL },
    [RULE_DF_RATE0 + 19] = { "rules.df_rate_your_endurance", "Your endurance", 21, df_values, NULL, 0, 0, 0, 0, NULL, NULL, NULL },
    [RULE_DF_RATE0 + 20] = { "rules.df_rate_your_shoot_pass", "Your shoot / pass", 21, df_values, NULL, 0, 0, 0, 0, NULL, NULL, NULL },
    [RULE_DF_RATE0 + 21] = { "rules.df_rate_your_passing", "Your passing", 21, df_values, NULL, 0, 0, 0, 0, NULL, NULL, NULL },
    /* the NOSE4Web fixes (src/rules.h FIX_x): one bit a fix, a number 0-255 a byte in settings.ini */
    [RULE_FIXES_1] = { "rules.fixes_1", "Fixes 1", 0, NULL, NULL, 0, 255, 1, 0, NULL, NULL, NULL },
    [RULE_FIXES_2] = { "rules.fixes_2", "Fixes 2", 0, NULL, NULL, 0, 255, 1, 0, NULL, NULL, NULL },
    [RULE_FIXES_3] = { "rules.fixes_3", "Fixes 3", 0, NULL, NULL, 0, 255, 1, 0, NULL, NULL, NULL },
    [RULE_FIXES_4] = { "rules.fixes_4", "Fixes 4", 0, NULL, NULL, 0, 255, 1, 0, NULL, NULL, NULL },
    [RULE_ARENAS] = { "rules.arena_rinks", "Arena rinks", 2, off_on, NULL, 0, 0, 0, 0, NULL, NULL, NULL },
    [RULE_N4W_GOALIE_HOLD] = { "rules.n4w_goalie_hold", "Goalie hold", 4, n4w_hold, NULL, 0, 0, 0, 0, NULL, NULL, NULL },
    [RULE_N4W_GOALIE_DIVE] = { "rules.n4w_goalie_dive", "Goalie dive hold", 3, n4w_dive, NULL, 0, 0, 0, 0, NULL, NULL, NULL },
    [RULE_N4W_GOALIE_WIDTH] = { "rules.n4w_goalie_width", "Pad goalie width", 3, n4w_width, NULL, 0, 0, 0, 0, NULL, NULL, NULL },
    [RULE_N4W_GOALIE_OUT] = { "rules.n4w_goalie_out", "Pad goalie out", 4, n4w_out, NULL, 0, 0, 0, 0, NULL, NULL, NULL },
    [RULE_N4W_GOALIE_LINE] = { "rules.n4w_goalie_line", "Pad goalie carry", 3, n4w_line, NULL, 0, 0, 0, 0, NULL, NULL, NULL },
    [RULE_N4W_DRAIN] = { "rules.n4w_drain", "Tiring", 4, n4w_drain, NULL, 0, 0, 0, 0, NULL, NULL, NULL },
    [RULE_N4W_RECOVERY] = { "rules.n4w_recovery", "Bench rest", 3, n4w_rest, NULL, 0, 0, 0, 0, NULL, NULL, NULL },
    [RULE_N4W_BURST_COST] = { "rules.n4w_burst_cost", "Burst cost", 3, n4w_cost, NULL, 0, 0, 0, 0, NULL, NULL, NULL },
    [RULE_N4W_BURST_PUSH] = { "rules.n4w_burst_push", "Burst push", 2, n4w_push, NULL, 0, 0, 0, 0, NULL, NULL, NULL },
    [RULE_N4W_TURN] = { "rules.n4w_turn", "Turning", 3, n4w_turn, NULL, 0, 0, 0, 0, NULL, NULL, NULL },
    [RULE_N4W_PENALTY_SECONDS] = { "rules.n4w_penalty_seconds", "Penalty minute", 5, n4w_pen, NULL, 0, 0, 0, 0, NULL, NULL, NULL },
    [RULE_N4W_LINE_BOX] = { "rules.n4w_line_box", "Line change box", 4, n4w_box, NULL, 0, 0, 0, 0, NULL, NULL, NULL },
    [RULE_N4W_HOT_COLD] = { "rules.n4w_hot_cold", "Hot and cold", 4, n4w_hot, NULL, 0, 0, 0, 0, NULL, NULL, NULL },
    [RULE_N4W_GOALIE_DELAY] = { "rules.n4w_goalie_delay", "Goalie control delay", 5, n4w_delay, NULL, 0, 0, 0, 0, NULL, NULL, NULL },
    [RULE_N4W_STAMINA] = { "rules.n4w_stamina", "Unlimited stamina", 2, off_on, NULL, 0, 0, 0, 0, NULL, NULL, NULL },
    [RULE_N4W_SKATE_DRAIN] = { "rules.n4w_skate_drain", "Skating costs energy", 2, n4w_drainyn, NULL, 0, 0, 0, 0, NULL, NULL, NULL },
    [RULE_N4W_PUCK_FRICTION] = { "rules.n4w_puck_friction", "Puck friction", 4, n4w_fric, NULL, 0, 0, 0, 0, NULL, NULL, NULL },
    [RULE_N4W_BASE_WEIGHT] = { "rules.n4w_base_weight", "Base weight", 4, n4w_weight, NULL, 0, 0, 0, 0, NULL, NULL, NULL },
    [RULE_N4W_REFEREES] = { "rules.n4w_referees", "Referees", 5, n4w_ref, NULL, 0, 0, 0, 0, NULL, NULL, NULL },
    [RULE_N4W_DELAYED_CALLS] = { "rules.n4w_delayed_calls", "Calls on a delayed penalty", 2, n4w_delayed, NULL, 0, 0, 0, 0, NULL, NULL, NULL },
    [RULE_N4W_SHOOTOUT_SC1] = { "rules.n4w_shootout_sc1", "Shootout shooters from Sc1", 2, off_on, NULL, 0, 0, 0, 0, NULL, NULL, NULL },
    [RULE_N4W_HIT_ENERGY] = { "rules.n4w_hit_energy", "Energy lost to a knockdown", 4, n4w_hit, NULL, 0, 0, 0, 0, NULL, NULL, NULL },
    [RULE_N4W_HOLD_ENERGY] = { "rules.n4w_hold_energy", "Energy lost to a hold", 4, n4w_holde, NULL, 0, 0, 0, 0, NULL, NULL, NULL },
    [RULE_N4W_INJURIES] = { "rules.n4w_injuries", "Injuries", 5, n4w_inj, NULL, 0, 0, 0, 0, NULL, NULL, NULL },
    [RULE_N4W_RESTED_LINES] = { "rules.n4w_rested_lines", "Computer's most rested line", 2, off_on, NULL, 0, 0, 0, 0, NULL, NULL, NULL },
    [RULE_N4W_CLUTCH] = { "rules.n4w_clutch", "Clutch time", 2, off_on, NULL, 0, 0, 0, 0, NULL, NULL, NULL },
    [RULE_N4W_CHOPPY_ICE] = { "rules.n4w_choppy_ice", "Choppy ice", 2, off_on, NULL, 0, 0, 0, 0, NULL, NULL, NULL },
    [RULE_N4W_REAL_TIME] = { "rules.n4w_real_time", "Real-time clock", 2, off_on, NULL, 0, 0, 0, 0, NULL, NULL, NULL },
    [RULE_N4W_INSTIGATOR] = { "rules.n4w_instigator", "Instigator minor", 3, n4w_inst, NULL, 0, 0, 0, 0, NULL, NULL, NULL },
    [RULE_N4W_FIGHT_LIMIT] = { "rules.n4w_fight_limit", "Fights a game", 4, n4w_flimit, NULL, 0, 0, 0, 0, NULL, NULL, NULL },
    [RULE_N4W_FIGHT_INJURIES] = { "rules.n4w_fight_injuries", "Fight loser hurt", 4, n4w_finj, NULL, 0, 0, 0, 0, NULL, NULL, NULL },
    [RULE_N4W_FIGHT_SECONDS] = { "rules.n4w_fight_seconds", "Fighters sit", 4, n4w_fsec, NULL, 0, 0, 0, 0, NULL, NULL, NULL },
    [RULE_N4W_FIGHTS_FOUR] = { "rules.n4w_fights_four", "Fights 4 on 4", 2, off_on, NULL, 0, 0, 0, 0, NULL, NULL, NULL },
    [RULE_N4W_FIGHT_MOMENTUM] = { "rules.n4w_fight_momentum", "Fight momentum", 3, n4w_fmom, NULL, 0, 0, 0, 0, NULL, NULL, NULL },
    [RULE_N4W_INJURY_NAMES] = { "rules.n4w_injury_names", "Injury penalty names", 2, off_on, NULL, 0, 0, 0, 0, NULL, NULL, NULL },
    [RULE_N4W_SHOOTOUT_INJ] = { "rules.n4w_shootout_injured", "Injured sit out the shootout", 2, off_on, NULL, 0, 0, 0, 0, NULL, NULL, NULL },
    [RULE_N4W_OT_SKATERS] = { "rules.n4w_ot_skaters", "Overtime skaters", 3, n4w_ots, NULL, 0, 0, 0, 0, NULL, NULL, NULL },
    [RULE_N4W_OT_LENGTH] = { "rules.n4w_ot_length", "Regular season overtime", 4, n4w_otl, NULL, 0, 0, 0, 0, NULL, NULL, NULL },
    /* (no row: the roster set's format.ini overtime_skaters, native/frontend.c roster_rows) */
    [RULE_LEAGUE_OT] = { "rules.league_ot", "League's overtime skaters", 3, n4w_ots, NULL, 0, 0, 0, 0, NULL, NULL, NULL },
};

/* the extension's rules put in their slots, once (native/ext.h: none in this game's own build) */
static void catalogue(void)
{
    static int done;
    if (done) return;
    done = 1;
    ext_rules(rule_options, RULE_COUNT);
}

/* a choice's value: its number, or (a list's) its index */
static int value_of(int rule, int choice) { return rule_options[rule].numbers ? rule_options[rule].numbers[choice] : choice; }

/* a value the rule takes, or -1 */
static int valid(int rule, long v)
{
    catalogue();
    const mdrt_sdl_option *op = &rule_options[rule];
    if (!op->key) return v == 0 ? 0 : -1;                 /* (a free slot: the original's 0 only) */
    if (op->numbers || !op->count) return v >= op->min && v <= op->max ? (int)v : -1;   /* (count 0: a number, the fixes' bytes) */
    return v >= 0 && v < op->count ? (int)v : -1;
}

/* the options kept in settings.ini: the roster set (chosen on the overlay's Game page), then the rules
 * (the Game page's rows set them), then Game Speed (Smooth, the default, has no row: Original, the
 * cartridge's slowdown, is settings.ini's game.speed = original or --speed). Speed is a host setting,
 * not a game rule: Classic hashes stay the same. */
enum { P_ROSTERS, P_RULES };
#define P_SPEED (P_RULES + RULE_COUNT)
mdrt_sdl_option rule_page[P_SPEED + 1];
static const char *const speed_names[] = { "smooth", "original" };
static const char *const speed_labels[] = { "Smooth", "Original" };

static void page_init(void)
{
    const char *const *names, *const *labels;
    if (rule_page[0].key) return;
    catalogue();
    int n = rosters_list(&names, &labels);
    if (n > 64) n = 64;                                   /* (the cartridge's, the built-in ones, then the folders of rosters/: the Game page's Rosters row shows 64) */
    rule_page[P_ROSTERS] = (mdrt_sdl_option){ "rules.rosters", "Rosters", n, names, labels, 0, 0, 0, 0, NULL, NULL, NULL };
    memcpy(rule_page + P_RULES, rule_options, sizeof rule_options);
    rule_page[P_SPEED] = (mdrt_sdl_option){ "game.speed", "Game Speed", 2, speed_names, speed_labels, 0, 0, 0, 0, NULL, NULL, NULL };
}

const mdrt_sdl_option *rules_page(int *count)
{
    page_init();
    *count = P_SPEED + 1;
    return rule_page;
}

/* a rule changed: nothing else follows it */
int rules_page_changed(int which, int *values, void *user)
{
    (void)which; (void)values; (void)user;
    return 0;
}

/* in a session (the window's thread, while it lasts): the host's choices, which the game plays by */
int rules_page_session(int *values, void *user)
{
    uint8_t v[RULE_COUNT];
    int sent, host;
    if (!native_net_session(v, &sent, &host)) return 0;
    int k = host ? values[P_ROSTERS] : sent ? rosters_session_entry() : 0;   /* (the host: its own choice, which was sent) */
    if (k < 0) return 0;                                  /* (not listed yet: asked again) */
    if (k >= rule_page[P_ROSTERS].count) rule_page[P_ROSTERS].count = k + 1;
    values[P_ROSTERS] = k;
    for (int i = 0; i < RULE_COUNT; i++) values[P_RULES + i] = v[i];
    return 1;
}

void rules_page_use(const int *values, void *user)
{
    char dir[600];
    rosters_next(rosters_list_dir(values[P_ROSTERS], dir, sizeof dir));   /* (NULL: the cartridge's) */
    rules_next(values + P_RULES, user);
    clock_set_original(values[P_SPEED]);
    native_net_identity("");                              /* (the session's identity follows Game Speed) */
}

static uint8_t next[RULE_COUNT] = RULES_CLASSIC;   /* the rules of the next game */

/* the platform's values: a number rule's number, a list's index (one out of range: Classic) */
void rules_next(const int *values, void *user)
{
    (void)user;
    for (int i = 0; i < RULE_COUNT; i++) next[i] = (uint8_t)(valid(i, values[i]) < 0 ? rule_classic[i] : values[i]);
    if (!native_net_on()) ext_rules_now(rules, next);    /* (an extension's stoppage waits only time the face off: a change counts at once when playing alone) */
}

/* the Widescreen setting at 16:9: the rink's picture is the wide view's (320, RULE_VIEW 1), so the game fills the
 * screen. The picture alone: the game plays by the cartridge's 256 (src/view.h), unless the rule itself asks for wide
 * play (2), which 16:9 leaves as it is. Not a rule of its own: a session draws wide when any of its machines is 16:9
 * (native_net_settings sends it), a check by Classic */
static volatile int widescreen;
void rules_widescreen(int on) { widescreen = on; }
int rules_widescreen_on(void) { return widescreen; }

/* season mode's art and pictures are NHL 95's, read from the player's NHL 95 Genesis image (rom95g.c): without one the season
 * screens would read past the ROM, so the rule stays off and the Game page's row says why (rules_season_no_rom) */
extern int rom95g_have(void) __attribute__((weak));
volatile int rules_season_no_rom;
static int ice_rule(void) { return rules[RULE_ICECREST]; }

void rules_power_on(void)
{
    memcpy(rules, next, sizeof rules);
    rosters_ice_rule = ice_rule;
    if (rules[RULE_SEASON] && !(rom95g_have && rom95g_have())) {
        rules[RULE_SEASON] = 0;
        rules_season_no_rom = 1;
        fprintf(stderr, "season mode: no NHL 95 Genesis ROM beside the program (or NHL95G_ROM), so it is off\n");
    }
    if ((widescreen || ext_square()) && !native_net_on() && !rules[RULE_VIEW]) rules[RULE_VIEW] = 1;   /* (square pixels: the 4:3 picture is the 320 rink too, square.h) */   /* (in a session the host's settings say it) */
}

void rules_next_get(uint8_t *v) { memcpy(v, next, sizeof next); }

void rules_next_send(uint8_t *v)
{
    rules_next_get(v);
    if ((widescreen || ext_square()) && !v[RULE_VIEW]) v[RULE_VIEW] = 1;   /* (the wide picture) */
}

int rules_next_set(const uint8_t *v, int count)
{
    uint8_t x[RULE_COUNT];
    if (count > RULE_COUNT) return -1;                    /* (a build with more rules: not this one) */
    memcpy(x, rule_classic, sizeof x);
    for (int i = 0; i < count; i++) {
        if (valid(i, v[i]) < 0) return -1;
        x[i] = v[i];
    }
    memcpy(next, x, sizeof next);
    return 0;
}

int rules_classic(void) { return !memcmp(next, rule_classic, sizeof next); }

/* names[0..count) joined with ", " into out */
static void joined(char *out, size_t size, const char *const *names, int count)
{
    size_t at = 0;
    out[0] = 0;
    for (int k = 0; k < count && at < size; k++) at += (size_t)snprintf(out + at, size - at, "%s%s", k ? ", " : "", names[k]);
}

/* NAME=VALUE: the rule's key with or without "rules.", the value's name or its number (a number
 * rule's list index).
 * NULL, or what is wrong (for the player: the names and numbers it takes) */
const char *rules_arg(const char *arg)
{
    static char why[400];
    char list[300];
    const char *eq = strchr(arg, '=');
    if (!eq) return "a rule is NAME=VALUE";
    size_t n = (size_t)(eq - arg);
    catalogue();
    for (int i = 0; i < RULE_COUNT; i++) {
        const mdrt_sdl_option *op = &rule_options[i];
        if (!op->key) continue;                           /* (a free slot) */
        const char *key = op->key, *bare = strchr(key, '.') + 1;
        if (!((strlen(key) == n && !strncmp(arg, key, n)) || (strlen(bare) == n && !strncmp(arg, bare, n)))) continue;
        for (int v = 0; v < op->count; v++)
            if (!strcmp(eq + 1, op->names[v])) { next[i] = (uint8_t)value_of(i, v); return NULL; }
        char *end;
        long v = strtol(eq + 1, &end, 10);
        if (end != eq + 1 && !*end && valid(i, v) >= 0) { next[i] = (uint8_t)v; return NULL; }
        joined(list, sizeof list, op->names, op->count);
        if (!op->count) snprintf(why, sizeof why, "%s takes %d to %d", bare, op->min, op->max);
        else if (op->numbers) snprintf(why, sizeof why, "%s takes %s, or %d to %d%s", bare, list, op->min, op->max, op->unit);
        else snprintf(why, sizeof why, "%s takes %s (or 0 to %d)", bare, list, op->count - 1);
        return why;
    }
    const char *bares[RULE_COUNT];
    int nb = 0;
    for (int i = 0; i < RULE_COUNT; i++) if (rule_options[i].key) bares[nb++] = strchr(rule_options[i].key, '.') + 1;
    joined(list, sizeof list, bares, nb);
    snprintf(why, sizeof why, "no such rule (the rules: %s)", list);
    return why;
}

/* the state's part, the game's session: a version, the rules' count, each rule's value (a state
 * from a build with fewer rules leaves the rest Classic; one with more is not this build's), then
 * the roster set: its checksum (8 bytes, 0 the cartridge's) and folder (a length byte, the name;
 * none in a netplay session, whose states stay in memory and whose hash the peers compare), then
 * NHL 95 Genesis's moves' MOVES_STATE_SIZE (mods/moves/moves.c), the extra buttons' PADX_STATE_SIZE (mods/extrabuttons/padx.c), the Lines row's
 * LINES4_STATE_SIZE (mods/fourlines/lines4.c), the CPU opponent's CPU_STATE_SIZE (mods/cpu/cpu.c), then an extension's part (native/ext.h
 * ext_state_save: its length in two bytes, high first, then its bytes; 0 without one). The roster set's tables are in the ROM the
 * state's RAM points into, so a state loads with its own roster set or not at all.
 * Version 25 is that; 24 is it without the CPU opponent's part (afresh, or an extension's older part has it); 23 is it without the
 * lines' part (afresh); 22 is it without the extra buttons' part (none pressed). Versions 6 to 21 kept more parts here, the extension's now (native/ext.h ext_state_old: this game skips them),
 * between the folder and the extension's part: (version 6 on) the referee's (OLD_REF_SIZE), (7) the pause's OLD_HOLD_SIZE, (8) the
 * goal siren's OLD_SIREN_SIZE, (9) the moves', (13) the referee's walk (OLD_WALK_SIZE, with the announcer's from 16), (15) the
 * goalie's OLD_GOALIE_SIZE, (18) the one-timer's OLD_PASS_SIZE; versions 19 and 20 then OLD_LINES_SIZE bytes of a lines part,
 * taken out in 21 (skipped: an extension's lines start afresh); version 20 on the extension's part (before it: none, it starts
 * afresh). Their Fake shot and Drop pass had 1 for NHL 95 PC's, 2 for NHL 95 Genesis's (swapped as they load). Version 13 is that
 * with RULE_VIEW's 1 the wide view played by (a RULE_VIEW of 1 or 2, the "wide play" taken out on 2026-12-04, loads as the wide
 * picture alone); version 8 is it without the moves (none then). Version 4 (before the game's own extras were taken out) held
 * 24 rules and 64 bytes of plus/minus stats; it loads when those extras are at their original values (OLD4: each old rule's
 * place now, or -1 and the original value it needs). */
#define STATE_VERSION 25
#define OLD4_COUNT 24
#define OLD_LINES_SIZE 16                                 /* (versions 19 and 20: a lines part, taken out) */
#define OLD_HOLD_SIZE 372                                 /* (versions 7 to 21: the pause's part, with the face off's held back assignments) */
#define OLD_SIREN_SIZE 3
#define OLD_GOALIE_SIZE 4
#define OLD_PASS_SIZE 1
static const struct { int8_t now; uint8_t classic; } old4[OLD4_COUNT] = {
    [0] = { -1, 0 }, [1] = { -1, 10 }, [2] = { RULE_WEIGHT_FIX, 0 }, [3] = { -1, 0 }, [4] = { -1, 0 },
    [5] = { -1, 100 }, [6] = { -1, 100 }, [7] = { -1, 100 }, [8] = { -1, 100 }, [9] = { -1, 100 },
    [10] = { -1, 100 }, [11] = { -1, 0 }, [12] = { -1, 100 }, [13] = { -1, 100 }, [14] = { RULE_VIEW, 0 },
    [15] = { RULE_CD_SKATING, 0 }, [16] = { RULE_CD_CORNERS, 0 }, [17] = { RULE_CD_PSBOX, 0 },
    [18] = { RULE_CD_PASSWORD, 0 }, [19] = { RULE_CD_CLEARSHOT, 0 }, [20] = { RULE_CD_COLOURS, 0 },
    [21] = { RULE_CD_SOUNDS, 0 }, [22] = { RULE_CD_SONGS, 0 }, [23] = { RULE_CD_PERIOD_END, 0 },
};

size_t rules_state_save(void *user, uint8_t *out)
{
    (void)user;
    const char *dir = native_net_on() ? "" : rosters_dir();   /* (netplay: the folder is the player's own, not the game's: the checksum says) */
    size_t n = strlen(dir) > 255 ? 255 : strlen(dir), at = 2 + RULE_COUNT;
    if (out) {
        uint64_t h = rosters_hash();
        out[0] = STATE_VERSION;
        out[1] = RULE_COUNT;
        memcpy(out + 2, rules, RULE_COUNT);
        for (int k = 0; k < 8; k++) out[at + k] = (uint8_t)(h >> (56 - 8 * k));
        out[at + 8] = (uint8_t)n;
        memcpy(out + at + 9, dir, n);
        moves_state_save(out + at + 9 + n);
        padx_state_save(out + at + 9 + n + MOVES_STATE_SIZE);
        lines4_state_save(out + at + 9 + n + MOVES_STATE_SIZE + PADX_STATE_SIZE);
        cpu_state_save(out + at + 9 + n + MOVES_STATE_SIZE + PADX_STATE_SIZE + LINES4_STATE_SIZE);
    }
    size_t e = at + 9 + n + MOVES_STATE_SIZE + PADX_STATE_SIZE + LINES4_STATE_SIZE + CPU_STATE_SIZE;
    size_t x = ext_state_save(NULL);                      /* (an extension's part: native/ext.h) */
    if (x > 0xFFFF) x = 0;
    if (out) {
        out[e] = (uint8_t)(x >> 8);
        out[e + 1] = (uint8_t)x;
        if (x) ext_state_save(out + e + 2);
    }
    return e + 2 + x;
}

/* the referee's part of an older version's state (6 to 9: before his skating; 10: before his fight watch; 11: before his penalty
 * call; 12 to 16: before his picture; 17 to 21: 43 bytes), the walk's (13 to 15: the referee's walk; 16 to 21: and the announcer's
 * last penalty's team) */
static size_t old_ref_size(int v) { return v >= 22 ? 0 : v >= 17 ? 43 : v >= 12 ? 38 : v == 11 ? 33 : v == 10 ? 29 : v >= 6 ? 22 : 0; }
static size_t old_walk_size(int v) { return v >= 22 ? 0 : v >= 16 ? 10 : v >= 13 ? 9 : 0; }
/* an older version's parts that are an extension's now (from the folder's end: ext_state_old), and where the moves' part is in them */
static size_t old_size(int v)
{
    if (v >= 22) return 0;
    return old_ref_size(v) + (v >= 7 ? OLD_HOLD_SIZE : 0) + (v >= 8 ? OLD_SIREN_SIZE : 0) + (v >= 9 ? MOVES_STATE_SIZE : 0)
           + old_walk_size(v) + (v >= 15 ? OLD_GOALIE_SIZE : 0) + (v >= 18 ? OLD_PASS_SIZE : 0);
}
static size_t old_moves_at(int v) { return old_ref_size(v) + (v >= 7 ? OLD_HOLD_SIZE : 0) + (v >= 8 ? OLD_SIREN_SIZE : 0); }
/* the parts after the folder: the moves' (version 22: its own; before: in the old parts), the extra buttons' (23), the lines' (24) and
 * the CPU opponent's (25), the old ones and the lines' (19, 20) */
static size_t tail_size(int v)
{
    if (v >= 25) return MOVES_STATE_SIZE + PADX_STATE_SIZE + LINES4_STATE_SIZE + CPU_STATE_SIZE;
    if (v >= 24) return MOVES_STATE_SIZE + PADX_STATE_SIZE + LINES4_STATE_SIZE;
    if (v >= 23) return MOVES_STATE_SIZE + PADX_STATE_SIZE;
    return v >= 22 ? MOVES_STATE_SIZE : old_size(v) + (v == 19 || v == 20 ? OLD_LINES_SIZE : 0);
}

/* where the roster set's part starts in a state's part, or 0 when it is not this build's */
static size_t roster_part(const uint8_t *in, size_t size)
{
    if (size < 2 || in[0] < 4 || in[0] > STATE_VERSION) return 0;
    if (in[0] == 4 ? in[1] > OLD4_COUNT : in[1] > RULE_COUNT) return 0;
    size_t at = 2u + in[1] + (in[0] == 4 ? 64u : 0u);       /* (version 4: the plus/minus stats) */
    size_t tail = tail_size(in[0]);
    if (size < at + 9 || size - tail < at + 9) return 0;
    if (in[0] >= 20) {                                    /* (version 20: the extension's part, its length first) */
        size_t e = at + 9 + in[at + 8] + tail;
        if (size < e + 2) return 0;
        tail += 2 + (size_t)(in[e] << 8 | in[e + 1]);
    }
    return size == at + 9 + in[at + 8] + tail ? at : 0;
}

int rules_state_rosters(const uint8_t *in, size_t size, uint64_t *hash)
{
    size_t at = roster_part(in, size);
    if (!at) return -1;
    *hash = 0;
    for (int k = 0; k < 8; k++) *hash = *hash << 8 | in[at + k];
    return 0;
}

int rules_state_load(void *user, const uint8_t *in, size_t size)
{
    (void)user;
    size_t at = roster_part(in, size);
    if (!at) return -1;
    uint64_t h = 0;
    char dir[256] = "";
    for (int k = 0; k < 8; k++) h = h << 8 | in[at + k];
    memcpy(dir, in + at + 9, in[at + 8]);
    dir[in[at + 8]] = 0;
    uint8_t v[RULE_COUNT];
    memcpy(v, rule_classic, sizeof v);
    for (int i = 0; i < in[1]; i++) {
        if (in[0] == 4) {
            if (old4[i].now < 0) {
                if (in[2 + i] != old4[i].classic) { fprintf(stderr, "the state: it was played with a rule this game no longer has\n"); return -1; }
                continue;
            }
        }
        int r = in[0] == 4 ? old4[i].now : i, x = in[2 + i];
        if (r == RULE_VIEW && x == 2) x = 1;               /* (wide play, taken out: the wide picture) */
        if ((r == RULE_FAKESHOT || r == RULE_DROPPASS) && in[0] < 22 && (x == 1 || x == 2)) x = 3 - x;   /* (NHL 95 PC's was 1, NHL 95 Genesis's 2) */
        x = valid(r, x);
        if (x < 0) { fprintf(stderr, "the state: a rule out of range\n"); return -1; }
        v[r] = (uint8_t)x;
    }
    const uint8_t *tail = in + at + 9 + in[at + 8];
    const uint8_t *old = in[0] < 22 && old_size(in[0]) ? tail : NULL;   /* (the parts an extension's now: ext_state_old) */
    const uint8_t *moves = in[0] >= 22 ? tail : in[0] >= 9 ? tail + old_moves_at(in[0]) : NULL;   /* (before version 9: none) */
    if (moves && (moves[0] & 0xF8)) { fprintf(stderr, "the state: the moves' part is not one of this game's\n"); return -1; }
    const uint8_t *padx = in[0] >= 23 ? tail + MOVES_STATE_SIZE : NULL;   /* (before version 23: none pressed) */
    for (int k = 0; padx && k < PADX_STATE_SIZE; k++)
        if (padx[k] >= PADX_COUNT) { fprintf(stderr, "the state: the extra buttons' part is not one of this game's\n"); return -1; }
    const uint8_t *lines4 = in[0] >= 24 ? tail + MOVES_STATE_SIZE + PADX_STATE_SIZE : NULL;   /* (before version 24: afresh) */
    const uint8_t *cpu = in[0] >= 25 ? tail + MOVES_STATE_SIZE + PADX_STATE_SIZE + LINES4_STATE_SIZE : NULL;   /* (before version 25: afresh, or the extension's) */
    const uint8_t *ext = in[0] >= 20 ? tail + tail_size(in[0]) : NULL;   /* (before version 20: none, an extension starts afresh) */
    size_t ext_n = ext ? (size_t)(ext[0] << 8 | ext[1]) : 0;
    faceoff_defer_load(NULL);                              /* (none held back, unless an extension's part has some) */
    cpu_state_load(NULL);                                  /* (nothing read of your habits, unless an extension's older part has it) */
    if (ext_state_load(ext_n ? ext + 2 : NULL, ext_n) < 0) { fprintf(stderr, "the state: the extension's part is not one of this game's\n"); return -1; }
    if (old && ext_state_old(in[0], old, old_size(in[0])) < 0) { fprintf(stderr, "the state: a part of it is not one of this game's\n"); return -1; }
    if (rosters_use(dir, h) < 0) { fprintf(stderr, "the state: %s\n", rosters_error()); return -1; }
    memcpy(rules, v, sizeof rules);
    moves_state_load(moves);                               /* (checked above; before version 9: no move under way) */
    padx_state_load(padx);
    if (lines4_state_load(lines4) < 0) { lines4_state_load(NULL); fprintf(stderr, "the state: the lines' part is not one of this game's\n"); }
    if (cpu) cpu_state_load(cpu);
    return 0;
}
