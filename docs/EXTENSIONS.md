# Extensions

An extension is a mod built on top of this game without changing this repository's files: a folder of C sources and an
`extension.mk`, built in with

    make EXTENSION=path/to/folder nhl94        # build/nhl94-extended (objects in build/obj-extended)

This repository's own build links `native/ext_none.c` instead, where every extension point answers "nothing added". So the
game is exactly what this repository's options make it, and with those at their defaults it is the cartridge: `make test`,
`make lockstep` and the golden runs are those of the build without an extension. `test/extension/` is a small sample that
CI builds.

## extension.mk

| Variable | What |
|---|---|
| `EXT_GAME` | the extension's game-side C files (built as `mods/` is: instrumented, as the game's routines are) |
| `EXT_HOST` | its host-side C files (window, sound, pictures, its rows) |
| `EXT_OUT`  | this repository's files it replaces, left out of the build: `native/ext_none.c` at least, and `mods/cartridge.c` and `native/ext_game.c` when it gives the game's own questions other answers (below) |
| `EXT_FLAGS` | extra compiler flags for its files (its include folders) |

Paths in `EXT_GAME` and `EXT_HOST` are relative to the extension's folder; `EXT_OUT` paths are this repository's. The
extension's files are compiled with this game's include folders (`src/`, `native/`, Overbar and PulseMan), so it reads the
game's headers directly.

## The interface (native/ext.h)

| Call | When |
|---|---|
| `ext_rows`, `ext_row_changed` | the Game page's extra rows: key, label, choices, default, online behaviour, a value for each preset (Recommended, Cartridge, Sega CD), the group and the row it follows ("" the group's first), its help line, and the game rule it sets if any; its sub-page (`section`: a section id of the game's, from `native/mods_catalog.json` (the NHL 94 Genesis ROM's mods tree: `python3 -I tools/mods_tree.py`), or the extension's own; NULL: the section of the row it follows, else its group's) |
| `ext_sections` | the extension's own Game sub-pages: id, title, parent section id (NULL: the first page), help line; shown after the game's own under the same parent, only with rows in them |
| `ext_rules` | the extension's game rules, put in the rule numbers `src/rules.h` leaves free (their `rules.<key>` in settings.ini, `--rule key=value`); it may also give one of the game's rules more choices after the game's own (Fake shot and Drop pass: choice 2 on) |
| `ext_start`, `ext_frame` | the window: its files looked for as the Game page is made; work at each shown frame (a row's label is read again each frame, so it can say a file was not found) |
| `ext_mix` | its sound added into the game's, a 32-bit stereo mix (the window's and a headless `--wav` alike): add without clamping, `native/mixbus.c` limits the sum to 16 bits once, so loud sounds together never crackle |
| `ext_pads` | the pads, before the game reads them |
| `ext_arg`, `ext_setup` | its command line options (tests, headless runs), then its setup once they are read |
| `ext_compose` | its pictures, at each stage of the game's own layers (`EXT_COMPOSE_BEGIN`, before anything is drawn, then `EXT_COMPOSE_FIRST` ... `EXT_COMPOSE_LAST`) |
| `ext_layers_begin`, `ext_layers` | its layers drawn through the game's fades (native/layers.c): at the start of each picture (it may give another VDP to draw from), then under and over the white ice, on the picture as it would be unfaded, which the fade then darkens |
| `ext_sides` | its layers in the 16:9 sides (the live rink's and the instant replay's), as it draws them in the middle |
| `ext_rink_drawn` | 1 while it draws a rink picture of its own, with its own benches and floors: the Bench/box floor and Rink lines rows then leave the rink alone |
| `ext_skater` | the select-sides screen's skater picture for a team, in place of the cartridge's (-1: the cartridge's) |
| `ext_present` | the whole picture as it is about to show (the 16:9 sides in): drawn over, or a screen of the extension's own in its place, of its own width (the same shape) |
| `ext_shot`, `ext_shot_state` | a headless run's pictures as they are written (its own checks), and its words on each picture's state line (`NHL94_SHOTS_STATE`) |
| `ext_state_save`, `ext_state_load` | its part of every saved state, rewind and online session (the rules' part of the state, version 20 on) |
| `ext_state_old` | an older state's parts the game no longer keeps itself (before version 22: the referee's, the pause's, the siren's, the walk's, the goalie's and the one-timer's), for the extension that plays them now |
| `ext_more_rows`, `ext_more_changed` | more choices for one of the game's own Game page rows (Sound effects, Rink organ): the game's own first, then the extension's; the row's choice in each preset, a label and help line in place of the row's; told when the row's choice is set |
| `ext_window_title` | the window's title (NULL keeps the port's) |
| `ext_square` | square pixels on (1): the rink's screens drawn 240 tall, 320 or 426 wide (native/square.h); 0 the cartridge's shape |
| `ext_square_hidden` | (square pixels) 1 when the extension hides the cartridge's overlay at this cell of plane A's or the window's table and draws its own: on a wider frame it then stays where the VDP has it, for the extension's layers to take out |
| `ext_row_dimmed` | a Game page row greyed out while other choices make it have no effect (NULL: live; else why, shown as its help line) |
| `ext_intro_on`, `ext_intro_start`, `ext_intro_tick`, `ext_intro_pause`, `ext_intro_playing`, `ext_intro_end_colour` | an opening movie of the extension's own, played where the Sega CD disc's intro movie is (before the title, with or without the disc) while the extension's choice on the Intro movie row is set: put up on the window, ticked each window frame until it ends, paused under the overlay; the colour the window shows from its end until the game's next picture |
| `ext_row_default` | the choice a new install starts with on one of the game's own Game page rows, by key (`box_intro`, ...): the game's own unless the extension gives another |
| `ext_rules_now` | as the rules for this game are put in use (offline only): the extension may set its rules from its own rows |
| `ext_init` | the program's start, before the command line: it sets the game's hooks it fills (`src/`'s setup menu, playoffs and `setplayercolors` hooks) |
| `ext_rosters_used` | a roster set has been put in use (the cartridge's, a built-in one or a folder's) |
| `ext_setup_options` | the setup options' file: the extension keeps its own files beside it |
| `ext_season_at` | season mode: a place in the season's code (tools/season/season_xlat.py `EXT_AT`: a new season, a day's games read, a human game starting); `native_save_path()` the save file in use |
| `ext_season_open` | season mode: a season mode chosen on the setup menu (5 Game With Trades .. 11 Release Players) as Start leaves it: the extension's own screens first (a list of seasons); it may put another season in save RAM (`season_save_reread()`) or power on again with another roster set (`rosters_play_key`, `rosters_key_entry`, `native_rosters_play`). Returns the mode to go on with, or -1 back to the setup menu |
| `ext_season_over` | season mode: a human season game's result, on the game's thread: phase 0 just before SeasonGameOver writes it (work RAM still holds the finished game), phase 1 once it is in save RAM. An extension's league can keep the game to merge into another copy of the season |
| `ext_net_package`, `ext_net_use` | netplay: the extension's part of the session's settings ("N94S" version 4, after the fight ratings): made by the host where the session is made, and used on every machine at the game's power on once save RAM is a new cartridge's (0xFF). What `ext_net_use` does must be the same on every machine |
| `ext_net_guest_part`, `ext_net_host_take`, `ext_net_room` | netplay's room, before the match: each guest sends its part to the host once it is in (a message of its own); the host waits for every guest's, takes each, and when `ext_net_room(0)` says they changed its part, makes the match's settings again |
| `ext_jerseys`, `ext_jersey`, `ext_jerseys_picked` | the select-sides screen's jersey choices for each team, each choice's colours and picture, and the ones picked |

## The game's own questions (mods/cartridge.c, native/ext_game.c)

Where the game can do something another way it asks through a hook that `mods/cartridge.c` (the game side) or `native/ext_game.c` (the window)
answers with the cartridge's way: `lines_ext` (`src/rules.h`: another way to run the lines, its line sets, energy, line change box (`box`: what it
adds after the team's name), names and the computer's changes, while its `on()` is 1, and its line editor when it gives `ed_draw`: the rows drawn,
the cursor's moves, which places are defence and a pick put in (`ed_move`, `ed_defence`, `ed_set`); the port's own is `mods/fourlines/lines4.c`, the Lines row); `cpu_ext` (`src/rules.h`: a computer opponent that decides better: its decision
timers and steering, the carrier's shot or pass, the wind up, checks and blocks, defenders' spots, the face off swing and the goalie
pull, each through the cartridge's own routines, and `PAD_RULES`: which computer players get a pad player's rule values; `NULL`
the cartridge's computer, and compiled out of the VANILLA build); `anims_ext` (animations of its own, numbered as `mods/moves/anims.h` leaves free; its mod frames from `anims_mf`, given when the game calls `table(-1)`) and
`pc_timing_table` (another timing of a cartridge animation); the between-play pause and the walk to the face off (`hold_*`), a
referee in play (`referee_on` and `referee_*`), another passing and one-timer (`pass_on`, `onetimer_on` and their calls), face off
(`faceoff_pc_*`), goalie (`goalie_*`), bench fall (`benchfall_*`), penalties (`pen_minutes`, `pen_goal_keep`), three stars
(`stars_rule_on`, `stars_*`), Stanley Cup presentation (`cup_rule_on`, `cup_*`, `celebrate_on`) and moves (`moves_fake_pc`,
`moves_scatter`; `moves_shared` is the game's moves state they share, and `moves_block_now` the Shot blocking row's block for its computer). Hat trick hats (`hats_rule_on`: the face off waits for them); the arena animations drawn by the extension (`arena_anims_ext`: none from the game); the overall ratings as the cards, the scouting report and the Rosters page print them (`overall_shown_hook`, `src/game.h`: another scale for the number shown only, `NULL` the cartridge's); a wider rink (`rink_size`: the side boards', face off dots' and camera's x, `NULL` the cartridge's; only what is measured from the boards or the dots moves; its `cut`, `cutd`, `cuts` a shorter rink: a strip of the ice left out each side of the red line, `rink_cut` in `src/logic.c` the move over it and `view_y`, `view_vpos` in `src/view.h` the picture closed over it); and in `native/ext_game.c` the window's: the VDP and sprites another layer draws from (`pclayers_vdp`, `pclayers_sprites`) and the frame another sprite set shows for a player (`pcspr_pc_frame`, -1 none). Each answers "the cartridge's" in
`mods/cartridge.c`; and the jersey a team wears (`native_jersey_alt`, `native_jersey_worn`) with
any edits to its PC sprite colours. An extension that answers them puts those files in its `EXT_OUT` and defines
them all.

It can ask the window for a row's choice and change it as the player would (`ext_row_get`, `ext_row_set`; a row of the game's own
by key with `ext_game_row_set`), and read and set a rule as the Game page does (`ext_rule_setting`, `ext_rule_set`).

The sound questions are the window's too (`native/ext_game.c`): whether a voice is speaking (`announcer_speaking`), which cartridge
sound effects the extension plays in its own place (`pcsfx_mutes`, `pcsfx_takes`), and the Sega CD scouting report's own clips for a
player (`voiceclips_on`, `voiceclips_scout_*`); `anthem_rule` (`mods/cartridge.c`) says whether the anthems play before the first face off.

Online play's build check: peers compare the build's identity, which with an extension is this repository's commit and the
extension folder's (`<commit>+<extension commit>`, each with `-dirty` for changes not committed; `$(OBJ)/build_id/build_id.h`),
so builds with different extension code don't play each other.

Rules: every rule, the extension's too, is in `rules[]` and in the state, and an online session plays by the host's. A
row with a rule sets it the way the page's own rows do (kept in settings.ini as `rules.<key>`, the next game's, and offline
this game's from the next frame).
