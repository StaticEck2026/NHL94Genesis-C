/* NHL '94 on Linux: the C game on pulseman (ext/pulseman) in an SDL2 window, with sound. It
 * starts from power on (Start: the EA screen, the title, the setup screen ...); --snap FILE starts
 * from a snapshot of the oracle instead (tools/oracle/snapshot.py: RAM, VDP, Z80 RAM, the sound
 * chips' registers, the Z80's place, taken at a game-loop wait such as a faceoff's) and enters the
 * game loop. --boot (power on) is the default and still accepted.
 *
 * usage: nhl94 [--rom FILE] [--snap FILE | --boot] [--scale N] [--aspect] [--sram FILE]
 *              [--headless] [--frames N] [--shot FILE.ppm] [--shots DIR --every N] [--wav FILE]
 *              [--input FILE] [--state FILE] [--load-state FILE] [--save-state FRAME:FILE]
 *              [--load-at FRAME:FILE] [--net-load FRAME:FILE]
 *              [--lockstep FILE | --golden FILE] [--record DIR] [--fm-core nuked|ymfm]
 *              [--fm-model ym2612|ym3438] [--watch ADDR,...] [--restart-at FRAME]
 *              [--four-way] [--input2 FILE] [--input3 FILE] [--input4 FILE]
 *              [--rule NAME=VALUE ...] [--rosters DIR] [--check-rosters DIR] [--export-rosters DIR [--from WHAT]]
 *              [--extract-rom HACK DIR] [--pack-rosters DIR FILE.zip] [--art-check | --art-map]
 *              [--hashes FILE] [--host [PORT] | --join ADDR[:PORT] | --peer ADDR[:PORT]] [--port PORT]
 *              [--delay N] [--name NAME] [--here N] [--players N] [--net-sim MS,MS,%,%]
 *              [--smooth | --original | --speed smooth|original] [--setup-options FILE | --setup-settings FILE]
 *
 * --art-check (headless) counts every byte the VDP takes by DMA from the game's data and those in
 * no piece of the art map (art.c: every piece of art the game reads by number, the cartridge's
 * and the roster set's own), and says so at the end (tools/golden.py makes every run check it);
 * --art-map prints the map too, a piece a line.
 * --headless runs without a window or pacing (as fast as it goes): with --frames it stops, --shot
 * writes the last picture, --wav the sound, --input plays pad 1 from a script (tools/oracle/scripts)
 * and --golden writes a line of hashes a frame (make golden). Keys: pulseman's
 * (include/mdrt/platform_sdl2.h, all of them changeable in its settings file): pad 1 arrows,
 * Z / X / C = A / B / C, Enter = Start; pad 2 I J K L, Q / W / E, Tab; two game controllers; F1
 * mute, F2 / F3 volume, F4 held steps back (state.c), F5 pause, F6 held fast-forward, F7 slow
 * motion, F8 a frame while paused, F10 saves the replay as a GIF, F11 records one, F12 a
 * screenshot, Alt+Enter full screen, Esc the menu (states saved and loaded in its slots, or with
 * none named, --state FILE: out/nhl94.state). The settings are settings.ini in
 * the working directory. --scale and --aspect set the window for this run (otherwise the
 * settings' size and aspect).
 * --load-state FILE starts from a native state; --save-state FRAME:FILE (headless) saves one at
 * the first game loop wait from that frame on; --load-at FRAME:FILE (headless, alone) loads one at
 * that frame's wait as a session loads the host's (the frames going on: a solo run of a session's),
 * and --net-load FRAME:FILE (headless, the host) has the session load one for everyone from that
 * frame on (it says at which). --record DIR has pulseman write the run's
 * .vdptrace, .padtrace and .sndtrace into DIR (make runtime-selfcheck replays them). --fm-core and
 * --fm-model choose pulseman's FM core (Nuked-OPN2 by default, or the settings' in the window)
 * and the chip (the YM2612 of the first consoles by default, or the later YM3438). --all-sounds plays the game's sounds with no
 * limit (the Game page's Sound limit row: native/sfxall.c; the --wav has them). In the window
 * the ROM is --rom's, else the one chosen last in pulseman's menu (Esc), else "NHL 94 (UE) [!].gen"
 * here; when none is the 1 MB US/Europe cartridge, the menu asks for one. --restart-at FRAME
 * (headless) starts the game again at that frame on a new console, as the menu's reset does
 * (tools/golden.py checks that it goes as a fresh run), --frames then counting the new game's. --four-way puts EA's 4 Way Play in the
 * ports (the game finds it at power on: four players); --input2 to --input4 script pads 2-4. --watch prints work RAM words (hex addresses,
 * e.g. FFC472) at frame 1 and whenever they change. --cpu-bench T [--cpu-bench-seed N] (headless): the cpu mod's bench, both teams the
 * computer's, team T (1 home, 2 visitors) the one the CPU opponent and Difficulty rows play for, a line of each period's numbers. --rule and --rosters (headless; the window
 * takes them from its menu's Game rules and Rosters pages) set the game's rules (rules.c) and its
 * roster set, a folder of teams (rosters.c: DIR, or a folder of rosters/), whose save RAM is its own
 * (out/nhl94-NAME.srm, in the window). --export-rosters DIR [--from WHAT] writes the cartridge's roster set into DIR, to change
 * (or WHAT's: sega-cd, 1993-94-opening, 1993-94-deadline, a NHLPA 93 or NHL 95 ROM: rosters_export_from);
 * --extract-rom HACK DIR a hack's, one made on the community's 32-team template (read as data,
 * never run); --check-rosters DIR builds one and says what is wrong with it, or what it holds;
 * --pack-rosters DIR FILE.zip makes a folder a package (its files in a zip: to send, or to keep
 * in rosters/, which plays it as it is). --host, --join and --peer play online (net.c: two
 * players from power on, the host pad 1; in the window it connects first; headless, each plays
 * its pad's script and the run ends at --frames once both have every button), --delay the input
 * delay, --here N the players at this machine, --players N a host's players in all (up to four
 * machines; pads 3 or 4 played: 4 Way Play), --net-sim a simulated network for tests. --hashes FILE (headless) writes a line a frame
 * at its wait, the frame and hashes of work RAM, the VDP, Z80 RAM and save RAM, then the simulation's
 * (mdrt_sim_hash: all a state holds, which netplay's desync checks compare), frames a rollback plays
 * again included (tools/netplay_check.py compares the last of each with a solo run's). --play-hashes FILE (headless) writes a
 * line a frame of the play alone: the frame, a hash of the rink's objects (all but their pictures: attribute, frame, oldframe and
 * their sprites' VRAM), the teams and the clock, and the game's camera (Hpos, Vpos), none of which the picture changes (16:9's
 * wide picture plays as 4:3 does: netplay_check.py's wide).
 * Headless, the save RAM is a new cartridge's unless --sram FILE names one (read at power on and
 * written back if the game changed it); a player's out/nhl94.srm is never touched otherwise.
 * The setup screen's options (period length, penalties, line changes ...) are kept between runs in the
 * window, in out/setup.ini beside the program (native/menuopts.c: the settings, not the mode or teams); headless only
 * with --setup-options FILE (all nine, the mode and teams too: the tests') or --setup-settings FILE (as the window's),
 * and never in a netplay session (the session's are the host's).
 * --smooth (the default) is one vblank a game-loop pass. --original / --slowdown / --speed original
 * is the cartridge's slowdown (a 68k cost model: a pass can take extra vblanks, elapsed > 1). The
 * settings.ini's game.speed keeps the window's choice (Smooth unless it says original; no menu row).
 * --lockstep with --original checks lag frames (plan E6) instead of resyncing; Smooth still resyncs. */
#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <direct.h>
#define make_dir(d) _mkdir(d)
#else
#include <sys/stat.h>
#define make_dir(d) mkdir(d, 0777)
#endif
#include <SDL.h>
#include "game.h"
#include "anim_gen.h"
#include "hal.h"
#include "rom.h"
#include "symbols_gen.h"
#include "z80.h"
#include "native.h"
#include "debugcodes.h"
#include "fightrate.h"
#include "segacd.h"
#include "sfxall.h"
#include "mixbus.h"
#include "whiteice.h"
#include "benchfloor.h"
#include "skintone.h"
#include "rinklines.h"
#include "btnicons.h"
#include "frame.h"
#include "fight93.h"
#include "cardcolor.h"
#include "deluxetitle.h"
#include "layerorder.h"
#include "wide.h"
#include "square.h"
#include "compose.h"
#include "layers.h"
#include "logocolor.h"
#include "score92color.h"
#include "ext.h"
#include "rules.h"
#include "view.h"
#include "replaymouse.h"
#include "mdrt/platform_sdl2.h"

static const char *sides_shot_path;                       /* --sides-shot FILE: the select-sides screen (frontend.c) at the end */
static const char *snap, *shot_path, *shots_dir, *wav_path, *lockstep_path, *golden_path, *input_path[MDRT_PADS];
static int four_way;                    /* --four-way: EA's 4 Way Play in the ports */
static const char *state_file = "out/nhl94.state", *load_state_path, *save_state_path;
static const char *record_dir, *fm_core;
static uint32_t watch[16];              /* --watch: work RAM words printed when they change */
static uint16_t watched[16];
static int nwatch;
static int fm_model, fm_model_given;
static FILE *traces[3];                 /* --record: pulseman's .vdptrace, .padtrace, .sndtrace of the run */
static long save_state_frame = -1;
static int states, rewind_states;       /* states on (the window, or --save-state / --load-state); rewind (the window) */
static long stop_after = -1, shots_every = 600;
static int boot = 1;                    /* power on, unless --snap */
static long restart_frame = -1;         /* --restart-at */
static long load_at_frame = -1, net_load_frame = -1;   /* --load-at, --net-load */
static const char *load_at_path, *net_load_path;
static FILE *hashes;                    /* --hashes: a line a frame at its wait, frames played again included */
static FILE *play_hashes;               /* --play-hashes: the same frames, the play alone */
static int restarting;
static long run_offset;                 /* the game's frames less the console's, from the game's first frame */
static int run_known;                   /* (run_offset taken, since native_game began) */
static jmp_buf out;

/* ---- the snapshot --------------------------------------------------------------------------- */

/* "NHLS", version u32; work RAM, VRAM, CRAM, VSRAM, the VDP registers (32), Z80 RAM; version 2
 * adds a flags word (bit 0: the sound chips' registers follow, a snapshot from power on), the
 * YM2612's 512 and the PSG's 17 register bytes, the Z80's place (8), the 68k's PC (4) and the
 * I/O chip's 16 registers (tools/oracle/snapshot.py writes it) */
#define SNAP_BASE (8 + 0x10000 + 0x10000 + 128 + 80 + 32 + 0x2000)
static uint8_t snapshot[SNAP_BASE + 4 + 512 + 17 + 8 + 4 + 16];
static size_t snapshot_len;
static int snapshot_full;                                 /* version 2 */

static void read_snapshot(void)
{
    FILE *f = fopen(snap, "rb");
    if (!f) { fprintf(stderr, "cannot open %s (make one with tools/oracle/snapshot.py)\n", snap); exit(1); }
    snapshot_len = fread(snapshot, 1, sizeof snapshot, f);
    fclose(f);
    if (snapshot_len < 8 || memcmp(snapshot, "NHLS", 4)) { fprintf(stderr, "%s: not a snapshot\n", snap); exit(1); }
    uint32_t version = (uint32_t)(snapshot[4] | snapshot[5] << 8 | snapshot[6] << 16 | (uint32_t)snapshot[7] << 24);
    size_t want = version == 1 ? SNAP_BASE : version == 2 ? sizeof snapshot : 0;
    if (!want) { fprintf(stderr, "%s: snapshot version %u (this build reads 1 and 2)\n", snap, version); exit(1); }
    if (snapshot_len != want) { fprintf(stderr, "%s: %zu bytes, a version %u snapshot has %zu\n", snap, snapshot_len, version, want); exit(1); }
    snapshot_full = version == 2;
}

static void record(mdrt *m, int i);

/* the snapshot into the console: RAM, the VDP, Z80 RAM; the sound chips' registers written back
 * over a frame of their own, with the Z80 still; then the Z80 where it was */
static void load_snapshot(mdrt *m)
{
    const uint8_t *p = snapshot + 8;
    ram_unpack(p); p += 0x10000;
    mdrt_vdp_state s;
    memcpy(s.vram, p, 0x10000); p += 0x10000;
    for (int i = 0; i < 64; i++, p += 2) s.cram[i] = (uint16_t)(p[0] << 8 | p[1]);
    for (int i = 0; i < 40; i++, p += 2) s.vsram[i] = (uint16_t)(p[0] << 8 | p[1]);
    memcpy(s.reg, p, 24); p += 32;
    mdrt_vdp_set_state(mdrt_get_vdp(m), &s);
    memcpy(z80_ram, p, 0x2000); p += 0x2000;
    if (snapshot_full) {                                  /* the I/O chip: the pads' TH direction and the rest */
        const uint8_t *io = snapshot + sizeof snapshot - 16;
        for (int i = 1; i < 16; i++) mdrt_pad_write(mdrt_get_pads(m), 0xA10001u + 2u * (unsigned)i, io[i]);
    }
    record(m, MDRT_TRACE_VDP);                            /* (from the snapshot's picture: the trace's start) */
    record(m, MDRT_TRACE_PADS);
    native_hal_start(m, 0);
    int full = snapshot_full, chips = full && (p[0] & 1);
    const uint8_t *ym = p + 4, *psg = p + 4 + 512, *zs = p + 4 + 512 + 17;
    if (full && !chips) fprintf(stderr, "%s: no sound chip registers (a snapshot from a saved state): the FM sounds start blank\n", snap);
    if (chips) {
        uint32_t at = 0;
        for (int part = 0; part < 2; part++) {            /* every register but the key and DAC ones, A4 before A0 */
            static const uint8_t order[] = { 0xA4, 0xA5, 0xA6, 0xA0, 0xA1, 0xA2, 0xAC, 0xAD, 0xAE, 0xA8, 0xA9, 0xAA };
            for (int r = 0x21; r <= 0xB6; r++) {
                if (r == 0x28 || r == 0x2A || (part && r < 0x30) || (r >= 0xA0 && r < 0xB0)) continue;
                mdrt_ym_write(m, at, part * 2, (uint8_t)r);
                mdrt_ym_write(m, at + 600, part * 2 + 1, ym[part * 256 + r]);
                at += 1400;                               /* past the chip's busy time */
            }
            for (size_t i = 0; i < sizeof order; i++) {
                mdrt_ym_write(m, at, part * 2, order[i]);
                mdrt_ym_write(m, at + 600, part * 2 + 1, ym[part * 256 + order[i]]);
                at += 1400;
            }
        }
        for (int r = 0; r < 8; r++) {                     /* the PSG: each register, then the latch */
            uint16_t v = (uint16_t)(psg[2 * r] | psg[2 * r + 1] << 8);
            mdrt_psg_port(m, at, (uint8_t)(0x80 | r << 4 | (v & 15)));
            if (!(r & 1) && r != 6) mdrt_psg_port(m, at + 100, (uint8_t)(v >> 4 & 0x3F));
            at += 200;
        }
        uint16_t lv = (uint16_t)(psg[2 * psg[16]] | psg[2 * psg[16] + 1] << 8);
        mdrt_psg_port(m, at, (uint8_t)(0x80 | psg[16] << 4 | (lv & 15)));
        if (mdrt_wait_vblank(m)) native_quit();           /* that frame: the snapshot's picture */
        mdrt_vblank_end(m);
        native_hal_start(m, mdrt_frame_mclks(m));
        z80.now = mdrt_frame_mclks(m);
        z80_relay_frame();
    }
    if (full && (zs[7] & 1)) {                            /* the Z80 where it was (in every snapshot) */
        z80_relay_seed((uint16_t)(zs[0] | zs[1] << 8), (uint16_t)(zs[2] | zs[3] << 8), zs[4], zs[5]);
        z80.bus_taken = (zs[7] & 2) ? 1 : 0;
    }
}

/* ---- the session ------------------------------------------------------------------------------ */

/* the VDP's DMA reads (--art-check: each byte from the game's data counted, and those in no piece
 * of the art map) */
static int art_check, art_ranges;
static unsigned long art_bytes, art_lost;
static uint32_t art_first, art_range[8][2];             /* (the first stretches in no piece) */
static uint8_t read68k(void *user, uint32_t addr)
{
    (void)user;
    if (art_check && addr < 0xE00000u) {
        art_bytes++;
        if (!art_piece_at(addr)) {
            if (!art_lost++) art_first = addr;
            int k = 0;
            while (k < art_ranges && !(addr + 1 >= art_range[k][0] && addr <= art_range[k][1])) k++;
            if (k < art_ranges) {
                if (addr < art_range[k][0]) art_range[k][0] = addr;
                if (addr + 1 > art_range[k][1]) art_range[k][1] = addr + 1;
            } else if (art_ranges < 8) {
                art_range[art_ranges][0] = addr;
                art_range[art_ranges++][1] = addr + 1;
            }
        }
    }
    { uint8_t v; if (fight93_bus(addr, &v)) return v; }   /* (NHL 93's fight frames' tiles: fight93.c) */
    { uint8_t v; if (arenas_bus(addr, &v)) return v; }    /* (an old arena's shorter rink map: mods/arenas/arenas.c) */
    return m8(addr);
}

/* the ROM in the window: pulseman's menu asks whether a file will do, then hands it over */

static uint32_t crc32_of(const uint8_t *b, size_t n)
{
    uint32_t c = 0xFFFFFFFFu;
    while (n--) {
        c ^= *b++;
        for (int k = 0; k < 8; k++) c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1;
    }
    return ~c;
}

static const char *rom_check(const uint8_t *b, size_t n, void *user)
{
    static char why[64];
    (void)user;
    if (n != ROM_SIZE) { snprintf(why, sizeof why, "%u KB: NHL '94 is a 1 MB cartridge", (unsigned)(n >> 10)); return why; }
    return crc32_of(b, n) == NATIVE_ROM_CRC32 ? NULL : "not the 1 MB US/Europe NHL '94 cartridge";
}

static void rom_use(const uint8_t *b, size_t n, void *user) { (void)n; (void)user; rom_cart = b; rom_art = NULL; rom_limit = ROM_SIZE; }

/* (the window) rel, a file of out/, beside the program into buf, as settings.ini and overbar.ini are: not in the
 * working folder, which a shortcut, a terminal in another folder, a file dropped on the program or the Finder can
 * make another each start (the save RAM then came back a new cartridge's: the names, lines and records gone) */
static const char *beside_program(const char *rel, char *buf, size_t size)
{
    char *base = SDL_GetBasePath();
    if (!base) return rel;
    snprintf(buf, size, "%s%s", base, rel);
    SDL_free(base);
    return buf;
}

/* to missing, from's bytes when it is there (a save RAM kept in the working folder before: beside the program now) */
static void adopt_file(const char *from, const char *to)
{
    FILE *t = fopen(to, "rb"), *f;
    if (t) { fclose(t); return; }
    if (!strcmp(from, to) || !(f = fopen(from, "rb"))) return;
    uint8_t b[0x2000];
    size_t n = fread(b, 1, sizeof b, f);
    fclose(f);
    if (n && (t = fopen(to, "wb"))) {
        if (fwrite(b, 1, n, t) == n) fprintf(stderr, "save RAM: %s, from %s\n", to, from);
        fclose(t);
    }
}

/* the save RAM's file for the game about to start: the roster set's own (the window's sram_file), beside the
 * program unless --sram named one (sram_rel: the working folder's name for it, which earlier builds used) */
static const char *sram_base, *sram_rel;
/* season mode (src/rules.h RULE_SEASON) keeps a save of its own: 32 KB (the season ROM's SaveMirrorBytes) in NAME-season.srm, so
 * the cartridge's save stays the cartridge's 8 KB */
static int season_on(void)                                /* (the rules the next power on takes: rules[] only has them once it ran) */
{
    uint8_t nx[RULE_COUNT];
    rules_next_get(nx);
    return nx[RULE_SEASON] != 0;
}
static size_t sram_bytes(void) { return season_on() ? 0x10000 : 0x2000; }   /* (64 KB: a roster set of 32 teams' season, LEAGUE=32's SaveMirrorBytes; 26 teams use the first 32 KB) */
static const char *season_sram(const char *path)
{
    static char spath[1220];
    if (!season_on() || !path) return path;
    const char *dot = strrchr(path, '.'), *sl = strrchr(path, '/'), *bs = strrchr(path, '\\');
    if (bs > sl) sl = bs;
    int stem = dot && (!sl || dot > sl) ? (int)(dot - path) : (int)strlen(path);
    snprintf(spath, sizeof spath, "%.*s-season%s", stem, path, path + stem);
    return spath;
}
static char save_path[1220];
const char *native_save_path(void) { return save_path[0] ? save_path : NULL; }
static const char *keep_path(const char *p) { snprintf(save_path, sizeof save_path, "%s", p ? p : ""); return p; }
static const char *sram_for(void *user)
{
    static char path[1200];
    (void)user;
    snprintf(path, sizeof path, "%s", rosters_sram(sram_base));
    if (sram_rel) adopt_file(rosters_sram(sram_rel), path);
    return keep_path(season_sram(path));
}
static size_t sram_size_for(void *user) { (void)user; return sram_bytes(); }

/* headless: a console's save RAM from its file (none: blank) and back to it when the game wrote it */
static void sram_read(mdrt *m, const char *path)
{
    mdrt_get_sram(m)->size = sram_bytes();
    path = keep_path(season_sram(path));
    FILE *f = path ? fopen(path, "rb") : NULL;
    size_t n = mdrt_get_sram(m)->size;
    if (f) { if (fread(mdrt_get_sram(m)->bytes, 1, n, f) != n) fprintf(stderr, "%s: short\n", path); fclose(f); }
}
static void sram_write(mdrt *m, const char *path)
{
    path = season_sram(path);
    FILE *f = path && mdrt_get_sram(m)->dirty ? fopen(path, "wb") : NULL;
    if (f) { fwrite(mdrt_get_sram(m)->bytes, 1, mdrt_get_sram(m)->size, f); fclose(f); }
}
/* the window's Start on its Online page: the menu's rules and roster set (options_use has had them) */
static const void *window_settings(size_t *size, void *user) { (void)user; return native_net_settings(size); }

/* --extract-rom HACK DIR: a hack's roster set (one made on the 32-team template) written as a folder,
 * read from it as data (romsrc.c): 0, -1 */
static int extract_rosters(const char *path, const char *dir)
{
    FILE *f = fopen(path, "rb");
    static uint8_t buf[0x400001];
    char why[300], name[64];
    if (!f) { fprintf(stderr, "--extract-rom: cannot read %s\n", path); return -1; }
    size_t n = fread(buf, 1, sizeof buf, f);
    fclose(f);
    struct romsrc s;
    if (romsrc_hack(&s, buf, (uint32_t)n, rom_cart, why, sizeof why) < 0) { fprintf(stderr, "--extract-rom %s: %s\n", path, why); return -1; }
    const char *base = strrchr(path, '/'), *dot;
    base = base ? base + 1 : path;
    dot = strrchr(base, '.');
    snprintf(name, sizeof name, "%.*s", dot && dot > base ? (int)(dot - base) : (int)strlen(base), base);
    printf("%s: %d teams, %d for the cup, %d playoff draws\n", name, s.teams, s.playoff_teams, s.rows);
    if (rosters_extract(&s, dir, name) < 0) { fprintf(stderr, "--extract-rom %s: %s\n", path, rosters_error()); return -1; }
    printf("its roster set is in %s: its files are yours to change (README.md, \"Rosters\")\n", dir);
    return 0;
}

/* --rosters DIR: the folder (or package, NAME.zip), or one of rosters/ */
static const char *rosters_folder(const char *arg)
{
    static char dir[600];
    char probe[700];
    FILE *f;
    size_t n = strlen(arg);
    if (!strcmp(arg, "sega-cd") || !strcmp(arg, "@sega-cd")) return "@sega-cd";   /* (built in: rosters.c) */
    if (n > 4 && !strcmp(arg + n - 4, ".zip")) {          /* (a package: the file, or one of rosters/) */
        if ((f = fopen(arg, "rb"))) { fclose(f); return arg; }
        snprintf(dir, sizeof dir, "%s/%s", rosters_root(), arg);
        if ((f = fopen(dir, "rb"))) { fclose(f); return dir; }
        return arg;
    }
    snprintf(probe, sizeof probe, "%s/teams.csv", arg);
    if ((f = fopen(probe, "rb"))) { fclose(f); return arg; }
    snprintf(dir, sizeof dir, "%s/%s", rosters_root(), arg);
    snprintf(probe, sizeof probe, "%s/teams.csv", dir);
    if ((f = fopen(probe, "rb"))) { fclose(f); return dir; }
    return arg;
}

void native_quit(void) { longjmp(out, 1); }

/* the game loop, from the 68k at setvideo's wait at the end of a frame of DoGameFrame: the rest
 * of that frame, then the loop */
static void resume_game_loop(void)
{
    setvideo();
    demoread();
    if (g.sflags & HI(sfpz)) Pausemode();
    Gameloop();
}

/* the same from the moment of a vblank interrupt there (lockstep, after it takes the oracle's
 * state): the vblank first, whether or not setvideo would have waited for it */
void native_resume_game_loop(void)
{
    hal_wait_vblank();
    resume_game_loop();
}

/* where the snapshot's 68k was: the rest of what it was doing, before the game loop goes on */
static void resume(void)
{
    const uint8_t *p = snapshot + sizeof snapshot - 20;
    uint32_t pc = snapshot_full ? (uint32_t)(p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24) : 0;
    if (pc >= SYM_setvideo && pc < SYM_setvideo + 12) {   /* in setvideo's wait for dfok, at a game frame's end */
        native_set_sr(0x2300);                            /* the game plays unmasked, as setupice left it */
        view_rink_resume();                               /* (the wide view: the snapshot's rink is 32 columns) */
        run68k(resume_game_loop);
    } else if (pc) {
        fprintf(stderr, "%s: the 68k was at %06x, not a place the native game resumes from: it starts the game loop\n", snap, pc);
    }
}

static void trace_sink(void *user, const void *b, size_t n) { fwrite(b, 1, n, user); }

/* --record: start trace i (MDRT_TRACE_*) or, i < 0, end them all */
static void record(mdrt *m, int i)
{
    static const char *const names[3] = { "nhl94.vdptrace", "nhl94.padtrace", "nhl94.sndtrace" };
    if (!record_dir) return;
    if (i >= 0) {
        char path[1024];
        snprintf(path, sizeof path, "%s/%s", record_dir, names[i]);
        if ((traces[i] = fopen(path, "wb"))) mdrt_record(m, i, trace_sink, traces[i]);
        else fprintf(stderr, "cannot write %s\n", path);
        return;
    }
    for (i = 0; i < 3; i++)
        if (traces[i]) { mdrt_record(m, i, NULL, NULL); fclose(traces[i]); traces[i] = NULL; }
}

void native_game(mdrt *m, void *user)
{
    (void)user;
    native_m = m;
    native_tracking_reset();                              /* (the game may have run before: the window's reset) */
    run_known = 0;
    native_net_start(m);                                  /* (netplay: from power on, by the host's settings) */
    native_net_power_on(m);
    rules_power_on();                                     /* (this game's rules and roster set; a state loaded brings its own) */
    rosters_power_on();
    season_league_power_on();
    menuopts_power_on();                                  /* (the setup screen's options from the last run: the window's, never a session's) */
    if (setjmp(out)) { lockstep_report(); clock_report(); record(m, -1); return; }
    if (!load_state_path) record(m, MDRT_TRACE_SOUND);    /* (from the first frame: the chips' every write) */
    if (boot) { record(m, MDRT_TRACE_VDP); record(m, MDRT_TRACE_PADS); }
    if (states) native_states_init(m, rewind_states ? state_file : NULL, rewind_states);
    if (save_state_path) native_save_state_at(save_state_frame, save_state_path);
    if (load_state_path) {                                /* a native state: the game loop from its wait */
        native_hal_start(m, 0);
        if (native_load_state_file(load_state_path)) native_quit();
        for (int i = 0; i < 3; i++) record(m, i);         /* (from the state: the trace's start) */
        run68k(native_resume_game_loop);
    }
    if (boot) {                                           /* power on */
        native_power_on();
        native_hal_start(m, 0);
        run68k(Start);
    }
    load_snapshot(m);
    resume();
    run68k(Gameloop);
}

/* ---- golden runs and scripted input ---------------------------------------------------------- */

/* golden runs (--golden FILE): a line a frame with hashes of work RAM, the VDP state and Z80 RAM
 * at the game's wait, the picture and the frame's sound, so two builds can be compared bit for
 * bit (make golden, make golden-check). The HV counter comes from a stand-in fixed here (the
 * beam pulseman reported until 2026-10-16), so changes to the runtime's HV model do not show. */
static FILE *golden;
static uint64_t golden_ram, golden_vdp, golden_z80, golden_pic;
static uint32_t golden_beam;

static uint64_t fnv(uint64_t h, const void *p, size_t n)
{
    const uint8_t *b = p;
    for (size_t i = 0; i < n; i++) h = (h ^ b[i]) * 0x100000001B3ull;
    return h;
}
#define FNV0 0xCBF29CE484222325ull

static uint16_t golden_hv(void *user)
{
    mdrt *m = user;
    uint32_t width = mdrt_vdp_width(mdrt_get_vdp(m)) == 320 ? 420 : 342, lines = mdrt_frame_mclks(m) / 3420;
    golden_beam += 97;
    uint32_t line = (224 + golden_beam / width) % lines, h = golden_beam % width;
    return (uint16_t)((line & 0xFF) << 8 | (h >> 1));
}

static void golden_wait(void)
{
    mdrt_vdp_state s;
    mdrt_vdp_get_state(mdrt_get_vdp(native_m), &s);
    static uint8_t ram[RAM_SIZE];
    ram_pack(ram);                                        /* (RAM as the 68000 has it) */
    golden_ram = fnv(FNV0, ram, 0x10000);
    golden_vdp = fnv(fnv(fnv(fnv(FNV0, s.reg, 24), s.vram, 0x10000), s.cram, sizeof s.cram), s.vsram, sizeof s.vsram);
    golden_z80 = fnv(FNV0, z80_ram, 0x2000);
    golden_beam = 0;                                      /* (the beam starts again at the handshake) */
}

static void golden_present(void *user, const uint16_t *px, int w, int h, int pitch)
{
    (void)user;
    golden_pic = FNV0;
    for (int y = 0; y < h; y++) golden_pic = fnv(golden_pic, px + y * pitch, (size_t)w * 2);
}

/* --input FILE (--input2 to --input4 for pads 2-4): a pad's buttons from a script
 * ("FRAME:BUTTON+BUTTON,..." as tools/oracle/run.py takes, # lines are comments; XGOALIE, XGOALIEMODE, XLINEA .. XLINEC are the
 * extra buttons), held from that
 * frame (the handshakes so far) on. In pad 1's, SAVE, LOAD and REWIND are the window's save and load
 * (its menu) and F4, by the handshakes of this process (SAVE and LOAD once, at the handshake they are given),
 * and RESET (once) the host's reset: in a session the host's buttons say it (MDRT_NET_RESET_BIT, every
 * machine powered on again at the frame they are for), alone the console powers on again in place at
 * that frame's wait as netplay's does (native_script_reset). Scripts go by the console's frames, which go
 * on through such a reset, and so do --frames and the --hashes lines (the game's frames, those before
 * the reset carried); the game's own count starts again */
#define REQ(r) ((uint32_t)(r) << 16)
typedef struct { long frame; uint32_t buttons; } script_entry;
static struct { script_entry *e; size_t len; } scripts[MDRT_PADS];
static int script_requests;             /* pad 1's script has SAVE, LOAD or REWIND */

static int read_script(const char *path, int pad)
{
    FILE *f = fopen(path, "r");
    if (!f) { fprintf(stderr, "cannot open %s\n", path); return 0; }
    static const struct { const char *name; uint32_t bit; } names[] = {
        { "UP", MDRT_PAD_UP }, { "DOWN", MDRT_PAD_DOWN }, { "LEFT", MDRT_PAD_LEFT }, { "RIGHT", MDRT_PAD_RIGHT },
        { "A", MDRT_PAD_A }, { "B", MDRT_PAD_B }, { "C", MDRT_PAD_C }, { "START", MDRT_PAD_START },
        { "X", MDRT_PAD_X }, { "Y", MDRT_PAD_Y }, { "Z", MDRT_PAD_Z }, { "MODE", MDRT_PAD_MODE },
        { "SAVE", REQ(MDRT_REQUEST_SAVE) }, { "LOAD", REQ(MDRT_REQUEST_LOAD) }, { "REWIND", REQ(MDRT_REQUEST_REWIND) },
        { "RESET", MDRT_NET_RESET_BIT },
        /* the extra buttons (mods/extrabuttons/padx.c, src/hal.h pad_extra): bit 12 and the extra's number in bits 8-11 */
        { "XGOALIE", 0x1000u | PADX_GOALIE << 8 }, { "XGOALIEMODE", 0x1000u | PADX_GOALIE_MODE << 8 },
        { "XLINEA", 0x1000u | PADX_LINE_A << 8 }, { "XLINEB", 0x1000u | PADX_LINE_B << 8 }, { "XLINEC", 0x1000u | PADX_LINE_C << 8 },
    };
    char line[65536];
    size_t cap = 0;
    script_entry *script = NULL;
    size_t script_len = 0;
    while (fgets(line, sizeof line, f)) {
        if (line[0] == '#') continue;
        for (char *item = strtok(line, ",\r\n"); item; item = strtok(NULL, ",\r\n")) {
            char *colon = strchr(item, ':');
            if (!colon) continue;
            if (script_len == cap) script = realloc(script, (cap = cap ? 2 * cap : 256) * sizeof *script);
            script[script_len].frame = atol(item);
            uint32_t b = 0;
            for (char *name = colon + 1; *name; ) {
                size_t n = strcspn(name, "+");
                size_t i = 0;
                while (i < sizeof names / sizeof *names && (strlen(names[i].name) != n || strncmp(names[i].name, name, n))) i++;
                if (i == sizeof names / sizeof *names) { fprintf(stderr, "%s: no button %.*s\n", path, (int)n, name); fclose(f); return 0; }
                b |= names[i].bit;
                name += n + (name[n] == '+');
            }
            script[script_len++].buttons = b;
            if (pad && (b >> 16 || b & MDRT_NET_RESET_BIT)) { fprintf(stderr, "%s: SAVE, LOAD, REWIND and RESET are pad 1's\n", path); fclose(f); return 0; }
            if (b >> 16) script_requests = 1;
        }
    }
    fclose(f);
    scripts[pad].e = script;
    scripts[pad].len = script_len;
    return 1;
}

/* a script's entry at a frame (the handshakes so far: in a state), its length when none */
static size_t script_at(int pad, long frame)
{
    size_t now = scripts[pad].len;
    for (size_t i = 0; i < scripts[pad].len; i++)
        if (scripts[pad].e[i].frame <= frame) now = i;
    return now;
}
/* a pad's buttons at a frame: RESET only at its own entry's frame (once), not held as buttons are */
static uint16_t script_buttons(int pad, long frame)
{
    size_t i = script_at(pad, frame);
    if (i == scripts[pad].len) return 0;
    uint16_t b = (uint16_t)scripts[pad].e[i].buttons;
    return scripts[pad].e[i].frame == frame ? b : (uint16_t)(b & ~MDRT_NET_RESET_BIT);
}
static long script_reset = -1;          /* alone: the frame a script's RESET was given for (the console powers on again at its wait) */

/* a shot's state (NHL94_SHOTS_STATE): the colours as a fade has them: 0 steady, 1 part way to or from black, 2 black */
static int shot_fade(const mdrt_vdp *v)
{
    int lit = 0;
    for (int i = 0; i < 64; i++) lit |= v->s.cram[i] & 0xEEE;
    if (!lit) return 2;
    return (int16_t)g.palcount >= 0 && memcmp(v->s.cram, g.palfadenew, sizeof v->s.cram) != 0;
}

/* HOLDTEST=goal:FRAME,pen:FRAME,ps:FRAME,fight:FRAME,score:FRAME[,cup],bench:FRAME (a headless run; HOLDFIGHTAT=X,Y puts the fight there): at that vblank in a game in play the puck is put into a net (",away": the other), a penalty queued on
 * a home skater (HOLDPUCKAT=X,Y: the puck put there then; HOLDPENAT=X,Y: that skater; HOLDSIDEAT=SC,X,Y: object SC held there while the side-on rink shows), a home and a visiting skater put together for a fight (checkfight; with --rule fighting=2 it always starts),
 * or a home skater checked over the left bench boards (SPAbenchcheckl / r, as FallDown leaves him: an extension's rule),
 * and every change of the stoppage wait is logged with its frame: tests the announcer and the face off wait
 * (an extension's) at the game's own call sites. */
static int holdtest_goal = -1, holdtest_pen = -1, holdtest_fight = -1, holdtest_ps = -1, holdtest_last = -1, holdtest_score = -1, holdtest_bench = -1;
static long holdtest_bench_fired = -1;   /* (bench:FRAME: a home skater checked over the bench boards then, as FallDown leaves him) */
static long holdtest_fired = -1;                          /* (the console frame the goal was forced at) */
static long holdtest_pen_fired = -1, holdtest_ps_fired = -1, holdtest_fight_fired = -1, holdtest_score_fired = -1;   /* (the penalty's, the penalty shot's, the fight's: a
                                                         * rollback to before one forces it again, as the goal; before, each fired once a
                                                         * process, and a session whose rollback went back over it lost it: pencall's desync) */
static void holdtest_frame(void)
{
    int now = (int)g.Vcount;
    int hw = hold_wait();
    if (hw != holdtest_last) { fprintf(stderr, "holdtest: frame %d (console %ld) wait %d (score %d-%d, clock %d)\n", now, (long)mdrt_frame_count(native_m), hw, team_struct(0)->tmscore, team_struct(1)->tmscore, g.gameclock); holdtest_last = hw; }
    { static int calls; if (++calls % 500 == 0) fprintf(stderr, "holdtest: call %d frame %d demo %d gmode %x clock %d\n", calls, now, g.demoflag, g.gmode, g.gameclock); }
    if (getenv("HOLDSIDEAT") && frame_sideview()) {     /* (HOLDSIDEAT=SC,X,Y[;SC,X,Y ...]: object SC held there while the side-on rink of the penalty screen or the pause shows, so a test can stand a man in a 16:9 side of it) */
        int sc, px, py;
        for (const char *t = getenv("HOLDSIDEAT"); t && sscanf(t, "%d,%d,%d", &sc, &px, &py) == 3; t = strchr(t, ';') ? strchr(t, ';') + 1 : NULL) {
            if (sc < 0 || sc >= 12) continue;
            struct SortObj *q = sortobj(sc);
            q->Xpos = q->OldXpos = (int16_t)px; q->Ypos = q->OldYpos = (int16_t)py; q->Xvel = q->Yvel = 0;
        }
    }
    if (getenv("HOLDALLY")) {                          /* (HOLDALLY=FRAME,Y: the 12 men put at Ypos Y (4 apart) for 40 console frames from FRAME, so a test can pause with
                                                         * all of them deep in one end: none on the pause's side-on rink) */
        long c = (long)mdrt_frame_count(native_m), f0;
        int yy;
        if (sscanf(getenv("HOLDALLY"), "%ld,%d", &f0, &yy) == 2 && c >= f0 && c < f0 + 40)
            for (int i = 0; i < 12; i++) { struct SortObj *q = sortobj(i); q->Ypos = q->OldYpos = (int16_t)(yy + i * 4); q->Xvel = q->Yvel = 0; }
    }
    static int hl_done;
    if (strstr(getenv("HOLDTEST"), "hl") && !hl_done && (int16_t)g.gsp == 1 && g.gameclock < 10) {   /* (",hl": near the end of the second
                                                         * period every other game of the round is made a tied one in its third, so at
                                                         * the second intermission SetScore gives each a highlight (a close game going on),
                                                         * and the intermission shows them) */
        int16_t n = (int16_t)GetShifter(NULL);
        for (; n >= 0; n--)
            if ((uint16_t)n != g.gamenum && !(g.matchups[n].gsflags & MU_SERIES_OVER)) { g.matchups[n].gsper = 3; g.matchups[n].gss1 = g.matchups[n].gss2 = 2; hl_done = 1; }
    }
    if (!g.demoflag) return;
    long console = (long)mdrt_frame_count(native_m);
    if (console < holdtest_fired) holdtest_fired = -1; /* (a rollback went back before it: its frames again force it the same) */
    if (console < holdtest_pen_fired) holdtest_pen_fired = -1;
    if (console < holdtest_ps_fired) holdtest_ps_fired = -1;
    if (console < holdtest_fight_fired) holdtest_fight_fired = -1;
    if (console < holdtest_score_fired) holdtest_score_fired = -1;
    if (holdtest_score >= 0 && holdtest_score_fired < 0 && now >= holdtest_score && now < holdtest_score + 1000 && !(g.gmode & (1 << gmclock))) {   /* (score:FRAME: the home team a goal up on the scoreboard, no play: the game ends on its clock) */
        holdtest_score_fired = console;
        team_struct(0)->tmscore++;
        fprintf(stderr, "holdtest: frame %d home score now %d\n", now, team_struct(0)->tmscore);
    }
    if (console < holdtest_bench_fired) holdtest_bench_fired = -1;
    if (holdtest_bench >= 0 && holdtest_bench_fired < 0 && now >= holdtest_bench && g.gmode == 0) {
        struct SortObj *q = sortobj_at(team_struct(0)->tmsort) + 2;
        holdtest_bench_fired = console;
        fprintf(stderr, "holdtest: frame %d (console %ld) bench fall forced (skater %d)\n", now, console, q->SCnum);
        q->Xpos = q->OldXpos = -0x88; q->Ypos = q->OldYpos = 0; q->Xvel = q->Yvel = 0; q->facedir = 2;
        q->pflags3 |= 1 << pf3fall; q->pflags |= (1 << pfdoff) | (1 << pfalock);
        SetSPA(q, (q->attribute & HI(3)) ? SPAbenchcheckr : SPAbenchcheckl);
        int px, py;                                       /* (HOLDPUCKAT=X,Y: the puck there, loose and still: the camera goes with it) */
        if (getenv("HOLDPUCKAT") && sscanf(getenv("HOLDPUCKAT"), "%d,%d", &px, &py) == 2) {
            struct SortObj *pk = sortobj(puckscnum);
            pk->Xpos = pk->OldXpos = (int16_t)px; pk->Ypos = pk->OldYpos = (int16_t)py; pk->Xvel = pk->Yvel = pk->Zvel = 0; pk->Zpos = pk->OldZpos = 0;
        }
    }
    if (holdtest_score >= 0 && strstr(getenv("HOLDTEST"), "cup") && (int16_t)g.gsp == 2 && !(g.gmode & (1 << gmclock))) { g.gamelevel = 3; g.bosgames = 7; }   /* (",cup": in the third period the game is made the cup final's one game, so its horn wins the cup; the intermissions before stay the exhibition's) */
    if (holdtest_goal >= 0 && holdtest_fired < 0 && now >= holdtest_goal && !(g.gmode & (1 << gmclock))) {
        struct SortObj *o = sortobj(puckscnum);
        holdtest_fired = console;
        fprintf(stderr, "holdtest: frame %d goal forced (puck at %d,%d)\n", now, o->Xpos, o->Ypos);
        int dir = strstr(getenv("HOLDTEST"), "away") ? -1 : 1;
        if (strstr(getenv("HOLDTEST"), "hat")) for (int i = 0; i < 26; i++) team_struct(0)->tmgoals[i] = 2;   /* (",hat": every home skater on 2 goals, so the goal is a hat trick) */
        o->Xpos = 0; o->OldXpos = 0; o->Ypos = (int16_t)(dir * 0x108); o->OldYpos = (int16_t)(dir * 0x100); o->Zpos = 2; o->OldZpos = 2; o->Yvel = (int16_t)(dir * 0x300); o->Xvel = 0; o->Zvel = 0;
    }
    {   /* (end:FRAME: from that game frame, in play, the third period with 2 seconds left and the home team a goal up if tied: the game
         * ends soon after (the three stars, the end of game screens) without playing it out; HOLDTEST=end:1000) */
        static long end_fired = -1;
        const char *q = strstr(getenv("HOLDTEST"), "end:");
        if (console < end_fired) end_fired = -1;
        if (q && end_fired < 0 && now >= atoi(q + 4) && g.gmode == 0) {
            end_fired = console;
            g.gsp = 2;
            if (g.gameclock > 2) g.gameclock = 2;
            if (team_struct(0)->tmscore == team_struct(1)->tmscore) team_struct(0)->tmscore++;   /* (no overtime: the home team a goal up) */
            fprintf(stderr, "holdtest: frame %d the third period's last 2 seconds\n", now);
        }
    }
    const char *ht = getenv("HOLDTEST");
    int fight_ps = ht && strstr(ht, "fightps") != NULL;   /* (",fightps": the forced fight instead in a penalty shot's attempt, the
                                                         * defenders' skater against the shooter, once BA_PS_flags bit 2 is set) */
    int fight_inj = ht && strstr(ht, "fightinj") != NULL; /* (",fightinj": the home skater is first checked down injured
                                                         * (setInjuryType, as FallDown does), then the fight is tried with that skater) */
    if (holdtest_fight >= 0 && holdtest_fight_fired < 0 && now >= holdtest_fight
        && (fight_ps ? (g.BA_PS_flags & HI(2)) != 0 : g.gmode == 0)) {      /* (fight:FRAME: a home and a visiting skater collide hard (with --rule fighting=2, NHL 92's roll, always a fight)) */
        struct SortObj *a = sortobj_at(team_struct(0)->tmsort) + 2, *b = sortobj_at(team_struct(1)->tmsort) + 2;
        if (fight_ps) b = sortobj(g.BA_Sktr_SCnum);
        holdtest_fight_fired = console;
        if (getenv("HOLDFIGHTAT")) { int fx, fy; if (sscanf(getenv("HOLDFIGHTAT"), "%d,%d", &fx, &fy) == 2) { a->Xpos = (int16_t)fx; a->Ypos = (int16_t)fy; } }   /* (HOLDFIGHTAT=X,Y: the fight there) */
        if (fight_ps) { a->Xpos = (int16_t)(b->Xpos - 12); a->Ypos = b->Ypos; }
        else { b->Xpos = (int16_t)(a->Xpos + 12); b->Ypos = a->Ypos; }
        if (fight_inj) {
            SetSPA(a, SPAinjuryfall);
            setInjuryType(a, b, 0);
            fprintf(stderr, "holdtest: frame %d skater %d injured\n", now, a->SCnum);
        }
        a->impact = b->impact = 0x7FFF;
        fprintf(stderr, "holdtest: frame %d fight forced (%d against %d)\n", now, a->SCnum, b->SCnum);
        checkfight(a, b);
        fprintf(stderr, "holdtest: frame %d fight %s\n", now, (sortobj(puckscnum)->pflags2 & (1 << pf2fight)) ? "started" : "not started");
    }
    if (holdtest_ps >= 0 && holdtest_ps_fired < 0 && now >= holdtest_ps && g.gmode == 0) {   /* (ps:FRAME: a visitor on a breakaway hooked by a home skater: a penalty shot, PenShotChk) */
        struct SortObj *a = sortobj_at(team_struct(0)->tmsort) + 2, *b = sortobj_at(team_struct(1)->tmsort) + 2;
        holdtest_ps_fired = console;
        b->pflags3 |= 1 << pf3break;
        if (!g.OptPen) g.OptPen = 1;                     /* (penalties on: a penalty shot needs them, getBAplayerInfo) */
        uint16_t pen = PenShotChk((uint16_t)(getenv("HOLDPEN") ? atoi(getenv("HOLDPEN")) : 0x1E), b, a);
        fprintf(stderr, "holdtest: frame %d penalty shot forced (penalty %d)\n", now, pen);
        AddPenalty(pen, a);
    }
    if (holdtest_pen >= 0 && holdtest_pen_fired < 0 && now >= holdtest_pen && g.gmode == 0) {
        holdtest_pen_fired = console;
        fprintf(stderr, "holdtest: frame %d penalty forced\n", now);
        if (getenv("HOLDPUCKAT")) {                      /* (HOLDPUCKAT=X,Y: the puck there, loose and still, as the penalty is queued) */
            int px, py;
            if (sscanf(getenv("HOLDPUCKAT"), "%d,%d", &px, &py) == 2) {
                struct SortObj *o = sortobj(puckscnum);
                o->Xpos = o->OldXpos = (int16_t)px; o->Ypos = o->OldYpos = (int16_t)py; o->Xvel = o->Yvel = o->Zvel = 0; o->Zpos = o->OldZpos = 0;
            }
        }
        if (getenv("HOLDPENAT")) {                       /* (HOLDPENAT=X,Y: the penalised skater put there as the penalty is queued, so a test can choose where the men are when the penalty screen comes up) */
            int px, py;
            struct SortObj *q = sortobj_at(team_struct(0)->tmsort) + 2;
            if (sscanf(getenv("HOLDPENAT"), "%d,%d", &px, &py) == 2) { q->Xpos = q->OldXpos = (int16_t)px; q->Ypos = q->OldYpos = (int16_t)py; q->Xvel = q->Yvel = 0; }
        }
        AddPenalty2((uint16_t)(getenv("HOLDPEN") ? atoi(getenv("HOLDPEN")) : 4), sortobj_at(team_struct(0)->tmsort) + 2);
    }
}

/* NHL94_TEST_REPLAYCAM="PASS:DX,DY ..." or "PASS=X,Y ..." (a headless run): the mouse's right drag in the instant replay without a window: at
 * that pass of the replay (its pad reads, counted from its start) the pointer is dragged DX, DY picture pixels (the ice moves
 * with it), through replaymouse.c and replaycam.c as the window's gestures go; each one logs the camera (replaycam_state) */
static const char *testcam_spec;
static void testcam_pass(unsigned entries)
{
    static unsigned seen, first;
    if (entries != seen) { seen = entries; first = native_replay_passes; testcam_spec = getenv("NHL94_TEST_REPLAYCAM"); }
    unsigned pass = native_replay_passes - first;
    char line[200];
    while (testcam_spec && *testcam_spec) {
        char *end;
        unsigned at = (unsigned)strtoul(testcam_spec, &end, 10);
        int dx, dy, n = 0;
        if ((*end != ':' && *end != '=') || pass < at) break;
        if (sscanf(end + 1, "%d,%d%n", &dx, &dy, &n) != 2) { testcam_spec = NULL; break; }
        if (*end == '=') { dx = (int16_t)g.Hpos - dx; dy = dy - (int16_t)g.Vpos; }   /* (PASS=X,Y: the drag that puts the view's middle at rink X, Y) */
        testcam_spec = end + 1 + n;
        while (*testcam_spec == ' ') testcam_spec++;
        rm_down(RM_RIGHT, 0, 0, 0, 0, 1);
        rm_motion(dx, dy, 0, 0, 1);
        rm_up(RM_RIGHT, dx, dy, 0);
        replaycam_pass(entries);
        replaycam_state(line, sizeof line);
        fprintf(stderr, "TEST replaycam pass %u frame %ld drag %d,%d: %s\n", pass, (long)mdrt_frame_count(native_m), dx, dy, line);
        return;
    }
    replaycam_pass(entries);
}

/* (test aid: NHL94_TEST_POKE=FRAME:ADDR:BYTE[,..] writes a work RAM byte, as a debugger would; netplay's pads too: native/net.c) */
void native_test_poke(long frame)
{
    {
        const char *d = getenv("NHL94_TEST_POKE");
        for (; d && *d; d = strchr(d, ',') ? strchr(d, ',') + 1 : NULL) {
            long at = atol(d);
            const char *c = strchr(d, ':');
            if (!c || at != frame) continue;
            char *e;
            uint32_t ad = (uint32_t)strtoul(c + 1, &e, 16);
            if (*e == ':') w8(ram_at(0xFF0000u | (ad & 0xFFFF)), 0, (uint8_t)strtoul(e + 1, NULL, 16));
        }
    }
}
static void script_source(void *user, uint16_t b[MDRT_PADS])
{
    long frame = (long)mdrt_frame_count(user);
    native_test_poke(frame);
    {   /* (test aid: NHL94_TEST_CROWD=LEVEL[:FRAME] keeps the crowd that loud (from that frame): 300 and up, its camera flashes) */
        const char *d = getenv("NHL94_TEST_CROWD");
        if (d && (!strchr(d, ':') || frame >= atol(strchr(d, ':') + 1))) g.Crowdlevel = (uint16_t)atoi(d);
    }
    {   /* (test aid: NHL94_TEST_RAMDUMP=FRAME:FILE[,FRAME:FILE..] writes work RAM, $FF0000-$FFFFFF as the 68000 reads it) */
        const char *d = getenv("NHL94_TEST_RAMDUMP");
        for (; d && *d; d = strchr(d, ',') ? strchr(d, ',') + 1 : NULL) {
            char path[512]; long at = atol(d);
            const char *c = strchr(d, ':'), *e = strchr(d, ',');
            if (!c || at != frame) continue;
            snprintf(path, sizeof path, "%.*s", (int)(e ? e - c - 1 : (long)strlen(c + 1)), c + 1);
            FILE *f = fopen(path, "wb");
            if (f) { for (uint32_t a = 0; a < 0x10000; a++) fputc(r8(ram_at(0xFF0000u + a), 0), f); fclose(f); }
        }
    }
    for (int pad = 0; pad < MDRT_PADS; pad++) b[pad] = script_buttons(pad, frame);
    if (b[0] & MDRT_NET_RESET_BIT) script_reset = frame + 1;
    b[0] &= (uint16_t)~MDRT_NET_RESET_BIT;               /* (no pad's button) */
    ext_pads(b, MDRT_PADS);                              /* (an extension's: native/ext.h) */
}

/* the console powered on again in place (mdrt_power_on done: the host's reset, MDRT_NET_RESET, or a
 * script's RESET alone): the game from its power on as native_game starts it, by the same rules and
 * roster set, at the wait of the frame the reset was given for, everything after it as on a new console */
void native_power_on_again(void);
/* --rosters-line (headless): the setup menu's Rosters line, its value the roster set in play; a change powers the console on
 * again in place with the next (or the one before), straight to the setup screen, as the window's does with a new console */
static int rosters_line, rosters_line_at;
static const char *headless_rosters_word(void)
{
    static const char *const word[1 + ROSTERS_BUILTINS] = { "92-93 Cart", "92-93 Sega CD", "93-94 Opening", "93-94 Deadline" };
    return word[rosters_line_at];
}
static void headless_rosters_change(int d2)
{
    char dir[600];
    rosters_line_at = (rosters_line_at + d2 + 1 + ROSTERS_BUILTINS) % (1 + ROSTERS_BUILTINS);
    rosters_next(rosters_list_dir(rosters_line_at, dir, sizeof dir));
    fprintf(stderr, "rosters line: %s (frame %ld)\n", headless_rosters_word(), (long)mdrt_frame_count(native_m));
    menuopts_setup_fast(1);
    mdrt_power_on(native_m);                              /* (a console powered on afresh, its VDP too, as the window's restart_console makes one) */
    restart_at(native_power_on_again);
}

int native_rosters_play(int i)
{
    char dir[600];
    if (frontend_rosters_play(i) == 0) return 0;          /* (the window's: its main thread powers the console on again) */
    if (native_net_on() || i < 0) return -1;
    rosters_next(i == 0 ? NULL : rosters_list_dir(i, dir, sizeof dir));
    fprintf(stderr, "rosters: %s (frame %ld)\n", i ? dir : "the cartridge's", (long)mdrt_frame_count(native_m));
    menuopts_setup_fast(1);
    mdrt_power_on(native_m);
    restart_at(native_power_on_again);
    return 0;
}

void native_power_on_again(void)
{
    rules_power_on();
    rosters_power_on();
    season_league_power_on();
    native_power_on();
    native_hal_start(native_m, 0);
    Start();
}
void native_script_reset(void)
{
    static long done = -1;
    long f = (long)mdrt_frame_count(native_m);
    if (load_at_path && f == load_at_frame) {             /* --load-at: as a session loads the host's (netplay's turn comes next) */
        const char *path = load_at_path;
        load_at_path = NULL;
        if (native_load_state_file(path)) native_quit();
        mdrt_set_frame_count(native_m, (uint64_t)f);
        restart_at(native_resume_game_loop);
    }
    if (script_reset < 0 || f != script_reset || f == done) return;
    done = f;
    mdrt_power_on(native_m);
    restart_at(native_power_on_again);
}
/* the requests by this process's handshakes, not the game's frames (a state loaded puts those
 * back) */
static unsigned script_request(void *user)
{
    (void)user;
    long h = native_handshakes();
    size_t now = script_at(0, h);
    if (now == scripts[0].len) return 0;
    unsigned r = (unsigned)(scripts[0].e[now].buttons >> 16);
    if (scripts[0].e[now].frame != h) r &= MDRT_REQUEST_REWIND;   /* (SAVE and LOAD once) */
    return r;
}

/* netplay's local player, headless: this pad's script, at the frame the session asks in. RESET is asked for once: a
 * rollback asks again for the frames it plays again, and their buttons are the session's own by then (the reset among
 * them); asked again, the console would hold it for the next frame it takes (Overbar ob_console_local) and reset twice */
static uint16_t script_pad(int pad, int k)
{
    (void)k;
    static long reset_asked = -1;
    long f = (long)mdrt_frame_count(native_m);           /* (the console's frames: on through a reset) */
    uint16_t b = script_buttons(pad, f);
    if (b & MDRT_NET_RESET_BIT) {
        if (f <= reset_asked) b &= (uint16_t)~MDRT_NET_RESET_BIT;
        else reset_asked = f;
    }
    return b;
}

/* --segacd-screens: each frame, the picture with the disc's opening screens in it (segacd_present) */
static int segacd_screens;
static int pc_photos;                                     /* --pc-photos: the players' photos in colour (cardcolor.c) */
static uint32_t screen_px[320 * 224];
static int screen_frame;                                  /* (screen_px is this frame's) */
static void segacd_frame(void)
{
    static uint16_t px[320 * 240];
    mdrt_vdp *v = mdrt_get_vdp(native_m);
    screen_frame = 0;
    int w = mdrt_vdp_width(v), h = mdrt_vdp_height(v);
    if (w > 320 || h > 224) return;
    mdrt_vdp_render(v, px, 320);
    for (int i = 0; i < 320 * 224; i++) screen_px[i] = 0xFF000000u | mdrt_vdp_rgb(px[i], 1);
    screen_frame = segacd_present(screen_px, w, h);
}

/* pictures to files (--widescreen: with the sides, wide.c) */
static int shots_wide;
static int crop43;                                        /* --crop43: a wide rink cropped to 4:3 as a session's 4:3 machine shows it */
static int shots_crop(int w) { return !screen_frame && (crop43 || native_net_on()) && (wide_rink_frame(w) || wide_hor_frame(w)); }
/* --live-shots: the picture as the console drew it, line by line, and the VDP as it stood then (what the window's present gets),
 * not the VDP's end state drawn again: the host's overlays (layers.c, an extension's) see the raster effects the window does */
static int live_shots, live_have, live_w, live_h;
static uint16_t live_px[320 * 240];
static mdrt_vdp live_vdp;
static void live_present(void *user, const uint16_t *px, int w, int h, int pitch)
{
    (void)user;
    if (golden) golden_present(user, px, w, h, pitch);
    if (w > 320 || h > 240) { live_have = 0; return; }
    for (int y = 0; y < h; y++) memcpy(live_px + y * 320, px + (long)y * pitch, (size_t)w * 2);
    live_vdp = *mdrt_get_vdp(native_m);
    live_w = w; live_h = h; live_have = 1;
}
static void ppm_out(const char *path, const uint32_t *src, int pitch, int w, int h)
{
    FILE *f = fopen(path, "wb");
    if (!f) return;
    fprintf(f, "P6\n%d %d\n255\n", w, h);
    for (int i = 0; i < h; i++)
        for (int x = 0; x < w; x++) {
            uint32_t c = src[i * pitch + x];
            uint8_t rgb[3] = { (uint8_t)(c >> 16), (uint8_t)(c >> 8), (uint8_t)c };
            fwrite(rgb, 1, 3, f);
        }
    fclose(f);
}
static void write_ppm(const char *path)
{
    static uint16_t px[320 * 240];
    static uint32_t pic[320 * 240], wide[WIDE_MAX_W * 240];
    static uint32_t kept[WIDE_MAX_W * 240];              /* (the last picture written: shown again while one is held, hal_hold_picture) */
    static int kept_w, kept_h;
    if (native_picture_hold && kept_w && path) { ppm_out(path, kept, WIDE_MAX_W, kept_w, kept_h); return; }
    mdrt_vdp *v = mdrt_get_vdp(native_m);
    int w = mdrt_vdp_width(v), h = mdrt_vdp_height(v);
    if (live_shots && live_have) { v = &live_vdp; w = live_w; h = live_h; memcpy(px, live_px, sizeof px); }
    else if (getenv("NHL94_SHOT_SPRITELESS")) {           /* (a test's: the planes alone, every sprite off the top, tools/logocolortest.py) */
        static mdrt_vdp hv;
        hv = *v;
        unsigned sat = (unsigned)(mdrt_vdp_reg(&hv, 5) & (mdrt_vdp_width(&hv) == 320 ? 0x7E : 0x7F)) << 9;
        for (unsigned e = 0; e < 80; e++) {
            hv.s.vram[(sat + e * 8) & 0xFFFF] = hv.s.vram[(sat + e * 8 + 1) & 0xFFFF] = 0;
            hv.sat[e * 8] = hv.sat[e * 8 + 1] = 0;
        }
        mdrt_vdp_render(&hv, px, 320);
    }
    else mdrt_vdp_render(v, px, 320);
    if (screen_frame) { w = 320; h = 224; }
    const uint16_t *cpx = px;
    int cpitch = 320;
    int square = !screen_frame && square_frame(v);       /* (square pixels: the rink's screens 240 tall, square.h) */
    int pitch = 320;
    const uint32_t *src = pic;
    if (square) {
        const mdrt_vdp *sv;
        w = square_compose(v, shots_wide, pic, wide, WIDE_MAX_W, &sv);
        v = (mdrt_vdp *)sv; h = 240; src = wide; pitch = WIDE_MAX_W;
        ext_shot(v, pic, mdrt_vdp_width(v), mdrt_vdp_height(v), path, 0);   /* (an extension's tests of the picture: native/ext.h) */
        layerorder_report(path);
    } else {
        if (shots_wide && !screen_frame) v = (mdrt_vdp *)compose_windows(v, &cpx, &cpitch, w, h);   /* (16:9: the overlay windows keep their 4:3 gaps, wide.c) */
        if (screen_frame) {
            ext_compose(EXT_COMPOSE_BEGIN, NULL, NULL, 0, pic, w, h, 320);   /* (an extension's: a screen of the host's) */
            for (int i = 0; i < h; i++)
                for (int x = 0; x < w; x++) pic[i * 320 + x] = screen_px[i * 320 + x];
        } else compose_layers(v, cpx, cpitch, pic, w, h);      /* (every layer of ours, as the window has them: compose.c) */
        ext_shot(v, pic, w, h, path, screen_frame);            /* (an extension's tests of the picture: native/ext.h) */
        if (!screen_frame) layerorder_report(path);           /* (a test's: the layers kept to their depths, NHL94_TEST_LAYERS: layerorder.h) */
        if (shots_wide) { w = wide_frame(v, pic, w, h, 320, wide, WIDE_MAX_W, screen_frame); src = wide; pitch = WIDE_MAX_W; }
        else if (shots_crop(w)) { w = wide_crop(v, pic, h, 320, wide, WIDE_MAX_W); src = wide; pitch = WIDE_MAX_W; }
    }
    if (src == pic) {                                    /* (an extension's screens over the whole picture: native/ext.h) */
        for (int y = 0; y < h; y++) memcpy(wide + (long)y * WIDE_MAX_W, pic + (long)y * 320, (size_t)w * 4);
        src = wide; pitch = WIDE_MAX_W;
    }
    if (!screen_frame) w = deluxetitle_present(v, wide, WIDE_MAX_W, w, h, shots_wide);   /* (the Title page's Deluxe Edition: deluxetitle.c) */
    w = ext_present(v, wide, WIDE_MAX_W, w, h, shots_wide);
    if (path && getenv("NHL94_SHOTS_SRC") && !screen_frame && h <= 240) {   /* (a test's: where each pixel came from, f*.src beside it: 0 the backdrop,
                                                         * 1 plane A or the window, 2 plane B, 3 a sprite; tools/rendercheck.py) */
        char sp[600];
        snprintf(sp, sizeof sp, "%.*s.src", (int)(strlen(path) - 4), path);
        FILE *sf = fopen(sp, "wb");
        if (sf) {
            int M = (w - mdrt_vdp_width(v)) / 2;
            static uint8_t idx[WIDE_MAX_W + 64], row[WIDE_MAX_W + 64];
            static uint32_t at[WIDE_MAX_W + 64];
            fprintf(sf, "P5\n%d %d\n255\n", w, h);
            int yo = (h - mdrt_vdp_height(v)) / 2;      /* (square pixels' pause and penalty screens: the cartridge's lines 8 down, square.h) */
            for (int y = 0; y < h; y++) {
                if (M < 0) M = 0;
                if (y < yo || y >= yo + mdrt_vdp_height(v)) { memset(row, 0, (size_t)w); fwrite(row, 1, (size_t)w, sf); continue; }
                wide_line_at_m(v, y - yo, M, idx, at);
                for (int x = 0; x < w; x++) {
                    int pl = WIDE_AT_PLANE(at[x]);
                    row[x] = (uint8_t)((shots_wide && wide_moved_at(x, y)) || (square && square_moved_at(x, y)) ? 1 : !idx[x] ? 0 : pl == WIDE_FROM_B ? 2 : pl ? 1 : 3);
                }
                fwrite(row, 1, (size_t)w, sf);
            }
            fclose(sf);
        }
    }
    if (path && getenv("NHL94_TEST_OLDSPR") && !screen_frame && h <= 240 && pclayers_vdp() && pclayers_faded(0xFFFFFFFFu) == 0xFFFFFFFFu) {   /* (a test's: the cartridge's men the PC's pictures
                                                         * replace, still in the picture, the sides too; not in a fade, where
                                                         * every colour nears black alike; tools/presencecheck.py) */
        const mdrt_vdp *hid = pclayers_vdp();
        int M = (w - mdrt_vdp_width(v)) / 2, old = 0, all = 0;
        static uint8_t a[WIDE_MAX_W + 64], b[WIDE_MAX_W + 64];
        if (M < 0) M = 0;
        for (int y = 0; y < h; y++) {
            wide_line(v, y, M, WIDE_S, a);
            wide_line(hid, y, M, WIDE_S, b);
            for (int x = 0; x < w; x++) {
                if (!(a[x] & 15) || a[x] == b[x]) continue;   /* (a pixel of a man the PC draws over) */
                all++;
                old += (src[y * pitch + x] & 0xFFFFFF) == (wide_rgb(v, a[x]) & 0xFFFFFF);
            }
        }
        fprintf(stderr, "TEST oldspr %s: %d of %d\n", path, old, all);
    }
    if (h <= 240 && w <= WIDE_MAX_W) {
        for (int i = 0; i < h; i++) memmove(kept + (long)i * WIDE_MAX_W, src + (long)i * pitch, (size_t)w * 4);
        kept_w = w; kept_h = h;
    } else kept_w = 0;
    if (path) ppm_out(path, src, pitch, w, h);           /* (no path: composed, as the window composes every frame, and not written) */
}

void native_frame_done(long frame, int wait)
{
    if (!run_known) { run_offset = frame - (long)mdrt_frame_count(native_m); run_known = 1; }
    long run = (long)mdrt_frame_count(native_m) + run_offset;   /* (the game's frames, on through a reset in place: the console's go on, and a rollback puts them back) */
    if (wait) lockstep_check(frame);
    if (segacd_screens) segacd_frame();
    if (golden) golden_wait();
    if (hashes) {
        static uint8_t ram[RAM_SIZE];
        mdrt_vdp_state v;
        mdrt_vdp_get_state(mdrt_get_vdp(native_m), &v);
        ram_pack(ram);
        mdrt_sram *s = mdrt_get_sram(native_m);
        fprintf(hashes, "%ld %016llx %016llx %016llx %016llx %016llx\n", run, (unsigned long long)fnv(FNV0, ram, 0x10000),
                (unsigned long long)fnv(fnv(fnv(fnv(FNV0, v.reg, 24), v.vram, 0x10000), v.cram, sizeof v.cram), v.vsram, sizeof v.vsram),
                (unsigned long long)fnv(FNV0, z80_ram, 0x2000), (unsigned long long)fnv(FNV0, s->bytes, s->size),
                (unsigned long long)mdrt_sim_hash(native_m));
    }
    if (play_hashes) {                                    /* (the play: the objects but for their pictures, the teams, the clock, the camera) */
        uint64_t h = FNV0;
        for (int i = 0; i < 16; i++) {
            const uint8_t *o = (const uint8_t *)sortobj(i);
            size_t at = offsetof(struct SortObj, Ypos);   /* (Xpos and Xfrac, then from Ypos on: not attribute to VRchar) */
            h = fnv(fnv(h, o, offsetof(struct SortObj, attribute)), o + at, sizeof(struct SortObj) - at);
        }
        h = fnv(fnv(h, (const uint8_t *)&g.teams, sizeof g.teams), (const uint8_t *)&g.gameclock, sizeof g.gameclock);
        fprintf(play_hashes, "%ld %016llx %d %d\n", run, (unsigned long long)h, (int16_t)g.Hpos, (int16_t)g.Vpos);
    }
    for (int i = 0; i < nwatch; i++) {
        uint16_t v = r16(ram_at(watch[i]), 0);
        if (v != watched[i] || frame == 1) printf("nhl94: frame %ld: $%06X = $%04X\n", frame, (unsigned)watch[i], v);
        watched[i] = v;
    }
    static long shots_from = -2;
    if (shots_from == -2) shots_from = getenv("NHL94_SHOTS_FROM") ? atol(getenv("NHL94_SHOTS_FROM")) : 0;   /* (a test's frames: written from this one on) */
    if (shots_dir && frame % shots_every == 0) {
        char path[512];
        snprintf(path, sizeof path, "%s/f%06ld.ppm", shots_dir, frame);
        /* (before the first frame a test keeps, every frame composed all the same: the host's pictures carry state from frame
         * to frame, the fades' most of all, as in the window) */
        write_ppm(frame >= shots_from ? path : NULL);
        if (frame >= shots_from && getenv("NHL94_SHOTS_STATE")) {   /* (a test's: each shot's game state, f*.txt: paused (sfpz), the side view (sfhor), the men in the boxes (PBnum), in a game, gmode, the clock, the period, a fight on, the skate to the spots) */
            snprintf(path, sizeof path, "%s/f%06ld.txt", shots_dir, frame);
            FILE *st = fopen(path, "w");
            if (st) {
                const mdrt_vdp *sv = mdrt_get_vdp(native_m);   /* (the planes' scroll at the screen's middle line: where the rink is, tools/rendercheck.py) */
                unsigned hs = (unsigned)(sv->s.reg[13] & 0x3F) << 10, mode = sv->s.reg[11] & 3, line = 112;
                hs += mode == 3 ? line * 4 : mode == 2 ? (line & ~7u) * 4 : 0;
                fprintf(st, "scroll %d %d %d %d ", (int16_t)(sv->s.vram[hs & 0xFFFF] << 8 | sv->s.vram[(hs + 1) & 0xFFFF]) & 0x3FF, sv->s.vsram[0] & 0x3FF,
                        (int16_t)(sv->s.vram[(hs + 2) & 0xFFFF] << 8 | sv->s.vram[(hs + 3) & 0xFFFF]) & 0x3FF, sv->s.vsram[1] & 0x3FF);
                fprintf(st, "arrows %d %d %d %d ", g.sso[0].Xpos - 128, (int16_t)g.sso[0].Xfrac - 128, g.sso[1].Xpos - 128, (int16_t)g.sso[1].Xfrac - 128);   /* (the off-screen arrows: pinned to the screen) */
                fprintf(st, "pz %d hor %d pb %02x demo %d gmode %x clock %d gsp %d fight %d skate %d replay %d rev %d fade %d crowd %04x%s\n", !!(g.sflags & HI(sfpz)), !!(g.sflags & HI(sfhor)), (unsigned)(uint8_t)(g.PBnum >> 8), !!g.demoflag, g.gmode, g.gameclock, (int16_t)g.gsp, !!(sortobj(puckscnum)->pflags2 & (1 << pf2fight)), hold_skating(), frame_replay(), frame_reverse(), shot_fade(sv), (unsigned)g.Crowdframe, ext_shot_state()); fclose(st); }
        }
    }
    if (restart_frame >= 0 && frame >= restart_frame) {   /* --restart-at: back to main, which starts it again */
        restart_frame = -1;
        restarting = 1;
        native_quit();
    }
    if (stop_after >= 0 && run >= stop_after && restart_frame < 0 && !native_net_on()) {   /* (netplay: net.c ends it; --restart-at: the game started again) */
        if (shot_path) write_ppm(shot_path);
        if (sides_shot_path) frontend_sides_shot(sides_shot_path);
        native_quit();
    }
}

/* ---- headless: no window, no pacing, the sound to a file -------------------------------------- */

static FILE *wav;
static int segacd_on;                                     /* --segacd-music / --segacd-crowd */
static int sfxall_cli;                                    /* --all-sounds: the Sound limit row's all sounds (sfxall.c: no sound cut or refused); SFXALL_CHECK / SFXALL_LOG (tests) run its copy too */
static int segacd_sfx_flag;                               /* --segacd-sfx: the disc's sound effects (rendered before the run starts) */
static unsigned wav_rate = 48000;
static int organ_cli = -1;                                /* --rink-organ N */
static uint32_t wav_frames;
static long golden_lines;
long native_golden_lines(void) { return golden_lines; }
static void wav_audio(void *user, const int16_t *s, int n)
{
    (void)user;
    if (golden) golden_lines++;
    if (golden) fprintf(golden, "%016llx %016llx %016llx %016llx %016llx %d\n", (unsigned long long)golden_ram,
                        (unsigned long long)golden_vdp, (unsigned long long)golden_z80, (unsigned long long)golden_pic,
                        (unsigned long long)fnv(FNV0, s, (size_t)n * 4), n);
    if (!wav) { if (sfxall_cli) sfxall_mix(NULL, n, wav_rate); return; }
    static int32_t wide[2 * 4096];
    static int16_t mixed[2 * 4096];
    static mixbus_limiter limiter;
    if (n > 0 && n <= 4096) {                             /* (the Sega CD disc's music and crowd, an extension's sound: after the golden line, which is the game's) */
        for (int i = 0; i < 2 * n; i++) wide[i] = s[i];   /* (summed in 32 bits, limited once: native/mixbus.c) */
        if (segacd_on) segacd_mix(wide, n, wav_rate);
        if (sfxall_cli) sfxall_mix(wide, n, wav_rate);
        ext_mix(wide, n, wav_rate);                       /* (native/ext.h) */
        mixbus_limit(&limiter, wide, mixed, n, wav_rate);
        s = mixed;
    }
    fwrite(s, 4, (size_t)n, wav);                         /* (a little-endian host) */
    wav_frames += (uint32_t)n;
}
static void wav_header(uint32_t rate)
{
    uint32_t v, data = wav_frames * 4;
    uint16_t h[2];
    fseek(wav, 0, SEEK_SET);
    fwrite("RIFF", 1, 4, wav); v = 36 + data; fwrite(&v, 4, 1, wav); fwrite("WAVEfmt ", 1, 8, wav);
    v = 16; fwrite(&v, 4, 1, wav); h[0] = 1; h[1] = 2; fwrite(h, 2, 2, wav);
    fwrite(&rate, 4, 1, wav); v = rate * 4; fwrite(&v, 4, 1, wav); h[0] = 4; h[1] = 16; fwrite(h, 2, 2, wav);
    fwrite("data", 1, 4, wav); fwrite(&data, 4, 1, wav);
}

/* the directory a save file goes in, made when it is missing (one level: out/) */
static void make_parent(const char *path)
{
    char d[1024];
    size_t n = strlen(path);
    if (n >= sizeof d) return;                            /* (too long to hold: leave it to the open to fail) */
    memcpy(d, path, n + 1);
    char *slash = strrchr(d, '/'), *bs = strrchr(d, '\\');
    if (bs > slash) slash = bs;                           /* (a Windows path from the exe's folder) */
    if (!slash || slash == d) return;
    *slash = 0;
    make_dir(d);                                          /* (fails harmlessly when it exists) */
}

int main(int argc, char **argv)
{
    ext_init();                                           /* (an extension's hooks into the game: native/ext.h) */
    pcsprites_start();                                    /* (RULE_PCSPRITES's data folders and bus window: mods/pcsprites/host/pcsprites.c) */
    { extern void (*season_ext_hook)(uint32_t, int); season_ext_hook = ext_season_at; }
    { extern int (*season_open_hook)(int); season_open_hook = ext_season_open; }
    { extern int (*season_call_hook)(uint32_t *); season_call_hook = ext_season_call; }   /* (a menu line's routine: an extension may call another) */
    { extern void (*season_over_hook)(int); season_over_hook = ext_season_over; }       /* (a season game's result: an extension's league keeps it) */                           /* (a season mode chosen: its own screens first) */                      /* (its places in season mode's code: tools/season/season_xlat.py EXT_AT) */
    mdrt_sdl_home("ninety-four");                         /* (macOS: the app from the Finder keeps its files in Application Support) */
    { char *base = SDL_GetBasePath(); rosters_set_base(base); SDL_free(base); }   /* (rosters/ beside the program when the working folder has none) */
    const char *rom = "NHL 94 (UE) [!].gen", *rom_given = NULL, *sram = "out/nhl94.srm", *rosters_arg = NULL;
    const char *fight_report = NULL;                     /* (--fight-ratings [@sega-cd | DIR]: mods/fight/host/fightrate.c's table, and nothing else) */
    const char *export_dir = NULL, *export_from = NULL, *check_dir = NULL, *extract_rom = NULL, *extract_dir = NULL, *pack_dir = NULL, *pack_zip = NULL;
    int sram_given = 0, state_given = 0;
    int setup_all = 0;                                    /* (--setup-options: mode and teams kept too) */
    const char *setup_opts = NULL;                       /* --setup-options FILE: the setup screen's options kept there (the window: out/setup.ini beside it) */
    int scale = 0, aspect = 0, headless = 0;
    const char *hashes_path = NULL, *play_hashes_path = NULL;
    mdrt_net_options netopt;
    char err[256];
    mdrt_net_options_init(&netopt);
    for (int i = 1; i < argc; i++) {
        int net = mdrt_net_parse(&netopt, argc, argv, &i, err, sizeof err);
        if (net < 0) { fprintf(stderr, "%s\n", err); return 2; }
        if (net) continue;
        if (!strcmp(argv[i], "--rom") && i + 1 < argc) rom = rom_given = argv[++i];
        else if (!strcmp(argv[i], "--snap") && i + 1 < argc) { snap = argv[++i]; boot = 0; }
        else if (!strcmp(argv[i], "--boot")) boot = 1;
        else if (!strcmp(argv[i], "--scale") && i + 1 < argc) scale = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--aspect")) aspect = 1;
        else if (!strcmp(argv[i], "--frames") && i + 1 < argc) stop_after = atol(argv[++i]);
        else if (!strcmp(argv[i], "--shot") && i + 1 < argc) shot_path = argv[++i];
        else if (!strcmp(argv[i], "--sides-shot") && i + 1 < argc) sides_shot_path = argv[++i];
        else if (!strcmp(argv[i], "--sram") && i + 1 < argc) { sram = argv[++i]; sram_given = 1; }
        else if (!strcmp(argv[i], "--rosters") && i + 1 < argc) rosters_arg = rosters_folder(argv[++i]);
        else if (!strcmp(argv[i], "--export-rosters") && i + 1 < argc) export_dir = argv[++i];
        else if (!strcmp(argv[i], "--from") && i + 1 < argc) export_from = argv[++i];
        else if (!strcmp(argv[i], "--fight-ratings")) fight_report = i + 1 < argc && argv[i + 1][0] != '-' ? argv[++i] : "";
        else if (!strcmp(argv[i], "--check-rosters") && i + 1 < argc) check_dir = rosters_folder(argv[++i]);
        else if (!strcmp(argv[i], "--extract-rom") && i + 2 < argc) { extract_rom = argv[++i]; extract_dir = argv[++i]; }
        else if (!strcmp(argv[i], "--pack-rosters") && i + 2 < argc) { pack_dir = rosters_folder(argv[++i]); pack_zip = argv[++i]; }
        else if (!strcmp(argv[i], "--shots") && i + 1 < argc) shots_dir = argv[++i];
        else if (!strcmp(argv[i], "--every") && i + 1 < argc) shots_every = atol(argv[++i]);
        else if (!strcmp(argv[i], "--wav") && i + 1 < argc) wav_path = argv[++i];
        else if (!strcmp(argv[i], "--white-ice")) whiteice_set(1);
        else if (!strcmp(argv[i], "--smooth-fades")) pclayers_smooth_set(1);
        else if (!strcmp(argv[i], "--real-ice")) logocolor_ice(1);   /* (the Game page's Centre ice logo: Realistic) */
        else if (!strcmp(argv[i], "--ice-text")) logocolor_ice_text(1);   /* (its Centre ice arena text) */
        else if (!strcmp(argv[i], "--ice-line")) logocolor_ice_line(1);   /* (its Centre red line: Realistic) */
        else if (!strcmp(argv[i], "--full-logos")) logocolor_set(1);   /* (the Game page's Full-colour logos) */
        else if (!strcmp(argv[i], "--pc-bench-floor")) benchfloor_set(1);
        else if (!strcmp(argv[i], "--skin-tones")) skintone_set(1);   /* (the Game page's Skin tones) */
        else if (!strcmp(argv[i], "--closeup-faces")) pcs_fo_face_set(1);   /* (the Game page's Close-up faces at PC) */
        else if (!strcmp(argv[i], "--score-box-full")) score92_full_set(1);   /* (the Game page's Score box logos: full colour) */
        else if (!strcmp(argv[i], "--skin-tones-test") && i + 1 < argc) { skintone_set(1); skintone_test(atoi(argv[++i])); }   /* (tests: every man in that tone) */
        else if (!strcmp(argv[i], "--rink-lines") && i + 1 < argc) rinklines_set(atoi(argv[++i]));   /* (the Game page's Rink lines: 1 solid, 2 today's, 3 today's dotted) */
        else if (!strcmp(argv[i], "--button-icons") && i + 1 < argc) btnicons_set(atoi(argv[++i]));   /* (the Game page's Button icons: 1 PlayStation, 2 Xbox, 3 Auto) */
        else if (!strcmp(argv[i], "--segacd-music")) { segacd_on = 1; segacd_set_music(1); }
        else if (!strcmp(argv[i], "--rink-organ") && i + 1 < argc) organ_cli = atoi(argv[++i]);   /* (the Game page's Rink organ: 0 Genesis, 1 Sega CD, 2 Genesis, Hammond; an extension's choices after) */
        else if (!strcmp(argv[i], "--segacd-crowd") && i + 1 < argc) { segacd_on = 1; segacd_set_crowd(atoi(argv[++i])); }
        else if (!strcmp(argv[i], "--segacd-voice") && i + 1 < argc) { segacd_on = 1; segacd_set_voice(atoi(argv[++i])); }
        else if (!strcmp(argv[i], "--crop43")) crop43 = 1;
        else if (!strcmp(argv[i], "--live-shots")) live_shots = 1;
        else if (!strcmp(argv[i], "--widescreen")) { shots_wide = 1; rules_widescreen(1); }   /* (16:9: the wide rink too, as in the window) */
        else if (!strcmp(argv[i], "--segacd-screens")) { segacd_on = segacd_screens = 1; segacd_set_screens(1); }
        else if (!strcmp(argv[i], "--segacd-title")) { segacd_on = segacd_screens = 1; segacd_set_title(1); }
        else if (!strcmp(argv[i], "--segacd-photos")) { segacd_on = 1; segacd_set_photos(1); }
        else if (!strcmp(argv[i], "--deluxe-title")) deluxetitle_set(1);   /* (the Title page's Deluxe Edition: deluxetitle.c) */
        else if (!strcmp(argv[i], "--pc-photos")) { pc_photos = 1; cardcolor_set(1); }
        else if (!strcmp(argv[i], "--full-photos")) { pc_photos = 1; cardcolor_set(2); }   /* (the full-colour ones: art/photos/full) */
        else if (!strcmp(argv[i], "--cart-photos")) { pc_photos = 1; cardcolor_set(3); }   /* (the cartridge-colour ones: art/photos/cart) */
        else if (!strcmp(argv[i], "--segacd-sfx")) segacd_on = segacd_sfx_flag = 1;
        else if (!strcmp(argv[i], "--all-sounds")) sfxall_cli = 1;
        else if (!strcmp(argv[i], "--headless")) headless = 1;
        else if (!strcmp(argv[i], "--lockstep") && i + 1 < argc) { lockstep_path = argv[++i]; headless = 1; }
        else if (!strcmp(argv[i], "--golden") && i + 1 < argc) { golden_path = argv[++i]; headless = 1; }
        else if (!strcmp(argv[i], "--art-check")) art_check = 1;
        else if (!strcmp(argv[i], "--art-map")) art_check = 2;
        else if (!strcmp(argv[i], "--input") && i + 1 < argc) input_path[0] = argv[++i];
        else if (!strncmp(argv[i], "--input", 7) && argv[i][7] >= '2' && argv[i][7] <= '4' && !argv[i][8] && i + 1 < argc) { int pad = argv[i][7] - '1'; input_path[pad] = argv[++i]; }
        else if (!strcmp(argv[i], "--four-way")) four_way = 1;
        else if (!strcmp(argv[i], "--cpu-bench") && i + 1 < argc) cpu_bench_team = atoi(argv[++i]) & 3;   /* (mods/cpu/cpu.c's bench: both teams the computer's, team T (1 home, 2 visitors, 3 both) the CPU opponent / Difficulty rows') */
        else if (!strcmp(argv[i], "--cpu-bench-seed") && i + 1 < argc) cpu_bench_seed = atoi(argv[++i]);   /* (its dice) */
        else if (!strcmp(argv[i], "--rule") && i + 1 < argc) {
            const char *why = rules_arg(argv[++i]);
            if (why) { fprintf(stderr, "--rule %s: %s\n", argv[i], why); return 2; }
        }
        else if (!strcmp(argv[i], "--hashes") && i + 1 < argc) hashes_path = argv[++i];
        else if (!strcmp(argv[i], "--play-hashes") && i + 1 < argc) play_hashes_path = argv[++i];
        else if (!strcmp(argv[i], "--setup-options") && i + 1 < argc) setup_opts = argv[++i], setup_all = 1;
        else if (!strcmp(argv[i], "--setup-settings") && i + 1 < argc) setup_opts = argv[++i], setup_all = 0;
        else if (!strcmp(argv[i], "--setup-lines-by-mode")) { extern uint8_t setup_mode_lines; setup_mode_lines = 1; }   /* (headless: the setup menu's lines a mode does not use left out, as the window always does) */
        else if (!strcmp(argv[i], "--no-players-line")) { extern uint8_t setup_no_players; setup_no_players = 1; }   /* (headless: the setup menu without its Players line, as the window's controller setup at start makes it) */
        else if (!strcmp(argv[i], "--rosters-line")) rosters_line = 1;   /* (headless: the setup menu's Rosters line, a change there powers on again with them) */
        else if (!strcmp(argv[i], "--state") && i + 1 < argc) { state_file = argv[++i]; state_given = 1; }
        else if (!strcmp(argv[i], "--record") && i + 1 < argc) record_dir = argv[++i];
        else if (!strcmp(argv[i], "--watch") && i + 1 < argc) {
            for (char *w = strtok(argv[++i], ","); w && nwatch < 16; w = strtok(NULL, ","))
                watch[nwatch++] = (uint32_t)(strtoul(w, NULL, 16) | 0xFF0000) & ~1u;
        }
        else if (!strcmp(argv[i], "--fm-core") && i + 1 < argc) fm_core = argv[++i];
        else if (!strcmp(argv[i], "--restart-at") && i + 1 < argc) restart_frame = atol(argv[++i]);
        else if (!strcmp(argv[i], "--fm-model") && i + 1 < argc) { fm_model = !strcmp(argv[++i], "ym3438") ? MDRT_FM_YM3438 : MDRT_FM_YM2612; fm_model_given = 1; }
        else if (!strcmp(argv[i], "--load-state") && i + 1 < argc) { load_state_path = argv[++i]; boot = 0; }
        else if (!strcmp(argv[i], "--save-state") && i + 1 < argc && strchr(argv[i + 1], ':')) {
            save_state_frame = atol(argv[++i]);
            save_state_path = strchr(argv[i], ':') + 1;
        }
        else if (!strcmp(argv[i], "--load-at") && i + 1 < argc && strchr(argv[i + 1], ':')) {
            load_at_frame = atol(argv[++i]);
            load_at_path = strchr(argv[i], ':') + 1;
        }
        else if (!strcmp(argv[i], "--net-load") && i + 1 < argc && strchr(argv[i + 1], ':')) {
            net_load_frame = atol(argv[++i]);
            net_load_path = strchr(argv[i], ':') + 1;
        }
        else if (!strcmp(argv[i], "--original") || !strcmp(argv[i], "--slowdown")) clock_cli(1);
        else if (!strcmp(argv[i], "--smooth")) clock_cli(0);
        else if (!strcmp(argv[i], "--speed") && i + 1 < argc) {
            const char *v = argv[++i];
            if (!strcmp(v, "original") || !strcmp(v, "slowdown")) clock_cli(1);
            else if (!strcmp(v, "smooth")) clock_cli(0);
            else { fprintf(stderr, "--speed: original or smooth (smooth is the default)\n"); return 2; }
        }
        else if (ext_arg(argc, argv, &i)) {}               /* (an extension's: native/ext.h) */
        else {
            fprintf(stderr, "usage: %s [--rom FILE] [--snap FILE | --boot] [--scale N] [--aspect] [--sram FILE] [--headless]\n"
                            "       [--frames N] [--shot FILE.ppm] [--shots DIR --every N] [--live-shots] [--wav FILE] [--input FILE]\n"
                            "       [--state FILE] [--load-state FILE] [--save-state FRAME:FILE] [--load-at FRAME:FILE]\n"
                            "       [--net-load FRAME:FILE] [--lockstep FILE | --golden FILE]\n"
                            "       [--record DIR] [--fm-core nuked|ymfm] [--fm-model ym2612|ym3438] [--watch ADDR,...]\n"
                            "       [--cpu-bench T] [--cpu-bench-seed N]\n"
                            "       [--all-sounds] (the Sound limit row's all sounds: sfxall.c)\n"
                            "       [--restart-at FRAME] [--four-way] [--input2 FILE] [--input3 FILE] [--input4 FILE]\n"
                            "       [--rule NAME=VALUE ...] (the game rules: native/rules.c) [--rosters DIR] (rosters.c)\n"
                            "       [--fight-ratings [@sega-cd | DIR]] (each skater's fight rating: fightrate.c)\n"
                            "       [--check-rosters DIR] [--export-rosters DIR [--from WHAT]] [--extract-rom HACK DIR] [--pack-rosters DIR FILE.zip]\n"
                            "       [--art-check | --art-map] (the art map: art.c) [--hashes FILE] [--play-hashes FILE]\n"
                            "       [--smooth | --original | --speed smooth|original] (Original: the cartridge's slowdown)\n"
                            "       %s (netplay: net.c)\n", argv[0], MDRT_NET_USAGE);
            return 2;
        }
    }
    if (fight_report) {
        if (!rom_load(rom)) { fprintf(stderr, "cannot load the ROM %s\n", rom); return 1; }
        rosters_next(fight_report);
        rosters_power_on();
        fightrate_start();
        fightrate_report(stdout);
        return 0;
    }
    if ((headless || export_dir || check_dir || extract_rom || pack_dir) && !rom_load(rom)) { fprintf(stderr, "cannot load the ROM %s\n", rom); return 1; }   /* (the window: pulseman's menu) */
    if (export_dir || check_dir || extract_rom || pack_dir) {   /* (and nothing else) */
        if (pack_dir && rosters_pack(pack_dir, pack_zip) < 0) { fprintf(stderr, "--pack-rosters %s: %s\n", pack_dir, rosters_error()); return 1; }
        if (extract_rom && extract_rosters(extract_rom, extract_dir) < 0) return 1;
        if (export_dir && rosters_export_from(export_from, export_dir) < 0) { fprintf(stderr, "--export-rosters %s: %s\n", export_dir, rosters_error()); return 1; }
        if (export_dir) printf("the roster set%s%s is in %s: its files are yours to change (docs/ROSTERS.md)\n", export_from ? " from " : "", export_from ? export_from : "", export_dir);
        if (check_dir && rosters_check(check_dir, 1) < 0) { fprintf(stderr, "%s: %s\n", check_dir, rosters_error()); return 1; }
        return 0;
    }
    if (rosters_arg) {
        if (!headless && !netopt.on) fprintf(stderr, "--rosters: the window plays the roster set its menu's Rosters page names\n");
        else if (rosters_check(rosters_arg, 0) < 0) {
            fprintf(stderr, "--rosters %s: %s\n", rosters_arg, rosters_error());
            return 1;
        }
        rosters_next(rosters_arg);
        if (!sram_given) sram = rosters_sram(sram);
    }
    if (headless && !sram_given) sram = NULL;             /* (headless: a player's save RAM only when --sram names it) */
    static char sram_beside[1100], state_beside[1100];
    if (!headless && sram && !sram_given) { sram_rel = sram; sram = beside_program(sram, sram_beside, sizeof sram_beside); }
    if (!headless && state_file && !state_given) state_file = beside_program(state_file, state_beside, sizeof state_beside);
    static char opts_beside[1100];
    if (!headless && !setup_opts) setup_opts = beside_program("out/setup.ini", opts_beside, sizeof opts_beside);
    if (setup_opts) { make_parent(setup_opts); menuopts_use(setup_opts, setup_all); }   /* (headless: only when --setup-options names a file) */
    if (setup_opts) ext_setup_options(setup_opts);       /* (an extension's own files beside them: native/ext.h) */
    if (rosters_line && headless) {
        const char *const *names, *const *labels;
        rosters_list(&names, &labels);                    /* (the built-in sets' places on the list) */
        menuopts_rosters_line(1, headless_rosters_word, headless_rosters_change);
    }
    if (headless) menuopts_link_line(ext_link_line(), ext_link_word, ext_link_change);   /* (an extension's Link line; linking itself needs the window) */
    if (sram) make_parent(sram);                          /* (a copy run outside the repository has no out/) */
    if (state_file) make_parent(state_file);
    int inputs = 0;
    for (int pad = 0; pad < MDRT_PADS; pad++) {
        if (!input_path[pad]) continue;
        if (lockstep_path) { fprintf(stderr, "--input: not with --lockstep\n"); return 1; }
        if (!read_script(input_path[pad], pad)) return 1;
        inputs = 1;
    }
    if (snap && load_state_path) { fprintf(stderr, "--snap or --load-state, not both\n"); return 2; }
    /* --lockstep --original: E6, lag frames checked (not resynced) at the game loop */
    if (lockstep_path && !rules_classic()) { fprintf(stderr, "--lockstep: the original is played by the Classic rules only\n"); return 2; }
    if (lockstep_path && !rosters_next_is_cartridge()) { fprintf(stderr, "--lockstep: the original is played by the cartridge's teams only\n"); return 2; }
    if (netopt.on && (snap || load_state_path || lockstep_path || restart_frame >= 0 || script_requests || load_at_path)) {
        fprintf(stderr, "netplay: from power on, without --snap, --load-state, --load-at, --lockstep, --restart-at or a script's requests\n");
        return 2;
    }
    if (net_load_path && (!headless || netopt.role != MDRT_NET_HOST)) { fprintf(stderr, "--net-load: the host's, headless (--host)\n"); return 2; }
    if (load_at_path && !headless) { fprintf(stderr, "--load-at: headless\n"); return 2; }
    if (net_load_path) native_net_load_at(net_load_frame, net_load_path);
    if (netopt.on && headless && crc32_of(rom_cart, ROM_SIZE) != NATIVE_ROM_CRC32) { fprintf(stderr, "netplay: %s is not the 1 MB US/Europe cartridge\n", rom); return 1; }
    if (snap) read_snapshot();
    states = !lockstep_path && (!headless || load_state_path || load_at_path || save_state_path || script_requests || netopt.on || hashes_path);   /* (netplay: rollbacks load them; --hashes: the simulation's hash is of a state's parts) */
    rewind_states = !headless || script_requests;
    mdrt_config c = { 0 };
    c.fm_core = fm_core ? fm_core : fm_model_given ? mdrt_fm_core() : NULL;   /* (NULL: the window's settings) */
    c.fm_model = fm_model;
    c.audio_rate = 48000;
    c.sram_size = 0x2000;
    fight93_start();                                      /* (NHL 93's fight frames, when its cartridge is beside the program) */
    c.read68k = read68k;
    if (!headless) {
        mdrt_sdl_options o = { .title = ext_window_title() ? ext_window_title() : "NHL '94", .scale = scale, .aspect = aspect, .sram_path = sram, .app = "ninety-four",
                               .rom_path = rom_given, .rom_default = rom, .rom_hint = "NHL '94: the 1 MB cartridge (US/Europe)",
                               .rom_check = rom_check, .rom_use = rom_use,
                               .options_use = rules_page_use, .options_changed = rules_page_changed, .sram_file = sram_for,
                               .sram_size = sram_size_for };
        sram_base = sram;
        o.options = rules_page(&o.noptions);
        o.net_identity = native_net_identity("");        /* (the menu's Online page) */
        o.net_settings = window_settings;
        o.net_reset = 1;                                  /* (the host's Reset in a session: the console for everyone, MDRT_NET_RESET) */
        o.net_states = 1;                                 /* (states in a session: anyone's saved, the host's loaded for everyone) */
        o.state_check = native_state_check;               /* (of the session's roster set) */
        o.options_session = rules_page_session;            /* (the pages in a session: the host's) */
        o.net_pads = 4;                                   /* (up to four players online: 4 Way Play) */
        if (netopt.on) { fprintf(stderr, "netplay in the window: its Online page (` or F11); --host / --join / --peer are for --headless\n"); return 2; }
        if (inputs) frontend_script = script_source;      /* (test aid: the window's own path, the pads from the script) */
        if (getenv("HOLDTEST")) { const char *h = getenv("HOLDTEST"), *q; if ((q = strstr(h, "goal:"))) holdtest_goal = atoi(q + 5); if ((q = strstr(h, "pen:"))) holdtest_pen = atoi(q + 4); if ((q = strstr(h, "ps:"))) holdtest_ps = atoi(q + 3); if ((q = strstr(h, "score:"))) holdtest_score = atoi(q + 6); test_frame_hook = holdtest_frame; }   /* (test aid: the forced goal in the window too) */
        int r = mdrt_sdl_run(&c, &o, native_game, NULL);
        native_net_close();
        return r;
    }
    if (wav_path && !(wav = fopen(wav_path, "wb"))) { fprintf(stderr, "cannot write %s\n", wav_path); return 1; }
    if (wav) wav_header(c.audio_rate);
    if (segacd_on) { wav_rate = c.audio_rate ? c.audio_rate : 48000; segacd_start(); segacd_wait(); }
    if (sfxall_cli || getenv("SFXALL_CHECK") || organ_cli == 2) { wav_rate = c.audio_rate ? c.audio_rate : 48000; sfxall_start(); sfxall_set(sfxall_cli); sfxall_cli = 1; }   /* (after segacd_start: it follows the game's sound events after it) */
    if (headless && getenv("NHL94_TEST_REPLAYCAM")) native_replay_pass_hook = testcam_pass;   /* (test aid: the replay's right drag) */
    if (getenv("HOLDTEST")) {
        const char *h = getenv("HOLDTEST"), *q;
        if ((q = strstr(h, "goal:"))) holdtest_goal = atoi(q + 5);
        if ((q = strstr(h, "pen:"))) holdtest_pen = atoi(q + 4);
        if ((q = strstr(h, "ps:"))) holdtest_ps = atoi(q + 3);
        if ((q = strstr(h, "fight:"))) holdtest_fight = atoi(q + 6);
        if ((q = strstr(h, "score:"))) holdtest_score = atoi(q + 6);
        if ((q = strstr(h, "bench:"))) holdtest_bench = atoi(q + 6);
        test_frame_hook = holdtest_frame;
    }
    if (getenv("NHL94_DEBUG_CODES")) debugcodes_init(NULL);   /* (test aid: the Game page's debug codes at given frames, debugcodes.c) */
    if (organ_cli >= 0) {                                 /* (the Rink organ row's choice, an extension's too) */
        segacd_set_organ(organ_cli);
        ext_more *more;
        for (int k = 0, n = ext_more_rows(&more); k < n; k++) if (!strcmp(more[k].key, "rink_organ")) ext_more_changed(k, organ_cli, 1);
    }
    {   int x = ext_setup();                              /* (an extension's options read: native/ext.h) */
        if (x >= 0) return x; }
    if (pc_photos) { cardcolor_start(); cardcolor_wait(); }
    if (segacd_sfx_flag) { segacd_set_sfx(1); segacd_sfx_wait(); }
    if (golden_path && !(golden = fopen(golden_path, "w"))) { fprintf(stderr, "cannot write %s\n", golden_path); return 1; }
    if (hashes_path && !(hashes = fopen(hashes_path, "w"))) { fprintf(stderr, "cannot write %s\n", hashes_path); return 1; }
    if (play_hashes_path && !(play_hashes = fopen(play_hashes_path, "w"))) { fprintf(stderr, "cannot write %s\n", play_hashes_path); return 1; }
    c.platform = (mdrt_platform){ .present = live_shots ? live_present : golden ? golden_present : NULL, .audio = wav_audio };
    if (script_requests) c.platform.requests = script_request;
    mdrt *m = mdrt_new(&c);
    if (!m) { fprintf(stderr, "no FM core %s in this build of pulseman\n", fm_core ? fm_core : "(default)"); return 1; }
    if (lockstep_path && !lockstep_load(lockstep_path, m)) return 1;
    if (golden) { mdrt_set_hv_source(m, golden_hv, m); native_hv_given = 1; }
    if (inputs) mdrt_set_pad_source(m, script_source, m);
    if (four_way) mdrt_pads_set_adaptor(mdrt_get_pads(m), MDRT_ADAPTOR_EA4WAY);
    if (netopt.on) segacd_set_session(1);                 /* (the disc's pages, photos and scouting report: not in a session, as the window's) */
    {   uint8_t nx[RULE_COUNT];                           /* (the fight ratings' sources: read before a session sends them, or a game plays by them) */
        rules_next_get(nx);
        if (netopt.on || nx[RULE_FIGHT_RATINGS]) fightrate_start();
    }
    const char *net_save = netopt.on && sram ? sram : NULL;   /* (netplay: the save file not read or written, but its name kept for
                                                            * an extension's own files beside it: native_save_path) */
    if (net_save) keep_path(season_sram(net_save));
    if (netopt.on) {                                      /* (from power on: the session's pads replace the scripts'; its save RAM a new cartridge's) */
        size_t n;
        const void *set = native_net_settings(&n);
        if (!native_net_open(&netopt, "", set, n, script_pad, err, sizeof err)) { fprintf(stderr, "netplay: %s\n", err); return 1; }
        if (!native_net_connect()) return 1;
        mdrt_pads_set_adaptor(mdrt_get_pads(m), native_net_four_way() ? MDRT_ADAPTOR_EA4WAY : MDRT_ADAPTOR_NONE);   /* (the session's pads say: pads 3 or 4, 4 Way Play) */
        native_net_stop_at(stop_after);
    }
    if (lockstep_path || golden || netopt.on) sram = NULL;   /* lockstep, golden: save RAM blank, as the oracle's at power on (netplay: a new cartridge's, not written) */
    sram_read(m, sram);                                   /* save RAM: as the window's platform keeps it */
    if (net_save) keep_path(season_sram(net_save));
    native_game(m, NULL);
    while (restarting) {                                  /* --restart-at: the game again on a new console */
        restarting = 0;
        sram_write(m, sram);                              /* (its save RAM kept, as the window's reset keeps it) */
        mdrt_free(m);
        if (!(m = mdrt_new(&c))) return 1;
        sram_read(m, sram);
        if (golden) { mdrt_set_hv_source(m, golden_hv, m); native_hv_given = 1; }
        if (inputs) mdrt_set_pad_source(m, script_source, m);
        if (four_way) mdrt_pads_set_adaptor(mdrt_get_pads(m), MDRT_ADAPTOR_EA4WAY);
        native_game(m, NULL);
    }
    native_net_close();
    sram_write(m, sram);
    if (wav) { wav_header(c.audio_rate); fclose(wav); }
    sfxall_report();
    if (golden) fclose(golden);
    if (hashes) fclose(hashes);
    if (play_hashes) fclose(play_hashes);
    mdrt_free(m);
    if (art_check) {
        printf("art check: %lu bytes taken by DMA from the game's data, %lu in no piece of art (the first at $%06X), %d pieces overlapping\n",
               art_bytes, art_lost, art_first, art_map_overlaps());
        for (int k = 0; k < art_ranges; k++) printf("  in no piece: $%06X-$%06X\n", art_range[k][0], art_range[k][1]);
        art_map_report();
        if (art_check == 2) {                             /* (--art-map: the map, a piece a line) */
            int n;
            const struct art_piece *p = art_map(&n);
            char name[80];
            for (int k = 0; k < n; k++) printf("  $%06X %6u %s\n", p[k].at, p[k].size, art_piece_name(&p[k], name, sizeof name));
        }
    }
    int ls = lockstep_result();                           /* (a run cut short by --frames is not a failure) */
    return ls == 1 || (ls == 2 && stop_after < 0) ? 1 : 0;
}
