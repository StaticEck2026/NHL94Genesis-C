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
struct SortObj;
struct PuckCross;

enum {
    RULE_WEIGHT_FIX,            /* 1: a check's weights summed in full (the original's 8-bit sum wraps,
                                 * so a heavy skater checked by a lighter pad player falls easily) */
    RULE_VIEW,                  /* the rink 320 wide (src/view.h): 1 the picture alone (16:9 Widescreen gives it; the game plays
                                 * by the cartridge's 256), 2 "wide play": the camera moves less, players count as off screen
                                 * further out (a pad takes its goalie later) */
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
    RULE_HOLD,                  /* play waits between a goal, a penalty or a penalty shot and the next face off for
                                 * about as long as NHL 95 PC's announcer takes to say it (mods/hold.c) */
    RULE_FIGHT,                 /* NHL 93's fighting (mods/fight.c): hard checks between opposing skaters can start a fight */
    RULE_ANNOUNCE,              /* the rink announcer's timing (mods/hold.c): 1 the speech starts with the goal or penalty and play waits
                                 * until it is done, 2 a home goal's speech waits for the goal song to end */
    RULE_REFEREE,               /* 1: NHL 95 PC's referee in play (mods/referee.c): skaters bounce off him, the puck deflects
                                 * off him, a check knocks him down, every third knock down a penalty */
    RULE_ANTHEM,                /* the national anthem before the first face off (mods/hold.c): 1 NHL 95 PC's song, 2 NHL 96 PC's
                                 * recording. The players line up and the drop waits for the anthem's own length, fixed per
                                 * recording: every machine waits the same whether it has the PC game's files or not */
    RULE_SIREN,                 /* the goal siren the rink announcer waits for (RULE_ANNOUNCE 2, mods/hold.c): 1 NHL 95 PC's, its fixed
                                 * 7 seconds (the Game page's PC goal siren row sets it from the file the host has). The cartridge's
                                 * siren plays in the game either way; the host that has the PC's file plays that in its place */
    RULE_PENALTIES,             /* NHL 96 Genesis's double minors (mods/penalties.c): 1 as 96G, 2 also served as the NHL does (a power
                                 * play goal ends only a double minor's running 2 minutes, never a major) */
    RULE_FAKESHOT,              /* the fake shot (mods/moves.c): 1 NHL 95 PC's (B or A early in the wind up), 2 NHL 95 Genesis's (A let go
                                 * in the attacking zone) */
    RULE_DROPPASS,              /* the drop pass (mods/moves.c): 1 NHL 95 PC's (a pass to a trailing team-mate when the lane ahead is
                                 * shut), 2 NHL 95 Genesis's (A with the pad pulled back) */
    RULE_SHOTBLOCK,             /* blocking shots (mods/moves.c): 1 NHL 95 PC's (dives, slides and knee blocks), 2 NHL 95 Genesis's (the
                                 * kneeling block) */
    RULE_GOALIE,                /* the goalie's saves (mods/goalie.c): goaliesave by 1 NHL 95 PC's rules, 2 NHL 96 Genesis's, 3 NHL 95
                                 * Genesis's, 4 NHL 96 PC's (and the goalie's own hop over the boards, but in 3) */
    RULE_FIGHT_RATINGS,         /* 1: with RULE_FIGHT, each skater's fighting on NHL 93's scale, from NHLPA 93 and NHL 96 PC (the player's own
                                 * files, the host's in a session: native/fightrate.c); 0 the cartridge's (mods/fight.c fight_rating) */
    RULE_TICKER_HL,             /* 1: ticker highlights from the pregame (mods/ticker.c): InitScores plays 0-3 periods of the other games, not
                                 * 0-2, so the pregame's UpdateScores can send a close game to overtime and DoHiLights plays it there */
    RULE_PENCALL,               /* 1: with RULE_REFEREE, NHL 95 PC's penalty call (mods/referee.c): no fade at the whistle; the referee skates to
                                 * the timekeeper's side and signals the call, then a cut to the penalty screen, and a cut back from it */
    RULE_PCTIMING,              /* 1: NHL 95 PC's timing for animations the cartridge also has (mods/anims.c pc_timing_table, which spa_table
                                 * asks): the hold and the held player's flail 30 not 40, the goal pump's raised arm 16 not 8, the goalie's
                                 * ready stance by direction (180 and 240, 130 and 300 ...) with the PC's two ready pictures */
    RULE_FACEOFF,               /* 1: NHL 95 PC's face off (mods/faceoff.c): the centres' stance, wait, ready, swing and poke (assfaceoffpl,
                                 * faceoffinput), a full swing that locks his stick where it was, and the PC's draw (Endfaceoff) */
    RULE_STARS,                 /* 1: NHL 95 PC's three stars after the game (mods/stars.c): each star announced and skating out on the ice
                                 * (StartThreeStars), not the cartridge's "Stars of the Game" box in the referee's window */
    RULE_PASSING,               /* 1: NHL 95 PC's passing (mods/pass.c): dopass's speed and sounds, passtoa0's hop and time, the computer's
                                 * chk4pass (its drop passes, the goalie's lane), the receiver's asspassrec (skatetopuck, PassCompleted) */
    RULE_ONETIMER,              /* 1: NHL 95 PC's one-timer (mods/pass.c): a pass, then C while it travels gives the pad to the receiver, who
                                 * aims with the pad and one-times it as it arrives (assonetimer), B or A early in the wind up fakes it; A with
                                 * the puck is the line change at once, not the cartridge's one-timer pass; computer receivers by OneTimerChk */
    RULE_BENCHFALL,             /* a check over the bench boards (mods/benchfall.c): 0 the cartridge's, 1 NHL 95 PC's (its fall over the
                                 * boards, then at x -0A0h behind them and its hop back, SPAwallright), 2 either by randomd0(2) at each fall */
    RULE_CUP,                   /* 1: NHL 95 PC's Stanley Cup presentation at the end of the game that wins the cup (mods/cup.c): the winner
                                 * nearest the bench door takes the cup from the presenter there and lifts it (clockcont_0, assboxenter,
                                 * assbenchside, assstanley), the cup's camera, the others to the middle; not the cartridge's skate with it */
    RULE_PCLINES,               /* 1: NHL 95 PC's lines (mods/pclines.c): four forward lines and three defence pairs, a pair turning over with each
                                 * forward line change (tmlcnt); the box's A B C the forward lines not last on; the computer's CompLine and
                                 * coach (coachlinetab, UpdateCoachModes) */
    RULE_CELEBRATE,             /* 1: NHL 95 PC's assscore (mods/cup.c celebrate_drop): a skater who starts to celebrate with the puck (the final
                                 * horn of a win) leaves it there, puckc -1 and the puck from 18h to 1Ah; the cartridge's keeps it, and one
                                 * whose shot wind up the celebration cut off cannot skate until C is pressed again (ShotMode waits) */
    RULE_SKIP,                  /* 1: NHL 95 PC's skip between plays (mods/hold.c hold_skip): B or C on a player's pad while the face off is set up
                                 * and held for the PC's between-play (the skate to the spots, the announcer, the anthem) ends it at once, as
                                 * doinput's introskipped and puckfaceoff2 do: everyone at his spot, a fade in, the board's message gone */
    RULE_COUNT
};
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
/* debug (mods/fight.c's checkfight): the host's "the next check starts a fight" (FIGHT typed, offline); 1 once, then 0. NULL: none */
extern int (*fight_cheat_hook)(void);

#endif

/* RULE_HOLD (mods/hold.c): the stoppage's pause (NHL 95 PC's between-play time; RULE_ANNOUNCE also uses it, for the speech). hold_for makes the next face off wait
 * until frames vblanks have passed since now (a later call adds to what is left); hold_wait is 1 while it
 * must; hold_reset forgets it (a state loaded). The wait is in the game's own vblank count, not in audio:
 * every machine of a session waits the same, with the announcer or without. */
void hold_for(int frames);
/* NHL 95 PC's rink announcer's line for a call (PA_GOAL ...: mods/pascript.c): its clips (the host's voice says them) and, from their
 * lengths in the bank, its frames (the stoppage's wait). last_pen_team: the team of the penalty said last in a run of them (-1 none),
 * which the next one's words depend on ("and number"), kept by the caller */
#define PA_CLIPS 24
struct pa_line { int n; char clip[PA_CLIPS][16]; };
void pa_script(int ev, struct Team *tm, int player, int a, int b, int *last_pen_team, struct pa_line *l);
int pa_line_frames(const struct pa_line *l);
const char *pa_abbr(uint16_t art);                  /* (95 PC's abbreviation of the cartridge's team art, NULL past 28) */
/* the stoppage's wait for the announcer's call (RULE_HOLD / RULE_ANNOUNCE): the host's voice is told (pa_hook) and the drop waits for
 * the line's length (mods/hold.c); the vanilla build: only the voice */
void hold_speech(int ev, struct Team *tm, int player, int a, int b);
void hold_anthem(int frames);
int hold_skate_carry(int *x, int *y);               /* the puck in the referee's hand on his way to the dot, 256ths of a pixel (0: not now) */
/* the referee on his walk to the dot (NHL 95 PC's assrefgoalpa / assrefwhistle, then assrefdrop, with its skating: mods/hold.c): x, y
 * in 256ths of a pixel, his facing, his picture (REF_GLIDE ...) and the frames into it, his speed (the cartridge's units). own 0: the
 * game's (from where the game had him at the whistle: RULE_REFEREE's referee, else a stand in by assreffollow's spot); own 1: a
 * picture's own referee from sx, sy at speed vx, vy, on time with the game's (native/pcspr.c). 0: no walk */
struct hold_refpose { int x, y, dir, anim, at, vx, vy; };
int hold_skate_ref_pose(int own, int sx, int sy, int vx, int vy, struct hold_refpose *p);
int hold_skate_pending(void);                    /* 1 between the face off's set up and the walk's start (the referee stays where he is) */
void hold_skate_begin(void);                        /* the face off set up: the skaters' places before it moves them ... */
void hold_skate_arm(void);                          /* ... and after: with RULE_HOLD they skate from the first to the second */
void hold_skate_place(void);                        /* ... once the controlled players are picked: the skaters shown where they are on their way */
int hold_skate_ref(void);                           /* the referee's progress along his way to the dot, 0 to 256 (-1: none) */
int hold_anthem_time(void);                         /* the frames into the anthem's song; -1 when it is not playing */
int hold_anthem_pending(void);                      /* 1 once the anthem has been asked for, until the face off drops */
int hold_anthem_frames(int set, int home_art);      /* RULE_ANTHEM's wait for the home team's anthem (set: the rule's value) */
int hold_anthem_song(void);                         /* 1 while the anthem's song lasts (the cartridge's songs stay quiet) */
void hold_skate_puck(int *x, int *y, int *pickup);  /* where the referee picks up the puck (pickup 0: he comes on with it) */
int hold_skate_pstart(void);                         /* 1 while the skaters (and the referee) come on at the start of a period */
int hold_skating(void);                             /* 1 while the skaters walk to the spots (the drop's time waits for them) */
int hold_nofade(void);                             /* RULE_HOLD, a face off in the middle of play: no fade to black (1); RULE_PENCALL, back from the penalty screen: a cut (2) */
int hold_anthem_ref(int *x, int *y, int *dir, int *moving);   /* the anthem's referee: its place on the rink (1 while the anthem and the skate to the spots last);
                                                                 * moving: 0 standing, else his picture (REF_SKATE, REF_STOP) */
/* RULE_ANNOUNCE 2: a goal's speech (pa_hook PA_GOAL with these arguments) starts when the goal song has ended; the face off waits for
 * both. frames is the speech's length. hold_tick is called every game frame. */
void hold_goal_after_song(int frames, struct Team *tm, int player, int a1, int a2);
void hold_tick(void);
int hold_wait(void);
/* RULE_SKIP: d1 the pad's new presses (doinput's): 1 when B or C ended the between-play hold (the press is taken: nothing else
 * sees it, as the PC's doinput returns), 0 nothing to skip. hold_skips counts the skips (the host's board and anthem stop, not the game's) */
int hold_skip(uint16_t d1);
unsigned hold_skips(void);
void hold_reset(void);
/* the pause's state (mods/hold.c) and the face off's held back assignments (src/logic.c), kept in every state: HOLD_STATE_SIZE bytes.
 * hold_state_load(NULL): none (a state from before them); -1 for bytes that are not this game's, nothing changed */
#define HOLD_STATE_SIZE 372
size_t hold_state_save(uint8_t *out);
int hold_state_load(const uint8_t *in);
void hold_siren(void);                              /* the goal siren starts (RULE_SIREN: its fixed length from now) */
/* the siren's part of a state (HOLD_SIREN_SIZE bytes; NULL: none, a state from before it); -1 for bytes not this game's */
#define HOLD_SIREN_SIZE 3
size_t hold_siren_save(uint8_t *out);
int hold_siren_load(const uint8_t *in);
/* the referee's walk's part of a state, and the announcer's last penalty's team (version 16: HOLD_WALK_SIZE bytes; versions 13 to 15:
 * HOLD_WALK_SIZE_13, the walk alone; NULL: none, a state from before it: he walks from the puck); hold_walk_check -1 for bytes not
 * this game's */
#define HOLD_WALK_SIZE 10
#define HOLD_WALK_SIZE_13 9
size_t hold_walk_save(uint8_t *out);
int hold_walk_check(const uint8_t *in, size_t n);
void hold_walk_load(const uint8_t *in, size_t n);
#define FACEOFF_DEFER_SIZE 38
size_t faceoff_defer_save(uint8_t *out);
int faceoff_defer_check(const uint8_t *in);
int faceoff_defer_load(const uint8_t *in);

/* RULE_REFEREE (mods/referee.c): the referee is the game's own object, kept in every state. referee_update once a pass after
 * the skaters; referee_cx in checkplcoll's walk (skater o moved to x, y); referee_puck in checkpuckcoll's. referee_get: where
 * he is for the host's picture (0 while he is off the ice or the rule is off). The state's bytes: REFEREE_STATE_SIZE;
 * referee_state_load(NULL) starts him off the ice (a state from before him), -1 for bytes that are not a referee's. */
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
int referee_call_made(void);                        /* RULE_PENCALL: the call made, the penalty screen cut to (till the face off) */
int pencall_ready(void);                            /* RULE_PENCALL (chkprogress): 0 the cartridge's way; -1 the referee is still making the call;
                                                     * 1 he has made it: cut to the penalty screen (no fade) */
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
/* for the walk between plays (mods/hold.c): where the game's referee is and how he moves (0: RULE_REFEREE off or he is off the ice);
 * assreffollow's spot for a referee on that side (1: x > 0) of the play as it is now; his skating's rates in the cartridge's units
 * (playeracc's step, MaxSpeed's top: far 1 for the stopped clock's lower one, stopna's step) */
int referee_walk_from(int *x, int *y, int *vx, int *vy, int *dir);
void referee_follow_spot(int side, int *x, int *y);
void referee_rates(int far, int *acc, int *top, int *brake);
int referee_way(int ax, int ay, int bx, int by, int *wx, int *wy, int n);   /* his way between plays round the nets: corners, b last; the count */
int referee_drop_at_dot(void);                                             /* at the dot: the ticks left of his drop (from the face off's countdown), 0 before it */
int referee_in_net(int x, int y, int16_t *c, int16_t *s);                  /* in a net's frame (the cartridge's oval): 1, the way out */
#define REFEREE_STATE_SIZE 43                       /* (version 17 of the rules' part; 12 to 16: REFEREE_STATE_SIZE_12; 11: REFEREE_STATE_SIZE_11; 10: REFEREE_STATE_SIZE_10; 9 and before: REFEREE_STATE_SIZE_9) */
#define REFEREE_STATE_SIZE_12 38
#define REFEREE_STATE_SIZE_11 33
#define REFEREE_STATE_SIZE_10 29
#define REFEREE_STATE_SIZE_9 22
size_t referee_state_save(uint8_t *out);
int referee_state_load(const uint8_t *in, size_t n);

/* RULE_PENALTIES (mods/penalties.c): pen_minutes, the minutes of penalty pen whose Penaltylist entry has mins (InProgress, the
 * penalty summary); pen_goal_keep, at a power play goal (PenGoalStuff) for player box of team tm in the box, his tmpdst word st:
 * -1 he goes out (the cartridge's), -2 not him (the next one), else he stays, the goal counts, and this is his tmpdst now */
uint8_t pen_minutes(uint16_t pen, uint8_t mins);
int32_t pen_goal_keep(const struct Team *tm, uint8_t box, uint16_t st);

/* RULE_FAKESHOT, RULE_DROPPASS, RULE_SHOTBLOCK (mods/moves.c), NHL 95's moves. moves_frame once a game frame (95G's CheckNewCarrier and
 * ShotTimer); moves_fake_pc in doinput_ispc's shot mode (d1 the new presses: 1 the wind up became a fake); moves_fake_g where A let go
 * passes (1: a fake shot or nothing, no pass); moves_fake_pending in SetShotMode (1: a 95G fake is starting, skip the penalty shot
 * box), moves_shot_spa the wind up it starts, moves_fake_end at doshot (1: the fake ends there, no shot); moves_drop_g where A is
 * pressed (d3 the held pad: 1 a drop pass starts); moves_dropping in dopass (1: a 95G drop pass), moves_pass_spa its swing,
 * moves_drop_time in passtoa0 (t the eighths of a second to the meeting, 1 a drop), moves_drop_loose for a drop to nobody,
 * moves_scatter (1: the pass was dropped to rcv, dopass ends); moves_block_hold in Holdplayer with no impact (1: a block started),
 * moves_block_cpu at check4check's start and moves_block_try at its end; moves_blocking in puckstick (1: his stick deflects the puck,
 * no steal, no catch). The state's bytes: MOVES_STATE_SIZE (moves_state_load(NULL): none, a state from before them) */
/* RULE_FACEOFF (mods/faceoff.c), NHL 95 PC's face off: faceoff_pc_pl at assfaceoffpl's start, faceoff_pc_input in faceoffinput once
 * the pull's direction is taken (d1 the new presses), faceoff_pc_drop in Endfaceoff once the face off is over (the winner and the
 * puck's way). Each 1 when it did the PC's (the cartridge's then does nothing), 0 the cartridge's */
int faceoff_pc_pl(struct SortObj *o);
int faceoff_pc_input(uint16_t d1, struct SortObj *o);
int faceoff_pc_drop(struct SortObj *puck);
/* RULE_BENCHFALL (mods/benchfall.c): benchfall_anim at updateanim's start (1: it played the PC's bench fall, the cartridge's then does
 * nothing); benchfall_pc: 1 while o plays the PC's (the host draws its pictures, by benchfall_pc_list: picture, time, ...) */
int benchfall_anim(struct SortObj *o);
int benchfall_pc(const struct SortObj *o);
const int16_t *benchfall_pc_list(int left, int d);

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
int moves_pass_lane(const struct SortObj *p, const struct SortObj *o);   /* (NHL 95 PC's PassLaneChk: 1 p's pass to o is a drop pass) */
void moves_scatter_pass(struct SortObj *o, struct SortObj *rcv);        /* (NHL 95 PC's ScatterPass: o's pass left on the ice for rcv) */
#define MOVES_STATE_SIZE 6
size_t moves_state_save(uint8_t *out);
int moves_state_load(const uint8_t *in);

/* RULE_PASSING (mods/pass.c), NHL 95 PC's passing (asspassrec_pc, pass_glue and pass_wall with RULE_ONETIMER too). In dopass: pass_speed (1: it set passspeed), pass_cpu_scatter (1: a computer's drop
 * pass to chk4pass's target was made, dopass ends), pass_goalie for a goalie's pass, to the receiver or NULL (1: the PC's hand off, not
 * passto's), pass_sound (the sound for the cartridge's snd); pass_toa0 at passtoa0's start (1: it did the PC's); chk4pass_pc at
 * chk4pass's start (its answer, -1 the cartridge's); asspassrec_pc at asspassrec's start (1: it did the PC's); pass_glue in puckglue (1:
 * no completed pass counted there, asspassrec counts it); pass_wall when the puck meets the boards (the pass in flight ends). Each
 * answers the cartridge's (0, -1, snd) with the rule off. No state of its own. */
int pass_speed(const struct SortObj *o);
int pass_cpu_scatter(struct SortObj *o);
int pass_goalie(struct SortObj *o, struct SortObj *to);
int16_t pass_sound(int16_t snd);
int pass_toa0(struct SortObj *p, struct SortObj *o);
int chk4pass_pc(struct SortObj *o);
int asspassrec_pc(struct SortObj *o);
int pass_glue(void);
void pass_wall(void);
/* RULE_ONETIMER (mods/pass.c), NHL 95 PC's one-timer: onetimer_input in doinput for a pad player once the faceoff and line change
 * tests are passed (1: it took the input), onetimer_noswitch at doinput_onetimer's start (1: done), onetimer_carrier_a for the
 * carrier's A (1: the PC's: none of the cartridge's A), onetimer_shot in doshot (1 the PC's forehand one-timer, 2 backhand, 0 none),
 * onetimer_off in dopass and when the puck hits the boards (the one-timer disarmed). asspassrec_pc is the PC's receiving with either
 * rule. The armed flag is in every state: PASS_STATE_SIZE bytes (pass_state_load(NULL): none, a state from before it) */
int onetimer_input(uint16_t d1, struct SortObj *o);
int onetimer_noswitch(uint16_t d1, struct SortObj *o);
int onetimer_carrier_a(uint16_t d1, struct SortObj *o);
int onetimer_shot(const struct SortObj *o);
void onetimer_off(void);
#define PASS_STATE_SIZE 1
size_t pass_state_save(uint8_t *out);
int pass_state_load(const uint8_t *in);

/* RULE_GOALIE (mods/goalie.c): goalie_save, another game's goaliesave (1 when it made the save; 0 the cartridge's makes it);
 * goalie_wall_spa, the hop over the boards (assbench, asseben) */
int goalie_save(const struct PuckCross *pc, int16_t goalline, struct SortObj *gk);
/* NHL 95 PC's goalie plays with RULE_GOALIE 1 and 4 (checkanim): goalie_tick at the start (the poke's wait), goalie_busy while an
 * animation runs (the hold count on the knee), goalie_kneehold holding the puck (1: he kneels on it), goalie_poke at a carrier (1: a
 * poke check). The state's bytes: GOALIE_STATE_SIZE (goalie_state_load(NULL): none, a state from before them) */
void goalie_tick(struct SortObj *o);
void goalie_busy(struct SortObj *o);
int goalie_kneehold(struct SortObj *o);
int goalie_poke(struct SortObj *o);
#define GOALIE_STATE_SIZE 4
size_t goalie_state_save(uint8_t *out);
void goalie_state_load(const uint8_t *in);
uint16_t goalie_wall_spa(const struct SortObj *o, uint16_t spa);

/* RULE_TICKER_HL (mods/ticker.c): InitScores's randomd0 range, the other games' periods before the pregame (the cartridge's 3: 0-2) */
uint16_t ticker_init_periods(void);
void ticker_after_init(void);                    /* (RULE_TICKER_HL: one other game close in its 3rd period, so the pregame has a highlight) */

/* RULE_STARS (mods/stars.c): NHL 95 PC's three stars. stars_begin at the game's end (PeriodOver_sp's start, gsp 4) runs them (it does
 * not return; their end starts PeriodOver_sp again, and there it returns, as without the rule or in the demo); stars_tick each game frame after updateplayers; stars_on while they run (the
 * referee and the cartridge's box stay away). stars_view_hook (the host's, NULL none) gets the PC's text overlay each frame of them:
 * ovl its timer (UpdateTextOverlay's ovltimer, -1 closed), star the one announced (2 third ... 0 first, -1 none), his number, name and
 * team abbreviation */
struct stars_view { int on, ovl, star, number; char name[32], abbr[8]; };
extern void (*stars_view_hook)(const struct stars_view *v);
void stars_begin(void);
void stars_tick(void);
int stars_on(void);
void stars_pick(void);                       /* PickThreeStars on the game's stats (testing: rulestest) */
int stars_get(int i);                        /* star i (0 first): team << 8 | roster slot, -1 none */

/* RULE_CUP (mods/cup.c): NHL 95 PC's Stanley Cup presentation. cup_begin from clockcont_0's cup branch (a3 the winning team's first
 * object; it gives the six their assignments), cup_tick each game frame after updateplayers, cup_camera at checkwindow's start (1: it
 * moved the camera), cup_stanley the astanley slot, cup_score_spot assscore's spot, cup_end at PeriodOver_sp; cup_on while it runs.
 * cup_presenter_pc (the host's): the presenter's NHL 95 PC picture now, -1 none */
#define CUP_PRES_FRAME 0x400              /* (the presenter's frame in all his animations: no cartridge sprite, a number past the cartridge's frames, 0 in a replay's 10 bits) */
void cup_begin(struct SortObj *a3);
void cup_tick(void);
int cup_camera(void);
void cup_stanley(struct Team *tm, struct SortObj *o);
void cup_score_spot(struct SortObj *o);
/* RULE_CELEBRATE (mods/cup.c): NHL 95 PC's assscore's start: player o, if he has the puck, leaves it (assscore) */
void celebrate_drop(struct SortObj *o);
void cup_end(void);
int cup_on(void);
int cup_presenter_pc(void);

/* mods/anims.c: the animations the PC's pictures need. Their frames are numbered from MODF_BASE (below the 1024 a replay keeps): mod_frame
 * is the cartridge's frame a mod frame stands for (its art, its hot spot, its save odds; any other frame is itself), mod_frame_pc the PC's
 * picture (-1: none). Their animations are MOD_SPA and up (mod_spa_table, which spa_table asks) */
#define MODF_BASE 0x360
#define MODF_BASE2 0x34E                    /* (and once those are all given, the numbers after the cartridge's last frame, 845, up to MODF_BASE) */
static inline int is_mod_frame(unsigned fr) { return (fr >= MODF_BASE && fr < 0x400) || (fr >= MODF_BASE2 && fr < MODF_BASE); }
#define MOD_SPA 0x5000u
uint16_t mod_frame(uint16_t fr);
int mod_frame_pc(uint16_t fr);
const uint8_t *mod_spa_table(uint16_t spa);
const uint8_t *pc_timing_table(uint16_t spa);   /* (RULE_PCTIMING: the PC-timed copy of a cartridge animation, NULL for one the PC times the same) */

/* RULE_CD_COLOURS: a uniform's 16 colours (c) as the Sega CD has them, for the cartridge team art
 * (rosters_art) on the side away (0 home, 1 away); a colour changed only where it is the cartridge's */
void cd_colours(uint16_t art, int away, uint16_t c[16]);

/* RULE_PCLINES (mods/pclines.c): NHL 95 PC's lines. A forward line on the ice is tmline 8 + k (k 0-3; PP1 ... PK2 keep the
 * cartridge's 3-6). pclines_line: SetPlList's line set (the forward line with the pair on); pclines_energy: getlinee of a forward
 * line; pclines_choice: getlchoice2 (tab: lchoice_tab); pclines_name: a line's name (Fprintsmall linelist, Ln1-Ln4 the forward
 * lines); pclines_edit: the line editor's line on opening; pclines_compline: CompLine. pclines_f4_hook (the host's roster set,
 * NULL none): a team's fourth line's LW C RW (roster slot + 1), 1 when it has one. The state: PCLINES_STATE_SIZE bytes in every
 * save (pclines_state_load(NULL): none, a state from before it) */
const uint8_t *pclines_line(struct Team *tm);
uint16_t pclines_energy(uint16_t line, struct Team *tm);
int16_t pclines_choice(int16_t choice, int16_t d2, struct Team *tm, const uint8_t *tab);
void pclines_name(uint16_t line);
uint16_t pclines_edit(const struct Team *tm);
void pclines_compline(struct Team *team, struct Team *o);
void pclines_distinct(struct Team *tm);      /* InitTeamLines: lines 1-3 and the pairs with no man twice (the cartridge's own sets share men) */
extern int (*pclines_f4_hook)(uint16_t team, uint8_t f4[3]);
#define PCLINES_STATE_SIZE 16
size_t pclines_state_save(uint8_t *out);
int pclines_state_check(const uint8_t *in);
void pclines_state_load(const uint8_t *in);
