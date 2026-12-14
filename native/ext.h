/* The extension interface (docs/EXTENSIONS.md): how a mod built on top of this game adds its own options and behaviour
 * without changing this repository's files.
 *
 * An extension is a folder of C sources with an extension.mk; `make EXTENSION=path/to/it` builds the game with them. This
 * repository's own build links native/ext_none.c, which answers every call here with "nothing added": no rows, no rules, no
 * pictures, no sound, so the game is exactly what this repository's own options make it (and the cartridge with those at
 * their defaults). Where the game asks for another way to do something (src/rules.h lines_ext; native.h's jersey questions),
 * mods/cartridge.c and native/ext_game.c give the cartridge's answers; an extension that gives its own leaves those out too.
 *
 * What an extension can add:
 *   - Game page rows: ext_rows lists them (each with its settings key, its choices, its default and its value in each of the
 *     page's presets, its group, where it goes, its help line); ext_row_changed hears a change, as the page's own rows do.
 *     A row may set a game rule (its rule slot: below), kept in settings.ini as rules.<key> like the page's own.
 *   - Game rules: src/rules.h leaves rule numbers free between this game's own (rules[] has RULE_COUNT slots); ext_rules
 *     names the extension's (their settings.ini keys and choices), and the game keeps them in its states and online sessions
 *     with the rest.
 *   - Command line options, for its tests and headless runs: ext_arg, then ext_setup once they are all read.
 *   - Its state in every saved state, rewind and online session (ext_state_save / ext_state_load; ext_state_old for an older
 *     state's parts the game no longer keeps itself).
 *   - More choices on the game's own rows (ext_more_rows: Sound effects, Rink organ), sound mixed into the game's (ext_mix), pads read before the game sees them (ext_pads), work at each shown frame
 *     (ext_frame), pictures over the game's (ext_compose at each stage; ext_layers through the fades; ext_sides in the 16:9
 *     sides), the select-sides screen's skater (ext_skater), a headless run's pictures as they are written (ext_shot).
 *   - The game's hooks (src/: lines_ext, the setup menu's, the playoffs' and setplayercolors' hooks) set at ext_init; a roster
 *     set put in use (ext_rosters_used); its own files beside the setup options (ext_setup_options); the select-sides
 *     screen's jersey choices (ext_jerseys, ext_jersey, ext_jerseys_picked). */
#ifndef NHL94_EXT_H
#define NHL94_EXT_H
#include <stddef.h>
#include <stdint.h>
struct mdrt_vdp;
struct mdrt_sdl_option;

/* the Game page's groups (the page shows them in this order, each headed) */
enum { EXT_GROUP_ROSTERS, EXT_GROUP_GAMEPLAY, EXT_GROUP_REFEREE, EXT_GROUP_RINK, EXT_GROUP_PRESENTATION, EXT_GROUP_SOUND,
       EXT_GROUP_SEGACD, EXT_GROUP_DEBUG, EXT_GROUPS };
/* the page's presets, in the order ext_row's preset[] gives a row's value in each */
enum { EXT_PRESET_RECOMMENDED, EXT_PRESET_CARTRIDGE, EXT_PRESET_SEGACD, EXT_PRESETS };

/* a Game page row of the extension's */
typedef struct ext_row {
    const char *key;                  /* overbar.ini's game_<key> (and settings.ini's rules.<key> for a rule's row) */
    const char *label;                /* NULL: kept in the ini, never shown (its value set by another row) */
    const char *const *choices;
    int nchoices;
    int def;                          /* the choice a new install starts with */
    int net;                          /* 1: online, every machine plays the host's choice */
    signed char preset[EXT_PRESETS];  /* its choice in each preset (-1: the preset leaves it as it is) */
    int group;                        /* EXT_GROUP_... */
    const char *after;                /* the key of the row it follows in its group (NULL: the group's end; "": the group's first) */
    const char *help;                 /* the line under the page's title while it is highlighted */
    int rule;                         /* the game rule it sets (src/rules.h, one of ext_rules' slots), or -1 */
    const char *section;              /* the Game sub-page it is on: a section id of the game's (NHL94Genesis mods/sections.json's:
                                       * "moves", "rink-ice"...) or of ext_sections; NULL: the section of the row it follows, else
                                       * its group's */
} ext_row;
/* the extension's own Game sub-pages (static storage): their count. parent is a section id of the game's or an earlier one of
 * these (NULL: on the first page); a section is shown after the game's own under the same parent, and only with rows in it */
typedef struct ext_section { const char *id, *title, *parent, *help; } ext_section;
int ext_sections(const ext_section **sections);
/* the extension's rows (static storage; the label may change later, as the page's own do when a file is not found): their
 * count. Called once, when the Game page is made */
int ext_rows(ext_row **rows);
/* a row's choice set: by the player, the ini, a preset or a session. setting_up 1 while the page tells each row its first
 * value. A rule's row: the rule itself is set by the page (the next game's and, offline, this one's from now on) */
void ext_row_changed(int row, int value, int setting_up);

/* the extension's game rules: their entries put in slots (rule_options[slot], each with key "rules.<key>"); the count. It may
 * also give one of the game's own rules more choices: its names and count replaced by a list that starts with the game's own,
 * the same names in the same order (the game's rule plays the game's choices; the extension's code plays the ones after) */
int ext_rules(struct mdrt_sdl_option *slots, int count);
/* offline, as the next game's rules are set (native/rules.c rules_next): the extension's rules that count at once copied from
 * next into now (a stoppage's wait, which only times the face off) */
void ext_rules_now(uint8_t *now, const uint8_t *next);

/* one of the game's own Game page rows given more choices (the game's own first, the same names in the same order; the game
 * plays its own, the extension the ones after): key the row's, its whole list, its choice in each preset (-1: the game's own),
 * a label in place of the row's (NULL: the row's; read again each frame) and a help line (NULL: the row's). ext_more_changed:
 * the row's choice set, the game's own too (after the game has acted on it; setting_up as ext_row_changed's) */
typedef struct ext_more {
    const char *key;
    const char *const *choices;
    int nchoices;
    signed char preset[EXT_PRESETS];
    const char *label;
    const char *help;
} ext_more;
int ext_more_rows(ext_more **more);
/* the choice a new install starts with on one of the game's own Game page rows (by key): def, the game's own, or another */
int ext_row_default(const char *key, int def);
void ext_more_changed(int k, int value, int setting_up);
/* a row of the game's own (by key) set as the player would (ext_more's or any other); 0 if there is none */
int ext_game_row_set(const char *key, int value);
/* a rule's choice in settings.ini, rules.<key> (the next game's; the Game rules page may change it): -1 none; and the rule set as a
 * row of the Game page sets it (kept in settings.ini, the next game's and, offline, this one's from now on) */
int ext_rule_setting(const char *key);
void ext_rule_set(const char *key, int rule, int value);

/* an opening movie of the extension's own in place of the Sega CD disc's (the Game page's Intro movie row, a choice the
 * extension adds with ext_more_rows): ext_intro_on() nonzero while that choice is set (the movie then plays where the disc's
 * would, before the title, with or without the disc); ext_intro_start(dev, rate) puts it up on the window (0: it cannot, nothing
 * shown), ext_intro_tick() at each window frame while it plays (0 once it has ended or was skipped), ext_intro_pause(on) the
 * overlay over it or gone, ext_intro_playing() nonzero while it is up. All on the window's thread. */
int ext_intro_on(void);
/* a Game page row (by key, the game's own or the extension's) greyed while another choice makes it have no effect: NULL live, else
 * why (shown as its help line); its value is kept and the page does not change it. Asked each time the page is built */
const char *ext_row_dimmed(const char *key);
/* the window's title: the extension's game's own name (NULL: the port's, "NHL '94") */
const char *ext_window_title(void);
/* square pixels (native/square.h): the rink's screens drawn 240 tall, every pixel square; 0 the cartridge's */
int ext_square(void);
/* (square pixels) the rink's picture's bounds in plane B pixels, b = left, top, right, bottom (all inside), in the reverse angle (rev 1)
 * or not: the picture is kept inside them (the taller and wider frame's camera). 0: the cartridge's map (top and bottom only) */
int ext_square_bounds(int rev, int b[4]);
/* (square pixels) 1: the extension hides the cartridge's overlay drawn at this cell of v's plane A table (window 0) or window plane
 * table (window 1), drawing its own in its place: on a wider frame that overlay then stays where the VDP has it (no move out to the
 * side), for the extension's layers to find and take out. v is the cartridge's own VDP (224 lines) */
int ext_square_hidden(const struct mdrt_vdp *v, int window, int cell);
int ext_intro_start(uint32_t dev, unsigned rate);
int ext_intro_tick(void);
void ext_intro_pause(int on);
int ext_intro_playing(void);
/* the colour the window shows from the extension's movie's end (or skip) until the game's next picture (0xFFRRGGBB; black: the port's) */
uint32_t ext_intro_end_colour(void);

/* the window: the files the extension reads looked for (in the background) as the Game page is made; ext_frame at each
 * shown frame (on the window's thread) */
void ext_start(void);
void ext_frame(void);
/* the sound: the extension's own added into the game's frames (interleaved stereo, n frames at rate, 32 bits: add, never clamp;
 * native/mixbus.c limits the sum once), the window's and a
 * headless run's --wav alike */
void ext_mix(int32_t *mixed, int n, int rate);
/* the pads, as the game is about to read them (n of them) */
void ext_pads(uint16_t *b, int n);
/* the extension's own menus with the buttons of today's pads (Button icons PlayStation, Xbox or Auto on such a pad): 1 while one is
 * up, face[0..2] the Genesis button (MDRT_PAD_A, _B or _C) the south, east and west face buttons press there (by position they are
 * B, C and A); 0: the buttons by position. Read on the window's thread as the pads are read, before they go online */
int ext_menu_faces(uint16_t face[3]);

/* the command line (native/main.c): argv[*i] is an option this game does not know; 1 if it is the extension's (it moves *i
 * past any value it takes), 0 if not. ext_setup once every option is read: -1 to go on, else the program's exit code */
int ext_arg(int argc, char **argv, int *i);
int ext_setup(void);

/* the picture (native/compose.c): the game's picture as RGB in pic (stride pixels a line, w x h; the VDP's own picture px, vstride a line), the extension's drawing added
 * at each stage of this game's own layers */
enum { EXT_COMPOSE_BEGIN,             /* each picture, before anything is drawn (pic not yet filled where w > 320 or h > 240,
                                         * or a screen of the host's: v and px NULL) */
       EXT_COMPOSE_FIRST,             /* over the game's picture, before any of this game's own layers */
       EXT_COMPOSE_UNDER_MEN,         /* over the ice and its markings, under the players */
       EXT_COMPOSE_SHADOWS,           /* the shadows darken what is under them */
       EXT_COMPOSE_OVER_MEN,          /* over the players, under the photos */
       EXT_COMPOSE_LAST };            /* over everything */
void ext_compose(int stage, const struct mdrt_vdp *v, const uint16_t *px, int vstride, uint32_t *pic, int w, int h, int stride);
/* the whole picture as it is about to show (native/frontend.c's present, a headless run's shots): out holds it, w x h, opitch
 * pixels a line, room for WIDE_MAX_W x 240 (wide.h); wide 1 when it is the 16:9 picture (the sides in), 0 the 4:3 one. The
 * extension may draw over it or put a screen of its own in its place, of any width up to WIDE_MAX_W (shown in the same shape:
 * 16:9 when wide, else 4:3) and h lines: the picture's width returned (w: as it was) */
int ext_present(const struct mdrt_vdp *v, uint32_t *out, int opitch, int w, int h, int wide);
/* the layers drawn through the game's fades (native/layers.c): ext_layers_begin at the start of each picture (it may give
 * another VDP and picture to draw from, *v and *px with *vstride a line: the cartridge's own sprites taken out where the
 * extension draws its own); 1 if it draws this frame. Then ext_layers under the white ice and over it: on the picture as it
 * shows (no fade), or while a fade runs on the picture as it would be without it (v's colours the fade's, stride 320), which the
 * game then fades as the cartridge's colours (layers.h pclayers_faded) */
enum { EXT_LAYERS_UNDER_WHITE, EXT_LAYERS_OVER_WHITE };
int ext_layers_begin(const struct mdrt_vdp **v, const uint16_t **px, int *vstride, uint32_t *pic, int w, int h, int stride);
void ext_layers(int stage, const struct mdrt_vdp *v, const uint16_t *px, int vstride, uint32_t *pic, int w, int h, int stride);
/* the 16:9 picture's sides drawn past the screen's edges (out: the wide line's column 0, opitch a line, M columns a side, the
 * screen w x h between them): the instant replay's rink (replay 1, native/wide.c) and the pause screen's (replay 0, stands.c) */
void ext_sides(int replay, const struct mdrt_vdp *v, uint32_t *out, int opitch, int M, int w, int h);
/* 1 while the extension draws a rink picture of its own (its own benches and floors): the host's Bench/box floor leaves the rink
 * alone then (mods/bench-floor/host/benchfloor.c), as the cartridge's bench rectangles would be found on the extension's picture */
int ext_rink_drawn(void);
/* the select-sides screen's skater (native/frontend.c) in team's jersey which (ext_jersey's picture; away 1 the visitors), into
 * out (ow x oh, 0xAARRGGBB, clear round him, his feet on the bottom row): 0, or -1 for the screen's own */
int ext_skater(int team, int which, int away, uint32_t *out, int ow, int oh);
/* a headless run's picture (--shots: native/main.c), as compose_layers left it (320 a row), before it is written to path; screen 1:
 * a screen of the host's, not the game's */
void ext_shot(const struct mdrt_vdp *v, const uint32_t *pic, int w, int h, const char *path, int screen);
/* (NHL94_SHOTS_STATE) the extension's words added to each shot's state line (f*.txt), as " name value ..."; "" none */
const char *ext_shot_state(void);

/* the extension's part of every state (saved states, rewind, online sessions): ext_state_save writes it (out NULL: only its
 * size), ext_state_load reads it back (in NULL: a state without it, the extension starts afresh); -1 for bytes that are not
 * the extension's */
size_t ext_state_save(uint8_t *out);
int ext_state_load(const uint8_t *in, size_t n);
/* a state from before version 22 of the game's own part (native/rules.c), which kept more parts itself then: in is what it held
 * from after the roster set's folder to before the extension's part (the referee's, the pause's, the siren's, the moves', the
 * walk's, the goalie's and the one-timer's, as that version laid them out: the game reads only its moves there), n bytes,
 * version its version; called after ext_state_load. -1 for bytes not the extension's. (This game's own build skips them) */
int ext_state_old(int version, const uint8_t *in, size_t n);

/* the program's start (native/main.c, before the command line is read, the window's and a headless run's alike): the
 * extension sets the game's hooks it fills (src/: lines_ext, the setup menu's and the playoffs' hooks ...) */
void ext_init(void);
/* a roster set has been put in use (native/rosters.c: the cartridge's, a built-in one or a folder's) */
void ext_rosters_used(void);
/* the setup options' file (out/setup.ini beside the program, or --setup-options): the extension keeps its own files beside it */
void ext_setup_options(const char *file);
/* season mode (src/rules.h RULE_SEASON): a place in the season's code (mods/season/season_gen.c, tools/season/season_xlat.py EXT_AT names
 * them): routine its SX_ address (mods/season/season_gen.h), at_return 0 before its first instruction, 1 at its rts (the season's registers as
 * it returns: mods/season/season_cpu.h S). The game's thread, the game waiting; the extension may run the season's routines (season_enter) or
 * frames of its own (native_idle_frame). native_save_path(): the save RAM's file the game uses now (NULL: none, headless) */
void ext_season_at(uint32_t routine, int at_return);
/* a season mode chosen on the setup menu, as Start leaves it (mods/season/season_hooks.c season_setup_start; mode the menu's Play Mode, 5 Game
 * With Trades .. 11 Release Players): the extension may show its own screens first (a list of seasons) and put another season in save RAM
 * (then mods/season/season.h season_save_reread). The mode to go on with (the menu's own: mode), or -1 back to the setup menu. The game's thread */
int ext_season_open(int mode);
/* a computed call of the season's code (jsr (a0): a menu line's routine, from its jump table) about to be made: *addr the routine's
 * SX_ address (the league's translation). The extension may change *addr to call another routine, or return 1 when it has done the
 * call's work itself (the season's flags S.z / S.n set as the routine would leave them); 0 to make the call. The game's thread */
int ext_season_call(uint32_t *addr);
/* a human season game's result about to go into save RAM (phase 0: work RAM holds the finished game; SeasonGameOver next) and
 * written (phase 1), on the game's thread */
void ext_season_over(int phase);
/* netplay: the host's extension part of the session's settings (malloc'd, *size its bytes; NULL none), read where the session is
 * made; and on every machine at the game's power on, once save RAM is a new cartridge's (0xFF): the host's part (size 0: none).
 * What ext_net_use does must be the same on every machine (the game plays in lockstep from it) */
uint8_t *ext_net_package(size_t *size);
void ext_net_use(const uint8_t *b, size_t size);
/* netplay's room, before the match: each guest's part for the host (malloc'd, *size its bytes; NULL none), sent once it is in;
 * the host takes each guest's (machine 1..). ext_net_room(1) a room opens (start again); ext_net_room(0) at the match's start:
 * 1 when the guests' parts change the host's (its settings are then made again, ext_net_package) */
uint8_t *ext_net_guest_part(size_t *size);
void ext_net_host_take(int machine, const uint8_t *b, size_t size);
int ext_net_room(int open);
/* The setup menu's Link line (src/optsetup.c, the menu's last): ext_link_line 1 wants it (asked often, on the window's thread; never
 * shown in a session), ext_link_word its value, ext_link_change (the game's thread, Left / Right on it: d2 -1 or 1) what it does, as
 * the extension's own Link screen, which links through native_link_start (native.h) */
int ext_link_line(void);
const char *ext_link_word(void);
void ext_link_change(int d2);

/* buttons an extension's screen shows for the mouse (the window's thread, each frame): up to max rectangles in the picture's pixels
 * (224 tall, *w wide: 320 or the wide picture's width, x from its left edge) and the pad buttons a left click on each presses
 * (MDRT_PAD_*); *back the buttons a right click presses. 0: none (the mouse as usual). While some are shown the mouse is a plain
 * pointer: its travel and wheel step nothing and its buttons press only these */
int ext_click_areas(int rect[][4], uint32_t press[], int max, int *w, uint32_t *back);

/* the select-sides screen's jerseys. ext_jerseys: the choices team has on that side (away 1: the visitors, setplayercolors'
 * away), their names in names[] (up to max; names[0] its usual one); 0 or 1: no choice offered. ext_jersey: choice k's 16
 * colours into c (k 0: c holds the usual ones, as the game has them) and which picture it is (0 the home jersey, 1 the away
 * one, 2 + n the roster set's alternate n). ext_jerseys_picked: side's team (0 home, 1 visitors) and the choice picked, as
 * the screen closes (-1 team: none, a new screen) */
int ext_jerseys(int team, int away, const char **names, int max);
int ext_jersey(int team, int away, int k, uint16_t c[16]);
void ext_jerseys_picked(int side, int team, int k);

/* what the extension can ask of the window (native/frontend.c): a row's choice (its index in ext_rows), and a change to it
 * as the player's would be (the page shows it; a rule's row sets the rule) */
int ext_row_get(int row);
void ext_row_set(int row, int value);
#endif
