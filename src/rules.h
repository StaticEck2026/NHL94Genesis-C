/* Game rules: what a game is played by beyond the original. These are native extras, not in the
 * cartridge: each rule's value is a number (an on / off rule 0 or 1, a list's choice its index),
 * and rule_classic has the original's ("Classic"),
 * which every check (make test, lockstep, golden) plays by. The host sets the rules before a game
 * starts (the menu's Game rules page, --rule on the command line); every player plays by the same
 * ones for the whole game, and states keep them. The game code reads them here, never the
 * settings file. */
#pragma once
#include <stddef.h>
#include <stdint.h>
struct Team;
struct Text;
struct SortObj;
struct PuckCross;

enum {
    RULE_WEIGHT_FIX,            /* 1: a check's weights summed in full (the original's 8-bit sum wraps,
                                 * so a heavy skater checked by a lighter pad player falls easily) */
    RULE_VIEW,                  /* the rink 320 wide (src/view.h): 1 the picture alone, which 16:9 Widescreen gives (the game
                                 * plays by the cartridge's 256) */
    /* the Sega CD's changes to the game (NHL94Genesis docs/segacd_differences.md), each 0 the
     * cartridge's, 1 the disc's: the overlay's Game page sets them */
    RULE_CD_SKATING,            /* playeracc adds the crowd meter boost twice (+4, not +2) */
    RULE_CD_CORNERS,            /* checkcornercoll's corner radius squared $42, not $1000 */
    RULE_CD_PSBOX,              /* doinput: the pad does nothing while the penalty-shot box is up */
    RULE_CD_PASSWORD,           /* a playoff password's pad layout read as the disc reads it */
    RULE_CD_CLEARSHOT,          /* ClearShotData clears its $72 words, not $E4 (past the buffer) */
    RULE_CD_COLOURS,            /* HFD's home and OTW's away uniforms in the disc's colours */
    RULE_CD_SOUNDS,             /* the disc's sound ids: the breakaway "ding" 2 (not 1) in breakaway, asspuckc and
                                 * assnearest; dopass's sound always $10 (not $10-$13 by the puck's height) */
    RULE_CD_SONGS,              /* the disc starts songs at once: the home goal song (not 120 frames later), the
                                 * faceoff song in puckfaceoff (not queued for the drop) */
    RULE_CD_PERIOD_END,         /* PeriodOver_sp without the two vblank waits and the p_turnoff between them */
    RULE_SPARE_11,              /* free: a rule of an extension built on top of the game (native/ext.h ext_rules), 0 here */
    RULE_FIGHT,                 /* NHL 93's fighting (mods/fight/fight.c): hard checks between opposing skaters can start a fight */
    RULE_SPARE_13,              /* free: a rule of an extension built on top of the game (native/ext.h ext_rules), 0 here */
    RULE_SPARE_14,              /* free: a rule of an extension built on top of the game (native/ext.h ext_rules), 0 here */
    RULE_SPARE_15,              /* free: a rule of an extension built on top of the game (native/ext.h ext_rules), 0 here */
    RULE_SPARE_16,              /* free: a rule of an extension built on top of the game (native/ext.h ext_rules), 0 here */
    RULE_SPARE_17,              /* free: a rule of an extension built on top of the game (native/ext.h ext_rules), 0 here */
    RULE_FAKESHOT,              /* the fake shot (mods/moves/moves.c): 1 NHL 95 Genesis's (A let go in the attacking zone); 2 and on an
                                 * extension's (native/ext.h ext_rules may add choices after the game's: moves_fake_pc) */
    RULE_DROPPASS,              /* the drop pass (mods/moves/moves.c): 1 NHL 95 Genesis's (A with the pad pulled back); 2 and on an
                                 * extension's (moves_scatter) */
    RULE_SHOTBLOCK,             /* blocking shots (mods/moves/moves.c): 1 NHL 95 PC's (A with nobody in reach as a shot comes; defenders dive
                                 * by their defence rating), 2 NHL 95 Genesis's (A while a shooter winds up; defenders in the line block) */
    RULE_SPARE_21,              /* free: a rule of an extension built on top of the game (native/ext.h ext_rules), 0 here */
    RULE_FIGHT_RATINGS,         /* 1: with RULE_FIGHT, each skater's fighting on NHL 93's scale, from NHLPA 93 and NHL 96 PC (the player's own
                                 * files, the host's in a session: mods/fight/host/fightrate.c); 0 the cartridge's (mods/fight/fight.c fight_rating) */
    RULE_TICKER_HL,             /* 1: ticker highlights from the pregame (mods/ticker/ticker.c): InitScores plays 0-3 periods of the other games, not
                                 * 0-2, so the pregame's UpdateScores can send a close game to overtime and DoHiLights plays it there */
    RULE_SPARE_24,              /* free: a rule of an extension built on top of the game (native/ext.h ext_rules), 0 here */
    RULE_SPARE_25,              /* free: a rule of an extension built on top of the game (native/ext.h ext_rules), 0 here */
    RULE_SPARE_26,              /* free: a rule of an extension built on top of the game (native/ext.h ext_rules), 0 here */
    RULE_SPARE_27,              /* free: a rule of an extension built on top of the game (native/ext.h ext_rules), 0 here */
    RULE_SPARE_28,              /* free: a rule of an extension built on top of the game (native/ext.h ext_rules), 0 here */
    RULE_SPARE_29,              /* free: a rule of an extension built on top of the game (native/ext.h ext_rules), 0 here */
    RULE_SPARE_30,              /* free: a rule of an extension built on top of the game (native/ext.h ext_rules), 0 here */
    RULE_SPARE_31,              /* free: a rule of an extension built on top of the game (native/ext.h ext_rules), 0 here */
    RULE_LINES,                 /* 1: 4 lines, NHL 95 PC's (mods/fourlines/lines4.c): four forward lines and three pairs that turn over on their own,
                                 * with line changes on; 0 the cartridge's 3 lines */
    RULE_SPARE_33,              /* free: a rule of an extension built on top of the game (native/ext.h ext_rules), 0 here */
    RULE_SPARE_34,              /* free: a rule of an extension built on top of the game (native/ext.h ext_rules), 0 here */
    RULE_SPARE_35,              /* free: a rule of an extension built on top of the game (native/ext.h ext_rules), 0 here */
    RULE_PAD_EXTRA,             /* 1: extra buttons beyond the pad's A, B, C and Start (mods/extrabuttons/padx.c): take the goalie, manual / auto goalie,
                                 * a line change to the box's A, B or C line, each at one press */
    RULE_SPARE_37,              /* free: a rule of an extension built on top of the game (native/ext.h ext_rules), 0 here */
    RULE_SEASON,                /* 1: NHL 95's season mode (mods/season_*.c, NHL94Genesis src/season): Play Mode gains Game With Trades,
                                 * New / Continue Season, Trade, Create, Sign and Release Players; a 32 KB season save of its own */
    RULE_SPARE_39,              /* free: a rule of an extension built on top of the game (native/ext.h ext_rules), 0 here */
    RULE_CPU,                   /* the CPU opponent (mods/cpu/cpu.c, the NHL 94 Genesis ROM's cpu mod): 0 the cartridge's computer, 1 Sharp, 2
                                 * Human-like (an extension may add 3, Custom: the next seven are its choices) */
    RULE_CPU_REACT,             /* Custom: 0 the cartridge's decision times, 1 twice as fast, 2 a human's (an extension's row, 0 here) */
    RULE_CPU_ATTACK,            /* Custom: 1 takes the good shots, fakes, drop passes when pressed */
    RULE_CPU_DEFEND,            /* Custom: 1 in the shot's lane and blocks, leans to the lane you use */
    RULE_CPU_FACEOFF,           /* Custom: 1 never jumps the drop, 2 and aimed back */
    RULE_CPU_PULL,              /* Custom: 1 pulls the goalie 1 down late */
    RULE_CPU_HABITS,            /* Custom: 1 reads how you attack */
    RULE_CPU_PAD,               /* Custom: 1 the pad player's rule values */
    RULE_SPARE_48,              /* free: a rule of an extension built on top of the game (native/ext.h ext_rules), 0 here */
    RULE_SCORE92,               /* 1: NHL 92's score box, each team's logo over its score (mods/scorebox92/scorebox92.c); 0 the cartridge's names; 2 and on an
                                 * extension's (native/ext.h ext_rules may add choices after the game's: the cartridge's box drawn here) */
    RULE_PCSPRITES,             /* the players in NHL 95 PC's pictures, as the NHL 94 Genesis ROM's pcsprites mod draws them (mods/pcsprites/pcsprites.c):
                                 * 1 on (each jersey in its own template where the data has one, else its nearest base template); 0 the cartridge's sprites */
    RULE_FIXES_1,               /* the NOSE4Web fixes (the NHL 94 Genesis ROM's nose4web mods, our own code): one bit a fix, FIX_x below; */
    RULE_FIXES_2,               /* bit f of the three bytes together (FIX(f)) on plays by the fix, off by the cartridge. */
    RULE_FIXES_3,
    RULE_FIXES_4,               /* (the fourth byte of the fix bits; was a free spare, which no extension used) */
    RULE_ARENAS,                /* 1: the old arenas' shorter rinks (mods/arenas/arenas.c, the NHL 94 Genesis ROM's arenas mod): with Boston Garden,
                                 * Buffalo's Memorial Auditorium or Chicago Stadium as the home team's arena, whole tile rows of ice are left
                                 * out (rink_size's cut), so the rink is shorter; every other arena the cartridge's */
    /* NOSE4Web's number settings (the NHL 94 Genesis ROM's nose4webgoalie, nose4webenergy, nose4webpenaltytime, nose4weblinebox and
     * nose4webhotcold mods' settings, our own code): each a choice, 0 the cartridge's number; N4W(r, cartridge's) is the number */
    RULE_N4W_GOALIE_HOLD,       /* frames a goalie holds the puck before the whistle: 140, 90, 180, 300 */
    RULE_N4W_GOALIE_DIVE,       /* frames after a dive catch: 5, 60, 120 */
    RULE_N4W_GOALIE_WIDTH,      /* a pad goalie's x limit each side: 36, 24, 48 */
    RULE_N4W_GOALIE_OUT,        /* a pad goalie's y limit out of the net: 231, 245, 215, 200 */
    RULE_N4W_GOALIE_LINE,       /* a pad goalie carrying the puck: the whistle past y 170, 200, 140 */
    RULE_N4W_DRAIN,             /* energy lost on the ice every 128 frames: 33, 24, 48, 16 */
    RULE_N4W_RECOVERY,          /* energy back a frame on the bench: 9, 6, 14 */
    RULE_N4W_BURST_COST,        /* a speed burst's energy: 204, 102, 0 */
    RULE_N4W_BURST_PUSH,        /* a speed burst's push: 0 by energy (the cartridge's), 1 32 for everyone */
    RULE_N4W_TURN,              /* stopping: the speed lost a frame, 150, 225, 100 */
    RULE_N4W_PENALTY_SECONDS,   /* seconds in the box a penalty minute: 60, 45, 40, 30, 20 */
    RULE_N4W_LINE_BOX,          /* the faceoff line change box's frames, both teams: the cartridge's (home 600, visitors 360), 360, 480, 600 */
    RULE_N4W_HOT_COLD,          /* the hot / cold roll's limit (-n to n - 1): 9, 6, 3, 1 */
    RULE_N4W_GOALIE_DELAY,      /* B held this long takes the goalie (the pad's hold timer count): 17, 8, 12, 24, 34 */
    RULE_N4W_STAMINA,           /* 1: no energy is ever lost (setpde keeps nothing) */
    RULE_N4W_SKATE_DRAIN,       /* 1: skating costs no energy (playeracc's drain never runs) */
    RULE_N4W_PUCK_FRICTION,     /* a gliding object (the puck) loses 1 / 2^n of its speed a frame: 9, 8, 10, 11 */
    RULE_N4W_BASE_WEIGHT,       /* the lb the lightest weight shows as (screens only): 140, 150, 160, 170 */
    RULE_N4W_REFEREES,          /* checkagr's range multiplier (fewer calls the larger): 13, 26, 17, 9, 6; goalie interference's
                                 * threshold with it: 4, 2, 3, 6, 10 */
    RULE_N4W_DELAYED_CALLS,     /* 1: a team can be called while the other's penalty is delayed (checkagr's .teamchk skipped) */
    RULE_N4W_SHOOTOUT_SC1,      /* 1: the shootout's shooters from line 2 (Sc1), not line 1 (NLC) */
    RULE_N4W_HIT_ENERGY,        /* energy a knocked-down skater loses: 0, 204, 410, 1365 (of $1000) */
    RULE_N4W_HOLD_ENERGY,       /* energy a held or hooked skater loses: 0, 102, 204, 682 */
    RULE_N4W_INJURIES,          /* a hit that would injure: 0 the cartridge's, 1 never (a fall), 2 for the period, 3 for the game,
                                 * 4 the penalty with no injury */
    RULE_N4W_RESTED_LINES,      /* 1: at even strength the computer sends its most rested of lines 0-2 (CompLine) */
    RULE_N4W_CLUTCH,            /* 1: the last 2:00 of a close 3rd period, +3 to every working rating but Aggression (AttributeCalc) */
    RULE_N4W_CHOPPY_ICE,        /* 1: the puck on the ice slows up to a quarter more as the period goes on */
    RULE_N4W_REAL_TIME,         /* 1: the game, penalty and shootout clocks count true seconds (1/60 s a frame, not 1/24) */
    RULE_N4W_INSTIGATOR,        /* with fighting: the instigator's minor 0 the fight mod's (93: 1 in 4; 92: a shoulder checker), 1 every
                                 * fight (the one who started it), 2 never */
    RULE_N4W_FIGHT_LIMIT,       /* fights a game a player may have: 0 no limit, 1, 2, 3 (fighting majors in the penalty log) */
    RULE_N4W_FIGHT_INJURIES,    /* the loser hurt: 0 the winner's checking out of 60, 1 out of 30, 2 always, 3 never */
    RULE_N4W_FIGHT_SECONDS,     /* the seconds a major (a fight) keeps a fighter in the box: 300 (minutes * 60), 180, 120, 60 */
    RULE_N4W_FIGHTS_FOUR,       /* 1: majors never cancel out: each team a skater short while its fighter sits (4 on 4) */
    RULE_N4W_FIGHT_MOMENTUM,    /* the fight's winner's team plays this many Agility and Speed steps better for 90 s: 0, 1, 2 */
    RULE_N4W_INJURY_NAMES,      /* 1: an injuring hit's penalty is Elbowing, Kneeing or Boarding at random (pen_addr: $3E-$42), not Roughing */
    RULE_N4W_SHOOTOUT_INJ,      /* 1: a skater out injured gives his shootout turn to the same place on the next line set */
    RULE_N4W_OT_SKATERS,        /* overtime skaters fewer: 0, 1 (4 on 4), 2 (3 on 3); a penalty one more, never below 3 (n4w_ot_target) */
    RULE_N4W_OT_LENGTH,         /* a regular season overtime's seconds: 600 (the cartridge's), 300, 180, 1200 */
#define RULE_N4W_LAST RULE_N4W_OT_LENGTH
    RULE_ICECREST,              /* the centre ice crest a roster set's teams show, as the NHL 94 Genesis ROM's expansion mod's LEAGUE_CREST
                                 * setting: 0 upright (art/ice), 1 turned as the arena paints it (art/ice/turned), 2 realistic (art/ice/realistic:
                                 * the team's real logo in the game's ring), 3 realistic + text (art/ice/full: logo, ring and arena text). A
                                 * team with no picture of the kind keeps its art/ice crest; the cartridge's roster set: nothing. 2 and 3 are
                                 * whole-circle crests (mods/expansion/icefull.c). Read as the roster set is built (native/rosters.c rosters_power_on) */
    RULE_LEAGUE_OT,             /* the roster set's format.ini [rules] overtime_skaters, fewer than 5: 0, 1 (4 on 4), 2 (3 on 3). Only in the
                                 * regular season's and exhibition overtime (never Playoff mode or a season playoff game), and only while the
                                 * Overtime skaters row (RULE_N4W_OT_SKATERS) is 5 on 5: the ROM's nose4webovertime with N4W_OT_LEAGUE (its
                                 * LgRuleOT). No row of its own: set from the roster set as the arenas and lines rules are (native/frontend.c) */
    RULE_FACEOFF_PC,            /* 1: with RULE_PCSPRITES, the face off's close-up players in NHL 95 PC's jersey parts, each in his own jersey's
                                 * template and colours, the front player with his jersey's crest (the NHL 94 Genesis ROM's pcsfaceoff mod,
                                 * mods/pcsprites/pcsprites.c pcs_load_fo); 2 the same, the crest drawn in the logo's own colours over the picture
                                 * (pcs_fo_crest, a picture only: the game is 1's); 0 both through the pair's joint table */
    RULE_BENCHSTAFF,            /* 1: the backup goalie on each bench (the NHL 94 Genesis ROM's benchstaff mod, mods/pcsprites/pcsprites.c): with
                                 * RULE_PCSPRITES the last seated man is the team's backup goalie; 0 nine skaters. A new number at the
                                 * end: the free spares stay free for an extension (spare 29 is one an extension uses) */
    RULE_FADEHOLD,              /* 1: a face-off's fade in waits, black, until the game has drawn it (the NHL 94 Genesis ROM's fadehold mod,
                                 * mods/fadehold/fadehold.c): puckfaceoff2's palcount $18 held until two frames reach the vblank */
    RULE_PENNAME,               /* 1: the penalty line's player name shortened to the 22 columns ClearPenaltyMessage blanks (the NHL 94 Genesis
                                 * ROM's penname mod, mods/penname/penname.c): "NN F. Last", else "NN Last", else cut; and the goal box's
                                 * "NN Last (n)" lines, "NN Last" cut to the 17 columns inside its frame */
    RULE_MATCHUPSYNC,           /* 1: the matchups' new pictures in their own colours from their first frame (the NHL 94 Genesis ROM's
                                 * matchupsync mod, mods/matchupsync/matchupsync.c): DrawMatchupPictures' palette copied at once */
    /* the difficulty ladder (the NHL 94 Genesis ROM's difficulty mod, mods/difficulty/difficulty.c): as each player comes on
     * the ice (AttributeCalc) the computer team's ratings go up and the pad team's down by the step's values */
    RULE_DIFFICULTY,            /* 0 Original (the cartridge's), 1 Human-like (the cpu mod's computer), 2 ... 10 (6 Pro, 10 All-Star), 11 Custom
                                 * (the RULE_DF_CUSTOM and RULE_DF_RATE rows' values); 1 and on play the cpu mod's Human-like computer */
    RULE_DF_CATCHUP,            /* 1: the computer's team two goals or more behind: +2 to its ratings */
    RULE_DF_AUTO,               /* 1: each play mode keeps its own step in save RAM; a pad's win by 3 or more moves it up, a loss down */
    RULE_DF_REF,                /* 1: checkagr's penalty range base +8 for the computer's checker, -4 for yours (fewer calls on it) */
    RULE_DF_SCALE,              /* Custom's group values: 0 Blended (+v / -v lift / cut as the steps' curve at strength v), 1 Flat (plain adds) */
    RULE_DF_CUSTOM0,            /* Custom: the computer's Offence, Defence, Goalie, Speed group values, yours (4 ... 7), then the */
#define RULE_DF_CUSTOM_LAST (RULE_DF_CUSTOM0 + 11)   /* computer's leans (8 Shoots, 9 Hits, 10 Reacts, 11 Stars): each -10 ... +10 */
    RULE_DF_RATE0 = RULE_DF_CUSTOM_LAST + 1,   /* Custom: each rating's own value, the computer's (DF_RATES) then yours, -10 ... +10, in the */
#define DF_RATES 11                            /* order of mods/difficulty/difficulty.c df_rate_ids (TempWord2 3 ... $E; aggression left out) */
#define RULE_DF_RATE_LAST (RULE_DF_RATE0 + 2 * DF_RATES - 1)
    RULE_COUNT = RULE_DF_RATE_LAST + 1
};
/* The NOSE4Web fixes (NHL94Genesis docs/NOSE4WEB.md: found by the NHL94 Match Viewer project, brought to NHL 94 ROMs by
 * NOSE4Web, Tickenest; written here from the descriptions, our own code), each the ROM's nose4web<name> mod. */
enum {
    FIX_COMEBACK,       /* setplayer's comeback bonus only in the second half of the third (the cartridge's compare the wrong way) */
    FIX_AGGRESSION,     /* setplayer's Agr clamped to 0-$1E and halved, not wrapped at 16 */
    FIX_POWERPLAY,      /* the cartridge's rosters: the power play and penalty kill ratings EA gave them (its byte's halves swapped) */
    FIX_BCHECK,         /* penalties off: a pad player's check plays as with penalties on (no extra knock down roll) */
    FIX_PSTABLE,        /* each foul's own penalty shot (PenShotPenalties one word early) */
    FIX_AWARENESS,      /* computer wingers and centres time their decisions by Offensive Awareness (not Defensive) */
    FIX_RUNAWAY,        /* pfdoff cleared after a fall, a pad player's pass reception and a missed one-timer */
    FIX_PENALTYSHOT,    /* no retake after an outside whistle, no ghost puck */
    FIX_REPEATCHECK,    /* the same pair's check ignored only while the man hit is still down */
    FIX_BENCHHOP,       /* a line change with no one to come on leaves the skater off (no freeze) */
    FIX_ASSIST2,        /* a give and go keeps the second assist */
    FIX_REGAINASSIST,   /* a player who wins the puck back keeps his touch */
    FIX_ONETIMERASSIST, /* a one-timer's touch list as any other touch */
    FIX_STICKSHOTS,     /* a shot off the goalie's stick counts as a shot */
    FIX_SHORTHANDED,    /* setpersonel's and releasepl's searches stop where they should (at least three skaters) */
    FIX_ROCKETPASS,     /* the pass time in 1/64 s, not whole eighths cut down */
    FIX_ORGAN,          /* the organ's song carries on after a pause */
    FIX_FODOTS,         /* every faceoff on one of the nine dots (a league rule) */
    FIX_HYBRIDICING,    /* icing decided at the goal line by who is nearer the dot (a league rule) */
    FIX_INSTIGATOR,     /* fighting: the instigator serves his own minor */
    FIX_GREENFAN,       /* penalty screen IceRinkHor: the fan in green gets his own arm and leg tiles */
    FIX_NOICING,        /* icing never called */
    FIX_OFFLINESC1,     /* line changes Off / Auto: line 1 is the Sc1 line, not the NLC line */
    FIX_SNIPING,        /* doshot: our own goalie off is no sure shot (the accuracy roll as ever) */
    FIX_SHOTSCATTER,    /* doshot: shots at the bottom net scatter up and down as at the top net */
    FIX_CENTREDEF,      /* asscenterd: the computer centre covers between puck and net at both ends */
    FIX_GOALIETURN,     /* AdjustFacingDirection: the bottom goalie never turns through his net (facing 2 tested, not 1) */
    FIX_GOALIEBLADE,    /* GetHot: the bottom goalie's facing-up stick spots mirror his facing-down ones */
    FIX_BLINDRING,      /* checkpuckcoll: a goalie's body plays a loose puck 8-14 from his blade */
    FIX_CROWD,          /* the crowd's +2 Agility/Speed only while the meter is past its record */
    FIX_COUNT
};
#define FIX(f) ((RULE(RULE_FIXES_1 + (f) / 8) >> ((f) % 8)) & 1)
/* a NOSE4Web number rule's number: the cartridge's (choice 0, and always in the vanilla build) or the choice's */
int n4w_number(int rule, int choice);
#define N4W(r, cart) (RULE(r) ? n4w_number((r), RULE(r)) : (cart))   /* (n4w_number: mods/nose4web/values.c) */

/* The mods' code that src/ calls, each at one line under its RULE() or FIX(): the code itself lives in mods/<name>/
 * (mods/README.md), named as the ROM's mod. MOD_HOOK marks a piece of a game routine taken out to its mod: not a routine of
 * its own, so lockstep and the Original speed clock see the routine that calls it (native/lockstep.c). */
#define MOD_HOOK __attribute__((no_instrument_function))
int n4w_interference(void);                                   /* mods/nose4web/referees: goalie interference's threshold */
void n4w_lose_energy(struct SortObj *o, int cost);            /* mods/nose4web/hitenergy: a skater's energy less cost */
void n4w_choppy(struct SortObj *o, int d2);                   /* mods/nose4web/choppyice: the puck slowed as the period goes on */
int16_t pass_time64(int16_t r, int16_t j, int16_t div);       /* mods/nose4web/rocketpass: passtoa0's time in 1/64 s */
void hybrid_icing(void);                                      /* mods/nose4web/hybridicing: called or waved off at the goal line */
void n4w_stick_shot(void);                                    /* mods/nose4web/stickshots: a shot off the goalie's stick counted */
struct SortObj *n4w_shorthanded_open(struct SortObj *o);      /* mods/nose4web/shorthanded: setpersonel's open object */
int n4w_clutch(int d3);                                       /* mods/nose4web/clutch: AttributeCalc's +3 in clutch time */
uint16_t n4w_rested_line(struct Team *a2);                    /* mods/nose4web/restedlines: the most rested of lines 0-2 */
int n4w_goalie_blade(int f, int *up);                         /* mods/nose4web/goalieblade: GetHot's frame for the stick spot */
void n4w_fo_dot(uint8_t pen, uint32_t a0, int16_t dot, int16_t *d0, int16_t *d1);   /* mods/nose4web/fodots: the faceoff dot */
int16_t n4w_shootout_healthy(const uint8_t *a1, const uint8_t *list, int i, int16_t d1);   /* mods/nose4web/shootoutinj */
void cd_ps_box(uint16_t *d0, uint16_t *d1, uint16_t *d2, uint16_t *d3, struct SortObj *o);   /* mods/segacd/psbox: the pad in the box */
/* mods/difficulty: the difficulty ladder (RULE_DIFFICULTY, RULE_DF_*). DF_ON: a row that changes the ratings or the save is set */
#define DF_ON() (RULE(RULE_DIFFICULTY) | RULE(RULE_DF_CATCHUP) | RULE(RULE_DF_AUTO))
int16_t df_add(int16_t d3, const struct SortObj *o);         /* AttributeCalc: rating * 5 + hot / cold, plus this team's value */
uint8_t df_ref_base(const struct SortObj *a3);               /* checkagr: $28 - Agr, the referee's lean on it */
void df_game_start(void);                                    /* StartGame: the play modes' steps in step with the row */
void df_game_end(void);                                      /* PeriodOver_sp after Intermission: Auto level's step change */
void df_rec_step(uint8_t *rec, int saves);                   /* UpdateTeamRecord: a new record's step (record byte $E) */
void df_rec_text(const uint8_t *row, int goals, uint32_t buf);   /* PrintPlayerRecords: " S6" after the opponent */
int df_step(void);                                           /* the step this game plays at (0 ... 10, 11 Custom) */
void season_clear_sram(void);                                 /* mods/season/season_sram.c: ClearSRAM's season save */
void season_sram_checksum(void);                              /* mods/season/season_sram.c: MakeSRAMChecksum's season save */

/* the original's values */
#define RULES_CLASSIC { 0 }
extern const uint8_t rule_classic[RULE_COUNT];
extern uint8_t rules[RULE_COUNT];   /* each rule's value now (Classic until the platform sets them) */
/* src/ reads a rule only as RULE(r). The vanilla build (make VANILLA=1, -DNHL94_VANILLA on src/) makes every one the
 * cartridge's 0, so each customized branch in the game's code is compiled out and src/ is the cartridge's path alone. */
#ifdef NHL94_VANILLA
#define RULE(r) ((void)(r), 0)
#else
#define RULE(r) (rules[r])
/* debug (mods/fight/fight.c's checkfight): the host's "the next check starts a fight" (FIGHT typed, offline); 1 once, then 0. NULL: none */
extern int (*fight_cheat_hook)(void);

#endif

/* the stoppage's pause, an extension's (mods/cartridge.c: the cartridge's, none; an announcer's timing also uses it, for the speech). hold_for makes the next face off wait
 * until frames vblanks have passed since now (a later call adds to what is left); hold_wait is 1 while it
 * must; hold_reset forgets it (a state loaded). The wait is in the game's own vblank count, not in audio:
 * every machine of a session waits the same, with the announcer or without. */
void hold_for(int frames);
/* the stoppage's wait for the announcer's call (an extension's pause or timing): the host's voice is told (pa_hook) and the drop waits for
 * the line's length (an extension's); the cartridge's: only the voice */
void hold_speech(int ev, struct Team *tm, int player, int a, int b);
void hold_anthem(int frames);
int hold_skate_carry(int *x, int *y);               /* the puck in the referee's hand on his way to the dot, 256ths of a pixel (0: not now) */
/* the referee on his walk to the dot (NHL 95 PC's assrefgoalpa / assrefwhistle, then assrefdrop, with its skating): x, y
 * in 256ths of a pixel, his facing, his picture (REF_GLIDE ...) and the frames into it, his speed (the cartridge's units). own 0: the
 * game's (from where the game had him at the whistle: a referee in play, else a stand in by assreffollow's spot); own 1: a
 * picture's own referee from sx, sy at speed vx, vy, on time with the game's (native/pcspr.c). 0: no walk */
struct hold_refpose { int x, y, dir, anim, at, vx, vy; };
int hold_skate_ref_pose(int own, int sx, int sy, int vx, int vy, struct hold_refpose *p);
int hold_skate_pending(void);                    /* 1 between the face off's set up and the walk's start (the referee stays where he is) */
void hold_skate_begin(void);                        /* the face off set up: the skaters' places before it moves them ... */
void hold_skate_arm(void);                          /* ... and after: with a pause they skate from the first to the second */
void hold_skate_place(void);                        /* ... once the controlled players are picked: the skaters shown where they are on their way */
int hold_skate_ref(void);                           /* the referee's progress along his way to the dot, 0 to 256 (-1: none) */
int hold_anthem_time(void);                         /* the frames into the anthem's song; -1 when it is not playing */
int hold_anthem_pending(void);                      /* 1 once the anthem has been asked for, until the face off drops */
int hold_anthem_frames(int set, int home_art);      /* the anthem's wait for the home team's anthem (set: anthem_rule()'s value) */
int anthem_rule(void);                              /* an extension's anthem before the first face off (its set; 0: none, the cartridge's) */
int hold_anthem_song(void);                         /* 1 while the anthem's song lasts (the cartridge's songs stay quiet) */
void hold_skate_puck(int *x, int *y, int *pickup);  /* where the referee picks up the puck (pickup 0: he comes on with it) */
int hold_skate_pstart(void);                         /* 1 while the skaters (and the referee) come on at the start of a period */
int hold_skating(void);                             /* 1 while the skaters walk to the spots (the drop's time waits for them) */
int hold_hats_out(void);                            /* an extension's: the face off after a home hat trick (the hats out) */
int hold_nofade(void);                             /* a pause's face off in the middle of play: no fade to black (1); back from a referee's penalty call: a cut (2) */
int hold_anthem_ref(int *x, int *y, int *dir, int *moving);   /* the anthem's referee: its place on the rink (1 while the anthem and the skate to the spots last);
                                                                 * moving: 0 standing, else his picture (REF_SKATE, REF_STOP) */
/* an extension's announcer timing: a goal's speech (pa_hook PA_GOAL with these arguments) starts when the goal song has ended; the face off waits for
 * both. frames is the speech's length. hold_tick is called every game frame. */
void hold_goal_after_song(int frames, struct Team *tm, int player, int a1, int a2);
void hold_tick(void);
int hold_wait(void);
/* a skip between plays: d1 the pad's new presses (doinput's): 1 when B or C ended the between-play hold (the press is taken: nothing else
 * sees it, as the PC's doinput returns), 0 nothing to skip. hold_skips counts the skips (the host's board and anthem stop, not the game's) */
int hold_skip(uint16_t d1);
unsigned hold_skips(void);
void hold_reset(void);
/* the instant replay from the pause (src/replay.c): 0 as it starts, 1 as it ends. The vblanks it took (Vcount runs on through it, the game's
 * own timers count elapsed frames and do not see them) are not the pause's: its waits, the anthem and the walk to the spots go on from where
 * they were. Before, a replay as long as the walk ended it: back in the game the players were at their spots at once */
void hold_replay(int end);
void hold_siren(void);                              /* the goal siren starts (an extension's siren: its fixed length from now) */
#define FACEOFF_DEFER_SIZE 38
size_t faceoff_defer_save(uint8_t *out);
int faceoff_defer_check(const uint8_t *in);
int faceoff_defer_load(const uint8_t *in);

/* a referee in play (an extension's: referee_on; mods/cartridge.c none): the referee is the game's own object, kept in every state. referee_update once a pass after
 * the skaters; referee_cx in checkplcoll's walk (skater o moved to x, y); referee_puck in checkpuckcoll's. referee_get: where
 * he is for the host's picture (0 while he is off the ice or none is in play). */
struct referee_view {
    int32_t x, y;                                   /* the rink position, 1/65536 pixels */
    int32_t vx, vy;                                 /* the speed, 1/65536 pixels a frame */
    int at_dot, drop;                               /* at the face off spot; the frames left of the puck drop */
    int fall, fall_dir;                             /* the frames into his fall (-1: standing), the way he faced */
    int dir, anim, at;                              /* his facedir; his picture (REF_GLIDE ...) and the frames into it */
    int sig;                                        /* REF_SIGNAL: which call (REF_SIG_ROUGH ...) */
};
enum { REF_GLIDE, REF_SKATE, REF_STOP, REF_TURNL, REF_TURNR, REF_SIGNAL, REF_PICKUP, REF_POINT };   /* (SPArefglide, SPArefskate, SPArefstop, SPArefturnl / r; the
                                                                             * call's signal, SPArefrough ... by referee_view's sig: refsigspa; SPArefpickup; SPArefpointgoa) */
enum { REF_SIG_ROUGH, REF_SIG_CHARGE, REF_SIG_SLASH, REF_SIG_XCHECK, REF_SIG_HOOK, REF_SIG_TRIP, REF_SIG_INTERFER, REF_SIG_HOLD,
       REF_SIG_PENSHOT, REF_SIG_ABUSE, REF_SIGS };  /* (NHL 95 PC's SPArefrough, charge, slash, xcheck, hook, trip, interfer, hold, penshot, abuseoff) */
int referee_call_made(void);                        /* a referee's penalty call: the call made, the penalty screen cut to (till the face off) */
int pencall_ready(void);                            /* a referee's penalty call (chkprogress): 0 the cartridge's way; -1 the referee is still making the call;
                                                     * 1 he has made it: cut to the penalty screen (no fade) */
int referee_on(void);                            /* 1: a referee in play (referee_update, referee_cx, referee_puck asked) */
void referee_update(void);
void referee_cx(int16_t x, int16_t y, struct SortObj *o);
void referee_puck(struct SortObj *puck);
int referee_get(struct referee_view *v);
/* NHL 95 PC's skating for him on a SortObj of its own (the game's referee's, or the host's picture's: it changes nothing of the
 * game): referee_skate_start puts him on at x, y; referee_follow is a frame of assreffollow (his spot, skateto, doplayeracc);
 * referee_glide a frame of updateplayers' glide and the boards (2: a hard hit) */
void referee_skate_start(struct SortObj *o, int16_t x, int16_t y);
void referee_follow(struct SortObj *o);
int referee_glide(struct SortObj *o);
int referee_drop_at_dot(void);                                             /* at the dot: the ticks left of his drop (from the face off's countdown), 0 before it */

/* another game's penalties (an extension's; mods/cartridge.c the cartridge's): pen_minutes, the minutes of penalty pen whose Penaltylist entry has mins (InProgress, the
 * penalty summary); pen_goal_keep, at a power play goal (PenGoalStuff) for player box of team tm in the box, his tmpdst word st:
 * -1 he goes out (the cartridge's), -2 not him (the next one), else he stays, the goal counts, and this is his tmpdst now */
uint8_t pen_minutes(uint16_t pen, uint8_t mins);
int32_t pen_goal_keep(const struct Team *tm, uint8_t box, uint16_t st);

/* RULE_FAKESHOT, RULE_DROPPASS, RULE_SHOTBLOCK (mods/moves/moves.c), NHL 95's moves, and an extension's (moves_fake_pc, moves_scatter). moves_frame once a game frame (95G's CheckNewCarrier and
 * ShotTimer); moves_fake_pc in doinput_ispc's shot mode (d1 the new presses: 1 the wind up became a fake); moves_fake_g where A let go
 * passes (1: a fake shot or nothing, no pass); moves_fake_pending in SetShotMode (1: a 95G fake is starting, skip the penalty shot
 * box), moves_shot_spa the wind up it starts, moves_fake_end at doshot (1: the fake ends there, no shot); moves_drop_g where A is
 * pressed (d3 the held pad: 1 a drop pass starts); moves_dropping in dopass (1: a 95G drop pass), moves_pass_spa its swing,
 * moves_drop_time in passtoa0 (t the eighths of a second to the meeting, 1 a drop), moves_drop_loose for a drop to nobody,
 * moves_scatter (1: the pass was dropped to rcv, dopass ends); moves_block_hold in Holdplayer with no impact (1: a block started),
 * moves_block_cpu at check4check's start and moves_block_try at its end; moves_blocking in puckstick (1: his stick deflects the puck,
 * no steal, no catch). The state's bytes: MOVES_STATE_SIZE (moves_state_load(NULL): none, a state from before them) */
/* another face off (an extension's; mods/cartridge.c the cartridge's): faceoff_pc_pl at assfaceoffpl's start, faceoff_pc_input in faceoffinput once
 * the pull's direction is taken (d1 the new presses), faceoff_pc_drop in Endfaceoff once the face off is over (the winner and the
 * puck's way). Each 1 when it did the PC's (the cartridge's then does nothing), 0 the cartridge's */
int faceoff_on(void);                               /* 1: another face off plays (the host draws its stances) */
int hats_rule_on(void);                             /* 1: an extension draws the arena animation 0 (the hat trick hats) in place of the game (src/period.c) */
int arena_anims_ext(void);                         /* 1: an extension draws every arena animation itself (its own rink: src/period.c adds none,
                                                    * src/video.c showcrowd none of the crowd's Crowdframe frames) */
int crowd_box_dx(void);                            /* pixels right of the cartridge's the penalty boxes' men are drawn (an extension's rink) */
int faceoff_pc_pl(struct SortObj *o);
int faceoff_pc_input(uint16_t d1, struct SortObj *o);
int faceoff_pc_drop(struct SortObj *puck);
/* another bench fall (an extension's; mods/cartridge.c the cartridge's): benchfall_anim at updateanim's start (1: it played the PC's bench fall, the cartridge's then does
 * nothing); benchfall_pc: 1 while o plays the PC's (the host draws its pictures, by benchfall_pc_list: picture, time, ...) */
int benchfall_anim(struct SortObj *o);
int benchfall_pc(const struct SortObj *o);
const int16_t *benchfall_pc_list(int left, int d);
int benchfall_on(void);                             /* 1: a bench fall other than the cartridge's may play (the host draws its pictures) */

void moves_frame(void);
int moves_fake_pc(uint16_t d1, struct SortObj *o);
int moves_fake_g(struct SortObj *o);
int moves_fake_pending(void);
uint16_t moves_shot_spa(uint16_t spa);
int moves_fake_end(struct SortObj *o);
int moves_drop_g(uint16_t d3, struct SortObj *o);
int moves_dropping(void);
uint16_t moves_pass_spa(uint16_t spa);
int moves_drop_time(int16_t *t);
void moves_drop_loose(void);
int moves_scatter(struct SortObj *o, struct SortObj *rcv);
int moves_block_hold(struct SortObj *o);
int moves_block_cpu(struct SortObj *o);
void moves_block_try(struct SortObj *o);
int moves_blocking(const struct SortObj *o);
int moves_block_now(struct SortObj *o);          /* (NHL 95 PC's block without TryBlockShot's dice, when one can be made: for an extension's computer) */
int moves_pass_lane(const struct SortObj *p, const struct SortObj *o);   /* (NHL 95 PC's PassLaneChk: 1 p's pass to o is a drop pass) */
void moves_scatter_pass(struct SortObj *o, struct SortObj *rcv);        /* (NHL 95 PC's ScatterPass: o's pass left on the ice for rcv) */
/* RULE_PAD_EXTRA (mods/extrabuttons/padx.c): padx_input at doinput's start (d4 the game's pad) does the extra the pad's word carries (hal.h pad_extra:
 * PADX_*), once a press. Its state: PADX_STATE_SIZE bytes (padx_state_load(NULL): none pressed, a state from before it) */
enum { PADX_NONE, PADX_GOALIE, PADX_GOALIE_MODE, PADX_LINE_A, PADX_LINE_B, PADX_LINE_C, PADX_COUNT };
void padx_input(int16_t d4, struct SortObj *o);
#define PADX_STATE_SIZE 4
size_t padx_state_save(uint8_t *out);
int padx_state_load(const uint8_t *in);
/* RULE_LINES (mods/fourlines/lines4.c): the Lines row's 4 lines. Its state: LINES4_STATE_SIZE bytes (lines4_state_load(NULL): afresh, a state from
 * before it; -1: not one of this game's) */
#define LINES4_STATE_SIZE 22
size_t lines4_state_save(uint8_t *out);
int lines4_state_load(const uint8_t *in);
/* RULE_SEASON (mods/season_*.c: NHL94Genesis src/season, the SEASON=1 ROM's code): the save RAM is 32 KB (SEASON_SAVE bytes, the last two
 * its checksum), the line data at SEASON_LINEDATA; season_clear_save is ClearSRAM's season part (DefaultRosters, DefaultLineData,
 * ClearCreatedPlayers), season_batch_sum GameFlags bit 7 (MakeSRAMChecksum waits for a batch's end) */
uint32_t season_save_bytes(void);                        /* (0x8000; a roster set of 32 teams' season (LEAGUE=32): 0x10000, of which work RAM keeps
                                                         * only the first 0x8000 as its copy, SEASON_MIRROR) */
uint32_t season_linedata(void);
#define SEASON_SAVE season_save_bytes()
#define SEASON_MIRROR 0x8000u
#define SEASON_LINEDATA season_linedata()
#define SAVE_BYTES() (RULE(RULE_SEASON) ? SEASON_SAVE : 0x2000u)
void season_league_power_on(void);                       /* (the season's league: a roster set of 32 teams plays the LEAGUE=32 season) */
void season_clear_save(void);
void season_game_setup(void);                         /* optsetup94.asm GameSetUp: jmp (GameSetUpSeason).l */
int season_batch_sum(void);
/* the season's places in the cartridge's code (mods/season/season_hooks.c; each the IF SEASON=1 block of NHL94Genesis src named) */
uint32_t season_begin_clear_end(void);                  /* hockey94.asm Begin: the RAM cleared through $E11C */
void season_begin(void);                                /* (clr.l framermapptr) */
void season_restore_team(struct Team *tm);              /* restoreteams: SetSeasonInjuries */
void season_check_injury(void);                         /* CheckInjury: jmp SeasonShowInjury */
void season_cup_won(void);                              /* clockcont .sc: cupwinner */
uint32_t season_framer_map(void);                       /* print94.asm Framer: a season screen's frame map, 0 none */
uint16_t season_attrib_adjust(uint16_t d0, uint16_t player, uint16_t team);   /* scout94 / cards94: SeasonAttribAdjust */
int season_attrib_rating(uint16_t player, struct Team *tm);   /* stats94.asm SeasonAttribRatingHook: 0 out (no AttribAdjust) */
int season_saved_rosters(void);                         /* the saved rosters are in play (sflags11 bit 6 clear) */
int season_running(void);                               /* the season's code is running (its screens are up) */
int season_game(void);                                   /* a season game is on (GameFlags bit 3) */
int season_keep_hotcold(void);                          /* scout94.asm: a season game keeps its hot / cold tables */
uint16_t season_ot_clock(uint16_t d0);                  /* hockey94.asm ResetClock: SeasonOTClock, the overtime's length (10:00, a league's 5:00) */
int season_playoff_ot(void);                            /* hockey94.asm clockcont_0 .eop: SeasonPlayoffOT, a season playoff game (OT until a goal, as 95) */
int season_shoot_rounds(void);                          /* shootout94.asm CountShootoutGoals: SeasonShootRound (5, a season shootout's 3) */
int season_overtime(void);                              /* the league's format.ini overtime (SeasonFormat+SFOvertime): 0 a tie, 2 a shootout */
const uint8_t *season_starters(struct Team *tm);         /* crowd94.asm SeasonStarterListPtr (NULL: the team data's) */
int season_team_lines(struct Team *tm);                 /* setup94.asm InitTeamStructure: LoadTeamLines, 1 done */
void season_roster_team(uint16_t team);                 /* the saved roster in roster_team while it plays */
struct RosterTeam;
const struct RosterTeam *season_picture_ref(uint16_t *player, uint16_t *team);   /* DrawPlayerPicture: the saved roster's player's own team / slot (NULL: created) */
void season_rosters_put_back(void);
void season_save_reread(void);                         /* (save RAM changed under the game: work RAM's copy read again and checked) */
int season_setup_start(void);                           /* optsetup94.asm SetupStart: modes 5-11, 1 done */
int season_mode_set(uint16_t line, int16_t d2);          /* ChangeOption .set: 1 done */
struct Text season_mode_text(uint16_t mode);            /* PlayModeValues 5-11 */
void season_opening2(void);                             /* setup94.asm Opening2: SeasonMain */
void season_set_cont_teams(void);                       /* (after GameSetUp: SetContTeams) */
int season_game_over(void);                             /* GameOver: a season game's end, 1 done (does not return) */
void season_injury_begin(void);                         /* collide94.asm setInjuryType: bclr #1,sflags12 */
uint16_t season_fgtbyte(struct SortObj *checker, struct SortObj *hurt, uint16_t d0);   /* setInjuryType: SeasonFgtbyte */
void season_multi_injury(struct Team *tm, uint16_t slot);   /* out for the game: SeasonMultiGameInjury */
#define MOVES_STATE_SIZE 6
size_t moves_state_save(uint8_t *out);
int moves_state_load(const uint8_t *in);
/* NHL 95 Genesis's flags and shot timer (mods/moves/moves.c's state, which an extension's moves share) */
struct moves_shared {
    uint8_t flags;                          /* 95G's GameFlags: bit 0 a fake shot, 1 a drop pass, 2 a shot blocked */
    int16_t lastpuckc;                      /* (CheckNewCarrier's lastpuckc) */
    int16_t shottimer;                      /* frames since the last shot from $1E down; negative: none */
    uint8_t shotpflags;                     /* the shooter's pflags */
};
struct moves_shared *moves_shared(void);

/* another passing (an extension's: pass_on; asspassrec_pc, pass_glue and pass_wall with its one-timer too). In dopass: pass_speed (1: it set passspeed), pass_cpu_scatter (1: a computer's drop
 * pass to chk4pass's target was made, dopass ends), pass_goalie for a goalie's pass, to the receiver or NULL (1: the PC's hand off, not
 * passto's), pass_sound (the sound for the cartridge's snd); pass_toa0 at passtoa0's start (1: it did the PC's); chk4pass_pc at
 * chk4pass's start (its answer, -1 the cartridge's); asspassrec_pc at asspassrec's start (1: it did the PC's); pass_glue in puckglue (1:
 * no completed pass counted there, asspassrec counts it); pass_wall when the puck meets the boards (the pass in flight ends). Each
 * answers the cartridge's (0, -1, snd) with the rule off. No state of its own. */
int pass_on(void);                               /* 1: the passing above is the game's (dopass's own: none of the cartridge's pad passes) */
int pass_speed(const struct SortObj *o);
int pass_cpu_scatter(struct SortObj *o);
int pass_goalie(struct SortObj *o, struct SortObj *to);
int16_t pass_sound(int16_t snd);
int pass_toa0(struct SortObj *p, struct SortObj *o);
int chk4pass_pc(struct SortObj *o);
int asspassrec_pc(struct SortObj *o);
int pass_glue(void);
void pass_wall(void);
/* another one-timer (an extension's: onetimer_on): onetimer_input in doinput for a pad player once the faceoff and line change
 * tests are passed (1: it took the input), onetimer_noswitch at doinput_onetimer's start (1: done), onetimer_carrier_a for the
 * carrier's A (1: the PC's: none of the cartridge's A), onetimer_shot in doshot (1 the PC's forehand one-timer, 2 backhand, 0 none),
 * onetimer_off in dopass and when the puck hits the boards (the one-timer disarmed). asspassrec_pc is the PC's receiving with either
 * rule. The armed flag is in every state: PASS_STATE_SIZE bytes (pass_state_load(NULL): none, a state from before it) */
int onetimer_on(void);                           /* 1: the one-timer above is the game's (not the cartridge's C one-timer pass, A the line change) */
int onetimer_input(uint16_t d1, struct SortObj *o);
int onetimer_noswitch(uint16_t d1, struct SortObj *o);
int onetimer_carrier_a(uint16_t d1, struct SortObj *o);
int onetimer_shot(const struct SortObj *o);
void onetimer_off(void);

/* other games' goalies (an extension's; mods/cartridge.c the cartridge's): goalie_save, another game's goaliesave (1 when it made the save; 0 the cartridge's makes it);
 * goalie_wall_spa, the hop over the boards (assbench, asseben) */
int goalie_save(const struct PuckCross *pc, int16_t goalline, struct SortObj *gk);
/* the goalie's plays (checkanim): goalie_tick at the start (the poke's wait), goalie_busy while an
 * animation runs (the hold count on the knee), goalie_kneehold holding the puck (1: he kneels on it), goalie_poke at a carrier (1: a
 * poke check). The state's bytes: GOALIE_STATE_SIZE (goalie_state_load(NULL): none, a state from before them) */
void goalie_tick(struct SortObj *o);
void goalie_busy(struct SortObj *o);
int goalie_kneehold(struct SortObj *o);
int goalie_poke(struct SortObj *o);
uint16_t goalie_wall_spa(const struct SortObj *o, uint16_t spa);

/* RULE_TICKER_HL (mods/ticker/ticker.c): InitScores's randomd0 range, the other games' periods before the pregame (the cartridge's 3: 0-2) */
uint16_t ticker_init_periods(void);
void fadehold_start(void);                                    /* mods/fadehold: puckfaceoff2's fade start, held (RULE_FADEHOLD) */
void fadehold_vblank(void);                                   /* mods/fadehold: VBlank's count of the frames handed over */
void matchupsync_now(void);                                   /* mods/matchupsync: DrawMatchupPictures' colours at once (RULE_MATCHUPSYNC) */
uint32_t penname_fit(void);                                  /* mods/penname: GetPlayerName, a long name shortened to fit (RULE_PENNAME) */
uint32_t goalname_fit(uint16_t player, struct Team *tm, const uint8_t *count); /* mods/penname: FormatPlayerName cut to the goal box (RULE_PENNAME) */
void ticker_after_init(void);                    /* (RULE_TICKER_HL: one other game close in its 3rd period, so the pregame has a highlight) */

/* another three stars (an extension's: stars_rule_on). stars_begin at the game's end (PeriodOver_sp's start, gsp 4) runs them (it does
 * not return; their end starts PeriodOver_sp again, and there it returns, as without the rule or in the demo); stars_tick each game frame after updateplayers; stars_on while they run (the
 * referee and the cartridge's box stay away). stars_view_hook (the host's, NULL none) gets the PC's text overlay each frame of them:
 * ovl its timer (UpdateTextOverlay's ovltimer, -1 closed), star the one announced (2 third ... 0 first, -1 none), his number, name and
 * team abbreviation */
struct stars_view { int on, ovl, star, number; char name[32], abbr[8]; };
extern void (*stars_view_hook)(const struct stars_view *v);
void stars_begin(void);
void stars_tick(void);
int stars_on(void);
int stars_rule_on(void);                         /* 1: the three stars above are the game's (stars_tick, stars_begin; no box) */

/* another Stanley Cup presentation (an extension's: cup_rule_on). cup_begin from clockcont_0's cup branch (a3 the winning team's first
 * object; it gives the six their assignments), cup_tick each game frame after updateplayers, cup_camera at checkwindow's start (1: it
 * moved the camera), cup_stanley the astanley slot, cup_score_spot assscore's spot, cup_end at PeriodOver_sp; cup_on while it runs.
 * cup_presenter_pc (the host's): the presenter's NHL 95 PC picture now, -1 none */
#define CUP_PRES_FRAME 0x400              /* (the presenter's frame in all his animations: no cartridge sprite, a number past the cartridge's frames, 0 in a replay's 10 bits) */
void cup_begin(struct SortObj *a3);
void cup_tick(void);
int cup_camera(void);
void cup_stanley(struct Team *tm, struct SortObj *o);
void cup_score_spot(struct SortObj *o);
/* another assscore's start (an extension's: celebrate_on): player o, if he has the puck, leaves it (assscore) */
void celebrate_drop(struct SortObj *o);
void cup_end(void);
int cup_on(void);
int cup_rule_on(void);                           /* 1: the cup's presentation above is the game's (src/: cup_tick, cup_begin ...) */
int celebrate_on(void);                          /* 1: celebrate_drop is the game's */
int cup_presenter_pc(void);

/* mods/expansion/crowdice.c: after dodmalist, the rink map's centre ice cells drawn again in the crowd's line when the home team's centre ice
 * is in the crowd's colours (its picture's header); from..to: the DMA list it just ran. The cartridge's centre ices: nothing */
void crowd_ice_fix(const uint8_t *from, const uint8_t *to);
/* mods/expansion/icefull.c: a whole-circle centre ice (the roster set's TeamGfxList picture with header byte 2, ART_ICE_FULL; RULE_ICECREST 2
 * and 3), as the NHL 94 Genesis ROM's expansion mod draws it (XLoadHomeTeamGfx, XIceRows: NHL94Genesis docs/CENTRE_ICE_ROM.md).
 * ice_full_header: the home team's picture when it is one (NULL: the cartridge's way); ice_full_load: LoadHomeTeamGfx for it, its
 * tiles and map patches -> start (the char after the rink's 24-tile hole, as the stock load gives); ice_full_rows: after dodmalist,
 * the rink map rows the list just copied get the crest's cells again */
const uint8_t *ice_full_header(uint32_t *gfx);
uint16_t ice_full_load(const uint8_t *h, uint32_t gfx, uint16_t start);
void ice_full_rows(const uint8_t *h, const uint8_t *from, const uint8_t *to);
/* ShowReplayIcon's 8 x 4 cells of the rink map (map: its map header) just drawn at printx, printy: those naming a rink char the crest
 * took, at its copy (the ROM's XIceIcon) */
void ice_full_icon(uint32_t map, uint16_t printx, uint16_t printy);

/* mods/moves/anims.c: the animations the PC's pictures need. Their frames are numbered from MODF_BASE (below the 1024 a replay keeps): mod_frame
 * is the cartridge's frame a mod frame stands for (its art, its hot spot, its save odds; any other frame is itself), mod_frame_pc the PC's
 * picture (-1: none). Their animations are MOD_SPA and up (mod_spa_table, which spa_table asks) */
#define MODF_BASE 0x360
#define MODF_BASE2 0x34E                    /* (and once those are all given, the numbers after the cartridge's last frame, 845, up to MODF_BASE) */
static inline int is_mod_frame(unsigned fr) { return (fr >= MODF_BASE && fr < 0x400) || (fr >= MODF_BASE2 && fr < MODF_BASE); }
#define MOD_SPA 0x5000u
uint16_t mod_frame(uint16_t fr);
int mod_frame_pc(uint16_t fr);
const uint8_t *mod_spa_table(uint16_t spa);
const uint8_t *pc_timing_table(uint16_t spa);   /* (an extension's timing of a cartridge animation, NULL for the cartridge's: spa_table asks) */
/* anims_mf: the mod frame of NHL 95 PC picture pc, standing for the cartridge's frame cart (an extension's frames are given after the
 * game's own, in the order it asks for them); anims_mf_of: pc's mod frame, -1 none */
int anims_mf(int pc, int cart);
int anims_mf_of(int pc);
/* an extension's animations (mods/cartridge.c: none): table(n) the SPAlist-format table of mods/moves/anims.h number n that the game
 * leaves to it (NULL: none); table(-1) once the game's own frames are given, NULL (an extension gives its mod frames there, anims_mf) */
struct anims_ext {
    const uint8_t *(*table)(int n);
};
extern const struct anims_ext *const anims_ext;

/* RULE_CD_COLOURS: a uniform's 16 colours (c) as the Sega CD has them, for the cartridge team art
 * (rosters_art) on the side away (0 home, 1 away); a colour changed only where it is the cartridge's */
void cd_colours(uint16_t art, int away, uint16_t c[16]);   /* (mods/segacd/colours) */

/* another way to run the lines, an extension's (native/ext.h; NULL here: the cartridge's lines). While on() is 1 the game asks it:
 * line: SetPlList's line set (the players on the ice); energy: getlinee of its own lines (tmline 8 and over); choice: getlchoice2
 * (tab: lchoice_tab) at even strength, -1 the cartridge's; name: a line's name where the game prints linelist; edit: the line
 * editor's line on opening; compline: CompLine (the computer's line); distinct: InitTeamLines, after the cartridge's */
struct lines_ext {
    int (*on)(void);
    const uint8_t *(*line)(struct Team *tm);
    uint16_t (*energy)(uint16_t line, struct Team *tm);
    int16_t (*choice)(int16_t choice, int16_t d2, struct Team *tm, const uint8_t *tab);
    void (*name)(uint16_t line);
    uint16_t (*edit)(const struct Team *tm);
    void (*compline)(struct Team *team, struct Team *o);
    void (*distinct)(struct Team *tm);
    /* (NULL: none) box: SetLCmode2, after the team's name; the line editor's own lines (src/stats.c): ed_draw DrawLineIcons (slot the
     * cursor's, redrawn the group last drawn, player and attr the cursor's man and colour out), ed_move the slot the cursor moves to
     * (-1 none), ed_defence 1 when the slot takes a defenceman, ed_set SetLineSlot */
    void (*box)(struct Team *tm);
    void (*ed_draw)(struct Team *tm, uint8_t slot, uint8_t *redrawn, uint16_t *player, uint16_t *attr);
    int (*ed_move)(uint8_t slot, int by);
    int (*ed_defence)(uint8_t slot);
    void (*ed_set)(uint8_t player, uint8_t slot, struct Team *tm);
};
extern const struct lines_ext *const lines_ext;
/* a computer opponent that decides better (an extension's): its decisions only, through the cartridge's own routines (skating,
 * checks, shots, passes, saves and the rules stay the game's). cpu_ext NULL: the cartridge's computer; a hook's -1 (or v, or 0):
 * the cartridge's for that player then. Coordinates are the rink's */
struct cpu_ext {
    void (*frame)(void);                                            /* updateplayers' start */
    int (*reload)(const struct SortObj *o, int v);                  /* a decision timer's next wait (v: the cartridge's, from aioff / aidef) */
    int (*steer)(const struct SortObj *o);                          /* frames between skateto's new directions (the cartridge's $C) */
    int (*carrier)(struct SortObj *o);                              /* asspuckc's look for a shot or a pass: -1 the cartridge's, 0 neither,
                                                                     * 1 he shot or passed (his assignment is over) */
    int (*shooting)(struct SortObj *o);                             /* assshoot each pass: 1 it was a fake (no shot) */
    int (*check)(struct SortObj *o);                                /* check4check: -1 the cartridge's, else done */
    int (*defend_to)(const struct SortObj *o, int16_t *x, int16_t *y);  /* assdefd, asswingd, asscenterd's spot: 1 changed */
    int (*faceoff)(struct SortObj *o);                              /* assfaceoffpl, the computer centre: -1 the cartridge's, else done */
    int (*pull)(int16_t y, struct Team *a1, struct Team *a2);       /* CPgoalie: -1 the cartridge's, 0 not now, 1 pull him */
    int (*padlike)(const struct SortObj *o);                        /* 1: the rules treat o as a pad player (pfjoycon's values) */
};
extern const struct cpu_ext *const cpu_ext;
/* the CPU opponent's state (mods/cpu/cpu.c: what it has read of your habits, a fake to come), CPU_STATE_SIZE bytes in every state
 * (native/rules.c); cpu_state_load(NULL) starts it afresh. cpu_bench_team: --cpu-bench T (1 or 2 the team that plays the row's
 * level, 3 both; both teams the computer's), cpu_bench_seed its dice */
#define CPU_STATE_SIZE 24
size_t cpu_state_save(uint8_t *out);
void cpu_state_load(const uint8_t *in);
extern int cpu_bench_team, cpu_bench_seed;
void pass_cpu_drop(struct SortObj *q);           /* (an extension's NHL 95 PC drop pass to q for the computer: dopass then passes to him) */
/* RULE_SCORE92 (mods/scorebox92/scorebox92.c): setupice's tiles from c (the two logos, 8 tiles) -> the next free tile; printscores1's box
 * inside its frame. score92_logo (mods/scorebox92/host/scorebox92.c): team's logo, 16 x 16 RGB over black; -1 none (black) */
uint16_t sb92_load(uint16_t c);
void sb92_draw(void);
int score92_logo(uint16_t team, uint8_t rgb[16 * 16 * 3]);
/* score92_made (mods/scorebox92/host/scorebox92.c): side's (0 home, 1 visitors) logo made: its full-colour picture, its 4 tiles
 * as put in VRAM at tile first, their map words, and the Genesis colour each pixel was given (the host's full-colour logo over
 * them: score92color.h) */
void score92_made(int side, int first, const uint8_t rgb[16 * 16 * 3], const uint8_t tiles[128], const uint16_t attrs[4], const uint8_t shown[16 * 16 * 3]);
/* RULE_PCSPRITES (mods/pcsprites/pcsprites.c, the ROM's mods/pcsprites in C): the jersey templates' data (the ROM build's output/pcs files,
 * read at run time from the folder pcs_dir_hook names: never in the repository). pcs_frames: sort object sc's frame fr (art_fr:
 * video.c's art frame) in its team's template -> the template's frame table and *pfr the frame there; NULL the cartridge's.
 * pcs_piece_src: the 68k bus address of a piece's tiles (crest pieces built per player). pcs_colours: after setplayercolors (the
 * templates' palettes, the box men). pcs_load_home: LoadHomeTeamGfx (the bench tiles and centre ice in the template's slots).
 * pcs_load_fo: the face off's close-up tiles through the pair's joint slot table. pcs_crowd_frames: the box men's frame table
 * (Crowd.anim's shape) for crowd frame fr, NULL the cartridge's. pcs_far: a byte the VDP's DMA or remap reads on the bus (rom.c) */
const uint8_t *pcs_frames(int sc, uint16_t fr, uint16_t art_fr, uint16_t *pfr);
#define PCS_SC_GLOVES (-2)   /* (pcs_frames / pcs_piece_src's sc for the fight's gloves on the ice, glovestruct: the home team's template, palette line 2) */
uint32_t pcs_piece_src(int sc, const uint8_t *piece);
void pcs_colours(void);
uint16_t pcs_load_home(uint32_t gfx, uint16_t start);
uint16_t pcs_load_fo(uint32_t tiles, uint16_t start);
uint16_t pcs_fo_tile(int man, uint16_t tile);       /* (checkfo: man's piece tile, moved to his own copy of the close-up's tiles) */
struct Vid;
const uint32_t *pcs_fo_crest(uint16_t *start);       /* (RULE_FACEOFF_PC 2: [179][64] the close-up's chars' full-colour crest pixels, NULL off) */
void pcs_fo_men(struct Vid *v);                     /* (checkfo, before drawing: each taker's tiles in his own jersey, RULE_FACEOFF_PC) */
uint32_t pcs_home_nib(void);                     /* (mods/expansion/icefull.c: PcsBenchFix + the home jersey's nibble table, 0 off) */
void pcs_crowd_reloaded(void);
const uint8_t *pcs_crowd_frames(int16_t fr);
#define PCS_BOX_VRAM 0x680                       /* (the box men's chars: VRAM $D000-$D37F, free on the rink screens) */
#define PCS_BENCH_VRAM 0x6C5                     /* (the benches' PC men, 26 chars: VRAM $D8A0-$DBDF, past a full-circle crest's
                                                  * hold copy at $69C, at most 41 chars) */
void pcs_bench_rows(const uint8_t *from, const uint8_t *to);   /* (after dodmalist: the bench cells at their own chars) */
void pcs_bench_anim(void);                                     /* (setvideo: the bench men move) */
int pcs_bench_men(void);                                      /* (the benches show the PC's men: mods/benchstaff/host/benchstaff.c leaves the goalie to it) */
const uint8_t *pcs_far(uint32_t addr);
extern const char *(*pcs_dir_hook)(int k);      /* (the host: the k-th folder to look for the data in, NULL past the last) */
/* the select-sides screen's jersey selector (native/frontend.c): team's choices on side away (0 home, 1 visitors), their names;
 * 0 when the row is off or there is no data. pcs_jersey_skater: choice k's skater (NHL 95 PC's anthem frame in the jersey's
 * template colours) into out (ow x oh, 0xAARRGGBB with rgb() the host's colour of a Genesis word); 0 drawn. pcs_jersey_picked:
 * side's team (-1: a new screen) and the choice */
int pcs_jerseys(int team, int away, const char **names, int max);
int pcs_jersey_skater(int team, int away, int k, uint32_t *out, int ow, int oh, uint32_t (*rgb)(uint16_t));
void pcs_jersey_picked(int side, int team, int k);
const char *pcs_status(void);                    /* (what the data's load found: the Game page's help, the log) */
#ifdef NHL94_VANILLA
#define CPU_EXT 0
#else
#define CPU_EXT (cpu_ext != 0)
#endif
/* the rules' pad player: pfjoycon, or a computer player an extension plays by a pad's values */
#define PAD_RULES(o) (((o)->pflags & (1 << pfjoycon)) || (CPU_EXT && cpu_ext->padlike(o)))
/* the rink's size across (an extension's wider rink, a rule of play: both ends of an online game the same): side the side boards'
 * x ($88), dot the face off dots' x ($46), cam the camera's reach either side of the middle ($3C); NULL: the cartridge's rink.
 * Only what is measured from the side boards or the dots moves with it: the nets, the creases and the lines up and down stay,
 * but for blue: how far the blue lines (and what is measured from them: the offside, the zones, the neutral zone's face off
 * dots) are moved toward the red line (0: the cartridge's, $55 from it). BL(k): the cartridge's distance k from the red line
 * of something at or measured from a blue line, on this rink. xs: the skaters' movement across the rink (x), in 256ths of the
 * cartridge's (0 or 256: as it is), so a wider rink is crossed in the cartridge's time; the goalies and the puck move as they do.
 * cut, cutd: a shorter rink (an arena under 200 feet): cutd of the rink's length is left out each side of the red line, from cut
 * away from it (0: none). The game plays the cartridge's rink with that strip of ice gone: what moves onto its near edge is at its
 * far edge (src/logic.c rink_cut), and the picture closes over it (src/view.h view_y, view_vpos). cuts: where the picture leaves
 * the same length out beside the boards (the benches and the boxes are not cut through). cutdn: the strip's length on the near
 * side (y below the red line; 0: cutd), where a rink of whole tile rows leaves out more on one side (mods/arenas/arenas.c) */
struct rink_size { int16_t side, dot, cam, blue, xs, cut, cutd, cuts, cutdn; };
const struct rink_size *rink_size(void);
/* the rink map updatescroll queues rows from (the cartridge's Rinktilelist or RevRinkTilelist map, past its header offset): a
 * shorter rink's own (mods/arenas/arenas.c, served to the VDP's DMA on the 68k bus: arenas_bus), else map */
uint32_t rink_map(uint32_t map);
int arenas_bus(uint32_t addr, uint8_t *v);   /* (native/main.c read68k: a byte of a shorter rink's map, 1 if addr is one) */
const struct rink_size *arena_rink(void);    /* (mods/arenas/arenas.c: RULE_ARENAS's rink for the home team's arena, NULL the cartridge's) */
#ifdef NHL94_VANILLA
#define rink_map(map) (map)
#define RINK_SIDE 0x88
#define rink_cut(y0, y) ((void)(y0), (y))
#define RINK_DOT 0x46
#define RINK_CAM 0x3C
#define BL(k) (k)
#else
int16_t rink_cut(int16_t y0, int16_t y);   /* (src/logic.c: a move from y0 to y over a shorter rink's cut) */
#define RINK_SIDE (rink_size() ? rink_size()->side : 0x88)
#define RINK_DOT (rink_size() ? rink_size()->dot : 0x46)
#define RINK_CAM (rink_size() ? rink_size()->cam : 0x3C)
#define BL(k) ((int16_t)(rink_size() ? (k) - rink_size()->blue : (k)))
#endif
#ifdef NHL94_VANILLA
#define LINES_EXT 0
#else
#define LINES_EXT (lines_ext && lines_ext->on())
#endif
#define LINES_ED (LINES_EXT && lines_ext->ed_draw)       /* (the line editor's lines an extension's: src/stats.c) */
