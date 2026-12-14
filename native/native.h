/* The native game: NHL '94 on pulseman (ext/pulseman), with the Z80's sound relay (src/z80.c)
 * feeding its FM chip. */
#pragma once
#include <stddef.h>
#include <stdint.h>
#include "mdrt/mdrt.h"
#include "mdrt/platform_sdl2.h"
#include "mdrt/net_udp.h"
#include "rosters.h"

extern mdrt *native_m;                  /* the console */

/* Overbar dest-rect + overlay keys (native/overbar_view.c). Call before mdrt_sdl_run. */

/* the game's session: from the snapshot into the game loop, until it stops */
void native_game(mdrt *m, void *user);
/* stop the session (the window closed, the run's frames done, lockstep finished): back out of the game */
void native_quit(void);
void native_test_poke(long frame);                    /* (test aid: NHL94_TEST_POKE, native/main.c) */
const char *native_save_path(void);              /* the save RAM's file in use (NULL: none): native/ext.h ext_season_at */
void native_power_on(void);
void native_power_on_again(void);                      /* (restart_at it) the game from its power on, on the console mdrt_power_on made new */
void native_script_reset(void);                        /* at every wait: a script's RESET, or --load-at's state, alone (main.c) */
/* after each frame: the frame count, for shots and the stop (main.c); wait: at one of the game's
 * vblank waits (else a vblank lockstep placed in the middle of its work) */
void native_frame_done(long frame, int wait);
/* a vblank now, in the middle of the game's work (hal_native.c) */
void native_vblank_now(void);
void native_idle_frame(void);             /* a frame with only the music's vblank: the game waits, the song plays on (hal_native.c) */
int native_in_vblank(void);              /* running the vblank's code */
void native_set_accesses(uint32_t n);    /* lockstep: the count of the game's port accesses (the oracle's) */
void native_set_sr(uint16_t v);          /* the 68k's status register, set without the unmask hook (a snapshot's) */
/* the HAL from master clock `start` of the relay's time (hal_native.c) */
void native_hal_start(mdrt *m, uint64_t start);

/* the game loop from setvideo's wait at a frame's end (main.c) */
void native_resume_game_loop(void);

/* states (state.c): pulseman's console and the game's parts (work RAM, the Z80 relay, the C
 * port's registers kept across routines, the HAL's clock), taken at the game loop's wait */
void native_states_init(mdrt *m, const char *path, int rewind);   /* path: the F9 / F10 file */
int native_load_state_file(const char *path);       /* 0: loaded (then run68k(native_resume_game_loop)) */
void native_save_state_at(long frame, const char *path);   /* headless: at the first game loop wait from frame on */
/* (a session's, the window's state_check) NULL when the session may load the state, else why not */
const char *native_state_check(const void *state, size_t size, void *user);
void native_states_wait(void);                       /* at each of the game's vblank waits, before the handshake */
int native_at_game_loop_wait(void);                  /* (lockstep.c: the routines the game is in) */
void native_track_routines(void);
void native_tracking_reset(void);
long native_frames(void);
extern void (*frontend_script)(void *m, uint16_t *b);   /* (test aid: --input in the window, main.c: the script's pads in place of the window's) */                            /* the game's vblank waits so far (hal_native.c) */
long native_handshakes(void);                        /* the handshakes this process made */
size_t native_hal_save(uint8_t *out);                /* the HAL's part of a state */
int native_hal_load(const uint8_t *in, size_t size);
long native_golden_lines(void);                      /* the golden run's lines so far (main.c) */

/* netplay (net.c): two players over UDP, the host pad 1 and the guest pad 2, from power on; a
 * rollback goes on from the game loop's wait. The window's sessions are made by its Online page
 * (or from the command line), headless runs' by --host / --join / --peer (mdrt_net_parse) */
#define NATIVE_ROM_CRC32 0x9438F5DDu                      /* "NHL 94 (UE) [!].gen" (SHA-1 7b1489ab...) */
typedef uint16_t (*native_input_fn)(int pad, int k);     /* the k-th pad this player plays (pad p + 1): its buttons now */
const char *native_net_identity(const char *setup);     /* setup: the command line's options that change the game */
int native_net_open(const mdrt_net_options *o, const char *setup, const void *settings, size_t settings_size, native_input_fn input,
                    char *err, size_t errsize);
int native_net_connect(void);                           /* headless: connected (0: refused, or gone; why on stderr) */
int native_net_four_way(void);                          /* the session plays pads 3 or 4 (EA's 4 Way Play in the ports) */
void native_net_start(mdrt *m);                         /* at power on, the states' parts added */
void native_net_stop_at(long frame);                    /* headless: the session ends at --frames */
void native_net_wait(void);                             /* at each of the game's waits, before the handshake */
extern int native_game_teams[2];
extern int native_game_user_side;                          /* the playoffs: the side of the user's playoff team as the game begins (0 away, 1 home), -1 none */
int frontend_sides_shot(const char *path);         /* --sides-shot: the select-sides screen to a PPM (headless) */
int native_apply_seats(const int team[4], int n);
void native_seats_later(const int team[4], int n);   /* the same, from the window's thread in the middle of a game: the game's thread sets them before its next play frame */   /* the pads' teams from the select-sides screen (cont1team ...): 0 when it is a demo and nothing was set */
int native_player_on_screen(int p, int *dx, int *dy);   /* the controlled player of pad p: picture pixels from the picture's middle */
int native_in_highlight(void);                          /* a ticker highlight is playing (StartHL2: gmode gmhl): nobody's player, no mouse arrow */
int native_menu_rows(int rect[][4], int max, int *n, int *sel, int *lr);   /* the game menu being read: rows on the 320x224 picture, the selected one; 0 none */
extern volatile unsigned native_menu_calls;
int native_in_replay(void);                          /* the instant replay is on (inside the pause menu, but not a menu: the mouse is its own there) */
extern volatile unsigned native_replay_entries, native_replay_passes;   /* ReplayMode's calls and its passes (each pass reads the pad once) */
extern void (*native_replay_pass_hook)(unsigned entries);   /* the game's thread, at each replay pass's pad read (frontend.c sets it: replaycam.c) */
int native_replay_banner(void);
int native_replay_pad(void);                         /* the pad the replay reads (getpzjoy's: the pad that paused), 0 .. 3 */
int replaycam_state(char *line, int size);
void replaycam_player_at(int i, int *x, int *y);    /* (tests) player i's middle: picture pixels from its middle */           /* (tests) the replay's camera and the frame it shows, as a line */                      /* the replay's banner is up (start pressed in it) */
void replaycam_pass(unsigned entries);               /* the mouse's camera moves in the replay (replaycam.c) */
int native_menu_waiting(void);                       /* the setup screen is inside its wait for a pad */
int native_menu_kind(void);                          /* which menu the game is reading: 1 pause, 2 setup, 3 line editor grid, 4 line editor player list */
extern volatile unsigned native_play_frames;          /* counts DoGameFrame calls: the window front end tells play from menus by it */                       /* (away, home) as it is called */
extern void (*native_game_start_hook)(void);           /* a new game begins (the game's thread; frontend.c sets it: the select-sides screen) */
void menuopts_use(const char *file, int all);            /* the setup screen's options kept in file (menuopts.c; NULL or "": not kept): its settings, all nine with all (a test's) */
void menuopts_power_on(void);                            /* at power on: the hook for them, none in a session */
int native_net_on(void);
int native_fight_cheat_take(void);                       /* debug: FIGHT was typed (the window, offline): the next check starts a fight; taken once */                                /* in a session (headless: from before power on) */
/* the session's settings (the host's, sent to the guests before power on): the next game's rules
 * and its roster set as a package (the save RAM is a new cartridge's on every machine). Made by the
 * player who may host (the window's Start, or the command line), applied by all at power on */
const void *native_net_settings(size_t *size);
void native_net_load_at(long frame, const char *path);   /* headless, the host: --net-load, a state for everyone */
void native_net_power_on(mdrt *m);                      /* in a session: its settings the next game's (before the rules and roster set power on) */
/* the session's rules (RULE_COUNT of them) into v, whether its roster set is one sent and whether this
 * player hosts it: 1, or 0 when the game has no session's settings (yet) */
int native_net_session(uint8_t *v, int *sent, int *host);
void native_net_close(void);
/* the window's sessions (its Online page; main thread): open one (0, or -1 with msg); poll it in the room every
 * frame (1 once its match has begun: the window powers the console on again for it); a session's console now
 * (no save RAM); leave; what it does (1 while it goes on; else why the last one ended) */
int native_net_window_start(const mdrt_net_options *o, native_input_fn input, char *msg, size_t size);
int native_net_window_poll(void);
int native_net_window_session(void);
void native_net_window_leave(void);
int native_net_window_status(char *line, size_t size);

/* game rules (rules.c; src/rules.h): the menu's catalogue, the next game's rules (the platform's
 * options_use, or the command line's --rule NAME=VALUE), set at power on, and the state part */
extern mdrt_sdl_option rule_options[];
void rules_next(const int *values, void *user);
void rules_next_get(uint8_t *v);
void rules_next_send(uint8_t *v);                        /* the same with the Widescreen setting's wide rink: what a host sends */
void rules_widescreen(int on);
int rules_widescreen_on(void);                           /* the Widescreen setting (16:9: the wide-view rink from the next power on) */                         /* the next game's rules' values (RULE_COUNT of them) */
int rules_next_set(const uint8_t *v, int count);         /* count of them (the rest Classic): 0, or -1 when one is out of range */
/* the menu's page: the rules (its options_use and options_changed) */
const mdrt_sdl_option *rules_page(int *count);
/* the menu's pages of them: Game rules, Speed */
void rules_page_use(const int *values, void *user);
int rules_page_changed(int which, int *values, void *user);
int rules_page_session(int *values, void *user);        /* the session's choices, for the pages (options_session) */
const char *rules_arg(const char *arg);   /* NULL, or what is wrong */
int rules_classic(void);                 /* the next game's are all the original's */
void rules_power_on(void);
size_t rules_state_save(void *user, uint8_t *out);
int rules_state_load(void *user, const uint8_t *in, size_t size);
int rules_state_rosters(const uint8_t *in, size_t size, uint64_t *hash);   /* a RULE part's roster set (0: the cartridge's): 0, -1 */

/* roster sets (rosters.c; src/rosters.h): a folder of text files (teams.csv, players.csv ...), made the
 * game's tables at power on (its art past the cartridge); the cartridge's own when none */
const char *rosters_error(void);         /* why the last call failed */
const char *rosters_next_dir(void);     /* the next game's set's folder ("": the cartridge's) */
void rosters_next(const char *dir);      /* the next game's (NULL or "": the cartridge's) */
/* the next game's roster set as a package's bytes (*out malloc'd: the caller's; a folder's files
 * packed, a package's as they are): their size, 0 (*out NULL) for the cartridge's, -1 */
long rosters_next_package(uint8_t **out);
int rosters_next_bytes(const uint8_t *b, size_t n);   /* the next game's built from a package's bytes (0: the cartridge's): 0, -1 */
/* the roster set a host sent (kept for the run), one of the Rosters page's: its index (listed when it
 * is not, read again for another), -1 when none was sent (or it is being read: ask again) */
int rosters_session_entry(void);
/* NHL 95 Genesis's ratings from the player's own image (rom95g.c), for the 1993-94 roster sets */
int rom95g_have(void);
int rom95g_ratings(const char *name, uint8_t nib[14]);   /* (by name: 1 found) */
void rom95g_key(const char *s, char *out, size_t size);
int rom95g_photo(const char *name, uint8_t px[48 * 48]);   /* (his NHL 95 photo, 48 x 48, colours 5 to 12: 1 found) */
const uint8_t *rom95g_image(uint32_t *size);                /* (the whole NHL 95 image, read once: season mode's pictures; NULL none) */
#define ROSTERS_BUILTINS 3
/* the setup menu's Rosters line (menuopts.c): want it, its value's words, a change (-1, 1) asked for on it */
void menuopts_rosters_line(int want, const char *(*word)(void), void (*change)(int));
void menuopts_link_line(int want, const char *(*word)(void), void (*change)(int));   /* (the setup menu's Link line: src/optsetup.c setup_link_*) */
void menuopts_setup_fast(int on);                        /* (the next power on straight to the setup screen) */                       /* (the roster sets built from the cartridge: the Sega CD's, 1993-94 opening night's and trade deadline's: list entries 1-3) */
int rosters_next_is_cartridge(void);
void rosters_power_on(void);             /* (a roster set that will not build: the cartridge's, and why on stderr) */
uint64_t rosters_hash(void);             /* this game's roster set: its checksum (0 the cartridge's) */
const char *rosters_dir(void);           /* its folder ("" the cartridge's) */
struct mdrt_vdp;
int pcs_fo_crest_on(void);                  /* RULE_FACEOFF_PC 2: the close-up's crest in full colour (mods/pcsprites/host/pcsprites.c) */
void pcs_fo_crest_present(const struct mdrt_vdp *v, uint32_t *pic, int w, int h, int pitch);
void pcs_fo_face_set(int on);               /* the Game page's Close-up faces: 0 the cartridge's, 1 NHL 95 PC's (mods/pcsprites/host/pcsprites.c) */
int pcs_fo_face_on(void);                    /* (on, and the close-up has its PC face data: RULE_FACEOFF_PC) */
void pcs_fo_face_present(const struct mdrt_vdp *v, uint32_t *pic, int w, int h, int pitch);
void pcsprites_start(void);                  /* RULE_PCSPRITES: its data folders and bus window (mods/pcsprites/host/pcsprites.c) */
const char *rosters_name(void);
int rosters_use(const char *dir, uint64_t hash);   /* a state's roster set (dir's, when its checksum is hash): 0, -1 */
int rosters_check(const char *dir, int describe);   /* it builds (described on stdout): 0, -1 */
uint32_t *rosters_picture(const char *name, int *w, int *h, int clear0);   /* clear0: colour 0 of each line is clear */
/* the roster set's extras for the picture alone: a team's alternate jerseys (colours.csv alt1 ...: how many, and alternate k's
 * 16 colours: 0, -1), and a photo's colour face (art/photos/colour/NAME.png) by the picture's address: 48 x 48 RGB, NULL none */
int rosters_jerseys(uint16_t team);
int rosters_fourth_line(uint16_t team, uint8_t f4[3]);   /* the roster set's fourth forward line (lines.csv F4: LW C RW, slot + 1), 1 when whole */
const char *rosters_jersey_name(uint16_t team, int k);
/* rosters_set_other_seasons: each team's alternates go on with its jerseys from the other roster set folders beside this one (the
 * Jersey library's "any season"), named with their season; read when a roster set is built (the picture's only) */
void rosters_set_other_seasons(int on);
int rosters_pc_jersey(uint16_t team, int which, uint8_t rgb[112][3]);   /* jersey which (0 home, 1 away, 2 + k alternate k)'s PC sprite colours
                                                                     * (0x90 ... 0xFF), the record it recolours (0 home, 1 away), or -1 */   /* alternate k's name (colours.csv's name column), or NULL */
int rosters_jersey(uint16_t team, int k, uint16_t c[16]);
const uint8_t *rosters_colour_photo(uint32_t pic, int kind);   /* (kind 2: the full-colour one, 3: the cartridge-colour one, before the Genesis colour one) */
const uint32_t *rosters_alt_logo(uint16_t team, int k);  /* alternate jersey k's crest (art/logos/dark/ABBR_alt<k+1>.png, or art/logos/): 48 x 48 0xAARRGGBB,
                                                        * NULL none; k -1: the team's logo for black (art/logos/dark/ABBR.png) */
/* the jersey team wears on side (0 home, 1 visitors), an extension's choice (native/ext.h ext_jerseys) or its usual one:
 * native_jersey_alt the roster set's alternate (1 ...) or 0 none; native_jersey_worn 0 home, 1 away, 2 + k alternate k */
int native_jersey_alt(int team, int side);
int native_jersey_worn(int team, int side);
/* an extension's edits to a team's jersey which (0 home, 1 away) for the PC sprites (pcspr.c): 1 if it has any; and those edits
 * made to rgb (the colour numbers 0x90 ... 0xFF), 1 if any. None here (native/ext_none.c) */
int classicjersey_pc_has(int tm, int which);
int classicjersey_pc(int tm, int which, uint8_t rgb[112][3]);
/* a cartridge frame's picture number in an extension's sprite set, -1 none (an extension's sounds; native/ext_game.c: none) */
int pcspr_pc_frame(int fr);
/* an extension's sound, as the Sega CD's and the sound limit's ask it (native/ext_game.c: none): a voice speaking (the disc's
 * song lowered under it), a cartridge sound slot at this stream or effect id another sound plays in place of */
int announcer_speaking(void);
int pcsfx_mutes(uint32_t stream);
int pcsfx_takes(int id);
/* an extension's voice clips in the Sega CD's scouting report (mods/segacd/host/segacd.c; native/ext_game.c: none, the disc's own): on,
 * a line logged, the report begun (disc 0: not the disc's), a paragraph's clip (-1 the disc's), its samples (16276 Hz mono,
 * SDL_free them; NULL none), its length in frames and its words */
enum { VC_SILENT = -2, VC_SILENT_FRAMES = 120 };   /* (a roster set's paragraph with no clip: no voice, no words, its matchup on screen two seconds) */
int voiceclips_on(void);
void voiceclips_log(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
void voiceclips_scout_begin(int disc);
int voiceclips_scout_paragraph(int n);
int16_t *voiceclips_scout_copy(int idx, long *len);
int voiceclips_scout_frames(int idx);
const uint8_t *voiceclips_scout_text(int idx);
/* the roster set in use as one of the built-in seasons (the cartridge's "1992-93-cart", the Sega CD's "1992-93-segacd", the
 * built-in 1993-94 sets' "1993-94"), NULL a set of its own; a team's cartridge abbreviation (ANH ... WPG), NULL none */
const char *rosters_season_key(void);
const char *rosters_cart_abbr(uint16_t team);
int rosters_banner(int team, uint32_t out[88 * 16]);          /* a team's setup-screen banner: 0, -1 */   /* a shared picture of the cartridge as ARGB, malloc'd; NULL: none */
int rosters_export(const char *dir);     /* the cartridge's roster set as a folder: 0, -1 */
/* a roster set as a folder, from: "cartridge", a built-in set ("sega-cd", "1993-94-opening", "1993-94-deadline"), or a ROM
 * file (NHLPA Hockey '93 or NHL '95 for the Genesis, or a hack on the 32-team template): 0, -1 */
int rosters_export_from(const char *from, const char *dir);
int rosters_ice_whole(const char *kind);  /* "ice/full" or "ice/realistic": a 128 x 96 whole-circle picture */
extern const char *rosters_ice_kind;    /* "ice", or e.g. "ice/turned": the folder under art/ a set's cartridge crests are read from (romleague --ice) */
extern int (*rosters_ice_rule)(void); /* the game's RULE_ICECREST (NULL in romleague, which sets rosters_ice_kind itself) */
/* romleague --photos cart: each photo that has art/photos/cart/NAME.png is written in colour (the cartridge's colourcards
 * mod: "CCLR", a 0 long, its 15 colours, $24 and 36 tiles of 4 bit pixels 1-15), the grey one for the rest; all of them
 * go in rosters_cphotos (not the art), at ROSTERS_PHOTO_BASE + offset, which the ROM build moves to where it lays them */
#define ROSTERS_PHOTO_BASE 0xE00000u
#define ART_CPHOTO_BYTES (8 + 30 + 2 + 36 * 32)
extern int rosters_rom_photos_cart;
extern int rosters_rom_photos_starters;   /* romleague --starters: photos for each team's first line only, the cartridge's stand-ins for the rest */
extern uint8_t *rosters_cphotos;
extern size_t rosters_cphotos_n;
extern int rosters_banners_always;       /* 1: a roster set's banners drawn a team at a time even when all are its art teams' (romleague) */
/* dir's roster set as a package (zip_path: a zip of its files, to send or keep): 0, -1 */
int rosters_pack(const char *dir, const char *zip_path);
/* where a ROM keeps its roster set (romsrc.c): the cartridge, or a hack on the community's 32-team
 * template, whose tables its code points at where the cartridge's points at its own */
struct romsrc {
    const uint8_t *b;
    uint32_t size;
    int hack;                           /* 0: the cartridge */
    uint32_t table[RS_TABLES];          /* (rosters.h's tables; BannerSlotMap none) */
    int teams, playoff_teams, rows;
    uint32_t bitmaps, rink, rink_tiles, photos;   /* TeamBitmaps, Rinktilelist, Rinktiles, PicturePalette */
    uint32_t asset[ART_ASSETS];         /* the shared art's addresses (rosters.h's ART_) */
    uint8_t hiscore_at[2][2];           /* HiScoreScreen's pictures' places (rosters.h) */
};
void romsrc_cartridge(struct romsrc *s, const uint8_t *cart);
void romsrc_game(struct romsrc *s);     /* what the game reads by number now: the cartridge, the roster set in play's art */
/* rom (size bytes), a hack read against the cartridge cart: 0, else -1 and why */
int romsrc_hack(struct romsrc *s, const uint8_t *rom, uint32_t size, const uint8_t *cart, char *why, size_t why_size);
/* a ROM built from the 68000 source with a roster set's league (tools/romleague.c; the disassembly's expansion mod) keeps
 * a directory of it past the 1 MB: LEAGUE_DIR_MAGIC, a version word, its length ... (docs/ROSTERS.md "A league in a ROM").
 * romsrc_league finds it: 1 and s filled, 0 no directory, -1 one this cannot read (why) */
#define LEAGUE_DIR_MAGIC "NHL94LEAGUEDIR"
#define LEAGUE_DIR_VERSION 1
struct league_dir {
    int version, season;
    uint32_t at, artteam, blockrow, blocktiles, bannertiles, names;
    uint32_t sched, sched_end, cal, groups;   /* (the season's: 0 none) */
    int first_y, first_m, first_d;            /* (the season's first day) */
    uint8_t first_team[2];
    char name[64];
};
int romsrc_league(struct romsrc *s, struct league_dir *d, const uint8_t *rom, uint32_t size, char *why, size_t why_size);
int romsrc_block_ok(const struct romsrc *s, int t);    /* team t's block reads as the game reads it */
uint8_t rs8(const struct romsrc *s, uint32_t a);        /* (0 past its end) */
uint16_t rs16(const struct romsrc *s, uint32_t a);
uint32_t rs32(const struct romsrc *s, uint32_t a);
/* s's roster set written as a folder named name (rosters_export: the cartridge's): 0, -1 */
int rosters_extract(const struct romsrc *s, const char *dir, const char *name);

/* team art as pictures (art.c): logos, banners, centre ice and photos out of a ROM as palette
 * indexes, PNGs of them, and the game's formats again from PNGs */
#include "mdrt/png.h"
extern int native_picture_hold;         /* frames left of a held picture (hal_hold_picture: the window and the shots show the last one again) */
extern int native_hv_given;              /* 1: the HV counter comes from an oracle (hal_native.c vdp_hv16 leaves it as it is) */
#define ART_LOGO 48                     /* a logo's and a photo's side */
#define ART_LOGO_BYTES (8 + 2 + 36 * 32 + 4 + 72)
/* a team's logo and centre ice in full colour (art/logos/rgba, art/ice/rgba: logocolor.c draws them over the game's own), with the
 * game's own pictures' indexes they go over; NULL: the roster set has none. *gen changes whenever the roster set does */
#define ROSTERS_FULL_ICE (16 * 8 * 16 * 8)
#define ROSTERS_LINE_W 256              /* (the centre red line's picture: as long as the rink is wide, centred on the centre dot) */
#define ROSTERS_LINE_H 6                /* (the game's red line's rows: its 4 and a dithered row each side) */
struct rosters_full {
    uint8_t logo_px[ART_LOGO * ART_LOGO], ice_px[ROSTERS_FULL_ICE];
    uint32_t logo[ART_LOGO * ART_LOGO], ice[ROSTERS_FULL_ICE];   /* ARGB; ice: ice_rw x ice_rh, centred on the game's centre ice */
    uint32_t text[ROSTERS_FULL_ICE];                              /* (the arena's name round it: as ice, art/ice/text) */
    uint32_t line[ROSTERS_LINE_W * ROSTERS_LINE_H];               /* (the season's centre red line, art/ice/line: line_w x 6) */
    int ice_w, ice_h, ice_rw, ice_rh, has_logo, has_ice, has_text, line_w; /* (ice_w x ice_h: the game's own centre ice, ice_px) */
};
const struct rosters_full *rosters_full_colour(int team, uint64_t *gen);
#define ART_PHOTO_BYTES (8 + 2 + 36 * 24)
#define ART_ICE_BYTES (8 + 2 + 24 * 32)
#define ART_ICE_BYTES_FULL 16384        /* (ART_ICE_FULL blobs: tiles + map patches per NHL94Genesis docs/CENTRE_ICE_ROM.md) */
#define ART_ICE_MAIN_MAX 65             /* (main VRAM band before EASNcset; handoff parked idea §1) */
#define ART_ICE_6F0_MAX 16
#define ART_ICE_7C0_MAX 32
#define ART_ICE_VRAM_MAP2 0xC000        /* (setupice VmMAP2 while the rink is up) */
#define ART_ICE_PLANE_W 64              /* (Map2col 6 → 2^6 cells a row) */
#define ART_ICE_CROWD 1                 /* (a centre ice picture's first byte: drawn in the crowd's line, mods/expansion/crowdice.c; 0 the home team's) */
#define ART_ICE_FULL 2                  /* (split full-circle crest: expansion XLoadHomeTeamGfx) */
int art_ice_crowd(const struct romsrc *s, const mdrt_png *p);
#define ART_BANNER_W 88
#define ART_BANNER_H 32
#define ART_BANNER_SETUP 64             /* (a banners picture's colours: the top's 0-63, the setup screen's from 64) */
#define ART_BANNER_COLOURS 80
const char *art_error(void);
uint32_t art_rgb(uint16_t word);
uint16_t art_word(uint32_t rgb);
int art_tiles(const struct romsrc *s, uint32_t a, uint8_t *out, int max);
int art_logo(const struct romsrc *s, int t, uint8_t px[ART_LOGO * ART_LOGO], uint16_t pal[16]);
int art_logo_at(const struct romsrc *s, uint32_t bmp, uint8_t px[ART_LOGO * ART_LOGO]);   /* (the logo bitmap at bmp) */
size_t art_logo_make(const uint8_t px[ART_LOGO * ART_LOGO], uint8_t *out);
void art_photo_palette(const struct romsrc *s, uint16_t pal[16]);
int art_photo(const struct romsrc *s, uint32_t pic, uint8_t px[ART_LOGO * ART_LOGO]);
int art_photo_make(const uint8_t px[ART_LOGO * ART_LOGO], uint8_t out[ART_PHOTO_BYTES]);
int art_ice(const struct romsrc *s, int t, uint8_t *px, int *w, int *h, uint16_t pal[16]);
int art_ice_make(const struct romsrc *s, const uint8_t *px, int w, int h, uint8_t out[ART_ICE_BYTES]);
int art_ice_make_full(const struct romsrc *s, const uint8_t *px, int w, int h, int crowd, uint8_t *out, size_t out_cap, size_t *out_len);
int art_banners(const struct romsrc *s, int t, uint8_t px[ART_BANNER_H * ART_BANNER_W], uint16_t pal[ART_BANNER_COLOURS]);
int art_save(const char *path, const uint8_t *px, int w, int h, const uint16_t *pal, int n, int transparent0);
int art_load(const char *path, mdrt_png *p, int w, int h);
int art_load_bytes(const char *name, const uint8_t *b, size_t n, mdrt_png *p, int w, int h);
int art_indexes(const char *path, const mdrt_png *p, int x0, int y0, int w, int h, const uint16_t *pal, int n, int base, uint8_t *out);
int art_own_palette(const char *path, const mdrt_png *p, uint16_t pal[16], uint8_t *out);
/* the art every team shares (art.c: rosters.h's ART_ assets): their names, sizes in a ROM, views
 * (a picture, sprites' tiles as a sheet, a photo) and the assets again from changed views */
struct art_view { int w, h, n, own; uint8_t *px; uint16_t pal[64]; };   /* (own: a picture with colours of its own) */
int art_shared(void);                                   /* how many */
const char *art_shared_name(int i);
int art_shared_asset(int i);                            /* its ART_ */
int art_shared_tiles(int i, int *at);                   /* the ART_ of its tiles' address (at past its own), or -1 */
uint32_t art_shared_size(const struct romsrc *s, int i, uint32_t a);
int art_shared_view(const struct romsrc *s, int i, uint32_t a, const uint16_t screen[64], const uint16_t team[16], struct art_view *v);
int art_shared_read(const char *path, const mdrt_png *p, int i, const struct art_view *base, struct art_view *v);
int art_view_same(const struct art_view *a, const struct art_view *b);
void art_view_free(struct art_view *v);
size_t art_shared_make(const struct romsrc *s, int i, uint32_t a, const struct art_view *v, uint8_t **out);
size_t art_shared_copy(const struct romsrc *s, int i, uint32_t a, uint8_t **out);
/* the art map: every piece of art the game can read by number in the roster set in play (the
 * cartridge's and the roster set's own), what it is and how long: for a renderer that draws other
 * art in a piece's place (texture packs), and for --art-check (every byte the VDP takes by DMA
 * from the game's data in a piece) */
enum { PIECE_SHARED, PIECE_LOGO, PIECE_ICE, PIECE_PHOTO, PIECE_BANNERS, PIECE_BANNER_SLOTS, PIECE_TEAM_BANNERS,
       PIECE_ARENA, PIECES };                           /* (a team's own block tiles: in its roster set's Teamblocksmap) */
/* which: the ART_ of a shared one, a team's team, an arena animation's number (ArenaAnims), else 0 */
struct art_piece { uint32_t at, size; uint8_t kind, which; };
void art_map_make(void);                                  /* (rosters.c: when a roster set is put in play) */
const struct art_piece *art_map(int *n);                  /* sorted by at, none overlapping another */
const struct art_piece *art_piece_at(uint32_t number);    /* the piece number is in, or NULL */
const char *art_piece_name(const struct art_piece *p, char *out, size_t size);
int art_map_overlaps(void);                               /* pieces inside another, left out (a piece whose
                                                             length, reckoned, ran into the next ends where it begins) */
void art_map_report(void);                                /* (those, on stdout) */
/* the rosters/ folder's roster sets for the menu (the cartridge's first): the count */
int rosters_list(const char *const **names, const char *const **labels);
/* what the Rosters page says of roster set i of the list (0 the cartridge's): lines, a tab before each
 * one's right */
void rosters_about(int i, char *text, size_t size);
int rosters_unread(void);                /* the roster sets in rosters/ the list left out (why: on stderr) */
/* list entry i's folder or package (NULL: the cartridge's) into out; its files as the Rosters page
 * says them ("rosters/x.zip, 1652 KB"); a roster set the player found at path made an entry of the
 * list: its index (an entry already, by any name: that one's), or -1 and why */
const char *rosters_list_dir(int i, char *out, size_t size);
void rosters_set_base(const char *base);   /* (the program's folder, with its separator: rosters/ there when the working folder has none) */
const char *rosters_root(void);
/* the teams in play are the cartridge's or a built-in set's (the Sega CD's, 1993-94's): what the disc's scouting write-ups and Ron
 * Barr's clips are of (segacd.c); 0 for a folder's or a package's (2025-26's: the disc's 1993-94 Oilers, Keenan's Rangers) */
int rosters_classic_teams(void);
int rosters_national(uint16_t team);       /* a national team of the roster set (its city and nickname the same words: "Canada", "Canada") */
void rosters_files(int i, char *text, size_t size);
int rosters_add(const char *path, char *why, size_t why_size);
/* a player's overall rating as his card shows it, from his 14 ratings and number (ratings.c);
 * *sum (NULL: not wanted) the sum it comes from, past 99 */
int rating_overall(const uint8_t *cart, const uint8_t nib[14], int number, int goalie, int *sum);
/* a rating as the roster screen shows it: the column's mask's bits (PAttribColumns' high word) */
int rating_column(const uint8_t *cart, const uint8_t nib[14], int number, unsigned bits);
const char *rosters_sram(const char *base);
const char *rosters_play_key(void);         /* the roster set in play's name in the Rosters list ("cartridge", "sega-cd", a folder's) */
const char *rosters_key_label(const char *key);   /* what the Rosters list says of it ("2025-26 Opening Night") */
int rosters_key_entry(const char *key);      /* its entry in the Rosters list, or -1 */
/* the console powered on again with the Rosters list's entry i, straight to the setup screen (as the setup menu's Rosters line does):
 * 0 asked (the game's thread then plays idle frames until it is stopped; headless: it does not return), -1 not now (online) */
int native_rosters_play(int i);
/* Linking from the game (an extension's Link screen, native/ext.h ext_link_*), the window's Online page's session asked from the game's
 * thread: native_link_start opens one as the page's Host (role 0) or Connect (1) would, with the page's other settings (its delay,
 * players); 0 asked, -1 no window (headless: --host / --join) or already in one, with why in msg. The window's thread starts it; when
 * the match begins the console powers on again. native_link_status: 0 none, 1 on the way or playing, -1 the last one failed, with the
 * page's line (what it does, or why it ended). native_link_leave ends it. native_link_name: the page's name, last address and port (its settings).
 * native_link_lan: this computer's address on its network ("" not known) */
int native_link_start(int role, const char *addr, int port, const char *name, char *msg, size_t size);
int native_link_status(char *line, size_t size);
void native_link_leave(void);
void native_link_name(char *name, size_t size, char *addr, size_t asize, int *port);
void native_link_lan(char *out, size_t size);
int frontend_mod_on(const char *mod);       /* a ROM mod's Game row is away from Cartridge (deluxetitle.c's credits) */
int frontend_rosters_play(int i);           /* (its window half: -1 no window console) */   /* the next game's save RAM file (base: the cartridge's) */

/* team name banners (banner.c): the cartridge's two sets (Teamblocksmap, TeamBitmaps), 88 x 16
 * pixels a team, and new ones drawn in their letters for a roster set's teams */
enum { BANNER_BLOCKS, BANNER_BITMAPS, BANNER_SETS };
int banner_prepare(const uint8_t *cart);                 /* its sets and letters: 0, -1 */
int banner_check(const char *text, char *why, size_t n); /* a name a banner can show: 0, else -1 and why */
/* team art's banner in a set (text: with that name in place of its own) */
void banner_pixels(int set, int art, const char *text, uint8_t px[16][88]);
void banner_tiles(const uint8_t px[16][88], uint8_t out[22 * 32]);   /* its 22 tiles, row by row */
const uint8_t *banner_set(int set, int *count, uint32_t *map);       /* a set's tiles (unpacked) and map */
int banner_selfcheck(int *letters, int *same);           /* -> the banners checked (rosters_test) */

/* Original speed (clock.c): Smooth (the default) is one vblank a game-loop pass; Original is the
 * cartridge's slowdown, a 68k cost model fitted from lockstep traces (native/costs.inc), off until
 * --original / --speed original or the menu. --lockstep --original checks lag, it does not resync */
void clock_cli(int on);                  /* the command line: 0 Smooth, 1 Original (wins over the menu) */
void clock_set_original(int on);         /* the menu / settings (ignored when clock_cli was used) */
int clock_original(void);
void clock_reset(void);                  /* a new power on */
void clock_on_enter(uint32_t routine);   /* an src/ function entry (0: a C helper); lockstep.c's hooks */
void clock_on_exit(uint32_t routine);
void clock_on_port(void);                /* a counted VDP / pad / SRAM / PSG access */
void clock_on_bus(void);                 /* a 68k byte on the Z80's bus */
void clock_report(void);                 /* (at the session's end, Original only) */

/* lockstep against the oracle (lockstep.c) */
int lockstep_load(const char *path, mdrt *m);
void lockstep_check(long frame);
void lockstep_report(void);              /* (at the session's end) */
int lockstep_vblank_again(void);         /* the oracle's next vblank came at the rte of this one's code: run it now */
int lockstep_result(void);               /* 0 all passed, 1 a check differed, 2 stopped before the recording's end */
int lockstep_playing(void);              /* a lockstep file is loaded */
void lockstep_access(uint32_t n);        /* the game's port access n (hal_native.c: not the vblank code's) */
void lockstep_before_access(void);       /* before the game's next one */
void lockstep_unmask(uint32_t n);        /* the game unmasked the interrupts after port access n */
