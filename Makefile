# ninety-four: NHL '94 rebuilt in C.
#   make nhl94          the native game (build/nhl94, on pulseman at MDRT)
#   make test           the function-level capture tests (out/captures/*.cap)
#   make lockstep       the native game against the oracle at every vblank (out/vectors/*.lockstep)
#   make vectors        record the saved states, snapshots and test vectors that are missing
#   make runtime-check  pulseman's tests on this game's vectors
#   make golden         record the native game's golden runs (out/golden; make golden-check compares)
#   make golden-cross   the native game built by another compiler (Clang), checked against them
#   make golden-ubsan   a build with the undefined behaviour sanitizer, checked against them
#   make netplay-check  two players online (headless, a simulated network) against solo runs
#   make runtime-selfcheck  pulseman's tests on the native game's own traces (nhl94 --record)
#   make relaytest      the Z80 relay port against the sound traces
#   make rulestest      the game rules on the game's routines (test/rules_test.c)
#   make rosterstest     roster sets: the cartridge's exported and built again, a 32-team one, broken ones,
#                       hacks on the 32-team template (../roms or HACKS=) extracted
#   make scouttest      the Sega CD scouting report: Ron Barr's paragraphs paced by his clips (a made-up disc)
#   make viewcheck      every picture option on and off in every view (play, penalty, pause, replay, reverse, fades, sides)
#   make btniconstest   Button icons: each screen that names a button drawn with the PlayStation's and the Xbox's
#   make rendercheck    the replay stopped, the camera over every place: each spot of the rink looks the same at the
#                       middle, the 4:3 edge and the 16:9 sides (4:3 / 16:9; docs/RENDERING.md)
#   make fightratetest  the fight ratings (mods/fight/host/fightrate.c): name matching, the scales, hostile session blobs
#   make replaymousetest  the instant replay's mouse gestures (test/replaymouse_test.c, no window)
#   make leaguefmttest  a league's format.ini and divisions.csv as the season's SeasonFormat bytes (mods/season/leaguefmt.c)
#   make sramtest       the window's save RAM beside the program, kept between runs from other folders
#   make setupoptstest  the setup screen's options kept between runs (out/setup.ini beside the program; never in a session)
#   make oracle         the hooked oracle core (build/nhl_oracle.so)
#   make gen            regenerate the committed headers from ref/ and the asm rebuild
#   make release VERSION=0.3.2  the downloads for Linux, Windows and macOS in out/release/v0.3.2,
#                       named by the version (tools/release.sh; NOTES=FILE their notes)
CC      ?= gcc
WERROR  ?= -Werror
WARN    := -Wall -Wextra -Wshadow -Wstrict-prototypes -Wmissing-prototypes -Wno-unused-parameter $(WERROR)
CFLAGS  ?= -std=gnu11 -O1 -g $(WARN)
# src/: the cartridge's game. mods/: the customizations that run inside it (fights, the referee in play), called only
# through src/rules.h; VANILLA=1 leaves mods/ out (docs/VANILLA.md)
# a mod's files are in mods/<name>/ (a family's in mods/<family>/<name>/, as the NHL94Genesis ROM's mods/), named as the ROM's
# mod where there is one (docs/VANILLA.md "The layers"); mods/cartridge.c is the cartridge's answers to the extension hooks
# a mod's host side (pictures, sounds, files it reads: no game routine of its own) is in its host/ folder
# (mods/<name>/host/, mods/<family>/host/), built as native/ is
MODHOST := $(sort $(wildcard mods/*/host/*.c))
MODSRC  := mods/cartridge.c $(filter-out $(MODHOST),$(sort $(wildcard mods/*/*.c mods/*/*/*.c)))
MODHDR  := $(sort $(wildcard mods/*/*.h mods/*/*/*.h))
MODINC  := -Imods $(addprefix -I,$(patsubst %/,%,$(sort $(dir $(MODHDR)))))
SRC     := $(wildcard src/*.c) $(MODSRC)
HDR     := $(wildcard src/*.h) $(MODHDR)
TESTSRC := test/captest.c test/replay.c test/stubs.c test/ports.c test/hal_replay.c
CAPS    := $(wildcard out/captures/*.cap)
PY      := python3 -I

build/captest: $(SRC) $(HDR) $(TESTSRC) test/replay.h test/ports.h
	@mkdir -p build
	$(CC) $(CFLAGS) -Isrc $(MODINC) -Itest -o $@ $(SRC) $(TESTSRC)

# the game rules on the game's routines, RAM set up by hand (test/rules_test.c)
build/rulestest: $(SRC) $(HDR) test/rules_test.c test/hal_null.c native/ratings.c native/rules.c native/ext_none.c
	@mkdir -p build
	$(CC) $(CFLAGS) -Isrc $(MODINC) -Itest -Inative -I$(MDRT)/include -o $@ $(SRC) test/rules_test.c test/hal_null.c native/ratings.c native/rules.c native/ext_none.c
rulestest: build/rulestest
	./build/rulestest
build/fightratetest: test/fightrate_test.c mods/fight/host/fightrate.c mods/fight/host/fightrate.h mods/fight/host/fightrate_pim.inc
	@mkdir -p build
	$(CC) $(CFLAGS) -Isrc -Inative -Imods/fight/host -I$(OVERBAR_DIR)/include $(shell pkg-config --cflags sdl2) -o $@ test/fightrate_test.c mods/fight/host/fightrate.c $(SDLLIBS)
fightratetest: build/fightratetest
	./build/fightratetest
.PHONY: fightratetest
build/leaguefmttest: test/leaguefmt_test.c mods/season/leaguefmt.c mods/season/leaguefmt.h
	@mkdir -p build
	$(CC) $(CFLAGS) -Imods/season test/leaguefmt_test.c mods/season/leaguefmt.c -o $@
leaguefmttest: build/leaguefmttest
	build/leaguefmttest

build/replaymousetest: test/replaymouse_test.c native/replaymouse.c native/replaymouse.h
	@mkdir -p build
	$(CC) $(CFLAGS) -Inative test/replaymouse_test.c native/replaymouse.c -o $@
replaymousetest: build/replaymousetest
	./build/replaymousetest

# roster sets: the cartridge's exported and built again (byte for byte), a 32-team one, broken ones
# (tools/rosterstest.py; the ROM as for make nhl94)
build/rosterstest: native/rom95g.c native/rosters9394.inc native/rosters93fit.inc native/rosters.c native/banner.c native/romsrc.c native/art.c native/ratings.c src/rosters.c src/rom.c src/rosters.h src/rom.h native/native.h test/rosters_test.c mdrt
	@mkdir -p build
	$(CC) $(CFLAGS) -DROM95G_NO_SDL -Isrc -Inative -Imods/segacd/host -I$(MDRT)/include -o $@ native/rosters.c native/rom95g.c native/banner.c native/romsrc.c native/art.c native/ratings.c src/rosters.c src/rom.c \
	    test/rosters_test.c $(MDRT)/$(MDRTB)/libmdrt.a -lm $(CXXLIB)
# a roster set as a cartridge's league (tools/romleague.c): its tables and art in the cartridge's formats, for a ROM built
# from the 68000 source with more teams (build/romleague ROM SET OUT_DIR)
build/romleague: native/rom95g.c native/rosters9394.inc native/rosters93fit.inc native/rosters.c native/banner.c native/romsrc.c native/art.c native/ratings.c src/rosters.c src/rom.c src/rosters.h src/rom.h native/native.h tools/romleague.c mods/season/leaguefmt.c mods/season/leaguefmt.h mdrt
	@mkdir -p build
	$(CC) $(CFLAGS) -DROM95G_NO_SDL -Isrc -Inative -Imods/season -Imods/segacd/host -I$(MDRT)/include -o $@ native/rosters.c native/rom95g.c native/banner.c native/romsrc.c native/art.c native/ratings.c src/rosters.c src/rom.c \
	    tools/romleague.c mods/season/leaguefmt.c $(MDRT)/$(MDRTB)/libmdrt.a -lm $(CXXLIB)
rosterstest: build/rosterstest build/romleague build/nhl94$(EXE)
	$(PY) tools/rosterstest.py

# the Sega CD's scouting report: Ron Barr's paragraphs paced by his clips on a made-up disc (tools/scouttest.py)
scouttest: build/nhl94$(EXE)
	$(PY) tools/scouttest.py
# the instant replay stopped and its camera moved over every place it goes, in 4:3 and 16:9:
# a spot of the rink that looks different at the screen's edge or in the 16:9 sides fails (tools/rendercheck.py, docs/RENDERING.md)
rendercheck: build/nhl94$(EXE)
	$(PY) tools/rendercheck.py
# every picture option on and off in one scripted game with a roster set, 4:3 and 16:9: the play, the penalty screen, the pause,
# the instant replay, its reverse angle, their fades and their 16:9 sides; an option not drawn in one fails, and a Game page row
# in neither of its lists (tools/viewcheck.py, docs/RENDERING.md)
viewcheck: build/nhl94$(EXE)
	$(PY) tools/viewcheck.py
# Button icons: the instant replay's panel and options box, the line box, name entry and the roster's Switch Teams drawn as
# tools/btnicons/make.py made them, with the PlayStation's and the Xbox's, and nothing else changed (tools/btnicons/check.py)
btniconstest: build/nhl94$(EXE)
	$(PY) tools/btnicons/check.py

# pauses with every host overlay on, each frame of their fades: nothing pops in, goes or moves (tools/pausetest.py)
pausetest: build/nhl94$(EXE)
	$(PY) tools/pausetest.py

# the window's save RAM between runs started from other working folders (tools/sramtest.py: SDL's dummy drivers)
sramtest: build/nhl94$(EXE)
	$(PY) tools/sramtest.py

# the setup screen's options between runs (tools/setupoptstest.py: headless with --setup-options, a session, the window)
setupoptstest: build/nhl94$(EXE)
	$(PY) tools/setupoptstest.py

test: build/captest
	@test -n "$(CAPS)" || { echo "no captures in out/captures: tools/hybrid/capture_all.sh records them"; exit 1; }
	@# (RAM's bytes only through src/mem.h's places: no host pointer into g as bytes in the game's code;
	@#  a typed member's address, &g.teams[0], is native)
	@grep -nE '\bram_ptr\(|&g([^.[:alnum:]_]|$$)' $(filter-out src/ram.h src/ram.c src/mem.h,$(wildcard src/*.c src/*.h)); \
	    case $$? in 1) ;; 0) echo "raw RAM access outside src/mem.h (above)"; exit 1;; *) exit 1;; esac
	@# (the roster set's teams through src/rosters.h's tables: no team data read by its address, no table
	@#  of the cartridge's formats but the banners', which are art; rosters_team(t)->data is the table's own)
	@awk '/(^|[^A-Za-z0-9_])RS\((TeamList|TeamPalettes|TeamSongs|TeamRatings|FeaturedPictures|playoffseats|PlayerRecordOffsets|OptionTeamNames|TeamLogoBitmaps|TeamLogoPalettes|TeamGfxList)\)/ || \
	      (/[.>]data([^A-Za-z0-9_]|$$)/ && !/->data = rosters_team\(/ && !/rosters_team\([^()]*\)->data/) { print FILENAME ":" FNR ": " $$0; bad = 1 } END { exit bad }' \
	    $(filter-out src/rosters.c src/rosters.h,$(wildcard src/*.c src/*.h)); \
	    case $$? in 0) ;; 1) echo "a team's data read outside the roster set's tables (above)"; exit 1;; *) exit 1;; esac
	./build/captest $(CAPS)

# the native game: build/nhl94, on pulseman (MDRT: the git submodule ext/pulseman, or another
# checkout; its release build with the SDL2 platform)
MDRT   ?= ext/pulseman
NATIVE := $(wildcard native/*.c) $(MODHOST)
# VANILLA=1: the game without the host extras (game rules, roster sets, states, online play):
# build/nhl94-vanilla, its own objects (native/vanilla/stubs.c, docs/VANILLA.md)
ifeq ($(VANILLA),1)
NATIVE := $(filter-out $(addprefix native/,rules.c rosters.c rom95g.c romsrc.c art.c banner.c ratings.c state.c net.c menuopts.c) mods/deluxetitle/host/deluxetitle.c mods/fight/host/fightrate.c mods/scorebox92/host/scorebox92.c mods/pcsprites/host/pcsprites.c,$(NATIVE)) native/vanilla/stubs.c native/vanilla/mods.c
SRC    := $(wildcard src/*.c) mods/cartridge.c mods/nose4web/greenfan/greenfan.c
VFLAGS := -DNHL94_VANILLA                                # (src/rules.h: every RULE() the cartridge's 0)
BIN    ?= build/nhl94-vanilla$(EXE)
OBJ    ?= build/obj-vanilla
endif
# an extension (native/ext.h, docs/EXTENSIONS.md): make EXTENSION=path/to/dir builds the game with the extension's sources. Its
# extension.mk sets EXT_GAME (its game-side C, built as mods/ is), EXT_HOST (its host-side C), EXT_OUT (this game's files it
# replaces: native/ext_none.c at least, and mods/cartridge.c and native/ext_game.c when it answers the game's own questions), EXT_FLAGS
# and EXT_ICON (its own Windows icon, a file named icon.ico; else res/icon.ico); its objects go to $(OBJ)/extension
ifdef EXTENSION
EXTENSION := $(abspath $(EXTENSION))
include $(EXTENSION)/extension.mk
SRC    := $(filter-out $(EXT_OUT),$(SRC))
NATIVE := $(filter-out $(EXT_OUT),$(NATIVE))
BIN    ?= build/nhl94-extended$(EXE)
OBJ    ?= build/obj-extended
endif
MDRTB  ?= build/release
# PulseMan's core only: its SDL2 front end is native/pulseman/sdl2.c, a copy with this game's host
# changes, so ext/pulseman stays the upstream commit
MDRTLIBS := $(MDRT)/$(MDRTB)/libmdrt.a
ifeq ($(OS),Windows_NT)
EXE    ?= .exe
NETLIB ?= -lws2_32                                       # (pulseman's online play: Winsock)
WINLIB ?= -lgdi32                                        # (native/controls_win.c draws with GDI)
WINDRES ?= $(if $(findstring gcc,$(CC)),$(patsubst %gcc,%windres,$(CC)),windres)
# (Windows: the C++ runtime linked in, so the game needs only SDL2.dll beside it)
CXXLIB ?= -static-libgcc -Wl,-Bstatic -lstdc++ -Wl,--whole-archive -lwinpthread -Wl,--no-whole-archive -Wl,-Bdynamic
endif
# (pulseman's ymfm core is C++)
CXXLIB ?= -lstdc++
# (Windows: SDL2's -mwindows is left out, so the game keeps its console; out/ is where save RAM
# and states go)
SDLLIBS := $(filter-out -mwindows,$(shell pkg-config --libs sdl2))
# a file at a time into OBJ: the game's routines instrumented (the C side follows the routines the
# game is in, so states know where it waits), the native side not
BIN    ?= build/nhl94$(EXE)
OBJ    ?= build/obj
ifeq ($(OS),Windows_NT)
ICONO  := $(OBJ)/icon.o                                  # (the exe's icon, res/icon.ico, or an extension's EXT_ICON)
endif
NOBJ   := $(SRC:%.c=$(OBJ)/%.o) $(NATIVE:%.c=$(OBJ)/%.o) $(EXT_GAME:%.c=$(OBJ)/extension/%.o) $(EXT_HOST:%.c=$(OBJ)/extension/%.o)
# Overbar, the host menu and scaler: the git submodule native/overbar (git submodule update --init)
OVERBAR_DIR := native/overbar
-include $(OVERBAR_DIR)/overbar.mk
OVERBARO := $(OVERBAR_LIB_NAMES:%=$(OBJ)/native/overbar/%.o) $(OBJ)/native/overbar/pulseman_menu.o
# (native/pulseman/include and Overbar's include come before PulseMan's: the SDL2 header with the
# host hooks, and the menu header with mdrt_menu_at)
NFLAGS  = $(CFLAGS) $(SANITIZE) -O2 -Isrc $(MODINC) -Inative -Inative/pulseman/include $(OVERBAR_INC) -I$(MDRT)/include $(shell pkg-config --cflags sdl2)
MDRTHDR := $(wildcard $(MDRT)/include/mdrt/*.h)
nhl94: $(BIN)
$(OBJ)/src/%.o: src/%.c $(HDR) $(MDRTHDR)
	@mkdir -p $(dir $@)
	$(CC) $(NFLAGS) $(VFLAGS) -finstrument-functions -c $< -o $@
$(OBJ)/mods/%.o: mods/%.c $(HDR) $(MDRTHDR)
	@mkdir -p $(dir $@)
	$(CC) $(NFLAGS) -finstrument-functions -c $< -o $@
$(OBJ)/native/%.o: native/%.c $(wildcard $(OVERBAR_DIR)/include/overbar/*.h) $(HDR) native/native.h native/routines_gen.h $(MDRTHDR)
	@mkdir -p $(dir $@)
	$(CC) $(NFLAGS) -c $< -o $@
$(MODHOST:%.c=$(OBJ)/%.o): $(OBJ)/%.o: %.c $(wildcard $(OVERBAR_DIR)/include/overbar/*.h) $(HDR) native/native.h native/routines_gen.h $(MDRTHDR)
	@mkdir -p $(dir $@)
	$(CC) $(NFLAGS) -c $< -o $@
$(OBJ)/native/clock.o: native/costs.inc
ifdef EXTENSION
EXT_HDR := $(shell find $(EXTENSION) \( -name '*.h' -o -name '*.inc' \) -not -path '*/port/*' 2>/dev/null)   # (.inc: built-in data, e.g. art)
$(EXT_GAME:%.c=$(OBJ)/extension/%.o): $(OBJ)/extension/%.o: $(EXTENSION)/%.c $(HDR) $(EXT_HDR) $(MDRTHDR)
	@mkdir -p $(dir $@)
	$(CC) $(NFLAGS) $(EXT_FLAGS) -finstrument-functions -c $< -o $@
$(EXT_HOST:%.c=$(OBJ)/extension/%.o): $(OBJ)/extension/%.o: $(EXTENSION)/%.c $(wildcard $(OVERBAR_DIR)/include/overbar/*.h) $(HDR) $(EXT_HDR) native/native.h $(MDRTHDR)
	@mkdir -p $(dir $@)
	$(CC) $(NFLAGS) $(EXT_FLAGS) -c $< -o $@
endif
# the build's identity, which netplay's peers compare (the same code on both): the commit, "-dirty"
# with changes not committed; with an extension, its folder's commit too ("+" its commit, "-dirty" when its folder has
# changes), so two builds with different extension code never play each other. Written again only when it changes; an
# extension's build keeps its own copy beside its objects, so the two builds of one checkout don't overwrite each other's
BUILD_ID_H := $(if $(EXTENSION),$(OBJ)/build_id/build_id.h,build/build_id.h)
$(OBJ)/native/net.o: $(BUILD_ID_H)
NFLAGS += -I$(dir $(BUILD_ID_H)) $(OVERBAR_DEFS)
ifdef EXTENSION
NFLAGS += -DNHL94_EXTENSION                              # (the host knows it is an extension's build: Video > Blend is this port's own)
endif
$(BUILD_ID_H): FORCE
	@mkdir -p $(dir $@)
	@c=$$(git rev-parse HEAD 2>/dev/null | cut -c1-12); git diff --quiet HEAD 2>/dev/null || c="$$c-dirty"; c=$${c:-unknown}; \
	    if [ -n "$(EXTENSION)" ]; then \
	        e=$$(git -C "$(EXTENSION)" rev-parse HEAD 2>/dev/null | cut -c1-12); \
	        git -C "$(EXTENSION)" diff --quiet HEAD -- . 2>/dev/null || e="$$e-dirty"; c="$$c+$${e:-unknown}"; fi; \
	    id='#define NHL94_BUILD "'"$$c"'"'; \
	    [ "$$(cat $@ 2>/dev/null)" = "$$id" ] || echo "$$id" > $@
FORCE:
ICON_ICO := $(if $(EXT_ICON),$(EXT_ICON),res/icon.ico)        # (an extension's own icon: EXT_ICON, a file named icon.ico)
$(OBJ)/icon.o: res/icon.rc $(ICON_ICO)
	@mkdir -p $(dir $@)
	$(WINDRES) -I $(dir $(ICON_ICO)) $< -O coff -o $@
$(OBJ)/native/overbar/%.o: $(OVERBAR_DIR)/src/%.c $(OVERBAR_HDRS) | overbar
	@mkdir -p $(dir $@)
	$(CC) $(NFLAGS) $(OVERBAR_DEFS) -c $< -o $@
$(OBJ)/native/overbar/pulseman_menu.o: $(OVERBAR_PULSEMAN_SRC) $(OVERBAR_HDRS) | overbar
	@mkdir -p $(dir $@)
	$(CC) $(NFLAGS) -c $< -o $@
overbar:
	@test -f $(OVERBAR_DIR)/overbar.mk || { echo "no Overbar at $(OVERBAR_DIR): git submodule update --init"; exit 1; }
.PHONY: overbar
# the MiSTer filter files Overbar ships (native/overbar/mister), copied beside the program, where
# Overbar looks for its mister folder; copied again when Overbar's copy changes
MISTER := $(patsubst %/,%,$(dir $(BIN)))/mister
$(MISTER)/README.md: $(OVERBAR_DIR)/mister/README.md $(OVERBAR_DIR)/overbar.mk | overbar
	$(call overbar_copy_mister,$(patsubst %/,%,$(dir $(BIN))))
# the box's 3D models (res/box, overbar/box.h), beside the program; copied again when they change
BOXDATA := $(patsubst %/,%,$(dir $(BIN)))/box/gen94/scene.txt
$(BOXDATA): $(wildcard res/box/gen94/* res/box/gen94/tex/*)
	@mkdir -p $(dir $(BOXDATA))
	cp -r res/box/gen94/. $(dir $(BOXDATA))
	@touch $@
# the frame generation model (Overbar third_party/rife, MIT) for the movie's 30 fps, beside the program
RIFE := $(patsubst %/,%,$(dir $(BIN)))/rife-v4.6/flownet.bin
$(RIFE): $(OVERBAR_DIR)/third_party/rife/rife-v4.6/flownet.bin | overbar
	$(call overbar_copy_rife,$(patsubst %/,%,$(dir $(BIN))))
# PC sprite data (Abdul 2026-12-13, turnkey): the ROM repo beside this one (or beside the repo holding this one as a submodule) remakes it when its inputs changed (face-off map,
# jersey fixes, roster sets) and copies it to build/pcs and build/rosters/<set>/pcs. Never fails the build; PCS_AUTO=0 skips it
PCS_ROM := $(firstword $(wildcard $(addsuffix /mods/pcsprites/ensureData.js,../NHL94Genesis ../nhl94genesis ../../NHL94Genesis ../../nhl94genesis)))
PCS_AUTO ?= 1
.PHONY: pcsdata
pcsdata:
	@if [ "$(PCS_AUTO)" = 1 ] && [ -n "$(PCS_ROM)" ] && command -v node >/dev/null 2>&1; then \
	  node "$(PCS_ROM)" --into "$(patsubst %/,%,$(dir $(BIN)))" || echo "warning: PC sprite data not refreshed (the build goes on with what is there)"; \
	else echo "pcsdata: skipped (no ../NHL94Genesis or node, or PCS_AUTO=0)"; fi
$(BIN): $(NOBJ) $(OVERBARO) $(ICONO) mdrt | $(MISTER)/README.md $(BOXDATA) $(RIFE) pcsdata
	@mkdir -p $(dir $@) out
	$(CC) $(CFLAGS) $(SANITIZE) -O2 $(LDFLAGS) -o $@ $(NOBJ) $(OVERBARO) $(ICONO) $(MDRTLIBS) $(SDLLIBS) -lm $(CXXLIB) $(NETLIB) $(WINLIB)
mdrt:
	@test -f $(MDRT)/Makefile || { echo "no pulseman at $(MDRT): git submodule update --init (or make MDRT=path/to/pulseman)"; exit 1; }
	@# (env -u MAKEFLAGS: the flags given to this make, such as a CFLAGS override, are not PulseMan's)
	env -u MAKEFLAGS -u MFLAGS $(MAKE) -C $(MDRT) MODE=release B=$(MDRTB) CC="$(CC)" CXX="$(CXX)" AR="$(AR)" $(MDRTB)/libmdrt.a

# the saved states, snapshots and vectors (tools/oracle/vectors.py holds the recipes)
vectors: build/nhl_oracle.so
	$(PY) tools/oracle/vectors.py record
lockstep: build/nhl94
	$(PY) tools/oracle/vectors.py check
# the same vectors on the vanilla build (make VANILLA=1 nhl94): the game with every extra left out
lockstep-vanilla:
	$(MAKE) VANILLA=1 nhl94
	NHL94_BIN=build/nhl94-vanilla $(PY) tools/oracle/vectors.py check
runtime-check:
	$(MAKE) -C $(MDRT) check MDRT_VECTORS=$(abspath out/vectors) MDRT_REQUIRE_VECTORS=1
# pulseman's tests on the native game's own traces (nhl94 --record): 600 frames of play, headless
runtime-selfcheck: build/nhl94
	@test -f out/states/faceoff.snap || { echo "runtime-selfcheck needs out/states/faceoff.snap: make vectors"; exit 1; }
	@mkdir -p out/selfvectors
	./build/nhl94 --headless --snap out/states/faceoff.snap --input tools/oracle/scripts/random_seed94.txt --frames 600 --record out/selfvectors
	$(MAKE) -C $(MDRT) check MDRT_VECTORS=$(abspath out/selfvectors)
# golden runs: the native game's own output, frame by frame, against a build's recorded runs
golden: build/nhl94
	$(PY) tools/golden.py record
golden-check: build/nhl94
	$(PY) tools/golden.py check
# netplay: two headless players over the loopback through a simulated network, every frame as a
# solo run of the same buttons (tools/netplay_check.py)
netplay-check: build/nhl94
	$(PY) tools/netplay_check.py
# the native game and pulseman built by another compiler (XCC, XCXX, XAR: Clang's by default; or
# ZIG=path/to/zig, its Clang) into build/cross, its golden runs checked against those recorded
# here (out/golden-cross): the game plays bit for bit the same whatever compiles it, which netplay
# between builds needs
XCC     ?= clang
XCXX    ?= clang++
XAR     ?= ar
XCXXLIB ?= -lstdc++
ifdef ZIG
XCC     := $(abspath $(ZIG)) cc
XCXX    := $(abspath $(ZIG)) c++
XAR     := $(abspath $(ZIG)) ar
XCXXLIB := -lc++
endif
golden-cross:
	$(MAKE) CC="$(XCC)" CXX="$(XCXX)" AR="$(XAR)" CXXLIB="$(XCXXLIB)" BIN=build/cross/nhl94$(EXE) OBJ=build/cross/obj \
	    MDRTB=build/cross build/cross/nhl94$(EXE)
	$(PY) tools/golden.py check --build build/cross/nhl94$(EXE) --out out/golden-cross
# the native game built with GCC's undefined behaviour sanitizer (any undefined behaviour stops it)
# into build/ubsan, its golden runs checked against those recorded here (out/golden-ubsan)
golden-ubsan:
	$(MAKE) SANITIZE="-fsanitize=undefined -fno-sanitize-recover=undefined" BIN=build/ubsan/nhl94$(EXE) \
	    OBJ=build/ubsan/obj build/ubsan/nhl94$(EXE)
	$(PY) tools/golden.py check --build build/ubsan/nhl94$(EXE) --out out/golden-ubsan

# the Z80 relay port against sound traces
relaytest: build/relaytest
	./build/relaytest $(wildcard out/vectors/*.sndtrace)
build/relaytest: test/relaytest.c src/z80.c src/z80.h src/rom.c src/rom.h
	@mkdir -p build
	$(CC) $(CFLAGS) -Isrc -o $@ test/relaytest.c src/z80.c src/rom.c

# the colour player photos' maths against the prototype's pictures (needs the player's files: tools/cardcolor_check.c)
build/cardcolor_check: tools/cardcolor_check.c mods/colourcards/host/cardcolor_xfer.c mods/colourcards/host/cardcolor_xfer.h mods/colourcards/host/cardcolor_table.inc
	@mkdir -p build
	$(CC) $(CFLAGS) -o $@ tools/cardcolor_check.c mods/colourcards/host/cardcolor_xfer.c -lm

# the release's downloads, named by the version, built from clean at the commit checked out
release:
	tools/release.sh $(VERSION)

oracle: build/nhl_oracle.so
build/nhl_oracle.so: tools/hybrid/oracle_shim.c
	$(MAKE) -s -f tools/hybrid/Makefile

# The generated headers are committed; a build never remakes them. `make gen` regenerates
# tables/strings from current 94G (`$NHL_ASM` or ../nhl94genesis). Output *_gen.h names stay.
# Oracle pin (ref/NHL94Genesis, build/asm/symbols.json) is not rewritten; ram/symbols/anim/routines
# still use it when present (`make gen-pin`).
ifndef NHL_ASM
NHL_ASM := $(firstword $(wildcard ../nhl94genesis ../NHL94Genesis))
endif
ASMSRC  := $(NHL_ASM)/src
gen:
	@test -d "$(ASMSRC)" || { echo "make gen needs NHL94Genesis at \$$NHL_ASM or ../nhl94genesis"; exit 1; }
	@mkdir -p out
	$(PY) tools/gen_tables.py $(ASMSRC)/engine/collide94.asm "checkpuckcoll/.cbg:cbg" "checkpuckcoll/.cbgsq:cbgsq" "puckgoalie/.list:savelist" "puckgoalie/.list2:saveodds" "puckgoalie/.list3:saveodds3" "Setplass/.alist:alist" "FallDown/.FallList:FallList" checkinglist -o src/collide_tables_gen.h
	$(PY) tools/gen_tables.py $(ASMSRC)/engine/logic94.asm "asswingo/.dedata:wingo_zones" "asscentero/.dedata:centero_zones" "asspuckc/.postab2:puckc_postab" "goaliesave/.saveanim:saveanim" "CompLine/.hl1:homelines" "CompLine/.al1:awaylines" "puckfaceoff2/.apl:fo_apl" "puckfaceoff2/.ptab:fo_ptab" "Endfaceoff/.ftab:fo_ftab" "doplayeracc/.ftab:turn_ftab" MaxSpeed dirtab -o src/checks_tables_gen.h
	$(PY) tools/gen_tables.py $(ASMSRC)/engine/logic94.asm "getlchoice/.tab:lchoice_tab" shotsets -o src/input_tables_gen.h
	$(PY) tools/gen_tables.py $(ASMSRC)/engine/hockey94.asm "GetPeriodTime/.timetab:periodtimes" -o src/hockey_tables_gen.h
	$(PY) tools/gen_tables.py $(ASMSRC)/engine/video94.asm "showzam/.ftab:zam_ftab" "checksso/.tab:sso_tab" -o src/display_tables_gen.h
	$(PY) tools/gen_tables.py $(ASMSRC)/engine/setup94.asm "defaultsprites/.listsso:listsso" "defaultsprites/.listffo:listffo" "defaultsprites_0/.list:dslist" -o src/setup_tables_gen.h
	$(PY) tools/gen_tables.py $(ASMSRC)/engine/scoreboard94.asm sctab "StartHL2/.postab:hl_postab" -o src/scoreboard_tables_gen.h
	$(PY) tools/gen_strings.py $(ASMSRC)/engine/logic94.asm -o src/checks_strings_gen.h
	$(PY) tools/gen_strings.py $(ASMSRC)/engine/logic94.asm -o src/input_strings_gen.h
	$(PY) tools/gen_strings.py $(ASMSRC)/engine/penalty94.asm -o src/penalty_strings_gen.h
	$(PY) tools/gen_strings.py $(ASMSRC)/engine/scoreboard94.asm -o src/scoreboard_strings_gen.h
	$(PY) tools/gen_strings.py $(ASMSRC)/engine/period94.asm -o src/period_strings_gen.h
	$(PY) tools/gen_strings.py $(ASMSRC)/engine/hockey94.asm -o src/hockey_strings_gen.h
	$(PY) tools/gen_strings.py $(ASMSRC)/engine/video94.asm -o src/display_strings_gen.h
	$(PY) tools/gen_strings.py $(ASMSRC)/engine/replay94.asm -o src/replay_strings_gen.h
	$(PY) tools/gen_strings.py $(ASMSRC)/front/title94.asm $(ASMSRC)/ui94.asm -o src/title_strings_gen.h
	$(PY) tools/gen_strings.py $(ASMSRC)/engine/setup94.asm -o src/data_strings_gen.h
	$(PY) tools/gen_strings.py $(ASMSRC)/front/shootout94.asm -o src/shootout_strings_gen.h
	$(PY) tools/gen_strings.py $(ASMSRC)/front/menu94.asm -o src/menu_strings_gen.h
	$(PY) tools/gen_strings.py $(ASMSRC)/front/stats94.asm -o src/stats_strings_gen.h
	$(PY) tools/gen_strings.py $(ASMSRC)/engine/setup94.asm -o src/attract_strings_gen.h
	$(PY) tools/gen_strings.py $(ASMSRC)/front/cards94.asm -o src/cards_strings_gen.h
	$(PY) tools/gen_strings.py $(ASMSRC)/front/optsetup94.asm -o src/optsetup_strings_gen.h
	$(PY) tools/gen_strings.py $(ASMSRC)/front/records94.asm -o src/records_strings_gen.h
	$(PY) tools/gen_strings.py $(ASMSRC)/engine/setup94.asm -o src/setup_strings_gen.h
	$(PY) tools/gen_strings.py $(ASMSRC)/front/scout94.asm -o src/scout_strings_gen.h
	@if [ -d ref/NHL94Genesis ] && [ -f build/asm/symbols.json ]; then $(MAKE) gen-pin; else echo "skip gen-pin (no ref/NHL94Genesis or build/asm/symbols.json)"; fi
	@git status --short -- src/ram.h 'src/*_gen.h' native/routines_gen.h
gen-pin:
	@test -d ref/NHL94Genesis || { echo "make gen-pin needs ref/NHL94Genesis: tools/fetch_refs.sh"; exit 1; }
	@test -f build/asm/symbols.json || { echo "make gen-pin needs build/asm/symbols.json: tools/asm/build_vasm.sh"; exit 1; }
	$(PY) tools/ramwidths.py ref/NHL94Genesis out/ramwidths.json
	$(PY) tools/callgraph.py > /dev/null
	$(PY) tools/gen_ram.py
	$(PY) tools/gen_symbols.py
	$(PY) tools/gen_anim.py
	$(PY) tools/gen_routines.py $(CC)

clean:
	rm -rf build/captest build/oracle_shim.o build/nhl94 build/obj build/cross build/relaytest
.PHONY: rulestest replaymousetest rosterstest scouttest pausetest rendercheck viewcheck btniconstest sramtest setupoptstest test oracle clean nhl94 relaytest mdrt vectors lockstep lockstep-vanilla runtime-check runtime-selfcheck golden golden-check \
	golden-cross golden-ubsan netplay-check gen gen-pin release FORCE
